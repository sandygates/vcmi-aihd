/*
 * HighResWidgetsStatus.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResWidgets.h"

#include "../dialog/HighResModDialog.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QComboBox>
#include <QDateTime>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

namespace
{
enum class SeriesKind
{
	Percent,
	SpeedPerMin,
	Watts,
	Celsius,
	CountCumulative,
	BlockSwap,
	PercentWithCount,
	BatchFrames,
	GigabytesPair,
	Seconds,
};

struct PerformanceSeries
{
	const char * key = "";
	QString label;
	QColor color;
	double PerformanceChartSample::* value;
	SeriesKind kind = SeriesKind::Percent;
	double fixedMax = 100.0;
	bool fillArea = false;
	double PerformanceChartSample::* secondary = nullptr;
	double PerformanceChartSample::* tertiary = nullptr;
};

constexpr int chartSeriesCount = 16;

std::array<PerformanceSeries, chartSeriesCount> buildPerformanceSeries()
{
	return {{
		{"cpu", PerformanceChartWidget::tr("CPU"), QColor(59, 130, 246), &PerformanceChartSample::cpuPercent, SeriesKind::Percent, 100.0, false},
		{"gpu", PerformanceChartWidget::tr("GPU"), QColor(34, 197, 94), &PerformanceChartSample::gpuPercent, SeriesKind::Percent, 100.0, false},
		{"gpu_power", PerformanceChartWidget::tr("GPU Power"), QColor(234, 88, 12), &PerformanceChartSample::gpuPowerWatts, SeriesKind::Watts, 0.0, false, &PerformanceChartSample::gpuPowerLimitWatts},
		{"gpu_temp", PerformanceChartWidget::tr("GPU Temp"), QColor(239, 68, 68), &PerformanceChartSample::gpuTempC, SeriesKind::Celsius, 100.0, false},
		{"vram_use", PerformanceChartWidget::tr("VRAM use"), QColor(6, 182, 212), &PerformanceChartSample::vramUsedPercent, SeriesKind::Percent, 100.0, false, &PerformanceChartSample::vramUsedMb, &PerformanceChartSample::vramTotalMb},
		{"ram_use", PerformanceChartWidget::tr("RAM use"), QColor(168, 85, 247), &PerformanceChartSample::memoryPercent, SeriesKind::Percent, 100.0, false, &PerformanceChartSample::memoryUsedMb, &PerformanceChartSample::memoryTotalMb},
		{"vram_bw", PerformanceChartWidget::tr("VRAM BW"), QColor(245, 158, 11), &PerformanceChartSample::vramBandwidthPercent, SeriesKind::Percent, 100.0, false},
		{"speed", PerformanceChartWidget::tr("Speed"), QColor(244, 63, 94), &PerformanceChartSample::generationSpeedPerMin, SeriesKind::SpeedPerMin, 0.0, false},
		{"oom", PerformanceChartWidget::tr("OOM"), QColor(220, 38, 38), &PerformanceChartSample::oomCount, SeriesKind::CountCumulative, 0.0, true},
		{"resident_off", PerformanceChartWidget::tr("Resident off"), QColor(249, 115, 22), &PerformanceChartSample::residentOffPercent, SeriesKind::Percent, 100.0, true},
		{"block_swap", PerformanceChartWidget::tr("BlockSwap"), QColor(99, 102, 241), &PerformanceChartSample::blocksToSwap, SeriesKind::BlockSwap, 32.0, true},
		{"cpu_decode", PerformanceChartWidget::tr("CPU decode"), QColor(217, 70, 239), &PerformanceChartSample::cpuDecodePercent, SeriesKind::PercentWithCount, 100.0, true, &PerformanceChartSample::cpuDecodeCount},
		{"batch", PerformanceChartWidget::tr("Batch"), QColor(20, 184, 166), &PerformanceChartSample::batchSize, SeriesKind::BatchFrames, 24.0, true},
		{"torch_vram", PerformanceChartWidget::tr("Torch VRAM"), QColor(14, 165, 233), &PerformanceChartSample::torchVramAllocatedGb, SeriesKind::GigabytesPair, 0.0, false, &PerformanceChartSample::torchVramReservedGb, &PerformanceChartSample::vramTotalMb},
		{"step_time", PerformanceChartWidget::tr("Step time"), QColor(132, 204, 22), &PerformanceChartSample::stepSeconds, SeriesKind::Seconds, 0.0, false},
		{"vae_decode", PerformanceChartWidget::tr("VAE decode"), QColor(202, 138, 4), &PerformanceChartSample::vaeDecodeSeconds, SeriesKind::Seconds, 0.0, false},
	}};
}

QIcon makeColorSwatchIcon(const QColor & color)
{
	QPixmap pixmap(10, 10);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setPen(Qt::NoPen);
	painter.setBrush(color);
	painter.drawRoundedRect(0, 0, 10, 10, 2, 2);
	return QIcon(pixmap);
}

int chooseYAxisIntervals(double yMax, double plotHeight, double minSpacing)
{
	if(std::abs(yMax - 32.0) < 0.01)
	{
		for(int intervals : std::array<int, 3>{{4, 2, 2}})
		{
			if(plotHeight / static_cast<double>(intervals) >= minSpacing)
				return intervals;
		}
		return 2;
	}
	if(std::abs(yMax - 24.0) < 0.01)
	{
		for(int intervals : std::array<int, 3>{{4, 3, 2}})
		{
			if(plotHeight / static_cast<double>(intervals) >= minSpacing)
				return intervals;
		}
		return 2;
	}
	const double exponent = yMax > 0.0 ? std::floor(std::log10(yMax)) : 0.0;
	const double mantissa = yMax > 0.0 ? yMax / std::pow(10.0, exponent) : 1.0;
	const bool isFiveLeading = std::abs(mantissa - 5.0) < 0.1;
	const std::array<int, 4> candidates = isFiveLeading
		? std::array<int, 4>{{10, 5, 2, 2}}
		: std::array<int, 4>{{10, 5, 4, 2}};
	for(int intervals : candidates)
	{
		if(plotHeight / static_cast<double>(intervals) >= minSpacing)
			return intervals;
	}
	return 2;
}

double niceAxisCeiling(double maxValue, double minCeiling = 2.0)
{
	if(maxValue <= 0.0)
		return std::max(minCeiling, 4.0);
	const double exponent = std::floor(std::log10(maxValue));
	const double base = std::pow(10.0, exponent);
	const double scaled = maxValue / base;
	double step = 10.0;
	if(scaled <= 1.0)
		step = 1.0;
	else if(scaled <= 2.0)
		step = 2.0;
	else if(scaled <= 5.0)
		step = 5.0;
	return std::max(minCeiling, step * base);
}

QString formatSpeedRate(double perMin)
{
	if(perMin < 0.0)
		return QStringLiteral("--");
	if(perMin >= 100.0)
		return QString::number(perMin, 'f', 0) + QStringLiteral("/m");
	return QString::number(perMin, 'f', 1) + QStringLiteral("/m");
}

QString formatSeconds(double seconds)
{
	if(seconds < 0.0)
		return QStringLiteral("--");
	if(seconds >= 100.0)
		return QString::number(seconds, 'f', 0) + QLatin1Char('s');
	if(seconds >= 10.0)
		return QString::number(seconds, 'f', 1) + QLatin1Char('s');
	return QString::number(seconds, 'f', 2) + QLatin1Char('s');
}

QString formatAxisValue(double value)
{
	if(value >= 1000.0)
		return QString::number(value / 1000.0, 'f', 1) + QLatin1Char('k');
	if(value >= 10.0 || std::abs(value - std::round(value)) < 0.05)
		return QString::number(static_cast<int>(std::round(value)));
	return QString::number(value, 'f', 1);
}

double sampleValue(
	const PerformanceChartSample & sample,
	double PerformanceChartSample::* member
)
{
	return sample.*member;
}

int chartColumnCount(int availableWidth)
{
	if(availableWidth >= 860)
		return 4;
	if(availableWidth >= 560)
		return 3;
	return 2;
}

constexpr int chartGap = 8;
constexpr int chartPadding = 8;
constexpr int minPanelHeight = 108;

struct TimeTickOption
{
	qint64 stepMs = 0;
	const char * format = "HH:mm";
};

const std::array<std::array<TimeTickOption, 5>, 4> & timeTickOptions()
{
	static const std::array<std::array<TimeTickOption, 5>, 4> options{{
		{{
			{5 * 1000LL, "HH:mm:ss"},
			{10 * 1000LL, "HH:mm:ss"},
			{15 * 1000LL, "HH:mm:ss"},
			{20 * 1000LL, "HH:mm:ss"},
			{30 * 1000LL, "HH:mm:ss"},
		}},
		{{
			{30 * 1000LL, "HH:mm:ss"},
			{60 * 1000LL, "HH:mm:ss"},
			{2 * 60 * 1000LL, "HH:mm:ss"},
			{5 * 60 * 1000LL, "HH:mm:ss"},
			{10 * 60 * 1000LL, "HH:mm:ss"},
		}},
		{{
			{2 * 60 * 1000LL, "HH:mm"},
			{5 * 60 * 1000LL, "HH:mm"},
			{10 * 60 * 1000LL, "HH:mm"},
			{15 * 60 * 1000LL, "HH:mm"},
			{30 * 60 * 1000LL, "HH:mm"},
		}},
		{{
			{30 * 60 * 1000LL, "HH:mm"},
			{60 * 60 * 1000LL, "HH:mm"},
			{2 * 60 * 60 * 1000LL, "HH:mm"},
			{4 * 60 * 60 * 1000LL, "HH:mm"},
			{6 * 60 * 60 * 1000LL, "HH:mm"},
		}},
	}};
	return options;
}

qint64 nextAlignedTick(qint64 timeMs, qint64 stepMs, qint64 utcOffsetMs)
{
	const qint64 localTime = timeMs + utcOffsetMs;
	const qint64 remainder = localTime % stepMs;
	const qint64 alignedLocal = remainder == 0
		? localTime
		: localTime + stepMs - remainder;
	return alignedLocal - utcOffsetMs;
}
}

class PerformanceChartWidget::CanvasWidget final : public QWidget
{
public:
	explicit CanvasWidget(PerformanceChartWidget * owner, QWidget * parent = nullptr)
		: QWidget(parent)
		, owner(owner)
	{
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		owner->paintCanvas(painter, rect());
	}

	void resizeEvent(QResizeEvent * event) override
	{
		QWidget::resizeEvent(event);
		owner->updateCanvasSize();
	}

private:
	PerformanceChartWidget * owner = nullptr;
};

PerformanceChartWidget::PerformanceChartWidget(QWidget * parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("performanceChart"));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	rawSamples.reserve(maximumSamples);
	seriesVisible.fill(true);
	loadSeriesVisibility();
	averagedRanges[0].bucketMs = 5 * 1000;
	averagedRanges[1].bucketMs = 30 * 1000;
	averagedRanges[2].bucketMs = 12 * 60 * 1000;

	seriesSelectorButton = new QToolButton(this);
	seriesSelectorButton->setObjectName(QStringLiteral("performanceSeriesSelector"));
	seriesSelectorButton->setPopupMode(QToolButton::InstantPopup);
	seriesSelectorButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	seriesSelectorButton->setAccessibleName(tr("Select visible performance charts"));
	seriesSelectorButton->setToolTip(
		tr("Choose which performance charts are displayed.")
	);
	auto * seriesMenu = new QMenu(seriesSelectorButton);
	auto * popupContainer = new QWidget(seriesMenu);
	auto * popupLayout = new QVBoxLayout(popupContainer);
	popupLayout->setContentsMargins(6, 6, 6, 6);
	popupLayout->setSpacing(6);

	auto * presetRow = new QHBoxLayout();
	presetRow->setContentsMargins(0, 0, 0, 0);
	presetRow->setSpacing(4);
	auto * allButton = new QPushButton(tr("All"), popupContainer);
	auto * hardwareButton = new QPushButton(tr("Hardware"), popupContainer);
	auto * seedvr2Button = new QPushButton(tr("SeedVR2"), popupContainer);
	auto * noneButton = new QPushButton(tr("None"), popupContainer);
	for(QPushButton * button : {allButton, hardwareButton, seedvr2Button, noneButton})
	{
		button->setAutoDefault(false);
		button->setDefault(false);
		presetRow->addWidget(button);
	}
	popupLayout->addLayout(presetRow);

	seriesList = new QListWidget(popupContainer);
	seriesList->setObjectName(QStringLiteral("performanceSeriesList"));
	seriesList->setSelectionMode(QAbstractItemView::NoSelection);
	seriesList->setMinimumWidth(210);
	seriesList->setMinimumHeight(280);
	const auto seriesDefs = buildPerformanceSeries();
	for(size_t index = 0; index < seriesDefs.size(); ++index)
	{
		auto * listItem = new QListWidgetItem(
			makeColorSwatchIcon(seriesDefs[index].color),
			seriesDefs[index].label,
			seriesList
		);
		listItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
		listItem->setCheckState(
			seriesVisible[index] ? Qt::Checked : Qt::Unchecked
		);
		listItem->setData(Qt::UserRole, static_cast<int>(index));
	}
	popupLayout->addWidget(seriesList);

	auto * listAction = new QWidgetAction(seriesMenu);
	listAction->setDefaultWidget(popupContainer);
	seriesMenu->addAction(listAction);
	seriesSelectorButton->setMenu(seriesMenu);
	updateSeriesButtonLabel();

	connect(
		seriesList,
		&QListWidget::itemChanged,
		this,
		[this](QListWidgetItem * item)
		{
			if(item == nullptr)
				return;
			const int index = item->data(Qt::UserRole).toInt();
			if(index < 0 || index >= static_cast<int>(seriesVisible.size()))
				return;
			const bool checked = item->checkState() == Qt::Checked;
			if(seriesVisible[static_cast<size_t>(index)] == checked)
				return;
			seriesVisible[static_cast<size_t>(index)] = checked;
			saveSeriesVisibility();
			updateSeriesButtonLabel();
			updateCanvasSize();
			if(canvas != nullptr)
				canvas->update();
		}
	);
	connect(allButton, &QPushButton::clicked, this, [this]()
	{
		std::array<bool, chartSeriesCount> preset{};
		preset.fill(true);
		applySeriesVisibilityPreset(preset);
	});
	connect(hardwareButton, &QPushButton::clicked, this, [this]()
	{
		std::array<bool, chartSeriesCount> preset{};
		for(size_t index = 0; index < 8; ++index)
			preset[index] = true;
		applySeriesVisibilityPreset(preset);
	});
	connect(seedvr2Button, &QPushButton::clicked, this, [this]()
	{
		std::array<bool, chartSeriesCount> preset{};
		// Keep GPU/VRAM/RAM/Speed alongside all SeedVR2 scheduling and latency charts.
		preset[1] = true;
		preset[4] = true;
		preset[5] = true;
		preset[7] = true;
		for(size_t index = 8; index < chartSeriesCount; ++index)
			preset[index] = true;
		applySeriesVisibilityPreset(preset);
	});
	connect(noneButton, &QPushButton::clicked, this, [this]()
	{
		std::array<bool, chartSeriesCount> preset{};
		preset.fill(false);
		applySeriesVisibilityPreset(preset);
	});

	rangeSelector = new QComboBox(this);
	rangeSelector->setObjectName(QStringLiteral("performanceRangeSelector"));
	rangeSelector->addItem(tr("1 minute"), 0);
	rangeSelector->addItem(tr("10 minutes"), 1);
	rangeSelector->addItem(tr("1 hour"), 2);
	rangeSelector->addItem(tr("1 day"), 3);
	rangeSelector->setCurrentIndex(0);
	rangeSelector->setAccessibleName(tr("Performance history range"));
	rangeSelector->setToolTip(
		tr("Each range stores up to 120 points. Longer ranges aggregate samples into equal buckets.")
	);
	connect(
		rangeSelector,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		[this](int index)
		{
			rangeIndex = std::clamp(index, 0, 3);
			if(canvas != nullptr)
				canvas->update();
		}
	);

	auto * topBar = new QHBoxLayout();
	topBar->setContentsMargins(8, 4, 8, 2);
	topBar->setSpacing(6);
	auto * summaryLabel = new QLabel(
		tr("Hardware, throughput, and SeedVR2 memory scheduling"),
		this
	);
	topBar->addWidget(summaryLabel, 1);
	topBar->addWidget(seriesSelectorButton, 0);
	topBar->addWidget(rangeSelector, 0);

	scrollArea = new QScrollArea(this);
	scrollArea->setFrameShape(QFrame::NoFrame);
	scrollArea->setWidgetResizable(true);
	scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

	canvas = new CanvasWidget(this, scrollArea);
	scrollArea->setWidget(canvas);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addLayout(topBar);
	layout->addWidget(scrollArea, 1);

	refreshTimer = new QTimer(this);
	refreshTimer->setInterval(250);
	connect(refreshTimer, &QTimer::timeout, this, [this]()
	{
		if(isVisible() && canvas != nullptr)
			canvas->update();
	});
	refreshTimer->start();
	updateCanvasSize();
}

void PerformanceChartWidget::addSample(const PerformanceChartSample & sample)
{
	rawSamples.push_back(sample);
	if(rawSamples.size() > maximumSamples)
		rawSamples.remove(0, rawSamples.size() - maximumSamples);

	const std::array<double, 15> averageValues{{
		sample.cpuPercent,
		sample.memoryPercent,
		sample.memoryUsedMb,
		sample.gpuPercent,
		sample.vramBandwidthPercent,
		sample.vramUsedPercent,
		sample.vramUsedMb,
		sample.generationSpeedPerMin,
		sample.gpuPowerWatts,
		sample.gpuTempC,
		sample.residentOffPercent,
		sample.torchVramAllocatedGb,
		sample.torchVramReservedGb,
		sample.stepSeconds,
		sample.vaeDecodeSeconds,
	}};
	const std::array<double, 5> peakValues{{
		sample.oomCount,
		sample.blocksToSwap,
		sample.cpuDecodePercent,
		sample.cpuDecodeCount,
		sample.batchSize,
	}};
	for(RangeAccumulator & range : averagedRanges)
	{
		const qint64 bucketStart =
			(sample.timestampMs / range.bucketMs) * range.bucketMs;
		if(range.currentBucketStart != bucketStart)
		{
			range.currentBucketStart = bucketStart;
			range.sums.fill(0.0);
			range.counts.fill(0);
			range.maxValues.fill(-1.0);
			range.hasMaxValues.fill(false);
			range.buckets.push_back(PerformanceChartSample{
				bucketStart + range.bucketMs / 2,
			});
			if(range.buckets.size() > maximumSamples)
				range.buckets.remove(0, range.buckets.size() - maximumSamples);
		}
		if(sample.memoryTotalMb > 0.0)
			range.lastMemoryTotalMb = sample.memoryTotalMb;
		if(sample.vramTotalMb > 0.0)
			range.lastVramTotalMb = sample.vramTotalMb;
		if(sample.gpuPowerLimitWatts > 0.0)
			range.lastGpuPowerLimitWatts = sample.gpuPowerLimitWatts;
		for(size_t index = 0; index < averageValues.size(); ++index)
		{
			if(averageValues[index] >= 0.0)
			{
				range.sums[index] += averageValues[index];
				++range.counts[index];
			}
		}
		for(size_t index = 0; index < peakValues.size(); ++index)
		{
			if(peakValues[index] >= 0.0)
			{
				range.maxValues[index] = range.hasMaxValues[index]
					? std::max(range.maxValues[index], peakValues[index])
					: peakValues[index];
				range.hasMaxValues[index] = true;
			}
		}
		const auto avgAt = [&range](size_t idx) -> double
		{
			return range.counts[idx] > 0
				? range.sums[idx] / static_cast<double>(range.counts[idx])
				: -1.0;
		};
		const auto maxAt = [&range](size_t idx) -> double
		{
			return range.hasMaxValues[idx] ? range.maxValues[idx] : -1.0;
		};
		PerformanceChartSample & bucket = range.buckets.back();
		bucket.cpuPercent = avgAt(0);
		bucket.memoryPercent = avgAt(1);
		bucket.memoryUsedMb = avgAt(2);
		bucket.memoryTotalMb = range.lastMemoryTotalMb;
		bucket.gpuPercent = avgAt(3);
		bucket.vramBandwidthPercent = avgAt(4);
		bucket.vramUsedPercent = avgAt(5);
		bucket.vramUsedMb = avgAt(6);
		bucket.vramTotalMb = range.lastVramTotalMb;
		bucket.generationSpeedPerMin = avgAt(7);
		bucket.gpuPowerWatts = avgAt(8);
		bucket.gpuPowerLimitWatts = range.lastGpuPowerLimitWatts;
		bucket.gpuTempC = avgAt(9);
		bucket.residentOffPercent = avgAt(10);
		bucket.torchVramAllocatedGb = avgAt(11);
		bucket.torchVramReservedGb = avgAt(12);
		bucket.stepSeconds = avgAt(13);
		bucket.vaeDecodeSeconds = avgAt(14);
		bucket.oomCount = maxAt(0);
		bucket.blocksToSwap = maxAt(1);
		bucket.cpuDecodePercent = maxAt(2);
		bucket.cpuDecodeCount = maxAt(3);
		bucket.batchSize = maxAt(4);
	}
	if(canvas != nullptr)
		canvas->update();
}

void PerformanceChartWidget::clear()
{
	rawSamples.clear();
	for(RangeAccumulator & range : averagedRanges)
	{
		range.currentBucketStart = -1;
		range.sums.fill(0.0);
		range.counts.fill(0);
		range.maxValues.fill(-1.0);
		range.hasMaxValues.fill(false);
		range.lastMemoryTotalMb = -1.0;
		range.lastVramTotalMb = -1.0;
		range.lastGpuPowerLimitWatts = -1.0;
		range.buckets.clear();
	}
	if(canvas != nullptr)
		canvas->update();
}

QSize PerformanceChartWidget::sizeHint() const
{
	return QSize(920, 480);
}

QSize PerformanceChartWidget::minimumSizeHint() const
{
	return QSize(480, 220);
}

void PerformanceChartWidget::resizeEvent(QResizeEvent * event)
{
	QWidget::resizeEvent(event);
	updateCanvasSize();
}

void PerformanceChartWidget::applySeriesVisibilityPreset(
	const std::array<bool, 16> & visibility
)
{
	seriesVisible = visibility;
	if(seriesList != nullptr)
	{
		const QSignalBlocker blocker(seriesList);
		for(int row = 0; row < seriesList->count() && row < chartSeriesCount; ++row)
		{
			if(QListWidgetItem * item = seriesList->item(row))
			{
				item->setCheckState(
					seriesVisible[static_cast<size_t>(row)]
						? Qt::Checked
						: Qt::Unchecked
				);
			}
		}
	}
	saveSeriesVisibility();
	updateSeriesButtonLabel();
	updateCanvasSize();
	if(canvas != nullptr)
		canvas->update();
}

void PerformanceChartWidget::updateSeriesButtonLabel()
{
	if(seriesSelectorButton == nullptr)
		return;
	seriesSelectorButton->setText(
		tr("Charts (%1/%2)").arg(visibleSeriesCount()).arg(chartSeriesCount)
	);
}

void PerformanceChartWidget::saveSeriesVisibility() const
{
	const auto seriesDefs = buildPerformanceSeries();
	QStringList hiddenKeys;
	for(size_t index = 0; index < seriesDefs.size(); ++index)
	{
		if(!seriesVisible[index])
			hiddenKeys.push_back(QString::fromLatin1(seriesDefs[index].key));
	}
	QSettings settings(
		QStringLiteral("VCMI"),
		QStringLiteral("HighResGenerator")
	);
	settings.setValue(QStringLiteral("performanceChart/hiddenSeries"), hiddenKeys);
}

void PerformanceChartWidget::loadSeriesVisibility()
{
	const auto seriesDefs = buildPerformanceSeries();
	QSettings settings(
		QStringLiteral("VCMI"),
		QStringLiteral("HighResGenerator")
	);
	const QStringList hiddenKeys = settings.value(
		QStringLiteral("performanceChart/hiddenSeries")
	).toStringList();
	for(size_t index = 0; index < seriesDefs.size(); ++index)
	{
		seriesVisible[index] = !hiddenKeys.contains(
			QString::fromLatin1(seriesDefs[index].key)
		);
	}
}

int PerformanceChartWidget::visibleSeriesCount() const
{
	return static_cast<int>(std::count(
		seriesVisible.begin(),
		seriesVisible.end(),
		true
	));
}

void PerformanceChartWidget::updateCanvasSize()
{
	if(scrollArea == nullptr || canvas == nullptr)
		return;
	const int viewportWidth = std::max(
		240,
		scrollArea->viewport()->width()
	);
	const int viewportHeight = scrollArea->viewport()->height();
	const int visibleCount = visibleSeriesCount();
	if(visibleCount <= 0)
	{
		canvas->setMinimumHeight(viewportHeight);
		return;
	}
	const int columns = std::min(chartColumnCount(viewportWidth), visibleCount);
	const int rows = (visibleCount + columns - 1) / columns;
	const int requiredHeight =
		chartPadding * 2 + rows * minPanelHeight + (rows - 1) * chartGap;
	canvas->setMinimumHeight(std::max(requiredHeight, viewportHeight));
}

void PerformanceChartWidget::paintCanvas(QPainter & painter, const QRect & bounds) const
{
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QPalette currentPalette = palette();
	painter.fillRect(bounds, currentPalette.color(QPalette::Base));

	const auto allSeries = buildPerformanceSeries();
	QVector<PerformanceSeries> series;
	series.reserve(chartSeriesCount);
	for(size_t index = 0; index < allSeries.size(); ++index)
	{
		if(seriesVisible[index])
			series.push_back(allSeries[index]);
	}
	if(series.isEmpty())
	{
		painter.setPen(currentPalette.color(QPalette::Text));
		painter.drawText(
			bounds,
			Qt::AlignCenter,
			tr("No charts selected. Use Charts to choose metrics to display.")
		);
		return;
	}
	const std::array<qint64, 4> rangeDurations{{
		60LL * 1000,
		10LL * 60 * 1000,
		60LL * 60 * 1000,
		24LL * 60 * 60 * 1000,
	}};
	const int clampedRangeIndex = std::clamp(rangeIndex, 0, 3);
	const QVector<PerformanceChartSample> & visibleSamples =
		clampedRangeIndex == 0
		? rawSamples
		: averagedRanges[std::clamp(clampedRangeIndex - 1, 0, 2)].buckets;
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const qint64 endTime = now;
	const qint64 rangeDuration = rangeDurations[clampedRangeIndex];
	const qint64 startTime = endTime - rangeDuration;

	QFont chartFont = font();
	if(chartFont.pointSizeF() > 0)
		chartFont.setPointSizeF(std::max(7.5, chartFont.pointSizeF() - 1.0));
	painter.setFont(chartFont);
	const QFontMetrics metrics(painter.font());

	const QRectF content = QRectF(bounds).adjusted(
		chartPadding,
		chartPadding,
		-chartPadding,
		-chartPadding
	);
	const int columns = std::min(
		chartColumnCount(static_cast<int>(content.width())),
		static_cast<int>(series.size())
	);
	const int rows = (static_cast<int>(series.size()) + columns - 1) / columns;
	const double panelWidth =
		(content.width() - chartGap * (columns - 1)) / static_cast<double>(columns);
	const double panelHeight =
		(content.height() - chartGap * (rows - 1)) / static_cast<double>(rows);
	if(panelWidth <= 60.0 || panelHeight <= 60.0)
		return;

	for(int panelIndex = 0; panelIndex < series.size(); ++panelIndex)
	{
		const PerformanceSeries & item = series[panelIndex];
		const int column = panelIndex % columns;
		const int row = panelIndex / columns;
		const QRectF panel(
			content.left() + column * (panelWidth + chartGap),
			content.top() + row * (panelHeight + chartGap),
			panelWidth,
			panelHeight
		);
		painter.fillRect(
			panel,
			currentPalette.color(QPalette::AlternateBase)
		);
		painter.setPen(QPen(currentPalette.color(QPalette::Mid), 1.0));
		painter.drawRect(panel.adjusted(0.5, 0.5, -0.5, -0.5));

		double firstVisible = -1.0;
		double latest = -1.0;
		double latestSecondary = -1.0;
		double latestTertiary = -1.0;
		double maximum = -1.0;
		double sum = 0.0;
		int count = 0;
		for(const PerformanceChartSample & sample : visibleSamples)
		{
			if(sample.timestampMs < startTime)
				continue;
			const double value = sampleValue(sample, item.value);
			if(value < 0.0)
				continue;
			if(firstVisible < 0.0)
				firstVisible = value;
			latest = value;
			if(item.secondary != nullptr)
			{
				const double sec = sampleValue(sample, item.secondary);
				if(sec >= 0.0)
					latestSecondary = sec;
			}
			if(item.tertiary != nullptr)
			{
				const double tert = sampleValue(sample, item.tertiary);
				if(tert > 0.0)
					latestTertiary = tert;
			}
			maximum = std::max(maximum, value);
			sum += value;
			++count;
		}

		QString currentText = QStringLiteral("--");
		switch(item.kind)
		{
		case SeriesKind::Percent:
			if(latest >= 0.0)
			{
				currentText = QString::number(latest, 'f', 0) + QLatin1Char('%');
				if(latestSecondary >= 0.0 && latestTertiary > 0.0)
				{
					currentText += QStringLiteral(" (%1/%2G)")
						.arg(QString::number(latestSecondary / 1024.0, 'f', 1))
						.arg(QString::number(latestTertiary / 1024.0, 'f', 1));
				}
			}
			break;
		case SeriesKind::SpeedPerMin:
			currentText = formatSpeedRate(latest);
			break;
		case SeriesKind::Watts:
			if(latest >= 0.0)
			{
				currentText = QString::number(latest, 'f', 0) + QLatin1Char('W');
				if(latestSecondary > 0.0)
				{
					currentText += QStringLiteral("/%1W")
						.arg(QString::number(latestSecondary, 'f', 0));
				}
			}
			break;
		case SeriesKind::Celsius:
			if(latest >= 0.0)
				currentText = QString::number(latest, 'f', 0) + QStringLiteral("\u00B0C");
			break;
		case SeriesKind::CountCumulative:
			if(latest >= 0.0)
				currentText = QString::number(static_cast<int>(std::llround(latest)));
			break;
		case SeriesKind::BlockSwap:
			if(latest >= 0.0)
			{
				currentText = QStringLiteral("%1/32")
					.arg(static_cast<int>(std::llround(latest)));
			}
			break;
		case SeriesKind::PercentWithCount:
			if(latest >= 0.0)
			{
				currentText = QString::number(latest, 'f', 0) + QLatin1Char('%');
				if(latestSecondary >= 0.0)
				{
					currentText += QStringLiteral(" (%1)")
						.arg(static_cast<int>(std::llround(latestSecondary)));
				}
			}
			break;
		case SeriesKind::BatchFrames:
			if(latest >= 0.0)
			{
				currentText = QStringLiteral("%1f")
					.arg(static_cast<int>(std::llround(latest)));
			}
			break;
		case SeriesKind::GigabytesPair:
			if(latest >= 0.0)
			{
				currentText = QString::number(latest, 'f', 1) + QLatin1Char('G');
				if(latestSecondary >= 0.0)
				{
					currentText += QStringLiteral(" (%1G)")
						.arg(QString::number(latestSecondary, 'f', 1));
				}
			}
			break;
		case SeriesKind::Seconds:
			currentText = formatSeconds(latest);
			break;
		}

		const QString title = item.label + QLatin1Char(' ') + currentText;
		QFont headerFont = chartFont;
		headerFont.setBold(true);
		painter.setFont(headerFont);
		painter.setPen(item.color);
		const QRectF headerRect(
			panel.left() + 8,
			panel.top() + 4,
			panel.width() - 16,
			std::max(16, metrics.height() + 2)
		);
		painter.drawText(
			headerRect,
			Qt::AlignLeft | Qt::AlignVCenter,
			title
		);
		painter.setFont(chartFont);
		if(count > 0)
		{
			const int titleWidth = QFontMetrics(headerFont).horizontalAdvance(title) + 8;
			const QRectF detailRect(
				headerRect.left() + titleWidth,
				headerRect.top(),
				std::max(0.0, headerRect.width() - titleWidth),
				headerRect.height()
			);
			if(detailRect.width() > 30.0)
			{
				QString rawDetail;
				const double avg = sum / static_cast<double>(count);
				switch(item.kind)
				{
				case SeriesKind::Percent:
				case SeriesKind::PercentWithCount:
					rawDetail = tr("avg %1%  max %2%")
						.arg(QString::number(avg, 'f', 0))
						.arg(QString::number(maximum, 'f', 0));
					break;
				case SeriesKind::SpeedPerMin:
					rawDetail = tr("avg %1  max %2")
						.arg(formatSpeedRate(avg))
						.arg(formatSpeedRate(maximum));
					break;
				case SeriesKind::Watts:
					rawDetail = tr("avg %1W  max %2W")
						.arg(QString::number(avg, 'f', 0))
						.arg(QString::number(maximum, 'f', 0));
					break;
				case SeriesKind::Celsius:
					rawDetail = tr("avg %1  max %2\u00B0C")
						.arg(QString::number(avg, 'f', 0))
						.arg(QString::number(maximum, 'f', 0));
					break;
				case SeriesKind::CountCumulative:
				{
					const int windowDelta = std::max(
						0,
						static_cast<int>(std::llround(latest - firstVisible))
					);
					rawDetail = tr("+%1  max %2")
						.arg(windowDelta)
						.arg(static_cast<int>(std::llround(maximum)));
					break;
				}
				case SeriesKind::BlockSwap:
				case SeriesKind::BatchFrames:
					rawDetail = tr("avg %1  max %2")
						.arg(QString::number(avg, 'f', 1))
						.arg(static_cast<int>(std::llround(maximum)));
					break;
				case SeriesKind::GigabytesPair:
					rawDetail = tr("avg %1G  max %2G")
						.arg(QString::number(avg, 'f', 1))
						.arg(QString::number(maximum, 'f', 1));
					break;
				case SeriesKind::Seconds:
					rawDetail = tr("avg %1  max %2")
						.arg(formatSeconds(avg))
						.arg(formatSeconds(maximum));
					break;
				}
				const QString detail = metrics.elidedText(
					rawDetail,
					Qt::ElideRight,
					static_cast<int>(detailRect.width())
				);
				painter.setPen(currentPalette.color(QPalette::Text));
				painter.drawText(
					detailRect,
					Qt::AlignRight | Qt::AlignVCenter,
					detail
				);
			}
		}

		double yMax = item.fixedMax;
		if(yMax <= 0.0)
		{
			switch(item.kind)
			{
			case SeriesKind::Watts:
				yMax = niceAxisCeiling(
					std::max(maximum, latestSecondary > 0.0 ? latestSecondary : 0.0),
					50.0
				);
				break;
			case SeriesKind::CountCumulative:
				yMax = niceAxisCeiling(maximum, 4.0);
				break;
			case SeriesKind::GigabytesPair:
				yMax = niceAxisCeiling(
					std::max(
						maximum,
						latestTertiary > 0.0 ? latestTertiary / 1024.0 : 0.0
					),
					4.0
				);
				break;
			case SeriesKind::Seconds:
				yMax = niceAxisCeiling(maximum, 1.0);
				break;
			default:
				yMax = niceAxisCeiling(maximum, 2.0);
				break;
			}
		}

		const double axisHeight = metrics.height() + 4.0;
		const QRectF plot = panel.adjusted(36, 25, -8, -axisHeight);
		if(plot.width() <= 1.0 || plot.height() <= 1.0)
			continue;
		painter.setPen(QPen(currentPalette.color(QPalette::Mid), 1.0));
		painter.drawLine(
			QPointF(plot.left(), plot.bottom()),
			QPointF(plot.right(), plot.bottom())
		);
		const double minYTickSpacing = std::max(16.0, metrics.height() + 3.0);
		const int yIntervals = chooseYAxisIntervals(yMax, plot.height(), minYTickSpacing);
		for(int step = 0; step <= yIntervals; ++step)
		{
			const double ratio = static_cast<double>(step) / static_cast<double>(yIntervals);
			const double value = yMax * ratio;
			const double y = plot.bottom() - plot.height() * ratio;
			if(step > 0)
			{
				painter.setPen(QPen(
					currentPalette.color(QPalette::Mid),
					1.0,
					Qt::DotLine
				));
				painter.drawLine(
					QPointF(plot.left(), y),
					QPointF(plot.right(), y)
				);
			}
			painter.setPen(currentPalette.color(QPalette::Text));
			const QRectF labelRect(
				plot.left() - 32,
				y - metrics.height() / 2.0,
				28,
				metrics.height()
			);
			painter.drawText(
				labelRect,
				Qt::AlignRight | Qt::AlignVCenter,
				formatAxisValue(value)
			);
		}

		const auto & options = timeTickOptions()[clampedRangeIndex];
		const bool withSeconds = clampedRangeIndex <= 1;
		const double minTickSpacing = metrics.horizontalAdvance(
			withSeconds ? QStringLiteral("00:00:00") : QStringLiteral("00:00")
		) + 12.0;
		TimeTickOption tickOption = options.back();
		for(const TimeTickOption & option : options)
		{
			const double spacing =
				plot.width() * static_cast<double>(option.stepMs)
				/ static_cast<double>(rangeDuration);
			if(spacing >= minTickSpacing)
			{
				tickOption = option;
				break;
			}
		}

		const qint64 utcOffsetMs =
			static_cast<qint64>(
				QDateTime::fromMSecsSinceEpoch(endTime).offsetFromUtc()
			) * 1000LL;
		const qint64 firstTick = nextAlignedTick(
			startTime,
			tickOption.stepMs,
			utcOffsetMs
		);
		for(qint64 tick = firstTick; tick <= endTime; tick += tickOption.stepMs)
		{
			const double ratio = static_cast<double>(tick - startTime)
				/ static_cast<double>(rangeDuration);
			const double x = plot.left() + plot.width() * ratio;
			painter.setPen(QPen(
				currentPalette.color(QPalette::Mid),
				1.0,
				Qt::DotLine
			));
			painter.drawLine(
				QPointF(x, plot.top()),
				QPointF(x, plot.bottom())
			);

			const QString label = QDateTime::fromMSecsSinceEpoch(tick)
				.toString(QString::fromLatin1(tickOption.format));
			const double labelWidth = metrics.horizontalAdvance(label);
			const double labelX = std::clamp(
				x - labelWidth / 2.0,
				plot.left(),
				std::max(plot.left(), plot.right() - labelWidth)
			);
			painter.setPen(currentPalette.color(QPalette::Text));
			painter.drawText(
				QRectF(
					labelX,
					plot.bottom() + 2.0,
					labelWidth,
					metrics.height()
				),
				Qt::AlignCenter,
				label
			);
		}

		if(count == 0)
		{
			painter.setPen(currentPalette.color(QPalette::Text));
			painter.drawText(plot, Qt::AlignCenter, tr("Waiting for samples"));
			continue;
		}

		QPainterPath path;
		QPainterPath fillPath;
		bool active = false;
		double segmentStartX = 0.0;
		double segmentLastX = 0.0;
		QPointF lastVisiblePoint;
		const auto closeFillSegment = [&]()
		{
			if(active && item.fillArea)
			{
				fillPath.lineTo(segmentLastX, plot.bottom());
				fillPath.lineTo(segmentStartX, plot.bottom());
				fillPath.closeSubpath();
			}
		};
		for(const PerformanceChartSample & sample : visibleSamples)
		{
			const double value = sampleValue(sample, item.value);
			if(value < 0.0)
			{
				closeFillSegment();
				active = false;
				continue;
			}
			const qint64 sampleTime = std::min(sample.timestampMs, endTime);
			const double ratio =
				static_cast<double>(sampleTime - startTime)
				/ static_cast<double>(rangeDuration);
			const double x = plot.left() + plot.width() * ratio;
			const double clamped = std::clamp(value, 0.0, yMax);
			const double y = plot.bottom()
				- plot.height() * clamped / yMax;
			if(active)
			{
				path.lineTo(x, y);
				if(item.fillArea)
					fillPath.lineTo(x, y);
				segmentLastX = x;
			}
			else
			{
				path.moveTo(x, y);
				if(item.fillArea)
					fillPath.moveTo(x, y);
				segmentStartX = x;
				segmentLastX = x;
				active = true;
			}
			if(sample.timestampMs >= startTime)
				lastVisiblePoint = QPointF(x, y);
		}
		closeFillSegment();
		painter.save();
		painter.setClipRect(plot);
		if(item.fillArea && !fillPath.isEmpty())
		{
			QColor fillColor = item.color;
			fillColor.setAlpha(40);
			painter.fillPath(fillPath, fillColor);
		}
		painter.setPen(QPen(item.color, 2.0));
		painter.drawPath(path);
		if(count == 1)
			painter.drawEllipse(lastVisiblePoint, 2.5, 2.5);
		painter.restore();
	}
}

CheckableHeaderView::CheckableHeaderView(Qt::Orientation orientation, QWidget * parent)
	: QHeaderView(orientation, parent)
{
}

void CheckableHeaderView::setToggleHandler(std::function<void(Qt::CheckState)> handler)
{
	toggleHandler = std::move(handler);
}

void CheckableHeaderView::setCheckEnabled(bool enabled)
{
	if(checkEnabled == enabled)
		return;
	checkEnabled = enabled;
	updateSection(0);
}

void CheckableHeaderView::setCheckState(Qt::CheckState state)
{
	checkState = state;
	updateLabel();
	updateSection(0);
}

void CheckableHeaderView::mousePressEvent(QMouseEvent * event)
{
	if(isEnabled() && checkEnabled && event->button() == Qt::LeftButton
		&& logicalIndexAt(mousePosition(event)) == 0)
	{
		const Qt::CheckState nextState = checkState == Qt::Checked ? Qt::Unchecked : Qt::Checked;
		setCheckState(nextState);
		if(toggleHandler)
			toggleHandler(nextState);
		event->accept();
		return;
	}
	QHeaderView::mousePressEvent(event);
}

QPoint CheckableHeaderView::mousePosition(const QMouseEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position().toPoint();
#else
	return event->pos();
#endif
}

void CheckableHeaderView::updateLabel()
{
	if(QAbstractItemModel * headerModel = model())
	{
		const QString label = checkState == Qt::Checked
			? QStringLiteral("[x]")
			: checkState == Qt::PartiallyChecked ? QStringLiteral("[-]") : QStringLiteral("[ ]");
		headerModel->setHeaderData(0, orientation(), label, Qt::DisplayRole);
		headerModel->setHeaderData(0, orientation(), Qt::AlignCenter, Qt::TextAlignmentRole);
	}
}

ProgressBar::ProgressBar(QWidget * parent)
	: QProgressBar(parent)
{
	setTextVisible(false);
}

void ProgressBar::setStatusText(const QString & status)
{
	statusText = status;
	update();
}

void ProgressBar::setGenerationMetrics(
	const QString & elapsed,
	const QString & center,
	const QString & remaining
)
{
	elapsedText = elapsed;
	centerText = center;
	remainingText = remaining;
	metricsVisible = true;
	update();
}

void ProgressBar::clearGenerationMetrics()
{
	elapsedText.clear();
	centerText.clear();
	remainingText.clear();
	metricsVisible = false;
	update();
}

void ProgressBar::paintEvent(QPaintEvent * event)
{
	QProgressBar::paintEvent(event);

	QPainter painter(this);
	const QRect textArea = rect().adjusted(8, 0, -8, 0);
	if(!metricsVisible && statusText.isEmpty())
		return;

	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRect backgroundArea = textArea.adjusted(-4, -1, 4, 1)
		.intersected(rect().adjusted(2, 2, -2, -2));
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, 145));
	painter.drawRoundedRect(backgroundArea, 3, 3);
	painter.setPen(Qt::white);

	if(!metricsVisible)
	{
		const QString shownStatus = fontMetrics().elidedText(
			statusText,
			Qt::ElideRight,
			std::max(0, textArea.width())
		);
		if(!shownStatus.isEmpty())
			painter.drawText(textArea, Qt::AlignCenter, shownStatus);
		return;
	}

	constexpr int separatorWidth = 12;
	const int availableWidth = std::max(0, textArea.width());
	const int maximumSideWidth = availableWidth / 3;
	const int elapsedWidth = std::min(
		maximumSideWidth,
		fontMetrics().horizontalAdvance(elapsedText)
	);
	const int remainingWidth = std::min(
		maximumSideWidth,
		fontMetrics().horizontalAdvance(remainingText)
	);
	const int centerWidth = std::max(
		0,
		availableWidth - elapsedWidth - remainingWidth - separatorWidth * 2
	);
	const QRect elapsedArea(
		textArea.left(),
		textArea.top(),
		elapsedWidth,
		textArea.height()
	);
	const QRect centerArea(
		elapsedArea.right() + 1 + separatorWidth,
		textArea.top(),
		centerWidth,
		textArea.height()
	);
	const QRect remainingArea(
		textArea.right() - remainingWidth + 1,
		textArea.top(),
		remainingWidth,
		textArea.height()
	);
	const QString shownElapsed = fontMetrics().elidedText(
		elapsedText,
		Qt::ElideRight,
		std::max(0, elapsedArea.width())
	);
	const QString shownCenter = fontMetrics().elidedText(
		centerText,
		Qt::ElideRight,
		std::max(0, centerArea.width())
	);
	const QString shownRemaining = fontMetrics().elidedText(
		remainingText,
		Qt::ElideRight,
		std::max(0, remainingArea.width())
	);
	if(!shownElapsed.isEmpty())
		painter.drawText(elapsedArea, Qt::AlignLeft | Qt::AlignVCenter, shownElapsed);
	if(!shownCenter.isEmpty())
		painter.drawText(centerArea, Qt::AlignCenter, shownCenter);
	if(!shownRemaining.isEmpty())
		painter.drawText(remainingArea, Qt::AlignRight | Qt::AlignVCenter, shownRemaining);
}
