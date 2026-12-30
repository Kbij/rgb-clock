/*
 * ClockDisplay.h
 *
 *  Created on: Apr 28, 2013
 *      Author: koen
 */

#ifndef CLOCKDISPLAY_H_
#define CLOCKDISPLAY_H_
#include "LCDisplay.h"
#include "RadioObserverIf.h"
#include "KeyboardObserverIf.h"
#include "RDSInfo.h"
#include "LCDBacklight.h"
#include "Radio.h"
#include <string>
#include <vector>
#include <chrono>
#include <time.h>
#include <mutex>
#include <memory>

namespace App
{
class AlarmManager;
struct Alarm;
struct UnitConfig;

enum class ClockState
{
	clkNormal,
	clkAlarm,
	clkSnooze
};
}
namespace Hardware
{
class Keyboard;
class RTC;
class LCDisplayIf;

enum class DisplayState
{
	stNormal,
	stEditAlarms
};

enum class EditState
{
	edUndefined,
	edListAlarms,
	edConfirmDelete,
	edEditAlarm
};

enum class EditPos
{
	posEnable,
	posUnit,
	posHourT,
	posHourE,
	posMinT,
	posMinE,
	posOneTime,
	posDaySu,
	posDayMo,
	posDayTu,
	posDayWe,
	posDayTh,
	posDayFr,
	posDaySa,
	posVol
};

std::string toString(App::ClockState clockState);

class ClockDisplay : public RadioObserverIf, public Hardware::KeyboardObserverIf {
public:
	ClockDisplay(I2C &i2c, RTC &rtc, Keyboard& keyboard, App::AlarmManager &alarmManager, uint8_t hwrevision, const App::UnitConfig& unitConfig);
	virtual ~ClockDisplay();

	void signalClockState(App::ClockState state);

	void radioDABUpdate(DABInfo rdsInfo);
    void radioStateUpdate(RadioInfo radioInfo);

	void keyboardPressed(const KeyboardInfo& keyboardInfo);
private:

	void updateEditDisplay();
	void writeAlarm(int line, const App::Alarm& alarm);
	void exitEditAlarms();

	void drawVolume();
    void eraseVolume();
    void drawSignal();
    void eraseSignal();
    void drawRDS();
    void eraseRDS();
	void drawNTPState();


    void updateAlarmInfo();

	void startRefreshThread();
	void stopRefreshThread();

	void refreshThread();


	RTC& mRTC;
	LCDisplayIf* mLCDisplay;
	LCDBacklight mBackLight;
	Keyboard& mKeyboard;
	App::AlarmManager& mAlarmManager;

	std::atomic<DisplayState> mDisplayState;
	EditState mEditState;
	EditPos mEditPos;
    std::unique_ptr<std::thread> mRefreshThread;
    std::atomic_bool mRefreshThreadRunning;
    std::atomic_bool mForceRefresh;
    std::recursive_mutex mRadioInfoMutex;
    std::atomic_bool mRadioOn;
    std::string mRDSStationName;
    std::string mRDSText;
    std::vector<std::string> mRDSPages;
    std::chrono::steady_clock::time_point mRDSStart; // When the first page appeared
    int mReceiveLevel;
    int mVolume;
    const std::string mUnitName;
    unsigned int mAlarmEditIndex;
    bool mConfirmDelete;
    std::atomic<App::ClockState> mClockState;
    std::atomic_bool mUpdateEditDisplay;
    std::atomic_int mEditAlarmsTimer;
    // Protects the edit state and the alarm list in edit mode; never held while drawing
    std::mutex mEditMutex;
    bool mClearEditDisplay;

};
}
#endif /* CLOCKDISPLAY_H_ */
