/*
 * LCDisplayTest.cpp
 *
 * Needs the simulated I2C bus, so only available on the pc
 */
#ifdef HOSTBUILD

#include "gtest/gtest.h"
#include "lib/I2C.h"
#include "lib/LCDisplay.h"
#include "lib/TextPages.h"
#include <gflags/gflags.h>
#include <array>
#include <iostream>
#include <string>
#include <vector>
#ifndef OLD_DISPLAY
DECLARE_bool(lcdburst);
#endif

namespace
{
// Simulates the MCP23017 with a ST7920 display: each change of E writes one byte
class DisplaySimulator: public Hardware::I2C
{
public:
	DisplaySimulator(): mRam(), mMessages(0), mBytes(0), mFailAfter(-1), mFailCount(0), mPortA(0), mPortB(0), mAddressPart(0), mVertical(0), mHorizontal(0), mLowByte(false) {};

	bool writeData(uint8_t address, const std::vector<uint8_t>& data, int retryCount)
	{
		++mMessages;
		mBytes += data.size() + 1; // + address
		const bool fail = (mFailCount > 0);
		if (fail) --mFailCount;

		uint8_t reg = data[0];
		for (size_t i = 1; i < data.size(); ++i)
		{
			if (fail && ((int) i > mFailAfter)) return false;
			if (reg == 0x12) mPortA = data[i];
			if (reg == 0x13) writePortB(data[i]);
			reg ^= 1; // SEQOP = 1, BANK = 0: toggle between A and B
		}
		return !fail;
	}
	void resetCounters() { mMessages = 0; mBytes = 0; }
	// 9 bits for each byte, on 100 kHz
	double busTimeMs() const { return mBytes * 0.09; }

	std::array<std::array<uint16_t, 16>, 64> mRam;
	int mMessages;
	int mBytes;
	int mFailAfter; // Number of bytes that arrive in a failing message
	int mFailCount;
private:
	void writePortB(uint8_t value)
	{
		const bool edge = (value ^ mPortB) & 0x04;
		mPortB = value;
		if (!edge) return;
		if (value & 0x01) // RS: data
		{
			uint16_t& word = mRam[mVertical][mHorizontal];
			word = mLowByte ? ((word & 0xFF00) | mPortA) : ((word & 0x00FF) | (mPortA << 8));
			if (mLowByte) mHorizontal = (mHorizontal + 1) % 16;
			mLowByte = !mLowByte;
			mAddressPart = 0;
		}
		else if (mPortA & 0x80) // Graphic address: first vertical, then horizontal
		{
			if (mAddressPart == 0) mVertical = mPortA & 0x3F;
			else mHorizontal = mPortA & 0x0F;
			mAddressPart ^= 1;
			mLowByte = false;
		}
		else
		{
			mAddressPart = 0;
		}
	}
	uint8_t mPortA, mPortB;
	int mAddressPart, mVertical, mHorizontal;
	bool mLowByte;
};

void refresh(Hardware::LCDisplay& display)
{
#ifndef OLD_DISPLAY
	display.refresh();
#endif
}

// Same sequence as ClockDisplay for the alarm list
void drawList(Hardware::LCDisplay& display, int first)
{
	const char* times[] = {"06:50", "07:00", "08:00", "04:10", "09:30"};
	display.rectangle(0, 0, 163, 63, false, true);
	display.writeGraphicText(0, 0, ">", Hardware::FontType::Terminal8);
	for (int line = 0; line < 3; ++line)
	{
		display.writeGraphicText(8, line * 8, "1", Hardware::FontType::Terminal8);
		display.writeGraphicText(16, line * 8, "Heidi", Hardware::FontType::Terminal8);
		display.writeGraphicText(50, line * 8, times[(first + line) % 5], Hardware::FontType::Terminal8);
		display.writeGraphicText(82, line * 8, "D[_MDWDV_]", Hardware::FontType::Terminal8);
		display.writeGraphicText(148, line * 8, "45 ", Hardware::FontType::Terminal8);
	}
	display.writeGraphicText(16, 24, "Nieuw alarm", Hardware::FontType::Terminal8);
	refresh(display);
}

bool isEmpty(const DisplaySimulator& simulator)
{
	for (const auto& row : simulator.mRam) for (auto word : row) if (word) return false;
	return true;
}
}

