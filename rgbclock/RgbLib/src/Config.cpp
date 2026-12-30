/*
 * Config.cpp
 *
 *  Created on: Sep 1, 2013
 *      Author: koen
 */

#include "Config.h"
#include "lib/JsonText.h"

#include <glog/logging.h>
#include <gflags/gflags.h>
#include <stdexcept>
#include <string>


namespace
{
const int DEFAULT_REMOTE_PORT = 5577;
}

namespace App {

Config::Config(const std::string& settingsFile):
	mSettingsFile(settingsFile),
	mErrorFree(false),
	mConfiguredUnits(),
	mSystemConfig()
{
	load();
}

Config::~Config() {
}

// Missing: the default. Throws when the value is invalid.
int getInteger(const Json::Value& json, const std::string& name, int defaultVal)
{
	const Json::Value value = json.get(name, defaultVal);
	if (!value.isInt())
	{
		throw std::runtime_error("'" + name + "' must be an integer");
	}
	return value.asInt();
}

uint8_t getByte(const Json::Value& json, const std::string& name)
{
	const int value = getInteger(json, name, 0);
	if ((value < 0) || (value > 255))
	{
		throw std::runtime_error("'" + name + "' must be from 0 to 255");
	}
	return value;
}

// A mistake in these settings may not prevent the clock from starting
void loadRemote(const Json::Value& settings, SystemConfig& systemConfig)
{
	systemConfig.mRemotePort = DEFAULT_REMOTE_PORT;
	const Json::Value port = settings.get("remote_port", DEFAULT_REMOTE_PORT);
	if (port.isInt() && (port.asInt() >= 1) && (port.asInt() <= 65535))
	{
		systemConfig.mRemotePort = port.asInt();
	}
	else
	{
		LOG(ERROR) << "Invalid remote_port, using " << DEFAULT_REMOTE_PORT;
	}

	const Json::Value password = settings.get("remote_password", "");
	if (password.isString())
	{
		systemConfig.mRemotePassword = password.asString();
	}
	else
	{
		LOG(ERROR) << "remote_password must be a string";
	}
}

void Config::load()
{
	LOG(INFO) << "Reading settings file: " << mSettingsFile;

	try
	{
		Json::Value settings;
		std::string error;
		if (!Hardware::readJsonFile(mSettingsFile, settings, error))
		{
			throw std::runtime_error(error);
		}

		mSystemConfig.mHardwareRevision = getByte(settings, "hw_revision");
		mSystemConfig.mRtc = getByte(settings, "rtc_addr");
		mSystemConfig.mRadio = getByte(settings, "radio_addr");
		mSystemConfig.mFrequencyId = getInteger(settings, "frequency_id", 30);  //StuBru :-)
		mSystemConfig.mServiceId = getInteger(settings, "service_id", 25348);  //StuBru :-)
		mSystemConfig.mComponentId = getInteger(settings, "component_id", 8);  //StuBru :-)
		mSystemConfig.mCentralIO = getByte(settings, "centralio_addr");
		loadRemote(settings, mSystemConfig);

		const Json::Value units = settings.get("clockunits", Json::Value(Json::arrayValue));
		if (!units.isArray())
		{
			throw std::runtime_error("'clockunits' must be a list");
		}
		for (const auto& unit : units)
		{
			if (!unit.isObject() || !unit["name"].isString())
			{
				throw std::runtime_error("Each of the 'clockunits' must have a 'name'");
			}
			UnitConfig unitSettings;
			unitSettings.mName = unit["name"].asString();
			LOG(INFO) << "Unit found: " << unitSettings.mName;

			unitSettings.mLight = getByte(unit, "light_addr");
			unitSettings.mKeyboard = getByte(unit, "keyboard_addr");
			unitSettings.mAmplifier = getByte(unit, "amplifier_addr");
			unitSettings.mLCD = getByte(unit, "lcd_addr");
			unitSettings.mLightSensor = getByte(unit, "lightsensor_addr");
			if (mSystemConfig.mHardwareRevision > 1)
			{
				unitSettings.mBackLight = getByte(unit, "backlight_addr");
			}
			mConfiguredUnits[unitSettings.mName] = unitSettings;
		}
	}
	catch (const std::exception& ex)
	{
		LOG(ERROR) << "Error reading config file: " << ex.what();
		return;
	}

	mErrorFree = true;
}

bool Config::errorFree()
{
	return mErrorFree;
}

std::map<std::string, UnitConfig> Config::configuredUnits() const
{
	return mConfiguredUnits;
}

std::vector<std::string> Config::units() const
{
	std::vector<std::string> result;
	for(auto const& unit: mConfiguredUnits)	result.push_back(unit.first);

	return result;
}

SystemConfig Config::systemConfig() const
{
	return mSystemConfig;
}


} /* namespace App */
