/*
 * RemoteServer.h
 *
 * TCP server for the remote control. The protocol is described in REMOTE_PROTOCOL.md.
 *
 * One thread serves all connections and never waits for one of them. The wifi can disappear at each moment, without
 * any message: a connection that remains silent is closed, and the app connects again.
 */

#ifndef REMOTESERVER_H_
#define REMOTESERVER_H_
#include <atomic>
#include <chrono>
#include <list>
#include <stdint.h>
#include <string>
#include <thread>

namespace App {

class RemoteControl;

struct RemoteServerTimes
{
	int mTickMs = 500;             // Between two checks of the state
	int mAuthenticateMs = 10000;   // Maximum time to log in
	int mSilenceMs = 30000;        // Without any message of the app
	int mBindRetryMs = 10000;
};

const size_t REMOTE_MIN_PASSWORD_LENGTH = 12;

class RemoteServer {
public:
	// Does not start when the password is too short. Port 0: any free port (tests)
	RemoteServer(RemoteControl& control, int port, const std::string& password, const RemoteServerTimes& times = RemoteServerTimes());
	~RemoteServer();
	RemoteServer(const RemoteServer& source) = delete;

	int port() const; // 0 as long as it does not listen

private:
	using Clock = std::chrono::steady_clock;

	struct Client
	{
		int mSocket = -1;
		std::string mAddress;
		std::string mClientId;
		std::string mNonce;
		std::string mSessionKey; // Empty: not logged in
		uint64_t mReceived = 0;
		uint64_t mSent = 0;
		std::string mInput;
		std::string mOutput;
		std::string mLastState;
		Clock::time_point mConnected;
		Clock::time_point mLastMessage;
		bool mClosing = false; // Close as soon as mOutput is sent
		bool mClosed = false;
	};

	void serverThread();
	void serve();
	bool listen();
	void acceptClients();
	void receive(Client& client);
	void processLine(Client& client, const std::string& line);
	void authenticate(Client& client, const std::string& line);
	void sendSecured(Client& client, const std::string& json);
	void sendState();
	void fail(Client& client, const std::string& code);
	void flush(Client& client);
	void checkTimeouts();
	void removeClosed();

	RemoteControl& mControl;
	const int mWantedPort;
	const std::string mPassword;
	const RemoteServerTimes mTimes;
	std::atomic_int mPort;
	int mListenSocket;
	std::list<Client> mClients;
	std::atomic_bool mRunning;
	std::thread mThread;
};

} /* namespace App */

#endif /* REMOTESERVER_H_ */
