/*
** RgbClock
** File description:
** DABReceiver
*/

#include "DABReceiver.h"
#include "Si4684.h"
#include "RadioObserverIf.h"
#include "MainboardControl.h"
#include "RadioText.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <glog/stl_logging.h>
#include <glog/logging.h>
#include <pthread.h>
#include <iostream>
#include <ostream>

namespace
{
const int MAX_LABEL_ATTEMPTS = 20; // One each 500 ms
}

namespace Hardware
{

DABReceiver::DABReceiver(Si4684* siChip, Hardware::MainboardControl* mainboardControl, uint8_t frequencyIndex, uint32_t serviceId, uint32_t componentId, const DABReceiverTimes& times) :
	mSiChip(siChip),
	mMainboardControl(mainboardControl),
	mFrequencyIndex(frequencyIndex),
	mServiceId(serviceId),
	mComponentId(componentId),
	mTimes(times),
	mPowerCounter(0),
	mPowerMutex(),
	mPowerState(DABPowerState::Unknown),
	mReceiverMutex(),
	mReadThread(nullptr),
	mReadThreadRunning(false),
	mRadioObservers(),
	mRadioObserversMutex()
{
    std::lock_guard<std::mutex> lk_guard(mPowerMutex);
	if (mMainboardControl) mMainboardControl->selectInput(InputSelection::RadioIn);
    mPowerCounter = 0;
}

DABReceiver::~DABReceiver()
{
	powerOff();
	LOG(INFO) << "DABReceiver destructor exit";
}

void DABReceiver::registerRadioObserver(RadioObserverIf *observer)
{
    if (observer)
    {
        std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);

        mRadioObservers.insert(observer);
    }
}

void DABReceiver::unRegisterRadioObserver(RadioObserverIf *observer)
{
    if (observer)
    {
    	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);

        mRadioObservers.erase(observer);
    }
}

void DABReceiver::serviceScan()
{
	std::cout << "Scanning DAB Channels." << std::endl;
	auto frequencyList = mSiChip->getFrequencyList();
	std::cout << frequencyList.mFrequencies.size() << " Channels found." << std::endl;

	for(int index = 0;index < frequencyList.mFrequencies.size() ; ++index)
	{
		auto tuneResponse = mSiChip->tuneFrequencyIndex(index);
		if (tuneResponse.VALID)
		{
			std::cout << "Frequency: " << (double) frequencyList.mFrequencies[index]/1000 << " Mhz (index: " << index << "), RSSI: " << (int) tuneResponse.RSSI << std::endl;

			auto serviceList = mSiChip->getServices();
			std::cout  << "Services: " << std::endl;// <<  serviceList.toString() << std::endl;
			for(const auto& service: serviceList.mServices)
			{
				std::cout << service.ServiceId << ": " << service.Label << " (Component(s): ";
				for (const auto& component: service.Components)
				{
					std::cout << (int) component << " ";
				}
				std::cout << ")" << std::endl;

			}
			std::cout  <<"==========================================================================" << std::endl;
		}
		else
		{
			// std::cout << "Frequency: " << (double) frequencyList.mFrequencies[index]/1000 << " Mhz (index: " << index << "): Empty" << std::endl;
			// std::cout  <<"==========================================================================" << std::endl;
		}
		
	}
}

bool DABReceiver::powerOn()
{
	LOG(INFO) << "PowerOn";
    std::lock_guard<std::mutex> lk_guard(mPowerMutex);
    if (mPowerCounter == 0)
    {
    	internalPowerOn();
    }
    mPowerCounter++;

    return true;
}

bool DABReceiver::powerOff()
{
	LOG(INFO) << "PowerOff";
    std::lock_guard<std::mutex> lk_guard(mPowerMutex);

	//last one switches off
    if (mPowerCounter <= 1)
    {
    	internalPowerOff();
		mPowerCounter = 0;
    }
	else
	{
    	mPowerCounter--;
	}
    return true;
}

bool DABReceiver::internalPowerOn()
{
	LOG(INFO) << "Internal PowerOn";
    std::lock_guard<std::recursive_mutex> lk_guard(mReceiverMutex);

	startReadThread();
	return true;
}

bool DABReceiver::internalPowerOff()
{
	LOG(INFO) << "Internal PowerOff";
	stopReadThread();

    std::lock_guard<std::recursive_mutex> lk_guard(mReceiverMutex);
	switch (mPowerState)
	{
		case DABPowerState::PowerOff : return true;
		case DABPowerState::PowerOn :
			// if (!waitForCTS())
			// {
			// 	return false;
			// }; // No break is intended
		default:
			// std::vector<uint8_t> powerdownResponse(1);
			// mI2C.readWriteData(mAddress, std::vector<uint8_t>({POWER_DOWN}), powerdownResponse);
			// LOG(INFO) << "POWER_DOWN Status: " << std::hex << "0x" << (int) powerdownResponse[0];

		break;
	}
	return true;
}

void DABReceiver::startReadThread()
{
	mReadThreadRunning = true;

    // create read thread object and start read thread
	mReadThread = std::unique_ptr<std::thread>(new std::thread(&DABReceiver::readThread, this));
}

void DABReceiver::stopReadThread()
{
	mReadThreadRunning = false;

    if (mReadThread)
    {
        // wait for alarm maintenance thread to finish and delete maintenance thread object
    	mReadThread->join();
        mReadThread.reset();
    }
}

