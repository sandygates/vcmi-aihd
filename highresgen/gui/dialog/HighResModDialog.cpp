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
#include "../common/HighResLocalization.h"
#include "../generation/HighResPerformanceSampler.h"
#include "../generation/WorkerProcessController.h"
#include "../logging/HighResGuiLogTarget.h"
#include "../mappings/HighResMappingModel.h"
#include "../modding/HighResModCatalog.h"
#include "../schemes/HighResSchemeDialog.h"
#include "../schemes/HighResSchemeManager.h"
#include "../widgets/HighResWidgets.h"
#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/GameLibrary.h"
#include "../../../lib/logging/CLogger.h"
#include "HighResModDialog.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"
#include "../../core/editors/cutout-boundary/CutoutBoundaryEditorServer.h"
#include "../../core/editors/def-pairing/DefPairingEditorServer.h"
#include "../../core/web/HighResContourEditorModule.h"
#include "../../core/web/HighResGuiEditorServer.h"
#include "../../core/web/HighResWebServer.h"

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
#include <QFileInfo>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QKeySequence>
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
#include <QScreen>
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
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QUrl>
#include <QWheelEvent>
#include <QWindow>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

using namespace HighResUi;


HighResModDialog::HighResModDialog(
	QWidget * parent,
	bool startInAdvancedMode
)
	: QDialog(parent)
	, generationController(new HighResGenerationController(this))
	, previewModel(new HighResPreviewModel())
	, resourceModel(new HighResResourceModel())
	, mappingModel(new HighResMappingModel())
	, schemeManager(new HighResSchemeManager(this))
	, sourceLabel(new QLabel(tr("Target"), this))
	, configLabel(new QLabel(tr("HD Plan"), this))
	, outputScalesLabel(new QLabel(tr("Output scales"), this))
	, hintLabel(new QLabel(
		  tr("Configure generation scope below; file editing and preview are available in Web Editor."),
		  this
	  ))
	, logLevelLabel(nullptr)
	, sourceControlsLayout(new QGridLayout())
	, generationControlsWidget(new QWidget(this))
	, sourceModCombo(new QComboBox(this))
	, sourceConfigCombo(new QComboBox(this))
	, languageCombo(new QComboBox(this))
	, schemesPanel(nullptr)
	, scale2CheckBox(new QCheckBox(tr("X2"), this))
	, scale3CheckBox(new QCheckBox(tr("X3"), this))
	, scale4CheckBox(new QCheckBox(tr("X4"), this))
	, outputScaleInfoButton(new QToolButton(this))
	, generationScopePanel(nullptr)
	, categoryTreeEnabledCheckBox(new QCheckBox(tr("Category tree"), this))
	, mappingEnabledCheckBox(new QCheckBox(tr("Mappings"), this))
	, postProcessingEnabledCheckBox(new QCheckBox(tr("Post-processing"), this))
	, categoryScopeSummaryLabel(new QLabel(this))
	, mappingScopeSummaryLabel(new QLabel(this))
	, postProcessingScopeSummaryLabel(new QLabel(this))
	, mappingScopeTree(new QTreeWidget(this))
	, postProcessingScopeTree(new QTreeWidget(this))
	, saveTreeButton(new QPushButton(tr("Save tree"), this))
	, advancedButton(new QPushButton(tr("Edit Config"), this))
	, fullscreenButton(new QPushButton(tr("Full Screen"), this))
	, advancedToggleButton(new QPushButton(tr("Advanced"), this))
	, advancedPanel(new QWidget(this))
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
	, startButton(new QPushButton(tr("Generate"), this))
	, cancelButton(new QPushButton(tr("Cancel"), this))
	, diagnosticTabs(new QTabWidget(this))
	, logPanel(nullptr)
	, performanceChart(nullptr)
	, logLevelCombo(new QComboBox(this))
	, logView(new QPlainTextEdit(this))
	, pipelineLogPanel(nullptr)
	, pipelineLogView(new QPlainTextEdit(this))
	, speedStatsTable(new QTableWidget(this))
	, httpAccessTable(new QTableWidget(this))
	, csvTable(new QTableWidget(this))
	, resourceInfoTimer(new QTimer(this))
	, previewTimer(new QTimer(this))
	, monitorTimer(new QTimer(this))
	, estimateTimer(new QTimer(this))
	, treeRefreshTimer(new QTimer(this))
	, searchTimer(new QTimer(this))
	, selectionPreviewTimer(new QTimer(this))
	, resourcePreviewTimer(new QTimer(this))
	, uiLogFlushTimer(new QTimer(this))
	, progressUiFlushTimer(new QTimer(this))
{
	QElapsedTimer constructionTimer;
	constructionTimer.start();
	logGlobal->debug("Qt GUI main window construction started");
	generationController->beginUiSession(HighResUi::coreLogPath());
	asyncTasksPool.setMaxThreadCount(2);
	uiLogFlushTimer->setInterval(120);
	uiLogFlushTimer->setSingleShot(true);
	connect(uiLogFlushTimer, &QTimer::timeout, this, &HighResModDialog::flushUiLogs);
	progressUiFlushTimer->setInterval(100);
	progressUiFlushTimer->setSingleShot(true);
	connect(progressUiFlushTimer, &QTimer::timeout, this, &HighResModDialog::flushProgressUi);
	auto guiLogTarget = std::make_unique<HighResGuiLogTarget>();
	guiLogTargetPtr = guiLogTarget.get();
	connect(
		guiLogTargetPtr,
		&HighResGuiLogTarget::entriesAvailable,
		this,
		[this]()
		{
			if(!uiLogFlushTimer->isActive())
				uiLogFlushTimer->start();
		},
		Qt::QueuedConnection
	);
	CLogger::getGlobalLogger()->addTarget(std::move(guiLogTarget));
	logGlobal->info("Qt GUI Log tab started");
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
		&WorkerProcessController::resourceProgressUpdated,
		this,
		[this](int completed, int total)
		{
			generationController->state.currentResourceCompleted =
				std::max(0, completed);
			generationController->state.currentResourceTotal =
				std::max(0, total);
			scheduleProgressUiFlush();
		}
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::resourceGenerated,
		this,
		&HighResModDialog::resourceGenerated
	);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::resourcePackGenerated,
		this,
		&HighResModDialog::resourcePackGenerated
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
	setWindowTitle(tr("AI HD Tool (Generate HD Mod)"));
	setWindowFlags(
		(windowFlags() & ~Qt::WindowContextHelpButtonHint)
		| Qt::WindowMinMaxButtonsHint
		| Qt::WindowCloseButtonHint
	);
	setSizeGripEnabled(false);

	sourceModCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	sourceModCombo->setMinimumContentsLength(18);
	sourceConfigCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	sourceConfigCombo->setMinimumContentsLength(24);

	recommendedOutputScale = recommendedOutputScaleForDisplay(screen());
	scale2CheckBox->setChecked(recommendedOutputScale.scale == 2);
	scale3CheckBox->setChecked(recommendedOutputScale.scale == 3);
	scale4CheckBox->setChecked(recommendedOutputScale.scale == 4);
	outputScaleInfoButton->setIcon(
		style()->standardIcon(QStyle::SP_MessageBoxInformation)
	);
	outputScaleInfoButton->setIconSize(QSize(16, 16));
	outputScaleInfoButton->setFixedSize(22, 22);
	outputScaleInfoButton->setAutoRaise(true);
	outputScaleInfoButton->setFocusPolicy(Qt::NoFocus);
	outputScaleInfoButton->setCursor(Qt::PointingHandCursor);
	connect(
		outputScaleInfoButton,
		&QToolButton::clicked,
		this,
		[this]()
		{
			QToolTip::showText(
				outputScaleInfoButton->mapToGlobal(
					QPoint(0, outputScaleInfoButton->height())
				),
				outputScaleInfoButton->toolTip(),
				outputScaleInfoButton
			);
		}
	);
	updateOutputScaleRecommendationTooltip();
	if(recommendedOutputScale.physicalResolution.isValid())
	{
		logGlobal->info(
			"Auto-selected HD output scale: X%d (display=%dx%d vcmi_scaling=%d%% from_filter=%d)",
			recommendedOutputScale.scale,
			recommendedOutputScale.physicalResolution.width(),
			recommendedOutputScale.physicalResolution.height(),
			recommendedOutputScale.vcmiScalingPercent,
			recommendedOutputScale.fromVcmiFilterSetting ? 1 : 0
		);
	}
	scale2CheckBox->setToolTip(tr("Generate x2 assets from native x4 inference."));
	scale3CheckBox->setToolTip(tr("Generate x3 assets from native x4 inference."));
	scale4CheckBox->setToolTip(tr("Generate native x4 assets."));
	startButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
	cancelButton->setIcon(style()->standardIcon(QStyle::SP_BrowserStop));
	saveTreeButton->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
	saveTreeButton->setToolTip(tr("Save the resource tree to %1").arg(resourceTreePath()));
	saveTreeButton->setEnabled(false);
	advancedButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogDetailedView));
	advancedButton->setToolTip(tr("Open the HTML resource tree, selection, and preview."));
	advancedButton->setEnabled(false);
	connect(advancedButton, &QPushButton::clicked, this, &HighResModDialog::openAdvancedGui);
	fullscreenButton->setCheckable(true);
	fullscreenButton->setChecked(false);
	connect(
		fullscreenButton,
		&QPushButton::toggled,
		this,
		&HighResModDialog::setFullScreenMode
	);
	updateFullscreenButtonState();
	auto * fullscreenShortcut = new QShortcut(QKeySequence(Qt::Key_F11), this);
	connect(
		fullscreenShortcut,
		&QShortcut::activated,
		this,
		[this]()
		{
			if(advancedMode)
				setFullScreenMode(!isFullScreen());
		}
	);
	advancedToggleButton->setCheckable(true);
	advancedToggleButton->setChecked(false);
	advancedToggleButton->setIcon(style()->standardIcon(QStyle::SP_ArrowDown));
	advancedToggleButton->setToolTip(
		tr("Show or hide advanced options, generation scope, performance charts, and logs.")
	);
	connect(
		advancedToggleButton,
		&QPushButton::toggled,
		this,
		&HighResModDialog::setAdvancedPanelVisible
	);
	sourceConfigCombo->setToolTip(
		tr("Select the HD plan directory under config/aihd for this target.")
	);
	connect(
		sourceConfigCombo,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		&HighResModDialog::sourceConfigChanged
	);
	connect(
		schemeManager.get(),
		&HighResSchemeManager::schemesChanged,
		this,
		&HighResModDialog::refreshSchemePresentation
	);
	connect(
		schemeManager.get(),
		&HighResSchemeManager::modelDirectoryChanged,
		this,
		[this](const QString & path)
		{
			logGlobal->info("HD model storage changed: %s", path.toStdString());
			refreshSchemePresentation();
		}
	);
	connect(
		schemeManager.get(),
		&HighResSchemeManager::downloadFinished,
		this,
		[this](const QString & id)
		{
			const auto * scheme = schemeManager->schemeById(id);
			setStatusText(
				tr("Installed required software: %1.")
					.arg(scheme ? scheme->name : id)
			);
		}
	);
	connect(
		schemeManager.get(),
		&HighResSchemeManager::downloadFailed,
		this,
		[this](const QString & id, const QString & error)
		{
			logGlobal->warn(
				"HD model scheme download failed: %s: %s",
				id.toStdString(),
				error.toStdString()
			);
			setStatusText(tr("Required software download failed: %1").arg(error));
		}
	);

	estimateLabel->setWordWrap(false);
	estimateLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressPercentLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	progressPercentLabel->setMinimumWidth(44);
	categoryTree->setItemDelegate(new SelectionTreeDelegate(categoryTree));
	allResourcesRoot = new QTreeWidgetItem(categoryTree);
	allResourcesRoot->setText(0, tr("Loading resources..."));
	allResourcesRoot->setFirstColumnSpanned(true);
	allResourcesRoot->setFlags(Qt::ItemIsEnabled);

	resourceTable->setColumnCount(9);
	resourceTable->setHorizontalHeader(resourceTableHeader);
	resourceTable->setHorizontalHeaderLabels(
		{
			QStringLiteral("[ ]"),
			tr("Done"),
			tr("LOD path"),
			tr("Entry"),
			tr("Dimensions"),
			tr("Frames"),
			tr("Size"),
			tr("Type"),
			tr("Reference"),
		}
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
	resourceTable->horizontalHeader()->resizeSection(2, 420);
	for(int column = 2; column < resourceTable->columnCount(); ++column)
		resourceTable->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Interactive);
	resourceTable->horizontalHeader()->resizeSection(3, 260);
	resourceTable->horizontalHeader()->resizeSection(4, 105);
	resourceTable->horizontalHeader()->resizeSection(5, 60);
	resourceTable->horizontalHeader()->resizeSection(6, 85);
	resourceTable->horizontalHeader()->resizeSection(7, 55);
	resourceTable->horizontalHeader()->resizeSection(8, 360);
	resourceTable->horizontalHeader()->setStretchLastSection(false);
	resourceTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	resourceTable->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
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
	logView->setTextInteractionFlags(
		Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
	);
	logView->setFocusPolicy(Qt::StrongFocus);
	logView->setLineWrapMode(QPlainTextEdit::NoWrap);
	logView->setMaximumBlockCount(1000);
	QFont monospace = logView->font();
	monospace.setStyleHint(QFont::Monospace);
	monospace.setFamily(QStringLiteral("Consolas"));
	logView->setFont(monospace);
	pipelineLogView->setReadOnly(true);
	pipelineLogView->setTextInteractionFlags(
		Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
	);
	pipelineLogView->setFocusPolicy(Qt::StrongFocus);
	pipelineLogView->setLineWrapMode(QPlainTextEdit::NoWrap);
	pipelineLogView->setMaximumBlockCount(1000);
	pipelineLogView->setFont(monospace);
	const std::array<std::pair<int, QString>, 5> logLevels{{
		{ELogLevel::TRACE, QStringLiteral("TRACE")},
		{ELogLevel::DEBUG, QStringLiteral("DEBUG")},
		{ELogLevel::INFO, QStringLiteral("INFO")},
		{ELogLevel::WARN, QStringLiteral("WARN")},
		{ELogLevel::ERROR, QStringLiteral("ERROR")},
	}};
	for(const auto & [level, label] : logLevels)
		logLevelCombo->addItem(label, level);
	logLevelCombo->setCurrentIndex(logLevelCombo->findData(ELogLevel::INFO));
	logLevelCombo->setAccessibleName(tr("Log level"));
	logLevelCombo->setToolTip(tr("Show messages at this level and above."));
	connect(
		logLevelCombo,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		[this](int)
		{
			uiLogLevelThreshold = logLevelCombo->currentData().toInt();
			rebuildUiLogView();
		}
	);
	csvTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	csvTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	csvTable->setAlternatingRowColors(true);
	csvTable->setTextElideMode(Qt::ElideNone);
	csvTable->setWordWrap(false);
	csvTable->verticalHeader()->setVisible(false);
	csvTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
	csvTable->horizontalHeader()->setDefaultSectionSize(140);
	speedStatsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	speedStatsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	speedStatsTable->setAlternatingRowColors(true);
	speedStatsTable->setTextElideMode(Qt::ElideNone);
	speedStatsTable->setWordWrap(false);
	speedStatsTable->verticalHeader()->setVisible(false);
	speedStatsTable->horizontalHeader()->setSectionResizeMode(
		QHeaderView::Interactive
	);
	speedStatsTable->horizontalHeader()->setDefaultSectionSize(120);
	httpAccessTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	httpAccessTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	httpAccessTable->setAlternatingRowColors(true);
	httpAccessTable->setTextElideMode(Qt::ElideNone);
	httpAccessTable->setWordWrap(false);
	httpAccessTable->verticalHeader()->setVisible(false);
	httpAccessTable->horizontalHeader()->setSectionResizeMode(
		QHeaderView::Interactive
	);
	httpAccessTable->horizontalHeader()->setDefaultSectionSize(140);
	logView->installEventFilter(this);
	pipelineLogView->installEventFilter(this);
	resourceTable->installEventFilter(this);
	speedStatsTable->installEventFilter(this);
	httpAccessTable->installEventFilter(this);
	csvTable->installEventFilter(this);
	logPanel = new QWidget(diagnosticTabs);
	auto * logLayout = new QVBoxLayout(logPanel);
	logLayout->setContentsMargins(0, 0, 0, 0);
	logLayout->setSpacing(4);
	auto * logFilterLayout = new QHBoxLayout();
	logFilterLayout->setContentsMargins(6, 4, 6, 0);
	logLevelLabel = new QLabel(tr("Level"), logPanel);
	logFilterLayout->addWidget(logLevelLabel);
	logFilterLayout->addWidget(logLevelCombo);
	logFilterLayout->addStretch();
	logLayout->addLayout(logFilterLayout);
	logLayout->addWidget(logView, 1);
	performanceChart = new PerformanceChartWidget(diagnosticTabs);
	performanceChart->setAccessibleName(tr("Performance chart"));
	performanceChart->setToolTip(
		tr("Hardware utilization (CPU, GPU, power, temperature, VRAM, RAM, bandwidth), "
		   "generation speed, and SeedVR2 scheduling metrics (OOM, resident offload, "
		   "BlockSwap, CPU RAM decode, batch size, PyTorch VRAM, and step/VAE latency) "
		   "with 1 minute, 10 minute, 1 hour, and 1 day history.")
	);
	generationScopePanel = createGenerationScopeTab();
	schemesPanel = new HighResSchemeDialog(schemeManager.get(), diagnosticTabs, true);
	diagnosticTabs->addTab(generationScopePanel, tr("Generation"));
	diagnosticTabs->addTab(schemesPanel, tr("Required software"));
	diagnosticTabs->addTab(performanceChart, tr("Performance"));
	diagnosticTabs->addTab(speedStatsTable, tr("Speed Stats"));
	diagnosticTabs->addTab(logPanel, tr("GUI Log"));
	pipelineLogPanel = new QWidget(diagnosticTabs);
	auto * pipelineLogLayout = new QVBoxLayout(pipelineLogPanel);
	pipelineLogLayout->setContentsMargins(0, 0, 0, 0);
	pipelineLogLayout->addWidget(pipelineLogView, 1);
	diagnosticTabs->addTab(pipelineLogPanel, tr("Core Log"));
	diagnosticTabs->addTab(httpAccessTable, tr("HTTP Access"));
	diagnosticTabs->addTab(csvTable, tr("CSV"));
	diagnosticTabs->setMinimumHeight(150);
	diagnosticTabs->setCurrentWidget(generationScopePanel);
	auto * performanceSampler = new HighResPerformanceSampler(this);
	connect(
		generationController->workerProcess,
		&WorkerProcessController::resourceProgressUpdated,
		performanceChart,
		[this, performanceSampler](int completed, int total)
		{
			if(completed == 0 && total > 0)
			{
				performanceSampler->resetWorkerTelemetry();
				performanceChart->clear();
			}
		}
	);
	connect(
		performanceSampler,
		&HighResPerformanceSampler::sampleReady,
		performanceChart,
		[this](const HighResPerformanceSnapshot & snapshot)
		{
			const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
			PerformanceChartSample sample;
			sample.timestampMs = nowMs;
			sample.cpuPercent = snapshot.cpuPercent;
			sample.memoryPercent = snapshot.memoryPercent;
			sample.memoryUsedMb = snapshot.memoryUsedMb >= 0
				? static_cast<double>(snapshot.memoryUsedMb)
				: -1.0;
			sample.memoryTotalMb = snapshot.memoryTotalMb > 0
				? static_cast<double>(snapshot.memoryTotalMb)
				: -1.0;
			sample.gpuPercent = snapshot.gpuPercent;
			sample.vramBandwidthPercent = snapshot.vramBandwidthPercent;
			sample.vramUsedPercent = snapshot.vramUsedPercent;
			sample.vramUsedMb = snapshot.vramUsedMb >= 0
				? static_cast<double>(snapshot.vramUsedMb)
				: -1.0;
			sample.vramTotalMb = snapshot.vramTotalMb > 0
				? static_cast<double>(snapshot.vramTotalMb)
				: -1.0;
			sample.generationSpeedPerMin = sampleGenerationSpeedPerMin(nowMs);
			if(generationController->workerProcess->isRunning())
			{
				const qint64 cacheFiles =
					generationController->workerProcess->cacheFileCount();
				const qint64 cacheBytes =
					generationController->workerProcess->cacheSizeBytes();
				sample.cacheFileCount = cacheFiles >= 0
					? static_cast<double>(cacheFiles)
					: -1.0;
				sample.cacheSizeMb = cacheBytes >= 0
					? static_cast<double>(cacheBytes) / (1024.0 * 1024.0)
					: -1.0;
			}
			sample.gpuPowerWatts = snapshot.gpuPowerWatts;
			sample.gpuPowerLimitWatts = snapshot.gpuPowerLimitWatts;
			sample.gpuTempC = snapshot.gpuTempC;
			sample.oomCount = snapshot.oomCount;
			sample.residentOffPercent = snapshot.residentOffPercent;
			sample.blocksToSwap = snapshot.blocksToSwap;
			sample.cpuDecodePercent = snapshot.cpuDecodePercent;
			sample.cpuDecodeCount = snapshot.cpuDecodeCount;
			sample.batchSize = snapshot.batchSize;
			sample.torchVramAllocatedGb = snapshot.torchVramAllocatedMb >= 0.0
				? snapshot.torchVramAllocatedMb / 1024.0
				: -1.0;
			sample.torchVramReservedGb = snapshot.torchVramReservedMb >= 0.0
				? snapshot.torchVramReservedMb / 1024.0
				: -1.0;
			sample.stepSeconds = snapshot.stepSeconds;
			sample.vaeDecodeSeconds = snapshot.vaeDecodeSeconds;
			performanceChart->addSample(sample);
		}
	);
	connect(
		diagnosticTabs,
		&QTabWidget::currentChanged,
		this,
		[this](int)
		{
			if(diagnosticTabs->currentWidget() == logPanel && uiLogViewDirty)
			{
				uiLogViewDirty = false;
				rebuildUiLogView();
			}
			else if(
				diagnosticTabs->currentWidget() == generationScopePanel
				&& pendingPackStatusRefresh
			)
			{
				pendingPackStatusRefresh = false;
				refreshGenerationStatusAsync();
			}
			refreshDiagnostics();
		}
	);
	previewScrollArea->viewport()->installEventFilter(this);
	previewLabel->installEventFilter(this);
	resourceInfoTimer->setInterval(10);
	previewTimer->setInterval(previewPlaybackControls->intervalSpin->value());
	monitorTimer->setInterval(1000);
	estimateTimer->setInterval(250);
	estimateTimer->setSingleShot(true);
	treeRefreshTimer->setInterval(3000);
	treeRefreshTimer->setSingleShot(true);
	searchTimer->setInterval(150);
	searchTimer->setSingleShot(true);
	selectionPreviewTimer->setInterval(0);
	selectionPreviewTimer->setSingleShot(true);
	resourcePreviewTimer->setInterval(80);
	resourcePreviewTimer->setSingleShot(true);

	setStatusText(tr("Starting high-resolution generator..."));
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressPercentLabel->setText(QStringLiteral("0%"));
	categoryTree->setEnabled(false);
	searchEdit->setEnabled(false);
	startButton->setEnabled(false);
	sourceModCombo->addItem(tr("Initializing..."));
	sourceModCombo->setEnabled(false);
	sourceConfigCombo->addItem(tr("Initializing..."));
	sourceConfigCombo->setEnabled(false);

	populateLanguageCombo();
	connect(
		languageCombo,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		&HighResModDialog::languageChanged
	);

	sourceControlsLayout->setContentsMargins(0, 0, 0, 0);
	sourceControlsLayout->setHorizontalSpacing(6);
	sourceControlsLayout->setVerticalSpacing(6);

	auto * generationToolbar = new QHBoxLayout(generationControlsWidget);
	generationToolbar->setContentsMargins(0, 0, 0, 0);
	generationToolbar->setSpacing(6);
	generationToolbar->addWidget(scale2CheckBox);
	generationToolbar->addWidget(scale3CheckBox);
	generationToolbar->addWidget(scale4CheckBox);
	generationToolbar->addWidget(outputScaleInfoButton);
	generationToolbar->addStretch(1);
	generationToolbar->addWidget(advancedButton);
	generationToolbar->addWidget(startButton);
	generationToolbar->addWidget(cancelButton);
	generationToolbar->addWidget(fullscreenButton);
	generationToolbar->addWidget(advancedToggleButton);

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
	auto * tabCornerWidget = new QWidget(diagnosticTabs);
	auto * tabCornerLayout = new QHBoxLayout(tabCornerWidget);
	tabCornerLayout->setContentsMargins(6, 0, 0, 0);
	tabCornerLayout->setSpacing(0);
	tabCornerLayout->addWidget(languageCombo);
	diagnosticTabs->setCornerWidget(tabCornerWidget, Qt::TopRightCorner);

	auto * advancedLayout = new QVBoxLayout(advancedPanel);
	advancedLayout->setContentsMargins(0, 0, 0, 0);
	advancedLayout->setSpacing(0);
	advancedLayout->addWidget(diagnosticTabs, 1);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(10, 10, 10, 10);
	layout->setSpacing(6);
	layout->addLayout(sourceControlsLayout);
	layout->addWidget(advancedPanel, 1);
	auto * progressLayout = new QHBoxLayout();
	progressLayout->setContentsMargins(0, 0, 0, 0);
	progressLayout->setSpacing(6);
	progressLayout->addWidget(progressBar, 1);
	progressLayout->addWidget(progressPercentLabel);
	layout->addLayout(progressLayout);

	setAdvancedPanelVisible(startInAdvancedMode);

	for(QWidget * widget : {
			static_cast<QWidget *>(estimateLabel),
			static_cast<QWidget *>(hintLabel),
			static_cast<QWidget *>(resourceTable),
			static_cast<QWidget *>(searchEdit),
			static_cast<QWidget *>(saveTreeButton),
			static_cast<QWidget *>(previewPanel),
		})
	{
		widget->hide();
	}

	generationController->workerProcess->setExecutablePath(WorkerProcessController::discoverExecutable());
	generationController->state.workerExecutablePath = generationController->workerProcess->executablePath();
	updateSessionPaths();
	refreshSchemePresentation();
	QStringList initialScaleLabels;
	for(int scale : selectedScales())
		initialScaleLabels.push_back(QStringLiteral("x%1").arg(scale));
	logStartupInfo(
		QStringLiteral("algorithm=realesrgan model_directory=%1 scales=%2 category_tree=%3 mapping=%4 post_processing=%5")
			.arg(
				generationController->state.realEsrganModelDirectory,
				initialScaleLabels.join(QLatin1Char(',')),
				isCategoryTreeEnabled() ? QStringLiteral("on") : QStringLiteral("off"),
				isMappingEnabled() ? QStringLiteral("on") : QStringLiteral("off"),
				isPostProcessingEnabled() ? QStringLiteral("on") : QStringLiteral("off")
			)
	);
	connect(scale2CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(scale3CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(scale4CheckBox, &QCheckBox::toggled, this, &HighResModDialog::scalesChanged);
	connect(categoryTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem * item, int column) { if(column == 0) categoryItemChanged(item); });
	connect(categoryTree, &QTreeWidget::currentItemChanged, this, &HighResModDialog::categorySelected);
	connect(categoryTree, &QTreeWidget::customContextMenuRequested, this, &HighResModDialog::showResourceTreeContextMenu);
	connect(saveTreeButton, &QPushButton::clicked, this, &HighResModDialog::saveResourceTree);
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
			const std::vector<ResourcePath> tableResources =
				selectedTableResources();
			std::vector<ResourcePath> defResources;
			bool allDefsAnimated = true;
			bool allDefsStatic = true;
			for(const ResourcePath & resource : tableResources)
			{
				if(resource.getType() != EResType::ANIMATION)
					continue;
				defResources.push_back(resource);
				const bool animation =
					resourceModel->animationForResource(resource);
				allDefsAnimated = allDefsAnimated && animation;
				allDefsStatic = allDefsStatic && !animation;
			}

			QActionGroup * resourceTypeGroup = new QActionGroup(&menu);
			resourceTypeGroup->setExclusive(true);
			QAction * animationTypeAction =
				menu.addAction(tr("Resource type: animation"));
			animationTypeAction->setCheckable(true);
			animationTypeAction->setIcon(
				QIcon(QStringLiteral(":/highres/resource-types/animation.svg"))
			);
			resourceTypeGroup->addAction(animationTypeAction);
			QAction * staticTypeAction =
				menu.addAction(tr("Resource type: static image"));
			staticTypeAction->setCheckable(true);
			staticTypeAction->setIcon(
				QIcon(QStringLiteral(":/highres/resource-types/packed-images.svg"))
			);
			resourceTypeGroup->addAction(staticTypeAction);
			const bool canChangeType =
				!defResources.empty() && !selectionLocked;
			animationTypeAction->setEnabled(canChangeType);
			staticTypeAction->setEnabled(canChangeType);
			if(canChangeType && allDefsAnimated)
				animationTypeAction->setChecked(true);
			else if(canChangeType && allDefsStatic)
				staticTypeAction->setChecked(true);
			menu.addSeparator();

			QAction * mappingAction = menu.addAction(tr("Mapping generation"));
			QAction * generateAction = menu.addAction(tr("Generate HD images"));
			QAction * openGeneratedAction = menu.addAction(tr("Open directory"));
			QAction * deleteAction = menu.addAction(tr("Delete HD images"));

			bool anyUngenerated = false;
			bool anyGenerated = false;
			for(const ResourcePath & resource : tableResources)
			{
				const QString key = resourceCacheKey(resource);
				anyUngenerated = anyUngenerated
					|| (
						!resourceModel->generatedResourceKeys.contains(key)
						&& !resourceModel->unavailableResourceKeys.contains(key)
					);
				anyGenerated = anyGenerated || generatedScaleMaskForResource(resource) != 0;
			}
			generateAction->setEnabled(anyUngenerated);
			mappingAction->setEnabled(
				index.row() >= 0
				&& index.row() < resourceModel->listedResources.size()
			);
			deleteAction->setEnabled(anyGenerated);
			QString generatedDirectory;
			if(index.row() >= 0 && index.row() < resourceModel->listedResources.size())
			{
				const std::vector<int> scales(
					HighResModGenerator::supportedScales.begin(),
					HighResModGenerator::supportedScales.end()
				);
				const ResourcePath resource =
					resourceModel->listedResources.at(index.row());
				generatedDirectory = HighResModGenerator::generatedResourceInfo(
					resource,
					resourceModel->algorithmForResource(resource),
					scales,
					false,
					generatedModPathForSelection(
						resourceModel->algorithmForResource(resource)
					)
				).targetDirectory;
			}
			openGeneratedAction->setEnabled(!generatedDirectory.isEmpty());
			menu.addSeparator();
			QAction * copyAction = menu.addAction(tr("Copy path"));
			QAction * selected = menu.exec(resourceTable->viewport()->mapToGlobal(position));
			if(selected == animationTypeAction || selected == staticTypeAction)
			{
				const bool animation = selected == animationTypeAction;
				bool changed = false;
				for(const ResourcePath & resource : defResources)
				{
					if(resourceModel->animationForResource(resource) == animation)
						continue;
					if(animation == (resource.getType() == EResType::ANIMATION))
					{
						resourceModel->resourceAnimationOverrides.erase(resource);
					}
					else
					{
						resourceModel->resourceAnimationOverrides.insert_or_assign(
							resource,
							animation
						);
					}
					changed = true;
				}
				if(changed)
				{
					for(const ResourcePath & resource : defResources)
					{
						const auto row = resourceModel->listedResourceRows.constFind(
							resourceCacheKey(resource)
						);
						if(row != resourceModel->listedResourceRows.constEnd())
							updateResourceTypeCell(row.value());
					}
					resourceTable->resizeColumnToContents(7);
					refreshGenerationStatus();
					saveResourceTree();
				}
			}
			else if(selected == mappingAction)
			{
				openMappingSelection(
					resourceModel->listedResources.at(index.row())
				);
			}
			else if(selected == generateAction)
				generateSelectedTableResources();
			else if(selected == openGeneratedAction)
				revealInFileBrowser(generatedDirectory);
			else if(selected == deleteAction)
				deleteSelectedTableResources();
			else if(selected == copyAction)
				copySelectedResourcePath();
		}
	);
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
				const bool unavailable = resourceModel->unavailableResourceKeys.contains(key);
				if(selectionLocked || resourceModel->generationExcludedResourceKeys.contains(key) || unavailable)
				{
					const QSignalBlocker blocker(resourceTable);
					item->setCheckState(
						!resourceModel->generationExcludedResourceKeys.contains(key)
							&& !unavailable
							&& resourceModel->selectedResourceKeys.contains(key)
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
	connect(treeRefreshTimer, &QTimer::timeout, this, &HighResModDialog::refreshGenerationStatusAsync);
	const auto updatePercentLabel = [this]()
	{
		const int minimum = progressBar->minimum();
		const int maximum = progressBar->maximum();
		if(maximum <= minimum)
		{
			progressPercentLabel->setText(QStringLiteral("..."));
			return;
		}
		const int percent = std::clamp(
			(progressBar->value() - minimum) * 100 / (maximum - minimum),
			0,
			100
		);
		progressPercentLabel->setText(QStringLiteral("%1%").arg(percent));
	};
	connect(progressBar, &QProgressBar::valueChanged, this, [updatePercentLabel](int) { updatePercentLabel(); });
	updatePercentLabel();
	connect(startButton, &QPushButton::clicked, this, &HighResModDialog::startGeneration);
	connect(cancelButton, &QPushButton::clicked, this, &HighResModDialog::cancelGeneration);
	connect(
		generationController->generator,
		&HighResModGenerator::benchmarkFinished,
		this,
		[this](double gpuSpeed, double ioSpeed, double cpuSpeed, bool cpuFallback, const QString & backendName)
		{
			generationController->state.benchmarkRunning = false;
			generationController->state.benchmarkSucceeded = true;
			generationController->state.benchmarkFailed = false;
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
		&HighResModGenerator::calibrationUpdated,
		this,
		[this](double, double, double)
		{
			if(generationController->state.benchmarkSucceeded)
				scheduleEstimate();
		}
	);
	setBusy(false);
	performanceSampler->start();
	monitorTimer->start();
	refreshDiagnostics();
	logGlobal->info(
		"Qt GUI main window constructed in %lld ms",
		constructionTimer.elapsed()
	);
}

void HighResModDialog::initializeVcmi()
{
	if(vcmiInitializationStarted)
	{
		logGlobal->debug("Ignoring duplicate VCMI initialization request");
		return;
	}
	vcmiInitializationStarted = true;
	logGlobal->info("Qt GUI initialization requested");
	QTimer::singleShot(
		0,
		this,
		&HighResModDialog::beginVcmiInitialization
	);
}

void HighResModDialog::beginVcmiInitialization()
{
	vcmiInitializationTimer.start();
	logGlobal->info("Qt GUI VCMI initialization started");
	setStartupStage(
		2,
		tr("Initializing VCMI base file system..."),
		true
	);
	const auto alive = dialogAlive;
	asyncTasksPool.start(
		[this, alive]()
		{
			if(!alive->load(std::memory_order_acquire))
				return;
			QString error;
			std::unique_ptr<HighResModCatalog> catalog;
			try
			{
				initializeBaseFilesystem(false);
				logGlobal->debug("VCMI base filesystem initialized");
				const auto * baseLoader = CResourceHandler::get();
				if(baseLoader == nullptr || !baseLoader->existsResource(ResourcePath("DATA/GENRLTXT.TXT")))
				{
					error = tr("Heroes III game data was not found. Please install or import the game data in VCMI Launcher first.");
				}
				else
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					QMetaObject::invokeMethod(
						this,
						[this, alive]()
						{
							if(!alive->load(std::memory_order_acquire))
								return;
							setStartupStage(
								25,
								tr("Loading installed mod metadata..."),
								true
							);
						},
						Qt::QueuedConnection
					);
					logGlobal->info("Scanning game data paths");
					catalog = std::make_unique<HighResModCatalog>();
					logGlobal->info("Installed mod metadata loaded");
				}
			}
			catch(const std::exception & exception)
			{
				error = QString::fromUtf8(exception.what());
			}
			if(!alive->load(std::memory_order_acquire))
				return;
			QMetaObject::invokeMethod(
				this,
				[this, alive, catalog = std::move(catalog), error]() mutable
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					finishVcmiFilesystemInitialization(
						std::move(catalog),
						error
					);
				},
				Qt::QueuedConnection
			);
		}
	);
}

