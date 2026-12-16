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
#include <string>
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
	std::array<double, 3> borderMean{};
	double borderLumaStd = 0.0;
	std::vector<uint32_t> normalizeFrames;
};

TerrainTileFamily analyzeTerrainTileFamily(
	const std::vector<TerrainFrameView> & frames
);

void normalizeTerrainTileFrame(
	const TerrainTileFamily & family,
	uint32_t frameIndex,
	DecodedImage & image
);

RealEsrganBackendStatus upscaleXbrz(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
);

bool applySpriteTerrainGrain(
	const DecodedImage & source,
	DecodedImage & image,
	uint32_t targetScale,
	HighResPipeline::CancellationToken & cancellation
);

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation,
	const TerrainTileFamily * family = nullptr,
	uint32_t frameIndex = 0
);
}
