/*
 * RetuneTest.cpp
 *
 * The radio must keep trying when it can not receive the station.
 * Uses a simulated radio chip
 */
#include "gtest/gtest.h"
#include "lib/DABReceiver.h"
#include "lib/RadioObserverIf.h"
#include "lib/SPI.h"
#include "lib/Si4684.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace
{
using Clock = std::chrono::steady_clock;

int msSince(Clock::time_point start)
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 3000)
{
	const auto start = Clock::now();
	while (msSince(start) < timeoutMs)
	{
		if (condition()) return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return false;
}

class ChipSimulator: public Hardware::Si4684
{
public:
	ChipSimulator(Hardware::SPI& spi): Si4684(spi, nullptr), mReception(true), mServiceFound(true), mReportsQuality(true), mHasShortName(true), mTunes(0), mStarts(0), mStops(0) {};

	Hardware::DABStatus getStatus() { return Hardware::DABStatus({0x80, 0, 0, 0xC0, 0}); }
	Hardware::DABDigiradStatus tuneFrequencyIndex(uint8_t index, const std::function<bool()>& cancelled) { ++mTunes; return getDigiradStatus(); }
	Hardware::DABDigiradStatus getDigiradStatus()
	{
		std::vector<uint8_t> data(40);
		data[5] = mReception ? 1 : 0;
		data[8] = (mReception && mReportsQuality) ? 90 : 0;
		return Hardware::DABDigiradStatus(data);
	}
	Hardware::DABServiceList getServices()
	{
		std::vector<uint8_t> data({0x80, 0, 0, 0xC0, 30, 0, 1, 0, 1, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0});
		const std::string label("Studio Brussel  ");
		data.insert(data.end(), label.begin(), label.end());
		return Hardware::DABServiceList(data);
	}
	bool startService(uint32_t serviceId, uint32_t componentId) { if (mServiceFound) ++mStarts; return mServiceFound; }
	bool stopService(uint32_t serviceId, uint32_t componentId) { ++mStops; return true; }
	Hardware::DABServiceInfo getServiceInfo(uint32_t serviceId) 
	{
		if (!mHasShortName) return Hardware::DABServiceInfo({});
		std::vector<uint8_t> data({0x80, 0, 0, 0xC0, 0, 2, 0, 0});
		const std::string label("Studio Brussel  ");
		data.insert(data.end(), label.begin(), label.end());
		data.insert(data.end(), {0xC0, 0xE1}); // Stu + Bru
		return Hardware::DABServiceInfo(data);
	}
	Hardware::DABRssiInfo getRssi() { return Hardware::DABRssiInfo({}); }

	std::atomic_bool mReception, mServiceFound, mReportsQuality, mHasShortName;
	std::atomic_int mTunes, mStarts, mStops;
};

class InfoObserver: public Hardware::RadioObserverIf
{
public:
	void radioDABUpdate(Hardware::DABInfo info) { std::lock_guard<std::mutex> lk_guard(mMutex); mInfo = info; }
	void radioStateUpdate(Hardware::RadioInfo radioInfo) {}
	Hardware::DABInfo info() { std::lock_guard<std::mutex> lk_guard(mMutex); return mInfo; }
private:
	std::mutex mMutex;
	Hardware::DABInfo mInfo;
};

class Retune: public ::testing::Test
{
protected:
	Retune(): mSpi("/dev/null"), mChip(mSpi), mReceiver(&mChip, nullptr, 30, 4, 8, times()) { mReceiver.registerRadioObserver(&mObserver); }
	static Hardware::DABReceiverTimes times()
	{
		Hardware::DABReceiverTimes times; // 50 x faster
		times.mPollMs = 10;
		times.mRetryMs = 100;
		times.mReceptionCheckMs = 40;
		times.mReceptionLostMs = 200;
		return times;
	}
	bool playing() { return waitFor([this]() { return mObserver.info().StationName == "StuBru"; }); }

	Hardware::SPI mSpi;
	ChipSimulator mChip;
	InfoObserver mObserver;
	Hardware::DABReceiver mReceiver;
};

// Simulates the SPI side of the chip, for the real tune function
class SpiSimulator: public Hardware::SPI
{
public:
	SpiSimulator(): SPI("/dev/null"), mTuneCompletes(true), mAnswers(true) {};
	bool readWriteData(const std::vector<uint8_t>& writeData, std::vector<uint8_t>& readData)
	{
		std::fill(readData.begin(), readData.end(), 0);
		if (!mAnswers) return true;
		if (readData.size() > 3) { readData[0] = mTuneCompletes ? 0x81 : 0x80; readData[3] = 0xC0; }
		if (readData.size() == 40) { readData[5] = mTuneCompletes ? 1 : 0; readData[8] = 77; }
		return true;
	}
	std::atomic_bool mTuneCompletes, mAnswers;
};
}