void HighResModDialog::finishVcmiFilesystemInitialization(
	std::unique_ptr<HighResModCatalog> catalog,
	const QString & error
)
{
	if(!error.isEmpty())
	{
		failVcmiInitialization(error);
		return;
	}
	modCatalog = std::move(catalog);
	logGlobal->debug("Mod metadata catalog initialized");

	setStartupStage(
		65,
		tr("Discovering installed source mods...")
	);
	logGlobal->info("Discovering installed source mods");
	try
	{
		initializeSourceModCombo();
		logGlobal->debug(
			"Discovered %d source mods",
			std::max(0, sourceModCombo->count() - 1)
		);
	}
	catch(const std::exception & exception)
	{
		failVcmiInitialization(QString::fromUtf8(exception.what()));
		return;
	}
	QTimer::singleShot(
		0,
		this,
		&HighResModDialog::initializeMappingsStage
	);
}

void HighResModDialog::initializeMappingsStage()
{
	setStartupStage(
		72,
		tr("Loading mapping definitions..."),
		true
	);
	logGlobal->info("Loading mapping definitions");
	loadMappingsForSource();
	QTimer::singleShot(
		0,
		this,
		&HighResModDialog::initializeCatalogStage
	);
}

void HighResModDialog::loadMappingsForSource()
{
	const QString sourceId = selectedSourceModId().isEmpty()
		? QStringLiteral("data")
		: selectedSourceModId();
	const QString configName = selectedConfigName();
	QString mappingError;
	if(!mappingModel->load(sourceId, configName, mappingError))
	{
		logGlobal->warn(
			"Mapping definitions failed to load for %s/%s: %s",
			sourceId.toStdString(),
			configName.toStdString(),
			mappingError.toStdString()
		);
		logStartupInfo(
			QStringLiteral("mapping load failed source=%1 config=%2 error=%3")
				.arg(sourceId, configName, mappingError)
		);
	}
	else
	{
		logGlobal->info(
			"Loaded %d mapping groups for %s/%s",
			static_cast<int>(mappingModel->groups().size()),
			sourceId.toStdString(),
			configName.toStdString()
		);
	}
	rebuildMappingScopeTree();
}

