/*
 * HighResModDialog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "StdInc.h"

#include "../../core/generation/HighResModGenerator.h"
#include "../common/HighResDialogHelpers.h"
#include "../generation/HighResGenerationController.h"
#include "../mappings/HighResMappingModel.h"
#include "../preview/HighResPreviewModel.h"
#include "../resources/HighResResourceModel.h"

#include <QByteArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

class QCheckBox;
class QComboBox;
class QEvent;
class QGridLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPoint;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QTableWidget;
class QTabWidget;
class QThread;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class CheckableHeaderView;
class HighResModCatalog;
class HighResGuiLogTarget;
class HighResSchemeDialog;
class HighResSchemeManager;
class CResourceHandler;
class AnimationMappingEditorServer;
class CutoutBoundaryEditorServer;
class DefPairingEditorServer;
class HighResContourEditorModule;
class HighResGuiEditorServer;
class HighResWebServer;
struct HighResWebResponse;
class PreviewLabel;
class PreviewPanel;
class PreviewPlaybackControls;
class PerformanceChartWidget;
class ProgressBar;

namespace HighResUi
{
class HighResMappingModel;
}

/// Main high-resolution generator window. Controllers own domain state; the dialog
/// coordinates widgets, user actions, and controller signals.
class HighResModDialog : public QDialog
{
	Q_OBJECT

public:
	explicit HighResModDialog(
		QWidget * parent = nullptr,
		bool startInAdvancedMode = false
	);
	~HighResModDialog() override;
	void initializeVcmi();
	void setAdvancedPanelVisible(bool visible);

protected:
	void changeEvent(QEvent * event) override;
	void closeEvent(QCloseEvent * event) override;
	bool eventFilter(QObject * watched, QEvent * event) override;

private slots:
	void scalesChanged();
	void generationOptionsChanged();
	void startGeneration();
	void cancelGeneration();
	void updateProgress(int percent, const QString & status);
	void updateProgressDetails(int completed, int total, qint64 remainingMs, double acceleration);
	void generationFinished(const QString & modId);
	void generationFailed(const QString & message);
	void generationCanceled();
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);
	void resourcePackGenerated();

private:
	using EPreviewMode = HighResPreviewModel::Mode;

	using ResourceTreeFolder = HighResResourceModel::Folder;
	using ResourceTreeGroup = HighResResourceModel::Group;

	struct SourceModGroup
	{
		QString id;
		QString name;
		QString outputDirectory;
	};

	struct EffectiveGenerationSelection
	{
		std::vector<ResourcePath> directResources;
		std::vector<HighResUi::HighResMappingDefinition> mappings;
		size_t activeMappingGroupCount = 0;
		std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig> refines;
		std::vector<ResourcePath> allTargetResources;
	};

	HighResModGenerator::EAlgorithm selectedAlgorithm() const;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> selectedResourceAlgorithms() const;
	std::vector<int> selectedScales() const;
	bool isCategoryTreeEnabled() const;
	bool isMappingEnabled() const;
	bool isPostProcessingEnabled() const;
	EffectiveGenerationSelection effectiveGenerationSelection() const;
	QWidget * createGenerationScopeTab();
	void rebuildMappingScopeTree();
	void rebuildPostProcessingScopeTree();
	void updateGenerationScopeSummaries();
	void updateGenerationScopeEnabledState();
	void mappingScopeItemChanged(QTreeWidgetItem * item, int column);
	void postProcessingScopeItemChanged(QTreeWidgetItem * item, int column);
	void loadPostProcessingSelection();
	void savePostProcessingSelection() const;
	QString defaultRealEsrganModelDirectory() const;
	void initializeSourceModCombo();
	void beginVcmiInitialization();
	void finishVcmiFilesystemInitialization(
		std::unique_ptr<HighResModCatalog> catalog,
		const QString & error
	);
	void initializeMappingsStage();
	void loadMappingsForSource();
	void initializeCatalogStage();
	void finishCatalogLoadStage(
		quint64 generation,
		QElapsedTimer catalogTimer,
		int totalResources,
		const QString & treeSource,
		bool generatedTree
	);
	void failVcmiInitialization(const QString & error);
	void setStartupStage(
		int percent,
		const QString & status,
		bool indeterminate = false
	);
	void sourceModChanged(int index);
	void sourceConfigChanged(int index);
	void refreshSourceConfigCombo(const QString & preferredConfig = {});
	void refreshSourceConfigLabels();
	void reloadResourceCatalog();
	bool activateSelectedSource(
		std::vector<SourceModGroup> & groups,
		std::map<ResourcePath, QString> & resourceGroups,
		std::map<ResourcePath, QString> & resourceOutputDirectories,
		std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> & resourceSources,
		std::unique_ptr<CResourceHandler> & filesystem,
		QString & error
	);
	void clearResourceSourceState(bool keepSourceLocations = false);
	bool isDataSourceSelected() const;
	QString selectedSourceModId() const;
	QString selectedConfigName() const;
	QString selectedSourceDirectoryName() const;
	std::set<QString> selectedSourceSubmodDirectories() const;
	QString generatedModPathForSelection(HighResModGenerator::EAlgorithm algorithm) const;
	QString generatedModIdForSelection(HighResModGenerator::EAlgorithm algorithm) const;
	void updateSessionPaths();
	void initializeResourceTree();
	QString resourceTreePath() const;
	QString processingDirectoryPath() const;
	bool loadResourceTree();
	void loadProcessingProfiles();
	void syncProcessingBindingsFromProfiles();
	void saveResourceTree();
	bool writeResourceTree(QString & error);
	bool writeProcessingProfile(
		const HighResResourceModel::ProcessingProfile & profile,
		QString & error
	);
	bool writeAllProcessingProfiles(QString & error);
	bool assignFolderProcessingProfile(
		const QStringList & folderPath,
		const QString & profileName,
		QString & error
	);
	bool assignResourcesProcessingProfile(
		const std::vector<ResourcePath> & resources,
		const QString & profileName,
		QString & error
	);
	struct DefAnimationAutoDetectChange
	{
		ResourcePath resource;
		bool previousAnimation = false;
		bool animation = false;
		QString kind;
		int frameCount = 0;
		int groupCount = 0;
		QString reason;
	};
	struct DefAnimationAutoDetectResult
	{
		int totalDefCount = 0;
		int classifiedCount = 0;
		int skippedCount = 0;
		std::vector<DefAnimationAutoDetectChange> changes;
	};

	void buildFallbackResourceTree();
	void classifyFallbackDefAnimations();
	DefAnimationAutoDetectResult autoDetectDefAnimations(
		bool applyChanges = true,
		bool storeDefaultOverrides = false
	);
	void regroupMainMenuResources();
	void refreshUnmappedResources();
	void refreshGenerationExcludedResources();
	static bool isReservedResourceTreeName(const QString & name);
	ResourceTreeFolder * nodeForPath(int groupIndex, const QVariantList & path);
	const ResourceTreeFolder * nodeForPath(int groupIndex, const QVariantList & path) const;
	void rebuildResourceTreeWidget();
	ResourceTreeFolder * folderForItem(QTreeWidgetItem * item);
	const ResourceTreeFolder * folderForItem(const QTreeWidgetItem * item) const;
	std::vector<ResourcePath> resourcesForTreeItem(const QTreeWidgetItem * item, bool recursive = true) const;
	std::vector<ResourcePath> selectedResources() const;
	void resourceSearchTextChanged(const QString & text);
	void applyResourceSearch();
	void clearResourceList();
	void showResourceList(const std::vector<ResourcePath> & resources, const QString & emptyText);
	void selectCategoryInTree(const ResourcePath & resource);
	void categoryItemChanged(QTreeWidgetItem * item);
	void categorySelected(QTreeWidgetItem * current, QTreeWidgetItem * previous);
	void selectRecommendedTreeResources();
	void showResourceTreeContextMenu(const QPoint & position);
	void addResourceTreeGroup();
	void addResourceTreeFolder(QTreeWidgetItem * groupItem, const QString & name);
	void renameResourceTreeItem(QTreeWidgetItem * item);
	void deleteResourceTreeItem(QTreeWidgetItem * item);
	void updateResourceTreeItemLabel(QTreeWidgetItem * item);
	bool reorderResourceTreeItem(QTreeWidgetItem * source, QTreeWidgetItem * target, bool after);
	void treeResourcesDropped(QTreeWidgetItem * item, const QStringList & resourceKeys);
	void updateSelectionFromTreeItem(
		QTreeWidgetItem * item,
		const std::vector<ResourcePath> & resources
	);
	void updateCategoryTreeWidth();
	void updateResourceTableWidths();
	void updateResourceTableHeaderState();
	void copyTableSelection(QTableWidget * table);
	void setVisibleResourcesSelected(bool selected);
	void updateCsvColumnWidths();
	void updateHttpAccessColumnWidths();
	void updateThreeColumnLayout();
	void updateTreeSelectionStates();
	void syncResourceRow(int row);
	void updateResourceTypeCell(int row);
	void loadNextResourceInfo();
	void resourceSelectionChanged();
	std::vector<ResourcePath> selectedTableResources() const;
	void generateSelectedTableResources();
	void deleteSelectedTableResources();
	void deleteResources(
		const std::vector<ResourcePath> & resources,
		bool askForConfirmation = true
	);
	void appendDeletionLog(const QString & message);
	void resourceSelected(int row, int column);
	void showMultipleResourcePreview(const QList<int> & rows);
	void loadNextSelectionPreview();
	void clearSelectionPreview();
	void copySelectedResourcePath();
	void openPreviewWindow();
	void showPreviewFrame();
	void renderPreviewFrame(bool advanceFrame);
	void centerPreviewView();
	void setPreviewMode(int mode);
	void setPreviewFrame(int frameIndex);
	void stepPreviewFrame(int delta);
	void setPreviewPlaying(bool playing);
	void updatePreviewPlaybackControls();
	void updateElapsedTime();
	void scheduleProgressUiFlush();
	void flushProgressUi();
	void updateEstimateLabel();
	void updateResourceRow(int row, const HighResModGenerator::ResourceInfo & info);
	void scheduleEstimate();
	void updateEstimate();
	void updateEstimateSync();
	QString availableDiskSpaceError(
		const EffectiveGenerationSelection & selection,
		const std::map<ResourcePath, HighResModGenerator::EAlgorithm> & resourceAlgorithms,
		const std::set<HighResModGenerator::EAlgorithm> & targetAlgorithms
	) const;
	void refreshGenerationStatus();
	void refreshGenerationStatusAsync();
	void refreshDiagnostics();
	void refreshSpeedStatsTable();
	void refreshHttpAccessTable();
	double sampleGenerationSpeedPerMin(qint64 nowMs);
	void resetGenerationSpeedTracking();
	QTreeWidgetItem * categoryItemForResource(const ResourcePath & resource) const;
	void updateStartButtonState();
	void setStatusText(const QString & status);
	void logStartupInfo(const QString & message) const;
	void appendUiLog(int level, const QString & message);
	void flushUiLogs();
	void rebuildUiLogView();
	void benchmarkPerformance();
	void openSchemeManager();
	void refreshSchemePresentation();
	void chooseWorkerExecutable();
	void openAnimationMappingEditor();
	void openDefPairingEditor();
	void openMappingSelection(std::optional<ResourcePath> initialSource = std::nullopt);
	QString openCutoutBoundaryEditor(
		const ResourcePath & source,
		int frame = 0,
		bool showDialogs = true,
		bool openInBrowser = true
	);
	QString openManualContourEditor(
		const QString & mappingName,
		const QString & pair,
		int frame
	);
	bool ensureWebServer(QString & error);
	void openAdvancedGui();
	QString startGenerationInternal(bool confirmExistingMod, bool fromWeb);
	QJsonObject guiRequest(
		const QString & action,
		const QJsonObject & payload,
		int & status
	);
	QJsonObject guiRequestForCurrentSource(
		const QString & action,
		const QJsonObject & payload,
		int & status
	);
	struct WebSourceContext
	{
		QString sourceId;
		QString configName;
		QString sourceModId;
		QString sourceDirectory;
		QString sourceLabel;
		int sourceIndex = 0;
		std::vector<SourceModGroup> sourceModGroups;
		std::shared_ptr<CResourceHandler> sourceFilesystem;
		std::unique_ptr<HighResResourceModel> resourceModel;
		std::unique_ptr<HighResUi::HighResMappingModel> mappingModel;
		QString previewResourceId;
		QVector<QImage> previewFrames;
		std::vector<HighResModGenerator::ResourceFrameReference>
			previewFrameReferences;
		QByteArray previewSourceData;
		QStringList previewGeneratedPaths;
		int previewGeneratedFactor = 1;
	};
	WebSourceContext currentWebSourceContextSnapshot() const;
	QString webSourceContextKey(
		const QString & sourceId,
		const QString & configName
	) const;
	bool switchWebSourceContext(
		const QString & sourceId,
		const QString & configName
	);
	QJsonArray guiResourceTreeGroups(
		QHash<QString, ResourcePath> & resources
	) const;
	QJsonObject guiGenerationState() const;
	std::optional<ResourcePath> guiResourceById(const QString & id) const;
	std::vector<ResourcePath> guiResourcesByIds(const QJsonArray & ids) const;
	QJsonArray guiSelectedResourceIds() const;
	QJsonObject guiResourceMetadata(const QJsonObject & payload, int & status);
	QJsonObject guiResourceDetail(const QJsonObject & payload, int & status);
	struct GuiPreviewSnapshot;

	QJsonObject guiBootstrapOffThread(const QJsonObject & payload, int & status);
	QJsonObject guiResourceMetadataOffThread(
		const QJsonObject & payload,
		int & status
	);
	QJsonObject guiResourceDetailOffThread(
		const QJsonObject & payload,
		int & status,
		std::shared_ptr<GuiPreviewSnapshot> * publishedSnapshot = nullptr,
		bool includePreviewDataUrl = true
	);
	QJsonObject guiPreviewOffThread(const QJsonObject & payload, int & status);
	QJsonObject guiPreviewSequenceOffThread(
		const QJsonObject & payload,
		int & status
	);
	QJsonObject guiAutoDetectAnimationsOffThread(
		const QJsonObject & payload,
		int & status
	);
	void guiBinaryRequest(
		const QString & action,
		const QJsonObject & payload,
		HighResWebResponse & response
	);
	std::shared_ptr<GuiPreviewSnapshot> lookupGuiPreviewSnapshot(
		const QString & cacheKey
	) const;
	std::shared_ptr<GuiPreviewSnapshot> ensureGuiPreviewSnapshot(
		const QString & mod,
		const QString & config,
		const QString & id,
		int & status,
		QString & error
	);
	QString publishGuiPreviewSnapshot(
		const QString & cacheKey,
		const ResourcePath & resource,
		const QSize & originalSize,
		const QSize & generatedSize,
		int generatedFactor,
		const QByteArray & sourceData,
		const std::vector<HighResModGenerator::ResourceFrameReference> & frameReferences,
		const QImage & firstFrame,
		int frameCount,
		const QStringList & generatedPaths,
		std::shared_ptr<GuiPreviewSnapshot> * published = nullptr,
		const QString & resourceIdOverride = {}
	);
	QString publishCurrentGuiPreviewSnapshot(
		const ResourcePath & resource,
		const QSize & originalSize,
		const QSize & generatedSize
	);
	void invalidateGuiPreviewSnapshots();
	QJsonObject guiPreviewRequest(const QJsonObject & payload, int & status);
	QJsonObject guiPreviewSequenceRequest(
		const QJsonObject & payload,
		int & status
	);
	QJsonObject guiPreviewFramePayload(
		const ResourcePath & resource,
		const QString & mode,
		int requestedFrame,
		int & status
	);
	QJsonObject guiTreeRequest(const QJsonObject & payload, int & status);
	QJsonObject guiResourceActionRequest(const QJsonObject & payload, int & status);
	void syncDefPairingResourceTree();
	void setBusy(bool busy);
	void setSelectionLocked(bool locked);
	std::vector<HighResModGenerator::ResourceGenerationStatusQuery>
	buildGenerationStatusQueries() const;
	void applyGenerationStatusCache(
		const std::map<ResourcePath, HighResModGenerator::ResourceGenerationStatus> & statuses,
		qint64 elapsedMs = -1
	);
	void primeGenerationStatusCache();
	void primeGenerationStatusCacheAsync(
		std::function<void()> onCompleted = {}
	);
	void applyDetectedGeneratedScales();
	quint8 generatedScaleMaskForResource(const ResourcePath & resource);
	qint64 generatedUpdatedAtForResource(const ResourcePath & resource);
	bool isResourceUnavailableForGeneration(const ResourcePath & resource);
	QStringList generatedPreviewPaths(
		const ResourcePath & resource,
		const HighResModGenerator::GeneratedResourceInfo & generated,
		const std::vector<HighResModGenerator::ResourceFrameReference> * knownReferences = nullptr
	) const;
	QImage originalPreviewImage(int frameIndex, int factor);
	QImage generatedPreviewImage(int frameIndex);
	void updatePreviewModeButtons(bool generatedAvailable);
	void populateLanguageCombo();
	void languageChanged(int index);
	void retranslateUi();
	void rebuildSourceControlsLayout(bool expanded);
	void updateOutputScaleRecommendationTooltip();
	void updateWindowResizeCapabilities(bool resizable);

	std::shared_ptr<CResourceHandler> sourceFilesystem;
	std::unique_ptr<HighResModCatalog> modCatalog;
	std::unique_ptr<HighResGenerationController> generationController;
	std::unique_ptr<HighResPreviewModel> previewModel;
	std::unique_ptr<HighResResourceModel> resourceModel;
	std::unique_ptr<HighResUi::HighResMappingModel> mappingModel;
	std::unique_ptr<HighResSchemeManager> schemeManager;
	QLabel * sourceLabel;
	QLabel * configLabel;
	QLabel * outputScalesLabel;
	QLabel * hintLabel;
	QLabel * logLevelLabel;
	QGridLayout * sourceControlsLayout;
	QWidget * generationControlsWidget;
	QComboBox * sourceModCombo;
	QComboBox * sourceConfigCombo;
	QComboBox * languageCombo;
	HighResSchemeDialog * schemesPanel;
	QCheckBox * scale2CheckBox;
	QCheckBox * scale3CheckBox;
	QCheckBox * scale4CheckBox;
	QToolButton * outputScaleInfoButton;
	HighResUi::RecommendedOutputScale recommendedOutputScale;
	QWidget * generationScopePanel;
	QCheckBox * categoryTreeEnabledCheckBox;
	QCheckBox * mappingEnabledCheckBox;
	QCheckBox * postProcessingEnabledCheckBox;
	QLabel * categoryScopeSummaryLabel;
	QLabel * mappingScopeSummaryLabel;
	QLabel * postProcessingScopeSummaryLabel;
	QTreeWidget * mappingScopeTree;
	QTreeWidget * postProcessingScopeTree;
	QPushButton * saveTreeButton;
	QPushButton * advancedButton;
	QPushButton * advancedToggleButton;
	QWidget * advancedPanel;
	std::unique_ptr<AnimationMappingEditorServer> animationMappingServer;
	std::unique_ptr<CutoutBoundaryEditorServer> cutoutBoundaryServer;
	std::unique_ptr<DefPairingEditorServer> defPairingServer;
	std::unique_ptr<HighResContourEditorModule> contourEditorModule;
	std::unique_ptr<HighResGuiEditorServer> guiEditorServer;
	std::unique_ptr<HighResWebServer> webServer;
	QTreeWidget * categoryTree;
	QTableWidget * resourceTable;
	QLineEdit * searchEdit;
	CheckableHeaderView * resourceTableHeader;
	QSplitter * resourceSplitter;
	PreviewPanel * previewPanel;
	QScrollArea * previewScrollArea;
	PreviewLabel * previewLabel;
	QListWidget * previewSelectionList;
	QSpinBox * previewZoom;
	QPushButton * previewOriginalButton;
	QPushButton * previewOriginalScaledButton;
	QPushButton * previewHdButton;
	QPushButton * previewSplitButton;
	QPushButton * previewSideBySideButton;
	PreviewPlaybackControls * previewPlaybackControls;
	QLabel * estimateLabel;
	ProgressBar * progressBar;
	QLabel * progressPercentLabel;
	QPushButton * startButton;
	QPushButton * cancelButton;
	QTabWidget * diagnosticTabs;
	QWidget * logPanel;
	PerformanceChartWidget * performanceChart;
	QComboBox * logLevelCombo;
	QPlainTextEdit * logView;
	QWidget * pipelineLogPanel;
	QPlainTextEdit * pipelineLogView;
	QTableWidget * speedStatsTable;
	QTableWidget * httpAccessTable;
	QTableWidget * csvTable;
	struct UiLogEntry
	{
		int level = ELogLevel::INFO;
		QString message;
	};
	struct SpeedProgressSample
	{
		qint64 timestampMs = 0;
		qint64 completedUnits = 0;
	};
	struct CategorySpeedStats
	{
		qint64 generatedCount = 0;
		qint64 skippedCount = 0;
		qint64 timedGeneratedCount = 0;
		qint64 totalUsSum = 0;
		qint64 upscaleTimedCount = 0;
		qint64 upscaleUsSum = 0;
		qint64 ioTimedCount = 0;
		qint64 ioUsSum = 0;
		qint64 outputBytesSum = 0;
		qint64 firstGeneratedMs = -1;
		qint64 lastGeneratedMs = -1;
	};
	QVector<UiLogEntry> uiLogEntries;
	int uiLogLevelThreshold = ELogLevel::INFO;
	qint64 lastHttpAccessSize = -1;
	QVector<SpeedProgressSample> speedProgressHistory;
	QString speedStatsCsvPath;
	qint64 speedStatsCsvOffset = 0;
	QStringList speedStatsCsvHeader;
	std::map<QString, CategorySpeedStats> speedStatsByCategory;

	QTimer * resourceInfoTimer;
	QTimer * previewTimer;
	QTimer * monitorTimer;
	QTimer * estimateTimer;
	QTimer * treeRefreshTimer;
	QTimer * searchTimer;
	QTimer * selectionPreviewTimer;
	QTimer * resourcePreviewTimer;
	QTimer * uiLogFlushTimer;
	QTimer * progressUiFlushTimer;
	HighResGuiLogTarget * guiLogTargetPtr = nullptr;
	QTreeWidgetItem * allResourcesRoot = nullptr;
	bool selectionLocked = false;
	bool uiLogViewDirty = false;
	bool pendingPackStatusRefresh = false;
	int pendingProgressPercent = 0;
	QString pendingProgressStatus;
	bool pendingProgressHasStatus = false;
	std::atomic_bool deletionRunning{false};
	bool sourceLoading = false;
	bool initialCatalogLoaded = false;
	bool vcmiInitializationStarted = false;
	int activeSourceIndex = 0;
	QString activeSourceModId;
	QString activeConfigName;
	QString activeSourceDirectory;
	QString activeSourceLabel;
	std::vector<SourceModGroup> sourceModGroups;
	std::map<QString, WebSourceContext> webSourceContexts;
	QThread * resourceDeletionThread = nullptr;
	QElapsedTimer vcmiInitializationTimer;
	QString currentStatus;
	bool generationStartedFromWeb = false;
	QString generationStatusError;
	bool deletionStartedFromWeb = false;
	QString deletionStatusError;
	QString guiPreviewResourceId;
	QVector<QImage> guiPreviewFrames;
	std::vector<HighResModGenerator::ResourceFrameReference>
		guiPreviewFrameReferences;
	QByteArray guiPreviewSourceData;
	QStringList guiPreviewGeneratedPaths;
	int guiPreviewGeneratedFactor = 1;
	mutable std::mutex guiPreviewSnapshotMutex;
	std::vector<std::shared_ptr<GuiPreviewSnapshot>> guiPreviewSnapshots;
	QThreadPool asyncTasksPool;
	std::shared_ptr<std::atomic<bool>> dialogAlive = std::make_shared<std::atomic<bool>>(true);
	QSet<QString> disabledPostProcessingKeys;
	bool updatingMappingScopeTree = false;
	bool updatingPostProcessingScopeTree = false;
	quint64 statusIndexGeneration = 0;
	quint64 estimateGeneration = 0;
	quint64 sourceLoadGeneration = 0;
	bool estimateUpToDate = false;
	bool advancedMode = false;
	QSize expandedWindowSize{1000, 680};
};
