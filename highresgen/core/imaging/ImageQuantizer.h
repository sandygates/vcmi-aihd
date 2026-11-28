/*
 * ImageQuantizer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QImage>

#include <algorithm>
#include <stdexcept>

namespace ImageQuantizer
{
inline constexpr int maxChannelBits = 8;

inline uchar quantizeChannel(uchar value, int bits)
{
	const int channelStep = 1 << (maxChannelBits - bits);
	const int rounded = (static_cast<int>(value) + channelStep / 2) / channelStep * channelStep;
	return static_cast<uchar>(std::min(255, rounded));
}

/// Quantizes each RGB channel to the requested number of bits while preserving alpha.
inline QImage toBits(const QImage & image, int bits)
{
	if(bits < 1 || bits > maxChannelBits)
		throw std::invalid_argument("RGB quantization must use between 1 and 8 bits per channel");

	QImage result = image;
	if(result.format() != QImage::Format_RGB888 && result.format() != QImage::Format_RGBA8888)
	{
		result = result.convertToFormat(result.hasAlphaChannel() ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
	}
	if(result.isNull())
		return result;

	result.detach();
	const int channels = result.format() == QImage::Format_RGBA8888 ? 4 : 3;
	for(int y = 0; y < result.height(); ++y)
	{
		uchar * row = result.scanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			uchar * pixel = row + x * channels;
			pixel[0] = quantizeChannel(pixel[0], bits);
			pixel[1] = quantizeChannel(pixel[1], bits);
			pixel[2] = quantizeChannel(pixel[2], bits);
		}
	}
	return result;
}

inline QImage to5Bit(const QImage & image)
{
	return toBits(image, 5);
}
}
