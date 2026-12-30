/*
 * JsonText.h
 *
 * Between text and JsonCpp, for the remote control
 */

#ifndef JSONTEXT_H_
#define JSONTEXT_H_
#include <json/json.h>
#include <string>

namespace Hardware
{
// Returns false when the text is not a JSON object. Never throws: the text comes from the network.
bool parseJsonObject(const std::string& text, Json::Value& object);

// On one line, without a line end
std::string jsonToText(const Json::Value& json);
}

#endif /* JSONTEXT_H_ */
