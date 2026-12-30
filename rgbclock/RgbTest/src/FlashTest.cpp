/*
 * FlashTest.cpp
 *
 * Simulates the Si4684 with a SST26VF032B flash
 */
#include "gtest/gtest.h"
#include "lib/SPI.h"
#include "lib/Si4684.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
uint32_t zlibCrc(const std::vector<uint8_t>& data)
{
	uint32_t crc = 0xFFFFFFFF;
	for (uint8_t byte : data)
	{
		crc ^= byte;
		for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320 : 0);
	}
	return ~crc;
}

class FlashSimulator: public Hardware::SPI
{
public:
	FlashSimulator(): SPI("/dev/null"), mPopulated(true), mCanUnlock(true), mWaitsWithoutFlash(false), mHangsOnUnlock(false), mFlash(4 * 1024 * 1024, 0x00), mLocked(true), mError(false), mHangs(false), mEraseCommand(0xC7), mReadCommand(0x03), mImage(0) {};

	bool readWriteData(const std::vector<uint8_t>& write, std::vector<uint8_t>& read)
	{
		if (write[0] != 0x00) command(write);
		std::fill(read.begin(), read.end(), 0);
		for (size_t i = 0; i < read.size() && i < mReply.size(); ++i) read[i] = mReply[i];
		return true;
	}

	bool mPopulated, mCanUnlock, mWaitsWithoutFlash, mHangsOnUnlock;
	std::vector<uint8_t> mFlash;
	std::vector<uint8_t> mBooted; // Loaded from the flash
	uint8_t mEraseCommandNow() const { return mEraseCommand; }
private:
	static uint32_t value(const std::vector<uint8_t>& w, size_t pos) { return w[pos] | (w[pos + 1] << 8) | (w[pos + 2] << 16) | ((uint32_t) w[pos + 3] << 24); }
	void command(const std::vector<uint8_t>& w)
	{
		std::vector<uint8_t> result(2);
		if (w[0] == 0x01) { mHangs = false; mEraseCommand = 0xC7; mReadCommand = 0x03; } // After a reset
		if (mHangs) return;
		if (w[0] == 0x06 || w[0] == 0x01) mError = false;
		if (w[0] == 0x05) flash(w, result);
		if (w[0] == 0x07) mImage = mBooted.empty() ? 0 : 2;
		if (w[0] == 0x09) result[0] = mImage;
		mReply = {(uint8_t) ((mHangs ? 0 : 0x80) | (mError ? 0x40 : 0)), 0, 0, 0x80};
		mReply.insert(mReply.end(), result.begin(), result.end());
	}
	void flash(const std::vector<uint8_t>& w, std::vector<uint8_t>& result)
	{
		switch (w[1])
		{
			case 0x10: ((w[5] == 0x02) ? mEraseCommand : mReadCommand) = w[6]; break;
			case 0x11: result[0] = mEraseCommand; break;
			case 0xFF:
				if (!mPopulated) { mHangs = mWaitsWithoutFlash; break; }
				if (mEraseCommand == 0x98) { mLocked = !mCanUnlock; mHangs = mHangsOnUnlock; }
				if ((mEraseCommand == 0xC7) && !mLocked) std::fill(mFlash.begin(), mFlash.end(), 0xFF);
				break;
			case 0xF0:
				if (mLocked || !mPopulated) break;
				for (uint32_t i = 0; i < value(w, 12); ++i) mFlash.at(value(w, 8) + i) &= w.at(16 + i);
				break;
			case 0x02:
			{
				std::vector<uint8_t> data(value(w, 12), 0xFF);
				const uint8_t id[] = {0xBF, 0x26, 0x42};
				if (mPopulated && (mReadCommand == 0x9F)) for (size_t i = 0; i < data.size(); ++i) data[i] = id[i % 3];
				else if (mPopulated) std::copy_n(mFlash.begin() + value(w, 8), data.size(), data.begin());
				mError = value(w, 4) != zlibCrc(data);
				break;
			}
			case 0x00:
				if (mPopulated && (mFlash.at(value(w, 4)) != 0xFF)) mBooted.assign(mFlash.begin() + value(w, 4), mFlash.begin() + value(w, 4) + 10000);
				if (mLocked || !mPopulated) mBooted.clear();
				break;
		}
	}
	bool mLocked, mError, mHangs;
	uint8_t mEraseCommand, mReadCommand, mImage;
	std::vector<uint8_t> mReply;
};

class Flash: public ::testing::Test
{
protected:
	Flash(): mImage(10000)
	{
		for (size_t i = 0; i < mImage.size(); ++i) mImage[i] = (i * 7 + i / 256) & 0xFF;
		std::ofstream("flash-dab.bin", std::ios::binary).write((const char*) mImage.data(), mImage.size());
		std::ofstream("flash-boot.bin", std::ios::binary).write((const char*) mImage.data(), 100);
		mSettings.BootFile = "flash-boot.bin";
		mSettings.DABFile = "flash-dab.bin";
	}
	~Flash() { std::remove("flash-dab.bin"); std::remove("flash-boot.bin"); }
	bool run()
	{
		Hardware::Si4684 chip(mSpi, nullptr);
		std::stringstream report;
		const bool result = chip.testFlash(mSettings, report);
		mReport = report.str();
		std::cout << mReport;
		return result;
	}
	std::vector<uint8_t> mImage;
	FlashSimulator mSpi;
	Hardware::Si4684Settings mSettings;
	std::string mReport;
};
}

TEST_F(Flash, WritesAndStarts)
{
	EXPECT_TRUE(run());
	EXPECT_EQ(std::string::npos, mReport.find("[FOUT]"));
	EXPECT_NE(std::string::npos, mReport.find("CRC: zlib"));
	EXPECT_EQ(mImage, mSpi.mBooted);
	EXPECT_EQ(0xC7, mSpi.mEraseCommandNow());
}

TEST_F(Flash, NotPopulated)
{
	mSpi.mPopulated = false;
	EXPECT_FALSE(run());
	EXPECT_NE(std::string::npos, mReport.find("alleen enen"));
	EXPECT_EQ(std::string::npos, mReport.find("schrijven"));
}

TEST_F(Flash, NotPopulatedAndChipWaits)
{
	mSpi.mPopulated = false;
	mSpi.mWaitsWithoutFlash = true;
	EXPECT_FALSE(run());
	EXPECT_NE(std::string::npos, mReport.find("[FOUT] Flash meldt niet"));
}

TEST_F(Flash, ContinuesWhenUnlockHangs)
{
	mSpi.mHangsOnUnlock = true;
	EXPECT_TRUE(run());
	EXPECT_EQ(mImage, mSpi.mBooted);
}

TEST_F(Flash, RemainsLocked)
{
	mSpi.mCanUnlock = false;
	EXPECT_FALSE(run());
	EXPECT_NE(std::string::npos, mReport.find("geen enkele CRC klopt"));
	EXPECT_EQ(0x00, mSpi.mFlash[0x6000]); // Nothing changed
}
