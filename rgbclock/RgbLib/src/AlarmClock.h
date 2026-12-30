/*
 * AlarmClock.h
 *
 *  Created on: Jun 24, 2013
 *      Author: koen
 */

#ifndef ALARMCLOCK_H_
#define ALARMCLOCK_H_
#include "AlarmObserverIf.h"
#include "RemoteUnitIf.h"

#include "lib/Keyboard.h"
#include "lib/KeyboardObserverIf.h"
#include "lib/Radio.h"
#include "lib/ClockDisplay.h"
#include "lib/MainboardControl.h"

#include "Config.h"

#include <stdint.h>
#include <atomic>

namespace Hardware
{
class I2C;
class RTC;
class MainboardControl;
class Light;
}

namespace App
{
class AlarmManager;

class AlarmClock : public Hardware::KeyboardObserverIf, public App::AlarmObserverIf, public App::RemoteUnitIf {
public:
	AlarmClock(Hardware::I2C &i2c, Hardware::RTC &rtc, Hardware::DABReceiver &DABReceiver, const SystemConfig &systemConfig, AlarmManager &alarmManager, Hardware::MainboardControl &mainboardControl, const UnitConfig& unitConfig);
	virtual ~AlarmClock();
	// Prevent copy constructor
	AlarmClock(const AlarmClock& source) = delete;

	void registerLight(Hardware::Light *light);
	void unRegisterLight(Hardware::Light *light);

	void keyboardPressed(const Hardware::KeyboardInfo& keyboardInfo);

	void alarmNotify(int volume, bool smooth);
	std::string name();

	bool hasRegisteredLight();
	bool isAttached();

	void alarmSnooze();
	void alarmOff();

	// RemoteUnitIf
	UnitStatus status();
	void radioPower(bool on);
	void radioVolume(int volume);
	bool lightPower(bool on);
	bool lightBrightness(int percent);

private:
	// Remembers what the receiver tells, for the remote control
	class DABInfoKeeper: public Hardware::RadioObserverIf
	{
	public:
		void radioDABUpdate(Hardware::DABInfo info)
		{
			std::lock_guard<std::mutex> lk_guard(mMutex);
			mInfo = info;
		}
		void radioStateUpdate(Hardware::RadioInfo radioInfo) {};
		Hardware::DABInfo info()
		{
			std::lock_guard<std::mutex> lk_guard(mMutex);
			return mInfo;
		}
	private:
		std::mutex mMutex;
		Hardware::DABInfo mInfo;
	};

	void startAlarm(bool smooth);

	void startAlarmMaintenanceThread();
	void stopAlarmMaintenanceThread();
	void alarmMaintenanceThread();

	const UnitConfig& mUnitConfig;
	Hardware::Keyboard mKeyboard;
	DABInfoKeeper mDABInfo; // Must outlive the radio
	Hardware::Radio mRadio;
	AlarmManager& mAlarmManager;
    Hardware::MainboardControl &mMainboardControl;
	Hardware::ClockDisplay mDisplay;
	Hardware::Light *mLight;
	std::recursive_mutex mLightMutex;
	std::atomic<ClockState> mClockState;
    std::thread* mAlarmMaintenanceThread;
    std::atomic_bool mAlarmMaintenanceThreadRunning;
    std::atomic_int mAlarmCounter;
    std::atomic_int mAlarmVolume;
	std::atomic_int mAlarmOff;
};

} /* namespace App */
#endif /* ALARMCLOCK_H_ */
