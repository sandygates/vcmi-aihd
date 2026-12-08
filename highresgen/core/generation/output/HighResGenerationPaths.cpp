/*
 * HighResGenerationPaths.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"

using namespace HighResGenerationInternal;

bool HighResModGenerator::largerAnimationSource(
	const ResourcePath & resource,
	ResourcePath & source
)
{
	if(resource.getType() != EResType::ANIMATION)
		return false;

	// The larger atlas supplies image content; the target atlas still supplies frame layout.
	const std::string & name = resource.getName();
	if(const HighResForegroundComposer::Rule * rule = configuredForegroundRule(name))
	{
		source = ResourcePath(rule->source, EResType::ANIMATION);
		return true;
	}
	if(const AdventureFrameMappingConfig * mapping = adventureFrameMapping(resource))
	{
		source = mapping->source;
		return true;
	}
	if(const std::optional<ResourcePath> combatAnimation = adventureAnimationSource(resource))
	{
		source = *combatAnimation;
		return true;
	}
	if(name == "SPRITES/PSKIL32" || name == "SPRITES/PSKIL42")
	{
		// PSKIL42 artwork for knowledge and spell points is swapped relative to PSKILL.
		source = ResourcePath("SPRITES/PSKILL", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SECSK32")
	{
		source = ResourcePath("SPRITES/SECSK82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SECSKILL")
	{
		source = ResourcePath("SPRITES/SECSK82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/UN32")
	{
		if(!unSpecialtyFrameMappings().frames.empty())
			return false;
		source = ResourcePath("SPRITES/UN44", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/CPRSMALL")
	{
		source = ResourcePath("SPRITES/TWCRPORT", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/RESOURCE" || name == "SPRITES/SMALRES")
	{
		source = ResourcePath("SPRITES/RESOUR82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SPELLINT")
	{
		source = ResourcePath("SPRITES/SPELLSCR", EResType::ANIMATION);
		return true;
	}
	return false;
}

QSize HighResModGenerator::outputSizeFor(const PreparedImage & prepared)
{
	return prepared.outputSize.isValid() ? prepared.outputSize : prepared.sourceSize;
}

bool HighResModGenerator::resizeSmooth(QImage & image, const QSize & targetSize) const
{
	if(image.isNull() || !targetSize.isValid())
		return false;
	if(image.size() == targetSize)
		return true;

	const double sourceAspect = static_cast<double>(image.width()) / image.height();
	const double targetAspect = static_cast<double>(targetSize.width()) / targetSize.height();
	QRect cropRect = image.rect();
	// Cropping first avoids a fractional intermediate height and matches width-first scaling followed by centered vertical crop.
	if(sourceAspect > targetAspect)
	{
		const int cropWidth = std::clamp(
			static_cast<int>(std::lround(image.height() * targetAspect)),
			1,
			image.width()
		);
		cropRect.setLeft((image.width() - cropWidth) / 2);
		cropRect.setWidth(cropWidth);
	}
	else if(sourceAspect < targetAspect)
	{
		const int cropHeight = std::clamp(
			static_cast<int>(std::lround(image.width() / targetAspect)),
			1,
			image.height()
		);
		cropRect.setTop((image.height() - cropHeight) / 2);
		cropRect.setHeight(cropHeight);
	}
	if(cropRect != image.rect())
		image = image.copy(cropRect);

	image = image.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	return !image.isNull();
}

QString HighResModGenerator::scaledResourcePath(const ResourcePath & resource, int scale)
{
	const QString name = QString::fromStdString(resource.getName());
	if(name.startsWith("DATA/"))
		return QStringLiteral("DATA%1X/%2").arg(scale).arg(name.mid(5));
	if(name.startsWith("SPRITES/"))
		return QStringLiteral("SPRITES%1X/%2").arg(scale).arg(name.mid(8));
	return {};
}

QString HighResModGenerator::animationBaseName(const AnimationPath & resource)
{
	QString name = QString::fromStdString(resource.getName());
	if(name.startsWith(QStringLiteral("SPRITES/")))
		name.remove(0, QStringLiteral("SPRITES/").size());
	return name;
}

QString HighResModGenerator::animationFrameFileName(size_t group, size_t frame)
{
	return QStringLiteral("%1_%2.PNG").arg(group, 3, 10, QChar('0')).arg(frame, 5, 10, QChar('0'));
}

QString HighResModGenerator::scaledAnimationDirectory(const AnimationPath & resource, int scale)
{
	return QStringLiteral("SPRITES%1X/%2").arg(scale).arg(animationBaseName(resource));
}

QString HighResModGenerator::relativeOutputPath(const PreparedImage & prepared, int scale) const
{
	if(prepared.type == PreparedImage::EType::STATIC_IMAGE)
	{
		const QString scaledPath = scaledResourcePath(prepared.resource, scale);
		return scaledPath.isEmpty() ? QString() : scaledPath + ".PNG";
	}

	return QStringLiteral("%1/%2")
		.arg(scaledAnimationDirectory(prepared.animation, scale))
		.arg(animationFrameFileName(prepared.group, prepared.frame));
}

QString HighResModGenerator::absoluteOutputPath(const PreparedImage & prepared, int scale) const
{
	const QString relativePath = relativeOutputPath(prepared, scale);
	if(relativePath.isEmpty() || finalModDir.isEmpty())
		return {};

	const QString contentRoot = QDir::cleanPath(QDir(finalModDir).filePath("content"));
	const QString destination = QDir::cleanPath(QDir(contentRoot).filePath(relativePath));
	if(!destination.startsWith(contentRoot + '/', Qt::CaseInsensitive))
		return {};
	return destination;
}

bool HighResModGenerator::isOutputComplete(const PreparedImage & prepared, int scale) const
{
	if(regenerateOutdatedOutputs || generationStartedAt <= 0)
		return false;
	if(isHeroPortrait(prepared.category)
		&& (generatedModFaceRestoration < 0
			|| currentOptions.faceRestoration != (generatedModFaceRestoration != 0)))
		return false;

	const QString destination = absoluteOutputPath(prepared, scale);
	if(destination.isEmpty())
		return false;

	const QFileInfo file(destination);
	if(!generatedFileIsComplete(file, generationStartedAt))
		return false;
	const QSize outputSize = outputSizeFor(prepared);
	if(!destination.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) || !outputSize.isValid())
		return true;

	QImageReader reader(destination);
	reader.setDecideFormatFromContent(true);
	const QSize expectedSize(outputSize.width() * scale, outputSize.height() * scale);
	return reader.canRead() && reader.size() == expectedSize;
}

bool HighResModGenerator::areAllOutputsComplete(const PreparedImage & prepared) const
{
	return std::all_of(
		selectedScales.begin(),
		selectedScales.end(),
		[this, &prepared](int scale)
		{
			return isOutputComplete(prepared, scale);
		}
	);
}

namespace
{
QImage normalizeTransparentPixels(const QImage & image)
{
	if(!image.hasAlphaChannel())
		return image;

	QImage result = image.format() == QImage::Format_RGBA8888
		? image
		: image.convertToFormat(QImage::Format_RGBA8888);
	if(result.isNull())
		return image;

	bool needsNormalization = false;
	bool allOpaque = true;
	for(int y = 0; y < result.height(); ++y)
	{
		const uchar * row = result.constScanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			const uchar * pixel = row + x * 4;
			if(pixel[3] != 255)
				allOpaque = false;
			if(pixel[3] == 0 && (pixel[0] != 0 || pixel[1] != 0 || pixel[2] != 0))
				needsNormalization = true;
		}
	}

	if(allOpaque)
		return result.convertToFormat(QImage::Format_RGB888);
	if(!needsNormalization)
		return result;

	result.detach();
	for(int y = 0; y < result.height(); ++y)
	{
		uchar * row = result.scanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			uchar * pixel = row + x * 4;
			if(pixel[3] == 0)
				pixel[0] = pixel[1] = pixel[2] = 0;
		}
	}
	return result;
}
}

bool HighResModGenerator::writeImageAtomic(
	const QString & path,
	const QImage & image,
	int quantizationBits,
	qint64 & encodeNs,
	qint64 & commitNs
) const
{
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
		return false;

	QElapsedTimer writeTimer;
	writeTimer.start();
	QImageWriter writer(&file, "PNG");
	const QImage antialiased = HighResMask::antialiasAlphaEdges(image);
	if(!writer.write(ImageQuantizer::toBits(normalizeTransparentPixels(antialiased), quantizationBits)))
	{
		file.cancelWriting();
		return false;
	}
	encodeNs = writeTimer.nsecsElapsed();
	writeTimer.restart();
	const bool committed = file.commit();
	commitNs = writeTimer.nsecsElapsed();
	return committed;
}
