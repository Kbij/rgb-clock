/*
 * JsonText.cpp
 */

#include "JsonText.h"
#include <memory>

namespace
{
const int MAX_DEPTH = 20;
}

namespace Hardware
{

bool parseJsonObject(const std::string& text, Json::Value& object)
{
	Json::CharReaderBuilder builder;
	Json::CharReaderBuilder::strictMode(&builder.settings_);
	builder["stackLimit"] = MAX_DEPTH;
	const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	try
	{
		std::string errors;
		return reader->parse(text.data(), text.data() + text.size(), &object, &errors) && object.isObject();
	}
	catch (const Json::Exception&) // Too deep
	{
		return false;
	}
}

std::string jsonToText(const Json::Value& json)
{
	Json::StreamWriterBuilder builder;
	builder["indentation"] = "";
	return Json::writeString(builder, json);
}
}
