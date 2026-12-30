/*
 * RemoteTest.cpp
 *
 * The remote control: signatures, commands and the TCP server
 */

#include "gtest/gtest.h"
#include "AlarmManager.h"
#include "Config.h"
#include "RemoteControl.h"
#include "RemoteServer.h"
#include "UnitRegistry.h"
#include "lib/ClockDisplay.h"
#include "lib/I2C.h"
#include "lib/Light.h"
#include "lib/Radio.h"
#include "lib/DABReceiver.h"
#include "lib/JsonText.h"
#include "lib/Sha256.h"
#include "lib/WatchDogIf.h"

#include <json/json.h>
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace
{
const std::string PASSWORD = "correct-horse-battery";
const std::string ALARM_FILE = "alarms-remote.xml";

Json::Value parse(const std::string& text)
{
	Json::Value result;
	EXPECT_TRUE(Hardware::parseJsonObject(text, result)) << text;
	return result;
}

void sleepMs(int milliseconds)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

class WatchDogStub: public Hardware::WatchDogIf
{
public:
	void promiseWatchdog(Hardware::WatchdogFeederIf*, int) {}
	void removePromise(Hardware::WatchdogFeederIf*) {}
	void signalWatchdog(Hardware::WatchdogFeederIf*) {}
};

class SystemClockStub: public Hardware::SystemClockIf
{
public:
	Hardware::LocalTime localTime() { return Hardware::LocalTime(); }
};

class UnitStub: public App::RemoteUnitIf
{
public:
	UnitStub(): mStatus() { mStatus.mVolume = 30; mStatus.mHasLight = true; mStatus.mBrightness = 40; }
	std::string name() { return "unit1"; }
	App::UnitStatus status() { return mStatus; }
	void radioPower(bool on) { mStatus.mRadioOn = on; }
	void radioVolume(int volume) { mStatus.mVolume = volume; }
	bool lightPower(bool on) { mStatus.mLightOn = on; return mStatus.mHasLight; }
	bool lightBrightness(int percent) { mStatus.mBrightness = percent; return mStatus.mHasLight; }
	App::UnitStatus mStatus;
};

class Remote: public ::testing::Test
{
protected:
	Remote():
		mFileRemoved(std::remove(ALARM_FILE.c_str())),
		mManager(ALARM_FILE, {"unit1", "unit2"}, mWatchdog, mClock),
		mControl(mManager, mRegistry, "test")
	{
		mRegistry.add(&mUnit);
	}
	~Remote() { std::remove(ALARM_FILE.c_str()); }

	Json::Value send(const std::string& cmd, const std::string& args = "{}")
	{
		return parse(mControl.handleRequest(R"({"id":7,"cmd":")" + cmd + R"(","args":)" + args + "}"));
	}
	// Empty when the command succeeded
	std::string error(const std::string& cmd, const std::string& args = "{}")
	{
		const Json::Value response = send(cmd, args);
		EXPECT_EQ(7, response["id"].asInt());
		return response["ok"].asBool() ? "" : response["error"]["code"].asString();
	}
	Json::Value state() { return send("state.get")["result"]; }

	int mFileRemoved;
	WatchDogStub mWatchdog;
	SystemClockStub mClock;
	App::AlarmManager mManager;
	App::UnitRegistry mRegistry;
	App::RemoteControl mControl;
	UnitStub mUnit;
};

const std::string ALARM = R"({"id":"a-1","hour":7,"minute":5,"type":"weekly","days":["mon","sat"],"unit":"unit1","volume":25})";

// What the app must do
class TestClient
{
public:
	explicit TestClient(int port): mSocket(socket(AF_INET, SOCK_STREAM, 0))
	{
		timeval timeout = {3, 0};
		setsockopt(mSocket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
		sockaddr_in address = sockaddr_in();
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		address.sin_port = htons(port);
		EXPECT_EQ(0, connect(mSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)));
	}
	~TestClient() { close(mSocket); }

	// Empty: connection closed
	std::string readLine()
	{
		size_t end;
		while ((end = mInput.find('\n')) == std::string::npos)
		{
			char buffer[4096];
			const ssize_t size = recv(mSocket, buffer, sizeof(buffer), 0);
			mTimeout = size < 0 && (errno == EAGAIN);
			if (size <= 0) return "";
			mInput.append(buffer, size);
		}
		const std::string line = mInput.substr(0, end);
		mInput.erase(0, end + 1);
		return line;
	}
	void write(const std::string& data) { ::send(mSocket, data.data(), data.size(), MSG_NOSIGNAL); }

	Json::Value login(const std::string& password, const std::string& clientId = "phone")
	{
		const Json::Value hello = parse(readLine());
		const std::string both = ":" + hello["nonce"].asString() + ":0123456789abcdef0123456789abcdef:" + clientId;
		mKey = Hardware::hmacSha256(password, "session" + both);
		Json::Value login;
		login["type"] = "login";
		login["clientId"] = clientId;
		login["nonce"] = "0123456789abcdef0123456789abcdef";
		login["mac"] = Hardware::toHex(Hardware::hmacSha256(password, "client" + both));
		write(Hardware::jsonToText(login) + "\n");
		const Json::Value welcome = parse(readLine());
		if (welcome["type"].asString() == "welcome")
		{
			EXPECT_EQ(Hardware::toHex(Hardware::hmacSha256(password, "server" + both)), welcome["mac"].asString());
		}
		return welcome;
	}
	std::string sign(char direction, int number, const std::string& json)
	{
		return Hardware::toHex(Hardware::hmacSha256(mKey, direction + std::to_string(number) + ":" + json)) + " " + json;
	}
	std::string request(const std::string& cmd, const std::string& args = "{}")
	{
		return sign('C', mSent++, R"({"id":1,"cmd":")" + cmd + R"(","args":)" + args + "}") + "\n";
	}
	// Null: connection closed
	Json::Value readMessage(const std::string& type)
	{
		while (true)
		{
			const std::string line = readLine();
			if (line.empty()) return Json::Value();
			if (line[0] == '{') return parse(line); // Error
			const std::string json = line.substr(65);
			EXPECT_EQ(sign('S', mReceived++, json), line);
			const Json::Value message = parse(json);
			if (message["type"].asString() == type) return message;
		}
	}
	bool closed() { while (!readLine().empty()) {} return !mTimeout; }

	int mSocket;
	std::string mInput;
	std::string mKey;
	int mSent = 0;
	int mReceived = 0;
	bool mTimeout = false;
};

class RemoteTcp: public Remote
{
protected:
	RemoteTcp(): mServer(mControl, 0, PASSWORD, times())
	{
		for (int i = 0; (i < 100) && (mServer.port() == 0); ++i) sleepMs(20);
	}
	static App::RemoteServerTimes times()
	{
		App::RemoteServerTimes result;
		result.mTickMs = 50;
		result.mAuthenticateMs = 500;
		result.mSilenceMs = 1000;
		return result;
	}
	App::RemoteServer mServer;
};
}

