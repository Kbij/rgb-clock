/*
 * RemoteControl.cpp
 */

#include "RemoteControl.h"
#include "AlarmManager.h"
#include "UnitRegistry.h"
#include "lib/ClockDisplay.h"
#include "lib/JsonText.h"

#include <json/json.h>
#include <glog/logging.h>
#include <algorithm>
#include <ctime>

namespace
{
const size_t MAX_ALARMS = 50;
const size_t MAX_ID_LENGTH = 64;
const char* const DAYS[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"}; // Same order as DayOfWeek

struct RemoteError
{
	std::string mCode;
	std::string mMessage;
};

const Json::Value& argument(const Json::Value& args, const std::string& name)
{
	if (!args.isMember(name))
	{
		throw RemoteError{"invalid_argument", "'" + name + "' is missing"};
	}
	return args[name];
}

std::string stringArgument(const Json::Value& args, const std::string& name)
{
	const Json::Value& value = argument(args, name);
	if (!value.isString())
	{
		throw RemoteError{"invalid_argument", "'" + name + "' must be a string"};
	}
	return value.asString();
}

bool boolArgument(const Json::Value& args, const std::string& name)
{
	const Json::Value& value = argument(args, name);
	if (!value.isBool())
	{
		throw RemoteError{"invalid_argument", "'" + name + "' must be true or false"};
	}
	return value.asBool();
}

int intArgument(const Json::Value& args, const std::string& name, int min, int max)
{
	const Json::Value& value = argument(args, name);
	if (!value.isInt() || (value.asInt() < min) || (value.asInt() > max))
	{
		throw RemoteError{"invalid_argument", "'" + name + "' must be an integer from " + std::to_string(min) + " to " + std::to_string(max)};
	}
	return value.asInt();
}

std::string idArgument(const Json::Value& args)
{
	const std::string id = stringArgument(args, "id");
	const bool valid = !id.empty() && (id.size() <= MAX_ID_LENGTH) && std::all_of(id.begin(), id.end(), [](char c)
	{
		return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '-');
	});
	if (!valid)
	{
		throw RemoteError{"invalid_argument", "'id' must have 1 to 64 letters, digits or '-'"};
	}
	return id;
}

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

App::AlarmType typeArgument(const Json::Value& args)
{
	const std::string type = stringArgument(args, "type");
	for (const auto value : {App::AlarmType::Daily, App::AlarmType::OnTimeSmooth, App::AlarmType::OnTimeLoud})
	{
		if (type == typeToString(value))
		{
			return value;
		}
	}
	throw RemoteError{"invalid_argument", "'type' must be weekly, once_smooth or once_loud"};
}

std::bitset<7> daysArgument(const Json::Value& args)
{
	const Json::Value& days = argument(args, "days");
	if (!days.isArray())
	{
		throw RemoteError{"invalid_argument", "'days' must be an array"};
	}
	std::bitset<7> result;
	for (const auto& day : days)
	{
		const auto found = std::find_if(std::begin(DAYS), std::end(DAYS), [&day](const char* name) { return day.isString() && (day.asString() == name); });
		if (found == std::end(DAYS))
		{
			throw RemoteError{"invalid_argument", "'days' may only contain sun, mon, tue, wed, thu, fri and sat"};
		}
		result.set(found - std::begin(DAYS));
	}
	return result;
}

// Only changes the fields that are present
void applyAlarm(const Json::Value& args, const std::vector<std::string>& units, App::Alarm& alarm)
{
	const App::Alarm previous = alarm;
	if (args.isMember("enabled")) alarm.mEnabled = boolArgument(args, "enabled");
	if (args.isMember("hour")) alarm.mHour = intArgument(args, "hour", 0, 23);
	if (args.isMember("minute")) alarm.mMinutes = intArgument(args, "minute", 0, 59);
	if (args.isMember("type")) alarm.mAlarmType = typeArgument(args);
	if (args.isMember("days")) alarm.mDays = daysArgument(args);
	if (args.isMember("volume")) alarm.mVolume = intArgument(args, "volume", 1, 99);
	if (args.isMember("unit"))
	{
		alarm.mUnit = stringArgument(args, "unit");
		if (!alarm.mUnit.empty() && (std::find(units.begin(), units.end(), alarm.mUnit) == units.end()))
		{
			throw RemoteError{"unknown_unit", "Unit '" + alarm.mUnit + "' does not exist"};
		}
	}

	// An alarm that just did ring may not ring again after, for example, a new volume
	if ((alarm.mHour != previous.mHour) || (alarm.mMinutes != previous.mMinutes))
	{
		alarm.mSignalled = false;
	}
}

Json::Value alarmToJson(const App::Alarm& alarm)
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

std::string clockStateToString(App::ClockState state)
{
	switch (state)
	{
		case App::ClockState::clkNormal: return "normal";
		case App::ClockState::clkAlarm: return "ringing";
		case App::ClockState::clkSnooze: return "snooze";
	}
	return "";
}

Json::Value unitToJson(const std::string& name, App::AlarmManager& alarmManager, App::UnitRegistry& registry)
{
	Json::Value result;
	result["name"] = name;
	result["alarmState"] = "normal";
	result["nextAlarm"] = Json::nullValue;
	result["radio"] = Json::nullValue;
	result["light"] = Json::nullValue;

	App::UnitStatus status = App::UnitStatus();
	const bool connected = registry.withUnit(name, [&status](App::RemoteUnitIf& unit) { status = unit.status(); });
	result["connected"] = connected;
	if (!connected)
	{
		return result;
	}

	result["alarmState"] = clockStateToString(status.mClockState);
	const std::string nextAlarm = alarmManager.nextAlarm(name);
	if (!nextAlarm.empty())
	{
		result["nextAlarm"] = nextAlarm;
	}

	Json::Value& radio = result["radio"];
	radio["on"] = status.mRadioOn;
	radio["volume"] = status.mVolume;
	radio["station"] = status.mStation;
	radio["text"] = status.mRadioText;
	radio["signal"] = status.mSignal;

	if (status.mHasLight)
	{
		Json::Value& light = result["light"];
		light["on"] = status.mLightOn;
		light["brightness"] = status.mBrightness;
	}
	return result;
}

Json::Value createState(App::AlarmManager& alarmManager, App::UnitRegistry& registry)
{
	Json::Value result;
	bool editing = false;
	result["alarms"] = Json::Value(Json::arrayValue);
	for (const auto& alarm : alarmManager.alarms(editing))
	{
		result["alarms"].append(alarmToJson(alarm));
	}
	result["alarmsLocked"] = editing;

	result["units"] = Json::Value(Json::arrayValue);
	for (const auto& name : alarmManager.units())
	{
		result["units"].append(unitToJson(name, alarmManager, registry));
	}
	return result;
}

void updateAlarms(App::AlarmManager& alarmManager, const std::function<bool(App::AlarmList&)>& update)
{
	switch (alarmManager.updateAlarms(update))
	{
		case App::AlarmUpdateResult::Ok:
			return;
		case App::AlarmUpdateResult::Busy:
			throw RemoteError{"busy", "The alarms are being edited on a clock"};
		case App::AlarmUpdateResult::SaveFailed:
			throw RemoteError{"save_failed", "The alarms could not be saved"};
		case App::AlarmUpdateResult::Rejected:
			throw RemoteError{"internal", "Update rejected"};
	}
}

App::AlarmList::iterator findAlarm(App::AlarmList& alarms, const std::string& id)
{
	return std::find_if(alarms.begin(), alarms.end(), [&id](const App::Alarm& alarm) { return alarm.mId == id; });
}

void addAlarm(App::AlarmManager& alarmManager, const Json::Value& args)
{
	App::Alarm alarm;
	alarm.mId = idArgument(args);
	for (const char* const required : {"hour", "minute", "type"})
	{
		argument(args, required);
	}
	applyAlarm(args, alarmManager.units(), alarm);

	updateAlarms(alarmManager, [&alarm](App::AlarmList& alarms)
	{
		auto existing = findAlarm(alarms, alarm.mId);
		if (existing != alarms.end())
		{
			// Sent again, because the response was lost
			alarm.mSignalled = existing->mSignalled;
			*existing = alarm;
			return true;
		}
		if (alarms.size() >= MAX_ALARMS)
		{
			throw RemoteError{"too_many_alarms", "Maximum " + std::to_string(MAX_ALARMS) + " alarms"};
		}
		alarms.push_back(alarm);
		return true;
	});
}

void updateAlarm(App::AlarmManager& alarmManager, const Json::Value& args)
{
	const std::string id = idArgument(args);
	updateAlarms(alarmManager, [&](App::AlarmList& alarms)
	{
		auto alarm = findAlarm(alarms, id);
		if (alarm == alarms.end())
		{
			throw RemoteError{"not_found", "This alarm does not exist anymore"};
		}
		App::Alarm changed = *alarm;
		applyAlarm(args, alarmManager.units(), changed);
		*alarm = changed;
		return true;
	});
}

void deleteAlarm(App::AlarmManager& alarmManager, const Json::Value& args)
{
	const std::string id = idArgument(args);
	updateAlarms(alarmManager, [&id](App::AlarmList& alarms)
	{
		auto alarm = findAlarm(alarms, id);
		if (alarm != alarms.end())
		{
			alarms.erase(alarm);
		}
		return true;
	});
}

void withUnit(App::UnitRegistry& registry, const Json::Value& args, const std::function<void(App::RemoteUnitIf&)>& action)
{
	const std::string name = stringArgument(args, "unit");
	if (!registry.withUnit(name, action))
	{
		throw RemoteError{"unit_not_connected", "Unit '" + name + "' is not connected"};
	}
}

void setRadio(App::UnitRegistry& registry, const Json::Value& args)
{
	const bool hasOn = args.isMember("on");
	const bool hasVolume = args.isMember("volume");
	const bool on = hasOn && boolArgument(args, "on");
	const int volume = hasVolume ? intArgument(args, "volume", 1, 99) : 0;
	withUnit(registry, args, [&](App::RemoteUnitIf& unit)
	{
		// Same as the keys of the clock: during an alarm the radio is the alarm
		if (hasOn && (unit.status().mClockState != App::ClockState::clkNormal))
		{
			throw RemoteError{"alarm_active", "Use alarm.stop or alarm.snooze during an alarm"};
		}
		if (hasVolume) unit.radioVolume(volume);
		if (hasOn) unit.radioPower(on);
	});
}

void setLight(App::UnitRegistry& registry, const Json::Value& args)
{
	const bool hasOn = args.isMember("on");
	const bool hasBrightness = args.isMember("brightness");
	const bool on = hasOn && boolArgument(args, "on");
	const int brightness = hasBrightness ? intArgument(args, "brightness", 1, 100) : 0;
	withUnit(registry, args, [&](App::RemoteUnitIf& unit)
	{
		bool hasLight = unit.status().mHasLight;
		if (hasLight && hasBrightness) hasLight = unit.lightBrightness(brightness);
		if (hasLight && hasOn) hasLight = unit.lightPower(on);
		if (!hasLight)
		{
			throw RemoteError{"no_light", "This unit has no light"};
		}
	});
}

// Without an alarm these do nothing, so a command that arrives late has no effect on the next alarm
bool alarmActive(App::AlarmManager& alarmManager, App::UnitRegistry& registry)
{
	bool active = false;
	for (const auto& name : alarmManager.units())
	{
		registry.withUnit(name, [&active](App::RemoteUnitIf& unit)
		{
			active = active || (unit.status().mClockState != App::ClockState::clkNormal);
		});
	}
	return active;
}

std::string localTime()
{
	char buffer[32];
	struct tm timeInfo;
	const time_t now = time(nullptr);
	localtime_r(&now, &timeInfo);
	strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &timeInfo);
	return buffer;
}