void HighResModDialog::initializeCatalogStage()
{
	setStartupStage(
		75,
		tr("Loading resource catalog...")
	);
	logGlobal->info("Loading resource catalog");
	try
	{
		reloadResourceCatalog();
		logGlobal->debug("Resource catalog initialization scheduled");
	}
	catch(const std::exception & exception)
	{
		failVcmiInitialization(QString::fromUtf8(exception.what()));
	}
}

void HighResModDialog::failVcmiInitialization(const QString & error)
{
	logGlobal->error(
		"VCMI initialization failed after %lld ms: %s",
		vcmiInitializationTimer.isValid()
			? vcmiInitializationTimer.elapsed()
			: -1,
		error.toStdString()
	);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressPercentLabel->setText(QStringLiteral("--"));
	setStatusText(tr("Initialization failed: %1").arg(error));
	QMessageBox::critical(
		this,
		tr("AI HD Tool (Generate HD Mod)"),
		tr("Failed to initialize VCMI resources: %1").arg(error)
	);
}

void HighResModDialog::setStartupStage(
	int percent,
	const QString & status,
	bool indeterminate
)
{
	if(indeterminate)
	{
		progressBar->setRange(0, 0);
		progressPercentLabel->setText(QStringLiteral("..."));
	}
	else
	{
		progressBar->setRange(0, 100);
		progressBar->setValue(std::clamp(percent, 0, 100));
		progressPercentLabel->setText(
			QStringLiteral("%1%").arg(std::clamp(percent, 0, 100))
		);
	}
	setStatusText(status);
	logGlobal->debug(
		"Qt GUI initialization stage: %d%%, status=%s",
		std::clamp(percent, 0, 100),
		status.toStdString()
	);
}


