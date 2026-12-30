/*
 * AlarmClock.cpp
 *
 *  Created on: Jun 24, 2013
 *      Author: koen
 */

#include "AlarmClock.h"
#include "lib/Light.h"
#include "lib/DABReceiver.h"
#include "lib/MainboardControl.h"
#include "AlarmManager.h"
#include <glog/logging.h>
#include <pthread.h>

namespace {
const int SNOOZE_TIME = 9 * 60; // Snooze interval: 9min
const int ALARM_TIME = 30 * 60; // Alarm time: 30 min
}

namespace App {

AlarmClock::AlarmClock(Hardware::I2C &i2c, Hardware::RTC &rtc, Hardware::DABReceiver & dabReceiver, const SystemConfig &systemConfig, AlarmManager &alarmManager, Hardware::MainboardControl &mainboardControl, const UnitConfig& unitConfig) :
	mUnitConfig(unitConfig),
	mKeyboard(i2c, unitConfig.mKeyboard, mainboardControl),
	mDABInfo(),
	mRadio(i2c, unitConfig.mAmplifier, dabReceiver),
	mAlarmManager(alarmManager),
	mMainboardControl(mainboardControl),
	mDisplay(i2c, rtc, mKeyboard, mAlarmManager, systemConfig.mHardwareRevision, unitConfig),
	mLight(nullptr),
	mLightMutex(),
	mClockState(ClockState::clkNormal),
	mAlarmMaintenanceThread(nullptr),
	mAlarmMaintenanceThreadRunning(false),
	mAlarmCounter(0),
	mAlarmVolume(0),
	mAlarmOff()
{
	mDisplay.signalClockState(mClockState);
	mKeyboard.registerKeyboardObserver(this);
	mKeyboard.registerKeyboardObserver(&mRadio);
	mKeyboard.registerKeyboardObserver(&mMainboardControl);
	mRadio.registerRadioObserver(&mDisplay);
	mRadio.registerRadioObserver(&mDABInfo);
	mAlarmManager.registerAlarmObserver(this);
}

AlarmClock::~AlarmClock()
{
	mAlarmManager.unRegisterAlarmObserver(this);
	stopAlarmMaintenanceThread(); // After unregistering, nobody can start it again

	mKeyboard.unRegisterKeyboardObserver(&mMainboardControl);
	mKeyboard.unRegisterKeyboardObserver(&mRadio);
	mKeyboard.unRegisterKeyboardObserver(this);
	mRadio.unRegisterRadioObserver(&mDisplay);
	mRadio.unRegisterRadioObserver(&mDABInfo);

	Hardware::Light* light;
	{
		std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
		light = mLight;
	}
	unRegisterLight(light);
}

// Never call the keyboard while holding mLightMutex. The keyboard calls its observers while holding its own mutex,
// they need the alarms, and a starting alarm needs mLightMutex: that would be a deadlock.

void AlarmClock::registerLight(Hardware::Light *light)
{
	if (light)
	{
		{
			std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
			mLight = light;
		}
		mKeyboard.registerKeyboardObserver(light);
	}
}

void AlarmClock::unRegisterLight(Hardware::Light *light)
{
	if (light)
	{
		mKeyboard.unRegisterKeyboardObserver(light);

		// After this, nobody uses the light anymore and it can be deleted
		std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
		mLight = nullptr;
	}
}

void AlarmClock::keyboardPressed(const Hardware::KeyboardInfo& keyboardInfo)
{
	if ((mClockState == ClockState::clkAlarm) || (mClockState == ClockState::clkSnooze))
	{
		if (keyboardInfo.mKeyInfo[KEY_LEFT].mShortPressed || keyboardInfo.mKeyInfo[KEY_LEFT].mLongPress)
		{
			LOG(INFO) << "Sending Alarm Off";
			mAlarmManager.sendAlarmOff();
		}

		if (keyboardInfo.mKeyInfo[KEY_CENTRAL_L].mShortPressed || keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mShortPressed)
		{
			if (mClockState == ClockState::clkAlarm)
			{
				mAlarmManager.sendAlarmSnooze();
			}
		}
	}
}

void AlarmClock::alarmNotify(int volume, bool smooth)
{
	LOG(INFO) << "Received alarmNotify, smooth= " << smooth;
	mAlarmVolume = volume;
	mAlarmOff = false;
	startAlarm(smooth);

	startAlarmMaintenanceThread();
}

std::string AlarmClock::name()
{
	return mUnitConfig.mName;
}

bool AlarmClock::hasRegisteredLight()
{
	std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);

	return mLight != nullptr;
}

bool AlarmClock::isAttached()
{
	return mKeyboard.isAttached();
}

