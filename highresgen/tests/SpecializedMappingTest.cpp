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

#include "../realesrgan_mvp/src/SpecializedMapping.h"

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
			"special.adventure-frame",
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
		HighResMvp::MappingAnimationPtr & animation,
		std::string &
	)
	{
		static const auto empty = std::make_shared<HighResMvp::SpecializedAnimation>();
		animation = empty;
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

TEST(SpecializedMappingTest, UnSpecialtySupportsExplicitCropAndFlipX)
{
	HighResMvp::DecodedImage foreground = solidImage(100, 100, {0, 0, 0, 0});
	const auto fillRect = [&](
		uint32_t x,
		uint32_t y,
		uint32_t width,
		uint32_t height,
		std::array<unsigned char, 4> color
	)
	{
		for(uint32_t py = y; py < y + height; ++py)
		{
			for(uint32_t px = x; px < x + width; ++px)
			{
				const size_t offset =
					(static_cast<size_t>(py) * foreground.width + px) * 4;
				std::copy(
					color.begin(),
					color.end(),
					foreground.pixels.begin() + offset
				);
			}
		}
	};
	// Green marker outside crop; red on left half and yellow on right half inside [20, 60) x [20, 60).
	fillRect(0, 20, 10, 40, {30, 220, 30, 255});
	fillRect(20, 20, 20, 40, {220, 30, 30, 255});
	fillRect(40, 20, 20, 40, {220, 220, 30, 255});

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.un-specialty";
	mapping.target.canvas = HighResMvp::ManifestCanvas{32, 32, 0, 0};
	const std::string cropMeta =
		R"({"flipX":true,"crop":{"x":20,"y":20,"width":40,"height":40}})";
	mapping.metadataJson = cropMeta;

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"background", solidImage(58, 64, {20, 40, 180, 255}), {}},
			{"foreground", std::move(foreground), {}},
		},
		HighResMvp::SpecializedMappingContext{
			2,
			cropMeta,
			replicateX4,
			{},
		},
		output,
		error
	)) << error;
	ASSERT_EQ(output.width, 64u);
	ASSERT_EQ(output.height, 64u);

	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data()
			+ static_cast<size_t>(y) * output.width * 4 + x * 4;
	};
	// After flipX, yellow (originally right) is on the left, red (originally left) is on the right.
	const uint8_t * leftSample = pixel(16, 32);
	const uint8_t * rightSample = pixel(48, 32);
	EXPECT_GT(leftSample[0], 180);
	EXPECT_GT(leftSample[1], 180);
	EXPECT_LT(leftSample[2], 80);
	EXPECT_GT(rightSample[0], 180);
	EXPECT_LT(rightSample[1], 80);
	EXPECT_LT(rightSample[2], 80);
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

