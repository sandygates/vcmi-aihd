/*
 * SystemFonts.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "SystemFonts.h"

#include "../texts/TextOperations.h"

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>

#include <ranges>
#include <span>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#else
#include <cstdlib>
#endif

namespace
{
bool isFontFile(const boost::filesystem::path & path)
{
	const auto extension = path.extension().string();
	return boost::iequals(extension, ".ttf")
		|| boost::iequals(extension, ".otf")
		|| boost::iequals(extension, ".ttc")
		|| boost::iequals(extension, ".otc");
}

#if defined(_WIN32)
std::optional<std::wstring> getEnvironmentVariable(const wchar_t * name)
{
	const DWORD requiredSize = GetEnvironmentVariableW(name, nullptr, 0);
	if (requiredSize == 0)
		return std::nullopt;

	std::wstring value(requiredSize, L'\0');
	const DWORD writtenSize = GetEnvironmentVariableW(name, value.data(), requiredSize);
	if (writtenSize == 0)
		return std::nullopt;

	value.resize(writtenSize);
	return value;
}

std::optional<boost::filesystem::path> getWindowsDirectory()
{
	std::wstring path(MAX_PATH, L'\0');
	DWORD length = GetWindowsDirectoryW(path.data(), static_cast<UINT>(path.size()));
	if (length >= path.size())
	{
		path.resize(length);
		length = GetWindowsDirectoryW(path.data(), static_cast<UINT>(path.size()));
	}

	if (length == 0 || length >= path.size())
		return std::nullopt;

	path.resize(length);
	return boost::filesystem::path(path);
}
#endif

SystemFonts::FontFiles getSystemFontDirectories()
{
	SystemFonts::FontFiles result;

#if defined(_WIN32)
	if (const auto windowsDirectory = getWindowsDirectory())
		result.push_back(*windowsDirectory / "Fonts");

	if (const auto localAppData = getEnvironmentVariable(L"LOCALAPPDATA"))
		result.push_back(boost::filesystem::path(*localAppData) / "Microsoft" / "Windows" / "Fonts");
#elif defined(__APPLE__)
	if (const char * home = std::getenv("HOME"))
		result.push_back(boost::filesystem::path(home) / "Library" / "Fonts");
	result.push_back("/Library/Fonts");
	result.push_back("/System/Library/Fonts");
#else
	if (const char * home = std::getenv("HOME"))
	{
		result.push_back(boost::filesystem::path(home) / ".fonts");
		result.push_back(boost::filesystem::path(home) / ".local" / "share" / "fonts");
	}

	if (const char * xdgDataHome = std::getenv("XDG_DATA_HOME"))
		result.push_back(boost::filesystem::path(xdgDataHome) / "fonts");

	result.push_back("/usr/local/share/fonts");
	result.push_back("/usr/share/fonts");
#endif

	return result;
}

bool isCjkCodepoint(uint32_t codepoint)
{
	return (codepoint >= 0x2E80 && codepoint <= 0xA4CF)
		|| (codepoint >= 0xAC00 && codepoint <= 0xD7AF)
		|| (codepoint >= 0xF900 && codepoint <= 0xFAFF)
		|| (codepoint >= 0x20000 && codepoint <= 0x323AF);
}

bool isEmojiCodepoint(uint32_t codepoint)
{
	return (codepoint >= 0x1F000 && codepoint <= 0x1FAFF)
		|| (codepoint >= 0x2600 && codepoint <= 0x27BF);
}

bool filenameContainsOneOf(const std::string & filename, std::span<const std::string_view> hints)
{
	return std::ranges::any_of(hints, [&filename](std::string_view hint)
	{
		return filename.find(hint) != std::string::npos;
	});
}

int getFontPriority(const boost::filesystem::path & path, uint32_t codepoint)
{
	const std::string filename = boost::to_lower_copy(TextOperations::filesystemPathToUtf8(path.filename()));

	if (isCjkCodepoint(codepoint))
	{
		static constexpr std::string_view hints[] = {
			"notosanscjk", "notoserifcjk", "notosanssc", "notoserifsc",
			"sourcehansans", "sourcehanserif", "msyh", "simhei", "simsun",
			"deng", "pingfang", "hiraginosansgb", "stheiti", "arialuni"
		};
		return filenameContainsOneOf(filename, hints) ? 0 : 1;
	}

	if (isEmojiCodepoint(codepoint))
	{
		static constexpr std::string_view hints[] = {
			"emoji", "symbola", "seguisym"
		};
		return filenameContainsOneOf(filename, hints) ? 0 : 1;
	}

	return 0;
}
}

SystemFonts::FontFiles SystemFonts::findFontFiles(const FontFiles & directories)
{
	FontFiles result;

	for (const auto & directory : directories)
	{
		boost::system::error_code error;
		if (!boost::filesystem::is_directory(directory, error))
			continue;

		try
		{
			boost::filesystem::recursive_directory_iterator iterator(
				directory,
				boost::filesystem::directory_options::skip_permission_denied
			);
			const boost::filesystem::recursive_directory_iterator end;

			for (; iterator != end; ++iterator)
			{
				boost::system::error_code statusError;
				if (boost::filesystem::is_regular_file(*iterator, statusError) && isFontFile(iterator->path()))
					result.push_back(iterator->path());
			}
		}
		catch (const boost::filesystem::filesystem_error & exception)
		{
			logGlobal->warn("Failed to scan system fonts in '%s': %s",
				TextOperations::filesystemPathToUtf8(directory),
				exception.what());
		}
	}

	std::sort(result.begin(), result.end());
	result.erase(std::unique(result.begin(), result.end()), result.end());
	return result;
}

SystemFonts::FontFiles SystemFonts::getFontFiles(uint32_t codepoint)
{
	static const FontFiles systemFontFiles = []()
	{
		FontFiles files = findFontFiles(getSystemFontDirectories());
		logGlobal->debug("Found %d system font files", static_cast<int>(files.size()));
		return files;
	}();

	FontFiles result = systemFontFiles;
	std::stable_sort(result.begin(), result.end(), [codepoint](const auto & left, const auto & right)
	{
		return getFontPriority(left, codepoint) < getFontPriority(right, codepoint);
	});
	return result;
}
