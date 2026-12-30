/*
 * ClockDisplay.cpp
 *
 *  Created on: Apr 28, 2013
 *      Author: koen
 */

#include "ClockDisplay.h"
#include "I2C.h"
#include "RTC.h"
#include "Keyboard.h"
#include "AlarmManager.h"
#include "Config.h"
#include "LCDisplayIf.h"
#include "LCDisplay.h"
#include "FastLCDisplay.h"
#include "TextPages.h"
#include <algorithm>
#include <sstream>
#include <glog/logging.h>
#include <gflags/gflags.h>
#include <iostream>
#include <iomanip>
#include <pthread.h>

DEFINE_int32(textpagetime, 3000, "Radio text: milliseconds that each part of a long text is shown");

namespace {
const int LINESPACING = 8;
const int LINE1 = 0;
const int LINE2 = LINESPACING;
const int LINE3 = 2 * LINESPACING;
const int LINE4 = 3 * LINESPACING;

const int POS_ENABLE = 8;
const int POS_UNITNAME = 16;
const int POS_HOUR_T = 50;
const int POS_HOUR_E = 56;
const int POS_MIN_T = 64;
const int POS_MIN_E = 70;
const int POS_TYPE = 82;
const int POS_DAYS = 90;
const int POS_DAY_SU = 95;
const int POS_DAY_MO = 102;
const int POS_DAY_TU = 108;
const int POS_DAY_WE = 114;
const int POS_DAY_TH = 120;
const int POS_DAY_FR = 126;
const int POS_DAY_SA = 132;

const int POS_VOLUME = 148;

const int EDIT_TIMEOUT_MILLISECONDS = 1 * 60 * 1000;
const int THREAD_INTERVAL_MS = 250;
const int RDS_LENGTH = 26; // Characters on one line
}

