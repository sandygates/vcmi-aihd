/*
 * HighResResourceTreeEditor.cpp, part of VCMI engine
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
#include "../schemes/HighResSchemeManager.h"
#include "../widgets/HighResWidgets.h"

using namespace HighResUi;

void HighResModDialog::showResourceTreeContextMenu(const QPoint & position)
{
	if(!resourceModel->treeReady || selectionLocked)
		return;

	QTreeWidgetItem * item = categoryTree->itemAt(position);
	if(!item)
		return;
	categoryTree->setCurrentItem(item);

	const int groupIndex = item->data(0, GroupIndexRole).toInt();
	const QVariantList nodePath = item->data(0, NodePathRole).toList();
	const bool isRoot = item == allResourcesRoot;
	const bool isGroup = !isRoot && groupIndex >= 0 && nodePath.isEmpty();
	const bool isNode = groupIndex >= 0 && !nodePath.isEmpty();
	const ResourceTreeFolder * selectedNode =
		isNode ? nodeForPath(groupIndex, nodePath) : nullptr;
	const bool isVirtualGroup =
		isGroup
		&& groupIndex >= 0
		&& groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size())
		&& resourceModel->resourceTreeGroups[groupIndex].virtualGroup;
	if(isVirtualGroup)
	{
		QMenu menu(this);
		QAction * managedAction = menu.addAction(
			tr("This directory is managed automatically.")
		);
		managedAction->setEnabled(false);
		menu.exec(categoryTree->viewport()->mapToGlobal(position));
		return;
	}
	const bool canAddFolder = isGroup || isNode;
	const bool algorithmApplicable = isGroup || isNode;

	QMenu menu(this);
	QAction * addGroupAction = nullptr;
	QAction * addFolderAction = nullptr;
	QActionGroup * algorithmGroup = nullptr;
	QAction * skipGenerationAction = nullptr;
	QAction * markAction = nullptr;
	QAction * renameAction = nullptr;
	QAction * deleteAction = nullptr;
	QAction * manageSchemesAction = nullptr;

	if(isRoot)
	{
		addGroupAction = menu.addAction(tr("Add group"));
		renameAction = menu.addAction(tr("Rename"));
	}
	else if(isGroup || isNode)
	{
		if(canAddFolder)
			addFolderAction = menu.addAction(tr("Add child category"));
		if(canAddFolder || algorithmApplicable)
			menu.addSeparator();
		if(algorithmApplicable)
		{
			algorithmGroup = new QActionGroup(&menu);
			algorithmGroup->setExclusive(false);
			skipGenerationAction = menu.addAction(tr("None (no processing)"));
			skipGenerationAction->setCheckable(true);
			skipGenerationAction->setData(-1);
			skipGenerationAction->setToolTip(
				tr("Exclude this category from HD generation.")
			);
			algorithmGroup->addAction(skipGenerationAction);
			for(const auto & status : schemeManager->statuses())
			{
				if(status.scheme.isRefineAddon)
					continue;
				const bool ready =
					status.state == HighResSchemeManager::EState::BUILT_IN
					|| status.state == HighResSchemeManager::EState::READY;
				const QString algorithmName =
					algorithmDisplayName(status.scheme.algorithm);
				QAction * algorithmAction = menu.addAction(
					ready
						? algorithmName
						: tr("%1 (not installed)").arg(algorithmName)
				);
				algorithmAction->setCheckable(true);
				algorithmAction->setEnabled(ready);
				algorithmAction->setData(
					static_cast<int>(status.scheme.algorithm)
				);
				algorithmAction->setToolTip(
					ready
						? status.scheme.summary
						: tr("Install this scheme from Model schemes.")
				);
				algorithmGroup->addAction(algorithmAction);
			}
			menu.addSeparator();
			manageSchemesAction = menu.addAction(tr("Manage model schemes..."));
		}

		if(algorithmApplicable)
		{
			bool stateResolved = false;
			if(isNode)
			{
				if(selectedNode)
				{
					if(selectedNode->children.empty() && !selectedNode->files.empty())
					{
						stateResolved = true;
						if(selectedNode->skipGeneration)
						{
							skipGenerationAction->setChecked(true);
						}
						else
						{
							for(QAction * action : algorithmGroup->actions())
							{
								if(action->data().toInt() == static_cast<int>(selectedNode->algorithm))
								{
									action->setChecked(true);
									break;
								}
							}
						}
					}
				}
			}
			if(!stateResolved)
			{
				bool hasFileLeaf = false;
				bool hasSkippedLeaf = false;
				bool allSkipped = true;
				std::optional<HDAlgorithm> currentAlgorithm;
				bool mixedAlgorithms = false;
				std::function<void(const ResourceTreeFolder &, bool)> collectAlgorithm;
				collectAlgorithm = [
					&collectAlgorithm,
					&hasFileLeaf,
					&hasSkippedLeaf,
					&allSkipped,
					&currentAlgorithm,
					&mixedAlgorithms
				](const ResourceTreeFolder & node, bool inheritedSkip)
				{
					const bool skipped = inheritedSkip || node.skipGeneration;
					if(!node.files.empty())
					{
						hasFileLeaf = true;
						if(!skipped)
						{
							allSkipped = false;
							if(!currentAlgorithm)
								currentAlgorithm = node.algorithm;
							else if(*currentAlgorithm != node.algorithm)
								mixedAlgorithms = true;
						}
						else
						{
							hasSkippedLeaf = true;
						}
					}
					for(const ResourceTreeFolder & child : node.children)
						collectAlgorithm(child, skipped);
				};
				if(isNode)
				{
					if(const ResourceTreeFolder * node = nodeForPath(groupIndex, nodePath))
						collectAlgorithm(*node, false);
				}
				else if(groupIndex >= 0 && groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size()))
				{
					for(const ResourceTreeFolder & node : resourceModel->resourceTreeGroups[groupIndex].folders)
						collectAlgorithm(node, false);
				}
				if(hasFileLeaf && allSkipped)
				{
					skipGenerationAction->setChecked(true);
				}
				else if(currentAlgorithm && !mixedAlgorithms && !hasSkippedLeaf)
				{
					for(QAction * action : algorithmGroup->actions())
					{
						if(action->data().toInt() == static_cast<int>(*currentAlgorithm))
						{
							action->setChecked(true);
							break;
						}
					}
				}
			}
			menu.addSeparator();
		}
		markAction = menu.addAction(tr("Mark"));
		markAction->setCheckable(true);
		markAction->setChecked(isGroup
			? resourceModel->resourceTreeGroups[groupIndex].marked
			: selectedNode && selectedNode->marked);
		renameAction = menu.addAction(tr("Rename"));
		deleteAction = menu.addAction(tr("Delete"));
	}
	else
	{
		return;
	}

	QAction * selected = menu.exec(categoryTree->viewport()->mapToGlobal(position));
	if(!selected)
		return;

	if(selected == addGroupAction)
	{
		addResourceTreeGroup();
		return;
	}
	if(selected == manageSchemesAction)
	{
		openSchemeManager();
		return;
	}
	if(selected == renameAction)
	{
		renameResourceTreeItem(item);
		return;
	}
	if(selected == addFolderAction)
	{
		bool accepted = false;
		const QString name = QInputDialog::getText(
			this,
			tr("Add folder"),
			tr("Folder name:"),
			QLineEdit::Normal,
			tr("New folder"),
			&accepted
		).trimmed();
		if(accepted && !name.isEmpty())
			addResourceTreeFolder(item, name);
		return;
	}
	if(selected == skipGenerationAction)
	{
		std::function<void(ResourceTreeFolder &)> setSkipGeneration;
		setSkipGeneration = [&setSkipGeneration](ResourceTreeFolder & node)
		{
			node.skipGeneration = true;
			for(ResourceTreeFolder & child : node.children)
				setSkipGeneration(child);
		};
		if(isNode)
		{
			if(ResourceTreeFolder * node = nodeForPath(groupIndex, nodePath))
				setSkipGeneration(*node);
		}
		else if(groupIndex >= 0 && groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size()))
		{
			resourceModel->resourceTreeGroups[groupIndex].skipGeneration = true;
			for(ResourceTreeFolder & node : resourceModel->resourceTreeGroups[groupIndex].folders)
				setSkipGeneration(node);
		}
		refreshGenerationExcludedResources();
		updateTreeSelectionStates();
		saveResourceTree();
		setStatusText(tr("Excluded this category from HD generation."));
		return;
	}
	if(algorithmGroup && algorithmGroup->actions().contains(selected))
	{
		bool valueValid = false;
		const int algorithmValue = selected->data().toInt(&valueValid);
		if(!valueValid)
			return;
		const auto algorithm = static_cast<HDAlgorithm>(algorithmValue);
		std::function<void(ResourceTreeFolder &)> setAlgorithm;
		setAlgorithm = [&setAlgorithm, algorithm](ResourceTreeFolder & node)
		{
			node.algorithm = algorithm;
			node.skipGeneration = false;
			for(ResourceTreeFolder & child : node.children)
				setAlgorithm(child);
		};
		if(isNode)
		{
			if(ResourceTreeFolder * node = nodeForPath(groupIndex, nodePath))
				setAlgorithm(*node);
		}
		else if(groupIndex >= 0 && groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size()))
		{
			resourceModel->resourceTreeGroups[groupIndex].algorithm = algorithm;
			resourceModel->resourceTreeGroups[groupIndex].skipGeneration = false;
			for(ResourceTreeFolder & node : resourceModel->resourceTreeGroups[groupIndex].folders)
				setAlgorithm(node);
		}
		refreshGenerationExcludedResources();
		refreshGenerationStatus();
		scheduleEstimate();
		updateTreeSelectionStates();
		saveResourceTree();
		setStatusText(tr("Selected %1 for this category.").arg(algorithmDisplayName(algorithm)));
		return;
	}
	if(selected == markAction)
	{
		if(isGroup)
		{
			resourceModel->resourceTreeGroups[groupIndex].marked =
				markAction->isChecked();
		}
		else
		{
			ResourceTreeFolder * node = nodeForPath(groupIndex, nodePath);
			if(!node)
				return;
			node->marked = markAction->isChecked();
		}
		updateResourceTreeItemLabel(item);
		updateCategoryTreeWidth();
		saveResourceTree();
		const QString markedName = item->data(0, FolderNameRole).toString().isEmpty()
			? item->data(0, GroupNameRole).toString()
			: item->data(0, FolderNameRole).toString();
		setStatusText(
			markAction->isChecked()
				? tr("Marked %1.").arg(markedName)
				: tr("Cleared mark from %1.").arg(markedName)
		);
		return;
	}
	if(selected == renameAction)
	{
		renameResourceTreeItem(item);
		return;
	}
	if(selected == deleteAction)
		deleteResourceTreeItem(item);
}



void HighResModDialog::addResourceTreeGroup()
{
	bool accepted = false;
	const QString name = QInputDialog::getText(
		this,
		tr("Add group"),
		tr("Group name:"),
		QLineEdit::Normal,
		tr("New group"),
		&accepted
	).trimmed();
	if(!accepted || name.isEmpty())
		return;
	if(isReservedResourceTreeName(name))
	{
		QMessageBox::warning(
			this,
			tr("Reserved directory name"),
			tr("\"%1\" is reserved for unclassified resources.").arg(name)
		);
		return;
	}

	ResourceTreeGroup group;
	group.name = name;
	resourceModel->resourceTreeGroups.push_back(std::move(group));

	auto * groupItem = new QTreeWidgetItem(allResourcesRoot);
	groupItem->setText(0, name);
	groupItem->setData(0, GroupIndexRole, static_cast<int>(resourceModel->resourceTreeGroups.size() - 1));
	groupItem->setData(0, GroupNameRole, name);
	groupItem->setFlags(groupItem->flags() | Qt::ItemIsUserCheckable);
	groupItem->setCheckState(0, Qt::Unchecked);
	groupItem->setExpanded(true);
	allResourcesRoot->setExpanded(true);
	updateTreeSelectionStates();
	updateResourceTreeItemLabel(groupItem);
	updateCategoryTreeWidth();
	categoryTree->setCurrentItem(groupItem);
	categorySelected(groupItem, nullptr);
	setStatusText(tr("Added group %1.").arg(name));
}



void HighResModDialog::addResourceTreeFolder(QTreeWidgetItem * parentItem, const QString & name)
{
	if(isReservedResourceTreeName(name))
	{
		QMessageBox::warning(
			this,
			tr("Reserved directory name"),
			tr("\"%1\" is reserved for unclassified resources.").arg(name)
		);
		return;
	}
	const int groupIndex = parentItem ? parentItem->data(0, GroupIndexRole).toInt() : -1;
	if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
		return;
	if(resourceModel->resourceTreeGroups[groupIndex].virtualGroup)
		return;

	const QVariantList parentPath = parentItem->data(0, NodePathRole).toList();
	std::vector<ResourceTreeFolder> * siblings = nullptr;
	if(parentPath.isEmpty())
		siblings = &resourceModel->resourceTreeGroups[groupIndex].folders;
	else
	{
		ResourceTreeFolder * parentNode = nodeForPath(groupIndex, parentPath);
		if(!parentNode)
			return;
		siblings = &parentNode->children;
	}

	ResourceTreeFolder folder;
	folder.name = name;
	folder.selectedByDefault = true;
	siblings->push_back(std::move(folder));

	QVariantList nodePath = parentPath;
	nodePath.push_back(static_cast<int>(siblings->size() - 1));

	auto * folderItem = new QTreeWidgetItem(parentItem);
	folderItem->setText(0, name);
	folderItem->setData(0, GroupIndexRole, groupIndex);
	folderItem->setData(0, NodePathRole, nodePath);
	folderItem->setData(0, FolderNameRole, name);
	folderItem->setData(0, TotalResourcesRole, 0);
	folderItem->setData(0, GeneratedResourcesRole, 0);
	folderItem->setData(0, StatusReadyRole, false);
	folderItem->setFlags(folderItem->flags() | Qt::ItemIsUserCheckable);
	folderItem->setCheckState(0, Qt::Checked);
	parentItem->setExpanded(true);
	updateTreeSelectionStates();
	updateResourceTreeItemLabel(folderItem);
	updateCategoryTreeWidth();
	categoryTree->setCurrentItem(folderItem);
	categorySelected(folderItem, nullptr);
	setStatusText(tr("Added folder %1.").arg(name));
}



void HighResModDialog::renameResourceTreeItem(QTreeWidgetItem * item)
{
	if(!item)
		return;

	if(item == allResourcesRoot)
	{
		bool accepted = false;
		const QString name = QInputDialog::getText(
			this,
			tr("Rename"),
			tr("Name:"),
			QLineEdit::Normal,
			resourceModel->resourceTreeRootName,
			&accepted
		).trimmed();
		if(!accepted || name.isEmpty() || name == resourceModel->resourceTreeRootName)
			return;
		if(isReservedResourceTreeName(name))
		{
			QMessageBox::warning(
				this,
				tr("Reserved directory name"),
				tr("\"%1\" is reserved for unclassified resources.").arg(name)
			);
			return;
		}
		resourceModel->resourceTreeRootName = name;
		allResourcesRoot->setData(0, GroupNameRole, name);
		updateTreeSelectionStates();
		updateCategoryTreeWidth();
		setStatusText(tr("Renamed node to %1.").arg(name));
		return;
	}

	const int groupIndex = item->data(0, GroupIndexRole).toInt();
	const QVariantList nodePath = item->data(0, NodePathRole).toList();
	const bool isNode = groupIndex >= 0 && !nodePath.isEmpty();
	const bool isGroup = groupIndex >= 0 && nodePath.isEmpty();
	if(!isGroup && !isNode)
		return;

	const QString currentName = isNode
		? item->data(0, FolderNameRole).toString()
		: item->data(0, GroupNameRole).toString();
	bool accepted = false;
	const QString name = QInputDialog::getText(
		this,
		tr("Rename"),
		tr("Name:"),
		QLineEdit::Normal,
		currentName,
		&accepted
	).trimmed();
	if(!accepted || name.isEmpty() || name == currentName)
		return;
	if(isReservedResourceTreeName(name))
	{
		QMessageBox::warning(
			this,
			tr("Reserved directory name"),
			tr("\"%1\" is reserved for unclassified resources.").arg(name)
		);
		return;
	}

	if(isNode)
	{
		ResourceTreeFolder * node = nodeForPath(groupIndex, nodePath);
		if(!node)
			return;
		node->name = name;
		item->setData(0, FolderNameRole, name);
	}
	else
	{
		if(groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return;
		if(resourceModel->resourceTreeGroups[groupIndex].virtualGroup)
			return;
		resourceModel->resourceTreeGroups[groupIndex].name = name;
		item->setData(0, GroupNameRole, name);
	}
	updateResourceTreeItemLabel(item);
	updateCategoryTreeWidth();
	setStatusText(tr("Renamed node to %1.").arg(name));
}



void HighResModDialog::deleteResourceTreeItem(QTreeWidgetItem * item)
{
	if(!item || item == allResourcesRoot)
		return;

	const int groupIndex = item->data(0, GroupIndexRole).toInt();
	const QVariantList nodePath = item->data(0, NodePathRole).toList();
	const bool isNode = groupIndex >= 0 && !nodePath.isEmpty();
	const bool isGroup = groupIndex >= 0 && nodePath.isEmpty();
	if(!isGroup && !isNode)
		return;

	const std::vector<ResourcePath> resources = resourcesForTreeItem(item);
	const QString itemName = isNode
		? item->data(0, FolderNameRole).toString()
		: item->data(0, GroupNameRole).toString();
	const QString title = isNode ? tr("Delete category") : tr("Delete group");
	const QString text = isNode
		? tr("Delete category \"%1\" and remove its %n file(s) from the resource tree?", "", static_cast<int>(resources.size())).arg(itemName)
		: tr("Delete group \"%1\" with %2 folder(s) and %n file(s)?", "", static_cast<int>(resources.size()))
			.arg(itemName)
			.arg(item->childCount());
	if(QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		return;

	for(const ResourcePath & resource : resources)
		resourceModel->selectedResourceKeys.remove(resourceCacheKey(resource));

	if(isNode)
	{
		if(groupIndex < 0 || groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()) || nodePath.isEmpty())
			return;
		std::vector<ResourceTreeFolder> * siblings = nullptr;
		if(nodePath.size() == 1)
			siblings = &resourceModel->resourceTreeGroups[groupIndex].folders;
		else
		{
			QVariantList parentPath = nodePath.mid(0, nodePath.size() - 1);
			ResourceTreeFolder * parentNode = nodeForPath(groupIndex, parentPath);
			if(parentNode)
				siblings = &parentNode->children;
		}
		if(!siblings)
			return;
		const int nodeIndex = nodePath.back().toInt();
		if(nodeIndex < 0 || nodeIndex >= static_cast<int>(siblings->size()))
			return;
		siblings->erase(siblings->begin() + nodeIndex);
	}
	else
	{
		if(groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return;
		if(resourceModel->resourceTreeGroups[groupIndex].virtualGroup)
			return;
		resourceModel->resourceTreeGroups.erase(resourceModel->resourceTreeGroups.begin() + groupIndex);
	}

	refreshUnmappedResources();
	rebuildResourceTreeWidget();
	updateTreeSelectionStates();
	QTreeWidgetItem * selection = allResourcesRoot;
	if(groupIndex >= 0 && groupIndex < allResourcesRoot->childCount())
	{
		selection = allResourcesRoot->child(groupIndex);
		if(isNode && nodePath.size() > 1)
		{
			for(int pathIndex = 0; pathIndex + 1 < nodePath.size(); ++pathIndex)
			{
				const int childIndex = nodePath[pathIndex].toInt();
				if(childIndex < 0 || childIndex >= selection->childCount())
					break;
				selection = selection->child(childIndex);
			}
		}
	}
	if(selection)
		categoryTree->setCurrentItem(selection);
	updateCategoryTreeWidth();
	refreshGenerationStatus();
	setStatusText(tr("%1 completed.").arg(title));
}



void HighResModDialog::updateResourceTreeItemLabel(QTreeWidgetItem * item)
{
	if(!item || item == allResourcesRoot)
		return;

	const int groupIndex = item->data(0, GroupIndexRole).toInt();
	if(groupIndex < 0)
		return;

	if(item->data(0, NodePathRole).isValid())
	{
		const QString name = item->data(0, FolderNameRole).toString();
		const int generated = item->data(0, GeneratedResourcesRole).toInt();
		const int total = item->data(0, TotalResourcesRole).toInt();
		const int unavailable = item->data(0, UnavailableResourcesRole).toInt();
		QString label = tr("%1 (%2/%3)").arg(name).arg(generated).arg(total);
		if(unavailable > 0)
			label += QLatin1Char(' ') + tr("%1 unavailable").arg(unavailable);
		if(const ResourceTreeFolder * node = folderForItem(item); node && node->marked)
			label += QLatin1Char(' ') + tr("Marked");
		item->setText(0, label);
		return;
	}

	const int generated = item->data(0, GeneratedResourcesRole).toInt();
	const int total = item->data(0, TotalResourcesRole).toInt();
	const int unavailable = item->data(0, UnavailableResourcesRole).toInt();
	const QString name = item->data(0, GroupNameRole).toString();
	QString label = tr("%1 (%2/%3)").arg(name).arg(generated).arg(total);
	if(unavailable > 0)
		label += QLatin1Char(' ') + tr("%1 unavailable").arg(unavailable);
	if(
		groupIndex >= 0
		&& groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size())
		&& resourceModel->resourceTreeGroups[groupIndex].marked
	)
		label += QLatin1Char(' ') + tr("Marked");
	item->setText(0, label);
}



bool HighResModDialog::reorderResourceTreeItem(QTreeWidgetItem * source, QTreeWidgetItem * target, bool after)
{
	if(!source || !target || source == target)
		return false;

	const int sourceGroupIndex = source->data(0, GroupIndexRole).toInt();
	const QVariantList sourcePath = source->data(0, NodePathRole).toList();
	const bool sourceIsGroup = sourceGroupIndex >= 0 && sourcePath.isEmpty();
	const bool sourceIsNode = sourceGroupIndex >= 0 && !sourcePath.isEmpty();
	if(!sourceIsGroup && !sourceIsNode)
		return false;

	const auto moveInVector = [](auto & values, size_t from, size_t insertion)
	{
		const size_t adjusted = insertion > from ? insertion - 1 : insertion;
		if(adjusted == from)
			return from;

		auto value = std::move(values[from]);
		values.erase(values.begin() + from);
		values.insert(values.begin() + adjusted, std::move(value));
		return adjusted;
	};

	size_t newGroupIndex = 0;
	QVariantList newPath;
	if(sourceIsGroup)
	{
		size_t insertion = resourceModel->resourceTreeGroups.size();
		if(target == allResourcesRoot)
		{
			insertion = resourceModel->resourceTreeGroups.size();
		}
		else
		{
			const int targetGroupIndex = target->data(0, GroupIndexRole).toInt();
			const QVariantList targetPath = target->data(0, NodePathRole).toList();
			if(targetGroupIndex < 0 || !targetPath.isEmpty())
				return false;
			insertion = static_cast<size_t>(targetGroupIndex) + (after ? 1 : 0);
		}

		newGroupIndex = moveInVector(
			resourceModel->resourceTreeGroups,
			static_cast<size_t>(sourceGroupIndex),
			insertion
		);
	}
	else
	{
		const int targetGroupIndex = target == allResourcesRoot ? -1 : target->data(0, GroupIndexRole).toInt();
		const QVariantList targetPath = target->data(0, NodePathRole).toList();
		QVariantList sourceParentPath = sourcePath.mid(0, sourcePath.size() - 1);
		const bool targetIsCurrentParent =
			targetGroupIndex == sourceGroupIndex
			&& targetPath == sourceParentPath;
		const bool sameSiblingList =
			targetGroupIndex == sourceGroupIndex
			&& targetPath.size() == sourcePath.size()
			&& [&sourcePath, &targetPath]()
			{
				for(int index = 0; index + 1 < sourcePath.size(); ++index)
				{
					if(sourcePath[index].toInt() != targetPath[index].toInt())
						return false;
				}
				return true;
			}();
		const bool reparent = !targetIsCurrentParent
			&& !sameSiblingList
			&& targetGroupIndex >= 0
			&& targetGroupIndex < static_cast<int>(
				resourceModel->resourceTreeGroups.size()
			);
		if(reparent)
		{
			if(sourceGroupIndex < 0 || sourceGroupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
				return false;
			if(
				sourceGroupIndex == targetGroupIndex
				&& targetPath.size() > sourcePath.size()
			)
			{
				bool targetInsideSource = true;
				for(int index = 0; index < sourcePath.size(); ++index)
				{
					if(sourcePath[index].toInt() != targetPath[index].toInt())
					{
						targetInsideSource = false;
						break;
					}
				}
				if(targetInsideSource)
					return false;
			}
			std::vector<ResourceTreeFolder> * sourceSiblings = nullptr;
			if(sourceParentPath.isEmpty())
			{
				sourceSiblings =
					&resourceModel->resourceTreeGroups[sourceGroupIndex].folders;
			}
			else if(ResourceTreeFolder * sourceParent = nodeForPath(
				sourceGroupIndex,
				sourceParentPath
			))
			{
				sourceSiblings = &sourceParent->children;
			}
			std::vector<ResourceTreeFolder> * targetSiblings = nullptr;
			if(targetPath.isEmpty())
			{
				targetSiblings =
					&resourceModel->resourceTreeGroups[targetGroupIndex].folders;
			}
			else if(ResourceTreeFolder * targetParent = nodeForPath(
				targetGroupIndex,
				targetPath
			))
			{
				targetSiblings = &targetParent->children;
			}
			if(
				!sourceSiblings
				|| !targetSiblings
				|| sourceSiblings == targetSiblings
			)
				return false;

			const size_t sourceIndex = static_cast<size_t>(sourcePath.back().toInt());
			if(sourceIndex >= sourceSiblings->size())
				return false;

			ResourceTreeFolder moved = std::move((*sourceSiblings)[sourceIndex]);
			sourceSiblings->erase(sourceSiblings->begin() + sourceIndex);
			targetSiblings->push_back(std::move(moved));

			newGroupIndex = static_cast<size_t>(targetGroupIndex);
			newPath = targetPath;
			newPath.push_back(static_cast<int>(targetSiblings->size() - 1));
		}
		else
		{
			if(targetGroupIndex != sourceGroupIndex)
				return false;

			QVariantList parentPath = sourcePath.mid(0, sourcePath.size() - 1);
			std::vector<ResourceTreeFolder> * siblings = nullptr;
			if(parentPath.isEmpty())
				siblings = &resourceModel->resourceTreeGroups[sourceGroupIndex].folders;
			else
			{
				ResourceTreeFolder * parentNode = nodeForPath(sourceGroupIndex, parentPath);
				if(!parentNode)
					return false;
				siblings = &parentNode->children;
			}

			size_t insertion = siblings->size();
			if(target != source->parent())
			{
				if(targetPath.size() != sourcePath.size())
					return false;
				for(int pathIndex = 0; pathIndex + 1 < sourcePath.size(); ++pathIndex)
				{
					if(targetPath[pathIndex].toInt() != sourcePath[pathIndex].toInt())
						return false;
				}
				insertion = static_cast<size_t>(targetPath.back().toInt()) + (after ? 1 : 0);
			}

			newGroupIndex = static_cast<size_t>(sourceGroupIndex);
			const size_t sourceIndex = static_cast<size_t>(sourcePath.back().toInt());
			const size_t movedIndex = moveInVector(
				*siblings,
				sourceIndex,
				insertion
			);
			newPath = parentPath;
			newPath.push_back(static_cast<int>(movedIndex));
		}
	}

	rebuildResourceTreeWidget();
	QTreeWidgetItem * selection = allResourcesRoot;
	if(newGroupIndex < allResourcesRoot->childCount())
	{
		selection = allResourcesRoot->child(newGroupIndex);
		selection->setExpanded(true);
		for(const QVariant & pathPart : newPath)
		{
			const int childIndex = pathPart.toInt();
			if(childIndex < 0 || childIndex >= selection->childCount())
			{
				selection = nullptr;
				break;
			}
			selection = selection->child(childIndex);
			selection->setExpanded(true);
		}
	}
	if(selection)
		categoryTree->setCurrentItem(selection);
	refreshGenerationStatus();
	updateCategoryTreeWidth();
	setStatusText(tr("Updated resource tree."));
	return true;
}
