/*
 * HighResResourceTreeData.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../widgets/HighResWidgets.h"

using namespace HighResUi;

QString HighResModDialog::resourceTreePath() const
{
	return QDir(QCoreApplication::applicationDirPath()).filePath("config/highres-resource-tree.json");
}



bool HighResModDialog::loadResourceTree()
{
	QFile file(resourceTreePath());
	if(!file.exists())
		return false;
	if(!file.open(QIODevice::ReadOnly))
	{
		logGlobal->warn("HD resource tree: failed to open %s", file.fileName().toStdString());
		return false;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		logGlobal->warn(
			"HD resource tree: invalid JSON in %s: %s",
			file.fileName().toStdString(),
			parseError.errorString().toStdString()
		);
		return false;
	}
	const int version = document.object().value("version").toInt(1);
	if(version != resourceTreeVersion)
	{
		logGlobal->warn(
			"HD resource tree: version %d differs from %d in %s; attempting compatible load",
			version,
			resourceTreeVersion,
			file.fileName().toStdString()
		);
	}

	const QJsonArray groups = document.object().value("groups").toArray();
	if(document.object().value("groups").isUndefined() || groups.isEmpty())
		return false;

	QHash<QString, ResourcePath> catalogLookup;
	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
			catalogLookup.insert(resourceCacheKey(resource), resource);
	}

	std::vector<ResourceTreeGroup> loadedGroups;
	QSet<QString> assignedResources;
	const auto loadFiles = [this, &catalogLookup, &assignedResources](
		const QJsonObject & object,
		std::vector<ResourcePath> & files,
		const QString & groupName,
		const QString & ownerName
	)
	{
		for(const QJsonValue & fileValue : object.value("files").toArray())
		{
			const QJsonObject fileObject = fileValue.toObject();
			const QString resourceName = fileObject.value("name").toString();
			const int resourceType = fileObject.value("type").toInt(-1);
			if(resourceName.isEmpty()
			   || resourceType < static_cast<int>(EResType::TEXT)
			   || resourceType > static_cast<int>(EResType::UNDEFINED))
			{
				logGlobal->warn(
					"HD resource tree: skipped invalid file entry in %s / %s",
					groupName.toStdString(),
					ownerName.toStdString()
				);
				continue;
			}

			const ResourcePath requestedResource(resourceName.toStdString(), static_cast<EResType>(resourceType));
			const QString key = resourceCacheKey(requestedResource);
			const auto resource = catalogLookup.constFind(key);
			if(resource == catalogLookup.constEnd())
			{
				logGlobal->warn(
					"HD resource tree: skipped missing resource %s in %s / %s",
					resourceName.toStdString(),
					groupName.toStdString(),
					ownerName.toStdString()
				);
				continue;
			}
			if(assignedResources.contains(key))
			{
				logGlobal->warn(
					"HD resource tree: skipped duplicate resource %s in %s / %s",
					resourceName.toStdString(),
					groupName.toStdString(),
					ownerName.toStdString()
				);
				continue;
			}
			assignedResources.insert(key);
			const QString reference = fileObject.value("reference").toString().trimmed();
			if(!reference.isEmpty())
				resourceModel->resourceReferences.insert(key, reference);
			files.push_back(resource.value());
		}
	};

	std::function<bool(const QJsonObject &, ResourceTreeFolder &, const QString &, const QString &, int)> loadNode;
	loadNode = [&loadNode, &loadFiles](
		const QJsonObject & nodeObject,
		ResourceTreeFolder & node,
		const QString & groupName,
		const QString & parentName,
		int depth
	)
	{
		node.name = nodeObject.value("name").toString().trimmed();
		if(node.name.isEmpty())
		{
			logGlobal->warn("HD resource tree: skipped a node without a name in %s", parentName.toStdString());
			return false;
		}
		node.selectedByDefault = false;
		node.marked = nodeObject.value("marked").toBool(false);
		if(depth >= resourceTreeAlgorithmDepth)
		{
			const QString algorithmKey = nodeObject.value("algorithm").toString().trimmed();
			node.skipGeneration = algorithmKey.compare(QStringLiteral("xsrz"), Qt::CaseInsensitive) == 0
				|| algorithmKey.compare(QStringLiteral("xbrz"), Qt::CaseInsensitive) == 0;
			node.algorithm = algorithmFromTreeKey(algorithmKey, HDAlgorithm::REALESRGAN);
			loadFiles(nodeObject, node.files, groupName, node.name);
		}

		if(depth < resourceTreeAlgorithmDepth)
		{
			const QJsonArray children = nodeObject.value("children").toArray();
			for(const QJsonValue & childValue : children)
			{
				ResourceTreeFolder child;
				if(loadNode(childValue.toObject(), child, groupName, node.name, depth + 1))
					node.children.push_back(std::move(child));
			}
		}
		return true;
	};

	for(const QJsonValue & groupValue : groups)
	{
		const QJsonObject groupObject = groupValue.toObject();
		const QString groupName = groupObject.value("name").toString().trimmed();
		if(groupName.isEmpty())
		{
			logGlobal->warn("HD resource tree: skipped a group without a name");
			continue;
		}

		ResourceTreeGroup group;
		group.name = groupName;
		loadFiles(groupObject, group.files, groupName, groupName);
		for(const QJsonValue & folderValue : groupObject.value("folders").toArray())
		{
			ResourceTreeFolder folder;
			if(loadNode(folderValue.toObject(), folder, groupName, groupName, 2))
				group.folders.push_back(std::move(folder));
		}
		loadedGroups.push_back(std::move(group));
	}

	if(loadedGroups.empty())
		return false;
	resourceModel->resourceTreeGroups = std::move(loadedGroups);
	appendUnmappedResources(assignedResources);
	return true;
}



void HighResModDialog::buildFallbackResourceTree()
{
	resourceModel->resourceTreeGroups.clear();
	for(const QString & groupName : {QStringLiteral("本体"), QStringLiteral("资料片")})
	{
		ResourceTreeGroup group;
		group.name = groupName;
		resourceModel->resourceTreeGroups.push_back(std::move(group));
	}

	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
		{
			const int groupIndex =
				HighResModGenerator::categoryForResource(resource) == HighResModGenerator::EResourceCategory::EXPANSION
				? 1
				: 0;
			const QString categoryKey = HighResModGenerator::categoryKey(
				HighResModGenerator::semanticCategoryForResource(resource)
			);
			ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
			auto folder = std::find_if(
				group.folders.begin(),
				group.folders.end(),
				[](const ResourceTreeFolder & candidate)
				{
					return candidate.name == QStringLiteral("自动分类");
				}
			);
			if(folder == group.folders.end())
			{
				ResourceTreeFolder created;
				created.name = QStringLiteral("自动分类");
				group.folders.push_back(std::move(created));
				folder = std::prev(group.folders.end());
			}
			const QString categoryName = categoryKey.isEmpty() ? QStringLiteral("未映射资源") : categoryKey;
			auto category = std::find_if(
				folder->children.begin(),
				folder->children.end(),
				[&categoryName](const ResourceTreeFolder & candidate)
				{
					return candidate.name == categoryName;
				}
			);
			if(category == folder->children.end())
			{
				ResourceTreeFolder created;
				created.name = categoryName;
				folder->children.push_back(std::move(created));
				category = std::prev(folder->children.end());
			}
			category->files.push_back(resource);
		}
	}
}



void HighResModDialog::buildSourceModResourceTree()
{
	resourceModel->resourceTreeGroups.clear();
	std::map<QString, int> groupIndexes;
	std::map<QString, int> sourceGroupIndexes;
	for(const SourceModGroup & source : sourceModGroups)
	{
		auto group = groupIndexes.find(source.name);
		if(group == groupIndexes.end())
		{
			ResourceTreeGroup created;
			created.name = source.name;
			groupIndexes[source.name] = static_cast<int>(
				resourceModel->resourceTreeGroups.size()
			);
			resourceModel->resourceTreeGroups.push_back(std::move(created));
			group = groupIndexes.find(source.name);
		}
		sourceGroupIndexes[source.id] = group->second;
	}

	const auto treePathParts = [](const QString & outputDirectory)
	{
		QStringList result;
		for(const QString & part : outputDirectory.split(
			QLatin1Char('/'),
			Qt::SkipEmptyParts
		))
		{
			if(part.compare(QStringLiteral("mods"), Qt::CaseInsensitive) != 0)
				result.push_back(part);
		}
		return result;
	};

	const auto ensureFolder = [](
		ResourceTreeGroup & group,
		const QStringList & pathParts
	) -> ResourceTreeFolder *
	{
		if(pathParts.isEmpty())
			return nullptr;

		std::vector<ResourceTreeFolder> * siblings = &group.folders;
		ResourceTreeFolder * node = nullptr;
		for(const QString & part : pathParts)
		{
			auto existing = std::find_if(
				siblings->begin(),
				siblings->end(),
				[&part](const ResourceTreeFolder & candidate)
				{
					return candidate.name.compare(part, Qt::CaseInsensitive) == 0;
				}
			);
			if(existing == siblings->end())
			{
				ResourceTreeFolder created;
				created.name = part;
				siblings->push_back(std::move(created));
				existing = std::prev(siblings->end());
			}
			node = &*existing;
			siblings = &node->children;
		}
		return node;
	};

	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
		{
			const auto sourceGroup = resourceModel->resourceSourceGroups.find(resource);
			if(sourceGroup == resourceModel->resourceSourceGroups.end())
				continue;
			const auto groupIndex = sourceGroupIndexes.find(sourceGroup->second);
			if(groupIndex == sourceGroupIndexes.end())
				continue;
			const auto outputDirectory = resourceModel->resourceOutputDirectories.find(resource);
			if(outputDirectory == resourceModel->resourceOutputDirectories.end())
				continue;

			ResourceTreeGroup & group =
				resourceModel->resourceTreeGroups[groupIndex->second];
			const QStringList pathParts = treePathParts(outputDirectory->second);
			if(pathParts.isEmpty())
			{
				group.files.push_back(resource);
				continue;
			}

			ResourceTreeFolder * node = ensureFolder(group, pathParts);
			assert(node != nullptr);
			node->files.push_back(resource);
		}
	}

	std::function<void(std::vector<ResourceTreeFolder> &)> sortFolders;
	sortFolders = [&sortFolders](std::vector<ResourceTreeFolder> & folders)
	{
		std::sort(
			folders.begin(),
			folders.end(),
			[](const ResourceTreeFolder & left, const ResourceTreeFolder & right)
			{
				return resourceNameLess(
					left.name.toStdString(),
					right.name.toStdString()
				);
			}
		);
		for(ResourceTreeFolder & folder : folders)
			sortFolders(folder.children);
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		sortFolders(group.folders);
		std::sort(
			group.files.begin(),
			group.files.end(),
			[](const ResourcePath & lhs, const ResourcePath & rhs)
			{
				return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
			}
		);
	}
}



void HighResModDialog::regroupMainMenuResources()
{
	const auto catalog = resourceModel->resourceCatalog.find(HighResModGenerator::EResourceCategory::MAIN_MENU);
	if(catalog == resourceModel->resourceCatalog.end() || catalog->second.empty())
		return;

	const QString interfaceName = QStringLiteral("界面");
	const QString mainMenuName = QStringLiteral("主页菜单");
	QSet<QString> menuKeys;
	for(const ResourcePath & resource : catalog->second)
		menuKeys.insert(resourceCacheKey(resource));

	std::function<void(std::vector<ResourceTreeFolder> &)> removeMenuFiles;
	removeMenuFiles = [this, &menuKeys, &mainMenuName, &removeMenuFiles](std::vector<ResourceTreeFolder> & folders)
	{
		for(size_t folderIndex = 0; folderIndex < folders.size();)
		{
			ResourceTreeFolder & folder = folders[folderIndex];
			const bool isMainMenuFolder = folder.name == mainMenuName;
			const bool containsMenuResource = std::any_of(
				folder.files.begin(),
				folder.files.end(),
				[this, &menuKeys](const ResourcePath & resource)
				{
					return menuKeys.contains(resourceCacheKey(resource));
				}
			);
			std::erase_if(folder.files, [this, &menuKeys](const ResourcePath & resource)
			{
				return menuKeys.contains(resourceCacheKey(resource));
			});
			removeMenuFiles(folder.children);
			if(containsMenuResource && folder.files.empty() && folder.children.empty() && !isMainMenuFolder)
			{
				folders.erase(folders.begin() + folderIndex);
				continue;
			}
			++folderIndex;
		}
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		removeMenuFiles(group.folders);

	if(resourceModel->resourceTreeGroups.empty())
	{
		ResourceTreeGroup group;
		group.name = QStringLiteral("本体");
		resourceModel->resourceTreeGroups.push_back(std::move(group));
	}

	auto group = std::find_if(
		resourceModel->resourceTreeGroups.begin(),
		resourceModel->resourceTreeGroups.end(),
		[](const ResourceTreeGroup & candidate)
		{
			return candidate.name == QStringLiteral("本体");
		}
	);
	if(group == resourceModel->resourceTreeGroups.end())
		group = resourceModel->resourceTreeGroups.begin();

	ResourceTreeFolder * interfaceFolder = nullptr;
	for(ResourceTreeFolder & folder : group->folders)
	{
		if(folder.name == interfaceName)
		{
			interfaceFolder = &folder;
			break;
		}
	}
	if(!interfaceFolder)
	{
		ResourceTreeFolder created;
		created.name = interfaceName;
		group->folders.insert(group->folders.begin(), std::move(created));
		interfaceFolder = &group->folders.front();
	}

	ResourceTreeFolder menuFolder;
	menuFolder.name = mainMenuName;
	menuFolder.algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
	QSet<QString> menuFileKeys;
	for(size_t index = interfaceFolder->children.size(); index > 0; --index)
	{
		ResourceTreeFolder & child = interfaceFolder->children[index - 1];
		if(child.name != mainMenuName)
			continue;
		for(const ResourcePath & resource : child.files)
		{
			const QString key = resourceCacheKey(resource);
			if(menuFileKeys.contains(key))
				continue;
			menuFileKeys.insert(key);
			menuFolder.files.push_back(resource);
		}
		interfaceFolder->children.erase(interfaceFolder->children.begin() + (index - 1));
	}
	for(const ResourcePath & resource : catalog->second)
	{
		const QString key = resourceCacheKey(resource);
		if(menuFileKeys.contains(key))
			continue;
		menuFileKeys.insert(key);
		menuFolder.files.push_back(resource);
	}
	std::sort(
		menuFolder.files.begin(),
		menuFolder.files.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	interfaceFolder->children.insert(interfaceFolder->children.begin(), std::move(menuFolder));
}



void HighResModDialog::appendUnmappedResources(const QSet<QString> & assignedResources)
{
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : resources)
		{
			const QString resourceKey = resourceCacheKey(resource);
			if(assignedResources.contains(resourceKey))
				continue;

			const int groupIndex =
				HighResModGenerator::categoryForResource(resource) == HighResModGenerator::EResourceCategory::EXPANSION
				? 1
				: 0;
			while(static_cast<int>(resourceModel->resourceTreeGroups.size()) <= groupIndex)
			{
				ResourceTreeGroup group;
				group.name = resourceModel->resourceTreeGroups.empty() ? QStringLiteral("本体") : QStringLiteral("资料片");
				resourceModel->resourceTreeGroups.push_back(std::move(group));
			}

			ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
			ResourceTreeFolder * folder = nullptr;
			for(ResourceTreeFolder & candidate : group.folders)
			{
				if(candidate.name == QStringLiteral("未分类"))
				{
					folder = &candidate;
					break;
				}
			}
			if(!folder)
			{
				ResourceTreeFolder created;
				created.name = QStringLiteral("未分类");
				group.folders.push_back(std::move(created));
				folder = &group.folders.back();
			}

			const QString categoryKey = HighResModGenerator::categoryKey(category);
			const QString categoryName = categoryKey.isEmpty() ? QStringLiteral("未映射资源") : categoryKey;
			ResourceTreeFolder * categoryFolder = nullptr;
			for(ResourceTreeFolder & candidate : folder->children)
			{
				if(candidate.name == categoryName)
				{
					categoryFolder = &candidate;
					break;
				}
			}
			if(!categoryFolder)
			{
				ResourceTreeFolder created;
				created.name = categoryName;
				folder->children.push_back(std::move(created));
				categoryFolder = &folder->children.back();
			}
			categoryFolder->files.push_back(resource);
		}
	}
}



void HighResModDialog::saveResourceTree()
{
	const auto saveFiles = [this](const std::vector<ResourcePath> & nodeFiles)
	{
		QJsonArray files;
		for(const ResourcePath & resource : nodeFiles)
		{
			QJsonObject fileObject{
				{"name", QString::fromStdString(resource.getOriginalName()).toUpper()},
				{"type", static_cast<int>(resource.getType())}
			};
			const QString key = resourceCacheKey(resource);
			const QString reference = resourceModel->resourceReferences.value(key).trimmed();
			if(!reference.isEmpty())
				fileObject.insert("reference", reference);
			files.push_back(fileObject);
		}
		return files;
	};

	std::function<QJsonObject(const ResourceTreeFolder &, QTreeWidgetItem *, int)> saveNode;
	saveNode = [&saveNode, &saveFiles](const ResourceTreeFolder & node, QTreeWidgetItem * item, int depth)
	{
		QJsonObject nodeObject;
		nodeObject.insert("name", node.name);
		if(node.marked)
			nodeObject.insert("marked", true);
		if(depth >= resourceTreeAlgorithmDepth)
		{
			nodeObject.insert(
				"algorithm",
				node.skipGeneration ? QStringLiteral("xSRZ") : algorithmTreeKey(node.algorithm)
			);
			nodeObject.insert("files", saveFiles(node.files));
		}

		if(depth < resourceTreeAlgorithmDepth)
		{
			QJsonArray children;
			for(size_t childIndex = 0; childIndex < node.children.size(); ++childIndex)
			{
				QTreeWidgetItem * childItem =
					item && childIndex < static_cast<size_t>(item->childCount()) ? item->child(static_cast<int>(childIndex)) : nullptr;
				children.push_back(saveNode(node.children[childIndex], childItem, depth + 1));
			}
			nodeObject.insert("children", children);
		}
		return nodeObject;
	};

	QJsonArray groups;
	for(size_t groupIndex = 0; groupIndex < resourceModel->resourceTreeGroups.size(); ++groupIndex)
	{
		const ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
		QTreeWidgetItem * groupItem = nullptr;
		for(int index = 0; index < allResourcesRoot->childCount(); ++index)
		{
			QTreeWidgetItem * candidate = allResourcesRoot->child(index);
			if(candidate->data(0, GroupIndexRole).toInt() == static_cast<int>(groupIndex))
			{
				groupItem = candidate;
				break;
			}
		}

		QJsonObject groupObject;
		groupObject.insert("name", group.name);
		if(!group.files.empty())
			groupObject.insert("files", saveFiles(group.files));

		QJsonArray folders;
		for(size_t folderIndex = 0; folderIndex < group.folders.size(); ++folderIndex)
		{
			const ResourceTreeFolder & folder = group.folders[folderIndex];
			QTreeWidgetItem * folderItem =
				groupItem && folderIndex < static_cast<size_t>(groupItem->childCount())
				? groupItem->child(static_cast<int>(folderIndex))
				: nullptr;
			folders.push_back(saveNode(folder, folderItem, 2));
		}
		groupObject.insert("folders", folders);
		groups.push_back(groupObject);
	}

	const QJsonObject root{
		{"version", resourceTreeVersion},
		{"groups", groups}
	};
	const QString path = resourceTreePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	const QByteArray serialized = QJsonDocument(root).toJson(QJsonDocument::Indented);
	if(!file.open(QIODevice::WriteOnly)
	   || file.write(serialized) != serialized.size()
	   || !file.commit())
	{
		QMessageBox::critical(this, tr("Failed to save resource tree"), tr("Could not write %1.").arg(path));
		return;
	}
	setStatusText(tr("Resource tree saved to %1").arg(path));
}



void HighResModDialog::refreshGenerationExcludedResources()
{
	QSet<QString> excluded;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> algorithms;
	std::function<void(const ResourceTreeFolder &, bool)> scanNode;
	scanNode = [&scanNode, &excluded, &algorithms](
		const ResourceTreeFolder & node,
		bool inheritedSkip
	)
	{
		const bool skipNode = inheritedSkip || node.skipGeneration;
		for(const ResourcePath & resource : node.files)
		{
			if(skipNode)
				excluded.insert(resourceCacheKey(resource));
			else
				algorithms.try_emplace(resource, node.algorithm);
		}
		for(const ResourceTreeFolder & child : node.children)
			scanNode(child, skipNode);
	};

	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			algorithms.try_emplace(resource, HDAlgorithm::REALESRGAN);
		for(const ResourceTreeFolder & folder : group.folders)
			scanNode(folder, false);
	}

	resourceModel->generationExcludedResourceKeys = std::move(excluded);
	resourceModel->resourceAlgorithms = std::move(algorithms);
	for(const QString & key : resourceModel->generationExcludedResourceKeys)
		resourceModel->selectedResourceKeys.remove(key);
}
