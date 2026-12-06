/*
 * H3Palette.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <array>
#include <cstdint>

namespace H3Palette
{
struct Color
{
	uint8_t r;
	uint8_t g;
	uint8_t b;
	uint8_t a;
};

inline constexpr std::array<Color, 8> sourceColors = {{
	{0,   255, 255, 255},
	{255, 150, 255, 255},
	{255, 100, 255, 255},
	{255, 50,  255, 255},
	{255, 0,   255, 255},
	{255, 255, 0,   255},
	{180, 0,   255, 255},
	{0,   255, 0,   255}
}};

inline constexpr std::array<Color, 8> targetColors = {{
	{0, 0, 0, 0},
	{0, 0, 0, 64},
	{0, 0, 0, 64},
	{0, 0, 0, 128},
	{0, 0, 0, 128},
	{0, 0, 0, 0},
	{0, 0, 0, 128},
	{0, 0, 0, 64}
}};

inline constexpr bool colorsSimilar(Color lhs, Color rhs)
{
	constexpr int threshold = 8;
	const auto distance = [](uint8_t lhsValue, uint8_t rhsValue)
	{
		return lhsValue > rhsValue ? lhsValue - rhsValue : rhsValue - lhsValue;
	};
	return distance(lhs.r, rhs.r) < threshold
		&& distance(lhs.g, rhs.g) < threshold
		&& distance(lhs.b, rhs.b) < threshold
		&& distance(lhs.a, rhs.a) < threshold;
}

/// Converts an indexed H3 palette pixel to the RGBA value used by a standalone high-resolution asset.
inline constexpr Color convert(uint8_t colorIndex, Color source)
{
	source.a = 255;
	if(colorIndex >= sourceColors.size())
		return source;

	// H3 treats palette entries 0, 1 and 4 as special regardless of their RGB value.
	if(colorIndex == 0 || colorIndex == 1 || colorIndex == 4)
		return targetColors[colorIndex];

	// Other entries are special only when they contain the canonical color.
	if(colorsSimilar(source, sourceColors[colorIndex]))
		return targetColors[colorIndex];

	return source;
}

/// Converts a color from an image whose palette indices are unavailable.
inline constexpr Color convertUnindexed(Color source)
{
	for(size_t index = 0; index < sourceColors.size(); ++index)
	{
		if(colorsSimilar(source, sourceColors[index]))
			return targetColors[index];
	}
	return source;
}

static_assert(convert(0, sourceColors[0]).a == 0);
static_assert(convert(1, sourceColors[1]).a == 64);
static_assert(convert(2, sourceColors[2]).a == 64);
static_assert(convert(3, sourceColors[3]).a == 128);
static_assert(convert(4, sourceColors[4]).a == 128);
static_assert(convert(5, sourceColors[5]).a == 0);
static_assert(convert(6, sourceColors[6]).a == 128);
static_assert(convert(7, sourceColors[7]).a == 64);
static_assert(convert(1, Color{255, 0, 0, 255}).a == 64);
static_assert(convert(2, Color{255, 0, 0, 255}).a == 255);
static_assert(convert(2, Color{255, 107, 255, 255}).a == 64);
static_assert(convert(2, Color{255, 108, 255, 255}).a == 255);
static_assert(convert(8, Color{255, 0, 255, 255}).a == 255);
static_assert(convertUnindexed(sourceColors[0]).a == 0);
static_assert(convertUnindexed(sourceColors[4]).a == 128);
static_assert(convertUnindexed(Color{255, 0, 0, 255}).a == 255);
}
