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
	std::vector<ResourcePath> selected;
	selected.reserve(selectedResourceKeys.size());
	for(const QString & key : selectedResourceKeys)
	{
		if(generationExcludedResourceKeys.contains(key) || unavailableResourceKeys.contains(key))
			continue;
		const auto resource = resourceLookup.constFind(key);
		if(resource != resourceLookup.end())
			selected.push_back(resource.value());
	}
	std::sort(
		selected.begin(),
		selected.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);

	std::vector<ResourcePath> result;
	result.reserve(selected.size());
	QSet<QString> added;
	const auto append = [this, &result, &added](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(
			selectedResourceKeys.contains(key)
			&& !generationExcludedResourceKeys.contains(key)
			&& !unavailableResourceKeys.contains(key)
			&& !added.contains(key)
		)
		{
			added.insert(key);
			result.push_back(resource);
		}
	};
	for(const ResourcePath & resource : resourceTreeRootFiles)
		append(resource);

	std::function<void(const Folder &)> scanFolder;
	scanFolder = [this, &append, &scanFolder](const Folder & folder)
	{
		for(const ResourcePath & resource : folder.files)
			append(resource);
		for(const Folder & child : folder.children)
			scanFolder(child);
	};
	for(const Group & group : resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			append(resource);
		for(const Folder & folder : group.folders)
			scanFolder(folder);
	}
	for(const ResourcePath & resource : selected)
		append(resource);
	return result;
}

std::vector<ResourcePath> HighResResourceModel::availableResources() const
{
	std::vector<ResourcePath> candidates;
	candidates.reserve(resourceLookup.size());
	for(auto it = resourceLookup.cbegin(); it != resourceLookup.cend(); ++it)
	{
		const QString & key = it.key();
		if(generatedResourceKeys.contains(key)
			|| generationExcludedResourceKeys.contains(key)
			|| unavailableResourceKeys.contains(key))
		{
			continue;
		}
		candidates.push_back(it.value());
	}
	std::sort(
		candidates.begin(),
		candidates.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);

	std::vector<ResourcePath> result;
	result.reserve(candidates.size());
	QSet<QString> added;
	const auto append = [this, &result, &added](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(
			!generatedResourceKeys.contains(key)
			&& !generationExcludedResourceKeys.contains(key)
			&& !unavailableResourceKeys.contains(key)
			&& !added.contains(key)
		)
		{
			added.insert(key);
			result.push_back(resource);
		}
	};
	for(const ResourcePath & resource : resourceTreeRootFiles)
		append(resource);

	std::function<void(const Folder &)> scanFolder;
	scanFolder = [&append, &scanFolder](const Folder & folder)
	{
		for(const ResourcePath & resource : folder.files)
			append(resource);
		for(const Folder & child : folder.children)
			scanFolder(child);
	};
	for(const Group & group : resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			append(resource);
		for(const Folder & folder : group.folders)
			scanFolder(folder);
	}
	for(const ResourcePath & resource : candidates)
		append(resource);
	return result;
}

std::map<ResourcePath, HighResGeneration::ResourceCategoryPath>
HighResResourceModel::selectedResourceCategoryPaths() const
{
	return resourceCategoryPathsFor(selectedResources());
}

std::map<ResourcePath, HighResGeneration::ResourceCategoryPath>
HighResResourceModel::resourceCategoryPathsFor(
	const std::vector<ResourcePath> & resources
) const
{
	QSet<QString> targetKeys;
	for(const ResourcePath & resource : resources)
		targetKeys.insert(resourceCacheKey(resource));

	std::map<ResourcePath, HighResGeneration::ResourceCategoryPath> result;
	// The empty category path maps to the generated mod's root content.zip.
	for(const ResourcePath & resource : resourceTreeRootFiles)
	{
		if(targetKeys.contains(resourceCacheKey(resource)))
			result.try_emplace(resource, HighResGeneration::ResourceCategoryPath{});
	}
	std::function<void(
		const Group &,
		const Folder &,
		HighResGeneration::ResourceCategoryPath
	)> scanFolder;
	scanFolder = [&scanFolder, &targetKeys, &result](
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
			if(targetKeys.contains(resourceCacheKey(resource)))
				result.try_emplace(resource, path);
		}
		for(const Folder & child : folder.children)
			scanFolder(group, child, path);
	};
	for(const Group & group : resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			if(targetKeys.contains(resourceCacheKey(resource)))
				result.try_emplace(resource, HighResGeneration::ResourceCategoryPath{group.name});

		for(const Folder & folder : group.folders)
			scanFolder(group, folder, {});
	}
	return result;
}

std::map<ResourcePath, QString>
HighResResourceModel::selectedResourceOutputDirectories() const
{
	return resourceOutputDirectoriesFor(selectedResources());
}

std::map<ResourcePath, QString>
HighResResourceModel::resourceOutputDirectoriesFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, QString> result;
	for(const ResourcePath & resource : resources)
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
	return resourceAlgorithmsFor(selectedResources());
}

std::map<ResourcePath, HighResModGenerator::EAlgorithm>
HighResResourceModel::resourceAlgorithmsFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> result;
	for(const ResourcePath & resource : resources)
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

