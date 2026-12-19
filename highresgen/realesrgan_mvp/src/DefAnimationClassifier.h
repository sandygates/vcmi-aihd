/*
 * DefAnimationClassifier.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "DefCodec.h"

#include <cstddef>
#include <filesystem>
#include <string>

namespace HighResMvp
{
enum class DefAnimationKind
{
	INVALID,
	SINGLE_FRAME,
	RELATED_ANIMATION,
	PACKED_IMAGES
};

struct DefAnimationClassification
{
	DefAnimationKind kind = DefAnimationKind::INVALID;
	bool animation = false;
	size_t frameCount = 0;
	size_t groupCount = 0;
	size_t animatedGroupCount = 0;
	size_t cutCount = 0;
	size_t uniqueFrameCount = 0;
	double adjacentDifference = 0;
	double secondStepDifference = 0;
	double temporalProgression = 0;
	double edgeCoherence = 0;
	double shapeCoherence = 0;
	double longestRunRatio = 0;
	double interiorSimilarity = 0;
	double minInteriorSimilarity = 0;
	std::string reason;
};

DefAnimationClassification classifyDefAnimation(const DefAnimation & animation);
DefAnimationClassification classifyDefAnimationFromMemory(
	const std::vector<unsigned char> & data,
	std::string & error
);
DefAnimationClassification classifyDefAnimationFile(
	const std::filesystem::path & path,
	std::string & error
);
const char * defAnimationKindName(DefAnimationKind kind);
}
