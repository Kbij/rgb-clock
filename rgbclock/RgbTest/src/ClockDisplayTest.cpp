/*
 * ClockDisplayTest.cpp
 *
 * Two displays with a long radio text on one bus with the real speed.
 * Needs the simulated I2C bus, so only available on the pc
 */
#ifdef HOSTBUILD

#include "gtest/gtest.h"
#include "lib/I2C.h"
#include "lib/RTC.h"
#include "lib/Keyboard.h"
#include "lib/MainboardControl.h"
#include "lib/SystemClock.h"
#include "lib/ClockDisplay.h"
#include "AlarmManager.h"
#include "Config.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <thread>
#include <gflags/gflags.h>

DECLARE_int32(textpagetime);

namespace
{
const uint8_t LCD1 = 0x21;
const uint8_t LCD2 = 0x22;

// Every message keeps the bus occupied as long as on 100 kHz
class TimedBus: public Hardware::I2C
{
public:
	TimedBus(): mMaxWaitMs(0) {};
	bool writeData(uint8_t address, const std::vector<uint8_t>& data, int retryCount) { transfer(address, data.size() + 1); return true; }
	bool writeRegByte(uint8_t address, uint8_t reg, uint8_t byte, int retryCount) { transfer(address, 3); return true; }
	bool readData(uint8_t address, uint8_t reg, uint8_t& byte, int retryCount) { byte = 0; transfer(address, 4); return true; }
	bool readData(uint8_t address, uint8_t reg, uint16_t& word, int retryCount) { word = 0; transfer(address, 5); return true; }

	double busyMs(uint8_t address)
	{
		std::lock_guard<std::mutex> lk_guard(mMutex);
		return mBytes[address] * 0.09;
	}
	void reset()
	{
		std::lock_guard<std::mutex> lk_guard(mMutex);
		mBytes.clear();
		mMaxWaitMs = 0;
	}
	double mMaxWaitMs; // Longest time the keyboard had to wait for the bus
private:
	void transfer(uint8_t address, int bytes)
	{
		const auto start = std::chrono::steady_clock::now();
		std::lock_guard<std::mutex> lk_guard(mMutex);
		const std::chrono::duration<double, std::milli> wait = std::chrono::steady_clock::now() - start;
		if ((address == 0x5A) || (address == 0x5B)) mMaxWaitMs = std::max(mMaxWaitMs, wait.count());
		mBytes[address] += bytes;
		std::this_thread::sleep_for(std::chrono::microseconds(bytes * 90));
	}
	std::mutex mMutex;
	std::map<uint8_t, int> mBytes;
};

void sleepMs(int milliseconds)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

double measure(TimedBus& bus, const char* name)
{
	const int MEASURE_MS = 3000;
	bus.reset();
	sleepMs(MEASURE_MS);
	const double load1 = bus.busyMs(LCD1) * 100 / MEASURE_MS;
	const double load2 = bus.busyMs(LCD2) * 100 / MEASURE_MS;
	std::cout << name << ": bus load display 1: " << load1 << " %, display 2: " << load2 << " %, longest wait of a keyboard: " << bus.mMaxWaitMs << " ms" << std::endl;
	return load1 + load2;
}
}

TEST(ClockDisplay, LongTextIsShownInPages)
{
	TimedBus bus;
	Hardware::RTC rtc(bus, 0x68);
	Hardware::MainboardControl mainboard(bus, 1, 0x20, false);
	Hardware::SystemClock clock;
	App::AlarmManager alarmManager("alarms-pages.json", {"unit1", "unit2"}, mainboard, clock);
	Hardware::Keyboard keyboard1(bus, 0x5A, mainboard);
	Hardware::Keyboard keyboard2(bus, 0x5B, mainboard);
	App::UnitConfig unitConfig1, unitConfig2;
	unitConfig1.mName = "unit1";
	unitConfig1.mLCD = LCD1;
	unitConfig2.mName = "unit2";
	unitConfig2.mLCD = LCD2;
	{
		Hardware::ClockDisplay display1(bus, rtc, keyboard1, alarmManager, 1, unitConfig1);
		Hardware::ClockDisplay display2(bus, rtc, keyboard2, alarmManager, 1, unitConfig2);

		Hardware::RadioInfo radio;
		radio.mState = Hardware::RadioState::PwrOn;
		radio.mVolume = 30;
		Hardware::DABInfo info;
		info.StationName = "StuBru";
		info.ReceiveLevel = 60;
		info.Info = "Short text";
		for (auto display : {&display1, &display2})
		{
			display->radioStateUpdate(radio);
			display->radioDABUpdate(info);
		}
		sleepMs(2500); // Keyboards start slowly
		EXPECT_LT(measure(bus, "Short text"), 5);

		// Much faster than normal, to see enough page changes
		FLAGS_textpagetime = 500;
		info.Info = "Studio Brussel: Arctic Monkeys - Do I Wanna Know? Straks het nieuws van 8 uur, met caf\xC3\xA9 en meer";
		display1.radioDABUpdate(info);
		display2.radioDABUpdate(info);
		const double load = measure(bus, "Long text");
		EXPECT_GT(load, 5); // The pages do change
		EXPECT_LT(load, 25);
		EXPECT_LT(bus.mMaxWaitMs, 50);
		FLAGS_textpagetime = 3000;

		radio.mState = Hardware::RadioState::PwrOff;
		display1.radioStateUpdate(radio);
		display2.radioStateUpdate(radio);
		sleepMs(600);
		EXPECT_LT(measure(bus, "Radio off"), 5);
	}
	std::system("rm -f alarms-pages.json");
}

#endif
