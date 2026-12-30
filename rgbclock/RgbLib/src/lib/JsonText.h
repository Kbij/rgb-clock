/*
 * JsonText.h
 *
 * Between text or files and JsonCpp
 */

#ifndef JSONTEXT_H_
#define JSONTEXT_H_
#include <json/json.h>
#include <string>

namespace Hardware
{
// Returns false when the text is not a JSON object. Never throws: the text comes from the network.
// error: optional, the reason with the line number
bool parseJsonObject(const std::string& text, Json::Value& object, std::string* error = nullptr);

bool readJsonFile(const std::string& fileName, Json::Value& object, std::string& error);

// On one line, without a line end
std::string jsonToText(const Json::Value& json);

// On several lines, to read and edit
std::string jsonToFileText(const Json::Value& json);
}

#endif /* JSONTEXT_H_ */
