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
		if(generationExcludedResourceKeys.contains(key) || unavailableResourceKeys.contains(key))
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
	// The empty category path maps to the generated mod's root content.zip.
	for(const ResourcePath & resource : resourceTreeRootFiles)
	{
		if(selectedKeys.contains(resourceCacheKey(resource)))
			result.try_emplace(resource, HighResGeneration::ResourceCategoryPath{});
	}
	std::function<void(
		const Group &,
		const Folder &,
		HighResGeneration::ResourceCategoryPath
	)> scanFolder;
	scanFolder = [&scanFolder, &selectedKeys, &result](
		const Group & group,
		const Folder & folder,
		HighResGeneration::ResourceCategoryPath path
	)
	{
		if(path.empty())
			path.push_back(group.name);
		path.push_back(folder.name);
		for(const ResourcePath & resource : folder.files)
		{
			if(selectedKeys.contains(resourceCacheKey(resource)))
				result.try_emplace(resource, path);
		}
		for(const Folder & child : folder.children)
			scanFolder(group, child, path);
	};
	for(const Group & group : resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			if(selectedKeys.contains(resourceCacheKey(resource)))
				result.try_emplace(resource, HighResGeneration::ResourceCategoryPath{group.name});

		for(const Folder & folder : group.folders)
			scanFolder(group, folder, {});
	}
	return result;
}

std::map<ResourcePath, QString>
HighResResourceModel::selectedResourceOutputDirectories() const
{
	std::map<ResourcePath, QString> result;
	for(const ResourcePath & resource : selectedResources())
	{
		const auto outputDirectory = resourceOutputDirectories.find(resource);
		if(outputDirectory != resourceOutputDirectories.end())
			result.emplace(resource, outputDirectory->second);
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
	generatedScaleCacheComplete = false;
}
