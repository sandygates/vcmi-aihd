/*
 * MaskContourExtractorTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/segmentation/MaskContourExtractor.h"

#include <QPainter>
#include <QRegularExpression>

TEST(MaskContourExtractorTest, ExtractsClosedSimplifiedContourForCircle)
{
	QImage mask(QSize(232, 256), QImage::Format_Grayscale8);
	mask.fill(0);
	QPainter painter(&mask);
	painter.setPen(Qt::NoPen);
	painter.setBrush(Qt::white);
	painter.drawEllipse(QPoint(116, 128), 60, 80);
	painter.end();

	const HighResMaskContourExtractor::Result result =
		HighResMaskContourExtractor::extractSvgContours(mask);

	ASSERT_EQ(result.paths.size(), 1);
	EXPECT_GT(result.pointCount, 12);
	EXPECT_LT(result.pointCount, 120);
	EXPECT_GT(result.foregroundCoverage, 0.20);
	EXPECT_LT(result.foregroundCoverage, 0.35);
	EXPECT_TRUE(result.svg.contains(QStringLiteral(R"(viewBox="-1 -1 234 258")")));
	EXPECT_TRUE(result.svg.contains(QStringLiteral("<path d=\"M")));
	EXPECT_TRUE(result.svg.contains(QStringLiteral("z\"/>")));

	for(const QPoint & pt : result.paths.front())
	{
		EXPECT_GE(pt.x(), 0);
		EXPECT_LE(pt.x(), 232);
		EXPECT_GE(pt.y(), 0);
		EXPECT_LE(pt.y(), 256);
	}
}

TEST(MaskContourExtractorTest, FiltersNoiseSpecksAndInteriorHoles)
{
	QImage mask(QSize(232, 256), QImage::Format_Grayscale8);
	mask.fill(0);
	// Main rectangle: 80x100
	for(int y = 60; y < 160; ++y)
		for(int x = 70; x < 150; ++x)
			mask.setPixel(x, y, qRgb(255, 255, 255));
	// Large interior hole: 20x20 (should NOT emit a counter-clockwise hole path)
	for(int y = 95; y < 115; ++y)
		for(int x = 95; x < 115; ++x)
			mask.setPixel(x, y, qRgb(0, 0, 0));
	// Tiny 3x3 noise speck outside main body (should be dropped)
	for(int y = 10; y < 13; ++y)
		for(int x = 10; x < 13; ++x)
			mask.setPixel(x, y, qRgb(255, 255, 255));

	const HighResMaskContourExtractor::Result result =
		HighResMaskContourExtractor::extractSvgContours(mask);

	ASSERT_EQ(result.paths.size(), 1);
	EXPECT_EQ(result.paths.front().size(), 4);
}

TEST(MaskContourExtractorTest, OrdersMultipleComponentsLargestFirst)
{
	QImage mask(QSize(232, 256), QImage::Format_Grayscale8);
	mask.fill(0);
	// Small component: 10x10
	for(int y = 20; y < 30; ++y)
		for(int x = 20; x < 30; ++x)
			mask.setPixel(x, y, qRgb(255, 255, 255));
	// Larger component: 40x50 touching bottom-right border
	for(int y = 206; y < 256; ++y)
		for(int x = 192; x < 232; ++x)
			mask.setPixel(x, y, qRgb(255, 255, 255));

	const HighResMaskContourExtractor::Result result =
		HighResMaskContourExtractor::extractSvgContours(mask);

	ASSERT_EQ(result.paths.size(), 2);
	EXPECT_GE(result.paths.front().first().x(), 192);
	EXPECT_LE(result.paths.back().first().x(), 30);
}
