/*
 * RemoteServer.cpp
 */

#include "RemoteServer.h"
#include "RemoteControl.h"
#include "lib/JsonText.h"
#include "lib/Sha256.h"

#include <json/json.h>
#include <glog/logging.h>
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace
{
const int PROTOCOL_VERSION = 1;
const size_t MAX_CLIENTS = 8;
const size_t MAX_LINE = 16 * 1024;
const size_t MAX_LINE_BEFORE_LOGIN = 512;
const size_t MAX_OUTPUT = 256 * 1024;
const size_t MAC_LENGTH = 64;
const size_t NONCE_BYTES = 16;

// Empty when there is no randomness
std::string createNonce()
{
	std::string bytes(NONCE_BYTES, '\0');
	std::ifstream random("/dev/urandom", std::ios::binary);
	return random.read(&bytes[0], bytes.size()) ? Hardware::toHex(bytes) : "";
}

bool isIdentifier(const std::string& text, size_t minLength, size_t maxLength)
{
	return (text.size() >= minLength) && (text.size() <= maxLength) && std::all_of(text.begin(), text.end(), [](char c)
	{
		return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '-');
	});
}

std::string stringField(const Json::Value& json, const char* name)
{
	const Json::Value& value = json[name];
	return value.isString() ? value.asString() : "";
}

// The number and the direction prevent that a message is repeated, removed or sent back
std::string messageMac(const std::string& key, char direction, uint64_t number, const std::string& json)
{
	return Hardware::toHex(Hardware::hmacSha256(key, direction + std::to_string(number) + ":" + json));
}
}

