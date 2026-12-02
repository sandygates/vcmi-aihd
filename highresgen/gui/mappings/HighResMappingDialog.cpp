/*
 * HighResMappingDialog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../StdInc.h"

#include "HighResMappingDialog.h"
#include "HighResMappingPreview.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

using namespace HighResUi;

namespace
{
constexpr int GroupIdRole = Qt::UserRole + 1;
constexpr int CategoryRole = Qt::UserRole + 2;
constexpr int FrameIndexRole = Qt::UserRole + 3;
}

HighResMappingDialog::HighResMappingDialog(
	const HighResUi::HighResMappingModel & model,
	std::function<void()> openAnimationFrames,
	QWidget * parent
)
	: QDialog(parent)
	, model(model)
	, openAnimationFrames(std::move(openAnimationFrames))
	, tree(new QTreeWidget(this))
	, frameTree(new QTreeWidget(this))
	, summary(new QLabel(this))
	, preview(new HighResMappingPreview(this))
{
	setWindowTitle(tr("Generation mappings"));
	setMinimumSize(1240, 640);
	resize(1500, 760);

	auto * description = new QLabel(
		tr(
			"Checked mapping groups are converted to the generic manifest format and sent "
			"to the generator core. A selected target replaces direct generation of that "
			"animation so both jobs cannot write the same files."
		),
		this
	);
	description->setWordWrap(true);

	tree->setColumnCount(4);
	tree->setHeaderLabels({
		tr("Mapping"),
		tr("Target"),
		tr("Frames"),
		tr("Status"),
	});
	tree->setAlternatingRowColors(true);
	tree->setSelectionMode(QAbstractItemView::SingleSelection);
	tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
	tree->header()->setSectionResizeMode(1, QHeaderView::Interactive);
	tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	tree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
	tree->setColumnWidth(0, 260);
	tree->setColumnWidth(1, 180);

	frameTree->setColumnCount(3);
	frameTree->setHeaderLabels({
		tr("No"),
		tr("Target"),
		tr("Source mapping"),
	});
	frameTree->setAlternatingRowColors(true);
	frameTree->setSelectionMode(QAbstractItemView::SingleSelection);
	frameTree->setUniformRowHeights(true);
	frameTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	frameTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	frameTree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
	frameTree->setMinimumWidth(340);
	preview->setMinimumWidth(400);

	auto * splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setChildrenCollapsible(false);
	splitter->addWidget(tree);
	splitter->addWidget(frameTree);
	splitter->addWidget(preview);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 0);
	splitter->setStretchFactor(2, 0);
	splitter->setSizes({620, 430, 440});

	auto * selectAllButton = new QPushButton(tr("Select all"), this);
	auto * clearButton = new QPushButton(tr("Clear"), this);
	auto * animationFramesButton = new QPushButton(tr("Animation frames"), this);
	animationFramesButton->setIcon(
		style()->standardIcon(QStyle::SP_FileDialogContentsView)
	);
	animationFramesButton->setToolTip(
		tr("Scan adventure and battle animations, then edit their frame mappings in the default browser.")
	);
	animationFramesButton->setEnabled(
		static_cast<bool>(this->openAnimationFrames)
	);
	auto * buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
		this
	);
	buttons->button(QDialogButtonBox::Ok)->setText(tr("Apply"));
	connect(selectAllButton, &QPushButton::clicked, this, [this]()
	{
		setAllSelected(true);
	});
	connect(clearButton, &QPushButton::clicked, this, [this]()
	{
		setAllSelected(false);
	});
	connect(animationFramesButton, &QPushButton::clicked, this, [this]()
	{
		if(this->openAnimationFrames)
			this->openAnimationFrames();
	});
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	auto * actions = new QHBoxLayout();
	actions->addWidget(animationFramesButton);
	actions->addWidget(selectAllButton);
	actions->addWidget(clearButton);
	actions->addStretch();
	actions->addWidget(summary);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(18, 16, 18, 16);
	layout->setSpacing(12);
	layout->addWidget(description);
	layout->addWidget(splitter, 1);
	layout->addLayout(actions);
	layout->addWidget(buttons);

	rebuildTree();
	connect(
		tree,
		&QTreeWidget::currentItemChanged,
		this,
		[this](QTreeWidgetItem * current, QTreeWidgetItem *)
		{
			currentMappingChanged(current);
		}
	);
	connect(
		frameTree,
		&QTreeWidget::currentItemChanged,
		this,
		[this](QTreeWidgetItem * current, QTreeWidgetItem *)
		{
			currentFrameChanged(current);
		}
	);
	connect(
		tree,
		&QTreeWidget::itemChanged,
		this,
		[this](QTreeWidgetItem * item, int column)
		{
			if(changingChecks || column != 0)
				return;
			changingChecks = true;
			if(item->data(0, CategoryRole).toBool())
			{
				for(int index = 0; index < item->childCount(); ++index)
				{
					QTreeWidgetItem * child = item->child(index);
					if((child->flags() & Qt::ItemIsUserCheckable) != 0)
						child->setCheckState(0, item->checkState(0));
				}
			}
			if(QTreeWidgetItem * parent = item->parent())
				updateCategoryState(parent);
			changingChecks = false;
			updateSummary();
		}
	);

	if(tree->topLevelItemCount() > 0
		&& tree->topLevelItem(0)->childCount() > 0)
		tree->setCurrentItem(tree->topLevelItem(0)->child(0));
}

QSet<QString> HighResMappingDialog::selectedGroupIds() const
{
	QSet<QString> result;
	for(int categoryIndex = 0; categoryIndex < tree->topLevelItemCount(); ++categoryIndex)
	{
		const QTreeWidgetItem * category = tree->topLevelItem(categoryIndex);
		for(int groupIndex = 0; groupIndex < category->childCount(); ++groupIndex)
		{
			const QTreeWidgetItem * item = category->child(groupIndex);
			if((item->flags() & Qt::ItemIsUserCheckable) == 0
				|| item->checkState(0) != Qt::Checked)
				continue;
			const QString id = item->data(0, GroupIdRole).toString();
			if(!id.isEmpty())
				result.insert(id);
		}
	}
	return result;
}

void HighResMappingDialog::rebuildTree()
{
	changingChecks = true;
	tree->clear();

	QHash<QString, QTreeWidgetItem *> categories;
	for(const HighResUi::HighResMappingGroup & group : model.groups())
	{
		QTreeWidgetItem * category = categories.value(group.category);
		if(category == nullptr)
		{
			category = new QTreeWidgetItem(tree);
			category->setText(0, group.category);
			category->setData(0, CategoryRole, true);
			category->setFlags(
				category->flags()
				| Qt::ItemIsUserCheckable
			);
			category->setCheckState(0, Qt::Unchecked);
			category->setFirstColumnSpanned(false);
			QFont font = category->font(0);
			font.setBold(true);
			category->setFont(0, font);
			categories.insert(group.category, category);
			category->setExpanded(true);
		}

		auto * item = new QTreeWidgetItem(category);
		item->setText(0, group.title);
		item->setText(1, group.target);
		item->setText(2, QString::number(group.ruleCount));
		item->setText(3, group.status);
		item->setData(0, GroupIdRole, group.id);
		if(group.selectable)
		{
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(0, group.selected ? Qt::Checked : Qt::Unchecked);
			item->setToolTip(
				0,
				tr("%1 frame(s) will be converted and sent to the generator core.")
					.arg(group.ruleCount)
			);
		}
		else
		{
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
			item->setDisabled(true);
			item->setToolTip(3, group.status);
		}
	}

	for(auto * category : categories)
		updateCategoryState(category);
	changingChecks = false;
	updateSummary();
}

void HighResMappingDialog::updateCategoryState(QTreeWidgetItem * category)
{
	int checked = 0;
	int unchecked = 0;
	for(int index = 0; index < category->childCount(); ++index)
	{
		const QTreeWidgetItem * child = category->child(index);
		if((child->flags() & Qt::ItemIsUserCheckable) == 0)
			continue;
		if(child->checkState(0) == Qt::Checked)
			++checked;
		else if(child->checkState(0) == Qt::Unchecked)
			++unchecked;
	}
	if(checked == 0 && unchecked == 0)
		category->setCheckState(0, Qt::Unchecked);
	else if(unchecked == 0)
		category->setCheckState(0, Qt::Checked);
	else if(checked == 0)
		category->setCheckState(0, Qt::Unchecked);
	else
		category->setCheckState(0, Qt::PartiallyChecked);
}

void HighResMappingDialog::updateSummary()
{
	const QSet<QString> selected = selectedGroupIds();
	size_t frames = 0;
	for(const HighResUi::HighResMappingGroup & group : model.groups())
	{
		if(selected.contains(group.id))
			frames += group.ruleCount;
	}
	summary->setText(
		tr("%1 group(s), %2 frame(s) selected")
			.arg(selected.size())
			.arg(frames)
	);
}

void HighResMappingDialog::setAllSelected(bool selected)
{
	changingChecks = true;
	for(int categoryIndex = 0; categoryIndex < tree->topLevelItemCount(); ++categoryIndex)
	{
		QTreeWidgetItem * category = tree->topLevelItem(categoryIndex);
		for(int groupIndex = 0; groupIndex < category->childCount(); ++groupIndex)
		{
			QTreeWidgetItem * item = category->child(groupIndex);
			if((item->flags() & Qt::ItemIsUserCheckable) != 0)
				item->setCheckState(0, selected ? Qt::Checked : Qt::Unchecked);
		}
		updateCategoryState(category);
	}
	changingChecks = false;
	updateSummary();
}

void HighResMappingDialog::currentMappingChanged(QTreeWidgetItem * current)
{
	currentGroup = nullptr;
	if(current == nullptr)
	{
		frameTree->clear();
		preview->setGroup(nullptr);
		return;
	}
	const QString id = current->data(0, GroupIdRole).toString();
	const auto group = std::find_if(
		model.groups().begin(),
		model.groups().end(),
		[&id](const HighResUi::HighResMappingGroup & candidate)
		{
			return candidate.id == id;
		}
	);
	if(id.isEmpty() || group == model.groups().end())
	{
		frameTree->clear();
		preview->setGroup(nullptr);
		return;
	}
	currentGroup = &*group;
	rebuildFrameTree(currentGroup);
}

void HighResMappingDialog::rebuildFrameTree(
	const HighResUi::HighResMappingGroup * group
)
{
	QTreeWidgetItem * firstItem = nullptr;
	{
		QSignalBlocker blocker(frameTree);
		frameTree->clear();
		preview->setGroup(group);
		if(group == nullptr)
			return;

		std::vector<size_t> order(group->mappings.size());
		{
			for(size_t index = 0; index < order.size(); ++index)
				order[index] = index;
		}
		std::stable_sort(
			order.begin(),
			order.end(),
			[group](size_t left, size_t right)
			{
				const HighResUi::HighResMappingDefinition & leftMapping =
					group->mappings.at(left);
				const HighResUi::HighResMappingDefinition & rightMapping =
					group->mappings.at(right);
				const size_t leftGroup =
					leftMapping.mapping.target.groupIndex.value_or(0);
				const size_t rightGroup =
					rightMapping.mapping.target.groupIndex.value_or(0);
				if(leftGroup != rightGroup)
					return leftGroup < rightGroup;
				const size_t leftFrame =
					leftMapping.mapping.target.frameIndex.value_or(left);
				const size_t rightFrame =
					rightMapping.mapping.target.frameIndex.value_or(right);
				return leftFrame != rightFrame
					? leftFrame < rightFrame
					: left < right;
			}
		);

		for(const size_t index : order)
		{
			const HighResUi::HighResMappingDefinition & definition =
				group->mappings.at(index);
			const size_t targetGroup =
				definition.mapping.target.groupIndex.value_or(0);
			const size_t targetFrame =
				definition.mapping.target.frameIndex.value_or(index + 1);
			QStringList sources;
			for(const HighResUi::HighResMappingSource & source : definition.sources)
			{
				const size_t sourceGroup =
					source.groupIndex.value_or(targetGroup);
				const size_t sourceFrame =
					source.frameIndex.value_or(targetFrame);
				sources.push_back(
					tr("%1 %2 %3:%4")
						.arg(
							QString::fromStdString(source.role),
							QString::fromStdString(source.resource.getName())
						)
						.arg(sourceGroup)
						.arg(sourceFrame)
				);
			}
			auto * item = new QTreeWidgetItem(frameTree);
			item->setData(0, FrameIndexRole, static_cast<qulonglong>(index));
			item->setText(0, QString::number(targetFrame));
			item->setText(
				1,
				QStringLiteral("%1:%2").arg(targetGroup).arg(targetFrame)
			);
			item->setText(2, sources.join(QStringLiteral("; ")));
			item->setToolTip(0, definition.id);
			item->setToolTip(2, sources.join(QStringLiteral("\n")));
			if(firstItem == nullptr)
				firstItem = item;
		}
		frameTree->setCurrentItem(firstItem);
	}
	if(firstItem != nullptr)
		currentFrameChanged(firstItem);
}

void HighResMappingDialog::currentFrameChanged(QTreeWidgetItem * current)
{
	if(currentGroup == nullptr || current == nullptr)
		return;
	const size_t index = current->data(0, FrameIndexRole).toULongLong();
	if(index < currentGroup->mappings.size())
		preview->setMapping(currentGroup, index);
}
