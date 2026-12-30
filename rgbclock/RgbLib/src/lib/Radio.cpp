/*
 * Radio.cpp
 *
 *  Created on: Jun 12, 2013
 *      Author: koen
 */

#include "Radio.h"
#include "DABReceiver.h"
#include "I2C.h"
#include <glog/logging.h>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <pthread.h>

namespace Hardware
{
const int AUTO_OFF_MINUTES = 60;
const int STARTUP_VOLUME = 30;
const int SLOWUP_MINUTES = 5;
const int SLOW_VOLUME_START_VOLUME = 5;

Radio::Radio(I2C &i2c, uint8_t amplifierAddress, DABReceiver &dabReceiver):
	mI2C(i2c),
	mAplifierAddress(amplifierAddress),
	mDabReceiver(dabReceiver),
	mMaskRegister(0),
	mControlRegister(0),
	mCurrentVolume(STARTUP_VOLUME),
	mStoredVolume(STARTUP_VOLUME),
	mRadioObservers(),
	mRadioObserversMutex(),
	mRadioMutex(),
	mState(RadioState::PwrOff),
    mUpDownTimer(*this),
    mAutoPowerOffTimer(*this)
{
	mI2C.registerAddress(mAplifierAddress, "Amplifier");
	// Use BTL + Shutdown
	mControlRegister = 0b00010001;
	writeRegisters();
	mControlRegister = 0b00010001; // Shutdown
	writeRegisters();
}

Radio::~Radio()
{
	LOG(INFO) << "Radio destructor";
	if (mState == RadioState::PwrOn)
	{
		pwrOff();
	}
	LOG(INFO) << "Radio destructor exit";
}

void Radio::registerRadioObserver(RadioObserverIf *observer)
{
    if (observer)
    {
        std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);

        mRadioObservers.insert(observer);
    }
}

void Radio::unRegisterRadioObserver(RadioObserverIf *observer)
{
    if (observer)
    {
    	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);

        mRadioObservers.erase(observer);

        // When the radio is on, the receiver also knows this observer
        mDabReceiver.unRegisterRadioObserver(observer);
    }
}

void Radio::keyboardPressed(const KeyboardInfo& keyboardInfo)
{
	if ((keyboardInfo.mState == KeyboardState::stNormal) || (keyboardInfo.mState == KeyboardState::stAlarmActive))
	{
		if (mState == RadioState::PwrOn)
		{
			if (keyboardInfo.mKeyInfo[KEY_UP].mShortPressed || keyboardInfo.mKeyInfo[KEY_UP].mLongPress)
			{
				up(1);
				//if slowvolume up would be running -> stop
			    mUpDownTimer.cancelDimmer();
			}
			if (keyboardInfo.mKeyInfo[KEY_DOWN].mShortPressed || keyboardInfo.mKeyInfo[KEY_DOWN].mLongPress)
			{
				down(1);
				//if slowvolume up would be running -> stop
			    mUpDownTimer.cancelDimmer();
			}
		}
	}

	if (keyboardInfo.mState == KeyboardState::stNormal)
	{
		if (keyboardInfo.mKeyInfo[KEY_LEFT].mShortPressed)
		{
			switch (mState)
			{
				case RadioState::PwrOff: pwrOn();
					break;
				case RadioState::PwrOn : pwrOff();
					break;
				default: break;
			}

		}
	}
}