void AlarmClock::alarmSnooze()
{
	if (mClockState == ClockState::clkAlarm)
	{
		// Reset before changing the state: after more than SNOOZE_TIME of alarm,
		// the maintenance thread would end the snooze immediately
		mAlarmCounter = 0;
		mClockState = ClockState::clkSnooze;
		mDisplay.signalClockState(mClockState);
		mRadio.pwrOff();

		std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);

		if (mLight)
		{
			mLight->pwrOff();
		}
	}
	else
	{
		LOG(WARNING) << "AlarmSnooze, but ClockState is :" << Hardware::toString(mClockState);
	}

}

void AlarmClock::alarmOff()
{
	LOG(INFO) << "Alarm off received";
	mAlarmOff = true;
}

UnitStatus AlarmClock::status()
{
	const Hardware::RadioInfo radio = mRadio.info();
	const Hardware::DABInfo dab = mDABInfo.info();

	UnitStatus result;
	result.mClockState = mClockState;
	result.mRadioOn = radio.mState == Hardware::RadioState::PwrOn;
	result.mVolume = radio.mVolume;
	// The receiver does not clear its texts when the radio stops
	result.mStation = result.mRadioOn ? dab.StationName : "";
	result.mRadioText = result.mRadioOn ? dab.Info : "";
	result.mSignal = result.mRadioOn ? dab.ReceiveLevel : 0;

	std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
	result.mHasLight = mLight != nullptr;
	result.mLightOn = mLight && mLight->isOn();
	result.mBrightness = mLight ? mLight->brightness() : 0;
	return result;
}

void AlarmClock::radioPower(bool on)
{
	const bool isOn = mRadio.info().mState == Hardware::RadioState::PwrOn;
	if (on && !isOn)
	{
		mRadio.pwrOn();
	}
	if (!on && isOn)
	{
		mRadio.pwrOff();
	}
}

void AlarmClock::radioVolume(int volume)
{
	mRadio.volume(volume);
}

bool AlarmClock::lightPower(bool on)
{
	std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
	if (!mLight)
	{
		return false;
	}
	if (on != mLight->isOn())
	{
		on ? mLight->pwrOn() : mLight->pwrOff();
	}
	return true;
}

bool AlarmClock::lightBrightness(int percent)
{
	std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);
	if (!mLight)
	{
		return false;
	}
	mLight->brightness(percent);
	return true;
}

void AlarmClock::startAlarm(bool smooth)
{
	mClockState = ClockState::clkAlarm;
	mDisplay.signalClockState(mClockState);

	mAlarmCounter = 0;

	mKeyboard.keyboardState(Hardware::KeyboardState::stAlarmActive);
	mRadio.pwrOn(smooth, mAlarmVolume);

	std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);

	if (mLight)
	{
		mLight->pwrOn(smooth);
	}
}

void AlarmClock::startAlarmMaintenanceThread()
{
	// Delete any previous running thread
	stopAlarmMaintenanceThread();

	mAlarmMaintenanceThreadRunning = true;

	mAlarmMaintenanceThread = new std::thread(&AlarmClock::alarmMaintenanceThread, this);
}

void AlarmClock::stopAlarmMaintenanceThread()
{
	mAlarmMaintenanceThreadRunning = false;

    if (mAlarmMaintenanceThread)
    {
    	mAlarmMaintenanceThread->join();

        delete mAlarmMaintenanceThread;
        mAlarmMaintenanceThread = nullptr;
    }
}

void AlarmClock::alarmMaintenanceThread()
{
	pthread_setname_np(pthread_self(), "AlarmClock");

	   while (mAlarmMaintenanceThreadRunning)
	   {
			std::this_thread::sleep_for(std::chrono::seconds(1));
			mAlarmCounter++;

			//If Alarm needs to be turned off, but we are in snooze state, force state to alarm so it turns off
			if (mAlarmOff && mClockState == ClockState::clkSnooze)
			{
				mClockState = ClockState::clkAlarm;
			}

			switch(mClockState)
			{
				case ClockState::clkNormal:
					break;
				case ClockState::clkAlarm:
				{
					if (mAlarmCounter >= ALARM_TIME || mAlarmOff)
					{
						mAlarmOff = false;
						mClockState = ClockState::clkNormal;
						mDisplay.signalClockState(mClockState);

						mKeyboard.keyboardState(Hardware::KeyboardState::stNormal);
						mRadio.pwrOff();

						std::lock_guard<std::recursive_mutex> lk_guard(mLightMutex);

						if (mLight)
						{
							mLight->pwrOff();
						}

						mAlarmMaintenanceThreadRunning = false;
					}
					break;
				}
				case ClockState::clkSnooze:
				{
					if (mAlarmCounter >= SNOOZE_TIME)
					{
						startAlarm(false);
					}

					break;
				}
			}
	   }

}
} /* namespace App */
