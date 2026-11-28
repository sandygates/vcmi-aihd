/*
 * HighResResourceModel.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../StdInc.h"

#include "HighResResourceModel.h"

#include "../common/HighResDialogHelpers.h"

#include <algorithm>

using namespace HighResUi;

std::vector<ResourcePath> HighResResourceModel::selectedResources() const
{
	std::vector<ResourcePath> result;
	result.reserve(selectedResourceKeys.size());
	for(const QString & key : selectedResourceKeys)
	{
		if(generationExcludedResourceKeys.contains(key))
			continue;
		const auto resource = resourceLookup.constFind(key);
		if(resource != resourceLookup.end())
			result.push_back(resource.value());
	}
	std::sort(
		result.begin(),
		result.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	return result;
}

void HighResResourceModel::clearGeneratedState()
{
	generatedScaleMasks.clear();
	generatedResourceKeys.clear();
}
