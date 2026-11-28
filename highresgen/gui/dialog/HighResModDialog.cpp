/*
 * HighResModDialog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../generation/WorkerProcessController.h"
#include "../widgets/HighResWidgets.h"
#include "HighResModDialog.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"

#include "../../../client/filters/xBRZ/xbrz.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QAbstractItemModel>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPaintEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QUrl>
#include <QWheelEvent>

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

using namespace HighResUi;


HighResModDialog::HighResModDialog(QWidget * parent)
	: QDialog(parent)
	, generationController(new HighResGenerationController(this))
	, previewModel(new HighResPreviewModel())
	, resourceModel(new HighResResourceModel())
	, workerPathButton(new QToolButton(this))
	, scale2CheckBox(new QCheckBox(tr("X2"), this))
	, scale3CheckBox(new QCheckBox(tr("X3"), this))
	, scale4CheckBox(new QCheckBox(tr("X4"), this))
	, multithreadCheckBox(new QCheckBox(this))
	, faceRestorationCheckBox(new QCheckBox(this))
	, faceRestorationDeviceComboBox(new QComboBox(this))
	, saveTreeButton(new QPushButton(tr("Save tree"), this))
	, animationMappingButton(new QPushButton(tr("Animation frames"), this))
	, selectAllTreeButton(new QPushButton(tr("All"), this))
	, selectRecommendedTreeButton(new QPushButton(tr("Recommended"), this))
	, clearTreeSelectionButton(new QPushButton(tr("Clear"), this))
	, categoryTree(new SelectionTreeWidget(this))
	, resourceTable(new ResourceTableWidget(this))
	, searchEdit(new QLineEdit(this))
	, resourceTableHeader(new CheckableHeaderView(Qt::Horizontal, resourceTable))
	, resourceSplitter(new QSplitter(Qt::Horizontal, this))
	, previewPanel(nullptr)
	, previewScrollArea(new QScrollArea(this))
	, previewLabel(new PreviewLabel(tr("Select a resource to preview it."), this))
	, previewSelectionList(new QListWidget(this))
	, previewZoom(new QSpinBox(this))
	, previewOriginalButton(new QPushButton(tr("Original"), this))
	, previewOriginalScaledButton(new QPushButton(tr("x2"), this))
	, previewHdButton(new QPushButton(tr("AI"), this))
	, previewSplitButton(new QPushButton(tr("Split"), this))
	, previewSideBySideButton(new QPushButton(tr("Side by side"), this))
	, previewPlaybackControls(new PreviewPlaybackControls(this))
	, estimateLabel(new QLabel(tr("Estimated output: -"), this))
	, progressBar(new ProgressBar(this))
	, progressPercentLabel(new QLabel(QStringLiteral("..."), this))
	, startButton(new QPushButton(tr("Start"), this))
	, cancelButton(new QPushButton(tr("Cancel"), this))
	, diagnosticTabs(new QTabWidget(this))
	, logView(new QPlainTextEdit(this))
	, csvTable(new QTableWidget(this))
	, resourceInfoTimer(new QTimer(this))
	, previewTimer(new QTimer(this))
	, monitorTimer(new QTimer(this))
	, estimateTimer(new QTimer(this))
	, treeRefreshTimer(new QTimer(this))
	, searchTimer(new QTimer(this))
	, selectionPreviewTimer(new QTimer(this))
	, resourcePreviewTimer(new QTimer(this))
{
	const QString uiLogPath = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
								  .filePath(QStringLiteral("highres-generator-ui.log"));
	generationController->beginUiSession(uiLogPath);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::progressUpdated,
		this,
		&HighResModDialog::updateProgress
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::progressDetailsUpdated,
		this,
		&HighResModDialog::updateProgressDetails
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::resourceGenerated,
		this,
		&HighResModDialog::resourceGenerated
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::logMessage,
		logView,
		&QPlainTextEdit::appendPlainText
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::generationFinished,
		this,
		&HighResModDialog::generationFinished
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::generationFailed,
		this,
		&HighResModDialog::generationFailed
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::generationCanceled,
		this,
		&HighResModDialog::generationCanceled
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::processStopped,
		this,
		&HighResModDialog::updateStartButtonState
	);
	workerPathButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
	workerPathButton->setToolTip(tr("Select the high-resolution generator worker executable."));
	workerPathButton->setAccessibleName(tr("Worker executable"));
	connect(workerPathButton, &QToolButton::clicked, this, &HighResModDialog::chooseWorkerExecutable);

	setWindowTitle(tr("Generate HD Graphics Mod"));
	setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
	setSizeGripEnabled(true);
	setMinimumSize(1100, 650);
	resize(1280, 720);

	scale2CheckBox->setChecked(true);
	scale2CheckBox->setToolTip(tr("Generate x2 assets from native x4 inference."));
	scale3CheckBox->setToolTip(tr("Generate x3 assets from native x4 inference."));
	scale4CheckBox->setToolTip(tr("Generate native x4 assets."));
	multithreadCheckBox->setAccessibleName(tr("Second GPU instance"));
	multithreadCheckBox->setToolTip(
		tr("Use a second Real-ESRGAN GPU instance. CPU preprocessing and postprocessing use multiple workers in both modes.")
	);
	faceRestorationCheckBox->setAccessibleName(tr("Restore portrait faces"));
	faceRestorationCheckBox->setToolTip(tr("Apply GFPGAN restoration to large hero portraits."));
	faceRestorationCheckBox->setEnabled(false);
	faceRestorationDeviceComboBox->addItem(
		tr("Auto"),
		static_cast<int>(HighResModGenerator::EFaceRestorationDevice::AUTO)
	);
	faceRestorationDeviceComboBox->addItem(
		tr("GPU"),
		static_cast<int>(HighResModGenerator::EFaceRestorationDevice::GPU)
	);
	faceRestorationDeviceComboBox->addItem(
		tr("CPU"),
		static_cast<int>(HighResModGenerator::EFaceRestorationDevice::CPU)
	);
	faceRestorationDeviceComboBox->setCurrentIndex(0);
	faceRestorationDeviceComboBox->setAccessibleName(tr("Face restoration device"));
	faceRestorationDeviceComboBox->setToolTip(
		tr("Automatic uses the GPU when DirectML is available and otherwise falls back to the CPU.")
	);
	faceRestorationDeviceComboBox->setEnabled(false);
	saveTreeButton->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
	saveTreeButton->setToolTip(tr("Save the resource tree to %1").arg(resourceTreePath()));
	saveTreeButton->setEnabled(false);
	animationMappingButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogContentsView));
	animationMappingButton->setToolTip(
		tr("Scan adventure and battle animations, then edit their frame mappings in the default browser.")
	);
	selectAllTreeButton->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
	selectAllTreeButton->setToolTip(tr("Select every resource that has not been generated yet."));
	selectAllTreeButton->setEnabled(false);
	selectRecommendedTreeButton->setIcon(style()->standardIcon(QStyle::SP_DialogYesButton));
	selectRecommendedTreeButton->setToolTip(tr("Select resources that use a non-xBRZ upscale algorithm."));
	selectRecommendedTreeButton->setEnabled(false);
	clearTreeSelectionButton->setIcon(style()->standardIcon(QStyle::SP_DialogResetButton));
	clearTreeSelectionButton->setToolTip(tr("Clear the current resource selection."));
	clearTreeSelectionButton->setEnabled(false);

	estimateLabel->setWordWrap(false);
	estimateLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressPercentLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	progressPercentLabel->setMinimumWidth(44);
	categoryTree->setMinimumHeight(260);
	categoryTree->setMinimumWidth(180);
	categoryTree->setHeaderHidden(true);
	categoryTree->setTextElideMode(Qt::ElideNone);
	categoryTree->setSelectionMode(QAbstractItemView::SingleSelection);
	categoryTree->setToolTip(tr("Select a folder to browse its files. Drag categories onto another second-level folder, drag nodes to reorder them, or drag selected files onto a third-level category to move them. Right-click to add, rename, or delete nodes."));
	categoryTree->setContextMenuPolicy(Qt::CustomContextMenu);
	static_cast<SelectionTreeWidget *>(categoryTree)->setResourceDropHandlers(
		[this](QTreeWidgetItem * item)
		{
			return !selectionLocked && folderForItem(item) != nullptr;
		},
		[this](QTreeWidgetItem * item, const QStringList & resourceKeys)
		{
			treeResourcesDropped(item, resourceKeys);
		}
	);
	static_cast<SelectionTreeWidget *>(categoryTree)->setNodeDropHandler(
		[this](QTreeWidgetItem * source, QTreeWidgetItem * target, bool after)
		{
			return reorderResourceTreeItem(source, target, after);
		}
	);
	allResourcesRoot = new QTreeWidgetItem(categoryTree);
	allResourcesRoot->setText(0, tr("Loading resources..."));
	allResourcesRoot->setFlags(Qt::ItemIsEnabled);

	resourceTable->setColumnCount(8);
	resourceTable->setHorizontalHeader(resourceTableHeader);
	resourceTable->setHorizontalHeaderLabels(
		{QStringLiteral("[ ]"), tr("Done"), tr("Name"), tr("Dimensions"), tr("Frames"), tr("Size"), tr("Type"), tr("Reference")}
	);
	resourceTableHeader->setToggleHandler(
		[this](Qt::CheckState state)
		{
			setVisibleResourcesSelected(state == Qt::Checked);
		}
	);
	resourceTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
	resourceTable->horizontalHeader()->resizeSection(0, 32);
	resourceTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
	resourceTable->horizontalHeader()->resizeSection(1, 44);
	resourceTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
	resourceTable->horizontalHeader()->resizeSection(2, 360);
	for(int column = 3; column < resourceTable->columnCount(); ++column)
		resourceTable->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Interactive);
	resourceTable->horizontalHeader()->resizeSection(3, 105);
	resourceTable->horizontalHeader()->resizeSection(4, 60);
	resourceTable->horizontalHeader()->resizeSection(5, 85);
	resourceTable->horizontalHeader()->resizeSection(6, 55);
	resourceTable->horizontalHeader()->resizeSection(7, 360);
	resourceTable->horizontalHeader()->setStretchLastSection(false);
	resourceTable->verticalHeader()->setVisible(false);
	resourceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	resourceTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
	resourceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	resourceTable->setAlternatingRowColors(true);
	resourceTable->setShowGrid(false);
	resourceTable->setTextElideMode(Qt::ElideNone);
	resourceTable->setWordWrap(false);
	resourceTable->setContextMenuPolicy(Qt::CustomContextMenu);
	resourceTable->setMinimumWidth(320);
	resourceTable->setDragEnabled(true);
	resourceTable->setDragDropMode(QAbstractItemView::DragOnly);
	static_cast<ResourceTableWidget *>(resourceTable)->setMimeDataFactory(
		[this]() -> QMimeData *
		{
			QSet<int> rows;
			for(const QModelIndex & index : resourceTable->selectionModel()->selectedRows())
				rows.insert(index.row());

			QJsonArray keys;
			QStringList names;
			for(int row : rows)
			{
				if(row < 0 || row >= resourceModel->listedResources.size())
					continue;
				const ResourcePath & resource = resourceModel->listedResources.at(row);
				keys.push_back(resourceCacheKey(resource));
				names.push_back(QString::fromStdString(resource.getOriginalName()));
			}
			if(keys.isEmpty())
				return nullptr;

			auto * mimeData = new QMimeData();
			mimeData->setData(ResourceMimeType, QJsonDocument(keys).toJson(QJsonDocument::Compact));
			mimeData->setText(names.join(QLatin1Char('\n')));
			return mimeData;
		}
	);
	searchEdit->setClearButtonEnabled(true);
	searchEdit->setPlaceholderText(tr("Search file name..."));
	searchEdit->setAccessibleName(tr("Search file name"));
	searchEdit->setToolTip(tr("Matches resource names and paths. Press Enter to jump to the first result."));
	QPalette tablePalette = resourceTable->palette();
	for(const QPalette::ColorRole role : {QPalette::Highlight, QPalette::HighlightedText})
	{
		tablePalette.setColor(
			QPalette::Inactive,
			role,
			tablePalette.color(QPalette::Active, role)
		);
	}
	resourceTable->setPalette(tablePalette);
	resourceTable->setStyleSheet(QStringLiteral("QTableWidget { outline: 0; }"));
	resourceTable->setItemDelegate(new FocuslessItemDelegate(resourceTable));

	previewScrollArea->setWidget(previewLabel);
	previewScrollArea->setWidgetResizable(false);
	previewScrollArea->setAlignment(Qt::AlignCenter);
	previewScrollArea->setMinimumSize(260, 300);
	previewSelectionList->setViewMode(QListView::IconMode);
	previewSelectionList->setFlow(QListView::LeftToRight);
	previewSelectionList->setWrapping(true);
	previewSelectionList->setResizeMode(QListView::Adjust);
	previewSelectionList->setMovement(QListView::Static);
	previewSelectionList->setIconSize(QSize(64, 64));
	previewSelectionList->setGridSize(QSize(104, 104));
	previewSelectionList->setUniformItemSizes(true);
	previewSelectionList->setWordWrap(true);
	previewSelectionList->setSelectionMode(QAbstractItemView::SingleSelection);
	previewSelectionList->setMinimumSize(260, 300);
	previewLabel->setMinimumSize(200, 200);
	previewLabel->setAlignment(Qt::AlignCenter);
	previewLabel->setWordWrap(true);
	previewLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	previewLabel->setDoubleClickHandler([this]() { openPreviewWindow(); });
	previewZoom->setRange(20, 400);
	previewZoom->setSingleStep(10);
	previewZoom->setValue(100);
	previewZoom->setSuffix(QStringLiteral("%"));
	previewZoom->setAlignment(Qt::AlignRight);
	previewZoom->setFixedWidth(64);
	previewZoom->setToolTip(tr("Preview scale. Use the mouse wheel to zoom and drag to pan."));
	for(QPushButton * button : {previewOriginalButton, previewOriginalScaledButton, previewHdButton, previewSplitButton, previewSideBySideButton})
	{
		button->setCheckable(true);
		button->setAutoExclusive(true);
	}
	previewOriginalButton->setChecked(true);
	previewOriginalScaledButton->setToolTip(tr("Original frame scaled with xBRZ to the generated output size."));
	previewHdButton->setToolTip(tr("AI-generated Real-ESRGAN frame."));
	previewSplitButton->setToolTip(tr("Left half original, right half generated."));
	previewSideBySideButton->setToolTip(tr("Original and generated frames side by side."));
	previewOriginalScaledButton->setEnabled(false);
	previewHdButton->setEnabled(false);
	previewSplitButton->setEnabled(false);
	previewSideBySideButton->setEnabled(false);
	logView->setReadOnly(true);
	logView->setLineWrapMode(QPlainTextEdit::NoWrap);
	logView->setMaximumBlockCount(1000);
	QFont monospace = logView->font();
	monospace.setStyleHint(QFont::Monospace);
	monospace.setFamily(QStringLiteral("Consolas"));
	logView->setFont(monospace);
	csvTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	csvTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	csvTable->setAlternatingRowColors(true);
	csvTable->setTextElideMode(Qt::ElideNone);
	csvTable->setWordWrap(false);
	csvTable->verticalHeader()->setVisible(false);
	csvTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
	csvTable->horizontalHeader()->setDefaultSectionSize(140);
	diagnosticTabs->addTab(logView, tr("Log"));
	diagnosticTabs->addTab(csvTable, tr("CSV"));
	diagnosticTabs->setMinimumHeight(150);
	previewScrollArea->viewport()->installEventFilter(this);
	previewLabel->installEventFilter(this);
	resourceInfoTimer->setInterval(10);
	previewTimer->setInterval(previewPlaybackControls->intervalSpin->value());
	monitorTimer->setInterval(750);
	estimateTimer->setInterval(250);
	estimateTimer->setSingleShot(true);
	treeRefreshTimer->setInterval(200);
	treeRefreshTimer->setSingleShot(true);
	searchTimer->setInterval(150);
	searchTimer->setSingleShot(true);
	selectionPreviewTimer->setInterval(0);
	selectionPreviewTimer->setSingleShot(true);
	resourcePreviewTimer->setInterval(80);
	resourcePreviewTimer->setSingleShot(true);

	setStatusText(tr("Loading resource catalog..."));
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressPercentLabel->setText(QStringLiteral("0%"));
	categoryTree->setEnabled(false);
	searchEdit->setEnabled(false);
	startButton->setEnabled(false);

	QTimer::singleShot(50, this, [this]()
	{
	progressBar->setValue(5);
	setStatusText(tr("Loading resource catalog..."));
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	resourceModel->resourceCatalog = HighResModGenerator::categorizedResources(
		[this](int completed, int total)
		{
			const int percent = total > 0 ? 5 + completed * 65 / total : 5;
			progressBar->setValue(percent);
			setStatusText(tr("Loading resource catalog... %1/%2").arg(completed).arg(total));
			QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		}
	);
	std::map<HighResModGenerator::EResourceCategory, int> counts;
	int totalResources = 0;
	int imageResources = 0;
	int animationResources = 0;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		counts[category] = static_cast<int>(resources.size());
		totalResources += counts[category];
		for(const ResourcePath & resource : resources)
		{
			if(resource.getType() == EResType::ANIMATION)
				++animationResources;
			else
				++imageResources;
		}
	}
	logStartupInfo(
		QStringLiteral("catalog resources=%1 images=%2 animations=%3 categories=%4")
			.arg(totalResources)
			.arg(imageResources)
			.arg(animationResources)
			.arg(counts.size())
	);
	progressBar->setValue(72);
	setStatusText(tr("Preparing resource categories..."));
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	resourceModel->resourceTreeGroups.clear();
	const bool loadedTree = loadResourceTree();
	if(!loadedTree)
		buildFallbackResourceTree();
	regroupMainMenuResources();

	std::function<void(ResourceTreeFolder &)> sortNodeFiles;
	sortNodeFiles = [&sortNodeFiles](ResourceTreeFolder & node)
	{
		std::sort(
			node.files.begin(),
			node.files.end(),
			[](const ResourcePath & lhs, const ResourcePath & rhs)
			{
				return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
			}
		);
		for(ResourceTreeFolder & child : node.children)
			sortNodeFiles(child);
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(ResourceTreeFolder & folder : group.folders)
			sortNodeFiles(folder);
	}
	rebuildResourceTreeWidget();
	logStartupInfo(
		QStringLiteral("resource tree source=%1 groups=%2")
			.arg(loadedTree ? QStringLiteral("json") : QStringLiteral("default"))
			.arg(resourceModel->resourceTreeGroups.size())
	);
	progressBar->setValue(85);
	setStatusText(tr("Checking generated resources..."));
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	QTimer::singleShot(0, this, [this]()
	{
		resourceModel->treeReady = true;
		refreshGenerationStatus();
		categoryTree->setEnabled(true);
		saveTreeButton->setEnabled(true);
		searchEdit->setEnabled(true);
		progressBar->setValue(100);
		setStatusText(tr("Ready."));
		if(allResourcesRoot && allResourcesRoot->childCount() > 0 && allResourcesRoot->child(0)->childCount() > 0)
			categoryTree->setCurrentItem(allResourcesRoot->child(0)->child(0));
		setBusy(false);
		benchmarkPerformance();
	});
	});

	auto * categoryContainer = new QWidget(this);
	auto * categoryLayout = new QVBoxLayout(categoryContainer);
	categoryLayout->setContentsMargins(0, 0, 0, 0);
	categoryLayout->setSpacing(6);
	auto * categoryToolbar = new QHBoxLayout();
	categoryToolbar->setContentsMargins(0, 0, 0, 0);
	categoryToolbar->addWidget(saveTreeButton);
	categoryToolbar->addWidget(animationMappingButton);
	categoryToolbar->addWidget(selectAllTreeButton);
	categoryToolbar->addWidget(selectRecommendedTreeButton);
	categoryToolbar->addWidget(clearTreeSelectionButton);
	categoryToolbar->addStretch();
	categoryLayout->addLayout(categoryToolbar);
	categoryLayout->addWidget(categoryTree);

	previewPanel = new PreviewPanel(
		this,
		previewScrollArea,
		previewLabel,
		previewSelectionList,
		previewZoom,
		previewOriginalButton,
		previewOriginalScaledButton,
		previewHdButton,
		previewSplitButton,
		previewSideBySideButton,
		previewPlaybackControls
	);

	categoryContainer->setMinimumWidth(180);
	previewPanel->setMinimumWidth(320);
	auto * resourceContainer = new QWidget(this);
	auto * resourceLayout = new QVBoxLayout(resourceContainer);
	resourceLayout->setContentsMargins(0, 0, 0, 0);
	resourceLayout->setSpacing(6);
	resourceLayout->addWidget(searchEdit);
	resourceLayout->addWidget(resourceTable, 1);
	resourceContainer->setMinimumWidth(320);
	resourceSplitter->setChildrenCollapsible(false);
	resourceSplitter->setHandleWidth(6);
	resourceSplitter->addWidget(categoryContainer);
	resourceSplitter->addWidget(resourceContainer);
	resourceSplitter->addWidget(previewPanel);
	resourceSplitter->setStretchFactor(0, 0);
	resourceSplitter->setStretchFactor(1, 0);
	resourceSplitter->setStretchFactor(2, 1);
	resourceSplitter->setSizes({280, 520, 480});

	auto * scaleLayout = new QHBoxLayout();
	scaleLayout->setContentsMargins(0, 0, 0, 0);
	scaleLayout->addWidget(scale2CheckBox);
	scaleLayout->addWidget(scale3CheckBox);
	scaleLayout->addWidget(scale4CheckBox);

	auto * actionRow = new QHBoxLayout();
	actionRow->setContentsMargins(0, 0, 0, 0);
	actionRow->addWidget(estimateLabel, 1);
	actionRow->addWidget(new QLabel(tr("Output scales"), this));
	actionRow->addLayout(scaleLayout);
	auto * scaleSeparator = new QFrame(this);
	scaleSeparator->setFrameShape(QFrame::VLine);
	scaleSeparator->setFrameShadow(QFrame::Sunken);
	actionRow->addWidget(scaleSeparator);
	actionRow->addWidget(new QLabel(tr("Second GPU instance"), this));
	actionRow->addWidget(multithreadCheckBox);
	auto * faceSeparator = new QFrame(this);
	faceSeparator->setFrameShape(QFrame::VLine);
	faceSeparator->setFrameShadow(QFrame::Sunken);
	actionRow->addWidget(faceSeparator);
	actionRow->addWidget(new QLabel(tr("Portrait faces"), this));
	actionRow->addWidget(faceRestorationCheckBox);
	actionRow->addWidget(new QLabel(tr("Face device"), this));
	actionRow->addWidget(faceRestorationDeviceComboBox);
	auto * actionSeparator = new QFrame(this);
	actionSeparator->setFrameShape(QFrame::VLine);
	actionSeparator->setFrameShadow(QFrame::Sunken);
	actionRow->addWidget(actionSeparator);
	actionRow->addWidget(workerPathButton);
	actionRow->addWidget(startButton);
	actionRow->addWidget(cancelButton);

	auto * lowerPanel = new QWidget(this);
	lowerPanel->setMinimumHeight(180);
	auto * lowerLayout = new QVBoxLayout(lowerPanel);
	lowerLayout->setContentsMargins(0, 0, 0, 0);
	lowerLayout->setSpacing(6);
	lowerLayout->addLayout(actionRow);
	lowerLayout->addWidget(diagnosticTabs, 1);

	auto * mainSplitter = new QSplitter(Qt::Vertical, this);
	mainSplitter->setChildrenCollapsible(false);
	mainSplitter->setHandleWidth(6);
	mainSplitter->addWidget(resourceSplitter);
	mainSplitter->addWidget(lowerPanel);
	mainSplitter->setStretchFactor(0, 3);
	mainSplitter->setStretchFactor(1, 2);
	mainSplitter->setSizes({430, 250});

	auto * layout = new QVBoxLayout(this);
	layout->addWidget(mainSplitter, 1);
	auto * progressLayout = new QHBoxLayout();
	progressLayout->setContentsMargins(0, 0, 0, 0);
	progressLayout->setSpacing(6);
	progressLayout->addWidget(progressBar, 1);
	progressLayout->addWidget(progressPercentLabel);
	layout->addLayout(progressLayout);

	generationController->state.realEsrganPath = defaultBackendPath();
	generationController->workerProcess->setExecutablePath(WorkerProcessController::discoverExecutable());
	generationController->state.workerExecutablePath = generationController->workerProcess->executablePath();
	workerPathButton->setToolTip(
		generationController->state.workerExecutablePath.isEmpty()
			? tr("Select the high-resolution generator worker executable.")
			: tr("Worker executable: %1").arg(generationController->state.workerExecutablePath)
	);
	const QString faceRestorationModelPath = GFPGANFaceRestorer::findModelPath(generationController->state.realEsrganPath);
	generationController->state.faceRestorationAvailable = GFPGANFaceRestorer::isSupported() && !faceRestorationModelPath.isEmpty();
	faceRestorationCheckBox->setEnabled(generationController->state.faceRestorationAvailable);
	faceRestorationDeviceComboBox->setEnabled(generationController->state.faceRestorationAvailable);
	if(generationController->state.faceRestorationAvailable)
	{
		faceRestorationCheckBox->setToolTip(
			tr("Apply %1 to large hero portraits.")
				.arg(GFPGANFaceRestorer::modelDisplayName(faceRestorationModelPath))
		);
	}
	else
	{
		faceRestorationCheckBox->setToolTip(GFPGANFaceRestorer::isSupported()
			? tr("Place GFPGANv1.4.onnx in highres/gfpgan/models to enable portrait face restoration.")
			: tr("Portrait face restoration is not available in this build."));
	}
	const QString sessionTimestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
	const QDir generatedMod(HighResModGenerator::generatedModPath(HighResModGenerator::EAlgorithm::REALESRGAN));
	generationController->state.sessionLogPath = generatedMod.filePath(QStringLiteral("generation-%1.log").arg(sessionTimestamp));
	generationController->state.sessionCsvPath = generatedMod.filePath(QStringLiteral("generation-%1.csv").arg(sessionTimestamp));
	QStringList initialScaleLabels;
	for(int scale : selectedScales())
		initialScaleLabels.push_back(QStringLiteral("x%1").arg(scale));
	logStartupInfo(
		QStringLiteral("algorithm=realesrgan backend=%1 scales=%2")
			.arg(generationController->state.realEsrganPath, initialScaleLabels.join(QLatin1Char(',')))
	);
	if(generationController->state.faceRestorationAvailable)
	{
		logStartupInfo(
			QStringLiteral("face-restoration model=%1 device=%2")
				.arg(faceRestorationModelPath, HighResModGenerator::faceRestorationDeviceName(selectedFaceRestorationDevice()))
		);
	}
	connect(scale2CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(scale3CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(scale4CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(multithreadCheckBox, &QCheckBox::toggled, this, &HighResModDialog::multithreadingToggled);
	connect(categoryTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem * item, int) { categoryItemChanged(item); });
	connect(categoryTree, &QTreeWidget::currentItemChanged, this, &HighResModDialog::categorySelected);
	connect(categoryTree, &QTreeWidget::customContextMenuRequested, this, &HighResModDialog::showResourceTreeContextMenu);
	connect(saveTreeButton, &QPushButton::clicked, this, &HighResModDialog::saveResourceTree);
	connect(animationMappingButton, &QPushButton::clicked, this, &HighResModDialog::openAnimationMappingEditor);
	connect(selectAllTreeButton, &QPushButton::clicked, this, &HighResModDialog::selectAllTreeResources);
	connect(selectRecommendedTreeButton, &QPushButton::clicked, this, &HighResModDialog::selectRecommendedTreeResources);
	connect(clearTreeSelectionButton, &QPushButton::clicked, this, &HighResModDialog::clearTreeSelection);
	connect(searchEdit, &QLineEdit::textChanged, this, &HighResModDialog::resourceSearchTextChanged);
	connect(searchTimer, &QTimer::timeout, this, &HighResModDialog::applyResourceSearch);
	connect(
		searchEdit,
		&QLineEdit::returnPressed,
		this,
		[this]()
		{
			searchTimer->stop();
			applyResourceSearch();
			if(resourceTable->currentRow() >= 0)
				resourceTable->setFocus();
		}
	);
	auto * searchShortcut = new QShortcut(QKeySequence::Find, this);
	connect(
		searchShortcut,
		&QShortcut::activated,
		this,
		[this]()
		{
			searchEdit->setFocus();
			searchEdit->selectAll();
		}
	);
	connect(resourceInfoTimer, &QTimer::timeout, this, &HighResModDialog::loadNextResourceInfo);
	connect(resourceTable, &QTableWidget::itemSelectionChanged, this, &HighResModDialog::resourceSelectionChanged);
	connect(selectionPreviewTimer, &QTimer::timeout, this, &HighResModDialog::loadNextSelectionPreview);
	connect(
		resourcePreviewTimer,
		&QTimer::timeout,
		this,
		[this]()
		{
			clearSelectionPreview();
			resourceSelected(resourceTable->currentRow(), 2);
		}
	);
	connect(
		previewSelectionList,
		&QListWidget::itemDoubleClicked,
		this,
		[this](QListWidgetItem * item)
		{
			if(!item)
				return;
			const int row = item->data(ResourceRowRole).toInt();
			if(row < 0 || row >= resourceTable->rowCount())
				return;
			resourceTable->clearSelection();
			resourceTable->selectRow(row);
		}
	);
	connect(
		resourceTable,
		&QTableWidget::customContextMenuRequested,
		this,
		[this](const QPoint & position)
		{
			const QModelIndex index = resourceTable->indexAt(position);
			if(!index.isValid())
				return;
			if(!resourceTable->selectionModel()->isSelected(index))
			{
				resourceTable->clearSelection();
				resourceTable->selectRow(index.row());
			}
			resourceTable->setCurrentCell(index.row(), 2, QItemSelectionModel::NoUpdate);
			QMenu menu(this);
			QAction * generateAction = menu.addAction(tr("Generate HD images"));
			QAction * openGeneratedAction = menu.addAction(tr("Open directory"));
			QAction * deleteAction = menu.addAction(tr("Delete HD images"));

			bool anyUngenerated = false;
			bool anyGenerated = false;
			for(const ResourcePath & resource : selectedTableResources())
			{
				anyUngenerated = anyUngenerated || !resourceModel->generatedResourceKeys.contains(resourceCacheKey(resource));
				anyGenerated = anyGenerated || generatedScaleMaskForResource(resource) != 0;
			}
			generateAction->setEnabled(anyUngenerated);
			deleteAction->setEnabled(anyGenerated);
			QString generatedImagePath;
			if(index.row() >= 0 && index.row() < resourceModel->listedResources.size())
			{
				const std::vector<int> scales(
					HighResModGenerator::supportedScales.begin(),
					HighResModGenerator::supportedScales.end()
				);
				generatedImagePath = HighResModGenerator::generatedResourceInfo(
					resourceModel->listedResources.at(index.row()),
					selectedAlgorithm(),
					scales
				).previewPath;
			}
			openGeneratedAction->setEnabled(!generatedImagePath.isEmpty());
			menu.addSeparator();
			QAction * copyAction = menu.addAction(tr("Copy path"));
			QAction * selected = menu.exec(resourceTable->viewport()->mapToGlobal(position));
			if(selected == generateAction)
				generateSelectedTableResources();
			else if(selected == openGeneratedAction)
				revealInFileBrowser(generatedImagePath);
			else if(selected == deleteAction)
				deleteSelectedTableResources();
			else if(selected == copyAction)
				copySelectedResourcePath();
		}
	);
	auto * copyShortcut = new QShortcut(QKeySequence::Copy, resourceTable);
	connect(copyShortcut, &QShortcut::activated, this, &HighResModDialog::copySelectedResourcePath);
	connect(
		resourceTable,
		&QTableWidget::itemChanged,
		this,
		[this](QTableWidgetItem * item)
		{
			if(!item || item->column() != 0)
				return;
			const int row = item->row();
			if(row < resourceModel->listedResources.size())
			{
				const QString key = resourceCacheKey(resourceModel->listedResources.at(row));
				if(selectionLocked || resourceModel->generationExcludedResourceKeys.contains(key))
				{
					const QSignalBlocker blocker(resourceTable);
					item->setCheckState(
						!resourceModel->generationExcludedResourceKeys.contains(key) && resourceModel->selectedResourceKeys.contains(key)
							? Qt::Checked
							: Qt::Unchecked
					);
					resourceModel->selectedResourceKeys.remove(key);
					return;
				}
				if(item->checkState() == Qt::Checked)
					resourceModel->selectedResourceKeys.insert(key);
				else
					resourceModel->selectedResourceKeys.remove(key);
			}
			updateStartButtonState();
			updateTreeSelectionStates();
			updateResourceTableHeaderState();
		}
	);
	connect(previewTimer, &QTimer::timeout, this, &HighResModDialog::showPreviewFrame);
	connect(
		previewPlaybackControls->previousFrameButton,
		&QToolButton::clicked,
		this,
		[this]()
		{
			stepPreviewFrame(-1);
		}
	);
	connect(
		previewPlaybackControls->playPauseButton,
		&QToolButton::clicked,
		this,
		[this]()
		{
			setPreviewPlaying(!previewTimer->isActive());
		}
	);
	connect(
		previewPlaybackControls->nextFrameButton,
		&QToolButton::clicked,
		this,
		[this]()
		{
			stepPreviewFrame(1);
		}
	);
	connect(
		previewPlaybackControls->stopButton,
		&QToolButton::clicked,
		this,
		[this]()
		{
			setPreviewPlaying(false);
			setPreviewFrame(0);
		}
	);
	connect(
		previewPlaybackControls->frameSpin,
		QOverload<int>::of(&QSpinBox::valueChanged),
		this,
		[this](int frame)
		{
			setPreviewFrame(frame - 1);
		}
	);
	connect(
		previewPlaybackControls->intervalSpin,
		QOverload<int>::of(&QSpinBox::valueChanged),
		this,
		[this](int interval)
		{
			previewTimer->setInterval(interval);
		}
	);
	connect(
		previewZoom,
		QOverload<int>::of(&QSpinBox::valueChanged),
		this,
		[this](int)
		{
			renderPreviewFrame(false);
			centerPreviewView();
		}
	);
	connect(
		previewOriginalButton,
		&QPushButton::clicked,
		this,
		[this]()
		{
			setPreviewMode(static_cast<int>(EPreviewMode::ORIGINAL));
		}
	);
	connect(
		previewOriginalScaledButton,
		&QPushButton::clicked,
		this,
		[this]()
		{
			setPreviewMode(static_cast<int>(EPreviewMode::ORIGINAL_SCALED));
		}
	);
	connect(
		previewHdButton,
		&QPushButton::clicked,
		this,
		[this]()
		{
			setPreviewMode(static_cast<int>(EPreviewMode::HD));
		}
	);
	connect(
		previewSplitButton,
		&QPushButton::clicked,
		this,
		[this]()
		{
			setPreviewMode(static_cast<int>(EPreviewMode::SPLIT));
		}
	);
	connect(
		previewSideBySideButton,
		&QPushButton::clicked,
		this,
		[this]()
		{
			setPreviewMode(static_cast<int>(EPreviewMode::SIDE_BY_SIDE));
		}
	);
	connect(monitorTimer, &QTimer::timeout, this, &HighResModDialog::refreshDiagnostics);
	connect(monitorTimer, &QTimer::timeout, this, &HighResModDialog::updateElapsedTime);
	connect(estimateTimer, &QTimer::timeout, this, &HighResModDialog::updateEstimate);
	connect(treeRefreshTimer, &QTimer::timeout, this, &HighResModDialog::refreshGenerationStatus);
	const auto updatePercentLabel = [this]()
	{
		progressPercentLabel->setText(
			progressBar->maximum() > progressBar->minimum()
				? QStringLiteral("%1%").arg(progressBar->value())
				: QStringLiteral("...")
		);
	};
	connect(progressBar, &QProgressBar::valueChanged, this, [updatePercentLabel](int) { updatePercentLabel(); });
	updatePercentLabel();
	connect(startButton, &QPushButton::clicked, this, &HighResModDialog::startGeneration);
	connect(cancelButton, &QPushButton::clicked, this, &HighResModDialog::cancelGeneration);
	connect(generationController->generator, &HighResModGenerator::progress, this, &HighResModDialog::updateProgress);
	connect(generationController->generator, &HighResModGenerator::progressDetails, this, &HighResModDialog::updateProgressDetails);
	connect(generationController->generator, &HighResModGenerator::resourceGenerated, this, &HighResModDialog::resourceGenerated);
	connect(
		generationController->generator,
		&HighResModGenerator::benchmarkFinished,
		this,
		[this](double gpuSpeed, double ioSpeed, double cpuSpeed, bool cpuFallback, const QString & backendName)
		{
			generationController->state.benchmarkRunning = false;
			generationController->state.benchmarkSucceeded = true;
			generationController->state.benchmarkFailed = false;
			generationController->state.cpuBackendActive = cpuFallback;
			multithreadCheckBox->setEnabled(true);
			multithreadCheckBox->setToolTip(
				cpuFallback ? tr("2 Real-ESRGAN CPU instances and up to 4 workers in each CPU pipeline stage.")
							: tr("2 Real-ESRGAN instances and up to 4 workers in each CPU pipeline stage.")
			);
			setStatusText(
				cpuFallback ? tr("Benchmark complete: CPU fallback (%1), inference %2x GPU reference, I/O speed %3x")
								  .arg(backendName)
								  .arg(QString::number(gpuSpeed, 'f', 2))
								  .arg(QString::number(ioSpeed, 'f', 2))
							: tr("Benchmark complete: GPU %1, inference speed %2x, I/O speed %3x, CPU speed %4x")
								  .arg(backendName)
								  .arg(QString::number(gpuSpeed, 'f', 2))
								  .arg(QString::number(ioSpeed, 'f', 2))
								  .arg(QString::number(cpuSpeed, 'f', 2))
			);
			updateStartButtonState();
		}
	);
	connect(
		generationController->generator,
		&HighResModGenerator::benchmarkFailed,
		this,
		[this](const QString &)
		{
			generationController->state.benchmarkRunning = false;
			generationController->state.benchmarkSucceeded = false;
			generationController->state.benchmarkFailed = true;
			setStatusText(tr("Performance benchmark failed; using reference timing."));
			updateStartButtonState();
		}
	);
	connect(
		generationController->generator,
		&HighResModGenerator::multithreadingPreparationChanged,
		this,
		[this](bool ready, const QString & error)
		{
			if(!multithreadCheckBox->isChecked())
			{
				generationController->state.multithreadingReady = false;
				return;
			}
			generationController->state.multithreadingReady = ready;
			if(ready)
			{
				setStatusText(
					generationController->state.cpuBackendActive ? tr("Pipeline ready: 2 CPU instances and up to 4 workers in each CPU stage.")
									 : tr("Pipeline ready: 2 instances and up to 4 workers in each CPU stage.")
				);
				updateEstimateLabel();
				if(generationController->state.startPendingForMultithreading)
				{
					generationController->state.startPendingForMultithreading = false;
					updateStartButtonState();
					QTimer::singleShot(0, this, &HighResModDialog::startGeneration);
				}
				return;
			}
			if(error.isEmpty())
			{
				setStatusText(tr("Preparing the second Real-ESRGAN instance..."));
				return;
			}

			generationController->state.startPendingForMultithreading = false;
			const QSignalBlocker blocker(multithreadCheckBox);
			multithreadCheckBox->setChecked(false);
			updateStartButtonState();
			QMessageBox::critical(this, tr("Multithreading unavailable"), error);
		}
	);
	connect(
		generationController->generator,
		&HighResModGenerator::calibrationUpdated,
		this,
		[this](double, double, double)
		{
			if(generationController->state.benchmarkSucceeded)
				scheduleEstimate();
		}
	);
	connect(generationController->generator, &HighResModGenerator::modInstalled, this, &HighResModDialog::generationFinished);
	connect(generationController->generator, &HighResModGenerator::failed, this, &HighResModDialog::generationFailed);
	connect(generationController->generator, &HighResModGenerator::canceled, this, &HighResModDialog::generationCanceled);

	setBusy(false);
	monitorTimer->start();
	refreshDiagnostics();
}


HighResModDialog::~HighResModDialog()
{
	generationController->shutdown(
		this,
		selectionLocked || generationController->state.startPendingForMultithreading
	);
}


void HighResModDialog::closeEvent(QCloseEvent * event)
{
	resourceInfoTimer->stop();
	previewTimer->stop();
	if(selectionLocked)
		cancelGeneration();
	QDialog::closeEvent(event);
}
