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
	allResourcesRoot->setText(0, tr("All resources"));
	allResourcesRoot->setData(0, GroupIndexRole, -1);
	allResourcesRoot->setData(0, GroupNameRole, tr("All resources"));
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
		groupItem->setFlags(groupItem->flags() | Qt::ItemIsUserCheckable);

		bool anySelected = false;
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



std::vector<ResourcePath> HighResModDialog::resourcesForTreeItem(const QTreeWidgetItem * item) const
{
	std::vector<ResourcePath> result;
	if(!item || !allResourcesRoot)
		return result;

	QSet<QString> seen;
	std::function<void(const ResourceTreeFolder &)> appendFolder;
	appendFolder = [&result, &seen, &appendFolder](const ResourceTreeFolder & folder)
	{
		for(const ResourcePath & resource : folder.files)
		{
			const QString key = resourceCacheKey(resource);
			if(seen.contains(key))
				continue;
			seen.insert(key);
			result.push_back(resource);
		}
		for(const ResourceTreeFolder & child : folder.children)
			appendFolder(child);
	};

	if(item == allResourcesRoot)
	{
		for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
			for(const ResourceTreeFolder & folder : group.folders)
				appendFolder(folder);
	}
	else if(const ResourceTreeFolder * folder = folderForItem(item))
	{
		appendFolder(*folder);
	}
	else
	{
		const int groupIndex = item->data(0, GroupIndexRole).toInt();
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return result;
		for(const ResourceTreeFolder & folder : resourceModel->resourceTreeGroups[groupIndex].folders)
			appendFolder(folder);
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
		const auto & nodes = resourceModel->resourceTreeGroups[groupIndex].folders;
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
	ResourceTreeFolder * targetFolder = folderForItem(item);
	const QVariantList targetPath = item ? item->data(0, NodePathRole).toList() : QVariantList{};
	if(!targetFolder || targetPath.size() < 2 || resourceKeys.isEmpty())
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
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(ResourceTreeFolder & folder : group.folders)
			removeMovedResources(folder);
	}

	targetFolder = folderForItem(item);
	if(!targetFolder)
		return;
	targetFolder->files.insert(targetFolder->files.end(), movedResources.begin(), movedResources.end());
	std::sort(
		targetFolder->files.begin(),
		targetFolder->files.end(),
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



void HighResModDialog::updateSelectionFromTreeItem(QTreeWidgetItem * item)
{
	if(!item || !(item->flags() & Qt::ItemIsUserCheckable))
		return;

	const bool select = item->checkState(0) != Qt::Unchecked;
	for(const ResourcePath & resource : resourcesForTreeItem(item))
	{
		const QString key = resourceCacheKey(resource);
		resourceModel->resourceLookup.insert(key, resource);
		if(resourceModel->generatedResourceKeys.contains(key) || resourceModel->generationExcludedResourceKeys.contains(key))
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

	bool hasRecommendedSelection = false;
	std::function<void(const ResourceTreeFolder &, std::optional<HDAlgorithm> &, bool &)> collectAlgorithm;
	collectAlgorithm = [&collectAlgorithm](
		const ResourceTreeFolder & node,
		std::optional<HDAlgorithm> & result,
		bool & mixed
	)
	{
		if(!node.files.empty() && !node.skipGeneration)
		{
			if(!result)
				result = node.algorithm;
			else if(*result != node.algorithm)
				mixed = true;
		}
		for(const ResourceTreeFolder & child : node.children)
			collectAlgorithm(child, result, mixed);
	};

	const auto countResources = [this](const QTreeWidgetItem * item, int & total, int & generated, int & selected, int & excluded)
	{
		const std::vector<ResourcePath> resources = resourcesForTreeItem(item);
		total = static_cast<int>(resources.size());
		generated = 0;
		selected = 0;
		excluded = 0;
		for(const ResourcePath & resource : resources)
		{
			const QString key = resourceCacheKey(resource);
			generated += resourceModel->generatedResourceKeys.contains(key) ? 1 : 0;
			selected += resourceModel->selectedResourceKeys.contains(key) ? 1 : 0;
			excluded += resourceModel->generationExcludedResourceKeys.contains(key) ? 1 : 0;
		}
	};

	std::function<void(QTreeWidgetItem *)> updateNode = [&](QTreeWidgetItem * item)
	{
		const ResourceTreeFolder * node = folderForItem(item);
		if(!node)
			return;

		int total = 0;
		int generated = 0;
		int selected = 0;
		int excluded = 0;
		countResources(item, total, generated, selected, excluded);
		item->setData(0, TotalResourcesRole, total);
		item->setData(0, GeneratedResourcesRole, generated);
		item->setData(0, StatusReadyRole, true);
		updateResourceTreeItemLabel(item);
		std::optional<HDAlgorithm> nodeAlgorithm;
		bool mixedAlgorithms = false;
		collectAlgorithm(*node, nodeAlgorithm, mixedAlgorithms);
		item->setForeground(
			0,
			QBrush(
				nodeAlgorithm && !mixedAlgorithms
					? algorithmColor(*nodeAlgorithm)
					: palette().color(QPalette::Text)
			)
		);

		const int selectable = std::max(0, total - generated - excluded);
		const QString algorithmTooltip = item->data(0, NodePathRole).toList().size() > 1
			? node->skipGeneration
				? tr("Marked xSRZ and excluded from HD generation.")
				: tr("Upscale algorithm: %1").arg(algorithmDisplayName(node->algorithm))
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
		if(total == 0)
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setCheckState(0, Qt::Unchecked);
			item->setToolTip(0, tooltipWithAlgorithm(tr("No files are assigned to this folder.")));
		}
		else if(selectable == 0)
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setCheckState(0, Qt::Unchecked);
			item->setToolTip(
				0,
				tooltipWithAlgorithm(
					excluded == total
						? tr("All files in this folder are excluded from HD generation.")
						: tr("All files in this folder have already been generated.")
				)
			);
		}
		else
		{
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(
				0, selected == selectable ? Qt::Checked : selected > 0 ? Qt::PartiallyChecked : Qt::Unchecked
			);
			item->setToolTip(0, tooltipWithAlgorithm(node->tooltip));
			if(node->algorithm != HDAlgorithm::XBRZ)
				hasRecommendedSelection = true;
		}

		for(int childIndex = 0; childIndex < item->childCount(); ++childIndex)
			updateNode(item->child(childIndex));
	};

	for(int groupIndex = 0; groupIndex < allResourcesRoot->childCount(); ++groupIndex)
	{
		QTreeWidgetItem * group = allResourcesRoot->child(groupIndex);
		for(int nodeIndex = 0; nodeIndex < group->childCount(); ++nodeIndex)
			updateNode(group->child(nodeIndex));

		int total = 0;
		int generated = 0;
		int selected = 0;
		int excluded = 0;
		countResources(group, total, generated, selected, excluded);
		updateResourceTreeItemLabel(group);
		group->setDisabled(false);
		std::optional<HDAlgorithm> groupAlgorithm;
		bool mixedAlgorithms = false;
		const int resourceGroupIndex = group->data(0, GroupIndexRole).toInt();
		if(resourceGroupIndex >= 0 && resourceGroupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size()))
		{
			for(const ResourceTreeFolder & node : resourceModel->resourceTreeGroups[resourceGroupIndex].folders)
				collectAlgorithm(node, groupAlgorithm, mixedAlgorithms);
		}
		group->setForeground(
			0,
			QBrush(
				groupAlgorithm && !mixedAlgorithms
					? algorithmColor(*groupAlgorithm)
					: palette().color(QPalette::Text)
			)
		);
		const int selectable = std::max(0, total - generated - excluded);
		if(selectable > 0)
		{
			group->setFlags(group->flags() | Qt::ItemIsUserCheckable);
			group->setCheckState(
				0, selected == selectable ? Qt::Checked : selected > 0 ? Qt::PartiallyChecked : Qt::Unchecked
			);
		}
		else
		{
			group->setFlags(group->flags() & ~Qt::ItemIsUserCheckable);
			group->setCheckState(0, Qt::Unchecked);
		}
	}

	int total = 0;
	int generated = 0;
	int selected = 0;
	int excluded = 0;
	countResources(allResourcesRoot, total, generated, selected, excluded);
	allResourcesRoot->setText(0, tr("All resources (%1/%2)").arg(generated).arg(total));
	allResourcesRoot->setDisabled(false);
	allResourcesRoot->setForeground(0, QBrush(palette().color(QPalette::Text)));
	const int selectable = std::max(0, total - generated - excluded);
	if(selectable == 0 || selected == 0)
		allResourcesRoot->setCheckState(0, Qt::Unchecked);
	else if(selected == selectable)
		allResourcesRoot->setCheckState(0, Qt::Checked);
	else
		allResourcesRoot->setCheckState(0, Qt::PartiallyChecked);
	const bool treeEditable = resourceModel->treeReady && !selectionLocked;
	selectAllTreeButton->setEnabled(treeEditable && selectable > 0);
	selectRecommendedTreeButton->setEnabled(treeEditable && hasRecommendedSelection);
	clearTreeSelectionButton->setEnabled(treeEditable && !resourceModel->selectedResourceKeys.isEmpty());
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
	updateSelectionFromTreeItem(item);
	updateTreeSelectionStates();
	for(int row = 0; row < resourceModel->listedResources.size(); ++row)
		syncResourceRow(row);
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

	showResourceList(resourcesForTreeItem(current), tr("No files are assigned to this folder."));
}



