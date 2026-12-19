/*
 * DefCodec.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "DefCodec.h"

#include "RealEsrganProcess.h"

#include "../../core/composition/H3Palette.h"

#include <algorithm>
#include <fstream>
#include <limits>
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

uint16_t readUInt16LE(const unsigned char * data)
{
	return static_cast<uint16_t>(data[0])
		| (static_cast<uint16_t>(data[1]) << 8);
}

int32_t readInt32LE(const unsigned char * data)
{
	return static_cast<int32_t>(readUInt32LE(data));
}

bool hasBytes(const std::vector<unsigned char> & data, int64_t offset, int64_t count)
{
	return offset >= 0
		&& count >= 0
		&& offset <= static_cast<int64_t>(data.size())
		&& count <= static_cast<int64_t>(data.size()) - offset;
}

bool decodeFrame(
	const std::vector<unsigned char> & data,
	uint32_t frameOffset,
	const std::vector<unsigned char> & palette,
	DefFrame & result,
	std::string & error
)
{
	if(!hasBytes(data, frameOffset, 32))
	{
		error = "DEF frame header is truncated.";
		return false;
	}

	const unsigned char * frame = data.data() + frameOffset;
	const uint32_t format = readUInt32LE(frame + 4);
	uint32_t fullWidth = readUInt32LE(frame + 8);
	uint32_t fullHeight = readUInt32LE(frame + 12);
	uint32_t width = readUInt32LE(frame + 16);
	uint32_t height = readUInt32LE(frame + 20);
	int32_t leftMargin = readInt32LE(frame + 24);
	int32_t topMargin = readInt32LE(frame + 28);
	uint32_t pixelOffset = 32;

	if(format == 1 && width > fullWidth && height > fullHeight)
	{
		leftMargin = 0;
		topMargin = 0;
		width = fullWidth;
		height = fullHeight;
		pixelOffset = 16;
	}

	constexpr uint32_t maxDimension = 8192;
	constexpr uint64_t maxPixels = 16ull * 1024 * 1024;
	if(fullWidth == 0 || fullHeight == 0
		|| fullWidth > maxDimension || fullHeight > maxDimension
		|| width == 0 || height == 0
		|| width > maxDimension || height > maxDimension
		|| static_cast<uint64_t>(fullWidth) * fullHeight > maxPixels
		|| static_cast<uint64_t>(width) * height > maxPixels)
	{
		error = "DEF frame has invalid dimensions.";
		return false;
	}

	std::vector<unsigned char> indices(static_cast<size_t>(width) * height);
	const auto appendRun = [&indices, width](size_t row, size_t & position, unsigned char color, size_t length)
	{
		const size_t visible = std::min(
			length,
			static_cast<size_t>(width) - std::min(position, static_cast<size_t>(width))
		);
		std::fill_n(
			indices.begin() + static_cast<ptrdiff_t>(row * width + position),
			visible,
			color
		);
		position += length;
	};

	if(format == 0)
	{
		if(!hasBytes(
			data,
			static_cast<int64_t>(frameOffset) + pixelOffset,
			static_cast<int64_t>(width) * height))
		{
			error = "DEF raw pixel data is truncated.";
			return false;
		}
		std::copy_n(
			frame + pixelOffset,
			static_cast<size_t>(width) * height,
			indices.begin()
		);
	}
	else if(format == 1)
	{
		if(!hasBytes(
			data,
			static_cast<int64_t>(frameOffset) + pixelOffset,
			static_cast<int64_t>(height) * 4))
		{
			error = "DEF row table is truncated.";
			return false;
		}
		for(uint32_t y = 0; y < height; ++y)
		{
			size_t position = 0;
			const uint32_t rowOffset = readUInt32LE(frame + pixelOffset + y * 4);
			int64_t current = pixelOffset + rowOffset;
			while(position < width)
			{
				if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, 2))
				{
					error = "DEF row data is truncated.";
					return false;
				}
				const unsigned char type = frame[current++];
				const size_t length = static_cast<size_t>(frame[current++]) + 1;
				if(type == 0xff)
				{
					if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, length))
					{
						error = "DEF raw run is truncated.";
						return false;
					}
					const size_t visible = std::min(
						length,
						static_cast<size_t>(width) - position
					);
					std::copy_n(
						frame + current,
						visible,
						indices.begin() + static_cast<ptrdiff_t>(y * width + position)
					);
					position += length;
					current += length;
				}
				else
				{
					appendRun(y, position, type, length);
				}
			}
		}
	}
	else if(format == 2)
	{
		if(!hasBytes(data, static_cast<int64_t>(frameOffset) + pixelOffset, 2))
		{
			error = "DEF RLE offset is truncated.";
			return false;
		}
		int64_t current =
			static_cast<int64_t>(pixelOffset)
			+ readUInt16LE(frame + pixelOffset);
		for(uint32_t y = 0; y < height; ++y)
		{
			size_t position = 0;
			while(position < width)
			{
				if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, 1))
				{
					error = "DEF RLE data is truncated.";
					return false;
				}
				const unsigned char segment = frame[current++];
				const unsigned char code = segment / 32;
				const size_t length = (segment & 31) + 1;
				if(code == 7)
				{
					if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, length))
					{
						error = "DEF raw RLE data is truncated.";
						return false;
					}
					const size_t visible = std::min(
						length,
						static_cast<size_t>(width) - position
					);
					std::copy_n(
						frame + current,
						visible,
						indices.begin() + static_cast<ptrdiff_t>(y * width + position)
					);
					position += length;
					current += length;
				}
				else
				{
					appendRun(y, position, code, length);
				}
			}
		}
	}
	else if(format == 3)
	{
		const uint32_t rowTableWidth = width / 32;
		if(rowTableWidth == 0)
		{
			error = "DEF format 3 frame is narrower than 32 pixels.";
			return false;
		}
		for(uint32_t y = 0; y < height; ++y)
		{
			const int64_t tableOffset =
				static_cast<int64_t>(pixelOffset)
				+ static_cast<int64_t>(y) * rowTableWidth * 2;
			if(!hasBytes(data, static_cast<int64_t>(frameOffset) + tableOffset, 2))
			{
				error = "DEF row table is truncated.";
				return false;
			}
			int64_t current =
				static_cast<int64_t>(pixelOffset)
				+ readUInt16LE(frame + tableOffset);
			size_t position = 0;
			while(position < width)
			{
				if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, 1))
				{
					error = "DEF RLE data is truncated.";
					return false;
				}
				const unsigned char segment = frame[current++];
				const unsigned char code = segment / 32;
				const size_t length = (segment & 31) + 1;
				if(code == 7)
				{
					if(!hasBytes(data, static_cast<int64_t>(frameOffset) + current, length))
					{
						error = "DEF raw RLE data is truncated.";
						return false;
					}
					const size_t visible = std::min(
						length,
						static_cast<size_t>(width) - position
					);
					std::copy_n(
						frame + current,
						visible,
						indices.begin() + static_cast<ptrdiff_t>(y * width + position)
					);
					position += length;
					current += length;
				}
				else
				{
					appendRun(y, position, code, length);
				}
			}
		}
	}
	else
	{
		error = "DEF frame uses an unsupported format.";
		return false;
	}

	result.width = fullWidth;
	result.height = fullHeight;
	result.pixels.assign(static_cast<size_t>(fullWidth) * fullHeight * 4, 0);
	result.paletteIndices.assign(static_cast<size_t>(fullWidth) * fullHeight, 0);
	for(uint32_t y = 0; y < height; ++y)
	{
		const int64_t targetY = static_cast<int64_t>(topMargin) + y;
		if(targetY < 0 || targetY >= fullHeight)
			continue;
		for(uint32_t x = 0; x < width; ++x)
		{
			const int64_t targetX = static_cast<int64_t>(leftMargin) + x;
			if(targetX < 0 || targetX >= fullWidth)
				continue;
			const unsigned char index = indices[static_cast<size_t>(y) * width + x];
			result.paletteIndices[
				static_cast<size_t>(targetY) * fullWidth + targetX
			] = index;
			unsigned char * pixel =
				result.pixels.data()
				+ (static_cast<size_t>(targetY) * fullWidth + targetX) * 4;
			const H3Palette::Color converted = H3Palette::convert(
				index,
				{
					palette[static_cast<size_t>(index) * 3 + 0],
					palette[static_cast<size_t>(index) * 3 + 1],
					palette[static_cast<size_t>(index) * 3 + 2],
					255,
				}
			);
			pixel[0] = converted.r;
			pixel[1] = converted.g;
			pixel[2] = converted.b;
			pixel[3] = converted.a;
		}
	}
	return true;
}
}

bool decodeDefFile(
	const std::filesystem::path & path,
	DefAnimation & animation,
	std::string & error
)
{
	std::ifstream input(path, std::ios::binary);
	if(!input)
	{
		error = "Failed to open DEF file.";
		return false;
	}
	input.seekg(0, std::ios::end);
	const std::streamoff size = input.tellg();
	input.seekg(0, std::ios::beg);
	if(size <= 0)
	{
		error = "DEF file is empty.";
		return false;
	}
	std::vector<unsigned char> data(static_cast<size_t>(size));
	input.read(reinterpret_cast<char *>(data.data()), size);
	if(!input)
	{
		error = "Failed to read DEF file.";
		return false;
	}
	return decodeDefFromMemory(data, animation, error);
}

bool decodeDefFromMemory(
	const std::vector<unsigned char> & data,
	DefAnimation & animation,
	std::string & error
)
{
	if(data.size() < 16 + 256 * 3)
	{
		error = "DEF header is truncated.";
		return false;
	}
	animation.defType = readUInt32LE(data.data());
	const uint32_t totalBlocks = readUInt32LE(data.data() + 12);
	const std::vector<unsigned char> palette(
		data.begin() + 16,
		data.begin() + 16 + 256 * 3
	);
	int64_t position = 16 + 256 * 3;
	for(uint32_t block = 0; block < totalBlocks; ++block)
	{
		if(!hasBytes(data, position, 20))
		{
			error = "DEF group header is truncated.";
			return false;
		}

		const size_t group = readUInt32LE(data.data() + position);
		const uint32_t entries = readUInt32LE(data.data() + position + 4);
		position += 16;
		const int64_t metadataBytes = static_cast<int64_t>(entries) * 13;
		const int64_t offsetBytes = static_cast<int64_t>(entries) * 4;
		if(!hasBytes(data, position, metadataBytes)
			|| !hasBytes(data, position + metadataBytes, offsetBytes))
		{
			error = "DEF group data is truncated.";
			return false;
		}
		position += metadataBytes;

		std::vector<DefFrame> & frames = animation.groups[group];
		for(uint32_t frameIndex = 0; frameIndex < entries; ++frameIndex)
		{
			const uint32_t frameOffset =
				readUInt32LE(data.data() + position + frameIndex * 4);
			DefFrame frame;
			std::string frameError;
			if(decodeFrame(data, frameOffset, palette, frame, frameError))
				frames.push_back(std::move(frame));
		}
		if(frames.empty())
			animation.groups.erase(group);
		position += offsetBytes;
	}

	if(animation.groups.empty())
	{
		error = "DEF contains no decodable frames.";
		return false;
	}
	return true;
}
}