TEST(LCDisplay, BusLoad)
{
	DisplaySimulator simulator;
	Hardware::LCDisplay display(simulator, 0x20);
	display.initGraphic();
	simulator.resetCounters();
	display.clearGraphicDisplay();
	refresh(display);
	std::cout << "Full screen: " << simulator.mMessages << " messages, " << simulator.busTimeMs() << " ms" << std::endl;
	drawList(display, 0);
	simulator.resetCounters();
	drawList(display, 1);
	std::cout << "Scroll list: " << simulator.mMessages << " messages, " << simulator.busTimeMs() << " ms" << std::endl;
	EXPECT_FALSE(isEmpty(simulator));
#ifndef OLD_DISPLAY
	EXPECT_LE(simulator.mMessages, 32); // Maximum one message for each row
	simulator.resetCounters();
	drawList(display, 1);
	EXPECT_EQ(0, simulator.mMessages); // Nothing changed
#endif
}

#ifndef OLD_DISPLAY
TEST(LCDisplay, BurstAndSingleShowTheSame)
{
	DisplaySimulator burst, single;
	Hardware::LCDisplay displayBurst(burst, 0x20), displaySingle(single, 0x20);
	for (int i = 0; i < 5; ++i)
	{
		FLAGS_lcdburst = true;
		drawList(displayBurst, i);
		displayBurst.writeGraphicText(44, 0, std::to_string(10 + i), Hardware::FontType::Verdana20);
		displayBurst.refresh();
		FLAGS_lcdburst = false;
		drawList(displaySingle, i);
		displaySingle.writeGraphicText(44, 0, std::to_string(10 + i), Hardware::FontType::Verdana20);
		displaySingle.refresh();
		EXPECT_FALSE(isEmpty(burst));
		EXPECT_EQ(single.mRam, burst.mRam);
	}
	FLAGS_lcdburst = true;
}

// Disturbance on the long wires: a message is aborted after any number of bytes
TEST(LCDisplay, RecoversFromFailedMessages)
{
	DisplaySimulator reference;
	Hardware::LCDisplay referenceDisplay(reference, 0x20);
	drawList(referenceDisplay, 1);

	DisplaySimulator simulator;
	Hardware::LCDisplay display(simulator, 0x20);
	for (int failAfter = 0; failAfter < 50; ++failAfter)
	{
		// 1: one retry, 2: resync fails too, 3 and more: the whole refresh is aborted
		for (int failCount : {1, 2, 3, 4, 7})
		{
			drawList(display, 0);
			simulator.mFailAfter = failAfter;
			simulator.mFailCount = failCount;
			for (int i = 0; i < 4; ++i)
			{
				drawList(display, 1); // ClockDisplay also refreshes regularly
			}
			ASSERT_EQ(0, simulator.mFailCount);
			ASSERT_EQ(reference.mRam, simulator.mRam) << "failAfter " << failAfter << ", failCount " << failCount;
		}
	}
}
TEST(LCDisplay, UnknownCharactersAreReplaced)
{
	DisplaySimulator unknown, question;
	Hardware::LCDisplay displayUnknown(unknown, 0x20), displayQuestion(question, 0x20);
	displayUnknown.writeGraphicText(0, 24, "\xE9\x01\xFF", Hardware::FontType::Terminal8);
	displayQuestion.writeGraphicText(0, 24, "???", Hardware::FontType::Terminal8);
	displayUnknown.refresh();
	displayQuestion.refresh();
	EXPECT_EQ(question.mRam, unknown.mRam);
}

TEST(TextPages, SplitsBetweenWords)
{
	using Pages = std::vector<std::string>;
	EXPECT_EQ(Pages({""}), Hardware::splitPages("", 10));
	EXPECT_EQ(Pages({""}), Hardware::splitPages("     ", 10));
	EXPECT_EQ(Pages({"0123456789"}), Hardware::splitPages("0123456789    ", 10));
	EXPECT_EQ(Pages({"Arctic", "Monkeys -", "Do I Wanna", "Know?"}), Hardware::splitPages("Arctic Monkeys - Do I Wanna Know?", 10));
	EXPECT_EQ(Pages({"see", "www.statio", "n.be now"}), Hardware::splitPages("see www.station.be now", 10));
	EXPECT_EQ(Pages({"0123456789", "0123456789"}), Hardware::splitPages("01234567890123456789", 10));
}
#endif

#endif
