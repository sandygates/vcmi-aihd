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
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace
{
struct PerformanceSeries
{
	QString label;
	QColor color;
	double PerformanceChartSample::* value;
	bool autoScale = false;
	double PerformanceChartSample::* usedMb = nullptr;
	double PerformanceChartSample::* totalMb = nullptr;
};

int chooseYAxisIntervals(double yMax, double plotHeight, double minSpacing)
{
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

double niceAxisCeiling(double maxValue)
{
	if(maxValue <= 0.0)
		return 10.0;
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
	return std::max(2.0, step * base);
}

QString formatSpeedRate(double perMin)
{
	if(perMin < 0.0)
		return QStringLiteral("--");
	if(perMin >= 100.0)
		return QString::number(perMin, 'f', 0) + QStringLiteral("/m");
	return QString::number(perMin, 'f', 1) + QStringLiteral("/m");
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

PerformanceChartWidget::PerformanceChartWidget(QWidget * parent)
	: QWidget(parent)
{
	setObjectName(QStringLiteral("performanceChart"));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	rawSamples.reserve(maximumSamples);
	averagedRanges[0].bucketMs = 5 * 1000;
	averagedRanges[1].bucketMs = 30 * 1000;
	averagedRanges[2].bucketMs = 12 * 60 * 1000;

	rangeSelector = new QComboBox(this);
	rangeSelector->setObjectName(QStringLiteral("performanceRangeSelector"));
	rangeSelector->addItem(tr("1 minute"), 0);
	rangeSelector->addItem(tr("10 minutes"), 1);
	rangeSelector->addItem(tr("1 hour"), 2);
	rangeSelector->addItem(tr("1 day"), 3);
	rangeSelector->setCurrentIndex(0);
	rangeSelector->setAccessibleName(tr("Performance history range"));
	rangeSelector->setToolTip(
		tr("Each range stores up to 120 points. Longer ranges are averaged into equal buckets.")
	);
	connect(
		rangeSelector,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		[this](int index)
		{
			rangeIndex = std::clamp(index, 0, 3);
			update();
		}
	);

	refreshTimer = new QTimer(this);
	refreshTimer->setInterval(250);
	connect(refreshTimer, &QTimer::timeout, this, [this]()
	{
		if(isVisible())
			update();
	});
	refreshTimer->start();
}

void PerformanceChartWidget::addSample(
	qint64 timestampMs,
	double cpuPercent,
	double memoryPercent,
	int memoryUsedMb,
	int memoryTotalMb,
	double gpuPercent,
	double vramBandwidthPercent,
	double vramUsedPercent,
	int vramUsedMb,
	int vramTotalMb,
	double generationSpeedPerMin
)
{
	const PerformanceChartSample sample{
		timestampMs,
		cpuPercent,
		memoryPercent,
		memoryUsedMb >= 0 ? static_cast<double>(memoryUsedMb) : -1.0,
		memoryTotalMb > 0 ? static_cast<double>(memoryTotalMb) : -1.0,
		gpuPercent,
		vramBandwidthPercent,
		vramUsedPercent,
		vramUsedMb >= 0 ? static_cast<double>(vramUsedMb) : -1.0,
		vramTotalMb > 0 ? static_cast<double>(vramTotalMb) : -1.0,
		generationSpeedPerMin,
	};
	rawSamples.push_back(sample);
	if(rawSamples.size() > maximumSamples)
		rawSamples.remove(0, rawSamples.size() - maximumSamples);

	const std::array<double, 8> values{{
		cpuPercent,
		memoryPercent,
		sample.memoryUsedMb,
		gpuPercent,
		vramBandwidthPercent,
		vramUsedPercent,
		sample.vramUsedMb,
		generationSpeedPerMin,
	}};
	for(RangeAccumulator & range : averagedRanges)
	{
		const qint64 bucketStart =
			(timestampMs / range.bucketMs) * range.bucketMs;
		if(range.currentBucketStart != bucketStart)
		{
			range.currentBucketStart = bucketStart;
			range.sums.fill(0.0);
			range.counts.fill(0);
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
		for(size_t index = 0; index < values.size(); ++index)
		{
			if(values[index] >= 0.0)
			{
				range.sums[index] += values[index];
				++range.counts[index];
			}
		}
		PerformanceChartSample & bucket = range.buckets.back();
		bucket.cpuPercent = range.counts[0] > 0
			? range.sums[0] / range.counts[0]
			: -1.0;
		bucket.memoryPercent = range.counts[1] > 0
			? range.sums[1] / range.counts[1]
			: -1.0;
		bucket.memoryUsedMb = range.counts[2] > 0
			? range.sums[2] / range.counts[2]
			: -1.0;
		bucket.memoryTotalMb = range.lastMemoryTotalMb;
		bucket.gpuPercent = range.counts[3] > 0
			? range.sums[3] / range.counts[3]
			: -1.0;
		bucket.vramBandwidthPercent = range.counts[4] > 0
			? range.sums[4] / range.counts[4]
			: -1.0;
		bucket.vramUsedPercent = range.counts[5] > 0
			? range.sums[5] / range.counts[5]
			: -1.0;
		bucket.vramUsedMb = range.counts[6] > 0
			? range.sums[6] / range.counts[6]
			: -1.0;
		bucket.vramTotalMb = range.lastVramTotalMb;
		bucket.generationSpeedPerMin = range.counts[7] > 0
			? range.sums[7] / range.counts[7]
			: -1.0;
	}
	update();
}

void PerformanceChartWidget::clear()
{
	rawSamples.clear();
	for(RangeAccumulator & range : averagedRanges)
	{
		range.currentBucketStart = -1;
		range.sums.fill(0.0);
		range.counts.fill(0);
		range.lastMemoryTotalMb = -1.0;
		range.lastVramTotalMb = -1.0;
		range.buckets.clear();
	}
	update();
}

QSize PerformanceChartWidget::sizeHint() const
{
	return QSize(720, 420);
}

QSize PerformanceChartWidget::minimumSizeHint() const
{
	return QSize(480, 280);
}

void PerformanceChartWidget::resizeEvent(QResizeEvent * event)
{
	QWidget::resizeEvent(event);
	if(rangeSelector == nullptr)
		return;
	const int selectorWidth = std::clamp(width() / 5, 130, 180);
	rangeSelector->setGeometry(
		std::max(8, width() - selectorWidth - 10),
		6,
		selectorWidth,
		24
	);
}

void PerformanceChartWidget::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QPalette currentPalette = palette();
	painter.fillRect(rect(), currentPalette.color(QPalette::Base));

	const std::array<PerformanceSeries, 6> series{{
		{tr("CPU"), QColor(59, 130, 246), &PerformanceChartSample::cpuPercent, false},
		{tr("GPU"), QColor(34, 197, 94), &PerformanceChartSample::gpuPercent, false},
		{tr("VRAM use"), QColor(6, 182, 212), &PerformanceChartSample::vramUsedPercent, false, &PerformanceChartSample::vramUsedMb, &PerformanceChartSample::vramTotalMb},
		{tr("RAM use"), QColor(168, 85, 247), &PerformanceChartSample::memoryPercent, false, &PerformanceChartSample::memoryUsedMb, &PerformanceChartSample::memoryTotalMb},
		{tr("VRAM BW"), QColor(245, 158, 11), &PerformanceChartSample::vramBandwidthPercent, false},
		{tr("Speed"), QColor(244, 63, 94), &PerformanceChartSample::generationSpeedPerMin, true},
	}};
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

	const QRectF content = QRectF(rect()).adjusted(8, 36, -8, -8);
	constexpr int gap = 8;
	constexpr int columns = 3;
	constexpr int rows = 2;
	const double panelWidth = (content.width() - gap * (columns - 1)) / static_cast<double>(columns);
	const double panelHeight = (content.height() - gap * (rows - 1)) / static_cast<double>(rows);
	if(panelWidth <= 60.0 || panelHeight <= 60.0)
		return;

	for(size_t panelIndex = 0; panelIndex < series.size(); ++panelIndex)
	{
		const PerformanceSeries & item = series[panelIndex];
		const int column = static_cast<int>(panelIndex % columns);
		const int row = static_cast<int>(panelIndex / columns);
		const QRectF panel(
			content.left() + column * (panelWidth + gap),
			content.top() + row * (panelHeight + gap),
			panelWidth,
			panelHeight
		);
		painter.fillRect(
			panel,
			currentPalette.color(QPalette::AlternateBase)
		);
		painter.setPen(QPen(currentPalette.color(QPalette::Mid), 1.0));
		painter.drawRect(panel.adjusted(0.5, 0.5, -0.5, -0.5));

		double latest = -1.0;
		double latestUsedMb = -1.0;
		double latestTotalMb = -1.0;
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
			latest = value;
			if(item.usedMb != nullptr && item.totalMb != nullptr)
			{
				const double usedMb = sampleValue(sample, item.usedMb);
				const double totalMb = sampleValue(sample, item.totalMb);
				if(usedMb >= 0.0 && totalMb > 0.0)
				{
					latestUsedMb = usedMb;
					latestTotalMb = totalMb;
				}
			}
			maximum = std::max(maximum, value);
			sum += value;
			++count;
		}

		QString currentText;
		if(item.autoScale)
		{
			currentText = formatSpeedRate(latest);
		}
		else if(latest >= 0.0)
		{
			currentText = QString::number(latest, 'f', 0) + QLatin1Char('%');
			if(latestUsedMb >= 0.0 && latestTotalMb > 0.0)
			{
				currentText += QStringLiteral(" (%1/%2G)")
					.arg(QString::number(latestUsedMb / 1024.0, 'f', 1))
					.arg(QString::number(latestTotalMb / 1024.0, 'f', 1));
			}
		}
		else
		{
			currentText = QStringLiteral("--");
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
			const int titleWidth = QFontMetrics(headerFont).horizontalAdvance(title) + 10;
			const QRectF detailRect(
				headerRect.left() + titleWidth,
				headerRect.top(),
				std::max(0.0, headerRect.width() - titleWidth),
				headerRect.height()
			);
			if(detailRect.width() > 30.0)
			{
				const QString rawDetail = item.autoScale
					? tr("avg %1  max %2")
						.arg(formatSpeedRate(sum / count))
						.arg(formatSpeedRate(maximum))
					: tr("avg %1%  max %2%")
						.arg(QString::number(sum / count, 'f', 0))
						.arg(QString::number(maximum, 'f', 0));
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

		const double yMax = item.autoScale ? niceAxisCeiling(maximum) : 100.0;
		const double axisHeight = metrics.height() + 4.0;
		const QRectF plot = panel.adjusted(36, 27, -8, -axisHeight);
		if(plot.width() <= 1.0 || plot.height() <= 1.0)
			continue;
		painter.setPen(QPen(currentPalette.color(QPalette::Mid), 1.0));
		painter.drawLine(
			QPointF(plot.left(), plot.bottom()),
			QPointF(plot.right(), plot.bottom())
		);
		const double minYTickSpacing = std::max(18.0, metrics.height() + 4.0);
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
		bool active = false;
		QPointF lastVisiblePoint;
		for(const PerformanceChartSample & sample : visibleSamples)
		{
			const double value = sampleValue(sample, item.value);
			if(value < 0.0)
			{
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
				path.lineTo(x, y);
			else
			{
				path.moveTo(x, y);
				active = true;
			}
			if(sample.timestampMs >= startTime)
				lastVisiblePoint = QPointF(x, y);
		}
		painter.save();
		painter.setClipRect(plot);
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
