/*
 * RadioText.cpp
 */

#include "RadioText.h"
#include <algorithm>

namespace
{
// EBU Latin, 0x80 - 0xFF
const char* const EBU_LATIN[128] = {
	"a", "a", "e", "e", "i", "i", "o", "o", "u", "u", "N", "C", "S", "ss", "!", "IJ",
	"a", "a", "e", "e", "i", "i", "o", "o", "u", "u", "n", "c", "s", "g", "i", "ij",
	"a", "a", "(c)", "%", "G", "e", "n", "o", "pi", "EUR", "GBP", "$", "<", "^", ">", "v",
	"o", "1", "2", "3", "+-", "I", "n", "u", "u", "?", "/", "'", "1/4", "1/2", "3/4", "S",
	"A", "A", "E", "E", "I", "I", "O", "O", "U", "U", "R", "C", "S", "Z", "D", "L",
	"A", "A", "E", "E", "I", "I", "O", "O", "U", "U", "r", "c", "s", "z", "d", "l",
	"A", "A", "AE", "OE", "y", "Y", "O", "O", "TH", "N", "R", "C", "S", "Z", "T", "d",
	"a", "a", "ae", "oe", "w", "y", "o", "o", "th", "n", "r", "c", "s", "z", "t", "h"
};

// Unicode, 0xA0 - 0xFF
const char* const LATIN_1[96] = {
	" ", "!", "c", "GBP", "?", "Y", "|", "S", "\"", "(c)", "a", "\"", "-", "", "(r)", "-",
	"'", "+-", "2", "3", "'", "u", "P", ".", ",", "1", "o", "\"", "1/4", "1/2", "3/4", "?",
	"A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
	"D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "TH", "ss",
	"a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
	"d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y"
};

// The same for all character sets
std::string asciiChar(uint32_t code)
{
	if ((code == 0x0A) || (code == 0x0B)) return " "; // Preferred line break, end of headline
	if ((code < ' ') || (code == 0x7F)) return "";
	return std::string(1, static_cast<char>(code));
}

std::string unicodeChar(uint32_t code)
{
	if (code < 0x80) return asciiChar(code);
	if ((code >= 0xA0) && (code <= 0xFF)) return LATIN_1[code - 0xA0];
	switch (code)
	{
		case 0x0152: return "OE";
		case 0x0153: return "oe";
		case 0x0160: return "S";
		case 0x0161: return "s";
		case 0x017D: return "Z";
		case 0x017E: return "z";
		case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: return "-";
		case 0x2018: case 0x2019: return "'";
		case 0x201C: case 0x201D: return "\"";
		case 0x2022: return "*";
		case 0x2026: return "...";
		case 0x20AC: return "EUR";
		default: return "?";
	}
}

std::string utf8ToAscii(const std::string& text)
{
	std::string result;
	size_t i = 0;
	while (i < text.size())
	{
		const uint8_t first = text[i++];
		int following = 0;
		uint32_t code = first;
		if (first >= 0xF0) { following = 3; code = first & 0x07; }
		else if (first >= 0xE0) { following = 2; code = first & 0x0F; }
		else if (first >= 0xC0) { following = 1; code = first & 0x1F; }
		else if (first >= 0x80) { code = 0xFFFD; } // Not the start of a character

		while ((following > 0) && (i < text.size()) && ((text[i] & 0xC0) == 0x80))
		{
			code = (code << 6) | (text[i++] & 0x3F);
			--following;
		}
		result += (following > 0) ? "?" : unicodeChar(code);
	}
	return result;
}
}

namespace Hardware
{

std::string dabToAscii(const std::string& text, uint8_t charset)
{
	std::string result;
	if (charset == CHARSET_UTF8)
	{
		result = utf8ToAscii(text);
	}
	else if (charset == CHARSET_UCS2)
	{
		for (size_t i = 0; i + 1 < text.size(); i += 2)
		{
			result += unicodeChar((static_cast<uint8_t>(text[i]) << 8) | static_cast<uint8_t>(text[i + 1]));
		}
	}
	else
	{
		for (const char character : text)
		{
			const uint8_t code = character;
			result += (code >= 0x80) ? EBU_LATIN[code - 0x80] : asciiChar(code);
		}
	}

	result.erase(result.find_last_not_of(' ') + 1);
	return result;
}

bool decodeRadioText(const std::vector<uint8_t>& payload, size_t byteCount, std::string& text)
{
	const size_t size = std::min(payload.size(), byteCount);
	// Bit 7 only toggles for each new text. The other bits are set for commands,
	// like DL+ that tells which part of the text is the artist.
	if ((size < 2) || ((payload[0] & 0x7F) != 0))
	{
		return false;
	}
	text = dabToAscii(std::string(payload.begin() + 2, payload.begin() + size), payload[1] >> 4);
	return true;
}
}
