/*
 * InterfaceKeyingTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/composition/InterfaceKeying.h"

namespace
{
QImage solidImage(int width, int height, QRgb color)
{
	QImage image(width, height, QImage::Format_RGBA8888);
	for(int y = 0; y < height; ++y)
	{
		uchar * row = image.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			row[x * 4] = qRed(color);
			row[x * 4 + 1] = qGreen(color);
			row[x * 4 + 2] = qBlue(color);
			row[x * 4 + 3] = qAlpha(color);
		}
	}
	return image;
}

void paintQuadrants(QImage & image, const QRect & area)
{
	const int splitX = area.left() + area.width() / 2;
	const int splitY = area.top() + area.height() / 2;
	for(int y = area.top(); y <= area.bottom(); ++y)
	{
		for(int x = area.left(); x <= area.right(); ++x)
		{
			const QRgb color =
				x < splitX
					? (y < splitY ? qRgba(220, 40, 20, 255) : qRgba(40, 200, 60, 255))
					: (y < splitY ? qRgba(40, 80, 220, 255) : qRgba(220, 200, 40, 255));
			image.setPixel(x, y, color);
		}
	}
}
}

TEST(InterfaceKeyingTest, KeysEnclosedBackgroundRegions)
{
	QImage source = solidImage(15, 15, qRgba(220, 40, 20, 255));
	QImage background = solidImage(15, 15, qRgba(8, 24, 32, 255));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			source.setPixel(x, y, qRgba(8, 24, 32, 255));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(7, 7)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(1, 1)), 255);
}

TEST(InterfaceKeyingTest, PreservesEnclosedForegroundInsideTransparentSilhouette)
{
	QImage source = solidImage(41, 41, qRgba(220, 40, 20, 255));
	QImage background = solidImage(41, 41, qRgba(8, 24, 32, 255));
	for(int y = 0; y < source.height(); ++y)
	{
		for(int x = 0; x < source.width(); ++x)
		{
			if(x < 8 || x >= 33 || y < 8 || y >= 33)
				source.setPixel(x, y, qRgba(0, 0, 0, 0));
		}
	}
	for(int y = 16; y < 25; ++y)
		for(int x = 16; x < 25; ++x)
			source.setPixel(x, y, qRgba(8, 24, 32, 255));
	source.setPixel(20, 20, qRgba(220, 40, 20, 255));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(20, 20)), 255);
	EXPECT_EQ(qAlpha(mask.pixel(4, 4)), 0);
}

TEST(InterfaceKeyingTest, SoftensForegroundBoundary)
{
	QImage source = solidImage(31, 31, qRgba(0, 0, 0, 0));
	const QImage background = solidImage(31, 31, qRgba(8, 24, 32, 255));
	for(int y = 10; y < 21; ++y)
		for(int x = 10; x < 21; ++x)
			source.setPixel(x, y, qRgba(220, 40, 20, 255));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	EXPECT_GT(qAlpha(mask.pixel(8, 15)), 0);
	EXPECT_LT(qAlpha(mask.pixel(8, 15)), 255);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, PreservesDistinctForegroundPixels)
{
	const QImage source = solidImage(7, 7, qRgba(220, 40, 20, 255));
	const QImage background = solidImage(7, 7, qRgba(8, 24, 32, 255));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	for(int y = 0; y < mask.height(); ++y)
		for(int x = 0; x < mask.width(); ++x)
			EXPECT_EQ(qAlpha(mask.pixel(x, y)), 255);
}

TEST(InterfaceKeyingTest, PreservesSourceAlpha)
{
	const QImage source = solidImage(7, 7, qRgba(220, 40, 20, 128));
	const QImage background = solidImage(7, 7, qRgba(8, 24, 32, 255));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(3, 3)), 128);
}

TEST(InterfaceKeyingTest, BridgesTransparentGapsInAlphaSilhouette)
{
	QImage source = solidImage(31, 31, qRgba(0, 0, 0, 0));
	const QImage background = solidImage(31, 31, qRgba(8, 24, 32, 255));
	for(int y = 10; y < 21; ++y)
		for(int x = 10; x < 21; ++x)
			source.setPixel(x, y, qRgba(220, 40, 20, 255));
	source.setPixel(15, 10, qRgba(220, 40, 20, 0));

	const QImage mask = InterfaceKeying::buildAlphaMask(source, background);

	ASSERT_FALSE(mask.isNull());
	EXPECT_GT(qAlpha(mask.pixel(15, 10)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, KeysBorderConnectedOpaqueBackground)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	for(int y = 8; y < 23; ++y)
		for(int x = 8; x < 23; ++x)
			source.setPixel(x, y, qRgba(220, 40, 20, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 8; y < 23; ++y)
		for(int x = 8; x < 23; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, PreservesEnclosedOpaqueForegroundMatchingBackground)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	for(int y = 10; y < 21; ++y)
	{
		for(int x = 10; x < 21; ++x)
		{
			if(x == 10 || x == 20 || y == 10 || y == 20)
				source.setPixel(x, y, qRgba(220, 40, 20, 255));
		}
	}
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 10; y < 21; ++y)
	{
		for(int x = 10; x < 21; ++x)
		{
			if(x == 10 || x == 20 || y == 10 || y == 20)
				guide.setPixel(x, y, qRgba(255, 255, 255, 255));
		}
	}

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, FillsRegionsEnclosedByBoundarySmoothing)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 10; y < 21; ++y)
	{
		for(int x = 10; x < 21; ++x)
		{
			if(x == 10 || x == 20 || y == 10 || y == 20)
			{
				source.setPixel(x, y, qRgba(220, 40, 20, 255));
				guide.setPixel(x, y, qRgba(255, 255, 255, 255));
			}
		}
	}
	source.setPixel(10, 15, qRgba(80, 50, 30, 255));
	guide.setPixel(10, 15, qRgba(0, 0, 0, 0));

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, RejectsUniformOpaqueImage)
{
	const QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 10; y < 21; ++y)
		for(int x = 10; x < 21; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	EXPECT_TRUE(InterfaceKeying::buildOpaqueAlphaMask(source, guide).isNull());
}

TEST(InterfaceKeyingTest, PreservesSmallForegroundOnNearlyUniformBackground)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 13; y < 18; ++y)
	{
		for(int x = 13; x < 17; ++x)
		{
			source.setPixel(x, y, qRgba(220, 40, 20, 255));
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));
		}
	}

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
}

TEST(InterfaceKeyingTest, RemovesOpaqueArtifactsOutsideAlignedGuide)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 8; y < 23; ++y)
	{
		for(int x = 8; x < 23; ++x)
		{
			source.setPixel(x, y, qRgba(220, 40, 20, 255));
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));
		}
	}
	for(int x = 0; x < 31; ++x)
	{
		source.setPixel(x, 0, qRgba(20, 220, 220, 255));
		source.setPixel(x, 30, qRgba(20, 220, 220, 255));
	}
	for(int y = 1; y < 30; ++y)
	{
		source.setPixel(0, y, qRgba(20, 220, 220, 255));
		source.setPixel(30, y, qRgba(20, 220, 220, 255));
	}
	source.setPixel(15, 15, qRgba(20, 220, 220, 255));

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, RemovesGuideUnsupportedArtifacts)
{
	QImage source = solidImage(31, 31, qRgba(80, 50, 30, 255));
	for(int x = 0; x < source.width(); ++x)
		source.setPixel(x, 0, qRgba(220, 40, 20, 255));
	for(int y = 8; y < 23; ++y)
		for(int x = 8; x < 23; ++x)
			source.setPixel(x, y, qRgba(200, 150, 30, 255));
	for(int y = 25; y < 27; ++y)
		for(int x = 4; x < 6; ++x)
			source.setPixel(x, y, qRgba(220, 40, 20, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage mask = InterfaceKeying::buildOpaqueAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(30, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(4, 25)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, UsesGuideAlphaAsOpaqueSourceMask)
{
	const QImage source = solidImage(15, 15, qRgba(220, 40, 20, 255));
	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage mask = InterfaceKeying::buildGuideAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(7, 7)), 255);
}

TEST(InterfaceKeyingTest, ProjectsGuideBoundaryAcrossAspectCrop)
{
	const QImage source = solidImage(16, 20, qRgba(220, 40, 20, 255));
	QImage guide = solidImage(8, 8, qRgba(0, 0, 0, 0));
	for(int y = 2; y < 6; ++y)
		for(int x = 2; x < 6; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage mask = InterfaceKeying::buildGuideAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 2);
}

TEST(InterfaceKeyingTest, ProjectsGuideBoundaryAcrossLandscapeCrop)
{
	const QImage source = solidImage(20, 16, qRgba(220, 40, 20, 255));
	QImage guide = solidImage(8, 8, qRgba(0, 0, 0, 0));
	for(int y = 2; y < 6; ++y)
		for(int x = 2; x < 6; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage mask = InterfaceKeying::buildGuideAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 2);
}

TEST(InterfaceKeyingTest, FitsRectangularGuideByItsShorterAspect)
{
	QImage mask = solidImage(40, 30, qRgba(0, 0, 0, 0));
	QImage guide = solidImage(20, 20, qRgba(0, 0, 0, 0));
	for(int y = 6; y < 24; ++y)
		for(int x = 11; x < 29; ++x)
			mask.setPixel(x, y, qRgba(255, 255, 255, 255));
	for(int y = 4; y < 16; ++y)
		for(int x = 4; x < 16; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 2);
}

TEST(InterfaceKeyingTest, PreservesTransparentGuideHoles)
{
	const QImage source = solidImage(15, 15, qRgba(220, 40, 20, 255));
	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));
	for(int y = 6; y < 9; ++y)
		for(int x = 6; x < 9; ++x)
			guide.setPixel(x, y, qRgba(0, 0, 0, 0));

	const QImage mask = InterfaceKeying::buildGuideAlphaMask(source, guide);

	ASSERT_FALSE(mask.isNull());
	EXPECT_EQ(qAlpha(mask.pixel(7, 7)), 0);
	EXPECT_EQ(qAlpha(mask.pixel(4, 7)), 255);
}

TEST(InterfaceKeyingTest, RejectsEmptyGuide)
{
	const QImage source = solidImage(15, 15, qRgba(220, 40, 20, 255));
	const QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));

	EXPECT_TRUE(InterfaceKeying::buildGuideAlphaMask(source, guide).isNull());
}

TEST(InterfaceKeyingTest, AlignsTranslatedGuideToSourceContent)
{
	QImage source = solidImage(30, 30, qRgba(80, 50, 30, 255));
	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 3; y < 11; ++y)
	{
		for(int x = 3; x < 11; ++x)
		{
			const QRgb color =
				x < 7 ? (y < 7 ? qRgba(220, 40, 20, 255) : qRgba(40, 200, 60, 255)) : (y < 7 ? qRgba(40, 80, 220, 255) : qRgba(220, 200, 40, 255));
			guide.setPixel(x, y, color);
		}
	}
	for(int y = 8; y < 24; ++y)
	{
		for(int x = 10; x < 26; ++x)
		{
			const QRgb color =
				x < 18 ? (y < 16 ? qRgba(220, 40, 20, 255) : qRgba(40, 200, 60, 255)) : (y < 16 ? qRgba(40, 80, 220, 255) : qRgba(220, 200, 40, 255));
			source.setPixel(x, y, color);
		}
	}

	const std::optional<InterfaceKeying::GuideCutout> cutout = InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_FALSE(cutout->mask.isNull());
	EXPECT_FALSE(cutout->alignedSource.isNull());
}

TEST(InterfaceKeyingTest, TrimsBackgroundInsideGuideBoundary)
{
	QImage source = solidImage(31, 31, qRgba(35, 90, 190, 255));
	paintQuadrants(source, QRect(8, 8, 15, 15));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(2, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(29, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, PreservesEnclosedGuideForegroundMatchingBackground)
{
	QImage source = solidImage(31, 31, qRgba(0, 0, 0, 0));
	paintQuadrants(source, QRect(0, 0, 31, 31));
	paintQuadrants(source, QRect(12, 12, 7, 7));
	for(int y = 12; y < 19; ++y)
		for(int x = 12; x < 19; ++x)
			source.setPixel(x, y, qRgba(245, 245, 245, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));
	paintQuadrants(guide, QRect(6, 6, 3, 3));
	for(int y = 6; y < 9; ++y)
		for(int x = 6; x < 9; ++x)
			guide.setPixel(x, y, qRgba(245, 245, 245, 255));

	QImage background = solidImage(31, 31, qRgba(0, 0, 0, 0));
	paintQuadrants(background, QRect(0, 0, 31, 31));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(2, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, TrimsExteriorConnectedBackgroundInsideGuide)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(12, 12, 7, 7));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(8, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, TrimsExtrapolatedBackgroundInsideGuide)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(12, 12, 7, 7));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	for(int y = 7; y < 25; ++y)
		for(int x = 7; x < 25; ++x)
			background.setPixel(x, y, qRgba(0, 0, 0, 0));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(8, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, IgnoresInteriorBackgroundPatchesDuringExtrapolation)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(10, 10, 11, 11));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	for(int y = 7; y < 25; ++y)
		for(int x = 7; x < 25; ++x)
			background.setPixel(x, y, qRgba(0, 0, 0, 0));
	background.setPixel(10, 15, qRgba(40, 200, 60, 255));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(12, 15)), 255);
}

TEST(InterfaceKeyingTest, UsesHighResolutionEdgeToProtectGuidedForeground)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(12, 12, 7, 7));
	for(int y = 12; y < 19; ++y)
		for(int x = 12; x < 19; ++x)
			source.setPixel(x, y, qRgba(30, 94, 90, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, ReportsBorderConnectedGuideDetailsForCompositing)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(11, 11, 9, 9));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 4, 7, 7));
	for(int y = 0; y < 2; ++y)
		for(int x = 0; x < 2; ++x)
			guide.setPixel(x, y, qRgba(220, 40, 20, 255));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->mask.pixel(3, 3)), 0);
	EXPECT_GT(qAlpha(cutout->guideDetailMask.pixel(3, 3)), 0);
	EXPECT_EQ(qAlpha(cutout->guideDetailMask.pixel(15, 15)), 0);
}

TEST(InterfaceKeyingTest, SkipsBorderConnectedGuideComponentsOverlappingMainSilhouette)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(11, 11, 9, 9));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 4, 7, 7));
	for(int y = 0; y < 4; ++y)
		guide.setPixel(7, y, qRgba(40, 80, 220, 255));
	for(int y = 0; y < 2; ++y)
		for(int x = 0; x < 2; ++x)
			guide.setPixel(x, y, qRgba(220, 40, 20, 255));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->guideDetailMask.pixel(3, 3)), 0);
	EXPECT_EQ(qAlpha(cutout->guideDetailMask.pixel(15, 3)), 0);
}

TEST(InterfaceKeyingTest, RestoresConnectedForegroundOutsideGuide)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(10, 10, 11, 11));
	source.setPixel(21, 15, qRgba(220, 40, 20, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(5, 5, 5, 5));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->mask.pixel(21, 15)), 0);
}

TEST(InterfaceKeyingTest, FillsGuideHolesInsideClosedUnifiedBoundary)
{
	QImage source = solidImage(31, 31, qRgba(220, 40, 20, 255));
	for(int y = 12; y < 18; ++y)
		for(int x = 12; x < 18; ++x)
			source.setPixel(x, y, qRgba(30, 60, 90, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));
	for(int y = 6; y < 9; ++y)
		for(int x = 6; x < 9; ++x)
			guide.setPixel(x, y, qRgba(0, 0, 0, 0));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
	EXPECT_GT(qAlpha(cutout->mask.pixel(10, 15)), 0);
}

TEST(InterfaceKeyingTest, RemovesScatteredUnifiedCutoutComponents)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(10, 10, 11, 11));
	source.setPixel(2, 2, qRgba(220, 40, 20, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));
	guide.setPixel(1, 1, qRgba(220, 40, 20, 255));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->mask.pixel(15, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(2, 2)), 0);
}

TEST(InterfaceKeyingTest, KeepsEnclosedGuideForegroundOverMatchingBackground)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	paintQuadrants(source, QRect(10, 10, 11, 11));
	for(int y = 15; y < 17; ++y)
		for(int x = 15; x < 17; ++x)
			source.setPixel(x, y, qRgba(30, 60, 90, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(5, 5, 5, 5));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, AlignsRefinedBodySizeWithGuide)
{
	QImage source = solidImage(31, 31, qRgba(25, 30, 45, 255));
	paintQuadrants(source, QRect(7, 7, 17, 17));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 9, 9));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(cutout->mask, guide), 8);
}

TEST(InterfaceKeyingTest, RemovesDetachedPixelsOutsideMainContour)
{
	QImage source = solidImage(30, 30, qRgba(25, 30, 45, 255));
	paintQuadrants(source, QRect(8, 8, 16, 16));
	source.setPixel(4, 4, qRgba(220, 40, 20, 255));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 4, 8, 8));
	guide.setPixel(2, 2, qRgba(220, 40, 20, 255));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(4, 4)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(16, 16)), 255);
}

TEST(InterfaceKeyingTest, SimplifiesMaskToClosedMainSilhouette)
{
	QImage source = solidImage(31, 31, qRgba(25, 30, 45, 255));
	QImage mask = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 8; y < 24; ++y)
	{
		for(int x = 8; x < 24; ++x)
			mask.setPixel(x, y, qRgba(255, 255, 255, 255));
	}
	for(int y = 13; y < 18; ++y)
		for(int x = 13; x < 18; ++x)
			mask.setPixel(x, y, qRgba(0, 0, 0, 0));
	for(int y = 2; y < 4; ++y)
		for(int x = 2; x < 4; ++x)
			mask.setPixel(x, y, qRgba(255, 255, 255, 255));

	const QImage simplified =
		InterfaceKeying::simplifyMainSilhouetteMask(mask, source);

	ASSERT_FALSE(simplified.isNull());
	EXPECT_GT(qAlpha(simplified.pixel(15, 15)), 0);
	EXPECT_EQ(qAlpha(simplified.pixel(2, 2)), 0);
}

TEST(InterfaceKeyingTest, CarvesPixelsOutsideGuideEnvelope)
{
	QImage source = solidImage(31, 31, qRgba(25, 30, 45, 255));
	QImage mask = solidImage(31, 31, qRgba(255, 255, 255, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	QImage background = solidImage(31, 31, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(10, 10, 11, 11));

	const QImage carved =
		InterfaceKeying::carveBackgroundLikePixelsOutsideGuide(
			mask,
			guide,
			source,
			background
		);

	ASSERT_FALSE(carved.isNull());
	EXPECT_EQ(qAlpha(carved.pixel(2, 2)), 0);
	EXPECT_EQ(qAlpha(carved.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, CarvesBackgroundColorsNearGuideEdge)
{
	QImage source = solidImage(31, 31, qRgba(25, 30, 45, 255));
	source.setPixel(8, 15, qRgba(80, 150, 220, 255));
	QImage mask = solidImage(31, 31, qRgba(255, 255, 255, 255));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	QImage background = solidImage(31, 31, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(10, 10, 11, 11));
	background.setPixel(8, 15, qRgba(80, 150, 220, 255));

	const QImage carved =
		InterfaceKeying::carveBackgroundLikePixelsOutsideGuide(
			mask,
			guide,
			source,
			background
		);

	ASSERT_FALSE(carved.isNull());
	EXPECT_EQ(qAlpha(carved.pixel(8, 15)), 0);
	EXPECT_EQ(qAlpha(carved.pixel(15, 15)), 255);
}

TEST(InterfaceKeyingTest, PreservesThinStalkThroughContourSmoothing)
{
	QImage source = solidImage(30, 30, qRgba(25, 30, 45, 255));
	paintQuadrants(source, QRect(8, 18, 14, 9));
	for(int y = 10; y < 18; ++y)
		source.setPixel(14, y, qRgba(220, 40, 20, 255));
	paintQuadrants(source, QRect(12, 6, 6, 4));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 9, 7, 5));
	for(int y = 5; y < 9; ++y)
		guide.setPixel(7, y, qRgba(220, 40, 20, 255));
	paintQuadrants(guide, QRect(6, 3, 3, 2));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->mask.pixel(14, 15)), 0);
	EXPECT_GT(qAlpha(cutout->mask.pixel(14, 8)), 0);
}

TEST(InterfaceKeyingTest, FillsTransparentHolesInsideMainContour)
{
	QImage source = solidImage(30, 30, qRgba(25, 30, 45, 255));
	paintQuadrants(source, QRect(8, 8, 16, 16));
	for(int y = 14; y < 18; ++y)
		for(int x = 14; x < 18; ++x)
			source.setPixel(x, y, qRgba(0, 0, 0, 0));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 4, 8, 8));
	for(int y = 7; y < 9; ++y)
		for(int x = 7; x < 9; ++x)
			guide.setPixel(x, y, qRgba(0, 0, 0, 0));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_GT(qAlpha(cutout->mask.pixel(15, 15)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(10, 15)), 255);
}

TEST(InterfaceKeyingTest, PreservesTransparentConcavityInsideGuideOutline)
{
	QImage source = solidImage(30, 30, qRgba(25, 30, 45, 255));
	paintQuadrants(source, QRect(0, 0, 30, 30));

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(3, 3, 3, 10));
	paintQuadrants(guide, QRect(9, 3, 3, 10));
	paintQuadrants(guide, QRect(3, 10, 9, 3));

	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(14, 12)), 0);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(8, 14)), 255);
	EXPECT_GT(qAlpha(cutout->mask.pixel(22, 14)), 240);
}

TEST(InterfaceKeyingTest, RejectsUnrelatedGuideAndSource)
{
	const QImage source = solidImage(31, 31, qRgba(20, 80, 220, 255));
	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			guide.setPixel(x, y, qRgba(220, 40, 20, 255));

	EXPECT_FALSE(InterfaceKeying::buildGuideCutout(source, guide).has_value());
}

TEST(InterfaceKeyingTest, BuildsCutoutFromFactionBackgroundWithUncorrelatedGuide)
{
	QImage source = solidImage(31, 31, qRgba(30, 60, 90, 255));
	for(int y = 12; y < 19; ++y)
	{
		for(int x = 12; x < 19; ++x)
		{
			source.setPixel(
				x,
				y,
				qRgba(
					(x * 47) & 0xff,
					(y * 67) & 0xff,
					((x + y) * 31) & 0xff,
					255
				)
			);
		}
	}

	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	paintQuadrants(guide, QRect(4, 4, 7, 7));

	const QImage background = solidImage(31, 31, qRgba(30, 60, 90, 255));
	const std::optional<InterfaceKeying::GuideCutout> cutout =
		InterfaceKeying::buildGuideCutout(source, guide, background);

	ASSERT_TRUE(cutout.has_value());
	EXPECT_EQ(qAlpha(cutout->mask.pixel(15, 15)), 255);
	EXPECT_EQ(qAlpha(cutout->mask.pixel(2, 2)), 0);
}

TEST(InterfaceKeyingTest, MeasuresBoundaryDeviationAgainstGuide)
{
	QImage mask = solidImage(31, 31, qRgba(0, 0, 0, 0));
	QImage guide = solidImage(31, 31, qRgba(0, 0, 0, 0));
	for(int y = 10; y < 21; ++y)
	{
		for(int x = 10; x < 21; ++x)
		{
			mask.setPixel(x, y, qRgba(255, 255, 255, 255));
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));
		}
	}

	EXPECT_EQ(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 0);

	for(int y = 10; y < 21; ++y)
		for(int x = 10; x < 21; ++x)
			guide.setPixel(x, y, qRgba(0, 0, 0, 0));
	for(int y = 13; y < 24; ++y)
		for(int x = 13; x < 24; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 1);

	for(int y = 13; y < 24; ++y)
		for(int x = 13; x < 24; ++x)
			guide.setPixel(x, y, qRgba(0, 0, 0, 0));
	for(int y = 14; y < 17; ++y)
		for(int x = 3; x < 28; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	EXPECT_GT(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 4);
}

TEST(InterfaceKeyingTest, MeasuresBoundaryDeviationAfterGuideScaling)
{
	QImage mask = solidImage(31, 31, qRgba(0, 0, 0, 0));
	QImage guide = solidImage(15, 15, qRgba(0, 0, 0, 0));
	for(int y = 10; y < 21; ++y)
		for(int x = 10; x < 21; ++x)
			mask.setPixel(x, y, qRgba(255, 255, 255, 255));
	for(int y = 4; y < 11; ++y)
		for(int x = 4; x < 11; ++x)
			guide.setPixel(x, y, qRgba(255, 255, 255, 255));

	EXPECT_LE(InterfaceKeying::opaqueBoundaryDeviation(mask, guide), 2);
}