// FIPS 180-4 and RFC 4231
TEST(Sha256, KnownResults)
{
	EXPECT_EQ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", Hardware::toHex(Hardware::sha256("")));
	EXPECT_EQ("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", Hardware::toHex(Hardware::sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")));
	EXPECT_EQ("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", Hardware::toHex(Hardware::sha256(std::string(1000000, 'a'))));
	EXPECT_EQ("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", Hardware::toHex(Hardware::hmacSha256("Jefe", "what do ya want for nothing?")));
	EXPECT_EQ("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", Hardware::toHex(Hardware::hmacSha256(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First")));
}

// The same example as in REMOTE_PROTOCOL.md
TEST(Sha256, ProtocolExample)
{
	const std::string both = ":000102030405060708090a0b0c0d0e0f:f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff:phone-1";
	EXPECT_EQ("dd7111f78d1000c6045962a181c0467204f5b1f9419a1165ddb188e837f81165", Hardware::toHex(Hardware::hmacSha256(PASSWORD, "client" + both)));
	EXPECT_EQ("dde0f1a6e8824f7372b0e15ed52c0f80b2d8632d44fb181a0c76971f3f019d9a", Hardware::toHex(Hardware::hmacSha256(PASSWORD, "server" + both)));
	const std::string session = Hardware::hmacSha256(PASSWORD, "session" + both);
	EXPECT_EQ("cec568661afab1dfdd74eb6a927bce8804372fe71e5d636adbb406b0b25448d3", Hardware::toHex(session));
	EXPECT_EQ("4c2a745c5b7f4f3232c75fa9baf5244f7a0d2ee676de1b3b4d9dc726d82dfe4d", Hardware::toHex(Hardware::hmacSha256(session, "C0:{\"id\":1,\"cmd\":\"ping\"}")));
}

TEST_F(Remote, AlarmLifeCycle)
{
	EXPECT_EQ("", error("alarm.add", ALARM));
	EXPECT_EQ("", error("alarm.add", ALARM)); // The response was lost: sent again
	ASSERT_EQ(1u, state()["alarms"].size());
	const Json::Value expected = parse(R"({"id":"a-1","enabled":true,"unit":"unit1","hour":7,"minute":5,"type":"weekly","days":["mon","sat"],"volume":25})");
	EXPECT_EQ(expected, state()["alarms"][0]);

	EXPECT_EQ("", error("alarm.update", R"({"id":"a-1","enabled":false,"type":"once_loud"})"));
	{
		// Must survive a restart, with the same id
		App::AlarmManager restarted(ALARM_FILE, {"unit1"}, mWatchdog, mClock);
		bool editing = true;
		const App::AlarmList alarms = restarted.alarms(editing);
		EXPECT_FALSE(editing);
		ASSERT_EQ(1u, alarms.size());
		EXPECT_EQ("a-1", alarms[0].mId);
		EXPECT_FALSE(alarms[0].mEnabled);
		EXPECT_EQ(App::AlarmType::OnTimeLoud, alarms[0].mAlarmType);
		EXPECT_EQ(0b1000010u, alarms[0].mDays.to_ulong());
		EXPECT_EQ(5, alarms[0].mMinutes);
	}

	EXPECT_EQ("", error("alarm.delete", R"({"id":"a-1"})"));
	EXPECT_EQ("", error("alarm.delete", R"({"id":"a-1"})"));
	EXPECT_EQ(0u, state()["alarms"].size());
	EXPECT_EQ("not_found", error("alarm.update", R"({"id":"a-1","enabled":true})"));
}

TEST_F(Remote, WrongValuesChangeNothing)
{
	ASSERT_EQ("", error("alarm.add", ALARM));
	const Json::Value before = state();
	const std::vector<std::string> wrongFields = {
		R"("hour":24)", R"("hour":-1)", R"("hour":"7")", R"("hour":1.5)", R"("hour":1e300)", R"("hour":18446744073709551615)", R"("minute":60)",
		R"("volume":0)", R"("volume":100)", R"("type":"D")", R"("days":"mon")", R"("days":["mon",3])", R"("unit":null)"
	};
	for (const std::string& field : wrongFields)
	{
		EXPECT_EQ("invalid_argument", error("alarm.update", R"({"id":"a-1","enabled":false,)" + field + "}")) << field;
	}
	EXPECT_EQ("invalid_argument", error("alarm.update", R"({"id":"a-1","hour":8,"enabled":1})"));
	EXPECT_EQ("unknown_unit", error("alarm.update", R"({"id":"a-1","unit":"kitchen"})"));
	EXPECT_EQ("invalid_argument", error("alarm.add", R"({"id":"a-2","hour":7,"minute":5})"));
	EXPECT_EQ("invalid_argument", error("alarm.add", R"({"id":"<a>","hour":7,"minute":5,"type":"weekly"})"));
	EXPECT_EQ("unknown_command", error("reboot"));
	for (const std::string& text : std::vector<std::string>{"", "[]", "3", "{\"cmd\":", "{\"cmd\":5}", "{}", "{\"cmd\":\"ping\",\"args\":[]}", "{\"cmd\":\"ping\"} x", "{\"a\":" + std::string(5000, '[')})
	{
		EXPECT_FALSE(parse(mControl.handleRequest(text))["ok"].asBool()) << text;
	}
	EXPECT_EQ(before, state());
}

TEST_F(Remote, MaximumNumberOfAlarms)
{
	Json::Value alarm = parse(ALARM);
	for (int i = 0; i < 50; ++i)
	{
		alarm["id"] = "n" + std::to_string(i);
		ASSERT_EQ("", error("alarm.add", Hardware::jsonToText(alarm)));
	}
	EXPECT_EQ("", error("alarm.add", Hardware::jsonToText(alarm)));
	EXPECT_EQ("too_many_alarms", error("alarm.add", ALARM));
}

// While somebody uses the keys of a clock, that list may not be changed
TEST_F(Remote, BusyWhileAClockIsEditing)
{
	ASSERT_EQ("", error("alarm.add", ALARM));
	App::AlarmList* editList = mManager.editAlarms("unit1");
	ASSERT_NE(nullptr, editList);
	editList->push_back(App::Alarm());

	EXPECT_TRUE(state()["alarmsLocked"].asBool());
	EXPECT_EQ(1u, state()["alarms"].size());
	EXPECT_EQ("busy", error("alarm.delete", R"({"id":"a-1"})"));

	mManager.saveAlarms("unit1");
	EXPECT_FALSE(state()["alarmsLocked"].asBool());
	ASSERT_EQ(2u, state()["alarms"].size());
	EXPECT_NE("", state()["alarms"][1]["id"].asString()); // Made on the clock: also has an id
}

TEST_F(Remote, SaveFailureChangesNothing)
{
	App::AlarmManager manager("does-not-exist/alarms.xml", {"unit1"}, mWatchdog, mClock);
	App::RemoteControl control(manager, mRegistry, "test");
	const Json::Value response = parse(control.handleRequest(R"({"cmd":"alarm.add","args":)" + ALARM + "}"));
	EXPECT_EQ("save_failed", response["error"]["code"].asString());
	bool editing;
	EXPECT_EQ(0u, manager.alarms(editing).size());
}

TEST(RemoteAlarms, OldFileGetsPermanentIds)
{
	const std::string file = "alarms-remote-old.xml";
	std::ofstream(file) << "<alarms><alarm><unit></unit><hour>6</hour></alarm><alarm><hour>7</hour></alarm></alarms>";
	WatchDogStub watchdog;
	SystemClockStub clock;
	std::vector<std::string> ids[2];
	for (auto& run : ids)
	{
		App::AlarmManager manager(file, {"unit1"}, watchdog, clock);
		bool editing;
		for (const auto& alarm : manager.alarms(editing)) run.push_back(alarm.mId);
	}
	ASSERT_EQ(2u, ids[0].size());
	EXPECT_EQ(32u, ids[0][0].size());
	EXPECT_NE(ids[0][0], ids[0][1]);
	EXPECT_EQ(ids[0], ids[1]);
	std::remove(file.c_str());
}

TEST_F(Remote, RadioAndLight)
{
	EXPECT_EQ("", error("radio.set", R"({"unit":"unit1","on":true,"volume":12})"));
	EXPECT_EQ("", error("light.set", R"({"unit":"unit1","on":true,"brightness":80})"));
	const Json::Value unit = state()["units"][0];
	EXPECT_TRUE(unit["radio"]["on"].asBool());
	EXPECT_EQ(12, unit["radio"]["volume"].asInt());
	EXPECT_TRUE(unit["light"]["on"].asBool());
	EXPECT_EQ(80, unit["light"]["brightness"].asInt());

	EXPECT_EQ("unit_not_connected", error("radio.set", R"({"unit":"unit2","on":true})"));
	EXPECT_FALSE(state()["units"][1]["connected"].asBool());
	EXPECT_TRUE(state()["units"][1]["radio"].isNull());

	mUnit.mStatus.mClockState = App::ClockState::clkAlarm;
	EXPECT_EQ("ringing", state()["units"][0]["alarmState"].asString());
	EXPECT_EQ("alarm_active", error("radio.set", R"({"unit":"unit1","on":false})"));
	EXPECT_EQ("", error("radio.set", R"({"unit":"unit1","volume":20})"));

	mUnit.mStatus.mHasLight = false;
	EXPECT_EQ("no_light", error("light.set", R"({"unit":"unit1","on":true})"));
	EXPECT_TRUE(state()["units"][0]["light"].isNull());
}

TEST(RemoteConfig, Settings)
{
	const std::string file = "settings-remote.xml";
	std::ofstream(file) << "<settings></settings>";
	EXPECT_EQ(5577, App::Config(file).systemConfig().mRemotePort);
	EXPECT_EQ("", App::Config(file).systemConfig().mRemotePassword);

	std::ofstream(file) << "<settings><remote_port>6000</remote_port><remote_password>secret</remote_password></settings>";
	EXPECT_EQ(6000, App::Config(file).systemConfig().mRemotePort);
	EXPECT_EQ("secret", App::Config(file).systemConfig().mRemotePassword);

	// A mistake may not stop the clock
	std::ofstream(file) << "<settings><remote_port>abc</remote_port><remote_password></remote_password></settings>";
	EXPECT_TRUE(App::Config(file).errorFree());
	EXPECT_EQ(5577, App::Config(file).systemConfig().mRemotePort);
	std::remove(file.c_str());
}

TEST_F(RemoteTcp, LoginStateAndCommand)
{
	TestClient client(mServer.port());
	ASSERT_EQ("welcome", client.login(PASSWORD)["type"].asString());
	EXPECT_FALSE(client.readMessage("state")["state"]["units"][0]["radio"]["on"].asBool());

	client.write(client.request("radio.set", R"({"unit":"unit1","on":true})"));
	EXPECT_TRUE(client.readMessage("response")["ok"].asBool());
	// Without asking
	EXPECT_TRUE(client.readMessage("state")["state"]["units"][0]["radio"]["on"].asBool());

	// Received in pieces, and two at once
	const std::string ping = client.request("ping");
	client.write(ping.substr(0, 40));
	sleepMs(100);
	client.write(ping.substr(40) + client.request("ping"));
	EXPECT_TRUE(client.readMessage("response")["ok"].asBool());
	EXPECT_TRUE(client.readMessage("response")["ok"].asBool());
}

TEST_F(RemoteTcp, WrongLogin)
{
	TestClient client(mServer.port());
	EXPECT_EQ("wrong_password", client.login("correct-horse-batterx")["code"].asString());
	EXPECT_TRUE(client.closed());

	TestClient garbage(mServer.port());
	garbage.readLine();
	garbage.write("GET / HTTP/1.1\r\n\r\n");
	EXPECT_EQ("invalid_login", parse(garbage.readLine())["code"].asString());
	EXPECT_TRUE(garbage.closed());

	TestClient tooLong(mServer.port());
	tooLong.readLine();
	tooLong.write(std::string(2000, 'x'));
	EXPECT_EQ("line_too_long", parse(tooLong.readLine())["code"].asString());
}

TEST_F(RemoteTcp, ChangedOrRepeatedMessage)
{
	{
		TestClient client(mServer.port());
		client.login(PASSWORD);
		std::string message = client.request("radio.set", R"({"unit":"unit1","on":true})");
		message[message.size() - 5] = 'X';
		client.write(message);
		EXPECT_EQ("invalid_mac", client.readMessage("response")["code"].asString());
		EXPECT_FALSE(mUnit.mStatus.mRadioOn);
	}
	TestClient client(mServer.port());
	client.login(PASSWORD);
	const std::string message = client.request("ping");
	client.write(message);
	EXPECT_TRUE(client.readMessage("response")["ok"].asBool());
	client.write(message);
	EXPECT_EQ("invalid_mac", client.readMessage("response")["code"].asString());
	EXPECT_TRUE(client.closed());
}

TEST_F(RemoteTcp, SilentConnectionsAreClosed)
{
	TestClient silent(mServer.port());
	TestClient noLogin(mServer.port());
	TestClient active(mServer.port());
	silent.login(PASSWORD, "silent");
	active.login(PASSWORD, "active");
	for (int i = 0; i < 6; ++i)
	{
		sleepMs(250);
		active.write(active.request("ping"));
		EXPECT_TRUE(active.readMessage("response")["ok"].asBool());
	}
	EXPECT_TRUE(silent.closed());
	EXPECT_TRUE(noLogin.closed());
}

// The phone lost its wifi and connects again, while the old connection still exists
TEST_F(RemoteTcp, NewConnectionReplacesPrevious)
{
	TestClient before(mServer.port());
	before.login(PASSWORD, "phone");
	TestClient otherPhone(mServer.port());
	otherPhone.login(PASSWORD, "other");
	TestClient after(mServer.port());
	after.login(PASSWORD, "phone");
	EXPECT_TRUE(before.closed());
	for (TestClient* client : {&otherPhone, &after})
	{
		client->write(client->request("ping"));
		EXPECT_TRUE(client->readMessage("response")["ok"].asBool());
	}
}

// Connections that do not log in may not keep the phone out
TEST_F(RemoteTcp, ManyConnections)
{
	std::list<TestClient> idle;
	for (int i = 0; i < 20; ++i) idle.emplace_back(mServer.port());
	TestClient client(mServer.port());
	EXPECT_EQ("welcome", client.login(PASSWORD)["type"].asString());
}

TEST_F(RemoteTcp, NoPasswordNoServer)
{
	App::RemoteServer empty(mControl, 0, "");
	App::RemoteServer tooShort(mControl, 0, "12345678901");
	sleepMs(200);
	EXPECT_EQ(0, empty.port());
	EXPECT_EQ(0, tooShort.port());
}

#ifdef HOSTBUILD
TEST(RemoteHardware, RadioVolume)
{
	Hardware::I2C i2c;
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	Hardware::Radio radio(i2c, 1, receiver);
	radio.pwrOn();
	EXPECT_EQ(30, radio.info().mVolume); // First time after the start: not silent
	radio.volume(45);
	EXPECT_EQ(45, radio.info().mVolume);
	radio.pwrOff();
	radio.volume(200);
	EXPECT_EQ(99, radio.info().mVolume);
	radio.volume(12); // For the next time
	EXPECT_EQ(Hardware::RadioState::PwrOff, radio.info().mState);
	radio.pwrOn();
	EXPECT_EQ(12, radio.info().mVolume);
}

TEST(RemoteHardware, LightBrightness)
{
	Hardware::I2C i2c;
	Hardware::Light light(i2c, 1);
	light.brightness(60); // Off: for the next time
	EXPECT_FALSE(light.isOn());
	EXPECT_EQ(60, light.brightness());
	light.pwrOn();
	light.brightness(35); // While it is going up
	sleepMs(200);
	EXPECT_TRUE(light.isOn());
	EXPECT_NEAR(35, light.brightness(), 1);
}

// The light did remain on in this case, and could not be switched off anymore
TEST(RemoteHardware, LightOnWhileGoingOff)
{
	Hardware::I2C i2c;
	Hardware::Light light(i2c, 1);
	light.brightness(100);
	light.pwrOn();
	light.brightness(100);
	light.pwrOff();
	sleepMs(20);
	EXPECT_FALSE(light.isOn());
	light.pwrOn();
	EXPECT_TRUE(light.isOn());
	light.pwrOff();
	EXPECT_FALSE(light.isOn());
	sleepMs(3000);
	EXPECT_FALSE(light.isOn());
}
#endif