TEST_F(Retune, StartsWhenReceptionComesLater)
{
	mChip.mReception = false;
	mReceiver.powerOn();
	EXPECT_TRUE(waitFor([this]() { return mChip.mTunes >= 3; }));
	EXPECT_EQ(0, mChip.mStarts);
	EXPECT_EQ("No reception, retrying", mObserver.info().Info);
	mChip.mReception = true;
	EXPECT_TRUE(playing());
	EXPECT_EQ(1, mChip.mStarts);
	mReceiver.powerOff();
	EXPECT_EQ(1, mChip.mStops);
}

TEST_F(Retune, StartsWhenServiceComesLater)
{
	mChip.mServiceFound = false;
	mReceiver.powerOn();
	EXPECT_TRUE(waitFor([this]() { return mChip.mTunes >= 3; }));
	mChip.mServiceFound = true;
	EXPECT_TRUE(playing());
}

TEST_F(Retune, RecoversFromLostReception)
{
	mReceiver.powerOn();
	ASSERT_TRUE(playing());
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	mChip.mReception = false;
	EXPECT_TRUE(waitFor([this]() { return mChip.mTunes >= 3; }));
	EXPECT_EQ(1, mChip.mStops);
	EXPECT_EQ("No reception, retrying", mObserver.info().Info);
	mChip.mReception = true;
	EXPECT_TRUE(playing());
	EXPECT_EQ(2, mChip.mStarts);
}

TEST_F(Retune, ShortLossDoesNotInterrupt)
{
	mReceiver.powerOn();
	ASSERT_TRUE(playing());
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	for (int i = 0; i < 4; ++i)
	{
		mChip.mReception = false;
		std::this_thread::sleep_for(std::chrono::milliseconds(80));
		mChip.mReception = true;
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	EXPECT_EQ(1, mChip.mTunes);
	EXPECT_EQ(0, mChip.mStops);
}

// Without a usable quality, a playing radio must continue
TEST_F(Retune, NoQualityReportedDoesNotInterrupt)
{
	mChip.mReportsQuality = false;
	mReceiver.powerOn();
	ASSERT_TRUE(playing());
	std::this_thread::sleep_for(std::chrono::milliseconds(600));
	EXPECT_EQ(1, mChip.mTunes);
	EXPECT_EQ(0, mChip.mStops);
}

TEST_F(Retune, ShowsShortAndFullName)
{
	mReceiver.powerOn();
	ASSERT_TRUE(playing());
	EXPECT_EQ("Studio Brussel", mObserver.info().Info); // Until the first text
}

TEST_F(Retune, FullNameWithoutShortName)
{
	mChip.mHasShortName = false;
	mReceiver.powerOn();
	EXPECT_TRUE(waitFor([this]() { return mObserver.info().StationName == "Studio Brussel"; }));
}

TEST_F(Retune, PowerOffStopsRetrying)
{
	mChip.mReception = false;
	mReceiver.powerOn();
	EXPECT_TRUE(waitFor([this]() { return mChip.mTunes >= 2; }));
	mReceiver.powerOff();
	const int tunes = mChip.mTunes;
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	EXPECT_EQ(tunes, mChip.mTunes);
	EXPECT_EQ(0, mChip.mStops); // Nothing was started
}

TEST(Tune, ReadsStatus)
{
	SpiSimulator spi;
	Hardware::Si4684 chip(spi, nullptr);
	const auto start = Clock::now();
	const auto status = chip.tuneFrequencyIndex(30);
	EXPECT_TRUE(status.VALID);
	EXPECT_EQ(77, status.FIC_QUALITY);
	EXPECT_GE(msSince(start), 3000);
	EXPECT_LT(msSince(start), 4000);
}

TEST(Tune, FailsWhenNotCompleted)
{
	SpiSimulator spi;
	spi.mTuneCompletes = false;
	Hardware::Si4684 chip(spi, nullptr);
	EXPECT_FALSE(chip.tuneFrequencyIndex(30).VALID);
}

TEST(Tune, SilentChipIsNoSuccess)
{
	SpiSimulator spi;
	spi.mAnswers = false;
	Hardware::Si4684 chip(spi, nullptr);
	EXPECT_FALSE(chip.startService(4, 8));
}

// Snooze and off wait for the receiver
TEST(Tune, PowerOffDoesNotWaitForTuning)
{
	for (bool completes : {true, false})
	{
		for (int delay : {100, 1500})
		{
			SpiSimulator spi;
			spi.mTuneCompletes = completes;
			Hardware::Si4684 chip(spi, nullptr);
			Hardware::DABReceiver receiver(&chip, nullptr, 30, 4, 8);
			receiver.powerOn();
			std::this_thread::sleep_for(std::chrono::milliseconds(delay));
			const auto start = Clock::now();
			receiver.powerOff();
			EXPECT_LT(msSince(start), 300) << completes << " " << delay;
		}
	}
}
