/*
 * HeroInfoSkillIconsTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/composition/HeroInfoSkillIcons.h"

namespace
{
QImage solidImage(const QSize & size, QRgb color)
{
	QImage image(size, QImage::Format_RGBA8888);
	image.fill(color);
	return image;
}

QImage skillFrame(QRgb iconColor)
{
	QImage frame = solidImage(QSize(82, 93), qRgba(48, 31, 22, 255));
	for(int y = 18; y < 75; ++y)
		for(int x = 16; x < 66; ++x)
			frame.setPixel(x, y, iconColor);
	return frame;
}
}

TEST(HeroInfoSkillIconsTest, UsesPrimarySkillFramesAndSkipsExperience)
{
	const QImage target = solidImage(QSize(176, 166), qRgba(41, 26, 18, 255));
	std::vector<QImage> frames;
	for(int index = 0; index < 6; ++index)
		frames.push_back(skillFrame(qRgba(50 + index * 30, 80, 160, 255)));

	QImage result;
	ASSERT_TRUE(HeroInfoSkillIcons::replaceIcons(target, frames, result));
	ASSERT_EQ(result.size(), target.size());

	const auto & placements = HeroInfoSkillIcons::placements();
	ASSERT_EQ(placements.size(), 5);
	EXPECT_EQ(placements[0].sourceFrame, 0);
	EXPECT_EQ(placements[1].sourceFrame, 1);
	EXPECT_EQ(placements[2].sourceFrame, 2);
	EXPECT_EQ(placements[3].sourceFrame, 3);
	EXPECT_EQ(placements[4].sourceFrame, 5);

	for(const auto & placement : placements)
	{
		const QColor expected = frames[placement.sourceFrame].pixelColor(41, 46);
		const QColor actual = result.pixelColor(placement.targetRect.center());
		EXPECT_EQ(actual, expected);
	}

	const QColor experience = frames[4].pixelColor(41, 46);
	for(int y = 0; y < result.height(); ++y)
		for(int x = 0; x < result.width(); ++x)
			EXPECT_NE(result.pixelColor(x, y), experience);
}

TEST(HeroInfoSkillIconsTest, PreservesTargetOutsidePlacements)
{
	const QImage target = solidImage(QSize(176, 166), qRgba(41, 26, 18, 255));
	std::vector<QImage> frames;
	for(int index = 0; index < 6; ++index)
		frames.push_back(skillFrame(qRgba(180 - index * 10, 80, 160, 255)));

	QImage result;
	ASSERT_TRUE(HeroInfoSkillIcons::replaceIcons(target, frames, result));
	EXPECT_EQ(result.pixelColor(0, 0), target.pixelColor(0, 0));
	EXPECT_EQ(result.pixelColor(175, 165), target.pixelColor(175, 165));
}

TEST(HeroInfoSkillIconsTest, SupportsScaledTarget)
{
	const QImage target = solidImage(QSize(352, 332), qRgba(41, 26, 18, 255));
	std::vector<QImage> frames;
	for(int index = 0; index < 6; ++index)
	{
		frames.push_back(
			skillFrame(qRgba(180 - index * 10, 80, 160, 255)).scaled(
				QSize(164, 186),
				Qt::IgnoreAspectRatio,
				Qt::FastTransformation
			)
		);
	}

	QImage result;
	ASSERT_TRUE(HeroInfoSkillIcons::replaceIconsAtScale(target, frames, 2, result));
	EXPECT_EQ(result.size(), target.size());
	const auto & attack = HeroInfoSkillIcons::placements().front();
	const QPoint center = attack.targetRect.center();
	EXPECT_EQ(
		result.pixelColor(QPoint(center.x() * 2, center.y() * 2)),
		frames[attack.sourceFrame].pixelColor(QPoint(82, 92))
	);
}

TEST(HeroInfoSkillIconsTest, RejectsIncompleteSourceAtlas)
{
	const QImage target = solidImage(QSize(176, 166), qRgba(41, 26, 18, 255));
	const std::vector<QImage> frames(5, skillFrame(qRgba(180, 80, 160, 255)));

	QImage result;
	EXPECT_FALSE(HeroInfoSkillIcons::replaceIcons(target, frames, result));
	EXPECT_TRUE(result.isNull());
}
