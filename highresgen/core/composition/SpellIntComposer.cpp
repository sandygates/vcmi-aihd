/*
 * SpellIntComposer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "SpellIntComposer.h"

#include <QRect>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
constexpr QSize spellIntSize{48, 36};
constexpr QSize spellScrSize{83, 61};
constexpr QRect spellScrInterior{13, 4, 56, 52};
constexpr QRect spellIntFallbackInterior{2, 1, 44, 33};
constexpr int sourceDistanceMinimum = 50;
constexpr int sourceDistanceMaximum = 105;
constexpr int sourceAlphaThreshold = 24;
constexpr int sourceAlphaFloor = 110;
constexpr int sourceBlendPercent = 100;
constexpr int targetDistanceMinimum = 50;
constexpr int targetDistanceMaximum = 115;
constexpr int targetAlphaThreshold = 96;
constexpr int compositionPadding = 2;

int colorDistance(const uchar * lhs, const uchar * rhs)
{
	const int red = lhs[0] - rhs[0];
	const int green = lhs[1] - rhs[1];
	const int blue = lhs[2] - rhs[2];
	return static_cast<int>(std::lround(std::sqrt(red * red + green * green + blue * blue)));
}

QRect alphaBounds(const QImage & alpha, int threshold)
{
	if(alpha.isNull() || alpha.format() != QImage::Format_Grayscale8)
		return {};

	int left = alpha.width();
	int top = alpha.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < alpha.height(); ++y)
	{
		const uchar * row = alpha.constScanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
		{
			if(row[x] < threshold)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
		}
	}
	if(right < left || bottom < top)
		return {};
	return QRect(left, top, right - left + 1, bottom - top + 1);
}

QImage coverageImage(
	const QImage & image,
	const QImage & background,
	int distanceMinimum,
	int distanceMaximum,
	const QRect & allowedArea
)
{
	if(image.isNull() || background.isNull() || image.size() != background.size())
		return {};

	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	const QImage backgroundRgba = background.convertToFormat(QImage::Format_RGBA8888);
	if(rgba.isNull() || backgroundRgba.isNull())
		return {};

	QImage result(image.size(), QImage::Format_Grayscale8);
	if(result.isNull())
		return {};
	result.fill(0);

	const int range = std::max(1, distanceMaximum - distanceMinimum);
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		const uchar * backgroundRow = backgroundRgba.constScanLine(y);
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			if(!allowedArea.contains(x, y))
				continue;

			const int distance = colorDistance(row + x * 4, backgroundRow + x * 4);
			const int coverage = std::clamp((distance - distanceMinimum) * 255 / range, 0, 255);
			resultRow[x] = static_cast<uchar>(coverage);
		}
	}
	return result;
}

QRect expandedAndClipped(const QRect & rect, const QSize & size)
{
	if(rect.isEmpty())
		return {};
	const QRect expanded = rect.adjusted(
		-compositionPadding,
		-compositionPadding,
		compositionPadding,
		compositionPadding
	);
	return expanded.intersected(QRect(QPoint(0, 0), size));
}

QSize scaledSize(const QSize & size, int scale)
{
	return QSize(size.width() * scale, size.height() * scale);
}

QRect scaledRect(const QRect & rect, int scale)
{
	return QRect(
		rect.x() * scale,
		rect.y() * scale,
		rect.width() * scale,
		rect.height() * scale
	);
}

void featherAlpha(QImage & alpha)
{
	if(alpha.isNull() || alpha.format() != QImage::Format_Grayscale8)
		return;

	QImage horizontal(alpha.size(), QImage::Format_Grayscale8);
	QImage result(alpha.size(), QImage::Format_Grayscale8);
	for(int y = 0; y < alpha.height(); ++y)
	{
		const uchar * sourceRow = alpha.constScanLine(y);
		uchar * destinationRow = horizontal.scanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
		{
			int sum = 0;
			for(int offset = -1; offset <= 1; ++offset)
				sum += sourceRow[std::clamp(x + offset, 0, alpha.width() - 1)];
			destinationRow[x] = static_cast<uchar>((sum + 1) / 3);
		}
	}

	for(int y = 0; y < alpha.height(); ++y)
	{
		uchar * destinationRow = result.scanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
		{
			int sum = 0;
			for(int offset = -1; offset <= 1; ++offset)
				sum += horizontal.constScanLine(std::clamp(y + offset, 0, alpha.height() - 1))[x];
			destinationRow[x] = static_cast<uchar>((sum + 1) / 3);
		}
	}
	alpha = std::move(result);
}

void thresholdAlpha(QImage & alpha, int minimum)
{
	if(alpha.isNull() || alpha.format() != QImage::Format_Grayscale8)
		return;

	for(int y = 0; y < alpha.height(); ++y)
	{
		uchar * row = alpha.scanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
			row[x] = row[x] < minimum ? 0 : 255;
	}
}

QImage sourceForegroundMask(const QImage & sourceFrame, const QImage & sourceBackground)
{
	QImage sourceAlpha = coverageImage(
		sourceFrame,
		sourceBackground,
		sourceDistanceMinimum,
		sourceDistanceMaximum,
		spellScrInterior
	);
	if(sourceAlpha.isNull())
		return {};

	thresholdAlpha(sourceAlpha, sourceAlphaFloor);
	featherAlpha(sourceAlpha);
	return sourceAlpha;
}

QColor flatBackgroundColor(const QImage & background)
{
	const QImage argb = background.convertToFormat(QImage::Format_ARGB32);
	const QRect sampleArea = spellScrInterior.adjusted(4, 4, -4, -4);
	qint64 red = 0;
	qint64 green = 0;
	qint64 blue = 0;
	qint64 count = 0;
	for(int y = sampleArea.top(); y <= sampleArea.bottom(); ++y)
	{
		const QRgb * row = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
		for(int x = sampleArea.left(); x <= sampleArea.right(); ++x)
		{
			red += qRed(row[x]);
			green += qGreen(row[x]);
			blue += qBlue(row[x]);
			++count;
		}
	}
	if(count == 0)
		return QColor(96, 80, 64);
	return QColor(
		static_cast<int>(red / count),
		static_cast<int>(green / count),
		static_cast<int>(blue / count)
	);
}

std::vector<const QImage *> validFrames(const std::vector<QImage> & frames)
{
	std::vector<const QImage *> result;
	QSize frameSize;
	for(const QImage & frame : frames)
	{
		if(frame.isNull())
			continue;
		if(result.empty())
			frameSize = frame.size();
		else if(frame.size() != frameSize)
			return {};
		result.push_back(&frame);
	}
	return result;
}

int medianChannel(
	const std::vector<const QImage *> & frames,
	int x,
	int y,
	int channel,
	std::vector<int> & values
)
{
	for(size_t index = 0; index < frames.size(); ++index)
		values[index] = frames[index]->constScanLine(y)[x * 4 + channel];

	const auto middle = values.begin() + values.size() / 2;
	std::nth_element(values.begin(), middle, values.end());
	return *middle;
}
}

QImage HighResSpellIntComposer::buildBackgroundTemplate(const std::vector<QImage> & frames)
{
	std::vector<QImage> normalizedFrames;
	normalizedFrames.reserve(frames.size());
	for(const QImage & frame : frames)
	{
		if(!frame.isNull())
			normalizedFrames.push_back(frame.convertToFormat(QImage::Format_RGBA8888));
	}
	const std::vector<const QImage *> rgbaFrames = validFrames(normalizedFrames);
	if(rgbaFrames.empty())
		return {};

	QImage result(rgbaFrames.front()->size(), QImage::Format_RGBA8888);
	if(result.isNull())
		return {};

	std::vector<int> values(rgbaFrames.size());
	for(int y = 0; y < result.height(); ++y)
	{
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			for(int channel = 0; channel < 3; ++channel)
				resultRow[x * 4 + channel] = static_cast<uchar>(
					medianChannel(rgbaFrames, x, y, channel, values)
				);
			resultRow[x * 4 + 3] = 255;
		}
	}
	return result;
}

std::optional<size_t> HighResSpellIntComposer::sourceFrameForTarget(
	size_t targetFrame,
	size_t sourceFrameCount
)
{
	if(targetFrame == 0 || sourceFrameCount == 0 || targetFrame >= sourceFrameCount)
		return std::nullopt;
	return targetFrame - 1;
}

QImage HighResSpellIntComposer::compose(
	const QImage & sourceFrame,
	const QImage & targetFrame,
	const QImage & sourceBackground,
	const QImage & targetBackground
)
{
	return composeAtScale(
		sourceFrame,
		sourceFrame,
		targetFrame,
		sourceBackground,
		targetBackground,
		1
	);
}

QImage HighResSpellIntComposer::prepareSourceForUpscaling(
	const QImage & sourceFrame,
	const QImage & sourceBackground
)
{
	if(sourceFrame.size() != spellScrSize || sourceBackground.size() != spellScrSize)
		return {};

	const QImage sourceAlpha = sourceForegroundMask(sourceFrame, sourceBackground);
	const QImage sourceArgb = sourceFrame.convertToFormat(QImage::Format_ARGB32);
	if(sourceAlpha.isNull() || sourceArgb.isNull())
		return {};

	const QColor background = flatBackgroundColor(sourceBackground);
	QImage result(sourceFrame.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return {};
	result.fill(background);
	result.detach();

	for(int y = 0; y < result.height(); ++y)
	{
		const QRgb * sourceRow = reinterpret_cast<const QRgb *>(sourceArgb.constScanLine(y));
		const uchar * alphaRow = sourceAlpha.constScanLine(y);
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < result.width(); ++x)
		{
			const int alpha = alphaRow[x];
			if(alpha == 0)
				continue;
			const int inverse = 255 - alpha;
			const QRgb source = sourceRow[x];
			const QRgb target = resultRow[x];
			resultRow[x] = qRgba(
				(qRed(source) * alpha + qRed(target) * inverse + 127) / 255,
				(qGreen(source) * alpha + qGreen(target) * inverse + 127) / 255,
				(qBlue(source) * alpha + qBlue(target) * inverse + 127) / 255,
				255
			);
		}
	}
	return result;
}

QImage HighResSpellIntComposer::composeAtScale(
	const QImage & sourceFrame,
	const QImage & sourceAnalysisFrame,
	const QImage & targetFrame,
	const QImage & sourceBackground,
	const QImage & targetBackground,
	int scale
)
{
	if(scale <= 0
		|| sourceFrame.size() != scaledSize(spellScrSize, scale)
		|| sourceAnalysisFrame.size() != spellScrSize
		|| targetFrame.size() != spellIntSize
		|| sourceBackground.size() != spellScrSize
		|| targetBackground.size() != spellIntSize)
	{
		return {};
	}

	const QImage sourceAlpha = sourceForegroundMask(sourceAnalysisFrame, sourceBackground);
	QImage targetAlpha = coverageImage(
		targetFrame,
		targetBackground,
		targetDistanceMinimum,
		targetDistanceMaximum,
		QRect(QPoint(0, 0), spellIntSize)
	);
	if(sourceAlpha.isNull() || targetAlpha.isNull())
		return {};

	const QRect sourceBounds = expandedAndClipped(
		alphaBounds(sourceAlpha, sourceAlphaThreshold),
		spellScrSize
	);
	QImage result = targetBackground.convertToFormat(QImage::Format_ARGB32);
	if(scale != 1)
	{
		result = result.scaled(
			scaledSize(spellIntSize, scale),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	if(sourceBounds.isEmpty())
		return result;

	QRect targetBounds = expandedAndClipped(
		alphaBounds(targetAlpha, targetAlphaThreshold),
		spellIntSize
	);
	if(targetBounds.isEmpty())
		targetBounds = expandedAndClipped(spellIntFallbackInterior, spellIntSize);

	const QImage sourceArgb = sourceFrame.convertToFormat(QImage::Format_ARGB32);
	if(result.isNull() || sourceArgb.isNull())
		return {};

	const QRect sourceBoundsAtScale = scaledRect(sourceBounds, scale);
	const QRect targetBoundsAtScale = scaledRect(targetBounds, scale);
	const QImage sourceCrop =
		sourceArgb.copy(sourceBoundsAtScale).convertToFormat(QImage::Format_ARGB32);
	const QImage alphaCrop =
		sourceAlpha.copy(sourceBounds)
			.scaled(
				sourceBoundsAtScale.size(),
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			)
			.convertToFormat(QImage::Format_Grayscale8);
	const QImage scaledSource =
		sourceCrop.scaled(
			targetBoundsAtScale.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		)
			.convertToFormat(QImage::Format_ARGB32);
	const QImage scaledAlpha =
		alphaCrop.scaled(
			targetBoundsAtScale.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		)
			.convertToFormat(QImage::Format_Grayscale8);
	if(scaledSource.isNull() || scaledAlpha.isNull())
		return {};

	result.detach();
	for(int y = 0; y < targetBoundsAtScale.height(); ++y)
	{
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(targetBoundsAtScale.y() + y));
		const QRgb * sourceRow = reinterpret_cast<const QRgb *>(scaledSource.constScanLine(y));
		const uchar * alphaRow = scaledAlpha.constScanLine(y);
		for(int x = 0; x < targetBoundsAtScale.width(); ++x)
		{
			const int alpha = alphaRow[x] * sourceBlendPercent / 100;
			if(alpha == 0)
				continue;

			const int inverse = 255 - alpha;
			const int offset = targetBoundsAtScale.x() + x;
			const QRgb source = sourceRow[x];
			const QRgb target = resultRow[offset];
			resultRow[offset] = qRgba(
				(qRed(target) * inverse + qRed(source) * alpha + 127) / 255,
				(qGreen(target) * inverse + qGreen(source) * alpha + 127) / 255,
				(qBlue(target) * inverse + qBlue(source) * alpha + 127) / 255,
				255
			);
		}
	}
	return result;
}