namespace App {

RemoteServer::RemoteServer(RemoteControl& control, int port, const std::string& password, const RemoteServerTimes& times):
	mControl(control),
	mWantedPort(port),
	mPassword(password),
	mTimes(times),
	mPort(0),
	mListenSocket(-1),
	mClients(),
	mRunning(false),
	mThread()
{
	if (password.size() < REMOTE_MIN_PASSWORD_LENGTH)
	{
		LOG_IF(ERROR, !password.empty()) << "Remote control: remote_password needs at least " << REMOTE_MIN_PASSWORD_LENGTH << " characters";
		LOG(INFO) << "Remote control is disabled";
		return;
	}
	mRunning = true;
	mThread = std::thread(&RemoteServer::serverThread, this);
}

RemoteServer::~RemoteServer()
{
	mRunning = false;
	if (mThread.joinable())
	{
		mThread.join();
	}
	for (auto& client : mClients)
	{
		::close(client.mSocket);
	}
	if (mListenSocket >= 0)
	{
		::close(mListenSocket);
	}
}

int RemoteServer::port() const
{
	return mPort;
}

void RemoteServer::serverThread()
{
	pthread_setname_np(pthread_self(), "RemoteServer");
	while (mRunning)
	{
		// Whatever happens here, the alarm clock must continue
		try
		{
			serve();
		}
		catch (const std::exception& ex)
		{
			LOG(ERROR) << "Remote control: " << ex.what();
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
		catch (...)
		{
			LOG(ERROR) << "Remote control: unknown exception";
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
	}
}

void RemoteServer::serve()
{
	Clock::time_point nextListen = Clock::now();
	Clock::time_point nextState = Clock::now();
	while (mRunning)
	{
		if ((mListenSocket < 0) && (Clock::now() >= nextListen) && !listen())
		{
			nextListen = Clock::now() + std::chrono::milliseconds(mTimes.mBindRetryMs);
		}

		std::vector<pollfd> polls;
		std::vector<Client*> polledClients;
		for (auto& client : mClients)
		{
			const short events = (client.mClosing ? 0 : POLLIN) | (client.mOutput.empty() ? 0 : POLLOUT);
			polls.push_back(pollfd{client.mSocket, events, 0});
			polledClients.push_back(&client);
		}
		polls.push_back(pollfd{mListenSocket, POLLIN, 0}); // Ignored when negative

		poll(polls.data(), polls.size(), mTimes.mTickMs);

		for (size_t i = 0; i < polledClients.size(); ++i)
		{
			Client& client = *polledClients[i];
			if (polls[i].revents & POLLOUT) flush(client);
			if (polls[i].revents & POLLIN) receive(client);
			else if (polls[i].revents & (POLLERR | POLLHUP | POLLNVAL)) client.mClosed = true;
		}
		if (polls.back().revents) acceptClients();

		checkTimeouts();
		if (Clock::now() >= nextState)
		{
			sendState();
			nextState = Clock::now() + std::chrono::milliseconds(mTimes.mTickMs);
		}
		removeClosed();
	}
}

bool RemoteServer::listen()
{
	// CLOEXEC: the clock starts other programs (ntpq), these may not keep the port
	const int handle = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (handle < 0)
	{
		LOG(ERROR) << "Remote control, no socket: " << strerror(errno);
		return false;
	}
	const int on = 1;
	setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

	// All addresses: this also works when the wifi is not yet connected, or gets another address
	sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_ANY);
	address.sin_port = htons(mWantedPort);
	socklen_t length = sizeof(address);
	if ((bind(handle, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0)
		|| (::listen(handle, MAX_CLIENTS) < 0)
		|| (getsockname(handle, reinterpret_cast<sockaddr*>(&address), &length) < 0))
	{
		LOG(ERROR) << "Remote control, port " << mWantedPort << " not available: " << strerror(errno);
		::close(handle);
		return false;
	}
	mListenSocket = handle;
	mPort = ntohs(address.sin_port);
	LOG(INFO) << "Remote control listens on port " << mPort;
	return true;
}

void RemoteServer::acceptClients()
{
	sockaddr_in address;
	socklen_t length = sizeof(address);
	const int handle = accept4(mListenSocket, reinterpret_cast<sockaddr*>(&address), &length, SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (handle < 0)
	{
		if ((errno != EAGAIN) && (errno != EINTR) && (errno != ECONNABORTED))
		{
			LOG_EVERY_N(ERROR, 100) << "Remote control, accept: " << strerror(errno);
			std::this_thread::sleep_for(std::chrono::milliseconds(100)); // Do not use all CPU time
		}
		return;
	}

	if (mClients.size() >= MAX_CLIENTS)
	{
		// The oldest one that did not log in must leave
		auto victim = std::find_if(mClients.begin(), mClients.end(), [](const Client& client) { return client.mSessionKey.empty(); });
		if (victim == mClients.end())
		{
			LOG(WARNING) << "Remote control: too many connections";
			::close(handle);
			return;
		}
		::close(victim->mSocket);
		mClients.erase(victim);
	}

	const int on = 1;
	setsockopt(handle, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));

	Client client;
	client.mSocket = handle;
	client.mAddress = inet_ntoa(address.sin_addr);
	client.mNonce = createNonce();
	client.mConnected = client.mLastMessage = Clock::now();
	mClients.push_back(client);
	VLOG(1) << "Remote control: connection from " << client.mAddress;

	Client& added = mClients.back();
	if (added.mNonce.empty())
	{
		LOG(ERROR) << "Remote control: no random numbers available";
		added.mClosed = true;
		return;
	}
	Json::Value hello;
	hello["type"] = "hello";
	hello["protocol"] = PROTOCOL_VERSION;
	hello["nonce"] = added.mNonce;
	added.mOutput = Hardware::jsonToText(hello) + "\n";
	flush(added);
}

void RemoteServer::receive(Client& client)
{
	char buffer[4096];
	const ssize_t size = recv(client.mSocket, buffer, sizeof(buffer), 0);
	if (size <= 0)
	{
		if ((size == 0) || ((errno != EAGAIN) && (errno != EINTR)))
		{
			client.mClosed = true;
		}
		return;
	}
	client.mInput.append(buffer, size);

	size_t end;
	while (!client.mClosing && !client.mClosed && ((end = client.mInput.find('\n')) != std::string::npos))
	{
		const std::string line = client.mInput.substr(0, end);
		client.mInput.erase(0, end + 1);
		processLine(client, line);
	}
	if (!client.mClosing && client.mInput.size() > (client.mSessionKey.empty() ? MAX_LINE_BEFORE_LOGIN : MAX_LINE))
	{
		fail(client, "line_too_long");
	}
}

void RemoteServer::processLine(Client& client, const std::string& line)
{
	if (client.mSessionKey.empty())
	{
		authenticate(client, line);
		return;
	}

	if ((line.size() <= MAC_LENGTH) || (line[MAC_LENGTH] != ' '))
	{
		fail(client, "invalid_mac");
		return;
	}
	const std::string json = line.substr(MAC_LENGTH + 1);
	if (!Hardware::equalConstantTime(line.substr(0, MAC_LENGTH), messageMac(client.mSessionKey, 'C', client.mReceived, json)))
	{
		fail(client, "invalid_mac");
		return;
	}
	++client.mReceived;
	sendSecured(client, mControl.handleRequest(json));
	client.mLastMessage = Clock::now(); // After handling: a slow command may not count as silence
}

void RemoteServer::authenticate(Client& client, const std::string& line)
{
	Json::Value login;
	if (!Hardware::parseJsonObject(line, login))
	{
		fail(client, "invalid_login");
		return;
	}
	const std::string clientId = stringField(login, "clientId");
	const std::string clientNonce = stringField(login, "nonce");
	const std::string mac = stringField(login, "mac");
	if (!isIdentifier(clientId, 1, 64) || !isIdentifier(clientNonce, 32, 64))
	{
		fail(client, "invalid_login");
		return;
	}

	const std::string both = ":" + client.mNonce + ":" + clientNonce + ":" + clientId;
	if (!Hardware::equalConstantTime(mac, Hardware::toHex(Hardware::hmacSha256(mPassword, "client" + both))))
	{
		LOG(WARNING) << "Remote control: wrong password from " << client.mAddress;
		fail(client, "wrong_password");
		return;
	}

	// When the wifi failed, the previous connection of this phone still looks alive
	for (auto& other : mClients)
	{
		if (!other.mSessionKey.empty() && (other.mClientId == clientId))
		{
			other.mClosed = true;
		}
	}

	client.mClientId = clientId;
	client.mSessionKey = Hardware::hmacSha256(mPassword, "session" + both);
	client.mLastMessage = Clock::now();
	LOG(INFO) << "Remote control: " << clientId << " connected from " << client.mAddress;
	Json::Value welcome;
	welcome["type"] = "welcome";
	welcome["mac"] = Hardware::toHex(Hardware::hmacSha256(mPassword, "server" + both));
	client.mOutput += Hardware::jsonToText(welcome) + "\n";
	flush(client);
}

void RemoteServer::sendSecured(Client& client, const std::string& json)
{
	client.mOutput += messageMac(client.mSessionKey, 'S', client.mSent, json) + " " + json + "\n";
	++client.mSent;
	flush(client);
}

void RemoteServer::sendState()
{
	std::string state;
	for (auto& client : mClients)
	{
		// When the wifi is slow: skip states, only the last one is important
		if (client.mSessionKey.empty() || client.mClosing || client.mClosed || !client.mOutput.empty())
		{
			continue;
		}
		if (state.empty())
		{
			state = mControl.stateEvent();
		}
		if (client.mLastState != state)
		{
			client.mLastState = state;
			sendSecured(client, state);
		}
	}
}

void RemoteServer::fail(Client& client, const std::string& code)
{
	VLOG(1) << "Remote control: closing " << client.mAddress << ", " << code;
	Json::Value error;
	error["type"] = "error";
	error["code"] = code;
	client.mOutput += Hardware::jsonToText(error) + "\n";
	client.mClosing = true;
	flush(client);
}

void RemoteServer::flush(Client& client)
{
	while (!client.mOutput.empty() && !client.mClosed)
	{
		// NOSIGNAL: without this, a lost connection would stop the clock
		const ssize_t size = send(client.mSocket, client.mOutput.data(), client.mOutput.size(), MSG_NOSIGNAL);
		if (size > 0)
		{
			client.mOutput.erase(0, size);
		}
		else if ((errno == EAGAIN) || (errno == EWOULDBLOCK))
		{
			break;
		}
		else if (errno != EINTR)
		{
			client.mClosed = true;
		}
	}
	if (client.mOutput.size() > MAX_OUTPUT)
	{
		client.mClosed = true; // Does not read its responses
	}
	if (client.mClosing && client.mOutput.empty())
	{
		client.mClosed = true;
	}
}

void RemoteServer::checkTimeouts()
{
	const auto now = Clock::now();
	for (auto& client : mClients)
	{
		if (client.mSessionKey.empty())
		{
			client.mClosed = client.mClosed || (now - client.mConnected > std::chrono::milliseconds(mTimes.mAuthenticateMs));
		}
		else if (now - client.mLastMessage > std::chrono::milliseconds(mTimes.mSilenceMs))
		{
			LOG(INFO) << "Remote control: no messages from " << client.mClientId << ", connection closed";
			client.mClosed = true;
		}
	}
}

void RemoteServer::removeClosed()
{
	for (auto client = mClients.begin(); client != mClients.end();)
	{
		if (client->mClosed)
		{
			VLOG(1) << "Remote control: connection from " << client->mAddress << " closed";
			::close(client->mSocket);
			client = mClients.erase(client);
		}
		else
		{
			++client;
		}
	}
}

} /* namespace App */
