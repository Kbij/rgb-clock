/*
** RgbClock
** File description:
** DABReceiver
*/

#ifndef DABRECEIVER_H_
#define DABRECEIVER_H_

#include "RadioObserverIf.h"
#include "DABInfo.h"
#include <stdint.h>
#include <mutex>
#include <atomic>
#include <thread>
#include <set>
#include <memory>
#include <vector>
#include <string>

namespace Hardware
{
class Radio;
class Si4684;
class MainboardControl;

enum class DABPowerState
{
	Unknown,
	PowerOn,
	PowerOff,

};

struct DABReceiverTimes
{
	int mPollMs = 500;
	int mRetryMs = 5000;           // Between two attempts to tune
	int mReceptionCheckMs = 2000;
	int mReceptionLostMs = 10000;  // Without any reception, before tuning again
};

class DABReceiver
{
public:
	DABReceiver(Si4684* siChip, Hardware::MainboardControl* mainboardControl, uint8_t frequencyIndex, uint32_t serviceId, uint32_t componentId, const DABReceiverTimes& times = DABReceiverTimes());
	virtual ~DABReceiver();

	void serviceScan();
    
    bool powerOn();
	bool powerOff();

	void registerRadioObserver(RadioObserverIf *observer);
    void unRegisterRadioObserver(RadioObserverIf *observer);

private:


	bool internalPowerOn();
	bool internalPowerOff();
	
	void startReadThread();
	void stopReadThread();
	void readThread();
	bool tuneAndStart();
	void showInfo(const std::string& stationName, const std::string& info);

	std::string findShortName(const std::string& stationLabel);
	std::string findStationLabel(); // Empty when not (yet) known
	void notifyObservers();

	Si4684* mSiChip;
	Hardware::MainboardControl* mMainboardControl;
	uint8_t mFrequencyIndex;
	uint32_t mServiceId;
	uint32_t mComponentId;
	const DABReceiverTimes mTimes;
	int mPowerCounter;
	std::mutex mPowerMutex;
	DABPowerState mPowerState;
    std::recursive_mutex mReceiverMutex;
    std::unique_ptr<std::thread> mReadThread;
    std::atomic_bool mReadThreadRunning;
    std::set<RadioObserverIf*> mRadioObservers;
	DABInfo mDABInfo;
    std::recursive_mutex mRadioObserversMutex;
};
}
#endif /* !DABRECEIVER_H_ */