namespace Hardware
{

ClockDisplay::ClockDisplay(I2C &i2c, RTC &rtc, Keyboard& keyboard, App::AlarmManager &alarmManager, uint8_t hwrevision, const App::UnitConfig& unitConfig) :
	mRTC(rtc),
	mLCDisplay(),
	mBackLight(i2c, hwrevision, unitConfig.mBackLight, unitConfig.mLightSensor),
	mKeyboard(keyboard),
	mAlarmManager(alarmManager),
	mDisplayState(DisplayState::stNormal),
	mEditState(EditState::edUndefined),
	mEditPos(EditPos::posEnable),
	mRefreshThread(nullptr),
	mRefreshThreadRunning(false),
	mForceRefresh(false),
	mRadioInfoMutex(),
	mRadioOn(false),
	mRDSStationName(),
	mRDSText(),
	mRDSPages(1),
	mRDSStart(),
	mReceiveLevel(0),
	mVolume(0),
	mUnitName(unitConfig.mName),
	mAlarmEditIndex(0),
	mConfirmDelete(false),
	mClockState(App::ClockState::clkNormal),
	mUpdateEditDisplay(false),
	mEditAlarmsTimer(0),
	mEditMutex(),
	mClearEditDisplay(false)
{
	mLCDisplay = new LCDisplay(i2c, unitConfig.mLCD);
//	mLCDisplay = new FastLCDisplay(i2c, 0x04); // ATmega display board (branch atmega-display-driver)

	mLCDisplay->initGraphic();
	mLCDisplay->clearGraphicDisplay();
	mLCDisplay->refresh();
	mKeyboard.registerKeyboardObserver(this);
	startRefreshThread();
}

ClockDisplay::~ClockDisplay()
{
	mKeyboard.unRegisterKeyboardObserver(this);
	stopRefreshThread();
	// When this unit was editing: leave the edit mode, otherwise all alarms remain blocked
	mAlarmManager.saveAlarms(mUnitName);
	mLCDisplay->clearGraphicDisplay();
	mLCDisplay->refresh();
	delete mLCDisplay;
}

void ClockDisplay::signalClockState(App::ClockState state)
{
	mClockState = state;
}

void ClockDisplay::radioDABUpdate(DABInfo rdsInfo)
{
    std::lock_guard<std::recursive_mutex> lk_guard(mRadioInfoMutex);
	if (mRDSStationName != rdsInfo.StationName)
	{
		mRDSStationName = rdsInfo.StationName;
		mRDSStationName = mRDSStationName.substr(0, 7);
		mRDSStationName.append(7 - mRDSStationName.size(), ' ');
	}

	if (mRDSText != rdsInfo.Info)
	{
		mRDSText = rdsInfo.Info;
		mRDSPages = splitPages(mRDSText, RDS_LENGTH);
		mRDSStart = std::chrono::steady_clock::now();
	}

	// Receive Max is 0..100
	mReceiveLevel = rdsInfo.ReceiveLevel;
	VLOG(3) << "mReceiveLevel: " << mReceiveLevel;
}

void ClockDisplay::radioStateUpdate(RadioInfo radioInfo)
{
    std::lock_guard<std::recursive_mutex> lk_guard(mRadioInfoMutex);

	mVolume = radioInfo.mVolume;
	mRadioOn = radioInfo.mState == RadioState::PwrOn;
}

void ClockDisplay::keyboardPressed(const KeyboardInfo& keyboardInfo)
{
	mBackLight.signalUserActivity();

	// Only change the state here; drawing is done by the refresh thread
	std::lock_guard<std::mutex> lk_guard(mEditMutex);

	if (keyboardInfo.mKeyInfo[KEY_LEFT].mLongPress && !(keyboardInfo.mKeyInfo[KEY_LEFT].mRepeat))
	{
		if (keyboardInfo.mState == KeyboardState::stNormal)
		{
			App::AlarmList* alarms = mAlarmManager.editAlarms(mUnitName);
			if (alarms)
			{
				mKeyboard.keyboardState(KeyboardState::stAlarmEdit);
				mAlarmEditIndex = 0;
				mEditState = EditState::edListAlarms;
				mEditPos = EditPos::posEnable;
				mEditAlarmsTimer = EDIT_TIMEOUT_MILLISECONDS;
				mUpdateEditDisplay = true;
				mDisplayState = DisplayState::stEditAlarms;
			}
		}
		else
			if (keyboardInfo.mState == KeyboardState::stAlarmEdit)
			{
				exitEditAlarms();
			}
	}

	if (mDisplayState == DisplayState::stEditAlarms)
	{
		mEditAlarmsTimer = EDIT_TIMEOUT_MILLISECONDS;
		App::AlarmList* alarms = mAlarmManager.alarmsInEdit(mUnitName);
		if (alarms)
		{
			if (mEditState == EditState::edListAlarms)
			{
				if (((keyboardInfo.mKeyInfo[KEY_CENTRAL_L].mLongPress && !keyboardInfo.mKeyInfo[KEY_CENTRAL_L].mRepeat) ||  (keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mLongPress && !keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mRepeat))
					&& (mAlarmEditIndex < alarms->size()))
				{
					LOG(INFO) << "Confirm delete";
					mClearEditDisplay = true;
					mEditState = EditState::edConfirmDelete;
					mConfirmDelete = false;

					mUpdateEditDisplay = true;
					return;
				}

				if (keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mShortPressed)
				{
					if (mAlarmEditIndex == alarms->size()) // add a new alarm
					{
						LOG(INFO) << "Add new alarm";
						App::Alarm alarm;
						alarms->push_back(alarm); // Add a new alarm
					}

					mEditPos = EditPos::posEnable;
					mEditState = EditState::edEditAlarm;

					// going from list alarm to edit individual alarm; clear screen
					mClearEditDisplay = true;

					mUpdateEditDisplay = true;
					return;
				}

				// Up and down must be interpresed in reverse order (be consistent with the display order in the list)
				if (keyboardInfo.mKeyInfo[KEY_DOWN].mShortPressed)
				{
					++mAlarmEditIndex;
					if (mAlarmEditIndex > alarms->size()) // last pos: new alarm
					{
						mAlarmEditIndex = alarms->size();
					}

					mUpdateEditDisplay = true;
					return;
				}

				if (keyboardInfo.mKeyInfo[KEY_UP].mShortPressed)
				{
					if (mAlarmEditIndex > 0)
					{
						--mAlarmEditIndex;
					}

					mUpdateEditDisplay = true;
					return;
				}
			}

			if (mEditState == EditState::edConfirmDelete)
			{
				if (keyboardInfo.mKeyInfo[KEY_DOWN].mShortPressed || keyboardInfo.mKeyInfo[KEY_UP].mShortPressed )
				{
					mConfirmDelete = ! mConfirmDelete;
					mUpdateEditDisplay = true;
					return;
				}
				if (keyboardInfo.mKeyInfo[KEY_CENTRAL_L].mShortPressed || keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mShortPressed )
				{
					if (mConfirmDelete)
					{
						alarms->erase(alarms->begin() + mAlarmEditIndex);
					}

					mAlarmEditIndex = 0;
					mEditState = EditState::edListAlarms;
					mEditPos = EditPos::posEnable;
					mUpdateEditDisplay = true;

					return;
				}
			}

			if (mEditState == EditState::edEditAlarm)
			{
				if (mAlarmEditIndex >= alarms->size())
				{
					LOG(ERROR) << "mAlarmIndex out of range (index: " << mAlarmEditIndex << ", alarmsize: " << alarms->size();
					return;
				}

				auto& alarm = (*alarms)[mAlarmEditIndex];

				// When you immediately edit a alarm after it was triggered
				alarm.mSignalled = false;
				if (keyboardInfo.mKeyInfo[KEY_CENTRAL_R].mShortPressed)
				{
					switch(mEditPos)
					{
						case EditPos::posEnable:
						{
							mEditPos = EditPos::posUnit;
							break;
						}
						case EditPos::posUnit:
						{
							mEditPos = EditPos::posHourT;
							break;
						}
						case EditPos::posHourT:
						{
							mEditPos = EditPos::posHourE;
							break;
						}
						case EditPos::posHourE:
						{
							mEditPos = EditPos::posMinT;
							break;
						}
						case EditPos::posMinT:
						{
							mEditPos = EditPos::posMinE;
							break;
						}
						case EditPos::posMinE:
						{
							mEditPos = EditPos::posOneTime;
							break;
						}
						case EditPos::posOneTime:
						{
							mEditPos = alarm.mAlarmType == App::AlarmType::Daily ? EditPos::posDaySu : EditPos::posVol;
							break;
						}
						case EditPos::posDaySu:
						{
							mEditPos = EditPos::posDayMo;
							break;
						}
						case EditPos::posDayMo:
						{
							mEditPos = EditPos::posDayTu;
							break;
						}
						case EditPos::posDayTu:
						{
							mEditPos = EditPos::posDayWe;
							break;
						}
						case EditPos::posDayWe:
						{
							mEditPos = EditPos::posDayTh;
							break;
						}
						case EditPos::posDayTh:
						{
							mEditPos = EditPos::posDayFr;
							break;
						}
						case EditPos::posDayFr:
						{
							mEditPos = EditPos::posDaySa;
							break;
						}
						case EditPos::posDaySa:
						{
							mEditPos = EditPos::posVol;
							break;
						}
						case EditPos::posVol:
						{
							mEditPos = EditPos::posEnable;
							mEditState = EditState::edListAlarms;
							mAlarmEditIndex = 0;
							break;
						}
					}

					mUpdateEditDisplay = true;
				}

				if (keyboardInfo.mKeyInfo[KEY_CENTRAL_L].mShortPressed)
				{
					switch(mEditPos)
					{
						case EditPos::posEnable:
						{
							mEditPos = EditPos::posEnable;
							mEditState = EditState::edListAlarms;
							mAlarmEditIndex = 0;
							break;
						}
						case EditPos::posUnit:
						{
							mEditPos = EditPos::posEnable;
							break;
						}
						case EditPos::posHourT:
						{
							mEditPos = EditPos::posUnit;
							break;
						}
						case EditPos::posHourE:
						{
							mEditPos = EditPos::posHourT;
							break;
						}
						case EditPos::posMinT:
						{
							mEditPos = EditPos::posHourE;
							break;
						}
						case EditPos::posMinE:
						{
							mEditPos = EditPos::posMinT;
							break;
						}
						case EditPos::posOneTime:
						{
							mEditPos = EditPos::posMinE;
							break;
						}
						case EditPos::posDaySu:
						{
							mEditPos = EditPos::posOneTime;
							break;
						}
						case EditPos::posDayMo:
						{
							mEditPos = EditPos::posDaySu;
							break;
						}
						case EditPos::posDayTu:
						{
							mEditPos = EditPos::posDayMo;
							break;
						}
						case EditPos::posDayWe:
						{
							mEditPos = EditPos::posDayTu;
							break;
						}
						case EditPos::posDayTh:
						{
							mEditPos = EditPos::posDayWe;
							break;
						}
						case EditPos::posDayFr:
						{
							mEditPos = EditPos::posDayTh;
							break;
						}
						case EditPos::posDaySa:
						{
							mEditPos = EditPos::posDayFr;
							break;
						}
						case EditPos::posVol:
						{
							mEditPos = alarm.mAlarmType == App::AlarmType::Daily ? EditPos::posDaySa : EditPos::posOneTime;
							break;
						}
					}

					mUpdateEditDisplay = true;
				}

				if (keyboardInfo.mKeyInfo[KEY_DOWN].mShortPressed)
				{
					switch(mEditPos)
					{
						case EditPos::posEnable: alarm.mEnabled = !alarm.mEnabled;
							break;
						case EditPos::posUnit:
						{
							alarm.mUnit = mAlarmManager.nextUnitName(alarm.mUnit);
							break;
						}
						case EditPos::posHourT:
						{
							alarm.mHour -=  10;
							if (alarm.mHour < 0)
							{
								alarm.mHour += 10;
							}
							break;
						}
						case EditPos::posHourE:
						{
							alarm.mHour -= 1;
							if (alarm.mHour < 0)
							{
								alarm.mHour += 1;
							}
							break;
						}
						case EditPos::posMinT:
						{
							alarm.mMinutes -= 10;
							if (alarm.mMinutes < 0)
							{
								alarm.mMinutes += 10;
							}
							break;
						}
						case EditPos::posMinE:
						{
							alarm.mMinutes -= 1;
							if (alarm.mMinutes < 0)
							{
								alarm.mMinutes += 1;
							}
							break;
						}
						case EditPos::posOneTime:
						{
							switch(alarm.mAlarmType)
							{
								case App::AlarmType::Daily:
								{
									alarm.mAlarmType = App::AlarmType::OnTimeSmooth;
									break;
								}
								case App::AlarmType::OnTimeSmooth:
								{
									alarm.mAlarmType = App::AlarmType::OnTimeLoud;
									break;
								}
								case App::AlarmType::OnTimeLoud:
								{
									alarm.mAlarmType = App::AlarmType::Daily;
									break;
								}
							}
							break;
						}
						case EditPos::posDaySu:
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Sunday] = !alarm.mDays[(int)Hardware::DayOfWeek::Sunday];
							break;
						}
						case EditPos::posDayMo:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Monday] = !alarm.mDays[(int)Hardware::DayOfWeek::Monday];
							break;
						}
						case EditPos::posDayTu:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Thuesday] = !alarm.mDays[(int)Hardware::DayOfWeek::Thuesday];
							break;
						}
						case EditPos::posDayWe:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Wednesday] = !alarm.mDays[(int)Hardware::DayOfWeek::Wednesday];
							break;
						}
						case EditPos::posDayTh:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Thursday] = !alarm.mDays[(int)Hardware::DayOfWeek::Thursday];
							break;
						}
						case EditPos::posDayFr:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Friday] = !alarm.mDays[(int)Hardware::DayOfWeek::Friday];
							break;
						}
						case EditPos::posDaySa:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Saturday] = !alarm.mDays[(int)Hardware::DayOfWeek::Saturday];
							break;
						}
						case EditPos::posVol:
						{
							alarm.mVolume -= 1;
							if (alarm.mVolume < 0)
							{
								alarm.mVolume += 1;
							}
							break;
						}
					}

					mUpdateEditDisplay = true;
				}

				if (keyboardInfo.mKeyInfo[KEY_UP].mShortPressed)
				{
					switch(mEditPos)
					{
						case EditPos::posEnable: alarm.mEnabled = !alarm.mEnabled;
							break;
						case EditPos::posUnit:
						{
							alarm.mUnit = mAlarmManager.nextUnitName(alarm.mUnit);
							break;
						}
						case EditPos::posHourT:
						{
							alarm.mHour += 10;
							if (alarm.mHour > 23)
							{
								alarm.mHour -= 10;
							}
							break;
						}
						case EditPos::posHourE:
						{
							alarm.mHour += 1;
							if (alarm.mHour > 23)
							{
								alarm.mHour -= 1;
							}
							break;
						}
						case EditPos::posMinT:
						{
							alarm.mMinutes += 10;
							if (alarm.mMinutes > 59)
							{
								alarm.mMinutes -= 10;
							}
							break;
						}
						case EditPos::posMinE:
						{
							alarm.mMinutes += 1;
							if (alarm.mMinutes > 59)
							{
								alarm.mMinutes -= 1;
							}
							break;
						}
						case EditPos::posOneTime:
						{
							switch(alarm.mAlarmType)
							{
								case App::AlarmType::Daily:
								{
									alarm.mAlarmType = App::AlarmType::OnTimeLoud;
									break;
								}
								case App::AlarmType::OnTimeLoud:
								{
									alarm.mAlarmType = App::AlarmType::OnTimeSmooth;
									break;
								}
								case App::AlarmType::OnTimeSmooth:
								{
									alarm.mAlarmType = App::AlarmType::Daily;
									break;
								}
							}
							break;
						}
						case EditPos::posDaySu:
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Sunday] = !alarm.mDays[(int)Hardware::DayOfWeek::Sunday];
							break;
						}
						case EditPos::posDayMo:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Monday] = !alarm.mDays[(int)Hardware::DayOfWeek::Monday];
							break;
						}
						case EditPos::posDayTu:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Thuesday] = !alarm.mDays[(int)Hardware::DayOfWeek::Thuesday];
							break;
						}
						case EditPos::posDayWe:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Wednesday] = !alarm.mDays[(int)Hardware::DayOfWeek::Wednesday];
							break;
						}
						case EditPos::posDayTh:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Thursday] = !alarm.mDays[(int)Hardware::DayOfWeek::Thursday];
							break;
						}
						case EditPos::posDayFr:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Friday] = !alarm.mDays[(int)Hardware::DayOfWeek::Friday];
							break;
						}
						case EditPos::posDaySa:;
						{
							alarm.mDays[(int)Hardware::DayOfWeek::Saturday] = !alarm.mDays[(int)Hardware::DayOfWeek::Saturday];
							break;
						}
						case EditPos::posVol:
						{
							alarm.mVolume += 1;
							if (alarm.mVolume > 99)
							{
								alarm.mVolume -= 1;
							}
							break;
						}
					}

					mUpdateEditDisplay = true;
				}
			}
		}

	}
}

