/*
 * SpecializedMapping.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SpecializedMapping.h"
#include "ImageCodec.h"

#include "../../core/composition/FlagPortComposer.h"
#include "../../core/composition/FlagPortMaskBuilder.h"
#include "../../core/composition/ForegroundComposer.h"
#include "../../core/composition/HeroInfoSkillIcons.h"
#include "../../core/composition/InterfaceKeying.h"
#include "../../core/composition/SpellIntComposer.h"
#include "../../core/composition/UnSpecialtyComposer.h"
#include "../../core/imaging/ImageDenoiser.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace
{
QImage toQImage(const HighResMvp::DecodedImage & image)
{
	if(image.width == 0 || image.height == 0
		|| image.pixels.size()
			!= static_cast<size_t>(image.width) * image.height * 4)
		return {};
	return QImage(
		image.pixels.data(),
		static_cast<int>(image.width),
		static_cast<int>(image.height),
		static_cast<int>(image.width * 4),
		QImage::Format_RGBA8888
	).copy();
}

QImage precomputedCreatureMask(size_t frame)
{
	static const QImage atlas = []()
	{
		QString applicationDirectory = QCoreApplication::applicationDirPath();
		if(applicationDirectory.isEmpty())
		{
			std::wstring buffer(32768, L'\0');
			const DWORD length = GetModuleFileNameW(
				nullptr,
				buffer.data(),
				static_cast<DWORD>(buffer.size())
			);
			if(length > 0)
			{
				applicationDirectory = QFileInfo(
					QString::fromWCharArray(buffer.data(), static_cast<int>(length))
				).absolutePath();
			}
		}
		const QString path = QDir(applicationDirectory)
			.filePath(QStringLiteral("special-data/cprsmall-mask-atlas.png"));
		return QImage(path);
	}();
	if(atlas.isNull())
		return {};

	constexpr int columns = 16;
	constexpr int rows = 10;
	const int tileWidth = atlas.width() / columns;
	const int tileHeight = atlas.height() / rows;
	if(
		frame >= static_cast<size_t>(columns * rows)
		|| tileWidth <= 0
		|| tileHeight <= 0
		|| tileWidth * columns != atlas.width()
		|| tileHeight * rows != atlas.height()
	)
	{
		return {};
	}

	const QRect tileRect(
		static_cast<int>(frame % columns) * tileWidth,
		static_cast<int>(frame / columns) * tileHeight,
		tileWidth,
		tileHeight
	);
	const QImage tile = atlas.copy(tileRect).convertToFormat(
		QImage::Format_Grayscale8
	);
	if(tile.isNull())
		return {};

	QImage mask(tile.size(), QImage::Format_ARGB32);
	if(mask.isNull())
		return {};
	for(int y = 0; y < tile.height(); ++y)
	{
		const uchar * row = tile.constScanLine(y);
		QRgb * maskRow = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < tile.width(); ++x)
			maskRow[x] = qRgba(255, 255, 255, row[x]);
	}
	return mask;
}

bool fromQImage(
	const QImage & image,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(image.isNull())
	{
		error = "Specialized mapping produced an empty image.";
		return false;
	}
	const QImage converted = image.convertToFormat(QImage::Format_RGBA8888);
	if(converted.isNull())
	{
		error = "Failed to convert a specialized mapping image to RGBA8.";
		return false;
	}
	output.width = static_cast<uint32_t>(converted.width());
	output.height = static_cast<uint32_t>(converted.height());
	output.quantizationBits = 8;
	output.pixels.resize(
		static_cast<size_t>(output.width) * output.height * 4
	);
	for(uint32_t y = 0; y < output.height; ++y)
	{
		std::memcpy(
			output.pixels.data() + static_cast<size_t>(y) * output.width * 4,
			converted.constScanLine(static_cast<int>(y)),
			static_cast<size_t>(output.width) * 4
		);
	}
	return true;
}

QImage resizeCentered(
	const QImage & source,
	const QSize & targetSize,
	Qt::TransformationMode mode = Qt::SmoothTransformation
)
{
	if(source.isNull() || targetSize.isEmpty())
		return {};
	if(source.size() == targetSize)
		return source;

	const double sourceAspect =
		static_cast<double>(source.width()) / source.height();
	const double targetAspect =
		static_cast<double>(targetSize.width()) / targetSize.height();
	QRect crop = source.rect();
	if(sourceAspect > targetAspect)
	{
		const int width = std::clamp(
			static_cast<int>(std::lround(source.height() * targetAspect)),
			1,
			source.width()
		);
		crop.setLeft((source.width() - width) / 2);
		crop.setWidth(width);
	}
	else if(sourceAspect < targetAspect)
	{
		const int height = std::clamp(
			static_cast<int>(std::lround(source.width() / targetAspect)),
			1,
			source.height()
		);
		crop.setTop((source.height() - height) / 2);
		crop.setHeight(height);
	}
	return source.copy(crop).scaled(
		targetSize,
		Qt::IgnoreAspectRatio,
		mode
	);
}

bool capAlphaMask(QImage & image, const QImage & mask)
{
	const QImage alpha = resizeCentered(
		mask,
		image.size(),
		Qt::FastTransformation
	);
	if(alpha.isNull())
		return false;
	image = image.convertToFormat(QImage::Format_RGBA8888);
	if(image.isNull())
		return false;
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
			row[x * 4 + 3] = std::min(row[x * 4 + 3], alphaRow[x]);
	}
	return true;
}

bool setAlphaMask(QImage & image, const QImage & mask)
{
	const QImage alpha = mask.convertToFormat(QImage::Format_RGBA8888);
	if(alpha.isNull() || alpha.size() != image.size())
		return false;
	image = image.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
			row[x * 4 + 3] = alphaRow[x * 4 + 3];
	}
	return true;
}

bool mergeAlphaMask(QImage & image, const QImage & mask)
{
	const QImage alpha = mask.convertToFormat(QImage::Format_RGBA8888);
	if(alpha.isNull() || alpha.size() != image.size())
		return false;
	image = image.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
			row[x * 4 + 3] = std::max(row[x * 4 + 3], alphaRow[x * 4 + 3]);
	}
	return true;
}

bool restoreUpscaledAlpha(
	const HighResMvp::DecodedImage & source,
	HighResMvp::DecodedImage & upscaled,
	std::string & error
)
{
	std::vector<unsigned char> scaledAlpha;
	if(!HighResMvp::resizeAlphaXbrz(
		source,
		upscaled.width,
		upscaled.height,
		scaledAlpha,
		error
	))
		return false;

	// Fill transparent RGB before applying the xBRZ mask so anti-aliased edges do not sample zeroed pixels.
	HighResMvp::bleedTransparentColors(upscaled);
	for(size_t pixel = 0; pixel < scaledAlpha.size(); ++pixel)
	{
		const size_t offset = pixel * 4;
		const unsigned char alpha = scaledAlpha[pixel];
		upscaled.pixels[offset + 3] = alpha;
		if(alpha == 0)
		{
			upscaled.pixels[offset + 0] = 0;
			upscaled.pixels[offset + 1] = 0;
			upscaled.pixels[offset + 2] = 0;
		}
	}
	return true;
}

bool compositeGuideDetails(
	QImage & image,
	const QImage & guide,
	const QImage & guideDetailMask
)
{
	const QImage detailSource = resizeCentered(
		guide,
		image.size(),
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGBA8888);
	const QImage detailMask = resizeCentered(
		guideDetailMask,
		image.size(),
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGBA8888);
	if(detailSource.isNull() || detailMask.isNull())
		return false;

	image = image.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const uchar * sourceRow = detailSource.constScanLine(y);
		const uchar * maskRow = detailMask.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
		{
			const int detailAlpha =
				maskRow[x * 4 + 3] * sourceRow[x * 4 + 3] / 255;
			if(detailAlpha == 0)
				continue;
			const float detailWeight = detailAlpha / 255.0f;
			for(int channel = 0; channel < 3; ++channel)
			{
				row[x * 4 + channel] = static_cast<uchar>(std::lround(
					sourceRow[x * 4 + channel] * detailWeight
					+ row[x * 4 + channel] * (1.0f - detailWeight)
				));
			}
			row[x * 4 + 3] = std::max(
				row[x * 4 + 3],
				static_cast<uchar>(detailAlpha)
			);
		}
	}
	return true;
}

const HighResMvp::MappingLayer & requireLayer(
	const std::vector<HighResMvp::MappingLayer> & layers,
	const std::string & role
)
{
	const auto layer = std::find_if(
		layers.begin(),
		layers.end(),
		[&role](const HighResMvp::MappingLayer & candidate)
		{
			return candidate.role == role;
		}
	);
	if(layer == layers.end())
		throw std::invalid_argument("Unknown mapping layer '" + role + "'.");
	return *layer;
}

const HighResMvp::ManifestMappingOperation * findOperation(
	const HighResMvp::ManifestMapping & mapping,
	const std::string & type
)
{
	const auto operation = std::find_if(
		mapping.operations.begin(),
		mapping.operations.end(),
		[&type](const HighResMvp::ManifestMappingOperation & candidate)
		{
			return candidate.type == type;
		}
	);
	return operation == mapping.operations.end() ? nullptr : &*operation;
}

QJsonObject metadata(const std::string & json)
{
	const QJsonDocument document = QJsonDocument::fromJson(
		QByteArray(json.data(), static_cast<int>(json.size()))
	);
	return document.isObject() ? document.object() : QJsonObject{};
}

bool upscaleX4(
	const HighResMvp::DecodedImage & source,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size()
			!= static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Specialized mapping source is not a valid RGBA8 image.";
		return false;
	}
	if(!context.upscaleX4 || !context.upscaleX4(source, output, error))
	{
		if(error.empty())
			error = "Specialized mapping requires an upscaler.";
		return false;
	}
	if(output.width != source.width * 4
		|| output.height != source.height * 4
		|| output.pixels.size()
			!= static_cast<size_t>(output.width) * output.height * 4)
	{
		error = "Specialized mapping upscaler did not return a valid X4 image.";
		return false;
	}
	return true;
}

bool upscaleImage(
	const QImage & source,
	const HighResMvp::SpecializedMappingContext & context,
	QImage & output,
	std::string & error
)
{
	HighResMvp::DecodedImage native;
	HighResMvp::DecodedImage upscaled;
	if(!fromQImage(source, native, error)
		|| !upscaleX4(native, context, upscaled, error))
		return false;
	output = toQImage(upscaled).convertToFormat(QImage::Format_RGBA8888);
	if(output.isNull())
	{
		error = "Specialized mapping upscaler returned an empty image.";
		return false;
	}
	return true;
}

QImage alphaChannelImage(const QImage & image)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	if(rgba.isNull())
		return {};

	QImage alpha(rgba.size(), QImage::Format_Grayscale8);
	if(alpha.isNull())
		return {};
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * sourceRow = rgba.constScanLine(y);
		uchar * alphaRow = alpha.scanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
			alphaRow[x] = sourceRow[x * 4 + 3];
	}
	return alpha;
}

QImage buildMenuContentMask(
	const QImage & sourceImage,
	const QImage & backgroundImage
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage background =
		backgroundImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || background.isNull() || source.size() != background.size())
		return {};

	constexpr int colorThreshold = 48;
	const int width = source.width();
	const int height = source.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> foreground(pixelCount, 0);
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		const uchar * backgroundRow = background.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(sourceRow[x * 4 + 3] == 0)
				continue;
			const int difference = std::max({
				std::abs(static_cast<int>(sourceRow[x * 4 + 0])
					- static_cast<int>(backgroundRow[x * 4 + 0])),
				std::abs(static_cast<int>(sourceRow[x * 4 + 1])
					- static_cast<int>(backgroundRow[x * 4 + 1])),
				std::abs(static_cast<int>(sourceRow[x * 4 + 2])
					- static_cast<int>(backgroundRow[x * 4 + 2])),
			});
			if(difference >= colorThreshold)
				foreground[static_cast<size_t>(y) * width + x] = 255;
		}
	}

	std::vector<uchar> dilated = foreground;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(foreground[static_cast<size_t>(y) * width + x] == 0)
				continue;
			for(int offsetY = -1; offsetY <= 1; ++offsetY)
			{
				for(int offsetX = -1; offsetX <= 1; ++offsetX)
				{
					const int nextX = x + offsetX;
					const int nextY = y + offsetY;
					if(nextX >= 0 && nextY >= 0
						&& nextX < width && nextY < height)
						dilated[static_cast<size_t>(nextY) * width + nextX] = 255;
				}
			}
		}
	}
	foreground = std::move(dilated);

	const size_t maxHoleArea = std::clamp(
		pixelCount / 320,
		size_t{64},
		size_t{256}
	);
	static const std::array<QPoint, 4> offsets{
		QPoint{-1, 0},
		QPoint{1, 0},
		QPoint{0, -1},
		QPoint{0, 1},
	};
	std::vector<uchar> visited(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	for(size_t start = 0; start < pixelCount; ++start)
	{
		if(foreground[start] != 0 || visited[start])
			continue;

		queue.clear();
		queue.push_back(static_cast<int>(start));
		visited[start] = 1;
		bool touchesBorder = false;
		for(size_t head = 0; head < queue.size(); ++head)
		{
			const int index = queue[head];
			const int x = index % width;
			const int y = index / width;
			if(x == 0 || y == 0 || x == width - 1 || y == height - 1)
				touchesBorder = true;
			for(const QPoint & offset : offsets)
			{
				const int nextX = x + offset.x();
				const int nextY = y + offset.y();
				if(nextX < 0 || nextY < 0
					|| nextX >= width || nextY >= height)
					continue;
				const int nextIndex = nextY * width + nextX;
				if(foreground[nextIndex] != 0 || visited[nextIndex])
					continue;
				visited[nextIndex] = 1;
				queue.push_back(nextIndex);
			}
		}
		if(!touchesBorder && queue.size() <= maxHoleArea)
		{
			for(const int index : queue)
				foreground[static_cast<size_t>(index)] = 255;
		}
	}

	QImage mask(source.size(), QImage::Format_Grayscale8);
	if(mask.isNull())
		return {};
	for(int y = 0; y < height; ++y)
	{
		uchar * maskRow = mask.scanLine(y);
		std::copy_n(
			foreground.data() + static_cast<size_t>(y) * width,
			width,
			maskRow
		);
	}
	return mask;
}

void replaceBackgroundLikePixels(
	QImage & image,
	const QImage & backgroundImage,
	const QImage & contentMask
)
{
	QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	const QImage background =
		backgroundImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage mask = contentMask.convertToFormat(QImage::Format_Grayscale8);
	if(rgba.isNull()
		|| background.isNull()
		|| mask.isNull()
		|| rgba.size() != background.size()
		|| rgba.size() != mask.size())
		return;

	for(int y = 0; y < rgba.height(); ++y)
	{
		uchar * row = rgba.scanLine(y);
		const uchar * backgroundRow = background.constScanLine(y);
		const uchar * maskRow = mask.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			if(maskRow[x] != 0)
				continue;
			row[x * 4 + 0] = backgroundRow[x * 4 + 0];
			row[x * 4 + 1] = backgroundRow[x * 4 + 1];
			row[x * 4 + 2] = backgroundRow[x * 4 + 2];
		}
	}
	image = std::move(rgba);
}

void applyAlphaChannel(QImage & image, const QImage & alphaMask)
{
	QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	const QImage alpha = alphaMask.convertToFormat(QImage::Format_Grayscale8);
	if(rgba.isNull() || alpha.isNull() || rgba.size() != alpha.size())
		return;
	for(int y = 0; y < rgba.height(); ++y)
	{
		uchar * row = rgba.scanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
			row[x * 4 + 3] = alphaRow[x];
	}
	image = std::move(rgba);
}

QImage featherAlphaChannel(const QImage & alphaMask)
{
	const QImage alpha = alphaMask.convertToFormat(QImage::Format_Grayscale8);
	if(alpha.isNull())
		return {};

	QImage horizontal(alpha.size(), QImage::Format_Grayscale8);
	if(horizontal.isNull())
		return {};
	for(int y = 0; y < alpha.height(); ++y)
	{
		const uchar * source = alpha.constScanLine(y);
		uchar * destination = horizontal.scanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
		{
			const int left = source[x > 0 ? x - 1 : x];
			const int center = source[x];
			const int right = source[x + 1 < alpha.width() ? x + 1 : x];
			destination[x] = static_cast<uchar>(
				(left + 2 * center + right + 2) / 4
			);
		}
	}

	QImage result(alpha.size(), QImage::Format_Grayscale8);
	if(result.isNull())
		return {};
	for(int y = 0; y < alpha.height(); ++y)
	{
		const uchar * centerRow = horizontal.constScanLine(y);
		const uchar * topRow = horizontal.constScanLine(y > 0 ? y - 1 : y);
		const uchar * bottomRow = horizontal.constScanLine(
			y + 1 < alpha.height() ? y + 1 : y
		);
		uchar * destination = result.scanLine(y);
		for(int x = 0; x < alpha.width(); ++x)
		{
			destination[x] = static_cast<uchar>(
				(topRow[x] + 2 * centerRow[x] + bottomRow[x] + 2) / 4
			);
		}
	}
	return result;
}

void bleedEdgeColorsFromOpaque(
	QImage & image,
	const QImage & baseAlphaMask,
	const QImage & outputAlphaMask
)
{
	QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	const QImage baseAlpha =
		baseAlphaMask.convertToFormat(QImage::Format_Grayscale8);
	const QImage outputAlpha =
		outputAlphaMask.convertToFormat(QImage::Format_Grayscale8);
	if(rgba.isNull()
		|| baseAlpha.isNull()
		|| outputAlpha.isNull()
		|| rgba.size() != baseAlpha.size()
		|| rgba.size() != outputAlpha.size())
		return;

	const int width = rgba.width();
	const int height = rgba.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> assigned(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * alpha = baseAlpha.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(alpha[x] < 250)
				continue;
			const int index = y * width + x;
			assigned[index] = 1;
			queue.push_back(index);
		}
	}

	static const std::array<QPoint, 4> offsets{
		QPoint{-1, 0},
		QPoint{1, 0},
		QPoint{0, -1},
		QPoint{0, 1},
	};
	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int index = queue[head];
		const int x = index % width;
		const int y = index / width;
		const uchar * source = rgba.constScanLine(y) + x * 4;
		for(const QPoint & offset : offsets)
		{
			const int nextX = x + offset.x();
			const int nextY = y + offset.y();
			if(nextX < 0 || nextY < 0 || nextX >= width || nextY >= height)
				continue;
			const int nextIndex = nextY * width + nextX;
			if(assigned[nextIndex])
				continue;

			uchar * destination = rgba.scanLine(nextY) + nextX * 4;
			destination[0] = source[0];
			destination[1] = source[1];
			destination[2] = source[2];
			assigned[nextIndex] = 1;
			queue.push_back(nextIndex);
		}
	}
	image = std::move(rgba);
}

bool finalizeAtScale(
	const QImage & image,
	const QSize & targetSize,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(image.isNull() || targetSize.isEmpty() || context.outputScale <= 0)
	{
		error = "Invalid specialized mapping output geometry.";
		return false;
	}

	const QImage denoised = ImageDenoiser::denoise(
		image.convertToFormat(QImage::Format_RGBA8888)
	);
	const QSize outputSize(
		targetSize.width() * context.outputScale,
		targetSize.height() * context.outputScale
	);
	const QImage resized = resizeCentered(denoised, outputSize);
	return fromQImage(resized, output, error);
}

bool processUpscaleCropFit(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & source = requireLayer(layers, "base");
	HighResMvp::DecodedImage upscaled;
	if(!upscaleX4(source.image, context, upscaled, error))
		return false;
	if(!mapping.target.canvas)
	{
		error = "Upscale/crop mappings require a target canvas.";
		return false;
	}
	return finalizeAtScale(
		toQImage(upscaled),
		QSize(
			static_cast<int>(mapping.target.canvas->width),
			static_cast<int>(mapping.target.canvas->height)
		),
		context,
		output,
		error
	);
}

HighResForegroundComposer::Rule foregroundRule(
	const HighResMvp::ManifestMapping & mapping
)
{
	const QJsonObject meta = metadata(mapping.metadataJson);
	const QString ruleName = meta.value(QStringLiteral("rule")).toString();
	HighResForegroundComposer::Rule rule;
	rule.preserveAspectRatio =
		meta.value(QStringLiteral("preserveAspectRatio")).toBool(false);
	if(ruleName == QStringLiteral("imrl"))
	{
		rule.transparent = true;
		rule.sourceUpscaleFactor = 4;
		rule.maskDilation = 2;
		rule.transparentCutout.frameThresholds = {
			10.0, 8.0, 10.0, 20.0, 20.0, 20.0, 20.0,
		};
		rule.transparentCutout.exteriorBackgroundThresholds = {
			0.0, 20.0, 20.0, 0.0, 0.0, 0.0, 0.0,
		};
		rule.transparentCutout.trimUpperRightFrames = {1, 2};
		return rule;
	}

	rule.sourceUpscaleFactor = 4;
	rule.maskCloseRadius = 6;
	rule.maskDilation = 1;
	rule.maximumHolePixels = 64;
	rule.completeCompactComponents = true;
	rule.compactComponentDilation = 2;
	rule.projectionCutout = true;
	const auto * contour = findOperation(mapping, "contour");
	if(contour != nullptr)
	{
		rule.manualBoundary = HighResForegroundComposer::CutoutBoundary{};
		rule.manualBoundary->sourceSize = QSize(
			contour->sourceWidth,
			contour->sourceHeight
		);
		for(const HighResMvp::ManifestMappingContour & sourcePath :
			contour->contours)
		{
			HighResForegroundComposer::CutoutBoundaryPath path;
			path.include = sourcePath.include;
			for(const HighResMvp::ManifestMappingContourPoint & sourcePoint :
				sourcePath.points)
			{
				path.points.push_back({sourcePoint.x, sourcePoint.y});
			}
			if(path.points.size() >= 3)
				rule.manualBoundary->paths.push_back(std::move(path));
		}
	}
	return rule;
}

const HighResMvp::MappingLayer * findLayer(
	const std::vector<HighResMvp::MappingLayer> & layers,
	const std::string & role
)
{
	const auto layer = std::find_if(
		layers.begin(),
		layers.end(),
		[&role](const HighResMvp::MappingLayer & candidate)
		{
			return candidate.role == role;
		}
	);
	return layer == layers.end() ? nullptr : &*layer;
}

QImage extractMaskedForeground(
	const QImage & upscaledSource,
	const QImage & maskImage
)
{
	QImage rgba = upscaledSource.convertToFormat(QImage::Format_RGBA8888);
	QImage maskRgba = maskImage.convertToFormat(QImage::Format_RGBA8888);
	if(rgba.isNull() || maskRgba.isNull())
		return {};
	if(maskRgba.size() != rgba.size())
	{
		maskRgba = maskRgba.scaled(
			rgba.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		).convertToFormat(QImage::Format_RGBA8888);
	}

	int minX = rgba.width();
	int minY = rgba.height();
	int maxX = -1;
	int maxY = -1;
	for(int y = 0; y < rgba.height(); ++y)
	{
		uchar * dstRow = rgba.scanLine(y);
		const uchar * maskRow = maskRgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			const int luma = (
				static_cast<int>(maskRow[x * 4 + 0])
				+ static_cast<int>(maskRow[x * 4 + 1])
				+ static_cast<int>(maskRow[x * 4 + 2])
			) / 3;
			const int alpha = luma * static_cast<int>(maskRow[x * 4 + 3]) / 255;
			dstRow[x * 4 + 3] = static_cast<uchar>(
				static_cast<int>(dstRow[x * 4 + 3]) * alpha / 255
			);
			if(dstRow[x * 4 + 3] > 16)
			{
				minX = std::min(minX, x);
				minY = std::min(minY, y);
				maxX = std::max(maxX, x);
				maxY = std::max(maxY, y);
			}
		}
	}
	if(maxX < minX || maxY < minY)
		return {};
	return rgba.copy(minX, minY, maxX - minX + 1, maxY - minY + 1);
}

QImage reconstructCleanBackground(
	const QImage & targetFrame,
	const HighResMvp::SpecializedAnimation * animation
)
{
	const QImage base = targetFrame.convertToFormat(QImage::Format_RGBA8888);
	if(base.isNull())
		return {};

	const int width = base.width();
	const int height = base.height();
	if(width < 8 || height < 8)
		return base;

	std::vector<QImage> candidateFrames;
	candidateFrames.push_back(base);
	if(animation != nullptr)
	{
		for(const auto & [frameKey, layer] : *animation)
		{
			Q_UNUSED(frameKey);
			const QImage frame = toQImage(layer.image).convertToFormat(
				QImage::Format_RGBA8888
			);
			if(frame.isNull() || frame.size() != base.size())
				continue;
			// Deduplicate identical animation frames so repeated icons cannot outvote background pixels.
			const bool duplicate = std::any_of(
				candidateFrames.begin(),
				candidateFrames.end(),
				[&frame](const QImage & existing)
				{
					return existing == frame;
				}
			);
			if(duplicate)
				continue;

			// Only combine frames that share the same card perimeter palette as the target.
			// Use the median perimeter pixel difference so icons touching top/bottom edges on
			// small tiles (e.g. TSRESOUR 22x15) do not reject sibling frames.
			std::vector<double> perimeterDiffs;
			perimeterDiffs.reserve(static_cast<size_t>(width + height) * 2);
			const auto samplePerimeterDiff = [&base, &frame, &perimeterDiffs](int x, int y)
			{
				const uchar * a = base.constScanLine(y) + x * 4;
				const uchar * b = frame.constScanLine(y) + x * 4;
				const double diff = (
					std::abs(static_cast<int>(a[0]) - static_cast<int>(b[0]))
					+ std::abs(static_cast<int>(a[1]) - static_cast<int>(b[1]))
					+ std::abs(static_cast<int>(a[2]) - static_cast<int>(b[2]))
				) / 3.0;
				perimeterDiffs.push_back(diff);
			};
			for(int x = 0; x < width; ++x)
			{
				samplePerimeterDiff(x, 0);
				samplePerimeterDiff(x, height - 1);
			}
			for(int y = 1; y < height - 1; ++y)
			{
				samplePerimeterDiff(0, y);
				samplePerimeterDiff(width - 1, y);
			}
			if(!perimeterDiffs.empty())
			{
				std::sort(perimeterDiffs.begin(), perimeterDiffs.end());
				if(perimeterDiffs[perimeterDiffs.size() / 2] <= 18.0)
					candidateFrames.push_back(frame);
			}
		}
	}

	const bool preserveBorder = std::min(width, height) >= 24;
	const int inset = preserveBorder ? 1 : 0;
	const int ringDepth = std::clamp(std::min(width, height) / 10, 2, 6);
	std::array<std::vector<int>, 3> ringSamples;
	std::vector<int> ringRgSamples;
	std::vector<int> ringBgSamples;
	for(const QImage & frame : candidateFrames)
	{
		for(int y = inset; y < height - inset; ++y)
		{
			const uchar * row = frame.constScanLine(y);
			for(int x = inset; x < width - inset; ++x)
			{
				if(y >= inset + ringDepth
					&& y < height - inset - ringDepth
					&& x >= inset + ringDepth
					&& x < width - inset - ringDepth)
				{
					continue;
				}
				const int r = row[x * 4 + 0];
				const int g = row[x * 4 + 1];
				const int b = row[x * 4 + 2];
				ringSamples[0].push_back(r);
				ringSamples[1].push_back(g);
				ringSamples[2].push_back(b);
				ringRgSamples.push_back(r - g);
				ringBgSamples.push_back(b - g);
			}
		}
	}
	if(ringSamples[0].empty())
		return base;

	const auto medianAndMad = [](std::vector<int> & samples) -> std::pair<double, double>
	{
		std::sort(samples.begin(), samples.end());
		const int median = samples[samples.size() / 2];
		std::vector<int> deviations;
		deviations.reserve(samples.size());
		for(const int value : samples)
			deviations.push_back(std::abs(value - median));
		std::sort(deviations.begin(), deviations.end());
		return {
			static_cast<double>(median),
			static_cast<double>(deviations[deviations.size() / 2]),
		};
	};

	std::array<double, 3> bgMedian{};
	std::array<double, 3> bgStd{};
	for(int c = 0; c < 3; ++c)
	{
		const auto [median, mad] = medianAndMad(ringSamples[c]);
		bgMedian[c] = median;
		bgStd[c] = std::max(mad * 1.4826, 7.0);
	}
	const auto [rgMedian, rgMad] = medianAndMad(ringRgSamples);
	const auto [bgDiffMedian, bgDiffMad] = medianAndMad(ringBgSamples);
	const double rgTolerance = std::max(rgMad * 3.5, 18.0);
	const double bgDiffTolerance = std::max(bgDiffMad * 3.5, 18.0);
	const double bgChroma = std::max({
		std::abs(bgMedian[0] - bgMedian[1]),
		std::abs(bgMedian[1] - bgMedian[2]),
		std::abs(bgMedian[0] - bgMedian[2]),
	});
	const bool neutralBackground = bgChroma < 14.0;

	QImage clean = base.copy();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> known(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);

	const int minimumAgreement = candidateFrames.size() >= 3 ? 2 : 1;
	for(int y = 0; y < height; ++y)
	{
		uchar * dstRow = clean.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * width + x;
			if(preserveBorder && (y == 0 || y == height - 1 || x == 0 || x == width - 1))
			{
				known[idx] = 1;
				queue.push_back(static_cast<int>(idx));
				continue;
			}

			std::vector<std::array<int, 3>> valid;
			valid.reserve(candidateFrames.size());
			for(const QImage & frame : candidateFrames)
			{
				const uchar * px = frame.constScanLine(y) + x * 4;
				const int r = px[0];
				const int g = px[1];
				const int b = px[2];
				double z2 = 0.0;
				for(int c = 0; c < 3; ++c)
				{
					const double d = (px[c] - bgMedian[c]) / (bgStd[c] * 1.8);
					z2 += d * d;
				}
				const double chroma = std::max({
					std::abs(r - g),
					std::abs(g - b),
					std::abs(r - b),
				});
				const bool hueOk = std::abs((r - g) - rgMedian) <= rgTolerance
					&& std::abs((b - g) - bgDiffMedian) <= bgDiffTolerance;
				if(z2 <= 3.6 && hueOk && (!neutralBackground || chroma <= 16.0))
					valid.push_back({r, g, b});
			}
			if(static_cast<int>(valid.size()) >= minimumAgreement)
			{
				std::vector<std::array<int, 3>> bestCluster;
				for(const auto & anchor : valid)
				{
					std::vector<std::array<int, 3>> cluster;
					for(const auto & candidate : valid)
					{
						const int maxDiff = std::max({
							std::abs(anchor[0] - candidate[0]),
							std::abs(anchor[1] - candidate[1]),
							std::abs(anchor[2] - candidate[2]),
						});
						if(maxDiff <= 12)
							cluster.push_back(candidate);
					}
					if(cluster.size() > bestCluster.size())
						bestCluster = std::move(cluster);
				}
				if(static_cast<int>(bestCluster.size()) >= minimumAgreement)
				{
					for(int c = 0; c < 3; ++c)
					{
						std::vector<int> values;
						values.reserve(bestCluster.size());
						for(const auto & sample : bestCluster)
							values.push_back(sample[c]);
						std::sort(values.begin(), values.end());
						dstRow[x * 4 + c] = static_cast<uchar>(values[values.size() / 2]);
					}
					dstRow[x * 4 + 3] = 255;
					known[idx] = 1;
					queue.push_back(static_cast<int>(idx));
				}
			}
		}
	}

	static const std::array<QPoint, 4> offsets{
		QPoint{-1, 0},
		QPoint{1, 0},
		QPoint{0, -1},
		QPoint{0, 1},
	};
	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int idx = queue[head];
		const int x = idx % width;
		const int y = idx / width;
		for(const QPoint & offset : offsets)
		{
			const int nx = x + offset.x();
			const int ny = y + offset.y();
			if(nx < 0 || ny < 0 || nx >= width || ny >= height)
				continue;
			const size_t nidx = static_cast<size_t>(ny) * width + nx;
			if(known[nidx])
				continue;

			int sum[3]{0, 0, 0};
			int count = 0;
			for(const QPoint & back : offsets)
			{
				const int kx = nx + back.x();
				const int ky = ny + back.y();
				if(kx < 0 || ky < 0 || kx >= width || ky >= height)
					continue;
				if(!known[static_cast<size_t>(ky) * width + kx])
					continue;
				const uchar * px = clean.constScanLine(ky) + kx * 4;
				for(int c = 0; c < 3; ++c)
					sum[c] += px[c];
				++count;
			}
			if(count == 0)
				continue;

			uchar * dst = clean.scanLine(ny) + nx * 4;
			for(int c = 0; c < 3; ++c)
				dst[c] = static_cast<uchar>(sum[c] / count);
			dst[3] = 255;
			known[nidx] = 1;
			queue.push_back(static_cast<int>(nidx));
		}
	}
	return clean;
}

bool processMaskedForeground(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "background");
	const QSize guideSize(
		static_cast<int>(guide.image.width),
		static_cast<int>(guide.image.height)
	);
	if(guideSize.isEmpty())
	{
		error = "Masked foreground mapping requires a valid target canvas.";
		return false;
	}

	std::vector<std::pair<const HighResMvp::MappingLayer *, const HighResMvp::MappingLayer *>> fgPairs;
	fgPairs.emplace_back(
		&requireLayer(layers, "foreground"),
		&requireLayer(layers, "mask")
	);
	for(size_t index = 1; ; ++index)
	{
		const HighResMvp::MappingLayer * extraFg =
			findLayer(layers, "foreground" + std::to_string(index));
		if(extraFg == nullptr)
			break;
		const HighResMvp::MappingLayer * extraMask =
			findLayer(layers, "mask" + std::to_string(index));
		if(extraMask == nullptr)
		{
			error = "Missing mask layer for foreground" + std::to_string(index) + ".";
			return false;
		}
		fgPairs.emplace_back(extraFg, extraMask);
	}

	const QJsonObject meta = metadata(mapping.metadataJson);
	const QString backgroundMode = meta.value(QStringLiteral("backgroundMode"))
		.toString(QStringLiteral("transparent"))
		.trimmed()
		.toLower();

	const QSize canvasSize(guideSize.width() * 4, guideSize.height() * 4);
	QImage canvas(canvasSize, QImage::Format_RGBA8888);
	if(backgroundMode == QStringLiteral("target"))
	{
		HighResMvp::MappingAnimationPtr backgroundAnimation;
		std::string animError;
		if(context.loadAnimation)
			context.loadAnimation("background", backgroundAnimation, animError);
		const QImage cleanBg = reconstructCleanBackground(
			toQImage(guide.image),
			backgroundAnimation.get()
		);
		if(!upscaleImage(cleanBg, context, canvas, error))
			return false;
	}
	else
	{
		canvas.fill(Qt::transparent);
	}

	const QJsonArray placements = meta.value(QStringLiteral("placements")).toArray();
	QPainter painter(&canvas);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	painter.setCompositionMode(QPainter::CompositionMode_SourceOver);

	for(size_t index = 0; index < fgPairs.size(); ++index)
	{
		HighResMvp::DecodedImage upscaledFg;
		if(!upscaleX4(fgPairs[index].first->image, context, upscaledFg, error))
			return false;
		const QImage cut = extractMaskedForeground(
			toQImage(upscaledFg),
			toQImage(fgPairs[index].second->image)
		);
		if(cut.isNull())
		{
			error = "Foreground mask produced an empty cutout.";
			return false;
		}

		QRect destRect(0, 0, canvasSize.width(), canvasSize.height());
		if(static_cast<int>(index) < placements.size())
		{
			const QJsonObject box = placements.at(static_cast<int>(index)).toObject();
			const int bx = static_cast<int>(std::lround(box.value(QStringLiteral("x")).toDouble() * 4.0));
			const int by = static_cast<int>(std::lround(box.value(QStringLiteral("y")).toDouble() * 4.0));
			const int bw = static_cast<int>(std::lround(box.value(QStringLiteral("width")).toDouble() * 4.0));
			const int bh = static_cast<int>(std::lround(box.value(QStringLiteral("height")).toDouble() * 4.0));
			if(bw > 0 && bh > 0)
				destRect = QRect(bx, by, bw, bh);
		}

		const double fitScale = std::min(
			static_cast<double>(destRect.width()) / cut.width(),
			static_cast<double>(destRect.height()) / cut.height()
		);
		const int drawW = std::max(1, static_cast<int>(std::lround(cut.width() * fitScale)));
		const int drawH = std::max(1, static_cast<int>(std::lround(cut.height() * fitScale)));
		const QImage scaledCut = cut.scaled(
			drawW,
			drawH,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		const int drawX = destRect.x() + (destRect.width() - drawW) / 2;
		const int drawY = destRect.y() + (destRect.height() - drawH) / 2;
		painter.drawImage(drawX, drawY, scaledCut);
	}
	painter.end();

	return finalizeAtScale(canvas, guideSize, context, output, error);
}

bool processForeground(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(findLayer(layers, "mask") != nullptr)
		return processMaskedForeground(mapping, layers, context, output, error);

	const HighResMvp::MappingLayer & source = requireLayer(layers, "foreground");
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "background");
	HighResMvp::DecodedImage upscaled;
	if(!upscaleX4(source.image, context, upscaled, error))
		return false;
	const QImage composed = HighResForegroundComposer::compose(
		toQImage(upscaled),
		toQImage(guide.image),
		foregroundRule(mapping),
		mapping.target.frameIndex.value_or(0),
		4
	);
	QImage fallback;
	if(composed.isNull())
	{
		HighResMvp::DecodedImage upscaledGuide;
		if(!upscaleX4(guide.image, context, upscaledGuide, error))
			return false;
		fallback = toQImage(upscaledGuide);
	}
	return finalizeAtScale(
		composed.isNull() ? fallback : composed,
		QSize(
			static_cast<int>(guide.image.width),
			static_cast<int>(guide.image.height)
		),
		context,
		output,
		error
	);
}

bool processCreatureSmall(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & source = requireLayer(layers, "source");
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "guide");
	const QImage sourceImage = toQImage(source.image);
	const QImage guideImage = toQImage(guide.image);
	if(mapping.target.frameIndex.value_or(0) <= 1)
	{
		QImage selected;
		if(!upscaleImage(guideImage, context, selected, error))
			return false;
		const QImage alphaMask = alphaChannelImage(guideImage);
		if(alphaMask.isNull() || !capAlphaMask(selected, alphaMask))
		{
			error = "Failed to restore the creature-small placeholder frame alpha mask.";
			return false;
		}
		if(!finalizeAtScale(
			selected,
			guideImage.size(),
			context,
			output,
			error
		))
		{
			return false;
		}
		QImage finalImage = toQImage(output);
		if(finalImage.isNull() || !capAlphaMask(finalImage, alphaMask))
		{
			error = "Failed to restore the creature-small placeholder frame output alpha mask.";
			return false;
		}
		return fromQImage(finalImage, output, error);
	}

	const QJsonObject data = metadata(context.metadataJson);
	const size_t targetFrame = mapping.target.frameIndex.value_or(0);
	const size_t maskFrame = static_cast<size_t>(
		data.value(QStringLiteral("sourceFrame")).toInt(
			static_cast<int>(targetFrame)
		)
	);
	QImage highResolutionSource;
	if(!upscaleImage(sourceImage, context, highResolutionSource, error))
		return false;
	const QImage precomputedMask = precomputedCreatureMask(
		maskFrame
	);
	if(!precomputedMask.isNull())
	{
		QImage selected = highResolutionSource;
		const QImage scaledMask = precomputedMask.scaled(
			selected.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		if(
			scaledMask.isNull()
			|| !setAlphaMask(selected, scaledMask)
			|| !finalizeAtScale(
				selected,
				guideImage.size(),
				context,
				output,
				error
			)
		)
		{
			if(error.empty())
				error = "Failed to apply the precomputed creature mask.";
			return false;
		}
		return true;
	}
	const QImage highResolutionGuideMask = InterfaceKeying::buildGuideAlphaMask(
		highResolutionSource,
		guideImage
	);

	const auto cutout = InterfaceKeying::buildGuideCutout(
		highResolutionSource,
		guideImage
	);
	QImage selected;
	QImage guideDetailMask;
	bool backgroundCutoutApplied = false;
	bool highResolutionMaskApplied = false;
	if(cutout)
	{
		guideDetailMask = cutout->guideDetailMask;
		const QImage validationMask = cutout->mask.scaled(
			sourceImage.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		const int deviation = InterfaceKeying::opaqueBoundaryDeviation(
			validationMask,
			guideImage
		);
		const int maximumDeviation = std::max(
			4,
			std::min(sourceImage.width(), sourceImage.height()) / 3
		);
		if(deviation <= maximumDeviation)
		{
			backgroundCutoutApplied = true;
			selected = cutout->alignedSource;
			const QImage mask = cutout->mask.convertToFormat(
				QImage::Format_RGBA8888
			);
			selected = selected.convertToFormat(QImage::Format_RGBA8888);
			for(int y = 0; y < selected.height(); ++y)
			{
				uchar * row = selected.scanLine(y);
				const uchar * maskRow = mask.constScanLine(y);
				for(int x = 0; x < selected.width(); ++x)
					row[x * 4 + 3] = maskRow[x * 4 + 3];
			}
			if(
				!highResolutionGuideMask.isNull()
				&& !mergeAlphaMask(selected, highResolutionGuideMask)
			)
			{
				error = "Failed to merge the guide silhouette into the cutout.";
				return false;
			}
			const QImage simplifiedMask =
				InterfaceKeying::simplifyMainSilhouetteMask(selected, selected);
			if(simplifiedMask.isNull() || !setAlphaMask(selected, simplifiedMask))
			{
				error = "Failed to simplify the high-resolution cutout silhouette.";
				return false;
			}
		}
	}
	if(selected.isNull())
	{
		const QImage highResolutionMask = cutout ? cutout->mask : QImage();
		if(!highResolutionMask.isNull())
		{
			selected = highResolutionSource;
			QImage mask = highResolutionMask;
			if(
				!highResolutionGuideMask.isNull()
				&& !mergeAlphaMask(mask, highResolutionGuideMask)
			)
			{
				error = "Failed to merge the guide silhouette into the foreground mask.";
				return false;
			}
			mask = InterfaceKeying::simplifyMainSilhouetteMask(mask, selected);
			if(mask.isNull() || !setAlphaMask(selected, mask))
			{
				error = "Failed to apply the high-resolution foreground mask.";
				return false;
			}
			highResolutionMaskApplied = true;
		}
		else if(!upscaleImage(guideImage, context, selected, error))
			return false;
	}

	const QImage alphaMask = alphaChannelImage(guideImage);
	if(alphaMask.isNull())
	{
		error = "Failed to restore the creature-small alpha mask.";
		return false;
	}
	if(
		!backgroundCutoutApplied
		&& !highResolutionMaskApplied
		&& !capAlphaMask(selected, alphaMask)
	)
	{
		error = "Failed to restore the creature-small alpha mask.";
		return false;
	}
	const bool finalized = finalizeAtScale(
		selected,
		guideImage.size(),
		context,
		output,
		error
	);
	if(!finalized)
		return false;
	QImage finalImage = toQImage(output);
	if(
		finalImage.isNull()
		|| (
			!backgroundCutoutApplied
			&& !highResolutionMaskApplied
			&& !capAlphaMask(finalImage, alphaMask)
		)
	)
	{
		error = "Failed to restore the creature-small output alpha mask.";
		return false;
	}
	if(
		!guideDetailMask.isNull()
		&& !compositeGuideDetails(finalImage, guideImage, guideDetailMask)
	)
	{
		error = "Failed to restore creature-small guide details.";
		return false;
	}
	return fromQImage(finalImage, output, error);
}

std::vector<QImage> orderedFrames(
	const HighResMvp::SpecializedAnimation & animation
)
{
	std::vector<QImage> frames;
	for(const auto & [frame, layer] : animation)
	{
		(void)frame;
		frames.push_back(toQImage(layer.image));
	}
	return frames;
}

bool processSpellInt(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & source = requireLayer(layers, "source");
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "guide");
	HighResMvp::MappingAnimationPtr sourceAnimation;
	HighResMvp::MappingAnimationPtr guideAnimation;
	if(!context.loadAnimation
		|| !context.loadAnimation("source", sourceAnimation, error)
		|| !context.loadAnimation("guide", guideAnimation, error)
		|| !sourceAnimation
		|| !guideAnimation)
		return false;
	const std::vector<QImage> sourceFrames = orderedFrames(*sourceAnimation);
	const std::vector<QImage> guideFrames = orderedFrames(*guideAnimation);
	if(sourceFrames.empty() || guideFrames.empty())
	{
		error = "SpellInt mapping requires source and guide animation frames.";
		return false;
	}
	const QImage sourceBackground =
		HighResSpellIntComposer::buildBackgroundTemplate(sourceFrames);
	const QImage targetBackground =
		HighResSpellIntComposer::buildBackgroundTemplate(guideFrames);
	const size_t targetFrame = mapping.target.frameIndex.value_or(0);
	const std::optional<size_t> sourceFrame =
		HighResSpellIntComposer::sourceFrameForTarget(
			targetFrame,
			sourceFrames.size()
		);
	if(!sourceFrame)
	{
		const QImage fallback = targetBackground.scaled(
			targetBackground.size() * 4,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		return finalizeAtScale(
			fallback,
			toQImage(guide.image).size(),
			context,
			output,
			error
		);
	}

	const QImage preparedSource =
		HighResSpellIntComposer::prepareSourceForUpscaling(
			sourceFrames[*sourceFrame],
			sourceBackground
		);
	HighResMvp::DecodedImage prepared;
	HighResMvp::DecodedImage upscaled;
	if(!fromQImage(preparedSource, prepared, error)
		|| !upscaleX4(prepared, context, upscaled, error))
		return false;
	const QImage composed = HighResSpellIntComposer::composeAtScale(
		toQImage(upscaled),
		sourceFrames[*sourceFrame],
		toQImage(guide.image),
		sourceBackground,
		targetBackground,
		4
	);
	QImage selected = composed;
	if(composed.isNull())
	{
		const QImage guideImage = toQImage(guide.image);
		selected = guideImage.scaled(
			guideImage.size() * 4,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	return finalizeAtScale(
		selected,
		toQImage(guide.image).size(),
		context,
		output,
		error
	);
}

bool processFlagPort(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "guide");
	const QJsonObject meta = metadata(mapping.metadataJson);
	const HighResFlagPortComposer::Options options =
		HighResFlagPortComposer::parseOptions(
			meta.value(QStringLiteral("flagport")).toObject()
		);

	const auto sourceDefinition = std::find_if(
		mapping.sources.begin(),
		mapping.sources.end(),
		[](const HighResMvp::ManifestMappingSource & source)
		{
			return source.role == "source";
		}
	);
	QImage sourceImage;
	std::vector<unsigned char> paletteIndices;
	HighResMvp::MappingAnimationPtr sourceAnimation;
	std::string animError;
	if(context.loadAnimation
		&& context.loadAnimation("source", sourceAnimation, animError)
		&& sourceAnimation)
	{
		HighResMvp::SpecializedFrame sourceFrame{0, 0};
		if(sourceDefinition != mapping.sources.end()
			&& sourceDefinition->groupIndex
			&& sourceDefinition->frameIndex)
			sourceFrame = {*sourceDefinition->groupIndex, *sourceDefinition->frameIndex};
		const auto source = sourceAnimation->find(sourceFrame);
		if(source == sourceAnimation->end())
		{
			error = "FlagPort source frame is unavailable.";
			return false;
		}
		sourceImage = toQImage(source->second.image);
		if(source->second.paletteIndices.size()
			== static_cast<size_t>(source->second.image.width)
				* source->second.image.height)
		{
			paletteIndices = source->second.paletteIndices;
		}
	}
	else
	{
		const auto sourceLayerIt = std::find_if(
			layers.begin(),
			layers.end(),
			[](const HighResMvp::MappingLayer & layer)
			{
				return layer.role == "source";
			}
		);
		if(sourceLayerIt != layers.end())
		{
			sourceImage = toQImage(sourceLayerIt->image);
		}
		else
		{
			error = animError.empty()
				? "FlagPort source frame is unavailable."
				: animError;
			return false;
		}
	}
	if(sourceImage.isNull())
	{
		error = "FlagPort source image is unavailable.";
		return false;
	}
	const QImage guideImage = toQImage(guide.image);
	const QImage removalMask = options.removeFlag
		? HighResFlagPortMaskBuilder::build(
			sourceImage,
			paletteIndices,
			sourceImage.width(),
			sourceImage.height(),
			0,
			0,
			static_cast<int>(mapping.target.frameIndex.value_or(0))
		)
		: QImage();
	const auto composition = HighResFlagPortComposer::composeForUpscaling(
		sourceImage,
		guideImage,
		removalMask,
		options
	);
	HighResMvp::DecodedImage upscaledSource;
	if(composition.image.isNull())
	{
		if(!upscaleX4(guide.image, context, upscaledSource, error))
			return false;
	}
	else
	{
		HighResMvp::DecodedImage native;
		if(!fromQImage(composition.image, native, error)
			|| !upscaleX4(native, context, upscaledSource, error))
			return false;
	}
	HighResMvp::bleedTransparentColors(upscaledSource);
	const QImage x4 = resizeCentered(
		toQImage(upscaledSource),
		guideImage.size() * 4
	);
	HighResMvp::DecodedImage x4Decoded;
	if(!fromQImage(x4, x4Decoded, error))
		return false;
	if(options.restoreAlpha
		&& !restoreUpscaledAlpha(guide.image, x4Decoded, error))
		return false;
	return finalizeAtScale(
		toQImage(x4Decoded),
		guideImage.size(),
		context,
		output,
		error
	);
}

bool processHeroInfo(
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const auto scaledLayer = [
		&context,
		&error
	](const HighResMvp::MappingLayer & layer, QImage & result)
	{
		HighResMvp::DecodedImage upscaled;
		if(!upscaleX4(layer.image, context, upscaled, error))
			return false;
		const QSize size(
			static_cast<int>(layer.image.width) * context.outputScale,
			static_cast<int>(layer.image.height) * context.outputScale
		);
		result = resizeCentered(toQImage(upscaled), size);
		return !result.isNull();
	};

	QImage target;
	if(!scaledLayer(requireLayer(layers, "base"), target))
		return false;
	std::vector<QImage> sourceFrames;
	for(const std::string & role : {"ps0", "ps1", "ps2", "ps3", "ps4", "ps5"})
	{
		QImage frame;
		if(!scaledLayer(requireLayer(layers, role), frame))
			return false;
		sourceFrames.push_back(std::move(frame));
	}
	QImage result;
	if(!HeroInfoSkillIcons::replaceIconsAtScale(
		target,
		sourceFrames,
		context.outputScale,
		result
	))
	{
		return finalizeAtScale(
			target,
			QSize(
				static_cast<int>(requireLayer(layers, "base").image.width),
				static_cast<int>(requireLayer(layers, "base").image.height)
			),
			context,
			output,
			error
		);
	}
	return finalizeAtScale(
		result,
		QSize(
			static_cast<int>(requireLayer(layers, "base").image.width),
			static_cast<int>(requireLayer(layers, "base").image.height)
		),
		context,
		output,
		error
	);
}

bool processMenuKeying(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & source = requireLayer(layers, "base");
	const HighResMvp::MappingLayer & background = requireLayer(layers, "background");
	const auto * operation = findOperation(mapping, "menu-keying");
	if(operation == nullptr)
	{
		error = "Menu keying requires a menu-keying operation.";
		return false;
	}
	const QImage sourceImage = toQImage(source.image);
	const QImage backgroundImage = toQImage(background.image);
	int left = operation->x;
	int top = operation->y;
	if(operation->horizontal)
		left -= sourceImage.width() / 2;
	if(operation->vertical)
		top -= sourceImage.height() / 2;
	const QRect crop(QPoint(left, top), sourceImage.size());
	QImage keyed = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	QImage alphaMask = alphaChannelImage(sourceImage);
	QImage contentMask;
	if(QRect(QPoint(), backgroundImage.size()).contains(crop))
	{
		const QImage backgroundCrop =
			backgroundImage.copy(crop).convertToFormat(QImage::Format_RGBA8888);
		contentMask = buildMenuContentMask(
			sourceImage,
			backgroundCrop
		);
	}
	HighResMvp::DecodedImage upscaled;
	bool reusedSource = false;
	if(context.loadGeneratedSource)
	{
		std::string ignoredError;
		int loadedScale = 0;
		HighResMvp::DecodedImage loaded;
		if(context.loadGeneratedSource(
			source.role,
			loadedScale,
			loaded,
			ignoredError
		)
			&& loadedScale > 0
			&& loaded.width
				== source.image.width * static_cast<uint32_t>(loadedScale)
			&& loaded.height
				== source.image.height * static_cast<uint32_t>(loadedScale)
			&& loaded.pixels.size()
				== static_cast<size_t>(loaded.width) * loaded.height * 4)
		{
			upscaled = std::move(loaded);
			reusedSource = true;
		}
	}
	if(!reusedSource)
	{
		HighResMvp::DecodedImage native;
		if(!fromQImage(keyed, native, error)
			|| !upscaleX4(native, context, upscaled, error))
			return false;
	}

	const QSize outputSize(
		sourceImage.width() * context.outputScale,
		sourceImage.height() * context.outputScale
	);
	const QImage prepared = reusedSource
		? toQImage(upscaled).convertToFormat(QImage::Format_RGBA8888)
		: ImageDenoiser::denoise(
			toQImage(upscaled).convertToFormat(QImage::Format_RGBA8888)
		);
	QImage resized = resizeCentered(prepared, outputSize);
	if(!contentMask.isNull())
	{
		QImage highResolutionBackground;
		bool reusedBackground = false;
		if(context.loadGeneratedSource)
		{
			std::string ignoredError;
			int loadedScale = 0;
			HighResMvp::DecodedImage loadedBg;
			if(context.loadGeneratedSource(
				background.role,
				loadedScale,
				loadedBg,
				ignoredError
			)
				&& loadedScale > 0
				&& loadedBg.width
					== background.image.width * static_cast<uint32_t>(loadedScale)
				&& loadedBg.height
					== background.image.height * static_cast<uint32_t>(loadedScale)
				&& loadedBg.pixels.size()
					== static_cast<size_t>(loadedBg.width) * loadedBg.height * 4)
			{
				const QSize targetBgSize(
					backgroundImage.width() * context.outputScale,
					backgroundImage.height() * context.outputScale
				);
				highResolutionBackground = resizeCentered(
					toQImage(loadedBg).convertToFormat(QImage::Format_RGBA8888),
					targetBgSize
				);
				reusedBackground = true;
			}
		}
		if(!reusedBackground)
		{
			HighResMvp::DecodedImage nativeBackground;
			HighResMvp::DecodedImage upscaledBackground;
			HighResMvp::DecodedImage finalizedBackground;
			if(!fromQImage(backgroundImage, nativeBackground, error)
				|| !upscaleX4(
					nativeBackground,
					context,
					upscaledBackground,
					error
				)
				|| !finalizeAtScale(
					toQImage(upscaledBackground),
					backgroundImage.size(),
					context,
					finalizedBackground,
					error
				))
				return false;
			highResolutionBackground = toQImage(finalizedBackground);
		}
		const QRect outputCrop(
			QPoint(left * context.outputScale, top * context.outputScale),
			outputSize
		);
		if(highResolutionBackground.rect().contains(outputCrop))
		{
			const QImage outputBackgroundCrop = highResolutionBackground.copy(
				outputCrop
			).convertToFormat(QImage::Format_RGBA8888);
			const QImage outputContentMask = contentMask.scaled(
				outputSize,
				Qt::IgnoreAspectRatio,
				Qt::FastTransformation
			).convertToFormat(QImage::Format_Grayscale8);
			replaceBackgroundLikePixels(
				resized,
				outputBackgroundCrop,
				outputContentMask
			);
		}
	}
	const QImage baseAlpha = alphaMask.scaled(
		outputSize,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_Grayscale8);
	const QImage outputAlpha = featherAlphaChannel(baseAlpha);
	bleedEdgeColorsFromOpaque(resized, baseAlpha, outputAlpha);
	applyAlphaChannel(resized, outputAlpha);
	return fromQImage(resized, output, error);
}

bool processCropUpscaled(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	const HighResMvp::MappingLayer & source = requireLayer(layers, "base");
	const auto * operation = findOperation(mapping, "crop-upscaled");
	if(operation == nullptr || operation->width <= 0 || operation->height <= 0)
	{
		error = "Crop-after-upscale requires crop coordinates.";
		return false;
	}
	const QSize targetSize = mapping.target.canvas
		? QSize(
			static_cast<int>(mapping.target.canvas->width),
			static_cast<int>(mapping.target.canvas->height)
		)
		: QSize(operation->width, operation->height);
	QJsonObject data = metadata(context.metadataJson);
	if(data.isEmpty())
		data = metadata(mapping.metadataJson);
	const bool flipX = data.value(QStringLiteral("flipX")).toBool(false);

	int sourceScale = 4;
	HighResMvp::DecodedImage upscaled;
	bool reusedGeneratedSource = false;
	if(context.loadGeneratedSource)
	{
		std::string ignoredError;
		int loadedScale = 0;
		HighResMvp::DecodedImage loaded;
		if(context.loadGeneratedSource(
			source.role,
			loadedScale,
			loaded,
			ignoredError
		)
			&& loadedScale > 0
			&& loaded.width
				== source.image.width * static_cast<uint32_t>(loadedScale)
			&& loaded.height
				== source.image.height * static_cast<uint32_t>(loadedScale)
			&& loaded.pixels.size()
				== static_cast<size_t>(loaded.width) * loaded.height * 4)
		{
			sourceScale = loadedScale;
			upscaled = std::move(loaded);
			reusedGeneratedSource = true;
		}
	}
	if(!reusedGeneratedSource
		&& !upscaleX4(source.image, context, upscaled, error))
	{
		return false;
	}
	const QImage highRes = toQImage(upscaled);
	const QRect crop(
		operation->x * sourceScale,
		operation->y * sourceScale,
		operation->width * sourceScale,
		operation->height * sourceScale
	);
	if(!highRes.rect().contains(crop))
	{
		error = "Crop-after-upscale rectangle is outside the image.";
		return false;
	}
	QImage cropped = highRes.copy(crop);
	if(flipX)
		cropped = cropped.mirrored(true, false);
	if(reusedGeneratedSource)
	{
		if(targetSize.isEmpty() || context.outputScale <= 0)
		{
			error = "Invalid specialized mapping output geometry.";
			return false;
		}
		const QSize outputSize(
			targetSize.width() * context.outputScale,
			targetSize.height() * context.outputScale
		);
		return fromQImage(resizeCentered(cropped, outputSize), output, error);
	}
	return finalizeAtScale(
		cropped,
		targetSize,
		context,
		output,
		error
	);
}

bool processUnSpecialty(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(!mapping.target.canvas)
	{
		error = "Specialty mappings require a target canvas.";
		return false;
	}
	const HighResMvp::MappingLayer & background =
		requireLayer(layers, "background");
	const HighResMvp::MappingLayer & foreground =
		requireLayer(layers, "foreground");

	QJsonObject data = metadata(context.metadataJson);
	if(data.isEmpty())
		data = metadata(mapping.metadataJson);
	const bool flipX = data.value(QStringLiteral("flipX")).toBool(false);

	QImage composed;
	const QJsonValue cropValue = data.value(QStringLiteral("crop"));
	const auto isInteger = [](const QJsonValue & field)
	{
		return field.isDouble()
			&& field.toDouble() == static_cast<double>(field.toInt());
	};
	if(cropValue.isObject())
	{
		const QJsonObject cropObject = cropValue.toObject();
		const QJsonValue xValue = cropObject.value(QStringLiteral("x"));
		const QJsonValue yValue = cropObject.value(QStringLiteral("y"));
		const QJsonValue widthValue = cropObject.value(QStringLiteral("width"));
		const QJsonValue heightValue = cropObject.value(QStringLiteral("height"));
		if(isInteger(xValue)
			&& isInteger(yValue)
			&& isInteger(widthValue)
			&& isInteger(heightValue)
			&& widthValue.toInt() > 0
			&& heightValue.toInt() > 0)
		{
			const QImage backgroundRgba =
				toQImage(background.image).convertToFormat(QImage::Format_RGBA8888);
			const QImage foregroundRgba =
				toQImage(foreground.image).convertToFormat(QImage::Format_RGBA8888);
			if(!backgroundRgba.isNull() && !foregroundRgba.isNull())
			{
				const int side = std::min(backgroundRgba.width(), backgroundRgba.height());
				composed = backgroundRgba.copy(
					(backgroundRgba.width() - side) / 2,
					(backgroundRgba.height() - side) / 2,
					side,
					side
				);
				const int cropX = xValue.toInt();
				const int cropY = yValue.toInt();
				const int cropW = widthValue.toInt();
				const int cropH = heightValue.toInt();
				QImage cropped(cropW, cropH, QImage::Format_RGBA8888);
				cropped.fill(Qt::transparent);
				const QRect clipped =
					QRect(cropX, cropY, cropW, cropH).intersected(foregroundRgba.rect());
				if(!clipped.isEmpty())
				{
					QPainter cropPainter(&cropped);
					cropPainter.drawImage(
						clipped.topLeft() - QPoint(cropX, cropY),
						foregroundRgba.copy(clipped)
					);
				}
				if(flipX)
					cropped = cropped.mirrored(true, false);
				const QImage scaled = cropped.scaled(
					composed.size(),
					Qt::KeepAspectRatio,
					Qt::SmoothTransformation
				);
				QPainter painter(&composed);
				painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
				painter.drawImage(
					QPoint(
						(composed.width() - scaled.width()) / 2,
						(composed.height() - scaled.height()) / 2
					),
					scaled
				);
			}
		}
	}
	if(composed.isNull())
	{
		QImage foregroundImage = toQImage(foreground.image);
		if(flipX)
			foregroundImage = foregroundImage.mirrored(true, false);
		composed = HighResUnSpecialtyComposer::compose(
			toQImage(background.image),
			foregroundImage
		);
	}
	if(composed.isNull())
	{
		error = "Could not compose the specialty icon.";
		return false;
	}
	HighResMvp::DecodedImage native;
	HighResMvp::DecodedImage upscaled;
	if(!fromQImage(composed, native, error)
		|| !upscaleX4(native, context, upscaled, error))
		return false;
	return finalizeAtScale(
		toQImage(upscaled),
		QSize(
			static_cast<int>(mapping.target.canvas->width),
			static_cast<int>(mapping.target.canvas->height)
		),
		context,
		output,
		error
	);
}

struct PixelRect
{
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;

	bool empty() const
	{
		return width <= 0 || height <= 0;
	}
};

PixelRect uniteRects(const PixelRect & lhs, const PixelRect & rhs)
{
	if(lhs.empty())
		return rhs;
	if(rhs.empty())
		return lhs;
	const int left = std::min(lhs.x, rhs.x);
	const int top = std::min(lhs.y, rhs.y);
	const int right = std::max(lhs.x + lhs.width, rhs.x + rhs.width);
	const int bottom = std::max(lhs.y + lhs.height, rhs.y + rhs.height);
	return {left, top, right - left, bottom - top};
}

PixelRect alphaBounds(const HighResMvp::DecodedImage & image, int threshold)
{
	if(image.width == 0 || image.height == 0
		|| image.pixels.size()
			!= static_cast<size_t>(image.width) * image.height * 4)
		return {};

	int left = static_cast<int>(image.width);
	int top = static_cast<int>(image.height);
	int right = -1;
	int bottom = -1;
	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const size_t offset =
				(static_cast<size_t>(y) * image.width + x) * 4;
			if(image.pixels[offset + 3] <= threshold)
				continue;
			left = std::min(left, static_cast<int>(x));
			top = std::min(top, static_cast<int>(y));
			right = std::max(right, static_cast<int>(x));
			bottom = std::max(bottom, static_cast<int>(y));
		}
	}
	if(right < left || bottom < top)
		return {};
	return {left, top, right - left + 1, bottom - top + 1};
}

PixelRect creatureBodyBounds(const HighResMvp::DecodedImage & image)
{
	// H3 DEF sprites encode shadows with alpha 64/128 and creature pixels with alpha 255.
	int threshold = 200;
	PixelRect bounds = alphaBounds(image, threshold);
	if(bounds.empty())
	{
		threshold = 16;
		bounds = alphaBounds(image, threshold);
	}
	if(bounds.empty())
	{
		threshold = 0;
		bounds = alphaBounds(image, threshold);
	}
	if(bounds.empty())
		return {};

	struct Component
	{
		size_t area = 0;
		PixelRect rect;
	};
	std::vector<uint8_t> visited(
		static_cast<size_t>(bounds.width) * bounds.height,
		0
	);
	std::vector<Component> components;
	size_t largestArea = 0;
	PixelRect largestRect;
	std::vector<size_t> pending;
	for(int y = 0; y < bounds.height; ++y)
	{
		for(int x = 0; x < bounds.width; ++x)
		{
			const size_t start = static_cast<size_t>(y) * bounds.width + x;
			if(visited[start] != 0)
				continue;
			const size_t imageOffset =
				(static_cast<size_t>(bounds.y + y) * image.width
					+ static_cast<size_t>(bounds.x + x)) * 4;
			if(image.pixels[imageOffset + 3] <= threshold)
				continue;

			size_t area = 0;
			int minX = bounds.x + x;
			int minY = bounds.y + y;
			int maxX = minX;
			int maxY = minY;
			pending.clear();
			pending.push_back(start);
			visited[start] = 1;
			while(!pending.empty())
			{
				const size_t pos = pending.back();
				pending.pop_back();
				const int px = static_cast<int>(pos % bounds.width);
				const int py = static_cast<int>(pos / bounds.width);
				const int ix = bounds.x + px;
				const int iy = bounds.y + py;
				minX = std::min(minX, ix);
				minY = std::min(minY, iy);
				maxX = std::max(maxX, ix);
				maxY = std::max(maxY, iy);
				++area;

				for(int dy = -1; dy <= 1; ++dy)
				{
					for(int dx = -1; dx <= 1; ++dx)
					{
						if(dx == 0 && dy == 0)
							continue;
						const int nx = px + dx;
						const int ny = py + dy;
						if(nx < 0 || nx >= bounds.width
							|| ny < 0 || ny >= bounds.height)
							continue;
						const size_t next =
							static_cast<size_t>(ny) * bounds.width + nx;
						if(visited[next] != 0)
							continue;
						const size_t nextOffset =
							(static_cast<size_t>(bounds.y + ny) * image.width
								+ static_cast<size_t>(bounds.x + nx)) * 4;
						if(image.pixels[nextOffset + 3] <= threshold)
							continue;
						visited[next] = 1;
						pending.push_back(next);
					}
				}
			}

			const PixelRect rect{
				minX,
				minY,
				maxX - minX + 1,
				maxY - minY + 1,
			};
			components.push_back({area, rect});
			if(area > largestArea)
			{
				largestArea = area;
				largestRect = rect;
			}
		}
	}

	const size_t minimumArea = std::max<size_t>(4, largestArea / 20);
	PixelRect combined;
	for(const Component & component : components)
	{
		if(component.area >= minimumArea)
			combined = uniteRects(combined, component.rect);
	}
	return combined.empty() ? largestRect : combined;
}

bool cropDecodedImage(
	const HighResMvp::DecodedImage & source,
	int x,
	int y,
	uint32_t width,
	uint32_t height,
	HighResMvp::DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size()
			!= static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot crop an invalid image.";
		return false;
	}
	if(width == 0 || height == 0
		|| x < 0 || y < 0
		|| static_cast<uint64_t>(x) + width > source.width
		|| static_cast<uint64_t>(y) + height > source.height)
	{
		error = "Crop rectangle is outside the source image.";
		return false;
	}
	target.width = width;
	target.height = height;
	target.quantizationBits = source.quantizationBits;
	target.pixels.resize(static_cast<size_t>(width) * height * 4);
	for(uint32_t row = 0; row < height; ++row)
	{
		const size_t sourceOffset =
			(static_cast<size_t>(y + row) * source.width + x) * 4;
		const size_t targetOffset = static_cast<size_t>(row) * width * 4;
		std::copy_n(
			source.pixels.begin() + sourceOffset,
			static_cast<size_t>(width) * 4,
			target.pixels.begin() + targetOffset
		);
	}
	return true;
}

bool orientAdventureSource(
	const HighResMvp::DecodedImage & source,
	bool flipX,
	HighResMvp::DecodedImage & oriented,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size()
			!= static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot orient an invalid adventure source image.";
		return false;
	}
	if(!flipX)
	{
		oriented = source;
		return true;
	}
	oriented.width = source.width;
	oriented.height = source.height;
	oriented.quantizationBits = source.quantizationBits;
	oriented.pixels.resize(source.pixels.size());
	for(uint32_t y = 0; y < source.height; ++y)
	{
		for(uint32_t x = 0; x < source.width; ++x)
		{
			const size_t srcOffset =
				(static_cast<size_t>(y) * source.width + x) * 4;
			const size_t dstOffset =
				(static_cast<size_t>(y) * source.width
					+ (source.width - 1 - x)) * 4;
			std::copy_n(
				source.pixels.begin() + srcOffset,
				4,
				oriented.pixels.begin() + dstOffset
			);
		}
	}
	return true;
}

void renderPlacedArea(
	const HighResMvp::DecodedImage & source,
	double destLeft,
	double destTop,
	double sourcePixelsPerOutputPixel,
	uint32_t outputWidth,
	uint32_t outputHeight,
	HighResMvp::DecodedImage & output
)
{
	output.width = outputWidth;
	output.height = outputHeight;
	output.quantizationBits = 8;
	output.pixels.assign(
		static_cast<size_t>(outputWidth) * outputHeight * 4,
		0
	);

	const double destRight =
		destLeft + static_cast<double>(source.width) / sourcePixelsPerOutputPixel;
	const double destBottom =
		destTop + static_cast<double>(source.height) / sourcePixelsPerOutputPixel;
	const int firstY = std::clamp(
		static_cast<int>(std::floor(destTop)),
		0,
		static_cast<int>(outputHeight)
	);
	const int lastY = std::clamp(
		static_cast<int>(std::ceil(destBottom)),
		0,
		static_cast<int>(outputHeight)
	);
	const int firstX = std::clamp(
		static_cast<int>(std::floor(destLeft)),
		0,
		static_cast<int>(outputWidth)
	);
	const int lastX = std::clamp(
		static_cast<int>(std::ceil(destRight)),
		0,
		static_cast<int>(outputWidth)
	);
	const double totalArea =
		sourcePixelsPerOutputPixel * sourcePixelsPerOutputPixel;
	if(firstX >= lastX || firstY >= lastY || totalArea <= 0.0)
		return;

	for(int oy = firstY; oy < lastY; ++oy)
	{
		const double top = (oy - destTop) * sourcePixelsPerOutputPixel;
		const double bottom = (oy + 1 - destTop) * sourcePixelsPerOutputPixel;
		const int srcStartY = std::max(0, static_cast<int>(std::floor(top)));
		const int srcEndY = std::min(
			static_cast<int>(source.height),
			static_cast<int>(std::ceil(bottom))
		);
		if(srcStartY >= srcEndY)
			continue;

		for(int ox = firstX; ox < lastX; ++ox)
		{
			const double left = (ox - destLeft) * sourcePixelsPerOutputPixel;
			const double right = (ox + 1 - destLeft) * sourcePixelsPerOutputPixel;
			const int srcStartX = std::max(0, static_cast<int>(std::floor(left)));
			const int srcEndX = std::min(
				static_cast<int>(source.width),
				static_cast<int>(std::ceil(right))
			);
			if(srcStartX >= srcEndX)
				continue;

			double alpha = 0.0;
			double red = 0.0;
			double green = 0.0;
			double blue = 0.0;
			for(int sy = srcStartY; sy < srcEndY; ++sy)
			{
				const double overlapY =
					std::min(bottom, static_cast<double>(sy + 1))
					- std::max(top, static_cast<double>(sy));
				if(overlapY <= 0.0)
					continue;
				for(int sx = srcStartX; sx < srcEndX; ++sx)
				{
					const double overlapX =
						std::min(right, static_cast<double>(sx + 1))
						- std::max(left, static_cast<double>(sx));
					if(overlapX <= 0.0)
						continue;
					const double weight = overlapX * overlapY;
					const size_t srcOffset =
						(static_cast<size_t>(sy) * source.width + sx) * 4;
					const double srcAlpha = source.pixels[srcOffset + 3] / 255.0;
					if(srcAlpha <= 0.0)
						continue;
					alpha += srcAlpha * weight;
					red += source.pixels[srcOffset + 0] * srcAlpha * weight;
					green += source.pixels[srcOffset + 1] * srcAlpha * weight;
					blue += source.pixels[srcOffset + 2] * srcAlpha * weight;
				}
			}

			const size_t dstOffset =
				(static_cast<size_t>(oy) * outputWidth + ox) * 4;
			const double outputAlpha = alpha / totalArea;
			const unsigned char finalAlpha = static_cast<unsigned char>(
				std::clamp(std::lround(outputAlpha * 255.0), 0L, 255L)
			);
			if(finalAlpha == 0 || alpha <= 0.0)
				continue;
			output.pixels[dstOffset + 0] = static_cast<unsigned char>(
				std::clamp(std::lround(red / alpha), 0L, 255L)
			);
			output.pixels[dstOffset + 1] = static_cast<unsigned char>(
				std::clamp(std::lround(green / alpha), 0L, 255L)
			);
			output.pixels[dstOffset + 2] = static_cast<unsigned char>(
				std::clamp(std::lround(blue / alpha), 0L, 255L)
			);
			output.pixels[dstOffset + 3] = finalAlpha;
		}
	}
}

bool isH3ShadowPixel(const unsigned char * pixel)
{
	return pixel[3] > 0
		&& pixel[3] < 255
		&& pixel[0] == 0
		&& pixel[1] == 0
		&& pixel[2] == 0;
}

void stripH3Shadow(HighResMvp::DecodedImage & image)
{
	if(image.width == 0 || image.height == 0
		|| image.pixels.size()
			!= static_cast<size_t>(image.width) * image.height * 4)
		return;
	for(size_t offset = 0; offset < image.pixels.size(); offset += 4)
	{
		if(isH3ShadowPixel(image.pixels.data() + offset))
		{
			image.pixels[offset + 0] = 0;
			image.pixels[offset + 1] = 0;
			image.pixels[offset + 2] = 0;
			image.pixels[offset + 3] = 0;
		}
	}
}

struct ShadowProjectionFit
{
	bool valid = false;
	double iou = 0.0;
	double kx = -0.30;
	double ky = 0.50;
	double tx = 0.0;
	double ty = -2.0;
	unsigned char coreAlpha = 128;
};

ShadowProjectionFit fitAdventureShadowProjection(
	const HighResMvp::DecodedImage & refGuide
)
{
	ShadowProjectionFit fit;
	if(refGuide.width == 0 || refGuide.height == 0
		|| refGuide.pixels.size()
			!= static_cast<size_t>(refGuide.width) * refGuide.height * 4)
		return fit;

	const PixelRect bodyRect = creatureBodyBounds(refGuide);
	if(bodyRect.empty())
		return fit;

	const int width = static_cast<int>(refGuide.width);
	const int height = static_cast<int>(refGuide.height);
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<unsigned char> oldBody(pixelCount, 0);
	std::vector<unsigned char> origShadow(pixelCount, 0);
	std::vector<int> shadowRowCounts(static_cast<size_t>(height), 0);
	size_t shadowPixels = 0;
	unsigned char maxShadowAlpha = 0;
	for(int y = 0; y < height; ++y)
	{
		int rowCount = 0;
		for(int x = 0; x < width; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * width + x;
			const unsigned char * px = refGuide.pixels.data() + idx * 4;
			if(isH3ShadowPixel(px))
			{
				origShadow[idx] = 1;
				maxShadowAlpha = std::max(maxShadowAlpha, px[3]);
				++rowCount;
				++shadowPixels;
			}
			else if(px[3] >= 250)
			{
				oldBody[idx] = 1;
			}
		}
		shadowRowCounts[static_cast<size_t>(y)] = rowCount;
	}
	if(shadowPixels == 0 || maxShadowAlpha == 0)
		return fit;

	const double groundY = static_cast<double>(bodyRect.y + bodyRect.height);
	const auto evaluateIoU = [&](double kx, double ky, double tx, double ty)
	{
		if(ky <= 0.08)
			return 0.0;
		const double invKy = 1.0 / ky;
		int intersectionCount = 0;
		int unionCount = 0;
		for(int y = 0; y < height; ++y)
		{
			const double h = (groundY + ty - static_cast<double>(y)) * invKy;
			const int srcY = static_cast<int>(std::lround(groundY - h));
			if(h < -1.0 || srcY < 0 || srcY >= height)
			{
				unionCount += shadowRowCounts[static_cast<size_t>(y)];
				continue;
			}
			const int xShift = static_cast<int>(std::lround(-tx - kx * h));
			const size_t rowOffset = static_cast<size_t>(y) * width;
			const size_t srcRowOffset = static_cast<size_t>(srcY) * width;
			for(int x = 0; x < width; ++x)
			{
				const size_t idx = rowOffset + static_cast<size_t>(x);
				if(oldBody[idx] != 0)
					continue;
				const int srcX = x + xShift;
				const bool projected =
					srcX >= 0
					&& srcX < width
					&& oldBody[srcRowOffset + static_cast<size_t>(srcX)] != 0;
				const bool truth = origShadow[idx] != 0;
				if(projected && truth)
				{
					++intersectionCount;
					++unionCount;
				}
				else if(projected || truth)
				{
					++unionCount;
				}
			}
		}
		return unionCount > 0
			? static_cast<double>(intersectionCount) / static_cast<double>(unionCount)
			: 0.0;
	};

	double bestIoU = -1.0;
	double bestKx = -0.30;
	double bestKy = 0.50;
	double bestTx = 0.0;
	double bestTy = -2.0;

	static constexpr std::array<double, 5> coarseKx{
		-0.45, -0.375, -0.30, -0.225, -0.15
	};
	static constexpr std::array<double, 5> coarseKy{
		0.35, 0.425, 0.50, 0.575, 0.65
	};
	static constexpr std::array<double, 5> coarseTx{
		-4.0, -2.0, 0.0, 2.0, 4.0
	};
	static constexpr std::array<double, 5> coarseTy{
		-6.0, -4.0, -2.0, 0.0, 2.0
	};
	for(const double kx : coarseKx)
	{
		for(const double ky : coarseKy)
		{
			for(const double tx : coarseTx)
			{
				for(const double ty : coarseTy)
				{
					const double iou = evaluateIoU(kx, ky, tx, ty);
					if(iou > bestIoU)
					{
						bestIoU = iou;
						bestKx = kx;
						bestKy = ky;
						bestTx = tx;
						bestTy = ty;
					}
				}
			}
		}
	}

	const double centerKx = bestKx;
	const double centerKy = bestKy;
	const double centerTx = bestTx;
	const double centerTy = bestTy;
	static constexpr std::array<double, 5> fineOffsets{-2.0, -1.0, 0.0, 1.0, 2.0};
	for(const double okx : fineOffsets)
	{
		const double kx = std::clamp(centerKx + okx * 0.025, -0.65, -0.05);
		for(const double oky : fineOffsets)
		{
			const double ky = std::clamp(centerKy + oky * 0.025, 0.15, 0.85);
			for(const double otx : fineOffsets)
			{
				const double tx = centerTx + otx * 0.75;
				for(const double oty : fineOffsets)
				{
					const double ty = centerTy + oty * 0.75;
					const double iou = evaluateIoU(kx, ky, tx, ty);
					if(iou > bestIoU)
					{
						bestIoU = iou;
						bestKx = kx;
						bestKy = ky;
						bestTx = tx;
						bestTy = ty;
					}
				}
			}
		}
	}

	fit.iou = bestIoU;
	fit.kx = bestKx;
	fit.ky = bestKy;
	fit.tx = bestTx;
	fit.ty = bestTy;
	fit.coreAlpha = maxShadowAlpha;
	fit.valid = bestIoU >= 0.55;
	return fit;
}

bool renderProjectedShadow(
	const HighResMvp::DecodedImage & output,
	const ShadowProjectionFit & fit,
	double outputGroundY,
	double scaleX,
	double scaleY,
	std::vector<unsigned char> & shadowAlpha
)
{
	if(!fit.valid || fit.ky <= 0.08 || output.width == 0 || output.height == 0)
		return false;

	const int width = static_cast<int>(output.width);
	const int height = static_cast<int>(output.height);
	const size_t pixelCount = static_cast<size_t>(width) * height;
	bool hasForeground = false;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		if(output.pixels[i * 4 + 3] > 0)
		{
			hasForeground = true;
			break;
		}
	}
	if(!hasForeground)
		return false;

	const auto sampleAlpha = [&](int x, int y) -> float
	{
		if(x < 0 || x >= width || y < 0 || y >= height)
			return 0.0f;
		return static_cast<float>(
			output.pixels[(static_cast<size_t>(y) * width + x) * 4 + 3]
		) / 255.0f;
	};

	std::vector<float> rawShadow(pixelCount, 0.0f);
	const double invKy = 1.0 / fit.ky;
	const double scaledTx = fit.tx * scaleX;
	const double scaledTy = fit.ty * scaleY;
	const float coreAlpha = static_cast<float>(fit.coreAlpha);

	for(int oy = 0; oy < height; ++oy)
	{
		const double h = (outputGroundY + scaledTy - static_cast<double>(oy)) * invKy;
		if(h < -scaleY)
			continue;
		const double srcY = outputGroundY - h;
		if(srcY < -1.0 || srcY >= static_cast<double>(height))
			continue;
		const int y0 = static_cast<int>(std::floor(srcY));
		const float fy = static_cast<float>(srcY - static_cast<double>(y0));
		const double xShift = -scaledTx - fit.kx * h;
		const size_t rowOffset = static_cast<size_t>(oy) * width;
		for(int ox = 0; ox < width; ++ox)
		{
			const double srcX = static_cast<double>(ox) + xShift;
			if(srcX < -1.0 || srcX >= static_cast<double>(width))
				continue;
			const int x0 = static_cast<int>(std::floor(srcX));
			const float fx = static_cast<float>(srcX - static_cast<double>(x0));
			const float a00 = sampleAlpha(x0, y0);
			const float a10 = sampleAlpha(x0 + 1, y0);
			const float a01 = sampleAlpha(x0, y0 + 1);
			const float a11 = sampleAlpha(x0 + 1, y0 + 1);
			const float sampled =
				(a00 * (1.0f - fx) + a10 * fx) * (1.0f - fy)
				+ (a01 * (1.0f - fx) + a11 * fx) * fy;
			rawShadow[rowOffset + static_cast<size_t>(ox)] = sampled * coreAlpha;
		}
	}

	const double minScale = std::min(scaleX, scaleY);
	if(minScale > 1.0)
	{
		const double sigma = 0.38 * minScale;
		const int radius = std::max(1, static_cast<int>(std::ceil(sigma * 2.5)));
		std::vector<float> kernel(static_cast<size_t>(radius * 2 + 1), 0.0f);
		float weightSum = 0.0f;
		const double invTwoSigmaSq = 1.0 / (2.0 * sigma * sigma);
		for(int k = -radius; k <= radius; ++k)
		{
			const float w = static_cast<float>(
				std::exp(-static_cast<double>(k * k) * invTwoSigmaSq)
			);
			kernel[static_cast<size_t>(k + radius)] = w;
			weightSum += w;
		}
		for(float & w : kernel)
			w /= weightSum;

		std::vector<float> horiz(pixelCount, 0.0f);
		for(int y = 0; y < height; ++y)
		{
			const size_t rowOffset = static_cast<size_t>(y) * width;
			for(int x = 0; x < width; ++x)
			{
				float sum = 0.0f;
				for(int k = -radius; k <= radius; ++k)
				{
					const int sx = x + k;
					if(sx >= 0 && sx < width)
					{
						sum += rawShadow[rowOffset + static_cast<size_t>(sx)]
							* kernel[static_cast<size_t>(k + radius)];
					}
				}
				horiz[rowOffset + static_cast<size_t>(x)] = sum;
			}
		}

		shadowAlpha.resize(pixelCount);
		for(int y = 0; y < height; ++y)
		{
			const size_t rowOffset = static_cast<size_t>(y) * width;
			for(int x = 0; x < width; ++x)
			{
				float sum = 0.0f;
				for(int k = -radius; k <= radius; ++k)
				{
					const int sy = y + k;
					if(sy >= 0 && sy < height)
					{
						sum += horiz[static_cast<size_t>(sy) * width + static_cast<size_t>(x)]
							* kernel[static_cast<size_t>(k + radius)];
					}
				}
				shadowAlpha[rowOffset + static_cast<size_t>(x)] =
					static_cast<unsigned char>(
						std::clamp(
							std::lround(static_cast<double>(sum)),
							0L,
							static_cast<long>(fit.coreAlpha)
						)
					);
			}
		}
		return true;
	}

	shadowAlpha.resize(pixelCount);
	for(size_t i = 0; i < pixelCount; ++i)
	{
		shadowAlpha[i] = static_cast<unsigned char>(
			std::clamp(
				std::lround(static_cast<double>(rawShadow[i])),
				0L,
				static_cast<long>(fit.coreAlpha)
			)
		);
	}
	return true;
}

enum class AdventureShadowMode
{
	Auto,
	Guide,
	Source,
	None,
};

AdventureShadowMode parseAdventureShadowMode(const QJsonObject & data)
{
	const QString raw = data
		.value(QStringLiteral("shadowMode"))
		.toString()
		.trimmed()
		.toLower();
	if(raw == QStringLiteral("guide"))
		return AdventureShadowMode::Guide;
	if(raw == QStringLiteral("source"))
		return AdventureShadowMode::Source;
	if(raw == QStringLiteral("none"))
		return AdventureShadowMode::None;
	return AdventureShadowMode::Auto;
}

bool compositeGuideShadow(
	const HighResMvp::DecodedImage & guide,
	const HighResMvp::DecodedImage * refGuide,
	std::optional<double> guideAnchorY,
	AdventureShadowMode shadowMode,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(shadowMode == AdventureShadowMode::Source
		|| shadowMode == AdventureShadowMode::None)
		return true;

	if(guide.width == 0 || guide.height == 0
		|| guide.pixels.size()
			!= static_cast<size_t>(guide.width) * guide.height * 4
		|| output.width == 0 || output.height == 0
		|| output.pixels.size()
			!= static_cast<size_t>(output.width) * output.height * 4)
	{
		error = "Cannot composite adventure shadow with an invalid image.";
		return false;
	}

	const size_t guidePixels =
		static_cast<size_t>(guide.width) * guide.height;
	std::vector<unsigned char> shadowAlpha(guidePixels, 0);
	std::vector<unsigned char> guideBody(guidePixels, 0);
	bool hasShadow = false;
	for(size_t i = 0; i < guidePixels; ++i)
	{
		const unsigned char * px = guide.pixels.data() + i * 4;
		if(isH3ShadowPixel(px))
		{
			shadowAlpha[i] = px[3];
			hasShadow = true;
		}
		else if(px[3] >= 250)
		{
			guideBody[i] = 1;
		}
	}
	if(!hasShadow)
		return true;

	std::vector<unsigned char> scaledShadowAlpha;
	const double scaleX =
		static_cast<double>(output.width) / static_cast<double>(guide.width);
	const double scaleY =
		static_cast<double>(output.height) / static_cast<double>(guide.height);

	// Fit the directional ground-shadow projection from the reference guide frame
	// and project the mapped creature silhouette so shifted or narrower poses never
	// leave an occluded gap or chopped shadow edge. Fall back to raw guide shadow
	// when the guide shadow does not follow a planar projection.
	const HighResMvp::DecodedImage & projectionGuide =
		refGuide != nullptr ? *refGuide : guide;
	bool usedProjectedShadow = false;
	if(shadowMode == AdventureShadowMode::Auto)
	{
		const ShadowProjectionFit fit =
			fitAdventureShadowProjection(projectionGuide);
		if(fit.valid)
		{
			double outputGroundY = 0.0;
			if(guideAnchorY.has_value())
			{
				outputGroundY = *guideAnchorY * scaleY;
			}
			else
			{
				const PixelRect outputBody = creatureBodyBounds(output);
				if(!outputBody.empty())
					outputGroundY = static_cast<double>(outputBody.y + outputBody.height);
				else
					outputGroundY = static_cast<double>(output.height);
			}
			usedProjectedShadow = renderProjectedShadow(
				output,
				fit,
				outputGroundY,
				scaleX,
				scaleY,
				scaledShadowAlpha
			);
		}
	}

	if(!usedProjectedShadow)
	{
		constexpr int seamIterations = 2;
		for(int iter = 0; iter < seamIterations; ++iter)
		{
			std::vector<unsigned char> next = shadowAlpha;
			for(uint32_t y = 0; y < guide.height; ++y)
			{
				for(uint32_t x = 0; x < guide.width; ++x)
				{
					const size_t idx = static_cast<size_t>(y) * guide.width + x;
					if(shadowAlpha[idx] != 0 || guideBody[idx] == 0)
						continue;
					unsigned char maxNeighbor = 0;
					for(int dy = -1; dy <= 1; ++dy)
					{
						const int ny = static_cast<int>(y) + dy;
						if(ny < 0 || ny >= static_cast<int>(guide.height))
							continue;
						for(int dx = -1; dx <= 1; ++dx)
						{
							if(dx == 0 && dy == 0)
								continue;
							const int nx = static_cast<int>(x) + dx;
							if(nx < 0 || nx >= static_cast<int>(guide.width))
								continue;
							maxNeighbor = std::max(
								maxNeighbor,
								shadowAlpha[static_cast<size_t>(ny) * guide.width + nx]
							);
						}
					}
					if(maxNeighbor != 0)
						next[idx] = maxNeighbor;
				}
			}
			shadowAlpha = std::move(next);
		}

		HighResMvp::DecodedImage guideShadow;
		guideShadow.width = guide.width;
		guideShadow.height = guide.height;
		guideShadow.quantizationBits = 8;
		guideShadow.pixels.assign(guidePixels * 4, 0);
		for(size_t i = 0; i < guidePixels; ++i)
			guideShadow.pixels[i * 4 + 3] = shadowAlpha[i];

		if(!HighResMvp::resizeAlphaXbrz(
			guideShadow,
			output.width,
			output.height,
			scaledShadowAlpha,
			error
		))
			return false;
	}

	const size_t outputPixels =
		static_cast<size_t>(output.width) * output.height;
	for(size_t i = 0; i < outputPixels; ++i)
	{
		const unsigned char shadowA = scaledShadowAlpha[i];
		if(shadowA == 0)
			continue;
		const size_t offset = i * 4;
		const unsigned char fgA = output.pixels[offset + 3];
		if(fgA == 255)
			continue;
		if(fgA == 0)
		{
			output.pixels[offset + 0] = 0;
			output.pixels[offset + 1] = 0;
			output.pixels[offset + 2] = 0;
			output.pixels[offset + 3] = shadowA;
			continue;
		}
		const double fgAlpha = static_cast<double>(fgA) / 255.0;
		const double shAlpha = static_cast<double>(shadowA) / 255.0;
		const double outAlpha = fgAlpha + shAlpha * (1.0 - fgAlpha);
		const double colorScale = fgAlpha / outAlpha;
		output.pixels[offset + 0] = static_cast<unsigned char>(
			std::clamp(std::lround(output.pixels[offset + 0] * colorScale), 0L, 255L)
		);
		output.pixels[offset + 1] = static_cast<unsigned char>(
			std::clamp(std::lround(output.pixels[offset + 1] * colorScale), 0L, 255L)
		);
		output.pixels[offset + 2] = static_cast<unsigned char>(
			std::clamp(std::lround(output.pixels[offset + 2] * colorScale), 0L, 255L)
		);
		output.pixels[offset + 3] = static_cast<unsigned char>(
			std::clamp(std::lround(outAlpha * 255.0), 0L, 255L)
		);
	}
	return true;
}

bool processAdventureFrame(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
	if(context.outputScale <= 0)
	{
		error = "Adventure frame mapping requires a positive output scale.";
		return false;
	}
	const HighResMvp::MappingLayer & source = requireLayer(layers, "source");
	const HighResMvp::MappingLayer & guide = requireLayer(layers, "guide");
	if(guide.image.width == 0 || guide.image.height == 0)
	{
		error = "Adventure frame mapping requires a valid guide frame.";
		return false;
	}

	QJsonObject data = metadata(context.metadataJson);
	if(data.isEmpty())
		data = metadata(mapping.metadataJson);
	const bool flipX = data.value(QStringLiteral("flipX")).toBool(false);
	const AdventureShadowMode shadowMode = parseAdventureShadowMode(data);

	HighResMvp::DecodedImage currentSource;
	if(!orientAdventureSource(source.image, flipX, currentSource, error))
		return false;
	if(shadowMode != AdventureShadowMode::Source)
		stripH3Shadow(currentSource);

	const uint32_t outputWidth =
		guide.image.width * static_cast<uint32_t>(context.outputScale);
	const uint32_t outputHeight =
		guide.image.height * static_cast<uint32_t>(context.outputScale);

	const QJsonValue cropValue = data.value(QStringLiteral("crop"));
	if(cropValue.isObject())
	{
		const QJsonObject cropObject = cropValue.toObject();
		const QJsonValue xValue = cropObject.value(QStringLiteral("x"));
		const QJsonValue yValue = cropObject.value(QStringLiteral("y"));
		const QJsonValue widthValue = cropObject.value(QStringLiteral("width"));
		const QJsonValue heightValue = cropObject.value(QStringLiteral("height"));
		const auto isInteger = [](const QJsonValue & field)
		{
			return field.isDouble()
				&& field.toDouble() == static_cast<double>(field.toInt());
		};
		if(isInteger(xValue)
			&& isInteger(yValue)
			&& isInteger(widthValue)
			&& isInteger(heightValue)
			&& widthValue.toInt() > 0
			&& heightValue.toInt() > 0)
		{
			const int rawCropX = xValue.toInt();
			const int rawCropY = yValue.toInt();
			const int cropW = widthValue.toInt();
			const int cropH = heightValue.toInt();
			const int orientedCropX = flipX
				? static_cast<int>(currentSource.width) - (rawCropX + cropW)
				: rawCropX;
			const int orientedCropY = rawCropY;
			const int clipLeft = std::max(0, orientedCropX);
			const int clipTop = std::max(0, orientedCropY);
			const int clipRight = std::min(
				static_cast<int>(currentSource.width),
				orientedCropX + cropW
			);
			const int clipBottom = std::min(
				static_cast<int>(currentSource.height),
				orientedCropY + cropH
			);
			if(clipLeft >= clipRight || clipTop >= clipBottom)
			{
				output.width = outputWidth;
				output.height = outputHeight;
				output.quantizationBits = 8;
				output.pixels.assign(
					static_cast<size_t>(outputWidth) * outputHeight * 4,
					0
				);
				return compositeGuideShadow(
					guide.image,
					nullptr,
					std::nullopt,
					shadowMode,
					output,
					error
				);
			}
			constexpr int cropPadding = 4;
			const int padLeft = std::max(0, clipLeft - cropPadding);
			const int padTop = std::max(0, clipTop - cropPadding);
			const int padRight = std::min(
				static_cast<int>(currentSource.width),
				clipRight + cropPadding
			);
			const int padBottom = std::min(
				static_cast<int>(currentSource.height),
				clipBottom + cropPadding
			);
			HighResMvp::DecodedImage padded;
			if(!cropDecodedImage(
				currentSource,
				padLeft,
				padTop,
				static_cast<uint32_t>(padRight - padLeft),
				static_cast<uint32_t>(padBottom - padTop),
				padded,
				error
			))
				return false;

			HighResMvp::DecodedImage upscaleInput = padded;
			HighResMvp::bleedTransparentColors(upscaleInput);
			HighResMvp::DecodedImage upscaledPadded;
			if(!upscaleX4(upscaleInput, context, upscaledPadded, error))
				return false;

			if(!restoreUpscaledAlpha(padded, upscaledPadded, error))
				return false;

			HighResMvp::DecodedImage upscaledClipped;
			if(!cropDecodedImage(
				upscaledPadded,
				(clipLeft - padLeft) * 4,
				(clipTop - padTop) * 4,
				static_cast<uint32_t>((clipRight - clipLeft) * 4),
				static_cast<uint32_t>((clipBottom - clipTop) * 4),
				upscaledClipped,
				error
			))
				return false;

			const double guideWidth = static_cast<double>(guide.image.width);
			const double guideHeight = static_cast<double>(guide.image.height);
			const double baseScale = std::min(
				guideWidth / static_cast<double>(cropW),
				guideHeight / static_cast<double>(cropH)
			);
			const double fittedLeft = (guideWidth - cropW * baseScale) / 2.0;
			const double fittedTop = (guideHeight - cropH * baseScale) / 2.0;
			const double effectiveScale =
				baseScale * static_cast<double>(context.outputScale);
			const double destLeft =
				(fittedLeft + static_cast<double>(clipLeft - orientedCropX) * baseScale)
				* static_cast<double>(context.outputScale);
			const double destTop =
				(fittedTop + static_cast<double>(clipTop - orientedCropY) * baseScale)
				* static_cast<double>(context.outputScale);
			renderPlacedArea(
				upscaledClipped,
				destLeft,
				destTop,
				4.0 / effectiveScale,
				outputWidth,
				outputHeight,
				output
			);
			return compositeGuideShadow(
				guide.image,
				nullptr,
				std::nullopt,
				shadowMode,
				output,
				error
			);
		}
	}

	HighResMvp::MappingAnimationPtr sourceAnimation;
	HighResMvp::MappingAnimationPtr guideAnimation;
	if(context.loadAnimation)
	{
		std::string ignoredError;
		context.loadAnimation("source", sourceAnimation, ignoredError);
		ignoredError.clear();
		context.loadAnimation("guide", guideAnimation, ignoredError);
	}

	const HighResMvp::DecodedImage * rawRefSource = &source.image;
	const HighResMvp::DecodedImage * rawRefGuide = &guide.image;
	if(sourceAnimation
		&& data.contains(QStringLiteral("referenceSourceGroup"))
		&& data.contains(QStringLiteral("referenceSourceFrame")))
	{
		const int refGroup =
			data.value(QStringLiteral("referenceSourceGroup")).toInt(-1);
		const int refFrame =
			data.value(QStringLiteral("referenceSourceFrame")).toInt(-1);
		if(refGroup >= 0 && refFrame >= 0)
		{
			const auto found = sourceAnimation->find({
				static_cast<size_t>(refGroup),
				static_cast<size_t>(refFrame),
			});
			if(found != sourceAnimation->end())
				rawRefSource = &found->second.image;
		}
	}
	if(guideAnimation
		&& data.contains(QStringLiteral("referenceTargetGroup"))
		&& data.contains(QStringLiteral("referenceTargetFrame")))
	{
		const int refGroup =
			data.value(QStringLiteral("referenceTargetGroup")).toInt(-1);
		const int refFrame =
			data.value(QStringLiteral("referenceTargetFrame")).toInt(-1);
		if(refGroup >= 0 && refFrame >= 0)
		{
			const auto found = guideAnimation->find({
				static_cast<size_t>(refGroup),
				static_cast<size_t>(refFrame),
			});
			if(found != guideAnimation->end())
				rawRefGuide = &found->second.image;
		}
	}

	HighResMvp::DecodedImage refSource;
	if(!orientAdventureSource(*rawRefSource, flipX, refSource, error))
		return false;

	const PixelRect visible = alphaBounds(currentSource, 0);
	if(visible.empty())
	{
		output.width = outputWidth;
		output.height = outputHeight;
		output.quantizationBits = 8;
		output.pixels.assign(
			static_cast<size_t>(outputWidth) * outputHeight * 4,
			0
		);
		return compositeGuideShadow(
			guide.image,
			rawRefGuide,
			std::nullopt,
			shadowMode,
			output,
			error
		);
	}

	const PixelRect refSourceBody = creatureBodyBounds(refSource);
	const PixelRect refGuideBody = creatureBodyBounds(*rawRefGuide);
	if(refSourceBody.empty() || refGuideBody.empty())
	{
		error = "Adventure frame mapping requires visible source and guide bodies.";
		return false;
	}

	double baseScale = std::min(
		static_cast<double>(refGuideBody.width) / refSourceBody.width,
		static_cast<double>(refGuideBody.height) / refSourceBody.height
	);
	double guideAnchorX = refGuideBody.x + refGuideBody.width / 2.0;
	double guideAnchorY = refGuideBody.y + refGuideBody.height;
	const double sourceAnchorX = refSourceBody.x + refSourceBody.width / 2.0;
	const double sourceAnchorY = refSourceBody.y + refSourceBody.height;

	PixelRect unionBody = refSourceBody;
	if(sourceAnimation != nullptr)
	{
		const QJsonArray mappedFrames =
			data.value(QStringLiteral("mappedSourceFrames")).toArray();
		for(const QJsonValue & entry : mappedFrames)
		{
			const QJsonArray pair = entry.toArray();
			if(pair.size() != 2)
				continue;
			const int group = pair.at(0).toInt(-1);
			const int frame = pair.at(1).toInt(-1);
			if(group < 0 || frame < 0)
				continue;
			const auto found = sourceAnimation->find({
				static_cast<size_t>(group),
				static_cast<size_t>(frame),
			});
			if(found == sourceAnimation->end()
				|| found->second.image.width != refSource.width
				|| found->second.image.height != refSource.height)
				continue;
			HighResMvp::DecodedImage orientedFrame;
			std::string frameError;
			if(!orientAdventureSource(
				found->second.image,
				flipX,
				orientedFrame,
				frameError
			))
				continue;
			unionBody = uniteRects(unionBody, creatureBodyBounds(orientedFrame));
		}
	}

	const double guideWidth = static_cast<double>(rawRefGuide->width);
	const double guideHeight = static_cast<double>(rawRefGuide->height);
	const double maxFittingScale = std::min(
		guideWidth / unionBody.width,
		guideHeight / unionBody.height
	);
	if(baseScale > maxFittingScale)
		baseScale = maxFittingScale;

	const double mappedLeft =
		guideAnchorX + (unionBody.x - sourceAnchorX) * baseScale;
	const double mappedRight =
		guideAnchorX + (unionBody.x + unionBody.width - sourceAnchorX) * baseScale;
	const double mappedTop =
		guideAnchorY + (unionBody.y - sourceAnchorY) * baseScale;
	const double mappedBottom =
		guideAnchorY + (unionBody.y + unionBody.height - sourceAnchorY) * baseScale;
	if(mappedLeft < 0.0)
		guideAnchorX -= mappedLeft;
	else if(mappedRight > guideWidth)
		guideAnchorX -= (mappedRight - guideWidth);
	if(mappedTop < 0.0)
		guideAnchorY -= mappedTop;
	else if(mappedBottom > guideHeight)
		guideAnchorY -= (mappedBottom - guideHeight);

	constexpr int cropPadding = 4;
	const int cropLeft = std::max(0, visible.x - cropPadding);
	const int cropTop = std::max(0, visible.y - cropPadding);
	const int cropRight = std::min(
		static_cast<int>(currentSource.width),
		visible.x + visible.width + cropPadding
	);
	const int cropBottom = std::min(
		static_cast<int>(currentSource.height),
		visible.y + visible.height + cropPadding
	);
	HighResMvp::DecodedImage cropped;
	if(!cropDecodedImage(
		currentSource,
		cropLeft,
		cropTop,
		static_cast<uint32_t>(cropRight - cropLeft),
		static_cast<uint32_t>(cropBottom - cropTop),
		cropped,
		error
	))
		return false;

	HighResMvp::DecodedImage upscaleInput = cropped;
	HighResMvp::bleedTransparentColors(upscaleInput);
	HighResMvp::DecodedImage upscaled;
	if(!upscaleX4(upscaleInput, context, upscaled, error))
		return false;

	if(!restoreUpscaledAlpha(cropped, upscaled, error))
		return false;

	const double frameSourceAnchorX = sourceAnchorX
		+ (static_cast<double>(currentSource.width) - refSource.width) / 2.0;
	const double frameSourceAnchorY = sourceAnchorY
		+ (static_cast<double>(currentSource.height) - refSource.height);
	const double effectiveScale =
		baseScale * static_cast<double>(context.outputScale);
	const double destLeft =
		(guideAnchorX + (static_cast<double>(cropLeft) - frameSourceAnchorX) * baseScale)
		* static_cast<double>(context.outputScale);
	const double destTop =
		(guideAnchorY + (static_cast<double>(cropTop) - frameSourceAnchorY) * baseScale)
		* static_cast<double>(context.outputScale);
	renderPlacedArea(
		upscaled,
		destLeft,
		destTop,
		4.0 / effectiveScale,
		outputWidth,
		outputHeight,
		output
	);
	return compositeGuideShadow(
		guide.image,
		rawRefGuide,
		guideAnchorY,
		shadowMode,
		output,
		error
	);
}
}

namespace HighResMvp
{
bool isSpecializedMappingAlgorithm(const std::string & algorithm)
{
	return algorithm == "special.upscale-crop-fit"
		|| algorithm == "special.foreground"
		|| algorithm == "special.creature-small"
		|| algorithm == "special.spellint"
		|| algorithm == "special.flagport"
		|| algorithm == "special.hero-info-icons"
		|| algorithm == "special.menu-keying"
		|| algorithm == "special.crop-upscaled"
		|| algorithm == "special.un-specialty"
		|| algorithm == "special.adventure-frame";
}

bool processSpecializedMapping(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	const SpecializedMappingContext & context,
	DecodedImage & output,
	std::string & error
)
{
	try
	{
		bool ok = false;
		if(mapping.processing.algorithm == "special.upscale-crop-fit")
			ok = processUpscaleCropFit(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.foreground")
			ok = processForeground(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.creature-small")
			ok = processCreatureSmall(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.spellint")
			ok = processSpellInt(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.flagport")
			ok = processFlagPort(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.hero-info-icons")
			ok = processHeroInfo(layers, context, output, error);
		else if(mapping.processing.algorithm == "special.menu-keying")
			ok = processMenuKeying(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.crop-upscaled")
			ok = processCropUpscaled(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.un-specialty")
			ok = processUnSpecialty(mapping, layers, context, output, error);
		else if(mapping.processing.algorithm == "special.adventure-frame")
			ok = processAdventureFrame(mapping, layers, context, output, error);
		else
		{
			error = "Unknown specialized mapping algorithm '"
				+ mapping.processing.algorithm + "'.";
			return false;
		}
		if(!ok)
			return false;

		QJsonObject meta = metadata(context.metadataJson);
		if(meta.isEmpty())
			meta = metadata(mapping.metadataJson);
		if(meta.value(QStringLiteral("keepBlackBorder")).toBool(false))
		{
			const auto findTargetLayer = [&](const std::string & role)
				-> const MappingLayer *
			{
				const auto layer = std::find_if(
					layers.begin(),
					layers.end(),
					[&role](const MappingLayer & candidate)
					{
						return candidate.role == role;
					}
				);
				return layer == layers.end() ? nullptr : &*layer;
			};
			const QByteArray targetRoleUtf8 = meta
				.value(QStringLiteral("blackBorderTargetRole"))
				.toString(QStringLiteral("black-border-target"))
				.toUtf8();
			const std::string targetRole(
				targetRoleUtf8.constData(),
				static_cast<size_t>(targetRoleUtf8.size())
			);
			const MappingLayer * targetLayer = findTargetLayer(targetRole);
			if(targetLayer == nullptr)
				targetLayer = findTargetLayer("black-border-target");
			if(targetLayer == nullptr)
				targetLayer = findTargetLayer("guide");
			if(targetLayer == nullptr)
				targetLayer = findTargetLayer("target");
			if(targetLayer != nullptr)
			{
				const std::string borderMode = meta
					.value(QStringLiteral("blackBorderMode"))
					.toString()
					.trimmed()
					.toLower()
					.toStdString();
				const std::string borderColor = meta
					.value(QStringLiteral("blackBorderColor"))
					.toString()
					.trimmed()
					.toStdString();
				DecodedImage bordered;
				if(!applyDetectedBlackBorder(
					output,
					targetLayer->image,
					bordered,
					error,
					parseBlackBorderOptions(borderMode, borderColor)
				))
				{
					return false;
				}
				output = std::move(bordered);
			}
		}
		return true;
	}
	catch(const std::exception & exception)
	{
		error = exception.what();
		return false;
	}
}
}
