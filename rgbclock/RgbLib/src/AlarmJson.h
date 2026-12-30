/*
 * AlarmJson.h
 *
 * An alarm as JSON: the same in the alarm file and in the remote control protocol
 */

#ifndef ALARMJSON_H_
#define ALARMJSON_H_
#include "AlarmManager.h"

#include <json/json.h>

namespace App {

Json::Value alarmToJson(const Alarm& alarm);

// Missing fields keep their value. Returns false when a field is invalid; that field also keeps its value.
bool alarmFromJson(const Json::Value& json, Alarm& alarm);

// These return false, and change nothing, when the value is invalid
bool alarmTypeFromJson(const Json::Value& json, AlarmType& type);
bool alarmDaysFromJson(const Json::Value& json, std::bitset<7>& days);

} /* namespace App */
#endif /* ALARMJSON_H_ */
