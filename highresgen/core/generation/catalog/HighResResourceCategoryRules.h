/*
 * HighResResourceCategoryRules.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../HighResGenerationTypes.h"
#include "../../../../lib/filesystem/ResourcePath.h"

#include <map>
#include <string>

namespace HighResResourceCategoryRules
{
enum class EContentOrigin
{
	BASE,
	EXPANSION
};

struct ResourceCategoryKey
{
	std::string name;
	EResType type;

	bool operator<(const ResourceCategoryKey & other) const
	{
		if(name != other.name)
			return name < other.name;
		return type < other.type;
	}
};

struct ResourceCategoryInfo
{
	HighResGeneration::EResourceCategory category = HighResGeneration::EResourceCategory::OTHER;
	bool usedByBase = false;
	bool usedByExpansion = false;
};

using ResourceCategoryMap = std::map<ResourceCategoryKey, ResourceCategoryInfo>;

HighResGeneration::EResourceCategory categoryForUsage(const ResourceCategoryInfo & usage, bool semanticOnly);
const ResourceCategoryMap & resourceCategoryMap();
}