Json::Value execute(const std::string& command, const Json::Value& args, App::AlarmManager& alarmManager, App::UnitRegistry& units, const std::string& version)
{
	Json::Value result(Json::objectValue);
	if (command == "ping")
	{
		result["time"] = localTime();
		result["version"] = version;
		return result;
	}
	if (command == "state.get") return createState(alarmManager, units);

	VLOG(1) << "Remote command: " << command << " " << Hardware::jsonToText(args);
	if (command == "alarm.add") addAlarm(alarmManager, args);
	else if (command == "alarm.update") updateAlarm(alarmManager, args);
	else if (command == "alarm.delete") deleteAlarm(alarmManager, args);
	else if (command == "alarm.stop") { if (alarmActive(alarmManager, units)) alarmManager.sendAlarmOff(); }
	else if (command == "alarm.snooze") { if (alarmActive(alarmManager, units)) alarmManager.sendAlarmSnooze(); }
	else if (command == "radio.set") setRadio(units, args);
	else if (command == "light.set") setLight(units, args);
	else throw RemoteError{"unknown_command", "Unknown command '" + command + "'"};
	return result;
}
}

namespace App {

RemoteControl::RemoteControl(AlarmManager& alarmManager, UnitRegistry& units, const std::string& version):
	mAlarmManager(alarmManager),
	mUnits(units),
	mVersion(version)
{
}

std::string RemoteControl::handleRequest(const std::string& text)
{
	Json::Value response;
	response["type"] = "response";
	response["id"] = Json::nullValue;
	response["ok"] = false;
	RemoteError error;
	try
	{
		Json::Value request;
		if (!Hardware::parseJsonObject(text, request))
		{
			throw RemoteError{"invalid_request", "Not a JSON object"};
		}
		response["id"] = request["id"]; // Null when missing
		const Json::Value args = request.get("args", Json::Value(Json::objectValue));
		if (!args.isObject())
		{
			throw RemoteError{"invalid_request", "'args' must be an object"};
		}
		response["result"] = execute(stringArgument(request, "cmd"), args, mAlarmManager, mUnits, mVersion);
		response["ok"] = true;
		return Hardware::jsonToText(response);
	}
	catch (const RemoteError& ex)
	{
		error = ex;
	}
	catch (const std::exception& ex)
	{
		error = RemoteError{"internal", ex.what()};
	}
	catch (const std::string& ex) // I2C
	{
		error = RemoteError{"internal", ex};
	}
	VLOG(1) << "Remote command failed: " << error.mCode << ", " << error.mMessage;
	response["error"]["code"] = error.mCode;
	response["error"]["message"] = error.mMessage;
	return Hardware::jsonToText(response);
}

std::string RemoteControl::stateEvent()
{
	Json::Value event;
	event["type"] = "state";
	event["state"] = createState(mAlarmManager, mUnits);
	return Hardware::jsonToText(event);
}

} /* namespace App */
