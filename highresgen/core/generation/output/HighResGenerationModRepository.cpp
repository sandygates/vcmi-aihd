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

#include "../../../../lib/filesystem/CZipLoader.h"
#include "../../../../lib/texts/TextOperations.h"

#include <QMutex>
#include <QMutexLocker>
#include <QSet>

using namespace HighResGenerationInternal;

namespace
{
struct ArchiveResource
{
	QString archivePath;
	ResourcePath resource;
	std::string entry;
};

struct GeneratedArchiveIndex
{
	QString signature;
	QHash<QString, ArchiveResource> resources;
};

QString archiveResourceKey(const ResourcePath & resource)
{
	return QString::fromStdString(resource.getName())
		+ QLatin1Char('|')
		+ QString::number(static_cast<int>(resource.getType()));
}

ResourcePath resourcePathFromQString(const QString & value)
{
	return ResourcePath(value.toStdString());
}

QStringList generatedArchivePaths(const QDir & modRoot)
{
	QStringList paths;
	QDirIterator iterator(
		modRoot.absolutePath(),
		{QStringLiteral("content.zip"), QStringLiteral("Content.zip")},
		QDir::Files | QDir::NoSymLinks,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString path = QDir::cleanPath(iterator.next());
		const QString lower = path.toLower();
		if(lower.contains(QStringLiteral("/.work/"))
			|| lower.contains(QStringLiteral("/.cache/"))
			|| lower.contains(QStringLiteral("/.preview-cache/")))
		{
			continue;
		}
		paths.push_back(path);
	}
	paths.removeDuplicates();
	std::sort(paths.begin(), paths.end(), [](const QString & left, const QString & right)
	{
		return left.compare(right, Qt::CaseInsensitive) < 0;
	});
	return paths;
}

QString generatedArchiveSignature(const QStringList & paths)
{
	QString signature;
	for(const QString & path : paths)
	{
		const QFileInfo info(path);
		signature += QStringLiteral("%1|%2|%3;")
			.arg(path)
			.arg(info.size())
			.arg(info.lastModified().toMSecsSinceEpoch());
	}
	return signature;
}

std::shared_ptr<const GeneratedArchiveIndex> generatedArchiveIndex(const QDir & modRoot)
{
	static QMutex mutex;
	static std::map<QString, std::shared_ptr<const GeneratedArchiveIndex>> cache;
	static std::map<QString, qint64> lastCheckedAt;

	const QString key = modRoot.absolutePath();
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	{
		QMutexLocker locker(&mutex);
		const auto existing = cache.find(key);
		const auto lastChecked = lastCheckedAt.find(key);
		if(existing != cache.end()
			&& lastChecked != lastCheckedAt.end()
			&& now - lastChecked->second < 1000)
		{
			return existing->second;
		}
	}

	const QStringList paths = generatedArchivePaths(modRoot);
	const QString signature = generatedArchiveSignature(paths);
	{
		QMutexLocker locker(&mutex);
		const auto existing = cache.find(key);
		if(existing != cache.end() && existing->second->signature == signature)
		{
			lastCheckedAt[key] = now;
			return existing->second;
		}
	}

	auto index = std::make_shared<GeneratedArchiveIndex>();
	index->signature = signature;
	for(const QString & path : paths)
	{
		try
		{
			const boost::filesystem::path archivePath =
				TextOperations::Utf8TofilesystemPath(path.toUtf8().toStdString());
			ZipArchive archive(archivePath);
			for(const std::string & entry : archive.listFiles())
			{
				if(entry.empty() || entry.back() == '/')
					continue;
				const ResourcePath resource(entry);
				index->resources.insert(
					archiveResourceKey(resource),
					ArchiveResource{path, resource, entry}
				);
			}
		}
		catch(const std::exception & exception)
		{
			logGlobal->warn(
				"HD mod generation: failed to index %s: %s",
				path.toStdString(),
				exception.what()
			);
		}
	}

	QMutexLocker locker(&mutex);
	cache[key] = index;
	lastCheckedAt[key] = now;
	return index;
}

QString extractedArchiveResourcePath(
	const QDir & modRoot,
	const GeneratedArchiveIndex & index,
	const ArchiveResource & file
)
{
	const QFileInfo archiveInfo(file.archivePath);
	const QString modKey = QString::fromLatin1(
		QCryptographicHash::hash(
			modRoot.absolutePath().toUtf8(),
			QCryptographicHash::Sha1
		).toHex()
	);
	const QDir cacheRoot(pathToQString(
		VCMIDirs::get().userCachePath() / "highres-preview"
	));
	const QString cacheDirectory = cacheRoot.filePath(
		QStringLiteral("%1/%2-%3/%4")
			.arg(modKey)
			.arg(archiveInfo.lastModified().toMSecsSinceEpoch())
			.arg(archiveInfo.size())
			.arg(QString::fromLatin1(
				QCryptographicHash::hash(
					file.archivePath.toUtf8(),
					QCryptographicHash::Sha1
				).toHex()
			))
	);
	const QString path = QDir(cacheDirectory).filePath(
		QString::fromStdString(file.entry)
	);
	if(QFileInfo(path).isFile() && QFileInfo(path).size() > 0)
		return path;

	try
	{
		if(!QDir().mkpath(QFileInfo(path).absolutePath()))
			return {};
		const boost::filesystem::path archivePath =
			TextOperations::Utf8TofilesystemPath(file.archivePath.toUtf8().toStdString());
		ZipArchive archive(archivePath);
		const boost::filesystem::path destination =
			TextOperations::Utf8TofilesystemPath(
				cacheDirectory.toUtf8().toStdString()
			);
		if(!archive.extract(destination, file.entry))
			return {};
		if(QFileInfo(path).isFile())
			return path;
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to extract preview %s: %s",
			archiveResourceKey(file.resource).toStdString(),
			exception.what()
		);
		return {};
	}
	return {};
}

