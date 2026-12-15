/*
 * TerrainTileResources.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace HighResTerrainTiles
{
inline constexpr std::array<std::string_view, 34> resourceStems = {
	"DIRTTL", "SANDTL", "GRASTL", "SNOWTL", "SWMPTL", "ROUGTL", "SUBBTL", "LAVATL",
	"WATRTL", "ROCKTL", "CLRRVR", "ICYRVR", "MUDRVR", "LAVRVR", "DIRTRD", "GRAVRD",
	"COBBRD", "CLRDELT1", "CLRDELT2", "CLRDELT3", "CLRDELT4", "ICEDELT1", "ICEDELT2",
	"ICEDELT3", "ICEDELT4", "MUDDELT1", "MUDDELT2", "MUDDELT3", "MUDDELT4", "LAVDELT1",
	"LAVDELT2", "LAVDELT3", "LAVDELT4", "EDG"
};

struct UniformFrameRange
{
	uint32_t first = 0;
	uint32_t last = 0;
};

struct TerrainFineGrainProfile
{
	double highFrequencyRatio = 1.0;
	bool softenBase = false;
	bool smoothNoise = false;
};

inline bool equalsAsciiIgnoreCase(std::string_view left, std::string_view right)
{
	if(left.size() != right.size())
		return false;

	for(std::size_t index = 0; index < left.size(); ++index)
	{
		char character = left[index];
		if(character >= 'a' && character <= 'z')
			character = static_cast<char>(character - 'a' + 'A');
		if(character != right[index])
			return false;
	}
	return true;
}

inline std::optional<UniformFrameRange> uniformFrameRange(std::string_view stem)
{
	if(equalsAsciiIgnoreCase(stem, "DIRTTL"))
		return UniformFrameRange{21, 44};
	if(equalsAsciiIgnoreCase(stem, "SANDTL"))
		return UniformFrameRange{0, 23};
	if(equalsAsciiIgnoreCase(stem, "GRASTL")
		|| equalsAsciiIgnoreCase(stem, "SNOWTL")
		|| equalsAsciiIgnoreCase(stem, "SWMPTL")
		|| equalsAsciiIgnoreCase(stem, "ROUGTL")
		|| equalsAsciiIgnoreCase(stem, "SUBBTL")
		|| equalsAsciiIgnoreCase(stem, "LAVATL"))
	{
		return UniformFrameRange{49, 72};
	}
	if(equalsAsciiIgnoreCase(stem, "WATRTL"))
		return UniformFrameRange{20, 32};
	return std::nullopt;
}

inline TerrainFineGrainProfile fineGrainProfile(
	std::string_view stem,
	uint32_t scale
)
{
	if(equalsAsciiIgnoreCase(stem, "GRASTL"))
		return TerrainFineGrainProfile{
			scale <= 2 ? 1.20 : 1.28,
			true,
			scale > 2,
		};
	if(equalsAsciiIgnoreCase(stem, "DIRTTL"))
		return TerrainFineGrainProfile{1.30, false, true};
	if(equalsAsciiIgnoreCase(stem, "SWMPTL"))
		return TerrainFineGrainProfile{1.26, false, true};
	return {};
}
}
