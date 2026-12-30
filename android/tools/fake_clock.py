#!/usr/bin/env python3
"""Pretends to be an RgbClock, to try the app without a clock. See rgbclock/REMOTE_PROTOCOL.md.

  py fake_clock.py                 (listens on 127.0.0.1:5577, password simulator-password)
  py fake_clock.py --host 0.0.0.0  (also for a real phone on the wifi)

The Android emulator reaches this pc on 10.0.2.2.
Type a command, or send it to port 5578: ring, normal, lock, unlock, freeze, unfreeze, drop, show
"""
import argparse
import datetime
import hashlib
import hmac
import json
import secrets
import socket
import socketserver
import sys
import threading
import time

lock = threading.RLock()
connections = set()
frozen = False
state = {
    "alarmsLocked": False,
    "alarms": [
        {"id": "a1", "enabled": True, "unit": "", "hour": 6, "minute": 59, "type": "weekly",
         "days": ["mon", "tue", "wed", "thu", "fri"], "volume": 50},
        {"id": "a2", "enabled": False, "unit": "Koen", "hour": 9, "minute": 30, "type": "weekly",
         "days": ["sat", "sun"], "volume": 0},
        {"id": "a3", "enabled": True, "unit": "Unit1", "hour": 13, "minute": 15, "type": "once_loud",
         "days": [], "volume": 70},
    ],
    "units": [
        {"name": "Koen", "connected": True, "alarmState": "normal", "nextAlarm": "06:59",
         "radio": {"on": True, "volume": 20, "station": "StuBru", "text": "Artiest - Titel", "signal": 80},
         "light": {"on": False, "brightness": 37}},
        {"name": "Unit1", "connected": True, "alarmState": "normal", "nextAlarm": "06:59",
         "radio": {"on": False, "volume": 35, "station": "", "text": "", "signal": 0}, "light": None},
        {"name": "Zolder", "connected": False, "alarmState": "normal", "nextAlarm": None, "radio": None, "light": None},
    ],
}


class Refused(Exception):
    pass


