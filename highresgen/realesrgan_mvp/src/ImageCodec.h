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
#include <string_view>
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

struct ImageDecodeTimings
{
	int64_t sourceReadUs = -1;
	int64_t decodeUs = -1;
};

bool decodeImage(
	const std::filesystem::path & path,
	DecodedImage & image,
	std::string & error,
	ImageDecodeTimings * timings = nullptr
);
bool decodeImageFromMemory(
	const std::vector<unsigned char> & data,
	DecodedImage & image,
	std::string & error,
	ImageDecodeTimings * timings = nullptr
);
struct TransparentInferenceBounds
{
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	bool hasTransparent = false;
	bool hasVisible = false;
};

void bleedTransparentColors(DecodedImage & image);
void bleedTransparentColorsForOpaqueInference(DecodedImage & image);
/// Applies 1x alpha-aware YCbCr chroma despeckling and decoupled luminance/chroma
/// bilateral filtering to suppress 256-color dithering before Kandinsky ImageSR.
void deditherBilateral1x(DecodedImage & image);
/// Computes padded union visible bounds across same-sized animation frames.
TransparentInferenceBounds computeTransparentAnimationBounds(
	const std::vector<const DecodedImage *> & sources,
	uint32_t padding
);
/// Crops a frame to explicit bounds and fills alpha==0 pixels with
/// harmonic-smoothed local boundary colors for opaque inference models.
void prepareTransparentImageForOpaqueInferenceBounds(
	const DecodedImage & source,
	const TransparentInferenceBounds & bounds,
	DecodedImage & prepared
);
/// Crops transparent sprites to their padded visible bounds and fills alpha==0
/// pixels with harmonic-smoothed local boundary colors so opaque inference
/// models preserve both bright and dark silhouettes without edge halos.
TransparentInferenceBounds prepareTransparentImageForOpaqueInference(
	const DecodedImage & source,
	uint32_t padding,
	DecodedImage & prepared
);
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

bool resizeAlphaBicubic(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::vector<unsigned char> & alpha,
	std::string & error
);

bool resizeAlphaXbrz(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::vector<unsigned char> & alpha,
	std::string & error
);

bool cropImage(
	const DecodedImage & source,
	int x,
	int y,
	uint32_t width,
	uint32_t height,
	DecodedImage & target,
	std::string & error
);

bool fitImage(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::string_view mode,
	DecodedImage & target,
	std::string & error
);

bool trimTransparent(
	const DecodedImage & source,
	int threshold,
	DecodedImage & target,
	std::string & error
);

bool flipImage(
	const DecodedImage & source,
	bool horizontal,
	bool vertical,
	DecodedImage & target,
	std::string & error
);

bool rotateImage(
	const DecodedImage & source,
	double angleDegrees,
	DecodedImage & target,
	std::string & error
);

bool keyBackground(
	const DecodedImage & source,
	int threshold,
	int tolerance,
	DecodedImage & target,
	std::string & error
);

bool normalizeMask(DecodedImage & mask, std::string & error);

bool applyAlphaMask(
	const DecodedImage & source,
	const DecodedImage & mask,
	DecodedImage & target,
	std::string & error
);

bool compositeImage(
	const DecodedImage & background,
	const DecodedImage & foreground,
	int left,
	int top,
	DecodedImage & target,
	std::string & error,
	double opacity = 1.0
);

bool placeOnCanvas(
	const DecodedImage & source,
	uint32_t width,
	uint32_t height,
	int left,
	int top,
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
