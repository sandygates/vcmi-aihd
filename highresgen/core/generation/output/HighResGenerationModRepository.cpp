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

#include "../HighResAlgorithmCatalog.h"
#include "../inference/GFPGANFaceRestorer.h"
#include "../internal/HighResGenerationCommon.h"

#include "lib/filesystem/CZipLoader.h"
#include "lib/texts/TextOperations.h"

#include <QMutex>
#include <QMutexLocker>
#include <QDirIterator>
#include <QSet>
#include <QUuid>

using namespace HighResGenerationInternal;
using HighResGeneration::EAlgorithm;

namespace
{
struct ArchiveResource
{
	QString archivePath;
	ResourcePath resource;
	std::string entry;
	struct Scheme
	{
		EAlgorithm algorithm = EAlgorithm::REALESRGAN;
		bool valid = true;
	} scheme;
	qint64 modifiedAtMs = 0;
};

struct GeneratedArchiveIndex
{
	QString signature;
	QHash<QString, std::vector<ArchiveResource>> resources;
	/// Maps case-folded "sprites{scale}x/{base}" -> algorithm -> latest frame mtime (ms).
	QHash<QString, QHash<int, qint64>> animationFrameUpdatedAtMs;
};

qint64 dosDateTimeToLocalMs(uLong dosDateTime)
{
	const quint16 rawDate = static_cast<quint16>((dosDateTime >> 16) & 0xFFFFu);
	const quint16 rawTime = static_cast<quint16>(dosDateTime & 0xFFFFu);
	if((rawDate == 0 && rawTime == 0) || (rawDate == 0x0021u && rawTime == 0))
		return 0;
	const int year = 1980 + ((rawDate >> 9) & 0x7Fu);
	const int month = (rawDate >> 5) & 0x0Fu;
	const int day = rawDate & 0x1Fu;
	const int hour = (rawTime >> 11) & 0x1Fu;
	const int minute = (rawTime >> 5) & 0x3Fu;
	const int second = (rawTime & 0x1Fu) * 2;
	const QDate date(year, month, day);
	const QTime time(hour, minute, second);
	if(!date.isValid() || !time.isValid())
		return 0;
	return QDateTime(date, time).toMSecsSinceEpoch();
}

void assignZipFileInfoTimestamp(
	zip_fileinfo & fileInfo,
	const QDateTime & dateTime
)
{
	if(!dateTime.isValid())
		return;
	const QDateTime local = dateTime.toLocalTime();
	const QDate date = local.date();
	const QTime time = local.time();
	if(date.year() < 1980 || date.year() > 2107)
		return;
	fileInfo.dosDate = 0;
	fileInfo.tmz_date.tm_sec = time.second();
	fileInfo.tmz_date.tm_min = time.minute();
	fileInfo.tmz_date.tm_hour = time.hour();
	fileInfo.tmz_date.tm_mday = date.day();
	fileInfo.tmz_date.tm_mon = date.month() - 1;
	fileInfo.tmz_date.tm_year = date.year();
}

void recordAnimationFrameTimestamp(
	QHash<QString, QHash<int, qint64>> & frameMap,
	const QString & normalizedRelativePath,
	EAlgorithm algorithm,
	qint64 modifiedAtMs
)
{
	if(modifiedAtMs <= 0)
		return;
	if(!normalizedRelativePath.startsWith(QStringLiteral("SPRITES"), Qt::CaseInsensitive)
		|| !normalizedRelativePath.endsWith(QStringLiteral(".PNG"), Qt::CaseInsensitive))
	{
		return;
	}
	const int lastSlash = normalizedRelativePath.lastIndexOf(QLatin1Char('/'));
	if(lastSlash <= 0)
		return;
	const QString prefixKey = normalizedRelativePath.left(lastSlash).toCaseFolded();
	auto & byAlgorithm = frameMap[prefixKey];
	const int algorithmKey = static_cast<int>(algorithm);
	byAlgorithm[algorithmKey] = std::max(byAlgorithm.value(algorithmKey, 0), modifiedAtMs);
}

qint64 animationFrameUpdatedAt(
	const QHash<QString, QHash<int, qint64>> & frameMap,
	int scale,
	const QString & baseName,
	EAlgorithm expectedAlgorithm
)
{
	const QString prefixKey =
		QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName).toCaseFolded();
	const auto found = frameMap.constFind(prefixKey);
	if(found == frameMap.constEnd())
		return 0;
	return found.value().value(static_cast<int>(expectedAlgorithm), 0);
}

QMutex generatedArchiveCacheMutex;
std::map<QString, std::shared_ptr<const GeneratedArchiveIndex>> generatedArchiveCache;
std::map<QString, qint64> generatedArchiveLastCheckedAt;
std::map<QString, QStringList> generatedLooseContentDirCache;
std::map<QString, qint64> generatedLooseContentDirLastCheckedAt;

void invalidateGeneratedArchiveIndex(const QDir & modRoot)
{
	const QString key = modRoot.absolutePath();
	const QString packageKey = QStringLiteral("package|")
		+ QFileInfo(modRoot.filePath(QStringLiteral("content.zip")))
			  .absoluteFilePath();
	QMutexLocker locker(&generatedArchiveCacheMutex);
	generatedArchiveCache.erase(key);
	generatedArchiveLastCheckedAt.erase(key);
	generatedArchiveCache.erase(packageKey);
	generatedArchiveLastCheckedAt.erase(packageKey);
	generatedLooseContentDirCache.erase(key);
	generatedLooseContentDirLastCheckedAt.erase(key);
}
QString archiveResourceKey(const ResourcePath & resource)
{
	return QString::fromStdString(resource.getName()).toCaseFolded()
		+ QLatin1Char('|')
		+ QString::number(static_cast<int>(resource.getType()));
}

ArchiveResource::Scheme readGeneratedScheme(const QDir & directory)
{
	const QString path = directory.filePath(
		QString::fromLatin1(HighResGeneration::generatedSchemeMetadataFileName)
	);
	if(!QFileInfo::exists(path))
		return {};

	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return {EAlgorithm::REALESRGAN, false};
	QJsonParseError error{};
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
	if(error.error != QJsonParseError::NoError || !document.isObject())
		return {EAlgorithm::REALESRGAN, false};
	const auto algorithm = HighResGeneration::algorithmFromKey(
		document.object().value(QStringLiteral("algorithm")).toString()
	);
	if(!algorithm)
		return {EAlgorithm::REALESRGAN, false};
	return {*algorithm, true};
}

bool generatedSchemeMatches(
	const ArchiveResource::Scheme & scheme,
	EAlgorithm expected
)
{
	return scheme.valid && scheme.algorithm == expected;
}

struct ArchiveRemovalFilter
{
	QSet<QString> exactEntries;
	QStringList directoryPrefixes;

	bool matches(const QString & entry) const
	{
		const QString normalized = entry.toCaseFolded();
		if(exactEntries.contains(normalized))
			return true;
		return std::any_of(
			directoryPrefixes.begin(),
			directoryPrefixes.end(),
			[&normalized](const QString & prefix)
			{
				return normalized.startsWith(prefix);
			}
		);
	}
};

struct ArchiveRemovalOutcome
{
	bool success = false;
	bool changed = false;
	bool deleted = false;
	int removedEntries = 0;
	qint64 sizeBefore = 0;
	qint64 sizeAfter = 0;
	qint64 elapsedMs = 0;
};

QString temporarySiblingPath(const QString & path, const QString & tag)
{
	const QFileInfo info(path);
	QString result;
	do
	{
		result = info.dir().filePath(
			QStringLiteral(".%1-%2-%3")
				.arg(
					info.fileName(),
					tag,
					QUuid::createUuid().toString(QUuid::WithoutBraces)
				)
		);
	}
	while(QFileInfo::exists(result));
	return result;
}