TEST(SpecializedMappingTest, AdventureFrameKeepsUniformScaleAndMatchesGuideBodySize)
{
	const auto fillRect = [](
		HighResMvp::DecodedImage & image,
		uint32_t x,
		uint32_t y,
		uint32_t width,
		uint32_t height,
		std::array<unsigned char, 4> color
	)
	{
		for(uint32_t py = y; py < y + height; ++py)
		{
			for(uint32_t px = x; px < x + width; ++px)
			{
				const size_t offset =
					(static_cast<size_t>(py) * image.width + px) * 4;
				std::copy(
					color.begin(),
					color.end(),
					image.pixels.begin() + offset
				);
			}
		}
	};
	const auto opaqueBounds = [](const HighResMvp::DecodedImage & image)
	{
		uint32_t left = image.width;
		uint32_t top = image.height;
		uint32_t right = 0;
		uint32_t bottom = 0;
		for(uint32_t y = 0; y < image.height; ++y)
		{
			for(uint32_t x = 0; x < image.width; ++x)
			{
				if(image.pixels[(static_cast<size_t>(y) * image.width + x) * 4 + 3] < 200)
					continue;
				left = std::min(left, x);
				top = std::min(top, y);
				right = std::max(right, x);
				bottom = std::max(bottom, y);
			}
		}
		return std::array<uint32_t, 4>{left, top, right - left + 1, bottom - top + 1};
	};

	HighResMvp::DecodedImage guide = solidImage(64, 64, {0, 0, 0, 0});
	fillRect(guide, 10, 48, 12, 10, {0, 0, 0, 64});
	fillRect(guide, 22, 16, 20, 40, {200, 50, 40, 255});

	HighResMvp::DecodedImage sourceIdle = solidImage(200, 200, {0, 0, 0, 0});
	fillRect(sourceIdle, 50, 138, 30, 16, {0, 0, 0, 128});
	fillRect(sourceIdle, 80, 70, 40, 80, {220, 60, 50, 255});

	HighResMvp::DecodedImage sourceAction = sourceIdle;
	fillRect(sourceAction, 110, 50, 10, 20, {40, 200, 220, 255});

	HighResMvp::SpecializedAnimation sourceAnim;
	sourceAnim.emplace(
		HighResMvp::SpecializedFrame{2, 0},
		HighResMvp::MappingLayer{"source", sourceIdle, {}}
	);
	sourceAnim.emplace(
		HighResMvp::SpecializedFrame{1, 0},
		HighResMvp::MappingLayer{"source", sourceAction, {}}
	);
	HighResMvp::SpecializedAnimation guideAnim;
	guideAnim.emplace(
		HighResMvp::SpecializedFrame{0, 0},
		HighResMvp::MappingLayer{"guide", guide, {}}
	);

	const auto sourceAnimPtr = std::make_shared<HighResMvp::SpecializedAnimation>(sourceAnim);
	const auto guideAnimPtr = std::make_shared<HighResMvp::SpecializedAnimation>(guideAnim);

	const auto loadAnim = [sourceAnimPtr, guideAnimPtr](
		const std::string & role,
		HighResMvp::MappingAnimationPtr & animation,
		std::string &
	)
	{
		if(role == "source")
		{
			animation = sourceAnimPtr;
			return true;
		}
		if(role == "guide")
		{
			animation = guideAnimPtr;
			return true;
		}
		return false;
	};

	const std::string metaJson =
		R"({"referenceSourceGroup":2,"referenceSourceFrame":0,"referenceTargetGroup":0,"referenceTargetFrame":0,"mappedSourceFrames":[[2,0],[1,0]]})";

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.adventure-frame";
	mapping.metadataJson = metaJson;

	HighResMvp::DecodedImage outIdle;
	HighResMvp::DecodedImage outAction;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"source", sourceIdle, {}},
			{"guide", guide, {}},
		},
		HighResMvp::SpecializedMappingContext{2, metaJson, replicateX4, loadAnim},
		outIdle,
		error
	)) << error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"source", sourceAction, {}},
			{"guide", guide, {}},
		},
		HighResMvp::SpecializedMappingContext{2, metaJson, replicateX4, loadAnim},
		outAction,
		error
	)) << error;

	EXPECT_EQ(outIdle.width, 128u);
	EXPECT_EQ(outIdle.height, 128u);
	EXPECT_EQ(outAction.width, 128u);
	EXPECT_EQ(outAction.height, 128u);

	const auto idleBounds = opaqueBounds(outIdle);
	const auto actionBounds = opaqueBounds(outAction);
	// Idle body matches guide's 20x40 body at 2x (40x80) at x=44, y=32 instead of filling 128x128.
	EXPECT_EQ(idleBounds[0], 44u);
	EXPECT_EQ(idleBounds[1], 32u);
	EXPECT_EQ(idleBounds[2], 40u);
	EXPECT_EQ(idleBounds[3], 80u);
	// Action frame keeps the exact same scale, width, and foot line (bottom=112) while weapon extends upward to y=12.
	EXPECT_EQ(actionBounds[0], 44u);
	EXPECT_EQ(actionBounds[1], 12u);
	EXPECT_EQ(actionBounds[2], 40u);
	EXPECT_EQ(actionBounds[3], 100u);
	// Shadow pixel to the left of the feet is still preserved.
	const size_t shadowOffset = (static_cast<size_t>(104) * outIdle.width + 30) * 4;
	EXPECT_GT(outIdle.pixels[shadowOffset + 3], 60);
	EXPECT_LT(outIdle.pixels[shadowOffset + 3], 200);
}

