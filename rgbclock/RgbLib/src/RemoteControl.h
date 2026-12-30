/*
 * RemoteControl.h
 *
 * The commands and the state of the remote control, as JSON. The protocol is described in REMOTE_PROTOCOL.md.
 * Each command can be sent twice without a different result: the app does so when the wifi fails before the response.
 */

#ifndef REMOTECONTROL_H_
#define REMOTECONTROL_H_
#include <string>

namespace App {

class AlarmManager;
class UnitRegistry;

class RemoteControl {
public:
	RemoteControl(AlarmManager& alarmManager, UnitRegistry& units, const std::string& version);

	// Never throws, a wrong request gives an error response
	std::string handleRequest(const std::string& request);
	std::string stateEvent();

private:
	AlarmManager& mAlarmManager;
	UnitRegistry& mUnits;
	const std::string mVersion;
};

} /* namespace App */

#endif /* REMOTECONTROL_H_ */
