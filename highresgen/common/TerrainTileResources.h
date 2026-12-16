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
}