QStringList extractedAnimationPreviewPaths(
	const QDir & modRoot,
	const GeneratedArchiveIndex & index,
	const QString & archivePath,
	const QString & framePrefix
)
{
	QStringList paths;
	for(const ArchiveResource & file : index.resources)
	{
		if(file.archivePath.compare(archivePath, Qt::CaseInsensitive) != 0)
			continue;
		const QString resourceName = QString::fromStdString(file.resource.getName());
		if(file.resource.getType() != EResType::IMAGE
			|| !resourceName.startsWith(framePrefix, Qt::CaseInsensitive))
		{
			continue;
		}
		const QString path = extractedArchiveResourcePath(modRoot, index, file);
		if(!path.isEmpty())
			paths.push_back(path);
	}
	std::sort(paths.begin(), paths.end());
	return paths;
}
}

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
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const qint64 generationStart = ignoreGenerationVersion ? -1 : generatedModGenerationStart(modRoot);

	if(resource.getType() == EResType::IMAGE)
	{
		for(int scale : scales)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(relativePath.isEmpty())
				continue;

			const QString path = contentRoot.filePath(relativePath + ".PNG");
			const QFileInfo file(path);
			if(generatedFileIsComplete(file, generationStart))
			{
				++result.completedScales;
				result.previewPath = path;
				continue;
			}

			const auto archived = archiveIndex->resources.find(
				archiveResourceKey(resourcePathFromQString(relativePath + ".PNG"))
			);
			if(archived == archiveIndex->resources.end())
				continue;
			const QString extracted = extractedArchiveResourcePath(
				modRoot,
				*archiveIndex,
				archived.value()
			);
			if(extracted.isEmpty())
				continue;
			++result.completedScales;
			result.previewPath = extracted;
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
			else
			{
				const QString archiveLayoutPath =
					QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName);
				const auto archivedLayout = archiveIndex->resources.find(
					archiveResourceKey(resourcePathFromQString(archiveLayoutPath))
				);
				if(archivedLayout == archiveIndex->resources.end())
					continue;
				const QString framePrefix =
					QStringLiteral("SPRITES%1X/%2/").arg(scale).arg(baseName);
				const QStringList files = extractedAnimationPreviewPaths(
					modRoot,
					*archiveIndex,
					archivedLayout.value().archivePath,
					framePrefix
				);
				if(files.empty())
					continue;
				++result.completedScales;
				result.outputDirectory = QFileInfo(files.front()).absolutePath();
				result.previewPath = files.front();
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
	if(scales.empty())
		return false;

	const QDir modRoot(generatedModPath(algorithm));
	const QDir contentRoot(modRoot.filePath("content"));
	const qint64 generationStart = generatedModGenerationStart(modRoot);
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const auto fileComplete = [generationStart](const QString & path)
	{
		return generatedFileIsComplete(QFileInfo(path), generationStart);
	};
	const auto archiveComplete = [
		&archiveIndex
	](const QString & path)
	{
		return archiveIndex->resources.contains(
			archiveResourceKey(resourcePathFromQString(path))
		);
	};

	if(resource.getType() == EResType::IMAGE)
	{
		return std::all_of(
			scales.begin(),
			scales.end(),
			[&resource, &contentRoot, &fileComplete, &archiveComplete](int scale)
			{
				const QString relativePath = scaledResourcePath(resource, scale);
				if(relativePath.isEmpty())
					return false;
				const QString path = contentRoot.filePath(relativePath + ".PNG");
				return fileComplete(path)
					|| archiveComplete(relativePath + ".PNG");
			}
		);
	}

	if(resource.getType() == EResType::ANIMATION)
	{
		const QString baseName = animationBaseName(AnimationPath::fromResource(resource));
		return std::all_of(
			scales.begin(),
			scales.end(),
			[&baseName, &contentRoot, &fileComplete, &archiveComplete](int scale)
			{
				const QString relativePath =
					QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName);
				return fileComplete(contentRoot.filePath(relativePath))
					|| archiveComplete(relativePath);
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
	const QDir modRoot(generatedModPath(algorithm));
	const QDir contentRoot(modRoot.filePath("content"));
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const auto archiveSize = [
		&archiveIndex,
		&modRoot
	](const QString & path) -> qint64
	{
		const auto found = archiveIndex->resources.find(
			archiveResourceKey(resourcePathFromQString(path))
		);
		if(found == archiveIndex->resources.end())
			return qint64{0};
		const QString extracted = extractedArchiveResourcePath(
			modRoot,
			*archiveIndex,
			found.value()
		);
		return extracted.isEmpty() ? qint64{0} : QFileInfo(extracted).size();
	};
	qint64 size = 0;
	for(int scale : scales)
	{
		if(resource.getType() == EResType::IMAGE)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(!relativePath.isEmpty())
			{
				const QString path = relativePath + ".PNG";
				const qint64 looseSize = QFileInfo(contentRoot.filePath(path)).size();
				size += looseSize > 0 ? looseSize : archiveSize(path);
			}
		}
		else if(resource.getType() == EResType::ANIMATION)
		{
			const QString baseName = animationBaseName(AnimationPath::fromResource(resource));
			const QString layoutPath =
				QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName);
			const qint64 looseLayoutSize = QFileInfo(contentRoot.filePath(layoutPath)).size();
			size += looseLayoutSize > 0 ? looseLayoutSize : archiveSize(layoutPath);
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
			if(looseLayoutSize <= 0)
			{
				const QString framePrefix =
					QStringLiteral("SPRITES%1X/%2/").arg(scale).arg(baseName);
				for(const ArchiveResource & file : archiveIndex->resources)
				{
					const QString name = QString::fromStdString(file.resource.getName());
					if(file.resource.getType() == EResType::IMAGE
						&& name.startsWith(framePrefix, Qt::CaseInsensitive))
					{
						const QString extracted = extractedArchiveResourcePath(
							modRoot,
							*archiveIndex,
							file
						);
						if(!extracted.isEmpty())
							size += QFileInfo(extracted).size();
					}
				}
			}
		}
	}
	return size;
}
