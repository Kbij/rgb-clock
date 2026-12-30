/*
 * UnitDetachTest.cpp
 *
 * A clock unit that is disturbed or disappears.
 * Needs the simulated I2C bus, so only available on the pc
 */
#ifdef HOSTBUILD

#include "gtest/gtest.h"
#include "lib/I2C.h"
#include "lib/RTC.h"
#include "lib/Keyboard.h"
#include "lib/MainboardControl.h"
#include "lib/DABReceiver.h"
#include "lib/SystemClock.h"
#include "AlarmClock.h"
#include "AlarmManager.h"
#include "Config.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace
{
const uint8_t KEYBOARD_ADDRESS = 0x5A;
const uint8_t ELECTRODE_CONFIG_REGISTER = 0x5E;

// Simulates the touch chip
class KeyboardBus: public Hardware::I2C
{
public:
	KeyboardBus(): mFail(false), mTouched(0), mElectrodeConfig(0x0C) {};
	bool readData(uint8_t address, uint8_t reg, uint8_t& byte, int retryCount)
	{
		byte = (address == KEYBOARD_ADDRESS && reg == ELECTRODE_CONFIG_REGISTER) ? mElectrodeConfig.load() : 0;
		return !mFail;
	}
	bool readData(uint8_t address, uint8_t reg, uint16_t& word, int retryCount)
	{
		word = mFail ? 0 : mTouched.load();
		return !mFail;
	}
	std::atomic_bool mFail;
	std::atomic<uint16_t> mTouched;
	std::atomic<uint8_t> mElectrodeConfig;
};

class KeyCounter: public Hardware::KeyboardObserverIf
{
public:
	KeyCounter(): mShort(0), mLong(0) {};
	void keyboardPressed(const Hardware::KeyboardInfo& keyboardInfo)
	{
		if (keyboardInfo.mKeyInfo[KEY_LEFT].mShortPressed) ++mShort;
		if (keyboardInfo.mKeyInfo[KEY_LEFT].mLongPress) ++mLong;
	}
	std::atomic_int mShort;
	std::atomic_int mLong;
};

void sleepMs(int milliseconds)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}
const int KEYBOARD_START_MS = 2300;
}

TEST(UnitDetach, ShortDisturbanceKeepsUnitAndKey)
{
	KeyCounter counter;
	KeyboardBus bus;
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::Keyboard keyboard(bus, KEYBOARD_ADDRESS, mainboard);
	keyboard.registerKeyboardObserver(&counter);
	sleepMs(KEYBOARD_START_MS);

	// One touch, with a disturbance in the middle
	bus.mTouched = 1;
	sleepMs(150);
	bus.mFail = true;
	sleepMs(1000);
	bus.mFail = false;
	sleepMs(100);
	EXPECT_EQ(0, counter.mShort); // Still touched
	bus.mTouched = 0;
	sleepMs(200);

	EXPECT_EQ(1, counter.mShort);
	EXPECT_EQ(0, counter.mLong);
	EXPECT_TRUE(keyboard.isAttached());
}

TEST(UnitDetach, LongFailureDetaches)
{
	KeyboardBus bus;
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::Keyboard keyboard(bus, KEYBOARD_ADDRESS, mainboard);
	sleepMs(KEYBOARD_START_MS);
	EXPECT_TRUE(keyboard.isAttached());
	bus.mFail = true;
	sleepMs(2500);
	EXPECT_FALSE(keyboard.isAttached());
}

// Shortly without power: reachable again, but all settings are lost
TEST(UnitDetach, ChipResetDetaches)
{
	KeyboardBus bus;
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::Keyboard keyboard(bus, KEYBOARD_ADDRESS, mainboard);
	sleepMs(KEYBOARD_START_MS);
	bus.mFail = true;
	bus.mElectrodeConfig = 0;
	sleepMs(300);
	bus.mFail = false;
	sleepMs(200);
	EXPECT_FALSE(keyboard.isAttached());
}

// The unit disappears with a ringing alarm; its alarm thread must be stopped
TEST(UnitDetach, RemoveUnitDuringAlarm)
{
	KeyboardBus bus;
	Hardware::RTC rtc(bus, 0x68);
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::SystemClock clock;
	App::AlarmManager alarmManager("alarms-detach.xml", {"unit1"}, mainboard, clock);
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	App::SystemConfig systemConfig;
	App::UnitConfig unitConfig;
	unitConfig.mName = "unit1";
	unitConfig.mKeyboard = KEYBOARD_ADDRESS;
	{
		App::AlarmClock unit(bus, rtc, receiver, systemConfig, alarmManager, mainboard, unitConfig);
		unit.alarmNotify(20, true);
	}
	sleepMs(1500); // Time enough for a remaining thread to use the deleted unit
}

// The unit disappears in edit mode; that may not block the alarms
TEST(UnitDetach, RemoveUnitInEditMode)
{
	KeyboardBus bus;
	Hardware::RTC rtc(bus, 0x68);
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::SystemClock clock;
	App::AlarmManager alarmManager("alarms-detach-edit.xml", {"unit1"}, mainboard, clock);
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	App::SystemConfig systemConfig;
	App::UnitConfig unitConfig;
	unitConfig.mName = "unit1";
	unitConfig.mKeyboard = KEYBOARD_ADDRESS;
	{
		App::AlarmClock unit(bus, rtc, receiver, systemConfig, alarmManager, mainboard, unitConfig);
		sleepMs(KEYBOARD_START_MS);
		bus.mTouched = 1; // Long press left
		sleepMs(600);
		EXPECT_NE(nullptr, alarmManager.alarmsInEdit("unit1"));
	}
	EXPECT_EQ(nullptr, alarmManager.alarmsInEdit("unit1"));
	EXPECT_NE(nullptr, alarmManager.editAlarms("unit2"));
	std::system("rm -f alarms-detach-edit.xml");
}

#endif
