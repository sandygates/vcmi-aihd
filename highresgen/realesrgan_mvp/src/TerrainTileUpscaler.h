/*
 * TerrainTileUpscaler.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ImageCodec.h"
#include "RealEsrganBackend.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace HighResMvp
{
struct TerrainFrameView
{
	uint32_t width = 0;
	uint32_t height = 0;
	const std::vector<unsigned char> * pixels = nullptr;
};

struct TerrainTileFamily
{
	bool valid = false;
	std::array<double, 3> mean{};
	double lumaStd = 0.0;
	std::vector<uint32_t> normalizeFrames;
};

TerrainTileFamily analyzeTerrainTileFamily(
	const std::filesystem::path & resourcePath,
	const std::vector<TerrainFrameView> & frames
);

void normalizeTerrainTileFrame(
	const TerrainTileFamily & family,
	uint32_t frameIndex,
	DecodedImage & image
);

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation,
	std::string_view resourceStem = {},
	bool applyFineGrain = true
);
}
