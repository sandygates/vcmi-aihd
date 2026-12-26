/*
 * MappingProcessor.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "BlackBorder.h"
#include "ImageCodec.h"
#include "Manifest.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace HighResMvp
{
struct MappingLayer
{
	std::string role;
	DecodedImage image;
	std::vector<unsigned char> paletteIndices;
};

using MappingAnimationFrame = std::pair<size_t, size_t>;
using MappingAnimation = std::map<MappingAnimationFrame, MappingLayer>;
using MappingAnimationPtr = std::shared_ptr<const MappingAnimation>;
using MappingAnimationLoader = std::function<bool(
	const std::string &,
	MappingAnimationPtr &,
	std::string &
)>;
using MappingUpscaler = std::function<bool(
	const DecodedImage &,
	DecodedImage &,
	std::string &
)>;
using MappingGeneratedSourceLoader = std::function<bool(
	const std::string &,
	int &,
	DecodedImage &,
	std::string &
)>;

struct MappingExecutionContext
{
	int outputScale = 1;
	MappingUpscaler upscaleX4;
	MappingAnimationLoader loadAnimation;
	MappingGeneratedSourceLoader loadGeneratedSource;
};

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale = 1
);

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale,
	const MappingExecutionContext * executionContext
);
}
