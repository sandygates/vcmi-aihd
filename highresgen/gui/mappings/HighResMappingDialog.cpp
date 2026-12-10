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

#include "../../core/composition/CutoutBoundaryConfig.h"
#include "../../core/generation/HighResModGenerator.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <vector>

using namespace HighResUi;

namespace
{
constexpr int GroupIdRole = Qt::UserRole + 1;
constexpr int CategoryRole = Qt::UserRole + 2;
constexpr int FrameIndexRole = Qt::UserRole + 3;

QString algorithmLabel(const std::string & algorithm)
{
	if(algorithm.empty() || algorithm == "direct")
		return QObject::tr("Direct replacement");
	if(algorithm == "cutout")
		return QObject::tr("Automatic cutout");
	if(algorithm == "contour")
		return QObject::tr("Manual contour cutout");
	return QString::fromStdString(algorithm);
}

void addAlgorithmItem(QComboBox * combo, const QString & label, const QString & value)
{
	combo->addItem(label, value);
}

std::optional<EResType> selectedResourceType(const QComboBox * combo)
{
	if(!combo || combo->currentIndex() < 0)
		return std::nullopt;
	return static_cast<EResType>(combo->currentData().toInt());
}

bool buildGenericMapping(
	const ResourcePath & source,
	const ResourcePath & target,
	size_t sourceGroup,
	size_t sourceFrame,
	size_t targetGroup,
	size_t targetFrame,
	const QString & algorithm,
	int threshold,
	int tolerance,
	HighResUi::HighResMappingDefinition & definition,
	QString & error
)
{
	QImage targetFrameImage;
	HighResModGenerator::ResourceInfo targetInfo;
	if(!HighResModGenerator::loadResourceFrame(
			target,
			targetGroup,
			targetFrame,
			targetFrameImage,
			targetInfo
		)
		|| targetFrameImage.isNull())
	{
		error = QObject::tr("Could not load target frame %1:%2.")
					.arg(targetGroup)
					.arg(targetFrame);
		return false;
	}

	QImage sourceFrameImage;
	HighResModGenerator::ResourceInfo sourceInfo;
	if(!HighResModGenerator::loadResourceFrame(
			source,
			sourceGroup,
			sourceFrame,
			sourceFrameImage,
			sourceInfo
		)
		|| sourceFrameImage.isNull())
	{
		error = QObject::tr("Could not load source frame %1:%2.")
					.arg(sourceGroup)
					.arg(sourceFrame);
		return false;
	}

	const EResType targetType = target.getType();
	HighResUi::HighResMappingSource mappingSource;
	mappingSource.resource = source;
	mappingSource.type = sourceInfo.animation
		? HighResMvp::ManifestInputType::ANIMATION
		: HighResMvp::ManifestInputType::IMAGE;
	mappingSource.role = "base";
	mappingSource.groupIndex = sourceGroup;
	mappingSource.frameIndex = sourceFrame;

	definition = {};
	definition.target = target;
	definition.sources.push_back(std::move(mappingSource));
	definition.mapping.generic = true;
	definition.mapping.enabled = true;
	definition.mapping.mode = "replace";
	definition.mapping.scope = targetType == EResType::ANIMATION
		? "frame"
		: "resource";
	definition.mapping.target.resourceId = target.getName();
	definition.mapping.target.kind = targetType == EResType::ANIMATION
		? "animation"
		: "image";
	definition.mapping.target.groupIndex = targetGroup;
	definition.mapping.target.frameIndex = targetFrame;
	definition.mapping.target.canvas = HighResMvp::ManifestCanvas{
		static_cast<uint32_t>(targetFrameImage.width()),
		static_cast<uint32_t>(targetFrameImage.height()),
		0,
		0,
	};
	definition.mapping.processing.algorithm = algorithm.toStdString();

	if(algorithm == QStringLiteral("cutout"))
	{
		HighResMvp::ManifestMappingOperation cutout;
		cutout.type = "cutout";
		cutout.threshold = threshold;
		cutout.tolerance = tolerance;
		definition.mapping.operations.push_back(std::move(cutout));
	}
	else if(algorithm == QStringLiteral("contour"))
	{
		HighResCutoutBoundary::BoundaryMap boundaries;
		QString boundaryError;
		if(!HighResCutoutBoundary::load(boundaries, boundaryError))
		{
			error = boundaryError;
			return false;
		}
		const auto * boundary = HighResCutoutBoundary::find(
			boundaries,
			source.getName(),
			static_cast<int>(sourceFrame)
		);
		if(boundary == nullptr)
		{
			error = QObject::tr(
				"No saved manual contour exists for %1 frame %2."
			).arg(
				QString::fromStdString(source.getName())
			).arg(sourceFrame);
			return false;
		}

		HighResMvp::ManifestMappingOperation contour;
		contour.type = "contour";
		contour.sourceWidth = boundary->sourceSize.width();
		contour.sourceHeight = boundary->sourceSize.height();
		for(const HighResForegroundComposer::CutoutBoundaryPath & path :
			boundary->paths)
		{
			HighResMvp::ManifestMappingContour mappingContour;
			mappingContour.include = path.include;
			for(const HighResForegroundComposer::CutoutBoundaryPoint & point :
				path.points)
			{
				mappingContour.points.push_back({point.x, point.y});
			}
			contour.contours.push_back(std::move(mappingContour));
		}
		definition.mapping.operations.push_back(std::move(contour));
	}
	else if(!algorithm.isEmpty() && algorithm != QStringLiteral("direct"))
	{
		error = QObject::tr("Unsupported custom processing: %1").arg(algorithm);
		return false;
	}
	definition.modified = true;
	return true;
}
}

