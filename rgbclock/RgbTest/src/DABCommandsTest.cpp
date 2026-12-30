/*
** RgbClock
** File description:
** DABCommandsTest
*/

//#include "lib/DABCommands.h"
#include "gtest/gtest.h"
#include "lib/cmd/DABFunctionInfo.h"
#include "lib/cmd/DABServiceList.h"
#include "lib/cmd/DABServiceInfo.h"
#include "lib/RadioText.h"
#include "glog/stl_logging.h"
#include "glog/logging.h"

// TEST(DABCommands, FreqList)
// {
//     std::vector<uint8_t> rawList ({0x00, 0x00, 0x00, 0x00, 0x02, 0x00 , 0x00, 0x00, 0x12, 0x34, 0x56, 0x78, 0x11, 0x22, 0x33, 0x44});
//     Hardware::FrequencyList list(rawList);
//     EXPECT_EQ(2, list.mFrequencies.size());
//     LOG(INFO) << "List: " << list.toString();
//     EXPECT_EQ(2018915346, list.mFrequencies[0]);
//     EXPECT_EQ(1144201745, list.mFrequencies[1]);
// }

TEST(DABCommands, FunctionInfo)
{
	Hardware::DABFunctionInfo info({0x80, 0x00, 0x00, 0xC0, 6, 0, 9, 0x00, 0x34, 0x12, 0x00, 0x00});
	EXPECT_TRUE(info.VALID);
	EXPECT_EQ("6.0.9 (SVN 4660)", info.toString());

	Hardware::DABFunctionInfo noSvn({0x80, 0x00, 0x00, 0xC0, 5, 0, 5, 0x80, 0x34, 0x12, 0x00, 0x00});
	EXPECT_EQ("5.0.5", noSvn.toString());
}

// Timeout (empty) or error (only the status bytes)
TEST(DABCommands, FunctionInfoIncomplete)
{
	EXPECT_EQ("unknown", Hardware::DABFunctionInfo({}).toString());
	EXPECT_EQ("unknown", Hardware::DABFunctionInfo({0xC0, 0x00, 0x00, 0xC0, 0x10}).toString());
}

namespace
{
void addService(std::vector<uint8_t>& data, uint32_t id, std::string label, int components)
{
	for (int i = 0; i < 4; ++i) data.push_back((id >> (8 * i)) & 0xFF);
	data.push_back(0);
	data.push_back(components);
	data.push_back(0);
	data.push_back(0);
	label.resize(16, ' ');
	data.insert(data.end(), label.begin(), label.end());
	for (int i = 0; i < components; ++i) data.insert(data.end(), {(uint8_t) (8 + i), 0, 0, 0});
}

std::vector<uint8_t> serviceList()
{
	std::vector<uint8_t> data({0x80, 0, 0, 0xC0, 0, 0, 1, 0, 2, 0, 0, 0});
	addService(data, 25348, "Studio Brussel", 2);
	addService(data, 25345, "Radio 1", 1);
	data[4] = data.size() - 6;
	return data;
}

bool decode(const std::string& payload, std::string& text)
{
	return Hardware::decodeRadioText(std::vector<uint8_t>(payload.begin(), payload.end()), payload.size(), text);
}
}

TEST(DABCommands, ServiceList)
{
	Hardware::DABServiceList list(serviceList());
	ASSERT_EQ((size_t) 2, list.mServices.size());
	EXPECT_EQ((uint32_t) 25348, list.mServices[0].ServiceId);
	EXPECT_EQ("Studio Brussel", list.mServices[0].Label);
	EXPECT_EQ(std::vector<uint16_t>({8, 9}), list.mServices[0].Components);
	EXPECT_EQ("Radio 1", list.mServices[1].Label);
}

// No list yet, or a message that is cut off anywhere
TEST(DABCommands, ServiceListIncomplete)
{
	EXPECT_TRUE(Hardware::DABServiceList({0x80, 0, 0, 0xC0, 0, 0}).mServices.empty());
	const auto complete = serviceList();
	for (size_t size = 0; size < complete.size(); ++size)
	{
		std::vector<uint8_t> data(complete.begin(), complete.begin() + size);
		if (size > 4) data[4] = 1;
		EXPECT_LT(Hardware::DABServiceList(data).mServices.size(), (size_t) 2);
	}
}

// Bit 7 of the first byte only toggles: both are normal texts
TEST(RadioText, ToggleBitIsNotTheStationName)
{
	std::string text;
	EXPECT_TRUE(decode(std::string("\x00\x00" "Arctic Monkeys", 16), text));
	EXPECT_EQ("Arctic Monkeys", text);
	EXPECT_TRUE(decode(std::string("\x80\x00Het nieuws  \0", 15), text));
	EXPECT_EQ("Het nieuws", text);
}

TEST(RadioText, CommandsAreIgnored)
{
	std::string text("unchanged");
	EXPECT_FALSE(decode(std::string("\x12\x00\x01\x02\x03", 5), text));
	EXPECT_FALSE(decode(std::string("\x92\x00\x01\x02\x03", 5), text));
	EXPECT_FALSE(decode("", text));
	EXPECT_EQ("unchanged", text);
	EXPECT_TRUE(decode(std::string("\x80\x00", 2), text));
	EXPECT_EQ("", text);
}

TEST(RadioText, CharacterSets)
{
	std::string text;
	EXPECT_TRUE(decode(std::string("\x00\x00" "caf\x82 Zo\x93", 10), text)); // EBU Latin
	EXPECT_EQ("cafe Zoe", text);
	EXPECT_TRUE(decode(std::string("\x00\xF0" "caf\xC3\xA9 \xE2\x80\x99t", 12), text)); // UTF-8
	EXPECT_EQ("cafe 't", text);
	EXPECT_TRUE(decode(std::string("\x00\x60\x00" "A\x00\xEB", 6), text)); // UCS-2
	EXPECT_EQ("Ae", text);
	EXPECT_EQ("a?", Hardware::dabToAscii("a\xC3", Hardware::CHARSET_UTF8)); // Cut off
	EXPECT_EQ("a b", Hardware::dabToAscii("a\nb", Hardware::CHARSET_UTF8));

	// Every byte in every character set must give characters of the font
	for (int first = 0; first < 256; ++first)
	{
		for (uint8_t charset : {Hardware::CHARSET_EBU_LATIN, Hardware::CHARSET_UCS2, Hardware::CHARSET_UTF8})
		{
			for (char c : Hardware::dabToAscii(std::string(3, (char) first) + "\x80", charset)) EXPECT_TRUE((c >= ' ') && (c <= '~'));
		}
	}
}

TEST(DABCommands, ServiceInfoShortName)
{
	std::vector<uint8_t> data({0x80, 0, 0, 0xC0, 0, 2, 0, 0});
	const std::string label("VRT StuBru      ");
	data.insert(data.end(), label.begin(), label.end());
	data.push_back(0xC0); // 0x0FC0, as received from this station
	data.push_back(0x0F);
	Hardware::DABServiceInfo info(data);
	EXPECT_TRUE(info.VALID);
	EXPECT_EQ(label, info.LABEL);
	EXPECT_EQ(0x0FC0, info.CHAR_ABREV);
	EXPECT_EQ("StuBru", info.shortLabel());

	EXPECT_FALSE(Hardware::DABServiceInfo({0xC0, 0, 0, 0xC0, 0x03}).VALID);
	EXPECT_EQ("", Hardware::DABServiceInfo({}).shortLabel());
}
