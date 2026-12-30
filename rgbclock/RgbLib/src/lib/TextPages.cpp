/*
 * TextPages.cpp
 */

#include "TextPages.h"
#include <sstream>

namespace Hardware
{

std::vector<std::string> splitPages(const std::string& text, size_t width)
{
	std::vector<std::string> pages(1);
	std::istringstream words(text);
	std::string word;

	while (words >> word)
	{
		std::string& page = pages.back();
		if (!page.empty() && (page.size() + 1 + word.size() <= width))
		{
			page += " " + word;
			continue;
		}
		if (!page.empty())
		{
			pages.push_back("");
		}
		// A word that is too long for one page
		while (word.size() > width)
		{
			pages.back() = word.substr(0, width);
			pages.push_back("");
			word.erase(0, width);
		}
		pages.back() = word;
	}
	return pages;
}
}