HighResMappingDialog::HighResMappingDialog(
	HighResUi::HighResMappingModel model,
	std::function<void()> openAnimationFrames,
	std::function<void(const ResourcePath &)> openManualCutout,
	std::optional<ResourcePath> initialSource,
	QWidget * parent
)
	: QDialog(parent)
	, model(std::move(model))
	, openAnimationFrames(std::move(openAnimationFrames))
	, openManualCutout(std::move(openManualCutout))
	, initialSource(std::move(initialSource))
	, tree(new QTreeWidget(this))
	, frameTree(new QTreeWidget(this))
	, summary(new QLabel(this))
	, editorSummary(new QLabel(this))
	, editorStatus(new QLabel(this))
	, preview(new HighResMappingPreview(this))
{
	setWindowTitle(tr("Generation mappings"));
	setMinimumSize(1420, 720);
	resize(1720, 860);

	auto * description = new QLabel(
		tr(
			"Checked mappings run only when their target file is selected in the file list. "
			"The selected target replaces direct generation of that animation so both jobs "
			"cannot write the same files."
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

	auto * leftPanel = new QWidget(this);
	leftPanel->setMinimumWidth(560);
	auto * leftLayout = new QVBoxLayout(leftPanel);
	leftLayout->setContentsMargins(0, 0, 0, 0);
	leftLayout->setSpacing(8);
	leftLayout->addWidget(tree, 1);

	auto * editor = new QGroupBox(tr("Mapping editor"), leftPanel);
	auto * editorLayout = new QVBoxLayout(editor);
	auto * form = new QFormLayout();
	sourceEdit = new QLineEdit(editor);
	targetEdit = new QLineEdit(editor);
	sourceTypeCombo = new QComboBox(editor);
	targetTypeCombo = new QComboBox(editor);
	for(QComboBox * combo : {sourceTypeCombo, targetTypeCombo})
	{
		combo->addItem(tr("Image"), static_cast<int>(EResType::IMAGE));
		combo->addItem(tr("Animation"), static_cast<int>(EResType::ANIMATION));
	}
	algorithmCombo = new QComboBox(editor);
	addAlgorithmItem(algorithmCombo, tr("Direct replacement"), QStringLiteral("direct"));
	addAlgorithmItem(algorithmCombo, tr("Automatic cutout"), QStringLiteral("cutout"));
	addAlgorithmItem(algorithmCombo, tr("Manual contour cutout"), QStringLiteral("contour"));
	cutoutThreshold = new QSpinBox(editor);
	cutoutThreshold->setRange(0, 255);
	cutoutThreshold->setValue(32);
	cutoutTolerance = new QSpinBox(editor);
	cutoutTolerance->setRange(0, 255);
	cutoutTolerance->setValue(12);

	form->addRow(tr("Source resource"), sourceEdit);
	form->addRow(tr("Source type"), sourceTypeCombo);
	form->addRow(tr("Target resource"), targetEdit);
	form->addRow(tr("Target type"), targetTypeCombo);
	form->addRow(tr("Processing"), algorithmCombo);
	form->addRow(tr("Cutout threshold"), cutoutThreshold);
	form->addRow(tr("Cutout tolerance"), cutoutTolerance);
	editorLayout->addLayout(form);
	editorLayout->addWidget(editorSummary);
	editorLayout->addWidget(editorStatus);
	editorStatus->setWordWrap(true);

	addButton = new QPushButton(tr("Add mapping"), editor);
	updateButton = new QPushButton(tr("Update selected"), editor);
	removeButton = new QPushButton(tr("Remove selected"), editor);
	manualCutoutButton = new QPushButton(tr("Manual cutout editor"), editor);
	reloadContourButton = new QPushButton(tr("Reload saved contour"), editor);
	auto * editorButtons = new QHBoxLayout();
	editorButtons->addWidget(addButton);
	editorButtons->addWidget(updateButton);
	editorButtons->addWidget(removeButton);
	editorButtons->addStretch();
	editorButtons->addWidget(manualCutoutButton);
	editorButtons->addWidget(reloadContourButton);
	editorLayout->addLayout(editorButtons);
	leftLayout->addWidget(editor, 0);

	auto * splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setChildrenCollapsible(false);
	splitter->addWidget(leftPanel);
	splitter->addWidget(frameTree);
	splitter->addWidget(preview);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 0);
	splitter->setStretchFactor(2, 0);
	splitter->setSizes({720, 420, 520});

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
	connect(addButton, &QPushButton::clicked, this, [this]()
	{
		addCustomMapping();
	});
	connect(updateButton, &QPushButton::clicked, this, [this]()
	{
		updateCurrentMapping();
	});
	connect(removeButton, &QPushButton::clicked, this, [this]()
	{
		removeCurrentMapping();
	});
	connect(manualCutoutButton, &QPushButton::clicked, this, [this]()
	{
		openManualCutoutEditor();
	});
	connect(reloadContourButton, &QPushButton::clicked, this, [this]()
	{
		reloadSavedContour();
	});
	connect(algorithmCombo, &QComboBox::currentTextChanged, this, [this]()
	{
		updateEditorEnabledState();
		refreshEditorPreview();
	});
	connect(cutoutThreshold, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]()
	{
		refreshEditorPreview();
	});
	connect(cutoutTolerance, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]()
	{
		refreshEditorPreview();
	});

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

	initializeEditor();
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

	if(!initialSource && tree->topLevelItemCount() > 0
		&& tree->topLevelItem(0)->childCount() > 0)
		tree->setCurrentItem(tree->topLevelItem(0)->child(0));
}

