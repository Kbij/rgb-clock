/*
 * UnitRegistry.h
 *
 * The clock units that are connected now. Units come and go, so the remote control may only use them through here.
 */

#ifndef UNITREGISTRY_H_
#define UNITREGISTRY_H_
#include "RemoteUnitIf.h"

#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace App {

class UnitRegistry {
public:
	void add(RemoteUnitIf* unit)
	{
		std::lock_guard<std::mutex> lk_guard(mMutex);
		mUnits[unit->name()] = unit;
	}

	// After this nobody uses the unit anymore, and it can be deleted
	void remove(RemoteUnitIf* unit)
	{
		std::lock_guard<std::mutex> lk_guard(mMutex);
		mUnits.erase(unit->name());
	}

	// Returns false when the unit is not connected
	bool withUnit(const std::string& name, const std::function<void(RemoteUnitIf&)>& action)
	{
		std::lock_guard<std::mutex> lk_guard(mMutex);
		auto unit = mUnits.find(name);
		if (unit == mUnits.end())
		{
			return false;
		}
		action(*unit->second);
		return true;
	}

private:
	std::mutex mMutex;
	std::map<std::string, RemoteUnitIf*> mUnits;
};

} /* namespace App */

#endif /* UNITREGISTRY_H_ */
