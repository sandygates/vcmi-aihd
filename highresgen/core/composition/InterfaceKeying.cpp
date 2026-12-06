/*
 * InterfaceKeying.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "InterfaceKeying.h"
#include "InterfaceKeyingInternal.h"
#include "../imaging/HighResMask.h"
#include "../segmentation/GrabCutRefiner.h"

#include <QPainter>
#include <QPainterPath>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace InterfaceKeyingInternal;

QImage InterfaceKeying::buildAlphaMask(const QImage & sourceImage, const QImage & backgroundImage)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage background = backgroundImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || background.isNull() || source.size() != background.size())
		return {};

	const int width = source.width();
	const int height = source.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	size_t transparentPixelCount = 0;
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
			if(row[x * 4 + 3] == 0)
				++transparentPixelCount;
	}
	const bool hasAlphaSilhouette = transparentPixelCount * 100
		>= pixelCount * minimumSilhouetteTransparencyPercent;

	std::vector<float> coverage(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		const uchar * backgroundRow = background.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(sourceRow[x * 4 + 3] == 0)
				continue;
			if(hasAlphaSilhouette)
				coverage[index] = backgroundDifference(sourceRow + x * 4, backgroundRow + x * 4) > keyThreshold ? 1.0f : 0.0f;
			else
				coverage[index] = backgroundDifference(sourceRow + x * 4, backgroundRow + x * 4) <= keyThreshold ? 0.0f : 1.0f;
		}
	}

	std::vector<float> processedCoverage;
	std::vector<float> silhouetteSupport;
	if(hasAlphaSilhouette)
	{
		// Recover edge pixels whose alpha was dropped during upscaling when the guide still supports them.
		silhouetteSupport.resize(pixelCount);
		for(int y = 0; y < height; ++y)
		{
			const uchar * row = source.constScanLine(y);
			for(int x = 0; x < width; ++x)
				silhouetteSupport[static_cast<size_t>(y) * width + x] =
					row[x * 4 + 3] != 0 ? 1.0f : 0.0f;
		}
		silhouetteSupport = morphologicalCoverage(
			silhouetteSupport,
			width,
			height,
			boundaryDilateRadius,
			true
		);
		processedCoverage = morphologicalCoverage(coverage, width, height, boundaryCloseRadius, true);
		processedCoverage = morphologicalCoverage(processedCoverage, width, height, boundaryCloseRadius, false);
		processedCoverage = morphologicalCoverage(processedCoverage, width, height, boundaryDilateRadius, true);
		processedCoverage = blurCoverage(
			processedCoverage,
			width,
			height,
			boundaryBlurKernel,
			boundaryBlurKernelSum
		);
	}
	else
	{
		processedCoverage = blurCoverage(coverage, width, height, featherKernel, featherKernelSum);
	}

	QImage mask(source.size(), QImage::Format_ARGB32);
	if(mask.isNull())
		return {};

	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		QRgb * maskRow = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			const float sourceAlpha = sourceRow[x * 4 + 3];
			const size_t index = static_cast<size_t>(y) * width + x;
			const float coverage = processedCoverage[index]
				* (hasAlphaSilhouette ? silhouetteSupport[index] : 1.0f);
			const float alpha = hasAlphaSilhouette && sourceAlpha == 0.0f
				? 255.0f * coverage
				: sourceAlpha * coverage;
			maskRow[x] = qRgba(255, 255, 255, std::clamp(static_cast<int>(std::lround(alpha)), 0, 255));
		}
	}
	return mask;
}

QImage InterfaceKeying::buildOpaqueAlphaMask(
	const QImage & sourceImage,
	const QImage & guideImage
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || guide.isNull())
		return {};

	const int width = source.width();
	const int height = source.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;

	const std::vector<uchar> guideBackground = guideBackgroundMask(guide, source.size());
	if(guideBackground.empty())
		return {};
	std::vector<uchar> guideForeground(static_cast<size_t>(guide.width()) * guide.height());
	for(int y = 0; y < guide.height(); ++y)
	{
		const uchar * row = guide.constScanLine(y);
		for(int x = 0; x < guide.width(); ++x)
			guideForeground[static_cast<size_t>(y) * guide.width() + x] =
				row[x * 4 + 3] >= 96;
	}
	const OpaqueBackgroundModel backgroundModel = estimateOpaqueBackground(source, guideBackground);
	const std::array<int, 3> & backgroundColor = backgroundModel.color;
	const int backgroundThreshold = backgroundModel.threshold;

	std::vector<uchar> backgroundLike(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const uchar * pixel = row + x * 4;
			const int deltaRed = static_cast<int>(pixel[0]) - backgroundColor[0];
			const int deltaGreen = static_cast<int>(pixel[1]) - backgroundColor[1];
			const int deltaBlue = static_cast<int>(pixel[2]) - backgroundColor[2];
			const int distanceSquared = deltaRed * deltaRed + deltaGreen * deltaGreen + deltaBlue * deltaBlue;
			backgroundLike[static_cast<size_t>(y) * width + x] =
				pixel[3] == 0 || distanceSquared <= backgroundThreshold * backgroundThreshold;
		}
	}
	const auto floodBackground = [pixelCount, width, height](const std::vector<uchar> & seeds)
	{
		std::vector<uchar> background(pixelCount);
		std::vector<int> queue;
		queue.reserve(pixelCount);
		const auto addSeed = [&](int index)
		{
			if(!seeds[index] || background[index])
				return;
			background[index] = 1;
			queue.push_back(index);
		};

		for(int x = 0; x < width; ++x)
		{
			addSeed(x);
			addSeed((height - 1) * width + x);
		}
		for(int y = 1; y + 1 < height; ++y)
		{
			addSeed(y * width);
			addSeed(y * width + width - 1);
		}

		for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
		{
			const int index = queue[queueIndex];
			const int x = index % width;
			const int y = index / width;
			if(x > 0)
				addSeed(index - 1);
			if(x + 1 < width)
				addSeed(index + 1);
			if(y > 0)
				addSeed(index - width);
			if(y + 1 < height)
				addSeed(index + width);
		}
		return background;
	};

	std::vector<uchar> background = floodBackground(backgroundLike);
	size_t backgroundPixelCount = std::count(background.begin(), background.end(), 1);
	if(backgroundPixelCount * 100 < pixelCount * static_cast<size_t>(minimumOpaqueForegroundPercent))
	{
		// A nearly uniform source may not contain a border-connected background seed.
		std::vector<uchar> fallbackSeeds = backgroundLike;
		for(size_t index = 0; index < pixelCount; ++index)
			fallbackSeeds[index] = fallbackSeeds[index] || guideBackground[index];
		background = floodBackground(fallbackSeeds);
		backgroundPixelCount = std::count(background.begin(), background.end(), 1);
	}
	const size_t sourceForegroundCount = pixelCount - backgroundPixelCount;
	if(backgroundPixelCount * 100
			< pixelCount * static_cast<size_t>(minimumOpaqueForegroundPercent)
		|| (
			backgroundPixelCount * 100
				> pixelCount * static_cast<size_t>(100 - minimumOpaqueForegroundPercent)
			&& sourceForegroundCount < minimumOpaqueComponentPixels
		))
		return {};

	std::vector<float> coverage(pixelCount, 1.0f);
	for(size_t index = 0; index < pixelCount; ++index)
		if(background[index])
			coverage[index] = 0.0f;
	alignCoverageWithGuide(
		coverage,
		guideForeground,
		guide.width(),
		guide.height(),
		width,
		height
	);
	removeGuideUnsupportedComponents(
		coverage,
		guideForeground,
		guide.width(),
		guide.height(),
		width,
		height
	);
	coverage = smoothOpaqueCoverage(std::move(coverage), width, height);
	removeGuideUnsupportedComponents(
		coverage,
		guideForeground,
		guide.width(),
		guide.height(),
		width,
		height
	);

	QImage mask(source.size(), QImage::Format_ARGB32);
	if(mask.isNull())
		return {};

	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		QRgb * maskRow = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			const float softCoverage = std::clamp(
				(coverage[static_cast<size_t>(y) * width + x] - opaqueAlphaSmoothLow)
					/ (opaqueAlphaSmoothHigh - opaqueAlphaSmoothLow),
				0.0f,
				1.0f
			);
			const float smoothCoverage = softCoverage * softCoverage * (3.0f - 2.0f * softCoverage);
			const float alpha = sourceRow[x * 4 + 3] * smoothCoverage;
			maskRow[x] = qRgba(255, 255, 255, std::clamp(static_cast<int>(std::lround(alpha)), 0, 255));
		}
	}
	return mask;
}

QImage InterfaceKeying::buildGuideAlphaMask(const QImage & sourceImage, const QImage & guideImage)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || guide.isNull())
		return {};

	// Preserve the small silhouette before the final contour is smoothed.
	const double scale = std::min(static_cast<double>(source.width()) / guide.width(), static_cast<double>(source.height()) / guide.height());
	const std::vector<float> coverage = transformedGuideAlpha(guide, source.size(), scale, 0, 0);
	if(coverage.empty())
		return {};

	QImage mask(source.size(), QImage::Format_ARGB32);
	if(mask.isNull())
		return {};

	size_t visiblePixels = 0;
	for(int y = 0; y < source.height(); ++y)
	{
		QRgb * maskRow = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < source.width(); ++x)
		{
			const float alpha = 255.0f * coverage[static_cast<size_t>(y) * source.width() + x];
			const int roundedAlpha = std::clamp(static_cast<int>(std::lround(alpha)), 0, 255);
			if(roundedAlpha >= 16)
				++visiblePixels;
			maskRow[x] = qRgba(255, 255, 255, roundedAlpha);
		}
	}
	if(visiblePixels * 100 < static_cast<size_t>(source.width()) * source.height() * minimumOpaqueForegroundPercent)
		return {};
	return mask;
}

QImage InterfaceKeying::simplifyMainSilhouetteMask(
	const QImage & maskImage,
	const QImage & sourceImage
)
{
	QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	if(mask.isNull() || source.isNull() || mask.size() != source.size())
		return {};
	removeSmallMaskComponents(mask);
	fillEnclosedMaskHoles(mask);
	return smoothMainSilhouette(mask, source);
}

QImage InterfaceKeying::carveBackgroundLikePixelsOutsideGuide(
	const QImage & maskImage,
	const QImage & guideMaskImage,
	const QImage & sourceImage,
	const QImage & backgroundImage
)
{
	QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideMaskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage background = backgroundImage.convertToFormat(QImage::Format_RGBA8888);
	if(
		mask.isNull()
		|| guide.isNull()
		|| source.isNull()
		|| background.isNull()
		|| mask.size() != guide.size()
		|| mask.size() != source.size()
		|| mask.size() != background.size()
	)
	{
		return mask;
	}

	const int width = mask.width();
	const int height = mask.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> guideForeground(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = guide.constScanLine(y);
		for(int x = 0; x < width; ++x)
			guideForeground[static_cast<size_t>(y) * width + x] =
				row[x * 4 + 3] >= silhouetteAlphaThreshold;
	}

	constexpr int envelopeRadius = 2;
	std::vector<uchar> guideEnvelope(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			bool selected = false;
			for(
				int offsetY = -envelopeRadius;
				offsetY <= envelopeRadius && !selected;
				++offsetY
			)
			{
				const int sampleY = std::clamp(y + offsetY, 0, height - 1);
				for(int offsetX = -envelopeRadius; offsetX <= envelopeRadius; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, width - 1);
					if(guideForeground[static_cast<size_t>(sampleY) * width + sampleX])
					{
						selected = true;
						break;
					}
				}
			}
			guideEnvelope[static_cast<size_t>(y) * width + x] = selected;
		}
	}

	std::vector<std::array<uchar, 3>> completedBackground(pixelCount);
	std::vector<uchar> backgroundKnown(pixelCount);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = background.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(row[x * 4 + 3] == 0)
				continue;
			const size_t index = static_cast<size_t>(y) * width + x;
			completedBackground[index] = {row[x * 4], row[x * 4 + 1], row[x * 4 + 2]};
			backgroundKnown[index] = 1;
			queue.push_back(static_cast<int>(index));
		}
	}

	static constexpr std::array<int, 4> offsetX = {0, 1, 0, -1};
	static constexpr std::array<int, 4> offsetY = {-1, 0, 1, 0};
	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int index = queue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
		{
			const int neighborX = x + offsetX[neighborIndex];
			const int neighborY = y + offsetY[neighborIndex];
			if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
				continue;
			const int neighbor = neighborY * width + neighborX;
			if(backgroundKnown[neighbor])
				continue;
			completedBackground[neighbor] = completedBackground[index];
			backgroundKnown[neighbor] = 1;
			queue.push_back(neighbor);
		}
	}

	for(int y = 0; y < height; ++y)
	{
		uchar * maskRow = mask.scanLine(y);
		const uchar * guideRow = guide.constScanLine(y);
		const uchar * sourceRow = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(guideForeground[index])
				continue;
			if(!guideEnvelope[index])
			{
				maskRow[x * 4 + 3] = 0;
				continue;
			}
			if(!backgroundKnown[index])
				continue;
			const std::array<uchar, 3> & color = completedBackground[index];
			const int red = static_cast<int>(sourceRow[x * 4]) - color[0];
			const int green = static_cast<int>(sourceRow[x * 4 + 1]) - color[1];
			const int blue = static_cast<int>(sourceRow[x * 4 + 2]) - color[2];
			if(
				red * red + green * green + blue * blue
				<= unifiedBackgroundThreshold * unifiedBackgroundThreshold
			)
			{
				maskRow[x * 4 + 3] = 0;
			}
		}
	}
	return mask;
}

std::optional<InterfaceKeying::GuideCutout> InterfaceKeying::buildGuideCutout(
	const QImage & sourceImage,
	const QImage & guideImage,
	const QImage & factionBackground
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || guide.isNull())
		return std::nullopt;

	GuideTranslationAlignment alignment = alignGuideTranslation(source, guide);
	if(!hasGuideCorrespondence(alignment))
	{
		if(factionBackground.isNull())
			return std::nullopt;
		alignment = {};
	}

	const double scale = std::min(static_cast<double>(source.width()) / guide.width(), static_cast<double>(source.height()) / guide.height());
	const int sourceOffsetX = static_cast<int>(std::lround(alignment.offsetX * scale));
	const int sourceOffsetY = static_cast<int>(std::lround(alignment.offsetY * scale));
	QImage colorAlignedSource = translateImage(source, sourceOffsetX, sourceOffsetY);
	if(colorAlignedSource.isNull())
		return std::nullopt;

	const QImage guideMask = buildGuideAlphaMask(source, guide);
	if(guideMask.isNull())
		return std::nullopt;
	QImage mask = guideMask;

	bool refinedBySource = false;
	double refinedScale = 1.0;
	int refinedOffsetX = 0;
	int refinedOffsetY = 0;
	QImage alignedSource = source;
	QImage guideDetailMask;
	bool usedUnifiedMask = false;
	const QImage unifiedMask = unifiedForegroundMask(source, mask, factionBackground);
	if(!unifiedMask.isNull())
	{
		mask = unifiedMask;
		removeSmallMaskComponents(mask);
		fillEnclosedMaskHoles(mask);
		mask = smoothMainSilhouette(mask, alignedSource);
		mask = restoreBorderConnectedGuideDetails(
			mask,
			guideMask,
			&guideDetailMask
		);
		mask = restoreNarrowBoundaryDetails(mask, guideMask);
		if(mask.isNull())
			return std::nullopt;
		refinedBySource = true;
		usedUnifiedMask = true;
	}
	else
	{
		QImage refinedMask = refineGuideBoundary(source, mask);
		if(!refinedMask.isNull())
		{
			const BoundaryAlignment boundaryAlignment = alignRefinedBoundary(mask, refinedMask, 1.125);
			QImage sourceForBoundary = alignedSource;
			QImage boundaryMask = refinedMask;
			if(boundaryAlignment.score > 0.0)
			{
				sourceForBoundary = transformedImage(source, boundaryAlignment, true);
				boundaryMask = transformedMaskImage(refinedMask, boundaryAlignment);
				refinedScale = boundaryAlignment.scale;
				refinedOffsetX = boundaryAlignment.offsetX;
				refinedOffsetY = boundaryAlignment.offsetY;
			}
			const QImage combined = combineGuideWithRefinedBoundary(mask, boundaryMask, refinedBySource);
			if(!combined.isNull())
			{
				alignedSource = sourceForBoundary;
				mask = combined;
			}
		}
		else
		{
			alignedSource = colorAlignedSource;
			mask = buildGuideAlphaMask(colorAlignedSource, guide);
		}
	}
	if(mask.isNull())
		return std::nullopt;
	if(!usedUnifiedMask)
	{
		const QImage boundaryDetailMask = mask;
		mask = smoothMainSilhouette(mask, alignedSource);
		if(mask.isNull())
			return std::nullopt;
		mask = restoreNarrowBoundaryDetails(mask, boundaryDetailMask);
		if(mask.isNull())
			return std::nullopt;
	}

	return GuideCutout{
		alignedSource,
		mask,
		std::move(guideDetailMask),
		refinedOffsetX,
		refinedOffsetY,
		refinedScale,
		alignment.score,
		alignment.colorScore,
		alignment.ncc,
		alignment.edgeNcc,
		refinedBySource
	};
}

int InterfaceKeying::opaqueBoundaryDeviation(const QImage & maskImage, const QImage & guideImage)
{
	const QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	if(mask.isNull())
		return std::numeric_limits<int>::max();

	const QImage guide = guideImage.convertToFormat(QImage::Format_RGBA8888);
	if(guide.isNull())
		return std::numeric_limits<int>::max();

	const auto foreground = [](const QImage & image, int alphaThreshold)
	{
		const int width = image.width();
		const int height = image.height();
		std::vector<uchar> result(static_cast<size_t>(width) * height);
		for(int y = 0; y < height; ++y)
		{
			const uchar * row = image.constScanLine(y);
			for(int x = 0; x < width; ++x)
				result[static_cast<size_t>(y) * width + x] = row[x * 4 + 3] >= alphaThreshold;
		}
		return result;
	};

	const std::vector<uchar> maskForeground = foreground(mask, 128);
	const std::vector<uchar> guideForeground = foreground(guide, 96);
	const GuideAlignment alignment = alignGuide(
		alignmentForeground(maskForeground, mask.width(), mask.height()),
		guideForeground,
		guide.width(),
		guide.height(),
		mask.width(),
		mask.height()
	);
	if(alignment.score < minimumGuideAlignmentScore)
		return std::numeric_limits<int>::max();
	if(std::abs(alignment.score - 1.0) <= 1e-9
		&& std::abs(alignment.scale - 1.0) <= 1e-9
		&& alignment.offsetX == 0
		&& alignment.offsetY == 0
		&& maskForeground == guideForeground)
		return 0;
	std::vector<float> guideCoverage = transformedGuideCoverage(
		guideForeground,
		guide.width(),
		guide.height(),
		mask.width(),
		mask.height(),
		alignment.scale,
		alignment.offsetX,
		alignment.offsetY
	);
	guideCoverage = smoothGuideCoverage(
		std::move(guideCoverage),
		mask.width(),
		mask.height()
	);
	std::vector<uchar> filledAlignedGuide(guideCoverage.size());
	for(size_t index = 0; index < guideCoverage.size(); ++index)
		filledAlignedGuide[index] = guideCoverage[index] > 0.5f;
	const std::vector<BoundaryPoint> maskBoundary = boundaryPoints(
		maskForeground,
		mask.width(),
		mask.height()
	);
	const std::vector<BoundaryPoint> alignedGuideBoundary = boundaryPoints(
		filledAlignedGuide,
		mask.width(),
		mask.height()
	);
	if(maskBoundary.empty() || alignedGuideBoundary.empty())
		return std::numeric_limits<int>::max();

	const int validSegmentTolerance = std::max(3, std::min(mask.width(), mask.height()) / 12);
	std::vector<BoundaryPoint> validGuideBoundary;
	validGuideBoundary.reserve(alignedGuideBoundary.size());
	for(const BoundaryPoint & guidePoint : alignedGuideBoundary)
	{
		int minimum = std::numeric_limits<int>::max();
		for(const BoundaryPoint & maskPoint : maskBoundary)
		{
			minimum = std::min(
				minimum,
				std::max(
					std::abs(guidePoint.x - maskPoint.x),
					std::abs(guidePoint.y - maskPoint.y)
				)
			);
		}
		if(minimum <= validSegmentTolerance)
			validGuideBoundary.push_back(guidePoint);
	}
	if(validGuideBoundary.empty())
		return std::numeric_limits<int>::max();

	return std::max(
		percentileBoundaryDistance(maskBoundary, validGuideBoundary),
		percentileBoundaryDistance(validGuideBoundary, maskBoundary)
	);
}