HighResModDialog::~HighResModDialog()
{
	logGlobal->info("Qt GUI main window shutting down");
	dialogAlive->store(false, std::memory_order_release);
	asyncTasksPool.clear();
	webServer.reset();
	asyncTasksPool.waitForDone();
	if(resourceDeletionThread != nullptr)
		resourceDeletionThread->wait();
	generationController->shutdown(
		this,
		selectionLocked
	);
}


void HighResModDialog::changeEvent(QEvent * event)
{
	if(event->type() == QEvent::LanguageChange)
		retranslateUi();
	else if(event->type() == QEvent::WindowStateChange)
		updateFullscreenButtonState();
	QDialog::changeEvent(event);
}

void HighResModDialog::keyPressEvent(QKeyEvent * event)
{
	if(event->key() == Qt::Key_Escape && isFullScreen())
	{
		setFullScreenMode(false);
		event->accept();
		return;
	}
	QDialog::keyPressEvent(event);
}

void HighResModDialog::populateLanguageCombo()
{
	const QSignalBlocker blocker(languageCombo);
	languageCombo->clear();

	const auto state = HighResLocalization::currentState();
	const QString activeName = HighResLocalization::languageDisplayName(state.languageId);
	languageCombo->addItem(
		tr("Auto (%1)").arg(activeName),
		QStringLiteral("auto")
	);
	languageCombo->addItem(tr("Follow Launcher"), QStringLiteral("launcher"));
	languageCombo->addItem(tr("System Language"), QStringLiteral("system"));

	for(const auto & language : HighResLocalization::availableLanguages())
		languageCombo->addItem(language.nativeName, language.identifier);

	int index = languageCombo->findData(state.preference);
	if(index < 0)
		index = 0;
	languageCombo->setCurrentIndex(index);
	languageCombo->setToolTip(
		tr("Interface language. Auto reads VCMI Launcher settings first, then falls back to the system language.")
	);
}

