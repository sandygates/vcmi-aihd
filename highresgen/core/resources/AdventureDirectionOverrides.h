/*
 * AdventureDirectionOverrides.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace HighResAdventureDirection
{

inline const std::map<std::string, bool, std::less<>> & overrides()
{
	static const std::map<std::string, bool, std::less<>> overrides = {
#define DIRECTION_OVERRIDE(resource, flip) {resource, flip},
#include "AdventureDirectionOverrides.inc"
#undef DIRECTION_OVERRIDE
	};
	return overrides;
}

inline std::optional<bool> overrideFor(std::string_view resource)
{
	const auto & values = overrides();
	const auto override = values.find(resource);
	if(override == values.end())
		return std::nullopt;
	return override->second;
}

}
