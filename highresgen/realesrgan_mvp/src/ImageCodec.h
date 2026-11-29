/*
 * ImageCodec.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace HighResMvp
{
struct DecodedImage
{
	uint32_t width = 0;
	uint32_t height = 0;
	int quantizationBits = 8;
	std::vector<unsigned char> pixels;
};

bool decodeImage(const std::filesystem::path & path, DecodedImage & image, std::string & error);
bool imageInfo(
	const std::filesystem::path & path,
	uint32_t & width,
	uint32_t & height,
	std::string & error
);

bool resizeArea(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	DecodedImage & target,
	std::string & error
);

bool encodePng(
	const std::vector<unsigned char> & rgbaPixels,
	uint32_t width,
	uint32_t height,
	int quantizationBits,
	std::vector<unsigned char> & pngBytes,
	std::string & error
);

bool writePngFile(
	const std::filesystem::path & path,
	const std::vector<unsigned char> & rgbaPixels,
	uint32_t width,
	uint32_t height,
	int quantizationBits,
	std::string & error
);

std::string hashImage(const DecodedImage & image);
}