QString currentArchiveEntryName(unzFile archive)
{
	unz_file_info64 info{};
	if(unzGetCurrentFileInfo64(archive, &info, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK)
		return {};
	QByteArray name(static_cast<int>(info.size_filename), '\0');
	if(unzGetCurrentFileInfo64(
		   archive,
		   &info,
		   name.data(),
		   static_cast<uLong>(name.size()),
		   nullptr,
		   0,
		   nullptr,
		   0
	   )
	   != UNZ_OK)
	{
		return {};
	}
	return QString::fromUtf8(name.constData(), name.size());
}

bool replaceArchiveFile(const QString & archivePath, const QString & temporaryPath)
{
	const QString backupPath = temporarySiblingPath(archivePath, QStringLiteral("backup"));
	if(backupPath.isEmpty())
		return false;
	if(!QFile::rename(archivePath, backupPath))
		return false;
	if(!QFile::rename(temporaryPath, archivePath))
	{
		QFile::rename(backupPath, archivePath);
		return false;
	}
	QFile::remove(backupPath);
	return true;
}

ArchiveRemovalOutcome removeEntriesFromArchive(
	const QString & archivePath,
	const ArchiveRemovalFilter & filter
)
{
	ArchiveRemovalOutcome outcome;
	QElapsedTimer timer;
	timer.start();
	const QFileInfo archiveInfo(archivePath);
	outcome.sizeBefore = archiveInfo.size();
	const QDateTime archiveModifiedAt = archiveInfo.lastModified();

	const boost::filesystem::path sourcePath =
		TextOperations::Utf8TofilesystemPath(archivePath.toUtf8().toStdString());
	CDefaultIOApi readApi;
#if MINIZIP_NEEDS_32BIT_FUNCS
	auto readApiStructure = readApi.getApiStructure32();
	unzFile source = unzOpen2(sourcePath.c_str(), &readApiStructure);
#else
	auto readApiStructure = readApi.getApiStructure();
	unzFile source = unzOpen2_64(sourcePath.c_str(), &readApiStructure);
#endif
	if(source == nullptr)
	{
		logGlobal->warn(
			"HD mod generation: failed to open archive for deletion %s",
			archivePath.toStdString()
		);
		outcome.elapsedMs = timer.elapsed();
		return outcome;
	}

	const auto closeSource = [&source]()
	{
		if(source != nullptr)
		{
			unzClose(source);
			source = nullptr;
		}
	};
	const auto fail = [
		&closeSource,
		&outcome,
		&timer
	](const QString & message, const QString & path)
	{
		logGlobal->warn(
			"HD mod generation: %s %s",
			message.toStdString(),
			path.toStdString()
		);
		closeSource();
		outcome.success = false;
		outcome.elapsedMs = timer.elapsed();
		return outcome;
	};

	bool changed = false;
	int remainingFiles = 0;
	int status = unzGoToFirstFile(source);
	while(status == UNZ_OK)
	{
		const QString entry = currentArchiveEntryName(source);
		if(entry.isEmpty())
			return fail(QStringLiteral("failed to read archive entry in"), archivePath);
		if(filter.matches(entry))
		{
			changed = true;
			++outcome.removedEntries;
		}
		else if(!entry.endsWith(QLatin1Char('/')))
			++remainingFiles;

		status = unzGoToNextFile(source);
	}
	if(status != UNZ_END_OF_LIST_OF_FILE)
		return fail(QStringLiteral("failed to scan archive"), archivePath);
	if(!changed)
	{
		closeSource();
		outcome.success = true;
		outcome.elapsedMs = timer.elapsed();
		return outcome;
	}
	if(remainingFiles == 0)
	{
		closeSource();
		if(QFile::remove(archivePath))
		{
			outcome.success = true;
			outcome.changed = true;
			outcome.deleted = true;
			outcome.sizeAfter = 0;
			outcome.elapsedMs = timer.elapsed();
			return outcome;
		}
		return fail(QStringLiteral("failed to delete empty image archive"), archivePath);
	}

	const QString temporaryPath = temporarySiblingPath(archivePath, QStringLiteral("rewrite"));
	if(temporaryPath.isEmpty())
		return fail(QStringLiteral("failed to allocate temporary archive for"), archivePath);

	const boost::filesystem::path targetPath =
		TextOperations::Utf8TofilesystemPath(temporaryPath.toUtf8().toStdString());
	CDefaultIOApi writeApi;
	auto writeApiStructure = writeApi.getApiStructure();
	zipFile target = zipOpen2_64(
		targetPath.c_str(),
		APPEND_STATUS_CREATE,
		nullptr,
		&writeApiStructure
	);
	if(target == nullptr)
	{
		QFile::remove(temporaryPath);
		return fail(QStringLiteral("failed to create temporary archive for"), archivePath);
	}

	bool copySucceeded = true;
	status = unzGoToFirstFile(source);
	while(status == UNZ_OK)
	{
		unz_file_info64 info{};
		QByteArray name(static_cast<int>(info.size_filename), '\0');
		if(unzGetCurrentFileInfo64(source, &info, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK)
		{
			copySucceeded = false;
			break;
		}
		name.resize(static_cast<int>(info.size_filename));
		if(unzGetCurrentFileInfo64(
			   source,
			   &info,
			   name.data(),
			   static_cast<uLong>(name.size()),
			   nullptr,
			   0,
			   nullptr,
			   0
		   )
		   != UNZ_OK)
		{
			copySucceeded = false;
			break;
		}
		const QString entry = QString::fromUtf8(name.constData(), name.size());
		if(!entry.isEmpty() && !filter.matches(entry))
		{
			zip_fileinfo fileInfo{};
			if(dosDateTimeToLocalMs(info.dosDate) > 0)
			{
				fileInfo.dosDate = info.dosDate;
				fileInfo.tmz_date.tm_sec = info.tmu_date.tm_sec;
				fileInfo.tmz_date.tm_min = info.tmu_date.tm_min;
				fileInfo.tmz_date.tm_hour = info.tmu_date.tm_hour;
				fileInfo.tmz_date.tm_mday = info.tmu_date.tm_mday;
				fileInfo.tmz_date.tm_mon = info.tmu_date.tm_mon;
				fileInfo.tmz_date.tm_year = info.tmu_date.tm_year;
			}
			else
			{
				assignZipFileInfoTimestamp(fileInfo, archiveModifiedAt);
			}
			fileInfo.internal_fa = info.internal_fa;
			fileInfo.external_fa = info.external_fa;
			if(zipOpenNewFileInZip4_64(
				   target,
				   name.constData(),
				   &fileInfo,
				   nullptr,
				   0,
				   nullptr,
				   0,
				   nullptr,
				   Z_DEFLATED,
				   Z_DEFAULT_COMPRESSION,
				   0,
				   -15,
				   9,
				   Z_DEFAULT_STRATEGY,
				   nullptr,
				   0,
				   20,
				   1 << 11,
				   0
			   )
			   != ZIP_OK)
			{
				copySucceeded = false;
				break;
			}

			if(!entry.endsWith(QLatin1Char('/')) && info.uncompressed_size > 0)
			{
				if(unzOpenCurrentFile(source) != UNZ_OK)
				{
					copySucceeded = false;
					break;
				}
				QByteArray data(static_cast<int>(info.uncompressed_size), '\0');
				int offset = 0;
				while(offset < data.size())
				{
					const int read = unzReadCurrentFile(
						source,
						data.data() + offset,
						static_cast<unsigned>(data.size() - offset)
					);
					if(read <= 0)
					{
						copySucceeded = false;
						break;
					}
					offset += read;
				}
				unzCloseCurrentFile(source);
				if(!copySucceeded)
					break;
				if(zipWriteInFileInZip(
					   target,
					   data.constData(),
					   static_cast<unsigned>(data.size())
				   )
				   != ZIP_OK)
				{
					copySucceeded = false;
					break;
				}
			}
			if(zipCloseFileInZip(target) != ZIP_OK)
			{
				copySucceeded = false;
				break;
			}
		}
		status = unzGoToNextFile(source);
	}
	if(status != UNZ_END_OF_LIST_OF_FILE)
		copySucceeded = false;

	closeSource();
	const int closeStatus = zipClose(target, nullptr);
	if(!copySucceeded || closeStatus != ZIP_OK)
	{
		QFile::remove(temporaryPath);
		logGlobal->warn(
			"HD mod generation: failed to rewrite archive %s",
			archivePath.toStdString()
		);
		outcome.elapsedMs = timer.elapsed();
		return outcome;
	}
	if(!replaceArchiveFile(archivePath, temporaryPath))
	{
		QFile::remove(temporaryPath);
		logGlobal->warn(
			"HD mod generation: failed to replace archive %s",
			archivePath.toStdString()
		);
		outcome.elapsedMs = timer.elapsed();
		return outcome;
	}
	outcome.success = true;
	outcome.changed = true;
	outcome.sizeAfter = QFileInfo(archivePath).size();
	outcome.elapsedMs = timer.elapsed();
	return outcome;
}

ResourcePath resourcePathFromQString(const QString & value)
{
	return ResourcePath(value.toStdString());
}

const ArchiveResource * generatedArchiveResource(
	const GeneratedArchiveIndex & index,
	const ResourcePath & resource,
	EAlgorithm expectedAlgorithm
)
{
	const auto entries = index.resources.constFind(
		archiveResourceKey(resource)
	);
	if(entries == index.resources.constEnd())
		return nullptr;
	for(const ArchiveResource & candidate : entries.value())
	{
		if(generatedSchemeMatches(candidate.scheme, expectedAlgorithm))
			return &candidate;
	}
	return nullptr;
}

const ArchiveResource * generatedArchiveResource(
	const GeneratedArchiveIndex & index,
	const QString & path,
	EAlgorithm expectedAlgorithm
)
{
	return generatedArchiveResource(
		index,
		resourcePathFromQString(path),
		expectedAlgorithm
	);
}

QStringList generatedAnimationBases(const ResourcePath & resource)
{
	QString fullName = QString::fromStdString(resource.getName());
	if(fullName.startsWith(QStringLiteral("SPRITES/"), Qt::CaseInsensitive))
		fullName = fullName.mid(8);
	if(fullName.endsWith(QStringLiteral(".DEF"), Qt::CaseInsensitive))
		fullName.chop(4);

	QStringList result{fullName};
	QString shortName = QString::fromStdString(
		AnimationPath::fromResource(resource).getName()
	);
	const int separator = shortName.lastIndexOf(QLatin1Char('/'));
	if(separator >= 0)
		shortName = shortName.mid(separator + 1);
	if(shortName != fullName)
		result.push_back(shortName);
	return result;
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

struct GeneratedArchiveRemovalSummary
{
	bool changed = false;
	int rewrittenArchives = 0;
	int deletedArchives = 0;
	int removedEntries = 0;
	bool modJsonDeleted = false;
};

GeneratedArchiveRemovalSummary removeEntriesFromGeneratedArchives(
	const QDir & modRoot,
	const ArchiveRemovalFilter & filter,
	EAlgorithm expectedAlgorithm,
	const std::function<void(const QString &, const ArchiveRemovalOutcome &)> & log = {}
)
{
	GeneratedArchiveRemovalSummary summary;
	for(const QString & archivePath : generatedArchivePaths(modRoot))
	{
		const ArchiveResource::Scheme scheme = readGeneratedScheme(
			QFileInfo(archivePath).absoluteDir()
		);
		if(!generatedSchemeMatches(scheme, expectedAlgorithm))
			continue;
		const ArchiveRemovalOutcome outcome = removeEntriesFromArchive(archivePath, filter);
		if(outcome.changed)
		{
			summary.changed = true;
			summary.removedEntries += outcome.removedEntries;
			invalidateGeneratedArchiveIndex(
				QFileInfo(archivePath).absoluteDir()
			);
			if(outcome.deleted)
				++summary.deletedArchives;
			else
				++summary.rewrittenArchives;
		}
		if(log)
			log(archivePath, outcome);
	}
	if(summary.changed)
		invalidateGeneratedArchiveIndex(modRoot);
	if(summary.deletedArchives == 0 || !generatedArchivePaths(modRoot).empty())
		return summary;

	const QString modJsonPath = modRoot.filePath(QStringLiteral("mod.json"));
	if(QFileInfo::exists(modJsonPath) && QFile::remove(modJsonPath))
	{
		summary.modJsonDeleted = true;
		logGlobal->info(
			"HD mod generation: deleted mod metadata %s",
			modJsonPath.toStdString()
		);
	}
	return summary;
}

QString generatedArchiveSignature(const QStringList & paths)
{
	QString signature;
	for(const QString & path : paths)
	{
		const QFileInfo info(path);
		const QFileInfo scheme(
			QDir(info.absolutePath()).filePath(
				QString::fromLatin1(
					HighResGeneration::generatedSchemeMetadataFileName
				)
			)
		);
		signature += QStringLiteral("%1|%2|%3|%4|%5|%6;")
			.arg(path)
			.arg(info.size())
			.arg(info.lastModified().toMSecsSinceEpoch())
			.arg(scheme.exists() ? 1 : 0)
			.arg(scheme.exists() ? scheme.size() : 0)
			.arg(
				scheme.exists()
					? scheme.lastModified().toMSecsSinceEpoch()
					: 0
			);
	}
	return signature;
}

std::shared_ptr<const GeneratedArchiveIndex> generatedArchiveIndexForPaths(
	const QString & key,
	const QStringList & paths
)
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	{
		QMutexLocker locker(&generatedArchiveCacheMutex);
		const auto existing = generatedArchiveCache.find(key);
		const auto lastChecked = generatedArchiveLastCheckedAt.find(key);
		if(existing != generatedArchiveCache.end()
			&& lastChecked != generatedArchiveLastCheckedAt.end()
			&& now - lastChecked->second < 1000)
		{
			return existing->second;
		}
	}

	const QString signature = generatedArchiveSignature(paths);
	{
		QMutexLocker locker(&generatedArchiveCacheMutex);
		const auto existing = generatedArchiveCache.find(key);
		if(existing != generatedArchiveCache.end() && existing->second->signature == signature)
		{
			generatedArchiveLastCheckedAt[key] = now;
			return existing->second;
		}
	}

	auto index = std::make_shared<GeneratedArchiveIndex>();
	index->signature = signature;
	for(const QString & path : paths)
	{
		try
		{
			const QFileInfo archiveInfo(path);
			const qint64 archiveModifiedAtMs =
				archiveInfo.lastModified().toMSecsSinceEpoch();
			const ArchiveResource::Scheme scheme = readGeneratedScheme(
				archiveInfo.absolutePath()
			);
			const boost::filesystem::path archivePath =
				TextOperations::Utf8TofilesystemPath(path.toUtf8().toStdString());
			CDefaultIOApi readApi;
#if MINIZIP_NEEDS_32BIT_FUNCS
			auto readApiStructure = readApi.getApiStructure32();
			unzFile archive = unzOpen2(archivePath.c_str(), &readApiStructure);
#else
			auto readApiStructure = readApi.getApiStructure();
			unzFile archive = unzOpen2_64(archivePath.c_str(), &readApiStructure);
#endif
			if(archive == nullptr)
				throw std::runtime_error("Failed to open zip archive.");

			struct ArchiveCloser
			{
				unzFile handle = nullptr;
				~ArchiveCloser()
				{
					if(handle != nullptr)
						unzClose(handle);
				}
			} closer{archive};

			int status = unzGoToFirstFile(archive);
			while(status == UNZ_OK)
			{
				unz_file_info64 info{};
				if(unzGetCurrentFileInfo64(
					   archive,
					   &info,
					   nullptr,
					   0,
					   nullptr,
					   0,
					   nullptr,
					   0
				   )
				   != UNZ_OK)
				{
					throw std::runtime_error("Failed to read zip entry info.");
				}
				std::string entry(static_cast<size_t>(info.size_filename), '\0');
				if(!entry.empty()
					&& unzGetCurrentFileInfo64(
						   archive,
						   &info,
						   entry.data(),
						   static_cast<uLong>(entry.size()),
						   nullptr,
						   0,
						   nullptr,
						   0
					   )
					   != UNZ_OK)
				{
					throw std::runtime_error("Failed to read zip entry name.");
				}
				if(!entry.empty() && entry.back() != '/')
				{
					qint64 entryModifiedAtMs = dosDateTimeToLocalMs(info.dosDate);
					if(entryModifiedAtMs <= 0)
						entryModifiedAtMs = archiveModifiedAtMs;
					const ResourcePath resource(entry);
					index->resources[archiveResourceKey(resource)].push_back(
						ArchiveResource{
							path,
							resource,
							entry,
							scheme,
							entryModifiedAtMs,
						}
					);
					if(scheme.valid)
					{
						QString normalizedEntry = QString::fromUtf8(entry.c_str(), static_cast<int>(entry.size()));
						normalizedEntry.replace(QLatin1Char('\\'), QLatin1Char('/'));
						recordAnimationFrameTimestamp(
							index->animationFrameUpdatedAtMs,
							normalizedEntry,
							scheme.algorithm,
							entryModifiedAtMs
						);
					}
				}
				status = unzGoToNextFile(archive);
			}
			if(status != UNZ_END_OF_LIST_OF_FILE)
				throw std::runtime_error("Failed to iterate zip archive entries.");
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

	QMutexLocker locker(&generatedArchiveCacheMutex);
	generatedArchiveCache[key] = index;
	generatedArchiveLastCheckedAt[key] = now;
	return index;
}

std::shared_ptr<const GeneratedArchiveIndex> generatedArchiveIndex(const QDir & modRoot)
{
	const QString key = modRoot.absolutePath();
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	{
		QMutexLocker locker(&generatedArchiveCacheMutex);
		const auto existing = generatedArchiveCache.find(key);
		const auto lastChecked = generatedArchiveLastCheckedAt.find(key);
		if(existing != generatedArchiveCache.end()
			&& lastChecked != generatedArchiveLastCheckedAt.end()
			&& now - lastChecked->second < 1000)
		{
			return existing->second;
		}
	}
	return generatedArchiveIndexForPaths(
		key,
		generatedArchivePaths(modRoot)
	);
}

std::shared_ptr<const GeneratedArchiveIndex> generatedPackageArchiveIndex(
	const QDir & modRoot
)
{
	const QString packagePath = QFileInfo(
		modRoot.filePath(QStringLiteral("content.zip"))
	).absoluteFilePath();
	if(!QFileInfo::exists(packagePath))
		return {};
	return generatedArchiveIndexForPaths(
		QStringLiteral("package|") + packagePath,
		{packagePath}
	);
}

struct GeneratedOutputSnapshot
{
	QDir modRoot;
	QDir contentRoot;
	qint64 generationStart = -1;
	ArchiveResource::Scheme scheme;
	std::shared_ptr<const GeneratedArchiveIndex> archiveIndex;
	QHash<QString, QHash<int, qint64>> looseContentModifiedAtMs;
	QHash<QString, QHash<int, qint64>> looseAnimationFrameUpdatedAtMs;
};

struct GeneratedLooseContentDirectory
{
	QDir modDirectory;
	QDir contentDirectory;
	ArchiveResource::Scheme scheme;
};

std::vector<GeneratedLooseContentDirectory> generatedLooseContentDirectories(
	const QDir & modRoot
)
{
	std::vector<GeneratedLooseContentDirectory> result;
	const QString rootPath = QDir::cleanPath(modRoot.absolutePath());
	QDirIterator iterator(
		rootPath,
		{QStringLiteral("content")},
		QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString contentPath = QDir::cleanPath(iterator.next());
		const QString lower = contentPath.toLower();
		if(lower.contains(QStringLiteral("/.work/"))
			|| lower.contains(QStringLiteral("/.cache/"))
			|| lower.contains(QStringLiteral("/.preview-cache/")))
		{
			continue;
		}
		const QDir modDirectory = QFileInfo(contentPath).dir();
		if(QDir::cleanPath(modDirectory.absolutePath())
				.compare(rootPath, Qt::CaseInsensitive)
			== 0)
		{
			continue;
		}
		const QString schemePath = modDirectory.filePath(
			QString::fromLatin1(
				HighResGeneration::generatedSchemeMetadataFileName
			)
		);
		if(!QFileInfo::exists(schemePath))
			continue;
		const ArchiveResource::Scheme scheme = readGeneratedScheme(modDirectory);
		if(!scheme.valid)
			continue;
		result.push_back({
			modDirectory,
			QDir(contentPath),
			scheme,
		});
	}
	return result;
}

const GeneratedLooseContentDirectory * findGeneratedLooseResourceDirectory(
	const std::vector<GeneratedLooseContentDirectory> & directories,
	const QString & relativePath,
	EAlgorithm expectedAlgorithm,
	qint64 generationStart
)
{
	for(const GeneratedLooseContentDirectory & directory : directories)
	{
		if(!generatedSchemeMatches(directory.scheme, expectedAlgorithm))
			continue;
		if(generatedFileIsComplete(
			   QFileInfo(directory.contentDirectory.filePath(relativePath)),
			   generationStart
		   ))
		{
			return &directory;
		}
	}
	return nullptr;
}

using GeneratedOutputSnapshotCache =
	std::map<QString, std::shared_ptr<const GeneratedOutputSnapshot>>;

std::shared_ptr<const GeneratedOutputSnapshot> generatedOutputSnapshot(
	const QDir & modRoot,
	GeneratedOutputSnapshotCache & cache
)
{
	const QDir root(modRoot.absolutePath());
	const QString key = root.absolutePath();
	const auto cached = cache.find(key);
	if(cached != cache.end())
		return cached->second;

	auto snapshot = std::make_shared<GeneratedOutputSnapshot>();
	snapshot->modRoot = root;
	snapshot->contentRoot = QDir(root.filePath(QStringLiteral("content")));
	snapshot->generationStart = generatedModGenerationStart(root);
	snapshot->scheme = readGeneratedScheme(root.absolutePath());
	snapshot->archiveIndex = generatedArchiveIndex(root);
	for(const GeneratedLooseContentDirectory & loose :
		generatedLooseContentDirectories(root))
	{
		QDirIterator files(
			loose.contentDirectory.absolutePath(),
			QDir::Files | QDir::NoSymLinks,
			QDirIterator::Subdirectories
		);
		while(files.hasNext())
		{
			const QString absolutePath = QDir::cleanPath(files.next());
			const QString relativePath =
				loose.contentDirectory.relativeFilePath(absolutePath);
			if(relativePath.isEmpty() || relativePath.startsWith(QStringLiteral("..")))
				continue;
			const QString suffix = QFileInfo(relativePath).suffix().toLower();
			if(suffix != QStringLiteral("png") && suffix != QStringLiteral("json"))
				continue;
			const QFileInfo fileInfo = files.fileInfo();
			const qint64 modifiedAtMs = fileInfo.lastModified().toMSecsSinceEpoch();
			const ResourcePath resource(relativePath.toStdString());
			auto & byAlgorithm =
				snapshot->looseContentModifiedAtMs[archiveResourceKey(resource)];
			const int algorithmKey = static_cast<int>(loose.scheme.algorithm);
			byAlgorithm[algorithmKey] =
				std::max(byAlgorithm.value(algorithmKey, 0), modifiedAtMs);
			if(suffix == QStringLiteral("png"))
			{
				recordAnimationFrameTimestamp(
					snapshot->looseAnimationFrameUpdatedAtMs,
					QDir::fromNativeSeparators(relativePath),
					loose.scheme.algorithm,
					modifiedAtMs
				);
			}
		}
	}
	cache.emplace(key, snapshot);
	return snapshot;
}

bool generatedSnapshotArchiveEntry(
	const GeneratedOutputSnapshot & snapshot,
	const QString & path,
	EAlgorithm expectedAlgorithm,
	qint64 & modifiedAtMs
)
{
	const ArchiveResource * archived = generatedArchiveResource(
		*snapshot.archiveIndex,
		path,
		expectedAlgorithm
	);
	if(archived == nullptr)
		return false;
	modifiedAtMs = std::max(modifiedAtMs, archived->modifiedAtMs);
	return true;
}

bool generatedSnapshotLooseEntry(
	const GeneratedOutputSnapshot & snapshot,
	const QString & path,
	EAlgorithm expectedAlgorithm,
	qint64 & modifiedAtMs
)
{
	const ResourcePath resource = resourcePathFromQString(path);
	const auto entries = snapshot.looseContentModifiedAtMs.constFind(
		archiveResourceKey(resource)
	);
	if(entries == snapshot.looseContentModifiedAtMs.constEnd())
		return false;
	const auto algorithmEntry =
		entries.value().constFind(static_cast<int>(expectedAlgorithm));
	if(algorithmEntry == entries.value().constEnd())
		return false;
	modifiedAtMs = std::max(modifiedAtMs, algorithmEntry.value());
	return true;
}

bool generatedResourceInSnapshot(
	const GeneratedOutputSnapshot & snapshot,
	const ResourcePath & resource,
	int scale,
	const QString & imageRelativePath,
	EAlgorithm expectedAlgorithm,
	qint64 & updatedAtMs
)
{
	if(resource.getType() == EResType::IMAGE)
	{
		if(imageRelativePath.isEmpty())
			return false;
		const QString entryPath = imageRelativePath + QStringLiteral(".PNG");
		bool found = false;
		if(generatedSchemeMatches(snapshot.scheme, expectedAlgorithm))
		{
			const QFileInfo file(snapshot.contentRoot.filePath(entryPath));
			if(generatedFileIsComplete(file, snapshot.generationStart))
			{
				found = true;
				updatedAtMs = std::max(
					updatedAtMs,
					file.lastModified().toMSecsSinceEpoch()
				);
			}
		}
		if(generatedSnapshotArchiveEntry(
			   snapshot,
			   entryPath,
			   expectedAlgorithm,
			   updatedAtMs
		   ))
		{
			found = true;
		}
		if(generatedSnapshotLooseEntry(
			   snapshot,
			   entryPath,
			   expectedAlgorithm,
			   updatedAtMs
		   ))
		{
			found = true;
		}
		return found;
	}

	if(resource.getType() == EResType::ANIMATION)
	{
		const QStringList baseNames = generatedAnimationBases(resource);
		bool found = false;
		for(const QString & baseName : baseNames)
		{
			const QString relativePath =
				QStringLiteral("SPRITES%1X/%2.JSON")
					.arg(scale)
					.arg(baseName);
			if(generatedSchemeMatches(snapshot.scheme, expectedAlgorithm))
			{
				const QFileInfo layout(snapshot.contentRoot.filePath(relativePath));
				if(generatedFileIsComplete(layout, snapshot.generationStart))
				{
					found = true;
					updatedAtMs = std::max(
						updatedAtMs,
						layout.lastModified().toMSecsSinceEpoch()
					);
					const QFileInfo framesDir(
						snapshot.contentRoot.filePath(
							QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName)
						)
					);
					if(framesDir.exists())
					{
						updatedAtMs = std::max(
							updatedAtMs,
							framesDir.lastModified().toMSecsSinceEpoch()
						);
					}
				}
			}
			if(generatedSnapshotArchiveEntry(
				   snapshot,
				   relativePath,
				   expectedAlgorithm,
				   updatedAtMs
			   ))
			{
				found = true;
				updatedAtMs = std::max(
					updatedAtMs,
					animationFrameUpdatedAt(
						snapshot.archiveIndex->animationFrameUpdatedAtMs,
						scale,
						baseName,
						expectedAlgorithm
					)
				);
			}
			if(generatedSnapshotLooseEntry(
				   snapshot,
				   relativePath,
				   expectedAlgorithm,
				   updatedAtMs
			   ))
			{
				found = true;
				updatedAtMs = std::max(
					updatedAtMs,
					animationFrameUpdatedAt(
						snapshot.looseAnimationFrameUpdatedAtMs,
						scale,
						baseName,
						expectedAlgorithm
					)
				);
			}
		}
		return found;
	}
	return false;
}

bool generatedPackagedResourceInArchive(
	const GeneratedArchiveIndex * packageArchiveIndex,
	const ResourcePath & resource,
	int scale,
	const QString & imageRelativePath,
	EAlgorithm expectedAlgorithm,
	qint64 * updatedAtMs = nullptr
)
{
	if(packageArchiveIndex == nullptr)
		return false;
	const auto archiveEntry = [
		packageArchiveIndex,
		expectedAlgorithm
	](const QString & path) -> const ArchiveResource *
	{
		return generatedArchiveResource(
			*packageArchiveIndex,
			path,
			expectedAlgorithm
		);
	};
	if(resource.getType() == EResType::IMAGE)
	{
		if(imageRelativePath.isEmpty())
			return false;
		const ArchiveResource * archived = archiveEntry(
			imageRelativePath + QStringLiteral(".PNG")
		);
		if(archived == nullptr)
			return false;
		if(updatedAtMs != nullptr)
			*updatedAtMs = std::max(*updatedAtMs, archived->modifiedAtMs);
		return true;
	}
	if(resource.getType() == EResType::ANIMATION)
	{
		const QStringList baseNames = generatedAnimationBases(resource);
		bool found = false;
		for(const QString & baseName : baseNames)
		{
			const ArchiveResource * archived = archiveEntry(
				QStringLiteral("SPRITES%1X/%2.JSON")
					.arg(scale)
					.arg(baseName)
			);
			if(archived != nullptr)
			{
				found = true;
				if(updatedAtMs != nullptr)
				{
					*updatedAtMs = std::max(*updatedAtMs, archived->modifiedAtMs);
					*updatedAtMs = std::max(
						*updatedAtMs,
						animationFrameUpdatedAt(
							packageArchiveIndex->animationFrameUpdatedAtMs,
							scale,
							baseName,
							expectedAlgorithm
						)
					);
				}
			}
		}
		return found;
	}
	return false;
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
	for(const auto & files : index.resources)
	{
		for(const ArchiveResource & file : files)
		{
			if(file.archivePath.compare(archivePath, Qt::CaseInsensitive) != 0)
				continue;
			const QString resourceName = QString::fromStdString(
				file.resource.getName()
			);
			if(file.resource.getType() != EResType::IMAGE
				|| !resourceName.startsWith(framePrefix, Qt::CaseInsensitive))
			{
				continue;
			}
			const QString path = extractedArchiveResourcePath(
				modRoot,
				index,
				file
			);
			if(!path.isEmpty())
				paths.push_back(path);
		}
	}
	std::sort(paths.begin(), paths.end());
	return paths;
}

QStringList cachedLooseContentDirectories(const QDir & modRoot)
{
	const QString key = modRoot.absolutePath();
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	{
		QMutexLocker locker(&generatedArchiveCacheMutex);
		const auto existing = generatedLooseContentDirCache.find(key);
		const auto lastChecked = generatedLooseContentDirLastCheckedAt.find(key);
		if(existing != generatedLooseContentDirCache.end()
			&& lastChecked != generatedLooseContentDirLastCheckedAt.end()
			&& now - lastChecked->second < 1000)
		{
			return existing->second;
		}
	}

	QStringList result;
	for(const GeneratedLooseContentDirectory & loose :
		generatedLooseContentDirectories(modRoot))
	{
		result.push_back(loose.contentDirectory.absolutePath());
	}

	QMutexLocker locker(&generatedArchiveCacheMutex);
	generatedLooseContentDirCache[key] = result;
	generatedLooseContentDirLastCheckedAt[key] = now;
	return result;
}
}

QString HighResModGenerator::modId(EAlgorithm algorithm)
{
	Q_UNUSED(algorithm);
	// Data generation shares ai-hd so categories can select schemes independently.
	return ::HighResGeneration::algorithmModId(EAlgorithm::REALESRGAN);
}

QString HighResModGenerator::generatedModPath(EAlgorithm algorithm)
{
	const QString overridePath = qEnvironmentVariable("VCMI_HD_MOD_OUTPUT_DIR").trimmed();
	if(!overridePath.isEmpty())
		return QDir::cleanPath(QDir(overridePath).absolutePath());
	return pathToQString(VCMIDirs::get().userDataPath() / "Mods" / modId(algorithm).toStdString());
}

void HighResModGenerator::invalidateGeneratedCache(const QString & outputModPath)
{
	if(outputModPath.isEmpty())
		return;
	const QDir root(outputModPath);
	invalidateGeneratedArchiveIndex(root);
	QDirIterator directories(
		root.absolutePath(),
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories
	);
	while(directories.hasNext())
		invalidateGeneratedArchiveIndex(QDir(directories.next()));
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
HighResModGenerator::generatedResourceInfo(
	const ResourcePath & resource,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	bool ignoreGenerationVersion,
	const QString & outputModPath
)
{
	GeneratedResourceInfo result;
	const QDir modRoot(
		outputModPath.isEmpty() ? generatedModPath(algorithm) : QDir(outputModPath)
	);
	const QDir contentRoot(modRoot.filePath("content"));
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const qint64 generationStart = ignoreGenerationVersion ? -1 : generatedModGenerationStart(modRoot);
	const ArchiveResource::Scheme rootScheme = readGeneratedScheme(
		modRoot.absolutePath()
	);
	const auto looseDirectories = generatedLooseContentDirectories(modRoot);

	if(resource.getType() == EResType::IMAGE)
	{
		for(int scale : scales)
		{
			const QString relativePath = scaledResourcePath(resource, scale);
			if(relativePath.isEmpty())
				continue;

			const QString path = contentRoot.filePath(relativePath + ".PNG");
			const QFileInfo file(path);
			if(
				generatedSchemeMatches(rootScheme, algorithm)
				&& generatedFileIsComplete(file, generationStart)
			)
			{
				++result.completedScales;
				result.previewPath = path;
				result.targetDirectory = modRoot.absolutePath();
				result.updatedAtMs = std::max(
					result.updatedAtMs,
					file.lastModified().toMSecsSinceEpoch()
				);
				continue;
			}

			const QString imageEntry = relativePath + QStringLiteral(".PNG");
			const ArchiveResource * archived = generatedArchiveResource(
				*archiveIndex,
				imageEntry,
				algorithm
			);
			if(archived != nullptr)
			{
				const QString extracted = extractedArchiveResourcePath(
					modRoot,
					*archiveIndex,
					*archived
				);
				if(!extracted.isEmpty())
				{
					++result.completedScales;
					result.previewPath = extracted;
					result.targetDirectory = QFileInfo(
						archived->archivePath
					).absolutePath();
					result.updatedAtMs = std::max(
						result.updatedAtMs,
						archived->modifiedAtMs
					);
					continue;
				}
			}
			if(const GeneratedLooseContentDirectory * loose =
				   findGeneratedLooseResourceDirectory(
					   looseDirectories,
					   imageEntry,
					   algorithm,
					   generationStart
				   ))
			{
				++result.completedScales;
				result.previewPath = loose->contentDirectory.filePath(imageEntry);
				result.targetDirectory = loose->modDirectory.absolutePath();
				result.updatedAtMs = std::max(
					result.updatedAtMs,
					QFileInfo(result.previewPath).lastModified().toMSecsSinceEpoch()
				);
			}
		}
	}
	else if(resource.getType() == EResType::ANIMATION)
	{
		const QStringList baseNames = generatedAnimationBases(resource);
		for(int scale : scales)
		{
			for(const QString & baseName : baseNames)
			{
				const QString layoutPath = contentRoot.filePath(
					QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName)
				);
				const QFileInfo layout(layoutPath);
				if(
					generatedSchemeMatches(rootScheme, algorithm)
					&& generatedFileIsComplete(layout, generationStart)
				)
				{
					result.outputDirectory = contentRoot.filePath(
						QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName)
					);
					result.targetDirectory = modRoot.absolutePath();
					const QFileInfoList files = QDir(result.outputDirectory)
						.entryInfoList({"*.PNG"}, QDir::Files, QDir::Name);
					if(files.empty())
						continue;
					++result.completedScales;
					result.previewPath = files.front().absoluteFilePath();
					result.updatedAtMs = std::max(
						result.updatedAtMs,
						layout.lastModified().toMSecsSinceEpoch()
					);
					for(const QFileInfo & frameFile : files)
					{
						result.updatedAtMs = std::max(
							result.updatedAtMs,
							frameFile.lastModified().toMSecsSinceEpoch()
						);
					}
					break;
				}

				const QString archiveLayoutPath =
					QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName);
				const ArchiveResource * archivedLayout =
					generatedArchiveResource(
						*archiveIndex,
						archiveLayoutPath,
						algorithm
					);
				if(archivedLayout != nullptr)
				{
					const QString framePrefix =
						QStringLiteral("SPRITES%1X/%2/").arg(scale).arg(baseName);
					const QStringList files = extractedAnimationPreviewPaths(
						modRoot,
						*archiveIndex,
						archivedLayout->archivePath,
						framePrefix
					);
					if(!files.empty())
					{
						++result.completedScales;
						result.outputDirectory = QFileInfo(files.front()).absolutePath();
						result.targetDirectory = QFileInfo(
							archivedLayout->archivePath
						).absolutePath();
						result.previewPath = files.front();
						result.updatedAtMs = std::max(
							result.updatedAtMs,
							archivedLayout->modifiedAtMs
						);
						result.updatedAtMs = std::max(
							result.updatedAtMs,
							animationFrameUpdatedAt(
								archiveIndex->animationFrameUpdatedAtMs,
								scale,
								baseName,
								algorithm
							)
						);
						break;
					}
				}
				if(const GeneratedLooseContentDirectory * loose =
					   findGeneratedLooseResourceDirectory(
						   looseDirectories,
						   archiveLayoutPath,
						   algorithm,
						   generationStart
					   ))
				{
					const QString outputDirectory = loose->contentDirectory.filePath(
						QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName)
					);
					const QFileInfoList files = QDir(outputDirectory)
						.entryInfoList({"*.PNG"}, QDir::Files, QDir::Name);
					if(files.empty())
						continue;
					++result.completedScales;
					result.outputDirectory = outputDirectory;
					result.targetDirectory = loose->modDirectory.absolutePath();
					result.previewPath = files.front().absoluteFilePath();
					result.updatedAtMs = std::max(
						result.updatedAtMs,
						QFileInfo(loose->contentDirectory.filePath(archiveLayoutPath))
							.lastModified()
							.toMSecsSinceEpoch()
					);
					for(const QFileInfo & frameFile : files)
					{
						result.updatedAtMs = std::max(
							result.updatedAtMs,
							frameFile.lastModified().toMSecsSinceEpoch()
						);
					}
					break;
				}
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

HighResModGenerator::GeneratedFrameLookup
HighResModGenerator::findGeneratedResourceFrame(
	const QString & outputModPath,
	const QString & entryName,
	int group,
	int frame,
	int preferredScale,
	bool extractFile
)
{
	GeneratedFrameLookup result;
	if(outputModPath.isEmpty() || entryName.trimmed().isEmpty())
		return result;

	const QDir modRoot(outputModPath);
	if(!modRoot.exists())
		return result;

	const ResourcePath resource(entryName.trimmed().toStdString());
	const QDir contentRoot(modRoot.filePath(QStringLiteral("content")));
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const QStringList looseContentDirs = cachedLooseContentDirectories(modRoot);

	struct ScaleCandidate
	{
		bool found = false;
		int scale = 0;
		qint64 updatedAtMs = 0;
		QString directPath;
		const ArchiveResource * archived = nullptr;
	};

	auto candidatePathsForScale = [&](int scale)
	{
		QStringList paths;
		if(resource.getType() == EResType::ANIMATION)
		{
			if(group >= 0 && frame >= 0)
			{
				const QString frameFile = animationFrameFileName(
					static_cast<size_t>(group),
					static_cast<size_t>(frame)
				);
				for(const QString & baseName : generatedAnimationBases(resource))
				{
					paths.push_back(
						QStringLiteral("SPRITES%1X/%2/%3")
							.arg(scale)
							.arg(baseName, frameFile)
					);
				}
			}
		}
		else if(resource.getType() == EResType::IMAGE)
		{
			const QString scaled = scaledResourcePath(resource, scale);
			if(!scaled.isEmpty())
			{
				paths.push_back(scaled + QStringLiteral(".PNG"));
			}
			else
			{
				const QString name = QString::fromStdString(resource.getName());
				if(!name.isEmpty())
				{
					paths.push_back(
						QStringLiteral("DATA%1X/%2.PNG").arg(scale).arg(name)
					);
					paths.push_back(
						QStringLiteral("SPRITES%1X/%2.PNG").arg(scale).arg(name)
					);
				}
			}
		}
		paths.removeDuplicates();
		return paths;
	};

	std::map<int, ScaleCandidate> byScale;
	for(const int scale : supportedScales)
	{
		ScaleCandidate best;
		best.scale = scale;
		const QStringList relativePaths = candidatePathsForScale(scale);
		for(const QString & relativePath : relativePaths)
		{
			const QString directCandidate = contentRoot.filePath(relativePath);
			const QFileInfo directInfo(directCandidate);
			if(directInfo.isFile() && directInfo.size() > 0)
			{
				const qint64 modified = directInfo.lastModified().toMSecsSinceEpoch();
				if(!best.found || modified >= best.updatedAtMs)
				{
					best.found = true;
					best.updatedAtMs = modified;
					best.directPath = directInfo.absoluteFilePath();
					best.archived = nullptr;
				}
			}

			if(archiveIndex)
			{
				const auto entries = archiveIndex->resources.constFind(
					archiveResourceKey(resourcePathFromQString(relativePath))
				);
				if(entries != archiveIndex->resources.constEnd())
				{
					for(const ArchiveResource & candidate : entries.value())
					{
						const qint64 modified = QFileInfo(candidate.archivePath)
							.lastModified()
							.toMSecsSinceEpoch();
						if(!best.found || modified >= best.updatedAtMs)
						{
							best.found = true;
							best.updatedAtMs = modified;
							best.directPath.clear();
							best.archived = &candidate;
						}
					}
				}
			}

			for(const QString & looseDir : looseContentDirs)
			{
				const QFileInfo looseInfo(QDir(looseDir).filePath(relativePath));
				if(looseInfo.isFile() && looseInfo.size() > 0)
				{
					const qint64 modified = looseInfo.lastModified().toMSecsSinceEpoch();
					if(!best.found || modified >= best.updatedAtMs)
					{
						best.found = true;
						best.updatedAtMs = modified;
						best.directPath = looseInfo.absoluteFilePath();
						best.archived = nullptr;
					}
				}
			}
		}
		if(best.found)
		{
			result.availableScales.push_back(scale);
			byScale.emplace(scale, std::move(best));
		}
	}

	if(byScale.empty())
		return result;

	int selectedScale = result.availableScales.back();
	if(preferredScale > 0 && byScale.contains(preferredScale))
		selectedScale = preferredScale;

	const ScaleCandidate & chosen = byScale.at(selectedScale);
	result.scale = chosen.scale;
	result.updatedAtMs = chosen.updatedAtMs;
	if(!extractFile)
	{
		result.found = true;
		return result;
	}

	if(!chosen.directPath.isEmpty())
	{
		result.filePath = chosen.directPath;
		result.found = true;
		return result;
	}

	if(chosen.archived != nullptr && archiveIndex)
	{
		result.filePath = extractedArchiveResourcePath(
			modRoot,
			*archiveIndex,
			*chosen.archived
		);
		result.found = !result.filePath.isEmpty();
	}
	return result;
}

bool HighResModGenerator::isResourceGenerated(
	const ResourcePath & resource,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	const QString & outputModPath
)
{
	if(scales.empty())
		return false;

	const QDir modRoot(
		outputModPath.isEmpty() ? generatedModPath(algorithm) : QDir(outputModPath)
	);
	const QDir contentRoot(modRoot.filePath("content"));
	const qint64 generationStart = generatedModGenerationStart(modRoot);
	const auto archiveIndex = generatedArchiveIndex(modRoot);
	const ArchiveResource::Scheme rootScheme = readGeneratedScheme(
		modRoot.absolutePath()
	);
	const auto looseDirectories = generatedLooseContentDirectories(modRoot);
	const auto fileComplete = [
		generationStart,
		&rootScheme,
		algorithm
	](const QString & path)
	{
		return generatedSchemeMatches(rootScheme, algorithm)
			&& generatedFileIsComplete(QFileInfo(path), generationStart);
	};
	const auto archiveComplete = [
		&archiveIndex,
		algorithm
	](const QString & path)
	{
		return generatedArchiveResource(*archiveIndex, path, algorithm)
			!= nullptr;
	};
	const auto looseComplete = [
		&looseDirectories,
		algorithm,
		generationStart
	](const QString & path)
	{
		return findGeneratedLooseResourceDirectory(
				   looseDirectories,
				   path,
				   algorithm,
				   generationStart
			   )
			!= nullptr;
	};

	if(resource.getType() == EResType::IMAGE)
	{
		return std::all_of(
			scales.begin(),
			scales.end(),
			[
				&resource,
				&contentRoot,
				&fileComplete,
				&archiveComplete,
				&looseComplete
			](int scale)
			{
				const QString relativePath = scaledResourcePath(resource, scale);
				if(relativePath.isEmpty())
					return false;
				const QString path = contentRoot.filePath(relativePath + ".PNG");
				return fileComplete(path)
					|| archiveComplete(relativePath + ".PNG")
					|| looseComplete(relativePath + ".PNG");
			}
		);
	}

	if(resource.getType() == EResType::ANIMATION)
	{
		const QStringList baseNames = generatedAnimationBases(resource);
		return std::all_of(
			scales.begin(),
			scales.end(),
			[
				&baseNames,
				&contentRoot,
				&fileComplete,
				&archiveComplete,
				&looseComplete
			](int scale)
			{
				return std::any_of(
					baseNames.begin(),
					baseNames.end(),
					[
						scale,
						&contentRoot,
						&fileComplete,
						&archiveComplete,
						&looseComplete
					](const QString & baseName)
					{
						const QString relativePath =
							QStringLiteral("SPRITES%1X/%2.JSON")
								.arg(scale)
								.arg(baseName);
						return fileComplete(contentRoot.filePath(relativePath))
							|| archiveComplete(relativePath)
							|| looseComplete(relativePath);
					}
				);
			}
		);
	}
	return false;
}

std::map<ResourcePath, HighResModGenerator::ResourceGenerationStatus>
HighResModGenerator::generatedResourceStatuses(
	const std::vector<ResourceGenerationStatusQuery> & queries,
	const std::vector<int> & scales
)
{
	std::map<ResourcePath, ResourceGenerationStatus> result;
	GeneratedOutputSnapshotCache snapshots;
	std::map<QString, std::shared_ptr<const GeneratedArchiveIndex>> packageArchives;
	for(const ResourceGenerationStatusQuery & query : queries)
	{
		const QDir outputRoot(
			query.outputModPath.isEmpty()
				? generatedModPath(EAlgorithm::REALESRGAN)
				: query.outputModPath
		);
		ResourceGenerationStatus status;
		for(int scale : scales)
		{
			const QString imageRelativePath =
				query.resource.getType() == EResType::IMAGE
					? scaledResourcePath(query.resource, scale)
					: QString();
			bool generated = true;
			qint64 scaleUpdatedAtMs = 0;
			if(query.sourceLocations.empty())
			{
				const auto snapshot = generatedOutputSnapshot(outputRoot, snapshots);
				generated = generatedResourceInSnapshot(
					*snapshot,
					query.resource,
					scale,
					imageRelativePath,
					query.algorithm,
					scaleUpdatedAtMs
				);
			}
			else
			{
				for(const HighResGeneration::ResourceSourceLocation & source : query.sourceLocations)
				{
					const QDir sourceRoot = source.outputDirectory.isEmpty()
						? outputRoot
						: QDir(outputRoot.filePath(source.outputDirectory));
					bool sourceGenerated = false;
					if(source.outputDirectory.isEmpty())
					{
						const auto snapshot = generatedOutputSnapshot(
							sourceRoot,
							snapshots
						);
						sourceGenerated = generatedResourceInSnapshot(
							*snapshot,
							query.resource,
							scale,
							imageRelativePath,
							query.algorithm,
							scaleUpdatedAtMs
						);
					}
					else
					{
						const QString sourceKey = sourceRoot.absolutePath();
						auto package = packageArchives.find(sourceKey);
						if(package == packageArchives.end())
						{
							package = packageArchives.emplace(
								sourceKey,
								generatedPackageArchiveIndex(sourceRoot)
							).first;
						}
						sourceGenerated = generatedPackagedResourceInArchive(
							package->second.get(),
							query.resource,
							scale,
							imageRelativePath,
							query.algorithm,
							&scaleUpdatedAtMs
						);
					}
					if(!sourceGenerated)
					{
						generated = false;
						break;
					}
				}
			}
			if(generated)
			{
				status.scaleMask |= static_cast<quint8>(1u << scale);
				status.updatedAtMs = std::max(status.updatedAtMs, scaleUpdatedAtMs);
			}
		}
		result[query.resource] = status;
	}
	return result;
}

std::map<ResourcePath, quint8>
HighResModGenerator::generatedResourceScaleMasks(
	const std::vector<ResourceGenerationStatusQuery> & queries,
	const std::vector<int> & scales
)
{
	std::map<ResourcePath, quint8> result;
	for(const auto & [resource, status] : generatedResourceStatuses(queries, scales))
		result.emplace(resource, status.scaleMask);
	return result;
}

bool HighResModGenerator::isResourceGeneratedInSubmod(
	const ResourcePath & resource,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	const QString & outputModPath,
	const QString & outputDirectory
)
{
	if(scales.empty())
		return false;
	if(outputDirectory.isEmpty())
		return isResourceGenerated(resource, algorithm, scales, outputModPath);

	const QDir modRoot(
		outputModPath.isEmpty() ? generatedModPath(algorithm) : QDir(outputModPath)
	);
	const QDir submodRoot(modRoot.filePath(outputDirectory));
	const auto packageArchiveIndex = generatedPackageArchiveIndex(submodRoot);
	const QDir submodContent(submodRoot.filePath(QStringLiteral("content")));
	const ArchiveResource::Scheme submodScheme = readGeneratedScheme(
		submodRoot.absolutePath()
	);
	const qint64 submodGenerationStart = generatedModGenerationStart(submodRoot);
	return std::all_of(
		scales.begin(),
		scales.end(),
		[
			&resource,
			&packageArchiveIndex,
			&submodContent,
			&submodScheme,
			submodGenerationStart,
			algorithm
		](int scale)
		{
			const QString imageRelativePath =
				resource.getType() == EResType::IMAGE
					? scaledResourcePath(resource, scale)
					: QString();
			if(generatedSchemeMatches(submodScheme, algorithm))
			{
				if(resource.getType() == EResType::IMAGE)
				{
					if(!imageRelativePath.isEmpty()
						&& generatedFileIsComplete(
							QFileInfo(
								submodContent.filePath(
									imageRelativePath + QStringLiteral(".PNG")
								)
							),
							submodGenerationStart
						))
					{
						return true;
					}
				}
				else if(resource.getType() == EResType::ANIMATION)
				{
					for(const QString & baseName :
						generatedAnimationBases(resource))
					{
						if(generatedFileIsComplete(
							   QFileInfo(
								   submodContent.filePath(
									   QStringLiteral("SPRITES%1X/%2.JSON")
										   .arg(scale)
										   .arg(baseName)
								   )
							   ),
							   submodGenerationStart
						   ))
						{
							return true;
						}
					}
				}
			}
			return generatedPackagedResourceInArchive(
				packageArchiveIndex.get(),
				resource,
				scale,
				imageRelativePath,
				algorithm
			);
		}
	);
}

bool HighResModGenerator::removeGeneratedResource(
	const ResourcePath & resource,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	const QString & outputModPath
)
{
	const GeneratedResourceRemovalResult result = removeGeneratedResources(
		{{resource, algorithm}},
		scales,
		{},
		outputModPath
	);
	return result.removedResources > 0;
}

HighResModGenerator::GeneratedResourceRemovalResult
HighResModGenerator::removeGeneratedResources(
	const std::vector<GeneratedResourceRemovalRequest> & requests,
	const std::vector<int> & scales,
	const std::function<void(const QString &)> & log,
	const QString & outputModPath
)
{
	struct PreparedRemoval
	{
		GeneratedResourceRemovalRequest request;
		ArchiveRemovalFilter archiveFilter;
		std::vector<std::pair<int, bool>> generatedBefore;
		bool localRemoved = false;
	};

	GeneratedResourceRemovalResult result;
	result.requestedResources = static_cast<int>(requests.size());
	QElapsedTimer totalTimer;
	totalTimer.start();

	QStringList scaleLabels;
	for(int scale : scales)
		scaleLabels.push_back(QStringLiteral("x%1").arg(scale));
	const QString startMessage = QStringLiteral("delete start resources=%1 scales=%2")
									 .arg(result.requestedResources)
									 .arg(scaleLabels.join(QLatin1Char(',')));
	logGlobal->info("HD mod generation: %s", startMessage.toStdString());
	if(log)
		log(startMessage);

	std::map<EAlgorithm, std::vector<PreparedRemoval>> groupedResources;
	for(const GeneratedResourceRemovalRequest & request : requests)
	{
		PreparedRemoval prepared;
		prepared.request = request;
		const QDir modRoot(
			outputModPath.isEmpty()
				? generatedModPath(request.algorithm)
				: QDir(outputModPath)
		);
		const QDir contentRoot(modRoot.filePath("content"));
		const auto looseDirectories = generatedLooseContentDirectories(modRoot);
		const bool localSchemeMatches = generatedSchemeMatches(
			readGeneratedScheme(modRoot.absolutePath()),
			request.algorithm
		);
		for(int scale : scales)
		{
			prepared.generatedBefore.emplace_back(
				scale,
				isResourceGenerated(
					request.resource,
					request.algorithm,
					{scale},
					outputModPath
				)
			);
			if(request.resource.getType() == EResType::IMAGE)
			{
				const QString relativePath = scaledResourcePath(request.resource, scale);
				if(relativePath.isEmpty())
					continue;
				prepared.archiveFilter.exactEntries.insert(
					(relativePath + ".PNG").toCaseFolded()
				);
				const QString path = contentRoot.filePath(relativePath + ".PNG");
				if(
					localSchemeMatches
					&& QFileInfo::exists(path)
					&& QFile::remove(path)
				)
					prepared.localRemoved = true;
				for(const GeneratedLooseContentDirectory & loose :
					looseDirectories)
				{
					if(!generatedSchemeMatches(loose.scheme, request.algorithm))
						continue;
					const QString loosePath =
						loose.contentDirectory.filePath(relativePath + ".PNG");
					if(QFileInfo::exists(loosePath) && QFile::remove(loosePath))
						prepared.localRemoved = true;
				}
			}
			else if(request.resource.getType() == EResType::ANIMATION)
			{
				const QString baseName = animationBaseName(
					AnimationPath::fromResource(request.resource)
				);
				const QString layoutPath = contentRoot.filePath(
					QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName)
				);
				const QString outputDirectory = contentRoot.filePath(
					QStringLiteral("SPRITES%1X/%2").arg(scale).arg(baseName)
				);
				prepared.archiveFilter.exactEntries.insert(
					QStringLiteral("SPRITES%1X/%2.JSON")
						.arg(scale)
						.arg(baseName)
						.toCaseFolded()
				);
				prepared.archiveFilter.directoryPrefixes.push_back(
					QStringLiteral("SPRITES%1X/%2/")
						.arg(scale)
						.arg(baseName)
						.toCaseFolded()
				);
				if(
					localSchemeMatches
					&& QFileInfo::exists(layoutPath)
					&& QFile::remove(layoutPath)
				)
					prepared.localRemoved = true;
				if(localSchemeMatches
					&& QFileInfo(outputDirectory).isDir()
					&& QDir(outputDirectory).removeRecursively())
				{
					prepared.localRemoved = true;
				}
				for(const GeneratedLooseContentDirectory & loose :
					looseDirectories)
				{
					if(!generatedSchemeMatches(loose.scheme, request.algorithm))
						continue;
					const QString looseLayout = loose.contentDirectory.filePath(
						QStringLiteral("SPRITES%1X/%2.JSON")
							.arg(scale)
							.arg(baseName)
					);
					const QString looseOutputDirectory =
						loose.contentDirectory.filePath(
							QStringLiteral("SPRITES%1X/%2")
								.arg(scale)
								.arg(baseName)
						);
					if(QFileInfo::exists(looseLayout) && QFile::remove(looseLayout))
						prepared.localRemoved = true;
					if(QFileInfo(looseOutputDirectory).isDir()
						&& QDir(looseOutputDirectory).removeRecursively())
					{
						prepared.localRemoved = true;
					}
				}
			}
		}
		logGlobal->info(
			"HD mod generation: delete resource=%s algorithm=%s local=%s",
			request.resource.getOriginalName(),
			HighResGeneration::algorithmKey(request.algorithm).toStdString(),
			prepared.localRemoved ? "true" : "false"
		);
		groupedResources[request.algorithm].push_back(std::move(prepared));
	}

	for(auto & [algorithm, resources] : groupedResources)
	{
		const QDir modRoot(
			outputModPath.isEmpty()
				? generatedModPath(algorithm)
				: QDir(outputModPath)
		);
		ArchiveRemovalFilter combinedFilter;
		for(const PreparedRemoval & prepared : resources)
		{
			for(const QString & entry : prepared.archiveFilter.exactEntries)
				combinedFilter.exactEntries.insert(entry);
			combinedFilter.directoryPrefixes.append(
				prepared.archiveFilter.directoryPrefixes
			);
		}

		const GeneratedArchiveRemovalSummary archiveSummary =
			removeEntriesFromGeneratedArchives(
				modRoot,
				combinedFilter,
				algorithm,
				[
					&log,
					&algorithm
				](const QString & archivePath, const ArchiveRemovalOutcome & outcome)
				{
					QString message;
					if(!outcome.success)
					{
						message = QStringLiteral(
							"delete zip failed algorithm=%1 path=%2"
						).arg(HighResGeneration::algorithmKey(algorithm), archivePath);
					}
					else if(outcome.deleted)
					{
						message = QStringLiteral(
							"deleted zip algorithm=%1 path=%2 entries=%3 elapsed_ms=%4"
						).arg(HighResGeneration::algorithmKey(algorithm))
							 .arg(archivePath)
							 .arg(outcome.removedEntries)
							 .arg(outcome.elapsedMs);
					}
					else if(outcome.changed)
					{
						message = QStringLiteral(
							"rewrote zip algorithm=%1 path=%2 entries=%3 size=%4->%5 elapsed_ms=%6"
						).arg(HighResGeneration::algorithmKey(algorithm))
							 .arg(archivePath)
							 .arg(outcome.removedEntries)
							 .arg(outcome.sizeBefore)
							 .arg(outcome.sizeAfter)
							 .arg(outcome.elapsedMs);
					}
					if(!message.isEmpty())
					{
						logGlobal->info("HD mod generation: %s", message.toStdString());
						if(log)
							log(message);
					}
				}
			);
		result.rewrittenArchives += archiveSummary.rewrittenArchives;
		result.deletedArchives += archiveSummary.deletedArchives;
		if(archiveSummary.modJsonDeleted)
		{
			const QString message = QStringLiteral(
				"deleted mod.json algorithm=%1 path=%2"
			).arg(
				HighResGeneration::algorithmKey(algorithm),
				modRoot.filePath(QStringLiteral("mod.json"))
			);
			logGlobal->info("HD mod generation: %s", message.toStdString());
			if(log)
				log(message);
		}

		for(const PreparedRemoval & prepared : resources)
		{
			bool generatedBefore = false;
			bool generatedAfter = false;
			for(const auto & [scale, before] : prepared.generatedBefore)
			{
				generatedBefore = generatedBefore || before;
				generatedAfter = generatedAfter
					|| isResourceGenerated(
						prepared.request.resource,
						prepared.request.algorithm,
						{scale},
						outputModPath
					);
			}
			if(prepared.localRemoved || (generatedBefore && !generatedAfter))
				++result.removedResources;
		}
	}

	result.elapsedMs = totalTimer.elapsed();
	const QString finishMessage =
		QStringLiteral(
			"delete complete requested=%1 removed=%2 rewritten_zip=%3 deleted_zip=%4 elapsed_ms=%5"
		).arg(result.requestedResources)
		 .arg(result.removedResources)
		 .arg(result.rewrittenArchives)
		 .arg(result.deletedArchives)
		 .arg(result.elapsedMs);
	logGlobal->info("HD mod generation: %s", finishMessage.toStdString());
	if(log)
		log(finishMessage);
	return result;
}
