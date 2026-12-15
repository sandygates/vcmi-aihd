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

#include <filesystem>
#include <string>

namespace HighResMvp
{
bool isTerrainTileResource(const std::filesystem::path & resourcePath);

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	IRealEsrganBackend & backend,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
);
}