void HighResModDialog::languageChanged(int index)
{
	if(index < 0)
		return;
	const QString preference = languageCombo->itemData(index).toString();
	const QString previousLanguage = HighResLocalization::currentState().languageId;
	const auto result = HighResLocalization::applyLanguagePreference(preference, true);
	if(result.languageId == previousLanguage)
		populateLanguageCombo();
}

void HighResModDialog::retranslateUi()
{
	setWindowTitle(tr("AI HD Tool (Generate HD Mod)"));
	sourceLabel->setText(tr("Target"));
	configLabel->setText(tr("HD Plan"));
	outputScalesLabel->setText(tr("Output scales"));
	hintLabel->setText(
		tr("Configure generation scope below; file editing and preview are available in Web Editor.")
	);
	if(logLevelLabel != nullptr)
		logLevelLabel->setText(tr("Level"));

	advancedButton->setText(tr("Edit Config"));
	advancedButton->setToolTip(tr("Open the HTML resource tree, selection, and preview."));
	updateFullscreenButtonState();
	advancedToggleButton->setText(advancedMode ? tr("Simple") : tr("Advanced"));
	advancedToggleButton->setToolTip(
		tr("Show or hide advanced options, generation scope, performance charts, and logs.")
	);
	saveTreeButton->setText(tr("Save tree"));
	saveTreeButton->setToolTip(tr("Save the resource tree to %1").arg(resourceTreePath()));
	sourceConfigCombo->setToolTip(
		tr("Select the HD plan directory under config/aihd for this target.")
	);
	if(sourceModCombo->count() > 0 && sourceModCombo->itemData(0).toString().isEmpty())
	{
		sourceModCombo->setItemText(0, tr("Game Data (data)"));
		sourceModCombo->setItemData(
			0,
			tr("Use the built-in game data as the target."),
			Qt::ToolTipRole
		);
		sourceModCombo->setToolTip(
			tr("Select the game data or an installed mod as the target.")
		);
		if(activeSourceIndex == 0)
			activeSourceLabel = sourceModCombo->itemText(0);
	}
	refreshSourceConfigLabels();

	scale2CheckBox->setText(tr("X2"));
	scale3CheckBox->setText(tr("X3"));
	scale4CheckBox->setText(tr("X4"));
	scale2CheckBox->setToolTip(tr("Generate x2 assets from native x4 inference."));
	scale3CheckBox->setToolTip(tr("Generate x3 assets from native x4 inference."));
	scale4CheckBox->setToolTip(tr("Generate native x4 assets."));
	updateOutputScaleRecommendationTooltip();

	categoryTreeEnabledCheckBox->setText(tr("Category tree"));
	categoryTreeEnabledCheckBox->setToolTip(
		tr("Include selected categories from the category tree in direct HD generation.")
	);
	mappingEnabledCheckBox->setText(tr("Mappings"));
	mappingEnabledCheckBox->setToolTip(
		tr("Include selected resource mappings during generation.")
	);
	postProcessingEnabledCheckBox->setText(tr("Post-processing"));
	postProcessingEnabledCheckBox->setToolTip(
		tr("Include selected AI post-processing refinements (FLUX.2 / Qwen / BiRefNet) during generation.")
	);

	categoryTree->setHeaderLabels({
		tr("Category"),
		tr("HD Scheme"),
		tr("Files"),
	});
	categoryTree->setToolTip(
		tr("Select which categories participate in direct HD generation.")
	);
	mappingScopeTree->setHeaderLabels({
		tr("Mapping"),
		tr("Targets"),
		tr("Frames"),
	});
	mappingScopeTree->setToolTip(
		tr("Select which resource mappings participate in HD generation.")
	);
	postProcessingScopeTree->setHeaderLabels({
		tr("Resource"),
		tr("Model"),
		tr("Details"),
	});
	postProcessingScopeTree->setToolTip(
		tr("Select which AI post-processing refinements participate in HD generation.")
	);

	resourceTable->setHorizontalHeaderLabels({
		QStringLiteral("[ ]"),
		tr("Done"),
		tr("LOD path"),
		tr("Entry"),
		tr("Dimensions"),
		tr("Frames"),
		tr("Size"),
		tr("Type"),
		tr("Reference"),
	});
	searchEdit->setPlaceholderText(tr("Search file name..."));
	searchEdit->setAccessibleName(tr("Search file name"));
	searchEdit->setToolTip(tr("Matches resource names and paths. Press Enter to jump to the first result."));

	previewOriginalButton->setText(tr("Original"));
	previewHdButton->setText(tr("AI"));
	previewSplitButton->setText(tr("Split"));
	previewSideBySideButton->setText(tr("Side by side"));
	previewZoom->setToolTip(tr("Preview scale. Use the mouse wheel to zoom and drag to pan."));
	previewOriginalScaledButton->setToolTip(tr("Original frame scaled with xBRZ to the generated output size."));
	previewHdButton->setToolTip(tr("AI-generated Real-ESRGAN frame."));
	previewSplitButton->setToolTip(tr("Left half original, right half generated."));
	previewSideBySideButton->setToolTip(tr("Original and generated frames side by side."));

	logLevelCombo->setAccessibleName(tr("Log level"));
	logLevelCombo->setToolTip(tr("Show messages at this level and above."));

	startButton->setText(tr("Generate"));
	cancelButton->setText(tr("Cancel"));

	auto setTabTextFor = [this](QWidget * page, const QString & text)
	{
		if(page == nullptr)
			return;
		const int idx = diagnosticTabs->indexOf(page);
		if(idx >= 0)
			diagnosticTabs->setTabText(idx, text);
	};
	setTabTextFor(generationScopePanel, tr("Generation"));
	setTabTextFor(schemesPanel, tr("Required software"));
	setTabTextFor(performanceChart, tr("Performance"));
	setTabTextFor(speedStatsTable, tr("Speed Stats"));
	setTabTextFor(logPanel, tr("GUI Log"));
	setTabTextFor(pipelineLogPanel, tr("Core Log"));
	setTabTextFor(httpAccessTable, tr("HTTP Access"));
	setTabTextFor(csvTable, tr("CSV"));

	if(performanceChart != nullptr)
	{
		performanceChart->setAccessibleName(tr("Performance chart"));
		performanceChart->setToolTip(
			tr("Hardware utilization (CPU, GPU, power, temperature, VRAM, RAM, bandwidth), "
			   "generation speed, and SeedVR2 scheduling metrics (OOM, resident offload, "
			   "BlockSwap, CPU RAM decode, batch size, PyTorch VRAM, and step/VAE latency) "
			   "with 1 minute, 10 minute, 1 hour, and 1 day history.")
		);
		performanceChart->retranslateUi();
	}

	if(schemeManager != nullptr)
	{
		schemeManager->retranslateCatalog();
		refreshSchemePresentation();
	}
	if(schemesPanel != nullptr)
		schemesPanel->retranslateUi();

	populateLanguageCombo();
	if(initialCatalogLoaded)
	{
		rebuildResourceTreeWidget();
		rebuildMappingScopeTree();
		rebuildPostProcessingScopeTree();
		updateGenerationScopeSummaries();
		updateEstimateLabel();
		refreshSpeedStatsTable();
		refreshHttpAccessTable();
	}
	else if(allResourcesRoot != nullptr)
	{
		allResourcesRoot->setText(0, tr("Loading resources..."));
	}
	if(!advancedMode)
		setAdvancedPanelVisible(false);
}

