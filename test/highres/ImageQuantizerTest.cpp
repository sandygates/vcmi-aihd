/*
 * ImageQuantizerTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/imaging/ImageQuantizer.h"

#include <QColor>

TEST(ImageQuantizerTest, RoundsChannelsToFiveBitLevels)
{
	QImage image(4, 1, QImage::Format_RGBA8888);
	image.setPixelColor(0, 0, QColor(0, 3, 7, 255));
	image.setPixelColor(1, 0, QColor(4, 8, 252, 255));
	image.setPixelColor(2, 0, QColor(251, 255, 127, 255));
	image.setPixelColor(3, 0, QColor(129, 130, 131, 255));

	const QImage result = ImageQuantizer::toBits(image, 5);

	EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 8, 255));
	EXPECT_EQ(result.pixelColor(1, 0), QColor(8, 8, 255, 255));
	EXPECT_EQ(result.pixelColor(2, 0), QColor(248, 255, 128, 255));
	EXPECT_EQ(result.pixelColor(3, 0), QColor(128, 128, 128, 255));
}

TEST(ImageQuantizerTest, PreservesAlpha)
{
	QImage image(3, 1, QImage::Format_RGBA8888);
	image.setPixelColor(0, 0, QColor(17, 33, 49, 0));
	image.setPixelColor(1, 0, QColor(17, 33, 49, 127));
	image.setPixelColor(2, 0, QColor(17, 33, 49, 255));

	const QImage result = ImageQuantizer::toBits(image, 5);

	EXPECT_EQ(result.pixelColor(0, 0).alpha(), 0);
	EXPECT_EQ(result.pixelColor(1, 0).alpha(), 127);
	EXPECT_EQ(result.pixelColor(2, 0).alpha(), 255);
	EXPECT_EQ(result.pixelColor(2, 0).rgb(), qRgb(16, 32, 48));
}

TEST(ImageQuantizerTest, KeepsOpaqueImagesInRgbFormat)
{
	QImage image(2, 2, QImage::Format_RGB888);
	image.fill(QColor(20, 40, 60, 255));

	const QImage result = ImageQuantizer::toBits(image, 5);

	EXPECT_EQ(result.format(), QImage::Format_RGB888);
	EXPECT_EQ(result.pixelColor(0, 0), QColor(24, 40, 64, 255));
}

TEST(ImageQuantizerTest, RoundsChannelsToSevenBitLevels)
{
	QImage image(4, 1, QImage::Format_RGBA8888);
	image.setPixelColor(0, 0, QColor(0, 1, 3, 255));
	image.setPixelColor(1, 0, QColor(4, 5, 7, 255));
	image.setPixelColor(2, 0, QColor(8, 250, 254, 255));
	image.setPixelColor(3, 0, QColor(129, 130, 131, 255));

	const QImage result = ImageQuantizer::toBits(image, 7);

	EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 2, 4, 255));
	EXPECT_EQ(result.pixelColor(1, 0), QColor(4, 6, 8, 255));
	EXPECT_EQ(result.pixelColor(2, 0), QColor(8, 250, 254, 255));
	EXPECT_EQ(result.pixelColor(3, 0), QColor(130, 130, 132, 255));
}

TEST(ImageQuantizerTest, RoundsChannelsToSixBitLevels)
{
	QImage image(4, 1, QImage::Format_RGBA8888);
	image.setPixelColor(0, 0, QColor(0, 1, 2, 255));
	image.setPixelColor(1, 0, QColor(1, 2, 3, 255));
	image.setPixelColor(2, 0, QColor(4, 5, 7, 255));
	image.setPixelColor(3, 0, QColor(254, 255, 130, 255));

	const QImage result = ImageQuantizer::toBits(image, 6);

	EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 4, 255));
	EXPECT_EQ(result.pixelColor(1, 0), QColor(0, 4, 4, 255));
	EXPECT_EQ(result.pixelColor(2, 0), QColor(4, 4, 8, 255));
	EXPECT_EQ(result.pixelColor(3, 0), QColor(255, 255, 132, 255));
}

TEST(ImageQuantizerTest, EightBitsKeepsRgbValues)
{
	QImage image(2, 1, QImage::Format_RGBA8888);
	image.setPixelColor(0, 0, QColor(17, 33, 49, 127));
	image.setPixelColor(1, 0, QColor(251, 252, 253, 255));

	const QImage result = ImageQuantizer::toBits(image, 8);

	EXPECT_EQ(result.pixelColor(0, 0), QColor(17, 33, 49, 127));
	EXPECT_EQ(result.pixelColor(1, 0), QColor(251, 252, 253, 255));
}
