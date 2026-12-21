/*
 * SpecializedMapping.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "MappingProcessor.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace HighResMvp
{
using SpecializedFrame = MappingAnimationFrame;
using SpecializedAnimation = MappingAnimation;

using SpecializedAnimationLoader = MappingAnimationLoader;
using SpecializedUpscaler = MappingUpscaler;
using SpecializedGeneratedSourceLoader = std::function<bool(
	const std::string &,
	int &,
	DecodedImage &,
	std::string &
)>;

struct SpecializedMappingContext
{
	int outputScale = 1;
	std::string metadataJson;
	SpecializedUpscaler upscaleX4;
	SpecializedAnimationLoader loadAnimation;
	SpecializedGeneratedSourceLoader loadGeneratedSource;
};

bool isSpecializedMappingAlgorithm(const std::string & algorithm);

bool processSpecializedMapping(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	const SpecializedMappingContext & context,
	DecodedImage & output,
	std::string & error
);
}