const HighResUi::HighResMappingModel & HighResMappingDialog::resultModel() const
{
	return model;
}

void HighResMappingDialog::initializeEditor()
{
	if(initialSource)
	{
		sourceEdit->setText(QString::fromStdString(initialSource->getName()));
		const int sourceTypeIndex = sourceTypeCombo->findData(
			static_cast<int>(initialSource->getType())
		);
		if(sourceTypeIndex >= 0)
			sourceTypeCombo->setCurrentIndex(sourceTypeIndex);
		const int targetTypeIndex = targetTypeCombo->findData(
			static_cast<int>(initialSource->getType())
		);
		if(targetTypeIndex >= 0)
			targetTypeCombo->setCurrentIndex(targetTypeIndex);
	}
	algorithmCombo->setCurrentIndex(
		std::max(0, algorithmCombo->findData(QStringLiteral("direct")))
	);
	connect(sourceEdit, &QLineEdit::editingFinished, this, [this]()
	{
		refreshEditorPreview();
	});
	connect(sourceEdit, &QLineEdit::textChanged, this, [this]()
	{
		updateEditorEnabledState();
	});
	connect(targetEdit, &QLineEdit::editingFinished, this, [this]()
	{
		refreshEditorPreview();
	});
	connect(targetEdit, &QLineEdit::textChanged, this, [this]()
	{
		updateEditorEnabledState();
	});
	connect(sourceTypeCombo, &QComboBox::currentTextChanged, this, [this]()
	{
		updateEditorEnabledState();
		refreshEditorPreview();
	});
	connect(targetTypeCombo, &QComboBox::currentTextChanged, this, [this]()
	{
		updateEditorEnabledState();
		refreshEditorPreview();
	});
	updateEditorEnabledState();
}

