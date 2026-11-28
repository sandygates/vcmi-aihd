/*
 * H3PaletteTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/composition/H3Palette.h"

TEST(H3PaletteTest, ConvertsAllCanonicalSpecialColors)
{
	for(uint8_t index = 0; index < H3Palette::sourceColors.size(); ++index)
	{
		const H3Palette::Color converted = H3Palette::convert(index, H3Palette::sourceColors[index]);
		EXPECT_EQ(converted.r, H3Palette::targetColors[index].r);
		EXPECT_EQ(converted.g, H3Palette::targetColors[index].g);
		EXPECT_EQ(converted.b, H3Palette::targetColors[index].b);
		EXPECT_EQ(converted.a, H3Palette::targetColors[index].a);
	}
}

TEST(H3PaletteTest, ConvertsUnconditionalShadowEntriesWithoutColorMatch)
{
	const H3Palette::Color red{255, 0, 0, 255};
	const H3Palette::Color white{255, 255, 255, 255};

	EXPECT_EQ(H3Palette::convert(1, red).a, H3Palette::targetColors[1].a);
	EXPECT_EQ(H3Palette::convert(4, white).a, H3Palette::targetColors[4].a);
}

TEST(H3PaletteTest, PreservesNonCanonicalConditionalEntries)
{
	const H3Palette::Color red{255, 0, 0, 255};
	const H3Palette::Color blue{0, 0, 255, 255};
	const H3Palette::Color black{0, 0, 0, 255};

	EXPECT_EQ(H3Palette::convert(2, red).g, red.g);
	EXPECT_EQ(H3Palette::convert(3, red).g, red.g);
	EXPECT_EQ(H3Palette::convert(5, red).g, red.g);
	EXPECT_EQ(H3Palette::convert(6, blue).b, blue.b);
	EXPECT_EQ(H3Palette::convert(7, black).r, black.r);
}

TEST(H3PaletteTest, UsesEngineColorTolerance)
{
	const H3Palette::Color withinTolerance{255, 107, 255, 255};
	const H3Palette::Color outsideTolerance{255, 108, 255, 255};

	EXPECT_EQ(H3Palette::convert(2, withinTolerance).a, H3Palette::targetColors[2].a);
	EXPECT_EQ(H3Palette::convert(2, outsideTolerance).a, 255);
}

TEST(H3PaletteTest, LeavesEntriesOutsideSpecialPaletteUntouched)
{
	const H3Palette::Color magenta{255, 0, 255, 255};
	const H3Palette::Color converted = H3Palette::convert(8, magenta);

	EXPECT_EQ(converted.r, magenta.r);
	EXPECT_EQ(converted.g, magenta.g);
	EXPECT_EQ(converted.b, magenta.b);
	EXPECT_EQ(converted.a, magenta.a);
}
