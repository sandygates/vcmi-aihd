/*
 * InterfaceKeyingInternal.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "InterfaceKeying.h"

#include <QImage>
#include <QSize>

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace InterfaceKeyingInternal
{
inline constexpr int keyThreshold = 48;
inline constexpr size_t minimumSilhouetteTransparencyPercent = 5;
inline constexpr int boundaryCloseRadius = 4;
inline constexpr int boundaryDilateRadius = 3;
inline constexpr int boundaryBlurRadius = 4;
inline constexpr int featherRadius = 2;
inline constexpr int opaqueBackgroundBorderWidth = 4;
inline constexpr int opaqueBackgroundThresholdMinimum = 42;
inline constexpr int opaqueBackgroundThresholdMaximum = 75;
inline constexpr int opaqueBackgroundThresholdPadding = 10;
inline constexpr int opaqueBackgroundGuideAlpha = 64;
inline constexpr int opaqueBackgroundPercentile = 85;
inline constexpr int opaqueBackgroundMinimumSamples = 64;
inline constexpr int opaqueForegroundCloseRadius = 2;
inline constexpr int opaqueForegroundDilateRadius = 1;
inline constexpr int opaqueGuideSafetyRadius = 2;
inline constexpr double minimumGuideAlignmentScore = 0.65;
inline constexpr double minimumGuideCorrespondenceNcc = 0.35;
inline constexpr double minimumGuideCorrespondenceScore = 0.45;
inline constexpr int guideTranslationSearchRadius = 6;
inline constexpr int guideBoundaryBandRadius = 4;
inline constexpr int guideBoundaryGraphIterations = 5;
inline constexpr double guideBoundaryPriorWeight = 1.0;
inline constexpr int guideBoundaryAlignmentSearchRadius = 4;
inline constexpr std::array<double, 9> guideBoundaryAlignmentScales = {0.90, 0.95, 1.0, 1.05, 1.10, 1.125, 1.15, 1.20, 1.25};
inline constexpr int refinedBoundaryTrimRadius = 0;
inline constexpr int unifiedBackgroundThreshold = 60;
inline constexpr int unifiedEdgeThreshold = 35;
inline constexpr int unifiedGuidePriorThreshold = 32;
inline constexpr size_t minimumTemporalComponentPixels = 32;
inline constexpr int minimumRefinedGuidePercent = 30;
inline constexpr int maximumRefinedGuidePercent = 160;
inline constexpr int minimumRefinedComponentOverlapPercent = 5;
inline constexpr float opaqueAlphaSmoothLow = 0.30f;
inline constexpr float opaqueAlphaSmoothHigh = 0.70f;
inline constexpr int minimumOpaqueForegroundPercent = 5;
inline constexpr size_t minimumOpaqueComponentPixels = 16;
inline constexpr int silhouetteAlphaThreshold = 16;
inline constexpr int silhouetteAlphaCutoff = 8;
inline constexpr int guideDetailComponentAlpha = 128;
inline constexpr size_t maximumGuideDetailMainOverlapPercent = 20;
inline constexpr int silhouetteSmoothingIterations = 4;
inline constexpr int silhouetteSupersampleScale = 4;
inline constexpr std::array<int, featherRadius * 2 + 1> featherKernel = {1, 4, 6, 4, 1};
inline constexpr int featherKernelSum = 16;
inline constexpr std::array<int, boundaryBlurRadius * 2 + 1> boundaryBlurKernel = {1, 4, 10, 16, 19, 16, 10, 4, 1};
inline constexpr int boundaryBlurKernelSum = 81;

struct OpaqueBackgroundModel
{
	std::array<int, 3> color = {};
	int threshold = 50;
};

struct BoundaryPoint
{
	int x = 0;
	int y = 0;
};

struct GuideAlignment
{
	std::vector<uchar> mask;
	double scale = 1.0;
	int offsetX = 0;
	int offsetY = 0;
	double score = 0.0;
};

struct GuideTranslationAlignment
{
	int offsetX = 0;
	int offsetY = 0;
	double score = 0.0;
	double colorScore = 0.0;
	double ncc = 0.0;
	double edgeNcc = 0.0;
};

struct BoundaryAlignment
{
	double scale = 1.0;
	int offsetX = 0;
	int offsetY = 0;
	double score = 0.0;
};

template<size_t Size>
std::vector<float> blurCoverage(
	const std::vector<float> & coverage,
	int width,
	int height,
	const std::array<int, Size> & kernel,
	int kernelSum
)
{
	constexpr int radius = Size / 2;
	std::vector<float> horizontal(coverage.size());
	std::vector<float> result(coverage.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = 0.0f;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const int sampleX = std::clamp(x + offset, 0, width - 1);
				value += coverage[static_cast<size_t>(y) * width + sampleX] * kernel[offset + radius];
			}
			horizontal[static_cast<size_t>(y) * width + x] = value / kernelSum;
		}
	}

	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = 0.0f;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const int sampleY = std::clamp(y + offset, 0, height - 1);
				value += horizontal[static_cast<size_t>(sampleY) * width + x] * kernel[offset + radius];
			}
			result[static_cast<size_t>(y) * width + x] = value / kernelSum;
		}
	}
	return result;
}

int backgroundDifference(const uchar * pixel, const uchar * background);
std::vector<float> morphologicalCoverage(
	const std::vector<float> & coverage,
	int width,
	int height,
	int radius,
	bool dilate
);
std::vector<uchar> guideBackgroundMask(const QImage & guide, const QSize & targetSize);
OpaqueBackgroundModel estimateOpaqueBackground(
	const QImage & source,
	const std::vector<uchar> & guideBackground
);
std::vector<float> smoothGuideCoverage(std::vector<float> coverage, int width, int height);
std::vector<float> smoothOpaqueCoverage(std::vector<float> coverage, int width, int height);
QImage smoothMainSilhouette(const QImage & maskImage, const QImage & sourceImage);
QImage restoreNarrowBoundaryDetails(const QImage & smoothedMaskImage, const QImage & detailMaskImage);
QImage restoreBorderConnectedGuideDetails(
	const QImage & smoothedMaskImage,
	const QImage & detailMaskImage,
	QImage * restoredDetailMask = nullptr
);
std::vector<BoundaryPoint> boundaryPoints(const std::vector<uchar> & foreground, int width, int height);
std::vector<uchar> alignmentForeground(const std::vector<uchar> & foreground, int width, int height);
std::vector<float> transformedGuideCoverage(
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height,
	double scale,
	int offsetX,
	int offsetY
);
void removeGuideUnsupportedComponents(
	std::vector<float> & coverage,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
);
std::vector<float> transformedGuideAlpha(
	const QImage & guide,
	const QSize & targetSize,
	double scale,
	int offsetX,
	int offsetY
);
GuideTranslationAlignment alignGuideTranslation(const QImage & source, const QImage & guide);
bool hasGuideCorrespondence(const GuideTranslationAlignment & alignment);
QImage translateImage(const QImage & input, int offsetX, int offsetY);
BoundaryAlignment alignRefinedBoundary(
	const QImage & guideMask,
	const QImage & refinedMask,
	double maximumScale
);
QImage transformedImage(const QImage & input, const BoundaryAlignment & alignment, bool smooth);
QImage transformedMaskImage(const QImage & input, const BoundaryAlignment & alignment);
QImage combineGuideWithRefinedBoundary(
	const QImage & guideMask,
	const QImage & refinedMask,
	bool & refinedBySource
);
QImage unifiedForegroundMask(
	const QImage & sourceImage,
	const QImage & guideMask,
	const QImage & backgroundImage
);
void removeSmallMaskComponents(QImage & maskImage);
void fillEnclosedMaskHoles(QImage & maskImage);
QImage refineGuideBoundary(const QImage & source, const QImage & guideMask);
GuideAlignment alignGuide(
	const std::vector<uchar> & mask,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
);
void alignCoverageWithGuide(
	std::vector<float> & coverage,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
);
int percentileBoundaryDistance(
	const std::vector<BoundaryPoint> & source,
	const std::vector<BoundaryPoint> & target
);
}