TEST(SpecializedMappingTest, AdventureFrameSupportsFlipXAndExplicitCropOverride)
{
	const auto fillRect = [](
		HighResMvp::DecodedImage & image,
		uint32_t x,
		uint32_t y,
		uint32_t width,
		uint32_t height,
		std::array<unsigned char, 4> color
	)
	{
		for(uint32_t py = y; py < y + height; ++py)
		{
			for(uint32_t px = x; px < x + width; ++px)
			{
				const size_t offset =
					(static_cast<size_t>(py) * image.width + px) * 4;
				std::copy(
					color.begin(),
					color.end(),
					image.pixels.begin() + offset
				);
			}
		}
	};

	HighResMvp::DecodedImage guide = solidImage(64, 64, {0, 0, 0, 0});
	fillRect(guide, 16, 16, 32, 32, {100, 100, 100, 255});

	HighResMvp::DecodedImage source = solidImage(100, 100, {0, 0, 0, 0});
	// Left half red, right half blue inside [20, 60) x [20, 60), plus green marker outside crop at x=[0, 10).
	fillRect(source, 0, 20, 10, 40, {40, 220, 40, 255});
	fillRect(source, 20, 20, 20, 40, {220, 40, 40, 255});
	fillRect(source, 40, 20, 20, 40, {40, 40, 220, 255});

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.adventure-frame";
	const std::string cropMeta =
		R"({"flipX":true,"crop":{"x":20,"y":20,"width":40,"height":40}})";
	mapping.metadataJson = cropMeta;

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"source", source, {}},
			{"guide", guide, {}},
		},
		HighResMvp::SpecializedMappingContext{1, cropMeta, replicateX4, {}},
		output,
		error
	)) << error;
	EXPECT_EQ(output.width, 64u);
	EXPECT_EQ(output.height, 64u);
	// After flipX, blue (originally right) is now on the left, red (originally left) on the right, and green outside crop is excluded.
	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data()
			+ (static_cast<size_t>(y) * output.width + x) * 4;
	};
	EXPECT_GT(pixel(16, 32)[2], 180);
	EXPECT_LT(pixel(16, 32)[0], 80);
	EXPECT_GT(pixel(48, 32)[0], 180);
	EXPECT_LT(pixel(48, 32)[2], 80);
	EXPECT_LT(pixel(4, 32)[1], 80);
}

TEST(SpecializedMappingTest, CropUpscaledReusesGeneratedSourceAndScalesToTargetCanvas)
{
	HighResMvp::DecodedImage nativeSource = solidImage(58, 64, {10, 10, 10, 255});
	HighResMvp::DecodedImage generatedX4 = solidImage(58 * 4, 64 * 4, {20, 20, 20, 255});
	const auto fillRect = [](
		HighResMvp::DecodedImage & image,
		uint32_t x,
		uint32_t y,
		uint32_t width,
		uint32_t height,
		std::array<unsigned char, 4> color
	)
	{
		for(uint32_t py = y; py < y + height; ++py)
		{
			for(uint32_t px = x; px < x + width; ++px)
			{
				const size_t offset =
					(static_cast<size_t>(py) * image.width + px) * 4;
				std::copy(
					color.begin(),
					color.end(),
					image.pixels.begin() + offset
				);
			}
		}
	};
	// Crop is [4, 58) x [16, 52) => 54x36 native, 216x144 at x4.
	// Paint left half red and right half blue inside the x4 crop region.
	fillRect(generatedX4, 4 * 4, 16 * 4, 27 * 4, 36 * 4, {220, 30, 30, 255});
	fillRect(generatedX4, 31 * 4, 16 * 4, 27 * 4, 36 * 4, {30, 40, 220, 255});

	HighResMvp::ManifestMapping mapping;
	mapping.processing.algorithm = "special.crop-upscaled";
	mapping.target.canvas = HighResMvp::ManifestCanvas{48, 32, 0, 0};
	HighResMvp::ManifestMappingOperation crop;
	crop.type = "crop-upscaled";
	crop.input = "base";
	crop.x = 4;
	crop.y = 16;
	crop.width = 54;
	crop.height = 36;
	mapping.operations.push_back(crop);

	bool upscaleCalled = false;
	const auto failUpscaler = [&upscaleCalled](
		const HighResMvp::DecodedImage &,
		HighResMvp::DecodedImage &,
		std::string & error
	)
	{
		upscaleCalled = true;
		error = "Upscaler must not be invoked when generated HD source is reused.";
		return false;
	};
	const auto loadGenerated = [&generatedX4](
		const std::string & role,
		int & sourceScale,
		HighResMvp::DecodedImage & out,
		std::string &
	)
	{
		if(role != "base")
			return false;
		sourceScale = 4;
		out = generatedX4;
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{{"base", nativeSource, {}}},
		HighResMvp::SpecializedMappingContext{
			2,
			{},
			failUpscaler,
			{},
			loadGenerated,
		},
		output,
		error
	)) << error;
	EXPECT_FALSE(upscaleCalled);
	ASSERT_EQ(output.width, 96u);
	ASSERT_EQ(output.height, 64u);

	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data()
			+ (static_cast<size_t>(y) * output.width + x) * 4;
	};
	EXPECT_GT(pixel(20, 32)[0], 200);
	EXPECT_LT(pixel(20, 32)[2], 60);
	EXPECT_GT(pixel(76, 32)[2], 200);
	EXPECT_LT(pixel(76, 32)[0], 60);

	// Verify flipX mirrors the cropped output horizontally.
	mapping.metadataJson = R"({"flipX":true})";
	HighResMvp::DecodedImage flipped;
	EXPECT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{{"base", std::move(nativeSource), {}}},
		HighResMvp::SpecializedMappingContext{
			2,
			mapping.metadataJson,
			failUpscaler,
			{},
			loadGenerated,
		},
		flipped,
		error
	)) << error;
	EXPECT_FALSE(upscaleCalled);
	ASSERT_EQ(flipped.width, 96u);
	ASSERT_EQ(flipped.height, 64u);
	const size_t leftIdx = (32u * flipped.width + 20u) * 4u;
	const size_t rightIdx = (32u * flipped.width + 76u) * 4u;
	EXPECT_GT(flipped.pixels[leftIdx + 2], 200);
	EXPECT_LT(flipped.pixels[leftIdx + 0], 60);
	EXPECT_GT(flipped.pixels[rightIdx + 0], 200);
	EXPECT_LT(flipped.pixels[rightIdx + 2], 60);
}

