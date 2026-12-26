/*
 * HighResResourceModel.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QHash>
#include <QSet>
#include <QVector>

#include <map>
#include <vector>

/// Holds resource tree data, catalog indexes, selection, and generated-state caches.
class HighResResourceModel final
{
public:
	/// Node in the user-editable resource tree.
	struct Folder
	{
		QString name;
		QString tooltip;
		std::vector<ResourcePath> files;
		std::vector<Folder> children;
		bool selectedByDefault = true;
		bool marked = false;
		bool skipGeneration = false;
		HighResModGenerator::EAlgorithm algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
		std::optional<HighResGeneration::ResourceProcessingConfig> processing;
		QString processingProfileName;
	};

	struct Group
	{
		QString name;
		QString tooltip;
		std::vector<ResourcePath> files;
		std::vector<Folder> folders;
		bool marked = false;
		bool skipGeneration = false;
		bool virtualGroup = false;
		HighResModGenerator::EAlgorithm algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
		std::optional<HighResGeneration::ResourceProcessingConfig> processing;
		QString processingProfileName;
	};

	/// Named post-processing configuration backed by Processing/<name>.json.
	struct ProcessingProfile
	{
		QString name;
		QString filePath;
		bool isDefault = false;
		HighResGeneration::ResourceProcessingConfig config;
		std::vector<QStringList> folders;
		std::vector<ResourcePath> resources;
	};

	/// Shadowed duplicate resource copy overridden by a higher-priority VCMI source.
	struct DuplicateResource
	{
		QString id;
		ResourcePath resource;
		QString fileName;
		QString sourcePath;
		QString displayPath;
		QString sourceEntry;
		QString conflictPath;
		QString conflictSourcePath;
		QString conflictEntry;
		QString conflictResourceId;
		HighResModGenerator::EDuplicateDiffLevel diffLevel =
			HighResModGenerator::EDuplicateDiffLevel::UNKNOWN;
	};

	std::vector<ResourcePath> selectedResources() const;
	std::vector<ResourcePath> availableResources() const;
	std::map<ResourcePath, HighResGeneration::ResourceCategoryPath> selectedResourceCategoryPaths() const;
	std::map<ResourcePath, HighResGeneration::ResourceCategoryPath> resourceCategoryPathsFor(
		const std::vector<ResourcePath> & resources
	) const;
	std::map<ResourcePath, QString> selectedResourceOutputDirectories() const;
	std::map<ResourcePath, QString> resourceOutputDirectoriesFor(
		const std::vector<ResourcePath> & resources
	) const;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> selectedResourceAlgorithms() const;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> resourceAlgorithmsFor(
		const std::vector<ResourcePath> & resources
	) const;
	HighResModGenerator::EAlgorithm algorithmForResource(
		const ResourcePath & resource,
		HighResModGenerator::EAlgorithm fallback = HighResModGenerator::EAlgorithm::REALESRGAN
	) const;
	bool animationForResource(const ResourcePath & resource) const;
	std::map<ResourcePath, bool> selectedResourceAnimations() const;
	std::map<ResourcePath, bool> resourceAnimationsFor(
		const std::vector<ResourcePath> & resources
	) const;
	const HighResGeneration::ResourceSeedConfig * seedConfigForResource(
		const ResourcePath & resource
	) const;
	std::map<ResourcePath, HighResGeneration::ResourceSeedConfig>
		selectedResourceSeeds() const;
	std::map<ResourcePath, HighResGeneration::ResourceSeedConfig>
		resourceSeedsFor(const std::vector<ResourcePath> & resources) const;
	const HighResGeneration::ResourcePostRefineConfig * refineConfigForResource(
		const ResourcePath & resource
	) const;
	std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig>
		selectedResourceRefines() const;
	const HighResGeneration::ResourceEdgeFeatherOverrides * edgeFeatherConfigForResource(
		const ResourcePath & resource
	) const;
	std::map<ResourcePath, HighResGeneration::ResourceEdgeFeatherOverrides>
		resourceEdgeFeathersFor(const std::vector<ResourcePath> & resources) const;
	const HighResGeneration::ResourceProcessingConfig * directProcessingConfigForResource(
		const ResourcePath & resource
	) const;
	std::optional<HighResGeneration::ResourceProcessingConfig> processingConfigForResource(
		const ResourcePath & resource
	) const;
	std::map<ResourcePath, HighResGeneration::ResourceProcessingConfig>
		resourceProcessingsFor(const std::vector<ResourcePath> & resources) const;
	/// Clears caches that depend on the current generated mod contents.
	void clearGeneratedState();

	QHash<QString, HighResModGenerator::ResourceInfo> resourceInfoCache;
	QHash<QString, QString> resourceReferences;
	/// Maps the stable resource cache key back to the resource path.
	QHash<QString, ResourcePath> resourceLookup;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> resourceAlgorithms;
	std::map<ResourcePath, bool> resourceAnimationOverrides;
	std::map<ResourcePath, HighResGeneration::ResourceSeedConfig> resourceSeedOverrides;
	std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig> resourceRefineOverrides;
	std::map<ResourcePath, HighResGeneration::ResourceEdgeFeatherOverrides> resourceEdgeFeatherOverrides;
	std::map<ResourcePath, HighResGeneration::ResourceProcessingConfig> resourceProcessingOverrides;
	std::map<ResourcePath, QString> resourceProcessingProfileNames;
	std::vector<ProcessingProfile> processingProfiles;
	/// Source group and output submod directory for each resource in the selected mod.
	std::map<ResourcePath, QString> resourceSourceGroups;
	std::map<ResourcePath, QString> resourceOutputDirectories;
	/// Keeps every mounted submod copy even when multiple copies share one ResourcePath.
	std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> resourceSources;
	/// Duplicate resource copies shadowed under VCMI default resolution rules.
	std::vector<DuplicateResource> duplicateResources;
	QHash<QString, int> duplicateResourceLookup;
	QHash<QString, HighResModGenerator::ResourceInfo> duplicateInfoCache;
	QHash<QString, quint8> generatedScaleMasks;
	QHash<QString, qint64> generatedUpdatedAtMs;
	bool generatedScaleCacheComplete = false;
	std::map<HighResModGenerator::EResourceCategory, std::vector<ResourcePath>> resourceCatalog;
	QString resourceTreeRootName = QStringLiteral("根目录");
	std::vector<ResourcePath> resourceTreeRootFiles;
	std::vector<Group> resourceTreeGroups;
	QVector<ResourcePath> listedResources;
	QHash<QString, int> listedResourceRows;
	QSet<QString> selectedResourceKeys;
	QSet<QString> generatedResourceKeys;
	QSet<QString> generationExcludedResourceKeys;
	QSet<QString> unavailableResourceKeys;
	QSet<QString> unavailableResourceCheckedKeys;
	int resourceInfoIndex = 0;
	bool selectionInitialized = false;
	bool treeReady = false;
};