def execute(cmd, args):
    if cmd == "ping":
        return {"time": datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S"), "version": "fake"}
    if cmd == "state.get":
        return state
    alarms = state["alarms"]
    if cmd.startswith("alarm.") and cmd not in ("alarm.stop", "alarm.snooze"):
        if state["alarmsLocked"]:
            raise Refused("busy", "The alarms are being edited on a clock")
        found = next((a for a in alarms if a["id"] == args["id"]), None)
        if "volume" in args and not 1 <= args["volume"] <= 99:
            raise Refused("invalid_argument", "'volume' must be an integer from 1 to 99")
        if cmd == "alarm.add":
            new = {"enabled": True, "unit": "", "days": [], "volume": 40, **args}
            if found:
                found.update(new)
            else:
                alarms.append(new)
        elif cmd == "alarm.update":
            if not found:
                raise Refused("not_found", "This alarm does not exist anymore")
            found.update(args)
        elif cmd == "alarm.delete" and found:
            alarms.remove(found)
    elif cmd in ("alarm.stop", "alarm.snooze"):
        # Like the clock: only works after some seconds
        threading.Timer(2, set_alarm, ["normal" if cmd == "alarm.stop" else "snooze"]).start()
    elif cmd in ("radio.set", "light.set"):
        unit = next((u for u in state["units"] if u["name"] == args["unit"]), None)
        device = unit and unit[cmd.split(".")[0]]
        if not device:
            raise Refused("unit_not_connected", "Unit is not connected")
        if cmd == "radio.set" and "on" in args:
            if unit["alarmState"] != "normal":
                raise Refused("alarm_active", "Use alarm.stop or alarm.snooze during an alarm")
            device.update(station="StuBru" if args["on"] else "", text="Artiest - Titel" if args["on"] else "",
                          signal=80 if args["on"] else 0)
        device.update({k: v for k, v in args.items() if k != "unit"})
    else:
        raise Refused("unknown_command", cmd)
    return {}


def set_alarm(alarm_state):
    with lock:
        for unit in state["units"]:
            if unit["connected"]:
                unit["alarmState"] = alarm_state
    broadcast()


def broadcast():
    for connection in list(connections):
        connection.send_state()


class Connection(socketserver.StreamRequestHandler):
    def mac(self, direction, number, body):
        return hmac.new(self.session, f"{direction}{number}:".encode() + body, hashlib.sha256).hexdigest()

    def plain(self, message):
        self.wfile.write(json.dumps(message).encode() + b"\n")

    def send(self, message):
        body = json.dumps(message).encode()
        with lock:
            self.wfile.write(self.mac("S", self.sent, body).encode() + b" " + body + b"\n")
            self.sent += 1

    def send_state(self):
        try:
            self.send({"type": "state", "state": state})
        except OSError:
            connections.discard(self)

    def handle(self):
        while frozen:
            time.sleep(0.1)
        self.sent = received = 0
        nonce = secrets.token_hex(16)
        self.plain({"type": "hello", "protocol": 1, "nonce": nonce})
        login = json.loads(self.rfile.readline())
        both = f":{nonce}:{login['nonce']}:{login['clientId']}".encode()
        key = options.password.encode()
        if login["mac"] != hmac.new(key, b"client" + both, hashlib.sha256).hexdigest():
            print("wrong password", flush=True)
            return self.plain({"type": "error", "code": "wrong_password"})
        self.plain({"type": "welcome", "mac": hmac.new(key, b"server" + both, hashlib.sha256).hexdigest()})
        self.session = hmac.new(key, b"session" + both, hashlib.sha256).digest()
        print("connected", login["clientId"], flush=True)
        connections.add(self)
        try:
            self.send_state()
            for line in self.rfile:
                while frozen:
                    time.sleep(0.1)
                mac, body = line.rstrip(b"\n").split(b" ", 1)
                if mac.decode() != self.mac("C", received, body):
                    return self.plain({"type": "error", "code": "invalid_mac"})
                received += 1
                request = json.loads(body)
                if request["cmd"] != "ping":
                    print(body.decode(), flush=True)
                response = {"type": "response", "id": request["id"], "ok": True}
                with lock:
                    try:
                        response["result"] = execute(request["cmd"], request.get("args", {}))
                    except Refused as error:
                        response.update(ok=False, error=dict(zip(("code", "message"), error.args)))
                self.send(response)
                if request["cmd"] not in ("ping", "state.get"):
                    broadcast()
        except OSError:
            pass
        finally:
            connections.discard(self)
            print("disconnected", flush=True)


def control(command):
    global frozen
    if command == "ring":
        set_alarm("ringing")
    elif command == "normal":
        set_alarm("normal")
    elif command in ("lock", "unlock"):
        state["alarmsLocked"] = command == "lock"
        broadcast()
    elif command in ("freeze", "unfreeze"):
        frozen = command == "freeze"
    elif command == "drop":
        for connection in list(connections):
            connection.connection.shutdown(socket.SHUT_RDWR)
    elif command == "show":
        print(json.dumps(state, indent=1), flush=True)


class ControlHandler(socketserver.StreamRequestHandler):
    def handle(self):
        for line in self.rfile:
            control(line.decode().strip())


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = sys.platform != "win32"
    daemon_threads = True


parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--host", default="127.0.0.1")
parser.add_argument("--port", type=int, default=5577)
parser.add_argument("--password", default="simulator-password")
options = parser.parse_args()

clock = Server((options.host, options.port), Connection)
threading.Thread(target=Server(("127.0.0.1", 5578), ControlHandler).serve_forever, daemon=True).start()
threading.Thread(target=lambda: [control(line.strip()) for line in sys.stdin], daemon=True).start()
print(f"Fake clock on {options.host}:{options.port}, password {options.password}", flush=True)
try:
    clock.serve_forever()
except KeyboardInterrupt:
    pass