void HighResMappingDialog::updateEditorFromCurrentMapping()
{
	hasCurrentMapping = false;
	if(currentGroup != nullptr
		&& currentMappingIndex < currentGroup->mappings.size())
	{
		const HighResUi::HighResMappingDefinition & definition =
			currentGroup->mappings[currentMappingIndex];
		hasCurrentMapping = true;
		if(!definition.sources.empty())
		{
			const HighResUi::HighResMappingSource & source =
				definition.sources.front();
			sourceEdit->setText(
				QString::fromStdString(source.resource.getName())
			);
			const int sourceTypeIndex = sourceTypeCombo->findData(
				static_cast<int>(source.resource.getType())
			);
			if(sourceTypeIndex >= 0)
				sourceTypeCombo->setCurrentIndex(sourceTypeIndex);
		}
		targetEdit->setText(QString::fromStdString(definition.target.getName()));
		const int targetTypeIndex = targetTypeCombo->findData(
			static_cast<int>(definition.target.getType())
		);
		if(targetTypeIndex >= 0)
			targetTypeCombo->setCurrentIndex(targetTypeIndex);

		QString algorithm = QString::fromStdString(
			definition.mapping.processing.algorithm
		);
		if(algorithm.isEmpty())
			algorithm = QStringLiteral("direct");
		if(algorithmCombo->findData(algorithm) < 0)
		{
			addAlgorithmItem(
				algorithmCombo,
				tr("Current: %1").arg(algorithmLabel(algorithm.toStdString())),
				algorithm
			);
		}
		algorithmCombo->setCurrentIndex(algorithmCombo->findData(algorithm));

		for(const HighResMvp::ManifestMappingOperation & operation :
			definition.mapping.operations)
		{
			if(operation.type == "cutout")
			{
				cutoutThreshold->setValue(operation.threshold);
				cutoutTolerance->setValue(operation.tolerance);
				break;
			}
		}
		editorSummary->setText(
			tr("%1, target %2:%3")
				.arg(
					currentGroup->title,
					QString::fromStdString(definition.target.getName())
				)
				.arg(definition.mapping.target.groupIndex.value_or(0))
				.arg(definition.mapping.target.frameIndex.value_or(currentMappingIndex))
		);
	}
	else
	{
		editorSummary->setText(
			initialSource
				? tr("Create a custom mapping from the selected file.")
				: tr("Select a mapping to edit it, or enter source and target resources.")
		);
	}
	updateEditorEnabledState();
	refreshEditorPreview();
}

void HighResMappingDialog::updateEditorEnabledState()
{
	const QString algorithm = algorithmCombo->currentData().toString();
	cutoutThreshold->setEnabled(algorithm == QStringLiteral("cutout"));
	cutoutTolerance->setEnabled(algorithm == QStringLiteral("cutout"));
	updateButton->setEnabled(hasCurrentMapping);
	removeButton->setEnabled(
		hasCurrentMapping
		&& currentGroup != nullptr
		&& currentGroup->id.startsWith(QStringLiteral("custom:"))
	);
	manualCutoutButton->setEnabled(
		static_cast<bool>(openManualCutout)
		&& !sourceEdit->text().trimmed().isEmpty()
	);
	reloadContourButton->setEnabled(
		algorithm == QStringLiteral("contour")
		&& !sourceEdit->text().trimmed().isEmpty()
	);
	addButton->setEnabled(
		!sourceEdit->text().trimmed().isEmpty()
		&& !targetEdit->text().trimmed().isEmpty()
	);
}