bool HighResResourceModel::animationForResource(
	const ResourcePath & resource
) const
{
	const auto animation = resourceAnimationOverrides.find(resource);
	return animation == resourceAnimationOverrides.end()
		? resource.getType() == EResType::ANIMATION
		: animation->second;
}

std::map<ResourcePath, bool>
HighResResourceModel::selectedResourceAnimations() const
{
	return resourceAnimationsFor(selectedResources());
}

std::map<ResourcePath, bool>
HighResResourceModel::resourceAnimationsFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, bool> result;
	for(const ResourcePath & resource : resources)
		result.emplace(resource, animationForResource(resource));
	return result;
}

const HighResGeneration::ResourceSeedConfig *
HighResResourceModel::seedConfigForResource(
	const ResourcePath & resource
) const
{
	const auto found = resourceSeedOverrides.find(resource);
	if(found == resourceSeedOverrides.end() || found->second.empty())
		return nullptr;
	return &found->second;
}

std::map<ResourcePath, HighResGeneration::ResourceSeedConfig>
HighResResourceModel::selectedResourceSeeds() const
{
	return resourceSeedsFor(selectedResources());
}

std::map<ResourcePath, HighResGeneration::ResourceSeedConfig>
HighResResourceModel::resourceSeedsFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, HighResGeneration::ResourceSeedConfig> result;
	for(const ResourcePath & resource : resources)
	{
		if(const auto * config = seedConfigForResource(resource))
			result.emplace(resource, *config);
	}
	return result;
}

const HighResGeneration::ResourcePostRefineConfig *
HighResResourceModel::refineConfigForResource(
	const ResourcePath & resource
) const
{
	const auto found = resourceRefineOverrides.find(resource);
	if(found == resourceRefineOverrides.end() || found->second.empty())
		return nullptr;
	return &found->second;
}

std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig>
HighResResourceModel::selectedResourceRefines() const
{
	std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig> result;
	for(const ResourcePath & resource : selectedResources())
	{
		if(const auto * config = refineConfigForResource(resource))
			result.emplace(resource, *config);
	}
	return result;
}

const HighResGeneration::ResourceEdgeFeatherOverrides *
HighResResourceModel::edgeFeatherConfigForResource(
	const ResourcePath & resource
) const
{
	const auto found = resourceEdgeFeatherOverrides.find(resource);
	if(found == resourceEdgeFeatherOverrides.end() || found->second.empty())
		return nullptr;
	return &found->second;
}

std::map<ResourcePath, HighResGeneration::ResourceEdgeFeatherOverrides>
HighResResourceModel::resourceEdgeFeathersFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, HighResGeneration::ResourceEdgeFeatherOverrides> result;
	for(const ResourcePath & resource : resources)
	{
		if(const auto * config = edgeFeatherConfigForResource(resource))
			result.emplace(resource, *config);
	}
	return result;
}

const HighResGeneration::ResourceProcessingConfig *
HighResResourceModel::directProcessingConfigForResource(
	const ResourcePath & resource
) const
{
	const auto found = resourceProcessingOverrides.find(resource);
	if(found == resourceProcessingOverrides.end())
		return nullptr;
	return &found->second;
}

std::optional<HighResGeneration::ResourceProcessingConfig>
HighResResourceModel::processingConfigForResource(
	const ResourcePath & resource
) const
{
	if(const auto * direct = directProcessingConfigForResource(resource))
		return *direct;

	std::function<bool(
		const Folder &,
		const std::optional<HighResGeneration::ResourceProcessingConfig> &,
		std::optional<HighResGeneration::ResourceProcessingConfig> &
	)> findInFolder;
	findInFolder = [&](
		const Folder & folder,
		const std::optional<HighResGeneration::ResourceProcessingConfig> & inherited,
		std::optional<HighResGeneration::ResourceProcessingConfig> & out
	) -> bool
	{
		const auto effective = folder.processing.has_value()
			? folder.processing
			: inherited;
		for(const ResourcePath & file : folder.files)
		{
			if(file == resource)
			{
				out = effective;
				return true;
			}
		}
		for(const Folder & child : folder.children)
		{
			if(findInFolder(child, effective, out))
				return true;
		}
		return false;
	};

	for(const Group & group : resourceTreeGroups)
	{
		if(group.virtualGroup)
			continue;
		for(const ResourcePath & file : group.files)
		{
			if(file == resource)
				return group.processing;
		}
		std::optional<HighResGeneration::ResourceProcessingConfig> found;
		for(const Folder & folder : group.folders)
		{
			if(findInFolder(folder, group.processing, found))
				return found;
		}
	}
	return std::nullopt;
}

std::map<ResourcePath, HighResGeneration::ResourceProcessingConfig>
HighResResourceModel::resourceProcessingsFor(
	const std::vector<ResourcePath> & resources
) const
{
	std::map<ResourcePath, HighResGeneration::ResourceProcessingConfig> result;
	for(const ResourcePath & resource : resources)
	{
		if(const auto config = processingConfigForResource(resource))
			result.emplace(resource, *config);
	}
	return result;
}

void HighResResourceModel::clearGeneratedState()
{
	generatedScaleMasks.clear();
	generatedUpdatedAtMs.clear();
	generatedResourceKeys.clear();
	generatedScaleCacheComplete = false;
}
