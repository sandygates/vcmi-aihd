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
	allResourcesRoot = new QTreeWidgetItem(categoryTree);
	allResourcesRoot->setText(0, resourceModel->resourceTreeRootName);
	allResourcesRoot->setData(0, GroupIndexRole, -1);
	allResourcesRoot->setData(0, GroupNameRole, resourceModel->resourceTreeRootName);
	allResourcesRoot->setFlags(allResourcesRoot->flags() | Qt::ItemIsUserCheckable);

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
		item->setToolTip(0, node.tooltip);

		bool anySelected = node.selectedByDefault;
		for(size_t childIndex = 0; childIndex < node.children.size(); ++childIndex)
		{
			QVariantList childPath = nodePath;
			childPath.push_back(static_cast<int>(childIndex));
			anySelected = createNode(item, node.children[childIndex], childPath) || anySelected;
		}
		item->setCheckState(0, anySelected ? Qt::Checked : Qt::Unchecked);
		item->setExpanded(true);
		return anySelected;
	};

	for(size_t groupIndex = 0; groupIndex < resourceModel->resourceTreeGroups.size(); ++groupIndex)
	{
		const ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
		auto * groupItem = new QTreeWidgetItem(allResourcesRoot);
		groupItem->setText(0, group.name);
		groupItem->setData(0, GroupIndexRole, static_cast<int>(groupIndex));
		groupItem->setData(0, GroupNameRole, group.name);
		groupItem->setData(0, TotalResourcesRole, static_cast<int>(group.files.size()));
		groupItem->setData(0, GeneratedResourcesRole, 0);
		groupItem->setData(0, UnavailableResourcesRole, 0);
		groupItem->setData(0, StatusReadyRole, false);
		groupItem->setFlags(groupItem->flags() | Qt::ItemIsUserCheckable);

		bool anySelected = !group.files.empty();
		for(size_t nodeIndex = 0; nodeIndex < group.folders.size(); ++nodeIndex)
		{
			QVariantList nodePath;
			nodePath.push_back(static_cast<int>(nodeIndex));
			anySelected = createNode(groupItem, group.folders[nodeIndex], nodePath) || anySelected;
		}
		groupItem->setCheckState(0, anySelected ? Qt::Checked : Qt::Unchecked);
		if(!anySelected)
			groupItem->setToolTip(0, tr("Not selected by default."));
		groupItem->setExpanded(true);
	}
	allResourcesRoot->setCheckState(0, Qt::Checked);
	allResourcesRoot->setExpanded(true);
	updateCategoryTreeWidth();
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
	if(!item || !allResourcesRoot)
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
	if(!allResourcesRoot)
		return nullptr;
	if(std::any_of(
		resourceModel->resourceTreeRootFiles.begin(),
		resourceModel->resourceTreeRootFiles.end(),
		[&key](const ResourcePath & file)
		{
			return resourceCacheKey(file) == key;
		}
	))
		return allResourcesRoot;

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

	for(int rootIndex = 0; rootIndex < allResourcesRoot->childCount(); ++rootIndex)
	{
		QTreeWidgetItem * groupItem = allResourcesRoot->child(rootIndex);
		const int groupIndex = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			continue;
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
	if(!allResourcesRoot)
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
	const QSignalBlocker blocker(categoryTree);
	if(!allResourcesRoot)
		return;

	struct Counts
	{
		int total = 0;
		int generated = 0;
		int selected = 0;
		int excluded = 0;
		int unavailable = 0;

		void add(const Counts & other)
		{
			total += other.total;
			generated += other.generated;
			selected += other.selected;
			excluded += other.excluded;
			unavailable += other.unavailable;
		}
	};
	struct AlgorithmState
	{
		std::optional<HDAlgorithm> value;
		bool mixed = false;

		void add(const AlgorithmState & other)
		{
			mixed = mixed || other.mixed;
			if(!other.value)
				return;
			if(!value)
				value = other.value;
			else if(*value != *other.value)
				mixed = true;
		}

		void add(HDAlgorithm algorithm)
		{
			if(!value)
				value = algorithm;
			else if(*value != algorithm)
				mixed = true;
		}
	};
	struct NodeState
	{
		Counts counts;
		AlgorithmState algorithm;

		void add(const NodeState & other)
		{
			counts.add(other.counts);
			algorithm.add(other.algorithm);
		}
	};

	bool hasRecommendedSelection = false;
	const auto countResource = [this](Counts & counts, const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		++counts.total;
		counts.generated += resourceModel->generatedResourceKeys.contains(key) ? 1 : 0;
		counts.selected += resourceModel->selectedResourceKeys.contains(key) ? 1 : 0;
		counts.excluded += resourceModel->generationExcludedResourceKeys.contains(key) ? 1 : 0;
		counts.unavailable += resourceModel->unavailableResourceKeys.contains(key) ? 1 : 0;
	};
	const auto colorForState = [this](const NodeState & state)
	{
		if(state.counts.total > 0 && state.counts.excluded == state.counts.total)
			return excludedResourceColor();
		if(state.algorithm.value && !state.algorithm.mixed)
			return algorithmColor(*state.algorithm.value);
		return palette().color(QPalette::Text);
	};

	std::function<NodeState(QTreeWidgetItem *, const ResourceTreeFolder &)> updateNode;
	updateNode = [&](QTreeWidgetItem * item, const ResourceTreeFolder & node)
	{
		NodeState state;
		for(const ResourcePath & resource : node.files)
			countResource(state.counts, resource);
		if(!node.files.empty() && !node.skipGeneration)
			state.algorithm.add(node.algorithm);

		const int childCount = std::min(
			item->childCount(),
			static_cast<int>(node.children.size())
		);
		for(int childIndex = 0; childIndex < childCount; ++childIndex)
		{
			state.add(updateNode(
				item->child(childIndex),
				node.children[childIndex]
			));
		}

		item->setData(0, TotalResourcesRole, state.counts.total);
		item->setData(0, GeneratedResourcesRole, state.counts.generated);
		item->setData(0, UnavailableResourcesRole, state.counts.unavailable);
		item->setData(0, StatusReadyRole, true);
		updateResourceTreeItemLabel(item);
		item->setForeground(0, QBrush(colorForState(state)));

		const int selectable = std::max(
			0,
			state.counts.total
				- state.counts.generated
				- state.counts.excluded
				- state.counts.unavailable
		);
		const QString algorithmTooltip = node.skipGeneration
			? tr("Marked xSRZ and excluded from HD generation.")
			: !node.files.empty()
				? tr("Upscale algorithm: %1").arg(algorithmDisplayName(node.algorithm))
				: QString();
		const auto tooltipWithAlgorithm = [&algorithmTooltip](const QString & tooltip)
		{
			if(algorithmTooltip.isEmpty())
				return tooltip;
			if(tooltip.isEmpty())
				return algorithmTooltip;
			return tooltip + QLatin1Char('\n') + algorithmTooltip;
		};
		item->setDisabled(false);
		item->setData(0, DisabledCheckboxRole, false);
		if(state.counts.total == 0)
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setCheckState(0, Qt::Unchecked);
			item->setData(0, DisabledCheckboxRole, true);
			item->setToolTip(0, tooltipWithAlgorithm(tr("No files are assigned to this folder.")));
		}
		else if(selectable == 0)
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setCheckState(0, Qt::Unchecked);
			item->setData(0, DisabledCheckboxRole, true);
			item->setToolTip(
				0,
				tooltipWithAlgorithm(
					state.counts.unavailable > 0
						? tr("All files in this folder are already generated, excluded, or unavailable for direct generation.")
						: state.counts.excluded == state.counts.total
						? tr("All files in this folder are excluded from HD generation.")
						: tr("All files in this folder have already been generated.")
				)
			);
		}
		else
		{
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(
				0,
				state.counts.selected == selectable
					? Qt::Checked
					: state.counts.selected > 0
						? Qt::PartiallyChecked
						: Qt::Unchecked
			);
			item->setToolTip(0, tooltipWithAlgorithm(node.tooltip));
			if(node.algorithm != HDAlgorithm::XBRZ)
				hasRecommendedSelection = true;
		}
		return state;
	};

	Counts allCounts;
	for(int groupIndex = 0; groupIndex < allResourcesRoot->childCount(); ++groupIndex)
	{
		QTreeWidgetItem * group = allResourcesRoot->child(groupIndex);
		if(groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			continue;
		const ResourceTreeGroup & groupData =
			resourceModel->resourceTreeGroups[groupIndex];
		NodeState groupState;
		for(const ResourcePath & resource : groupData.files)
			countResource(groupState.counts, resource);
		if(!groupData.files.empty() && !groupData.skipGeneration)
			groupState.algorithm.add(groupData.algorithm);
		const int folderCount = std::min(
			group->childCount(),
			static_cast<int>(groupData.folders.size())
		);
		for(int nodeIndex = 0; nodeIndex < folderCount; ++nodeIndex)
		{
			groupState.add(updateNode(
				group->child(nodeIndex),
				groupData.folders[nodeIndex]
			));
		}
		group->setData(0, TotalResourcesRole, groupState.counts.total);
		group->setData(0, GeneratedResourcesRole, groupState.counts.generated);
		group->setData(0, UnavailableResourcesRole, groupState.counts.unavailable);
		updateResourceTreeItemLabel(group);
		group->setDisabled(false);
		group->setData(0, DisabledCheckboxRole, false);
		group->setForeground(0, QBrush(colorForState(groupState)));
		const int selectable = std::max(
			0,
			groupState.counts.total
				- groupState.counts.generated
				- groupState.counts.excluded
				- groupState.counts.unavailable
		);
		if(selectable > 0)
		{
			group->setFlags(group->flags() | Qt::ItemIsUserCheckable);
			group->setCheckState(
				0,
				groupState.counts.selected == selectable
					? Qt::Checked
					: groupState.counts.selected > 0
						? Qt::PartiallyChecked
						: Qt::Unchecked
			);
		}
		else
		{
			group->setFlags(group->flags() & ~Qt::ItemIsUserCheckable);
			group->setCheckState(0, Qt::Unchecked);
			group->setData(0, DisabledCheckboxRole, true);
		}
		allCounts.add(groupState.counts);
	}
	for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
		countResource(allCounts, resource);

	allResourcesRoot->setText(
		0,
		allCounts.unavailable > 0
			? tr("%1 (%2/%3), %4 unavailable")
				.arg(resourceModel->resourceTreeRootName)
				.arg(allCounts.generated)
				.arg(allCounts.total)
				.arg(allCounts.unavailable)
			: tr("%1 (%2/%3)")
				.arg(resourceModel->resourceTreeRootName)
				.arg(allCounts.generated)
				.arg(allCounts.total)
	);
	allResourcesRoot->setData(0, UnavailableResourcesRole, allCounts.unavailable);
	allResourcesRoot->setDisabled(false);
	allResourcesRoot->setForeground(0, QBrush(palette().color(QPalette::Text)));
	const int selectable = std::max(
		0,
		allCounts.total
			- allCounts.generated
			- allCounts.excluded
			- allCounts.unavailable
	);
	allResourcesRoot->setData(0, DisabledCheckboxRole, selectable == 0);
	if(selectable == 0)
		allResourcesRoot->setCheckState(0, Qt::Unchecked);
	else if(allCounts.selected == 0)
		allResourcesRoot->setCheckState(0, Qt::Unchecked);
	else if(allCounts.selected == selectable)
		allResourcesRoot->setCheckState(0, Qt::Checked);
	else
		allResourcesRoot->setCheckState(0, Qt::PartiallyChecked);
	const bool treeEditable = resourceModel->treeReady && !selectionLocked;
	selectRecommendedTreeButton->setEnabled(treeEditable && hasRecommendedSelection);
	updateResourceTableHeaderState();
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