void HighResModDialog::updateOutputScaleRecommendationTooltip()
{
	QStringList lines;
	if(recommendedOutputScale.physicalResolution.isValid())
	{
		lines.push_back(
			recommendedOutputScale.fromVcmiFilterSetting
				? tr("Auto-selected X%1 from VCMI upscaling filter setting (display %2x%3).")
					  .arg(recommendedOutputScale.scale)
					  .arg(recommendedOutputScale.physicalResolution.width())
					  .arg(recommendedOutputScale.physicalResolution.height())
				: tr("Auto-selected X%1 for display %2x%3 (VCMI scaling %4%).")
					  .arg(recommendedOutputScale.scale)
					  .arg(recommendedOutputScale.physicalResolution.width())
					  .arg(recommendedOutputScale.physicalResolution.height())
					  .arg(recommendedOutputScale.vcmiScalingPercent)
		);
	}
	else
	{
		lines.push_back(tr("Recommended output scale: X%1.").arg(recommendedOutputScale.scale));
	}
	lines.push_back(QString());
	lines.push_back(tr("VCMI scale recommendation:"));
	lines.push_back(tr("- X2: 720p / 1080p / 1440p / 3440x1440 (VCMI scaling <= 200%)"));
	lines.push_back(tr("- X3: 1600p / 1800p / 4K 3840x2160 (VCMI scaling 201% - 300%)"));
	lines.push_back(tr("- X4: 5K+ displays, or explicit xBRZ 4x in VCMI video settings"));
	lines.push_back(tr("Explicit VCMI upscaling filter settings (xBRZ 2x/3x/4x) take priority."));

	const QString tooltip = lines.join(QLatin1Char('\n'));
	outputScalesLabel->setToolTip(tooltip);
	if(outputScaleInfoButton != nullptr)
	{
		outputScaleInfoButton->setToolTip(tooltip);
		outputScaleInfoButton->setAccessibleName(tr("Output scale recommendation"));
	}
}