void ClockDisplay::updateEditDisplay()
{
	// Copy everything, and release the mutex before drawing: drawing is slow and keys must not wait for it
	App::AlarmList alarms;
	EditState editState;
	EditPos editPos;
	unsigned int alarmEditIndex;
	bool confirmDelete;
	bool clearDisplay;
	{
		std::lock_guard<std::mutex> lk_guard(mEditMutex);
		App::AlarmList* currentAlarms = mAlarmManager.alarmsInEdit(mUnitName);
		if (!currentAlarms)
		{
			return;
		}
		alarms = *currentAlarms;
		editState = mEditState;
		editPos = mEditPos;
		alarmEditIndex = mAlarmEditIndex;
		confirmDelete = mConfirmDelete;
		clearDisplay = mClearEditDisplay;
		mClearEditDisplay = false;
	}

	if (clearDisplay)
	{
		mLCDisplay->rectangle(0, 0, 163, 63, false, true);
	}

	if (editState == EditState::edListAlarms)
	{
		mLCDisplay->rectangle(0, 0, 163, 63, false, true);
		unsigned int alarmIndex = alarmEditIndex;
		int line = 0;
		mLCDisplay->writeGraphicText(0, 0, ">", FontType::Terminal8);
		while (alarmIndex < alarms.size() && (line < 3))
		{
			auto alarm = alarms[alarmIndex];
			writeAlarm(line,alarm);
			++line;
			++alarmIndex;
		}
		mLCDisplay->writeGraphicText(POS_UNITNAME, line * LINESPACING, "Nieuw alarm                   ", FontType::Terminal8);

	}
	if (editState == EditState::edConfirmDelete)
	{
		int carretPos = confirmDelete ? 34: 86;
		mLCDisplay->writeGraphicText(20, 8, "Alarm verwijderen ?", FontType::Terminal8);
		mLCDisplay->writeGraphicText(20, 16, "  Ja      Nee", FontType::Terminal8);
		mLCDisplay->writeGraphicText(0, 24, "                                       ", FontType::Terminal8);
		mLCDisplay->writeGraphicText(carretPos, 24, "^", FontType::Terminal8);

	}
	if ((editState == EditState::edEditAlarm) && (alarmEditIndex < alarms.size()))
	{
		auto alarm = alarms[alarmEditIndex];
		writeAlarm(0,alarm);
		mLCDisplay->rectangle(0, 8, 163, 63, false, true);

		int carretPos = 0;
		switch (editPos)
		{
			case EditPos::posEnable: carretPos = POS_ENABLE;
				break;
			case EditPos::posUnit: carretPos = POS_UNITNAME;
				break;
			case EditPos::posHourT: carretPos = POS_HOUR_T;
				break;
			case EditPos::posHourE: carretPos = POS_HOUR_E;
				break;
			case EditPos::posMinT: carretPos = POS_MIN_T;
				break;
			case EditPos::posMinE: carretPos = POS_MIN_E;
				break;
			case EditPos::posOneTime: carretPos = POS_TYPE;
				break;
			case EditPos::posDaySu: carretPos = POS_DAY_SU;
				break;
			case EditPos::posDayMo: carretPos = POS_DAY_MO;
				break;
			case EditPos::posDayTu: carretPos = POS_DAY_TU;
				break;
			case EditPos::posDayWe: carretPos = POS_DAY_WE;
				break;
			case EditPos::posDayTh: carretPos = POS_DAY_TH;
				break;
			case EditPos::posDayFr: carretPos = POS_DAY_FR;
				break;
			case EditPos::posDaySa: carretPos = POS_DAY_SA;
				break;
			case EditPos::posVol: carretPos = POS_VOLUME;
				break;
		}
		mLCDisplay->writeGraphicText(carretPos, LINESPACING, "^", FontType::Terminal8);
	}

	mLCDisplay->refresh();
}