bool HighResMappingDialog::buildEditorDefinition(
	HighResUi::HighResMappingDefinition & definition,
	QString & error
) const
{
	const QString sourceName = sourceEdit->text().trimmed();
	const QString targetName = targetEdit->text().trimmed();
	const std::optional<EResType> sourceType =
		selectedResourceType(sourceTypeCombo);
	const std::optional<EResType> targetType =
		selectedResourceType(targetTypeCombo);
	if(sourceName.isEmpty() || targetName.isEmpty()
		|| !sourceType || !targetType)
	{
		error = tr("Source and target resource names and types are required.");
		return false;
	}

	const ResourcePath source(sourceName.toStdString(), *sourceType);
	const ResourcePath target(targetName.toStdString(), *targetType);
	const QString algorithm = algorithmCombo->currentData().toString();
	if(
		algorithm.startsWith(QStringLiteral("special."))
		|| algorithm == QStringLiteral("precomposed")
	)
	{
		if(!hasCurrentMapping || currentGroup == nullptr
			|| currentMappingIndex >= currentGroup->mappings.size())
		{
			error = tr("A specialized mapping must be selected before editing it.");
			return false;
		}
		definition = currentGroup->mappings[currentMappingIndex];
		definition.modified = true;
		return true;
	}

	size_t targetGroup = 0;
	size_t targetFrame = 0;
	size_t sourceGroup = 0;
	size_t sourceFrame = 0;
	if(hasCurrentMapping && currentGroup != nullptr
		&& currentMappingIndex < currentGroup->mappings.size())
	{
		const HighResUi::HighResMappingDefinition & current =
			currentGroup->mappings[currentMappingIndex];
		targetGroup = current.mapping.target.groupIndex.value_or(0);
		targetFrame = current.mapping.target.frameIndex.value_or(
			currentMappingIndex
		);
		const auto currentSource = std::find_if(
			current.sources.begin(),
			current.sources.end(),
			[&source, &sourceType](const HighResUi::HighResMappingSource & candidate)
			{
				return candidate.resource.getName() == source.getName()
					&& candidate.resource.getType() == *sourceType;
			}
		);
		if(currentSource != current.sources.end())
		{
			sourceGroup = currentSource->groupIndex.value_or(0);
			sourceFrame = currentSource->frameIndex.value_or(0);
		}
	}
	return buildGenericMapping(
		source,
		target,
		sourceGroup,
		sourceFrame,
		targetGroup,
		targetFrame,
		algorithm,
		cutoutThreshold->value(),
		cutoutTolerance->value(),
		definition,
		error
	);
}

void HighResMappingDialog::addCustomMapping()
{
	const QString sourceName = sourceEdit->text().trimmed();
	const QString targetName = targetEdit->text().trimmed();
	const std::optional<EResType> sourceType =
		selectedResourceType(sourceTypeCombo);
	const std::optional<EResType> targetType =
		selectedResourceType(targetTypeCombo);
	if(sourceName.isEmpty() || targetName.isEmpty()
		|| !sourceType || !targetType)
	{
		editorStatus->setText(
			tr("Source and target resource names and types are required.")
		);
		return;
	}

	const ResourcePath source(sourceName.toStdString(), *sourceType);
	const ResourcePath target(targetName.toStdString(), *targetType);
	HighResModGenerator::ResourceInfo sourceInfo;
	HighResModGenerator::ResourceInfo targetInfo;
	if(!HighResModGenerator::inspectResource(source, sourceInfo)
		|| !HighResModGenerator::inspectResource(target, targetInfo))
	{
		editorStatus->setText(
			tr("The source or target resource could not be inspected.")
		);
		return;
	}

	HighResUi::HighResMappingGroup group;
	group.id = QStringLiteral("custom:%1:%2")
				   .arg(
					   QString::fromStdString(source.getName()),
					   QString::fromStdString(target.getName())
				   );
	group.category = tr("User mappings");
	group.title = tr("Custom: %1 -> %2")
					  .arg(
						  QString::fromStdString(source.getName()),
						  QString::fromStdString(target.getName())
					  );
	group.source = QString::fromStdString(source.getName());
	group.target = QString::fromStdString(target.getName());
	group.status = tr("User-defined mapping");
	group.selectable = true;
	group.selected = true;
	const QString algorithm = algorithmCombo->currentData().toString();
	std::vector<HighResModGenerator::ResourceFrameReference> targetFrames;
	std::vector<HighResModGenerator::ResourceFrameReference> sourceFrames;
	if(!HighResModGenerator::resourceFrameReferences(target, targetFrames)
		|| targetFrames.empty())
	{
		editorStatus->setText(tr("Could not enumerate target animation frames."));
		return;
	}
	if(!HighResModGenerator::resourceFrameReferences(source, sourceFrames)
		|| sourceFrames.empty())
	{
		editorStatus->setText(tr("Could not enumerate source animation frames."));
		return;
	}
	for(size_t targetIndex = 0; targetIndex < targetFrames.size(); ++targetIndex)
	{
		const size_t sourceIndex = std::min(
			targetIndex,
			sourceFrames.size() - 1
		);
		const HighResModGenerator::ResourceFrameReference & targetFrame =
			targetFrames.at(targetIndex);
		const HighResModGenerator::ResourceFrameReference & sourceFrame =
			sourceFrames.at(sourceIndex);
		HighResUi::HighResMappingDefinition definition;
		QString error;
		if(!buildGenericMapping(
				source,
				target,
				sourceFrame.groupIndex,
				sourceFrame.frameIndex,
				targetFrame.groupIndex,
				targetFrame.frameIndex,
				algorithm,
				cutoutThreshold->value(),
				cutoutTolerance->value(),
				definition,
				error
			))
		{
			editorStatus->setText(error);
			return;
		}
		definition.groupId = group.id;
		definition.id = group.id + QStringLiteral(":%1:%2")
								  .arg(targetFrame.groupIndex)
								  .arg(targetFrame.frameIndex);
		definition.mapping.id = definition.id.toStdString();
		group.mappings.push_back(std::move(definition));
	}
	group.ruleCount = group.mappings.size();

	model.setGroup(group);

	QSet<QString> selected = selectedGroupIds();
	selected.insert(group.id);
	model.setSelectedGroupIds(selected);
	rebuildTree();
	selectGroup(group.id);
	editorStatus->setText(
		tr("Added %1 frame mapping(s).").arg(group.ruleCount)
	);
}

