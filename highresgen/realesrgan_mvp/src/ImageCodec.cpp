/*
 * ImageCodec.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ImageCodec.h"

#include "RealEsrganProcess.h"

#include "../../core/composition/H3Palette.h"

#include "xbrz.h"

#include "stb_image.h"
#include "stb_image_write.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <system_error>
#include <utility>

namespace HighResMvp
{
namespace
{
uint32_t readUInt32LE(const unsigned char * data)
{
	return static_cast<uint32_t>(data[0])
		| (static_cast<uint32_t>(data[1]) << 8)
		| (static_cast<uint32_t>(data[2]) << 16)
		| (static_cast<uint32_t>(data[3]) << 24);
}

int h3PcxBits(
	const std::vector<unsigned char> & data,
	uint32_t & width,
	uint32_t & height
)
{
	if(data.size() < 12)
		return 0;

	const uint32_t fileSize = readUInt32LE(data.data());
	width = readUInt32LE(data.data() + 4);
	height = readUInt32LE(data.data() + 8);
	if(width == 0 || height == 0)
		return 0;

	const uint64_t pixels = static_cast<uint64_t>(width) * height;
	if(fileSize == pixels)
		return 5;
	if(fileSize == pixels * 2)
		return 6;
	if(fileSize == pixels * 3)
		return 7;
	return 0;
}

bool decodeH3Pcx(const std::vector<unsigned char> & data, DecodedImage & image)
{
	if(data.size() < 12)
		return false;

	const uint32_t fileSize = readUInt32LE(data.data());
	image.width = readUInt32LE(data.data() + 4);
	image.height = readUInt32LE(data.data() + 8);
	if(image.width == 0 || image.height == 0)
		return false;

	const uint64_t pixelCount = static_cast<uint64_t>(image.width) * image.height;
	if(pixelCount > std::numeric_limits<size_t>::max() / 4)
		return false;
	image.pixels.resize(static_cast<size_t>(pixelCount) * 4);

	if(fileSize == pixelCount)
	{
		if(data.size() < 12 + pixelCount + 768)
			return false;
		const size_t paletteOffset = data.size() - 768;
		for(size_t index = 0; index < pixelCount; ++index)
		{
			const unsigned char colorIndex = data[12 + index];
			const unsigned char * color = data.data() + paletteOffset + static_cast<size_t>(colorIndex) * 3;
			const H3Palette::Color converted = H3Palette::convert(
				colorIndex,
				{
					color[0],
					color[1],
					color[2],
					255,
				}
			);
			image.pixels[index * 4 + 0] = converted.r;
			image.pixels[index * 4 + 1] = converted.g;
			image.pixels[index * 4 + 2] = converted.b;
			image.pixels[index * 4 + 3] = converted.a;
		}
		image.quantizationBits = 5;
		return true;
	}

	if(fileSize == pixelCount * 2)
	{
		if(data.size() < 12 + pixelCount * 2)
			return false;
		for(size_t index = 0; index < pixelCount; ++index)
		{
			const uint16_t pixel = static_cast<uint16_t>(data[12 + index * 2])
				| (static_cast<uint16_t>(data[12 + index * 2 + 1]) << 8);
			const uint8_t red = static_cast<uint8_t>((pixel >> 11) & 0x1f);
			const uint8_t green = static_cast<uint8_t>((pixel >> 5) & 0x3f);
			const uint8_t blue = static_cast<uint8_t>(pixel & 0x1f);
			image.pixels[index * 4 + 0] = static_cast<unsigned char>((red << 3) | (red >> 2));
			image.pixels[index * 4 + 1] = static_cast<unsigned char>((green << 2) | (green >> 4));
			image.pixels[index * 4 + 2] = static_cast<unsigned char>((blue << 3) | (blue >> 2));
			image.pixels[index * 4 + 3] = 255;
		}
		image.quantizationBits = 6;
		return true;
	}

	if(fileSize == pixelCount * 3)
	{
		if(data.size() < 12 + pixelCount * 3)
			return false;
		for(size_t index = 0; index < pixelCount; ++index)
		{
			image.pixels[index * 4 + 0] = data[12 + index * 3 + 2];
			image.pixels[index * 4 + 1] = data[12 + index * 3 + 1];
			image.pixels[index * 4 + 2] = data[12 + index * 3 + 0];
			image.pixels[index * 4 + 3] = 255;
		}
		image.quantizationBits = 7;
		return true;
	}
	return false;
}

unsigned char quantizeChannel(unsigned char value, int bits)
{
	const int step = 1 << (8 - bits);
	const int rounded = (static_cast<int>(value) + step / 2) / step * step;
	return static_cast<unsigned char>(std::min(255, rounded));
}

void appendPngBytes(void * context, void * data, int size)
{
	auto * bytes = static_cast<std::vector<unsigned char> *>(context);
	const auto * begin = static_cast<const unsigned char *>(data);
	bytes->insert(bytes->end(), begin, begin + size);
}
}

bool decodeImage(
	const std::filesystem::path & path,
	DecodedImage & image,
	std::string & error,
	ImageDecodeTimings * timings
)
{
	const auto readStarted = std::chrono::steady_clock::now();
	std::ifstream input(path, std::ios::binary);
	if(!input)
	{
		error = "Failed to open image: " + wideToUtf8(path.wstring());
		return false;
	}
	input.seekg(0, std::ios::end);
	const std::streamoff size = input.tellg();
	input.seekg(0, std::ios::beg);
	if(size <= 0)
	{
		error = "Image file is empty.";
		return false;
	}

	std::vector<unsigned char> fileData(static_cast<size_t>(size));
	input.read(reinterpret_cast<char *>(fileData.data()), size);
	if(!input)
	{
		error = "Failed to read image file.";
		return false;
	}
	const int64_t sourceReadUs = std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now() - readStarted
	).count();
	const bool decoded = decodeImageFromMemory(fileData, image, error, timings);
	if(timings != nullptr)
		timings->sourceReadUs = sourceReadUs;
	return decoded;
}

bool decodeImageFromMemory(
	const std::vector<unsigned char> & fileData,
	DecodedImage & image,
	std::string & error,
	ImageDecodeTimings * timings
)
{
	if(fileData.empty())
	{
		error = "Image data is empty.";
		return false;
	}
	if(timings != nullptr)
		timings->sourceReadUs = 0;
	const auto decodeStarted = std::chrono::steady_clock::now();
	uint32_t pcxWidth = 0;
	uint32_t pcxHeight = 0;
	if(h3PcxBits(fileData, pcxWidth, pcxHeight) != 0 && decodeH3Pcx(fileData, image))
	{
		if(timings != nullptr)
		{
			timings->decodeUs = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - decodeStarted
			).count();
		}
		return true;
	}

	int width = 0;
	int height = 0;
	int channels = 0;
	unsigned char * pixels = stbi_load_from_memory(
		fileData.data(),
		static_cast<int>(fileData.size()),
		&width,
		&height,
		&channels,
		4
	);
	if(pixels == nullptr || width <= 0 || height <= 0)
	{
		error = "Failed to decode image.";
		if(stbi_failure_reason() != nullptr)
			error += " ";
		if(stbi_failure_reason() != nullptr)
			error += stbi_failure_reason();
		return false;
	}

	image.width = static_cast<uint32_t>(width);
	image.height = static_cast<uint32_t>(height);
	image.quantizationBits = 8;
	image.pixels.assign(
		pixels,
		pixels + static_cast<size_t>(width) * height * 4
	);
	stbi_image_free(pixels);
	if(channels == 3)
	{
		// H3 color-keyed sources lose their transparent palette entries when stb expands them to RGB.
		for(size_t offset = 0; offset < image.pixels.size(); offset += 4)
		{
			const H3Palette::Color converted = H3Palette::convertUnindexed({
				image.pixels[offset + 0],
				image.pixels[offset + 1],
				image.pixels[offset + 2],
				image.pixels[offset + 3],
			});
			image.pixels[offset + 0] = converted.r;
			image.pixels[offset + 1] = converted.g;
			image.pixels[offset + 2] = converted.b;
			image.pixels[offset + 3] = converted.a;
		}
	}
	if(timings != nullptr)
	{
		timings->decodeUs = std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::steady_clock::now() - decodeStarted
		).count();
	}
	return true;
}

void bleedTransparentColors(DecodedImage & image)
{
	if(image.width == 0 || image.height == 0
		|| image.pixels.size()
			!= static_cast<size_t>(image.width) * image.height * 4)
	{
		return;
	}

	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	bool hasTransparent = false;
	bool hasVisible = false;
	for(size_t offset = 3; offset < image.pixels.size(); offset += 4)
	{
		if(image.pixels[offset] == 0)
			hasTransparent = true;
		else
			hasVisible = true;
	}
	if(!hasTransparent || !hasVisible)
		return;

	std::vector<unsigned char> filled(pixelCount, 0);
	std::vector<size_t> queue;
	queue.reserve(pixelCount);
	static constexpr int offsets[8][2] = {
		{-1, -1}, {0, -1}, {1, -1},
		{-1,  0},          {1,  0},
		{-1,  1}, {0,  1}, {1,  1},
	};
	const auto pixelAt = [&image](uint32_t x, uint32_t y) -> unsigned char *
	{
		return image.pixels.data()
			+ (static_cast<size_t>(y) * image.width + x) * 4;
	};
	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			if(pixelAt(x, y)[3] == 0)
				continue;
			bool boundary = false;
			for(const auto & offset : offsets)
			{
				const int nx = static_cast<int>(x) + offset[0];
				const int ny = static_cast<int>(y) + offset[1];
				if(nx < 0 || nx >= static_cast<int>(image.width)
					|| ny < 0 || ny >= static_cast<int>(image.height))
				{
					continue;
				}
				if(pixelAt(static_cast<uint32_t>(nx), static_cast<uint32_t>(ny))[3] == 0)
				{
					boundary = true;
					break;
				}
			}
			if(boundary)
				queue.push_back(static_cast<size_t>(y) * image.width + x);
		}
	}

	for(size_t head = 0; head < queue.size(); ++head)
	{
		const size_t index = queue[head];
		const uint32_t x = static_cast<uint32_t>(index % image.width);
		const uint32_t y = static_cast<uint32_t>(index / image.width);
		const unsigned char * parent = pixelAt(x, y);
		const unsigned char red = parent[0];
		const unsigned char green = parent[1];
		const unsigned char blue = parent[2];
		for(const auto & offset : offsets)
		{
			const int nx = static_cast<int>(x) + offset[0];
			const int ny = static_cast<int>(y) + offset[1];
			if(nx < 0 || nx >= static_cast<int>(image.width)
				|| ny < 0 || ny >= static_cast<int>(image.height))
			{
				continue;
			}
			const size_t neighbor =
				static_cast<size_t>(ny) * image.width + static_cast<size_t>(nx);
			if(filled[neighbor] != 0)
				continue;
			unsigned char * target =
				pixelAt(static_cast<uint32_t>(nx), static_cast<uint32_t>(ny));
			if(target[3] != 0)
				continue;
			target[0] = red;
			target[1] = green;
			target[2] = blue;
			filled[neighbor] = 1;
			queue.push_back(neighbor);
		}
	}
}

void bleedTransparentColorsForOpaqueInference(DecodedImage & image)
{
	bleedTransparentColors(image);
	for(size_t offset = 3; offset < image.pixels.size(); offset += 4)
		image.pixels[offset] = 255;
}

TransparentInferenceBounds computeTransparentAnimationBounds(
	const std::vector<const DecodedImage *> & sources,
	uint32_t padding
)
{
	TransparentInferenceBounds bounds;
	if(sources.empty())
		return bounds;

	const DecodedImage * first = sources.front();
	if(first == nullptr || first->width == 0 || first->height == 0)
		return bounds;

	const uint32_t width = first->width;
	const uint32_t height = first->height;
	const size_t requiredBytes = static_cast<size_t>(width) * height * 4;
	uint32_t minX = width;
	uint32_t minY = height;
	uint32_t maxX = 0;
	uint32_t maxY = 0;
	for(const DecodedImage * source : sources)
	{
		if(source == nullptr
			|| source->width != width
			|| source->height != height
			|| source->pixels.size() < requiredBytes)
		{
			return {};
		}
		for(uint32_t y = 0; y < height; ++y)
		{
			const size_t rowOffset = static_cast<size_t>(y) * width;
			for(uint32_t x = 0; x < width; ++x)
			{
				const unsigned char alpha = source->pixels[(rowOffset + x) * 4 + 3];
				if(alpha == 0)
				{
					bounds.hasTransparent = true;
				}
				else
				{
					bounds.hasVisible = true;
					minX = std::min(minX, x);
					minY = std::min(minY, y);
					maxX = std::max(maxX, x);
					maxY = std::max(maxY, y);
				}
			}
		}
	}

	if(!bounds.hasVisible)
		return bounds;

	if(!bounds.hasTransparent)
	{
		bounds.x = 0;
		bounds.y = 0;
		bounds.width = width;
		bounds.height = height;
		return bounds;
	}

	const uint32_t cropX = minX > padding ? minX - padding : 0;
	const uint32_t cropY = minY > padding ? minY - padding : 0;
	const uint32_t cropRight = std::min(
		width,
		maxX + 1 + std::min(padding, width - (maxX + 1))
	);
	const uint32_t cropBottom = std::min(
		height,
		maxY + 1 + std::min(padding, height - (maxY + 1))
	);
	bounds.x = cropX;
	bounds.y = cropY;
	bounds.width = cropRight - cropX;
	bounds.height = cropBottom - cropY;
	return bounds;
}

void prepareTransparentImageForOpaqueInferenceBounds(
	const DecodedImage & source,
	const TransparentInferenceBounds & bounds,
	DecodedImage & prepared
)
{
	prepared = {};
	if(!bounds.hasVisible
		|| bounds.width == 0
		|| bounds.height == 0
		|| source.width == 0
		|| source.height == 0
		|| source.pixels.size()
			< static_cast<size_t>(source.width) * source.height * 4
		|| bounds.x > source.width
		|| bounds.y > source.height
		|| bounds.width > source.width - bounds.x
		|| bounds.height > source.height - bounds.y)
	{
		return;
	}

	if(!bounds.hasTransparent
		&& bounds.x == 0
		&& bounds.y == 0
		&& bounds.width == source.width
		&& bounds.height == source.height)
	{
		prepared = source;
		return;
	}

	const uint32_t cropX = bounds.x;
	const uint32_t cropY = bounds.y;
	prepared.width = bounds.width;
	prepared.height = bounds.height;
	prepared.quantizationBits = source.quantizationBits;
	prepared.pixels.resize(
		static_cast<size_t>(bounds.width) * bounds.height * 4
	);

	const size_t paddedWidth = static_cast<size_t>(bounds.width) + 2;
	const size_t paddedHeight = static_cast<size_t>(bounds.height) + 2;
	const size_t rowStride = paddedWidth * 3;
	struct TransparentPixel
	{
		size_t pixelOffset;
		size_t paddedOffset;
	};
	std::vector<TransparentPixel> transparentPixels;
	for(uint32_t y = 0; y < bounds.height; ++y)
	{
		const size_t sourceRow =
			static_cast<size_t>(cropY + y) * source.width + cropX;
		const size_t targetRow = static_cast<size_t>(y) * bounds.width;
		const size_t paddedRow = static_cast<size_t>(y + 1) * paddedWidth + 1;
		for(uint32_t x = 0; x < bounds.width; ++x)
		{
			const unsigned char * src =
				source.pixels.data() + (sourceRow + x) * 4;
			const size_t pixelOffset = (targetRow + x) * 4;
			unsigned char * dst = prepared.pixels.data() + pixelOffset;
			dst[0] = src[0];
			dst[1] = src[1];
			dst[2] = src[2];
			dst[3] = src[3];
			if(src[3] == 0)
			{
				transparentPixels.push_back(TransparentPixel{
					pixelOffset,
					(paddedRow + x) * 3,
				});
			}
		}
	}

	// Seed transparent pixels from the nearest visible boundary, then diffuse only
	// the transparent region so edges match locally without harsh Voronoi streaks.
	if(!transparentPixels.empty())
	{
		bleedTransparentColors(prepared);
		constexpr int harmonicIterations = 24;
		std::vector<float> current(paddedHeight * rowStride, 0.0f);
		for(uint32_t y = 0; y < bounds.height; ++y)
		{
			const unsigned char * srcRow =
				prepared.pixels.data() + static_cast<size_t>(y) * bounds.width * 4;
			float * dstRow =
				current.data() + (static_cast<size_t>(y + 1) * paddedWidth + 1) * 3;
			for(uint32_t x = 0; x < bounds.width; ++x)
			{
				dstRow[x * 3 + 0] = static_cast<float>(srcRow[x * 4 + 0]);
				dstRow[x * 3 + 1] = static_cast<float>(srcRow[x * 4 + 1]);
				dstRow[x * 3 + 2] = static_cast<float>(srcRow[x * 4 + 2]);
			}
		}
		std::vector<float> next = current;

		const auto replicateBorders =
			[paddedHeight, rowStride, width = bounds.width, height = bounds.height](
				std::vector<float> & buffer
			)
		{
			const size_t interiorRowFloats = static_cast<size_t>(width) * 3;
			std::copy_n(
				buffer.data() + rowStride + 3,
				interiorRowFloats,
				buffer.data() + 3
			);
			std::copy_n(
				buffer.data() + static_cast<size_t>(height) * rowStride + 3,
				interiorRowFloats,
				buffer.data() + static_cast<size_t>(height + 1) * rowStride + 3
			);
			const size_t lastInteriorCol = static_cast<size_t>(width) * 3;
			const size_t rightBorderCol = static_cast<size_t>(width + 1) * 3;
			for(size_t py = 0; py < paddedHeight; ++py)
			{
				float * row = buffer.data() + py * rowStride;
				row[0] = row[3];
				row[1] = row[4];
				row[2] = row[5];
				row[rightBorderCol + 0] = row[lastInteriorCol + 0];
				row[rightBorderCol + 1] = row[lastInteriorCol + 1];
				row[rightBorderCol + 2] = row[lastInteriorCol + 2];
			}
		};

		for(int iteration = 0; iteration < harmonicIterations; ++iteration)
		{
			replicateBorders(current);
			const float * src = current.data();
			float * dst = next.data();
			for(const TransparentPixel & pixel : transparentPixels)
			{
				const size_t center = pixel.paddedOffset;
				const float * up = src + center - rowStride;
				const float * mid = src + center;
				const float * down = src + center + rowStride;
				float * out = dst + center;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					const float ortho =
						up[channel]
						+ down[channel]
						+ mid[channel - 3]
						+ mid[channel + 3];
					const float diag =
						up[channel - 3]
						+ up[channel + 3]
						+ down[channel - 3]
						+ down[channel + 3];
					out[channel] = (ortho + 0.5f * diag) * (1.0f / 6.0f);
				}
			}
			std::swap(current, next);
		}

		for(const TransparentPixel & pixel : transparentPixels)
		{
			const float * smoothed = current.data() + pixel.paddedOffset;
			unsigned char * dst = prepared.pixels.data() + pixel.pixelOffset;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				dst[channel] = static_cast<unsigned char>(
					std::clamp(std::lround(smoothed[channel]), 0L, 255L)
				);
			}
		}
	}

	for(size_t offset = 3; offset < prepared.pixels.size(); offset += 4)
		prepared.pixels[offset] = 255;
}

void deditherBilateral1x(DecodedImage & image)
{
	if(image.width == 0 || image.height == 0)
		return;
	const size_t pixelCount =
		static_cast<size_t>(image.width) * image.height;
	const size_t expectedBytes = pixelCount * 4;
	if(image.pixels.size() != expectedBytes)
		return;

	struct YCbCrPixel
	{
		float y = 0.0f;
		float cb = 0.0f;
		float cr = 0.0f;
	};

	const int width = static_cast<int>(image.width);
	const int height = static_cast<int>(image.height);
	std::vector<YCbCrPixel> current(pixelCount);
	std::vector<unsigned char> alpha(pixelCount, 0);
	std::vector<unsigned char> editable(pixelCount, 0);

	for(size_t i = 0; i < pixelCount; ++i)
	{
		const unsigned char * px = image.pixels.data() + i * 4;
		const unsigned char a = px[3];
		alpha[i] = a;
		const bool isH3Shadow =
			(a > 0 && a < 255 && px[0] == 0 && px[1] == 0 && px[2] == 0);
		editable[i] = (a > 0 && !isH3Shadow) ? 1 : 0;

		const float r = static_cast<float>(px[0]);
		const float g = static_cast<float>(px[1]);
		const float b = static_cast<float>(px[2]);
		current[i] = YCbCrPixel{
			0.299f * r + 0.587f * g + 0.114f * b,
			-0.168736f * r - 0.331264f * g + 0.5f * b,
			0.5f * r - 0.418688f * g - 0.081312f * b,
		};
	}

	auto medianOf = [](std::array<float, 8> & values, size_t count) -> float
	{
		std::sort(values.begin(), values.begin() + static_cast<ptrdiff_t>(count));
		if((count & 1u) != 0)
			return values[count / 2];
		return 0.5f * (values[count / 2 - 1] + values[count / 2]);
	};

	// Stage 1: bounded luma-gated 3x3 chroma impulse filter removes isolated off-hue
	// 256-color palette speckles while preserving 1x1 luminance catchlights and
	// high-chroma features (dC > 54, e.g. tiny flowers/gems).
	std::vector<YCbCrPixel> next = current;
	constexpr float impulseYGate = 28.0f;
	constexpr float impulseCMin = 12.0f;
	constexpr float impulseCMax = 54.0f;
	constexpr float impulseSimDistSq = 14.0f * 14.0f;

	for(int y = 0; y < height; ++y)
	{
		const size_t rowBase = static_cast<size_t>(y) * image.width;
		for(int x = 0; x < width; ++x)
		{
			const size_t idx = rowBase + static_cast<size_t>(x);
			if(editable[idx] == 0)
				continue;

			const unsigned char ca = alpha[idx];
			const YCbCrPixel center = current[idx];
			std::array<float, 8> nbCb{};
			std::array<float, 8> nbCr{};
			size_t nbCount = 0;

			for(int dy = -1; dy <= 1; ++dy)
			{
				const int ny = std::clamp(y + dy, 0, height - 1);
				const size_t nRowBase = static_cast<size_t>(ny) * image.width;
				for(int dx = -1; dx <= 1; ++dx)
				{
					if(dy == 0 && dx == 0)
						continue;
					const int nx = std::clamp(x + dx, 0, width - 1);
					const size_t nIdx = nRowBase + static_cast<size_t>(nx);
					const unsigned char na = alpha[nIdx];
					if(na == 0 || (ca == 255 && na < 255))
						continue;
					if(std::fabs(current[nIdx].y - center.y) <= impulseYGate)
					{
						nbCb[nbCount] = current[nIdx].cb;
						nbCr[nbCount] = current[nIdx].cr;
						++nbCount;
					}
				}
			}

			if(nbCount >= 4)
			{
				std::array<float, 8> sortedCb = nbCb;
				std::array<float, 8> sortedCr = nbCr;
				const float medCb = medianOf(sortedCb, nbCount);
				const float medCr = medianOf(sortedCr, nbCount);
				const float dCenter =
					std::hypot(center.cb - medCb, center.cr - medCr);
				if(dCenter > impulseCMin && dCenter <= impulseCMax)
				{
					size_t similarCount = 0;
					for(size_t k = 0; k < nbCount; ++k)
					{
						const float dcb = nbCb[k] - center.cb;
						const float dcr = nbCr[k] - center.cr;
						if(dcb * dcb + dcr * dcr < impulseSimDistSq)
							++similarCount;
					}
					if(similarCount <= 1)
					{
						next[idx].cb = medCb;
						next[idx].cr = medCr;
					}
				}
			}
		}
	}
	current.swap(next);

	// sigmaSpace = 1.0f -> exp(-(dx^2 + dy^2) / 2)
	const float spatialWeights[3][3] = {
		{0.36787944f, 0.60653066f, 0.36787944f},
		{0.60653066f, 1.0f, 0.60653066f},
		{0.36787944f, 0.60653066f, 0.36787944f},
	};

	// Stage 2: 2-pass adaptive edge-preserving luminance bilateral.
	// Pass 1 (sigmaY=24) softens general 1x dithering; pass 2 (sigmaY=14) only
	// smooths residual low-contrast mottling while keeping medium-contrast micro
	// features (eyes, feathers, roof tiles, helmet relief) intact.
	constexpr float sigmaYPasses[2] = {24.0f, 14.0f};
	constexpr float sigmaCForY = 26.0f;
	constexpr float invTwoSigmaCForYSq = 1.0f / (2.0f * sigmaCForY * sigmaCForY);
	for(int pass = 0; pass < 2; ++pass)
	{
		const float sigmaY = sigmaYPasses[pass];
		const float invTwoSigmaYSq = 1.0f / (2.0f * sigmaY * sigmaY);
		next = current;
		for(int y = 0; y < height; ++y)
		{
			const size_t rowBase = static_cast<size_t>(y) * image.width;
			for(int x = 0; x < width; ++x)
			{
				const size_t idx = rowBase + static_cast<size_t>(x);
				if(editable[idx] == 0)
					continue;
				const unsigned char ca = alpha[idx];
				const YCbCrPixel center = current[idx];
				float accY = 0.0f;
				float weightSum = 0.0f;

				for(int dy = -1; dy <= 1; ++dy)
				{
					const int ny = std::clamp(y + dy, 0, height - 1);
					const size_t nRowBase = static_cast<size_t>(ny) * image.width;
					for(int dx = -1; dx <= 1; ++dx)
					{
						const int nx = std::clamp(x + dx, 0, width - 1);
						const size_t nIdx = nRowBase + static_cast<size_t>(nx);
						const unsigned char na = alpha[nIdx];
						if(na == 0 || (ca == 255 && na < 255))
							continue;
						const YCbCrPixel neighbor = current[nIdx];
						const float dyVal = neighbor.y - center.y;
						const float dcb = neighbor.cb - center.cb;
						const float dcr = neighbor.cr - center.cr;
						const float weight =
							spatialWeights[dy + 1][dx + 1] * std::exp(
								-dyVal * dyVal * invTwoSigmaYSq
								- (dcb * dcb + dcr * dcr) * invTwoSigmaCForYSq
							);
						accY += neighbor.y * weight;
						weightSum += weight;
					}
				}
				if(weightSum > 1e-6f)
					next[idx].y = accY / weightSum;
			}
		}
		current.swap(next);
	}

	// Stage 3: 2-pass chroma-bounded luma-guided chroma bilateral.
	constexpr float sigmaYGuide = 22.0f;
	constexpr float sigmaCChroma = 36.0f;
	constexpr float invTwoSigmaYGuideSq = 1.0f / (2.0f * sigmaYGuide * sigmaYGuide);
	constexpr float invTwoSigmaCChromaSq =
		1.0f / (2.0f * sigmaCChroma * sigmaCChroma);
	for(int pass = 0; pass < 2; ++pass)
	{
		next = current;
		for(int y = 0; y < height; ++y)
		{
			const size_t rowBase = static_cast<size_t>(y) * image.width;
			for(int x = 0; x < width; ++x)
			{
				const size_t idx = rowBase + static_cast<size_t>(x);
				if(editable[idx] == 0)
					continue;
				const unsigned char ca = alpha[idx];
				const YCbCrPixel center = current[idx];
				float accCb = 0.0f;
				float accCr = 0.0f;
				float weightSum = 0.0f;

				for(int dy = -1; dy <= 1; ++dy)
				{
					const int ny = std::clamp(y + dy, 0, height - 1);
					const size_t nRowBase = static_cast<size_t>(ny) * image.width;
					for(int dx = -1; dx <= 1; ++dx)
					{
						const int nx = std::clamp(x + dx, 0, width - 1);
						const size_t nIdx = nRowBase + static_cast<size_t>(nx);
						const unsigned char na = alpha[nIdx];
						if(na == 0 || (ca == 255 && na < 255))
							continue;
						const YCbCrPixel neighbor = current[nIdx];
						const float dyVal = neighbor.y - center.y;
						const float dcb = neighbor.cb - center.cb;
						const float dcr = neighbor.cr - center.cr;
						const float weight = spatialWeights[dy + 1][dx + 1] * std::exp(
							-dyVal * dyVal * invTwoSigmaYGuideSq
							- (dcb * dcb + dcr * dcr) * invTwoSigmaCChromaSq
						);
						accCb += neighbor.cb * weight;
						accCr += neighbor.cr * weight;
						weightSum += weight;
					}
				}
				if(weightSum > 1e-6f)
				{
					next[idx].cb = accCb / weightSum;
					next[idx].cr = accCr / weightSum;
				}
			}
		}
		current.swap(next);
	}

	for(size_t i = 0; i < pixelCount; ++i)
	{
		if(editable[i] == 0)
			continue;
		const YCbCrPixel px = current[i];
		const float r = px.y + 1.402f * px.cr;
		const float g = px.y - 0.344136f * px.cb - 0.714136f * px.cr;
		const float b = px.y + 1.772f * px.cb;
		unsigned char * dst = image.pixels.data() + i * 4;
		dst[0] = static_cast<unsigned char>(std::clamp(std::lround(r), 0L, 255L));
		dst[1] = static_cast<unsigned char>(std::clamp(std::lround(g), 0L, 255L));
		dst[2] = static_cast<unsigned char>(std::clamp(std::lround(b), 0L, 255L));
	}
}

TransparentInferenceBounds prepareTransparentImageForOpaqueInference(
	const DecodedImage & source,
	uint32_t padding,
	DecodedImage & prepared
)
{
	const std::vector<const DecodedImage *> single{&source};
	const TransparentInferenceBounds bounds =
		computeTransparentAnimationBounds(single, padding);
	prepareTransparentImageForOpaqueInferenceBounds(source, bounds, prepared);
	return bounds;
}

bool imageInfo(
	const std::filesystem::path & path,
	uint32_t & width,
	uint32_t & height,
	std::string & error
)
{
	FILE * file = _wfopen(path.c_str(), L"rb");
	if(file == nullptr)
	{
		error = "Failed to open image.";
		return false;
	}
	int sourceWidth = 0;
	int sourceHeight = 0;
	int channels = 0;
	const int result = stbi_info_from_file(file, &sourceWidth, &sourceHeight, &channels);
	std::fclose(file);
	if(result == 0 || sourceWidth <= 0 || sourceHeight <= 0)
	{
		error = "Failed to read image dimensions.";
		return false;
	}
	width = static_cast<uint32_t>(sourceWidth);
	height = static_cast<uint32_t>(sourceHeight);
	return true;
}

bool resizeArea(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| targetWidth == 0 || targetHeight == 0)
	{
		error = "Cannot resize an invalid image.";
		return false;
	}

	target.width = targetWidth;
	target.height = targetHeight;
	target.quantizationBits = source.quantizationBits;
	target.pixels.assign(static_cast<size_t>(targetWidth) * targetHeight * 4, 0);

	uint32_t minX = source.width;
	uint32_t minY = source.height;
	uint32_t maxX = 0;
	uint32_t maxY = 0;
	bool hasVisible = false;
	for(uint32_t y = 0; y < source.height; ++y)
	{
		const unsigned char * row =
			source.pixels.data() + static_cast<size_t>(y) * source.width * 4;
		for(uint32_t x = 0; x < source.width; ++x)
		{
			if(row[static_cast<size_t>(x) * 4 + 3] != 0)
			{
				hasVisible = true;
				minX = std::min(minX, x);
				minY = std::min(minY, y);
				maxX = std::max(maxX, x);
				maxY = std::max(maxY, y);
			}
		}
	}
	if(!hasVisible)
		return true;

	const double scaleX = static_cast<double>(source.width) / targetWidth;
	const double scaleY = static_cast<double>(source.height) / targetHeight;
	const double rawStartX = static_cast<double>(minX) / scaleX;
	const double rawStartY = static_cast<double>(minY) / scaleY;
	const uint32_t targetStartX = rawStartX > 1.0
		? static_cast<uint32_t>(std::floor(rawStartX)) - 1
		: 0;
	const uint32_t targetStartY = rawStartY > 1.0
		? static_cast<uint32_t>(std::floor(rawStartY)) - 1
		: 0;
	const uint32_t targetEndX = std::min(
		targetWidth,
		static_cast<uint32_t>(std::ceil(static_cast<double>(maxX + 1) / scaleX)) + 1
	);
	const uint32_t targetEndY = std::min(
		targetHeight,
		static_cast<uint32_t>(std::ceil(static_cast<double>(maxY + 1) / scaleY)) + 1
	);

	for(uint32_t y = targetStartY; y < targetEndY; ++y)
	{
		const double top = y * scaleY;
		const double bottom = (y + 1) * scaleY;
		const uint32_t sourceEndY = std::min(
			source.height,
			static_cast<uint32_t>(std::ceil(bottom))
		);
		for(uint32_t x = targetStartX; x < targetEndX; ++x)
		{
			const double left = x * scaleX;
			const double right = (x + 1) * scaleX;
			const uint32_t sourceEndX = std::min(
				source.width,
				static_cast<uint32_t>(std::ceil(right))
			);
			double alpha = 0.0;
			double red = 0.0;
			double green = 0.0;
			double blue = 0.0;
			double area = 0.0;

			for(uint32_t sourceY = static_cast<uint32_t>(top);
				sourceY < sourceEndY;
				++sourceY)
			{
				const double overlapY =
					std::min(bottom, static_cast<double>(sourceY + 1))
					- std::max(top, static_cast<double>(sourceY));
				if(overlapY <= 0.0)
					continue;
				for(uint32_t sourceX = static_cast<uint32_t>(left);
					sourceX < sourceEndX;
					++sourceX)
				{
					const double overlapX =
						std::min(right, static_cast<double>(sourceX + 1))
						- std::max(left, static_cast<double>(sourceX));
					if(overlapX <= 0.0)
						continue;

					const double weight = overlapX * overlapY;
					const size_t index =
						(static_cast<size_t>(sourceY) * source.width + sourceX) * 4;
					const double sourceAlpha = source.pixels[index + 3] / 255.0;
					alpha += sourceAlpha * weight;
					red += source.pixels[index + 0] * sourceAlpha * weight;
					green += source.pixels[index + 1] * sourceAlpha * weight;
					blue += source.pixels[index + 2] * sourceAlpha * weight;
					area += weight;
				}
			}

			const size_t targetIndex = (static_cast<size_t>(y) * targetWidth + x) * 4;
			const double outputAlpha = area > 0.0 ? alpha / area : 0.0;
			const double divisor = alpha > 0.0 ? alpha : 1.0;
			target.pixels[targetIndex + 0] = static_cast<unsigned char>(
				std::clamp(std::lround(red / divisor), 0L, 255L)
			);
			target.pixels[targetIndex + 1] = static_cast<unsigned char>(
				std::clamp(std::lround(green / divisor), 0L, 255L)
			);
			target.pixels[targetIndex + 2] = static_cast<unsigned char>(
				std::clamp(std::lround(blue / divisor), 0L, 255L)
			);
			target.pixels[targetIndex + 3] = static_cast<unsigned char>(
				std::clamp(std::lround(outputAlpha * 255.0), 0L, 255L)
			);
		}
	}
	return true;
}

bool resizeAlphaBicubic(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::vector<unsigned char> & alpha,
	std::string & error
)
{
	if(source.width == 0
		|| source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4
		|| targetWidth == 0
		|| targetHeight == 0)
	{
		error = "Cannot resize an invalid alpha mask.";
		return false;
	}

	constexpr float cubicA = -0.5f;
	const auto cubic = [](float value) -> float
	{
		value = std::abs(value);
		if(value <= 1.0f)
			return (cubicA + 2.0f) * value * value * value
				- (cubicA + 3.0f) * value * value
				+ 1.0f;
		if(value < 2.0f)
			return cubicA * value * value * value
				- 5.0f * cubicA * value * value
				+ 8.0f * cubicA * value
				- 4.0f * cubicA;
		return 0.0f;
	};

	struct BicubicTap
	{
		uint32_t index[4];
		float weight[4];
	};

	const auto buildTaps = [&cubic](uint32_t sourceLength, uint32_t targetLength)
	{
		std::vector<BicubicTap> taps(targetLength);
		const float scale = static_cast<float>(sourceLength) / static_cast<float>(targetLength);
		const int maxIndex = static_cast<int>(sourceLength) - 1;
		for(uint32_t i = 0; i < targetLength; ++i)
		{
			const float sourcePos = (static_cast<float>(i) + 0.5f) * scale - 0.5f;
			const int base = static_cast<int>(std::floor(sourcePos));
			float weightSum = 0.0f;
			BicubicTap tap{};
			for(int k = 0; k < 4; ++k)
			{
				const int sample = base - 1 + k;
				tap.index[k] = static_cast<uint32_t>(std::clamp(sample, 0, maxIndex));
				tap.weight[k] = cubic(sourcePos - static_cast<float>(sample));
				weightSum += tap.weight[k];
			}
			if(weightSum != 0.0f)
			{
				const float invWeightSum = 1.0f / weightSum;
				for(int k = 0; k < 4; ++k)
					tap.weight[k] *= invWeightSum;
			}
			taps[i] = tap;
		}
		return taps;
	};

	const std::vector<BicubicTap> xTaps = buildTaps(source.width, targetWidth);
	const std::vector<BicubicTap> yTaps = buildTaps(source.height, targetHeight);

	std::vector<float> horizontal(static_cast<size_t>(source.height) * targetWidth);
	const unsigned char * sourcePixels = source.pixels.data();
	for(uint32_t y = 0; y < source.height; ++y)
	{
		const unsigned char * sourceRow =
			sourcePixels + static_cast<size_t>(y) * source.width * 4;
		float * dstRow = horizontal.data() + static_cast<size_t>(y) * targetWidth;
		for(uint32_t x = 0; x < targetWidth; ++x)
		{
			const BicubicTap & tap = xTaps[x];
			dstRow[x] =
				sourceRow[tap.index[0] * 4 + 3] * tap.weight[0]
				+ sourceRow[tap.index[1] * 4 + 3] * tap.weight[1]
				+ sourceRow[tap.index[2] * 4 + 3] * tap.weight[2]
				+ sourceRow[tap.index[3] * 4 + 3] * tap.weight[3];
		}
	}

	alpha.resize(static_cast<size_t>(targetWidth) * targetHeight);
	unsigned char * alphaData = alpha.data();
	for(uint32_t y = 0; y < targetHeight; ++y)
	{
		const BicubicTap & tap = yTaps[y];
		const float * row0 = horizontal.data() + static_cast<size_t>(tap.index[0]) * targetWidth;
		const float * row1 = horizontal.data() + static_cast<size_t>(tap.index[1]) * targetWidth;
		const float * row2 = horizontal.data() + static_cast<size_t>(tap.index[2]) * targetWidth;
		const float * row3 = horizontal.data() + static_cast<size_t>(tap.index[3]) * targetWidth;
		const float w0 = tap.weight[0];
		const float w1 = tap.weight[1];
		const float w2 = tap.weight[2];
		const float w3 = tap.weight[3];
		unsigned char * dstRow = alphaData + static_cast<size_t>(y) * targetWidth;
		for(uint32_t x = 0; x < targetWidth; ++x)
		{
			const float value =
				row0[x] * w0 + row1[x] * w1 + row2[x] * w2 + row3[x] * w3 + 0.5f;
			if(value <= 0.0f)
				dstRow[x] = 0;
			else if(value >= 255.0f)
				dstRow[x] = 255;
			else
				dstRow[x] = static_cast<unsigned char>(value);
		}
	}
	return true;
}

namespace
{
constexpr size_t discreteAlphaLevelLimit = 8;
constexpr uint32_t xbrzAlphaSupersampleFactor = 4;
constexpr uint32_t xbrzAlphaCropPadding = 4;

void downscaleAlphaAreaRegion(
	const std::vector<uint32_t> & cropPixels,
	uint32_t cropX,
	uint32_t cropY,
	uint32_t cropWidth,
	uint32_t cropHeight,
	uint32_t fullSourceWidth,
	uint32_t fullSourceHeight,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::vector<unsigned char> & targetAlpha
)
{
	targetAlpha.assign(static_cast<size_t>(targetWidth) * targetHeight, 0);
	const double scaleX = static_cast<double>(fullSourceWidth) / targetWidth;
	const double scaleY = static_cast<double>(fullSourceHeight) / targetHeight;
	const uint32_t cropRight = cropX + cropWidth;
	const uint32_t cropBottom = cropY + cropHeight;
	const double rawStartX = static_cast<double>(cropX) / scaleX;
	const double rawStartY = static_cast<double>(cropY) / scaleY;
	const uint32_t dstStartX = rawStartX > 1.0
		? static_cast<uint32_t>(std::floor(rawStartX)) - 1
		: 0;
	const uint32_t dstStartY = rawStartY > 1.0
		? static_cast<uint32_t>(std::floor(rawStartY)) - 1
		: 0;
	const uint32_t dstEndX = std::min(
		targetWidth,
		static_cast<uint32_t>(std::ceil(static_cast<double>(cropRight) / scaleX)) + 1
	);
	const uint32_t dstEndY = std::min(
		targetHeight,
		static_cast<uint32_t>(std::ceil(static_cast<double>(cropBottom) / scaleY)) + 1
	);

	for(uint32_t y = dstStartY; y < dstEndY; ++y)
	{
		const double top = y * scaleY;
		const double bottom = (y + 1) * scaleY;
		const uint32_t startY = static_cast<uint32_t>(top);
		const uint32_t endY = std::min(
			fullSourceHeight,
			static_cast<uint32_t>(std::ceil(bottom))
		);
		for(uint32_t x = dstStartX; x < dstEndX; ++x)
		{
			const double left = x * scaleX;
			const double right = (x + 1) * scaleX;
			const uint32_t startX = static_cast<uint32_t>(left);
			const uint32_t endX = std::min(
				fullSourceWidth,
				static_cast<uint32_t>(std::ceil(right))
			);
			double alphaSum = 0.0;
			double area = 0.0;
			for(uint32_t sourceY = startY; sourceY < endY; ++sourceY)
			{
				const double overlapY =
					std::min(bottom, static_cast<double>(sourceY + 1))
					- std::max(top, static_cast<double>(sourceY));
				if(overlapY <= 0.0)
					continue;
				const bool insideY = sourceY >= cropY && sourceY < cropBottom;
				const size_t cropRowOffset = insideY
					? static_cast<size_t>(sourceY - cropY) * cropWidth
					: 0;
				for(uint32_t sourceX = startX; sourceX < endX; ++sourceX)
				{
					const double overlapX =
						std::min(right, static_cast<double>(sourceX + 1))
						- std::max(left, static_cast<double>(sourceX));
					if(overlapX <= 0.0)
						continue;
					const double weight = overlapX * overlapY;
					if(insideY && sourceX >= cropX && sourceX < cropRight)
					{
						const unsigned char sourceAlpha = static_cast<unsigned char>(
							(cropPixels[cropRowOffset + (sourceX - cropX)] >> 24) & 0xFFU
						);
						alphaSum += sourceAlpha * weight;
					}
					area += weight;
				}
			}
			const double normalized = area > 0.0 ? alphaSum / area : 0.0;
			targetAlpha[static_cast<size_t>(y) * targetWidth + x] =
				static_cast<unsigned char>(std::clamp(
					std::lround(normalized),
					0L,
					255L
				));
		}
	}
}
}

bool resizeAlphaXbrz(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::vector<unsigned char> & alpha,
	std::string & error
)
{
	if(source.width == 0
		|| source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4
		|| targetWidth == 0
		|| targetHeight == 0)
	{
		error = "Cannot resize an invalid alpha mask.";
		return false;
	}

	const size_t sourcePixelCount =
		static_cast<size_t>(source.width) * source.height;
	if(targetWidth == source.width && targetHeight == source.height)
	{
		alpha.resize(sourcePixelCount);
		for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
			alpha[pixel] = source.pixels[pixel * 4 + 3];
		return true;
	}

	std::array<bool, 256> seenAlpha{};
	size_t distinctAlphaCount = 0;
	bool discreteAlpha = true;
	bool hasVisible = false;
	uint32_t minX = source.width;
	uint32_t minY = source.height;
	uint32_t maxX = 0;
	uint32_t maxY = 0;
	for(uint32_t y = 0; y < source.height; ++y)
	{
		const unsigned char * row =
			source.pixels.data() + static_cast<size_t>(y) * source.width * 4;
		for(uint32_t x = 0; x < source.width; ++x)
		{
			const unsigned char value = row[static_cast<size_t>(x) * 4 + 3];
			if(discreteAlpha && !seenAlpha[value])
			{
				seenAlpha[value] = true;
				++distinctAlphaCount;
				if(distinctAlphaCount > discreteAlphaLevelLimit)
					discreteAlpha = false;
			}
			if(value != 0)
			{
				hasVisible = true;
				minX = std::min(minX, x);
				minY = std::min(minY, y);
				maxX = std::max(maxX, x);
				maxY = std::max(maxY, y);
			}
		}
	}

	if(!hasVisible)
	{
		alpha.assign(static_cast<size_t>(targetWidth) * targetHeight, 0);
		return true;
	}

	if((targetWidth <= source.width && targetHeight <= source.height)
		|| !discreteAlpha)
	{
		return resizeAlphaBicubic(
			source,
			targetWidth,
			targetHeight,
			alpha,
			error
		);
	}

	uint32_t xbrzFactor = 0;
	const uint32_t factorX = targetWidth / source.width;
	const uint32_t factorY = targetHeight / source.height;
	if(targetWidth == source.width * factorX
		&& targetHeight == source.height * factorY
		&& factorX == factorY
		&& factorX >= xbrzAlphaSupersampleFactor
		&& factorX <= static_cast<uint32_t>(xbrz::SCALE_FACTOR_MAX))
	{
		xbrzFactor = factorX;
	}
	else if(static_cast<uint64_t>(targetWidth)
			<= static_cast<uint64_t>(source.width) * xbrzAlphaSupersampleFactor
		&& static_cast<uint64_t>(targetHeight)
			<= static_cast<uint64_t>(source.height) * xbrzAlphaSupersampleFactor)
	{
		// Supersample discrete masks to 4x before area downscaling so 2x and 3x diagonals get smooth AA.
		xbrzFactor = xbrzAlphaSupersampleFactor;
	}

	if(xbrzFactor == 0
		|| source.width > static_cast<uint32_t>(std::numeric_limits<int>::max()) / xbrzFactor
		|| source.height > static_cast<uint32_t>(std::numeric_limits<int>::max()) / xbrzFactor)
	{
		return resizeAlphaBicubic(
			source,
			targetWidth,
			targetHeight,
			alpha,
			error
		);
	}

	// xBRZ uses a 5x5 stencil (radius 2), so 4px padding keeps alpha exact outside the visible bounds.
	const uint32_t cropX = minX > xbrzAlphaCropPadding ? minX - xbrzAlphaCropPadding : 0;
	const uint32_t cropY = minY > xbrzAlphaCropPadding ? minY - xbrzAlphaCropPadding : 0;
	const uint32_t cropRight = std::min(
		source.width,
		maxX + 1 + std::min(xbrzAlphaCropPadding, source.width - (maxX + 1))
	);
	const uint32_t cropBottom = std::min(
		source.height,
		maxY + 1 + std::min(xbrzAlphaCropPadding, source.height - (maxY + 1))
	);
	const uint32_t cropWidth = cropRight - cropX;
	const uint32_t cropHeight = cropBottom - cropY;

	std::vector<uint32_t> sourcePixels(static_cast<size_t>(cropWidth) * cropHeight);
	for(uint32_t y = 0; y < cropHeight; ++y)
	{
		const unsigned char * srcRow =
			source.pixels.data()
			+ (static_cast<size_t>(cropY + y) * source.width + cropX) * 4;
		uint32_t * dstRow = sourcePixels.data() + static_cast<size_t>(y) * cropWidth;
		for(uint32_t x = 0; x < cropWidth; ++x)
		{
			dstRow[x] =
				(static_cast<uint32_t>(srcRow[static_cast<size_t>(x) * 4 + 3]) << 24)
				| 0x00FFFFFFU;
		}
	}

	const uint32_t fullUpscaledWidth = source.width * xbrzFactor;
	const uint32_t fullUpscaledHeight = source.height * xbrzFactor;
	const uint32_t cropUpscaledWidth = cropWidth * xbrzFactor;
	const uint32_t cropUpscaledHeight = cropHeight * xbrzFactor;
	std::vector<uint32_t> upscaledPixels(
		static_cast<size_t>(cropUpscaledWidth) * cropUpscaledHeight
	);
	xbrz::ScalerCfg config;
	config.equalColorTolerance = 5.0;
	xbrz::scale(
		xbrzFactor,
		sourcePixels.data(),
		upscaledPixels.data(),
		static_cast<int>(cropWidth),
		static_cast<int>(cropHeight),
		xbrz::ColorFormat::ARGB_CLAMPED,
		config
	);

	if(fullUpscaledWidth == targetWidth && fullUpscaledHeight == targetHeight)
	{
		if(cropWidth == source.width && cropHeight == source.height)
		{
			const size_t pixelCount =
				static_cast<size_t>(targetWidth) * targetHeight;
			alpha.resize(pixelCount);
			for(size_t pixel = 0; pixel < pixelCount; ++pixel)
				alpha[pixel] = static_cast<unsigned char>((upscaledPixels[pixel] >> 24) & 0xFFU);
			return true;
		}

		alpha.assign(static_cast<size_t>(targetWidth) * targetHeight, 0);
		const uint32_t dstOffsetX = cropX * xbrzFactor;
		const uint32_t dstOffsetY = cropY * xbrzFactor;
		for(uint32_t y = 0; y < cropUpscaledHeight; ++y)
		{
			const uint32_t * srcRow =
				upscaledPixels.data() + static_cast<size_t>(y) * cropUpscaledWidth;
			unsigned char * dstRow =
				alpha.data()
				+ static_cast<size_t>(dstOffsetY + y) * targetWidth
				+ dstOffsetX;
			for(uint32_t x = 0; x < cropUpscaledWidth; ++x)
				dstRow[x] = static_cast<unsigned char>((srcRow[x] >> 24) & 0xFFU);
		}
		return true;
	}

	downscaleAlphaAreaRegion(
		upscaledPixels,
		cropX * xbrzFactor,
		cropY * xbrzFactor,
		cropUpscaledWidth,
		cropUpscaledHeight,
		fullUpscaledWidth,
		fullUpscaledHeight,
		targetWidth,
		targetHeight,
		alpha
	);
	return true;
}

bool cropImage(
	const DecodedImage & source,
	int x,
	int y,
	uint32_t width,
	uint32_t height,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot crop an invalid image.";
		return false;
	}
	if(width == 0 || height == 0)
	{
		error = "Crop dimensions must be positive.";
		return false;
	}

	target.width = width;
	target.height = height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.assign(static_cast<size_t>(width) * height * 4, 0);

	const int64_t srcW = static_cast<int64_t>(source.width);
	const int64_t srcH = static_cast<int64_t>(source.height);
	const int64_t cropLeft = static_cast<int64_t>(x);
	const int64_t cropTop = static_cast<int64_t>(y);
	const int64_t cropRight = cropLeft + static_cast<int64_t>(width);
	const int64_t cropBottom = cropTop + static_cast<int64_t>(height);

	const int64_t clipLeft = std::max<int64_t>(0, cropLeft);
	const int64_t clipTop = std::max<int64_t>(0, cropTop);
	const int64_t clipRight = std::min<int64_t>(srcW, cropRight);
	const int64_t clipBottom = std::min<int64_t>(srcH, cropBottom);
	if(clipRight <= clipLeft || clipBottom <= clipTop)
		return true;

	const size_t copyWidth = static_cast<size_t>(clipRight - clipLeft);
	const size_t dstX = static_cast<size_t>(clipLeft - cropLeft);
	for(int64_t srcY = clipTop; srcY < clipBottom; ++srcY)
	{
		const size_t dstY = static_cast<size_t>(srcY - cropTop);
		const size_t sourceOffset =
			(static_cast<size_t>(srcY) * source.width + static_cast<size_t>(clipLeft)) * 4;
		const size_t targetOffset =
			(dstY * width + dstX) * 4;
		std::copy_n(
			source.pixels.begin() + sourceOffset,
			copyWidth * 4,
			target.pixels.begin() + targetOffset
		);
	}
	return true;
}

bool fitImage(
	const DecodedImage & source,
	uint32_t targetWidth,
	uint32_t targetHeight,
	std::string_view mode,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| targetWidth == 0 || targetHeight == 0)
	{
		error = "Cannot fit an invalid image.";
		return false;
	}
	if(mode == "stretch")
		return resizeArea(source, targetWidth, targetHeight, target, error);
	if(mode != "contain" && mode != "cover")
	{
		error = "Fit mode must be contain, cover, or stretch.";
		return false;
	}

	const double scaleX =
		static_cast<double>(targetWidth) / source.width;
	const double scaleY =
		static_cast<double>(targetHeight) / source.height;
	const double scale = mode == "contain"
		? std::min(scaleX, scaleY)
		: std::max(scaleX, scaleY);
	const uint32_t scaledWidth = std::max<uint32_t>(
		1,
		static_cast<uint32_t>(std::lround(source.width * scale))
	);
	const uint32_t scaledHeight = std::max<uint32_t>(
		1,
		static_cast<uint32_t>(std::lround(source.height * scale))
	);

	DecodedImage scaled;
	if(!resizeArea(source, scaledWidth, scaledHeight, scaled, error))
		return false;
	if(mode == "contain")
		return placeOnCanvas(
			scaled,
			targetWidth,
			targetHeight,
			(static_cast<int>(targetWidth) - static_cast<int>(scaledWidth)) / 2,
			(static_cast<int>(targetHeight) - static_cast<int>(scaledHeight)) / 2,
			target,
			error
		);

	if(scaledWidth > targetWidth)
	{
		const uint32_t left = (scaledWidth - targetWidth) / 2;
		DecodedImage cropped;
		if(!cropImage(scaled, left, 0, targetWidth, scaledHeight, cropped, error))
			return false;
		scaled = std::move(cropped);
	}
	if(scaled.height > targetHeight)
	{
		const uint32_t top = (scaled.height - targetHeight) / 2;
		DecodedImage cropped;
		if(!cropImage(scaled, 0, top, scaled.width, targetHeight, cropped, error))
			return false;
		scaled = std::move(cropped);
	}
	return resizeArea(scaled, targetWidth, targetHeight, target, error);
}

bool trimTransparent(
	const DecodedImage & source,
	int threshold,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot trim an invalid image.";
		return false;
	}
	if(threshold < 0 || threshold > 255)
	{
		error = "Transparent trim threshold must be between 0 and 255.";
		return false;
	}

	uint32_t left = source.width;
	uint32_t top = source.height;
	uint32_t right = 0;
	uint32_t bottom = 0;
	for(uint32_t y = 0; y < source.height; ++y)
	{
		for(uint32_t x = 0; x < source.width; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			if(source.pixels[offset + 3] <= threshold)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
		}
	}
	if(left > right || top > bottom)
	{
		target = source;
		return true;
	}
	return cropImage(
		source,
		static_cast<int>(left),
		static_cast<int>(top),
		right - left + 1,
		bottom - top + 1,
		target,
		error
	);
}

bool flipImage(
	const DecodedImage & source,
	bool horizontal,
	bool vertical,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot flip an invalid image.";
		return false;
	}
	target.width = source.width;
	target.height = source.height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(source.pixels.size());
	for(uint32_t y = 0; y < source.height; ++y)
	{
		const uint32_t targetY = vertical ? source.height - 1 - y : y;
		for(uint32_t x = 0; x < source.width; ++x)
		{
			const uint32_t targetX = horizontal ? source.width - 1 - x : x;
			const size_t sourceOffset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			const size_t targetOffset =
				(static_cast<size_t>(targetY) * target.width + targetX) * 4;
			std::copy_n(
				source.pixels.begin() + sourceOffset,
				4,
				target.pixels.begin() + targetOffset
			);
		}
	}
	return true;
}

bool rotateImage(
	const DecodedImage & source,
	double angleDegrees,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot rotate an invalid image.";
		return false;
	}
	if(!std::isfinite(angleDegrees))
	{
		error = "Rotation angle must be finite.";
		return false;
	}
	double normalized = std::fmod(angleDegrees, 360.0);
	if(normalized < 0.0)
		normalized += 360.0;
	if(normalized < 1e-4 || std::abs(normalized - 360.0) < 1e-4)
	{
		target = source;
		return true;
	}

	const auto copyExactQuarterTurn = [&](int quarterTurns)
	{
		const uint32_t dstW = (quarterTurns % 2 == 0) ? source.width : source.height;
		const uint32_t dstH = (quarterTurns % 2 == 0) ? source.height : source.width;
		target.width = dstW;
		target.height = dstH;
		target.quantizationBits = source.quantizationBits;
		target.pixels.resize(static_cast<size_t>(dstW) * dstH * 4);
		for(uint32_t y = 0; y < dstH; ++y)
		{
			for(uint32_t x = 0; x < dstW; ++x)
			{
				uint32_t sx = 0;
				uint32_t sy = 0;
				if(quarterTurns == 1)
				{
					sx = y;
					sy = source.height - 1 - x;
				}
				else if(quarterTurns == 2)
				{
					sx = source.width - 1 - x;
					sy = source.height - 1 - y;
				}
				else
				{
					sx = source.width - 1 - y;
					sy = x;
				}
				const size_t srcOffset =
					(static_cast<size_t>(sy) * source.width + sx) * 4;
				const size_t dstOffset =
					(static_cast<size_t>(y) * dstW + x) * 4;
				std::copy_n(
					source.pixels.begin() + srcOffset,
					4,
					target.pixels.begin() + dstOffset
				);
			}
		}
	};
	if(std::abs(normalized - 90.0) < 1e-4)
	{
		copyExactQuarterTurn(1);
		return true;
	}
	if(std::abs(normalized - 180.0) < 1e-4)
	{
		copyExactQuarterTurn(2);
		return true;
	}
	if(std::abs(normalized - 270.0) < 1e-4)
	{
		copyExactQuarterTurn(3);
		return true;
	}

	constexpr double pi = 3.14159265358979323846;
	const double radians = normalized * (pi / 180.0);
	const double cosA = std::cos(radians);
	const double sinA = std::sin(radians);
	const double srcW = static_cast<double>(source.width);
	const double srcH = static_cast<double>(source.height);
	const uint32_t dstW = std::max<uint32_t>(
		1,
		static_cast<uint32_t>(std::ceil(std::abs(srcW * cosA) + std::abs(srcH * sinA)))
	);
	const uint32_t dstH = std::max<uint32_t>(
		1,
		static_cast<uint32_t>(std::ceil(std::abs(srcW * sinA) + std::abs(srcH * cosA)))
	);

	target.width = dstW;
	target.height = dstH;
	target.quantizationBits = source.quantizationBits;
	target.pixels.assign(static_cast<size_t>(dstW) * dstH * 4, 0);

	const int srcWidthInt = static_cast<int>(source.width);
	const int srcHeightInt = static_cast<int>(source.height);
	std::vector<float> premul(static_cast<size_t>(source.width) * source.height * 4);
	for(size_t i = 0; i < static_cast<size_t>(source.width) * source.height; ++i)
	{
		const size_t offset = i * 4;
		const float alpha = source.pixels[offset + 3] / 255.0f;
		premul[offset + 0] = source.pixels[offset + 0] * alpha;
		premul[offset + 1] = source.pixels[offset + 1] * alpha;
		premul[offset + 2] = source.pixels[offset + 2] * alpha;
		premul[offset + 3] = alpha;
	}

	const auto cubic = [](double value) -> double
	{
		constexpr double a = -0.5;
		value = std::abs(value);
		if(value <= 1.0)
			return (a + 2.0) * value * value * value - (a + 3.0) * value * value + 1.0;
		if(value < 2.0)
			return a * value * value * value - 5.0 * a * value * value + 8.0 * a * value - 4.0 * a;
		return 0.0;
	};

	const auto sampleBicubic = [&](double sx, double sy, double & outR, double & outG, double & outB, double & outA)
	{
		if(sx < -2.0 || sy < -2.0 || sx > srcW + 1.0 || sy > srcH + 1.0)
		{
			outR = outG = outB = outA = 0.0;
			return;
		}
		const int baseX = static_cast<int>(std::floor(sx));
		const int baseY = static_cast<int>(std::floor(sy));
		double wx[4];
		double wy[4];
		for(int k = 0; k < 4; ++k)
		{
			wx[k] = cubic(sx - static_cast<double>(baseX - 1 + k));
			wy[k] = cubic(sy - static_cast<double>(baseY - 1 + k));
		}

		double pr = 0.0;
		double pg = 0.0;
		double pb = 0.0;
		double a = 0.0;
		for(int ky = 0; ky < 4; ++ky)
		{
			const int py = baseY - 1 + ky;
			if(py < 0 || py >= srcHeightInt)
				continue;
			const double weightY = wy[ky];
			const size_t rowOffset = static_cast<size_t>(py) * source.width * 4;
			for(int kx = 0; kx < 4; ++kx)
			{
				const int px = baseX - 1 + kx;
				if(px < 0 || px >= srcWidthInt)
					continue;
				const double weight = weightY * wx[kx];
				const size_t offset = rowOffset + static_cast<size_t>(px) * 4;
				pr += premul[offset + 0] * weight;
				pg += premul[offset + 1] * weight;
				pb += premul[offset + 2] * weight;
				a += premul[offset + 3] * weight;
			}
		}

		outA = std::clamp(a, 0.0, 1.0);
		if(outA <= 1e-6)
		{
			outR = outG = outB = outA = 0.0;
			return;
		}
		const double maxPremul = 255.0 * outA;
		outR = std::clamp(pr, 0.0, maxPremul);
		outG = std::clamp(pg, 0.0, maxPremul);
		outB = std::clamp(pb, 0.0, maxPremul);
	};

	const double srcCx = (srcW - 1.0) * 0.5;
	const double srcCy = (srcH - 1.0) * 0.5;
	const double dstCx = (static_cast<double>(dstW) - 1.0) * 0.5;
	const double dstCy = (static_cast<double>(dstH) - 1.0) * 0.5;
	constexpr double subOffsets[2] = {-0.25, 0.25};

	for(uint32_t y = 0; y < dstH; ++y)
	{
		const double baseDy = static_cast<double>(y) - dstCy;
		for(uint32_t x = 0; x < dstW; ++x)
		{
			const double baseDx = static_cast<double>(x) - dstCx;
			const double centerSx = baseDx * cosA + baseDy * sinA + srcCx;
			const double centerSy = -baseDx * sinA + baseDy * cosA + srcCy;
			if(centerSx < -3.0 || centerSy < -3.0 || centerSx > srcW + 2.0 || centerSy > srcH + 2.0)
				continue;

			double sumR = 0.0;
			double sumG = 0.0;
			double sumB = 0.0;
			double sumA = 0.0;
			for(double oy : subOffsets)
			{
				const double dy = baseDy + oy;
				for(double ox : subOffsets)
				{
					const double dx = baseDx + ox;
					const double sx = dx * cosA + dy * sinA + srcCx;
					const double sy = -dx * sinA + dy * cosA + srcCy;
					double r = 0.0;
					double g = 0.0;
					double b = 0.0;
					double a = 0.0;
					sampleBicubic(sx, sy, r, g, b, a);
					sumR += r;
					sumG += g;
					sumB += b;
					sumA += a;
				}
			}

			const double a = sumA * 0.25;
			if(a <= 1e-6)
				continue;
			const double pr = sumR * 0.25;
			const double pg = sumG * 0.25;
			const double pb = sumB * 0.25;

			const size_t dstOffset = (static_cast<size_t>(y) * dstW + x) * 4;
			target.pixels[dstOffset + 0] = static_cast<unsigned char>(
				std::clamp(std::lround(pr / a), 0L, 255L)
			);
			target.pixels[dstOffset + 1] = static_cast<unsigned char>(
				std::clamp(std::lround(pg / a), 0L, 255L)
			);
			target.pixels[dstOffset + 2] = static_cast<unsigned char>(
				std::clamp(std::lround(pb / a), 0L, 255L)
			);
			target.pixels[dstOffset + 3] = static_cast<unsigned char>(
				std::clamp(std::lround(a * 255.0), 0L, 255L)
			);
		}
	}
	return true;
}

bool keyBackground(
	const DecodedImage & source,
	int threshold,
	int tolerance,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot key an invalid image.";
		return false;
	}
	if(threshold < 0 || tolerance < 0)
	{
		error = "Background key threshold and tolerance must not be negative.";
		return false;
	}

	std::array<uint64_t, 3> sums{};
	size_t samples = 0;
	const auto addSample = [&](uint32_t x, uint32_t y)
	{
		const size_t offset = (static_cast<size_t>(y) * source.width + x) * 4;
		if(source.pixels[offset + 3] < 16)
			return;
		for(size_t channel = 0; channel < 3; ++channel)
			sums[channel] += source.pixels[offset + channel];
		++samples;
	};
	for(uint32_t x = 0; x < source.width; ++x)
	{
		addSample(x, 0);
		addSample(x, source.height - 1);
	}
	for(uint32_t y = 1; y + 1 < source.height; ++y)
	{
		addSample(0, y);
		addSample(source.width - 1, y);
	}
	if(samples == 0)
	{
		error = "Unable to determine the background color for cutout.";
		return false;
	}

	const double background[3] = {
		static_cast<double>(sums[0]) / samples,
		static_cast<double>(sums[1]) / samples,
		static_cast<double>(sums[2]) / samples,
	};
	const int hardThreshold = threshold > 0 ? threshold : 16;
	const int feather = std::max(0, tolerance);
	target = source;
	for(size_t offset = 0; offset < target.pixels.size(); offset += 4)
	{
		const double red = target.pixels[offset + 0];
		const double green = target.pixels[offset + 1];
		const double blue = target.pixels[offset + 2];
		const double distance = std::sqrt(
			(red - background[0]) * (red - background[0])
			+ (green - background[1]) * (green - background[1])
			+ (blue - background[2]) * (blue - background[2])
		);
		if(distance <= hardThreshold)
		{
			target.pixels[offset + 0] = 0;
			target.pixels[offset + 1] = 0;
			target.pixels[offset + 2] = 0;
			target.pixels[offset + 3] = 0;
		}
		else if(feather > 0 && distance < hardThreshold + feather)
		{
			const double alpha =
				(distance - hardThreshold) / static_cast<double>(feather);
			target.pixels[offset + 3] = static_cast<unsigned char>(
				std::clamp(
					std::lround(target.pixels[offset + 3] * alpha),
					0L,
					255L
				)
			);
		}
	}
	return true;
}

namespace
{
uint32_t maskLuminance(
	const std::vector<unsigned char> & pixels,
	size_t offset
)
{
	return (
		pixels[offset + 0] * 54
		+ pixels[offset + 1] * 183
		+ pixels[offset + 2] * 19
		+ 128
	) / 256;
}
}

bool normalizeMask(DecodedImage & mask, std::string & error)
{
	if(mask.width == 0 || mask.height == 0
		|| mask.pixels.size()
			!= static_cast<size_t>(mask.width) * mask.height * 4)
	{
		error = "Cannot normalize an invalid mask.";
		return false;
	}
	for(size_t offset = 3; offset < mask.pixels.size(); offset += 4)
	{
		if(mask.pixels[offset] != 255)
			return true;
	}
	for(size_t offset = 0; offset < mask.pixels.size(); offset += 4)
	{
		const unsigned char alpha = static_cast<unsigned char>(
			maskLuminance(mask.pixels, offset)
		);
		mask.pixels[offset + 0] = 255;
		mask.pixels[offset + 1] = 255;
		mask.pixels[offset + 2] = 255;
		mask.pixels[offset + 3] = alpha;
	}
	return true;
}

bool applyAlphaMask(
	const DecodedImage & source,
	const DecodedImage & mask,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.width != mask.width || source.height != mask.height
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4
		|| mask.pixels.size() != source.pixels.size())
	{
		error = "Source and mask must be valid images with matching dimensions.";
		return false;
	}
	bool useAlphaChannel = false;
	for(size_t offset = 3; offset < mask.pixels.size(); offset += 4)
	{
		if(mask.pixels[offset] != 255)
		{
			useAlphaChannel = true;
			break;
		}
	}
	target = source;
	for(size_t offset = 0; offset < target.pixels.size(); offset += 4)
	{
		// Manual masks use either an opaque grayscale image or an alpha channel.
		const uint32_t maskAlpha = useAlphaChannel
			? mask.pixels[offset + 3]
			: maskLuminance(mask.pixels, offset);
		target.pixels[offset + 3] = static_cast<unsigned char>(
			static_cast<uint32_t>(source.pixels[offset + 3])
			* maskAlpha / 255u
		);
	}
	return true;
}

bool compositeImage(
	const DecodedImage & background,
	const DecodedImage & foreground,
	int left,
	int top,
	DecodedImage & target,
	std::string & error,
	double opacity
)
{
	if(background.width == 0 || background.height == 0
		|| foreground.width == 0 || foreground.height == 0
		|| background.pixels.size()
			!= static_cast<size_t>(background.width) * background.height * 4
		|| foreground.pixels.size()
			!= static_cast<size_t>(foreground.width) * foreground.height * 4)
	{
		error = "Cannot composite invalid images.";
		return false;
	}
	const double clampedOpacity = std::clamp(opacity, 0.0, 1.0);
	target = background;
	if(target.quantizationBits == 0)
		target.quantizationBits = foreground.quantizationBits;
	if(clampedOpacity <= 0.0)
		return true;
	for(uint32_t y = 0; y < foreground.height; ++y)
	{
		const int targetY = top + static_cast<int>(y);
		if(targetY < 0 || targetY >= static_cast<int>(target.height))
			continue;
		for(uint32_t x = 0; x < foreground.width; ++x)
		{
			const int targetX = left + static_cast<int>(x);
			if(targetX < 0 || targetX >= static_cast<int>(target.width))
				continue;
			const size_t foregroundOffset =
				(static_cast<size_t>(y) * foreground.width + x) * 4;
			const size_t targetOffset =
				(static_cast<size_t>(targetY) * target.width + targetX) * 4;

			const double foregroundAlpha =
				(foreground.pixels[foregroundOffset + 3] / 255.0) * clampedOpacity;
			const double backgroundAlpha =
				target.pixels[targetOffset + 3] / 255.0;
			const double outputAlpha =
				foregroundAlpha + backgroundAlpha * (1.0 - foregroundAlpha);
			if(outputAlpha <= 0.0)
			{
				std::fill_n(target.pixels.begin() + targetOffset, 4, 0);
				continue;
			}
			for(size_t channel = 0; channel < 3; ++channel)
			{
				target.pixels[targetOffset + channel] =
					static_cast<unsigned char>(std::clamp(
						std::lround(
							(
								foreground.pixels[foregroundOffset + channel]
									* foregroundAlpha
								+ target.pixels[targetOffset + channel]
									* backgroundAlpha
									* (1.0 - foregroundAlpha)
							)
							/ outputAlpha
						),
						0L,
						255L
					));
			}
			target.pixels[targetOffset + 3] =
				static_cast<unsigned char>(
					std::clamp(std::lround(outputAlpha * 255.0), 0L, 255L)
				);
		}
	}
	return true;
}

bool placeOnCanvas(
	const DecodedImage & source,
	uint32_t width,
	uint32_t height,
	int left,
	int top,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0 || width == 0 || height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot place an invalid image on a canvas.";
		return false;
	}
	target.width = width;
	target.height = height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.assign(static_cast<size_t>(width) * height * 4, 0);

	const int startX = std::max(0, left);
	const int startY = std::max(0, top);
	const int endX = std::min<int>(width, left + static_cast<int>(source.width));
	const int endY = std::min<int>(height, top + static_cast<int>(source.height));
	if(startX >= endX || startY >= endY)
		return true;
	for(int y = startY; y < endY; ++y)
	{
		const int sourceY = y - top;
		for(int x = startX; x < endX; ++x)
		{
			const int sourceX = x - left;
			const size_t sourceOffset =
				(static_cast<size_t>(sourceY) * source.width + sourceX) * 4;
			const size_t targetOffset =
				(static_cast<size_t>(y) * width + x) * 4;
			std::copy_n(
				source.pixels.begin() + sourceOffset,
				4,
				target.pixels.begin() + targetOffset
			);
		}
	}
	return true;
}

bool encodePng(
	const std::vector<unsigned char> & rgbaPixels,
	uint32_t width,
	uint32_t height,
	int quantizationBits,
	std::vector<unsigned char> & pngBytes,
	std::string & error
)
{
	if(width == 0 || height == 0 || rgbaPixels.size() != static_cast<size_t>(width) * height * 4)
	{
		error = "Invalid RGBA image data.";
		return false;
	}
	if(quantizationBits < 1 || quantizationBits > 8)
	{
		error = "Quantization must use between 1 and 8 bits.";
		return false;
	}

	std::vector<unsigned char> quantized = rgbaPixels;
	for(size_t index = 0; index < quantized.size(); index += 4)
	{
		if(quantized[index + 3] == 0)
		{
			quantized[index + 0] = 0;
			quantized[index + 1] = 0;
			quantized[index + 2] = 0;
		}
		else
		{
			quantized[index + 0] = quantizeChannel(quantized[index + 0], quantizationBits);
			quantized[index + 1] = quantizeChannel(quantized[index + 1], quantizationBits);
			quantized[index + 2] = quantizeChannel(quantized[index + 2], quantizationBits);
		}
	}

	pngBytes.clear();
	const int result = stbi_write_png_to_func(
		&appendPngBytes,
		&pngBytes,
		static_cast<int>(width),
		static_cast<int>(height),
		4,
		quantized.data(),
		static_cast<int>(width * 4)
	);
	if(result == 0)
	{
		error = "Failed to encode PNG.";
		return false;
	}
	return true;
}

bool writePngFile(
	const std::filesystem::path & path,
	const std::vector<unsigned char> & rgbaPixels,
	uint32_t width,
	uint32_t height,
	int quantizationBits,
	std::string & error
)
{
	std::vector<unsigned char> pngBytes;
	if(!encodePng(rgbaPixels, width, height, quantizationBits, pngBytes, error))
		return false;

	std::error_code errorCode;
	std::filesystem::create_directories(path.parent_path(), errorCode);
	if(errorCode)
	{
		error = "Failed to create image directory.";
		return false;
	}

	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
	{
		error = "Failed to open PNG output.";
		return false;
	}
	output.write(
		reinterpret_cast<const char *>(pngBytes.data()),
		static_cast<std::streamsize>(pngBytes.size())
	);
	output.close();
	if(!output)
	{
		error = "Failed to write PNG output.";
		return false;
	}
	return true;
}

std::string hashImage(const DecodedImage & image)
{
	BCRYPT_ALG_HANDLE algorithm = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	DWORD objectSize = 0;
	DWORD resultSize = 0;
	if(BCryptOpenAlgorithmProvider(
		&algorithm,
		BCRYPT_SHA256_ALGORITHM,
		nullptr,
		0) < 0)
		return {};
	if(BCryptGetProperty(
		algorithm,
		BCRYPT_OBJECT_LENGTH,
		reinterpret_cast<PUCHAR>(&objectSize),
		sizeof(objectSize),
		&resultSize,
		0) < 0)
	{
		BCryptCloseAlgorithmProvider(algorithm, 0);
		return {};
	}

	std::vector<unsigned char> hashObject(objectSize);
	if(BCryptCreateHash(
		algorithm,
		&hash,
		hashObject.data(),
		objectSize,
		nullptr,
		0,
		0) < 0)
	{
		BCryptCloseAlgorithmProvider(algorithm, 0);
		return {};
	}

	const uint32_t dimensions[2] = {image.width, image.height};
	BCryptHashData(
		hash,
		reinterpret_cast<PUCHAR>(const_cast<uint32_t *>(dimensions)),
		sizeof(dimensions),
		0
	);
	BCryptHashData(
		hash,
		const_cast<PUCHAR>(image.pixels.data()),
		static_cast<ULONG>(image.pixels.size()),
		0
	);

	std::vector<unsigned char> digest(32);
	BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
	BCryptDestroyHash(hash);
	BCryptCloseAlgorithmProvider(algorithm, 0);

	static constexpr char digits[] = "0123456789abcdef";
	std::string result;
	result.reserve(digest.size() * 2);
	for(const unsigned char byte : digest)
	{
		result.push_back(digits[byte >> 4]);
		result.push_back(digits[byte & 0x0f]);
	}
	return result;
}
}
