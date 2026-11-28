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
#include "../generation/HighResGenerationController.h"
#include "../preview/HighResPreviewModel.h"
#include "../resources/HighResResourceModel.h"

#include <QDateTime>
#include <QElapsedTimer>

class QCheckBox;
class QComboBox;
class QEvent;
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
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class CheckableHeaderView;
class AnimationMappingEditorServer;
class PreviewLabel;
class PreviewPanel;
class PreviewPlaybackControls;
class ProgressBar;

/// Main high-resolution generator window. Controllers own domain state; the dialog
/// coordinates widgets, user actions, and controller signals.
class HighResModDialog : public QDialog
{
	Q_OBJECT

public:
	explicit HighResModDialog(QWidget * parent = nullptr);
	~HighResModDialog() override;

protected:
	void closeEvent(QCloseEvent * event) override;
	bool eventFilter(QObject * watched, QEvent * event) override;

private slots:
	void scalesChanged();
	void startGeneration();
	void cancelGeneration();
	void updateProgress(int percent, const QString & status);
	void updateProgressDetails(int completed, int total, qint64 remainingMs, double acceleration);
	void generationFinished(const QString & modId);
	void generationFailed(const QString & message);
	void generationCanceled();
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);

private:
	using EPreviewMode = HighResPreviewModel::Mode;

	using ResourceTreeFolder = HighResResourceModel::Folder;
	using ResourceTreeGroup = HighResResourceModel::Group;

	HighResModGenerator::EAlgorithm selectedAlgorithm() const;
	std::vector<int> selectedScales() const;
	HighResModGenerator::EFaceRestorationDevice selectedFaceRestorationDevice() const;
	QString defaultBackendPath() const;
	void initializeResourceTree();
	QString resourceTreePath() const;
	bool loadResourceTree();
	void saveResourceTree();
	void buildFallbackResourceTree();
	void regroupMainMenuResources();
	void appendUnmappedResources(const QSet<QString> & assignedResources);
	void refreshGenerationExcludedResources();
	ResourceTreeFolder * nodeForPath(int groupIndex, const QVariantList & path);
	const ResourceTreeFolder * nodeForPath(int groupIndex, const QVariantList & path) const;
	void rebuildResourceTreeWidget();
	ResourceTreeFolder * folderForItem(QTreeWidgetItem * item);
	const ResourceTreeFolder * folderForItem(const QTreeWidgetItem * item) const;
	std::vector<ResourcePath> resourcesForTreeItem(const QTreeWidgetItem * item) const;
	std::vector<ResourcePath> selectedResources() const;
	void resourceSearchTextChanged(const QString & text);
	void applyResourceSearch();
	void clearResourceList();
	void showResourceList(const std::vector<ResourcePath> & resources, const QString & emptyText);
	void selectCategoryInTree(const ResourcePath & resource);
	void categoryItemChanged(QTreeWidgetItem * item);
	void categorySelected(QTreeWidgetItem * current, QTreeWidgetItem * previous);
	void selectAllTreeResources();
	void selectRecommendedTreeResources();
	void clearTreeSelection();
	void showResourceTreeContextMenu(const QPoint & position);
	void addResourceTreeGroup();
	void addResourceTreeFolder(QTreeWidgetItem * groupItem, const QString & name);
	void renameResourceTreeItem(QTreeWidgetItem * item);
	void deleteResourceTreeItem(QTreeWidgetItem * item);
	void updateResourceTreeItemLabel(QTreeWidgetItem * item);
	bool reorderResourceTreeItem(QTreeWidgetItem * source, QTreeWidgetItem * target, bool after);
	void treeResourcesDropped(QTreeWidgetItem * item, const QStringList & resourceKeys);
	void updateSelectionFromTreeItem(QTreeWidgetItem * item);
	void updateCategoryTreeWidth();
	void updateResourceTableWidths();
	void updateResourceTableHeaderState();
	void setVisibleResourcesSelected(bool selected);
	void updateCsvColumnWidths();
	void updateThreeColumnLayout();
	void updateTreeSelectionStates();
	void syncResourceRow(int row);
	void loadNextResourceInfo();
	void resourceSelectionChanged();
	std::vector<ResourcePath> selectedTableResources() const;
	void generateSelectedTableResources();
	void deleteSelectedTableResources();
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
	void updateEstimateLabel();
	void updateResourceRow(int row, const HighResModGenerator::ResourceInfo & info);
	void scheduleEstimate();
	void updateEstimate();
	bool checkAvailableDiskSpace(qint64 estimatedBytes);
	void refreshGenerationStatus();
	void refreshDiagnostics();
	QTreeWidgetItem * categoryItemForResource(const ResourcePath & resource) const;
	void updateStartButtonState();
	void multithreadingToggled(bool checked);
	void setStatusText(const QString & status);
	void logStartupInfo(const QString & message) const;
	void benchmarkPerformance();
	void chooseWorkerExecutable();
	void openAnimationMappingEditor();
	void setBusy(bool busy);
	void setSelectionLocked(bool locked);
	quint8 generatedScaleMaskForResource(const ResourcePath & resource);
	QStringList generatedPreviewPaths(const ResourcePath & resource, const HighResModGenerator::GeneratedResourceInfo & generated) const;
	QImage originalPreviewImage(int frameIndex, int factor);
	QImage generatedPreviewImage(int frameIndex);
	void updatePreviewModeButtons(bool generatedAvailable);

	std::unique_ptr<HighResGenerationController> generationController;
	std::unique_ptr<HighResPreviewModel> previewModel;
	std::unique_ptr<HighResResourceModel> resourceModel;
	QToolButton * workerPathButton;
	QCheckBox * scale2CheckBox;
	QCheckBox * scale3CheckBox;
	QCheckBox * scale4CheckBox;
	QCheckBox * multithreadCheckBox;
	QCheckBox * faceRestorationCheckBox;
	QComboBox * faceRestorationDeviceComboBox;
	QPushButton * saveTreeButton;
	QPushButton * animationMappingButton;
	AnimationMappingEditorServer * animationMappingServer = nullptr;
	QPushButton * selectAllTreeButton;
	QPushButton * selectRecommendedTreeButton;
	QPushButton * clearTreeSelectionButton;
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
	QPlainTextEdit * logView;
	QTableWidget * csvTable;

	QTimer * resourceInfoTimer;
	QTimer * previewTimer;
	QTimer * monitorTimer;
	QTimer * estimateTimer;
	QTimer * treeRefreshTimer;
	QTimer * searchTimer;
	QTimer * selectionPreviewTimer;
	QTimer * resourcePreviewTimer;
	QTreeWidgetItem * allResourcesRoot = nullptr;
	bool selectionLocked = false;
	QString currentStatus;
};
