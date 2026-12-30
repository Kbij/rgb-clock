/*
** EPITECH PROJECT, 2020
** RgbClock
** File description:
** Si4684
*/

#ifndef SI4684_H_
#define SI4684_H_

#include "SPI.h"
#include "lib/cmd/DABCommands.h"
#include <thread>
#include <functional>
#include <ostream>
#include <set>
#include <stdint.h>


namespace Hardware
{
class MainboardControl;

struct Si4684Settings
{
    Si4684Settings(): BootFile(), DABFile(), LoadFromFlash(false) {};
    std::string BootFile;
    std::string DABFile;
	bool LoadFromFlash;
};

enum class FlashResult
{
	Ok,
	Error,
	Timeout
};

enum class FlashContent
{
	Identified,
	OnlyOnes,
	OnlyZeros,
	Unknown,
	NoAnswer
};

class Si4684
{
public:    
	Si4684(SPI &spi, Hardware::MainboardControl* mainboardControl);
	virtual ~Si4684();

    bool reset();
	bool init(const Si4684Settings& settings);
	bool testFlash(const Si4684Settings& settings, std::ostream& report);

	virtual DABStatus getStatus();
	DABFunctionInfo getFunctionInfo();
   	DABFrequencyList getFrequencyList();
	// Takes seconds; stops waiting as soon as cancelled returns true
	virtual DABDigiradStatus tuneFrequencyIndex(uint8_t index, const std::function<bool()>& cancelled = nullptr);
	virtual DABDigiradStatus getDigiradStatus();
    virtual DABServiceList getServices();
	virtual bool startService(uint32_t serviceId, uint32_t componentId);
	virtual bool stopService(uint32_t serviceId, uint32_t componentId);
	DABComponentInfo getComponentInfo(uint32_t serviceId, uint32_t componentId);
	virtual DigitalServiceData getServiceData();
	void getEnsembleInfo();
	virtual DABServiceInfo getServiceInfo(uint32_t serviceId);
	virtual DABRssiInfo getRssi();

private:
	bool powerUp();
	bool hostLoad(const std::string& fileName);
	bool flashLoad(uint32_t address);
	FlashResult flashCommand(uint8_t subCommand, uint8_t key1, uint8_t key2, const std::vector<uint32_t>& values, const std::vector<uint8_t>& data = std::vector<uint8_t>());
	FlashResult flashErase();
	bool writeFlashBlock(const std::vector<uint8_t>& block, uint32_t address);
	FlashResult flashCheckCrc(uint32_t crc, uint32_t address, uint32_t size);
	FlashContent flashIdentify();
	static std::string toString(FlashContent content);
	void clearError();
    DABSysState readSysState();

    std::vector<uint8_t> sendCommand(uint8_t command, int resultLength, uint8_t waitMask, int timeForResponseMilliseconds = 0);
    std::vector<uint8_t> sendCommand(uint8_t command, const std::vector<uint8_t>& param, int resultLength, uint8_t waitMask, int timeForResponseMilliseconds = 0);
	std::string commandToString(uint8_t command);
	bool setProperty(uint16_t property, uint16_t value);
	bool flashSetProperty(uint16_t property, uint16_t value);
	DABReadProperty flashGetProperty(uint16_t property);

	SPI &mSPI;
    Hardware::MainboardControl* mMainboardControl;
};
}

#endif /* !SI4684_H_ */
