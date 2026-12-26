/*
 * HighResResourceTree.cpp, part of VCMI engine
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


void HighResModDialog::rebuildResourceTreeWidget()
{
	refreshGenerationExcludedResources();
	const QSignalBlocker blocker(categoryTree);
	categoryTree->clear();
	allResourcesRoot = nullptr;

	const bool hasConfiguredGroups = std::any_of(
		resourceModel->resourceTreeGroups.begin(),
		resourceModel->resourceTreeGroups.end(),
		[](const ResourceTreeGroup & group)
		{
			return !group.virtualGroup;
		}
	);
	const bool hasConfiguredRoot =
		hasConfiguredGroups || !resourceModel->resourceTreeRootFiles.empty();
	if(hasConfiguredRoot)
	{
		allResourcesRoot = new QTreeWidgetItem(categoryTree);
		allResourcesRoot->setText(0, resourceModel->resourceTreeRootName);
		QFont rootFont = allResourcesRoot->font(0);
		rootFont.setBold(true);
		allResourcesRoot->setFont(0, rootFont);
		allResourcesRoot->setData(0, GroupIndexRole, -1);
		allResourcesRoot->setData(0, GroupNameRole, resourceModel->resourceTreeRootName);
		allResourcesRoot->setFlags(allResourcesRoot->flags() | Qt::ItemIsUserCheckable);
		allResourcesRoot->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
	}

	std::function<bool(QTreeWidgetItem *, const ResourceTreeFolder &, const QVariantList &)> createNode;
	createNode = [this, &createNode](QTreeWidgetItem * parentItem, const ResourceTreeFolder & node, const QVariantList & nodePath)
	{
		auto * item = new QTreeWidgetItem(parentItem);
		item->setText(0, node.name);
		item->setData(0, GroupIndexRole, parentItem->data(0, GroupIndexRole).toInt());
		item->setData(0, NodePathRole, nodePath);
		item->setData(0, FolderNameRole, node.name);
		item->setData(0, TotalResourcesRole, static_cast<int>(node.files.size()));
		item->setData(0, GeneratedResourcesRole, 0);
		item->setData(0, UnavailableResourcesRole, 0);
		item->setData(0, StatusReadyRole, false);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);

		bool anySelected = node.selectedByDefault;
		for(size_t childIndex = 0; childIndex < node.children.size(); ++childIndex)
		{
			QVariantList childPath = nodePath;
			childPath.push_back(static_cast<int>(childIndex));
			anySelected = createNode(item, node.children[childIndex], childPath) || anySelected;
		}
		item->setCheckState(0, anySelected ? Qt::Checked : Qt::Unchecked);
		item->setExpanded(false);
		return anySelected;
	};

	const auto appendGroup = [&](size_t groupIndex, QTreeWidgetItem * parentItem, bool expanded)
	{
		const ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
		auto * groupItem = parentItem != nullptr
			? new QTreeWidgetItem(parentItem)
			: new QTreeWidgetItem(categoryTree);
		groupItem->setText(0, group.name);
		if(group.virtualGroup)
		{
			QFont groupFont = groupItem->font(0);
			groupFont.setBold(true);
			groupItem->setFont(0, groupFont);
		}
		groupItem->setData(0, GroupIndexRole, static_cast<int>(groupIndex));
		groupItem->setData(0, GroupNameRole, group.name);
		groupItem->setData(0, TotalResourcesRole, static_cast<int>(group.files.size()));
		groupItem->setData(0, GeneratedResourcesRole, 0);
		groupItem->setData(0, UnavailableResourcesRole, 0);
		groupItem->setData(0, StatusReadyRole, false);
		groupItem->setFlags(groupItem->flags() | Qt::ItemIsUserCheckable);
		groupItem->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);

		bool anySelected = !group.files.empty();
		for(size_t nodeIndex = 0; nodeIndex < group.folders.size(); ++nodeIndex)
		{
			QVariantList nodePath;
			nodePath.push_back(static_cast<int>(nodeIndex));
			anySelected = createNode(groupItem, group.folders[nodeIndex], nodePath) || anySelected;
		}
		groupItem->setCheckState(0, anySelected ? Qt::Checked : Qt::Unchecked);
		groupItem->setExpanded(expanded);
	};

	for(size_t groupIndex = 0; groupIndex < resourceModel->resourceTreeGroups.size(); ++groupIndex)
	{
		if(!resourceModel->resourceTreeGroups[groupIndex].virtualGroup && allResourcesRoot != nullptr)
			appendGroup(groupIndex, allResourcesRoot, false);
	}
	if(allResourcesRoot != nullptr)
	{
		allResourcesRoot->setCheckState(0, Qt::Checked);
		allResourcesRoot->setExpanded(true);
	}
	for(size_t groupIndex = 0; groupIndex < resourceModel->resourceTreeGroups.size(); ++groupIndex)
	{
		if(resourceModel->resourceTreeGroups[groupIndex].virtualGroup)
			appendGroup(groupIndex, nullptr, true);
	}

	updateCategoryTreeWidth();
	loadPostProcessingSelection();
	rebuildPostProcessingScopeTree();
}



HighResModDialog::ResourceTreeFolder * HighResModDialog::nodeForPath(int groupIndex, const QVariantList & path)
{
	if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()) || path.isEmpty())
		return nullptr;

	ResourceTreeFolder * node = nullptr;
	auto * nodes = &resourceModel->resourceTreeGroups[groupIndex].folders;
	for(const QVariant & pathPart : path)
	{
		const int index = pathPart.toInt();
		if(index < 0 || index >= static_cast<int>(nodes->size()))
			return nullptr;
		node = &(*nodes)[index];
		nodes = &node->children;
	}
	return node;
}



const HighResModDialog::ResourceTreeFolder * HighResModDialog::nodeForPath(int groupIndex, const QVariantList & path) const
{
	if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()) || path.isEmpty())
		return nullptr;

	const ResourceTreeFolder * node = nullptr;
	const auto * nodes = &resourceModel->resourceTreeGroups[groupIndex].folders;
	for(const QVariant & pathPart : path)
	{
		const int index = pathPart.toInt();
		if(index < 0 || index >= static_cast<int>(nodes->size()))
			return nullptr;
		node = &(*nodes)[index];
		nodes = &node->children;
	}
	return node;
}



HighResModDialog::ResourceTreeFolder * HighResModDialog::folderForItem(QTreeWidgetItem * item)
{
	if(!item || !item->data(0, NodePathRole).isValid())
		return nullptr;
	return nodeForPath(item->data(0, GroupIndexRole).toInt(), item->data(0, NodePathRole).toList());
}



const HighResModDialog::ResourceTreeFolder * HighResModDialog::folderForItem(const QTreeWidgetItem * item) const
{
	if(!item || !item->data(0, NodePathRole).isValid())
		return nullptr;
	return nodeForPath(item->data(0, GroupIndexRole).toInt(), item->data(0, NodePathRole).toList());
}



std::vector<ResourcePath> HighResModDialog::resourcesForTreeItem(
	const QTreeWidgetItem * item,
	bool recursive
) const
{
	std::vector<ResourcePath> result;
	if(!item)
		return result;

	QSet<QString> seen;
	std::function<void(const ResourceTreeFolder &, bool)> appendFolder;
	appendFolder = [&result, &seen, &appendFolder](
		const ResourceTreeFolder & folder,
		bool appendChildren
	)
	{
		for(const ResourcePath & resource : folder.files)
		{
			const QString key = resourceCacheKey(resource);
			if(seen.contains(key))
				continue;
			seen.insert(key);
			result.push_back(resource);
		}
		if(appendChildren)
			for(const ResourceTreeFolder & child : folder.children)
				appendFolder(child, true);
	};

	if(item == allResourcesRoot)
	{
		for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
		{
			const QString key = resourceCacheKey(resource);
			if(seen.contains(key))
				continue;
			seen.insert(key);
			result.push_back(resource);
		}
		for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		{
			if(group.virtualGroup)
				continue;
			for(const ResourcePath & resource : group.files)
			{
				const QString key = resourceCacheKey(resource);
				if(seen.contains(key))
					continue;
				seen.insert(key);
				result.push_back(resource);
			}
			for(const ResourceTreeFolder & folder : group.folders)
				appendFolder(folder, true);
		}
	}
	else if(const ResourceTreeFolder * folder = folderForItem(item))
	{
		appendFolder(*folder, recursive);
	}
	else
	{
		const int groupIndex = item->data(0, GroupIndexRole).toInt();
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return result;
		for(const ResourcePath & resource : resourceModel->resourceTreeGroups[groupIndex].files)
		{
			const QString key = resourceCacheKey(resource);
			if(seen.contains(key))
				continue;
			seen.insert(key);
			result.push_back(resource);
		}
		if(recursive)
			for(const ResourceTreeFolder & folder : resourceModel->resourceTreeGroups[groupIndex].folders)
				appendFolder(folder, true);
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



QTreeWidgetItem * HighResModDialog::categoryItemForResource(const ResourcePath & resource) const
{
	const QString key = resourceCacheKey(resource);
	if(allResourcesRoot != nullptr
		&& std::any_of(
			resourceModel->resourceTreeRootFiles.begin(),
			resourceModel->resourceTreeRootFiles.end(),
			[&key](const ResourcePath & file)
			{
				return resourceCacheKey(file) == key;
			}
		))
	{
		return allResourcesRoot;
	}

	std::function<QTreeWidgetItem *(QTreeWidgetItem *, const ResourceTreeFolder &)> findItem;
	findItem = [&key, &findItem](QTreeWidgetItem * item, const ResourceTreeFolder & folder) -> QTreeWidgetItem *
	{
		const auto found = std::find_if(
			folder.files.begin(),
			folder.files.end(),
			[&key](const ResourcePath & file)
			{
				return resourceCacheKey(file) == key;
			}
		);
		if(found != folder.files.end())
			return item;

		for(int childIndex = 0; childIndex < item->childCount() && childIndex < static_cast<int>(folder.children.size()); ++childIndex)
		{
			if(QTreeWidgetItem * result = findItem(item->child(childIndex), folder.children[childIndex]))
				return result;
		}
		return nullptr;
	};

	const auto findInGroupItem = [&](QTreeWidgetItem * groupItem) -> QTreeWidgetItem *
	{
		const int groupIndex = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return nullptr;
		const ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
		const auto found = std::find_if(
			group.files.begin(),
			group.files.end(),
			[&key](const ResourcePath & file)
			{
				return resourceCacheKey(file) == key;
			}
		);
		if(found != group.files.end())
			return groupItem;

		const auto & nodes = group.folders;
		for(int nodeIndex = 0; nodeIndex < groupItem->childCount() && nodeIndex < static_cast<int>(nodes.size()); ++nodeIndex)
		{
			if(QTreeWidgetItem * result = findItem(groupItem->child(nodeIndex), nodes[nodeIndex]))
				return result;
		}
		return nullptr;
	};

	if(allResourcesRoot != nullptr)
	{
		for(int rootIndex = 0; rootIndex < allResourcesRoot->childCount(); ++rootIndex)
		{
			if(QTreeWidgetItem * result = findInGroupItem(allResourcesRoot->child(rootIndex)))
				return result;
		}
	}
	for(int topIndex = 0; topIndex < categoryTree->topLevelItemCount(); ++topIndex)
	{
		QTreeWidgetItem * topItem = categoryTree->topLevelItem(topIndex);
		if(topItem == allResourcesRoot)
			continue;
		if(QTreeWidgetItem * result = findInGroupItem(topItem))
			return result;
	}
	return nullptr;
}



void HighResModDialog::treeResourcesDropped(QTreeWidgetItem * item, const QStringList & resourceKeys)
{
	std::vector<ResourcePath> * targetFiles = nullptr;
	if(item == allResourcesRoot)
	{
		targetFiles = &resourceModel->resourceTreeRootFiles;
	}
	else if(ResourceTreeFolder * targetFolder = folderForItem(item))
	{
		targetFiles = &targetFolder->files;
	}
	else if(item)
	{
		const int groupIndex = item->data(0, GroupIndexRole).toInt();
		if(
			groupIndex >= 0
			&& groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size())
			&& item->data(0, NodePathRole).toList().isEmpty()
		)
		{
			targetFiles = &resourceModel->resourceTreeGroups[groupIndex].files;
		}
	}
	if(!targetFiles || resourceKeys.isEmpty())
		return;

	QSet<QString> movedKeys;
	for(const QString & key : resourceKeys)
		movedKeys.insert(key);

	std::vector<ResourcePath> movedResources;
	for(const QString & key : resourceKeys)
	{
		auto resource = resourceModel->resourceLookup.constFind(key);
		if(resource != resourceModel->resourceLookup.constEnd())
		{
			movedResources.push_back(resource.value());
			continue;
		}
		for(const auto & [category, resources] : resourceModel->resourceCatalog)
		{
			const auto found = std::find_if(
				resources.begin(),
				resources.end(),
				[&key](const ResourcePath & candidate)
				{
					return resourceCacheKey(candidate) == key;
				}
			);
			if(found != resources.end())
			{
				movedResources.push_back(*found);
				break;
			}
		}
	}

	if(movedResources.empty())
		return;

	std::function<void(ResourceTreeFolder &)> removeMovedResources;
	removeMovedResources = [&movedKeys, &removeMovedResources](ResourceTreeFolder & folder)
	{
		folder.files.erase(
			std::remove_if(
				folder.files.begin(),
				folder.files.end(),
				[&movedKeys](const ResourcePath & resource)
				{
					return movedKeys.contains(resourceCacheKey(resource));
				}
			),
			folder.files.end()
		);
		for(ResourceTreeFolder & child : folder.children)
			removeMovedResources(child);
	};
	resourceModel->resourceTreeRootFiles.erase(
		std::remove_if(
			resourceModel->resourceTreeRootFiles.begin(),
			resourceModel->resourceTreeRootFiles.end(),
			[&movedKeys](const ResourcePath & resource)
			{
				return movedKeys.contains(resourceCacheKey(resource));
			}
		),
		resourceModel->resourceTreeRootFiles.end()
	);
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		group.files.erase(
			std::remove_if(
				group.files.begin(),
				group.files.end(),
				[&movedKeys](const ResourcePath & resource)
				{
					return movedKeys.contains(resourceCacheKey(resource));
				}
			),
			group.files.end()
		);
		for(ResourceTreeFolder & folder : group.folders)
			removeMovedResources(folder);
	}

	targetFiles->insert(targetFiles->end(), movedResources.begin(), movedResources.end());
	std::sort(
		targetFiles->begin(),
		targetFiles->end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);

	for(const ResourcePath & resource : movedResources)
		resourceModel->resourceLookup.insert(resourceCacheKey(resource), resource);

	refreshGenerationStatus();
	if(categoryTree->currentItem() == item)
		categorySelected(item, nullptr);
	else
		categoryTree->setCurrentItem(item);
	setStatusText(tr("Moved %n file(s) to %1.", "", static_cast<int>(movedResources.size())).arg(item->text(0)));
}



void HighResModDialog::updateSelectionFromTreeItem(
	QTreeWidgetItem * item,
	const std::vector<ResourcePath> & resources
)
{
	if(!item || !(item->flags() & Qt::ItemIsUserCheckable))
		return;

	const bool select = item->checkState(0) != Qt::Unchecked;
	for(const ResourcePath & resource : resources)
	{
		const QString key = resourceCacheKey(resource);
		resourceModel->resourceLookup.insert(key, resource);
		if(resourceModel->generatedResourceKeys.contains(key)
			|| resourceModel->generationExcludedResourceKeys.contains(key)
			|| resourceModel->unavailableResourceKeys.contains(key))
		{
			resourceModel->selectedResourceKeys.remove(key);
			continue;
		}
		if(select)
			resourceModel->selectedResourceKeys.insert(key);
		else
			resourceModel->selectedResourceKeys.remove(key);
	}
}



void HighResModDialog::updateCategoryTreeWidth()
{
	if(!allResourcesRoot || resourceTable->isHidden())
		return;

	const QFontMetrics metrics(categoryTree->font());
	int requiredWidth = 180;
	const std::function<void(QTreeWidgetItem *, int)> scanItem = [&](QTreeWidgetItem * item, int depth)
	{
		requiredWidth = std::max(
			requiredWidth,
			metrics.horizontalAdvance(item->text(0)) + (depth + 1) * categoryTree->indentation() + 64
		);
		for(int index = 0; index < item->childCount(); ++index)
			scanItem(item->child(index), depth + 1);
	};
	scanItem(allResourcesRoot, 0);

	categoryTree->setMinimumWidth(requiredWidth);
	if(QWidget * container = categoryTree->parentWidget())
		container->setMinimumWidth(requiredWidth);
	updateThreeColumnLayout();
}



void HighResModDialog::updateTreeSelectionStates()
{
	if(categoryTree->topLevelItemCount() == 0)
		return;
	const QSignalBlocker blocker(categoryTree);

	struct Counts
	{
		int total = 0;
		int generated = 0;
		int selectable = 0;
		int selected = 0;
		int excluded = 0;
		int unavailable = 0;

		void add(const Counts & other)
		{
			total += other.total;
			generated += other.generated;
			selectable += other.selectable;
			selected += other.selected;
			excluded += other.excluded;
			unavailable += other.unavailable;
		}
	};
	struct NodeState
	{
		Counts counts;
		QSet<QString> schemes;

		void add(const NodeState & other)
		{
			counts.add(other.counts);
			schemes.unite(other.schemes);
		}
	};

	const QBrush schemeBrush(QColor(97, 112, 128));
	const QBrush countBrush(QColor(132, 144, 157));

	const auto countResource = [this](Counts & counts, const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		const bool generated = resourceModel->generatedResourceKeys.contains(key);
		const bool excluded = resourceModel->generationExcludedResourceKeys.contains(key);
		const bool unavailable = resourceModel->unavailableResourceKeys.contains(key);
		const bool selectable = !generated && !excluded && !unavailable;
		++counts.total;
		counts.generated += generated ? 1 : 0;
		counts.excluded += excluded ? 1 : 0;
		counts.unavailable += unavailable ? 1 : 0;
		counts.selectable += selectable ? 1 : 0;
		counts.selected += selectable && resourceModel->selectedResourceKeys.contains(key) ? 1 : 0;
	};

	const auto schemeLabel = [this](HDAlgorithm algorithm, bool skipped) -> QString
	{
		return skipped ? tr("None") : algorithmDisplayName(algorithm);
	};

	const auto formatSchemeSummary = [this](
		const QSet<QString> & schemes,
		const QString & fallbackLabel
	) -> QString
	{
		if(schemes.isEmpty())
			return fallbackLabel;
		if(schemes.size() == 1)
			return *schemes.cbegin();
		return tr("Mixed");
	};

	const auto applyNodeVisuals = [
		this,
		&schemeBrush,
		&countBrush,
		&formatSchemeSummary
	](
		QTreeWidgetItem * item,
		const QString & name,
		const NodeState & state,
		bool skipGeneration,
		const QString & fallbackScheme
	)
	{
		const Counts & counts = state.counts;
		const QString schemeText = formatSchemeSummary(state.schemes, fallbackScheme);
		const QString countText = QStringLiteral("%1/%2")
			.arg(counts.generated)
			.arg(counts.total);

		item->setText(0, name);
		item->setText(1, schemeText);
		item->setText(2, countText);
		item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
		item->setData(0, Qt::ForegroundRole, QVariant());
		item->setForeground(1, schemeBrush);
		item->setForeground(2, countBrush);
		item->setData(0, TotalResourcesRole, counts.total);
		item->setData(0, GeneratedResourcesRole, counts.generated);
		item->setData(0, UnavailableResourcesRole, counts.unavailable);
		item->setData(0, StatusReadyRole, true);
		item->setDisabled(false);

		const bool completed = counts.total > 0 && counts.generated == counts.total;
		const bool fullySelected = !skipGeneration
			&& counts.selectable > 0
			&& counts.selected == counts.selectable;
		const bool partiallySelected = !skipGeneration
			&& !completed
			&& counts.selected > 0
			&& counts.selected < counts.selectable;
		const bool checkDisabled = skipGeneration || counts.selectable == 0;

		TreeCheckVisualState visualState = TreeCheckVisualState::Ready;
		if(fullySelected)
			visualState = TreeCheckVisualState::Selected;
		else if(partiallySelected)
			visualState = TreeCheckVisualState::PartialSelected;
		else if(completed)
			visualState = TreeCheckVisualState::Generated;
		else if(counts.generated > 0)
			visualState = checkDisabled
				? TreeCheckVisualState::PartialGeneratedDisabled
				: TreeCheckVisualState::PartialGenerated;
		else if(skipGeneration || checkDisabled)
			visualState = TreeCheckVisualState::Disabled;

		item->setData(0, TreeCheckStateRole, static_cast<int>(visualState));
		item->setData(0, DisabledCheckboxRole, checkDisabled);

		if(checkDisabled)
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setCheckState(0, completed ? Qt::Checked : Qt::Unchecked);
		}
		else
		{
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(
				0,
				fullySelected
					? Qt::Checked
					: partiallySelected
						? Qt::PartiallyChecked
						: Qt::Unchecked
			);
		}

		QString checkTooltip;
		if(fullySelected)
			checkTooltip = tr("Selected %1 / %2").arg(counts.selected).arg(counts.selectable);
		else if(partiallySelected)
			checkTooltip = tr("Partially selected %1 / %2").arg(counts.selected).arg(counts.selectable);
		else if(completed)
			checkTooltip = tr("Already generated %1 / %2").arg(counts.generated).arg(counts.total);
		else if(skipGeneration)
			checkTooltip = tr("Disabled: excluded from HD generation");
		else if(counts.generated > 0 && checkDisabled)
			checkTooltip = tr("Partially generated %1 / %2; not selectable").arg(counts.generated).arg(counts.total);
		else if(counts.generated > 0)
			checkTooltip = tr("Partially generated %1 / %2; selected %3 / %4")
				.arg(counts.generated)
				.arg(counts.total)
				.arg(counts.selected)
				.arg(counts.selectable);
		else if(checkDisabled)
			checkTooltip = tr("Disabled: no generatable files");
		else
			checkTooltip = tr("Available for generation");

		item->setToolTip(0, QStringLiteral("%1\n%2").arg(name, checkTooltip));
		item->setToolTip(1, schemeText);
		item->setToolTip(2, tr("Generated %1 / Total %2").arg(counts.generated).arg(counts.total));
	};

	std::function<NodeState(QTreeWidgetItem *, const ResourceTreeFolder &, bool)> updateNode;
	updateNode = [&](QTreeWidgetItem * item, const ResourceTreeFolder & node, bool inheritedSkip)
	{
		const bool skipped = inheritedSkip || node.skipGeneration;
		NodeState state;
		for(const ResourcePath & resource : node.files)
			countResource(state.counts, resource);
		if(!node.files.empty())
			state.schemes.insert(schemeLabel(node.algorithm, skipped));

		const int childCount = std::min(
			item->childCount(),
			static_cast<int>(node.children.size())
		);
		for(int childIndex = 0; childIndex < childCount; ++childIndex)
		{
			state.add(updateNode(
				item->child(childIndex),
				node.children[childIndex],
				skipped
			));
		}

		applyNodeVisuals(
			item,
			node.name,
			state,
			skipped,
			schemeLabel(node.algorithm, skipped)
		);
		return state;
	};

	const auto updateGroupItem = [&](QTreeWidgetItem * groupItem) -> NodeState
	{
		NodeState groupState;
		const int groupIndex = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return groupState;
		const ResourceTreeGroup & groupData =
			resourceModel->resourceTreeGroups[groupIndex];
		for(const ResourcePath & resource : groupData.files)
			countResource(groupState.counts, resource);
		if(!groupData.files.empty())
			groupState.schemes.insert(schemeLabel(groupData.algorithm, groupData.skipGeneration));

		const int folderCount = std::min(
			groupItem->childCount(),
			static_cast<int>(groupData.folders.size())
		);
		for(int nodeIndex = 0; nodeIndex < folderCount; ++nodeIndex)
		{
			groupState.add(updateNode(
				groupItem->child(nodeIndex),
				groupData.folders[nodeIndex],
				groupData.skipGeneration
			));
		}

		applyNodeVisuals(
			groupItem,
			groupData.name,
			groupState,
			groupData.skipGeneration,
			schemeLabel(groupData.algorithm, groupData.skipGeneration)
		);
		return groupState;
	};

	if(allResourcesRoot != nullptr)
	{
		NodeState rootState;
		for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
			countResource(rootState.counts, resource);
		if(!resourceModel->resourceTreeRootFiles.empty())
			rootState.schemes.insert(algorithmDisplayName(HDAlgorithm::REALESRGAN));

		for(int childIndex = 0; childIndex < allResourcesRoot->childCount(); ++childIndex)
			rootState.add(updateGroupItem(allResourcesRoot->child(childIndex)));

		applyNodeVisuals(
			allResourcesRoot,
			resourceModel->resourceTreeRootName,
			rootState,
			false,
			QStringLiteral("-")
		);
	}

	for(int topIndex = 0; topIndex < categoryTree->topLevelItemCount(); ++topIndex)
	{
		QTreeWidgetItem * topItem = categoryTree->topLevelItem(topIndex);
		if(topItem == allResourcesRoot)
			continue;
		updateGroupItem(topItem);
	}

	updateResourceTableHeaderState();
	updateGenerationScopeSummaries();
}



std::vector<ResourcePath> HighResModDialog::selectedResources() const
{
	return resourceModel->selectedResources();
}



void HighResModDialog::categoryItemChanged(QTreeWidgetItem * item)
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	setStatusText(tr("Updating selection..."));
	const std::vector<ResourcePath> changedResources = resourcesForTreeItem(item);
	updateSelectionFromTreeItem(item, changedResources);
	updateTreeSelectionStates();
	QSet<QString> changedKeys;
	changedKeys.reserve(static_cast<int>(changedResources.size()));
	for(const ResourcePath & resource : changedResources)
		changedKeys.insert(resourceCacheKey(resource));
	const bool updatesEnabled = resourceTable->updatesEnabled();
	resourceTable->setUpdatesEnabled(false);
	for(int row = 0;
		row < resourceModel->listedResources.size()
			&& row < resourceTable->rowCount();
		++row)
	{
		if(changedKeys.contains(resourceCacheKey(resourceModel->listedResources.at(row))))
			syncResourceRow(row);
	}
	resourceTable->setUpdatesEnabled(updatesEnabled);
	resourceTable->viewport()->update();
	updateResourceTableHeaderState();
	updateStartButtonState();
	setStatusText(tr("Selection updated."));
	QGuiApplication::restoreOverrideCursor();
}



void HighResModDialog::selectCategoryInTree(const ResourcePath & resource)
{
	QTreeWidgetItem * item = categoryItemForResource(resource);
	if(!item)
		return;
	for(QTreeWidgetItem * parent = item->parent(); parent; parent = parent->parent())
		parent->setExpanded(true);

	const QSignalBlocker blocker(categoryTree);
	categoryTree->setCurrentItem(item);
	categoryTree->scrollToItem(item);
}



void HighResModDialog::categorySelected(QTreeWidgetItem * current, QTreeWidgetItem * previous)
{
	Q_UNUSED(previous);
	if(resourceTable->isHidden())
		return;

	if(!searchEdit->text().isEmpty())
	{
		searchTimer->stop();
		const QSignalBlocker blocker(searchEdit);
		searchEdit->clear();
	}

	if(!current)
	{
		clearResourceList();
		previewLabel->setText(tr("Select a resource category."));
		return;
	}

	showResourceList(
		resourcesForTreeItem(current, false),
		tr("No files are assigned directly to this folder.")
	);
}



void HighResModDialog::selectRecommendedTreeResources()
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	resourceModel->selectedResourceKeys.clear();
	const auto selectFiles = [this](
		const std::vector<ResourcePath> & files,
		bool skipped,
		HDAlgorithm algorithm
	)
	{
		if(skipped || algorithm == HDAlgorithm::XBRZ)
			return;
		for(const ResourcePath & resource : files)
		{
			const QString key = resourceCacheKey(resource);
			if(!resourceModel->generatedResourceKeys.contains(key)
				&& !resourceModel->generationExcludedResourceKeys.contains(key)
				&& !resourceModel->unavailableResourceKeys.contains(key))
				resourceModel->selectedResourceKeys.insert(key);
		}
	};
	std::function<void(const ResourceTreeFolder &, bool)> selectNode;
	selectNode = [this, &selectNode, &selectFiles](
		const ResourceTreeFolder & node,
		bool inheritedSkip
	)
	{
		const bool skipped = inheritedSkip || node.skipGeneration;
		selectFiles(node.files, skipped, node.algorithm);
		for(const ResourceTreeFolder & child : node.children)
			selectNode(child, skipped);
	};
	selectFiles(
		resourceModel->resourceTreeRootFiles,
		false,
		HDAlgorithm::REALESRGAN
	);
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		selectFiles(group.files, group.skipGeneration, group.algorithm);
		for(const ResourceTreeFolder & node : group.folders)
			selectNode(node, group.skipGeneration);
	}
	{
		const QSignalBlocker blocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size(); ++row)
			syncResourceRow(row);
	}
	updateTreeSelectionStates();
	updateResourceTableHeaderState();
	updateStartButtonState();
	setStatusText(tr("Selected recommended resources."));
	QGuiApplication::restoreOverrideCursor();
}
