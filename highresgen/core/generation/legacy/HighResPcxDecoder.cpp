/*
 * HighResPcxDecoder.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResPcxDecoder.h"

#include "../../composition/H3Palette.h"

#include <QImage>

#include <optional>

namespace HighResGenerationInternal
{
quint32 readUInt32LE(const uchar * data)
{
	return static_cast<quint32>(data[0]) | (static_cast<quint32>(data[1]) << 8) | (static_cast<quint32>(data[2]) << 16) | (static_cast<quint32>(data[3]) << 24);
}

quint16 readUInt16LE(const uchar * data)
{
	return static_cast<quint16>(data[0]) | (static_cast<quint16>(data[1]) << 8);
}

qint32 readInt32LE(const uchar * data)
{
	return static_cast<qint32>(readUInt32LE(data));
}

bool hasBytes(const QByteArray & data, qint64 offset, qint64 count)
{
	return offset >= 0 && count >= 0 && offset <= data.size() && count <= data.size() - offset;
}

std::optional<int> h3PcxQuantizationBits(const QByteArray & data)
{
	if(data.size() < 12)
		return std::nullopt;

	const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
	const quint32 fileSize = readUInt32LE(bytes);
	const quint32 width = readUInt32LE(bytes + 4);
	const quint32 height = readUInt32LE(bytes + 8);
	const qint64 pixelCount = static_cast<qint64>(width) * static_cast<qint64>(height);

	if(fileSize == pixelCount)
		return 5;
	if(fileSize == pixelCount * 2)
		return 6;
	if(fileSize == pixelCount * 3)
		return 7;
	return std::nullopt;
}

bool isH3Pcx(const QByteArray & data)
{
	return h3PcxQuantizationBits(data).has_value();
}

/// Converts H3 special palette entries to the RGBA values used by VCMI.
void writeH3PalettePixel(uchar * output, quint8 colorIndex, QRgb color)
{
	const H3Palette::Color converted = H3Palette::convert(
		colorIndex,
		{
			static_cast<uint8_t>(qRed(color)),
			static_cast<uint8_t>(qGreen(color)),
			static_cast<uint8_t>(qBlue(color)),
			255
		}
	);
	output[0] = converted.r;
	output[1] = converted.g;
	output[2] = converted.b;
	output[3] = converted.a;
}

QImage decodeH3Pcx(const QByteArray & data)
{
	const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
	const quint32 fileSize = readUInt32LE(bytes);
	const int width = static_cast<int>(readUInt32LE(bytes + 4));
	const int height = static_cast<int>(readUInt32LE(bytes + 8));

	if(width <= 0 || height <= 0)
		return {};

	QImage result(width, height, QImage::Format_RGBA8888);
	if(result.isNull())
		return {};

	if(fileSize == static_cast<quint32>(width) * static_cast<quint32>(height))
	{
		const qint64 pixelBytes = static_cast<qint64>(width) * height;
		const qint64 paletteOffset = data.size() - 256 * 3;
		if(data.size() < 12 || paletteOffset < 12 || 12 + pixelBytes > paletteOffset)
			return {};

		for(int y = 0; y < height; ++y)
		{
			uchar * output = result.scanLine(y);
			const uchar * input = bytes + 12 + static_cast<qint64>(y) * width;
			for(int x = 0; x < width; ++x)
			{
				const int colorIndex = input[x];
				const uchar * color = bytes + paletteOffset + colorIndex * 3;
				writeH3PalettePixel(
					output + x * 4,
					static_cast<quint8>(colorIndex),
					qRgb(color[0], color[1], color[2])
				);
			}
		}
	}
	else if(fileSize == static_cast<quint32>(width) * static_cast<quint32>(height) * 3)
	{
		const qint64 pixelBytes = static_cast<qint64>(width) * height * 3;
		if(data.size() < 12 + pixelBytes)
			return {};

		for(int y = 0; y < height; ++y)
		{
			uchar * output = result.scanLine(y);
			const uchar * input = bytes + 12 + static_cast<qint64>(y) * width * 3;
			for(int x = 0; x < width; ++x)
			{
				output[x * 4 + 0] = input[x * 3 + 2];
				output[x * 4 + 1] = input[x * 3 + 1];
				output[x * 4 + 2] = input[x * 3 + 0];
				output[x * 4 + 3] = 255;
			}
		}
	}
	else if(fileSize == static_cast<quint64>(width) * static_cast<quint64>(height) * 2)
	{
		const qint64 pixelBytes = static_cast<qint64>(width) * height * 2;
		if(data.size() < 12 + pixelBytes)
			return {};

		for(int y = 0; y < height; ++y)
		{
			uchar * output = result.scanLine(y);
			const uchar * input = bytes + 12 + static_cast<qint64>(y) * width * 2;
			for(int x = 0; x < width; ++x)
			{
				const quint16 pixel = static_cast<quint16>(input[x * 2]) | static_cast<quint16>(input[x * 2 + 1] << 8);
				const quint8 red = static_cast<quint8>((pixel >> 11) & 0x1F);
				const quint8 green = static_cast<quint8>((pixel >> 5) & 0x3F);
				const quint8 blue = static_cast<quint8>(pixel & 0x1F);
				output[x * 4 + 0] = static_cast<uchar>((red << 3) | (red >> 2));
				output[x * 4 + 1] = static_cast<uchar>((green << 2) | (green >> 4));
				output[x * 4 + 2] = static_cast<uchar>((blue << 3) | (blue >> 2));
				output[x * 4 + 3] = 255;
			}
		}
	}
	else
	{
		return {};
	}

	return result;
}
}
