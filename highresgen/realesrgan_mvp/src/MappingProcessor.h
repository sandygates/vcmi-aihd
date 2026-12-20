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

#include <string>
#include <vector>

namespace HighResMvp
{
struct MappingLayer
{
	std::string role;
	DecodedImage image;
	std::vector<unsigned char> paletteIndices;
};

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale = 1
);
}
