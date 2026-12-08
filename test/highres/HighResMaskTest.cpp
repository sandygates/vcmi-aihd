/*
 * HighResMaskTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/imaging/HighResMask.h"

TEST(HighResMaskTest, AntialiasesCutoutEdgesWithoutDarkFringe)
{
	QImage image(QSize(7, 7), QImage::Format_RGBA8888);
	image.fill(Qt::transparent);
	for(int y = 2; y <= 4; ++y)
	{
		for(int x = 2; x <= 4; ++x)
			image.setPixelColor(x, y, Qt::white);
	}

	const QImage result = HighResMask::antialiasAlphaEdges(image);
	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.pixelColor(3, 3).alpha(), 255);
	EXPECT_EQ(result.pixelColor(0, 0).alpha(), 0);

	const QColor edge = result.pixelColor(1, 3);
	EXPECT_GT(edge.alpha(), 0);
	EXPECT_LT(edge.alpha(), 255);
	EXPECT_GT(edge.red(), 240);
	EXPECT_GT(edge.green(), 240);
	EXPECT_GT(edge.blue(), 240);

	const QColor insideEdge = result.pixelColor(2, 3);
	EXPECT_GT(insideEdge.alpha(), 0);
	EXPECT_LT(insideEdge.alpha(), 255);
}
