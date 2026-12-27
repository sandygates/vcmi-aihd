/*
 * CoreGeneratorTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ImageCodec.h"
#include "ControlProtocol.h"
#include "DefAnimationClassifier.h"
#include "DefCodec.h"
#include "GenerationWorkerClient.h"
#include "ImageMemoryCache.h"
#include "LodArchive.h"
#include "Manifest.h"
#include "ManifestCodec.h"
#include "ManifestRunner.h"
#include "MappingProcessor.h"
#include "MvpStages.h"
#include "PathUtils.h"
#include "RealEsrganBackend.h"
#include "SpecializedMapping.h"
#include "SystemMetrics.h"
#include "TerrainTileUpscaler.h"
#include "WorkerProtocol.h"
#include "ZipWriter.h"

#include "../../common/TerrainTileResources.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>

namespace
{
class TestFailure final : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

void check(bool condition, const char * expression, int line)
{
	if(!condition)
		throw TestFailure(std::to_string(line) + ": check failed: " + expression);
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void writeBytes(const std::filesystem::path & path, const std::vector<unsigned char> & bytes)
{
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	output.write(
		reinterpret_cast<const char *>(bytes.data()),
		static_cast<std::streamsize>(bytes.size())
	);
}

std::vector<unsigned char> readBytes(const std::filesystem::path & path)
{
	std::ifstream input(path, std::ios::binary);
	return {
		std::istreambuf_iterator<char>(input),
		std::istreambuf_iterator<char>()
	};
}

void writeRgbaPng(
	const std::filesystem::path & path,
	uint32_t width,
	uint32_t height,
	const std::vector<unsigned char> & pixels
)
{
	std::string error;
	CHECK(HighResMvp::writePngFile(
		path,
		pixels,
		width,
		height,
		8,
		error
	));
}

void appendPngChunk(
	std::vector<unsigned char> & bytes,
	std::string_view type,
	const std::vector<unsigned char> & data
)
{
	const auto writeBigEndian = [&bytes](uint32_t value)
	{
		bytes.push_back(static_cast<unsigned char>(value >> 24));
		bytes.push_back(static_cast<unsigned char>(value >> 16));
		bytes.push_back(static_cast<unsigned char>(value >> 8));
		bytes.push_back(static_cast<unsigned char>(value));
	};
	writeBigEndian(static_cast<uint32_t>(data.size()));
	const size_t typeOffset = bytes.size();
	bytes.insert(bytes.end(), type.begin(), type.end());
	bytes.insert(bytes.end(), data.begin(), data.end());
	const uLong checksum = crc32(
		0,
		bytes.data() + typeOffset,
		static_cast<uInt>(4 + data.size())
	);
	writeBigEndian(static_cast<uint32_t>(checksum));
}

std::vector<unsigned char> makePalettePng()
{
	std::vector<unsigned char> bytes = {137, 80, 78, 71, 13, 10, 26, 10};
	std::vector<unsigned char> header;
	const auto writeBigEndian = [&header](uint32_t value)
	{
		header.push_back(static_cast<unsigned char>(value >> 24));
		header.push_back(static_cast<unsigned char>(value >> 16));
		header.push_back(static_cast<unsigned char>(value >> 8));
		header.push_back(static_cast<unsigned char>(value));
	};
	writeBigEndian(2);
	writeBigEndian(1);
	header.insert(header.end(), {8, 3, 0, 0, 0});
	appendPngChunk(bytes, "IHDR", header);
	appendPngChunk(bytes, "PLTE", {
		0, 255, 255,
		255, 128, 0,
	});

	const std::vector<unsigned char> scanline = {0, 0, 1};
	uLongf compressedSize = compressBound(scanline.size());
	std::vector<unsigned char> compressed(compressedSize);
	CHECK(compress2(
		compressed.data(),
		&compressedSize,
		scanline.data(),
		static_cast<uLong>(scanline.size()),
		Z_BEST_COMPRESSION
	) == Z_OK);
	compressed.resize(compressedSize);
	appendPngChunk(bytes, "IDAT", compressed);
	appendPngChunk(bytes, "IEND", {});
	return bytes;
}

std::vector<unsigned char> makePcx()
{
	std::vector<unsigned char> bytes(24);
	const uint32_t fileSize = 12;
	const uint32_t width = 2;
	const uint32_t height = 2;
	for(size_t index = 0; index < 4; ++index)
	{
		bytes[index] = static_cast<unsigned char>(fileSize >> (index * 8));
		bytes[4 + index] = static_cast<unsigned char>(width >> (index * 8));
		bytes[8 + index] = static_cast<unsigned char>(height >> (index * 8));
	}

	const unsigned char colors[12] = {
		0, 0, 255,
		0, 255, 0,
		255, 0, 0,
		0, 255, 255,
	};
	for(size_t index = 0; index < sizeof(colors); ++index)
		bytes[12 + index] = colors[index];
	return bytes;
}

std::vector<unsigned char> makeIndexedH3Pcx()
{
	constexpr uint32_t width = 2;
	constexpr uint32_t height = 2;
	constexpr size_t pixelCount = width * height;
	constexpr size_t paletteOffset = 12 + pixelCount;

	std::vector<unsigned char> bytes(paletteOffset + 256 * 3, 0);
	const uint32_t fileSize = pixelCount;
	for(size_t index = 0; index < 4; ++index)
	{
		bytes[index] = static_cast<unsigned char>(fileSize >> (index * 8));
		bytes[4 + index] = static_cast<unsigned char>(width >> (index * 8));
		bytes[8 + index] = static_cast<unsigned char>(height >> (index * 8));
	}

	bytes[12] = 0;
	bytes[13] = 1;
	bytes[14] = 4;
	bytes[15] = 8;
	const unsigned char colors[4][3] = {
		{0, 255, 255},
		{255, 150, 255},
		{255, 0, 255},
		{255, 0, 0},
	};
	const size_t paletteIndexes[4] = {0, 1, 4, 8};
	for(size_t index = 0; index < 4; ++index)
	{
		const size_t offset = paletteOffset + paletteIndexes[index] * 3;
		bytes[offset + 0] = colors[index][0];
		bytes[offset + 1] = colors[index][1];
		bytes[offset + 2] = colors[index][2];
	}
	return bytes;
}

std::vector<unsigned char> makeDef(size_t frameCount = 1)
{
	const size_t groupOffset = 16 + 256 * 3;
	const size_t frameOffset =
		groupOffset + 16 + 13 * frameCount + 4 * frameCount;
	std::vector<unsigned char> bytes(frameOffset + 36 * frameCount);
	bytes[12] = 1;

	const unsigned char palette[4][3] = {
		{0, 0, 0},
		{255, 0, 0},
		{0, 255, 0},
		{0, 0, 255},
	};
	for(size_t index = 0; index < 4; ++index)
	{
		bytes[16 + index * 3 + 0] = palette[index][0];
		bytes[16 + index * 3 + 1] = palette[index][1];
		bytes[16 + index * 3 + 2] = palette[index][2];
	}

	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] = static_cast<unsigned char>(value >> (index * 8));
	};
	write32(groupOffset, 0);
	write32(groupOffset + 4, static_cast<uint32_t>(frameCount));
	for(size_t frame = 0; frame < frameCount; ++frame)
	{
		const size_t currentFrame = frameOffset + frame * 36;
		write32(
			groupOffset + 16 + 13 * frameCount + frame * 4,
			static_cast<uint32_t>(currentFrame)
		);
		write32(currentFrame + 8, 2);
		write32(currentFrame + 12, 2);
		write32(currentFrame + 16, 2);
		write32(currentFrame + 20, 2);
		bytes[currentFrame + 32] = 0;
		bytes[currentFrame + 33] = 1;
		bytes[currentFrame + 34] = 2;
		bytes[currentFrame + 35] = 3;
	}
	return bytes;
}

struct TestDefFrame
{
	uint32_t width = 0;
	uint32_t height = 0;
	std::vector<unsigned char> pixels;
};

struct TestDefGroup
{
	uint32_t index = 0;
	std::vector<TestDefFrame> frames;
};

std::vector<unsigned char> makeDefGroups(const std::vector<TestDefGroup> & groups)
{
	const size_t groupOffset = 16 + 256 * 3;
	size_t totalFrames = 0;
	for(const TestDefGroup & group : groups)
		totalFrames += group.frames.size();

	std::vector<size_t> frameOffsets;
	frameOffsets.reserve(totalFrames);
	size_t cursor = groupOffset;
	for(const TestDefGroup & group : groups)
	{
		cursor += 16 + group.frames.size() * 17;
		for(const TestDefFrame & frame : group.frames)
		{
			frameOffsets.push_back(cursor);
			cursor += 32 + frame.pixels.size();
		}
	}

	std::vector<unsigned char> bytes(cursor, 0);
	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] =
				static_cast<unsigned char>(value >> (index * 8));
	};
	write32(0, static_cast<uint32_t>(bytes.size()));
	write32(12, static_cast<uint32_t>(groups.size()));

	const unsigned char palette[8][3] = {
		{255, 0, 0},
		{0, 255, 0},
		{0, 0, 255},
		{255, 255, 0},
		{255, 0, 255},
		{0, 255, 255},
		{255, 255, 255},
		{64, 64, 64},
	};
	for(size_t index = 0; index < 8; ++index)
	{
		std::copy_n(
			palette[index],
			3,
			bytes.begin() + static_cast<ptrdiff_t>(16 + (index + 8) * 3)
		);
	}

	size_t groupCursor = groupOffset;
	size_t frameCursor = 0;
	for(const TestDefGroup & group : groups)
	{
		write32(groupCursor, group.index);
		write32(
			groupCursor + 4,
			static_cast<uint32_t>(group.frames.size())
		);
		const size_t offsetsOffset =
			groupCursor + 16 + group.frames.size() * 13;
		for(size_t index = 0; index < group.frames.size(); ++index)
		{
			write32(
				offsetsOffset + index * 4,
				static_cast<uint32_t>(frameOffsets[frameCursor + index])
			);
			const TestDefFrame & frame = group.frames[index];
			const size_t offset = frameOffsets[frameCursor + index];
			write32(offset + 4, 0);
			write32(offset + 8, frame.width);
			write32(offset + 12, frame.height);
			write32(offset + 16, frame.width);
			write32(offset + 20, frame.height);
			std::copy(
				frame.pixels.begin(),
				frame.pixels.end(),
				bytes.begin() + static_cast<ptrdiff_t>(offset + 32)
			);
		}
		frameCursor += group.frames.size();
		groupCursor = offsetsOffset + group.frames.size() * 4;
	}
	return bytes;
}

TestDefFrame makeSolidTestDefFrame(
	uint32_t width,
	uint32_t height,
	unsigned char colorIndex
)
{
	return {
		width,
		height,
		std::vector<unsigned char>(
			static_cast<size_t>(width) * height,
			colorIndex
		),
	};
}

TestDefFrame makeMovingSquareTestDefFrame(
	unsigned char colorIndex,
	uint32_t xOffset
)
{
	constexpr uint32_t width = 24;
	constexpr uint32_t height = 24;
	TestDefFrame result{
		width,
		height,
		std::vector<unsigned char>(width * height, 0),
	};
	for(uint32_t y = 7; y < 15; ++y)
	{
		for(uint32_t x = 0; x < 8; ++x)
		{
			result.pixels[y * width + 3 + xOffset + x] =
				colorIndex;
		}
	}
	return result;
}

std::vector<unsigned char> makeLod(const std::string & name, const std::vector<unsigned char> & payload)
{
	const size_t tableOffset = 0x5c;
	const size_t dataOffset = tableOffset + 32;
	std::vector<unsigned char> bytes(dataOffset + payload.size());
	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] = static_cast<unsigned char>(value >> (index * 8));
	};
	write32(8, 1);
	std::copy(name.begin(), name.end(), bytes.begin() + tableOffset);
	write32(tableOffset + 16, static_cast<uint32_t>(dataOffset));
	write32(tableOffset + 20, static_cast<uint32_t>(payload.size()));
	write32(tableOffset + 28, 0);
	std::copy(payload.begin(), payload.end(), bytes.begin() + dataOffset);
	return bytes;
}

std::vector<unsigned char> makeCompressedLod(
	const std::string & name,
	const std::vector<unsigned char> & payload
)
{
	const uLong sourceSize = static_cast<uLong>(payload.size());
	uLongf compressedSize = compressBound(sourceSize);
	std::vector<unsigned char> compressed(compressedSize);
	CHECK(compress2(
		compressed.data(),
		&compressedSize,
		payload.data(),
		sourceSize,
		Z_BEST_COMPRESSION
	) == Z_OK);
	compressed.resize(compressedSize);

	const size_t tableOffset = 0x5c;
	const size_t dataOffset = tableOffset + 32;
	std::vector<unsigned char> bytes(dataOffset + compressed.size());
	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] = static_cast<unsigned char>(value >> (index * 8));
	};
	write32(8, 1);
	std::copy(name.begin(), name.end(), bytes.begin() + tableOffset);
	write32(tableOffset + 16, static_cast<uint32_t>(dataOffset));
	write32(tableOffset + 20, static_cast<uint32_t>(payload.size()));
	write32(tableOffset + 28, static_cast<uint32_t>(compressed.size()));
	std::copy(compressed.begin(), compressed.end(), bytes.begin() + dataOffset);
	return bytes;
}

void expectInvalidManifest(const std::string & json, const std::filesystem::path & path)
{
	bool failed = false;
	try
	{
		(void)HighResMvp::parseManifest(json, path);
	}
	catch(const std::invalid_argument &)
	{
		failed = true;
	}
	CHECK(failed);
}

void testPcxDecode(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.pcx";
	writeBytes(path, makePcx());

	HighResMvp::DecodedImage image;
	std::string error;
	CHECK(HighResMvp::decodeImage(path, image, error));
	CHECK(image.width == 2);
	CHECK(image.height == 2);
	CHECK(image.quantizationBits == 7);
	CHECK(image.pixels.size() == 16);
	CHECK(image.pixels[0] == 255);
	CHECK(image.pixels[1] == 0);
	CHECK(image.pixels[2] == 0);

	HighResMvp::DecodedImage memoryImage;
	CHECK(HighResMvp::decodeImageFromMemory(
		makePcx(),
		memoryImage,
		error
	));
	CHECK(memoryImage.width == 2);
	CHECK(memoryImage.height == 2);
	CHECK(memoryImage.pixels == image.pixels);

	const std::filesystem::path indexedPath = directory / "indexed-h3.pcx";
	writeBytes(indexedPath, makeIndexedH3Pcx());
	HighResMvp::DecodedImage indexedImage;
	CHECK(HighResMvp::decodeImage(indexedPath, indexedImage, error));
	CHECK(indexedImage.quantizationBits == 5);
	CHECK(indexedImage.pixels[0] == 0);
	CHECK(indexedImage.pixels[1] == 0);
	CHECK(indexedImage.pixels[2] == 0);
	CHECK(indexedImage.pixels[3] == 0);
	CHECK(indexedImage.pixels[7] == 64);
	CHECK(indexedImage.pixels[11] == 128);
	CHECK(indexedImage.pixels[12] == 255);
	CHECK(indexedImage.pixels[13] == 0);
	CHECK(indexedImage.pixels[14] == 0);
	CHECK(indexedImage.pixels[15] == 255);

	const std::filesystem::path palettePngPath = directory / "h3-color-key.png";
	writeBytes(palettePngPath, makePalettePng());
	HighResMvp::DecodedImage palettePngImage;
	CHECK(HighResMvp::decodeImage(palettePngPath, palettePngImage, error));
	CHECK(palettePngImage.width == 2);
	CHECK(palettePngImage.height == 1);
	CHECK(palettePngImage.pixels[0] == 0);
	CHECK(palettePngImage.pixels[1] == 0);
	CHECK(palettePngImage.pixels[2] == 0);
	CHECK(palettePngImage.pixels[3] == 0);
	CHECK(palettePngImage.pixels[4] == 255);
	CHECK(palettePngImage.pixels[5] == 128);
	CHECK(palettePngImage.pixels[6] == 0);
	CHECK(palettePngImage.pixels[7] == 255);

	const std::filesystem::path rgbaPngPath = directory / "explicit-alpha.png";
	writeRgbaPng(rgbaPngPath, 1, 1, {0, 255, 255, 255});
	HighResMvp::DecodedImage rgbaPngImage;
	CHECK(HighResMvp::decodeImage(rgbaPngPath, rgbaPngImage, error));
	CHECK(rgbaPngImage.pixels[0] == 0);
	CHECK(rgbaPngImage.pixels[1] == 255);
	CHECK(rgbaPngImage.pixels[2] == 255);
	CHECK(rgbaPngImage.pixels[3] == 255);
}

void testAreaResize()
{
	HighResMvp::DecodedImage source;
	source.width = 4;
	source.height = 4;
	source.quantizationBits = 8;
	source.pixels.assign(4 * 4 * 4, 80);
	for(size_t index = 3; index < source.pixels.size(); index += 4)
		source.pixels[index] = 255;
	for(size_t pixel = 0; pixel < 8; ++pixel)
	{
		source.pixels[pixel * 4 + 0] = 0;
		source.pixels[pixel * 4 + 1] = 0;
		source.pixels[pixel * 4 + 2] = 0;
	}

	HighResMvp::DecodedImage target;
	std::string error;
	CHECK(HighResMvp::resizeArea(source, 2, 2, target, error));
	CHECK(target.width == 2);
	CHECK(target.height == 2);
	CHECK(target.pixels.size() == 16);
	CHECK(target.pixels[0] == 0);
	CHECK(target.pixels[8] == 80);
}

void testImageOperations()
{
	HighResMvp::DecodedImage source;
	source.width = 2;
	source.height = 1;
	source.quantizationBits = 8;
	source.pixels = {
		255, 0, 0, 255,
		0, 255, 0, 255,
	};

	HighResMvp::DecodedImage flipped;
	std::string error;
	CHECK(HighResMvp::flipImage(source, true, false, flipped, error));
	CHECK(flipped.pixels.at(0) == 0);
	CHECK(flipped.pixels.at(1) == 255);
	CHECK(flipped.pixels.at(4) == 255);
	CHECK(flipped.pixels.at(5) == 0);

	HighResMvp::DecodedImage cropped;
	CHECK(HighResMvp::cropImage(source, 1, 0, 1, 1, cropped, error));
	CHECK(cropped.width == 1);
	CHECK(cropped.height == 1);
	CHECK(cropped.pixels.at(1) == 255);

	HighResMvp::DecodedImage fitted;
	CHECK(HighResMvp::fitImage(source, 2, 4, "contain", fitted, error));
	CHECK(fitted.width == 2);
	CHECK(fitted.height == 4);
	CHECK(fitted.pixels.at(0 * 4 + 3) == 0);
	CHECK(fitted.pixels.at((1 * 2) * 4 + 3) == 255);

	HighResMvp::ManifestMapping scaledFitMapping;
	HighResMvp::ManifestMappingOperation scaledFit;
	scaledFit.type = "fit";
	scaledFit.fit = "contain";
	scaledFit.width = 1;
	scaledFit.height = 1;
	scaledFit.scaleWithOutput = true;
	scaledFitMapping.operations.push_back(scaledFit);
	HighResMvp::DecodedImage scaledFitResult;
	CHECK(HighResMvp::processMappingLayers(
		scaledFitMapping,
		{{"base", source}},
		scaledFitResult,
		error,
		2
	));
	CHECK(scaledFitResult.width == 2);
	CHECK(scaledFitResult.height == 2);

	HighResMvp::DecodedImage trimSource;
	trimSource.width = 3;
	trimSource.height = 3;
	trimSource.quantizationBits = 8;
	trimSource.pixels.assign(3 * 3 * 4, 0);
	const size_t trimCenter = (1 * 3 + 1) * 4;
	trimSource.pixels[trimCenter + 0] = 255;
	trimSource.pixels[trimCenter + 3] = 255;
	HighResMvp::DecodedImage trimmed;
	CHECK(HighResMvp::trimTransparent(trimSource, 16, trimmed, error));
	CHECK(trimmed.width == 1);
	CHECK(trimmed.height == 1);
	CHECK(trimmed.pixels.at(0) == 255);

	HighResMvp::DecodedImage contourSource;
	contourSource.width = 4;
	contourSource.height = 4;
	contourSource.quantizationBits = 8;
	contourSource.pixels.assign(4 * 4 * 4, 255);
	HighResMvp::ManifestMapping contourMapping;
	contourMapping.mode = "replace";
	contourMapping.scope = "resource";
	HighResMvp::ManifestMappingOperation contour;
	contour.type = "contour";
	contour.input = "foreground";
	contour.sourceWidth = 4;
	contour.sourceHeight = 4;
	contour.contours = {
		{
			true,
			{
				{0.0, 0.0},
				{4.0, 0.0},
				{4.0, 4.0},
				{0.0, 4.0},
			},
		},
		{
			false,
			{
				{1.0, 1.0},
				{3.0, 1.0},
				{3.0, 3.0},
				{1.0, 3.0},
			},
		},
	};
	contourMapping.operations.push_back(contour);
	HighResMvp::DecodedImage contoured;
	CHECK(HighResMvp::processMappingLayers(
		contourMapping,
		{{"foreground", contourSource}},
		contoured,
		error
	));
	CHECK(contoured.pixels.at(3) == 255);
	CHECK(contoured.pixels.at((2 * 4 + 2) * 4 + 3) == 0);

	HighResMvp::ManifestMapping nestedContourMapping = contourMapping;
	nestedContourMapping.operations.front().contours.at(1).include = true;
	CHECK(HighResMvp::processMappingLayers(
		nestedContourMapping,
		{{"foreground", contourSource}},
		contoured,
		error
	));
	CHECK(contoured.pixels.at(3) == 255);
	CHECK(contoured.pixels.at((2 * 4 + 2) * 4 + 3) == 0);

	HighResMvp::DecodedImage mask;
	mask.width = 2;
	mask.height = 1;
	mask.quantizationBits = 8;
	mask.pixels = {
		0, 0, 0, 0,
		0, 0, 0, 255,
	};
	HighResMvp::DecodedImage masked;
	CHECK(HighResMvp::applyAlphaMask(source, mask, masked, error));
	CHECK(masked.pixels.at(3) == 0);
	CHECK(masked.pixels.at(7) == 255);

	HighResMvp::DecodedImage grayscaleMask;
	grayscaleMask.width = 2;
	grayscaleMask.height = 1;
	grayscaleMask.quantizationBits = 8;
	grayscaleMask.pixels = {
		0, 0, 0, 255,
		255, 255, 255, 255,
	};
	CHECK(HighResMvp::applyAlphaMask(source, grayscaleMask, masked, error));
	CHECK(masked.pixels.at(3) == 0);
	CHECK(masked.pixels.at(7) == 255);

	HighResMvp::DecodedImage fittedMaskSource;
	fittedMaskSource.width = 4;
	fittedMaskSource.height = 1;
	fittedMaskSource.quantizationBits = 8;
	fittedMaskSource.pixels = {
		0, 0, 0, 255,
		0, 0, 0, 255,
		255, 255, 255, 255,
		255, 255, 255, 255,
	};
	HighResMvp::DecodedImage fittedSource;
	fittedSource.width = 4;
	fittedSource.height = 1;
	fittedSource.quantizationBits = 8;
	fittedSource.pixels.assign(4 * 4, 255);
	HighResMvp::ManifestMapping fittedMaskMapping;
	fittedMaskMapping.mode = "compose";
	HighResMvp::ManifestMappingOperation fitSource;
	fitSource.type = "fit";
	fitSource.input = "source";
	fitSource.fit = "contain";
	fitSource.width = 2;
	fitSource.height = 2;
	HighResMvp::ManifestMappingOperation fitMask;
	fitMask.type = "fit";
	fitMask.input = "mask";
	fitMask.fit = "contain";
	fitMask.width = 2;
	fitMask.height = 2;
	HighResMvp::ManifestMappingOperation applyMask;
	applyMask.type = "mask";
	applyMask.input = "source";
	applyMask.guide = "mask";
	fittedMaskMapping.operations = {fitSource, fitMask, applyMask};
	HighResMvp::DecodedImage fittedMasked;
	CHECK(HighResMvp::processMappingLayers(
		fittedMaskMapping,
		{
			{"source", fittedSource},
			{"mask", fittedMaskSource},
		},
		fittedMasked,
		error
	));
	CHECK(fittedMasked.pixels.at(3) == 0);
	CHECK(fittedMasked.pixels.at((0 * 2 + 1) * 4 + 3) == 255);
	CHECK(fittedMasked.pixels.at((1 * 2 + 0) * 4 + 3) == 0);

	HighResMvp::DecodedImage foreground;
	foreground.width = 1;
	foreground.height = 1;
	foreground.quantizationBits = 8;
	foreground.pixels = {255, 255, 255, 255};
	HighResMvp::DecodedImage background;
	background.width = 2;
	background.height = 1;
	background.quantizationBits = 8;
	background.pixels = {
		0, 0, 255, 255,
		0, 0, 255, 255,
	};
	HighResMvp::DecodedImage composite;
	CHECK(HighResMvp::compositeImage(
		background,
		foreground,
		1,
		0,
		composite,
		error
	));
	CHECK(composite.pixels.at(0) == 0);
	CHECK(composite.pixels.at(4) == 255);
	CHECK(composite.pixels.at(5) == 255);
	CHECK(composite.pixels.at(6) == 255);

	HighResMvp::DecodedImage anchoredBackground;
	anchoredBackground.width = 3;
	anchoredBackground.height = 4;
	anchoredBackground.quantizationBits = 8;
	anchoredBackground.pixels.assign(3 * 4 * 4, 0);
	for(size_t offset = 0; offset < anchoredBackground.pixels.size(); offset += 4)
		anchoredBackground.pixels[offset + 3] = 255;

	HighResMvp::DecodedImage anchoredForeground;
	anchoredForeground.width = 1;
	anchoredForeground.height = 2;
	anchoredForeground.quantizationBits = 8;
	anchoredForeground.pixels.assign(1 * 2 * 4, 0);
	for(size_t offset = 0; offset < anchoredForeground.pixels.size(); offset += 4)
	{
		anchoredForeground.pixels[offset + 0] = 255;
		anchoredForeground.pixels[offset + 3] = 255;
	}

	HighResMvp::ManifestMapping anchoredMapping;
	anchoredMapping.mode = "compose";
	anchoredMapping.scope = "resource";
	HighResMvp::ManifestMappingOperation anchor;
	anchor.type = "composite";
	anchor.input = "foreground";
	anchor.guide = "background";
	anchor.anchor = "bottom-center";
	anchoredMapping.operations.push_back(anchor);
	HighResMvp::DecodedImage anchored;
	CHECK(HighResMvp::processMappingLayers(
		anchoredMapping,
		{
			{"background", anchoredBackground},
			{"foreground", anchoredForeground},
		},
		anchored,
		error
	));
	const size_t anchorBottomLeft = (2 * 3 + 1) * 4;
	CHECK(anchored.pixels.at(anchorBottomLeft + 0) == 255);
	CHECK(anchored.pixels.at(anchorBottomLeft + 1) == 0);

	HighResMvp::DecodedImage canvas;
	CHECK(HighResMvp::placeOnCanvas(source, 3, 3, 1, 1, canvas, error));
	CHECK(canvas.width == 3);
	CHECK(canvas.height == 3);
	CHECK(canvas.pixels.at((1 * 3 + 1) * 4 + 0) == 255);

	// Straight black border detection and compositing via keep-black-border operation.
	HighResMvp::DecodedImage borderGuide;
	borderGuide.width = 12;
	borderGuide.height = 8;
	borderGuide.quantizationBits = 8;
	borderGuide.pixels.resize(12 * 8 * 4);
	for(uint32_t y = 0; y < borderGuide.height; ++y)
	{
		for(uint32_t x = 0; x < borderGuide.width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * borderGuide.width + x) * 4;
			const bool isBorder =
				y == 0 || y == borderGuide.height - 1 || x == 0 || x >= borderGuide.width - 2;
			borderGuide.pixels[offset + 0] = isBorder ? 4 : 200;
			borderGuide.pixels[offset + 1] = isBorder ? 4 : 150;
			borderGuide.pixels[offset + 2] = isBorder ? 4 : 100;
			borderGuide.pixels[offset + 3] = 255;
		}
	}
	const HighResMvp::DetectedBlackBorder detected =
		HighResMvp::detectStraightBlackBorder(borderGuide);
	CHECK(detected.hasBorder());
	CHECK(detected.top == 1);
	CHECK(detected.bottom == 1);
	CHECK(detected.left == 1);
	CHECK(detected.right == 2);

	HighResMvp::DecodedImage borderSource;
	borderSource.width = 48;
	borderSource.height = 32;
	borderSource.quantizationBits = 8;
	borderSource.pixels.resize(48 * 32 * 4);
	for(size_t offset = 0; offset < borderSource.pixels.size(); offset += 4)
	{
		borderSource.pixels[offset + 0] = 210;
		borderSource.pixels[offset + 1] = 130;
		borderSource.pixels[offset + 2] = 60;
		borderSource.pixels[offset + 3] = 255;
	}
	HighResMvp::ManifestMapping borderMapping;
	borderMapping.mode = "compose";
	borderMapping.scope = "resource";
	HighResMvp::ManifestMappingOperation borderOp;
	borderOp.type = "keep-black-border";
	borderOp.input = "source";
	borderOp.guide = "black-border-target";
	borderMapping.operations.push_back(borderOp);
	HighResMvp::DecodedImage bordered;
	CHECK(HighResMvp::processMappingLayers(
		borderMapping,
		{
			{"source", borderSource},
			{"black-border-target", borderGuide},
		},
		bordered,
		error,
		4
	));
	const auto borderedPixel = [&bordered](uint32_t x, uint32_t y)
	{
		return bordered.pixels.data() + (static_cast<size_t>(y) * bordered.width + x) * 4;
	};
	CHECK(borderedPixel(0, 0)[0] == 0);
	CHECK(borderedPixel(3, 3)[0] == 0);
	CHECK(borderedPixel(4, 4)[0] == 210);
	CHECK(borderedPixel(39, 16)[0] == 210);
	CHECK(borderedPixel(40, 16)[0] == 0);
	CHECK(borderedPixel(47, 31)[0] == 0);

	// Custom color mode fills detected border strips with the specified RGB color.
	HighResMvp::ManifestMapping colorBorderMapping = borderMapping;
	colorBorderMapping.operations.front().mode = "color";
	colorBorderMapping.operations.front().color = "#123456";
	HighResMvp::DecodedImage coloredBorder;
	CHECK(HighResMvp::processMappingLayers(
		colorBorderMapping,
		{
			{"source", borderSource},
			{"black-border-target", borderGuide},
		},
		coloredBorder,
		error,
		4
	));
	const auto coloredPixel = [&coloredBorder](uint32_t x, uint32_t y)
	{
		return coloredBorder.pixels.data() + (static_cast<size_t>(y) * coloredBorder.width + x) * 4;
	};
	CHECK(coloredPixel(0, 0)[0] == 0x12);
	CHECK(coloredPixel(0, 0)[1] == 0x34);
	CHECK(coloredPixel(0, 0)[2] == 0x56);
	CHECK(coloredPixel(4, 4)[0] == 210);
	CHECK(coloredPixel(47, 31)[0] == 0x12);

	// Original mode copies the original near-black border pixels from guide.
	HighResMvp::DecodedImage tintedBorderGuide = borderGuide;
	for(uint32_t y = 0; y < tintedBorderGuide.height; ++y)
	{
		for(uint32_t x = 0; x < tintedBorderGuide.width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * tintedBorderGuide.width + x) * 4;
			if(tintedBorderGuide.pixels[offset + 0] <= 24)
			{
				tintedBorderGuide.pixels[offset + 0] = 14;
				tintedBorderGuide.pixels[offset + 1] = 10;
				tintedBorderGuide.pixels[offset + 2] = 6;
			}
		}
	}
	HighResMvp::ManifestMapping origBorderMapping = borderMapping;
	origBorderMapping.operations.front().mode = "original";
	HighResMvp::DecodedImage origBordered;
	CHECK(HighResMvp::processMappingLayers(
		origBorderMapping,
		{
			{"source", borderSource},
			{"black-border-target", tintedBorderGuide},
		},
		origBordered,
		error,
		4
	));
	const auto origBorderPixel = [&origBordered](uint32_t x, uint32_t y)
	{
		return origBordered.pixels.data() + (static_cast<size_t>(y) * origBordered.width + x) * 4;
	};
	CHECK(origBorderPixel(0, 0)[0] == 14);
	CHECK(origBorderPixel(0, 0)[1] == 10);
	CHECK(origBorderPixel(0, 0)[2] == 6);
	CHECK(origBorderPixel(4, 4)[0] == 210);
	CHECK(origBorderPixel(47, 31)[0] == 14);

	// Guide without black borders leaves output unchanged.
	HighResMvp::DecodedImage borderlessGuide = borderGuide;
	for(size_t offset = 0; offset < borderlessGuide.pixels.size(); offset += 4)
	{
		borderlessGuide.pixels[offset + 0] = 180;
		borderlessGuide.pixels[offset + 1] = 120;
		borderlessGuide.pixels[offset + 2] = 80;
		borderlessGuide.pixels[offset + 3] = 255;
	}
	CHECK(!HighResMvp::detectStraightBlackBorder(borderlessGuide).hasBorder());
	HighResMvp::DecodedImage unchanged;
	CHECK(HighResMvp::applyDetectedBlackBorder(
		borderSource,
		borderlessGuide,
		unchanged,
		error
	));
	CHECK(unchanged.pixels.at(0) == 210);
	CHECK(unchanged.pixels.at((31 * 48 + 47) * 4) == 210);
}

void testPngRoundTrip(const std::filesystem::path & directory)
{
	std::vector<unsigned char> pixels{
		255, 0, 0, 255,
		0, 255, 0, 255,
		0, 0, 255, 255,
		255, 255, 0, 0,
	};
	const std::filesystem::path path = directory / "roundtrip.png";
	std::string error;
	CHECK(HighResMvp::writePngFile(path, pixels, 2, 2, 5, error));

	HighResMvp::DecodedImage decoded;
	CHECK(HighResMvp::decodeImage(path, decoded, error));
	CHECK(decoded.width == 2);
	CHECK(decoded.height == 2);
	CHECK(decoded.pixels.size() == pixels.size());
	CHECK(decoded.pixels[12] == 0);
	CHECK(decoded.pixels[13] == 0);
	CHECK(decoded.pixels[14] == 0);
	CHECK(decoded.pixels[15] == 0);
}

void testHashing()
{
	HighResMvp::DecodedImage first;
	first.width = 2;
	first.height = 2;
	first.pixels.assign(16, 10);
	HighResMvp::DecodedImage second = first;
	CHECK(HighResMvp::hashImage(first) == HighResMvp::hashImage(second));
	second.pixels[0] = 20;
	CHECK(HighResMvp::hashImage(first) != HighResMvp::hashImage(second));
}

void testImageMemoryCache()
{
	HighResMvp::ImageMemoryCache cache(8);
	HighResMvp::DecodedImage image;
	image.width = 1;
	image.height = 1;
	image.quantizationBits = 8;
	image.pixels.assign(4, 255);
	cache.put("first", image);

	const auto cached = cache.get("first");
	CHECK(cached);
	CHECK(cached->pixels == image.pixels);

	cache.put("too-large", HighResMvp::DecodedImage{
		.width = 3,
		.height = 1,
		.quantizationBits = 8,
		.pixels = std::vector<unsigned char>(12, 128),
	});
	CHECK(!cache.get("too-large"));
}

class CountingRealEsrganBackend final : public HighResMvp::IRealEsrganBackend
{
public:
	std::string name() const override
	{
		return "counting";
	}

	HighResMvp::RealEsrganBackendStatus upscale(
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string &,
		HighResPipeline::CancellationToken &
	) override
	{
		++calls;
		output.width = source.width * 4;
		output.height = source.height * 4;
		output.quantizationBits = source.quantizationBits;
		output.pixels.assign(
			static_cast<size_t>(output.width) * output.height * 4,
			255
		);
		return HighResMvp::RealEsrganBackendStatus::COMPLETED;
	}

	int calls = 0;
};

class TerrainTestBackend final : public HighResMvp::IRealEsrganBackend
{
public:
	TerrainTestBackend(
		std::array<unsigned char, 3> color,
		int textureAmplitude = 0
	)
		: color(color)
		, textureAmplitude(textureAmplitude)
	{}

	std::string name() const override
	{
		return "terrain-test";
	}

	HighResMvp::RealEsrganBackendStatus upscale(
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string &,
		HighResPipeline::CancellationToken &
	) override
	{
		lastInput = source;
		++calls;
		output.width = source.width * 4;
		output.height = source.height * 4;
		output.quantizationBits = source.quantizationBits;
		output.pixels.resize(
			static_cast<size_t>(output.width) * output.height * 4
		);
		for(uint32_t y = 0; y < output.height; ++y)
		{
			for(uint32_t x = 0; x < output.width; ++x)
			{
				const int pattern = textureAmplitude == 0
					? 0
					: (((x / 2 + y / 2) & 1U) == 0
						? textureAmplitude
						: -textureAmplitude);
				const size_t offset =
					(static_cast<size_t>(y) * output.width + x) * 4;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					output.pixels[offset + channel] =
						static_cast<unsigned char>(std::clamp(
							static_cast<int>(color[channel]) + pattern,
							0,
							255
						));
				}
				output.pixels[offset + 3] = 255;
			}
		}
		return HighResMvp::RealEsrganBackendStatus::COMPLETED;
	}

	HighResMvp::DecodedImage lastInput;
	std::array<unsigned char, 3> color;
	int textureAmplitude = 0;
	int calls = 0;
};

class CutoutEdgeTestBackend final : public HighResMvp::IRealEsrganBackend
{
public:
	std::string name() const override
	{
		return "cutout-edge-test";
	}

	HighResMvp::RealEsrganBackendStatus upscale(
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string &,
		HighResPipeline::CancellationToken &
	) override
	{
		output.width = source.width * 4;
		output.height = source.height * 4;
		output.quantizationBits = source.quantizationBits;
		output.pixels.resize(
			static_cast<size_t>(output.width) * output.height * 4
		);
		for(uint32_t y = 0; y < output.height; ++y)
		{
			for(uint32_t x = 0; x < output.width; ++x)
			{
				const uint32_t sourceX = x / 4;
				const uint32_t sourceY = y / 4;
				const size_t sourceOffset =
					(static_cast<size_t>(sourceY) * source.width + sourceX) * 4;
				const bool opaque = source.pixels[sourceOffset + 3] >= 128;
				const uint32_t edgeDistance = (std::min)(
					(std::min)(sourceX - 4, 19 - sourceX),
					(std::min)(sourceY - 4, 19 - sourceY)
				);
				const bool darkRim =
					opaque && (edgeDistance == 2 || edgeDistance == 3);
				const size_t offset =
					(static_cast<size_t>(y) * output.width + x) * 4;
				for(size_t channel = 0; channel < 3; ++channel)
					output.pixels[offset + channel] = darkRim ? 35 : 220;
				output.pixels[offset + 3] = 255;
			}
		}
		return HighResMvp::RealEsrganBackendStatus::COMPLETED;
	}
};

void testRealEsrganMemoryCacheReuse()
{
	auto backend = std::make_shared<CountingRealEsrganBackend>();
	HighResMvp::MvpConfig config;
	config.model = L"test-model";
	config.cache = std::make_shared<HighResMvp::ImageMemoryCache>();
	config.realEsrganBackend = backend;
	HighResMvp::RealEsrganStage stage(config);

	auto sourceOwner = std::make_shared<std::vector<unsigned char>>();
	sourceOwner->assign(4, 200);
	auto source = std::make_shared<HighResPipeline::ImageBuffer>();
	source->extent = HighResPipeline::Extent{1, 1};
	source->stride = 4;
	source->format = HighResPipeline::PixelFormat::RGBA8;
	source->pixels = std::shared_ptr<const void>(
		sourceOwner,
		sourceOwner->data()
	);

	HighResPipeline::AssetPayload payload;
	payload.id = "cached";
	HighResPipeline::FrameData frame;
	frame.image = source;
	frame.sourceExtent = HighResPipeline::Extent{1, 1};
	frame.currentExtent = HighResPipeline::Extent{1, 1};
	payload.frames.push_back(std::move(frame));
	payload.attributes["contentHash"] = "same-content";

	HighResPipeline::CancellationToken cancellation;
	HighResPipeline::NullProgressSink progress;
	HighResPipeline::StageContext context{cancellation, progress};
	const auto first = stage.submit(payload, context).get();
	const auto second = stage.submit(payload, context).get();
	CHECK(first);
	CHECK(second);
	CHECK(backend->calls == 1);
}

void testTerrainTileUpscaler()
{
	HighResMvp::DecodedImage flat;
	flat.width = 32;
	flat.height = 32;
	flat.quantizationBits = 5;
	flat.pixels.resize(32 * 32 * 4);
	for(size_t offset = 0; offset < flat.pixels.size(); offset += 4)
	{
		flat.pixels[offset + 0] = 80;
		flat.pixels[offset + 1] = 160;
		flat.pixels[offset + 2] = 40;
		flat.pixels[offset + 3] = 255;
	}

	auto shiftedBackend = std::make_shared<TerrainTestBackend>(
		std::array<unsigned char, 3>{96, 176, 56}
	);
	HighResMvp::MvpConfig config;
	config.model = L"terrain-test";
	config.cache = std::make_shared<HighResMvp::ImageMemoryCache>();
	config.realEsrganBackend = shiftedBackend;
	config.terrainTile = true;
	HighResMvp::RealEsrganStage stage(config);

	auto sourceOwner = std::make_shared<std::vector<unsigned char>>(flat.pixels);
	auto source = std::make_shared<HighResPipeline::ImageBuffer>();
	source->extent = HighResPipeline::Extent{32, 32};
	source->stride = 32 * 4;
	source->format = HighResPipeline::PixelFormat::RGBA8;
	source->pixels = std::shared_ptr<const void>(
		sourceOwner,
		sourceOwner->data()
	);

	HighResPipeline::AssetPayload payload;
	payload.id = "terrain-flat";
	HighResPipeline::FrameData frame;
	frame.image = source;
	frame.sourceExtent = HighResPipeline::Extent{32, 32};
	frame.currentExtent = HighResPipeline::Extent{32, 32};
	payload.frames.push_back(std::move(frame));
	payload.attributes["contentHash"] = "terrain-flat";
	payload.targetScale = 3;

	HighResPipeline::CancellationToken cancellation;
	HighResPipeline::NullProgressSink progress;
	HighResPipeline::StageContext context{cancellation, progress};
	const auto result = stage.submit(std::move(payload), context).get();
	CHECK(result);
	CHECK(shiftedBackend->calls == 0);
	const auto & output = *result.value().frames.front().image;
	CHECK(output.extent.width == 96);
	CHECK(output.extent.height == 96);
	const auto * outputPixels =
		static_cast<const unsigned char *>(output.pixels.get());
	for(size_t offset = 0; offset < 96 * 96 * 4; offset += 4)
	{
		CHECK(outputPixels[offset + 0] == 80);
		CHECK(outputPixels[offset + 1] == 160);
		CHECK(outputPixels[offset + 2] == 40);
		CHECK(outputPixels[offset + 3] == 255);
	}

	HighResMvp::DecodedImage textured;
	textured.width = 16;
	textured.height = 16;
	textured.quantizationBits = 5;
	textured.pixels.resize(16 * 16 * 4);
	for(uint32_t y = 0; y < textured.height; ++y)
	{
		for(uint32_t x = 0; x < textured.width; ++x)
		{
			const int pattern = static_cast<int>((x * 37 + y * 53 + x * y * 17) & 31U) - 16;
			const size_t offset = (static_cast<size_t>(y) * textured.width + x) * 4;
			textured.pixels[offset + 0] = static_cast<unsigned char>(
				std::clamp(80 + pattern, 0, 255)
			);
			textured.pixels[offset + 1] = static_cast<unsigned char>(
				std::clamp(130 + pattern * 2, 0, 255)
			);
			textured.pixels[offset + 2] = static_cast<unsigned char>(
				std::clamp(60 - pattern / 2, 0, 255)
			);
			textured.pixels[offset + 3] = 255;
		}
	}

	std::string error;
	HighResMvp::DecodedImage texturedOutput;
	CHECK(HighResMvp::upscaleTerrainTile(
		textured,
		4,
		texturedOutput,
		error,
		cancellation
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	CHECK(texturedOutput.width == 64);
	CHECK(texturedOutput.height == 64);

	std::array<double, 3> sourceMean{};
	std::array<double, 3> outputMean{};
	for(size_t offset = 0; offset < textured.pixels.size(); offset += 4)
	{
		for(size_t channel = 0; channel < 3; ++channel)
			sourceMean[channel] += textured.pixels[offset + channel];
	}
	for(size_t offset = 0; offset < texturedOutput.pixels.size(); offset += 4)
	{
		for(size_t channel = 0; channel < 3; ++channel)
			outputMean[channel] += texturedOutput.pixels[offset + channel];
	}
	for(size_t channel = 0; channel < 3; ++channel)
	{
		sourceMean[channel] /= static_cast<double>(textured.width) * textured.height;
		outputMean[channel] /=
			static_cast<double>(texturedOutput.width) * texturedOutput.height;
		CHECK(std::abs(sourceMean[channel] - outputMean[channel]) < 0.51);
	}

	std::array<bool, 3> channelVariation{};
	for(size_t offset = 0; offset < texturedOutput.pixels.size(); offset += 4)
	{
		for(size_t channel = 0; channel < 3; ++channel)
		{
			if(texturedOutput.pixels[offset + channel]
				!= texturedOutput.pixels[channel])
			{
				channelVariation[channel] = true;
			}
		}
	}
	CHECK(channelVariation[0] && channelVariation[1] && channelVariation[2]);

	HighResMvp::DecodedImage texturedRepeat;
	CHECK(HighResMvp::upscaleTerrainTile(
		textured,
		4,
		texturedRepeat,
		error,
		cancellation
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	CHECK(texturedRepeat.pixels == texturedOutput.pixels);

	const auto interiorDetail = [](const HighResMvp::DecodedImage & image)
	{
		double sum = 0.0;
		size_t count = 0;
		for(uint32_t y = 1; y + 1 < image.height; ++y)
		{
			for(uint32_t x = 1; x + 1 < image.width; ++x)
			{
				const auto luma = [&image](uint32_t sampleX, uint32_t sampleY)
				{
					const size_t offset =
						(static_cast<size_t>(sampleY) * image.width + sampleX) * 4;
					return 0.299 * image.pixels[offset + 0]
						+ 0.587 * image.pixels[offset + 1]
						+ 0.114 * image.pixels[offset + 2];
				};
				const double center = luma(x, y);
				const double neighbors = 0.25
					* (luma(x - 1, y) + luma(x + 1, y)
						+ luma(x, y - 1) + luma(x, y + 1));
				const double difference = center - neighbors;
				sum += difference * difference;
				++count;
			}
		}
		return count > 0 ? std::sqrt(sum / count) : 0.0;
	};

	HighResMvp::DecodedImage gentle = textured;
	HighResMvp::DecodedImage busy = textured;
	for(size_t offset = 0; offset < gentle.pixels.size(); offset += 4)
	{
		for(size_t channel = 0; channel < 3; ++channel)
		{
			const int base = channel == 0 ? 80 : channel == 1 ? 130 : 60;
			const int gentleDelta = (static_cast<int>(gentle.pixels[offset + channel]) - base) / 3;
			const int busyDelta = (static_cast<int>(busy.pixels[offset + channel]) - base);
			gentle.pixels[offset + channel] = static_cast<unsigned char>(
				std::clamp(base + gentleDelta, 0, 255)
			);
			busy.pixels[offset + channel] = static_cast<unsigned char>(
				std::clamp(base + busyDelta, 0, 255)
			);
		}
	}
	HighResMvp::DecodedImage gentleOutput;
	HighResMvp::DecodedImage busyOutput;
	CHECK(HighResMvp::upscaleTerrainTile(
		gentle,
		4,
		gentleOutput,
		error,
		cancellation
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	CHECK(HighResMvp::upscaleTerrainTile(
		busy,
		4,
		busyOutput,
		error,
		cancellation
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	CHECK(interiorDetail(busyOutput) > interiorDetail(gentleOutput) * 1.5);

	for(const uint32_t scale : {2U, 3U})
	{
		HighResMvp::DecodedImage scaledOutput;
		CHECK(HighResMvp::upscaleTerrainTile(
			textured,
			scale,
			scaledOutput,
			error,
			cancellation
		) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
		CHECK(scaledOutput.width == textured.width * scale);
		CHECK(scaledOutput.height == textured.height * scale);
	}

	HighResMvp::DecodedImage transparent;
	transparent.width = 8;
	transparent.height = 8;
	transparent.quantizationBits = 5;
	transparent.pixels.assign(8 * 8 * 4, 0);
	for(uint32_t y = 0; y < transparent.height; ++y)
	{
		for(uint32_t x = 0; x < 4; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * transparent.width + x) * 4;
			transparent.pixels[offset + 0] = 20;
			transparent.pixels[offset + 1] = 100;
			transparent.pixels[offset + 2] = 220;
			transparent.pixels[offset + 3] = 255;
		}
	}

	HighResMvp::DecodedImage transparentOutput;
	CHECK(HighResMvp::upscaleTerrainTile(
		transparent,
		4,
		transparentOutput,
		error,
		cancellation
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	CHECK(transparentOutput.width == 32);
	CHECK(transparentOutput.height == 32);
	const size_t opaqueOffset = (16 * 32 + 4) * 4;
	CHECK(transparentOutput.pixels[opaqueOffset + 0] == 20);
	CHECK(transparentOutput.pixels[opaqueOffset + 1] == 100);
	CHECK(transparentOutput.pixels[opaqueOffset + 2] == 220);
	CHECK(transparentOutput.pixels[opaqueOffset + 3] == 255);
	const size_t edgeOffset = (16 * 32 + 15) * 4;
	CHECK(transparentOutput.pixels[edgeOffset + 3] > 0);
	CHECK(
		transparentOutput.pixels[edgeOffset + 0] != 0
		|| transparentOutput.pixels[edgeOffset + 1] != 0
		|| transparentOutput.pixels[edgeOffset + 2] != 0
	);
	const size_t transparentOffset = (16 * 32 + 28) * 4;
	CHECK(transparentOutput.pixels[transparentOffset + 0] == 0);
	CHECK(transparentOutput.pixels[transparentOffset + 1] == 0);
	CHECK(transparentOutput.pixels[transparentOffset + 2] == 0);
	CHECK(transparentOutput.pixels[transparentOffset + 3] == 0);

	std::vector<HighResMvp::DecodedImage> familyFrames(24);
	for(size_t frameIndex = 0; frameIndex < familyFrames.size(); ++frameIndex)
	{
		HighResMvp::DecodedImage & frame = familyFrames[frameIndex];
		frame.width = 32;
		frame.height = 32;
		frame.quantizationBits = 5;
		frame.pixels.resize(32 * 32 * 4);
		const bool decorated = frameIndex >= 19;
		const bool extreme = frameIndex == 18;
		const int frameShift = extreme ? 30 : static_cast<int>(frameIndex % 5) - 2;
		for(uint32_t y = 0; y < frame.height; ++y)
		{
			for(uint32_t x = 0; x < frame.width; ++x)
			{
				const int texture = static_cast<int>((x * 29 + y * 47) & 15U) - 8;
				int patch = 0;
				if(decorated && x < 16 && y < 16)
					patch = 45;
				const size_t offset = (static_cast<size_t>(y) * frame.width + x) * 4;
				frame.pixels[offset + 0] = static_cast<unsigned char>(
					std::clamp(120 + frameShift + texture + patch, 0, 255)
				);
				frame.pixels[offset + 1] = static_cast<unsigned char>(
					std::clamp(110 + frameShift + texture + patch, 0, 255)
				);
				frame.pixels[offset + 2] = static_cast<unsigned char>(
					std::clamp(90 + frameShift + texture + patch, 0, 255)
				);
				frame.pixels[offset + 3] = 255;
			}
		}
	}

	std::vector<HighResMvp::TerrainFrameView> familyViews;
	familyViews.reserve(familyFrames.size());
	for(const HighResMvp::DecodedImage & frame : familyFrames)
	{
		familyViews.push_back(HighResMvp::TerrainFrameView{
			frame.width,
			frame.height,
			&frame.pixels,
		});
	}
	const HighResMvp::TerrainTileFamily family =
		HighResMvp::analyzeTerrainTileFamily(familyViews);
	CHECK(family.valid);
	CHECK(family.normalizeFrames.size() == 18);

	HighResMvp::DecodedImage normalizedFrame = familyFrames[0];
	HighResMvp::normalizeTerrainTileFrame(family, 0, normalizedFrame);
	const auto borderMean = [](const HighResMvp::DecodedImage & image)
	{
		std::array<double, 3> sums{};
		size_t count = 0;
		for(uint32_t y = 0; y < image.height; ++y)
		{
			for(uint32_t x = 0; x < image.width; ++x)
			{
				if(x > 0 && x + 1 < image.width
					&& y > 0 && y + 1 < image.height)
				{
					continue;
				}
				const size_t offset =
					(static_cast<size_t>(y) * image.width + x) * 4;
				for(size_t channel = 0; channel < 3; ++channel)
					sums[channel] += image.pixels[offset + channel];
				++count;
			}
		}
		for(double & value : sums)
			value /= std::max<size_t>(count, 1);
		return sums;
	};
	const std::array<double, 3> normalizedBorder = borderMean(normalizedFrame);
	for(size_t channel = 0; channel < 3; ++channel)
		CHECK(std::abs(normalizedBorder[channel] - family.borderMean[channel]) < 1.0);

	HighResMvp::DecodedImage markedFrame = familyFrames[0];
	for(uint32_t y = 8; y < 24; ++y)
	{
		for(uint32_t x = 8; x < 24; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * markedFrame.width + x) * 4;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				markedFrame.pixels[offset + channel] =
					static_cast<unsigned char>(
						markedFrame.pixels[offset + channel] > 40
							? markedFrame.pixels[offset + channel] - 40
							: 0
					);
			}
		}
	}
	HighResMvp::normalizeTerrainTileFrame(family, 0, markedFrame);
	const std::array<double, 3> markedBorder = borderMean(markedFrame);
	for(size_t channel = 0; channel < 3; ++channel)
		CHECK(std::abs(markedBorder[channel] - family.borderMean[channel]) < 1.0);

	HighResMvp::DecodedImage extremeFrame = familyFrames[18];
	HighResMvp::normalizeTerrainTileFrame(family, 18, extremeFrame);
	CHECK(extremeFrame.pixels == familyFrames[18].pixels);

	HighResMvp::DecodedImage decoratedFrame = familyFrames[19];
	HighResMvp::normalizeTerrainTileFrame(family, 19, decoratedFrame);
	CHECK(decoratedFrame.pixels == familyFrames[19].pixels);

	// Sparse uniform base family (e.g. underground rock void) plus high-contrast
	// cliff transition tiles: transitions must not pull the base color or get darkened.
	std::vector<HighResMvp::DecodedImage> rockFrames(48);
	for(size_t frameIndex = 0; frameIndex < rockFrames.size(); ++frameIndex)
	{
		HighResMvp::DecodedImage & frame = rockFrames[frameIndex];
		frame.width = 32;
		frame.height = 32;
		frame.quantizationBits = 5;
		frame.pixels.assign(32 * 32 * 4, 0);
		for(size_t offset = 3; offset < frame.pixels.size(); offset += 4)
			frame.pixels[offset] = 255;
		if(frameIndex < 8)
			continue;
		const bool mostlyLight = frameIndex >= 32 && frameIndex < 40;
		for(uint32_t y = 0; y < frame.height; ++y)
		{
			for(uint32_t x = 0; x < frame.width; ++x)
			{
				const bool voidPixel = mostlyLight
					? (x < 8 && y < 8)
					: (x < 20 && y < 20);
				if(voidPixel)
					continue;
				const int texture =
					static_cast<int>((x * 23 + y * 41) & 15U) - 8;
				const size_t offset =
					(static_cast<size_t>(y) * frame.width + x) * 4;
				frame.pixels[offset + 0] = static_cast<unsigned char>(
					std::clamp(175 + texture, 0, 255)
				);
				frame.pixels[offset + 1] = static_cast<unsigned char>(
					std::clamp(135 + texture, 0, 255)
				);
				frame.pixels[offset + 2] = static_cast<unsigned char>(
					std::clamp(100 + texture, 0, 255)
				);
			}
		}
	}
	std::vector<HighResMvp::TerrainFrameView> rockViews;
	rockViews.reserve(rockFrames.size());
	for(const HighResMvp::DecodedImage & frame : rockFrames)
	{
		rockViews.push_back(HighResMvp::TerrainFrameView{
			frame.width,
			frame.height,
			&frame.pixels,
		});
	}
	const HighResMvp::TerrainTileFamily rockFamily =
		HighResMvp::analyzeTerrainTileFamily(rockViews);
	CHECK(rockFamily.valid);
	CHECK(rockFamily.normalizeFrames.size() == 8);
	for(size_t channel = 0; channel < 3; ++channel)
		CHECK(rockFamily.borderMean[channel] == 0.0);

	HighResMvp::DecodedImage rockVoidFrame = rockFrames[0];
	HighResMvp::normalizeTerrainTileFrame(rockFamily, 0, rockVoidFrame);
	CHECK(rockVoidFrame.pixels == rockFrames[0].pixels);

	HighResMvp::DecodedImage rockCornerFrame = rockFrames[34];
	HighResMvp::normalizeTerrainTileFrame(rockFamily, 34, rockCornerFrame);
	CHECK(rockCornerFrame.pixels == rockFrames[34].pixels);

	HighResMvp::DecodedImage rockTransitionUpscaled;
	CHECK(HighResMvp::upscaleTerrainTile(
		rockFrames[24],
		4,
		rockTransitionUpscaled,
		error,
		cancellation,
		&rockFamily,
		24
	) == HighResMvp::RealEsrganBackendStatus::COMPLETED);
	const size_t rockVoidCornerOffset = 0;
	CHECK(rockTransitionUpscaled.pixels[rockVoidCornerOffset + 0] == 0);
	CHECK(rockTransitionUpscaled.pixels[rockVoidCornerOffset + 1] == 0);
	CHECK(rockTransitionUpscaled.pixels[rockVoidCornerOffset + 2] == 0);
}

void testTerrainTileResourceStems()
{
	CHECK(HighResTerrainTiles::isTerrainTileStem("DIRTTL"));
	CHECK(HighResTerrainTiles::isTerrainTileStem("ROUGTL"));
	CHECK(HighResTerrainTiles::isTerrainTileStem("WSTLT000"));
	CHECK(HighResTerrainTiles::isTerrainTileStem("WSTLT123"));
	CHECK(HighResTerrainTiles::isTerrainTileStem("HGLNT000"));
	CHECK(HighResTerrainTiles::isTerrainTileStem("HGLNT123"));
	CHECK(!HighResTerrainTiles::isTerrainTileStem("WSTLT"));
	CHECK(!HighResTerrainTiles::isTerrainTileStem("WSTLT12"));
	CHECK(!HighResTerrainTiles::isTerrainTileStem("WSTLT1234"));
	CHECK(!HighResTerrainTiles::isTerrainTileStem("WSTLT12A"));
	CHECK(!HighResTerrainTiles::isTerrainTileStem("AVMORE0"));
}

void testOreMineEdgePreservation()
{
	HighResMvp::DecodedImage sourceImage;
	sourceImage.width = 24;
	sourceImage.height = 24;
	sourceImage.quantizationBits = 8;
	sourceImage.pixels.assign(24 * 24 * 4, 0);
	for(uint32_t y = 4; y < 20; ++y)
	{
		for(uint32_t x = 4; x < 20; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * 24 + x) * 4;
			sourceImage.pixels[offset + 0] = 255;
			sourceImage.pixels[offset + 1] = 0;
			sourceImage.pixels[offset + 2] = 0;
			sourceImage.pixels[offset + 3] = 255;
		}
	}

	auto backend = std::make_shared<CountingRealEsrganBackend>();
	HighResMvp::MvpConfig config;
	config.model = L"mine-test";
	config.cache = std::make_shared<HighResMvp::ImageMemoryCache>();
	config.realEsrganBackend = backend;
	config.preserveMineDetail = true;
	HighResMvp::RealEsrganStage stage(config);

	auto sourceOwner = std::make_shared<std::vector<unsigned char>>(sourceImage.pixels);
	auto source = std::make_shared<HighResPipeline::ImageBuffer>();
	source->extent = HighResPipeline::Extent{24, 24};
	source->stride = 24 * 4;
	source->format = HighResPipeline::PixelFormat::RGBA8;
	source->pixels = std::shared_ptr<const void>(sourceOwner, sourceOwner->data());

	HighResPipeline::AssetPayload payload;
	payload.id = "mine";
	HighResPipeline::FrameData frame;
	frame.image = source;
	frame.sourceExtent = HighResPipeline::Extent{24, 24};
	frame.currentExtent = HighResPipeline::Extent{24, 24};
	payload.frames.push_back(std::move(frame));
	payload.attributes["contentHash"] = "mine-content";

	HighResPipeline::CancellationToken cancellation;
	HighResPipeline::NullProgressSink progress;
	HighResPipeline::StageContext context{cancellation, progress};
	const auto upscaled = stage.submit(std::move(payload), context).get();
	CHECK(upscaled);
	CHECK(upscaled.value().attributes.at("preserveMineEdges") == "1");
	const auto & upscaledFrame = upscaled.value().frames.front();
	const auto & upscaledBuffer = *upscaledFrame.image;
	const auto * upscaledPixels =
		static_cast<const unsigned char *>(upscaledBuffer.pixels.get());
	CHECK(upscaledBuffer.extent.width == 96);
	CHECK(upscaledBuffer.extent.height == 96);
	// The center is outside the 5 * 4 px edge band and stays Real-ESRGAN.
	const size_t interior = (static_cast<size_t>(48 * 96 + 48) * 4);
	CHECK(upscaledPixels[interior + 0] == 255);
	CHECK(upscaledPixels[interior + 1] == 255);
	CHECK(upscaledPixels[interior + 2] == 255);
	bool bandChanged = false;
	for(uint32_t y = 16; y < 36; ++y)
	{
		const size_t offset = (static_cast<size_t>(y) * 96 + 48) * 4;
		bandChanged =
			bandChanged
			|| upscaledPixels[offset + 0] != 255
			|| upscaledPixels[offset + 1] != 255
			|| upscaledPixels[offset + 2] != 255;
		// Grain keeps the white Real-ESRGAN colour instead of replacing it.
		CHECK(upscaledPixels[offset + 1] >= 200);
		CHECK(upscaledPixels[offset + 2] >= 200);
	}
	CHECK(bandChanged);
	const size_t transparent = 0;
	CHECK(upscaledPixels[transparent + 0] == 255);
	CHECK(upscaledPixels[transparent + 1] == 255);
	CHECK(upscaledPixels[transparent + 2] == 255);

	HighResMvp::DecodedImage mask;
	mask.width = 24;
	mask.height = 24;
	mask.pixels = sourceImage.pixels;
	std::vector<unsigned char> xbrzAlpha;
	std::string error;
	CHECK(HighResMvp::resizeAlphaXbrz(mask, 48, 48, xbrzAlpha, error));
	std::vector<unsigned char> bicubicAlpha;
	CHECK(HighResMvp::resizeAlphaBicubic(mask, 48, 48, bicubicAlpha, error));
	const auto partialAlpha = [](const std::vector<unsigned char> & alpha)
	{
		return static_cast<int>(std::count_if(
			alpha.begin(),
			alpha.end(),
			[](unsigned char value)
			{
				return value > 0 && value < 255;
			}
		));
	};
	CHECK(xbrzAlpha[0] == 0);
	CHECK(xbrzAlpha[24 * 48 + 24] == 255);
	CHECK(partialAlpha(xbrzAlpha) < partialAlpha(bicubicAlpha));

	auto scaledPayload = upscaled.value();
	scaledPayload.frames.front().mask = source;
	scaledPayload.targetScale = 2;
	HighResMvp::FinalizeScaleStage finalize;
	const auto scaled = finalize.submit(std::move(scaledPayload), context).get();
	CHECK(scaled);
	const auto & scaledBuffer = *scaled.value().frames.front().image;
	CHECK(scaledBuffer.extent.width == 48);
	CHECK(scaledBuffer.extent.height == 48);
	const auto * scaledPixels =
		static_cast<const unsigned char *>(scaledBuffer.pixels.get());
	for(size_t index = 0; index < xbrzAlpha.size(); ++index)
		CHECK(scaledPixels[index * 4 + 3] == xbrzAlpha[index]);
}

void testSourceGuidedCutoutEdgeColors()
{
	const size_t rim = (static_cast<size_t>(24 * 48 + 12) * 4);
	const size_t interior = (static_cast<size_t>(24 * 48 + 24) * 4);
	const auto runCase = [&](bool sourceDarkEdge, bool restore) -> std::array<int, 2>
	{
		HighResMvp::DecodedImage sourceImage;
		sourceImage.width = 24;
		sourceImage.height = 24;
		sourceImage.quantizationBits = 8;
		sourceImage.pixels.assign(24 * 24 * 4, 0);
		for(uint32_t y = 4; y < 20; ++y)
		{
			for(uint32_t x = 4; x < 20; ++x)
			{
				const uint32_t edgeDistance = (std::min)(
					(std::min)(x - 4, 19 - x),
					(std::min)(y - 4, 19 - y)
				);
				const bool darkEdge =
					sourceDarkEdge
					&& (edgeDistance == 2 || edgeDistance == 3);
				const size_t offset = (static_cast<size_t>(y) * 24 + x) * 4;
				for(size_t channel = 0; channel < 3; ++channel)
					sourceImage.pixels[offset + channel] = darkEdge ? 35 : 220;
				sourceImage.pixels[offset + 3] = 255;
			}
		}

		HighResMvp::MvpConfig config;
		config.model = L"cutout-edge-test";
		config.realEsrganBackend = std::make_shared<CutoutEdgeTestBackend>();
		config.restoreCutoutEdgeColors = restore;
		HighResMvp::RealEsrganStage stage(config);

		auto sourceOwner =
			std::make_shared<std::vector<unsigned char>>(sourceImage.pixels);
		auto source = std::make_shared<HighResPipeline::ImageBuffer>();
		source->extent = HighResPipeline::Extent{24, 24};
		source->stride = 24 * 4;
		source->format = HighResPipeline::PixelFormat::RGBA8;
		source->pixels = std::shared_ptr<const void>(
			sourceOwner,
			sourceOwner->data()
		);

		HighResPipeline::AssetPayload payload;
		payload.id = "bright-cutout";
		HighResPipeline::FrameData frame;
		frame.image = source;
		frame.mask = source;
		frame.sourceExtent = HighResPipeline::Extent{24, 24};
		frame.currentExtent = HighResPipeline::Extent{24, 24};
		payload.frames.push_back(std::move(frame));
		payload.attributes["contentHash"] = "bright-cutout-content";

		HighResPipeline::CancellationToken cancellation;
		HighResPipeline::NullProgressSink progress;
		HighResPipeline::StageContext context{cancellation, progress};
		const auto upscaled = stage.submit(std::move(payload), context).get();
		CHECK(upscaled);
		if(restore)
		{
			CHECK(upscaled.value().attributes.at(
				"restoreCutoutEdgeColors"
			) == "1");
		}
		else
		{
			CHECK(upscaled.value().attributes.find(
				"restoreCutoutEdgeColors"
			) == upscaled.value().attributes.end());
		}

		auto scaledPayload = upscaled.value();
		scaledPayload.targetScale = 2;
		HighResMvp::FinalizeScaleStage finalize;
		const auto scaled =
			finalize.submit(std::move(scaledPayload), context).get();
		CHECK(scaled);
		const auto * scaledPixels = static_cast<const unsigned char *>(
			scaled.value().frames.front().image->pixels.get()
		);
		return {scaledPixels[rim + 0], scaledPixels[interior + 0]};
	};

	const auto brightResult = runCase(false, true);
	CHECK(brightResult[0] > 120);
	CHECK(brightResult[1] == 220);
	const auto darkResult = runCase(true, true);
	CHECK(darkResult[0] == 35);
	CHECK(runCase(false, false)[0] == 35);
}

void testTransparentColorBleed(const std::filesystem::path & directory)
{
	HighResMvp::DecodedImage image;
	image.width = 8;
	image.height = 8;
	image.pixels.assign(8 * 8 * 4, 0);
	const size_t visible = (static_cast<size_t>(4) * 8 + 4) * 4;
	image.pixels[visible + 0] = 200;
	image.pixels[visible + 1] = 100;
	image.pixels[visible + 2] = 50;
	image.pixels[visible + 3] = 255;

	HighResMvp::bleedTransparentColors(image);
	CHECK(image.pixels[visible + 0] == 200);
	CHECK(image.pixels[visible + 1] == 100);
	CHECK(image.pixels[visible + 2] == 50);
	CHECK(image.pixels[visible + 3] == 255);
	CHECK(image.pixels[0] == 200);
	CHECK(image.pixels[1] == 100);
	CHECK(image.pixels[2] == 50);
	CHECK(image.pixels[3] == 0);

	HighResMvp::bleedTransparentColorsForOpaqueInference(image);
	CHECK(image.pixels[0] == 200);
	CHECK(image.pixels[1] == 100);
	CHECK(image.pixels[2] == 50);
	CHECK(image.pixels[3] == 255);
	CHECK(image.pixels[visible + 3] == 255);

	std::string error;
	const std::filesystem::path path = directory / "opaque-bleed.png";
	CHECK(HighResMvp::writePngFile(path, image.pixels, 8, 8, 8, error));
	HighResMvp::DecodedImage decoded;
	CHECK(HighResMvp::decodeImage(path, decoded, error));
	CHECK(decoded.pixels[0] == 200);
	CHECK(decoded.pixels[1] == 100);
	CHECK(decoded.pixels[2] == 50);
	CHECK(decoded.pixels[3] == 255);

	HighResMvp::DecodedImage cutout;
	cutout.width = 7;
	cutout.height = 7;
	cutout.pixels.assign(7 * 7 * 4, 0);
	const auto setPixel = [&cutout](uint32_t x, uint32_t y, unsigned char r, unsigned char g, unsigned char b, unsigned char a)
	{
		const size_t offset = (static_cast<size_t>(y) * cutout.width + x) * 4;
		cutout.pixels[offset + 0] = r;
		cutout.pixels[offset + 1] = g;
		cutout.pixels[offset + 2] = b;
		cutout.pixels[offset + 3] = a;
	};
	for(uint32_t y = 0; y < cutout.height; ++y)
	{
		for(uint32_t x = 0; x < cutout.width; ++x)
			setPixel(x, y, 200, 180, 60, 255);
	}
	// Transparent flag cutout surrounded by a 1-pixel opaque black outline.
	for(uint32_t y = 2; y <= 4; ++y)
	{
		for(uint32_t x = 2; x <= 4; ++x)
			setPixel(x, y, 0, 0, 0, 255);
	}
	setPixel(3, 3, 0, 0, 0, 0);
	HighResMvp::bleedTransparentColorsForOpaqueInference(cutout);
	const auto pixelAt = [&cutout](uint32_t x, uint32_t y)
	{
		return cutout.pixels.data()
			+ (static_cast<size_t>(y) * cutout.width + x) * 4;
	};
	const unsigned char * outline = pixelAt(2, 2);
	CHECK(outline[0] == 0);
	CHECK(outline[1] == 0);
	CHECK(outline[2] == 0);
	CHECK(outline[3] == 255);
	const unsigned char * flagHole = pixelAt(3, 3);
	CHECK(flagHole[0] == 0);
	CHECK(flagHole[1] == 0);
	CHECK(flagHole[2] == 0);
	CHECK(flagHole[3] == 255);
	const unsigned char * exterior = pixelAt(0, 0);
	CHECK(exterior[0] == 200);
	CHECK(exterior[1] == 180);
	CHECK(exterior[2] == 60);
	CHECK(exterior[3] == 255);
}

void testTransparentOpaqueInferencePrep()
{
	// Sparse transparent sprite with a bright body and a black semi-transparent shadow.
	HighResMvp::DecodedImage sprite;
	sprite.width = 64;
	sprite.height = 64;
	sprite.pixels.assign(64 * 64 * 4, 0);
	const auto setSpritePixel = [&sprite](
		uint32_t x,
		uint32_t y,
		unsigned char r,
		unsigned char g,
		unsigned char b,
		unsigned char a
	)
	{
		const size_t offset = (static_cast<size_t>(y) * sprite.width + x) * 4;
		sprite.pixels[offset + 0] = r;
		sprite.pixels[offset + 1] = g;
		sprite.pixels[offset + 2] = b;
		sprite.pixels[offset + 3] = a;
	};
	for(uint32_t y = 24; y < 32; ++y)
	{
		for(uint32_t x = 28; x < 34; ++x)
			setSpritePixel(x, y, 250, 250, 250, 255);
	}
	setSpritePixel(30, 33, 0, 0, 0, 128);

	HighResMvp::DecodedImage prepared;
	const auto bounds = HighResMvp::prepareTransparentImageForOpaqueInference(
		sprite,
		8,
		prepared
	);
	CHECK(bounds.hasTransparent);
	CHECK(bounds.hasVisible);
	CHECK(bounds.x == 20);
	CHECK(bounds.y == 16);
	CHECK(bounds.width == 22);
	CHECK(bounds.height == 26);
	CHECK(prepared.width == 22);
	CHECK(prepared.height == 26);
	const auto preparedAt = [&prepared, &bounds](uint32_t x, uint32_t y)
	{
		return prepared.pixels.data()
			+ (static_cast<size_t>(y - bounds.y) * prepared.width + (x - bounds.x)) * 4;
	};
	// Transparent pixels adjacent to the white top edge stay white (no dark step).
	const unsigned char * aboveWhite = preparedAt(30, 23);
	CHECK(aboveWhite[0] >= 245);
	CHECK(aboveWhite[1] >= 245);
	CHECK(aboveWhite[2] >= 245);
	CHECK(aboveWhite[3] == 255);
	// Transparent pixels adjacent to the black shadow stay darker than the white side.
	const unsigned char * belowShadow = preparedAt(30, 34);
	CHECK(belowShadow[0] < 128);
	CHECK(belowShadow[1] < 128);
	CHECK(belowShadow[2] < 128);
	CHECK(belowShadow[3] == 255);
	// Visible white body and semi-transparent shadow keep their exact RGB untouched.
	const unsigned char * whiteBody = preparedAt(30, 24);
	CHECK(whiteBody[0] == 250);
	CHECK(whiteBody[1] == 250);
	CHECK(whiteBody[2] == 250);
	CHECK(whiteBody[3] == 255);
	const unsigned char * shadow = preparedAt(30, 33);
	CHECK(shadow[0] == 0);
	CHECK(shadow[1] == 0);
	CHECK(shadow[2] == 0);
	CHECK(shadow[3] == 255);

	// Fully opaque image passes through unchanged.
	HighResMvp::DecodedImage opaque;
	opaque.width = 4;
	opaque.height = 4;
	opaque.pixels.assign(4 * 4 * 4, 255);
	const auto opaqueBounds = HighResMvp::prepareTransparentImageForOpaqueInference(
		opaque,
		16,
		prepared
	);
	CHECK(!opaqueBounds.hasTransparent);
	CHECK(opaqueBounds.hasVisible);
	CHECK(opaqueBounds.width == 4);
	CHECK(opaqueBounds.height == 4);
	CHECK(prepared.pixels == opaque.pixels);

	// Fully transparent frame reports no visible pixels.
	HighResMvp::DecodedImage empty;
	empty.width = 16;
	empty.height = 16;
	empty.pixels.assign(16 * 16 * 4, 0);
	const auto emptyBounds = HighResMvp::prepareTransparentImageForOpaqueInference(
		empty,
		16,
		prepared
	);
	CHECK(emptyBounds.hasTransparent);
	CHECK(!emptyBounds.hasVisible);
	CHECK(prepared.pixels.empty());

	// Multi-frame animation shares a single padded union crop so static pixels
	// remain locked at identical coordinates when animated regions shift.
	HighResMvp::DecodedImage frame0;
	frame0.width = 64;
	frame0.height = 64;
	frame0.pixels.assign(64 * 64 * 4, 0);
	HighResMvp::DecodedImage frame1 = frame0;
	const auto setPixel = [](
		HighResMvp::DecodedImage & image,
		uint32_t x,
		uint32_t y,
		unsigned char r,
		unsigned char g,
		unsigned char b,
		unsigned char a
	)
	{
		const size_t offset = (static_cast<size_t>(y) * image.width + x) * 4;
		image.pixels[offset + 0] = r;
		image.pixels[offset + 1] = g;
		image.pixels[offset + 2] = b;
		image.pixels[offset + 3] = a;
	};
	// Static wood base in both frames at (28..33, 30..34).
	for(uint32_t y = 30; y < 35; ++y)
	{
		for(uint32_t x = 28; x < 34; ++x)
		{
			setPixel(frame0, x, y, 120, 70, 30, 255);
			setPixel(frame1, x, y, 120, 70, 30, 255);
		}
	}
	// Flame extends higher and wider in frame1 than frame0.
	setPixel(frame0, 30, 26, 255, 180, 40, 255);
	setPixel(frame1, 24, 18, 255, 220, 80, 255);
	const std::vector<const HighResMvp::DecodedImage *> animFrames{&frame0, &frame1};
	const auto unionBounds = HighResMvp::computeTransparentAnimationBounds(
		animFrames,
		4
	);
	CHECK(unionBounds.hasVisible);
	CHECK(unionBounds.hasTransparent);
	CHECK(unionBounds.x == 20);
	CHECK(unionBounds.y == 14);
	CHECK(unionBounds.width == 18);
	CHECK(unionBounds.height == 25);

	HighResMvp::DecodedImage prep0;
	HighResMvp::DecodedImage prep1;
	HighResMvp::prepareTransparentImageForOpaqueInferenceBounds(
		frame0,
		unionBounds,
		prep0
	);
	HighResMvp::prepareTransparentImageForOpaqueInferenceBounds(
		frame1,
		unionBounds,
		prep1
	);
	CHECK(prep0.width == unionBounds.width);
	CHECK(prep0.height == unionBounds.height);
	CHECK(prep1.width == unionBounds.width);
	CHECK(prep1.height == unionBounds.height);
	const size_t staticLocalOffset =
		(static_cast<size_t>(32 - unionBounds.y) * unionBounds.width
			+ (30 - unionBounds.x))
		* 4;
	CHECK(prep0.pixels[staticLocalOffset + 0] == 120);
	CHECK(prep0.pixels[staticLocalOffset + 1] == 70);
	CHECK(prep0.pixels[staticLocalOffset + 2] == 30);
	CHECK(prep1.pixels[staticLocalOffset + 0] == 120);
	CHECK(prep1.pixels[staticLocalOffset + 1] == 70);
	CHECK(prep1.pixels[staticLocalOffset + 2] == 30);
}

void testDeditherBilateral1x()
{
	// 1. Low-amplitude 1x1 checkerboard dithering is smoothed toward the mean.
	HighResMvp::DecodedImage dithered;
	dithered.width = 5;
	dithered.height = 5;
	dithered.pixels.resize(5 * 5 * 4);
	for(uint32_t y = 0; y < 5; ++y)
	{
		for(uint32_t x = 0; x < 5; ++x)
		{
			const unsigned char v = ((x + y) % 2 == 0) ? 40 : 56;
			const size_t off = (static_cast<size_t>(y) * 5 + x) * 4;
			dithered.pixels[off + 0] = v;
			dithered.pixels[off + 1] = v;
			dithered.pixels[off + 2] = v;
			dithered.pixels[off + 3] = 255;
		}
	}
	HighResMvp::deditherBilateral1x(dithered);
	const size_t centerOff = (2 * 5 + 2) * 4;
	CHECK(dithered.pixels[centerOff + 0] >= 46);
	CHECK(dithered.pixels[centerOff + 0] <= 52);
	CHECK(dithered.pixels[centerOff + 3] == 255);

	// 2. High-contrast edge stays sharp and transparent/shadow neighbors do not bleed.
	HighResMvp::DecodedImage edge;
	edge.width = 4;
	edge.height = 1;
	edge.pixels = {
		255, 0, 255, 0,     // transparent
		0, 0, 0, 128,       // H3 semi-transparent shadow
		20, 20, 20, 255,    // dark opaque foreground
		220, 220, 220, 255, // bright opaque foreground
	};
	HighResMvp::deditherBilateral1x(edge);
	CHECK(edge.pixels[0] == 255 && edge.pixels[3] == 0);
	CHECK(edge.pixels[4] == 0 && edge.pixels[7] == 128);
	CHECK(edge.pixels[8] == 20 && edge.pixels[11] == 255);
	CHECK(edge.pixels[12] == 220 && edge.pixels[15] == 255);

	// 3. Isolated off-hue palette speckle is removed while 1x1 luminance catchlights
	//    and high-chroma 1px features are preserved.
	HighResMvp::DecodedImage speckle;
	speckle.width = 5;
	speckle.height = 5;
	speckle.pixels.resize(5 * 5 * 4);
	for(size_t i = 0; i < 25; ++i)
	{
		speckle.pixels[i * 4 + 0] = 92;
		speckle.pixels[i * 4 + 1] = 106;
		speckle.pixels[i * 4 + 2] = 187;
		speckle.pixels[i * 4 + 3] = 255;
	}
	// Pink quantization speckle inside blue roof (same luma, off-hue).
	speckle.pixels[centerOff + 0] = 156;
	speckle.pixels[centerOff + 1] = 96;
	speckle.pixels[centerOff + 2] = 168;
	HighResMvp::deditherBilateral1x(speckle);
	CHECK(speckle.pixels[centerOff + 0] < 115);
	CHECK(speckle.pixels[centerOff + 2] > 170);

	// 1x1 white eye catchlight on dark pupil stays bright.
	HighResMvp::DecodedImage catchlight;
	catchlight.width = 5;
	catchlight.height = 5;
	catchlight.pixels.resize(5 * 5 * 4);
	for(size_t i = 0; i < 25; ++i)
	{
		catchlight.pixels[i * 4 + 0] = 20;
		catchlight.pixels[i * 4 + 1] = 20;
		catchlight.pixels[i * 4 + 2] = 20;
		catchlight.pixels[i * 4 + 3] = 255;
	}
	catchlight.pixels[centerOff + 0] = 240;
	catchlight.pixels[centerOff + 1] = 240;
	catchlight.pixels[centerOff + 2] = 240;
	HighResMvp::deditherBilateral1x(catchlight);
	CHECK(catchlight.pixels[centerOff + 0] >= 235);

	// 4. Kandinsky cache key carries the YCbCr de-dither version tag.
	const std::string kandKey = HighResMvp::seedVr2CacheKey(
		L"kandinsky_imagesr_20_flash", 4, 42, "abc"
	);
	const std::string seedKey = HighResMvp::seedVr2CacheKey(
		L"seedvr2_ema_3b_fp8_e4m3fn", 4, 42, "abc"
	);
	CHECK(kandKey.find(":ycc2414c3:") != std::string::npos);
	CHECK(seedKey.find(":ycc2414c3:") == std::string::npos);
}

void testBilateralDenoise()
{
	auto sourceOwner = std::make_shared<std::vector<unsigned char>>();
	for(size_t pixel = 0; pixel < 9; ++pixel)
	{
		const unsigned char intensity =
			pixel == 4 ? 128 : static_cast<unsigned char>(120);
		sourceOwner->insert(
			sourceOwner->end(),
			{intensity, intensity, intensity, 128}
		);
	}
	(*sourceOwner)[0] = 200;
	(*sourceOwner)[1] = 10;
	(*sourceOwner)[2] = 30;
	(*sourceOwner)[3] = 0;

	auto source = std::make_shared<HighResPipeline::ImageBuffer>();
	source->extent = HighResPipeline::Extent{3, 3};
	source->stride = 3 * 4;
	source->format = HighResPipeline::PixelFormat::RGBA8;
	source->pixels = std::shared_ptr<const void>(
		sourceOwner,
		sourceOwner->data()
	);

	HighResPipeline::AssetPayload payload;
	payload.id = "denoise";
	HighResPipeline::FrameData frame;
	frame.image = source;
	frame.sourceExtent = HighResPipeline::Extent{3, 3};
	frame.currentExtent = frame.sourceExtent;
	payload.frames.push_back(std::move(frame));

	HighResPipeline::CancellationToken cancellation;
	HighResPipeline::NullProgressSink progress;
	HighResPipeline::StageContext context{cancellation, progress};
	HighResMvp::DenoiseStage stage;
	const auto result = stage.submit(std::move(payload), context).get();
	CHECK(result);
	CHECK(result.value().frames.size() == 1);

	const HighResPipeline::ImageBuffer & output =
		*result.value().frames.front().image;
	CHECK(output.extent.width == 3);
	CHECK(output.extent.height == 3);
	const auto * pixels =
		static_cast<const unsigned char *>(output.pixels.get());
	const size_t center = 4 * 4;
	CHECK(pixels[center + 0] < 128);
	CHECK(pixels[center + 0] >= 120);
	CHECK(pixels[center + 3] == 128);
	CHECK(pixels[0] == 0);
	CHECK(pixels[1] == 0);
	CHECK(pixels[2] == 0);
	CHECK(pixels[3] == 0);
}

void testDefDecode(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.def";
	writeBytes(path, makeDef());

	HighResMvp::DefAnimation animation;
	std::string error;
	CHECK(HighResMvp::decodeDefFile(path, animation, error));
	CHECK(animation.groups.size() == 1);
	const auto group = animation.groups.find(0);
	CHECK(group != animation.groups.end());
	CHECK(group->second.size() == 1);
	CHECK(group->second.front().width == 2);
	CHECK(group->second.front().height == 2);
	CHECK(group->second.front().pixels[3] == 0);
	CHECK(group->second.front().pixels[4] == 0);
	CHECK(group->second.front().pixels[5] == 0);
	CHECK(group->second.front().pixels[6] == 0);
	CHECK(group->second.front().pixels[7] == 64);
	CHECK(group->second.front().pixels[15] == 255);

	HighResMvp::DefAnimation memoryAnimation;
	CHECK(HighResMvp::decodeDefFromMemory(
		makeDef(),
		memoryAnimation,
		error
	));
	CHECK(memoryAnimation.groups.size() == 1);
	CHECK(memoryAnimation.groups.at(0).front().pixels
		== animation.groups.at(0).front().pixels);
}

void testDefAnimationClassification()
{
	std::string error;
	const auto classify = [&error](const std::vector<TestDefGroup> & groups)
	{
		return HighResMvp::classifyDefAnimationFromMemory(
			makeDefGroups(groups),
			error
		);
	};

	const auto single = classify({
		{0, {makeSolidTestDefFrame(24, 24, 8)}},
	});
	CHECK(single.kind == HighResMvp::DefAnimationKind::SINGLE_FRAME);
	CHECK(!single.animation);

	std::vector<TestDefFrame> movingFrames;
	for(uint32_t frame = 0; frame < 8; ++frame)
		movingFrames.push_back(makeMovingSquareTestDefFrame(9, frame));
	const auto animation = classify({{0, movingFrames}});
	CHECK(animation.kind == HighResMvp::DefAnimationKind::RELATED_ANIMATION);
	CHECK(animation.animation);

	std::vector<TestDefFrame> collectionFrames;
	for(unsigned char color = 8; color < 16; ++color)
		collectionFrames.push_back(makeSolidTestDefFrame(24, 24, color));
	const auto collection = classify({{0, collectionFrames}});
	CHECK(collection.kind == HighResMvp::DefAnimationKind::PACKED_IMAGES);
	CHECK(!collection.animation);

	std::vector<TestDefFrame> secondMovingFrames;
	for(uint32_t frame = 0; frame < 8; ++frame)
	{
		secondMovingFrames.push_back(
			makeMovingSquareTestDefFrame(10, 7 - frame)
		);
	}
	const auto multiGroup = classify({
		{0, movingFrames},
		{1, secondMovingFrames},
	});
	CHECK(multiGroup.kind == HighResMvp::DefAnimationKind::RELATED_ANIMATION);
	CHECK(multiGroup.animation);
	CHECK(multiGroup.groupCount == 2);
	CHECK(multiGroup.animatedGroupCount == 2);

	std::vector<TestDefGroup> singleFrameGroups;
	for(uint32_t group = 0; group < 6; ++group)
	{
		singleFrameGroups.push_back({
			group,
			{makeSolidTestDefFrame(24, 24, static_cast<unsigned char>(8 + group))},
		});
	}
	const auto packedGroups = classify(singleFrameGroups);
	CHECK(packedGroups.kind == HighResMvp::DefAnimationKind::PACKED_IMAGES);
	CHECK(!packedGroups.animation);

	std::vector<TestDefGroup> repeatedGroups;
	for(uint32_t group = 0; group < 2; ++group)
	{
		std::vector<TestDefFrame> frames;
		for(uint32_t frame = 0; frame < 4; ++frame)
		{
			frames.push_back(makeSolidTestDefFrame(
				24,
				24,
				static_cast<unsigned char>(8 + group)
			));
		}
		repeatedGroups.push_back({group, std::move(frames)});
	}
	const auto repeatedPackedGroups = classify(repeatedGroups);
	CHECK(repeatedPackedGroups.kind == HighResMvp::DefAnimationKind::PACKED_IMAGES);
	CHECK(!repeatedPackedGroups.animation);
}

void testLodEntry(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.lod";
	const std::vector<unsigned char> payload{1, 2, 3, 4, 5};
	writeBytes(path, makeLod("ARCHER.PCX", payload));

	std::vector<unsigned char> extracted;
	std::string error;
	CHECK(HighResMvp::readLodEntry(
		path,
		"DATA/CREATURES/ARCHER.PCX",
		extracted,
		error
	));
	CHECK(extracted == payload);
	CHECK(!HighResMvp::readLodEntry(path, "MISSING.PCX", extracted, error));

	const std::filesystem::path compressedPath = directory / "compressed.lod";
	writeBytes(compressedPath, makeCompressedLod("ARCHER.PCX", payload));
	CHECK(HighResMvp::readLodEntry(
		compressedPath,
		"DATA/CREATURES/ARCHER.PCX",
		extracted,
		error
	));
	CHECK(extracted == payload);
}

void testRemovedCacheDirectoryField(const std::filesystem::path & directory)
{
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "image",
					"source": {"path": "image.png"}
				}]
			}],
			"output": {
				"directory": "output",
				"cacheDirectory": "cache"
			},
			"generation": {"scales": [2]}
		})",
		directory / "removed-cache-directory.json"
	);
}

void testManifestParsing(const std::filesystem::path & directory)
{
	const std::string json = R"({
		"manifestVersion": 1,
		"requiredCapabilities": ["realesrgan", "png", "specializedMapping"],
		"categories": [
			{
				"id": "castle",
				"algorithm": "realesrgan",
				"pack": {
					"path": "town/castle.zip",
					"format": "zip"
				},
				"outputDirectory": "castle",
				"files": [
					{
						"id": "archer",
						"source": {
							"path": "input/ARCHER.PCX"
						},
						"type": "image",
						"animation": false
					}
				]
			}
		],
		"mappings": [
			{
				"action": "replaceResource",
				"source": {
					"category": "castle",
					"file": "archer"
				},
				"target": {
					"resourceId": "DATA/CREATURES/ARCHER.PCX",
					"kind": "image"
				}
			}
		],
		"output": {
			"directory": "generated"
		},
		"generation": {
			"scales": [4],
			"pipeline": {
				"upscale": "realesrgan",
				"reconstruct": "none",
				"downscale": "area"
			}
		}
	})";
	const std::filesystem::path manifestPath = directory / "manifest.json";
	const HighResMvp::Manifest manifest =
		HighResMvp::parseManifest(json, manifestPath);
	CHECK(manifest.categories.size() == 1);
	CHECK(manifest.categories.front().algorithm == HighResMvp::CategoryAlgorithm::REALESRGAN);
	CHECK(manifest.categories.front().pack.has_value());
	CHECK(manifest.categories.front().pack->deterministic);
	CHECK(manifest.output.contentDirectory == "content");
	CHECK(manifest.output.format == HighResMvp::OutputFormat::PNG);
	CHECK(
		HighResMvp::resolveManifestPath(manifest, "input/ARCHER.PCX")
		== directory / "input/ARCHER.PCX"
	);
	const std::string encoded = HighResMvp::encodeGenerationJob(manifest);
	const HighResMvp::GenerationJob decoded =
		HighResMvp::decodeGenerationJob(encoded, manifestPath);
	CHECK(decoded.categories.size() == 1);
	CHECK(decoded.categories.front().algorithm == HighResMvp::CategoryAlgorithm::REALESRGAN);
	CHECK(decoded.categories.front().files.front().id == "archer");
	CHECK(decoded.categories.front().files.front().source.path == "input/ARCHER.PCX");
	CHECK(!decoded.categories.front().files.front().source.entry);
	CHECK(decoded.categories.front().files.front().animation == false);
	CHECK(decoded.generation.scales == std::vector<int>{4});
	CHECK(decoded.output.format == HighResMvp::OutputFormat::PNG);

	const HighResMvp::GenerationJob gfpganManifest =
		HighResMvp::parseManifest(
			R"({
				"manifestVersion": 1,
				"requiredCapabilities": ["realesrgan", "gfpgan", "png"],
				"categories": [{
					"id": "portraits",
					"algorithm": "gfpgan",
					"files": [{"id": "hero", "path": "hero.png"}]
				}],
				"output": {"directory": "out"},
				"generation": {
					"scales": [4],
					"faceRestoration": {
						"enabled": true,
						"device": "gpu",
						"modelPath": "models/GFPGANv1.4.onnx"
					}
				}
			})",
			manifestPath
		);
	CHECK(
		gfpganManifest.categories.front().algorithm
		== HighResMvp::CategoryAlgorithm::GFPGAN
	);
	CHECK(gfpganManifest.generation.faceRestoration.enabled);
	CHECK(
		gfpganManifest.generation.faceRestoration.device
		== HighResMvp::FaceRestorationDevice::GPU
	);
	CHECK(
		gfpganManifest.generation.faceRestoration.modelPath
		== "models/GFPGANv1.4.onnx"
	);
	const HighResMvp::GenerationJob decodedGfpgan =
		HighResMvp::decodeGenerationJob(
			HighResMvp::encodeGenerationJob(gfpganManifest),
			manifestPath
		);
	CHECK(
		decodedGfpgan.categories.front().algorithm
		== HighResMvp::CategoryAlgorithm::GFPGAN
	);
	CHECK(decodedGfpgan.generation.faceRestoration.enabled);
	CHECK(
		decodedGfpgan.generation.faceRestoration.device
		== HighResMvp::FaceRestorationDevice::GPU
	);
	CHECK(
		decodedGfpgan.generation.faceRestoration.modelPath
		== "models/GFPGANv1.4.onnx"
	);

	const HighResMvp::GenerationJob terrainManifest =
		HighResMvp::parseManifest(
			R"({
				"manifestVersion": 1,
				"requiredCapabilities": ["png"],
				"categories": [{
					"id": "custom-terrain",
					"algorithm": "terrain-seam-hd",
					"files": [{"id": "surface", "path": "surface.png"}]
				}],
				"output": {"directory": "out"},
				"generation": {
					"scales": [2],
					"pipeline": {
						"upscale": "none"
					}
				}
			})",
			manifestPath
		);
	CHECK(
		terrainManifest.categories.front().algorithm
		== HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD
	);
	const HighResMvp::GenerationJob decodedTerrain =
		HighResMvp::decodeGenerationJob(
			HighResMvp::encodeGenerationJob(terrainManifest),
			manifestPath
		);
	CHECK(
		decodedTerrain.categories.front().algorithm
		== HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD
	);

	const HighResMvp::GenerationJob legacy = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "legacy",
				"files": [{"id": "legacy-file", "path": "legacy.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	CHECK(legacy.categories.front().files.front().source.path == "legacy.png");
	CHECK(!legacy.generation.denoise.enabled.has_value());

	const HighResMvp::GenerationJob denoised = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "denoise",
				"files": [{"id": "source", "path": "source.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {
				"scales": [4],
				"denoise": {
					"enabled": true,
					"radius": 3,
					"spatialSigma": 2.5,
					"colorSigma": 24.0
				}
			}
		})",
		manifestPath
	);
	CHECK(denoised.generation.denoise.enabled == true);
	CHECK(denoised.generation.denoise.radius == 3);
	CHECK(std::fabs(denoised.generation.denoise.spatialSigma - 2.5f) < 0.0001f);
	CHECK(std::fabs(denoised.generation.denoise.colorSigma - 24.0f) < 0.0001f);
	const HighResMvp::GenerationJob decodedDenoised =
		HighResMvp::decodeGenerationJob(
			HighResMvp::encodeGenerationJob(denoised),
			manifestPath
		);
	CHECK(decodedDenoised.generation.denoise.enabled == true);
	CHECK(decodedDenoised.generation.denoise.radius == 3);

	const HighResMvp::GenerationProcessingConfig processing =
		HighResMvp::parseProcessingConfig(
			R"({
				"quantization": {"mode": "source", "bits": 8},
				"denoise": {
					"enabled": true,
					"radius": 2,
					"spatialSigma": 1.8,
					"colorSigma": 18.0
				}
			})",
			directory / "processing.json"
		);
	CHECK(processing.quantization);
	CHECK(processing.quantization->mode == HighResMvp::QuantizationMode::SOURCE);
	CHECK(processing.denoise);
	CHECK(processing.denoise->enabled == true);
	CHECK(processing.denoise->radius == 2);

	const HighResMvp::GenerationJob sourceWithEntry = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "lod",
				"files": [{
					"id": "archer",
					"source": {
						"path": "DATA/H3ab_1.lod",
						"entry": "DATA/CREATURES/ARCHER.PCX"
					}
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	CHECK(sourceWithEntry.categories.front().files.front().source.path == "DATA/H3ab_1.lod");
	CHECK(
		sourceWithEntry.categories.front().files.front().source.entry
		== "DATA/CREATURES/ARCHER.PCX"
	);

	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png", "unknown": true}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{
					"id": "f",
					"path": "a.png",
					"algorithm": "realesrgan"
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [
					{"id": "f", "path": "a.png"},
					{"id": "f", "path": "b.png"}
				]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"mappings": [{
				"action": "replaceResource",
				"source": {"category": "missing", "file": "f"},
				"target": {"resourceId": "DATA/A.PCX"}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{
					"id": "f",
					"source": {"path": "a.png"},
					"path": "b.png"
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"requiredCapabilities": ["unknown-capability"],
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "valid",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {
				"scales": [2],
				"diffbir": {}
			}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "removed-algorithm",
				"algorithm": "diffbir-10-step",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "xbrz",
				"algorithm": "xbrz",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "valid",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {
				"scales": [2],
				"pipeline": {"upscale": "xbrz"}
			}
		})",
		manifestPath
	);
}

void testGenericMappingParsing(const std::filesystem::path & directory)
{
	const HighResMvp::GenerationJob mapping = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"id": "compose-test",
				"mode": "compose",
				"scope": "frame",
				"sources": [
					{
						"category": "inputs",
						"file": "source",
						"role": "background"
					},
					{
						"category": "inputs",
						"file": "source",
						"role": "foreground",
						"groupIndex": 1,
						"frameIndex": 2
					}
				],
				"target": {
					"resourceId": "SPRITES/OUT.DEF",
					"kind": "animation",
					"groupIndex": 0,
					"frameIndex": 1,
					"canvas": {
						"width": 32,
						"height": 48,
						"left": 2,
						"top": 3
					}
				},
				"operations": [
					{
						"type": "trim",
						"input": "foreground",
						"threshold": 7
					},
					{
						"type": "contour",
						"input": "foreground",
						"sourceWidth": 4,
						"sourceHeight": 4,
						"contours": [{
							"include": true,
							"points": [[0, 0], [4, 0], [4, 4], [0, 4]]
						}]
					},
					{
						"type": "fit",
						"input": "foreground",
						"fit": "contain",
						"width": 32,
						"height": 48,
						"scaleWithOutput": true
					},
					{
						"type": "composite",
						"input": "foreground",
						"guide": "background",
						"anchor": "bottom-center"
					}
				],
				"metadata": {
					"purpose": "test",
					"reviewed": true
				}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "generic-mapping.json"
	);
	CHECK(mapping.mappings.size() == 1);
	const HighResMvp::ManifestMapping & value = mapping.mappings.front();
	CHECK(value.generic);
	CHECK(value.id == "compose-test");
	CHECK(value.mode == "compose");
	CHECK(value.scope == "frame");
	CHECK(value.sources.size() == 2);
	CHECK(value.sources.at(0).role == "background");
	CHECK(value.sources.at(1).groupIndex == 1);
	CHECK(value.sources.at(1).frameIndex == 2);
	CHECK(value.operations.size() == 4);
	CHECK(value.operations.front().type == "trim");
	CHECK(value.operations.front().threshold == 7);
	CHECK(value.operations.at(1).type == "contour");
	CHECK(value.operations.at(1).sourceWidth == 4);
	CHECK(value.operations.at(1).contours.size() == 1);
	CHECK(value.operations.at(1).contours.front().points.size() == 4);
	CHECK(value.operations.at(2).type == "fit");
	CHECK(value.operations.at(2).scaleWithOutput);
	CHECK(value.operations.back().type == "composite");
	CHECK(value.operations.back().anchor == "bottom-center");
	CHECK(value.target.canvas.has_value());
	CHECK(value.metadataJson.find("\"purpose\":\"test\"") != std::string::npos);

	const HighResMvp::GenerationJob decoded = HighResMvp::decodeGenerationJob(
		HighResMvp::encodeGenerationJob(mapping),
		directory / "generic-mapping.json"
	);
	CHECK(decoded.mappings.size() == 1);
	CHECK(decoded.mappings.front().generic);
	CHECK(decoded.mappings.front().sources.size() == 2);
	CHECK(decoded.mappings.front().operations.size() == 4);
	CHECK(decoded.mappings.front().operations.at(1).sourceHeight == 4);
	CHECK(decoded.mappings.front().operations.at(1).contours.front().include);
	CHECK(decoded.mappings.front().operations.at(2).scaleWithOutput);
	CHECK(decoded.mappings.front().operations.back().anchor == "bottom-center");
	CHECK(decoded.mappings.front().metadataJson.find("\"reviewed\":true") != std::string::npos);
	CHECK(
		HighResMvp::encodeMappings(decoded.mappings).find("\"metadata\"")
		!= std::string::npos
	);

	const HighResMvp::GenerationJob specialized = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"id": "special-multi-source",
				"mode": "replace",
				"scope": "resource",
				"sources": [
					{"category": "inputs", "file": "source", "role": "base"},
					{"category": "inputs", "file": "source", "role": "background"}
				],
				"target": {"resourceId": "DATA/OUT.PNG", "kind": "image"},
				"operations": [{
					"type": "menu-keying",
					"x": 12,
					"y": 18,
					"horizontal": true,
					"vertical": true
				}],
				"processing": {"algorithm": "special.menu-keying"}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "special-multi-source.json"
	);
	CHECK(specialized.mappings.size() == 1);
	CHECK(specialized.mappings.front().sources.size() == 2);
	CHECK(specialized.mappings.front().operations.size() == 1);
	CHECK(specialized.mappings.front().operations.front().horizontal);
	CHECK(
		specialized.mappings.front().processing.algorithm
		== "special.menu-keying"
	);

	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"mode": "replace",
				"scope": "resource",
				"sources": [{"category": "inputs", "file": "source"}],
				"target": {"resourceId": "DATA/OUT.PNG", "kind": "image"},
				"operations": [{"type": "flip", "input": "missing"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "invalid-mapping-role.json"
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"mode": "replace",
				"scope": "resource",
				"sources": [{"category": "inputs", "file": "source"}],
				"target": {"resourceId": "DATA/OUT.PNG", "kind": "image"},
				"operations": [{
					"type": "canvas",
					"width": 0,
					"height": 0
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "invalid-mapping-canvas.json"
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"mode": "alias",
				"scope": "resource",
				"target": {"resourceId": "DATA/OUT.PNG", "kind": "image"}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "invalid-generic-alias.json"
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "source",
					"source": {"path": "source.png"},
					"type": "image"
				}]
			}],
			"mappings": [{
				"action": "alias",
				"source": {"category": "inputs", "file": "source"},
				"target": {"resourceId": "DATA/OUT.PNG"}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [2]}
		})",
		directory / "invalid-legacy-alias.json"
	);
}

class TestGenerationEvents final : public HighResMvp::GenerationEventSink
{
public:
	void report(const HighResMvp::GenerationEvent & event) override
	{
		events.push_back(event);
	}

	std::vector<HighResMvp::GenerationEvent> events;
};

class CancelOnResourceGenerated final : public HighResMvp::GenerationEventSink
{
public:
	explicit CancelOnResourceGenerated(
		HighResPipeline::CancellationToken & cancellation
	)
		: cancellation(cancellation)
	{}

	void report(const HighResMvp::GenerationEvent & event) override
	{
		events.push_back(event);
		if(event.kind == HighResMvp::GenerationEventKind::RESOURCE_GENERATED)
			cancellation.cancel();
	}

	std::vector<HighResMvp::GenerationEvent> events;

private:
	HighResPipeline::CancellationToken & cancellation;
};

void testTransparentUpscaleAlphaMask(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory = directory / "transparent-preparation";
	std::filesystem::create_directories(testDirectory);
	const std::filesystem::path sourcePath = testDirectory / "source.png";
	writeRgbaPng(
		sourcePath,
		2,
		1,
		{
			255, 0, 0, 255,
			255, 0, 255, 0,
		}
	);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.output.directory = "output";
	job.output.resume = false;
	job.generation.scales = {2};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.generation.pipeline.reconstruct = HighResMvp::ReconstructMethod::NONE;
	job.generation.pipeline.downscale = HighResMvp::DownscaleMethod::AREA;

	HighResMvp::ManifestCategory category;
	category.id = "images";
	HighResMvp::ManifestInput input;
	input.id = "source";
	input.source.path = "source.png";
	input.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(std::move(input));
	job.categories.push_back(std::move(category));

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);

	const std::filesystem::path outputPath =
		testDirectory / "output/content/DATA2X/GENERIC/source.PNG";
	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::decodeImage(outputPath, output, error));
	CHECK(output.width == 4);
	CHECK(output.height == 2);
	const size_t transparentPixel = (1 * output.width + 3) * 4;
	CHECK(output.pixels[transparentPixel + 0] == 0);
	CHECK(output.pixels[transparentPixel + 1] == 0);
	CHECK(output.pixels[transparentPixel + 2] == 0);
	CHECK(output.pixels[transparentPixel + 3] == 0);
	const size_t opaqueEdgePixel = (1 * output.width + 1) * 4;
	const size_t transparentEdgePixel = (1 * output.width + 2) * 4;
	CHECK(output.pixels[opaqueEdgePixel + 3] == 255);
	CHECK(output.pixels[transparentEdgePixel + 3] == 0);

	// Diagonal binary edges are supersampled with xBRZ 4x and area-downscaled for 2x/3x.
	HighResMvp::DecodedImage diagonal;
	diagonal.width = 6;
	diagonal.height = 6;
	diagonal.pixels.assign(6 * 6 * 4, 0);
	for(uint32_t y = 0; y < diagonal.height; ++y)
	{
		for(uint32_t x = 0; x < diagonal.width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * diagonal.width + x) * 4;
			const bool opaque = x + y >= 5;
			diagonal.pixels[offset + 0] = 255;
			diagonal.pixels[offset + 1] = 255;
			diagonal.pixels[offset + 2] = 255;
			diagonal.pixels[offset + 3] = opaque ? 255 : 0;
		}
	}
	for(uint32_t scale : {2u, 3u, 4u})
	{
		std::vector<unsigned char> alpha;
		const uint32_t width = diagonal.width * scale;
		const uint32_t height = diagonal.height * scale;
		CHECK(HighResMvp::resizeAlphaXbrz(diagonal, width, height, alpha, error));
		CHECK(alpha.size() == static_cast<size_t>(width) * height);
		CHECK(alpha[0] == 0);
		CHECK(alpha[alpha.size() - 1] == 255);
		const bool hasAntialiasedDiagonal = std::any_of(
			alpha.begin(),
			alpha.end(),
			[](unsigned char value)
			{
				return value > 0 && value < 255;
			}
		);
		CHECK(hasAntialiasedDiagonal);
	}

	// Continuous alpha gradients fall back to bicubic to avoid xBRZ step banding.
	HighResMvp::DecodedImage gradient;
	gradient.width = 16;
	gradient.height = 2;
	gradient.pixels.assign(16 * 2 * 4, 255);
	for(uint32_t y = 0; y < gradient.height; ++y)
	{
		for(uint32_t x = 0; x < gradient.width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * gradient.width + x) * 4;
			gradient.pixels[offset + 3] = static_cast<unsigned char>(x * 17);
		}
	}
	std::vector<unsigned char> gradientXbrz;
	std::vector<unsigned char> gradientBicubic;
	CHECK(HighResMvp::resizeAlphaXbrz(gradient, 32, 4, gradientXbrz, error));
	CHECK(HighResMvp::resizeAlphaBicubic(gradient, 32, 4, gradientBicubic, error));
	CHECK(gradientXbrz == gradientBicubic);
}

void testDenoiseWithoutRealEsrgan(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory = directory / "denoise-without-realesrgan";
	std::filesystem::create_directories(testDirectory);
	std::vector<unsigned char> pixels(8 * 8 * 4);
	for(size_t pixel = 0; pixel < 8 * 8; ++pixel)
	{
		pixels[pixel * 4 + 0] = 120;
		pixels[pixel * 4 + 1] = 120;
		pixels[pixel * 4 + 2] = 120;
		pixels[pixel * 4 + 3] = 255;
	}
	const size_t sourceCenter = (4 * 8 + 4) * 4;
	pixels[sourceCenter + 0] = 128;
	pixels[sourceCenter + 1] = 128;
	pixels[sourceCenter + 2] = 128;
	writeRgbaPng(testDirectory / "source.png", 8, 8, pixels);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.output.directory = "output";
	job.output.resume = false;
	job.generation.scales = {4};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;

	HighResMvp::ManifestCategory category;
	category.id = "images";
	HighResMvp::ManifestInput input;
	input.id = "source";
	input.source.path = "source.png";
	input.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(std::move(input));
	job.categories.push_back(std::move(category));

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);

	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::decodeImage(
		testDirectory / "output/content/DATA4X/GENERIC/source.PNG",
		output,
		error
	));
	const size_t targetCenter = (16 * output.width + 16) * 4;
	CHECK(output.width == 32);
	CHECK(output.height == 32);
	CHECK(output.pixels[targetCenter + 0] < 128);
	CHECK(output.pixels[targetCenter + 3] == 255);
	const unsigned char denoisedCenter = output.pixels[targetCenter + 0];

	job.output.overwrite = true;
	job.generation.denoise.enabled = false;
	const HighResMvp::GenerationRunSummary disabledResult =
		service.run(job, {}, events, cancellation);
	CHECK(disabledResult.exitCode == 0);
	CHECK(HighResMvp::decodeImage(
		testDirectory / "output/content/DATA4X/GENERIC/source.PNG",
		output,
		error
	));
	CHECK(output.pixels[targetCenter + 0] > denoisedCenter);
	CHECK(output.pixels[targetCenter + 0] == 128);
}

void testTerrainSeamArbitraryResourceName(
	const std::filesystem::path & directory
)
{
	const std::filesystem::path testDirectory =
		directory / "terrain-seam-arbitrary-name";
	std::filesystem::create_directories(testDirectory);
	std::vector<unsigned char> pixels(16 * 16 * 4);
	for(uint32_t y = 0; y < 16; ++y)
	{
		for(uint32_t x = 0; x < 16; ++x)
		{
			const int pattern =
				static_cast<int>((x * 37 + y * 53 + x * y * 17) & 31U) - 16;
			const size_t offset = (static_cast<size_t>(y) * 16 + x) * 4;
			pixels[offset + 0] =
				static_cast<unsigned char>(std::clamp(80 + pattern, 0, 255));
			pixels[offset + 1] =
				static_cast<unsigned char>(std::clamp(130 + pattern * 2, 0, 255));
			pixels[offset + 2] =
				static_cast<unsigned char>(std::clamp(60 - pattern / 2, 0, 255));
			pixels[offset + 3] = 255;
		}
	}
	writeRgbaPng(testDirectory / "custom_surface.png", 16, 16, pixels);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.manifestVersion = 1;
	job.output.directory = "output";
	job.output.resume = false;
	job.generation.scales = {2};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;

	HighResMvp::ManifestCategory category;
	category.id = "custom-terrain";
	category.algorithm = HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD;
	HighResMvp::ManifestInput input;
	input.id = "surface";
	input.source.path = "custom_surface.png";
	input.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(std::move(input));
	job.categories.push_back(std::move(category));

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);

	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::decodeImage(
		testDirectory / "output/content/DATA2X/GENERIC/custom_surface.PNG",
		output,
		error
	));
	CHECK(output.width == 32);
	CHECK(output.height == 32);
}

void testTypedGenerationService(const std::filesystem::path & directory)
{
	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.manifestVersion = 1;
	job.output.directory = "typed-output";
	job.generation.scales = {4};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;

	HighResMvp::ManifestCategory category;
	category.id = "category";
	HighResMvp::ManifestInput input;
	input.id = "file";
	input.source.path = "missing.png";
	input.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode != 0);
	CHECK(!events.events.empty());
	CHECK(events.events.back().kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE);
}

void testArchiveInputWithoutDiskCache(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory = directory / "archive-input";
	std::filesystem::create_directories(testDirectory);
	writeBytes(
		testDirectory / "DATA.LOD",
		makeLod("ARCHER.PCX", makePcx())
	);

	HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "inputs",
				"files": [{
					"id": "archer",
					"source": {
						"path": "DATA.LOD",
						"entry": "DATA/CREATURES/ARCHER.PCX"
					},
					"type": "image"
				}]
			}],
			"output": {
				"directory": "output"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "manifest.json"
	);
	job.categories.front().files.front().source.path =
		(testDirectory / "DATA.LOD").generic_string();

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);
	CHECK(result.generated == 1);

	const std::filesystem::path outputDirectory =
		testDirectory / "output";
	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::decodeImage(
		outputDirectory / "content/DATA2X/CREATURES/ARCHER.PNG",
		output,
		error
	));
	CHECK(output.width == 4);
	CHECK(output.height == 4);
	CHECK(!std::filesystem::exists(outputDirectory / ".cache"));
	CHECK(!std::filesystem::exists(outputDirectory / ".work"));
}

void testGenericMappingExecution(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory = directory / "generic-mapping-execution";
	std::filesystem::create_directories(testDirectory);

	writeRgbaPng(
		testDirectory / "background.png",
		2,
		2,
		{
			0, 255, 0, 255,
			0, 255, 0, 255,
			0, 255, 0, 255,
			0, 255, 0, 255,
		}
	);
	writeRgbaPng(
		testDirectory / "foreground.png",
		3,
		3,
		{
			255, 255, 255, 255,
			255, 255, 255, 255,
			255, 255, 255, 255,
			255, 255, 255, 255,
			255, 0, 0, 255,
			255, 255, 255, 255,
			255, 255, 255, 255,
			255, 255, 255, 255,
			255, 255, 255, 255,
		}
	);
	writeRgbaPng(
		testDirectory / "mask.png",
		2,
		2,
		{
			0, 0, 0, 0,
			255, 255, 255, 255,
			0, 0, 0, 0,
			255, 255, 255, 255,
		}
	);
	writeBytes(testDirectory / "animation.def", makeDef());
	std::filesystem::create_directories(
		testDirectory / "DATA/MAPPED"
	);
	writeRgbaPng(
		testDirectory / "DATA/MAPPED/RESOURCE.PNG",
		1,
		1,
		{
			255, 255, 0, 255,
		}
	);

	HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [
				{
					"id": "selected",
					"files": [{
						"id": "selected-background",
						"source": {"path": "background.png"},
						"type": "image"
					},
					{
						"id": "mapped-resource",
						"source": {"path": "DATA/MAPPED/RESOURCE.PNG"},
						"type": "image"
					}]
				},
				{
					"id": "inputs",
					"algorithm": "skip",
					"files": [
						{
							"id": "background",
							"source": {"path": "background.png"},
							"type": "image"
						},
						{
							"id": "foreground",
							"source": {"path": "foreground.png"},
							"type": "image"
						},
						{
							"id": "mask",
							"source": {"path": "mask.png"},
							"type": "image"
						},
						{
							"id": "animation",
							"source": {"path": "animation.def"},
							"type": "animation"
						}
					]
				}
			],
			"mappings": [
				{
					"id": "resource-mapping",
					"mode": "replace",
					"scope": "resource",
					"sources": [{
						"category": "inputs",
						"file": "foreground"
					}],
					"target": {
						"resourceId": "DATA/MAPPED/RESOURCE.PNG",
						"kind": "image"
					},
					"operations": [{
						"type": "crop",
						"x": 1,
						"y": 1,
						"width": 1,
						"height": 1
					}]
				},
				{
					"id": "compose-mapping",
					"mode": "compose",
					"scope": "resource",
					"sources": [
						{
							"category": "inputs",
							"file": "background",
							"role": "background"
						},
						{
							"category": "inputs",
							"file": "foreground",
							"role": "foreground"
						}
					],
					"target": {
						"resourceId": "DATA/MAPPED/COMPOSITE.PNG",
						"kind": "image",
						"canvas": {
							"width": 2,
							"height": 2,
							"left": 0,
							"top": 0
						}
					},
					"operations": [
						{
							"type": "cutout",
							"input": "foreground",
							"threshold": 20
						},
						{
							"type": "composite",
							"input": "foreground",
							"guide": "background"
						}
					],
					"metadata": {
						"purpose": "composition-test"
					}
				},
				{
					"id": "precomposed-mapping",
					"mode": "compose",
					"scope": "resource",
					"scales": [4],
					"sources": [
						{
							"category": "inputs",
							"file": "background",
							"role": "source"
						},
						{
							"category": "inputs",
							"file": "mask",
							"role": "mask"
						}
					],
					"target": {
						"resourceId": "DATA/MAPPED/PRECOMPOSED.PNG",
						"kind": "image"
					},
					"operations": [
						{
							"type": "fit",
							"input": "source",
							"fit": "contain",
							"width": 1,
							"height": 1,
							"scaleWithOutput": true
						},
						{
							"type": "fit",
							"input": "mask",
							"fit": "contain",
							"width": 1,
							"height": 1,
							"scaleWithOutput": true
						},
						{
							"type": "mask",
							"input": "source",
							"guide": "mask"
						}
					],
					"processing": {
						"algorithm": "precomposed"
					}
				},
				{
					"id": "frame-mapping",
					"mode": "replace",
					"scope": "frame",
					"sources": [{
						"category": "inputs",
						"file": "animation",
						"groupIndex": 0,
						"frameIndex": 0
					}],
					"target": {
						"resourceId": "SPRITES/MAPPED.DEF",
						"kind": "animation",
						"groupIndex": 1,
						"frameIndex": 3
					}
				}
			],
			"output": {
				"directory": "mapping-output",
				"contentDirectory": "content"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "mapping.json"
	);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	if(result.exitCode != 0)
	{
		for(const HighResMvp::GenerationEvent & event : events.events)
		{
			if(event.kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE
				|| event.kind == HighResMvp::GenerationEventKind::WARNING)
			{
				std::cerr << event.message << '\n';
			}
		}
	}
	CHECK(result.exitCode == 0);
	std::optional<size_t> progressTotal;
	size_t lastCompleted = 0;
	for(const HighResMvp::GenerationEvent & event : events.events)
	{
		if(event.kind != HighResMvp::GenerationEventKind::PROGRESS
			|| event.stage != "Run")
			continue;
		CHECK(event.total > 0);
		if(!progressTotal)
		{
			CHECK(event.completed == 0);
			progressTotal = event.total;
		}
		else
		{
			CHECK(event.total == *progressTotal);
			CHECK(event.completed == lastCompleted + 1);
		}
		lastCompleted = event.completed;
	}
	CHECK(progressTotal.has_value());
	CHECK(lastCompleted == *progressTotal);

	const std::filesystem::path output = testDirectory / "mapping-output/content";
	CHECK(!std::filesystem::is_regular_file(output / "INPUT/background.PNG"));
	CHECK(!std::filesystem::is_regular_file(output / "INPUT/foreground.PNG"));
	CHECK(!std::filesystem::is_regular_file(output / "SPRITES2X/INPUT.JSON"));
	HighResMvp::DecodedImage resource;
	std::string error;
	CHECK(HighResMvp::decodeImage(
		output / "DATA2X/MAPPED/RESOURCE.PNG",
		resource,
		error
	));
	CHECK(resource.width == 2);
	CHECK(resource.height == 2);
	CHECK(resource.pixels.at(0) > 240);
	CHECK(resource.pixels.at(1) < 16);
	CHECK(resource.pixels.at(2) < 16);

	HighResMvp::DecodedImage composite;
	CHECK(HighResMvp::decodeImage(
		output / "DATA2X/MAPPED/COMPOSITE.PNG",
		composite,
		error
	));
	CHECK(composite.width == 4);
	CHECK(composite.height == 4);
	const size_t compositeCenter = (2 * composite.width + 2) * 4;
	CHECK(composite.pixels.at(compositeCenter + 0) > 240);
	CHECK(composite.pixels.at(compositeCenter + 1) < 16);
	CHECK(composite.pixels.at(compositeCenter + 2) < 16);
	CHECK(composite.pixels.at(compositeCenter + 3) == 255);

	HighResMvp::DecodedImage precomposed;
	CHECK(HighResMvp::decodeImage(
		output / "DATA4X/MAPPED/PRECOMPOSED.PNG",
		precomposed,
		error
	));
	CHECK(precomposed.width == 4);
	CHECK(precomposed.height == 4);
	CHECK(precomposed.pixels.at(0 * 4 + 3) == 0);
	CHECK(precomposed.pixels.at((0 * 4 + 3) * 4 + 3) == 255);
	CHECK(precomposed.pixels.at((0 * 4 + 3) * 4 + 1) > 240);

	HighResMvp::DecodedImage frame;
	CHECK(HighResMvp::decodeImage(
		output / "SPRITES2X/MAPPED/001_00003.PNG",
		frame,
		error
	));
	CHECK(frame.width == 4);
	CHECK(frame.height == 4);
	const std::filesystem::path layoutPath =
		output / "SPRITES2X/MAPPED.JSON";
	CHECK(std::filesystem::is_regular_file(layoutPath));
	std::ifstream layoutFile(layoutPath);
	const std::string layoutText{
		std::istreambuf_iterator<char>(layoutFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(layoutText.find("\"frame\": 3") != std::string::npos);
	CHECK(layoutText.find("\"group\": 1") != std::string::npos);
	const std::filesystem::path mappingsPath =
		testDirectory / "mapping-output/generation-mappings.json";
	CHECK(std::filesystem::is_regular_file(mappingsPath));
	std::ifstream mappingsFile(mappingsPath);
	const std::string mappingsText{
		std::istreambuf_iterator<char>(mappingsFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(mappingsText.find("\"purpose\":\"composition-test\"") != std::string::npos);

	writeRgbaPng(
		testDirectory / "background.png",
		2,
		2,
		{
			0, 0, 255, 255,
			0, 0, 255, 255,
			0, 0, 255, 255,
			0, 0, 255, 255,
		}
	);
	job.output.resume = true;
	job.output.overwrite = false;
	TestGenerationEvents resumedEvents;
	const HighResMvp::GenerationRunSummary resumed =
		service.run(job, {}, resumedEvents, cancellation);
	CHECK(resumed.exitCode == 0);
	CHECK(HighResMvp::decodeImage(
		output / "DATA4X/MAPPED/PRECOMPOSED.PNG",
		precomposed,
		error
	));
	CHECK(precomposed.pixels.at(3) == 0);
	const size_t resumedRight = (0 * 4 + 3) * 4;
	CHECK(precomposed.pixels.at(resumedRight + 1) > 240);
	CHECK(precomposed.pixels.at(resumedRight + 2) < 16);
	CHECK(precomposed.pixels.at(resumedRight + 3) == 255);
}

void testPartialFrameMappingKeepsWholeAnimation(
	const std::filesystem::path & directory
)
{
	const std::filesystem::path testDirectory =
		directory / "partial-frame-mapping";
	std::filesystem::create_directories(testDirectory);
	writeBytes(testDirectory / "ANIMATION.DEF", makeDef(2));
	writeRgbaPng(
		testDirectory / "foreground.png",
		2,
		2,
		{
			255, 0, 0, 255,
			0, 255, 0, 255,
			0, 0, 255, 255,
			255, 255, 255, 255,
		}
	);

	const HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [
				{
					"id": "Selected",
					"files": [{
						"id": "animation",
						"source": {"path": "ANIMATION.DEF"},
						"type": "animation"
					}]
				},
				{
					"id": "selected",
					"files": []
				},
				{
					"id": "inputs",
					"algorithm": "skip",
					"files": [{
						"id": "foreground",
						"source": {"path": "foreground.png"},
						"type": "image"
					}]
				}
			],
			"mappings": [{
				"id": "replace-first-frame",
				"mode": "replace",
				"scope": "frame",
				"sources": [{
					"category": "inputs",
					"file": "foreground"
				}],
				"target": {
					"category": "selected",
					"resourceId": "SPRITES/ANIMATION.DEF",
					"kind": "animation",
					"groupIndex": 0,
					"frameIndex": 0
				}
			}],
			"output": {
				"directory": "output",
				"contentDirectory": "content"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "manifest.json"
	);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	if(result.exitCode != 0)
	{
		for(const HighResMvp::GenerationEvent & event : events.events)
		{
			if(event.kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE
				|| event.kind == HighResMvp::GenerationEventKind::WARNING)
			{
				std::cerr << event.message << '\n';
			}
		}
	}
	CHECK(result.exitCode == 0);

	const std::filesystem::path output = testDirectory / "output/content";
	const std::filesystem::path layoutPath =
		output / "SPRITES2X/ANIMATION.JSON";
	CHECK(std::filesystem::is_regular_file(layoutPath));
	CHECK(std::filesystem::is_regular_file(
		output / "SPRITES2X/ANIMATION/000_00000.PNG"
	));
	CHECK(std::filesystem::is_regular_file(
		output / "SPRITES2X/ANIMATION/000_00001.PNG"
	));

	std::ifstream layoutFile(layoutPath);
	const std::string layout{
		std::istreambuf_iterator<char>(layoutFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(layout.find("000_00000.PNG") != std::string::npos);
	CHECK(layout.find("000_00001.PNG") != std::string::npos);

	// The mapped frame replaces frame 0 in place: total units equal the 2 animation frames, not 3.
	CHECK(result.generated == 2);
	CHECK(result.skipped == 0);
	size_t maxCompleted = 0;
	size_t reportedTotal = 0;
	for(const HighResMvp::GenerationEvent & event : events.events)
	{
		if(event.kind == HighResMvp::GenerationEventKind::PROGRESS
			&& event.stage == "Run")
		{
			reportedTotal = event.total;
			maxCompleted = (std::max)(maxCompleted, event.completed);
		}
	}
	CHECK(reportedTotal == 2);
	CHECK(maxCompleted == 2);

	// Re-running with force must keep the mapped frame instead of overwriting it with the raw DEF frame.
	TestGenerationEvents forcedEvents;
	HighResMvp::GenerationRunOptions forcedOptions;
	forcedOptions.force = true;
	const HighResMvp::GenerationRunSummary forced =
		service.run(job, forcedOptions, forcedEvents, cancellation);
	CHECK(forced.exitCode == 0);
	CHECK(forced.generated == 2);
	CHECK(forced.skipped == 0);
	HighResMvp::DecodedImage forcedFrame0;
	std::string decodeError;
	CHECK(HighResMvp::decodeImage(
		output / "SPRITES2X/ANIMATION/000_00000.PNG",
		forcedFrame0,
		decodeError
	));
	CHECK(forcedFrame0.pixels.size() >= 4);
	CHECK(forcedFrame0.pixels[0] > 200);
	CHECK(forcedFrame0.pixels[1] < 50);
	CHECK(forcedFrame0.pixels[2] < 50);
}

void testNestedAnimationLayout(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory =
		directory / "nested-animation-layout";
	const std::filesystem::path animationDirectory =
		testDirectory / "SPRITES/HOTA/COVE/TOWN/BUILDINGS";
	std::filesystem::create_directories(animationDirectory);
	writeBytes(animationDirectory / "TBCVHALL.DEF", makeDef());

	const HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "cove-town",
				"pack": {
					"path": "content.zip",
					"format": "zip",
					"deterministic": true
				},
				"files": [{
					"id": "hall",
					"source": {
						"path": "SPRITES/HOTA/COVE/TOWN/BUILDINGS/TBCVHALL.DEF"
					},
					"type": "animation"
				}]
			}],
			"output": {
				"directory": "output",
				"contentDirectory": "content"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "manifest.json"
	);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);

	const std::filesystem::path packPath =
		testDirectory / "output/content.zip";
	HighResMvp::ZipArchiveEntries entries;
	std::string packError;
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));

	const std::string layoutPath =
		"SPRITES2X/HOTA/COVE/TOWN/BUILDINGS/TBCVHALL.JSON";
	const std::string framePath =
		"SPRITES2X/HOTA/COVE/TOWN/BUILDINGS/TBCVHALL/000_00000.PNG";
	CHECK(entries.contains(layoutPath));
	CHECK(entries.contains(framePath));

	std::string layout{
		entries.at(layoutPath).begin(),
		entries.at(layoutPath).end()
	};
	CHECK(layout.find(
		"\"basepath\": \"HOTA/COVE/TOWN/BUILDINGS/\""
	) != std::string::npos);
	CHECK(layout.find("\"file\": \"TBCVHALL/000_00000.PNG\"") != std::string::npos);

	const std::string basepathLine =
		"  \"basepath\": \"HOTA/COVE/TOWN/BUILDINGS/\",\n";
	const size_t basepathOffset = layout.find(basepathLine);
	CHECK(basepathOffset != std::string::npos);
	layout.erase(basepathOffset, basepathLine.size());
	entries[layoutPath] = std::vector<unsigned char>{
		layout.begin(),
		layout.end()
	};
	std::vector<HighResMvp::ZipEntry> packEntries;
	for(const auto & [path, bytes] : entries)
		packEntries.push_back({path, bytes});
	CHECK(HighResMvp::writeDeterministicZip(
		packPath,
		std::move(packEntries),
		packError
	));

	TestGenerationEvents resumedEvents;
	const HighResMvp::GenerationRunSummary resumed =
		service.run(job, {}, resumedEvents, cancellation);
	CHECK(resumed.exitCode == 0);
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	layout.assign(entries.at(layoutPath).begin(), entries.at(layoutPath).end());
	CHECK(layout.find(
		"\"basepath\": \"HOTA/COVE/TOWN/BUILDINGS/\""
	) != std::string::npos);
}

void testCategoryPackMapping(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory = directory / "category-pack-mapping";
	std::filesystem::create_directories(testDirectory);
	writeRgbaPng(
		testDirectory / "source.png",
		2,
		2,
		{
			255, 0, 0, 255,
			0, 255, 0, 255,
			0, 0, 255, 255,
			255, 255, 255, 255,
		}
	);

	const HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [
				{
					"id": "inputs",
					"algorithm": "skip",
					"files": [{
						"id": "source",
						"source": {"path": "source.png"},
						"type": "image"
					}]
				},
				{
					"id": "packed",
					"pack": {
						"path": "mods/packed/content.zip",
						"format": "zip",
						"deterministic": true
					},
					"files": []
				}
			],
			"mappings": [{
				"id": "packed-mapping",
				"mode": "replace",
				"scope": "resource",
				"sources": [{
					"category": "inputs",
					"file": "source"
				}],
				"target": {
					"category": "packed",
					"resourceId": "DATA/PACKED/IMAGE.PNG",
					"kind": "image"
				}
			}],
			"output": {
				"directory": "pack-output",
				"contentDirectory": "content"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "pack.json"
	);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);

	const std::filesystem::path output =
		testDirectory / "pack-output";
	CHECK(!std::filesystem::is_regular_file(
		output / "content/DATA2X/PACKED/IMAGE.PNG"
	));
	const std::filesystem::path packPath =
		output / "mods/packed/content.zip";
	CHECK(std::filesystem::is_regular_file(packPath));
	CHECK(!std::filesystem::exists(output / "mods/packed/content"));
	std::ifstream modFile(output / "mod.json");
	const std::string modJson{
		std::istreambuf_iterator<char>(modFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(modJson.find("\"modType\"") != std::string::npos);
	CHECK(modJson.find("\"id\"") == std::string::npos);
	CHECK(modJson.find("\"filesystem\"") == std::string::npos);
	std::ifstream submodFile(output / "mods/packed/mod.json");
	const std::string submodJson{
		std::istreambuf_iterator<char>(submodFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(submodJson.find("\"modType\"") != std::string::npos);
	CHECK(submodJson.find("\"id\"") == std::string::npos);
	CHECK(submodJson.find("packed") != std::string::npos);
	const auto packEvent = std::find_if(
		events.events.begin(),
		events.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind == HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	);
	CHECK(packEvent != events.events.end());
	CHECK(packEvent->assetId == "packed");
	CHECK(packEvent->category == "packed");
	CHECK(packEvent->resourceType == "zip");
	CHECK(packEvent->durationMs >= 0);
	CHECK(packEvent->commitUs >= 0);
	CHECK(packEvent->sourceBytes > 0);
	CHECK(packEvent->outputBytes > 0);
	CHECK(
		packEvent->sourceArchive
		== (output / "mods/packed/content").lexically_normal().generic_string()
	);

	std::ifstream pack(packPath, std::ios::binary);
	const std::string bytes{
		std::istreambuf_iterator<char>(pack),
		std::istreambuf_iterator<char>()
	};
	pack.close();
	CHECK(bytes.find("DATA2X/PACKED/IMAGE.PNG") != std::string::npos);

	TestGenerationEvents resumedEvents;
	const HighResMvp::GenerationRunSummary resumed =
		service.run(job, {}, resumedEvents, cancellation);
	CHECK(resumed.exitCode == 0);
	CHECK(resumed.generated == 0);
	CHECK(resumed.skipped == 1);
	CHECK(std::none_of(
		resumedEvents.events.begin(),
		resumedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	));
	std::ifstream resumedPack(packPath, std::ios::binary);
	const std::string resumedBytes{
		std::istreambuf_iterator<char>(resumedPack),
		std::istreambuf_iterator<char>()
	};
	resumedPack.close();
	CHECK(resumedBytes == bytes);

	TestGenerationEvents forcedEvents;
	HighResMvp::GenerationRunOptions forcedOptions;
	forcedOptions.force = true;
	const HighResMvp::GenerationRunSummary forced =
		service.run(job, forcedOptions, forcedEvents, cancellation);
	CHECK(forced.exitCode == 0);
	CHECK(forced.generated == 1);
	CHECK(forced.skipped == 0);
	CHECK(std::any_of(
		forcedEvents.events.begin(),
		forcedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	));
	std::ifstream forcedPack(packPath, std::ios::binary);
	const std::string forcedBytes{
		std::istreambuf_iterator<char>(forcedPack),
		std::istreambuf_iterator<char>()
	};
	CHECK(forcedBytes == bytes);
}

void testNestedCategoryPackPaths(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory =
		directory / "nested-category-pack-paths";
	std::filesystem::create_directories(testDirectory);
	for(const char * name : {"root.png", "parent.png", "child.png", "deep.png"})
	{
		writeRgbaPng(
			testDirectory / name,
			2,
			2,
			{
				255, 0, 0, 255,
				0, 255, 0, 255,
				0, 0, 255, 255,
				255, 255, 255, 255,
			}
		);
	}

	const HighResMvp::GenerationJob job = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [
				{
					"id": "root",
					"pack": {"path": "content.zip"},
					"files": [{
						"id": "root-file",
						"source": {"path": "root.png"},
						"type": "image"
					}]
				},
				{
					"id": "parent",
					"pack": {"path": "Mods/parent/content.zip"},
					"files": [{
						"id": "parent-file",
						"source": {"path": "parent.png"},
						"type": "image"
					}]
				},
				{
					"id": "child",
					"pack": {"path": "Mods/parent/Mods/child/content.zip"},
					"files": [{
						"id": "child-file",
						"source": {"path": "child.png"},
						"type": "image"
					}]
				},
				{
					"id": "deep",
					"pack": {
						"path": "Mods/\u672c\u4f53/Mods/\u57ce\u9547/Mods/\u751f\u7269\u80cc\u666f\u2603/content.zip"
					},
					"files": [{
						"id": "deep-file",
						"source": {"path": "deep.png"},
						"type": "image"
					}]
				}
			],
			"output": {
				"directory": "output",
				"contentDirectory": "content"
			},
			"generation": {
				"scales": [2],
				"pipeline": {
					"upscale": "none",
					"reconstruct": "none",
					"downscale": "area"
				}
			}
		})",
		testDirectory / "nested-pack.json"
	);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	if(result.exitCode != 0)
	{
		std::string message = "nested category pack run failed";
		for(const HighResMvp::GenerationEvent & event : events.events)
		{
			if(event.kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE
				|| event.kind == HighResMvp::GenerationEventKind::WARNING
				|| event.kind == HighResMvp::GenerationEventKind::LOG)
			{
				message += "\n" + event.stage + ": " + event.message;
			}
		}
		throw TestFailure(message);
	}
	CHECK(result.exitCode == 0);

	const std::filesystem::path output = testDirectory / "output";
	CHECK(std::filesystem::is_regular_file(output / "content.zip"));
	CHECK(std::filesystem::is_regular_file(
		output / "Mods/parent/content.zip"
	));
	CHECK(std::filesystem::is_regular_file(
		output / "Mods/parent/mod.json"
	));
	CHECK(std::filesystem::is_regular_file(
		output / "Mods/parent/Mods/child/content.zip"
	));
	CHECK(std::filesystem::is_regular_file(
		output / "Mods/parent/Mods/child/mod.json"
	));
	const std::filesystem::path deepRoot =
		output / L"Mods" / L"\u672c\u4f53" / L"Mods" / L"\u57ce\u9547"
		/ L"Mods" / L"\u751f\u7269\u80cc\u666f\u2603";
	CHECK(std::filesystem::is_regular_file(deepRoot / "content.zip"));
	CHECK(std::filesystem::is_regular_file(deepRoot / "mod.json"));
	CHECK(std::filesystem::is_regular_file(
		deepRoot.parent_path().parent_path() / "mod.json"
	));
	CHECK(std::filesystem::is_regular_file(
		deepRoot.parent_path().parent_path().parent_path().parent_path()
			/ "mod.json"
	));

	std::ifstream rootModFile(output / "mod.json");
	const std::string rootModJson{
		std::istreambuf_iterator<char>(rootModFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(rootModJson.find("content.zip") != std::string::npos);
	CHECK(rootModJson.find("Mods/parent") == std::string::npos);
}

void testCategoryPackResume(const std::filesystem::path & directory)
{
	const std::filesystem::path testDirectory =
		directory / "category-pack-resume";
	std::filesystem::create_directories(testDirectory);
	writeRgbaPng(
		testDirectory / "source.png",
		2,
		2,
		{
			255, 0, 0, 255,
			0, 255, 0, 255,
			0, 0, 255, 255,
			255, 255, 255, 255,
		}
	);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.output.directory = "output";
	job.output.resume = true;
	job.output.overwrite = false;
	job.generation.scales = {2};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.generation.pipeline.reconstruct = HighResMvp::ReconstructMethod::NONE;
	job.generation.pipeline.downscale = HighResMvp::DownscaleMethod::AREA;

	HighResMvp::ManifestCategory category;
	category.id = "packed";
	category.pack = HighResMvp::ManifestPack{
		"mods/packed/content.zip",
		HighResMvp::ArchiveFormat::ZIP,
		true,
	};
	HighResMvp::ManifestInput source;
	source.id = "source";
	source.source.path = "source.png";
	source.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(source);
	job.categories.push_back(category);

	HighResMvp::LocalGenerationService service;
	HighResPipeline::CancellationToken cancellation;

	TestGenerationEvents firstEvents;
	const HighResMvp::GenerationRunSummary first =
		service.run(job, {}, firstEvents, cancellation);
	CHECK(first.exitCode == 0);
	CHECK(first.generated == 1);

	const std::filesystem::path packPath =
		testDirectory / "output/mods/packed/content.zip";
	CHECK(std::filesystem::is_regular_file(packPath));
	const std::vector<unsigned char> firstPack = readBytes(packPath);
	CHECK(!firstPack.empty());

	TestGenerationEvents resumedEvents;
	const HighResMvp::GenerationRunSummary resumed =
		service.run(job, {}, resumedEvents, cancellation);
	CHECK(resumed.exitCode == 0);
	CHECK(resumed.generated == 0);
	CHECK(resumed.skipped >= 1);
	CHECK(std::none_of(
		resumedEvents.events.begin(),
		resumedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	));
	CHECK(readBytes(packPath) == firstPack);

	const std::string unchangedPath = "DATA2X/UNCHANGED.PNG";
	HighResMvp::ZipArchiveEntries entries;
	std::string packError;
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	std::vector<std::string> originalPaths;
	for(const auto & [path, bytes] : entries)
		originalPaths.push_back(path);
	entries[unchangedPath] = {1, 2, 3};
	std::vector<HighResMvp::ZipEntry> packEntries;
	for(const auto & [path, bytes] : entries)
		packEntries.push_back({path, bytes});
	CHECK(HighResMvp::writeDeterministicZip(
		packPath,
		std::move(packEntries),
		packError
	));

	job.output.overwrite = true;
	TestGenerationEvents overwrittenEvents;
	const HighResMvp::GenerationRunSummary overwritten =
		service.run(job, {}, overwrittenEvents, cancellation);
	CHECK(overwritten.exitCode == 0);
	CHECK(overwritten.generated == 1);
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	CHECK(entries.contains(unchangedPath));
	CHECK(std::all_of(
		originalPaths.begin(),
		originalPaths.end(),
		[&entries](const std::string & path)
		{
			return entries.contains(path);
		}
	));
	job.output.overwrite = false;

	writeBytes(
		testDirectory / "invalid.png",
		{0x01, 0x02, 0x03}
	);
	HighResMvp::ManifestInput invalid;
	invalid.id = "invalid";
	invalid.source.path = "invalid.png";
	invalid.type = HighResMvp::ManifestInputType::IMAGE;
	job.categories.front().files.push_back(std::move(invalid));
	job.execution.continueOnError = true;

	TestGenerationEvents failedEvents;
	const HighResMvp::GenerationRunSummary failed =
		service.run(job, {}, failedEvents, cancellation);
	CHECK(failed.exitCode != 0);
	CHECK(failed.failed > 0);
	CHECK(std::none_of(
		failedEvents.events.begin(),
		failedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	));
	const std::vector<unsigned char> originalPack = readBytes(packPath);
	CHECK(readBytes(packPath) == originalPack);
}

void testCategoryPackCancellationResume(
	const std::filesystem::path & directory
)
{
	const std::filesystem::path testDirectory =
		directory / "category-pack-cancellation-resume";
	std::filesystem::create_directories(testDirectory);
	writeRgbaPng(
		testDirectory / "first.png",
		2,
		2,
		{
			255, 0, 0, 255,
			0, 255, 0, 255,
			0, 0, 255, 255,
			255, 255, 255, 255,
		}
	);
	writeRgbaPng(
		testDirectory / "second.png",
		2,
		2,
		{
			255, 255, 0, 255,
			0, 255, 255, 255,
			255, 0, 255, 255,
			0, 0, 0, 255,
		}
	);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.output.directory = "output";
	job.output.resume = true;
	job.output.overwrite = false;
	job.generation.scales = {2};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.generation.pipeline.reconstruct = HighResMvp::ReconstructMethod::NONE;
	job.generation.pipeline.downscale = HighResMvp::DownscaleMethod::AREA;

	HighResMvp::ManifestCategory category;
	category.id = "packed";
	category.pack = HighResMvp::ManifestPack{
		"content.zip",
		HighResMvp::ArchiveFormat::ZIP,
		true,
	};
	HighResMvp::ManifestInput first;
	first.id = "first";
	first.source.path = "first.png";
	first.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(first);
	job.categories.push_back(category);

	HighResMvp::LocalGenerationService service;
	HighResPipeline::CancellationToken cancellation;
	TestGenerationEvents initialEvents;
	const HighResMvp::GenerationRunSummary initial =
		service.run(job, {}, initialEvents, cancellation);
	CHECK(initial.exitCode == 0);
	CHECK(initial.generated == 1);
	const auto firstGenerated = std::find_if(
		initialEvents.events.begin(),
		initialEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::RESOURCE_GENERATED;
		}
	);
	CHECK(firstGenerated != initialEvents.events.end());
	CHECK(!firstGenerated->resourcePath.empty());
	const std::string firstPath = firstGenerated->resourcePath;

	const std::filesystem::path packPath =
		testDirectory / "output/content.zip";
	HighResMvp::ZipArchiveEntries entries;
	std::string packError;
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	CHECK(entries.contains(firstPath));

	HighResMvp::ManifestInput second;
	second.id = "second";
	second.source.path = "second.png";
	second.type = HighResMvp::ManifestInputType::IMAGE;
	job.categories.front().files.push_back(std::move(second));

	HighResPipeline::CancellationToken interruptedCancellation;
	CancelOnResourceGenerated interruptedEvents(interruptedCancellation);
	const HighResMvp::GenerationRunSummary interrupted = service.run(
		job,
		{},
		interruptedEvents,
		interruptedCancellation
	);
	CHECK(interrupted.exitCode == 130);
	CHECK(interrupted.cancelled);
	const auto secondGenerated = std::find_if(
		interruptedEvents.events.begin(),
		interruptedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::RESOURCE_GENERATED;
		}
	);
	CHECK(secondGenerated != interruptedEvents.events.end());
	CHECK(!secondGenerated->resourcePath.empty());
	const std::string secondPath = secondGenerated->resourcePath;
	CHECK(std::filesystem::is_directory(testDirectory / "output/.work"));
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	CHECK(!entries.contains(secondPath));

	TestGenerationEvents resumedEvents;
	const HighResMvp::GenerationRunSummary resumed =
		service.run(job, {}, resumedEvents, cancellation);
	CHECK(resumed.exitCode == 0);
	CHECK(resumed.generated == 0);
	CHECK(resumed.skipped >= 2);
	CHECK(!std::filesystem::exists(testDirectory / "output/.work"));
	CHECK(HighResMvp::readZipArchive(packPath, entries, packError));
	CHECK(entries.contains(firstPath));
	CHECK(entries.contains(secondPath));
	CHECK(std::any_of(
		resumedEvents.events.begin(),
		resumedEvents.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind
				== HighResMvp::GenerationEventKind::PACK_GENERATED;
		}
	));
}

void testWorkerProtocol()
{
	const std::string hello = HighResMvp::generationHelloToJson();
	CHECK(hello.find("\"type\":\"hello\"") != std::string::npos);
	CHECK(hello.find("\"protocolVersion\":1") != std::string::npos);
	CHECK(hello.find("\"manifest\"") != std::string::npos);
	CHECK(hello.find("\"diffbir\"") == std::string::npos);
	CHECK(hello.find("\"mapping\"") != std::string::npos);
	CHECK(hello.find("\"progressEta\"") != std::string::npos);
	CHECK(hello.find("\"resourceMetrics\"") != std::string::npos);
	CHECK(hello.find("\"performanceMetrics\"") != std::string::npos);

	const std::string helloAck = HighResMvp::generationHelloAckToJson();
	CHECK(helloAck.find("\"type\":\"helloAck\"") != std::string::npos);
	CHECK(helloAck.find("\"protocolVersion\":1") != std::string::npos);

	const std::string progress = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::PROGRESS,
			"Upscale",
			"asset",
			{},
			1,
			2,
			4,
			1234,
		}
	);
	CHECK(progress.find("\"type\":\"progress\"") != std::string::npos);
	CHECK(progress.find("\"completed\":1") != std::string::npos);
	CHECK(progress.find("\"scale\":4") != std::string::npos);
	CHECK(progress.find("\"remainingMs\":1234") != std::string::npos);

	const std::string resource = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::RESOURCE_GENERATED,
			"Commit",
			"asset",
			{},
			1,
			1,
			4,
			std::nullopt,
			"content/DATA4X/ASSET.PNG",
			125,
			2048,
			4096,
			"abc123",
			10,
			20,
			30,
			40,
			50,
			60,
			70,
			80,
			90,
			"source/ASSET.PCX",
		}
	);
	CHECK(resource.find("\"type\":\"resource\"") != std::string::npos);
	CHECK(resource.find("\"output\":\"content/DATA4X/ASSET.PNG\"") != std::string::npos);
	CHECK(resource.find("\"durationMs\":125") != std::string::npos);
	CHECK(resource.find("\"sourceBytes\":2048") != std::string::npos);
	CHECK(resource.find("\"outputBytes\":4096") != std::string::npos);
	CHECK(resource.find("\"contentHash\":\"abc123\"") != std::string::npos);
	CHECK(resource.find("\"sourceReadUs\":10") != std::string::npos);
	CHECK(resource.find("\"commitUs\":90") != std::string::npos);
	CHECK(resource.find("\"sourcePath\":\"source/ASSET.PCX\"") != std::string::npos);

	const std::string skipped = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::SKIPPED,
			"Resume",
			"asset",
			"outputComplete",
			0,
			0,
			4,
			std::nullopt,
			"content/DATA4X/ASSET.PNG",
		}
	);
	CHECK(skipped.find("\"type\":\"skipped\"") != std::string::npos);
	CHECK(skipped.find("\"message\":\"outputComplete\"") != std::string::npos);

	HighResMvp::GenerationEvent packEvent{
		HighResMvp::GenerationEventKind::PACK_GENERATED,
		"Pack",
		"packed",
		{},
		1,
		1,
		0,
		std::nullopt,
		"categories/packed.zip",
		25,
		0,
		1024,
	};
	packEvent.category = "packed";
	packEvent.resourcePath = "categories/packed.zip";
	packEvent.sourceArchive = "categories/packed.zip";
	packEvent.resourceType = "zip";
	const std::string pack = HighResMvp::generationEventToJson(packEvent);
	CHECK(pack.find("\"type\":\"pack\"") != std::string::npos);
	CHECK(pack.find("\"category\":\"packed\"") != std::string::npos);
	CHECK(pack.find("\"resourceType\":\"zip\"") != std::string::npos);

	HighResMvp::GenerationEvent metricsEvent;
	metricsEvent.kind = HighResMvp::GenerationEventKind::METRICS;
	metricsEvent.cpuUtilizationPercent = 42.5;
	metricsEvent.memoryUtilizationPercent = 38.0;
	metricsEvent.gpuUtilizationPercent = 97.0;
	metricsEvent.gpuMemoryBandwidthUtilizationPercent = 54.5;
	const std::string metrics =
		HighResMvp::generationEventToJson(metricsEvent);
	CHECK(metrics.find("\"type\":\"metrics\"") != std::string::npos);
	CHECK(metrics.find("\"cpuPercent\":42.5") != std::string::npos);
	CHECK(metrics.find("\"memoryPercent\":38") != std::string::npos);
	CHECK(metrics.find("\"gpuPercent\":97") != std::string::npos);
	CHECK(
		metrics.find("\"vramBandwidthPercent\":54.5")
		!= std::string::npos
	);

	HighResMvp::GenerationRunSummary result;
	result.exitCode = 0;
	result.generated = 2;
	const std::string finished = HighResMvp::generationResultToJson(result);
	CHECK(finished.find("\"type\":\"finished\"") != std::string::npos);
	CHECK(finished.find("\"generated\":2") != std::string::npos);
}

void testControlFrame()
{
	const std::vector<unsigned char> frame =
		HighResMvp::encodeControlFrame("{\"type\":\"cancel\"}");
	std::string buffer(frame.begin(), frame.end());
	std::string message;
	std::string error;
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::MESSAGE
	);
	CHECK(message == "{\"type\":\"cancel\"}");
	CHECK(buffer.empty());

	buffer.assign(frame.begin(), frame.begin() + 2);
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::INCOMPLETE
	);
	buffer.append(frame.begin() + 2, frame.end());
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::MESSAGE
	);
}

void testWorkerProcessClient(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "process-worker-output";
	job.generation.scales = {4};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.requiredCapabilities = {"realesrgan"};

	HighResMvp::GenerationCategory category;
	category.id = "category";
	HighResMvp::GenerationInput input;
	input.id = "file";
	input.source.path = "missing.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	category.files.push_back(input);
	job.categories.push_back(category);

	const std::filesystem::path sharedLog =
		directory / "unified-worker.log";
	std::ofstream parentLog(sharedLog, std::ios::binary | std::ios::trunc);
	parentLog << "parent-startup\n";
	parentLog.flush();

	HighResMvp::GenerationRunOptions options;
	options.sessionLogPath = sharedLog;
	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, options, events, cancellation);
	parentLog << "parent-after\n";
	parentLog.close();
	CHECK(result.exitCode != 0);
	CHECK(!events.events.empty());
	CHECK(!std::filesystem::exists(directory / "worker-stderr.log"));
	const std::vector<unsigned char> logBytes = readBytes(sharedLog);
	const std::string logText(logBytes.begin(), logBytes.end());
	CHECK(logText.find("parent-startup") != std::string::npos);
	CHECK(logText.find("BEGIN core-run") != std::string::npos);
	CHECK(logText.find("parent-after") != std::string::npos);
}

void testWorkerCsv(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	const std::filesystem::path testDirectory =
		directory / L"Mods" / L"worker-csv-\u2603";
	std::filesystem::create_directories(testDirectory);
	const std::filesystem::path sourcePath = testDirectory / "source.png";
	const std::filesystem::path sourceOriginPath =
		directory / "Data" / "source.png";
	writeRgbaPng(
		sourcePath,
		2,
		2,
		{
			255, 0, 0, 255,
			0, 255, 0, 255,
			0, 0, 255, 255,
			255, 255, 255, 255,
		}
	);

	HighResMvp::GenerationJob job;
	job.baseDirectory = testDirectory;
	job.manifestPath = testDirectory / "job.json";
	job.output.directory = "output";
	job.output.resume = false;
	job.generation.scales = {2};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.generation.pipeline.reconstruct = HighResMvp::ReconstructMethod::NONE;
	job.generation.pipeline.downscale = HighResMvp::DownscaleMethod::AREA;
	job.execution.continueOnError = true;
	job.requiredCapabilities = {"png"};

	HighResMvp::GenerationCategory inputCategory;
	inputCategory.id = "inputs";
	inputCategory.algorithm = HighResMvp::CategoryAlgorithm::SKIP;
	HighResMvp::GenerationInput input;
	input.id = "source";
	input.source.path = "source.png";
	input.source.originPath = HighResMvp::pathToUtf8(sourceOriginPath);
	input.type = HighResMvp::GenerationInputType::IMAGE;
	inputCategory.files.push_back(std::move(input));
	job.categories.push_back(std::move(inputCategory));

	HighResMvp::GenerationCategory packCategory;
	packCategory.id = "packed";
	packCategory.pack = HighResMvp::ManifestPack{
		"mods/packed/content.zip",
		HighResMvp::ArchiveFormat::ZIP,
		true,
	};
	job.categories.push_back(std::move(packCategory));

	HighResMvp::GenerationMapping mapping;
	mapping.generic = true;
	mapping.id = "packed-mapping";
	mapping.mode = "replace";
	mapping.scope = "resource";
	mapping.sources.push_back(HighResMvp::ManifestMappingSource{
		"inputs",
		"source",
	});
	mapping.target.category = "packed";
	mapping.target.resourceId = "DATA/PACKED/IMAGE.PNG";
	mapping.target.kind = "image";
	job.mappings.push_back(std::move(mapping));

	HighResMvp::GenerationRunOptions options;
	options.sessionCsvPath = testDirectory / "generation.csv";
	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, options, events, cancellation);
	if(result.exitCode != 0)
	{
		std::string message = "worker CSV run failed";
		for(const HighResMvp::GenerationEvent & event : events.events)
		{
			if(event.kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE
				|| event.kind == HighResMvp::GenerationEventKind::WARNING
				|| event.kind == HighResMvp::GenerationEventKind::LOG)
			{
				message += "\n" + event.stage + ": " + event.message;
			}
		}
		throw TestFailure(message);
	}
	CHECK(result.exitCode == 0);

	std::ifstream csvFile(options.sessionCsvPath, std::ios::binary);
	const std::string csv{
		std::istreambuf_iterator<char>(csvFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(csv.find("source_path") == std::string::npos);
	CHECK(csv.find("\"Data/source.png\"") != std::string::npos);
	CHECK(csv.find(HighResMvp::pathToUtf8(sourceOriginPath)) == std::string::npos);
	CHECK(csv.find("../../Data/source.png") == std::string::npos);
	CHECK(csv.find("\"mods/packed/content\"") != std::string::npos);
	CHECK(csv.find("\"mods/packed/content.zip\"") != std::string::npos);
	CHECK(
		csv.find(
			HighResMvp::pathToUtf8(testDirectory / "output")
		) == std::string::npos
	);
}

void testWorkerProcessSuccess(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	std::vector<unsigned char> pixels(4 * 4 * 4, 127);
	for(size_t offset = 3; offset < pixels.size(); offset += 4)
		pixels[offset] = 255;
	std::string error;
	CHECK(HighResMvp::writePngFile(
		directory / "pipe-source.png",
		pixels,
		4,
		4,
		8,
		error
	));

	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "pipe-output";
	job.generation.scales = {2};
	job.generation.realesrgan.gpuDevice = 0;

	HighResMvp::GenerationCategory category;
	category.id = "pipe";
	HighResMvp::GenerationInput input;
	input.id = "pipe-image";
	input.source.path = "pipe-source.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	input.scales = {2};
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);
	CHECK(result.generated == 1);
	CHECK(std::any_of(
		events.events.begin(),
		events.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind == HighResMvp::GenerationEventKind::RESOURCE_GENERATED;
		}
	));

	HighResMvp::DecodedImage output;
	CHECK(HighResMvp::decodeImage(
		directory / "pipe-output/content/DATA2X/GENERIC/pipe-source.PNG",
		output,
		error
	));
	CHECK(output.width == 8);
	CHECK(output.height == 8);
}

void testWorkerProcessCancel(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	std::vector<unsigned char> pixels(4 * 4 * 4, 100);
	for(size_t offset = 3; offset < pixels.size(); offset += 4)
		pixels[offset] = 255;
	std::string error;
	CHECK(HighResMvp::writePngFile(
		directory / "cancel-source.png",
		pixels,
		4,
		4,
		8,
		error
	));

	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "cancel-output";
	job.generation.scales = {2};

	HighResMvp::GenerationCategory category;
	category.id = "cancel";
	HighResMvp::GenerationInput input;
	input.id = "cancel-image";
	input.source.path = "cancel-source.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	input.scales = {2};
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	cancellation.cancel();
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, {}, events, cancellation);
	CHECK(result.cancelled);
	CHECK(result.exitCode == 130);
}

void testZipWriter(const std::filesystem::path & directory)
{
	const std::filesystem::path firstPath = directory / "first.zip";
	const std::filesystem::path secondPath = directory / "second.zip";
	std::vector<HighResMvp::ZipEntry> entries{
		{"DATA4X/B.PNG", {2, 3, 4}},
		{"DATA4X/A.PNG", {1, 1, 1, 1}},
	};
	std::string error;
	CHECK(HighResMvp::writeDeterministicZip(firstPath, entries, error));
	std::reverse(entries.begin(), entries.end());
	CHECK(HighResMvp::writeDeterministicZip(secondPath, entries, error));

	std::ifstream first(firstPath, std::ios::binary);
	std::ifstream second(secondPath, std::ios::binary);
	const std::vector<unsigned char> firstBytes{
		std::istreambuf_iterator<char>(first),
		std::istreambuf_iterator<char>()
	};
	const std::vector<unsigned char> secondBytes{
		std::istreambuf_iterator<char>(second),
		std::istreambuf_iterator<char>()
	};
	CHECK(firstBytes == secondBytes);
	CHECK(firstBytes.size() > 22);
	CHECK(firstBytes[0] == 0x50);
	CHECK(firstBytes[1] == 0x4b);
	CHECK(firstBytes[8] == 0);
	CHECK(firstBytes[firstBytes.size() - 22] == 0x50);
	CHECK(firstBytes[firstBytes.size() - 21] == 0x4b);

	const auto readUInt16 = [](const std::vector<unsigned char> & bytes, size_t offset)
	{
		return static_cast<uint32_t>(bytes.at(offset))
			| static_cast<uint32_t>(bytes.at(offset + 1)) << 8;
	};
	const auto readUInt32 = [](const std::vector<unsigned char> & bytes, size_t offset)
	{
		return static_cast<uint32_t>(bytes.at(offset))
			| static_cast<uint32_t>(bytes.at(offset + 1)) << 8
			| static_cast<uint32_t>(bytes.at(offset + 2)) << 16
			| static_cast<uint32_t>(bytes.at(offset + 3)) << 24;
	};

	std::vector<unsigned char> json;
	const std::string jsonLine =
		"{\"category\":\"castle\",\"enabled\":true,\"description\":\"repeated text\"}\n";
	for(size_t index = 0; index < 128; ++index)
		json.insert(json.end(), jsonLine.begin(), jsonLine.end());

	const std::filesystem::path jsonPath = directory / "json.zip";
	std::string jsonError;
	CHECK(HighResMvp::writeDeterministicZip(
		jsonPath,
		{{"content/data.json", json}},
		jsonError
	));
	CHECK(std::filesystem::file_size(jsonPath) < json.size());
	std::ifstream jsonFile(jsonPath, std::ios::binary);
	const std::vector<unsigned char> jsonZip{
		std::istreambuf_iterator<char>(jsonFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(readUInt16(jsonZip, 8) == 8);
	CHECK(readUInt32(jsonZip, 18) < json.size());
	CHECK(readUInt32(jsonZip, 22) == json.size());
	HighResMvp::ZipArchiveEntries jsonEntries;
	std::string extractError;
	CHECK(HighResMvp::readZipArchive(jsonPath, jsonEntries, extractError));
	CHECK(jsonEntries.at("content/data.json") == json);

	std::vector<unsigned char> noise(4096);
	uint32_t state = 0x12345678U;
	for(unsigned char & byte : noise)
	{
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		byte = static_cast<unsigned char>(state);
	}

	const std::filesystem::path storedPath = directory / "stored.zip";
	std::string storedError;
	CHECK(HighResMvp::writeDeterministicZip(
		storedPath,
		{{"content/noise.bin", noise}},
		storedError
	));
	std::ifstream storedFile(storedPath, std::ios::binary);
	const std::vector<unsigned char> storedZip{
		std::istreambuf_iterator<char>(storedFile),
		std::istreambuf_iterator<char>()
	};
	CHECK(readUInt16(storedZip, 8) == 0);
	CHECK(readUInt32(storedZip, 18) == noise.size());
	CHECK(readUInt32(storedZip, 22) == noise.size());
	CHECK(storedZip.size() < noise.size() + 200);
	HighResMvp::ZipArchiveEntries storedEntries;
	CHECK(HighResMvp::readZipArchive(storedPath, storedEntries, extractError));
	CHECK(storedEntries.at("content/noise.bin") == noise);

	const std::filesystem::path canceledPath = directory / "canceled.zip";
	size_t cancellationChecks = 0;
	std::string cancellationError;
	CHECK(!HighResMvp::writeDeterministicZip(
		canceledPath,
		entries,
		cancellationError,
		[&cancellationChecks]()
		{
			return ++cancellationChecks > 1;
		}
	));
	CHECK(cancellationError.find("cancelled") != std::string::npos);
	CHECK(!std::filesystem::exists(canceledPath));

	const std::filesystem::path stampedPath = directory / "stamped.zip";
	const uint16_t customDate = static_cast<uint16_t>(((2026 - 1980) << 9) | (12 << 5) | 20);
	const uint16_t customTime = static_cast<uint16_t>((10 << 11) | (31 << 5) | (28 / 2));
	std::string stampedError;
	CHECK(HighResMvp::writeDeterministicZip(
		stampedPath,
		{
			{"DATA4X/STAMPED.PNG", {1, 2, 3}, customTime, customDate},
			{"DATA4X/LEGACY.PNG", {4, 5, 6}},
		},
		stampedError
	));
	HighResMvp::ZipArchiveEntries stampedEntries;
	HighResMvp::ZipArchiveTimestamps stampedTimes;
	CHECK(HighResMvp::readZipArchive(
		stampedPath,
		stampedEntries,
		stampedError,
		&stampedTimes
	));
	CHECK(stampedTimes.at("DATA4X/STAMPED.PNG").dosDate == customDate);
	CHECK(stampedTimes.at("DATA4X/STAMPED.PNG").dosTime == customTime);
	CHECK(!stampedTimes.at("DATA4X/LEGACY.PNG").isDefault());
}

void testUtf8Paths()
{
	const std::filesystem::path path =
		HighResMvp::pathFromUtf8("content/castle/\xE5\x9F\x8E\xE5\xA0\xA1.PNG");
	CHECK(path.filename().wstring() == L"\u57ce\u5821.PNG");
}
}

void testMaskedForegroundMapping()
{
	const auto makeSolid = [](uint32_t width, uint32_t height, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
	{
		HighResMvp::DecodedImage image;
		image.width = width;
		image.height = height;
		image.quantizationBits = 8;
		image.pixels.resize(static_cast<size_t>(width) * height * 4);
		for(size_t i = 0; i < static_cast<size_t>(width) * height; ++i)
		{
			image.pixels[i * 4 + 0] = r;
			image.pixels[i * 4 + 1] = g;
			image.pixels[i * 4 + 2] = b;
			image.pixels[i * 4 + 3] = a;
		}
		return image;
	};
	const auto paintRect = [](
		HighResMvp::DecodedImage & image,
		uint32_t x0,
		uint32_t y0,
		uint32_t w,
		uint32_t h,
		uint8_t r,
		uint8_t g,
		uint8_t b,
		uint8_t a = 255
	)
	{
		for(uint32_t y = y0; y < y0 + h && y < image.height; ++y)
		{
			for(uint32_t x = x0; x < x0 + w && x < image.width; ++x)
			{
				const size_t idx = (static_cast<size_t>(y) * image.width + x) * 4;
				image.pixels[idx + 0] = r;
				image.pixels[idx + 1] = g;
				image.pixels[idx + 2] = b;
				image.pixels[idx + 3] = a;
			}
		}
	};
	const auto nearestUpscaleX4 = [](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & output,
		std::string &
	)
	{
		output.width = input.width * 4;
		output.height = input.height * 4;
		output.quantizationBits = 8;
		output.pixels.resize(static_cast<size_t>(output.width) * output.height * 4);
		for(uint32_t y = 0; y < output.height; ++y)
		{
			for(uint32_t x = 0; x < output.width; ++x)
			{
				const size_t src = (static_cast<size_t>(y / 4) * input.width + x / 4) * 4;
				const size_t dst = (static_cast<size_t>(y) * output.width + x) * 4;
				std::copy_n(input.pixels.begin() + src, 4, output.pixels.begin() + dst);
			}
		}
		return true;
	};

	// 1. Transparent target (e.g. RESOURCE / SMALRES)
	HighResMvp::DecodedImage fg0 = makeSolid(16, 16, 80, 50, 20);
	paintRect(fg0, 4, 4, 8, 8, 240, 200, 30);
	HighResMvp::DecodedImage mask0 = makeSolid(64, 64, 0, 0, 0);
	paintRect(mask0, 16, 16, 32, 32, 255, 255, 255);
	HighResMvp::DecodedImage targetTransparent = makeSolid(16, 16, 0, 0, 0, 0);

	HighResMvp::ManifestMapping transparentMapping;
	transparentMapping.processing.algorithm = "special.foreground";
	transparentMapping.metadataJson = R"({"backgroundMode":"transparent"})";
	HighResMvp::SpecializedMappingContext context;
	context.outputScale = 2;
	context.upscaleX4 = nearestUpscaleX4;

	HighResMvp::DecodedImage transparentOut;
	std::string error;
	CHECK(HighResMvp::processSpecializedMapping(
		transparentMapping,
		{
			{"foreground", fg0},
			{"mask", mask0},
			{"background", targetTransparent},
		},
		context,
		transparentOut,
		error
	));
	CHECK(transparentOut.width == 32);
	CHECK(transparentOut.height == 32);
	const size_t centerIdx = (16u * 32u + 16u) * 4u;
	CHECK(transparentOut.pixels[centerIdx + 0] > 200);
	CHECK(transparentOut.pixels[centerIdx + 1] > 160);
	CHECK(transparentOut.pixels[centerIdx + 3] == 255);

	// 2. Opaque multi-foreground card (e.g. BORES / SCNRSTAR / CAMPSTAR)
	HighResMvp::DecodedImage fg1 = makeSolid(16, 16, 80, 50, 20);
	paintRect(fg1, 4, 4, 8, 8, 220, 30, 30);
	HighResMvp::DecodedImage card0 = makeSolid(32, 32, 130, 110, 40);
	paintRect(card0, 10, 10, 12, 12, 20, 20, 200); // old centered icon
	HighResMvp::DecodedImage card1 = makeSolid(32, 32, 130, 110, 40);
	paintRect(card1, 4, 4, 8, 8, 20, 200, 20);
	HighResMvp::DecodedImage card2 = makeSolid(32, 32, 130, 110, 40);
	paintRect(card2, 20, 20, 8, 8, 200, 20, 200);
	// Duplicate frames with a near-background foreground patch (as in CAMPSTAR/SCNRSTAR)
	// must not outvote distinct frames during background reconstruction.
	HighResMvp::DecodedImage cardDup = makeSolid(32, 32, 130, 110, 40);
	paintRect(cardDup, 12, 12, 8, 8, 95, 115, 70);
	HighResMvp::SpecializedAnimation bgAnim{
		{{0, 0}, {"background", card0}},
		{{0, 1}, {"background", card1}},
		{{0, 2}, {"background", card2}},
		{{0, 3}, {"background", cardDup}},
		{{0, 4}, {"background", cardDup}},
		{{0, 5}, {"background", cardDup}},
		{{0, 6}, {"background", cardDup}},
	};
	context.loadAnimation = [&](
		const std::string & role,
		HighResMvp::MappingAnimationPtr & animation,
		std::string &
	)
	{
		if(role == "background")
		{
			animation = HighResMvp::MappingAnimationPtr(
				std::shared_ptr<void>{},
				&bgAnim
			);
			return true;
		}
		return false;
	};

	HighResMvp::ManifestMapping cardMapping;
	cardMapping.processing.algorithm = "special.foreground";
	cardMapping.metadataJson = R"({
		"backgroundMode": "target",
		"placements": [
			{"x": 2, "y": 2, "width": 10, "height": 10},
			{"x": 20, "y": 20, "width": 10, "height": 10}
		]
	})";

	HighResMvp::DecodedImage cardOut;
	CHECK(HighResMvp::processSpecializedMapping(
		cardMapping,
		{
			{"foreground", fg0},
			{"mask", mask0},
			{"foreground1", fg1},
			{"mask1", mask0},
			{"background", card0},
		},
		context,
		cardOut,
		error
	));
	CHECK(cardOut.width == 64);
	CHECK(cardOut.height == 64);
	// Top-left placement has yellow icon (fg0)
	const size_t tlIdx = (14u * 64u + 14u) * 4u;
	const size_t brIdx = (50u * 64u + 50u) * 4u;
	const size_t midIdx = (32u * 64u + 32u) * 4u;
	CHECK(cardOut.pixels[tlIdx + 0] > 200);
	CHECK(cardOut.pixels[tlIdx + 1] > 160);
	// Bottom-right placement has red icon (fg1)
	CHECK(cardOut.pixels[brIdx + 0] > 180);
	CHECK(cardOut.pixels[brIdx + 1] < 80);
	// Center (where card0 previously had a blue square) is cleanly restored to gold card bg!
	CHECK(cardOut.pixels[midIdx + 0] > 100);
	CHECK(cardOut.pixels[midIdx + 1] > 90);
	CHECK(cardOut.pixels[midIdx + 2] < 80);

	// 3. Projection cutout foreground with preserveAspectRatio=true on wide target (e.g. ILCK22 / ILCK30)
	HighResMvp::DecodedImage tallFg = makeSolid(82, 93, 35, 24, 16);
	paintRect(tallFg, 21, 6, 40, 76, 230, 180, 60);
	HighResMvp::DecodedImage wideTarget = makeSolid(22, 12, 20, 45, 120);
	HighResMvp::ManifestMapping ilckMapping;
	ilckMapping.processing.algorithm = "special.foreground";
	ilckMapping.metadataJson = R"({"rule":"ilck","preserveAspectRatio":true})";
	HighResMvp::ManifestMappingOperation ilckContour;
	ilckContour.type = "contour";
	ilckContour.input = "foreground";
	ilckContour.sourceWidth = 82 * 4;
	ilckContour.sourceHeight = 93 * 4;
	ilckContour.contours.push_back({
		true,
		{{80.0, 20.0}, {248.0, 20.0}, {248.0, 332.0}, {80.0, 332.0}},
	});
	ilckMapping.operations.push_back(std::move(ilckContour));

	HighResMvp::DecodedImage wideOut;
	CHECK(HighResMvp::processSpecializedMapping(
		ilckMapping,
		{
			{"foreground", tallFg},
			{"background", wideTarget},
		},
		context,
		wideOut,
		error
	));
	CHECK(wideOut.width == 44);
	CHECK(wideOut.height == 24);
	// Left and right margins stay transparent while the center is opaque
	CHECK(wideOut.pixels[(12u * 44u + 1u) * 4u + 3] == 0);
	CHECK(wideOut.pixels[(12u * 44u + 42u) * 4u + 3] == 0);
	CHECK(wideOut.pixels[(12u * 44u + 22u) * 4u + 3] > 200);
}

void testCropUpscaledReusesGeneratedPackSource(
	const std::filesystem::path & directory
)
{
	const std::filesystem::path testDir = directory / "crop-upscaled-reuse";
	std::filesystem::remove_all(testDir);
	std::filesystem::create_directories(testDir / "src");
	std::filesystem::create_directories(testDir / "out/mods/large/content");

	// Native 12x12 source portrait (solid dark gray; never upscaled if reuse works).
	std::vector<unsigned char> nativePixels(12 * 12 * 4, 255);
	for(size_t i = 0; i < 12 * 12; ++i)
	{
		nativePixels[i * 4 + 0] = 30;
		nativePixels[i * 4 + 1] = 30;
		nativePixels[i * 4 + 2] = 30;
		nativePixels[i * 4 + 3] = 255;
	}
	std::string error;
	CHECK(HighResMvp::writePngFile(
		testDir / "src/HPL000KN.PNG",
		nativePixels,
		12,
		12,
		8,
		error
	));

	// Pre-generated X4 large portrait (48x48) inside a submod content.zip:
	// crop [2, 11) x [3, 9) => 9x6 native => 36x24 at x4; fill left green, right magenta.
	std::vector<unsigned char> hdPixels(48 * 48 * 4, 255);
	for(uint32_t y = 0; y < 48; ++y)
	{
		for(uint32_t x = 0; x < 48; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * 48 + x) * 4;
			hdPixels[offset + 0] = 10;
			hdPixels[offset + 1] = 10;
			hdPixels[offset + 2] = 10;
			hdPixels[offset + 3] = 255;
			if(x >= 8 && x < 26 && y >= 12 && y < 36)
			{
				hdPixels[offset + 0] = 20;
				hdPixels[offset + 1] = 220;
				hdPixels[offset + 2] = 30;
			}
			else if(x >= 26 && x < 44 && y >= 12 && y < 36)
			{
				hdPixels[offset + 0] = 220;
				hdPixels[offset + 1] = 20;
				hdPixels[offset + 2] = 210;
			}
		}
	}
	const std::filesystem::path tempHdPng = testDir / "tmp_hpl_x4.png";
	CHECK(HighResMvp::writePngFile(tempHdPng, hdPixels, 48, 48, 8, error));
	std::ifstream hdFile(tempHdPng, std::ios::binary);
	std::vector<unsigned char> hdBytes{
		std::istreambuf_iterator<char>(hdFile),
		std::istreambuf_iterator<char>(),
	};
	const std::filesystem::path largePack = testDir / "out/mods/large/content.zip";
	CHECK(HighResMvp::writeDeterministicZip(
		largePack,
		{HighResMvp::ZipEntry{"DATA4X/HPL000KN.PNG", std::move(hdBytes)}},
		error
	));
	std::vector<std::string> listedEntries;
	CHECK(HighResMvp::listZipArchiveEntries(largePack, listedEntries, error));
	CHECK(listedEntries.size() == 1);
	CHECK(listedEntries.front() == "DATA4X/HPL000KN.PNG");

	const std::filesystem::path manifestPath = testDir / "manifest.json";
	{
		std::ofstream out(manifestPath);
		out << R"({
  "manifestVersion": 1,
  "job": {"id": "crop-reuse", "name": "Crop Reuse"},
  "output": {
    "directory": "out",
    "contentDirectory": "content",
    "resume": true,
    "overwrite": false,
    "mod": {"id": "test", "name": "Test"}
  },
  "generation": {
    "scales": [2],
    "pipeline": {"upscale": "none", "reconstruct": "none"}
  },
  "categories": [
    {
      "id": "mapping-sources",
      "algorithm": "skip",
      "files": [
        {"id": "hpl", "source": {"path": "src/HPL000KN.PNG"}, "type": "image"}
      ]
    },
    {
      "id": "small-portraits",
      "pack": {"path": "mods/small/content.zip", "format": "zip", "deterministic": true},
      "files": []
    }
  ],
  "mappings": [
    {
      "id": "hero-small",
      "mode": "replace",
      "scope": "resource",
      "target": {
        "resourceId": "DATA/HPS000KN",
        "kind": "image",
        "category": "small-portraits",
        "canvas": {"width": 6, "height": 4, "left": 0, "top": 0}
      },
      "sources": [
        {"category": "mapping-sources", "file": "hpl", "role": "base"}
      ],
      "operations": [
        {"type": "crop-upscaled", "input": "base", "x": 2, "y": 3, "width": 9, "height": 6}
      ],
      "processing": {"algorithm": "special.crop-upscaled"},
      "metadata": {"sourceResource": "DATA/HPL000KN"}
    }
  ]
})";
	}

	const HighResMvp::Manifest manifest = HighResMvp::loadManifest(manifestPath);
	HighResPipeline::CancellationToken cancellation;
	TestGenerationEvents sink;
	const HighResMvp::GenerationRunSummary summary =
		HighResMvp::runGenerationJob(manifest, {}, sink, cancellation);
	CHECK(summary.exitCode == 0);
	CHECK(summary.failed == 0);
	CHECK(summary.generated == 1);

	HighResMvp::ZipArchiveEntries smallEntries;
	CHECK(HighResMvp::readZipArchive(
		testDir / "out/mods/small/content.zip",
		smallEntries,
		error
	));
	const auto foundSmall = smallEntries.find("DATA2X/HPS000KN.PNG");
	CHECK(foundSmall != smallEntries.end());
	HighResMvp::DecodedImage decodedSmall;
	CHECK(HighResMvp::decodeImageFromMemory(foundSmall->second, decodedSmall, error));
	CHECK(decodedSmall.width == 12);
	CHECK(decodedSmall.height == 8);
	// Left side green, right side magenta (cropped from the pre-generated HD pack without upscaler!).
	const size_t leftIdx = (4u * 12u + 2u) * 4u;
	const size_t rightIdx = (4u * 12u + 9u) * 4u;
	CHECK(decodedSmall.pixels[leftIdx + 1] > 180);
	CHECK(decodedSmall.pixels[leftIdx + 0] < 60);
	CHECK(decodedSmall.pixels[rightIdx + 0] > 180);
	CHECK(decodedSmall.pixels[rightIdx + 2] > 180);

	// Generic precomposed mapping (upscale -> crop -> fit) also reuses the
	// pre-generated HD pack source without requiring special.crop-upscaled.
	const std::filesystem::path genericManifestPath = testDir / "manifest_generic.json";
	{
		std::ofstream out(genericManifestPath);
		out << R"({
  "manifestVersion": 1,
  "job": {"id": "generic-crop-reuse", "name": "Generic Crop Reuse"},
  "output": {
    "directory": "out",
    "contentDirectory": "content",
    "resume": true,
    "overwrite": true,
    "mod": {"id": "test", "name": "Test"}
  },
  "generation": {
    "scales": [2],
    "pipeline": {"upscale": "none", "reconstruct": "none"}
  },
  "categories": [
    {
      "id": "mapping-sources",
      "algorithm": "skip",
      "files": [
        {"id": "hpl", "source": {"path": "src/HPL000KN.PNG"}, "type": "image"}
      ]
    },
    {
      "id": "generic-small-portraits",
      "pack": {"path": "mods/generic-small/content.zip", "format": "zip", "deterministic": true},
      "files": []
    }
  ],
  "mappings": [
    {
      "id": "hero-small-generic",
      "mode": "replace",
      "scope": "resource",
      "target": {
        "resourceId": "DATA/HPS000KN",
        "kind": "image",
        "category": "generic-small-portraits"
      },
      "sources": [
        {"category": "mapping-sources", "file": "hpl", "role": "source"}
      ],
      "operations": [
        {"type": "upscale", "input": "source"},
        {"type": "crop", "input": "source", "x": 2, "y": 3, "width": 9, "height": 6},
        {"type": "fit", "input": "source", "fit": "stretch", "width": 6, "height": 4, "scaleWithOutput": true}
      ],
      "processing": {"algorithm": "precomposed"}
    }
  ]
})";
	}
	const HighResMvp::Manifest genericManifest =
		HighResMvp::loadManifest(genericManifestPath);
	TestGenerationEvents genericSink;
	const HighResMvp::GenerationRunSummary genericSummary =
		HighResMvp::runGenerationJob(genericManifest, {}, genericSink, cancellation);
	CHECK(genericSummary.exitCode == 0);
	CHECK(genericSummary.failed == 0);
	CHECK(genericSummary.generated == 1);

	HighResMvp::ZipArchiveEntries genericSmallEntries;
	CHECK(HighResMvp::readZipArchive(
		testDir / "out/mods/generic-small/content.zip",
		genericSmallEntries,
		error
	));
	const auto foundGenericSmall = genericSmallEntries.find("DATA2X/HPS000KN.PNG");
	CHECK(foundGenericSmall != genericSmallEntries.end());
	HighResMvp::DecodedImage decodedGenericSmall;
	CHECK(HighResMvp::decodeImageFromMemory(
		foundGenericSmall->second,
		decodedGenericSmall,
		error
	));
	CHECK(decodedGenericSmall.width == 12);
	CHECK(decodedGenericSmall.height == 8);
	CHECK(decodedGenericSmall.pixels[leftIdx + 1] > 180);
	CHECK(decodedGenericSmall.pixels[leftIdx + 0] < 60);
	CHECK(decodedGenericSmall.pixels[rightIdx + 0] > 180);
	CHECK(decodedGenericSmall.pixels[rightIdx + 2] > 180);

	// Direct processMappingLayers check: clean-background invalidates raw source
	// reuse so upscale runs upscaleX4 on the cleaned image instead of loading
	// the uncleaned generated pack image.
	HighResMvp::DecodedImage rawSmall;
	rawSmall.width = 4;
	rawSmall.height = 4;
	rawSmall.quantizationBits = 8;
	rawSmall.pixels.assign(4u * 4u * 4u, 255);
	bool generatedLoaderCalled = false;
	bool upscalerCalled = false;
	HighResMvp::ManifestMapping cleanMapping;
	cleanMapping.processing.algorithm = "precomposed";
	HighResMvp::ManifestMappingOperation cleanOp;
	cleanOp.type = "clean-background";
	cleanOp.input = "source";
	cleanMapping.operations.push_back(cleanOp);
	HighResMvp::ManifestMappingOperation upscaleOp;
	upscaleOp.type = "upscale";
	upscaleOp.input = "source";
	cleanMapping.operations.push_back(upscaleOp);
	HighResMvp::MappingExecutionContext cleanCtx;
	cleanCtx.outputScale = 4;
	cleanCtx.loadGeneratedSource = [&](
		const std::string &,
		int & loadedScale,
		HighResMvp::DecodedImage & loaded,
		std::string &
	)
	{
		generatedLoaderCalled = true;
		loadedScale = 4;
		loaded.width = 16;
		loaded.height = 16;
		loaded.pixels.assign(16u * 16u * 4u, 10);
		return true;
	};
	cleanCtx.upscaleX4 = [&](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & out,
		std::string &
	)
	{
		upscalerCalled = true;
		out.width = input.width * 4;
		out.height = input.height * 4;
		out.pixels.assign(static_cast<size_t>(out.width) * out.height * 4, 200);
		return true;
	};
	HighResMvp::DecodedImage cleanOut;
	CHECK(HighResMvp::processMappingLayers(
		cleanMapping,
		{HighResMvp::MappingLayer{"source", rawSmall}},
		cleanOut,
		error,
		4,
		&cleanCtx
	));
	CHECK(!generatedLoaderCalled);
	CHECK(upscalerCalled);
	CHECK(cleanOut.width == 16);
	CHECK(cleanOut.height == 16);
	CHECK(cleanOut.pixels[0] == 200);

	// Direct image process fill-color operation (background + border modes).
	HighResMvp::DecodedImage semiImg;
	semiImg.width = 6;
	semiImg.height = 6;
	semiImg.quantizationBits = 8;
	semiImg.pixels.assign(6u * 6u * 4u, 0);
	for(uint32_t y = 2; y < 4; ++y)
	{
		for(uint32_t x = 2; x < 4; ++x)
		{
			const size_t off = (static_cast<size_t>(y) * 6 + x) * 4;
			semiImg.pixels[off + 0] = 200;
			semiImg.pixels[off + 1] = 100;
			semiImg.pixels[off + 2] = 50;
			semiImg.pixels[off + 3] = 255;
		}
	}
	HighResMvp::ManifestMapping fillMapping;
	fillMapping.processing.algorithm = "precomposed";
	HighResMvp::ManifestMappingOperation fillBgOp;
	fillBgOp.type = "fill-color";
	fillBgOp.input = "source";
	fillBgOp.mode = "background";
	fillBgOp.color = "#102030";
	fillBgOp.opacity = 1.0;
	fillMapping.operations.push_back(fillBgOp);
	HighResMvp::ManifestMappingOperation fillBorderOp;
	fillBorderOp.type = "fill-color";
	fillBorderOp.input = "source";
	fillBorderOp.mode = "border";
	fillBorderOp.color = "#ff0088";
	fillBorderOp.width = 1;
	fillBorderOp.opacity = 1.0;
	fillMapping.operations.push_back(fillBorderOp);
	HighResMvp::DecodedImage fillOut;
	CHECK(HighResMvp::processMappingLayers(
		fillMapping,
		{HighResMvp::MappingLayer{"source", semiImg}},
		fillOut,
		error,
		1
	));
	const auto fillPx = [&fillOut](uint32_t x, uint32_t y)
	{
		return fillOut.pixels.data() + (static_cast<size_t>(y) * fillOut.width + x) * 4;
	};
	CHECK(fillPx(0, 0)[0] == 0xff && fillPx(0, 0)[1] == 0x00 && fillPx(0, 0)[2] == 0x88);
	CHECK(fillPx(1, 1)[0] == 0x10 && fillPx(1, 1)[1] == 0x20 && fillPx(1, 1)[2] == 0x30);
	CHECK(fillPx(2, 2)[0] == 200 && fillPx(2, 2)[1] == 100 && fillPx(2, 2)[2] == 50);
}

void testSpecializedCropUpscaledKeepBlackBorder()
{
	auto makeSolid = [](uint32_t w, uint32_t h, unsigned char r, unsigned char g, unsigned char b)
	{
		HighResMvp::DecodedImage image;
		image.width = w;
		image.height = h;
		image.quantizationBits = 8;
		image.pixels.resize(static_cast<size_t>(w) * h * 4);
		for(size_t offset = 0; offset < image.pixels.size(); offset += 4)
		{
			image.pixels[offset + 0] = r;
			image.pixels[offset + 1] = g;
			image.pixels[offset + 2] = b;
			image.pixels[offset + 3] = 255;
		}
		return image;
	};

	HighResMvp::DecodedImage nativeSource = makeSolid(58, 64, 210, 140, 80);
	HighResMvp::DecodedImage targetOriginal = makeSolid(48, 32, 180, 160, 140);
	for(uint32_t x = 0; x < targetOriginal.width; ++x)
	{
		for(uint32_t y : {0u, targetOriginal.height - 1u})
		{
			const size_t offset = (static_cast<size_t>(y) * targetOriginal.width + x) * 4;
			targetOriginal.pixels[offset + 0] = 0;
			targetOriginal.pixels[offset + 1] = 0;
			targetOriginal.pixels[offset + 2] = 0;
		}
	}
	for(uint32_t y = 0; y < targetOriginal.height; ++y)
	{
		for(uint32_t x : {0u, targetOriginal.width - 1u})
		{
			const size_t offset = (static_cast<size_t>(y) * targetOriginal.width + x) * 4;
			targetOriginal.pixels[offset + 0] = 0;
			targetOriginal.pixels[offset + 1] = 0;
			targetOriginal.pixels[offset + 2] = 0;
		}
	}

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.crop-upscaled";
	mapping.target.canvas = HighResMvp::ManifestCanvas{48, 32, 0, 0};
	mapping.metadataJson =
		R"({"keepBlackBorder":true,"blackBorderTargetRole":"black-border-target"})";
	HighResMvp::ManifestMappingOperation crop;
	crop.type = "crop-upscaled";
	crop.input = "base";
	crop.x = 4;
	crop.y = 16;
	crop.width = 48;
	crop.height = 32;
	mapping.operations.push_back(crop);

	HighResMvp::SpecializedMappingContext context;
	context.outputScale = 4;
	context.metadataJson = mapping.metadataJson;
	context.upscaleX4 = [&makeSolid](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & out,
		std::string &
	)
	{
		out = makeSolid(input.width * 4, input.height * 4, 210, 140, 80);
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", nativeSource},
			{"black-border-target", targetOriginal},
		},
		context,
		output,
		error
	));
	CHECK(output.width == 192);
	CHECK(output.height == 128);
	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data() + (static_cast<size_t>(y) * output.width + x) * 4;
	};
	CHECK(pixel(0, 0)[0] == 0);
	CHECK(pixel(3, 3)[0] == 0);
	CHECK(pixel(191, 127)[0] == 0);
	CHECK(pixel(188, 124)[0] == 0);
	CHECK(pixel(4, 4)[0] > 190);
	CHECK(pixel(96, 64)[0] > 190);
	CHECK(pixel(187, 123)[0] > 190);

	// Custom color mode through specialized metadata.
	mapping.metadataJson =
		R"({"keepBlackBorder":true,"blackBorderMode":"color","blackBorderColor":"#224466","blackBorderTargetRole":"black-border-target"})";
	context.metadataJson = mapping.metadataJson;
	HighResMvp::DecodedImage customColorOutput;
	CHECK(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", nativeSource},
			{"black-border-target", targetOriginal},
		},
		context,
		customColorOutput,
		error
	));
	const auto customPixel = [&customColorOutput](uint32_t x, uint32_t y)
	{
		return customColorOutput.pixels.data() + (static_cast<size_t>(y) * customColorOutput.width + x) * 4;
	};
	CHECK(customPixel(0, 0)[0] == 0x22);
	CHECK(customPixel(0, 0)[1] == 0x44);
	CHECK(customPixel(0, 0)[2] == 0x66);
	CHECK(customPixel(4, 4)[0] > 190);

	// Original border mode through specialized metadata preserves target's tinted dark edge.
	HighResMvp::DecodedImage tintedTarget = targetOriginal;
	for(uint32_t x = 0; x < tintedTarget.width; ++x)
	{
		for(uint32_t y : {0u, tintedTarget.height - 1u})
		{
			const size_t offset = (static_cast<size_t>(y) * tintedTarget.width + x) * 4;
			tintedTarget.pixels[offset + 0] = 16;
			tintedTarget.pixels[offset + 1] = 10;
			tintedTarget.pixels[offset + 2] = 6;
		}
	}
	for(uint32_t y = 0; y < tintedTarget.height; ++y)
	{
		for(uint32_t x : {0u, tintedTarget.width - 1u})
		{
			const size_t offset = (static_cast<size_t>(y) * tintedTarget.width + x) * 4;
			tintedTarget.pixels[offset + 0] = 16;
			tintedTarget.pixels[offset + 1] = 10;
			tintedTarget.pixels[offset + 2] = 6;
		}
	}
	mapping.metadataJson =
		R"({"keepBlackBorder":true,"blackBorderMode":"original","blackBorderTargetRole":"black-border-target"})";
	context.metadataJson = mapping.metadataJson;
	HighResMvp::DecodedImage originalBorderOutput;
	CHECK(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", nativeSource},
			{"black-border-target", tintedTarget},
		},
		context,
		originalBorderOutput,
		error
	));
	const auto origPixel = [&originalBorderOutput](uint32_t x, uint32_t y)
	{
		return originalBorderOutput.pixels.data() + (static_cast<size_t>(y) * originalBorderOutput.width + x) * 4;
	};
	CHECK(origPixel(0, 0)[0] == 16);
	CHECK(origPixel(0, 0)[1] == 10);
	CHECK(origPixel(0, 0)[2] == 6);
	CHECK(origPixel(4, 4)[0] > 190);
}

void testGenericH3ShadowOperations()
{
	auto makeTransparent = [](uint32_t w, uint32_t h)
	{
		HighResMvp::DecodedImage image;
		image.width = w;
		image.height = h;
		image.quantizationBits = 8;
		image.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
		return image;
	};
	auto fillRect = [](
		HighResMvp::DecodedImage & image,
		uint32_t x0,
		uint32_t y0,
		uint32_t w,
		uint32_t h,
		unsigned char r,
		unsigned char g,
		unsigned char b,
		unsigned char a
	)
	{
		for(uint32_t y = y0; y < y0 + h; ++y)
		{
			for(uint32_t x = x0; x < x0 + w; ++x)
			{
				const size_t off = (static_cast<size_t>(y) * image.width + x) * 4;
				image.pixels[off + 0] = r;
				image.pixels[off + 1] = g;
				image.pixels[off + 2] = b;
				image.pixels[off + 3] = a;
			}
		}
	};

	// Battle source: opaque body in center, battle shadow extending to the RIGHT.
	HighResMvp::DecodedImage battleSource = makeTransparent(64, 64);
	fillRect(battleSource, 22, 16, 20, 32, 200, 90, 40, 255);
	fillRect(battleSource, 42, 36, 14, 12, 0, 0, 0, 128);

	// Adventure guide: opaque body in center, adventure shadow extending to the LEFT.
	HighResMvp::DecodedImage adventureGuide = makeTransparent(64, 64);
	fillRect(adventureGuide, 28, 20, 16, 24, 180, 100, 50, 255);
	fillRect(adventureGuide, 12, 32, 16, 12, 0, 0, 0, 128);
	fillRect(adventureGuide, 10, 32, 2, 12, 0, 0, 0, 64);

	HighResMvp::MappingExecutionContext execCtx;
	execCtx.outputScale = 4;
	execCtx.upscaleX4 = [](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & out,
		std::string &
	)
	{
		out.width = input.width * 4;
		out.height = input.height * 4;
		out.quantizationBits = 8;
		out.pixels.resize(static_cast<size_t>(out.width) * out.height * 4);
		for(uint32_t y = 0; y < out.height; ++y)
		{
			for(uint32_t x = 0; x < out.width; ++x)
			{
				const size_t src = (static_cast<size_t>(y / 4) * input.width + x / 4) * 4;
				const size_t dst = (static_cast<size_t>(y) * out.width + x) * 4;
				std::copy_n(input.pixels.begin() + src, 4, out.pixels.begin() + dst);
			}
		}
		return true;
	};

	const auto makeGenericShadowMapping = [](
		const std::string & shadowMode,
		bool withCrop,
		bool flipX = false
	)
	{
		HighResMvp::ManifestMapping mapping;
		mapping.generic = true;
		mapping.mode = "compose";
		if(shadowMode != "source")
		{
			HighResMvp::ManifestMappingOperation stripOp;
			stripOp.type = "strip-h3-shadow";
			stripOp.input = "source";
			mapping.operations.push_back(std::move(stripOp));
		}
		{
			HighResMvp::ManifestMappingOperation upscaleOp;
			upscaleOp.type = "upscale";
			upscaleOp.input = "source";
			mapping.operations.push_back(std::move(upscaleOp));
		}
		if(withCrop)
		{
			HighResMvp::ManifestMappingOperation cropOp;
			cropOp.type = "crop";
			cropOp.input = "source";
			cropOp.x = 12;
			cropOp.y = 12;
			cropOp.width = 48;
			cropOp.height = 48;
			mapping.operations.push_back(std::move(cropOp));
		}
		{
			HighResMvp::ManifestMappingOperation fitOp;
			fitOp.type = "fit";
			fitOp.input = "source";
			fitOp.fit = "contain";
			fitOp.width = 64;
			fitOp.height = 64;
			fitOp.scaleWithOutput = true;
			mapping.operations.push_back(std::move(fitOp));
		}
		if(flipX)
		{
			HighResMvp::ManifestMappingOperation flipOp;
			flipOp.type = "flip";
			flipOp.input = "source";
			flipOp.horizontal = true;
			mapping.operations.push_back(std::move(flipOp));
		}
		if(shadowMode == "auto" || shadowMode == "guide")
		{
			HighResMvp::ManifestMappingOperation compOp;
			compOp.type = "composite-h3-shadow";
			compOp.input = "source";
			compOp.guide = "shadow-guide";
			compOp.mode = shadowMode;
			mapping.operations.push_back(std::move(compOp));
		}
		return mapping;
	};

	// Auto mode with non-planar guide falls back to guide shadow and strips battle shadow.
	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("auto", false),
		{
			{"source", battleSource},
			{"shadow-guide", adventureGuide},
		},
		output,
		error,
		4,
		&execCtx
	));
	CHECK(output.width == 256);
	CHECK(output.height == 256);
	const auto px = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data() + (static_cast<size_t>(y) * output.width + x) * 4;
	};
	CHECK(px(64, 152)[0] == 0);
	CHECK(px(64, 152)[1] == 0);
	CHECK(px(64, 152)[2] == 0);
	CHECK(px(64, 152)[3] >= 120 && px(64, 152)[3] <= 136);
	CHECK(px(200, 152)[3] == 0);
	CHECK(px(128, 128)[3] == 255);
	CHECK(px(128, 128)[0] > 180);

	// Explicit crop + flipX path also strips battle shadow and transfers guide shadow.
	HighResMvp::DecodedImage croppedOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("auto", true, true),
		{
			{"source", battleSource},
			{"shadow-guide", adventureGuide},
		},
		croppedOutput,
		error,
		4,
		&execCtx
	));
	const auto cpx = [&croppedOutput](uint32_t x, uint32_t y)
	{
		return croppedOutput.pixels.data()
			+ (static_cast<size_t>(y) * croppedOutput.width + x) * 4;
	};
	// After crop(12,12,48,48) + flipX, body occupies x=[96, 203); x=64 is in left guide shadow.
	CHECK(cpx(64, 152)[0] == 0);
	CHECK(cpx(64, 152)[3] >= 120 && cpx(64, 152)[3] <= 136);
	CHECK(cpx(220, 160)[3] == 0);
	CHECK(cpx(144, 128)[3] == 255);
	CHECK(cpx(144, 128)[0] > 180);

	// Planar HoMM3-style guide shadow (kx=-0.30, ky=0.50) where the mapped body
	// is narrower/shifted right: inferred projection fills the gap seamlessly.
	HighResMvp::DecodedImage planarGuide = makeTransparent(64, 64);
	fillRect(planarGuide, 26, 20, 14, 36, 180, 100, 50, 255);
	for(uint32_t y = 38; y < 56; ++y)
	{
		const double h = (56.0 - static_cast<double>(y)) / 0.50;
		for(uint32_t x = 0; x < 64; ++x)
		{
			const int srcX = static_cast<int>(std::lround(static_cast<double>(x) + 0.30 * h));
			const int srcY = static_cast<int>(std::lround(56.0 - h));
			if(srcX >= 26 && srcX < 40 && srcY >= 20 && srcY < 56)
			{
				const size_t off = (static_cast<size_t>(y) * 64 + x) * 4;
				if(planarGuide.pixels[off + 3] == 0)
					planarGuide.pixels[off + 3] = 128;
			}
		}
	}
	HighResMvp::DecodedImage narrowShiftedSource = makeTransparent(64, 64);
	fillRect(narrowShiftedSource, 32, 20, 8, 36, 210, 120, 45, 255);
	fillRect(narrowShiftedSource, 40, 44, 14, 12, 0, 0, 0, 128);
	HighResMvp::DecodedImage inferredOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("auto", false),
		{
			{"source", narrowShiftedSource},
			{"shadow-guide", planarGuide},
		},
		inferredOutput,
		error,
		4,
		&execCtx
	));
	const auto ipx = [&inferredOutput](uint32_t x, uint32_t y)
	{
		return inferredOutput.pixels.data()
			+ (static_cast<size_t>(y) * inferredOutput.width + x) * 4;
	};
	// Shadow connects directly left of the mapped legs (body x=[128, 160), y=[80, 224)) without a gap.
	CHECK(ipx(120, 200)[0] == 0);
	CHECK(ipx(120, 200)[3] >= 90);
	CHECK(ipx(210, 200)[3] == 0);

	// shadowMode: "none" strips battle shadow and omits guide shadow.
	HighResMvp::DecodedImage noneShadowOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("none", false),
		{
			{"source", narrowShiftedSource},
			{"shadow-guide", planarGuide},
		},
		noneShadowOutput,
		error,
		4,
		&execCtx
	));
	const auto nonePx = [&noneShadowOutput](uint32_t x, uint32_t y)
	{
		return noneShadowOutput.pixels.data()
			+ (static_cast<size_t>(y) * noneShadowOutput.width + x) * 4;
	};
	CHECK(nonePx(120, 200)[3] == 0);
	CHECK(nonePx(210, 200)[3] == 0);

	// shadowMode: "source" preserves the battle source shadow on the right.
	HighResMvp::DecodedImage sourceShadowOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("source", false),
		{
			{"source", battleSource},
			{"shadow-guide", adventureGuide},
		},
		sourceShadowOutput,
		error,
		4,
		&execCtx
	));
	const auto srcShPx = [&sourceShadowOutput](uint32_t x, uint32_t y)
	{
		return sourceShadowOutput.pixels.data()
			+ (static_cast<size_t>(y) * sourceShadowOutput.width + x) * 4;
	};
	CHECK(srcShPx(64, 152)[3] == 0);
	CHECK(srcShPx(188, 152)[3] >= 90);

	// shadowMode: "guide" pastes raw guide shadow without projection inference.
	HighResMvp::DecodedImage guideOnlyOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("guide", false),
		{
			{"source", battleSource},
			{"shadow-guide", adventureGuide},
		},
		guideOnlyOutput,
		error,
		4,
		&execCtx
	));
	const auto guidePx = [&guideOnlyOutput](uint32_t x, uint32_t y)
	{
		return guideOnlyOutput.pixels.data()
			+ (static_cast<size_t>(y) * guideOnlyOutput.width + x) * 4;
	};
	CHECK(guidePx(64, 152)[0] == 0);
	CHECK(guidePx(64, 152)[3] >= 120);
	CHECK(guidePx(200, 152)[3] == 0);

	// Shadowless guide (e.g. Phoenix) produces no shadow.
	HighResMvp::DecodedImage shadowlessGuide = makeTransparent(64, 64);
	fillRect(shadowlessGuide, 28, 20, 16, 24, 240, 150, 30, 255);
	HighResMvp::DecodedImage noShadowOutput;
	CHECK(HighResMvp::processMappingLayers(
		makeGenericShadowMapping("auto", false),
		{
			{"source", battleSource},
			{"shadow-guide", shadowlessGuide},
		},
		noShadowOutput,
		error,
		4,
		&execCtx
	));
	const auto npx = [&noShadowOutput](uint32_t x, uint32_t y)
	{
		return noShadowOutput.pixels.data()
			+ (static_cast<size_t>(y) * noShadowOutput.width + x) * 4;
	};
	CHECK(npx(64, 152)[3] == 0);
	CHECK(npx(200, 152)[3] == 0);
}

void testGenericUpscaledForegroundComposition()
{
	auto solidImage = [](uint32_t width, uint32_t height, unsigned char r, unsigned char g, unsigned char b)
	{
		HighResMvp::DecodedImage img;
		img.width = width;
		img.height = height;
		img.quantizationBits = 8;
		img.pixels.resize(static_cast<size_t>(width) * height * 4);
		for(size_t i = 0; i < img.pixels.size(); i += 4)
		{
			img.pixels[i + 0] = r;
			img.pixels[i + 1] = g;
			img.pixels[i + 2] = b;
			img.pixels[i + 3] = 255;
		}
		return img;
	};

	auto setRect = [](HighResMvp::DecodedImage & img, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, unsigned char r, unsigned char g, unsigned char b)
	{
		for(uint32_t y = y0; y < y0 + h; ++y)
		{
			for(uint32_t x = x0; x < x0 + w; ++x)
			{
				const size_t offset = (static_cast<size_t>(y) * img.width + x) * 4;
				img.pixels[offset + 0] = r;
				img.pixels[offset + 1] = g;
				img.pixels[offset + 2] = b;
				img.pixels[offset + 3] = 255;
			}
		}
	};

	// Build a 16x16 neutral background card with a red icon in the center and two sibling frames
	// with icons at different positions so clean-background can reconstruct the card cleanly.
	HighResMvp::DecodedImage bg0 = solidImage(16, 16, 80, 80, 80);
	setRect(bg0, 6, 6, 4, 4, 240, 20, 20);
	HighResMvp::DecodedImage bg1 = solidImage(16, 16, 80, 80, 80);
	setRect(bg1, 2, 2, 3, 3, 20, 240, 20);
	HighResMvp::DecodedImage bg2 = solidImage(16, 16, 80, 80, 80);
	setRect(bg2, 11, 11, 3, 3, 20, 20, 240);

	HighResMvp::MappingAnimation bgAnim;
	bgAnim[{0, 0}] = HighResMvp::MappingLayer{"background", bg0};
	bgAnim[{0, 1}] = HighResMvp::MappingLayer{"background", bg1};
	bgAnim[{0, 2}] = HighResMvp::MappingLayer{"background", bg2};

	// 8x8 foreground with green center (2..5) on black background, and a 4x4 mask (different size!)
	// to verify mask auto-resize after X4 upscaling.
	HighResMvp::DecodedImage fg = solidImage(8, 8, 10, 10, 10);
	setRect(fg, 2, 2, 4, 4, 20, 220, 40);
	HighResMvp::DecodedImage fgMask = solidImage(4, 4, 0, 0, 0);
	setRect(fgMask, 1, 1, 2, 2, 255, 255, 255);

	HighResMvp::ManifestMapping mapping;
	mapping.generic = true;
	mapping.mode = "compose";
	mapping.scope = "frame";
	mapping.processing.algorithm = "precomposed";

	HighResMvp::ManifestMappingOperation cleanBg;
	cleanBg.type = "clean-background";
	cleanBg.input = "background";
	mapping.operations.push_back(cleanBg);

	HighResMvp::ManifestMappingOperation upBg;
	upBg.type = "upscale";
	upBg.input = "background";
	mapping.operations.push_back(upBg);

	HighResMvp::ManifestMappingOperation resizeBg;
	resizeBg.type = "resize";
	resizeBg.input = "background";
	resizeBg.width = 16;
	resizeBg.height = 16;
	resizeBg.scaleWithOutput = true;
	mapping.operations.push_back(resizeBg);

	HighResMvp::ManifestMappingOperation upFg;
	upFg.type = "upscale";
	upFg.input = "source";
	mapping.operations.push_back(upFg);

	HighResMvp::ManifestMappingOperation applyMask;
	applyMask.type = "mask";
	applyMask.input = "source";
	applyMask.guide = "mask";
	mapping.operations.push_back(applyMask);

	HighResMvp::ManifestMappingOperation trimFg;
	trimFg.type = "trim";
	trimFg.input = "source";
	trimFg.threshold = 16;
	mapping.operations.push_back(trimFg);

	HighResMvp::ManifestMappingOperation fitFg;
	fitFg.type = "fit";
	fitFg.input = "source";
	fitFg.fit = "contain";
	fitFg.width = 4;
	fitFg.height = 4;
	fitFg.scaleWithOutput = true;
	mapping.operations.push_back(fitFg);

	HighResMvp::ManifestMappingOperation comp;
	comp.type = "composite";
	comp.input = "source";
	comp.guide = "background";
	comp.left = 2;
	comp.top = 2;
	comp.scaleWithOutput = true;
	mapping.operations.push_back(comp);

	int upscaleCalls = 0;
	HighResMvp::MappingExecutionContext ctx;
	ctx.outputScale = 2;
	ctx.upscaleX4 = [&upscaleCalls](
		const HighResMvp::DecodedImage & in,
		HighResMvp::DecodedImage & out,
		std::string & err
	)
	{
		++upscaleCalls;
		return HighResMvp::resizeArea(in, in.width * 4, in.height * 4, out, err);
	};
	ctx.loadAnimation = [&bgAnim](
		const std::string & role,
		HighResMvp::MappingAnimationPtr & anim,
		std::string &
	)
	{
		if(role != "background")
			return false;
		anim = HighResMvp::MappingAnimationPtr(
			std::shared_ptr<void>{},
			&bgAnim
		);
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::processMappingLayers(
		mapping,
		{
			{"source", fg},
			{"mask", fgMask},
			{"background", bg0},
		},
		output,
		error,
		2,
		&ctx
	));
	CHECK(upscaleCalls == 2);
	CHECK(output.width == 32);
	CHECK(output.height == 32);

	// Center of card (where old red icon used to be: 12..20 in 2x space) must be clean neutral gray.
	const size_t centerOffset = (static_cast<size_t>(16) * output.width + 16) * 4;
	CHECK(output.pixels.at(centerOffset + 0) < 120);
	CHECK(output.pixels.at(centerOffset + 1) > 60);
	CHECK(output.pixels.at(centerOffset + 2) > 60);

	// Placement box (left=2*2=4, top=2*2=4, size=8x8) center at (8,8) must show green foreground.
	const size_t fgOffset = (static_cast<size_t>(8) * output.width + 8) * 4;
	CHECK(output.pixels.at(fgOffset + 1) > 180);
	CHECK(output.pixels.at(fgOffset + 0) < 60);

	// Out-of-bounds manual crop pads areas outside the source with transparent pixels.
	HighResMvp::DecodedImage paddedCrop;
	CHECK(HighResMvp::cropImage(fg, -2, -1, 12, 10, paddedCrop, error));
	CHECK(paddedCrop.width == 12);
	CHECK(paddedCrop.height == 10);
	CHECK(paddedCrop.pixels.at(3) == 0);
	const size_t insideOffset = (static_cast<size_t>(3) * paddedCrop.width + 4) * 4;
	CHECK(paddedCrop.pixels.at(insideOffset + 1) == 220);
	CHECK(paddedCrop.pixels.at(insideOffset + 3) == 255);
	const size_t rightPadOffset = (static_cast<size_t>(3) * paddedCrop.width + 11) * 4;
	CHECK(paddedCrop.pixels.at(rightPadOffset + 3) == 0);
}

void testRefineTiledAndContoursRoundTrip(const std::filesystem::path & directory)
{
	const std::string json = R"({
		"manifestVersion": 1,
		"categories": [
			{
				"id": "town",
				"algorithm": "seedvr2-3b",
				"outputDirectory": "town",
				"files": [
					{
						"id": "tbcsback",
						"source": {
							"path": "input/TBCSBACK.PCX"
						},
						"type": "image",
						"refine": {
							"prompt": "Fix rocky mountain vegetation",
							"model": "flux2-klein-4b",
							"seed": 42,
							"steps": 4,
							"cfg": 1.0,
							"resolution": 1536,
							"tiled": true,
							"tileOverlap": 320,
							"contextPadding": 160,
							"feather": 14,
							"matting": true,
							"preserveColor": true,
							"referenceImage": "refs/cpkman_2_0.png",
							"contours": [
								{
									"include": true,
									"points": [[0, 126.25], [400, 100], [800, 133.75], [800, 222], [0, 222]]
								},
								{
									"include": false,
									"points": [[487.5, 178.75], [577.5, 180], [557.5, 215], [498.75, 211.25]]
								}
							]
						}
					}
				]
			}
		],
		"output": {
			"directory": "out"
		},
		"generation": {
			"scales": [4],
			"pipeline": {
				"upscale": "seedvr2"
			},
			"imageRefine": {
				"comfyDir": "flux2-runtime/comfyui",
				"pythonExecutable": "flux2-runtime/venv/Scripts/python.exe",
				"modelsDir": "flux2",
				"defaultModel": "flux2-klein-4b"
			}
		}
	})";

	const HighResMvp::GenerationJob parsed =
		HighResMvp::parseManifest(json, directory / "refine-manifest.json");
	CHECK(parsed.categories.size() == 1);
	CHECK(parsed.categories[0].files.size() == 1);
	const auto & refine = parsed.categories[0].files[0].refine;
	CHECK(refine.has_value());
	CHECK(refine->tiled.value_or(false));
	CHECK(refine->tileOverlap.value_or(0) == 320);
	CHECK(refine->contextPadding.value_or(0) == 160);
	CHECK(refine->feather.value_or(0) == 14);
	CHECK(refine->matting.value_or(false));
	CHECK(refine->preserveColor.value_or(false));
	CHECK(refine->referenceImage == "refs/cpkman_2_0.png");
	CHECK(refine->contours.size() == 2);
	CHECK(refine->contours[0].include);
	CHECK(!refine->contours[1].include);
	CHECK(refine->contours[0].points.size() == 5);

	const std::string encoded = HighResMvp::encodeGenerationJob(parsed);
	const HighResMvp::GenerationJob reparsed =
		HighResMvp::decodeGenerationJob(encoded, directory / "refine-manifest-roundtrip.json");
	const auto & roundTripped = reparsed.categories[0].files[0].refine;
	CHECK(roundTripped.has_value());
	CHECK(roundTripped->tiled.value_or(false));
	CHECK(roundTripped->tileOverlap.value_or(0) == 320);
	CHECK(roundTripped->contextPadding.value_or(0) == 160);
	CHECK(roundTripped->feather.value_or(0) == 14);
	CHECK(roundTripped->matting.value_or(false));
	CHECK(roundTripped->preserveColor.value_or(false));
	CHECK(roundTripped->referenceImage == "refs/cpkman_2_0.png");
	CHECK(roundTripped->contours.size() == 2);
	CHECK(roundTripped->contours[0].points[0].y == 126.25);
	CHECK(!roundTripped->contours[1].include);
	CHECK(reparsed.generation.imageRefine.comfyDir == "flux2-runtime/comfyui");
	CHECK(reparsed.generation.imageRefine.pythonExecutable == "flux2-runtime/venv/Scripts/python.exe");
	CHECK(reparsed.generation.imageRefine.modelsDir == "flux2");
	CHECK(reparsed.generation.imageRefine.defaultModel == "flux2-klein-4b");
}

void testEdgeFeatherManifestAndExecution(const std::filesystem::path & directory)
{
	const std::string manifestText = R"JSON({
		"manifestVersion": 1,
		"categories": [
			{
				"id": "town",
				"algorithm": "seedvr2-3b",
				"outputDirectory": "town",
				"files": [
					{
						"id": "tbcs_hal4",
						"source": { "path": "input/TBCSHAL4.DEF" },
						"type": "animation",
						"edgeFeather": {
							"width": 2.5,
							"contours": [
								{ "include": true, "points": [[4, 14], [28, 14], [28, 20], [4, 20]] },
								{ "include": false, "points": [[12, 14], [18, 14], [18, 20], [12, 20]] }
							]
						},
						"frameEdgeFeathers": {
							"1": {
								"width": 2.0,
								"contours": [
									{ "include": true, "points": [[2, 15], [30, 15], [30, 20], [2, 20]] }
								]
							}
						}
					}
				]
			}
		],
		"output": {
			"directory": "out"
		},
		"generation": {
			"scales": [4]
		}
	})JSON";
	const HighResMvp::GenerationJob parsed = HighResMvp::parseManifest(
		manifestText,
		directory / "edge-feather-manifest.json"
	);
	const auto & input = parsed.categories[0].files[0];
	CHECK(input.edgeFeather.has_value());
	CHECK(std::abs(input.edgeFeather->width - 2.5) < 1e-6);
	CHECK(input.edgeFeather->contours.size() == 2);
	CHECK(input.edgeFeather->contours[0].include);
	CHECK(!input.edgeFeather->contours[1].include);
	CHECK(input.frameEdgeFeathers.count(1) == 1);
	CHECK(std::abs(input.frameEdgeFeathers.at(1).width - 2.0) < 1e-6);

	const std::string encoded = HighResMvp::encodeGenerationJob(parsed);
	const HighResMvp::GenerationJob reparsed = HighResMvp::decodeGenerationJob(
		encoded,
		directory / "edge-feather-manifest-roundtrip.json"
	);
	const auto & rt = reparsed.categories[0].files[0];
	CHECK(rt.edgeFeather.has_value());
	CHECK(std::abs(rt.edgeFeather->width - 2.5) < 1e-6);
	CHECK(rt.edgeFeather->contours.size() == 2);
	CHECK(rt.frameEdgeFeathers.count(1) == 1);
	CHECK(std::abs(rt.frameEdgeFeathers.at(1).width - 2.0) < 1e-6);

	// Test region-masked boundary feathering on a 4x (128x80) image (1x: 32x20):
	// Top 10 rows (y=0..9) transparent, bottom 70 rows (y=10..79) solid opaque.
	HighResMvp::DecodedImage image;
	image.width = 128;
	image.height = 80;
	image.pixels.resize(static_cast<size_t>(image.width) * image.height * 4, 0);
	for(uint32_t y = 10; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const size_t idx = (static_cast<size_t>(y) * image.width + x) * 4;
			image.pixels[idx + 0] = 180;
			image.pixels[idx + 1] = 120;
			image.pixels[idx + 2] = 80;
			image.pixels[idx + 3] = 255;
		}
	}

	// Feather polygon covers bottom edge x=[10..30] (4x: x=[40..120]) and top silhouette x=[10..20],
	// with an exclude polygon over x=[14..18] (4x: x=[56..72]) at the bottom edge.
	// Left edge x=0 is completely outside all feather polygons and must stay solid 255.
	HighResMvp::ManifestEdgeFeather feather;
	feather.width = 2.0; // 8px at 4x
	feather.contours.push_back(HighResMvp::ManifestRefineContour{
		true,
		{{10.0, 12.0}, {30.0, 12.0}, {30.0, 20.0}, {10.0, 20.0}},
	});
	feather.contours.push_back(HighResMvp::ManifestRefineContour{
		false,
		{{14.0, 12.0}, {18.0, 12.0}, {18.0, 20.0}, {14.0, 20.0}},
	});
	feather.contours.push_back(HighResMvp::ManifestRefineContour{
		true,
		{{10.0, 1.0}, {20.0, 1.0}, {20.0, 7.0}, {10.0, 7.0}},
	});

	HighResMvp::applyEdgeFeatherRegions(image, 4, feather);

	const auto alphaAt = [&image](uint32_t x, uint32_t y) -> unsigned char
	{
		return image.pixels[(static_cast<size_t>(y) * image.width + x) * 4 + 3];
	};
	// Left edge (outside polygon) remains untouched solid 255.
	CHECK(alphaAt(0, 40) == 255);
	CHECK(alphaAt(0, 79) == 255);
	// Bottom edge inside include polygon (x=90, y=79 -> y=71) fades smoothly inward over 8px.
	CHECK(alphaAt(90, 79) < 32);
	CHECK(alphaAt(90, 75) > alphaAt(90, 79));
	CHECK(alphaAt(90, 75) < 200);
	CHECK(alphaAt(90, 70) == 255);
	// Deep interior inside include polygon (x=90, y=55) remains untouched 255.
	CHECK(alphaAt(90, 55) == 255);
	// Bottom edge inside exclude polygon (x=64, y=79) stays completely solid 255.
	CHECK(alphaAt(64, 79) == 255);
	// Interior alpha==0 silhouette edge (y=10) inside include polygon (x=60) feathers smoothly.
	CHECK(alphaAt(60, 10) < 32);
	CHECK(alphaAt(60, 14) > alphaAt(60, 10));
	CHECK(alphaAt(60, 14) < 200);
	CHECK(alphaAt(60, 20) == 255);
	// Interior silhouette edge outside include polygon (x=10, y=10) stays solid 255.
	CHECK(alphaAt(10, 10) == 255);
}

void testParseNvidiaGpuStatus()
{
	const HighResMvp::GpuStatus full = HighResMvp::parseNvidiaGpuStatus(
		"4120, 8188, 92, 64, 84.50, 125.00, 69\n"
	);
	CHECK(full.memoryUsedMb == 4120);
	CHECK(full.memoryTotalMb == 8188);
	CHECK(full.utilizationPercent == 92);
	CHECK(full.memoryUtilizationPercent == 64);
	CHECK(std::abs(full.powerDrawWatts - 84.5) < 0.01);
	CHECK(std::abs(full.powerLimitWatts - 125.0) < 0.01);
	CHECK(full.temperatureC == 69);

	const HighResMvp::GpuStatus partial = HighResMvp::parseNvidiaGpuStatus(
		"1679, 8188, 32, 34, 7.88, [N/A], 46\n"
	);
	CHECK(partial.memoryUsedMb == 1679);
	CHECK(std::abs(partial.powerDrawWatts - 7.88) < 0.01);
	CHECK(partial.powerLimitWatts < 0.0);
	CHECK(partial.temperatureC == 46);

	const HighResMvp::GpuStatus legacy = HighResMvp::parseNvidiaGpuStatus(
		"2048, 8192, 50, 25\n"
	);
	CHECK(legacy.memoryUsedMb == 2048);
	CHECK(legacy.powerDrawWatts < 0.0);
	CHECK(legacy.temperatureC < 0);
}

void testDagReusePlacementsAndTransforms(const std::filesystem::path & directory)
{
	const auto makeImage = [](uint32_t w, uint32_t h)
	{
		HighResMvp::DecodedImage img;
		img.width = w;
		img.height = h;
		img.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
		return img;
	};
	const auto fillRect = [](
		HighResMvp::DecodedImage & img,
		uint32_t x0,
		uint32_t y0,
		uint32_t w,
		uint32_t h,
		unsigned char r,
		unsigned char g,
		unsigned char b
	)
	{
		for(uint32_t y = y0; y < y0 + h; ++y)
		{
			for(uint32_t x = x0; x < x0 + w; ++x)
			{
				const size_t o = (static_cast<size_t>(y) * img.width + x) * 4;
				img.pixels[o + 0] = r;
				img.pixels[o + 1] = g;
				img.pixels[o + 2] = b;
				img.pixels[o + 3] = 255;
			}
		}
	};

	// Source: 8x8 icon with left half red and right half blue, opaque center.
	HighResMvp::DecodedImage src = makeImage(8, 8);
	fillRect(src, 1, 1, 3, 6, 220, 30, 30);
	fillRect(src, 4, 1, 3, 6, 30, 60, 230);

	HighResMvp::ManifestMapping mapping;
	mapping.generic = true;
	mapping.mode = "replace";
	mapping.scope = "frame";
	mapping.processing.algorithm = "precomposed";

	HighResMvp::ManifestMappingOperation blankBg;
	blankBg.type = "blank";
	blankBg.output = "canvas";
	blankBg.width = 20;
	blankBg.height = 10;
	blankBg.scaleWithOutput = true;
	mapping.operations.push_back(blankBg);

	HighResMvp::ManifestMappingOperation upSrc;
	upSrc.type = "upscale";
	upSrc.input = "source";
	upSrc.output = "part:main";
	mapping.operations.push_back(upSrc);

	HighResMvp::ManifestMappingOperation trimSrc;
	trimSrc.type = "trim";
	trimSrc.input = "part:main";
	trimSrc.output = "part:main";
	trimSrc.threshold = 16;
	mapping.operations.push_back(trimSrc);

	// Placement 0: left half normal at (0, 1), 8x8.
	HighResMvp::ManifestMappingOperation fit0;
	fit0.type = "fit";
	fit0.input = "part:main";
	fit0.output = "p0";
	fit0.fit = "stretch";
	fit0.width = 8;
	fit0.height = 8;
	fit0.scaleWithOutput = true;
	mapping.operations.push_back(fit0);

	HighResMvp::ManifestMappingOperation comp0;
	comp0.type = "composite";
	comp0.input = "p0";
	comp0.guide = "canvas";
	comp0.left = 0;
	comp0.top = 1;
	comp0.scaleWithOutput = true;
	mapping.operations.push_back(comp0);

	// Placement 1: flipped horizontally + half opacity at (10.5, 1), 8x8.
	HighResMvp::ManifestMappingOperation fit1;
	fit1.type = "fit";
	fit1.input = "part:main";
	fit1.output = "p1";
	fit1.fit = "stretch";
	fit1.width = 8;
	fit1.height = 8;
	fit1.scaleWithOutput = true;
	mapping.operations.push_back(fit1);

	HighResMvp::ManifestMappingOperation flip1;
	flip1.type = "flip";
	flip1.input = "p1";
	flip1.output = "p1";
	flip1.horizontal = true;
	mapping.operations.push_back(flip1);

	HighResMvp::ManifestMappingOperation comp1;
	comp1.type = "composite";
	comp1.input = "p1";
	comp1.guide = "canvas";
	comp1.left = 10.5;
	comp1.top = 1;
	comp1.opacity = 0.5;
	comp1.scaleWithOutput = true;
	mapping.operations.push_back(comp1);

	// Placement 2: rotated 90 degrees over placement 0 with box-center anchor.
	HighResMvp::ManifestMappingOperation fit2;
	fit2.type = "fit";
	fit2.input = "part:main";
	fit2.output = "p2";
	fit2.fit = "stretch";
	fit2.width = 4;
	fit2.height = 4;
	fit2.scaleWithOutput = true;
	mapping.operations.push_back(fit2);

	HighResMvp::ManifestMappingOperation rot2;
	rot2.type = "rotate";
	rot2.input = "p2";
	rot2.output = "p2";
	rot2.angle = 90.0;
	mapping.operations.push_back(rot2);

	HighResMvp::ManifestMappingOperation comp2;
	comp2.type = "composite";
	comp2.input = "p2";
	comp2.guide = "canvas";
	comp2.left = 6;
	comp2.top = 3;
	comp2.width = 4;
	comp2.height = 4;
	comp2.anchor = "box-center";
	comp2.scaleWithOutput = true;
	mapping.operations.push_back(comp2);

	int upscaleCalls = 0;
	HighResMvp::MappingExecutionContext ctx;
	ctx.outputScale = 2;
	ctx.upscaleX4 = [&upscaleCalls](
		const HighResMvp::DecodedImage & in,
		HighResMvp::DecodedImage & out,
		std::string & err
	)
	{
		++upscaleCalls;
		return HighResMvp::resizeArea(in, in.width * 4, in.height * 4, out, err);
	};

	HighResMvp::DecodedImage output;
	std::string error;
	CHECK(HighResMvp::processMappingLayers(
		mapping,
		{HighResMvp::MappingLayer{"source", src}},
		output,
		error,
		2,
		&ctx
	));
	// Shared part must be upscaled only once across all 3 placements.
	CHECK(upscaleCalls == 1);
	CHECK(output.width == 40);
	CHECK(output.height == 20);
	// Corner outside all placements remains transparent.
	CHECK(output.pixels[(0 * output.width + 0) * 4 + 3] == 0);
	// Placement 0 left side (x=2, y=10) is red (opaque).
	const size_t p0Left = (10 * output.width + 2) * 4;
	CHECK(output.pixels[p0Left + 3] == 255);
	CHECK(output.pixels[p0Left + 0] > 180);
	CHECK(output.pixels[p0Left + 2] < 80);
	// Placement 1 starts at 10.5 * 2 = 21; flipped horizontally -> left side is blue with ~50% alpha.
	const size_t p1Left = (10 * output.width + 22) * 4;
	CHECK(output.pixels[p1Left + 3] >= 115 && output.pixels[p1Left + 3] <= 140);
	CHECK(output.pixels[p1Left + 2] > 180);
	CHECK(output.pixels[p1Left + 0] < 80);

	// Round-trip manifest codec for new DAG operation fields.
	const HighResMvp::GenerationJob parsed = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "cat",
				"files": [{
					"id": "src1",
					"source": {"path": "src.png"},
					"type": "image",
					"quantization": {"mode": "fixed", "bits": 6},
					"denoise": {"enabled": true, "radius": 3, "spatialSigma": 2.2, "colorSigma": 20.5}
				}]
			}],
			"output": {"directory": "out"},
			"mappings": [{
				"id": "dag-placement-test",
				"action": "override",
				"mode": "replace",
				"scope": "frame",
				"sources": [{"category": "cat", "file": "src1", "role": "source"}],
				"target": {"category": "cat", "resourceId": "out1", "kind": "image", "groupIndex": 0, "frameIndex": 0},
				"scales": [2],
				"operations": [
					{"type": "blank", "output": "canvas", "width": 20, "height": 10, "scaleWithOutput": true},
					{"type": "upscale", "input": "source", "output": "part:main"},
					{"type": "fit", "input": "part:main", "output": "p1", "fit": "stretch", "width": 8, "height": 8, "scaleWithOutput": true},
					{"type": "rotate", "input": "p1", "output": "p1", "angle": 90},
					{"type": "composite", "input": "p1", "guide": "canvas", "left": 10.5, "top": 1, "width": 8, "height": 8, "anchor": "box-center", "opacity": 0.5, "scaleWithOutput": true}
				],
				"processing": {"algorithm": "precomposed", "operations": []}
			}],
			"generation": {"scales": [2]}
		})",
		directory / "dag-manifest.json"
	);
	const HighResMvp::GenerationJob decoded = HighResMvp::decodeGenerationJob(
		HighResMvp::encodeGenerationJob(parsed),
		directory / "dag-manifest.json"
	);
	CHECK(decoded.mappings.size() == 1);
	const auto & ops = decoded.mappings.front().operations;
	CHECK(ops.size() == 5);
	CHECK(ops.at(0).type == "blank");
	CHECK(ops.at(0).output == "canvas");
	CHECK(ops.at(1).output == "part:main");
	CHECK(std::abs(ops.at(3).angle - 90.0) < 1e-6);
	CHECK(std::abs(ops.at(4).left - 10.5) < 1e-6);
	CHECK(std::abs(ops.at(4).opacity - 0.5) < 1e-6);
	CHECK(ops.at(4).anchor == "box-center");
	const auto & file0 = decoded.categories.front().files.front();
	CHECK(file0.quantization.has_value());
	CHECK(file0.quantization->mode == HighResMvp::QuantizationMode::FIXED);
	CHECK(file0.quantization->bits == 6);
	CHECK(file0.denoise.has_value());
	CHECK(file0.denoise->enabled.value_or(false));
	CHECK(file0.denoise->radius == 3);
	CHECK(std::abs(file0.denoise->spatialSigma - 2.2f) < 1e-4f);
	CHECK(std::abs(file0.denoise->colorSigma - 20.5f) < 1e-4f);

	// Arbitrary-angle supersampled bicubic rotation + vertical flip centered onto a fixed canvas.
	HighResMvp::DecodedImage diag;
	diag.width = 30;
	diag.height = 30;
	diag.pixels.assign(30 * 30 * 4, 0);
	for(uint32_t i = 5; i < 25; ++i)
	{
		for(int dy = -1; dy <= 1; ++dy)
		{
			const int py = static_cast<int>(29 - i) + dy;
			if(py < 0 || py >= 30)
				continue;
			const size_t off = (static_cast<size_t>(py) * 30 + i) * 4;
			diag.pixels[off + 0] = 200;
			diag.pixels[off + 1] = 80;
			diag.pixels[off + 2] = 40;
			diag.pixels[off + 3] = 255;
		}
	}
	HighResMvp::DecodedImage rotPos;
	HighResMvp::DecodedImage rotFlipped;
	CHECK(HighResMvp::rotateImage(diag, 22.5, rotPos, error));
	CHECK(rotPos.width > diag.width && rotPos.height > diag.height);
	CHECK(HighResMvp::flipImage(rotPos, false, true, rotFlipped, error));
	HighResMvp::DecodedImage blankCanvas;
	blankCanvas.width = 30;
	blankCanvas.height = 30;
	blankCanvas.pixels.assign(30 * 30 * 4, 0);
	HighResMvp::DecodedImage centeredPos;
	HighResMvp::DecodedImage centeredNeg;
	CHECK(HighResMvp::compositeImage(
		blankCanvas,
		rotPos,
		(static_cast<int>(blankCanvas.width) - static_cast<int>(rotPos.width)) / 2,
		(static_cast<int>(blankCanvas.height) - static_cast<int>(rotPos.height)) / 2,
		centeredPos,
		error
	));
	CHECK(HighResMvp::compositeImage(
		blankCanvas,
		rotFlipped,
		(static_cast<int>(blankCanvas.width) - static_cast<int>(rotFlipped.width)) / 2,
		(static_cast<int>(blankCanvas.height) - static_cast<int>(rotFlipped.height)) / 2,
		centeredNeg,
		error
	));
	// Center pixel remains opaque warm brown; transparent corner stays clear.
	const size_t midOff = (15 * 30 + 15) * 4;
	CHECK(centeredPos.pixels[midOff + 3] > 200);
	CHECK(centeredPos.pixels[midOff + 0] > 160);
	CHECK(centeredPos.pixels[0 * 4 + 3] == 0);
	CHECK(centeredNeg.pixels[(14 * 30 + 15) * 4 + 3] > 200);

	std::cout << "[PASS] DAG reuse placements and transforms\n";
}

int main(int argc, char ** argv)
{
	const std::filesystem::path directory =
		std::filesystem::temp_directory_path() / "vcmi-realesrgan-core-test";
	try
	{
		std::filesystem::remove_all(directory);
		std::filesystem::create_directories(directory);
		if(argc > 1 && std::string(argv[1]) == "--worker-protocol")
		{
			testWorkerProtocol();
			testControlFrame();
			std::filesystem::remove_all(directory);
			std::cout << "[PASS] worker protocol tests\n";
			return 0;
		}
		testPcxDecode(directory);
		testAreaResize();
		testImageOperations();
		testTransparentUpscaleAlphaMask(directory);
		testDenoiseWithoutRealEsrgan(directory);
		testPngRoundTrip(directory);
		testHashing();
		testImageMemoryCache();
		testRealEsrganMemoryCacheReuse();
		testTerrainTileUpscaler();
		testTerrainTileResourceStems();
		testOreMineEdgePreservation();
		testSourceGuidedCutoutEdgeColors();
		testTransparentColorBleed(directory);
		testTransparentOpaqueInferencePrep();
		testDeditherBilateral1x();
		testTerrainSeamArbitraryResourceName(directory);
		testBilateralDenoise();
		testDefDecode(directory);
		testDefAnimationClassification();
		testLodEntry(directory);
		testRemovedCacheDirectoryField(directory);
		testManifestParsing(directory);
		testRefineTiledAndContoursRoundTrip(directory);
		testEdgeFeatherManifestAndExecution(directory);
		testGenericMappingParsing(directory);
		testTypedGenerationService(directory);
		testArchiveInputWithoutDiskCache(directory);
		testGenericMappingExecution(directory);
		testPartialFrameMappingKeepsWholeAnimation(directory);
		testNestedAnimationLayout(directory);
		testCategoryPackMapping(directory);
		testNestedCategoryPackPaths(directory);
		testCategoryPackResume(directory);
		testCategoryPackCancellationResume(directory);
		testWorkerProtocol();
		testControlFrame();
		testParseNvidiaGpuStatus();
		if(argc > 1)
		{
			testWorkerProcessClient(directory, argv[1]);
			testWorkerCsv(directory, argv[1]);
			if(HighResMvp::isInProcessRealEsrganBackendAvailable())
				testWorkerProcessCancel(directory, argv[1]);
		}
		if(argc > 2
			&& std::string(argv[2]) == "--gpu-smoke"
			&& HighResMvp::isInProcessRealEsrganBackendAvailable())
		{
			testWorkerProcessSuccess(directory, argv[1]);
		}
		testZipWriter(directory);
		testUtf8Paths();
		testMaskedForegroundMapping();
		testGenericUpscaledForegroundComposition();
		testCropUpscaledReusesGeneratedPackSource(directory);
		testSpecializedCropUpscaledKeepBlackBorder();
		testGenericH3ShadowOperations();
		testDagReusePlacementsAndTransforms(directory);
		std::filesystem::remove_all(directory);
		std::cout << "[PASS] core generator tests\n";
		return 0;
	}
	catch(const std::exception & exception)
	{
		std::filesystem::remove_all(directory);
		std::cerr << "[FAIL] " << exception.what() << '\n';
		return 1;
	}
}
