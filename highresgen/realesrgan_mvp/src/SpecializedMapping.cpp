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

#include "../../core/composition/FlagPortComposer.h"
#include "../../core/composition/FlagPortMaskBuilder.h"
#include "../../core/composition/ForegroundComposer.h"
#include "../../core/composition/HeroInfoSkillIcons.h"
#include "../../core/composition/InterfaceKeying.h"
#include "../../core/composition/SpellIntComposer.h"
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
		QByteArray::fromStdString(json)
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
	const std::string ruleName =
		metadata(mapping.metadataJson)
			.value(QStringLiteral("rule"))
			.toString()
			.toStdString();
	HighResForegroundComposer::Rule rule;
	if(ruleName == "imrl")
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

bool processForeground(
	const HighResMvp::ManifestMapping & mapping,
	const std::vector<HighResMvp::MappingLayer> & layers,
	const HighResMvp::SpecializedMappingContext & context,
	HighResMvp::DecodedImage & output,
	std::string & error
)
{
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

QImage buildModalBackground(
	const std::vector<std::pair<QImage, QImage>> & frames
)
{
	if(frames.empty())
		return {};
	const QSize size = frames.front().first.size();
	if(size.isEmpty()
		|| std::any_of(
			frames.begin(),
			frames.end(),
			[&size](const auto & frame)
			{
				return frame.first.size() != size || frame.second.isNull();
			}
		))
		return {};

	std::vector<QImage> masks;
	masks.reserve(frames.size());
	for(const auto & [source, guide] : frames)
	{
		masks.push_back(InterfaceKeying::buildGuideAlphaMask(source, guide));
		if(masks.back().isNull())
			return {};
	}

	constexpr int minimumMatchingFrames = 2;
	const int width = size.width();
	const int height = size.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	QImage result(size, QImage::Format_RGBA8888);
	result.fill(Qt::transparent);
	std::vector<uchar> backgroundKnown(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		uchar * output = result.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			std::array<std::vector<uchar>, 3> values;
			for(size_t index = 0; index < frames.size(); ++index)
			{
				if(masks[index].constScanLine(y)[x * 4 + 3] != 0)
					continue;
				const uchar * row = frames[index].first.constScanLine(y);
				for(int channel = 0; channel < 3; ++channel)
					values[channel].push_back(row[x * 4 + channel]);
			}
			if(values[0].size() < minimumMatchingFrames)
				continue;
			for(int channel = 0; channel < 3; ++channel)
			{
				std::vector<uchar> & channelValues = values[channel];
				const size_t middle = channelValues.size() / 2;
				std::nth_element(
					channelValues.begin(),
					channelValues.begin() + middle,
					channelValues.end()
				);
				if(channelValues.size() % 2 == 0)
				{
					const uchar upper = channelValues[middle];
					const uchar lower = *std::max_element(
						channelValues.begin(),
						channelValues.begin() + middle
					);
					output[x * 4 + channel] =
						static_cast<uchar>((lower + upper) / 2);
				}
				else
					output[x * 4 + channel] = channelValues[middle];
			}
			output[x * 4 + 3] = 255;
			backgroundKnown[static_cast<size_t>(y) * width + x] = 1;
		}
	}

	static constexpr std::array<int, 4> offsetX = {0, 1, 0, -1};
	static constexpr std::array<int, 4> offsetY = {-1, 0, 1, 0};
	std::vector<int> queue;
	queue.reserve(pixelCount);
	// Keep only the shared backdrop contour connected to the frame edge.
	const auto enqueue = [&](int index)
	{
		if(backgroundKnown[index] != 1)
			return;
		backgroundKnown[index] = 2;
		queue.push_back(index);
	};
	for(int x = 0; x < width; ++x)
	{
		enqueue(x);
		enqueue((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		enqueue(y * width);
		enqueue(y * width + width - 1);
	}
	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int index = queue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
		{
			const int neighborX = x + offsetX[neighborIndex];
			const int neighborY = y + offsetY[neighborIndex];
			if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
				continue;
			const int neighbor = neighborY * width + neighborX;
			if(backgroundKnown[neighbor] != 1)
				continue;
			backgroundKnown[neighbor] = 2;
			queue.push_back(neighbor);
		}
	}
	for(size_t index = 0; index < pixelCount; ++index)
	{
		if(backgroundKnown[index] == 2)
			continue;
		const int x = static_cast<int>(index % width);
		const int y = static_cast<int>(index / width);
		uchar * row = result.scanLine(y);
		row[x * 4] = 0;
		row[x * 4 + 1] = 0;
		row[x * 4 + 2] = 0;
		row[x * 4 + 3] = 0;
	}
	return result;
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

	const HighResMvp::SpecializedAnimation * sourceAnimation = nullptr;
	const HighResMvp::SpecializedAnimation * guideAnimation = nullptr;
	if(!context.loadAnimation
		|| !context.loadAnimation("source", sourceAnimation, error)
		|| !context.loadAnimation("guide", guideAnimation, error)
		|| sourceAnimation == nullptr
		|| guideAnimation == nullptr)
		return false;

	const QJsonObject data = metadata(context.metadataJson);
	const QJsonObject factions = data.value(QStringLiteral("factions")).toObject();
	const size_t targetFrame = mapping.target.frameIndex.value_or(0);
	const size_t maskFrame = static_cast<size_t>(
		data.value(QStringLiteral("sourceFrame")).toInt(
			static_cast<int>(targetFrame)
		)
	);
	const QString targetFrameKey = QString::number(maskFrame);
	const QJsonValue factionValue = factions.value(targetFrameKey);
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
	QImage factionBackground;
	if(factionValue.isDouble())
	{
		const int faction = factionValue.toInt();
		const auto cachedBackground =
			context.creatureBackgroundCache
				? context.creatureBackgroundCache->find(faction)
				: std::map<int, HighResMvp::DecodedImage>::const_iterator{};
		if(
			context.creatureBackgroundCache
			&& cachedBackground != context.creatureBackgroundCache->end()
		)
		{
			factionBackground = toQImage(cachedBackground->second);
		}
		else
		{
			std::vector<std::pair<QImage, QImage>> factionFrames;
			for(const auto & [frame, sourceLayer] : *sourceAnimation)
			{
				if(frame.first != 0)
					continue;
				const QJsonValue candidate = factions.value(QString::number(frame.second));
				if(!candidate.isDouble() || candidate.toInt() != faction)
					continue;
				const auto guideLayer = guideAnimation->find(frame);
				if(guideLayer == guideAnimation->end())
					continue;
				QImage highResolutionFrame;
				if(!upscaleImage(
					toQImage(sourceLayer.image),
					context,
					highResolutionFrame,
					error
				))
					return false;
				factionFrames.emplace_back(
					std::move(highResolutionFrame),
					toQImage(guideLayer->second.image)
				);
			}
			factionBackground = buildModalBackground(factionFrames);
			if(
				context.creatureBackgroundCache
				&& !factionBackground.isNull()
			)
			{
				HighResMvp::DecodedImage cachedImage;
				std::string cacheError;
				if(fromQImage(factionBackground, cachedImage, cacheError))
					context.creatureBackgroundCache->emplace(faction, std::move(cachedImage));
			}
		}
	}
	QImage highResolutionForegroundMask;
	if(!factionBackground.isNull())
	{
		highResolutionForegroundMask = InterfaceKeying::buildAlphaMask(
			highResolutionSource,
			factionBackground
		);
		if(!highResolutionForegroundMask.isNull())
		{
			highResolutionForegroundMask =
				InterfaceKeying::simplifyMainSilhouetteMask(
					highResolutionForegroundMask,
					highResolutionSource
				);
		}
	}

	const auto cutout = InterfaceKeying::buildGuideCutout(
		highResolutionSource,
		guideImage,
		factionBackground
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
				!highResolutionForegroundMask.isNull()
				&& !mergeAlphaMask(selected, highResolutionForegroundMask)
			)
			{
				error = "Failed to merge the high-resolution foreground into the cutout.";
				return false;
			}
			if(
				!highResolutionGuideMask.isNull()
				&& !mergeAlphaMask(selected, highResolutionGuideMask)
			)
			{
				error = "Failed to merge the guide silhouette into the cutout.";
				return false;
			}
			if(!factionBackground.isNull())
			{
				selected =
					InterfaceKeying::carveBackgroundLikePixelsOutsideGuide(
						selected,
						highResolutionGuideMask,
						selected,
						factionBackground
					);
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
		const QImage highResolutionMask = !highResolutionForegroundMask.isNull()
			? highResolutionForegroundMask
			: (cutout ? cutout->mask : QImage());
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
			if(!factionBackground.isNull())
			{
				mask = InterfaceKeying::carveBackgroundLikePixelsOutsideGuide(
					mask,
					highResolutionGuideMask,
					selected,
					factionBackground
				);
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
	const HighResMvp::SpecializedAnimation * sourceAnimation = nullptr;
	const HighResMvp::SpecializedAnimation * guideAnimation = nullptr;
	if(!context.loadAnimation
		|| !context.loadAnimation("source", sourceAnimation, error)
		|| !context.loadAnimation("guide", guideAnimation, error)
		|| sourceAnimation == nullptr
		|| guideAnimation == nullptr)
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
	const HighResMvp::SpecializedAnimation * sourceAnimation = nullptr;
	if(!context.loadAnimation
		|| !context.loadAnimation("source", sourceAnimation, error)
		|| sourceAnimation == nullptr)
		return false;
	HighResMvp::SpecializedFrame sourceFrame{0, 0};
	const auto sourceDefinition = std::find_if(
		mapping.sources.begin(),
		mapping.sources.end(),
		[](const HighResMvp::ManifestMappingSource & source)
		{
			return source.role == "source";
		}
	);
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
	if(source->second.paletteIndices.size()
		!= static_cast<size_t>(source->second.image.width)
			* source->second.image.height)
	{
		error = "FlagPort source palette indices are missing.";
		return false;
	}
	const QImage sourceImage = toQImage(source->second.image);
	const QImage guideImage = toQImage(guide.image);
	const QImage removalMask = HighResFlagPortMaskBuilder::build(
		sourceImage,
		source->second.paletteIndices,
		static_cast<int>(source->second.image.width),
		static_cast<int>(source->second.image.height),
		0,
		0,
		static_cast<int>(mapping.target.frameIndex.value_or(0))
	);
	const auto composition = HighResFlagPortComposer::composeForUpscaling(
		sourceImage,
		guideImage,
		removalMask
	);
	QImage x4Source;
	if(composition.image.isNull())
	{
		HighResMvp::DecodedImage upscaledGuide;
		if(!upscaleX4(guide.image, context, upscaledGuide, error))
			return false;
		x4Source = toQImage(upscaledGuide);
	}
	else
	{
		HighResMvp::DecodedImage native;
		HighResMvp::DecodedImage upscaled;
		if(!fromQImage(composition.image, native, error)
			|| !upscaleX4(native, context, upscaled, error))
			return false;
		x4Source = toQImage(upscaled);
	}
	const QImage x4 = resizeCentered(
		x4Source,
		guideImage.size() * 4
	);
	const QImage mask = HighResFlagPortComposer::buildOutputMask(
		guideImage,
		x4.size()
	);
	QImage masked = x4.convertToFormat(QImage::Format_RGBA8888);
	const QImage rgbaMask = mask.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < masked.height(); ++y)
	{
		uchar * row = masked.scanLine(y);
		const uchar * maskRow = rgbaMask.constScanLine(y);
		for(int x = 0; x < masked.width(); ++x)
			row[x * 4 + 3] = maskRow[x * 4 + 3];
	}
	return finalizeAtScale(
		masked,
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
	HighResMvp::DecodedImage native;
	HighResMvp::DecodedImage upscaled;
	if(!fromQImage(keyed, native, error)
		|| !upscaleX4(native, context, upscaled, error))
		return false;

	const QSize outputSize(
		sourceImage.width() * context.outputScale,
		sourceImage.height() * context.outputScale
	);
	const QImage denoised = ImageDenoiser::denoise(
		toQImage(upscaled).convertToFormat(QImage::Format_RGBA8888)
	);
	QImage resized = resizeCentered(denoised, outputSize);
	if(!contentMask.isNull())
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

		const QImage highResolutionBackground = toQImage(finalizedBackground);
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
	HighResMvp::DecodedImage upscaled;
	if(!upscaleX4(source.image, context, upscaled, error))
		return false;
	const QImage x4 = toQImage(upscaled);
	const QRect crop(
		operation->x * 4,
		operation->y * 4,
		operation->width * 4,
		operation->height * 4
	);
	if(!x4.rect().contains(crop))
	{
		error = "Crop-after-upscale rectangle is outside the image.";
		return false;
	}
	return finalizeAtScale(
		x4.copy(crop),
		QSize(operation->width, operation->height),
		context,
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
		|| algorithm == "special.crop-upscaled";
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
		if(mapping.processing.algorithm == "special.upscale-crop-fit")
			return processUpscaleCropFit(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.foreground")
			return processForeground(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.creature-small")
			return processCreatureSmall(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.spellint")
			return processSpellInt(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.flagport")
			return processFlagPort(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.hero-info-icons")
			return processHeroInfo(layers, context, output, error);
		if(mapping.processing.algorithm == "special.menu-keying")
			return processMenuKeying(mapping, layers, context, output, error);
		if(mapping.processing.algorithm == "special.crop-upscaled")
			return processCropUpscaled(mapping, layers, context, output, error);
		error = "Unknown specialized mapping algorithm '"
			+ mapping.processing.algorithm + "'.";
		return false;
	}
	catch(const std::exception & exception)
	{
		error = exception.what();
		return false;
	}
}
}