void ClockDisplay::writeAlarm(int line, const App::Alarm& alarm)
{
	mLCDisplay->writeGraphicText(POS_ENABLE, line * LINESPACING, alarm.mEnabled ? "1":"0", FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_UNITNAME, line * LINESPACING, alarm.mUnit == "" ? "     ": alarm.mUnit, FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_HOUR_T, line * LINESPACING, std::to_string((int) alarm.mHour / 10), FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_HOUR_E, line * LINESPACING, std::to_string(alarm.mHour % 10), FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_MIN_T, line * LINESPACING, std::to_string((int) alarm.mMinutes / 10 ), FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_MIN_E, line * LINESPACING, std::to_string(alarm.mMinutes % 10), FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_TYPE, line * LINESPACING, alarm.typeString(), FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_DAYS, line * LINESPACING, alarm.mAlarmType == App::AlarmType::Daily ? alarm.daysString() : "[       ]", FontType::Terminal8);
	mLCDisplay->writeGraphicText(POS_VOLUME, line * LINESPACING, std::to_string(alarm.mVolume) + " ", FontType::Terminal8);

}

// mEditMutex must be locked
void ClockDisplay::exitEditAlarms()
{
	mKeyboard.keyboardState(KeyboardState::stNormal);
	mAlarmManager.saveAlarms(mUnitName);
	mEditState = EditState::edListAlarms;
	mForceRefresh = true; // The refresh thread clears and redraws the display
	mDisplayState = DisplayState::stNormal;
}

