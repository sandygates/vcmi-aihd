/*
 * FlagPortComposer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "FlagPortComposer.h"
#include "../imaging/HighResMask.h"
#include "xbrz.h"

#include <QColor>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace
{
int rounded(double value)
{
	return static_cast<int>(std::nearbyint(value));
}

QImage resizeNearest(const QImage & input, const QSize & size)
{
	return HighResMask::resizeNearest(input, size);
}

QImage resizePremultiplied(const QImage & input, const QSize & size)
{
	return HighResMask::resizePremultiplied(input, size);
}

void copyImage(QImage & destination, const QPoint & position, const QImage & sourceImage)
{
	HighResMask::copyImage(destination, position, sourceImage);
}

void compositeAtop(QImage & baseImage, const QImage & overlayImage)
{
	HighResMask::compositeAtop(baseImage, overlayImage);
}

QRect alphaBounds(const QImage & image, int minimumAlpha)
{
	return HighResMask::alphaBounds(image, minimumAlpha);
}

void clearMaskedPixels(QImage & image, const QImage & mask)
{
	HighResMask::clearMaskedPixels(image, mask);
}

bool distinctPoleStripe(const QImage & image, int x, int y)
{
	if(image.isNull() || x < 0 || y < 0 || x + 1 >= image.width() || y >= image.height())
		return false;

	QColor stripe;
	int stripeAlpha = 0;
	for(int column = x; column <= x + 1; ++column)
	{
		const QColor color = image.pixelColor(column, y);
		if(color.alpha() > stripeAlpha)
		{
			stripe = color;
			stripeAlpha = color.alpha();
		}
	}
	if(stripeAlpha < 128)
		return false;

	for(const auto & [left, right] : {
			std::pair{std::max(0, x - 2), x},
			std::pair{x + 2, std::min(image.width(), x + 4)}
		})
	{
		int count = 0;
		double red = 0.0;
		double green = 0.0;
		double blue = 0.0;
		for(int column = left; column < right; ++column)
		{
			const QColor color = image.pixelColor(column, y);
			if(color.alpha() < 128)
				continue;
			++count;
			red += color.red();
			green += color.green();
			blue += color.blue();
		}
		if(count == 0)
			return true;

		const double deltaRed = stripe.red() - red / count;
		const double deltaGreen = stripe.green() - green / count;
		const double deltaBlue = stripe.blue() - blue / count;
		if(std::sqrt(deltaRed * deltaRed + deltaGreen * deltaGreen + deltaBlue * deltaBlue) > 28.0)
			return true;
	}
	return false;
}

std::vector<QPoint> extendPoleTailThroughTransparentGuide(
	QImage & mask,
	const QImage & source,
	const QImage & alignedGuide,
	int maximumExtra = 4
)
{
	std::vector<QPoint> result;
	if(mask.isNull() || source.isNull() || alignedGuide.isNull()
		|| mask.size() != source.size() || source.size() != alignedGuide.size())
		return result;

	const QRect bounds = alphaBounds(mask, 1);
	if(bounds.isEmpty())
		return result;

	// Split horizontally disjoint flag masks so multi-flag sprites extend each pole independently.
	std::vector<std::pair<int, int>> spans;
	int spanStart = -1;
	for(int x = bounds.left(); x <= bounds.right(); ++x)
	{
		bool hasMask = false;
		for(int y = bounds.top(); y <= bounds.bottom(); ++y)
		{
			if(mask.pixelColor(x, y).alpha() != 0)
			{
				hasMask = true;
				break;
			}
		}
		if(hasMask && spanStart < 0)
			spanStart = x;
		else if(!hasMask && spanStart >= 0)
		{
			spans.emplace_back(spanStart, x - 1);
			spanStart = -1;
		}
	}
	if(spanStart >= 0)
		spans.emplace_back(spanStart, bounds.right());

	for(const auto & [spanLeft, spanRight] : spans)
	{
		int spanBottom = -1;
		for(int y = bounds.bottom(); y >= bounds.top(); --y)
		{
			for(int x = spanLeft; x <= spanRight; ++x)
			{
				if(mask.pixelColor(x, y).alpha() != 0)
				{
					spanBottom = y;
					break;
				}
			}
			if(spanBottom >= 0)
				break;
		}
		if(spanBottom < 0)
			continue;

		std::vector<int> runs(source.width(), 0);
		for(int x = spanLeft; x <= spanRight; ++x)
		{
			for(int y = spanBottom; y >= bounds.top(); --y)
			{
				if(mask.pixelColor(x, y).alpha() == 0)
					break;
				++runs[x];
			}
		}

		int poleX = -1;
		int poleRun = 0;
		for(int x = spanLeft; x < spanRight; ++x)
		{
			const int run = std::min(runs[x], runs[x + 1]);
			if(run > poleRun)
			{
				poleX = x;
				poleRun = run;
			}
		}
		if(poleX < 0 || poleRun < 10)
			continue;

		for(int y = spanBottom + 1; y <= std::min(source.height() - 1, spanBottom + maximumExtra); ++y)
		{
			int sourcePixels = 0;
			int guidePixels = 0;
			for(int x = poleX; x <= poleX + 1; ++x)
			{
				if(source.pixelColor(x, y).alpha() != 0)
					++sourcePixels;
				if(alignedGuide.pixelColor(x, y).alpha() != 0)
					++guidePixels;
			}
			if(sourcePixels == 0 || guidePixels != 0 || !distinctPoleStripe(source, poleX, y))
				break;

			for(int x = poleX; x <= poleX + 1; ++x)
			{
				mask.setPixelColor(x, y, Qt::white);
				result.emplace_back(x, y);
			}
		}
	}
	return result;
}

QImage mapRemovalMaskToGuide(
	const QImage & mask,
	const QSize & guideSize,
	double scale,
	double offsetX,
	double offsetY
)
{
	QImage result(guideSize, QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);
	if(mask.isNull())
		return result;

	for(int y = 0; y < guideSize.height(); ++y)
	{
		for(int x = 0; x < guideSize.width(); ++x)
		{
			const int sourceX = qRound(offsetX + scale * (x + 0.5) - 0.5);
			const int sourceY = qRound(offsetY + scale * (y + 0.5) - 0.5);
			if(sourceX < 0 || sourceY < 0 || sourceX >= mask.width() || sourceY >= mask.height())
				continue;
			if(mask.pixelColor(sourceX, sourceY).alpha() != 0)
				result.setPixelColor(x, y, Qt::white);
		}
	}
	return result;
}

void fillMaskedPixelsFromGuide(
	QImage & source,
	const QImage & guide,
	const QImage & mask,
	bool allowColorCorrection = true,
	int * filledPixelsOut = nullptr,
	bool * colorCorrectedOut = nullptr
)
{
	if(filledPixelsOut)
		*filledPixelsOut = 0;
	if(colorCorrectedOut)
		*colorCorrectedOut = false;
	if(source.isNull() || guide.isNull() || mask.isNull()
		|| source.size() != guide.size() || source.size() != mask.size())
		return;

	source = source.convertToFormat(QImage::Format_RGBA8888);
	const QImage alignedGuide = guide.convertToFormat(QImage::Format_RGBA8888);
	const QImage removalMask = mask.convertToFormat(QImage::Format_RGBA8888);
	std::vector<double> fillColor(3);
	double fillCount = 0.0;
	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * guideRow = alignedGuide.constScanLine(y);
		const uchar * maskRow = removalMask.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			const int offset = x * 4;
			if(maskRow[offset + 3] == 0 || guideRow[offset + 3] == 0)
				continue;
			for(int channel = 0; channel < 3; ++channel)
				fillColor[channel] += guideRow[offset + channel];
			fillCount += 1.0;
		}
	}

	bool correctColor = false;
	std::array<double, 3> colorScale = {{1.0, 1.0, 1.0}};
	if(allowColorCorrection && fillCount > 0.0)
	{
		for(double & channel : fillColor)
			channel /= fillCount;

		std::vector<uchar> nearby(static_cast<size_t>(source.width()) * source.height());
		for(int y = 0; y < source.height(); ++y)
		{
			const uchar * maskRow = removalMask.constScanLine(y);
			for(int x = 0; x < source.width(); ++x)
			{
				if(maskRow[x * 4 + 3] == 0)
					continue;
				for(int targetY = std::max(0, y - 4); targetY <= std::min(source.height() - 1, y + 4); ++targetY)
				{
					for(int targetX = std::max(0, x - 4); targetX <= std::min(source.width() - 1, x + 4); ++targetX)
						nearby[static_cast<size_t>(targetY) * source.width() + targetX] = 1;
				}
			}
		}

		std::array<double, 3> nearbyColor{};
		double nearbyCount = 0.0;
		for(int y = 0; y < source.height(); ++y)
		{
			const uchar * sourceRow = source.constScanLine(y);
			const uchar * maskRow = removalMask.constScanLine(y);
			for(int x = 0; x < source.width(); ++x)
			{
				const int offset = x * 4;
				if(maskRow[offset + 3] != 0
					|| sourceRow[offset + 3] < 192
					|| nearby[static_cast<size_t>(y) * source.width() + x] == 0)
				{
					continue;
				}
				for(int channel = 0; channel < 3; ++channel)
					nearbyColor[channel] += sourceRow[offset + channel];
				nearbyCount += 1.0;
			}
		}
		if(nearbyCount > 0.0)
		{
			double squaredDistance = 0.0;
			for(int channel = 0; channel < 3; ++channel)
			{
				nearbyColor[channel] /= nearbyCount;
				const double delta = fillColor[channel] - nearbyColor[channel];
				squaredDistance += delta * delta;
			}
			if(std::sqrt(squaredDistance) > 120.0)
			{
				correctColor = true;
				for(int channel = 0; channel < 3; ++channel)
					colorScale[channel] = nearbyColor[channel] / std::max(fillColor[channel], 1.0);
			}
		}
	}

	if(filledPixelsOut)
		*filledPixelsOut = static_cast<int>(fillCount);
	if(colorCorrectedOut)
		*colorCorrectedOut = correctColor;

	source.detach();
	for(int y = 0; y < source.height(); ++y)
	{
		uchar * sourceRow = source.scanLine(y);
		const uchar * guideRow = alignedGuide.constScanLine(y);
		const uchar * maskRow = removalMask.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			const int offset = x * 4;
			if(maskRow[offset + 3] == 0 || guideRow[offset + 3] == 0)
				continue;
			if(correctColor)
			{
				for(int channel = 0; channel < 3; ++channel)
					sourceRow[offset + channel] = static_cast<uchar>(std::clamp(
						guideRow[offset + channel] * colorScale[channel] + 0.5,
						0.0,
						255.0
					));
				sourceRow[offset + 3] = guideRow[offset + 3];
			}
			else
				std::copy_n(guideRow + offset, 4, sourceRow + offset);
		}
	}
}

struct BinaryShape
{
	int width = 0;
	int height = 0;
	int left = 0;
	int top = 0;
	int right = -1;
	int bottom = -1;
	size_t area = 0;
	std::vector<uchar> pixels;
	std::vector<std::uint32_t> rowPrefix;

	std::uint32_t rowSum(int y, int left, int right) const
	{
		const size_t rowOffset = static_cast<size_t>(y) * (width + 1);
		return rowPrefix[rowOffset + right] - rowPrefix[rowOffset + left];
	}
};

BinaryShape filledSilhouette(const QImage & image, int minimumAlpha)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	BinaryShape result;
	if(rgba.isNull())
		return result;

	result.width = rgba.width();
	result.height = rgba.height();
	const size_t pixelCount = static_cast<size_t>(result.width) * result.height;
	std::vector<uchar> foreground(pixelCount);
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
			foreground[static_cast<size_t>(y) * result.width + x] = row[x * 4 + 3] >= minimumAlpha;
	}

	std::vector<uchar> exterior(pixelCount);
	std::deque<int> queue;
	const auto addExterior = [&](int x, int y)
	{
		const int index = y * result.width + x;
		if(exterior[index] || foreground[index])
			return;
		exterior[index] = 1;
		queue.push_back(index);
	};
	for(int x = 0; x < result.width; ++x)
	{
		addExterior(x, 0);
		addExterior(x, result.height - 1);
	}
	for(int y = 0; y < result.height; ++y)
	{
		addExterior(0, y);
		addExterior(result.width - 1, y);
	}
	for(size_t index = 0; index < queue.size(); ++index)
	{
		const int current = queue[index];
		const int x = current % result.width;
		const int y = current / result.width;
		if(x > 0)
			addExterior(x - 1, y);
		if(x + 1 < result.width)
			addExterior(x + 1, y);
		if(y > 0)
			addExterior(x, y - 1);
		if(y + 1 < result.height)
			addExterior(x, y + 1);
	}

	// Removed flags create enclosed holes; fill them so they do not distort alignment.
	result.pixels.resize(pixelCount);
	result.rowPrefix.resize(static_cast<size_t>(result.width + 1) * result.height);
	for(int y = 0; y < result.height; ++y)
	{
		const size_t rowOffset = static_cast<size_t>(y) * (result.width + 1);
		for(int x = 0; x < result.width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * result.width + x;
			const uchar filled = foreground[index] || !exterior[index];
			result.pixels[index] = filled;
			result.area += filled;
			if(filled)
			{
				result.left = result.area == 1 ? x : std::min(result.left, x);
				result.top = result.area == 1 ? y : std::min(result.top, y);
				result.right = std::max(result.right, x);
				result.bottom = std::max(result.bottom, y);
			}
			result.rowPrefix[rowOffset + x + 1] =
				result.rowPrefix[rowOffset + x] + filled;
		}
	}
	return result;
}

struct GuideAlignment
{
	QImage alignedGuide;
	double scale = 1.0;
	double offsetX = 0.0;
	double offsetY = 0.0;
	double iou = 0.0;
};

std::optional<GuideAlignment> alignGuideToSource(
	const QImage & source,
	const QImage & guide,
	const QRect & guideBounds
)
{
	BinaryShape sourceShape = filledSilhouette(source, 192);
	if(sourceShape.area == 0)
		sourceShape = filledSilhouette(source, 1);
	if(sourceShape.area == 0 || guideBounds.isEmpty())
		return std::nullopt;

	const QImage guidePixels = guide.convertToFormat(QImage::Format_RGBA8888);
	const QImage guideCrop = guidePixels.copy(guideBounds);
	const double baseScale = std::min(
		static_cast<double>(sourceShape.right - sourceShape.left + 1) / guideBounds.width(),
		static_cast<double>(sourceShape.bottom - sourceShape.top + 1) / guideBounds.height()
	);
	const int minimumHeight = std::max(1, rounded(guideBounds.height() * baseScale * 0.9));
	const int maximumHeight = std::min(
		sourceShape.height,
		rounded(guideBounds.height() * baseScale * 1.1)
	);

	double bestIou = -1.0;
	int bestWidth = 0;
	int bestHeight = 0;
	int bestX = 0;
	int bestY = 0;
	for(int targetHeight = minimumHeight; targetHeight <= maximumHeight; ++targetHeight)
	{
		const double scale = static_cast<double>(targetHeight) / guideBounds.height();
		const int targetWidth = std::max(1, rounded(guideBounds.width() * scale));
		if(targetWidth > sourceShape.width)
			continue;

		size_t guideArea = 0;
		std::vector<std::vector<std::pair<int, int>>> guideIntervals(targetHeight);
		for(int y = 0; y < targetHeight; ++y)
		{
			const int sourceY = std::min(
				guideBounds.height() - 1,
				y * guideBounds.height() / targetHeight
			);
			const uchar * row = guidePixels.constScanLine(guideBounds.y() + sourceY);
			int intervalStart = -1;
			for(int x = 0; x <= targetWidth; ++x)
			{
				const int sourceX = x < targetWidth
					? std::min(
						guideBounds.width() - 1,
						x * guideBounds.width() / targetWidth
					)
					: 0;
				const bool visible = x < targetWidth
					&& row[(guideBounds.x() + sourceX) * 4 + 3] >= 128;
				if(visible && intervalStart < 0)
					intervalStart = x;
				if(visible || intervalStart < 0)
					continue;
				guideIntervals[y].emplace_back(intervalStart, x);
				guideArea += x - intervalStart;
				intervalStart = -1;
			}
		}
		if(guideArea == 0)
			continue;

		for(int y = 0; y <= sourceShape.height - targetHeight; ++y)
		{
			for(int x = 0; x <= sourceShape.width - targetWidth; ++x)
			{
				std::uint32_t intersection = 0;
				for(int templateY = 0; templateY < targetHeight; ++templateY)
				{
					for(const auto & [left, right] : guideIntervals[templateY])
						intersection += sourceShape.rowSum(y + templateY, x + left, x + right);
				}
				const size_t unionArea = sourceShape.area + guideArea - intersection;
				const double iou =
					unionArea == 0 ? 1.0 : static_cast<double>(intersection) / unionArea;
				if(iou <= bestIou)
					continue;
				bestIou = iou;
				bestWidth = targetWidth;
				bestHeight = targetHeight;
				bestX = x;
				bestY = y;
			}
		}
	}
	if(bestWidth == 0 || bestHeight == 0)
		return std::nullopt;

	GuideAlignment result;
	result.alignedGuide = QImage(source.size(), QImage::Format_RGBA8888);
	if(result.alignedGuide.isNull())
		return std::nullopt;
	result.alignedGuide.fill(Qt::transparent);
	const QImage scaledGuide = resizePremultiplied(guideCrop, QSize(bestWidth, bestHeight));
	copyImage(result.alignedGuide, QPoint(bestX, bestY), scaledGuide);
	result.scale = static_cast<double>(bestHeight) / guideBounds.height();
	result.offsetX = bestX - result.scale * guideBounds.x();
	result.offsetY = bestY - result.scale * guideBounds.y();
	result.iou = bestIou;
	return result;
}
}

namespace HighResFlagPortComposer
{
QString placementModeToString(PlacementMode mode)
{
	switch(mode)
	{
		case PlacementMode::Iou:
			return QStringLiteral("iou");
		case PlacementMode::Bounds:
			return QStringLiteral("bounds");
		case PlacementMode::Auto:
		default:
			return QStringLiteral("auto");
	}
}

PlacementMode parsePlacementMode(const QString & value)
{
	const QString normalized = value.trimmed().toLower();
	if(normalized == QStringLiteral("iou"))
		return PlacementMode::Iou;
	if(normalized == QStringLiteral("bounds"))
		return PlacementMode::Bounds;
	return PlacementMode::Auto;
}

Options parseOptions(const QJsonObject & json, const Options & base)
{
	Options result = base;
	if(json.isEmpty())
		return result;

	if(json.value(QStringLiteral("removeFlag")).isBool())
		result.removeFlag = json.value(QStringLiteral("removeFlag")).toBool();
	if(json.value(QStringLiteral("removeShadow")).isBool())
		result.removeShadow = json.value(QStringLiteral("removeShadow")).toBool();
	if(json.value(QStringLiteral("fillHoles")).isBool())
		result.fillHoles = json.value(QStringLiteral("fillHoles")).toBool();
	if(json.value(QStringLiteral("colorCorrectFill")).isBool())
		result.colorCorrectFill = json.value(QStringLiteral("colorCorrectFill")).toBool();
	if(json.value(QStringLiteral("placementMode")).isString())
		result.placementMode = parsePlacementMode(json.value(QStringLiteral("placementMode")).toString());
	if(json.value(QStringLiteral("shrinkThreshold")).isDouble())
	{
		const double raw = json.value(QStringLiteral("shrinkThreshold")).toDouble();
		if(std::isfinite(raw))
			result.shrinkThreshold = std::clamp(std::round(raw * 100.0) / 100.0, 0.10, 2.00);
	}
	if(json.value(QStringLiteral("offsetX")).isDouble())
	{
		const double raw = json.value(QStringLiteral("offsetX")).toDouble();
		if(std::isfinite(raw))
			result.offsetX = std::clamp(static_cast<int>(std::lround(raw)), -256, 256);
	}
	if(json.value(QStringLiteral("offsetY")).isDouble())
	{
		const double raw = json.value(QStringLiteral("offsetY")).toDouble();
		if(std::isfinite(raw))
			result.offsetY = std::clamp(static_cast<int>(std::lround(raw)), -256, 256);
	}
	if(json.value(QStringLiteral("restoreAlpha")).isBool())
		result.restoreAlpha = json.value(QStringLiteral("restoreAlpha")).toBool();
	return result;
}

QJsonObject optionsToJson(const Options & options, bool omitDefaults)
{
	const Options defaults;
	QJsonObject obj;
	if(!omitDefaults || options.removeFlag != defaults.removeFlag)
		obj[QStringLiteral("removeFlag")] = options.removeFlag;
	if(!omitDefaults || options.removeShadow != defaults.removeShadow)
		obj[QStringLiteral("removeShadow")] = options.removeShadow;
	if(!omitDefaults || options.fillHoles != defaults.fillHoles)
		obj[QStringLiteral("fillHoles")] = options.fillHoles;
	if(!omitDefaults || options.colorCorrectFill != defaults.colorCorrectFill)
		obj[QStringLiteral("colorCorrectFill")] = options.colorCorrectFill;
	if(!omitDefaults || options.placementMode != defaults.placementMode)
		obj[QStringLiteral("placementMode")] = placementModeToString(options.placementMode);
	if(!omitDefaults || std::abs(options.shrinkThreshold - defaults.shrinkThreshold) > 1e-6)
		obj[QStringLiteral("shrinkThreshold")] = std::round(options.shrinkThreshold * 100.0) / 100.0;
	if(!omitDefaults || options.offsetX != defaults.offsetX)
		obj[QStringLiteral("offsetX")] = options.offsetX;
	if(!omitDefaults || options.offsetY != defaults.offsetY)
		obj[QStringLiteral("offsetY")] = options.offsetY;
	if(!omitDefaults || options.restoreAlpha != defaults.restoreAlpha)
		obj[QStringLiteral("restoreAlpha")] = options.restoreAlpha;
	return obj;
}

Composition composeForUpscaling(
	const QImage & source,
	const QImage & guide,
	const QImage & removalMask,
	const Options & options
)
{
	Composition result;
	result.guideSize = guide.size();
	QImage highResolution = source.convertToFormat(QImage::Format_RGBA8888);
	if(highResolution.isNull())
	{
		result.image = guide;
		result.diagnostics.fallbackToGuide = true;
		return result;
	}

	QImage effectiveRemovalMask;
	if(options.removeFlag && !removalMask.isNull())
	{
		effectiveRemovalMask = removalMask.convertToFormat(QImage::Format_RGBA8888);
		if(effectiveRemovalMask.size() == highResolution.size())
		{
			for(int y = 0; y < highResolution.height(); ++y)
			{
				const uchar * highRow = highResolution.constScanLine(y);
				const uchar * maskRow = effectiveRemovalMask.constScanLine(y);
				for(int x = 0; x < highResolution.width(); ++x)
				{
					if(maskRow[x * 4 + 3] != 0 && highRow[x * 4 + 3] != 0)
						++result.diagnostics.flagPixels;
				}
			}
		}
		clearMaskedPixels(highResolution, effectiveRemovalMask);
	}

	QImage shadowMask(highResolution.size(), QImage::Format_RGBA8888);
	shadowMask.fill(Qt::transparent);
	for(int y = 0; y < highResolution.height(); ++y)
	{
		uchar * highRow = highResolution.scanLine(y);
		uchar * shadowRow = shadowMask.scanLine(y);
		for(int x = 0; x < highResolution.width(); ++x)
		{
			const uchar alpha = highRow[x * 4 + 3];
			if(alpha != 0 && alpha != 255)
			{
				if(options.removeShadow)
				{
					highRow[x * 4 + 3] = 0;
					shadowRow[x * 4 + 0] = 255;
					shadowRow[x * 4 + 1] = 255;
					shadowRow[x * 4 + 2] = 255;
					shadowRow[x * 4 + 3] = 255;
					++result.diagnostics.shadowPixels;
				}
			}
		}
	}
	result.shadowMask = std::move(shadowMask);

	const int sourceAlphaThreshold = options.removeShadow ? 255 : 1;
	QRect sourceBounds = alphaBounds(highResolution, sourceAlphaThreshold);
	const QRect guideBounds = alphaBounds(guide, 1);
	if(sourceBounds.isEmpty() || guideBounds.isEmpty())
	{
		result.effectiveRemovalMask = std::move(effectiveRemovalMask);
		result.image = guide;
		result.diagnostics.fallbackToGuide = true;
		return result;
	}

	const std::optional<GuideAlignment> alignment = alignGuideToSource(
		highResolution,
		guide,
		guideBounds
	);
	if(!alignment)
	{
		result.effectiveRemovalMask = std::move(effectiveRemovalMask);
		result.image = guide;
		result.diagnostics.fallbackToGuide = true;
		return result;
	}
	result.diagnostics.guideScale = alignment->scale;
	result.diagnostics.alignmentIou = alignment->iou;
	result.diagnostics.alignmentOffsetX = alignment->offsetX;
	result.diagnostics.alignmentOffsetY = alignment->offsetY;

	const QImage & alignedGuide = alignment->alignedGuide;
	if(options.removeFlag && !effectiveRemovalMask.isNull())
	{
		const std::vector<QPoint> extendedTailPixels = extendPoleTailThroughTransparentGuide(
			effectiveRemovalMask,
			highResolution,
			alignedGuide
		);
		if(!extendedTailPixels.empty())
		{
			for(const QPoint & point : extendedTailPixels)
			{
				if(highResolution.pixelColor(point).alpha() != 0)
					++result.diagnostics.flagPixels;
				highResolution.setPixelColor(point, Qt::transparent);
			}
			result.diagnostics.extendedPolePixels = static_cast<int>(extendedTailPixels.size());
			sourceBounds = alphaBounds(highResolution, sourceAlphaThreshold);
			if(sourceBounds.isEmpty())
			{
				result.effectiveRemovalMask = std::move(effectiveRemovalMask);
				result.image = guide;
				result.diagnostics.fallbackToGuide = true;
				return result;
			}
		}
	}
	const double selectedGuideScale = alignment->scale;
	const double selectedGuideOffsetX = alignment->offsetX;
	const double selectedGuideOffsetY = alignment->offsetY;
	const QImage guideFlagMask = options.removeFlag
		? mapRemovalMaskToGuide(
			effectiveRemovalMask,
			guide.size(),
			selectedGuideScale,
			selectedGuideOffsetX,
			selectedGuideOffsetY
		)
		: QImage();
	if(options.removeFlag && options.fillHoles && !effectiveRemovalMask.isNull())
	{
		fillMaskedPixelsFromGuide(
			highResolution,
			alignedGuide,
			effectiveRemovalMask,
			options.colorCorrectFill,
			&result.diagnostics.filledPixels,
			&result.diagnostics.colorCorrected
		);
		sourceBounds = alphaBounds(highResolution, sourceAlphaThreshold);
		if(sourceBounds.isEmpty())
		{
			result.effectiveRemovalMask = std::move(effectiveRemovalMask);
			result.image = guide;
			result.diagnostics.fallbackToGuide = true;
			return result;
		}
	}
	result.effectiveRemovalMask = std::move(effectiveRemovalMask);

	QRect guideMainBounds;
	const QImage guidePixels = guide.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < guidePixels.height(); ++y)
	{
		for(int x = 0; x < guidePixels.width(); ++x)
		{
			if(guidePixels.pixelColor(x, y).alpha() == 0
				|| (!guideFlagMask.isNull() && guideFlagMask.pixelColor(x, y).alpha() != 0))
				continue;
			guideMainBounds = guideMainBounds.isNull()
				? QRect(x, y, 1, 1)
				: guideMainBounds.united(QRect(x, y, 1, 1));
		}
	}
	if(guideMainBounds.isEmpty())
		guideMainBounds = guideBounds;

	const QSize composedSize(
		std::max(1, rounded(guide.width() * selectedGuideScale)),
		std::max(1, rounded(guide.height() * selectedGuideScale))
	);
	QImage baseLayer(composedSize, QImage::Format_RGBA8888);
	QImage highLayer(composedSize, QImage::Format_RGBA8888);
	if(baseLayer.isNull() || highLayer.isNull())
	{
		result.image = guide;
		result.diagnostics.fallbackToGuide = true;
		return result;
	}
	baseLayer.fill(Qt::transparent);
	highLayer.fill(Qt::transparent);

	const int targetLeft = rounded(guideMainBounds.left() * selectedGuideScale);
	const int targetTop = rounded(guideMainBounds.top() * selectedGuideScale);
	const int targetRight = rounded((guideMainBounds.left() + guideMainBounds.width()) * selectedGuideScale);
	const int targetBottom = rounded((guideMainBounds.top() + guideMainBounds.height()) * selectedGuideScale);
	const QRect targetBounds(
		targetLeft,
		targetTop,
		std::max(1, targetRight - targetLeft),
		std::max(1, targetBottom - targetTop)
	);

	const double sourceScale = std::min(
		static_cast<double>(targetBounds.width()) / sourceBounds.width(),
		static_cast<double>(targetBounds.height()) / sourceBounds.height()
	);
	result.diagnostics.sourceScale = sourceScale;
	const double shrinkThreshold = std::clamp(options.shrinkThreshold, 0.1, 2.0);
	const bool useIouPlacement =
		options.placementMode == PlacementMode::Iou
		|| (options.placementMode == PlacementMode::Auto && sourceScale < shrinkThreshold);
	result.diagnostics.effectivePlacement =
		useIouPlacement ? PlacementMode::Iou : PlacementMode::Bounds;

	const QImage scaledGuide = resizeNearest(guide, composedSize);
	copyImage(baseLayer, QPoint(0, 0), scaledGuide);
	const QPoint userOffset(options.offsetX, options.offsetY);
	// When an extra protruding spire or ornament makes sourceBounds much larger than the guide,
	// fitting sourceBounds into targetBounds shrinks the whole building; place using IoU alignment instead.
	if(useIouPlacement)
	{
		const QPoint sourcePosition(
			rounded(-selectedGuideOffsetX) + userOffset.x(),
			rounded(-selectedGuideOffsetY) + userOffset.y()
		);
		copyImage(highLayer, sourcePosition, highResolution);
		result.diagnostics.frameInSourceX = -static_cast<double>(sourcePosition.x());
		result.diagnostics.frameInSourceY = -static_cast<double>(sourcePosition.y());
		result.diagnostics.frameInSourceWidth = static_cast<double>(composedSize.width());
		result.diagnostics.frameInSourceHeight = static_cast<double>(composedSize.height());
	}
	else
	{
		const QSize scaledSize(
			std::max(1, rounded(sourceBounds.width() * sourceScale)),
			std::max(1, rounded(sourceBounds.height() * sourceScale))
		);
		const QImage scaledSource = resizePremultiplied(
			highResolution.copy(sourceBounds),
			scaledSize
		);
		const QPoint sourcePosition(
			targetBounds.x() + (targetBounds.width() - scaledSource.width()) / 2 + userOffset.x(),
			targetBounds.y() + targetBounds.height() - scaledSource.height() + userOffset.y()
		);
		copyImage(highLayer, sourcePosition, scaledSource);
		const double actualScaleX = static_cast<double>(scaledSize.width()) / sourceBounds.width();
		const double actualScaleY = static_cast<double>(scaledSize.height()) / sourceBounds.height();
		result.diagnostics.frameInSourceX =
			sourceBounds.x() - static_cast<double>(sourcePosition.x()) / actualScaleX;
		result.diagnostics.frameInSourceY =
			sourceBounds.y() - static_cast<double>(sourcePosition.y()) / actualScaleY;
		result.diagnostics.frameInSourceWidth =
			static_cast<double>(composedSize.width()) / actualScaleX;
		result.diagnostics.frameInSourceHeight =
			static_cast<double>(composedSize.height()) / actualScaleY;
	}
	if(!guideFlagMask.isNull())
	{
		const QImage scaledGuideFlagMask = resizeNearest(guideFlagMask, composedSize);
		for(int y = 0; y < baseLayer.height(); ++y)
		{
			uchar * baseRow = baseLayer.scanLine(y);
			const uchar * highRow = highLayer.constScanLine(y);
			const uchar * flagRow = scaledGuideFlagMask.constScanLine(y);
			for(int x = 0; x < baseLayer.width(); ++x)
			{
				const int offset = x * 4;
				if(flagRow[offset + 3] == 0 || highRow[offset + 3] != 0)
					continue;
				baseRow[offset + 0] = 0;
				baseRow[offset + 1] = 0;
				baseRow[offset + 2] = 0;
				baseRow[offset + 3] = 0;
			}
		}
	}
	compositeAtop(baseLayer, highLayer);
	result.image = std::move(baseLayer);
	return result;
}

Composition composeForUpscaling(const QImage & source, const QImage & guide, const QImage & removalMask)
{
	return composeForUpscaling(source, guide, removalMask, Options{});
}

QImage buildOutputMask(const QImage & guide, const QSize & outputSize)
{
	if(guide.isNull() || !outputSize.isValid())
		return {};
	const QImage rgba = guide.convertToFormat(QImage::Format_RGBA8888);
	if(rgba.isNull())
		return {};
	if(rgba.size() == outputSize)
		return rgba;

	const int width = rgba.width();
	const int height = rgba.height();
	int xbrzFactor = 0;
	const int factorX = outputSize.width() / width;
	const int factorY = outputSize.height() / height;
	if(outputSize.width() == width * factorX
		&& outputSize.height() == height * factorY
		&& factorX == factorY
		&& factorX >= 4
		&& factorX <= xbrz::SCALE_FACTOR_MAX)
	{
		xbrzFactor = factorX;
	}
	else if(outputSize.width() <= width * 4 && outputSize.height() <= height * 4)
	{
		xbrzFactor = 4;
	}

	if(xbrzFactor == 0)
	{
		return rgba.scaled(outputSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
			.convertToFormat(QImage::Format_RGBA8888);
	}

	std::vector<uint32_t> sourcePixels(static_cast<size_t>(width) * height);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		uint32_t * dst = sourcePixels.data() + static_cast<size_t>(y) * width;
		for(int x = 0; x < width; ++x)
			dst[x] = (static_cast<uint32_t>(row[x * 4 + 3]) << 24) | 0x00FFFFFFU;
	}

	const int scaledWidth = width * xbrzFactor;
	const int scaledHeight = height * xbrzFactor;
	std::vector<uint32_t> scaledPixels(static_cast<size_t>(scaledWidth) * scaledHeight);
	xbrz::ScalerCfg config;
	config.equalColorTolerance = 5.0;
	xbrz::scale(
		static_cast<size_t>(xbrzFactor),
		sourcePixels.data(),
		scaledPixels.data(),
		width,
		height,
		xbrz::ColorFormat::ARGB_CLAMPED,
		config
	);

	QImage mask(scaledWidth, scaledHeight, QImage::Format_RGBA8888);
	if(mask.isNull())
		return {};
	for(int y = 0; y < scaledHeight; ++y)
	{
		const uint32_t * src = scaledPixels.data() + static_cast<size_t>(y) * scaledWidth;
		uchar * dst = mask.scanLine(y);
		for(int x = 0; x < scaledWidth; ++x)
		{
			const uchar alpha = static_cast<uchar>((src[x] >> 24) & 0xFFU);
			dst[x * 4 + 0] = 255;
			dst[x * 4 + 1] = 255;
			dst[x * 4 + 2] = 255;
			dst[x * 4 + 3] = alpha;
		}
	}
	if(mask.size() == outputSize)
		return mask;
	return mask.scaled(outputSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
		.convertToFormat(QImage::Format_RGBA8888);
}

QImage composePreview(
	const QImage & source,
	const QImage & guide,
	const QImage & removalMask,
	const Options & options,
	Composition * compositionOut
)
{
	Composition composition = composeForUpscaling(source, guide, removalMask, options);
	if(composition.image.isNull())
	{
		if(compositionOut)
			*compositionOut = std::move(composition);
		return {};
	}
	const QSize outputSize = guide.size() * outputScale;
	QImage result = composition.image.scaled(
		outputSize,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGBA8888);
	if(options.restoreAlpha)
	{
		const QImage guideMask = buildOutputMask(guide, outputSize);
		if(guideMask.isNull())
		{
			if(compositionOut)
				*compositionOut = std::move(composition);
			return {};
		}
		result.detach();
		for(int y = 0; y < result.height(); ++y)
		{
			uchar * row = result.scanLine(y);
			const uchar * maskRow = guideMask.constScanLine(y);
			for(int x = 0; x < result.width(); ++x)
				row[x * 4 + 3] = maskRow[x * 4 + 3];
		}
	}
	if(compositionOut)
		*compositionOut = std::move(composition);
	return result;
}

QImage composePreview(const QImage & source, const QImage & guide, const QImage & removalMask)
{
	return composePreview(source, guide, removalMask, Options{}, nullptr);
}
}
