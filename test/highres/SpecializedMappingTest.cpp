/*
 * SpecializedMappingTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/realesrgan_mvp/src/SpecializedMapping.h"

namespace
{
HighResMvp::DecodedImage solidImage(
	uint32_t width,
	uint32_t height,
	std::array<unsigned char, 4> color
)
{
	HighResMvp::DecodedImage image;
	image.width = width;
	image.height = height;
	image.quantizationBits = 8;
	image.pixels.reserve(static_cast<size_t>(width) * height * 4);
	for(size_t pixel = 0; pixel < static_cast<size_t>(width) * height; ++pixel)
		image.pixels.insert(image.pixels.end(), color.begin(), color.end());
	return image;
}

bool replicateX4(
	const HighResMvp::DecodedImage & source,
	HighResMvp::DecodedImage & output,
	std::string &
)
{
	output.width = source.width * 4;
	output.height = source.height * 4;
	output.quantizationBits = source.quantizationBits;
	output.pixels.resize(static_cast<size_t>(output.width) * output.height * 4);
	for(uint32_t y = 0; y < output.height; ++y)
	{
		for(uint32_t x = 0; x < output.width; ++x)
		{
			const size_t sourceOffset =
				(static_cast<size_t>(y / 4) * source.width + x / 4) * 4;
			const size_t outputOffset =
				(static_cast<size_t>(y) * output.width + x) * 4;
			std::copy_n(
				source.pixels.begin() + sourceOffset,
				4,
				output.pixels.begin() + outputOffset
			);
		}
	}
	return true;
}
}

TEST(SpecializedMappingTest, CoversConfiguredResourceFamilies)
{
	for(const char * algorithm : {
			"special.upscale-crop-fit",
			"special.foreground",
			"special.creature-small",
			"special.spellint",
			"special.flagport",
			"special.hero-info-icons",
			"special.menu-keying",
			"special.crop-upscaled",
			"special.un-specialty",
		})
	{
		EXPECT_TRUE(HighResMvp::isSpecializedMappingAlgorithm(algorithm));
	}
}

TEST(SpecializedMappingTest, CreatureSmallCapsAlphaWithGuideAfterOpaqueUpscale)
{
	HighResMvp::DecodedImage source = solidImage(16, 16, {80, 120, 80, 255});
	HighResMvp::DecodedImage guide = solidImage(16, 16, {0, 0, 0, 0});
	const auto setPixel = [](
		HighResMvp::DecodedImage & image,
		uint32_t x,
		uint32_t y,
		std::array<uint8_t, 4> color
	)
	{
		const size_t offset =
			(static_cast<size_t>(y) * image.width + x) * 4;
		std::copy(color.begin(), color.end(), image.pixels.begin() + offset);
	};
	for(uint32_t y = 3; y < 13; ++y)
	{
		for(uint32_t x = 3; x < 13; ++x)
		{
			if(x > 4 && x < 11 && y > 4 && y < 11)
				continue;
			setPixel(guide, x, y, {230, 200, 40, 255});
		}
	}
	std::vector<uint8_t> expectedAlpha;
	expectedAlpha.reserve(static_cast<size_t>(guide.width) * guide.height);
	for(size_t offset = 3; offset < guide.pixels.size(); offset += 4)
		expectedAlpha.push_back(guide.pixels[offset]);
	const uint32_t guideWidth = guide.width;
	const uint32_t guideHeight = guide.height;

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.creature-small";
	mapping.target.frameIndex = 0;

	const auto opaqueUpscaler = [](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & output,
		std::string & error
	)
	{
		if(!replicateX4(input, output, error))
			return false;
		for(size_t offset = 3; offset < output.pixels.size(); offset += 4)
			output.pixels[offset] = 255;
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	const auto loadAnimation = [](
		const std::string &,
		const HighResMvp::SpecializedAnimation *& animation,
		std::string &
	)
	{
		static const HighResMvp::SpecializedAnimation empty;
		animation = &empty;
		return true;
	};
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"source", std::move(source), {}},
			{"guide", std::move(guide), {}},
		},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			opaqueUpscaler,
			loadAnimation,
		},
		output,
		error
	)) << error;

	ASSERT_EQ(output.width, guideWidth * 2);
	ASSERT_EQ(output.height, guideHeight * 2);
	size_t alphaAboveGuide = 0;
	size_t visiblePixels = 0;
	for(uint32_t y = 0; y < output.height; ++y)
	{
		for(uint32_t x = 0; x < output.width; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * output.width + x) * 4 + 3;
			const size_t expectedOffset =
				static_cast<size_t>(y / 2) * guideWidth + x / 2;
			alphaAboveGuide +=
				output.pixels[offset] > expectedAlpha[expectedOffset];
			visiblePixels += output.pixels[offset] != 0;
		}
	}
	EXPECT_EQ(alphaAboveGuide, 0);
	EXPECT_GT(visiblePixels, 0);
	EXPECT_EQ(output.pixels[(16 * output.width + 16) * 4 + 3], 0);
}

TEST(SpecializedMappingTest, MenuKeyingPreservesSourceAlphaAcrossOpaqueUpscale)
{
	HighResMvp::DecodedImage source = solidImage(16, 16, {220, 0, 0, 0});
	for(uint32_t y = 4; y < 12; ++y)
	{
		for(uint32_t x = 4; x < 12; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			source.pixels[offset + 0] = 0;
			source.pixels[offset + 1] = 220;
			source.pixels[offset + 2] = 0;
			source.pixels[offset + 3] = 255;
		}
	}

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.menu-keying";
	HighResMvp::ManifestMappingOperation operation;
	operation.type = "menu-keying";
	operation.x = 8;
	operation.y = 8;
	operation.horizontal = true;
	operation.vertical = true;
	mapping.operations.push_back(operation);

	const auto opaqueUpscaler = [](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & output,
		std::string & error
	)
	{
		if(!replicateX4(input, output, error))
			return false;
		for(size_t offset = 3; offset < output.pixels.size(); offset += 4)
			output.pixels[offset] = 255;
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", std::move(source), {}},
			{"background", solidImage(16, 16, {10, 20, 30, 255}), {}},
		},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			opaqueUpscaler,
			{},
		},
		output,
		error
	)) << error;

	const size_t exterior = (static_cast<size_t>(4) * output.width + 4) * 4;
	const size_t center = (static_cast<size_t>(16) * output.width + 16) * 4;
	EXPECT_EQ(output.pixels[exterior + 3], 0);
	EXPECT_EQ(output.pixels[center + 3], 255);
	size_t partialAlphaPixels = 0;
	size_t partialRed = 0;
	size_t partialGreen = 0;
	for(size_t offset = 3; offset < output.pixels.size(); offset += 4)
	{
		const uint8_t alpha = output.pixels[offset];
		if(alpha > 0 && alpha < 255)
		{
			++partialAlphaPixels;
			partialRed += output.pixels[offset - 3];
			partialGreen += output.pixels[offset - 2];
		}
	}
	EXPECT_GT(partialAlphaPixels, 0u);
	EXPECT_LT(partialRed / partialAlphaPixels, 100u);
	EXPECT_GT(partialGreen / partialAlphaPixels, 120u);
}

TEST(SpecializedMappingTest, MenuKeyingReplacesBackgroundColoredSilhouette)
{
	HighResMvp::DecodedImage source = solidImage(20, 20, {200, 10, 10, 0});
	for(uint32_t y = 2; y < 18; ++y)
	{
		for(uint32_t x = 2; x < 18; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			source.pixels[offset + 3] = 255;
		}
	}
	for(uint32_t y = 7; y < 13; ++y)
	{
		for(uint32_t x = 7; x < 13; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			source.pixels[offset + 0] = 0;
			source.pixels[offset + 1] = 220;
			source.pixels[offset + 2] = 0;
		}
	}

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.menu-keying";
	HighResMvp::ManifestMappingOperation operation;
	operation.type = "menu-keying";
	operation.x = 10;
	operation.y = 10;
	operation.horizontal = true;
	operation.vertical = true;
	mapping.operations.push_back(operation);

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", std::move(source), {}},
			{"background", solidImage(20, 20, {220, 0, 0, 255}), {}},
		},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			replicateX4,
			{},
		},
		output,
		error
	)) << error;

	const size_t cloud = (static_cast<size_t>(6) * output.width + 6) * 4;
	const size_t icon = (static_cast<size_t>(20) * output.width + 20) * 4;
	EXPECT_EQ(output.pixels[cloud + 3], 255);
	EXPECT_NEAR(output.pixels[cloud + 0], 220, 4);
	EXPECT_NEAR(output.pixels[cloud + 1], 0, 4);
	EXPECT_NEAR(output.pixels[cloud + 2], 0, 4);
	EXPECT_EQ(output.pixels[icon + 3], 255);
}

TEST(SpecializedMappingTest, MenuKeyingFillsSmallHolesWithoutFillingCloud)
{
	HighResMvp::DecodedImage source = solidImage(64, 64, {20, 30, 40, 0});
	const auto setPixel = [
		&source
	](uint32_t x, uint32_t y, std::array<uint8_t, 4> color)
	{
		const size_t offset =
			(static_cast<size_t>(y) * source.width + x) * 4;
		std::copy(color.begin(), color.end(), source.pixels.begin() + offset);
	};

	for(uint32_t y = 8; y < 56; ++y)
	{
		for(uint32_t x = 8; x < 56; ++x)
			setPixel(x, y, {40, 30, 40, 255});
	}
	for(uint32_t y = 8; y < 56; ++y)
	{
		for(uint32_t x = 8; x < 11; ++x)
			setPixel(x, y, {180, 40, 40, 255});
		for(uint32_t x = 53; x < 56; ++x)
			setPixel(x, y, {180, 40, 40, 255});
	}
	for(uint32_t x = 8; x < 56; ++x)
	{
		for(uint32_t y = 8; y < 11; ++y)
			setPixel(x, y, {180, 40, 40, 255});
		for(uint32_t y = 53; y < 56; ++y)
			setPixel(x, y, {180, 40, 40, 255});
	}
	for(uint32_t y = 24; y < 40; ++y)
	{
		for(uint32_t x = 24; x < 40; ++x)
			setPixel(x, y, {180, 40, 40, 255});
	}
	for(uint32_t y = 30; y < 35; ++y)
	{
		for(uint32_t x = 30; x < 35; ++x)
			setPixel(x, y, {50, 40, 40, 255});
	}

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.menu-keying";
	HighResMvp::ManifestMappingOperation operation;
	operation.type = "menu-keying";
	operation.x = 32;
	operation.y = 32;
	operation.horizontal = true;
	operation.vertical = true;
	mapping.operations.push_back(operation);

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", std::move(source), {}},
			{"background", solidImage(64, 64, {20, 30, 40, 255}), {}},
		},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			replicateX4,
			{},
		},
		output,
		error
	)) << error;

	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data()
			+ static_cast<size_t>(y) * output.width * 4 + x * 4;
	};
	const uint8_t * cloudInterior = pixel(16 * 2, 16 * 2);
	const uint8_t * ring = pixel(10 * 2, 16 * 2);
	const uint8_t * smallHole = pixel(32 * 2, 32 * 2);
	EXPECT_EQ(cloudInterior[0], 20);
	EXPECT_EQ(cloudInterior[1], 30);
	EXPECT_EQ(cloudInterior[2], 40);
	EXPECT_EQ(cloudInterior[3], 255);
	EXPECT_EQ(ring[0], 180);
	EXPECT_EQ(ring[1], 40);
	EXPECT_EQ(ring[2], 40);
	EXPECT_EQ(ring[3], 255);
	EXPECT_EQ(smallHole[0], 50);
	EXPECT_EQ(smallHole[1], 40);
	EXPECT_EQ(smallHole[2], 40);
	EXPECT_EQ(smallHole[3], 255);
}

TEST(SpecializedMappingTest, UpscaleCropFitUsesSelectedOutputScale)
{
	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.upscale-crop-fit";
	mapping.target.canvas = HighResMvp::ManifestCanvas{3, 2, 0, 0};

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{{
			"base",
			solidImage(2, 2, {40, 80, 120, 255}),
			{},
		}},
		HighResMvp::SpecializedMappingContext{
			3,
			{},
			replicateX4,
			{},
		},
		output,
		error
	)) << error;
	EXPECT_EQ(output.width, 9);
	EXPECT_EQ(output.height, 6);
	EXPECT_EQ(output.pixels.size(), static_cast<size_t>(9) * 6 * 4);
}

TEST(SpecializedMappingTest, CropUpscaledCropsInX4Coordinates)
{
	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.crop-upscaled";
	HighResMvp::ManifestMappingOperation crop;
	crop.type = "crop-upscaled";
	crop.x = 1;
	crop.y = 1;
	crop.width = 1;
	crop.height = 2;
	mapping.operations.push_back(crop);

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{{
			"base",
			solidImage(3, 3, {20, 140, 220, 255}),
			{},
		}},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			replicateX4,
			{},
		},
		output,
		error
	)) << error;
	EXPECT_EQ(output.width, 2);
	EXPECT_EQ(output.height, 4);
}

TEST(SpecializedMappingTest, UnSpecialtyComposesUpscalesAndScalesToTargetCanvas)
{
	HighResMvp::DecodedImage foreground = solidImage(80, 80, {0, 0, 0, 0});
	for(uint32_t y = 22; y < 58; ++y)
	{
		for(uint32_t x = 28; x < 52; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * foreground.width + x) * 4;
			foreground.pixels[offset + 0] = 220;
			foreground.pixels[offset + 1] = 30;
			foreground.pixels[offset + 2] = 30;
			foreground.pixels[offset + 3] = 255;
		}
	}

	uint32_t upscaledInputWidth = 0;
	uint32_t upscaledInputHeight = 0;
	const auto recordingUpscaler = [
		&upscaledInputWidth,
		&upscaledInputHeight
	](
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string & error
	)
	{
		upscaledInputWidth = source.width;
		upscaledInputHeight = source.height;
		return replicateX4(source, output, error);
	};

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.un-specialty";
	mapping.target.canvas = HighResMvp::ManifestCanvas{32, 32, 0, 0};

	HighResMvp::DecodedImage output32;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"background", solidImage(58, 64, {20, 40, 180, 255}), {}},
			{"foreground", foreground, {}},
		},
		HighResMvp::SpecializedMappingContext{
			4,
			{},
			recordingUpscaler,
			{},
		},
		output32,
		error
	)) << error;
	EXPECT_EQ(upscaledInputWidth, 58u);
	EXPECT_EQ(upscaledInputHeight, 58u);
	EXPECT_EQ(output32.width, 128u);
	EXPECT_EQ(output32.height, 128u);

	const auto pixel = [&output32](uint32_t x, uint32_t y)
	{
		return output32.pixels.data()
			+ static_cast<size_t>(y) * output32.width * 4 + x * 4;
	};
	const uint8_t * corner = pixel(4, 4);
	const uint8_t * center = pixel(64, 96);
	EXPECT_EQ(corner[3], 255);
	EXPECT_GT(corner[2], 140);
	EXPECT_LT(corner[0], 60);
	EXPECT_EQ(center[3], 255);
	EXPECT_GT(center[0], 160);
	EXPECT_LT(center[2], 80);

	mapping.target.canvas = HighResMvp::ManifestCanvas{44, 44, 0, 0};
	HighResMvp::DecodedImage output44;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"background", solidImage(58, 64, {20, 40, 180, 255}), {}},
			{"foreground", std::move(foreground), {}},
		},
		HighResMvp::SpecializedMappingContext{
			4,
			{},
			recordingUpscaler,
			{},
		},
		output44,
		error
	)) << error;
	EXPECT_EQ(output44.width, 176u);
	EXPECT_EQ(output44.height, 176u);
}

TEST(SpecializedMappingTest, RejectsNonX4UpscalerOutput)
{
	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.upscale-crop-fit";
	mapping.target.canvas = HighResMvp::ManifestCanvas{2, 2, 0, 0};

	const auto invalidUpscaler = [](
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string &
	)
	{
		output = source;
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_FALSE(HighResMvp::processSpecializedMapping(
		mapping,
		{{
			"base",
			solidImage(2, 2, {20, 40, 60, 255}),
			{},
		}},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			invalidUpscaler,
			{},
		},
		output,
		error
	));
	EXPECT_NE(error.find("X4"), std::string::npos);
}
