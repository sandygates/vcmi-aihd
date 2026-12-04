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
		})
	{
		EXPECT_TRUE(HighResMvp::isSpecializedMappingAlgorithm(algorithm));
	}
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