void HighResModDialog::rebuildSourceControlsLayout(bool expanded)
{
	if(sourceControlsLayout == nullptr)
		return;

	while(QLayoutItem * item = sourceControlsLayout->takeAt(0))
		delete item;

	for(int col = 0; col < 4; ++col)
		sourceControlsLayout->setColumnStretch(col, 0);

	if(expanded)
	{
		sourceControlsLayout->addWidget(sourceLabel, 0, 0);
		sourceControlsLayout->addWidget(sourceModCombo, 0, 1);
		sourceControlsLayout->addWidget(configLabel, 0, 2);
		sourceControlsLayout->addWidget(sourceConfigCombo, 0, 3);
		sourceControlsLayout->addWidget(outputScalesLabel, 1, 0);
		sourceControlsLayout->addWidget(generationControlsWidget, 1, 1, 1, 3);
		sourceControlsLayout->setColumnStretch(1, 2);
		sourceControlsLayout->setColumnStretch(3, 2);
	}
	else
	{
		sourceControlsLayout->addWidget(sourceLabel, 0, 0);
		sourceControlsLayout->addWidget(sourceModCombo, 0, 1);
		sourceControlsLayout->addWidget(configLabel, 1, 0);
		sourceControlsLayout->addWidget(sourceConfigCombo, 1, 1);
		sourceControlsLayout->addWidget(outputScalesLabel, 2, 0);
		sourceControlsLayout->addWidget(generationControlsWidget, 2, 1);
		sourceControlsLayout->setColumnStretch(1, 1);
	}
}

