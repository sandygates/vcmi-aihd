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
	target.pixels.resize(static_cast<size_t>(targetWidth) * targetHeight * 4);

	const double scaleX = static_cast<double>(source.width) / targetWidth;
	const double scaleY = static_cast<double>(source.height) / targetHeight;
	for(uint32_t y = 0; y < targetHeight; ++y)
	{
		const double top = y * scaleY;
		const double bottom = (y + 1) * scaleY;
		for(uint32_t x = 0; x < targetWidth; ++x)
		{
			const double left = x * scaleX;
			const double right = (x + 1) * scaleX;
			double alpha = 0.0;
			double red = 0.0;
			double green = 0.0;
			double blue = 0.0;
			double area = 0.0;

			for(uint32_t sourceY = static_cast<uint32_t>(top);
				sourceY < source.height && sourceY < static_cast<uint32_t>(std::ceil(bottom));
				++sourceY)
			{
				const double overlapY =
					std::min(bottom, static_cast<double>(sourceY + 1))
					- std::max(top, static_cast<double>(sourceY));
				if(overlapY <= 0.0)
					continue;
				for(uint32_t sourceX = static_cast<uint32_t>(left);
					sourceX < source.width && sourceX < static_cast<uint32_t>(std::ceil(right));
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
	if(width == 0 || height == 0
		|| x < 0 || y < 0
		|| static_cast<uint64_t>(x) + width > source.width
		|| static_cast<uint64_t>(y) + height > source.height)
	{
		error = "Crop rectangle is outside the source image.";
		return false;
	}

	target.width = width;
	target.height = height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(static_cast<size_t>(width) * height * 4);
	for(uint32_t row = 0; row < height; ++row)
	{
		const size_t sourceOffset =
			(static_cast<size_t>(y + row) * source.width + x) * 4;
		const size_t targetOffset = static_cast<size_t>(row) * width * 4;
		std::copy_n(
			source.pixels.begin() + sourceOffset,
			static_cast<size_t>(width) * 4,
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
	target = source;
	for(size_t offset = 0; offset < target.pixels.size(); offset += 4)
	{
		target.pixels[offset + 3] = static_cast<unsigned char>(
			static_cast<uint32_t>(source.pixels[offset + 3])
			* mask.pixels[offset + 3] / 255u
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
	std::string & error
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
	target = background;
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
				foreground.pixels[foregroundOffset + 3] / 255.0;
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

namespace
{
void dilateMask(
	std::vector<unsigned char> & mask,
	uint32_t width,
	uint32_t height
)
{
	std::vector<unsigned char> result = mask;
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(mask[index] == 0)
				continue;
			const uint32_t left = x > 0 ? x - 1 : x;
			const uint32_t right = x + 1 < width ? x + 1 : x;
			const uint32_t top = y > 0 ? y - 1 : y;
			const uint32_t bottom = y + 1 < height ? y + 1 : y;
			for(uint32_t sampleY = top; sampleY <= bottom; ++sampleY)
			{
				for(uint32_t sampleX = left; sampleX <= right; ++sampleX)
					result[static_cast<size_t>(sampleY) * width + sampleX] = 255;
			}
		}
	}
	mask = std::move(result);
}
}

bool antialiasCutoutEdges(
	DecodedImage & image,
	int outputScale,
	std::string & error
)
{
	if(image.width == 0
		|| image.height == 0
		|| image.pixels.size() != static_cast<size_t>(image.width) * image.height * 4)
	{
		error = "Cutout antialiasing requires valid RGBA image data.";
		return false;
	}
	if(outputScale <= 1
		|| image.width % outputScale != 0
		|| image.height % outputScale != 0)
		return true;

	bool hasTransparency = false;
	for(size_t index = 3; index < image.pixels.size(); index += 4)
	{
		if(image.pixels[index] != 255)
		{
			hasTransparency = true;
			break;
		}
	}
	if(!hasTransparency)
		return true;

	const uint32_t width = image.width;
	const uint32_t height = image.height;
	const auto alphaAt = [&image, width](uint32_t x, uint32_t y)
	{
		return image.pixels[(static_cast<size_t>(y) * width + x) * 4 + 3];
	};

	std::vector<unsigned char> boundary(
		static_cast<size_t>(width) * height
	);
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			if(alphaAt(x, y) < 128)
				continue;
			if(x == 0
				|| x + 1 == width
				|| y == 0
				|| y + 1 == height
				|| alphaAt(x - 1, y) < 128
				|| alphaAt(x + 1, y) < 128
				|| alphaAt(x, y - 1) < 128
				|| alphaAt(x, y + 1) < 128)
			{
				boundary[static_cast<size_t>(y) * width + x] = 255;
			}
		}
	}
	dilateMask(boundary, width, height);

	const uint32_t sourceWidth = width / outputScale;
	const uint32_t sourceHeight = height / outputScale;
	std::vector<unsigned char> sampledAlpha(
		static_cast<size_t>(sourceWidth) * sourceHeight
	);
	for(uint32_t y = 0; y < sourceHeight; ++y)
	{
		const uint32_t sourceY = std::min(
			height - 1,
			y * outputScale + outputScale / 2
		);
		for(uint32_t x = 0; x < sourceWidth; ++x)
		{
			const uint32_t sourceX = std::min(
				width - 1,
				x * outputScale + outputScale / 2
			);
			sampledAlpha[static_cast<size_t>(y) * sourceWidth + x] =
				alphaAt(sourceX, sourceY);
		}
	}

	const auto sample = [&sampledAlpha, sourceWidth](uint32_t x, uint32_t y)
	{
		return static_cast<double>(
			sampledAlpha[static_cast<size_t>(y) * sourceWidth + x]
		);
	};

	std::vector<unsigned char> smooth = image.pixels;
	for(uint32_t y = 0; y < height; ++y)
	{
		const double sourceY =
			(y + 0.5) * sourceHeight / height - 0.5;
		int top = static_cast<int>(std::floor(sourceY));
		int bottom = top + 1;
		double vertical = sourceY - top;
		if(top < 0)
		{
			top = 0;
			bottom = 0;
			vertical = 0.0;
		}
		if(bottom >= static_cast<int>(sourceHeight))
		{
			top = static_cast<int>(sourceHeight) - 1;
			bottom = top;
			vertical = 0.0;
		}

		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t boundaryIndex = static_cast<size_t>(y) * width + x;
			if(boundary[boundaryIndex] == 0)
				continue;

			const double sourceX =
				(x + 0.5) * sourceWidth / width - 0.5;
			int left = static_cast<int>(std::floor(sourceX));
			int right = left + 1;
			double horizontal = sourceX - left;
			if(left < 0)
			{
				left = 0;
				right = 0;
				horizontal = 0.0;
			}
			if(right >= static_cast<int>(sourceWidth))
			{
				left = static_cast<int>(sourceWidth) - 1;
				right = left;
				horizontal = 0.0;
			}

			const auto topLeft = sample(left, top);
			const auto topRight = sample(right, top);
			const auto bottomLeft = sample(left, bottom);
			const auto bottomRight = sample(right, bottom);
			const double upper =
				topLeft * (1.0 - horizontal)
				+ topRight * horizontal;
			const double lower =
				bottomLeft * (1.0 - horizontal)
				+ bottomRight * horizontal;
			const double alpha = std::clamp(
				upper * (1.0 - vertical) + lower * vertical,
				0.0,
				255.0
			);
			smooth[boundaryIndex * 4 + 3] =
				static_cast<unsigned char>(alpha + 0.5);
		}
	}
	image.pixels = std::move(smooth);
	return true;
}

bool restoreDarkCutoutAlpha(
	DecodedImage & image,
	const DecodedImage & sourceMask,
	int outputScale,
	std::string & error
)
{
	if(image.width == 0
		|| image.height == 0
		|| image.pixels.size() != static_cast<size_t>(image.width) * image.height * 4)
	{
		error = "Dark cutout restoration requires valid RGBA image data.";
		return false;
	}
	if(sourceMask.width == 0
		|| sourceMask.height == 0
		|| sourceMask.pixels.size()
			!= static_cast<size_t>(sourceMask.width) * sourceMask.height * 4)
	{
		error = "Dark cutout restoration requires a valid source mask.";
		return false;
	}

	constexpr int darkLuminanceMax = 72;
	constexpr int darkChannelMax = 96;
	constexpr unsigned char minimumDarkAlpha = 192;
	const uint32_t width = image.width;
	const uint32_t height = image.height;
	std::vector<unsigned char> nearTransparency(
		static_cast<size_t>(width) * height
	);
	for(size_t index = 0; index < nearTransparency.size(); ++index)
	{
		if(image.pixels[index * 4 + 3] == 0)
			nearTransparency[index] = 255;
	}
	for(int pass = 0; pass < std::max(1, outputScale); ++pass)
		dilateMask(nearTransparency, width, height);

	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * width + x) * 4;
			const size_t index = static_cast<size_t>(y) * width + x;
			unsigned char * pixel = image.pixels.data() + offset;
			const unsigned char alpha = pixel[3];
			if(alpha == 0
				|| alpha >= minimumDarkAlpha
				|| nearTransparency[index] == 0)
				continue;

			const uint32_t sourceX = std::min(
				sourceMask.width - 1,
				static_cast<uint32_t>(
					static_cast<uint64_t>(x) * sourceMask.width / width
				)
			);
			const uint32_t sourceY = std::min(
				sourceMask.height - 1,
				static_cast<uint32_t>(
					static_cast<uint64_t>(y) * sourceMask.height / height
				)
			);
			const unsigned char * sourcePixel =
				sourceMask.pixels.data()
				+ (static_cast<size_t>(sourceY) * sourceMask.width + sourceX) * 4;
			const int sourceLuminance = (
				77 * sourcePixel[0] + 150 * sourcePixel[1] + 29 * sourcePixel[2]
			) >> 8;
			const int sourceMaximumChannel = std::max({
				sourcePixel[0],
				sourcePixel[1],
				sourcePixel[2],
			});
			if(sourcePixel[3] > 0
				&& sourceLuminance <= darkLuminanceMax
				&& sourceMaximumChannel <= darkChannelMax)
			{
				std::copy_n(sourcePixel, 3, pixel);
				pixel[3] = minimumDarkAlpha;
				continue;
			}

			const int luminance = (
				77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]
			) >> 8;
			const int maximumChannel = std::max({
				pixel[0],
				pixel[1],
				pixel[2],
			});
			if(luminance > darkLuminanceMax || maximumChannel > darkChannelMax)
				continue;

			pixel[3] = minimumDarkAlpha;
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
