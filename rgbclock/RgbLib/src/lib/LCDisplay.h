/*
 * LCDisplay.h
 *
 *  Created on: Apr 11, 2013
 *      Author: koen
 */

#ifndef LCDISPLAY_H_
#define LCDISPLAY_H_

#include "LCDisplayIf.h"
#include "I2C.h"
#include "IOExpander.h"
#include "FontType.h"
#include <stdint.h>
#include <bitset>
#include <string>
#include <array>
#include <map>
#include <mutex>

namespace Hardware
{
using GraphicRam = std::array<std::array<std::bitset<16>, 10>, 32>;

struct FontInfo
{
	uint8_t mWidth;
	uint8_t mHeight;
	uint8_t mSpacing;
	const std::vector<uint8_t>* mPointer;
};

// All graphic functions only draw in memory; refresh() sends the differences to the display
class LCDisplay: public LCDisplayIf
{
public:
	LCDisplay(I2C &i2c, uint8_t address);
	virtual ~LCDisplay();
	void initStandard();
	void clearStandardDisplay();

	void initGraphic();
	void clearGraphicDisplay();

	void writeText(uint8_t pos, std::string text);
	bool writeGraphicText(uint8_t col, uint8_t row, std::string text, FontType font, int clearLength = 0);

	void point(uint8_t x, uint8_t y, bool set);
	void hLine(uint8_t col1, uint8_t col2, uint8_t row, bool set);
	void vLine(uint8_t col, uint8_t row1, uint8_t row2, bool set);
	void rectangle(uint8_t col1, uint8_t row1, uint8_t col2, uint8_t row2, bool set, bool fill);

	void drawSignal(int8_t signal);
	void drawNTPState(bool ntpSync);

	void refresh();

private:
	void init();

	void rawPoint(uint8_t col, uint8_t row, bool set);
	void rawVertByte(uint8_t col, uint8_t& row, uint8_t maxRemainingRows, uint8_t byte);
	void rawHLine(uint8_t col1, uint8_t col2, uint8_t row, bool set);
	void rawVLine(uint8_t col, uint8_t row1, uint8_t row2, bool set);
	void rawGraphicChar(uint8_t col, uint8_t row, uint8_t character, FontType font);

	void setDDRamAddress(uint8_t addr);
	void setGAddress(uint8_t horizontal, uint8_t vertical);

	bool sendRow(int row);
	bool sendRowBurst(int row);
	void sendRowSingle(int row);
	void addToBurst(std::vector<uint8_t>& burst, bool rs, uint8_t byte);
	bool resync();
	void writeData(uint8_t byte);
	void writeControl(uint8_t byte);
	uint8_t readControl();
	uint8_t readData();

	void setRSRWBits(bool wantedRS, bool wantedRW);

	IOExpander mIO;
	uint8_t mPortA;
	std::bitset<8> mControlBus;
	GraphicRam mGraphicRam; // What must be visible
	GraphicRam mSentRam;    // What the display contains
	bool mSentValid;        // False: display content unknown, send everything
	bool mSendFailed;
	std::map<FontType, FontInfo> mFontMap;
	std::mutex mDisplayMutex;
};
}

#endif /* LCDISPLAY_H_ */
