/*
 * SpellIntComposerTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/composition/SpellIntComposer.h"

namespace
{
QImage solidImage(const QSize & size, QRgb color)
{
	QImage image(size, QImage::Format_RGBA8888);
	image.fill(color);
	return image;
}
}

TEST(SpellIntComposerTest, MapsSourceFrameOffset)
{
	EXPECT_FALSE(HighResSpellIntComposer::sourceFrameForTarget(0, 71).has_value());
	EXPECT_EQ(HighResSpellIntComposer::sourceFrameForTarget(1, 71), 0);
	EXPECT_EQ(HighResSpellIntComposer::sourceFrameForTarget(70, 71), 69);
	EXPECT_FALSE(HighResSpellIntComposer::sourceFrameForTarget(71, 71).has_value());
	EXPECT_FALSE(HighResSpellIntComposer::sourceFrameForTarget(50, 0).has_value());
}

TEST(SpellIntComposerTest, ExtractsMedianBackground)
{
	QImage first = solidImage(QSize(4, 4), qRgba(10, 20, 30, 255));
	QImage second = solidImage(QSize(4, 4), qRgba(20, 30, 40, 255));
	QImage third = solidImage(QSize(4, 4), qRgba(100, 110, 120, 255));
	first.setPixelColor(2, 2, QColor(30, 40, 50));
	second.setPixelColor(2, 2, QColor(80, 90, 100));
	third.setPixelColor(2, 2, QColor(250, 240, 230));

	const QImage background = HighResSpellIntComposer::buildBackgroundTemplate({first, second, third});

	ASSERT_FALSE(background.isNull());
	const QColor backgroundPixel = background.pixelColor(0, 0);
	EXPECT_EQ(backgroundPixel.red(), second.pixelColor(0, 0).red());
	EXPECT_EQ(backgroundPixel.green(), second.pixelColor(0, 0).green());
	EXPECT_EQ(backgroundPixel.blue(), second.pixelColor(0, 0).blue());
	EXPECT_EQ(backgroundPixel.alpha(), 255);
	const QColor medianPixel = background.pixelColor(2, 2);
	EXPECT_EQ(medianPixel.red(), second.pixelColor(2, 2).red());
	EXPECT_EQ(medianPixel.green(), second.pixelColor(2, 2).green());
	EXPECT_EQ(medianPixel.blue(), second.pixelColor(2, 2).blue());
}

TEST(SpellIntComposerTest, BlendsLargerSpellArtworkIntoOpaqueTarget)
{
	const QImage sourceBackground = solidImage(QSize(83, 61), qRgba(100, 90, 80, 255));
	const QImage targetBackground = solidImage(QSize(48, 36), qRgba(40, 25, 15, 255));
	QImage source = sourceBackground;
	QImage target = targetBackground;
	for(int y = 18; y < 44; ++y)
		for(int x = 28; x < 56; ++x)
			source.setPixelColor(x, y, QColor(40, 80, 230));
	for(int y = 8; y < 28; ++y)
		for(int x = 12; x < 36; ++x)
			target.setPixelColor(x, y, QColor(200, 100, 30));

	const QImage result = HighResSpellIntComposer::compose(
		source,
		target,
		sourceBackground,
		targetBackground
	);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.pixelColor(0, 0), target.pixelColor(0, 0));
	const QColor center = result.pixelColor(24, 18);
	EXPECT_GT(center.blue(), 180);
	EXPECT_LT(center.red(), 100);
}

TEST(SpellIntComposerTest, ComposesUpscaledArtworkOverDeterministicallyScaledTarget)
{
	const QImage sourceBackground = solidImage(QSize(83, 61), qRgba(100, 90, 80, 255));
	const QImage targetBackground = solidImage(QSize(48, 36), qRgba(40, 25, 15, 255));
	QImage source = sourceBackground;
	QImage target = targetBackground;
	for(int y = 18; y < 44; ++y)
		for(int x = 28; x < 56; ++x)
			source.setPixelColor(x, y, QColor(40, 80, 230));
	for(int y = 8; y < 28; ++y)
		for(int x = 12; x < 36; ++x)
			target.setPixelColor(x, y, QColor(200, 100, 30));

	const QImage preparedSource =
		HighResSpellIntComposer::prepareSourceForUpscaling(source, sourceBackground);
	const QImage upscaledSource =
		preparedSource.scaled(preparedSource.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	const QImage result = HighResSpellIntComposer::composeAtScale(
		upscaledSource,
		source,
		target,
		sourceBackground,
		targetBackground,
		4
	);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.size(), QSize(192, 144));
	EXPECT_EQ(result.pixelColor(0, 0), target.pixelColor(0, 0));
	for(int x = 0; x < result.width(); ++x)
		EXPECT_EQ(result.pixelColor(x, 0), target.pixelColor(0, 0));
	const QColor center = result.pixelColor(96, 72);
	EXPECT_GT(center.blue(), 180);
	EXPECT_LT(center.red(), 100);
	EXPECT_TRUE(HighResSpellIntComposer::composeAtScale(
		upscaledSource,
		source,
		target.scaled(target.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation),
		sourceBackground,
		targetBackground,
		4
	).isNull());
}

TEST(SpellIntComposerTest, ReplacesSourceScrollWithFlatBackgroundBeforeUpscaling)
{
	QImage sourceBackground(83, 61, QImage::Format_RGBA8888);
	for(int y = 0; y < sourceBackground.height(); ++y)
	{
		for(int x = 0; x < sourceBackground.width(); ++x)
			sourceBackground.setPixelColor(x, y, QColor(90 + x % 5, 70 + y % 3, 50));
	}
	QImage source = sourceBackground;
	for(int y = 18; y < 44; ++y)
		for(int x = 28; x < 56; ++x)
			source.setPixelColor(x, y, QColor(40, 220, 40));

	const QImage result =
		HighResSpellIntComposer::prepareSourceForUpscaling(source, sourceBackground);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.pixelColor(0, 0), result.pixelColor(82, 60));
	EXPECT_EQ(result.pixelColor(0, 0).alpha(), 255);
	EXPECT_NE(result.pixelColor(42, 30), result.pixelColor(0, 0));
}

TEST(SpellIntComposerTest, KeepsTargetBackgroundWhenSourceContainsOnlyBackground)
{
	const QImage sourceBackground = solidImage(QSize(83, 61), qRgba(100, 90, 80, 255));
	const QImage targetBackground = solidImage(QSize(48, 36), qRgba(40, 25, 15, 255));
	QImage target = targetBackground;
	for(int y = 8; y < 28; ++y)
		for(int x = 12; x < 36; ++x)
			target.setPixelColor(x, y, QColor(200, 100, 30));

	const QImage result = HighResSpellIntComposer::compose(
		sourceBackground,
		target,
		sourceBackground,
		targetBackground
	);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.pixelColor(24, 18), targetBackground.pixelColor(24, 18));
}

TEST(SpellIntComposerTest, RejectsMismatchedCanvasSizes)
{
	EXPECT_TRUE(HighResSpellIntComposer::compose(
		solidImage(QSize(82, 61), qRgba(100, 90, 80, 255)),
		solidImage(QSize(48, 36), qRgba(40, 25, 15, 255)),
		solidImage(QSize(83, 61), qRgba(100, 90, 80, 255)),
		solidImage(QSize(48, 36), qRgba(40, 25, 15, 255))
	).isNull());
	EXPECT_TRUE(HighResSpellIntComposer::composeAtScale(
		solidImage(QSize(83, 61), qRgba(100, 90, 80, 255)),
		solidImage(QSize(83, 61), qRgba(100, 90, 80, 255)),
		solidImage(QSize(48, 36), qRgba(40, 25, 15, 255)),
		solidImage(QSize(83, 61), qRgba(100, 90, 80, 255)),
		solidImage(QSize(48, 36), qRgba(40, 25, 15, 255)),
		4
	).isNull());
}
