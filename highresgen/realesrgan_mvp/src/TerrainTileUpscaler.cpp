/*
 * TerrainTileUpscaler.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "TerrainTileUpscaler.h"

#include "../../common/TerrainTileResources.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <vector>

namespace HighResMvp
{
namespace
{
constexpr uint32_t terrainUpscaleFactor = 4;
constexpr uint32_t terrainContextPadding = 16;
constexpr double terrainAnchorSigma = 6.0;

bool validImage(const DecodedImage & image)
{
	return image.width > 0
		&& image.height > 0
		&& image.pixels.size()
			== static_cast<size_t>(image.width) * image.height * 4;
}

bool hasTransparency(const DecodedImage & image)
{
	for(size_t offset = 3; offset < image.pixels.size(); offset += 4)
	{
		if(image.pixels[offset] != 255)
			return true;
	}
	return false;
}

// Transparent pixels still reach the model as RGB; extend edge colors to avoid dark fringes.
void extendOpaqueColors(DecodedImage & image)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<unsigned char> reached(pixelCount, 0);
	std::deque<size_t> queue;
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		if(image.pixels[pixel * 4 + 3] == 0)
			continue;
		reached[pixel] = 1;
		queue.push_back(pixel);
	}
	if(queue.empty())
		return;

	static constexpr int neighborOffsets[8][2] = {
		{-1, -1}, {0, -1}, {1, -1}, {-1, 0},
		{1, 0}, {-1, 1}, {0, 1}, {1, 1},
	};
	while(!queue.empty())
	{
		const size_t current = queue.front();
		queue.pop_front();
		const int64_t currentX = static_cast<int64_t>(current % image.width);
		const int64_t currentY = static_cast<int64_t>(current / image.width);
		for(const auto & offset : neighborOffsets)
		{
			const int64_t x = currentX + offset[0];
			const int64_t y = currentY + offset[1];
			if(x < 0 || y < 0
				|| x >= static_cast<int64_t>(image.width)
				|| y >= static_cast<int64_t>(image.height))
			{
				continue;
			}
			const size_t neighbor = static_cast<size_t>(y) * image.width + x;
			if(reached[neighbor] != 0)
				continue;
			reached[neighbor] = 1;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				image.pixels[neighbor * 4 + channel] =
					image.pixels[current * 4 + channel];
			}
			queue.push_back(neighbor);
		}
	}
}

uint32_t reflectedIndex(int64_t index, uint32_t size)
{
	if(size <= 1)
		return 0;
	const int64_t period = 2 * (static_cast<int64_t>(size) - 1);
	int64_t mirrored = index % period;
	if(mirrored < 0)
		mirrored += period;
	if(mirrored >= static_cast<int64_t>(size))
		mirrored = period - mirrored;
	return static_cast<uint32_t>(mirrored);
}

bool padReflected(
	const DecodedImage & source,
	uint32_t padding,
	DecodedImage & target,
	std::string & error
)
{
	const uint64_t targetWidth = static_cast<uint64_t>(source.width) + 2 * padding;
	const uint64_t targetHeight = static_cast<uint64_t>(source.height) + 2 * padding;
	if(targetWidth > std::numeric_limits<uint32_t>::max()
		|| targetHeight > std::numeric_limits<uint32_t>::max()
		|| targetWidth * targetHeight
			> std::numeric_limits<size_t>::max() / 4)
	{
		error = "Terrain tile context padding exceeds the image size limit.";
		return false;
	}

	target.width = static_cast<uint32_t>(targetWidth);
	target.height = static_cast<uint32_t>(targetHeight);
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(static_cast<size_t>(target.width) * target.height * 4);
	for(uint32_t y = 0; y < target.height; ++y)
	{
		const uint32_t sourceY = reflectedIndex(
			static_cast<int64_t>(y) - padding,
			source.height
		);
		for(uint32_t x = 0; x < target.width; ++x)
		{
			const uint32_t sourceX = reflectedIndex(
				static_cast<int64_t>(x) - padding,
				source.width
			);
			const size_t sourceOffset =
				(static_cast<size_t>(sourceY) * source.width + sourceX) * 4;
			const size_t targetOffset =
				(static_cast<size_t>(y) * target.width + x) * 4;
			std::copy_n(
				source.pixels.begin() + sourceOffset,
				4,
				target.pixels.begin() + targetOffset
			);
		}
	}
	return true;
}

double cubicWeight(double value)
{
	constexpr double cubicA = -0.5;
	value = std::abs(value);
	if(value <= 1.0)
	{
		return (cubicA + 2.0) * value * value * value
			- (cubicA + 3.0) * value * value
			+ 1.0;
	}
	if(value < 2.0)
	{
		return cubicA * value * value * value
			- 5.0 * cubicA * value * value
			+ 8.0 * cubicA * value
			- 4.0 * cubicA;
	}
	return 0.0;
}

bool resizeBicubicRgb(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	DecodedImage & target,
	std::string & error
)
{
	const uint64_t pixelCount =
		static_cast<uint64_t>(targetWidth) * targetHeight;
	if(!validImage(source)
		|| targetWidth == 0
		|| targetHeight == 0
		|| pixelCount > std::numeric_limits<size_t>::max() / 4)
	{
		error = "Cannot resize an invalid terrain tile image.";
		return false;
	}

	target.width = targetWidth;
	target.height = targetHeight;
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(static_cast<size_t>(pixelCount) * 4);
	const double scaleX = static_cast<double>(source.width) / targetWidth;
	const double scaleY = static_cast<double>(source.height) / targetHeight;
	for(uint32_t y = 0; y < targetHeight; ++y)
	{
		const double sourceY = (static_cast<double>(y) + 0.5) * scaleY - 0.5;
		const int baseY = static_cast<int>(std::floor(sourceY));
		for(uint32_t x = 0; x < targetWidth; ++x)
		{
			const double sourceX =
				(static_cast<double>(x) + 0.5) * scaleX - 0.5;
			const int baseX = static_cast<int>(std::floor(sourceX));
			double red = 0.0;
			double green = 0.0;
			double blue = 0.0;
			double weightSum = 0.0;
			for(int sampleY = baseY - 1; sampleY <= baseY + 2; ++sampleY)
			{
				const double weightY = cubicWeight(sourceY - sampleY);
				if(weightY == 0.0)
					continue;
				const uint32_t clampedY = static_cast<uint32_t>(std::clamp(
					sampleY,
					0,
					static_cast<int>(source.height) - 1
				));
				for(int sampleX = baseX - 1; sampleX <= baseX + 2; ++sampleX)
				{
					const double weightX = cubicWeight(sourceX - sampleX);
					const double weight = weightX * weightY;
					if(weight == 0.0)
						continue;
					const uint32_t clampedX = static_cast<uint32_t>(std::clamp(
						sampleX,
						0,
						static_cast<int>(source.width) - 1
					));
					const size_t sourceOffset =
						(static_cast<size_t>(clampedY) * source.width + clampedX) * 4;
					red += source.pixels[sourceOffset + 0] * weight;
					green += source.pixels[sourceOffset + 1] * weight;
					blue += source.pixels[sourceOffset + 2] * weight;
					weightSum += weight;
				}
			}

			const double divisor = weightSum != 0.0 ? weightSum : 1.0;
			const size_t targetOffset =
				(static_cast<size_t>(y) * targetWidth + x) * 4;
			target.pixels[targetOffset + 0] = static_cast<unsigned char>(
				std::clamp(std::lround(red / divisor), 0L, 255L)
			);
			target.pixels[targetOffset + 1] = static_cast<unsigned char>(
				std::clamp(std::lround(green / divisor), 0L, 255L)
			);
			target.pixels[targetOffset + 2] = static_cast<unsigned char>(
				std::clamp(std::lround(blue / divisor), 0L, 255L)
			);
			target.pixels[targetOffset + 3] = 255;
		}
	}
	return true;
}

bool gaussianBlurRgb(
	const DecodedImage & source,
	double sigma,
	DecodedImage & target,
	std::string & error
)
{
	if(!validImage(source) || sigma <= 0.0)
	{
		error = "Cannot blur an invalid terrain tile image.";
		return false;
	}

	const int radius = std::max(1, static_cast<int>(std::ceil(sigma * 3.0)));
	std::vector<double> kernel(static_cast<size_t>(radius * 2 + 1));
	double kernelSum = 0.0;
	for(int offset = -radius; offset <= radius; ++offset)
	{
		const double weight = std::exp(
			-(
				static_cast<double>(offset) * offset
				/ (2.0 * sigma * sigma)
			)
		);
		kernel[static_cast<size_t>(offset + radius)] = weight;
		kernelSum += weight;
	}
	for(double & weight : kernel)
		weight /= kernelSum;

	const size_t pixelCount = static_cast<size_t>(source.width) * source.height;
	std::vector<double> horizontal(pixelCount * 3, 0.0);
	for(uint32_t y = 0; y < source.height; ++y)
	{
		for(uint32_t x = 0; x < source.width; ++x)
		{
			for(size_t channel = 0; channel < 3; ++channel)
			{
				double sum = 0.0;
				for(int offset = -radius; offset <= radius; ++offset)
				{
					const uint32_t sourceX = reflectedIndex(
						static_cast<int64_t>(x) + offset,
						source.width
					);
					const size_t sourceOffset =
						(static_cast<size_t>(y) * source.width + sourceX) * 4;
					sum += kernel[static_cast<size_t>(offset + radius)]
						* source.pixels[sourceOffset + channel];
				}
				horizontal[(static_cast<size_t>(y) * source.width + x) * 3 + channel] =
					sum;
			}
		}
	}

	target.width = source.width;
	target.height = source.height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(pixelCount * 4);
	for(uint32_t y = 0; y < source.height; ++y)
	{
		for(uint32_t x = 0; x < source.width; ++x)
		{
			const size_t targetOffset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				double sum = 0.0;
				for(int offset = -radius; offset <= radius; ++offset)
				{
					const uint32_t sourceY = reflectedIndex(
						static_cast<int64_t>(y) + offset,
						source.height
					);
					sum += kernel[static_cast<size_t>(offset + radius)]
						* horizontal[
							(static_cast<size_t>(sourceY) * source.width + x) * 3
							+ channel
						];
				}
				target.pixels[targetOffset + channel] =
					static_cast<unsigned char>(
						std::clamp(std::lround(sum), 0L, 255L)
					);
			}
			target.pixels[targetOffset + 3] = 255;
		}
	}
	return true;
}

bool restoreAlpha(
	const DecodedImage & source,
	DecodedImage & target,
	std::string & error
)
{
	std::vector<unsigned char> alpha;
	if(!resizeAlphaBicubic(
		   source,
		   target.width,
		   target.height,
		   alpha,
		   error
	   ))
	{
		return false;
	}

	for(size_t pixel = 0; pixel < alpha.size(); ++pixel)
	{
		const unsigned char value = alpha[pixel];
		target.pixels[pixel * 4 + 3] = value;
		if(value == 0)
		{
			target.pixels[pixel * 4 + 0] = 0;
			target.pixels[pixel * 4 + 1] = 0;
			target.pixels[pixel * 4 + 2] = 0;
		}
	}
	return true;
}
}

bool isTerrainTileResource(const std::filesystem::path & resourcePath)
{
	return HighResTerrainTiles::isResourceStem(
		resourcePath.filename().stem().string()
	);
}

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	IRealEsrganBackend & backend,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
)
{
	output = {};
	if(!validImage(source))
	{
		error = "Terrain tile upscaling requires a valid RGBA image.";
		return RealEsrganBackendStatus::FAILED;
	}

	const uint64_t targetWidth =
		static_cast<uint64_t>(source.width) * terrainUpscaleFactor;
	const uint64_t targetHeight =
		static_cast<uint64_t>(source.height) * terrainUpscaleFactor;
	if(targetWidth > std::numeric_limits<uint32_t>::max()
		|| targetHeight > std::numeric_limits<uint32_t>::max())
	{
		error = "Terrain tile output exceeds the image size limit.";
		return RealEsrganBackendStatus::FAILED;
	}

	const bool transparent = hasTransparency(source);
	DecodedImage colorSource = source;
	if(transparent)
		extendOpaqueColors(colorSource);
	for(size_t offset = 3; offset < colorSource.pixels.size(); offset += 4)
		colorSource.pixels[offset] = 255;

	const uint32_t padding = std::min<uint32_t>(
		terrainContextPadding,
		std::min(source.width, source.height)
	);
	DecodedImage padded;
	if(!padReflected(colorSource, padding, padded, error))
		return RealEsrganBackendStatus::FAILED;

	DecodedImage paddedAi;
	const RealEsrganBackendStatus status = backend.upscale(
		padded,
		paddedAi,
		error,
		cancellation
	);
	if(status != RealEsrganBackendStatus::COMPLETED)
		return status;
	if(paddedAi.width != padded.width * terrainUpscaleFactor
		|| paddedAi.height != padded.height * terrainUpscaleFactor)
	{
		error = "Real-ESRGAN returned an unexpected terrain tile context size.";
		return RealEsrganBackendStatus::FAILED;
	}

	DecodedImage cropped;
	if(!cropImage(
		   paddedAi,
		   static_cast<int>(padding * terrainUpscaleFactor),
		   static_cast<int>(padding * terrainUpscaleFactor),
		   static_cast<uint32_t>(targetWidth),
		   static_cast<uint32_t>(targetHeight),
		   cropped,
		   error
	   ))
	{
		return RealEsrganBackendStatus::FAILED;
	}

	DecodedImage bicubic;
	if(!resizeBicubicRgb(
		   colorSource,
		   static_cast<uint32_t>(targetWidth),
		   static_cast<uint32_t>(targetHeight),
		   bicubic,
		   error
	   ))
	{
		return RealEsrganBackendStatus::FAILED;
	}

	DecodedImage blurred;
	if(!gaussianBlurRgb(cropped, terrainAnchorSigma, blurred, error))
		return RealEsrganBackendStatus::FAILED;

	output.width = static_cast<uint32_t>(targetWidth);
	output.height = static_cast<uint32_t>(targetHeight);
	output.quantizationBits = source.quantizationBits;
	output.pixels.resize(cropped.pixels.size());
	// Replace AI low frequencies with a bicubic source reference while retaining synthesized detail.
	for(size_t offset = 0; offset < output.pixels.size(); offset += 4)
	{
		for(size_t channel = 0; channel < 3; ++channel)
		{
			const double value =
				static_cast<double>(bicubic.pixels[offset + channel])
				+ static_cast<double>(cropped.pixels[offset + channel])
				- static_cast<double>(blurred.pixels[offset + channel]);
			output.pixels[offset + channel] = static_cast<unsigned char>(
				std::clamp(std::lround(value), 0L, 255L)
			);
		}
		output.pixels[offset + 3] = 255;
	}

	if(transparent && !restoreAlpha(source, output, error))
		return RealEsrganBackendStatus::FAILED;
	return RealEsrganBackendStatus::COMPLETED;
}
}
