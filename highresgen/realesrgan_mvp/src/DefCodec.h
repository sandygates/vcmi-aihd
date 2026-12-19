/*
 * DefCodec.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace HighResMvp
{
struct DefFrame
{
	uint32_t width = 0;
	uint32_t height = 0;
	std::vector<unsigned char> pixels;
	std::vector<unsigned char> paletteIndices;
};

struct DefAnimation
{
	uint32_t defType = 0;
	std::map<size_t, std::vector<DefFrame>> groups;
};

bool decodeDefFile(
	const std::filesystem::path & path,
	DefAnimation & animation,
	std::string & error
);
bool decodeDefFromMemory(
	const std::vector<unsigned char> & data,
	DefAnimation & animation,
	std::string & error
);
}
