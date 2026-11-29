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

#include "stb_image.h"
#include "stb_image_write.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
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
			image.pixels[index * 4 + 0] = color[0];
			image.pixels[index * 4 + 1] = color[1];
			image.pixels[index * 4 + 2] = color[2];
			image.pixels[index * 4 + 3] = 255;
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

bool decodeImage(const std::filesystem::path & path, DecodedImage & image, std::string & error)
{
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

	uint32_t pcxWidth = 0;
	uint32_t pcxHeight = 0;
	if(h3PcxBits(fileData, pcxWidth, pcxHeight) != 0 && decodeH3Pcx(fileData, image))
		return true;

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
		quantized[index + 0] = quantizeChannel(quantized[index + 0], quantizationBits);
		quantized[index + 1] = quantizeChannel(quantized[index + 1], quantizationBits);
		quantized[index + 2] = quantizeChannel(quantized[index + 2], quantizationBits);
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
