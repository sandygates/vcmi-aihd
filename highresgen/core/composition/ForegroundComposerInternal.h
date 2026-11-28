/*
 * ForegroundComposerInternal.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ForegroundComposer.h"

#include <QImage>
#include <QRect>
#include <QSize>

#include <cstddef>
#include <vector>

namespace HighResForegroundComposerInternal
{
struct ForegroundMask
{
	int width = 0;
	int height = 0;
	std::vector<uchar> pixels;
};

ForegroundMask foregroundMask(const QImage & source, const HighResForegroundComposer::KeyingOptions & options);
ForegroundMask manualBoundaryMask(const QImage & source, const HighResForegroundComposer::CutoutBoundary & boundary);
ForegroundMask sourceSizedMask(const ForegroundMask & analysisMask, const QSize & sourceSize);
ForegroundMask refineHighResolutionBoundary(
	const QImage & source,
	const QImage & maskSource,
	const ForegroundMask & analysisMask,
	ForegroundMask mask,
	const HighResForegroundComposer::KeyingOptions & options
);
ForegroundMask recoverHighResolutionForeground(
	const QImage & source,
	ForegroundMask mask,
	int sourceScale,
	const HighResForegroundComposer::KeyingOptions & options
);
ForegroundMask closeAnalysisMask(ForegroundMask mask, int radius);

QRect foregroundBounds(const ForegroundMask & mask);
QImage maskImage(const ForegroundMask & mask);
QImage fillTargetBackground(const QImage & target, const QImage & transformedMask, int maskDilateRadius);
QImage maskAnalysisSource(const QImage & source, int upscaleFactor);
QImage composeTransparent(
	const QImage & source,
	const QImage & maskSource,
	const QSize & targetSize,
	int outputScale,
	const HighResForegroundComposer::Rule & rule,
	size_t frameIndex,
	const QImage & suppliedAlpha = {}
);

std::vector<uchar> fillSmallMaskHoles(
	const std::vector<uchar> & mask,
	int width,
	int height,
	size_t maximumHolePixels
);
std::vector<uchar> fillCompactComponentConcavities(
	const std::vector<uchar> & mask,
	int width,
	int height,
	size_t maximumHolePixels,
	double maximumConvexityRatio,
	int dilationRadius
);
std::vector<uchar> blurMask(const std::vector<uchar> & mask, int width, int height, double sigma);

int intermediateFactor(const QSize & sourceSize, const QSize & targetSize);
}