void HighResModDialog::setFullScreenMode(bool fullScreen)
{
	if(!advancedMode)
	{
		if(isFullScreen())
			showNormal();
		wasMaximizedBeforeFullScreen = false;
		updateFullscreenButtonState();
		return;
	}

	if(fullScreen)
	{
		if(!isFullScreen())
		{
			wasMaximizedBeforeFullScreen = isMaximized();
			if(!wasMaximizedBeforeFullScreen)
			{
				expandedWindowSize = QSize(
					std::max(width(), 760),
					std::max(height(), 480)
				);
			}
			showFullScreen();
		}
	}
	else if(isFullScreen())
	{
		const bool restoreMaximized = wasMaximizedBeforeFullScreen;
		wasMaximizedBeforeFullScreen = false;
		if(restoreMaximized)
			showMaximized();
		else
			showNormal();
		updateWindowResizeCapabilities(true);
	}
	updateFullscreenButtonState();
}

void HighResModDialog::updateFullscreenButtonState()
{
	if(fullscreenButton == nullptr)
		return;

	const bool fullScreen = isFullScreen();
	if(fullscreenButton->isChecked() != fullScreen)
	{
		const QSignalBlocker blocker(fullscreenButton);
		fullscreenButton->setChecked(fullScreen);
	}
	fullscreenButton->setText(
		fullScreen ? tr("Exit Full Screen") : tr("Full Screen")
	);
	fullscreenButton->setIcon(
		style()->standardIcon(
			fullScreen ? QStyle::SP_TitleBarNormalButton : QStyle::SP_TitleBarMaxButton
		)
	);
	fullscreenButton->setToolTip(
		fullScreen
			? tr("Exit full-screen mode (F11 or Esc).")
			: tr("Toggle full-screen mode (F11).")
	);
}

void HighResModDialog::updateWindowResizeCapabilities(bool resizable)
{
	Qt::WindowFlags flags = windowFlags() & ~Qt::WindowContextHelpButtonHint;
	flags |= Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint;
	if(resizable)
	{
		flags &= ~Qt::MSWindowsFixedSizeDialogHint;
		flags |= Qt::WindowMaximizeButtonHint;
	}
	else
	{
		flags &= ~Qt::WindowMaximizeButtonHint;
		flags |= Qt::MSWindowsFixedSizeDialogHint;
	}

	if(!testAttribute(Qt::WA_WState_Created))
	{
		if(windowFlags() != flags)
			setWindowFlags(flags);
		return;
	}

	if(QWindow * handle = windowHandle())
	{
		if(handle->flags() != flags)
			handle->setFlags(flags);
	}

#ifdef _WIN32
	if(HWND hwnd = reinterpret_cast<HWND>(winId()))
	{
		LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
		if(resizable)
			style |= (WS_THICKFRAME | WS_MAXIMIZEBOX);
		else
			style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
		SetWindowLongPtrW(hwnd, GWL_STYLE, style);

		if(HMENU systemMenu = GetSystemMenu(hwnd, FALSE))
		{
			const UINT menuFlags = MF_BYCOMMAND
				| (resizable ? MF_ENABLED : (MF_DISABLED | MF_GRAYED));
			EnableMenuItem(systemMenu, SC_MAXIMIZE, menuFlags);
			EnableMenuItem(systemMenu, SC_SIZE, menuFlags);
		}

		SetWindowPos(
			hwnd,
			nullptr,
			0,
			0,
			0,
			0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
		);
	}
#endif
}

void HighResModDialog::setAdvancedPanelVisible(bool visible)
{
	if(advancedPanel == nullptr || advancedToggleButton == nullptr)
		return;

	const bool wasExpanded = advancedMode && advancedPanel->isVisible();
	if(wasExpanded && !visible && !isMaximized() && !isFullScreen())
	{
		expandedWindowSize = QSize(
			std::max(width(), 760),
			std::max(height(), 480)
		);
	}

	advancedMode = visible;
	if(advancedToggleButton->isChecked() != visible)
	{
		const QSignalBlocker blocker(advancedToggleButton);
		advancedToggleButton->setChecked(visible);
	}
	advancedToggleButton->setText(visible ? tr("Simple") : tr("Advanced"));
	advancedToggleButton->setIcon(
		style()->standardIcon(
			visible ? QStyle::SP_ArrowUp : QStyle::SP_ArrowDown
		)
	);

	rebuildSourceControlsLayout(visible);
	if(schemeManager != nullptr)
		refreshSchemePresentation();

	advancedButton->setVisible(visible);
	fullscreenButton->setVisible(visible);
	advancedPanel->setVisible(visible);
	if(visible)
	{
		setSizeGripEnabled(true);
		setMinimumSize(760, 480);
		setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
		if(!isFullScreen())
			updateWindowResizeCapabilities(true);
		if(layout() != nullptr)
			layout()->activate();
		if(!isMaximized() && !isFullScreen())
		{
			resize(
				std::max(expandedWindowSize.width(), 1000),
				std::max(expandedWindowSize.height(), 680)
			);
			if(QScreen * currentScreen = screen())
			{
				const QRect available = currentScreen->availableGeometry();
				const QRect frame = frameGeometry();
				int newX = frame.left();
				int newY = frame.top();
				if(frame.right() > available.right())
					newX = std::max(available.left(), available.right() - frame.width() + 1);
				if(frame.bottom() > available.bottom())
					newY = std::max(available.top(), available.bottom() - frame.height() + 1);
				if(newX != frame.left() || newY != frame.top())
					move(newX, newY);
			}
		}
		if(diagnosticTabs->currentWidget() == logPanel && uiLogViewDirty)
		{
			uiLogViewDirty = false;
			rebuildUiLogView();
		}
		else if(
			diagnosticTabs->currentWidget() == generationScopePanel
			&& pendingPackStatusRefresh
		)
		{
			pendingPackStatusRefresh = false;
			refreshGenerationStatusAsync();
		}
		refreshDiagnostics();
	}
	else
	{
		if(isFullScreen() || isMaximized())
		{
			wasMaximizedBeforeFullScreen = false;
			showNormal();
		}
		setSizeGripEnabled(false);
		setMinimumSize(0, 0);
		setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
		if(layout() != nullptr)
			layout()->activate();
		const int compactWidth = std::max(
			520,
			layout() != nullptr ? layout()->minimumSize().width() : 520
		);
		const int compactHeight = std::max(
			minimumSizeHint().height(),
			sizeHint().height()
		);
		setFixedSize(compactWidth, compactHeight);
		updateWindowResizeCapabilities(false);
	}
	updateFullscreenButtonState();
}

void HighResModDialog::closeEvent(QCloseEvent * event)
{
	if(deletionRunning)
	{
		logGlobal->warn("Qt GUI close postponed: archive deletion is still running");
		event->ignore();
		setStatusText(tr("Archive deletion is still running."));
		return;
	}
	resourceInfoTimer->stop();
	previewTimer->stop();
	if(selectionLocked)
		cancelGeneration();
	QDialog::closeEvent(event);
}