void HighResMappingDialog::updateCurrentMapping()
{
	if(!hasCurrentMapping || currentGroup == nullptr)
		return;
	HighResUi::HighResMappingDefinition definition;
	QString error;
	if(!buildEditorDefinition(definition, error))
	{
		editorStatus->setText(error);
		return;
	}
	const QString groupId = currentGroup->id;
	HighResUi::HighResMappingDefinition * target =
		model.findMapping(groupId, currentMappingIndex);
	if(target == nullptr)
		return;
	definition.groupId = target->groupId;
	definition.id = target->id;
	definition.mapping.id = target->mapping.id;
	definition.modified = true;
	*target = std::move(definition);

	QSet<QString> selected = selectedGroupIds();
	model.setSelectedGroupIds(selected);
	rebuildTree();
	selectGroup(groupId);
	editorStatus->setText(tr("Mapping updated."));
}

void HighResMappingDialog::removeCurrentMapping()
{
	if(!hasCurrentMapping || currentGroup == nullptr)
		return;
	const QString groupId = currentGroup->id;
	if(!model.removeMapping(groupId, currentMappingIndex))
		return;
	QSet<QString> selected = selectedGroupIds();
	selected.remove(groupId);
	model.setSelectedGroupIds(selected);
	rebuildTree();
	editorStatus->setText(tr("Mapping removed."));
}

void HighResMappingDialog::reloadSavedContour()
{
	refreshEditorPreview();
	editorStatus->setText(
		tr("Reloaded the saved manual contour configuration.")
	);
}

void HighResMappingDialog::refreshEditorPreview()
{
	HighResUi::HighResMappingDefinition definition;
	QString error;
	if(!buildEditorDefinition(definition, error))
	{
		editorStatus->setText(error);
		return;
	}
	preview->setMappingDefinition(
		definition,
		currentMappingIndex,
		currentGroup == nullptr
			? 1
			: std::max<size_t>(1, currentGroup->mappings.size())
	);
	editorStatus->setText(tr("Preview updated."));
	updateEditorEnabledState();
}

void HighResMappingDialog::openManualCutoutEditor()
{
	if(!openManualCutout)
		return;
	const std::optional<EResType> type = selectedResourceType(sourceTypeCombo);
	if(!type)
		return;
	openManualCutout(
		ResourcePath(sourceEdit->text().trimmed().toStdString(), *type)
	);
}

void HighResMappingDialog::selectGroup(const QString & groupId)
{
	for(int categoryIndex = 0; categoryIndex < tree->topLevelItemCount(); ++categoryIndex)
	{
		QTreeWidgetItem * category = tree->topLevelItem(categoryIndex);
		for(int groupIndex = 0; groupIndex < category->childCount(); ++groupIndex)
		{
			QTreeWidgetItem * item = category->child(groupIndex);
			if(item->data(0, GroupIdRole).toString() == groupId)
			{
				category->setExpanded(true);
				tree->setCurrentItem(item);
				return;
			}
		}
	}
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
	hasCurrentMapping = false;
	if(current == nullptr)
	{
		frameTree->clear();
		preview->setGroup(nullptr);
		updateEditorFromCurrentMapping();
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
		updateEditorFromCurrentMapping();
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
	{
		currentMappingIndex = index;
		hasCurrentMapping = true;
		preview->setMapping(currentGroup, index);
		updateEditorFromCurrentMapping();
	}
}
