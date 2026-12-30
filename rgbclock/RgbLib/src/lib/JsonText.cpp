/*
 * JsonText.cpp
 */

#include "JsonText.h"
#include <fstream>
#include <iterator>
#include <memory>

namespace
{
const int MAX_DEPTH = 20;
}

namespace Hardware
{

bool parseJsonObject(const std::string& text, Json::Value& object, std::string* error)
{
	Json::CharReaderBuilder builder;
	Json::CharReaderBuilder::strictMode(&builder.settings_);
	builder["stackLimit"] = MAX_DEPTH;
	const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	std::string reason;
	bool valid = false;
	try
	{
		valid = reader->parse(text.data(), text.data() + text.size(), &object, &reason);
		if (valid && !object.isObject())
		{
			valid = false;
			reason = "Not a JSON object";
		}
	}
	catch (const Json::Exception& ex) // Too deep
	{
		reason = ex.what();
	}
	if (error) *error = reason;
	return valid;
}

bool readJsonFile(const std::string& fileName, Json::Value& object, std::string& error)
{
	std::ifstream file(fileName);
	if (!file)
	{
		error = "Cannot open the file";
		return false;
	}
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	return parseJsonObject(text, object, &error);
}

std::string jsonToText(const Json::Value& json)
{
	Json::StreamWriterBuilder builder;
	builder["indentation"] = "";
	return Json::writeString(builder, json);
}

std::string jsonToFileText(const Json::Value& json)
{
	Json::StreamWriterBuilder builder;
	builder["indentation"] = "  ";
	builder["emitUTF8"] = true;
	return Json::writeString(builder, json) + "\n";
}
}
