/*
 * HighResGenerationScope.cpp, part of VCMI engine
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
#include "../mappings/HighResMappingModel.h"
#include "../widgets/HighResWidgets.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <map>
#include <set>

using namespace HighResUi;

namespace
{
constexpr int MappingCategoryRole = Qt::UserRole + 1;
constexpr int MappingConfigRole = Qt::UserRole + 2;
constexpr int MappingGroupIdRole = Qt::UserRole + 3;

constexpr int PostParentRole = Qt::UserRole + 1;
constexpr int PostKeyRole = Qt::UserRole + 2;

QString extractConfiguredMappingName(const QString & groupId)
{
	const QString prefix = QStringLiteral("configured:");
	if(!groupId.startsWith(prefix))
		return {};
	const QString value = groupId.mid(prefix.size());
	const qsizetype separator = value.indexOf(QLatin1Char(':'));
	return separator > 0 ? value.left(separator) : value;
}

QString configuredNameForGroup(const HighResMappingGroup & group)
{
	const QString fromGroup = extractConfiguredMappingName(group.id);
	if(!fromGroup.isEmpty())
		return fromGroup;
	for(const HighResMappingDefinition & definition : group.mappings)
	{
		const QString fromDefinition =
			extractConfiguredMappingName(definition.groupId);
		if(!fromDefinition.isEmpty())
			return fromDefinition;
	}
	return {};
}

QString normalizedMappingTargetName(const ResourcePath & resource)
{
	QString name = QString::fromStdString(resource.getName());
	if(name.startsWith(QStringLiteral("DATA/")))
		name = name.mid(5);
	else if(name.startsWith(QStringLiteral("SPRITES/")))
		name = name.mid(8);
	return name;
}

QString postWholeImageKey(const ResourcePath & resource)
{
	return resourceCacheKey(resource) + QStringLiteral("|image");
}

QString postFrameKey(const ResourcePath & resource, int frameNumber)
{
	return resourceCacheKey(resource)
		+ QStringLiteral("|frame|")
		+ QString::number(frameNumber);
}

QString formatRefineModelLabel(const HighResGeneration::ResourceRefineConfig & cfg)
{
	QString model = cfg.model.trimmed();
	if(model.isEmpty())
		model = QStringLiteral("flux2-klein-4b");
	if(cfg.matting.value_or(false))
		model += QStringLiteral(" + BiRefNet");
	return model;
}

QString formatRefineDetails(const HighResGeneration::ResourceRefineConfig & cfg)
{
	QStringList tags;
	if(!cfg.contours.empty())
		tags.push_back(QObject::tr("mask"));
	if(cfg.tiled.value_or(false))
		tags.push_back(QObject::tr("tiled"));
	if(cfg.matting.value_or(false))
		tags.push_back(QObject::tr("matting"));
	if(cfg.preserveColor.value_or(false))
		tags.push_back(QObject::tr("color-lock"));

	QString prompt = cfg.prompt.simplified();
	if(prompt.size() > 64)
		prompt = prompt.left(61) + QStringLiteral("...");

	if(tags.isEmpty())
		return prompt;
	return QStringLiteral("[%1] %2").arg(tags.join(QLatin1Char(',')), prompt);
}

QString formatRefineTooltip(
	const ResourcePath & resource,
	const QString & scopeLabel,
	const HighResGeneration::ResourceRefineConfig & cfg,
	bool generated,
	bool excluded
)
{
	QStringList lines;
	lines.push_back(
		QStringLiteral("%1 (%2)")
			.arg(QString::fromStdString(resource.getOriginalName()), scopeLabel)
	);
	lines.push_back(
		QObject::tr("Model: %1").arg(formatRefineModelLabel(cfg))
	);
	QStringList params;
	if(cfg.seed.has_value())
		params.push_back(QStringLiteral("seed=%1").arg(*cfg.seed));
	if(cfg.steps.has_value())
		params.push_back(QStringLiteral("steps=%1").arg(*cfg.steps));
	if(cfg.cfg.has_value())
		params.push_back(QStringLiteral("cfg=%1").arg(*cfg.cfg));
	if(cfg.resolution.has_value())
		params.push_back(QStringLiteral("res=%1").arg(*cfg.resolution));
	if(!cfg.contours.empty())
		params.push_back(QStringLiteral("contours=%1").arg(cfg.contours.size()));
	if(!params.isEmpty())
		lines.push_back(params.join(QStringLiteral(", ")));
	if(generated)
		lines.push_back(QObject::tr("Status: already generated for selected scales."));
	else if(excluded)
		lines.push_back(QObject::tr("Status: excluded from HD generation (None)."));
	if(!cfg.prompt.isEmpty())
		lines.push_back(QObject::tr("Prompt: %1").arg(cfg.prompt));
	return lines.join(QLatin1Char('\n'));
}

void updateTreeParentCheckState(QTreeWidgetItem * parent)
{
	if(parent == nullptr)
		return;
	int checked = 0;
	int unchecked = 0;
	int partial = 0;
	for(int index = 0; index < parent->childCount(); ++index)
	{
		const QTreeWidgetItem * child = parent->child(index);
		if((child->flags() & Qt::ItemIsUserCheckable) == 0)
			continue;
		const Qt::CheckState state = child->checkState(0);
		if(state == Qt::Checked)
			++checked;
		else if(state == Qt::Unchecked)
			++unchecked;
		else
			++partial;
	}
	if(checked == 0 && unchecked == 0 && partial == 0)
		parent->setCheckState(0, Qt::Unchecked);
	else if(unchecked == 0 && partial == 0)
		parent->setCheckState(0, Qt::Checked);
	else if(checked == 0 && partial == 0)
		parent->setCheckState(0, Qt::Unchecked);
	else
		parent->setCheckState(0, Qt::PartiallyChecked);
}
}

QWidget * HighResModDialog::createGenerationScopeTab()
{
	auto * panel = new QWidget(diagnosticTabs);
	auto * rootLayout = new QVBoxLayout(panel);
	rootLayout->setContentsMargins(6, 6, 6, 6);
	rootLayout->setSpacing(6);

	auto * splitter = new QSplitter(Qt::Horizontal, panel);
	splitter->setChildrenCollapsible(false);

	// Column 1: Category tree
	auto * categoryColumn = new QWidget(splitter);
	auto * categoryLayout = new QVBoxLayout(categoryColumn);
	categoryLayout->setContentsMargins(0, 0, 0, 0);
	categoryLayout->setSpacing(4);
	auto * categoryHeader = new QHBoxLayout();
	categoryHeader->setContentsMargins(0, 0, 0, 0);
	categoryHeader->setSpacing(6);
	categoryTreeEnabledCheckBox->setChecked(true);
	categoryTreeEnabledCheckBox->setToolTip(
		tr("Include selected categories from the category tree in direct HD generation.")
	);
	categoryHeader->addWidget(categoryTreeEnabledCheckBox);
	categoryHeader->addStretch(1);
	categoryHeader->addWidget(categoryScopeSummaryLabel);
	categoryLayout->addLayout(categoryHeader);
	categoryTree->setParent(categoryColumn);
	categoryTree->setColumnCount(3);
	categoryTree->setHeaderHidden(false);
	categoryTree->setHeaderLabels({
		tr("Category"),
		tr("HD Scheme"),
		tr("Files"),
	});
	categoryTree->setAlternatingRowColors(true);
	categoryTree->setSelectionMode(QAbstractItemView::SingleSelection);
	categoryTree->setUniformRowHeights(true);
	categoryTree->setTextElideMode(Qt::ElideRight);
	categoryTree->setIndentation(14);
	categoryTree->setMinimumHeight(120);
	categoryTree->setMinimumWidth(200);
	categoryTree->setDragEnabled(false);
	categoryTree->setAcceptDrops(false);
	categoryTree->viewport()->setAcceptDrops(false);
	categoryTree->setDragDropMode(QAbstractItemView::NoDragDrop);
	categoryTree->setContextMenuPolicy(Qt::NoContextMenu);
	categoryTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	categoryTree->header()->setStretchLastSection(false);
	categoryTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	categoryTree->header()->setSectionResizeMode(1, QHeaderView::Interactive);
	categoryTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	categoryTree->setColumnWidth(1, 96);
	categoryTree->setToolTip(
		tr("Select which categories participate in direct HD generation.")
	);
	categoryLayout->addWidget(categoryTree, 1);

	// Column 2: Mapping list
	auto * mappingColumn = new QWidget(splitter);
	auto * mappingLayout = new QVBoxLayout(mappingColumn);
	mappingLayout->setContentsMargins(0, 0, 0, 0);
	mappingLayout->setSpacing(4);
	auto * mappingHeader = new QHBoxLayout();
	mappingHeader->setContentsMargins(0, 0, 0, 0);
	mappingHeader->setSpacing(6);
	mappingEnabledCheckBox->setChecked(true);
	mappingEnabledCheckBox->setToolTip(
		tr("Include selected resource mappings during generation.")
	);
	mappingHeader->addWidget(mappingEnabledCheckBox);
	mappingHeader->addStretch(1);
	mappingHeader->addWidget(mappingScopeSummaryLabel);
	mappingLayout->addLayout(mappingHeader);
	mappingScopeTree->setParent(mappingColumn);
	mappingScopeTree->setColumnCount(3);
	mappingScopeTree->setHeaderLabels({
		tr("Mapping"),
		tr("Targets"),
		tr("Frames"),
	});
	mappingScopeTree->setAlternatingRowColors(true);
	mappingScopeTree->setSelectionMode(QAbstractItemView::SingleSelection);
	mappingScopeTree->setUniformRowHeights(true);
	mappingScopeTree->setMinimumWidth(180);
	mappingScopeTree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
	mappingScopeTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
	mappingScopeTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	mappingScopeTree->setColumnWidth(0, 175);
	mappingScopeTree->setToolTip(
		tr("Select which resource mappings participate in HD generation.")
	);
	mappingLayout->addWidget(mappingScopeTree, 1);

	// Column 3: Post-processing
	auto * postColumn = new QWidget(splitter);
	auto * postLayout = new QVBoxLayout(postColumn);
	postLayout->setContentsMargins(0, 0, 0, 0);
	postLayout->setSpacing(4);
	auto * postHeader = new QHBoxLayout();
	postHeader->setContentsMargins(0, 0, 0, 0);
	postHeader->setSpacing(6);
	postProcessingEnabledCheckBox->setChecked(true);
	postProcessingEnabledCheckBox->setToolTip(
		tr("Include selected AI post-processing refinements (FLUX.2 / Qwen / BiRefNet) during generation.")
	);
	postHeader->addWidget(postProcessingEnabledCheckBox);
	postHeader->addStretch(1);
	postHeader->addWidget(postProcessingScopeSummaryLabel);
	postLayout->addLayout(postHeader);
	postProcessingScopeTree->setParent(postColumn);
	postProcessingScopeTree->setColumnCount(3);
	postProcessingScopeTree->setHeaderLabels({
		tr("Resource"),
		tr("Model"),
		tr("Details"),
	});
	postProcessingScopeTree->setAlternatingRowColors(true);
	postProcessingScopeTree->setSelectionMode(QAbstractItemView::SingleSelection);
	postProcessingScopeTree->setUniformRowHeights(true);
	postProcessingScopeTree->setMinimumWidth(180);
	postProcessingScopeTree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
	postProcessingScopeTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	postProcessingScopeTree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
	postProcessingScopeTree->setColumnWidth(0, 150);
	postProcessingScopeTree->setToolTip(
		tr("Select which AI post-processing refinements participate in HD generation.")
	);
	postLayout->addWidget(postProcessingScopeTree, 1);

	splitter->addWidget(categoryColumn);
	splitter->addWidget(mappingColumn);
	splitter->addWidget(postColumn);
	splitter->setStretchFactor(0, 4);
	splitter->setStretchFactor(1, 3);
	splitter->setStretchFactor(2, 3);
	splitter->setSizes({360, 310, 310});

	rootLayout->addWidget(splitter, 1);

	connect(
		categoryTreeEnabledCheckBox,
		&QCheckBox::toggled,
		this,
		&HighResModDialog::generationOptionsChanged
	);
	connect(
		mappingEnabledCheckBox,
		&QCheckBox::toggled,
		this,
		&HighResModDialog::generationOptionsChanged
	);
	connect(
		postProcessingEnabledCheckBox,
		&QCheckBox::toggled,
		this,
		&HighResModDialog::generationOptionsChanged
	);
	connect(
		mappingScopeTree,
		&QTreeWidget::itemChanged,
		this,
		&HighResModDialog::mappingScopeItemChanged
	);
	connect(
		postProcessingScopeTree,
		&QTreeWidget::itemChanged,
		this,
		&HighResModDialog::postProcessingScopeItemChanged
	);

	return panel;
}

bool HighResModDialog::isCategoryTreeEnabled() const
{
	return categoryTreeEnabledCheckBox != nullptr
		&& categoryTreeEnabledCheckBox->isChecked();
}

bool HighResModDialog::isMappingEnabled() const
{
	return mappingEnabledCheckBox != nullptr
		&& mappingEnabledCheckBox->isChecked();
}

bool HighResModDialog::isPostProcessingEnabled() const
{
	return postProcessingEnabledCheckBox != nullptr
		&& postProcessingEnabledCheckBox->isChecked();
}

void HighResModDialog::loadPostProcessingSelection()
{
	const QString sourceId = selectedSourceModId().isEmpty()
		? QStringLiteral("data")
		: selectedSourceModId();
	const QString configName = selectedConfigName();
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	const QStringList values = settings
		.value(
			QStringLiteral("disabledPostProcessing/%1/%2")
				.arg(sourceId, configName)
		)
		.toStringList();
	disabledPostProcessingKeys = QSet<QString>(values.begin(), values.end());
}

void HighResModDialog::savePostProcessingSelection() const
{
	const QString sourceId = selectedSourceModId().isEmpty()
		? QStringLiteral("data")
		: selectedSourceModId();
	const QString configName = selectedConfigName();
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	QStringList values = disabledPostProcessingKeys.values();
	std::sort(values.begin(), values.end());
	settings.setValue(
		QStringLiteral("disabledPostProcessing/%1/%2")
			.arg(sourceId, configName),
		values
	);
}

void HighResModDialog::rebuildMappingScopeTree()
{
	if(mappingScopeTree == nullptr || mappingModel == nullptr)
		return;

	updatingMappingScopeTree = true;
	const QSignalBlocker blocker(mappingScopeTree);
	mappingScopeTree->clear();

	const std::vector<ResourcePath> available = resourceModel->treeReady
		? resourceModel->availableResources()
		: std::vector<ResourcePath>{};
	QSet<QString> availableTargetNames;
	for(const ResourcePath & resource : available)
		availableTargetNames.insert(normalizedMappingTargetName(resource));

	const auto groupHasUngeneratedTarget = [
		this,
		&availableTargetNames
	](const HighResMappingGroup & group) -> bool
	{
		if(!resourceModel->treeReady)
			return true;
		for(const HighResMappingDefinition & definition : group.mappings)
		{
			if(availableTargetNames.contains(
				   normalizedMappingTargetName(definition.target)
			   ))
			{
				return true;
			}
		}
		return false;
	};

	struct MappingConfigEntry
	{
		QString name;
		std::vector<const HighResMappingGroup *> groups;
	};

	std::map<QString, MappingConfigEntry> configuredItems;
	std::vector<const HighResMappingGroup *> userGroups;
	for(const HighResMappingGroup & group : mappingModel->groups())
	{
		if(!group.selectable)
			continue;
		const QString configuredName = configuredNameForGroup(group);
		if(!configuredName.isEmpty())
		{
			auto & entry = configuredItems[configuredName.toCaseFolded()];
			if(entry.name.isEmpty())
				entry.name = configuredName;
			entry.groups.push_back(&group);
		}
		else
		{
			userGroups.push_back(&group);
		}
	}

	const auto createCategoryItem = [this](const QString & label)
	{
		auto * category = new QTreeWidgetItem(mappingScopeTree);
		category->setText(0, label);
		category->setData(0, MappingCategoryRole, true);
		category->setFlags(category->flags() | Qt::ItemIsUserCheckable);
		category->setCheckState(0, Qt::Unchecked);
		QFont font = category->font(0);
		font.setBold(true);
		category->setFont(0, font);
		category->setExpanded(true);
		return category;
	};

	const QBrush mutedBrush(QColor(115, 115, 115));

	if(!configuredItems.empty())
	{
		QTreeWidgetItem * category =
			createCategoryItem(tr("Configured mappings"));
		for(auto & [sortKey, entry] : configuredItems)
		{
			Q_UNUSED(sortKey);
			std::sort(
				entry.groups.begin(),
				entry.groups.end(),
				[](const HighResMappingGroup * lhs, const HighResMappingGroup * rhs)
				{
					return lhs->target.compare(rhs->target, Qt::CaseInsensitive) < 0;
				}
			);

			if(entry.groups.size() == 1)
			{
				const HighResMappingGroup & group = *entry.groups.front();
				const bool hasUngenerated = groupHasUngeneratedTarget(group);
				auto * item = new QTreeWidgetItem(category);
				item->setText(0, entry.name);
				item->setText(1, group.target);
				item->setText(2, QString::number(group.ruleCount));
				item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
				item->setData(0, MappingGroupIdRole, group.id);
				item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
				item->setCheckState(
					0,
					group.selected ? Qt::Checked : Qt::Unchecked
				);
				QString tooltip = tr("%1 (%2 frame(s))\nTarget: %3\nSource: %4")
					.arg(entry.name)
					.arg(group.ruleCount)
					.arg(group.target, group.source);
				if(resourceModel->treeReady && !hasUngenerated)
				{
					tooltip += QLatin1Char('\n')
						+ tr("All target resources in this config are already generated or excluded.");
					for(int col = 0; col < 3; ++col)
						item->setForeground(col, mutedBrush);
				}
				for(int col = 0; col < 3; ++col)
					item->setToolTip(col, tooltip);
				continue;
			}

			size_t totalRules = 0;
			bool anyUngenerated = false;
			auto * configItem = new QTreeWidgetItem(category);
			configItem->setText(0, entry.name);
			configItem->setData(0, MappingConfigRole, true);
			configItem->setFlags(configItem->flags() | Qt::ItemIsUserCheckable);
			configItem->setExpanded(false);

			for(const HighResMappingGroup * groupPtr : entry.groups)
			{
				const HighResMappingGroup & group = *groupPtr;
				totalRules += group.ruleCount;
				const bool hasUngenerated = groupHasUngeneratedTarget(group);
				anyUngenerated = anyUngenerated || hasUngenerated;

				auto * child = new QTreeWidgetItem(configItem);
				child->setText(0, group.target);
				child->setText(1, group.source);
				child->setText(2, QString::number(group.ruleCount));
				child->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
				child->setData(0, MappingGroupIdRole, group.id);
				child->setFlags(child->flags() | Qt::ItemIsUserCheckable);
				child->setCheckState(
					0,
					group.selected ? Qt::Checked : Qt::Unchecked
				);
				QString tooltip = tr("%1 (%2 frame(s))\nTarget: %3\nSource: %4")
					.arg(entry.name)
					.arg(group.ruleCount)
					.arg(group.target, group.source);
				if(resourceModel->treeReady && !hasUngenerated)
				{
					tooltip += QLatin1Char('\n')
						+ tr("Target resource is already generated or excluded.");
					for(int col = 0; col < 3; ++col)
						child->setForeground(col, mutedBrush);
				}
				for(int col = 0; col < 3; ++col)
					child->setToolTip(col, tooltip);
			}

			configItem->setText(
				1,
				tr("%1 target(s)").arg(entry.groups.size())
			);
			configItem->setText(2, QString::number(totalRules));
			configItem->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
			QString configTooltip = tr("%1: %2 target(s), %3 frame(s)")
				.arg(entry.name)
				.arg(entry.groups.size())
				.arg(totalRules);
			if(resourceModel->treeReady && !anyUngenerated)
			{
				configTooltip += QLatin1Char('\n')
					+ tr("All target resources in this config are already generated or excluded.");
				for(int col = 0; col < 3; ++col)
					configItem->setForeground(col, mutedBrush);
			}
			for(int col = 0; col < 3; ++col)
				configItem->setToolTip(col, configTooltip);
			updateTreeParentCheckState(configItem);
		}
		updateTreeParentCheckState(category);
	}

	const auto appendFlatSection = [
		this,
		&createCategoryItem,
		&groupHasUngeneratedTarget,
		&mutedBrush
	](
		const QString & sectionLabel,
		std::vector<const HighResMappingGroup *> & groups
	)
	{
		if(groups.empty())
			return;
		std::sort(
			groups.begin(),
			groups.end(),
			[](const HighResMappingGroup * lhs, const HighResMappingGroup * rhs)
			{
				return lhs->title.compare(rhs->title, Qt::CaseInsensitive) < 0;
			}
		);
		QTreeWidgetItem * category = createCategoryItem(sectionLabel);
		for(const HighResMappingGroup * groupPtr : groups)
		{
			const HighResMappingGroup & group = *groupPtr;
			const bool hasUngenerated = groupHasUngeneratedTarget(group);
			auto * item = new QTreeWidgetItem(category);
			item->setText(0, group.title);
			item->setText(1, group.target);
			item->setText(2, QString::number(group.ruleCount));
			item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
			item->setData(0, MappingGroupIdRole, group.id);
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(
				0,
				group.selected ? Qt::Checked : Qt::Unchecked
			);
			QString tooltip = tr("%1 (%2 frame(s))\nTarget: %3\nSource: %4")
				.arg(group.title)
				.arg(group.ruleCount)
				.arg(group.target, group.source);
			if(resourceModel->treeReady && !hasUngenerated)
			{
				tooltip += QLatin1Char('\n')
					+ tr("All target resources in this group are already generated or excluded.");
				for(int col = 0; col < 3; ++col)
					item->setForeground(col, mutedBrush);
			}
			for(int col = 0; col < 3; ++col)
				item->setToolTip(col, tooltip);
		}
		updateTreeParentCheckState(category);
	};

	appendFlatSection(tr("User mappings"), userGroups);

	if(mappingScopeTree->topLevelItemCount() == 0)
	{
		auto * emptyItem = new QTreeWidgetItem(mappingScopeTree);
		emptyItem->setText(0, tr("No mappings configured."));
		emptyItem->setFirstColumnSpanned(true);
		emptyItem->setFlags(Qt::NoItemFlags);
	}

	updatingMappingScopeTree = false;
	updateGenerationScopeSummaries();
	updateGenerationScopeEnabledState();
}

void HighResModDialog::rebuildPostProcessingScopeTree()
{
	if(postProcessingScopeTree == nullptr || resourceModel == nullptr)
		return;

	updatingPostProcessingScopeTree = true;
	const QSignalBlocker blocker(postProcessingScopeTree);
	postProcessingScopeTree->clear();

	std::vector<ResourcePath> resources;
	resources.reserve(resourceModel->resourceRefineOverrides.size());
	for(const auto & [resource, config] : resourceModel->resourceRefineOverrides)
	{
		if(!config.empty())
			resources.push_back(resource);
	}
	std::sort(
		resources.begin(),
		resources.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);

	const QBrush mutedBrush(QColor(115, 115, 115));
	for(const ResourcePath & resource : resources)
	{
		const auto it = resourceModel->resourceRefineOverrides.find(resource);
		if(it == resourceModel->resourceRefineOverrides.end() || it->second.empty())
			continue;
		const HighResGeneration::ResourcePostRefineConfig & config = it->second;
		const QString key = resourceCacheKey(resource);
		const bool generated = resourceModel->generatedResourceKeys.contains(key);
		const bool excluded = resourceModel->generationExcludedResourceKeys.contains(key)
			|| resourceModel->unavailableResourceKeys.contains(key);
		const bool hasWhole = config.refine.has_value() && !config.refine->empty();

		std::vector<std::pair<int, const HighResGeneration::ResourceRefineConfig *>> frames;
		for(const auto & [frameNumber, frameRefine] : config.frameRefines)
		{
			if(frameNumber >= 1 && !frameRefine.empty())
				frames.emplace_back(frameNumber, &frameRefine);
		}
		if(!hasWhole && frames.empty())
			continue;

		const QString resourceLabel = QString::fromStdString(resource.getOriginalName());
		if(hasWhole && frames.empty())
		{
			const QString itemKey = postWholeImageKey(resource);
			auto * item = new QTreeWidgetItem(postProcessingScopeTree);
			item->setText(0, resourceLabel);
			item->setText(1, formatRefineModelLabel(*config.refine));
			item->setText(2, formatRefineDetails(*config.refine));
			item->setData(0, PostKeyRole, itemKey);
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(
				0,
				disabledPostProcessingKeys.contains(itemKey)
					? Qt::Unchecked
					: Qt::Checked
			);
			const QString tooltip = formatRefineTooltip(
				resource,
				tr("Whole image"),
				*config.refine,
				generated,
				excluded
			);
			for(int col = 0; col < 3; ++col)
			{
				item->setToolTip(col, tooltip);
				if(generated || excluded)
					item->setForeground(col, mutedBrush);
			}
			continue;
		}

		auto * parent = new QTreeWidgetItem(postProcessingScopeTree);
		parent->setText(0, resourceLabel);
		QSet<QString> models;
		if(hasWhole)
			models.insert(formatRefineModelLabel(*config.refine));
		for(const auto & [frameNumber, frameRefine] : frames)
		{
			Q_UNUSED(frameNumber);
			models.insert(formatRefineModelLabel(*frameRefine));
		}
		QStringList modelList = models.values();
		std::sort(modelList.begin(), modelList.end());
		parent->setText(1, modelList.join(QStringLiteral(", ")));
		parent->setText(
			2,
			hasWhole
				? tr("Image + %1 frame(s)").arg(frames.size())
				: tr("%1 frame(s)").arg(frames.size())
		);
		parent->setData(0, PostParentRole, true);
		parent->setFlags(parent->flags() | Qt::ItemIsUserCheckable);
		QFont font = parent->font(0);
		font.setBold(true);
		parent->setFont(0, font);
		if(generated || excluded)
		{
			for(int col = 0; col < 3; ++col)
				parent->setForeground(col, mutedBrush);
		}

		if(hasWhole)
		{
			const QString itemKey = postWholeImageKey(resource);
			auto * child = new QTreeWidgetItem(parent);
			child->setText(0, tr("Whole image"));
			child->setText(1, formatRefineModelLabel(*config.refine));
			child->setText(2, formatRefineDetails(*config.refine));
			child->setData(0, PostKeyRole, itemKey);
			child->setFlags(child->flags() | Qt::ItemIsUserCheckable);
			child->setCheckState(
				0,
				disabledPostProcessingKeys.contains(itemKey)
					? Qt::Unchecked
					: Qt::Checked
			);
			const QString tooltip = formatRefineTooltip(
				resource,
				tr("Whole image"),
				*config.refine,
				generated,
				excluded
			);
			for(int col = 0; col < 3; ++col)
			{
				child->setToolTip(col, tooltip);
				if(generated || excluded)
					child->setForeground(col, mutedBrush);
			}
		}

		for(const auto & [frameNumber, frameRefine] : frames)
		{
			const QString itemKey = postFrameKey(resource, frameNumber);
			auto * child = new QTreeWidgetItem(parent);
			child->setText(0, tr("Frame %1").arg(frameNumber));
			child->setText(1, formatRefineModelLabel(*frameRefine));
			child->setText(2, formatRefineDetails(*frameRefine));
			child->setData(0, PostKeyRole, itemKey);
			child->setFlags(child->flags() | Qt::ItemIsUserCheckable);
			child->setCheckState(
				0,
				disabledPostProcessingKeys.contains(itemKey)
					? Qt::Unchecked
					: Qt::Checked
			);
			const QString tooltip = formatRefineTooltip(
				resource,
				tr("Frame %1").arg(frameNumber),
				*frameRefine,
				generated,
				excluded
			);
			for(int col = 0; col < 3; ++col)
			{
				child->setToolTip(col, tooltip);
				if(generated || excluded)
					child->setForeground(col, mutedBrush);
			}
		}

		updateTreeParentCheckState(parent);
		parent->setExpanded(true);
	}

	if(postProcessingScopeTree->topLevelItemCount() == 0)
	{
		auto * emptyItem = new QTreeWidgetItem(postProcessingScopeTree);
		emptyItem->setText(0, tr("No post-processing rules configured."));
		emptyItem->setFirstColumnSpanned(true);
		emptyItem->setFlags(Qt::NoItemFlags);
	}

	updatingPostProcessingScopeTree = false;
	updateGenerationScopeSummaries();
	updateGenerationScopeEnabledState();
}

void HighResModDialog::mappingScopeItemChanged(
	QTreeWidgetItem * item,
	int column
)
{
	if(updatingMappingScopeTree || selectionLocked || item == nullptr || column != 0)
		return;

	updatingMappingScopeTree = true;
	const QSignalBlocker blocker(mappingScopeTree);
	std::function<void(QTreeWidgetItem *, bool)> applyRecursive;
	applyRecursive = [this, &applyRecursive](QTreeWidgetItem * node, bool checked)
	{
		if(node == nullptr)
			return;
		if((node->flags() & Qt::ItemIsUserCheckable) != 0)
			node->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
		const QString groupId = node->data(0, MappingGroupIdRole).toString();
		if(!groupId.isEmpty())
			mappingModel->setGroupSelected(groupId, checked);
		for(int index = 0; index < node->childCount(); ++index)
			applyRecursive(node->child(index), checked);
	};

	const bool checked = item->checkState(0) != Qt::Unchecked;
	if(item->data(0, MappingCategoryRole).toBool()
		|| item->data(0, MappingConfigRole).toBool())
	{
		applyRecursive(item, checked);
		updateTreeParentCheckState(item);
	}
	else
	{
		const QString groupId = item->data(0, MappingGroupIdRole).toString();
		if(!groupId.isEmpty())
			mappingModel->setGroupSelected(groupId, checked);
	}
	for(QTreeWidgetItem * parent = item->parent(); parent != nullptr; parent = parent->parent())
		updateTreeParentCheckState(parent);
	updatingMappingScopeTree = false;

	mappingModel->saveSelection();
	generationOptionsChanged();
}

void HighResModDialog::postProcessingScopeItemChanged(
	QTreeWidgetItem * item,
	int column
)
{
	if(updatingPostProcessingScopeTree || selectionLocked || item == nullptr || column != 0)
		return;

	updatingPostProcessingScopeTree = true;
	const QSignalBlocker blocker(postProcessingScopeTree);
	if(item->data(0, PostParentRole).toBool())
	{
		const bool checked = item->checkState(0) != Qt::Unchecked;
		for(int index = 0; index < item->childCount(); ++index)
		{
			QTreeWidgetItem * child = item->child(index);
			if((child->flags() & Qt::ItemIsUserCheckable) == 0)
				continue;
			child->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
			const QString key = child->data(0, PostKeyRole).toString();
			if(key.isEmpty())
				continue;
			if(checked)
				disabledPostProcessingKeys.remove(key);
			else
				disabledPostProcessingKeys.insert(key);
		}
		updateTreeParentCheckState(item);
	}
	else
	{
		const QString key = item->data(0, PostKeyRole).toString();
		if(!key.isEmpty())
		{
			if(item->checkState(0) == Qt::Checked)
				disabledPostProcessingKeys.remove(key);
			else
				disabledPostProcessingKeys.insert(key);
		}
		updateTreeParentCheckState(item->parent());
	}
	updatingPostProcessingScopeTree = false;

	savePostProcessingSelection();
	generationOptionsChanged();
}

void HighResModDialog::updateGenerationScopeSummaries()
{
	if(categoryScopeSummaryLabel != nullptr)
	{
		if(!isCategoryTreeEnabled())
			categoryScopeSummaryLabel->setText(tr("Off"));
		else if(!resourceModel->treeReady)
			categoryScopeSummaryLabel->setText(tr("Loading..."));
		else
			categoryScopeSummaryLabel->setText(
				tr("%1 selected").arg(resourceModel->selectedResourceKeys.size())
			);
	}

	if(mappingScopeSummaryLabel != nullptr)
	{
		QSet<QString> totalItems;
		QSet<QString> enabledItems;
		for(const HighResMappingGroup & group : mappingModel->groups())
		{
			if(!group.selectable)
				continue;
			const QString configuredName = configuredNameForGroup(group);
			const QString itemKey = configuredName.isEmpty()
				? group.id
				: QStringLiteral("configured:") + configuredName.toCaseFolded();
			totalItems.insert(itemKey);
			if(group.selected)
				enabledItems.insert(itemKey);
		}
		if(!isMappingEnabled())
			mappingScopeSummaryLabel->setText(tr("Off"));
		else if(totalItems.isEmpty())
			mappingScopeSummaryLabel->setText(tr("None"));
		else
			mappingScopeSummaryLabel->setText(
				tr("%1/%2 enabled").arg(enabledItems.size()).arg(totalItems.size())
			);
	}

	if(postProcessingScopeSummaryLabel != nullptr)
	{
		int totalTasks = 0;
		int enabledTasks = 0;
		for(const auto & [resource, config] : resourceModel->resourceRefineOverrides)
		{
			if(config.refine.has_value() && !config.refine->empty())
			{
				++totalTasks;
				if(!disabledPostProcessingKeys.contains(postWholeImageKey(resource)))
					++enabledTasks;
			}
			for(const auto & [frameNumber, frameRefine] : config.frameRefines)
			{
				if(frameNumber < 1 || frameRefine.empty())
					continue;
				++totalTasks;
				if(!disabledPostProcessingKeys.contains(postFrameKey(resource, frameNumber)))
					++enabledTasks;
			}
		}
		if(!isPostProcessingEnabled())
			postProcessingScopeSummaryLabel->setText(tr("Off"));
		else if(totalTasks == 0)
			postProcessingScopeSummaryLabel->setText(tr("None"));
		else
			postProcessingScopeSummaryLabel->setText(
				tr("%1/%2 enabled").arg(enabledTasks).arg(totalTasks)
			);
	}
}

void HighResModDialog::updateGenerationScopeEnabledState()
{
	const bool editable = !selectionLocked && !sourceLoading;
	if(categoryTreeEnabledCheckBox != nullptr)
		categoryTreeEnabledCheckBox->setEnabled(editable);
	if(mappingEnabledCheckBox != nullptr)
		mappingEnabledCheckBox->setEnabled(editable);
	if(postProcessingEnabledCheckBox != nullptr)
		postProcessingEnabledCheckBox->setEnabled(editable);
	if(categoryTree != nullptr)
	{
		const bool categoryInteractive =
			resourceModel->treeReady && isCategoryTreeEnabled();
		categoryTree->setEnabled(categoryInteractive);
		static_cast<SelectionTreeWidget *>(categoryTree)->setCheckboxLocked(
			selectionLocked || sourceLoading || !isCategoryTreeEnabled()
		);
	}
	if(mappingScopeTree != nullptr)
		mappingScopeTree->setEnabled(editable && isMappingEnabled());
	if(postProcessingScopeTree != nullptr)
	{
		postProcessingScopeTree->setEnabled(
			editable && resourceModel->treeReady && isPostProcessingEnabled()
		);
	}
}

HighResModDialog::EffectiveGenerationSelection
HighResModDialog::effectiveGenerationSelection() const
{
	EffectiveGenerationSelection selection;
	if(!resourceModel->treeReady)
		return selection;

	const std::vector<ResourcePath> available = resourceModel->availableResources();
	QSet<QString> availableKeys;
	availableKeys.reserve(static_cast<int>(available.size()));
	for(const ResourcePath & resource : available)
		availableKeys.insert(resourceCacheKey(resource));

	QSet<QString> directKeys;
	const auto addDirect = [&selection, &directKeys](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(!directKeys.contains(key))
		{
			directKeys.insert(key);
			selection.directResources.push_back(resource);
		}
	};

	if(isCategoryTreeEnabled())
	{
		for(const ResourcePath & resource : resourceModel->selectedResources())
			addDirect(resource);
	}

	if(isMappingEnabled() && mappingModel != nullptr)
	{
		selection.mappings = mappingModel->selectedMappingsForResources(available);
		selection.activeMappingGroupCount =
			mappingModel->selectedGroupCountForResources(available);
	}

	if(isPostProcessingEnabled())
	{
		for(const auto & [resource, config] : resourceModel->resourceRefineOverrides)
		{
			if(config.empty())
				continue;
			const QString key = resourceCacheKey(resource);
			if(!availableKeys.contains(key))
				continue;

			HighResGeneration::ResourcePostRefineConfig filtered;
			if(config.refine.has_value()
				&& !config.refine->empty()
				&& !disabledPostProcessingKeys.contains(postWholeImageKey(resource)))
			{
				filtered.refine = config.refine;
			}
			for(const auto & [frameNumber, frameRefine] : config.frameRefines)
			{
				if(frameNumber < 1 || frameRefine.empty())
					continue;
				if(!disabledPostProcessingKeys.contains(postFrameKey(resource, frameNumber)))
					filtered.frameRefines.emplace(frameNumber, frameRefine);
			}
			if(filtered.empty())
				continue;

			selection.refines.emplace(resource, std::move(filtered));
			addDirect(resource);
		}
	}

	QSet<QString> allKeys;
	const auto addTarget = [&selection, &allKeys](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(!allKeys.contains(key))
		{
			allKeys.insert(key);
			selection.allTargetResources.push_back(resource);
		}
	};
	for(const ResourcePath & resource : selection.directResources)
		addTarget(resource);
	for(const HighResMappingDefinition & mapping : selection.mappings)
		addTarget(mapping.target);

	return selection;
}
