/*
 * RemoteUnitIf.h
 *
 * What the remote control can see and do on one clock unit
 */

#ifndef REMOTEUNITIF_H_
#define REMOTEUNITIF_H_
#include <string>

namespace App {

enum class ClockState;

struct UnitStatus
{
	ClockState mClockState;
	bool mRadioOn;
	int mVolume;
	std::string mStation;
	std::string mRadioText;
	int mSignal; // 0..100
	bool mHasLight;
	bool mLightOn;
	int mBrightness; // 1..100
};

// All functions can be called from any thread
class RemoteUnitIf {
public:
	virtual ~RemoteUnitIf() {};

	virtual std::string name() = 0;
	virtual UnitStatus status() = 0;

	virtual void radioPower(bool on) = 0;
	virtual void radioVolume(int volume) = 0;

	// Return false when this unit has no light
	virtual bool lightPower(bool on) = 0;
	virtual bool lightBrightness(int percent) = 0;
};

} /* namespace App */

#endif /* REMOTEUNITIF_H_ */