void HighResModDialog::selectAllTreeResources()
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	resourceModel->selectedResourceKeys.clear();
	const std::vector<ResourcePath> resources = resourcesForTreeItem(allResourcesRoot);
	for(const ResourcePath & resource : resources)
	{
		const QString key = resourceCacheKey(resource);
		if(!resourceModel->generatedResourceKeys.contains(key) && !resourceModel->generationExcludedResourceKeys.contains(key))
			resourceModel->selectedResourceKeys.insert(key);
	}
	{
		const QSignalBlocker blocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size(); ++row)
			syncResourceRow(row);
	}
	updateTreeSelectionStates();
	updateResourceTableHeaderState();
	updateStartButtonState();
	setStatusText(tr("Selected all resources."));
	QGuiApplication::restoreOverrideCursor();
}



void HighResModDialog::selectRecommendedTreeResources()
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	resourceModel->selectedResourceKeys.clear();
	std::function<void(const ResourceTreeFolder &)> selectNode;
	selectNode = [this, &selectNode](const ResourceTreeFolder & node)
	{
		if(node.algorithm != HDAlgorithm::XBRZ)
		{
			for(const ResourcePath & resource : node.files)
			{
				const QString key = resourceCacheKey(resource);
				if(!resourceModel->generatedResourceKeys.contains(key) && !resourceModel->generationExcludedResourceKeys.contains(key))
					resourceModel->selectedResourceKeys.insert(key);
			}
		}
		for(const ResourceTreeFolder & child : node.children)
			selectNode(child);
	};
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(const ResourceTreeFolder & node : group.folders)
			selectNode(node);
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



void HighResModDialog::clearTreeSelection()
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	resourceModel->selectedResourceKeys.clear();
	{
		const QSignalBlocker blocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size(); ++row)
			syncResourceRow(row);
	}
	updateTreeSelectionStates();
	updateResourceTableHeaderState();
	updateStartButtonState();
	setStatusText(tr("Cleared resource selection."));
	QGuiApplication::restoreOverrideCursor();
}
