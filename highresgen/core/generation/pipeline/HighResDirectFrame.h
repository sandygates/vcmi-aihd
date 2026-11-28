/*
 * HighResDirectFrame.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResDirectTypes.h"

#include "../../composition/CutoutBoundaryConfig.h"

namespace HighResDirect
{
FrameComposition composeAnimationFrame(
	const AnimationPath & resource,
	const AnimationData & animation,
	size_t frameIndex,
	const ForegroundFrames & foregroundFrames,
	const HighResCutoutBoundary::BoundaryMap & cutoutBoundaries
);
}