void ClockDisplay::drawVolume()
{
	int volume;
	{
		std::lock_guard<std::recursive_mutex> lk_guard(mRadioInfoMutex);
		volume = std::min(mVolume, 100);
	}
	const uint8_t top = 10;
	const uint8_t bottom = 31;

	const double step = ((double)bottom - (double)top) / 100.0;

	uint8_t length = volume * step;

	// top part: clear
	mLCDisplay->rectangle(158, top, 159, 31-length - 1, false, false);
	// bottom part: set
	mLCDisplay->rectangle(158, 31-length, 159, 31, true, false);
}

void ClockDisplay::eraseVolume()
{
	mLCDisplay->rectangle(158, 10, 159, 31, false, false);
}

void ClockDisplay::drawSignal()
{
	int receiveLevel;
	{
		std::lock_guard<std::recursive_mutex> lk_guard(mRadioInfoMutex);
		receiveLevel = mReceiveLevel;
	}
	mLCDisplay->drawSignal(receiveLevel);
}

void ClockDisplay::eraseSignal()
{
	mLCDisplay->rectangle(156, 0, 159, 3, false, true);
}

void ClockDisplay::drawRDS()
{
	std::string stationName;
	std::string text;
	{
		std::lock_guard<std::recursive_mutex> lk_guard(mRadioInfoMutex);

		stationName = mRDSStationName;
		const auto shown = std::chrono::steady_clock::now() - mRDSStart;
		const auto pageTime = std::chrono::milliseconds(std::max(500, FLAGS_textpagetime));
		text = mRDSPages[(shown / pageTime) % mRDSPages.size()];
	}
	text.resize(RDS_LENGTH, ' ');

	// Never draw while holding mRadioInfoMutex: switching off the radio needs it
	mLCDisplay->writeGraphicText(0, 14, stationName, FontType::Terminal8);
	mLCDisplay->writeGraphicText(0, 24, text, FontType::Terminal8);
}

