/*
 * HighResDirectFrame.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResDirectFrame.h"

#include "../../composition/FlagPortComposer.h"
#include "../../composition/InterfaceKeying.h"
#include "../../composition/SpellIntComposer.h"
#include "../internal/HighResGenerationInternal.h"

using namespace HighResGenerationInternal;
using namespace HighResDirect;

namespace
{
void applyAlphaMask(QImage & image, const QImage & mask)
{
	image = image.convertToFormat(QImage::Format_RGBA8888);
	image.detach();
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const QRgb * maskRow = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
		for(int x = 0; x < image.width(); ++x)
			row[x * 4 + 3] = qAlpha(maskRow[x]);
	}
}
}

HighResDirect::FrameComposition HighResDirect::composeAnimationFrame(
	const AnimationPath & resource,
	const AnimationData & animation,
	size_t frameIndex,
	const ForegroundFrames & foregroundFrames,
	const HighResCutoutBoundary::BoundaryMap & cutoutBoundaries
)
{
	const auto & [group, frame] = animation.targetOrder.at(frameIndex);
	const auto & sourceFrame = animation.sourceMapping.at(frameIndex);
	const QImage & guide = animation.targetFrames.at(group).at(frame);
	FrameComposition result;
	result.image = sourceFrame
		? animation.sourceFrames.at(sourceFrame->first).at(sourceFrame->second)
		: guide;

	if(animation.foregroundRule && sourceFrame)
	{
		const auto sourceFrames = foregroundFrames.preUpscaled.find(animation.foregroundRule->source);
		if(sourceFrames != foregroundFrames.preUpscaled.end())
		{
			const auto foregroundFrame = sourceFrames->second.find(*sourceFrame);
			if(foregroundFrame != sourceFrames->second.end())
			{
				result.image = foregroundFrame->second;
				result.preUpscaledForeground = true;
			}
		}
	}

	const FrameCompositionMode compositionMode = frameCompositionMode(animation, frameIndex);
	if(compositionMode == FrameCompositionMode::ADVENTURE)
	{
		if(animation.adventureHorizontalFlip)
			result.image = result.image.mirrored(true, false);
		const auto transform = animation.adventureFrameTransforms.find(sourceFrame->first);
		QImage composed = transform != animation.adventureFrameTransforms.end()
			? composeAdventureFrame(
				result.image,
				HighResGenerationInternal::AdventureFrameTransform{
					transform->second.canvasSize,
					transform->second.scale,
					transform->second.offsetX,
					transform->second.offsetY
				}
			)
			: QImage();
		if(composed.isNull())
		{
			logGlobal->warn(
				"HD mod generation: failed to align %s frame %llu to %s frame %llu; using the target frame",
				animation.upscaleSource.getName(),
				static_cast<unsigned long long>(sourceFrame->second),
				resource.getName(),
				static_cast<unsigned long long>(frameIndex)
			);
			result.image = guide;
		}
		else
		{
			result.image = std::move(composed);
		}
	}
	else if(compositionMode == FrameCompositionMode::SPELL_INT_SOURCE)
	{
		const auto sourceImage = animation.preUpscaledSpellIntSourceFrames.find(*sourceFrame);
		QImage composed;
		if(sourceImage != animation.preUpscaledSpellIntSourceFrames.end())
		{
			composed = HighResSpellIntComposer::composeAtScale(
				sourceImage->second,
				animation.sourceFrames.at(sourceFrame->first).at(sourceFrame->second),
				guide,
				animation.spellIntSourceBackground,
				animation.spellIntTargetBackground,
				4
			);
		}
		if(composed.isNull())
		{
			logGlobal->warn(
				"HD mod generation: failed to compose SpellInt frame %lld from SpellScr frame %llu; using deterministic target scaling",
				static_cast<long long>(frame),
				static_cast<unsigned long long>(sourceFrame->second)
			);
			result.image = guide.scaled(
				guide.size() * 4,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			);
			result.preUpscaledSpellInt = !result.image.isNull();
		}
		else
		{
			result.image = std::move(composed);
			result.preUpscaledSpellInt = true;
		}
	}
	else if(compositionMode == FrameCompositionMode::SPELL_INT_BACKGROUND)
	{
		result.image = animation.spellIntTargetBackground.scaled(
			animation.spellIntTargetBackground.size() * 4,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		result.preUpscaledSpellInt = !result.image.isNull();
	}
	else if(compositionMode == FrameCompositionMode::FOREGROUND)
	{
		HighResForegroundComposer::Rule compositionRule = *animation.foregroundRule;
		const auto frameIndices = foregroundFrames.indices.find(animation.foregroundRule->source);
		if(frameIndices != foregroundFrames.indices.end())
		{
			const auto frameIndexEntry = frameIndices->second.find(*sourceFrame);
			if(frameIndexEntry != frameIndices->second.end())
			{
				HighResCutoutBoundary::FrameContentHashes contentHashes;
				const auto hashes = foregroundFrames.hashes.find(animation.foregroundRule->source);
				const auto keys = foregroundFrames.keys.find(animation.foregroundRule->source);
				if(hashes != foregroundFrames.hashes.end() && keys != foregroundFrames.keys.end())
				{
					for(const auto & [sourceIndex, key] : keys->second)
					{
						const auto hash = hashes->second.find(key);
						if(hash != hashes->second.end())
							contentHashes[static_cast<int>(sourceIndex)] = hash->second;
					}
				}
				const auto * boundary = HighResCutoutBoundary::findProjected(
					cutoutBoundaries,
					animation.foregroundRule->source,
					static_cast<int>(frameIndexEntry->second),
					contentHashes
				);
				if(boundary && !boundary->paths.empty())
					compositionRule.manualBoundary = *boundary;
			}
		}
		QImage composed = HighResForegroundComposer::compose(
			result.image,
			guide,
			compositionRule,
			frameIndex,
			result.preUpscaledForeground ? animation.foregroundRule->sourceUpscaleFactor : 1
		);
		if(composed.isNull())
		{
			logGlobal->warn(
				"HD mod generation: failed to compose %s frame %lld from %s; using the target frame",
				resource.getName(),
				static_cast<long long>(frameIndex),
				animation.foregroundRule->source
			);
			result.image = guide;
		}
		else
		{
			result.image = std::move(composed);
		}
	}
	else if(compositionMode == FrameCompositionMode::FLAG_PORT)
	{
		result.outputMask = guide;
		const auto removalGroup = animation.flagPortFlagRemovalMasks.find(sourceFrame->first);
		QImage removalMask;
		if(removalGroup != animation.flagPortFlagRemovalMasks.end()
			&& sourceFrame->second < removalGroup->second.size()
			&& !removalGroup->second[sourceFrame->second].isNull())
		{
			removalMask = removalGroup->second[sourceFrame->second];
		}
		const HighResFlagPortComposer::Composition composition =
			HighResFlagPortComposer::composeForUpscaling(result.image, guide, removalMask);
		if(composition.image.isNull())
		{
			logGlobal->warn(
				"HD mod generation: failed to compose FlagPort frame %lld; using the target frame",
				static_cast<long long>(frameIndex)
			);
			result.image = guide;
		}
		else
		{
			result.image = composition.image;
		}
	}
	else if(compositionMode == FrameCompositionMode::GUIDE_BOUNDARY)
	{
		const QImage * factionBackground = nullptr;
		if(const std::optional<int> faction = creatureFactionForFrame(group, frame))
		{
			const auto background = animation.factionBackgrounds.find(*faction);
			if(background != animation.factionBackgrounds.end())
				factionBackground = &background->second;
		}
		const std::optional<InterfaceKeying::GuideCutout> guideCutout =
			InterfaceKeying::buildGuideCutout(
				result.image,
				guide,
				factionBackground ? *factionBackground : QImage()
			);
		if(!guideCutout)
		{
			logGlobal->warn(
				"HD mod generation: no matching high-resolution frame for %s frame %lld; "
				"using the target frame",
				resource.getName(),
				static_cast<long long>(frameIndex)
			);
			result.image = guide;
		}
		else
		{
			const int boundaryDeviation = InterfaceKeying::opaqueBoundaryDeviation(
				guideCutout->mask,
				guide
			);
			const int maximumBoundaryDeviation = std::max(
				4,
				std::min(result.image.width(), result.image.height()) / 3
			);
			if(boundaryDeviation > maximumBoundaryDeviation)
			{
				logGlobal->warn(
					"HD mod generation: rejected guide boundary cutout for %s frame %lld "
					"(alignment %.3f, offset %d,%d, boundary deviation %d, limit %d); "
					"using the target frame",
					animation.upscaleSource.getName(),
					static_cast<long long>(frameIndex),
					guideCutout->alignmentScore,
					guideCutout->offsetX,
					guideCutout->offsetY,
					boundaryDeviation,
					maximumBoundaryDeviation
				);
				result.image = guide;
			}
			else
			{
				result.image = guideCutout->alignedSource;
				applyAlphaMask(result.image, guideCutout->mask);
				result.outputMask = guideCutout->mask;
			}
		}
	}
	else if(compositionMode == FrameCompositionMode::OPAQUE_BACKGROUND)
	{
		const QImage alphaMask = InterfaceKeying::buildOpaqueAlphaMask(result.image, guide);
		const int boundaryDeviation = alphaMask.isNull()
			? std::numeric_limits<int>::max()
			: InterfaceKeying::opaqueBoundaryDeviation(alphaMask, guide);
		const int maximumBoundaryDeviation = std::max(
			4,
			std::min(result.image.width(), result.image.height()) / 4
		);
		if(alphaMask.isNull() || boundaryDeviation > maximumBoundaryDeviation)
		{
			logGlobal->warn(
				"HD mod generation: rejected opaque background cutout for %s frame %lld "
				"(boundary deviation %d, limit %d); using the target frame",
				animation.upscaleSource.getName(),
				static_cast<long long>(frameIndex),
				boundaryDeviation,
				maximumBoundaryDeviation
			);
			result.image = guide;
		}
		else
		{
			applyAlphaMask(result.image, alphaMask);
		}
	}
	return result;
}
