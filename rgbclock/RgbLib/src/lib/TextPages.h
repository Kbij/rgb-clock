/*
 * TextPages.h
 */

#ifndef TEXTPAGES_H_
#define TEXTPAGES_H_
#include <string>
#include <vector>

namespace Hardware
{
// Split a text in pages of maximum width characters, if possible between two words.
// The LCD is too slow for a moving text, so long texts are shown page by page.
// Always returns at least one page.
std::vector<std::string> splitPages(const std::string& text, size_t width);
}

#endif /* TEXTPAGES_H_ */
