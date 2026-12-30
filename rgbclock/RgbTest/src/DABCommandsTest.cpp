/*
** RgbClock
** File description:
** DABCommandsTest
*/

//#include "lib/DABCommands.h"
#include "gtest/gtest.h"
#include "lib/cmd/DABFunctionInfo.h"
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
