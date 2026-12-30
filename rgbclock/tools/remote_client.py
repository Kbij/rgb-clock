#!/usr/bin/env python3
"""Test client for the RgbClock remote control, see REMOTE_PROTOCOL.md.

  export RGBCLOCK_PASSWORD='...'            (remote_password in settings.json)
  ./remote_client.py 192.168.1.20 state
  ./remote_client.py 192.168.1.20 watch     (keeps running, connects again when needed)
  ./remote_client.py 192.168.1.20 send radio.set '{"unit": "Koen", "on": true, "volume": 20}'
"""
import argparse
import hashlib
import hmac
import json
import os
import secrets
import socket
import sys
import time

PING_SECONDS = 10
ANSWER_SECONDS = 8


class RemoteClient:
    def __init__(self, host, port, password, client_id):
        self.sent = 0
        self.received = 0
        self.next_id = 1
        self.input = b""
        self.states = []
        self.socket = socket.create_connection((host, port), timeout=5)
        self.socket.settimeout(ANSWER_SECONDS)

        key = password.encode("utf-8")
        hello = json.loads(self._read_line())
        if hello.get("type") != "hello" or hello["protocol"] != 1:
            raise ConnectionError(f"unexpected: {hello}")
        nonce = secrets.token_hex(16)
        both = f":{hello['nonce']}:{nonce}:{client_id}".encode()
        login = {"type": "login", "clientId": client_id, "nonce": nonce,
                 "mac": hmac.new(key, b"client" + both, hashlib.sha256).hexdigest()}
        self.socket.sendall(json.dumps(login).encode() + b"\n")
        welcome = json.loads(self._read_line())
        if welcome.get("type") != "welcome":
            raise PermissionError(welcome.get("code"))
        if not hmac.compare_digest(welcome["mac"], hmac.new(key, b"server" + both, hashlib.sha256).hexdigest()):
            raise PermissionError("this is not the real clock")
        self.session_key = hmac.new(key, b"session" + both, hashlib.sha256).digest()

    def close(self):
        self.socket.close()

    def _read_line(self):
        while b"\n" not in self.input:
            data = self.socket.recv(65536)
            if not data:
                raise ConnectionError("connection closed")
            self.input += data
        line, self.input = self.input.split(b"\n", 1)
        return line

    def _mac(self, direction, number, body):
        return hmac.new(self.session_key, f"{direction}{number}:".encode() + body, hashlib.sha256).hexdigest()

    def read_message(self):
        line = self._read_line()
        if line.startswith(b"{"):
            raise ConnectionError(f"clock closes the connection: {line.decode()}")
        mac, body = line.split(b" ", 1)
        if not hmac.compare_digest(mac.decode(), self._mac("S", self.received, body)):
            raise ConnectionError("invalid mac")
        self.received += 1
        message = json.loads(body)
        if message["type"] == "state":
            self.states.append(message["state"])
        return message

    def request(self, cmd, args=None):
        request_id = self.next_id
        self.next_id += 1
        body = json.dumps({"id": request_id, "cmd": cmd, "args": args or {}}).encode()
        self.socket.sendall(self._mac("C", self.sent, body).encode() + b" " + body + b"\n")
        self.sent += 1
        while True:
            message = self.read_message()
            if message["type"] == "response" and message["id"] == request_id:
                return message


def watch(connect):
    wait = 1
    while True:
        try:
            client = connect()
            print("connected", file=sys.stderr)
            wait = 1
            while True:
                client.request("ping")
                end = time.monotonic() + PING_SECONDS
                while True:
                    for state in client.states:
                        print(json.dumps(state), flush=True)
                    client.states.clear()
                    left = end - time.monotonic()
                    if left <= 0:
                        break
                    client.socket.settimeout(left)
                    try:
                        client.read_message()
                    except socket.timeout:
                        pass
                    finally:
                        client.socket.settimeout(ANSWER_SECONDS)
        except OSError as error:
            if isinstance(error, PermissionError):
                raise
            print(f"{error}, again in {wait} s", file=sys.stderr)
            time.sleep(wait)
            wait = min(wait * 2, 30)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("host")
    parser.add_argument("action", choices=["state", "watch", "send"])
    parser.add_argument("cmd", nargs="?")
    parser.add_argument("args", nargs="?", default="{}")
    parser.add_argument("--port", type=int, default=5577)
    options = parser.parse_args()
    if "RGBCLOCK_PASSWORD" not in os.environ:
        parser.error("RGBCLOCK_PASSWORD is not set")
    if options.action == "send" and not options.cmd:
        parser.error("send needs a command")

    # Unique, because the clock closes the previous connection with the same id
    client_id = "python-" + secrets.token_hex(4)

    def connect():
        return RemoteClient(options.host, options.port, os.environ["RGBCLOCK_PASSWORD"], client_id)

    if options.action == "watch":
        try:
            watch(connect)
        except KeyboardInterrupt:
            return 0
    client = connect()
    if options.action == "state":
        response = client.request("state.get")
    else:
        response = client.request(options.cmd, json.loads(options.args))
    print(json.dumps(response, indent=2, ensure_ascii=False))
    return 0 if response["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