void DABReceiver::showInfo(const std::string& stationName, const std::string& info)
{
	mDABInfo.StationName = stationName;
	mDABInfo.Info = info;
	notifyObservers();
}

bool DABReceiver::tuneAndStart()
{
	const auto status = mSiChip->tuneFrequencyIndex(mFrequencyIndex, [this]() { return !mReadThreadRunning; });
	if (!mReadThreadRunning)
	{
		return false;
	}
	if (!status.VALID)
	{
		LOG(WARNING) << "Tune frequency failed";
		return false;
	}
	if (!mSiChip->startService(mServiceId, mComponentId))
	{
		LOG(WARNING) << "Service not found";
		return false;
	}
	LOG(INFO) << "Radio started, RSSI: " << (int) status.RSSI << ", SNR: " << (int) status.SNR << ", FIC quality: " << (int) status.FIC_QUALITY;
	return true;
}

void DABReceiver::readThread()
{
	using Clock = std::chrono::steady_clock;
	using std::chrono::milliseconds;

	pthread_setname_np(pthread_self(), "DAB Receiver");
	showInfo("Tune...", "Search Station");

	std::string stationLabel;
	std::string shortName;
	int labelAttempts = 0;
	bool started = false;
	bool qualitySeen = false; // The chip did report a reception quality since the start
	Clock::time_point nextTune = Clock::now();
	Clock::time_point nextCheck;
	Clock::time_point lastReception;

    while (mReadThreadRunning)
    {
		if (mSiChip && !started && (Clock::now() >= nextTune))
		{
			started = tuneAndStart();
			if (!mReadThreadRunning)
			{
				break;
			}
			if (started)
			{
				labelAttempts = 0;
				qualitySeen = false;
				lastReception = Clock::now();
				nextCheck = lastReception + milliseconds(mTimes.mReceptionCheckMs);
				showInfo(shortName, stationLabel);
			}
			else
			{
				// An alarm may not remain silent: keep trying
				nextTune = Clock::now() + milliseconds(mTimes.mRetryMs);
				mDABInfo.ReceiveLevel = 0;
				showInfo("", "No reception, retrying");
			}
		}

        std::this_thread::sleep_for(milliseconds(mTimes.mPollMs));
		if (!started || !mReadThreadRunning)
		{
			continue;
		}

		auto status = mSiChip->getStatus();
		if (status.DSRV_INT)
		{
			auto serviceData = mSiChip->getServiceData();

			std::string text;
			if (decodeRadioText(serviceData.mPayload, serviceData.BYTE_COUNT, text))
			{
				VLOG(1) << "Info: " << text << " (prefix: " << std::hex << (int) serviceData.mPayload[0] << " " << (int) serviceData.mPayload[1] << std::dec << ")";
				mDABInfo.Info = text.empty() ? stationLabel : text;
				notifyObservers();
			}
		}

		// The list of services can arrive later than the audio
		if (stationLabel.empty() && (labelAttempts < MAX_LABEL_ATTEMPTS))
		{
			++labelAttempts;
			stationLabel = findStationLabel();
			if (!stationLabel.empty())
			{
				shortName = findShortName(stationLabel);
				VLOG(1) << "Station: " << stationLabel << ", short name: " << shortName;
				// Show the complete name until the first text arrives
				showInfo(shortName, mDABInfo.Info.empty() ? stationLabel : mDABInfo.Info);
			}
		}

		auto rssiInfo = mSiChip->getRssi();
		mDABInfo.ReceiveLevel = rssiInfo.RSSI_HIGH > 64 ? 100 : rssiInfo.RSSI_HIGH * 100 / 64;

		if (Clock::now() >= nextCheck)
		{
			const auto reception = mSiChip->getDigiradStatus();
			const auto now = Clock::now();
			nextCheck = now + milliseconds(mTimes.mReceptionCheckMs);
			qualitySeen = qualitySeen || (reception.FIC_QUALITY > 0);
			// Only trust the quality when it was reported before: never interrupt a playing radio without reason
			if ((reception.FIC_QUALITY > 0) || !qualitySeen)
			{
				lastReception = now;
			}
			else if (now - lastReception >= milliseconds(mTimes.mReceptionLostMs))
			{
				LOG(WARNING) << "Reception lost, tune again";
				mSiChip->stopService(mServiceId, mComponentId);
				started = false;
				nextTune = now;
				mDABInfo.ReceiveLevel = 0;
				showInfo("", "No reception, retrying");
			}
		}
    }

	if (started) mSiChip->stopService(mServiceId, mComponentId);
}

// The broadcaster chooses this name of maximum 8 letters, for small displays
std::string DABReceiver::findShortName(const std::string& stationLabel)
{
	const auto info = mSiChip->getServiceInfo(mServiceId);
	const std::string shortName = dabToAscii(info.shortLabel(), info.CHARSET);
	return shortName.empty() ? stationLabel : shortName;
}

std::string DABReceiver::findStationLabel()
{
	const auto services = mSiChip->getServices();
	for (const auto& service : services.mServices)
	{
		if (service.ServiceId == mServiceId)
		{
			return dabToAscii(service.Label, CHARSET_EBU_LATIN);
		}
	}
	return "";
}

void DABReceiver::notifyObservers()
{
	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);
    for (auto observer : mRadioObservers)
    {
		observer->radioDABUpdate(mDABInfo);
    }
}
}
