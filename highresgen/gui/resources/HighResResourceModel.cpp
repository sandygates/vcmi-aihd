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

std::map<ResourcePath, HighResGeneration::ResourceCategoryPath>
HighResResourceModel::selectedResourceCategoryPaths() const
{
	QSet<QString> selectedKeys;
	for(const ResourcePath & resource : selectedResources())
		selectedKeys.insert(resourceCacheKey(resource));

	std::map<ResourcePath, HighResGeneration::ResourceCategoryPath> result;
	for(const Group & group : resourceTreeGroups)
	{
		for(const Folder & folder : group.folders)
		{
			for(const Folder & category : folder.children)
			{
				const HighResGeneration::ResourceCategoryPath path = {
					group.name,
					folder.name,
					category.name
				};
				for(const ResourcePath & resource : category.files)
				{
					if(selectedKeys.contains(resourceCacheKey(resource)))
						result.try_emplace(resource, path);
				}
			}
		}
	}
	return result;
}

std::map<ResourcePath, HighResModGenerator::EAlgorithm>
HighResResourceModel::selectedResourceAlgorithms() const
{
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> result;
	for(const ResourcePath & resource : selectedResources())
		result.emplace(resource, algorithmForResource(resource));
	return result;
}

HighResModGenerator::EAlgorithm HighResResourceModel::algorithmForResource(
	const ResourcePath & resource,
	HighResModGenerator::EAlgorithm fallback
) const
{
	const auto algorithm = resourceAlgorithms.find(resource);
	return algorithm == resourceAlgorithms.end() ? fallback : algorithm->second;
}

void HighResResourceModel::clearGeneratedState()
{
	generatedScaleMasks.clear();
	generatedResourceKeys.clear();
}
