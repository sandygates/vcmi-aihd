/*
 * PathUtils.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "PathUtils.h"

#include <string>

namespace HighResMvp
{
std::filesystem::path pathFromUtf8(std::string_view value)
{
	const auto * begin = reinterpret_cast<const char8_t *>(value.data());
	return std::filesystem::path(
		std::u8string(begin, begin + value.size())
	);
}

std::string pathToUtf8(const std::filesystem::path & path)
{
	const std::u8string value = path.generic_u8string();
	return std::string(
		reinterpret_cast<const char *>(value.data()),
		value.size()
	);
}
}