void ClockDisplay::eraseRDS()
{
	std::string stationName(7, ' ');
	mLCDisplay->writeGraphicText(0, 14, stationName, FontType::Terminal8);

	std::string localRDSText(26, ' ');
	mLCDisplay->writeGraphicText(0, 24, localRDSText, FontType::Terminal8);
}

void ClockDisplay::drawNTPState()
{
	mLCDisplay->drawNTPState(mRTC.isNTPSync());
}

void ClockDisplay::updateAlarmInfo()
{
	switch(mClockState)
	{
		case App::ClockState::clkNormal:
		{
			std::string nextAlarm = mAlarmManager.nextAlarm(mUnitName);
			if (nextAlarm != "")
			{
				mLCDisplay->writeGraphicText(0, 0, nextAlarm + " ", FontType::Terminal8);
			}
			else
			{
				// Erase
				mLCDisplay->writeGraphicText(0, 0, "      ", FontType::Terminal8);
			}

			break;
		}
		case App::ClockState::clkAlarm:
		{
			mLCDisplay->writeGraphicText(0, 0, "Alarm  ", FontType::Terminal8);
			break;
		}
		case App::ClockState::clkSnooze:
		{
			mLCDisplay->writeGraphicText(0, 0, "Snooze ", FontType::Terminal8);
			break;
		}

	}
}