void Radio::pwrOn(bool smooth, int volume)
{
	LOG(INFO) << "Radio On, requested volume: " << volume << ", smooth: " << std::boolalpha << smooth;
	const bool slowUp = smooth && (volume > 0);

	// A slow volume up from a previous alarm must not continue
	mUpDownTimer.cancelDimmer();
	{
		std::lock_guard<std::recursive_mutex> lk_guard(mRadioMutex);

		registerFMReceiver();

		// The receiver is shared and counts its users: each radio may only count once
		if (mState != RadioState::PwrOn)
		{
			mDabReceiver.powerOn();
		}

		mState = RadioState::PwrOn;
		mControlRegister = 0b00010000; // PowerUp
		mCurrentVolume = SLOW_VOLUME_START_VOLUME;
		writeRegisters();

		if (!slowUp)
		{
			mCurrentVolume = volume > 0 ? volume : mStoredVolume;
			writeRegisters();
		}
	}

	// Starting a timer waits for its previous thread, and that thread can be waiting for mRadioMutex.
	// So never start the timers while holding mRadioMutex.
	if (slowUp)
	{
		mUpDownTimer.initiateUp(volume, SLOWUP_MINUTES * 60);
	}
	mAutoPowerOffTimer.startAutoPowerOff(AUTO_OFF_MINUTES);
}

void Radio::pwrOff()
{
	LOG(INFO) << "Radio Off";
    std::lock_guard<std::recursive_mutex> lk_guard(mRadioMutex);
    mAutoPowerOffTimer.cancelAutoPowerOff();
    mUpDownTimer.cancelDimmer();

    // Snooze followed by off arrives here twice
    if (mState != RadioState::PwrOn)
    {
    	return;
    }

    mStoredVolume = mCurrentVolume;

	mState = RadioState::PwrOff;
	mControlRegister = 0b00010001; // Shutdown
	writeRegisters();
	mDabReceiver.powerOff();

	unRegisterFMReceiver();
}

void Radio::volume(int volume)
{
	// A slow volume up from an alarm must not continue
	mUpDownTimer.cancelDimmer();

	std::lock_guard<std::recursive_mutex> lk_guard(mRadioMutex);
	mCurrentVolume = std::max(1, std::min(volume, 99));
	mStoredVolume = mCurrentVolume;
	if (mState == RadioState::PwrOn)
	{
		writeRegisters();
	}
}

RadioInfo Radio::info() const
{
	RadioInfo info;
	info.mState = mState;
	info.mVolume = mCurrentVolume;
	return info;
}

void Radio::up(int step)
{
    std::lock_guard<std::recursive_mutex> lk_guard(mRadioMutex);

	if ((mState == RadioState::PwrOn) && (mCurrentVolume < 99))
	{
		mCurrentVolume += 1;
		VLOG(3) << "Volume: " << (int) mCurrentVolume;
		writeRegisters();
	}
}

void Radio::down(int step)
{
    std::lock_guard<std::recursive_mutex> lk_guard(mRadioMutex);

	if ((mState == RadioState::PwrOn) && (mCurrentVolume > 1))
	{
		mCurrentVolume -= 1;
		VLOG(3) << "Volume: " << (int) mCurrentVolume;
		writeRegisters();
	}
}

void Radio::writeRegisters()
{
	double attenuation = 64 - static_cast<double>(mCurrentVolume)/100 * 64.0;
	uint8_t att =  static_cast<uint8_t>(ceil(attenuation));

	std::vector<uint8_t> registers;
	registers.push_back(att);
	registers.push_back(att);
	registers.push_back(att);
	registers.push_back(att);
	registers.push_back(mMaskRegister);
	registers.push_back(mControlRegister);

	mI2C.writeData(mAplifierAddress, registers);
	notifyObservers();
}

void Radio::notifyObservers()
{
	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);
    for (auto observer : mRadioObservers)
    {
    	RadioInfo info;
    	info.mVolume = mCurrentVolume;
    	info.mState = mState;
        observer->radioStateUpdate(info);
    }
}

void Radio::registerFMReceiver()
{
	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);
    for (auto observer : mRadioObservers)
    {
    	mDabReceiver.registerRadioObserver(observer);
    }
}

void Radio::unRegisterFMReceiver()
{
	std::lock_guard<std::recursive_mutex> lk_guard(mRadioObserversMutex);
    for (auto observer : mRadioObservers)
    {
    	mDabReceiver.unRegisterRadioObserver(observer);
    }
}
}
