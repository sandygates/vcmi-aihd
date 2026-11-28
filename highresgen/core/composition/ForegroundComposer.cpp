/*
 * ForegroundComposer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "ForegroundComposerInternal.h"
#include "../imaging/HighResMask.h"
#include "../segmentation/GrabCutRefiner.h"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <vector>

using namespace HighResForegroundComposerInternal;

namespace HighResForegroundComposer
{
bool isTarget(const Rule & rule, const std::string & resource)
{
	return std::find(rule.targets.begin(), rule.targets.end(), resource) != rule.targets.end();
}

QImage compose(
	const QImage & sourceFrame,
	const QImage & targetFrame,
	const Rule & rule,
	size_t frameIndex,
	int sourceUpscaleFactor
)
{
	if(sourceFrame.isNull() || targetFrame.isNull())
		return {};

	const QImage source = sourceFrame.convertToFormat(QImage::Format_RGBA8888);
	const QImage target = targetFrame.convertToFormat(QImage::Format_RGBA8888);
	const int analysisUpscaleFactor =
		sourceUpscaleFactor > 0 ? sourceUpscaleFactor : rule.sourceUpscaleFactor;
	const QImage maskSource = maskAnalysisSource(
		source,
		analysisUpscaleFactor
	);
	const int outputScale = analysisUpscaleFactor > 1
		? analysisUpscaleFactor
		: intermediateFactor(source.size(), target.size());
	if(rule.projectionCutout)
	{
		const QImage rough = rule.manualBoundary
			? maskImage(manualBoundaryMask(source, *rule.manualBoundary))
			: QImage();
		const QImage alpha = HighResProjectionCutout::createAlpha(
			source,
			rough,
			rule.projectionCutoutOptions
		);
		if(alpha.isNull())
			return {};
		return composeTransparent(
			source,
			maskSource,
			target.size(),
			outputScale,
			rule,
			frameIndex,
			alpha
		);
	}
	if(rule.transparent)
		return composeTransparent(source, maskSource, target.size(), outputScale, rule, frameIndex);

	ForegroundMask mask;
	ForegroundMask support;
	QRect bounds;
	if(rule.manualBoundary)
	{
		mask = manualBoundaryMask(source, *rule.manualBoundary);
		if(rule.refineManualBoundary && !mask.pixels.empty())
		{
			HighResGrabCut::Options options;
			options.boundaryBandRadius = rule.grabCutBoundaryBandRadius;
			options.colorComponents = rule.grabCutColorComponents;
			options.graphIterations = rule.grabCutIterations;
			options.smoothness = rule.grabCutSmoothness;
			options.priorWeight = rule.grabCutPriorWeight;
			const QImage refined = HighResGrabCut::refine(source, maskImage(mask), options);
			const QImage refinedMask = refined.convertToFormat(QImage::Format_Grayscale8);
			for(int y = 0; y < mask.height; ++y)
				std::copy_n(
					refinedMask.constScanLine(y),
					mask.width,
					mask.pixels.begin() + static_cast<ptrdiff_t>(y) * mask.width
				);
		}
		support = mask;
		bounds = foregroundBounds(mask);
	}
	else
	{
		ForegroundMask keyedMask = foregroundMask(maskSource, rule.keying);
		if(keyedMask.pixels.empty())
			return {};
		keyedMask.pixels = fillSmallMaskHoles(
			keyedMask.pixels,
			keyedMask.width,
			keyedMask.height,
			rule.maximumHolePixels
		);
		if(rule.completeCompactComponents)
			keyedMask.pixels = fillCompactComponentConcavities(
				keyedMask.pixels,
				keyedMask.width,
				keyedMask.height,
				rule.maximumHolePixels,
				rule.maximumConvexityRatio,
				rule.compactComponentDilation
			);
		mask = sourceSizedMask(keyedMask, source.size());
		if(maskSource.size() != source.size())
			mask = refineHighResolutionBoundary(source, maskSource, keyedMask, mask, rule.keying);
		support = sourceSizedMask(closeAnalysisMask(keyedMask, rule.maskCloseRadius), source.size());
		if(rule.maskDilation > 0)
			mask.pixels = HighResMask::morphology(mask.pixels, mask.width, mask.height, rule.maskDilation, true);
		if(maskSource.size() != source.size())
		{
			mask.pixels = blurMask(mask.pixels, mask.width, mask.height, 0.7);
			support.pixels = blurMask(support.pixels, support.width, support.height, 0.7);
			mask = recoverHighResolutionForeground(source, std::move(mask), analysisUpscaleFactor, rule.keying);
		}

		const QRect supportBounds = foregroundBounds(support);
		const QRect maskBounds = foregroundBounds(mask);
		const int recoveryMargin = std::max(
			1,
			analysisUpscaleFactor * std::max(1, rule.keying.boundarySearchPixels)
		);
		const QRect recoveryLimit = supportBounds.adjusted(
			-recoveryMargin,
			-recoveryMargin,
			recoveryMargin,
			recoveryMargin
		).intersected(source.rect());
		// Retain recovered edge pixels without letting distant highlights change the framing.
		bounds = supportBounds.united(maskBounds.intersected(recoveryLimit));
	}
	if(bounds.isEmpty())
		return {};

	const QSize intermediateSize(target.width() * outputScale, target.height() * outputScale);
	if(intermediateSize.isEmpty())
		return {};

	const QImage sourceMask = maskImage(support);
	const QImage alphaMask = maskImage(mask);
	const QRect crop =
		bounds.adjusted(-rule.foregroundMargin, -rule.foregroundMargin, rule.foregroundMargin, rule.foregroundMargin).intersected(source.rect());
	const double scale =
		std::min(static_cast<double>(intermediateSize.width()) / crop.width(), static_cast<double>(intermediateSize.height()) / crop.height());
	const QSize foregroundSize(
		std::max(1, static_cast<int>(std::lround(crop.width() * scale))), std::max(1, static_cast<int>(std::lround(crop.height() * scale)))
	);
	QImage foreground = source.copy(crop).scaled(foregroundSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	QImage alpha = alphaMask.copy(crop).scaled(foregroundSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	const QPoint destination((intermediateSize.width() - foregroundSize.width()) / 2, (intermediateSize.height() - foregroundSize.height()) / 2);

	const QImage background = fillTargetBackground(target, sourceMask, rule.keying.targetBackgroundDilateRadius)
								  .scaled(intermediateSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
								  .convertToFormat(QImage::Format_RGBA8888);
	foreground = foreground.convertToFormat(QImage::Format_RGBA8888);
	alpha = alpha.convertToFormat(QImage::Format_Grayscale8);

	QImage result = background;
	for(int y = 0; y < foreground.height(); ++y)
	{
		const uchar * sourceRow = foreground.constScanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		uchar * resultRow = result.scanLine(destination.y() + y) + destination.x() * 4;
		for(int x = 0; x < foreground.width(); ++x)
		{
			const int coverage = alphaRow[x] * sourceRow[x * 4 + 3] / 255;
			for(int channel = 0; channel < 3; ++channel)
			{
				resultRow[x * 4 + channel] = static_cast<uchar>((sourceRow[x * 4 + channel] * coverage + resultRow[x * 4 + channel] * (255 - coverage)) / 255);
			}
			resultRow[x * 4 + 3] = 255;
		}
	}
	return result;
}
}
