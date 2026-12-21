/*
 * ForegroundComposer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../segmentation/ProjectionCutout.h"

#include <QImage>
#include <QSize>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace HighResForegroundComposer
{
struct KeyingOptions
{
	int sampleBorder = 4;
	int colorClusterCount = 10;
	int clusterIterations = 12;
	int thresholdMinimum = 42;
	int thresholdMaximum = 75;
	int thresholdPadding = 10;
	int thresholdPercentile = 85;
	size_t minimumBackgroundSamples = 64;
	size_t minimumForegroundPixels = 16;
	size_t minimumComponentPixels = 12;
	int closeRadius = 1;
	int openRadius = 0;
	int dilateRadius = 1;
	int boundarySearchPixels = 3; ///< Maximum expansion in mask-analysis pixels.
	int localBackgroundSearchPixels = 6; ///< In mask-analysis pixels.
	int localBackgroundSeedAlpha = 128; ///< Minimum alpha used as a recovery seed.
	int localBackgroundDistance = 64; ///< RGB distance from the nearest background color.
	int saturatedForegroundDistance = 24; ///< Lower RGB threshold for saturated foreground.
	int saturatedForegroundRange = 55; ///< Minimum RGB channel range for the lower threshold.
	int targetBackgroundDilateRadius = 2;
};

struct TransparentCutoutOptions
{
	int backgroundModelBorder = 5;
	int componentBorder = 4;
	size_t minimumComponentPixels = 100;
	int trimBackgroundStartX = 40;
	double strongForegroundResidual = 35.0;
	std::vector<double> frameThresholds;
	std::vector<double> exteriorBackgroundThresholds;
	std::vector<size_t> trimUpperRightFrames;
};

struct CutoutBoundaryPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct CutoutBoundaryPath
{
	bool include = true;
	std::vector<CutoutBoundaryPoint> points;
};

struct CutoutBoundary
{
	QSize sourceSize;
	std::vector<CutoutBoundaryPath> paths;
};

struct Rule
{
	std::string source;
	std::vector<std::string> targets;
	int foregroundMargin = 1;
	int sourceUpscaleFactor = 1;
	int maskCloseRadius = 0;
	int maskDilation = 0;
	size_t maximumHolePixels = 0;
	bool completeCompactComponents = false;
	double maximumConvexityRatio = 1.3;
	int compactComponentDilation = 0;
	bool transparent = false;
	bool preserveAspectRatio = false;
	bool projectionCutout = false;
	bool refineManualBoundary = true;
	int grabCutBoundaryBandRadius = 2;
	int grabCutColorComponents = 5;
	int grabCutIterations = 2;
	double grabCutSmoothness = 18.0;
	double grabCutPriorWeight = 5.0;
	KeyingOptions keying;
	TransparentCutoutOptions transparentCutout;
	HighResProjectionCutout::Options projectionCutoutOptions;
	std::optional<CutoutBoundary> manualBoundary;
};

bool isTarget(const Rule & rule, const std::string & resource);
QImage compose(
	const QImage & sourceFrame,
	const QImage & targetFrame,
	const Rule & rule,
	size_t frameIndex = 0,
	int sourceUpscaleFactor = 0
);
}
