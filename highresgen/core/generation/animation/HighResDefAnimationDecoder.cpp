/*
 * HighResDefAnimationDecoder.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResDefAnimationDecoder.h"
#include "../legacy/HighResPcxDecoder.h"

#include "../../composition/FlagPortMaskBuilder.h"

#include <QImage>
#include <QVector>

#include <algorithm>
#include <limits>

namespace HighResGenerationInternal
{
bool decodeDefAnimation(
	const QByteArray & data,
	std::map<size_t, std::vector<QImage>> & frames,
	QString & error,
	std::map<size_t, std::vector<QImage>> * flagRemovalMasks,
	int flagPortFrameIndex
)
{
	if(!hasBytes(data, 0, 16 + 256 * 3))
	{
		error = QStringLiteral("DEF header is truncated");
		return false;
	}

	const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
	const quint32 totalBlocks = readUInt32LE(bytes + 12);
	QVector<QRgb> palette(256);
	for(int i = 0; i < palette.size(); ++i)
	{
		const int offset = 16 + i * 3;
		palette[i] = qRgb(bytes[offset], bytes[offset + 1], bytes[offset + 2]);
	}
	const auto decodeFrame = [&data, &palette, &error, flagRemovalMasks, flagPortFrameIndex](quint32 frameOffset, QImage & result, QImage & removalMask)
	{
		if(!hasBytes(data, frameOffset, 32))
		{
			error = QStringLiteral("DEF frame header is truncated");
			return false;
		}

		const auto * frame = reinterpret_cast<const uchar *>(data.constData()) + frameOffset;
		const quint32 format = readUInt32LE(frame + 4);
		quint32 fullWidth = readUInt32LE(frame + 8);
		quint32 fullHeight = readUInt32LE(frame + 12);
		quint32 width = readUInt32LE(frame + 16);
		quint32 height = readUInt32LE(frame + 20);
		qint32 leftMargin = readInt32LE(frame + 24);
		qint32 topMargin = readInt32LE(frame + 28);
		quint32 pixelOffset = 32;

		if(format == 1 && width > fullWidth && height > fullHeight)
		{
			leftMargin = 0;
			topMargin = 0;
			width = fullWidth;
			height = fullHeight;
			pixelOffset = 16;
		}

		constexpr quint32 maxDimension = 8192;
		constexpr quint64 maxPixels = 16ull * 1024 * 1024;
		if(fullWidth == 0 || fullHeight == 0 || fullWidth > maxDimension || fullHeight > maxDimension || width == 0 || height == 0
			|| width > maxDimension || height > maxDimension || static_cast<quint64>(fullWidth) * fullHeight > maxPixels
			|| static_cast<quint64>(width) * height > maxPixels)
		{
			error = QStringLiteral("DEF frame has invalid dimensions");
			return false;
		}

		std::vector<uchar> pixels(static_cast<size_t>(width) * height);

		const auto appendRun = [&pixels, width, &error](size_t row, size_t & position, uchar color, size_t length)
		{
			const size_t visibleLength = std::min(length, static_cast<size_t>(width) - std::min(position, static_cast<size_t>(width)));
			std::fill_n(pixels.begin() + static_cast<ptrdiff_t>(row * width + position), visibleLength, color);
			position += length;
			return true;
		};

		if(format == 0)
		{
			if(!hasBytes(data, static_cast<qint64>(frameOffset) + pixelOffset, static_cast<qint64>(width) * height))
			{
				error = QStringLiteral("DEF raw pixel data is truncated");
				return false;
			}
			std::copy_n(frame + pixelOffset, static_cast<size_t>(width) * height, pixels.begin());
		}
		else if(format == 1)
		{
			const qint64 rowTable = static_cast<qint64>(pixelOffset);
			if(!hasBytes(data, static_cast<qint64>(frameOffset) + rowTable, static_cast<qint64>(height) * 4))
			{
				error = QStringLiteral("DEF row table is truncated");
				return false;
			}

			for(quint32 y = 0; y < height; ++y)
			{
				size_t position = 0;
				const quint32 rowOffset = readUInt32LE(frame + rowTable + y * 4);
				qint64 current = pixelOffset + rowOffset;
				while(position < width)
				{
					if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, 2))
					{
						error = QStringLiteral("DEF row data is truncated");
						return false;
					}

					const uchar type = frame[current++];
					const size_t length = static_cast<size_t>(frame[current++]) + 1;
					if(type == 0xFF)
					{
						if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, length))
							return false;
						const size_t visibleLength = std::min(length, static_cast<size_t>(width) - position);
						std::copy_n(frame + current, visibleLength, pixels.begin() + static_cast<ptrdiff_t>(y * width + position));
						position += length;
						current += length;
					}
					else if(!appendRun(y, position, type, length))
						return false;
				}
			}
		}
		else if(format == 2)
		{
			if(!hasBytes(data, static_cast<qint64>(frameOffset) + pixelOffset, 2))
			{
				error = QStringLiteral("DEF RLE offset is truncated");
				return false;
			}
			qint64 current = static_cast<qint64>(pixelOffset) + readUInt16LE(frame + pixelOffset);
			for(quint32 y = 0; y < height; ++y)
			{
				size_t position = 0;
				while(position < width)
				{
					if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, 1))
					{
						error = QStringLiteral("DEF RLE data is truncated");
						return false;
					}
					const uchar segment = frame[current++];
					const uchar code = segment / 32;
					const size_t length = (segment & 31) + 1;
					if(code == 7)
					{
						if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, length))
						{
							error = QStringLiteral("DEF raw RLE data is truncated");
							return false;
						}
						const size_t visibleLength = std::min(length, static_cast<size_t>(width) - position);
						std::copy_n(frame + current, visibleLength, pixels.begin() + static_cast<ptrdiff_t>(y * width + position));
						position += length;
						current += length;
					}
					else if(!appendRun(y, position, code, length))
						return false;
				}
			}
		}
		else if(format == 3)
		{
			const quint32 rowTableWidth = width / 32;
			if(rowTableWidth == 0)
			{
				error = QStringLiteral("DEF format 3 frame is narrower than 32 pixels");
				return false;
			}

			for(quint32 y = 0; y < height; ++y)
			{
				const qint64 tableOffset = static_cast<qint64>(pixelOffset) + static_cast<qint64>(y) * rowTableWidth * 2;
				if(!hasBytes(data, static_cast<qint64>(frameOffset) + tableOffset, 2))
				{
					error = QStringLiteral("DEF format 3 row table is truncated");
					return false;
				}
				qint64 current = static_cast<qint64>(pixelOffset) + readUInt16LE(frame + tableOffset);
				size_t position = 0;
				while(position < width)
				{
					if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, 1))
					{
						error = QStringLiteral("DEF format 3 data is truncated");
						return false;
					}
					const uchar segment = frame[current++];
					const uchar code = segment / 32;
					const size_t length = (segment & 31) + 1;
					if(code == 7)
					{
						if(!hasBytes(data, static_cast<qint64>(frameOffset) + current, length))
						{
							error = QStringLiteral("DEF format 3 raw data is truncated");
							return false;
						}
						const size_t visibleLength = std::min(length, static_cast<size_t>(width) - position);
						std::copy_n(frame + current, visibleLength, pixels.begin() + static_cast<ptrdiff_t>(y * width + position));
						position += length;
						current += length;
					}
					else if(!appendRun(y, position, code, length))
						return false;
				}
			}
		}
		else
		{
			error = QStringLiteral("DEF frame uses unsupported format %1").arg(format);
			return false;
		}

		result = QImage(fullWidth, fullHeight, QImage::Format_RGBA8888);
		if(result.isNull())
		{
			error = QStringLiteral("Failed to allocate DEF frame");
			return false;
		}
		result.fill(Qt::transparent);

		for(quint32 y = 0; y < height; ++y)
		{
			const qint32 targetY = topMargin + static_cast<qint32>(y);
			if(targetY < 0 || targetY >= static_cast<qint32>(fullHeight))
				continue;

			uchar * output = result.scanLine(targetY);
			for(quint32 x = 0; x < width; ++x)
			{
				const qint32 targetX = leftMargin + static_cast<qint32>(x);
				if(targetX < 0 || targetX >= static_cast<qint32>(fullWidth))
					continue;

				const uchar colorIndex = pixels[static_cast<size_t>(y) * width + x];
				writeH3PalettePixel(
					output + targetX * 4,
					colorIndex,
					palette[colorIndex]
				);
			}
		}
		if(flagRemovalMasks)
		{
			removalMask = HighResFlagPortMaskBuilder::build(
				result,
				pixels,
				width,
				height,
				leftMargin,
				topMargin,
				flagPortFrameIndex
			);
		}
		return true;
	};

	qint64 position = 16 + 256 * 3;
	for(quint32 block = 0; block < totalBlocks; ++block)
	{
		if(!hasBytes(data, position, 20))
		{
			error = QStringLiteral("DEF group header is truncated");
			return false;
		}

		const size_t group = readUInt32LE(bytes + position);
		const quint32 entries = readUInt32LE(bytes + position + 4);
		position += 16;
		if(!hasBytes(data, position, static_cast<qint64>(entries) * 13)
			|| !hasBytes(data, position + static_cast<qint64>(entries) * 13, static_cast<qint64>(entries) * 4))
		{
			error = QStringLiteral("DEF group data is truncated");
			return false;
		}

		position += static_cast<qint64>(entries) * 13;
		auto & groupFrames = frames[group];
		for(quint32 frameIndex = 0; frameIndex < entries; ++frameIndex)
		{
			const quint32 frameOffset = readUInt32LE(bytes + position + static_cast<qint64>(frameIndex) * 4);
			QImage decodedFrame;
			QImage flagRemovalMask;
			if(decodeFrame(frameOffset, decodedFrame, flagRemovalMask))
			{
				groupFrames.push_back(std::move(decodedFrame));
				if(flagRemovalMasks)
					(*flagRemovalMasks)[group].push_back(std::move(flagRemovalMask));
			}
			else
				logGlobal->warn("HD mod generation: skipping invalid DEF frame %u in group %u", frameIndex, static_cast<unsigned>(group));
		}
		if(groupFrames.empty())
			frames.erase(group);
		position += static_cast<qint64>(entries) * 4;
	}
	if(frames.empty())
	{
		error = QStringLiteral("DEF contains no decodable frames");
		return false;
	}
	return true;
}

bool inspectDefAnimation(const QByteArray & data, QSize & dimensions, int & frameCount, QString & error)
{
	if(!hasBytes(data, 0, 16 + 256 * 3))
	{
		error = QStringLiteral("DEF header is truncated");
		return false;
	}

	const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
	const quint32 totalBlocks = readUInt32LE(bytes + 12);
	qint64 position = 16 + 256 * 3;
	quint32 firstFrameOffset = 0;
	frameCount = 0;

	for(quint32 block = 0; block < totalBlocks; ++block)
	{
		if(!hasBytes(data, position, 16))
		{
			error = QStringLiteral("DEF group header is truncated");
			return false;
		}

		const quint32 entries = readUInt32LE(bytes + position + 4);
		position += 16;
		if(!hasBytes(data, position, static_cast<qint64>(entries) * 13)
			|| !hasBytes(data, position + static_cast<qint64>(entries) * 13, static_cast<qint64>(entries) * 4))
		{
			error = QStringLiteral("DEF group data is truncated");
			return false;
		}

		position += static_cast<qint64>(entries) * 13;
		if(entries > 0)
		{
			const quint32 frameOffset = readUInt32LE(bytes + position);
			if(firstFrameOffset == 0)
				firstFrameOffset = frameOffset;
			frameCount += entries;
		}
		position += static_cast<qint64>(entries) * 4;
	}

	if(firstFrameOffset == 0 || !hasBytes(data, firstFrameOffset, 32))
	{
		error = QStringLiteral("DEF has no valid frames");
		return false;
	}

	const quint32 width = readUInt32LE(bytes + firstFrameOffset + 8);
	const quint32 height = readUInt32LE(bytes + firstFrameOffset + 12);
	if(width == 0 || height == 0)
	{
		error = QStringLiteral("DEF frame has invalid dimensions");
		return false;
	}
	dimensions = QSize(static_cast<int>(width), static_cast<int>(height));
	return true;
}

bool inspectDefAnimationFrameSizes(
	const QByteArray & data,
	std::map<size_t, std::vector<QSize>> & sizes,
	QString & error
)
{
	sizes.clear();
	if(!hasBytes(data, 0, 16 + 256 * 3))
	{
		error = QStringLiteral("DEF header is truncated");
		return false;
	}

	const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
	const quint32 totalBlocks = readUInt32LE(bytes + 12);
	qint64 position = 16 + 256 * 3;
	size_t frameCount = 0;

	for(quint32 block = 0; block < totalBlocks; ++block)
	{
		if(!hasBytes(data, position, 16))
		{
			error = QStringLiteral("DEF group header is truncated");
			return false;
		}

		const size_t group = readUInt32LE(bytes + position);
		const quint32 entries = readUInt32LE(bytes + position + 4);
		position += 16;
		if(!hasBytes(data, position, static_cast<qint64>(entries) * 13)
			|| !hasBytes(data, position + static_cast<qint64>(entries) * 13, static_cast<qint64>(entries) * 4))
		{
			error = QStringLiteral("DEF group data is truncated");
			return false;
		}

		position += static_cast<qint64>(entries) * 13;
		auto & groupSizes = sizes[group];
		for(quint32 frameIndex = 0; frameIndex < entries; ++frameIndex)
		{
			const quint32 frameOffset = readUInt32LE(
				bytes + position + static_cast<qint64>(frameIndex) * 4
			);
			if(!hasBytes(data, frameOffset, 32))
			{
				error = QStringLiteral("DEF frame header is truncated");
				return false;
			}

			const auto * frame = bytes + frameOffset;
			const quint32 format = readUInt32LE(frame + 4);
			const quint32 fullWidth = readUInt32LE(frame + 8);
			const quint32 fullHeight = readUInt32LE(frame + 12);
			quint32 width = readUInt32LE(frame + 16);
			quint32 height = readUInt32LE(frame + 20);
			quint32 pixelOffset = 32;
			if(format > 3)
			{
				error = QStringLiteral("DEF frame uses unsupported format %1").arg(format);
				return false;
			}
			if(format == 1 && width > fullWidth && height > fullHeight)
			{
				width = fullWidth;
				height = fullHeight;
				pixelOffset = 16;
			}
			if(format == 3 && width < 32)
			{
				error = QStringLiteral("DEF format 3 frame is narrower than 32 pixels");
				return false;
			}

			constexpr quint32 maxDimension = 8192;
			constexpr quint64 maxPixels = 16ull * 1024 * 1024;
			if(fullWidth == 0
				|| fullHeight == 0
				|| fullWidth > maxDimension
				|| fullHeight > maxDimension
				|| width == 0
				|| height == 0
				|| width > maxDimension
				|| height > maxDimension
				|| static_cast<quint64>(fullWidth) * fullHeight > maxPixels
				|| static_cast<quint64>(width) * height > maxPixels)
			{
				error = QStringLiteral("DEF frame has invalid dimensions");
				return false;
			}

			const qint64 frameStart = static_cast<qint64>(frameOffset);
			const auto hasFrameBytes = [&data, frameStart](qint64 offset, qint64 size)
			{
				return hasBytes(data, frameStart + offset, size);
			};
			if(format == 0)
			{
				if(!hasFrameBytes(pixelOffset, static_cast<qint64>(width) * height))
				{
					error = QStringLiteral("DEF raw pixel data is truncated");
					return false;
				}
			}
			else if(format == 1)
			{
				if(!hasFrameBytes(pixelOffset, static_cast<qint64>(height) * 4))
				{
					error = QStringLiteral("DEF row table is truncated");
					return false;
				}
				for(quint32 y = 0; y < height; ++y)
				{
					size_t position = 0;
					const quint32 rowOffset = readUInt32LE(
						frame + pixelOffset + y * 4
					);
					qint64 current = pixelOffset + rowOffset;
					while(position < width)
					{
						if(!hasFrameBytes(current, 2))
						{
							error = QStringLiteral("DEF row data is truncated");
							return false;
						}
						const uchar type = frame[current++];
						const size_t length = static_cast<size_t>(frame[current++]) + 1;
						if(type == 0xFF)
						{
							if(!hasFrameBytes(current, static_cast<qint64>(length)))
							{
								error = QStringLiteral("DEF row data is truncated");
								return false;
							}
							current += static_cast<qint64>(length);
						}
						position += length;
					}
				}
			}
			else if(format == 2)
			{
				if(!hasFrameBytes(pixelOffset, 2))
				{
					error = QStringLiteral("DEF RLE offset is truncated");
					return false;
				}
				qint64 current = pixelOffset + readUInt16LE(frame + pixelOffset);
				for(quint32 y = 0; y < height; ++y)
				{
					size_t position = 0;
					while(position < width)
					{
						if(!hasFrameBytes(current, 1))
						{
							error = QStringLiteral("DEF RLE data is truncated");
							return false;
						}
						const uchar segment = frame[current++];
						const uchar code = segment / 32;
						const size_t length = (segment & 31) + 1;
						if(code == 7)
						{
							if(!hasFrameBytes(current, static_cast<qint64>(length)))
							{
								error = QStringLiteral("DEF raw RLE data is truncated");
								return false;
							}
							current += static_cast<qint64>(length);
						}
						position += length;
					}
				}
			}
			else
			{
				const quint32 rowTableWidth = width / 32;
				for(quint32 y = 0; y < height; ++y)
				{
					const qint64 tableOffset =
						static_cast<qint64>(pixelOffset)
						+ static_cast<qint64>(y) * rowTableWidth * 2;
					if(!hasFrameBytes(tableOffset, 2))
					{
						error = QStringLiteral("DEF format 3 row table is truncated");
						return false;
					}
					qint64 current =
						pixelOffset + readUInt16LE(frame + tableOffset);
					size_t position = 0;
					while(position < width)
					{
						if(!hasFrameBytes(current, 1))
						{
							error = QStringLiteral("DEF format 3 data is truncated");
							return false;
						}
						const uchar segment = frame[current++];
						const uchar code = segment / 32;
						const size_t length = (segment & 31) + 1;
						if(code == 7)
						{
							if(!hasFrameBytes(current, static_cast<qint64>(length)))
							{
								error = QStringLiteral("DEF format 3 raw data is truncated");
								return false;
							}
							current += static_cast<qint64>(length);
						}
						position += length;
					}
				}
			}

			groupSizes.push_back(QSize(
				static_cast<int>(fullWidth),
				static_cast<int>(fullHeight)
			));
			++frameCount;
		}
		if(groupSizes.empty())
			sizes.erase(group);
		position += static_cast<qint64>(entries) * 4;
	}

	if(frameCount == 0)
	{
		error = QStringLiteral("DEF contains no frame sizes");
		return false;
	}
	return true;
}
}
