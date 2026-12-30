/*
 * RadioText.h
 *
 * DAB texts, see ETSI EN 300 401 (dynamic label) and TS 101 756 (character sets)
 */

#ifndef RADIOTEXT_H_
#define RADIOTEXT_H_
#include <stdint.h>
#include <string>
#include <vector>

namespace Hardware
{
const uint8_t CHARSET_EBU_LATIN = 0;
const uint8_t CHARSET_UCS2 = 6;
const uint8_t CHARSET_UTF8 = 15;

// The font only contains ASCII: letters with an accent are shown without it
std::string dabToAscii(const std::string& text, uint8_t charset);

// Payload of a dynamic label: 2 bytes prefix and the text.
// Returns false when it does not contain a text, but for example a command.
bool decodeRadioText(const std::vector<uint8_t>& payload, size_t byteCount, std::string& text);
}

#endif /* RADIOTEXT_H_ */
