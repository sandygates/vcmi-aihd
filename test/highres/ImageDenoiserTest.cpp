/*
 * ImageDenoiserTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/imaging/ImageDenoiser.h"

#include <QColor>

TEST(ImageDenoiserTest, LeavesFlatImageUnchanged)
{
	QImage image(8, 8, QImage::Format_RGBA8888);
	image.fill(QColor(100, 120, 140, 180));

	const QImage result = ImageDenoiser::denoise(image);

	ASSERT_EQ(result.size(), image.size());
	EXPECT_EQ(result.pixelColor(0, 0), QColor(100, 120, 140, 180));
	EXPECT_EQ(result.pixelColor(7, 7), QColor(100, 120, 140, 180));
}

TEST(ImageDenoiserTest, ReducesIsolatedColorNoise)
{
	QImage image(9, 9, QImage::Format_RGBA8888);
	image.fill(QColor(100, 100, 100, 255));
	image.setPixelColor(4, 4, QColor(130, 130, 130, 255));

	const QImage result = ImageDenoiser::denoise(image);
	const QColor center = result.pixelColor(4, 4);

	EXPECT_LT(center.red(), 130);
	EXPECT_GT(center.red(), 100);
	EXPECT_EQ(result.pixelColor(0, 0), QColor(100, 100, 100, 255));
}

TEST(ImageDenoiserTest, LeavesOpaqueImagesUnchanged)
{
	for(const QImage::Format format : {QImage::Format_RGB888, QImage::Format_RGB32})
	{
		QImage image(9, 9, format);
		image.fill(QColor(100, 100, 100));
		image.setPixelColor(4, 4, QColor(130, 130, 130));

		const QImage result = ImageDenoiser::denoise(image);

		EXPECT_EQ(result, image);
	}
}

TEST(ImageDenoiserTest, PreservesAlphaChannel)
{
	QImage image(7, 7, QImage::Format_RGBA8888);
	for(int y = 0; y < image.height(); ++y)
	{
		for(int x = 0; x < image.width(); ++x)
			image.setPixelColor(x, y, QColor(80 + x * 10, 90 + y * 10, 100, x * 30 + y * 5));
	}

	const QImage result = ImageDenoiser::denoise(image);

	ASSERT_EQ(result.size(), image.size());
	for(int y = 0; y < image.height(); ++y)
	{
		for(int x = 0; x < image.width(); ++x)
			EXPECT_EQ(result.pixelColor(x, y).alpha(), image.pixelColor(x, y).alpha());
	}
}
