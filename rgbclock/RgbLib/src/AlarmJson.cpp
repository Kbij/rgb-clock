/*
 * AlarmJson.cpp
 */

#include "AlarmJson.h"

#include <algorithm>

namespace
{
const char* const DAYS[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"}; // Same order as DayOfWeek

std::string typeToString(App::AlarmType type)
{
	switch (type)
	{
		case App::AlarmType::Daily: return "weekly";
		case App::AlarmType::OnTimeSmooth: return "once_smooth";
		case App::AlarmType::OnTimeLoud: return "once_loud";
	}
	return "";
}

bool intFromJson(const Json::Value& json, int max, int& value)
{
	if (!json.isInt() || (json.asInt() < 0) || (json.asInt() > max))
	{
		return false;
	}
	value = json.asInt();
	return true;
}
}

namespace App {

Json::Value alarmToJson(const Alarm& alarm)
{
	Json::Value result;
	result["id"] = alarm.mId;
	result["enabled"] = alarm.mEnabled;
	result["unit"] = alarm.mUnit;
	result["hour"] = alarm.mHour;
	result["minute"] = alarm.mMinutes;
	result["type"] = typeToString(alarm.mAlarmType);
	result["volume"] = alarm.mVolume;
	result["days"] = Json::Value(Json::arrayValue); // Also present when there are no days
	for (size_t i = 0; i < alarm.mDays.size(); ++i)
	{
		if (alarm.mDays[i]) result["days"].append(DAYS[i]);
	}
	return result;
}

bool alarmTypeFromJson(const Json::Value& json, AlarmType& type)
{
	for (const auto value : {AlarmType::Daily, AlarmType::OnTimeSmooth, AlarmType::OnTimeLoud})
	{
		if (json.isString() && (json.asString() == typeToString(value)))
		{
			type = value;
			return true;
		}
	}
	return false;
}

bool alarmDaysFromJson(const Json::Value& json, std::bitset<7>& days)
{
	if (!json.isArray())
	{
		return false;
	}
	std::bitset<7> result;
	for (const auto& day : json)
	{
		const auto found = std::find_if(std::begin(DAYS), std::end(DAYS), [&day](const char* name) { return day.isString() && (day.asString() == name); });
		if (found == std::end(DAYS))
		{
			return false;
		}
		result.set(found - std::begin(DAYS));
	}
	days = result;
	return true;
}

bool alarmFromJson(const Json::Value& json, Alarm& alarm)
{
	if (!json.isObject())
	{
		return false;
	}

	bool valid = true;
	if (json.isMember("id"))
	{
		if (json["id"].isString()) alarm.mId = json["id"].asString();
		else valid = false;
	}
	if (json.isMember("enabled"))
	{
		if (json["enabled"].isBool()) alarm.mEnabled = json["enabled"].asBool();
		else valid = false;
	}
	if (json.isMember("unit"))
	{
		if (json["unit"].isString()) alarm.mUnit = json["unit"].asString();
		else valid = false;
	}
	if (json.isMember("hour")) valid = intFromJson(json["hour"], 23, alarm.mHour) && valid;
	if (json.isMember("minute")) valid = intFromJson(json["minute"], 59, alarm.mMinutes) && valid;
	if (json.isMember("type")) valid = alarmTypeFromJson(json["type"], alarm.mAlarmType) && valid;
	if (json.isMember("days")) valid = alarmDaysFromJson(json["days"], alarm.mDays) && valid;
	if (json.isMember("volume")) valid = intFromJson(json["volume"], 99, alarm.mVolume) && valid;
	return valid;
}

} /* namespace App */
