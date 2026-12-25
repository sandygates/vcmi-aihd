/*
 * HighResWidgets.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVector>

#include <array>
#include <functional>
#include <optional>

class QListWidget;
class QComboBox;
class QMimeData;
class QPushButton;
class QResizeEvent;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QTimer;
class QToolButton;

namespace HighResUi
{
inline constexpr int GroupIndexRole = Qt::UserRole;
inline constexpr int NodePathRole = Qt::UserRole + 1;
inline constexpr int TotalResourcesRole = Qt::UserRole + 2;
inline constexpr int GeneratedResourcesRole = Qt::UserRole + 3;
inline constexpr int StatusReadyRole = Qt::UserRole + 4;
inline constexpr int GroupNameRole = Qt::UserRole + 5;
inline constexpr int FolderNameRole = Qt::UserRole + 6;
inline constexpr int ResourceRowRole = Qt::UserRole + 7;
inline constexpr int DisabledCheckboxRole = Qt::UserRole + 8;
inline constexpr int UnavailableResourcesRole = Qt::UserRole + 9;
inline constexpr int TreeCheckStateRole = Qt::UserRole + 10;
inline constexpr char ResourceMimeType[] = "application/x-vcmi-highres-resources";
inline constexpr char TreeNodeMimeType[] = "application/x-vcmi-highres-tree-node";

enum class TreeCheckVisualState
{
	Ready = 0,
	Selected,
	PartialSelected,
	Generated,
	PartialGenerated,
	PartialGeneratedDisabled,
	Disabled,
};
}

struct PerformanceChartSample
{
	qint64 timestampMs = 0;
	double cpuPercent = -1.0;
	double memoryPercent = -1.0;
	double memoryUsedMb = -1.0;
	double memoryTotalMb = -1.0;
	double gpuPercent = -1.0;
	double vramBandwidthPercent = -1.0;
	double vramUsedPercent = -1.0;
	double vramUsedMb = -1.0;
	double vramTotalMb = -1.0;
	double generationSpeedPerMin = -1.0;
	double cacheFileCount = -1.0;
	double cacheSizeMb = -1.0;
	double gpuPowerWatts = -1.0;
	double gpuPowerLimitWatts = -1.0;
	double gpuTempC = -1.0;
	double oomCount = -1.0;
	double residentOffPercent = -1.0;
	double blocksToSwap = -1.0;
	double cpuDecodePercent = -1.0;
	double cpuDecodeCount = -1.0;
	double batchSize = -1.0;
	double torchVramAllocatedGb = -1.0;
	double torchVramReservedGb = -1.0;
	double stepSeconds = -1.0;
	double vaeDecodeSeconds = -1.0;
};

/// Rolling line chart for live generation resource utilization and SeedVR2 telemetry.
class PerformanceChartWidget final : public QWidget
{
	Q_OBJECT

public:
	explicit PerformanceChartWidget(QWidget * parent = nullptr);

	void addSample(const PerformanceChartSample & sample);
	void clear();
	void retranslateUi();

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void changeEvent(QEvent * event) override;
	void resizeEvent(QResizeEvent * event) override;

private:
	struct RangeAccumulator
	{
		qint64 bucketMs = 1;
		qint64 currentBucketStart = -1;
		std::array<double, 15> sums{};
		std::array<int, 15> counts{};
		std::array<double, 7> maxValues{};
		std::array<bool, 7> hasMaxValues{};
		double lastMemoryTotalMb = -1.0;
		double lastVramTotalMb = -1.0;
		double lastGpuPowerLimitWatts = -1.0;
		QVector<PerformanceChartSample> buckets;
	};

	class CanvasWidget;

	struct InfoIconHit
	{
		int panelIndex = -1;
		QRectF hitRect;
		QString tooltip;
	};

	void paintCanvas(QPainter & painter, const QRect & bounds, int hoveredInfoIndex) const;
	std::optional<InfoIconHit> infoIconAt(const QRect & bounds, const QPointF & position) const;
	void updateCanvasSize();
	void applySeriesVisibilityPreset(const std::array<bool, 18> & visibility);
	void updateSeriesButtonLabel();
	void saveSeriesVisibility() const;
	void loadSeriesVisibility();
	int visibleSeriesCount() const;

	static constexpr int maximumSamples = 120;
	QVector<PerformanceChartSample> rawSamples;
	std::array<RangeAccumulator, 3> averagedRanges;
	std::array<bool, 18> seriesVisible{};
	QLabel * summaryLabel = nullptr;
	QPushButton * allSeriesButton = nullptr;
	QPushButton * hardwareSeriesButton = nullptr;
	QPushButton * seedvr2SeriesButton = nullptr;
	QPushButton * noneSeriesButton = nullptr;
	QToolButton * seriesSelectorButton = nullptr;
	QListWidget * seriesList = nullptr;
	QComboBox * rangeSelector = nullptr;
	QScrollArea * scrollArea = nullptr;
	CanvasWidget * canvas = nullptr;
	QTimer * refreshTimer = nullptr;
	int rangeIndex = 0;
};

/// Resource table that exports selected rows through a custom MIME payload.
class ResourceTableWidget : public QTableWidget
{
public:
	using QTableWidget::QTableWidget;

	void setMimeDataFactory(std::function<QMimeData *()> factory);

protected:
	void startDrag(Qt::DropActions) override;

private:
	std::function<QMimeData *()> mimeDataFactory;
};

/// Item delegate that prevents selection focus decoration from obscuring row state.
class FocuslessItemDelegate : public QStyledItemDelegate
{
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	void initStyleOption(QStyleOptionViewItem * option, const QModelIndex & index) const override;
};

/// Tree delegate that renders Main-page checkbox states without disabling row text.
class SelectionTreeDelegate : public QStyledItemDelegate
{
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	void initStyleOption(QStyleOptionViewItem * option, const QModelIndex & index) const override;
	void paint(QPainter * painter, const QStyleOptionViewItem & option, const QModelIndex & index) const override;
	QSize sizeHint(const QStyleOptionViewItem & option, const QModelIndex & index) const override;
};

/// Resource tree with checkbox locking and resource or node drag-and-drop handlers.
class SelectionTreeWidget : public QTreeWidget
{
public:
	using QTreeWidget::QTreeWidget;

	void setCheckboxLocked(bool locked);
	void setResourceDropHandlers(
		std::function<bool(QTreeWidgetItem *)> canDrop,
		std::function<void(QTreeWidgetItem *, const QStringList &)> drop
	);
	void setNodeDropHandler(std::function<bool(QTreeWidgetItem *, QTreeWidgetItem *, bool)> drop);

protected:
	void keyPressEvent(QKeyEvent * event) override;
	void mousePressEvent(QMouseEvent * event) override;
	void mouseReleaseEvent(QMouseEvent * event) override;
	void startDrag(Qt::DropActions) override;
	void dragEnterEvent(QDragEnterEvent * event) override;
	void dragMoveEvent(QDragMoveEvent * event) override;
	void dropEvent(QDropEvent * event) override;

private:
	bool canDropTreeNode(const QTreeWidgetItem * source, const QTreeWidgetItem * target) const;
	bool dropAfter(const QTreeWidgetItem * source, const QTreeWidgetItem * target, const QDropEvent * event) const;
	static QPoint eventPosition(const QDragMoveEvent * event);
	static QPoint eventPosition(const QDropEvent * event);

	bool checkboxLocked = false;
	std::function<bool(QTreeWidgetItem *)> canDropHandler;
	std::function<void(QTreeWidgetItem *, const QStringList &)> dropHandler;
	std::function<bool(QTreeWidgetItem *, QTreeWidgetItem *, bool)> nodeDropHandler;
	QTreeWidgetItem * draggedNode = nullptr;
};

/// Image label that supports split previews and interactive split positioning.
class PreviewLabel : public QLabel
{
public:
	explicit PreviewLabel(QWidget * parent = nullptr);
	PreviewLabel(const QString & text, QWidget * parent = nullptr);

	void setRegularPreview(const QPixmap & pixmap);
	void setSplitImages(const QPixmap & left, const QPixmap & right);
	void clearSplitImages();
	bool hasPreview() const;
	bool hasSplitPreview() const;
	const QPixmap & splitLeftPreview() const;
	const QPixmap & splitRightPreview() const;
	QPixmap regularPreview() const;
	void copyPreviewFrom(const PreviewLabel & source);
	void setSplitPosition(qreal position);
	void setDoubleClickHandler(std::function<void()> handler);

protected:
	void paintEvent(QPaintEvent * event) override;
	void mousePressEvent(QMouseEvent * event) override;
	void mouseMoveEvent(QMouseEvent * event) override;
	void mouseReleaseEvent(QMouseEvent * event) override;
	void mouseDoubleClickEvent(QMouseEvent * event) override;
	void leaveEvent(QEvent * event) override;

private:
	static constexpr qreal splitHitHalfWidth = 5.0;

	QRect contentRect() const;
	static QPointF mousePosition(const QMouseEvent * event);
	void updateSplitPosition(qreal x);
	int splitX() const;
	bool isInSplitHitArea(const QPointF & position) const;
	void updateCursor(const QPointF & position);

	QPixmap splitLeft;
	QPixmap splitRight;
	qreal splitPosition = 0.5;
	bool splitEnabled = false;
	bool dragging = false;
	std::function<void()> doubleClickHandler;
};

/// Handles mouse panning and wheel zoom on the preview scroll area.
class PreviewInteractionFilter : public QObject
{
public:
	PreviewInteractionFilter(QScrollArea * scrollArea, QSpinBox * zoom, QObject * parent);

protected:
	bool eventFilter(QObject * watched, QEvent * event) override;

private:
	static QPoint globalMousePosition(const QMouseEvent * event);

	QScrollArea * scrollArea;
	QSpinBox * zoom;
	QPoint lastMousePosition;
	bool panning = false;
};

/// Frame navigation and playback controls shared by embedded and popup previews.
class PreviewPlaybackControls : public QWidget
{
public:
	explicit PreviewPlaybackControls(QWidget * parent = nullptr);

	void setFrameCount(int count);
	void setFrameIndex(int index);
	void setPlaying(bool playing);

	QToolButton * previousFrameButton;
	QToolButton * playPauseButton;
	QToolButton * nextFrameButton;
	QToolButton * stopButton;
	QLabel * frameLabel;
	QSpinBox * frameSpin;
	QLabel * intervalLabel;
	QSpinBox * intervalSpin;
	QLabel * rateLabel;

private:
	void updateRateLabel();
};

/// Composite preview panel with mode controls, scrolling, and playback widgets.
class PreviewPanel : public QFrame
{
public:
	PreviewPanel(
		QWidget * parent = nullptr,
		QScrollArea * existingScrollArea = nullptr,
		PreviewLabel * existingLabel = nullptr,
		QListWidget * existingSelectionList = nullptr,
		QSpinBox * existingZoom = nullptr,
		QPushButton * existingOriginal = nullptr,
		QPushButton * existingOriginalScaled = nullptr,
		QPushButton * existingHd = nullptr,
		QPushButton * existingSplit = nullptr,
		QPushButton * existingSideBySide = nullptr,
		PreviewPlaybackControls * existingPlayback = nullptr
	);

	void showSinglePreview();
	void showMultiplePreview();
	std::array<QPushButton *, 5> modeButtons() const;

	QScrollArea * scrollArea;
	PreviewLabel * label;
	QListWidget * selectionList;
	QStackedWidget * previewStack;
	QSpinBox * zoom;
	QPushButton * originalButton;
	QPushButton * originalScaledButton;
	QPushButton * hdButton;
	QPushButton * splitButton;
	QPushButton * sideBySideButton;
	PreviewPlaybackControls * playback;
};

/// Header view that exposes a selectable check state for resource table columns.
class CheckableHeaderView : public QHeaderView
{
public:
	explicit CheckableHeaderView(Qt::Orientation orientation, QWidget * parent = nullptr);

	void setToggleHandler(std::function<void(Qt::CheckState)> handler);
	void setCheckEnabled(bool enabled);
	void setCheckState(Qt::CheckState state);

protected:
	void mousePressEvent(QMouseEvent * event) override;

private:
	static QPoint mousePosition(const QMouseEvent * event);
	void updateLabel();

	std::function<void(Qt::CheckState)> toggleHandler;
	Qt::CheckState checkState = Qt::Unchecked;
	bool checkEnabled = false;
};

/// Progress bar that renders status text and elapsed/remaining generation metrics.
class ProgressBar : public QProgressBar
{
public:
	explicit ProgressBar(QWidget * parent = nullptr);

	void setStatusText(const QString & status);
	void setGenerationMetrics(const QString & elapsed, const QString & center, const QString & remaining);
	void clearGenerationMetrics();

protected:
	void paintEvent(QPaintEvent * event) override;

private:
	QString statusText;
	QString elapsedText;
	QString centerText;
	QString remainingText;
	bool metricsVisible = false;
};
