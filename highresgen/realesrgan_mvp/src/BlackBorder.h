/*
 * BlackBorder.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ImageCodec.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace HighResMvp
{
struct DetectedBlackBorder
{
	uint32_t boundsLeft = 0;
	uint32_t boundsTop = 0;
	uint32_t boundsRight = 0;
	uint32_t boundsBottom = 0;
	uint32_t left = 0;
	uint32_t right = 0;
	uint32_t top = 0;
	uint32_t bottom = 0;

	bool hasBorder() const
	{
		return left > 0 || right > 0 || top > 0 || bottom > 0;
	}
};

struct BlackBorderOptions
{
	bool useOriginal = false;
	unsigned char red = 0;
	unsigned char green = 0;
	unsigned char blue = 0;
};

namespace BlackBorderDetail
{
constexpr unsigned char kAlphaThreshold = 128;
constexpr unsigned char kColorThreshold = 24;

inline bool parseHexByte(char high, char low, unsigned char & value)
{
	const auto hexVal = [](char c) -> int
	{
		if(c >= '0' && c <= '9')
			return c - '0';
		if(c >= 'a' && c <= 'f')
			return 10 + (c - 'a');
		if(c >= 'A' && c <= 'F')
			return 10 + (c - 'A');
		return -1;
	};
	const int hi = hexVal(high);
	const int lo = hexVal(low);
	if(hi < 0 || lo < 0)
		return false;
	value = static_cast<unsigned char>((hi << 4) | lo);
	return true;
}

inline bool parseHexColor(
	const std::string & text,
	unsigned char & red,
	unsigned char & green,
	unsigned char & blue
)
{
	if(text.size() != 7 || text[0] != '#')
		return false;
	unsigned char r = 0;
	unsigned char g = 0;
	unsigned char b = 0;
	if(!parseHexByte(text[1], text[2], r)
		|| !parseHexByte(text[3], text[4], g)
		|| !parseHexByte(text[5], text[6], b))
	{
		return false;
	}
	red = r;
	green = g;
	blue = b;
	return true;
}

inline bool isValidRgbaImage(const DecodedImage & image)
{
	return image.width > 0
		&& image.height > 0
		&& image.pixels.size() == static_cast<size_t>(image.width) * image.height * 4;
}

inline bool isBlackBorderPixel(const DecodedImage & image, uint32_t x, uint32_t y)
{
	const size_t offset = (static_cast<size_t>(y) * image.width + x) * 4;
	return image.pixels[offset + 3] >= kAlphaThreshold
		&& image.pixels[offset] <= kColorThreshold
		&& image.pixels[offset + 1] <= kColorThreshold
		&& image.pixels[offset + 2] <= kColorThreshold;
}

inline uint32_t mapBorderCoordinate(
	uint32_t coord,
	uint32_t sourceDim,
	uint32_t targetDim
)
{
	const int64_t mapped = std::llround(
		static_cast<double>(coord) * static_cast<double>(targetDim)
		/ static_cast<double>(sourceDim)
	);
	return static_cast<uint32_t>(std::clamp<int64_t>(
		mapped,
		0,
		static_cast<int64_t>(targetDim)
	));
}

inline void fillColorRect(
	DecodedImage & image,
	uint32_t left,
	uint32_t top,
	uint32_t right,
	uint32_t bottom,
	unsigned char red,
	unsigned char green,
	unsigned char blue
)
{
	const uint32_t clampedLeft = (std::min)(left, image.width);
	const uint32_t clampedRight = (std::min)(right, image.width);
	const uint32_t clampedTop = (std::min)(top, image.height);
	const uint32_t clampedBottom = (std::min)(bottom, image.height);
	for(uint32_t y = clampedTop; y < clampedBottom; ++y)
	{
		for(uint32_t x = clampedLeft; x < clampedRight; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * image.width + x) * 4;
			image.pixels[offset] = red;
			image.pixels[offset + 1] = green;
			image.pixels[offset + 2] = blue;
			image.pixels[offset + 3] = 255;
		}
	}
}

inline void copyGuideBorderRect(
	DecodedImage & target,
	const DecodedImage & guide,
	uint32_t dstLeft,
	uint32_t dstTop,
	uint32_t dstRight,
	uint32_t dstBottom,
	uint32_t srcLeft,
	uint32_t srcTop,
	uint32_t srcRight,
	uint32_t srcBottom
)
{
	const uint32_t clampedLeft = (std::min)(dstLeft, target.width);
	const uint32_t clampedRight = (std::min)(dstRight, target.width);
	const uint32_t clampedTop = (std::min)(dstTop, target.height);
	const uint32_t clampedBottom = (std::min)(dstBottom, target.height);
	if(clampedRight <= clampedLeft || clampedBottom <= clampedTop
		|| srcRight <= srcLeft || srcBottom <= srcTop)
	{
		return;
	}
	const uint32_t dstW = clampedRight - clampedLeft;
	const uint32_t dstH = clampedBottom - clampedTop;
	const uint32_t srcW = srcRight - srcLeft;
	const uint32_t srcH = srcBottom - srcTop;
	for(uint32_t y = clampedTop; y < clampedBottom; ++y)
	{
		const uint32_t relY = y - clampedTop;
		const uint32_t gy = (std::min)(
			srcBottom - 1,
			srcTop + static_cast<uint32_t>(
				static_cast<uint64_t>(relY) * srcH / dstH
			)
		);
		for(uint32_t x = clampedLeft; x < clampedRight; ++x)
		{
			const uint32_t relX = x - clampedLeft;
			const uint32_t gx = (std::min)(
				srcRight - 1,
				srcLeft + static_cast<uint32_t>(
					static_cast<uint64_t>(relX) * srcW / dstW
				)
			);
			const size_t srcOff = (static_cast<size_t>(gy) * guide.width + gx) * 4;
			const size_t dstOff = (static_cast<size_t>(y) * target.width + x) * 4;
			target.pixels[dstOff] = guide.pixels[srcOff];
			target.pixels[dstOff + 1] = guide.pixels[srcOff + 1];
			target.pixels[dstOff + 2] = guide.pixels[srcOff + 2];
			target.pixels[dstOff + 3] = 255;
		}
	}
}
}

inline BlackBorderOptions parseBlackBorderOptions(
	const std::string & mode,
	const std::string & color
)
{
	BlackBorderOptions options;
	std::string lowerMode = mode;
	for(char & c : lowerMode)
	{
		if(c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	}
	if(lowerMode == "original")
	{
		options.useOriginal = true;
		return options;
	}
	BlackBorderDetail::parseHexColor(
		color,
		options.red,
		options.green,
		options.blue
	);
	return options;
}

/// Detects straight opaque black borders along the outer edges of the opaque bounding box.
inline DetectedBlackBorder detectStraightBlackBorder(const DecodedImage & guide)
{
	DetectedBlackBorder result;
	if(!BlackBorderDetail::isValidRgbaImage(guide))
		return result;

	uint32_t bx0 = guide.width;
	uint32_t by0 = guide.height;
	uint32_t bx1 = 0;
	uint32_t by1 = 0;
	for(uint32_t y = 0; y < guide.height; ++y)
	{
		for(uint32_t x = 0; x < guide.width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * guide.width + x) * 4;
			if(guide.pixels[offset + 3] < BlackBorderDetail::kAlphaThreshold)
				continue;
			bx0 = (std::min)(bx0, x);
			by0 = (std::min)(by0, y);
			bx1 = (std::max)(bx1, x + 1);
			by1 = (std::max)(by1, y + 1);
		}
	}
	if(bx1 <= bx0 || by1 <= by0)
		return result;

	const uint32_t boxWidth = bx1 - bx0;
	const uint32_t boxHeight = by1 - by0;
	if(boxWidth < 3 || boxHeight < 3)
		return result;

	const uint32_t maxHorizontal = boxWidth / 3;
	const uint32_t maxVertical = boxHeight / 3;

	const auto isBlackRow = [&](uint32_t y)
	{
		for(uint32_t x = bx0; x < bx1; ++x)
		{
			if(!BlackBorderDetail::isBlackBorderPixel(guide, x, y))
				return false;
		}
		return true;
	};
	const auto isBlackColumn = [&](uint32_t x)
	{
		for(uint32_t y = by0; y < by1; ++y)
		{
			if(!BlackBorderDetail::isBlackBorderPixel(guide, x, y))
				return false;
		}
		return true;
	};

	uint32_t top = 0;
	while(top < maxVertical && isBlackRow(by0 + top))
		++top;

	uint32_t bottom = 0;
	while(bottom < maxVertical
		&& top + bottom < boxHeight
		&& isBlackRow(by1 - 1 - bottom))
		++bottom;

	uint32_t left = 0;
	while(left < maxHorizontal && isBlackColumn(bx0 + left))
		++left;

	uint32_t right = 0;
	while(right < maxHorizontal
		&& left + right < boxWidth
		&& isBlackColumn(bx1 - 1 - right))
		++right;

	if(left + right >= boxWidth || top + bottom >= boxHeight)
		return result;

	result.boundsLeft = bx0;
	result.boundsTop = by0;
	result.boundsRight = bx1;
	result.boundsBottom = by1;
	result.left = left;
	result.right = right;
	result.top = top;
	result.bottom = bottom;
	return result;
}

/// Composites straight black borders detected on guide onto source at target resolution.
inline bool applyDetectedBlackBorder(
	const DecodedImage & source,
	const DecodedImage & guide,
	DecodedImage & target,
	std::string & error,
	const BlackBorderOptions & options = {}
)
{
	if(!BlackBorderDetail::isValidRgbaImage(source))
	{
		error = "Cannot apply black border to an invalid image.";
		return false;
	}
	if(!BlackBorderDetail::isValidRgbaImage(guide))
	{
		error = "Cannot detect black border from an invalid guide image.";
		return false;
	}

	target = source;
	const DetectedBlackBorder border = detectStraightBlackBorder(guide);
	if(!border.hasBorder())
		return true;

	const uint32_t outBx0 = BlackBorderDetail::mapBorderCoordinate(
		border.boundsLeft,
		guide.width,
		target.width
	);
	const uint32_t outBx1 = BlackBorderDetail::mapBorderCoordinate(
		border.boundsRight,
		guide.width,
		target.width
	);
	const uint32_t outBy0 = BlackBorderDetail::mapBorderCoordinate(
		border.boundsTop,
		guide.height,
		target.height
	);
	const uint32_t outBy1 = BlackBorderDetail::mapBorderCoordinate(
		border.boundsBottom,
		guide.height,
		target.height
	);
	if(outBx1 <= outBx0 || outBy1 <= outBy0)
		return true;

	const auto applyStrip = [&](
		uint32_t dstLeft,
		uint32_t dstTop,
		uint32_t dstRight,
		uint32_t dstBottom,
		uint32_t srcLeft,
		uint32_t srcTop,
		uint32_t srcRight,
		uint32_t srcBottom
	)
	{
		if(options.useOriginal)
		{
			BlackBorderDetail::copyGuideBorderRect(
				target,
				guide,
				dstLeft,
				dstTop,
				dstRight,
				dstBottom,
				srcLeft,
				srcTop,
				srcRight,
				srcBottom
			);
		}
		else
		{
			BlackBorderDetail::fillColorRect(
				target,
				dstLeft,
				dstTop,
				dstRight,
				dstBottom,
				options.red,
				options.green,
				options.blue
			);
		}
	};

	if(border.top > 0)
	{
		const uint32_t topEnd = (std::min)(
			outBy1,
			(std::max)(
				outBy0 + 1,
				BlackBorderDetail::mapBorderCoordinate(
					border.boundsTop + border.top,
					guide.height,
					target.height
				)
			)
		);
		applyStrip(
			outBx0,
			outBy0,
			outBx1,
			topEnd,
			border.boundsLeft,
			border.boundsTop,
			border.boundsRight,
			border.boundsTop + border.top
		);
	}
	if(border.bottom > 0)
	{
		const uint32_t bottomStart = (std::max)(
			outBy0,
			(std::min)(
				outBy1 - 1,
				BlackBorderDetail::mapBorderCoordinate(
					border.boundsBottom - border.bottom,
					guide.height,
					target.height
				)
			)
		);
		applyStrip(
			outBx0,
			bottomStart,
			outBx1,
			outBy1,
			border.boundsLeft,
			border.boundsBottom - border.bottom,
			border.boundsRight,
			border.boundsBottom
		);
	}
	if(border.left > 0)
	{
		const uint32_t leftEnd = (std::min)(
			outBx1,
			(std::max)(
				outBx0 + 1,
				BlackBorderDetail::mapBorderCoordinate(
					border.boundsLeft + border.left,
					guide.width,
					target.width
				)
			)
		);
		applyStrip(
			outBx0,
			outBy0,
			leftEnd,
			outBy1,
			border.boundsLeft,
			border.boundsTop,
			border.boundsLeft + border.left,
			border.boundsBottom
		);
	}
	if(border.right > 0)
	{
		const uint32_t rightStart = (std::max)(
			outBx0,
			(std::min)(
				outBx1 - 1,
				BlackBorderDetail::mapBorderCoordinate(
					border.boundsRight - border.right,
					guide.width,
					target.width
				)
			)
		);
		applyStrip(
			rightStart,
			outBy0,
			outBx1,
			outBy1,
			border.boundsRight - border.right,
			border.boundsTop,
			border.boundsRight,
			border.boundsBottom
		);
	}
	return true;
}
}