TEST(SpecializedMappingTest, CropUpscaledAppliesDetectedTargetBlackBorder)
{
	HighResMvp::DecodedImage nativeSource = solidImage(58, 64, {210, 140, 80, 255});
	HighResMvp::DecodedImage targetOriginal = solidImage(48, 32, {180, 160, 140, 255});
	for(uint32_t x = 0; x < targetOriginal.width; ++x)
	{
		for(uint32_t y : {0u, targetOriginal.height - 1u})
		{
			const size_t offset = (static_cast<size_t>(y) * targetOriginal.width + x) * 4;
			targetOriginal.pixels[offset + 0] = 0;
			targetOriginal.pixels[offset + 1] = 0;
			targetOriginal.pixels[offset + 2] = 0;
			targetOriginal.pixels[offset + 3] = 255;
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
			targetOriginal.pixels[offset + 3] = 255;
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
	context.outputScale = 2;
	context.metadataJson = mapping.metadataJson;
	context.upscaleX4 = [](
		const HighResMvp::DecodedImage & input,
		HighResMvp::DecodedImage & out,
		std::string &
	)
	{
		out = solidImage(input.width * 4, input.height * 4, {210, 140, 80, 255});
		return true;
	};

	HighResMvp::DecodedImage output;
	std::string error;
	ASSERT_TRUE(HighResMvp::processSpecializedMapping(
		mapping,
		{
			{"base", nativeSource, {}},
			{"black-border-target", targetOriginal, {}},
		},
		context,
		output,
		error
	)) << error;

	ASSERT_EQ(output.width, 96u);
	ASSERT_EQ(output.height, 64u);
	const auto pixel = [&output](uint32_t x, uint32_t y)
	{
		return output.pixels.data()
			+ (static_cast<size_t>(y) * output.width + x) * 4;
	};
	// 1px target black border scales to 2px at 2x output.
	for(uint32_t x = 0; x < output.width; ++x)
	{
		EXPECT_EQ(pixel(x, 0)[0], 0);
		EXPECT_EQ(pixel(x, 1)[0], 0);
		EXPECT_EQ(pixel(x, 62)[0], 0);
		EXPECT_EQ(pixel(x, 63)[0], 0);
	}
	for(uint32_t y = 0; y < output.height; ++y)
	{
		EXPECT_EQ(pixel(0, y)[0], 0);
		EXPECT_EQ(pixel(1, y)[0], 0);
		EXPECT_EQ(pixel(94, y)[0], 0);
		EXPECT_EQ(pixel(95, y)[0], 0);
	}
	// Interior pixels stay intact.
	EXPECT_GT(pixel(2, 2)[0], 190);
	EXPECT_GT(pixel(48, 32)[0], 190);
	EXPECT_GT(pixel(93, 61)[0], 190);
}
