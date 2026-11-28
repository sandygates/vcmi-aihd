/*
 * HighResGenerationModRepository.cpp, part of VCMI engine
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

QString HighResModGenerator::modId(EAlgorithm algorithm)
{
	switch(algorithm)
	{
		case EAlgorithm::XBRZ:
			return QStringLiteral("hd-xbrz");
		case EAlgorithm::REALESRGAN:
			return QStringLiteral("hd-realesrgan");
		case EAlgorithm::DIFFBIR:
			return QStringLiteral("hd-diffbir");
		case EAlgorithm::DIFFBIR_STABLE:
			return QStringLiteral("hd-diffbir-stable");
	}
	return {};
}

QString HighResModGenerator::generatedModPath(EAlgorithm algorithm)
{
	const QString overridePath = qEnvironmentVariable("VCMI_HD_MOD_OUTPUT_DIR").trimmed();
	if(!overridePath.isEmpty())
		return QDir::cleanPath(QDir(overridePath).absolutePath());
	return pathToQString(VCMIDirs::get().userDataPath() / "Mods" / modId(algorithm).toStdString());
}

bool HighResModGenerator::isGeneratedModCurrent(EAlgorithm algorithm)
{
	return generatedModIsCurrent(QDir(generatedModPath(algorithm)));
}

QString HighResModGenerator::faceRestorationDeviceName(EFaceRestorationDevice device)
{
	switch(device)
	{
	case EFaceRestorationDevice::GPU:
		return GFPGANFaceRestorer::deviceName(GFPGANFaceRestorer::EDevice::GPU);
	case EFaceRestorationDevice::CPU:
		return GFPGANFaceRestorer::deviceName(GFPGANFaceRestorer::EDevice::CPU);
	case EFaceRestorationDevice::AUTO:
	default:
		return GFPGANFaceRestorer::deviceName(GFPGANFaceRestorer::EDevice::AUTO);
	}
}

HighResModGenerator::GeneratedResourceInfo
HighResModGenerator::generatedResourceInfo(const ResourcePath & resource, EAlgorithm algorithm, const std::vector<int> & scales, bool ignoreGenerationVersion)
{
	GeneratedResourceInfo result;
	const QDir modRoot(generatedModPath(algorithm));
	const QDir contentRoot(modRoot.filePath("content"));
	const qint64 generationStart = ignoreGenerationVersion ? -1 : generatedModGenerationStart(modRoot);
	if(!ignoreGenerationVersion && generationStart <= 0)
		return result;

	if(resource.getType() == EResType::IMAGE)
	{
		for(int scale : scales)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(relativePath.isEmpty())
				continue;

			const QString path = contentRoot.filePath(relativePath + ".PNG");
			const QFileInfo file(path);
			if(!generatedFileIsComplete(file, generationStart))
				continue;

			++result.completedScales;
			result.previewPath = path;
		}
	}
	else if(resource.getType() == EResType::ANIMATION)
	{
		const AnimationPath animation = AnimationPath::fromResource(resource);
		const QString baseName = animationBaseName(animation);
		for(int scale : scales)
		{
			const QString layoutPath = contentRoot.filePath(QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName));
			const QFileInfo layout(layoutPath);
			if(generatedFileIsComplete(layout, generationStart))
			{
				++result.completedScales;
				result.outputDirectory = contentRoot.filePath(QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName));
				const QFileInfoList files = QDir(result.outputDirectory).entryInfoList({"*.PNG"}, QDir::Files, QDir::Name);
				if(!files.empty())
					result.previewPath = files.front().absoluteFilePath();
			}
		}
	}

	result.generated = !scales.empty() && result.completedScales == static_cast<int>(scales.size()) && !result.previewPath.isEmpty();
	result.partial = result.completedScales > 0 && !result.generated;
	if(!result.previewPath.isEmpty())
	{
		QImageReader reader(result.previewPath);
		reader.setDecideFormatFromContent(true);
		result.resolution = reader.size();
	}
	return result;
}

bool HighResModGenerator::isResourceGenerated(
	const ResourcePath & resource, EAlgorithm algorithm, const std::vector<int> & scales
)
{
	const qint64 generationStart = generatedModGenerationStart(QDir(generatedModPath(algorithm)));
	if(scales.empty() || generationStart <= 0)
		return false;

	const QDir contentRoot(QDir(generatedModPath(algorithm)).filePath("content"));
	const auto fileComplete = [generationStart](const QString & path)
	{
		return generatedFileIsComplete(QFileInfo(path), generationStart);
	};

	if(resource.getType() == EResType::IMAGE)
	{
		return std::all_of(
			scales.begin(),
			scales.end(),
			[&resource, &contentRoot, &fileComplete](int scale)
			{
				const QString relativePath = scaledResourcePath(resource, scale);
				return !relativePath.isEmpty() && fileComplete(contentRoot.filePath(relativePath + ".PNG"));
			}
		);
	}

	if(resource.getType() == EResType::ANIMATION)
	{
		const QString baseName = animationBaseName(AnimationPath::fromResource(resource));
		return std::all_of(
			scales.begin(),
			scales.end(),
			[&baseName, &contentRoot, &fileComplete](int scale)
			{
				return fileComplete(contentRoot.filePath(QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName)));
			}
		);
	}
	return false;
}

bool HighResModGenerator::removeGeneratedResource(
	const ResourcePath & resource, EAlgorithm algorithm, const std::vector<int> & scales
)
{
	const QDir contentRoot(QDir(generatedModPath(algorithm)).filePath("content"));
	bool removed = false;
	for(int scale : scales)
	{
		if(resource.getType() == EResType::IMAGE)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(relativePath.isEmpty())
				continue;
			const QString path = contentRoot.filePath(relativePath + ".PNG");
			if(QFileInfo::exists(path) && QFile::remove(path))
				removed = true;
		}
		else if(resource.getType() == EResType::ANIMATION)
		{
			const QString baseName = animationBaseName(AnimationPath::fromResource(resource));
			const QString layoutPath = contentRoot.filePath(QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName));
			const QString outputDirectory = contentRoot.filePath(QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName));
			if(QFileInfo::exists(layoutPath) && QFile::remove(layoutPath))
				removed = true;
			if(QFileInfo(outputDirectory).isDir() && QDir(outputDirectory).removeRecursively())
				removed = true;
		}
	}
	return removed;
}

qint64 HighResModGenerator::generatedResourceSize(
	const ResourcePath & resource, EAlgorithm algorithm, const std::vector<int> & scales
)
{
	const QDir contentRoot(QDir(generatedModPath(algorithm)).filePath("content"));
	qint64 size = 0;
	for(int scale : scales)
	{
		if(resource.getType() == EResType::IMAGE)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(!relativePath.isEmpty())
				size += QFileInfo(contentRoot.filePath(relativePath + ".PNG")).size();
		}
		else if(resource.getType() == EResType::ANIMATION)
		{
			const QString baseName = animationBaseName(AnimationPath::fromResource(resource));
			size += QFileInfo(contentRoot.filePath(QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName))).size();
			QDirIterator iterator(
				contentRoot.filePath(QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName)),
				QDir::Files | QDir::NoSymLinks,
				QDirIterator::Subdirectories
			);
			while(iterator.hasNext())
			{
				iterator.next();
				size += iterator.fileInfo().size();
			}
		}
	}
	return size;
}