void ClockDisplay::startRefreshThread()
{
	mRefreshThreadRunning = true;

    // create refresh thread object and start read thread
	mRefreshThread = std::unique_ptr<std::thread>(new std::thread(&ClockDisplay::refreshThread, this));
}

void ClockDisplay::stopRefreshThread()
{
	mRefreshThreadRunning = false;

    if (mRefreshThread)
    {
        // wait for alarm maintenance thread to finish and delete maintenance thread object
    	mRefreshThread->join();
        mRefreshThread.reset();
    }
}

void ClockDisplay::refreshThread()
{
	int prevMin = -1;
	pthread_setname_np(pthread_self(), "ClockDisplay");

    while (mRefreshThreadRunning == true)
    {
        // default sleep interval
        std::this_thread::sleep_for(std::chrono::milliseconds(THREAD_INTERVAL_MS));

        if (mDisplayState == DisplayState::stNormal)
        {
    		time_t rawTime;
    		struct tm timeInfo;

    		time(&rawTime);
    		localtime_r(&rawTime, &timeInfo); // localtime is not thread safe
    		const bool forceRefresh = mForceRefresh.exchange(false);
    		if (forceRefresh)
    		{
    			mLCDisplay->clearGraphicDisplay();
    		}
    		if ((timeInfo.tm_min != prevMin) || forceRefresh)
    		{
    			std::stringstream hourStream;
    			hourStream.width(2);
    			hourStream.fill('0');
    			hourStream << timeInfo.tm_hour;
    			mLCDisplay->writeGraphicText(44, 0, hourStream.str(), FontType::Verdana20);
    			mLCDisplay->writeGraphicText(90, 0, ":", FontType::Verdana20);

    			std::stringstream minStream;
    			minStream.width(2);
    			minStream.fill('0');
    			minStream << timeInfo.tm_min;
    			mLCDisplay->writeGraphicText(104,0, minStream.str(), FontType::Verdana20);

    		}

    		if (mRadioOn)
    		{
    	    	drawRDS();
    	    	drawVolume();
    	    	drawSignal();
    		}
    		else
    		{
    			eraseRDS();
    			eraseVolume();
    			eraseSignal();
    		}

    		prevMin = timeInfo.tm_min;

    		drawNTPState();
			// update Alarm info
    	    updateAlarmInfo();
    	    mLCDisplay->refresh();
        }
        else
        {
        	// Reset the flag before drawing, a key pressed while drawing needs a new update
        	if (mUpdateEditDisplay.exchange(false))
        	{
        		updateEditDisplay();
        	}

        	std::lock_guard<std::mutex> lk_guard(mEditMutex);
        	mEditAlarmsTimer -= THREAD_INTERVAL_MS;
			if ((mDisplayState == DisplayState::stEditAlarms) && (mEditAlarmsTimer <= 0))
			{
				exitEditAlarms();
			}
        }
    }
}
std::string toString(App::ClockState clockState)
{
	switch(clockState)
	{
		case App::ClockState::clkNormal: return "clkNormal";
		case App::ClockState::clkAlarm: return "clkAlarm";
		case App::ClockState::clkSnooze: return "clkSnooze";
	}

	return "unknown";
}
}
