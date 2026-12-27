/*
 * DefPairingEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "DefPairingEditorServer.h"

#include "../../../../lib/filesystem/CArchiveLoader.h"
#include "../../../../lib/filesystem/CZipLoader.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/filesystem/ISimpleResourceLoader.h"
#include "../../../../lib/modding/ModScope.h"
#include "../../../../lib/VCMIDirs.h"
#include "../../../../vcmiqt/convpathqstring.h"
#include "../../composition/CleanBackgroundCore.h"
#include "../../composition/FlagPortComposer.h"
#include "../../composition/FlagPortMaskBuilder.h"
#include "../../composition/H3ShadowCore.h"
#include "../../generation/HighResModGenerator.h"
#include "../../generation/animation/HighResDefAnimationDecoder.h"
#include "../../third-party/cpp-httplib/httplib.h"
#include "../../web/HighResMappingRevision.h"
#include "../../web/HighResWebAssets.h"

#include <QBuffer>
#include <QCollator>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMutexLocker>
#include <QPainter>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QUrlQuery>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace
{
constexpr int previewSize = 280;
constexpr int fingerprintSize = 24;
constexpr int thumbnailSize = 24;
constexpr int thumbnailColumns = 16;
constexpr int maxPreviewFrames = 6;
constexpr int maxCandidates = 16;

struct LoadedVisual
{
	QVector<QImage> previews;
	QVector<QByteArray> frameThumbnails;
	QVector<int> previewFrames;
	QVector<QPair<int, int>> frameReferences;
	QVector<QImage> fingerprints;
	QVector<QByteArray> frameHashes;
	QSize sourceSize;
	int sourceFrameCount = 0;
	bool animation = false;
};

QString normalizedDirectory(const QString & directory)
{
	if(directory.trimmed().isEmpty())
		return {};
	const QFileInfo info(directory);
	return QDir::cleanPath(info.absoluteFilePath());
}

bool sameDirectory(const QString & left, const QString & right)
{
	return normalizedDirectory(left).compare(
		normalizedDirectory(right),
		Qt::CaseInsensitive
	) == 0;
}

QString safeConfigDirectoryName(const QString & value)
{
	const QString normalized = value.trimmed();
	if(normalized.isEmpty())
		return QStringLiteral("data");
	if(
		normalized == QStringLiteral(".")
		|| normalized == QStringLiteral("..")
		|| normalized.endsWith(QLatin1Char('.'))
		|| normalized.endsWith(QLatin1Char(' '))
	)
		return {};
	const QString invalidCharacters = QStringLiteral("<>:\"/\\|?*");
	for(const QChar character : normalized)
	{
		if(character.unicode() < 32 || invalidCharacters.contains(character))
			return {};
	}
	return normalized;
}

QStringList generatedModPathsForRequest(
	const QString & modId,
	const QString & rawConfigName
)
{
	QString config = rawConfigName.trimmed().isEmpty()
		? QStringLiteral("Real-ESRGAN")
		: safeConfigDirectoryName(rawConfigName);
	if(config.isEmpty())
		config = QStringLiteral("Real-ESRGAN");

	const QDir modsRoot(pathToQString(VCMIDirs::get().userDataPath() / "Mods"));
	QStringList paths;
	if(modId.compare(QStringLiteral("data"), Qt::CaseInsensitive) == 0)
	{
		const QString overridePath =
			qEnvironmentVariable("VCMI_HD_MOD_OUTPUT_DIR").trimmed();
		if(!overridePath.isEmpty())
		{
			const QString cleaned =
				QDir::cleanPath(QDir(overridePath).absolutePath());
			if(QDir(cleaned).exists())
				paths.push_back(cleaned);
			return paths;
		}
		const QString expected = QStringLiteral("AIHD-") + config;
		const QString direct = modsRoot.filePath(expected);
		if(QDir(direct).exists())
		{
			paths.push_back(QDir::cleanPath(QDir(direct).absolutePath()));
		}
		else if(modsRoot.exists())
		{
			for(const QFileInfo & entry :
				modsRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
			{
				if(entry.fileName().compare(expected, Qt::CaseInsensitive) == 0)
				{
					paths.push_back(QDir::cleanPath(entry.absoluteFilePath()));
					break;
				}
			}
		}
		return paths;
	}

	if(!modsRoot.exists())
		return paths;
	const QString exact = modId + QStringLiteral("-AIHD-") + config;
	const QString prefix = exact + QLatin1Char('-');
	const QString legacy = modId + QStringLiteral("-aihd");
	for(const QFileInfo & entry :
		modsRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
	{
		const QString name = entry.fileName();
		if(
			name.compare(exact, Qt::CaseInsensitive) == 0
			|| name.startsWith(prefix, Qt::CaseInsensitive)
			|| (config.compare(QStringLiteral("Real-ESRGAN"), Qt::CaseInsensitive) == 0
				&& name.compare(legacy, Qt::CaseInsensitive) == 0)
		)
		{
			paths.push_back(QDir::cleanPath(entry.absoluteFilePath()));
		}
	}
	return paths;
}

HighResModGenerator::GeneratedFrameLookup lookupGeneratedImageFrame(
	const QString & modId,
	const QString & rawConfigName,
	const QString & entry,
	int group,
	int frame,
	int preferredScale,
	bool extractFile
)
{
	HighResModGenerator::GeneratedFrameLookup best;
	std::set<int> mergedScales;
	for(const QString & outputModPath :
		generatedModPathsForRequest(modId, rawConfigName))
	{
		const auto candidate = HighResModGenerator::findGeneratedResourceFrame(
			outputModPath,
			entry,
			group,
			frame,
			preferredScale,
			extractFile
		);
		for(const int scale : candidate.availableScales)
			mergedScales.insert(scale);
		if(!candidate.found)
			continue;
		const bool betterScale =
			!best.found
			|| (preferredScale > 0
				&& candidate.scale == preferredScale
				&& best.scale != preferredScale)
			|| (candidate.scale > best.scale
				&& (preferredScale <= 0 || best.scale != preferredScale))
			|| (candidate.scale == best.scale
				&& candidate.updatedAtMs >= best.updatedAtMs);
		if(betterScale)
			best = candidate;
	}
	best.availableScales.assign(mergedScales.begin(), mergedScales.end());
	return best;
}

void copyMissingDirectoryContents(
	const QString & sourcePath,
	const QString & targetPath
)
{
	const QDir source(sourcePath);
	if(!source.exists())
		return;
	QDirIterator iterator(
		sourcePath,
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString sourceEntry = iterator.next();
		const QFileInfo sourceInfo(sourceEntry);
		const QString relative = source.relativeFilePath(sourceEntry);
		const QString targetEntry = QDir(targetPath).filePath(relative);
		if(sourceInfo.isDir())
		{
			QDir().mkpath(targetEntry);
			continue;
		}
		QDir().mkpath(QFileInfo(targetEntry).absolutePath());
		if(!QFileInfo::exists(targetEntry))
			QFile::copy(sourceEntry, targetEntry);
	}
}

void copyFileIfMissing(const QString & sourcePath, const QString & targetPath)
{
	if(!QFileInfo(sourcePath).isFile() || QFileInfo::exists(targetPath))
		return;
	QDir().mkpath(QFileInfo(targetPath).absolutePath());
	QFile::copy(sourcePath, targetPath);
}

QImage centeredPreview(const QImage & source)
{
	QImage canvas(previewSize, previewSize, QImage::Format_RGBA8888);
	canvas.fill(Qt::transparent);
	if(source.isNull())
		return canvas;

	const QImage scaled = source.scaled(
		previewSize,
		previewSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	QPainter painter(&canvas);
	painter.drawImage(
		(previewSize - scaled.width()) / 2,
		(previewSize - scaled.height()) / 2,
		scaled
	);
	return canvas;
}

QImage fingerprint(const QImage & source)
{
	QImage canvas(fingerprintSize, fingerprintSize, QImage::Format_RGBA8888);
	canvas.fill(Qt::transparent);
	if(source.isNull())
		return canvas;

	const QImage scaled = source.scaled(
		fingerprintSize,
		fingerprintSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGBA8888);
	QPainter painter(&canvas);
	painter.drawImage(
		(fingerprintSize - scaled.width()) / 2,
		(fingerprintSize - scaled.height()) / 2,
		scaled
	);
	return canvas;
}

QByteArray encodePng(const QImage & image)
{
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return data;
}

QByteArray imageContentHash(const QImage & image)
{
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};
	return QCryptographicHash::hash(
		QByteArray(
			reinterpret_cast<const char *>(source.constBits()),
			static_cast<int>(source.sizeInBytes())
		),
		QCryptographicHash::Sha256
	);
}

QByteArray encodeThumbnail(const QImage & source)
{
	QImage canvas(thumbnailSize, thumbnailSize, QImage::Format_RGBA8888);
	canvas.fill(Qt::transparent);
	if(source.isNull())
		return {};

	const QImage scaled = source.scaled(
		thumbnailSize,
		thumbnailSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	QPainter painter(&canvas);
	painter.drawImage(
		(thumbnailSize - scaled.width()) / 2,
		(thumbnailSize - scaled.height()) / 2,
		scaled
	);
	return encodePng(canvas);
}

QVector<int> sampledFrames(int count, int requested)
{
	if(count <= 0 || requested <= 0)
		return {};
	if(count <= requested)
	{
		QVector<int> result;
		result.reserve(count);
		for(int index = 0; index < count; ++index)
			result.push_back(index);
		return result;
	}

	QVector<int> result;
	result.reserve(requested);
	for(int index = 0; index < requested; ++index)
	{
		const int frame = index == requested - 1
			? count - 1
			: static_cast<int>(
				std::llround(
					static_cast<double>(index) * (count - 1)
					/ static_cast<double>(requested - 1)
				)
			);
		if(result.isEmpty() || result.back() != frame)
			result.push_back(frame);
	}
	return result;
}

QJsonArray frameReferenceArray(const QVector<QPair<int, int>> & references)
{
	QJsonArray array;
	for(const auto & [group, frame] : references)
	{
		array.append(QJsonObject{
			{"group", group},
			{"frame", frame},
		});
	}
	return array;
}

QString normalizedMappingPart(QString value)
{
	value = QDir::fromNativeSeparators(value.trimmed());
	while(value.startsWith('/'))
		value.remove(0, 1);
	while(value.endsWith('/'))
		value.chop(1);
	return value.toUpper();
}

QString imageResourceBase(
	const QString & physicalPath,
	const QString & entry
)
{
	QString physical = normalizedMappingPart(physicalPath);
	physical.replace(QLatin1Char('/'), QLatin1Char('*'));
	return physical
		+ QLatin1Char('*')
		+ normalizedMappingPart(entry);
}

struct ParsedImageResource
{
	QString physicalPath;
	QString entry;
	int group = 0;
	int frame = 0;
	bool hasFrame = false;
};

bool parseImageResource(
	const QString & value,
	ParsedImageResource & resource
)
{
	const QStringList parts = value.split(QLatin1Char('*'));
	if(parts.size() < 3)
		return false;

	bool hasFrame = false;
	QStringList frameParts;
	if(parts.size() >= 4)
	{
		frameParts = parts.back().split(QLatin1Char('_'));
		hasFrame = frameParts.size() == 2;
	}
	const int entryIndex = hasFrame ? parts.size() - 2 : parts.size() - 1;
	if(entryIndex < 2)
		return false;
	const QStringList physicalParts = parts.mid(0, entryIndex);
	if(physicalParts.size() < 2 || physicalParts[0].isEmpty())
		return false;
	if(physicalParts[0].size() == 1)
	{
		QStringList rest = physicalParts.mid(1);
		resource.physicalPath =
			physicalParts[0] + QStringLiteral(":/") + rest.join(QLatin1Char('/'));
	}
	else
	{
		resource.physicalPath =
			physicalParts[0]
			+ QLatin1Char('/')
			+ physicalParts.mid(1).join(QLatin1Char('/'));
	}
	resource.entry = parts[entryIndex];
	if(resource.entry.isEmpty())
		return false;

	if(hasFrame)
	{
		bool groupOk = false;
		bool frameOk = false;
		resource.group = frameParts[0].toInt(&groupOk);
		resource.frame = frameParts[1].toInt(&frameOk);
		if(!groupOk || !frameOk || resource.group < 0 || resource.frame < 0)
			return false;
		resource.hasFrame = true;
	}
	return true;
}

QString mappingReference(
	const QString & physicalPath,
	const QString & entryPath,
	int group,
	int frame
)
{
	return normalizedMappingPart(physicalPath)
		+ QLatin1Char('|')
		+ normalizedMappingPart(entryPath)
		+ QLatin1Char(':')
		+ QString::number(group)
		+ QLatin1Char(':')
		+ QString::number(frame);
}

QString normalizedMappingReference(const QString & value)
{
	const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
	if(frameSeparator <= 0)
		return {};
	const int groupSeparator = value.lastIndexOf(
		QLatin1Char(':'),
		frameSeparator - 1
	);
	if(groupSeparator <= 0)
		return {};
	const int pathSeparator = value.lastIndexOf(
		QLatin1Char('|'),
		groupSeparator
	);
	if(pathSeparator <= 0 || pathSeparator >= groupSeparator)
		return {};

	bool groupOk = false;
	bool frameOk = false;
	const int group = value.mid(
		groupSeparator + 1,
		frameSeparator - groupSeparator - 1
	).toInt(&groupOk);
	const int frame = value.mid(frameSeparator + 1).toInt(&frameOk);
	if(!groupOk || !frameOk || group < 0 || frame < 0)
		return {};

	return mappingReference(
		value.left(pathSeparator),
		value.mid(pathSeparator + 1, groupSeparator - pathSeparator - 1),
		group,
		frame
	);
}

QString shortMappingReferenceName(const QString & reference)
{
	const int separator = reference.lastIndexOf(QLatin1Char('|'));
	if(separator >= 0 && separator + 1 < reference.size())
		return reference.mid(separator + 1);
	return reference;
}

QString formatTargetConflictSummary(
	const QVector<QPair<QString, QStringList>> & conflicts
)
{
	QStringList items;
	const int previewLimit = 5;
	for(int index = 0; index < conflicts.size() && index < previewLimit; ++index)
	{
		const auto & [targetRef, mappingNames] = conflicts.at(index);
		items.push_back(
			QStringLiteral("%1 (%2)")
				.arg(
					shortMappingReferenceName(targetRef),
					mappingNames.join(QStringLiteral(", "))
				)
		);
	}
	QString summary = items.join(QStringLiteral("、"));
	if(conflicts.size() > previewLimit)
	{
		summary += QStringLiteral(" 等共 %1 项").arg(conflicts.size());
	}
	return summary;
}

QString defaultMaskPath(const QString & sourceReference)
{
	const int frameSeparator = sourceReference.lastIndexOf(QLatin1Char(':'));
	const int groupSeparator = sourceReference.lastIndexOf(
		QLatin1Char(':'),
		frameSeparator - 1
	);
	const int pathSeparator = sourceReference.lastIndexOf(
		QLatin1Char('|'),
		groupSeparator
	);
	if(frameSeparator < 0 || groupSeparator < 0 || pathSeparator < 0)
		return {};

	const QString physical = sourceReference.left(pathSeparator);
	const QString entry = sourceReference.mid(
		pathSeparator + 1,
		groupSeparator - pathSeparator - 1
	);
	return QStringLiteral("mask/%1/%2/%3_%4.PNG")
		.arg(
			physical,
			entry,
			sourceReference.mid(
				groupSeparator + 1,
				frameSeparator - groupSeparator - 1
			),
			sourceReference.mid(frameSeparator + 1)
		);
}

QString normalizedMaskPath(QString value)
{
	value.replace(QLatin1Char('\\'), QLatin1Char('/'));
	if(value.startsWith(QStringLiteral("MASK/"), Qt::CaseInsensitive))
		value.replace(0, 5, QStringLiteral("mask/"));
	return value;
}

bool isBuiltinAlgorithm(const QString & algorithm)
{
	return algorithm.trimmed().startsWith(QStringLiteral("special."));
}

QString explicitCutoutFromProcess(const QJsonObject & process)
{
	const QString cutout = process.value(QStringLiteral("cutout"))
		.toString()
		.trimmed()
		.toLower();
	if(cutout == QStringLiteral("manual") || cutout == QStringLiteral("auto"))
		return QStringLiteral("manual");
	return QStringLiteral("none");
}

QString cutoutModeFromProcess(const QJsonObject & process)
{
	const QString algorithm = process.value(QStringLiteral("algorithm"))
		.toString()
		.trimmed();
	const QString explicitCutout = explicitCutoutFromProcess(process);
	if(isBuiltinAlgorithm(algorithm))
	{
		if(
			algorithm == QStringLiteral("special.foreground")
			&& explicitCutout == QStringLiteral("manual")
		)
			return QStringLiteral("manual");
		return QStringLiteral("builtin");
	}
	return explicitCutout;
}

bool loadStandardImage(const QString & path, LoadedVisual & visual)
{
	QImageReader reader(path);
	reader.setAutoTransform(true);
	const QSize declaredSize = reader.size();
	const QImage image = reader.read();
	if(image.isNull())
		return false;

	visual.sourceSize = declaredSize.isValid() ? declaredSize : image.size();
	visual.sourceFrameCount = 1;
	visual.animation = false;
	visual.previewFrames = {0};
	visual.frameReferences = {{0, 0}};
	visual.previews = {centeredPreview(image)};
	visual.fingerprints = {fingerprint(image)};
	visual.frameHashes = {imageContentHash(image)};
	return true;
}

bool loadedVisualFromGroups(
	const std::map<size_t, std::vector<QImage>> & groups,
	LoadedVisual & visual,
	QString & error,
	bool includeFrameThumbnails = false,
	bool isAnimation = true
);

bool loadDefAnimation(const QString & path, LoadedVisual & visual, QString & error)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to open DEF file.");
		return false;
	}

	std::map<size_t, std::vector<QImage>> groups;
	if(!HighResGenerationInternal::decodeDefAnimation(
		file.readAll(),
		groups,
		error
	))
		return false;

	return loadedVisualFromGroups(groups, visual, error);
}

bool loadedVisualFromGroups(
	const std::map<size_t, std::vector<QImage>> & groups,
	LoadedVisual & visual,
	QString & error,
	bool includeFrameThumbnails,
	bool isAnimation
)
{
	QVector<QImage> frames;
	QVector<int> logicalFrames;
	QVector<QPair<int, int>> frameReferences;
	int logicalFrame = 0;
	QSize largestSize;
	for(const auto & [group, groupFrames] : groups)
	{
		for(int frameIndex = 0; frameIndex < groupFrames.size(); ++frameIndex)
		{
			const QImage & frame = groupFrames.at(frameIndex);
			if(!frame.isNull())
			{
				frames.push_back(frame);
				logicalFrames.push_back(logicalFrame);
				frameReferences.push_back({
					static_cast<int>(group),
					frameIndex
				});
				if(includeFrameThumbnails)
					visual.frameThumbnails.push_back(encodeThumbnail(frame));
				largestSize = largestSize.expandedTo(frame.size());
			}
			++logicalFrame;
		}
	}

	if(frames.isEmpty())
	{
		error = QStringLiteral("DEF contains no displayable frames.");
		return false;
	}

	visual.sourceSize = largestSize;
	visual.sourceFrameCount = frames.size();
	visual.frameReferences = std::move(frameReferences);
	visual.animation = isAnimation;
	visual.frameHashes.reserve(frames.size());
	for(const QImage & frame : frames)
		visual.frameHashes.push_back(imageContentHash(frame));
	for(const int sampled : sampledFrames(frames.size(), maxPreviewFrames))
	{
		visual.previewFrames.push_back(logicalFrames.at(sampled));
		visual.previews.push_back(centeredPreview(frames.at(sampled)));
		visual.fingerprints.push_back(fingerprint(frames.at(sampled)));
	}
	return true;
}

bool framesFromGroups(
	const std::map<size_t, std::vector<QImage>> & groups,
	QVector<QImage> & frames,
	QVector<QPair<int, int>> & frameReferences,
	QString & error
)
{
	frames.clear();
	frameReferences.clear();
	for(const auto & [group, groupFrames] : groups)
	{
		for(int frameIndex = 0; frameIndex < groupFrames.size(); ++frameIndex)
		{
			const QImage & frame = groupFrames.at(frameIndex);
			if(!frame.isNull())
			{
				frames.push_back(frame);
				frameReferences.push_back({
					static_cast<int>(group),
					frameIndex
				});
			}
		}
	}
	if(frames.isEmpty())
	{
		error = QStringLiteral("DEF contains no displayable frames.");
		return false;
	}
	return true;
}

QString localResourcePath(const ResourcePath & resource);
QString resourceSourcePath(const ResourcePath & resource);

QString resolvePhysicalPath(const QString & physicalPath)
{
	const QString normalized = QDir::fromNativeSeparators(
		physicalPath
	).trimmed();
	if(normalized.isEmpty())
		return {};

	QStringList candidates;
	const QFileInfo direct(normalized);
	if(direct.isAbsolute())
		candidates.push_back(direct.absoluteFilePath());
	const auto addRoot = [&candidates, &normalized](
		const boost::filesystem::path & root
	)
	{
		candidates.push_back(
			QDir(QString::fromStdWString(root.wstring())).filePath(normalized)
		);
	};
	addRoot(VCMIDirs::get().userDataPath());
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		addRoot(dataPath);
	candidates.removeDuplicates();
	for(const QString & candidate : candidates)
	{
		const QFileInfo info(candidate);
		if(info.isFile())
			return info.canonicalFilePath();
	}
	return {};
}

bool loadArchiveGroups(
	const QString & physicalPath,
	const QString & entry,
	std::map<size_t, std::vector<QImage>> & groups,
	HighResModGenerator::ResourceInfo & info,
	QString & resolvedPath,
	QString & error
);

bool loadArchiveVisual(
	const QString & physicalPath,
	const QString & entry,
	LoadedVisual & visual,
	QString & resolvedPath,
	QString & error,
	bool includeFrameThumbnails
)
{
	std::map<size_t, std::vector<QImage>> groups;
	HighResModGenerator::ResourceInfo info;
	if(!loadArchiveGroups(
		physicalPath,
		entry,
		groups,
		info,
		resolvedPath,
		error
	))
		return false;
	return loadedVisualFromGroups(
		groups,
		visual,
		error,
		includeFrameThumbnails,
		info.animation
	);
}

bool loadArchiveVisualMetadata(
	const QString & physicalPath,
	const QString & entry,
	LoadedVisual & visual,
	QString & resolvedPath,
	QString & error
)
{
	const ResourcePath resource(entry.toStdString());
	if(resource.getType() != EResType::ANIMATION)
		return loadArchiveVisual(physicalPath, entry, visual, resolvedPath, error, false);

	const QString providerSourcePath = resourceSourcePath(resource);
	const QString providerPath = localResourcePath(resource);
	const bool useProvider =
		!providerPath.isEmpty()
		&& normalizedMappingPart(providerSourcePath)
			== normalizedMappingPart(physicalPath);
	resolvedPath = useProvider ? providerPath : resolvePhysicalPath(physicalPath);
	if(resolvedPath.isEmpty())
	{
		error = QStringLiteral("Mapping source file was not found: %1")
			.arg(physicalPath);
		return false;
	}

	QByteArray rawBytes;
	try
	{
		if(useProvider)
		{
			const ISimpleResourceLoader * loader =
				CResourceHandler::get(ModScope::scopeBuiltin());
			if(!loader)
			{
				error = QStringLiteral("Resource loader is unavailable.");
				return false;
			}
			const auto stream = loader->load(resource);
			if(!stream)
			{
				error = QStringLiteral("Unable to load %1 from %2.")
					.arg(entry, QDir::toNativeSeparators(resolvedPath));
				return false;
			}
			const auto rawData = stream->readAll();
			if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			{
				error = QStringLiteral("Unable to read %1 from %2.")
					.arg(entry, QDir::toNativeSeparators(resolvedPath));
				return false;
			}
			rawBytes = QByteArray(
				reinterpret_cast<const char *>(rawData.first.get()),
				static_cast<int>(rawData.second)
			);
		}
		else
		{
			const QFileInfo fileInfo(resolvedPath);
			const QString suffix = fileInfo.suffix().toLower();
			if(suffix == QStringLiteral("zip"))
			{
				const CZipLoader loader(
					std::string(),
					boost::filesystem::path(resolvedPath.toStdWString())
				);
				if(!loader.existsResource(resource))
					return false;
				const auto stream = loader.load(resource);
				if(!stream)
					return false;
				const auto rawData = stream->readAll();
				if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
					return false;
				rawBytes = QByteArray(
					reinterpret_cast<const char *>(rawData.first.get()),
					static_cast<int>(rawData.second)
				);
			}
			else if(suffix == QStringLiteral("lod") || suffix == QStringLiteral("pac"))
			{
				const CArchiveLoader loader(
					std::string(),
					boost::filesystem::path(resolvedPath.toStdWString())
				);
				if(!loader.existsResource(resource))
					return false;
				const auto stream = loader.load(resource);
				if(!stream)
					return false;
				const auto rawData = stream->readAll();
				if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
					return false;
				rawBytes = QByteArray(
					reinterpret_cast<const char *>(rawData.first.get()),
					static_cast<int>(rawData.second)
				);
			}
			else
			{
				QFile file(resolvedPath);
				if(!file.open(QIODevice::ReadOnly))
				{
					error = QStringLiteral("Unable to open %1.")
						.arg(QDir::toNativeSeparators(resolvedPath));
					return false;
				}
				rawBytes = file.readAll();
			}
		}
	}
	catch(const std::exception & exception)
	{
		error = QString::fromUtf8(exception.what());
		return false;
	}

	HighResGenerationInternal::DefAnimationMetadata meta;
	if(!HighResGenerationInternal::inspectDefAnimationMetadata(rawBytes, meta, error))
		return loadArchiveVisual(physicalPath, entry, visual, resolvedPath, error, false);

	visual = LoadedVisual();
	visual.sourceSize = meta.largestSize;
	visual.sourceFrameCount = static_cast<int>(meta.frameReferences.size());
	visual.animation = true;
	visual.frameReferences.reserve(visual.sourceFrameCount);
	for(const auto & [group, frame] : meta.frameReferences)
		visual.frameReferences.push_back({static_cast<int>(group), static_cast<int>(frame)});
	visual.frameHashes.reserve(static_cast<int>(meta.frameHashes.size()));
	for(QByteArray & hash : meta.frameHashes)
		visual.frameHashes.push_back(std::move(hash));
	return true;
}

bool loadArchiveGroups(
	const QString & physicalPath,
	const QString & entry,
	std::map<size_t, std::vector<QImage>> & groups,
	HighResModGenerator::ResourceInfo & info,
	QString & resolvedPath,
	QString & error
)
{
	const ResourcePath resource(entry.toStdString());
	const QString providerSourcePath = resourceSourcePath(resource);
	const QString providerPath = localResourcePath(resource);
	const bool useProvider =
		!providerPath.isEmpty()
		&& normalizedMappingPart(providerSourcePath)
			== normalizedMappingPart(physicalPath);
	resolvedPath = useProvider ? providerPath : resolvePhysicalPath(physicalPath);
	if(resolvedPath.isEmpty())
	{
		error = QStringLiteral("Mapping source file was not found: %1")
			.arg(physicalPath);
		return false;
	}

	const bool loaded = useProvider
		? HighResModGenerator::loadResourceFrames(
			resource,
			groups,
			info
		)
		: HighResModGenerator::loadResourceFramesFromFile(
			resolvedPath,
			resource,
			groups,
			info
		);
	if(!loaded)
	{
		error = QStringLiteral("Unable to load %1 from %2.")
			.arg(entry, QDir::toNativeSeparators(resolvedPath));
		return false;
	}
	return true;
}

bool loadLocalFrames(
	const QString & path,
	QVector<QImage> & frames,
	QVector<QPair<int, int>> & frameReferences,
	QString & error
)
{
	frames.clear();
	frameReferences.clear();
	if(QFileInfo(path).suffix().compare("def", Qt::CaseInsensitive) != 0)
	{
		QImageReader reader(path);
		reader.setAutoTransform(true);
		const QImage image = reader.read();
		if(image.isNull())
		{
			error = QStringLiteral("Failed to decode image.");
			return false;
		}
		frames.push_back(image);
		frameReferences.push_back({0, 0});
		return true;
	}

	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to open DEF file.");
		return false;
	}

	std::map<size_t, std::vector<QImage>> groups;
	if(!HighResGenerationInternal::decodeDefAnimation(
		file.readAll(),
		groups,
		error
	))
		return false;

	return framesFromGroups(groups, frames, frameReferences, error);
}

bool isSupportedFile(const QFileInfo & info)
{
	static const QSet<QString> extensions{
		QStringLiteral("def"),
		QStringLiteral("png"),
		QStringLiteral("bmp"),
		QStringLiteral("jpg"),
		QStringLiteral("jpeg"),
		QStringLiteral("webp"),
		QStringLiteral("gif"),
		QStringLiteral("pcx"),
	};
	return info.isFile()
		&& extensions.contains(info.suffix().toLower());
}

QFileInfoList filesInDirectory(const QString & directory)
{
	const QDir dir(directory);
	QFileInfoList files = dir.entryInfoList(
		QDir::Files | QDir::Readable,
		QDir::NoSort
	);
	files.erase(
		std::remove_if(
			files.begin(),
			files.end(),
			[](const QFileInfo & info)
			{
				return !isSupportedFile(info);
			}
		),
		files.end()
	);

	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(
		files.begin(),
		files.end(),
		[&collator](const QFileInfo & left, const QFileInfo & right)
		{
			const int comparison = collator.compare(
				left.fileName(),
				right.fileName()
			);
			return comparison != 0
				? comparison < 0
				: left.fileName().compare(
					right.fileName(),
					Qt::CaseSensitive
				) < 0;
		}
	);
	return files;
}

QString localResourcePath(const ResourcePath & resource)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return {};

	const std::vector<const ISimpleResourceLoader *> providers =
		loader->getResourcesWithName(resource);
	if(providers.empty())
		return {};

	const auto path = providers.back()->getResourceName(resource);
	if(!path)
		return {};
	return QFileInfo(pathToQString(*path)).absoluteFilePath();
}

QString resourcePickerKey(const ResourcePath & resource)
{
	return QString::fromStdString(resource.getName()).toUpper()
		+ QLatin1Char('|')
		+ QString::number(static_cast<int>(resource.getType()));
}

QString resourcePickerId(const ResourcePath & resource)
{
	const QByteArray encoded = resourcePickerKey(resource)
		.toUtf8()
		.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
	return QStringLiteral("r") + QString::fromLatin1(encoded);
}

QString resourceEntryName(const ResourcePath & resource)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader)
	{
		const std::vector<const ISimpleResourceLoader *> providers =
			loader->getResourcesWithName(resource);
		for(auto provider = providers.rbegin(); provider != providers.rend(); ++provider)
		{
			if(const auto * archive = dynamic_cast<const CArchiveLoader *>(*provider))
			{
				const auto & entries = archive->getEntries();
				const auto entry = entries.find(resource);
				if(entry != entries.end())
					return QString::fromStdString(entry->second.name);
			}
			if(const auto * archive = dynamic_cast<const CZipLoader *>(*provider))
			{
				if(archive->existsResource(resource))
					return QString::fromStdString(
						archive->getEntryName(resource)
					);
			}
			const auto path = (*provider)->getResourceName(resource);
			if(path)
				return QFileInfo(pathToQString(*path)).fileName();
		}
	}

	QString extension;
	switch(resource.getType())
	{
		case EResType::ANIMATION:
			extension = QStringLiteral(".DEF");
			break;
		case EResType::IMAGE:
			extension = QStringLiteral(".PNG");
			break;
		case EResType::BMP_FONT:
			extension = QStringLiteral(".FNT");
			break;
		case EResType::MASK:
			extension = QStringLiteral(".MSK");
			break;
		case EResType::PALETTE:
			extension = QStringLiteral(".PAL");
			break;
		default:
			break;
	}
	return QString::fromStdString(resource.getOriginalName()) + extension;
}

QString resourceSourcePath(const ResourcePath & resource)
{
	const QString localPath = localResourcePath(resource);
	if(localPath.isEmpty())
		return {};

	QStringList roots;
	roots.push_back(QString::fromStdWString(
		VCMIDirs::get().userDataPath().wstring()
	));
	for(const auto & root : VCMIDirs::get().dataPaths())
		roots.push_back(QString::fromStdWString(root.wstring()));
	for(const QString & root : roots)
	{
		const QString relative = QDir(root).relativeFilePath(localPath);
		if(
			!relative.startsWith(QStringLiteral(".."))
			&& !QDir::isAbsolutePath(relative)
		)
		{
			return QDir::fromNativeSeparators(relative);
		}
	}
	return QDir::fromNativeSeparators(localPath);
}

double imageDifference(const QImage & left, const QImage & right)
{
	if(
		left.isNull()
		|| right.isNull()
		|| left.size() != right.size()
		|| left.format() != QImage::Format_RGBA8888
		|| right.format() != QImage::Format_RGBA8888
	)
		return 255.0;

	qint64 difference = 0;
	const int width = left.width();
	for(int y = 0; y < left.height(); ++y)
	{
		const uchar * leftRow = left.constScanLine(y);
		const uchar * rightRow = right.constScanLine(y);
		for(int x = 0; x < width * 4; ++x)
			difference += std::abs(
				static_cast<int>(leftRow[x])
				- static_cast<int>(rightRow[x])
			);
	}
	return static_cast<double>(difference)
		/ static_cast<double>(left.width() * left.height() * 4);
}

double visualScore(const LoadedVisual & left, const LoadedVisual & right)
{
	double bestDifference = 255.0;
	for(const QImage & leftImage : left.fingerprints)
	{
		for(const QImage & rightImage : right.fingerprints)
			bestDifference = std::min(
				bestDifference,
				imageDifference(leftImage, rightImage)
			);
	}
	if(bestDifference >= 255.0)
		return 0;

	const double leftAspect = left.sourceSize.height() > 0
		? static_cast<double>(left.sourceSize.width()) / left.sourceSize.height()
		: 1.0;
	const double rightAspect = right.sourceSize.height() > 0
		? static_cast<double>(right.sourceSize.width()) / right.sourceSize.height()
		: 1.0;
	const double aspectDifference = std::min(
		1.0,
		std::abs(std::log((leftAspect + 0.01) / (rightAspect + 0.01)))
	);
	return std::clamp(
		(1.0 - bestDifference / 255.0) * 88.0
			+ (1.0 - aspectDifference) * 12.0,
		0.0,
		100.0
	);
}

QVector<QPair<int, int>> optimalAssignment(
	const QVector<QVector<double>> & scores
)
{
	const int rows = scores.size();
	if(rows == 0)
		return {};
	const int columns = scores.front().size();
	if(columns == 0)
		return {};

	const bool transposed = rows > columns;
	const int small = transposed ? columns : rows;
	const int large = transposed ? rows : columns;
	constexpr double infinity = std::numeric_limits<double>::infinity();

	QVector<double> rowPotential(small + 1);
	QVector<double> columnPotential(large + 1);
	QVector<int> matching(large + 1);
	QVector<int> path(large + 1);

	for(int row = 1; row <= small; ++row)
	{
		matching[0] = row;
		int column0 = 0;
		QVector<double> minimum(large + 1, infinity);
		QVector<bool> used(large + 1, false);
		do
		{
			used[column0] = true;
			const int row0 = matching[column0];
			double delta = infinity;
			int column1 = 0;
			for(int column = 1; column <= large; ++column)
			{
				if(used[column])
					continue;
				const double score = transposed
					? scores[column - 1][row0 - 1]
					: scores[row0 - 1][column - 1];
				const double current = 100.0 - std::clamp(score, 0.0, 100.0)
					- rowPotential[row0]
					- columnPotential[column];
				if(current < minimum[column])
				{
					minimum[column] = current;
					path[column] = column0;
				}
				if(minimum[column] < delta)
				{
					delta = minimum[column];
					column1 = column;
				}
			}
			for(int column = 0; column <= large; ++column)
			{
				if(used[column])
				{
					rowPotential[matching[column]] += delta;
					columnPotential[column] -= delta;
				}
				else
					minimum[column] -= delta;
			}
			column0 = column1;
		}
		while(matching[column0] != 0);

		do
		{
			const int column1 = path[column0];
			matching[column0] = matching[column1];
			column0 = column1;
		}
		while(column0 != 0);
	}

	QVector<QPair<int, int>> result;
	result.reserve(small);
	for(int column = 1; column <= large; ++column)
	{
		if(matching[column] == 0)
			continue;
		if(transposed)
			result.push_back({column - 1, matching[column] - 1});
		else
			result.push_back({matching[column] - 1, column - 1});
	}
	return result;
}

QVector<QPair<int, double>> rankedCandidates(
	int item,
	const QVector<QVector<double>> & scores,
	bool scoreByLeft
)
{
	QVector<QPair<int, double>> result;
	if(scoreByLeft)
	{
		if(item < 0 || item >= scores.size())
			return result;
		for(int index = 0; index < scores[item].size(); ++index)
		{
			if(scores[item][index] >= 0.0)
				result.push_back({index, scores[item][index]});
		}
	}
	else
	{
		if(scores.empty() || item < 0 || item >= scores.front().size())
			return result;
		for(int index = 0; index < scores.size(); ++index)
		{
			if(scores[index][item] >= 0.0)
				result.push_back({index, scores[index][item]});
		}
	}
	std::sort(
		result.begin(),
		result.end(),
		[](const auto & left, const auto & right)
		{
			return left.second != right.second
				? left.second > right.second
				: left.first < right.first;
		}
	);
	if(result.size() > maxCandidates)
		result.resize(maxCandidates);
	return result;
}

}

DefPairingEditorServer::DefPairingEditorServer(QObject * parent)
	: QObject(parent)
{
	activeModId = QStringLiteral("data");
	activeConfigName = QStringLiteral("Real-ESRGAN");
	migrateLegacyConfig();
}

DefPairingEditorServer::~DefPairingEditorServer()
{
	if(scanThread.joinable())
		scanThread.join();
}

QVector<QString> DefPairingEditorServer::mountPoints() const
{
	return {
		QStringLiteral("mapping/def-pairing"),
		QStringLiteral("api/images"),
	};
}

bool DefPairingEditorServer::canHandleRequestDirectly(
	const QString &,
	const QByteArray &
) const
{
	return true;
}

bool DefPairingEditorServer::isImportantRequest(
	const QString & mountPoint,
	const QString & path,
	const QByteArray & method
) const
{
	if(mountPoint == QStringLiteral("api/images"))
		return false;
	if(method == "POST" && path == QStringLiteral("api/resource-files"))
		return false;
	return HighResWebModule::isImportantRequest(mountPoint, path, method);
}

void DefPairingEditorServer::handleRequest(
	const QString & mountPoint,
	const QString & path,
	const QString & query,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	httplib::Response editorResponse;
	if(mountPoint == QStringLiteral("api/images"))
	{
		handleImageRequest(editorResponse, method, path, query);
	}
	else
	{
		QMutexLocker locker(&requestMutex);
		const QUrlQuery queryItems(query);
		const QString requestedModId = queryItems.queryItemValue(
			QStringLiteral("mod"),
			QUrl::FullyDecoded
		);
		const QString requestedConfigName = queryItems.queryItemValue(
			QStringLiteral("config"),
			QUrl::FullyDecoded
		);
		if(!requestedModId.isEmpty() || !requestedConfigName.isEmpty())
		{
			setActiveModIdLocked(
				requestedModId.isEmpty() ? activeModId : requestedModId,
				requestedConfigName.isEmpty()
					? QStringLiteral("Real-ESRGAN")
					: requestedConfigName
			);
		}
		const QString requestedMapping = queryItems
			.queryItemValue(QStringLiteral("mapping"), QUrl::FullyDecoded)
			.trimmed();
		const bool isMappingScopedApi =
			path.startsWith(QStringLiteral("api/"))
			&& path != QStringLiteral("api/mappings")
			&& path != QStringLiteral("api/select-mapping")
			&& path != QStringLiteral("api/create-mapping")
			&& path != QStringLiteral("api/delete-mapping")
			&& path != QStringLiteral("api/resource-tree")
			&& path != QStringLiteral("api/resource-files")
			&& !path.startsWith(QStringLiteral("api/resource-detail/"));
		if(
			isMappingScopedApi
			&& !requestedMapping.isEmpty()
			&& requestedMapping.compare(
				activeMappingName,
				Qt::CaseInsensitive
			) != 0
		)
		{
			QString error;
			int errorStatus = 404;
			if(!activateMapping(requestedMapping, error, errorStatus))
			{
				sendJson(
					editorResponse,
					errorStatus,
					{{"ok", false}, {"error", error}}
				);
			}
			else
			{
				handleEditorRequest(editorResponse, method, path, body);
			}
		}
		else
		{
			handleEditorRequest(editorResponse, method, path, body);
		}
	}
	response.status = editorResponse.status;
	response.contentType = QByteArray::fromStdString(
		editorResponse.get_header_value("Content-Type")
	);
	response.body = QByteArray(
		editorResponse.body.data(),
		static_cast<int>(editorResponse.body.size())
	);
	for(const auto & [name, value] : editorResponse.headers)
	{
		const QByteArray headerName = QByteArray::fromStdString(name);
		if(headerName.compare("Content-Type", Qt::CaseInsensitive) == 0)
			continue;
		response.headers.insert(
			headerName,
			QByteArray::fromStdString(value)
		);
	}
	if(response.status == 0)
	{
		response.status = 200;
	}
}

void DefPairingEditorServer::handleEditorRequest(
	httplib::Response & response,
	const QByteArray & method,
	const QString & path,
	const QByteArray & body
)
{
	if(method == "GET")
	{
		if(path == QStringLiteral("api/status"))
		{
			sendStatus(response);
			return;
		}
		if(path == QStringLiteral("api/data"))
		{
			sendPairingData(response);
			return;
		}
		if(path == QStringLiteral("api/config"))
		{
			sendConfig(response);
			return;
		}
		if(path == QStringLiteral("api/mappings"))
		{
			sendMappings(response);
			return;
		}
		if(path == QStringLiteral("api/resource-tree"))
		{
			sendResourcePickerTree(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/resource-detail/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(parts.size() == 3)
			{
				sendResourcePickerDetail(response, parts[2]);
				return;
			}
			sendNotFound(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/thumbnail/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 5
				&& (parts[2] == QStringLiteral("left")
					|| parts[2] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[3].toInt(&idOk);
				const int frame = parts[4].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendThumbnail(response, parts[2], id, frame);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/thumbnail-atlas/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 4
				&& (parts[2] == QStringLiteral("left")
					|| parts[2] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				const int id = parts[3].toInt(&idOk);
				if(idOk)
				{
					sendThumbnailAtlas(response, parts[2], id);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/preview/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 5
				&& (parts[2] == QStringLiteral("left")
					|| parts[2] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[3].toInt(&idOk);
				const int frame = parts[4].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendPreview(response, parts[2], id, frame);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/frame/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 5
				&& (parts[2] == QStringLiteral("left")
					|| parts[2] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[3].toInt(&idOk);
				const int frame = parts[4].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendFrame(response, parts[2], id, frame);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(
			path.startsWith(QStringLiteral("api/cutout-edge/"))
			|| path.startsWith(QStringLiteral("api/cutout/"))
		)
		{
			const bool showEdges =
				path.startsWith(QStringLiteral("api/cutout-edge/"));
			const QString prefix = showEdges
				? QStringLiteral("api/cutout-edge/")
				: QStringLiteral("api/cutout/");
			const QStringList parts = path.mid(prefix.size()).split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 3
				&& (parts[0] == QStringLiteral("left")
					|| parts[0] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[1].toInt(&idOk);
				const int frame = parts[2].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendCutoutPreview(
						response,
						parts[0],
						id,
						frame,
						showEdges
					);
					return;
				}
			}
			sendNotFound(response);
			return;
		}

		const QByteArray data = resourceData(path);
		if(data.isEmpty())
		{
			sendNotFound(response);
			return;
		}
		const QByteArray contentType = path.endsWith(".js")
			? "text/javascript; charset=utf-8"
			: path.endsWith(".css")
				? "text/css; charset=utf-8"
				: "text/html; charset=utf-8";
		sendBytes(response, 200, data, contentType);
		return;
	}

	if(method == "POST")
	{
		if(path == QStringLiteral("api/resource-files"))
		{
			sendResourcePickerFiles(response, body);
			return;
		}
		if(path == QStringLiteral("api/add-resources"))
		{
			addResources(response, body);
			return;
		}
		if(path == QStringLiteral("api/select-mapping"))
		{
			selectMapping(response, body);
			return;
		}
		if(path == QStringLiteral("api/create-mapping"))
		{
			createMapping(response, body);
			return;
		}
		if(path == QStringLiteral("api/delete-mapping"))
		{
			deleteMapping(response, body);
			return;
		}
		if(path == QStringLiteral("api/scan"))
		{
			startScan(response, body);
			return;
		}
		if(path == QStringLiteral("api/manual-cutout"))
		{
			openManualCutout(response, body);
			return;
		}
		if(path == QStringLiteral("api/auto-map"))
		{
			autoMap(response);
			return;
		}
		if(path == QStringLiteral("api/pairs"))
		{
			savePairs(response, body);
			return;
		}
		if(path == QStringLiteral("api/config"))
		{
			saveConfig(response, body);
			return;
		}
		if(path == QStringLiteral("api/flagport-preview"))
		{
			sendFlagPortPreview(response, body);
			return;
		}
		if(path == QStringLiteral("api/h3shadow-preview"))
		{
			sendH3ShadowPreview(response, body);
			return;
		}
		if(path == QStringLiteral("api/clean-background-preview"))
		{
			sendCleanBackgroundPreview(response, body);
			return;
		}
	}

	sendNotFound(response);
}

void DefPairingEditorServer::sendMappings(httplib::Response & response)
{
	QJsonArray mappings;
	const QDir root(mappingsRootPath());
	const QFileInfoList directories = root.entryInfoList(
		QStringList(),
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name | QDir::IgnoreCase
	);
	for(const QFileInfo & directory : directories)
	{
		const QFileInfo mappingFile(
			QDir(directory.absoluteFilePath())
				.filePath(QStringLiteral("MAPPING.JSON"))
		);
		if(!mappingFile.isFile())
			continue;

		int pairCount = 0;
		QFile file(mappingFile.absoluteFilePath());
		if(file.open(QIODevice::ReadOnly))
		{
			const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
			pairCount = document.object()
				.value("mapping")
				.toArray()
				.size();
		}
		mappings.append(QJsonObject{
			{"name", directory.fileName()},
			{"pairCount", pairCount},
			{"modified", mappingFile.lastModified().toString(Qt::ISODate)},
			{
				"path",
				QDir::toNativeSeparators(mappingFile.absoluteFilePath())
			},
		});
	}
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"mappings", mappings},
		}
	);
}

void DefPairingEditorServer::createMapping(
	httplib::Response & response,
	const QByteArray & body
)
{
	const QJsonDocument document = QJsonDocument::fromJson(body);
	if(!document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid mapping JSON.")}}
		);
		return;
	}
	const QString requestedName = document.object()
		.value("name")
		.toString();
	const QString name = validatedMappingName(requestedName);
	if(name.isEmpty())
	{
		sendJson(
			response,
			400,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"Mapping name must be a valid single folder name."
					)
				}
			}
		);
		return;
	}

	const QDir root(mappingsRootPath());
	const QString directoryPath = root.filePath(name);
	if(QFileInfo::exists(directoryPath))
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("A mapping with this name already exists.")}
			}
		);
		return;
	}
	if(!QDir().mkpath(directoryPath))
	{
		sendJson(
			response,
			500,
			{
				{"ok", false},
				{"error", QStringLiteral("Failed to create the mapping folder.")}
			}
		);
		return;
	}

	const QString mappingPath =
		QDir(directoryPath).filePath(QStringLiteral("MAPPING.JSON"));
	QSaveFile file(mappingPath);
	const QByteArray data = QJsonDocument(
		QJsonObject{{"mapping", QJsonArray()}}
	).toJson(QJsonDocument::Indented);
	if(
		!file.open(QIODevice::WriteOnly)
		|| file.write(data) != data.size()
		|| !file.commit()
	)
	{
		QDir(directoryPath).removeRecursively();
		sendJson(
			response,
			500,
			{
				{"ok", false},
				{"error", QStringLiteral("Failed to create MAPPING.JSON.")}
			}
		);
		return;
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{
				"mapping",
				QJsonObject{
					{"name", name},
					{"pairCount", 0},
					{"path", QDir::toNativeSeparators(mappingPath)},
				}
			},
		}
	);
}

void DefPairingEditorServer::deleteMapping(
	httplib::Response & response,
	const QByteArray & body
)
{
	const QJsonDocument document = QJsonDocument::fromJson(body);
	if(!document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid mapping JSON.")}}
		);
		return;
	}
	const QString name = document.object().value("name").toString().trimmed();
	const QString mappingPath = mappingPathForName(name);
	if(name.isEmpty() || mappingPath.isEmpty())
	{
		sendJson(
			response,
			404,
			{{"ok", false}, {"error", QStringLiteral("Mapping was not found.")}}
		);
		return;
	}

	const QString directoryPath = QFileInfo(mappingPath).absolutePath();
	if(!QDir(directoryPath).removeRecursively())
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to delete the mapping.")}}
		);
		return;
	}
	if(activeMappingName.compare(name, Qt::CaseInsensitive) == 0)
		activeMappingName.clear();
	invalidatePairingData();
	sendJson(response, 200, {{"ok", true}});
}

bool DefPairingEditorServer::activateMapping(
	const QString & requestedName,
	QString & error,
	int & errorStatus
)
{
	const QString mappingPath = mappingPathForName(requestedName);
	if(requestedName.isEmpty() || mappingPath.isEmpty())
	{
		errorStatus = 404;
		error = QStringLiteral("Mapping configuration was not found.");
		return false;
	}
	const QFileInfo mappingFileInfo(mappingPath);
	const qint64 mappingMtimeMs = mappingFileInfo.lastModified().toMSecsSinceEpoch();
	const qint64 mappingSize = mappingFileInfo.size();
	if(
		requestedName.compare(activeMappingName, Qt::CaseInsensitive) == 0
		&& (pairingDataCacheValid || pairingDataCacheLiteValid)
		&& !scanning
		&& !leftItems.isEmpty()
		&& !rightItems.isEmpty()
		&& mappingMtimeMs == activeMappingFileMtimeMs
		&& mappingSize == activeMappingFileSize
	)
	{
		return true;
	}

	invalidatePairingData();
	activeMappingName = requestedName;
	activeMappingFileMtimeMs = mappingMtimeMs;
	activeMappingFileSize = mappingSize;
	QVector<PairingItem> directLeftItems;
	QVector<PairingItem> directRightItems;
	QSet<QString> loadedLeftReferences;
	QSet<QString> loadedRightReferences;
	struct MappingReference
	{
		QString physicalPath;
		QString entry;
		QString key;
	};
	struct LoadResult
	{
		PairingItem item;
		QString key;
		QString error;
		bool ok = false;
	};
	QVector<MappingReference> leftReferences;
	QVector<MappingReference> rightReferences;
	const auto splitReference = [](
		const QString & value,
		QString & physicalPath,
		QString & entry
	)
	{
		const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
		const int groupSeparator = value.lastIndexOf(
			QLatin1Char(':'),
			frameSeparator - 1
		);
		const int pathSeparator = value.lastIndexOf(
			QLatin1Char('|'),
			groupSeparator
		);
		if(
			frameSeparator <= 0
			|| groupSeparator <= 0
			|| pathSeparator <= 0
		)
			return false;
		physicalPath = value.left(pathSeparator);
		entry = value.mid(
			pathSeparator + 1,
			groupSeparator - pathSeparator - 1
		);
		return !physicalPath.isEmpty() && !entry.isEmpty();
	};
	const auto addReference = [](
		QVector<MappingReference> & references,
		QSet<QString> & loadedReferences,
		const QString & physicalPath,
		const QString & entry
	)
	{
		const QString key = physicalPath.toUpper()
			+ QLatin1Char('|')
			+ entry.toUpper();
		if(loadedReferences.contains(key))
			return;
		loadedReferences.insert(key);
		references.push_back({physicalPath, entry, key});
	};

	const auto preloadUncached = [this](
		const QVector<MappingReference> & first,
		const QVector<MappingReference> & second
	)
	{
		QVector<MappingReference> pendingRefs;
		QSet<QString> pendingKeys;
		const auto collect = [&](const QVector<MappingReference> & refs)
		{
			for(const MappingReference & reference : refs)
			{
				if(
					decodedItemCache.contains(reference.key)
					|| pendingKeys.contains(reference.key)
				)
					continue;
				pendingKeys.insert(reference.key);
				pendingRefs.push_back(reference);
			}
		};
		collect(first);
		collect(second);
		if(pendingRefs.isEmpty())
			return;

		std::vector<LoadResult> results(static_cast<size_t>(pendingRefs.size()));
		const auto loadOne = [&](size_t resultIndex)
		{
			const MappingReference & reference =
				pendingRefs.at(static_cast<int>(resultIndex));
			LoadResult & result = results[resultIndex];
			result.key = reference.key;
			LoadedVisual visual;
			QString resolvedPath;
			if(!loadArchiveVisualMetadata(
				reference.physicalPath,
				reference.entry,
				visual,
				resolvedPath,
				result.error
			))
				return;

			result.item.fileName = QFileInfo(reference.entry).fileName();
			result.item.extension =
				QFileInfo(reference.entry).suffix().toLower();
			result.item.fileSize = QFileInfo(resolvedPath).size();
			result.item.resource =
				ResourcePath(reference.entry.toStdString());
			result.item.localPath = resolvedPath;
			result.item.sourcePath = reference.physicalPath;
			result.item.sourceEntry = reference.entry;
			result.item.sourceSize = visual.sourceSize;
			result.item.sourceFrameCount = visual.sourceFrameCount;
			result.item.animation = visual.animation;
			result.item.thumbnailPngs =
				std::move(visual.frameThumbnails);
			result.item.previewFrames =
				std::move(visual.previewFrames);
			result.item.frameReferences =
				std::move(visual.frameReferences);
			result.item.fingerprints =
				std::move(visual.fingerprints);
			result.item.frameHashes =
				std::move(visual.frameHashes);
			for(const QImage & preview : visual.previews)
				result.item.previewPngs.push_back(encodePng(preview));
			result.ok = true;
		};

		const unsigned int availableThreads = std::max(
			1u,
			std::thread::hardware_concurrency()
		);
		const int threadCount = std::min<int>(
			pendingRefs.size(),
			std::min<unsigned int>(8, availableThreads)
		);
		std::atomic<size_t> next {0};
		std::vector<std::thread> workers;
		workers.reserve(threadCount);
		for(int worker = 0; worker < threadCount; ++worker)
		{
			workers.emplace_back(
				[&]()
				{
					while(true)
					{
						const size_t index = next.fetch_add(1);
						if(index >= results.size())
							break;
						loadOne(index);
					}
				}
			);
		}
		for(std::thread & worker : workers)
			worker.join();

		QString errors;
		for(LoadResult & result : results)
		{
			if(!result.ok)
			{
				if(!errors.isEmpty())
					errors += QLatin1Char(' ');
				errors += result.error;
				continue;
			}
			decodedItemCache.insert(result.key, std::move(result.item));
		}
		if(!errors.isEmpty())
		{
			if(!scanError.isEmpty())
				scanError += QLatin1Char(' ');
			scanError += errors;
		}
	};

	const auto materializeReferences = [this](
		const QVector<MappingReference> & references
	)
	{
		QVector<PairingItem> items;
		items.reserve(references.size());
		for(const MappingReference & reference : references)
		{
			const auto cached = decodedItemCache.constFind(reference.key);
			if(cached == decodedItemCache.constEnd())
				continue;
			PairingItem item = cached.value();
			item.id = items.size();
			items.push_back(std::move(item));
		}
		return items;
	};

	QJsonObject parsedMappingObject;
	bool hasParsedMappingObject = false;
	QFile mappingFile(mappingPath);
	if(mappingFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument mappingDocument = QJsonDocument::fromJson(
			mappingFile.readAll()
		);
		if(mappingDocument.isObject())
		{
			parsedMappingObject = mappingDocument.object();
			hasParsedMappingObject = true;
		}
		for(const QJsonValue & value :
			parsedMappingObject.value("mapping").toArray())
		{
			const QJsonObject mapping = value.toObject();
			const QString targetRef = mapping.value("target").toString();
			const QString sourceRef = mapping.value("source").toString();
			QString targetPhysical;
			QString targetEntry;
			QString sourcePhysical;
			QString sourceEntry;
			if(
				splitReference(
					targetRef,
					targetPhysical,
					targetEntry
				)
				&& splitReference(
					sourceRef,
					sourcePhysical,
					sourceEntry
				)
			)
			{
				addReference(
					leftReferences,
					loadedLeftReferences,
					targetPhysical,
					targetEntry
				);
				const QString normalizedTarget =
					normalizedMappingReference(targetRef);
				const QString normalizedSource =
					normalizedMappingReference(sourceRef);
				const bool sameExactFrame =
					!normalizedTarget.isEmpty()
					&& normalizedTarget.compare(
						normalizedSource,
						Qt::CaseInsensitive
					) == 0;
				if(!sameExactFrame)
				{
					addReference(
						rightReferences,
						loadedRightReferences,
						sourcePhysical,
						sourceEntry
					);
				}
			}
		}
		const auto addAnimationReference = [
			&addReference,
			&leftReferences,
			&rightReferences,
			&loadedLeftReferences,
			&loadedRightReferences
		](const QString & value, bool target)
		{
			const int separator = value.lastIndexOf(QLatin1Char('|'));
			if(separator <= 0)
				return;
			if(target)
				addReference(
					leftReferences,
					loadedLeftReferences,
					value.left(separator),
					value.mid(separator + 1)
				);
			else
				addReference(
					rightReferences,
					loadedRightReferences,
					value.left(separator),
					value.mid(separator + 1)
				);
		};
		for(const QJsonValue & value :
			parsedMappingObject.value("animations").toArray())
		{
			const QJsonObject animation = value.toObject();
			addAnimationReference(
				animation.value("target").toString(),
				true
			);
			addAnimationReference(
				animation.value("source").toString(),
				false
			);
		}
	}
	preloadUncached(leftReferences, rightReferences);
	directLeftItems = materializeReferences(leftReferences);
	directRightItems = materializeReferences(rightReferences);

	if(!directLeftItems.isEmpty() && !directRightItems.isEmpty())
	{
		leftItems = std::move(directLeftItems);
		rightItems = std::move(directRightItems);
		leftCandidates.clear();
		rightCandidates.clear();
		leftCandidates.resize(leftItems.size());
		rightCandidates.resize(rightItems.size());
		pairs.clear();
		scanError.clear();
		scanning = false;
		scanProgress.store(100);
		if(hasParsedMappingObject)
			applyMappingsDocument(parsedMappingObject);
		else
			applySavedPairings();
		const auto addCandidate = [](
			QVector<QVector<QPair<int, double>>> & values,
			int sourceId,
			int candidateId
		)
		{
			auto & candidates = values[sourceId];
			if(std::none_of(
				candidates.begin(),
				candidates.end(),
				[candidateId](const QPair<int, double> & value)
				{
					return value.first == candidateId;
				}
			))
			{
				candidates.prepend({candidateId, 100.0});
			}
		};
		for(const Pairing & pair : pairs)
		{
			if(
				pair.leftId < 0
				|| pair.leftId >= leftItems.size()
				|| pair.rightId < 0
				|| pair.rightId >= rightItems.size()
				|| (
					isSamePairingItem(
						leftItems.at(pair.leftId),
						rightItems.at(pair.rightId)
					)
					&& pair.leftFrame == pair.rightFrame
				)
			)
				continue;
			addCandidate(leftCandidates, pair.leftId, pair.rightId);
			addCandidate(rightCandidates, pair.rightId, pair.leftId);
		}
		for(const AnimationPairing & animation : animationPairs)
		{
			if(
				animation.leftId < 0
				|| animation.leftId >= leftItems.size()
				|| animation.rightId < 0
				|| animation.rightId >= rightItems.size()
				|| isSamePairingItem(
					leftItems.at(animation.leftId),
					rightItems.at(animation.rightId)
				)
			)
				continue;
			addCandidate(leftCandidates, animation.leftId, animation.rightId);
			addCandidate(rightCandidates, animation.rightId, animation.leftId);
		}
	}
	else
	{
		leftItems = std::move(directLeftItems);
		rightItems = std::move(directRightItems);
		leftCandidates.clear();
		rightCandidates.clear();
		leftCandidates.resize(leftItems.size());
		rightCandidates.resize(rightItems.size());
		pairs.clear();
		animationPairs.clear();
		maskPaths.clear();
		documentProcess = hasParsedMappingObject
			? parsedMappingObject.value("process").toObject()
			: QJsonObject{};
		scanning = false;
		scanProgress.store(100);
	}

	return true;
}

void DefPairingEditorServer::selectMapping(
	httplib::Response & response,
	const QByteArray & body
)
{
	const QJsonDocument document = QJsonDocument::fromJson(body);
	if(!document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid mapping selection JSON.")}}
		);
		return;
	}
	const QString requestedName = document.object()
		.value("name")
		.toString()
		.trimmed();
	QString error;
	int errorStatus = 404;
	if(!activateMapping(requestedName, error, errorStatus))
	{
		sendJson(
			response,
			errorStatus,
			{{"ok", false}, {"error", error}}
		);
		return;
	}

	const bool includeFrameHashes = document.object()
		.value("includeFrameHashes")
		.toBool(true);
	sendJson(
		response,
		scanning ? 202 : 200,
		{
			{"ok", true},
			{"mapping", activeMappingName},
			{"data", buildData(includeFrameHashes)},
		}
	);
}

void DefPairingEditorServer::setManualCutoutHandler(
	ManualCutoutHandler handler
)
{
	QMutexLocker locker(&requestMutex);
	manualCutoutHandler = std::move(handler);
}

void DefPairingEditorServer::openManualCutout(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid cutout JSON.")}}
		);
		return;
	}
	const bool openInBrowser = document.object().value("openInBrowser").toBool(true);
	if(openInBrowser && !manualCutoutHandler)
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("No source resource is available.")}
			}
		);
		return;
	}
	const QString requestedMapping = document.object()
		.value("mapping")
		.toString()
		.trimmed();
	if(
		!requestedMapping.isEmpty()
		&& requestedMapping.compare(activeMappingName, Qt::CaseInsensitive) != 0
	)
	{
		QString activateError;
		int errorStatus = 404;
		if(!activateMapping(requestedMapping, activateError, errorStatus))
		{
			sendJson(
				response,
				errorStatus,
				{{"ok", false}, {"error", activateError}}
			);
			return;
		}
	}
	const QString pair = document.object()
		.value("pair")
		.toString()
		.trimmed();
	const QStringList pairParts = pair.split(QLatin1Char(':'));
	bool leftIdOk = false;
	bool leftFrameOk = false;
	const int leftId = pairParts.size() == 2
		? pairParts[0].toInt(&leftIdOk)
		: -1;
	const int leftFrame = pairParts.size() == 2
		? pairParts[1].toInt(&leftFrameOk)
		: -1;
	const auto pairing = std::find_if(
		pairs.cbegin(),
		pairs.cend(),
		[leftId, leftFrame](const Pairing & value)
		{
			return value.leftId == leftId && value.leftFrame == leftFrame;
		}
	);
	const PairingItem * sourceItem = pairing == pairs.cend()
		? nullptr
		: itemForSide(QStringLiteral("right"), pairing->rightId);
	if(
		!leftIdOk
		|| !leftFrameOk
		|| pairing == pairs.cend()
		|| sourceItem == nullptr
		|| !sourceItem->resource
	)
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("The selected pair has no source resource.")}
			}
		);
		return;
	}
	const ResourcePath source = *sourceItem->resource;
	const int frame = pairing->rightFrame;
	const QString resolvedMod = activeModId.isEmpty()
		? QStringLiteral("data")
		: activeModId;
	const QString resolvedConfig = activeConfigName.isEmpty()
		? QStringLiteral("Real-ESRGAN")
		: activeConfigName;
	const QString resolvedMappingShort = activeMappingName;
	QStringList mappingParts{resolvedMod, resolvedConfig};
	if(!resolvedMappingShort.isEmpty())
		mappingParts.push_back(resolvedMappingShort);
	const QString mappingName = mappingParts.join(QLatin1Char('/'));
	if(openInBrowser)
	{
		auto handler = manualCutoutHandler;
		struct ScopedUnlock
		{
			QMutex & mutex;
			explicit ScopedUnlock(QMutex & mutex)
				: mutex(mutex)
			{
				mutex.unlock();
			}
			~ScopedUnlock()
			{
				mutex.lock();
			}
		};
		QString error;
		{
			const ScopedUnlock unlock(requestMutex);
			error = handler(source, mappingName, pair, frame);
		}
		if(!error.isEmpty())
		{
			sendJson(
				response,
				500,
				{
					{"ok", false},
					{"error", error},
				}
			);
			return;
		}
	}
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"mapping", mappingName},
			{"mappingShort", resolvedMappingShort},
			{"mod", resolvedMod},
			{"config", resolvedConfig},
			{"pair", pair},
			{"frame", frame},
		}
	);
}

void DefPairingEditorServer::autoMap(httplib::Response & response)
{
	invalidatePairingData();
	fillAnimationPairsAutomatically();
	QSet<QString> animationPairKeys;
	for(const AnimationPairing & animation : animationPairs)
	{
		animationPairKeys.insert(
			QString::number(animation.leftId)
			+ QLatin1Char(':')
			+ QString::number(animation.rightId)
		);
	}
	QVector<Pairing> retainedPairs;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
		)
			continue;
		const PairingItem & left = leftItems.at(pairing.leftId);
		const PairingItem & right = rightItems.at(pairing.rightId);
		if(!left.animation && !right.animation)
			continue;
		if(
			animationPairKeys.contains(
				QString::number(left.id)
				+ QLatin1Char(':')
				+ QString::number(right.id)
			)
		)
			retainedPairs.push_back(pairing);
	}
	pairs = std::move(retainedPairs);
	fillUnpairedAutomatically();
	sendPairingData(response);
}

void DefPairingEditorServer::startScan(
	httplib::Response & response,
	const QByteArray & body
)
{
	if(scanning)
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("A scan is already running.")}
			}
		);
		return;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid scan JSON.")}}
		);
		return;
	}

	const QJsonObject payload = document.object();
	const QString left = normalizedDirectory(
		payload.value("leftDirectory").toString()
	);
	const QString right = normalizedDirectory(
		payload.value("rightDirectory").toString()
	);
	QString error;
	if(!beginScan(left, right, error))
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", error}}
		);
		return;
	}

	sendJson(
		response,
		202,
		{{"ok", true}, {"scanning", true}, {"progress", 0}}
	);
}

bool DefPairingEditorServer::beginScan(
	const QString & left,
	const QString & right,
	QString & error
)
{
	if(left.isEmpty() || !QFileInfo(left).isDir())
	{
		error = QStringLiteral("DEF1 directory is invalid.");
		return false;
	}
	if(right.isEmpty() || !QFileInfo(right).isDir())
	{
		error = QStringLiteral("DEF2 directory is invalid.");
		return false;
	}
	if(scanning)
	{
		error = QStringLiteral("A scan is already running.");
		return false;
	}
	if(scanThread.joinable())
		scanThread.join();

	leftDirectory = left;
	rightDirectory = right;
	scanError.clear();
	invalidatePairingData();
	scanProgress = 0;
	scanning = true;

	QSettings settings;
	settings.setValue(
		QStringLiteral("highres/defPairing/leftDirectory"),
		leftDirectory
	);
	settings.setValue(
		QStringLiteral("highres/defPairing/rightDirectory"),
		rightDirectory
	);

	scanThread = std::thread(
		[this, left, right]()
		{
			ScanResult result;
			const QFileInfoList leftFiles = filesInDirectory(left);
			const QFileInfoList rightFiles = filesInDirectory(right);
			const int total = leftFiles.size() + rightFiles.size();
			int completed = 0;

			auto loadSide = [&](const QFileInfoList & files, QVector<PairingItem> & items)
			{
				items.reserve(files.size());
				for(int index = 0; index < files.size(); ++index)
				{
					const QFileInfo & info = files.at(index);
					LoadedVisual loaded;
					QString loadError;
					const bool isDef =
						info.suffix().compare("def", Qt::CaseInsensitive) == 0;
					const bool ok = isDef
						? loadDefAnimation(info.absoluteFilePath(), loaded, loadError)
						: loadStandardImage(info.absoluteFilePath(), loaded);
					++completed;
					scanProgress.store(total > 0 ? completed * 100 / total : 100);
					if(!ok)
						continue;

					PairingItem item;
					item.id = items.size();
					item.fileName = info.fileName();
					item.extension = info.suffix().toLower();
					item.fileSize = info.size();
					item.sourceSize = loaded.sourceSize;
					item.sourceFrameCount = loaded.sourceFrameCount;
					item.animation = loaded.animation;
					item.localPath = info.absoluteFilePath();
					item.sourcePath = info.absoluteFilePath();
					item.sourceEntry = info.fileName();
					item.previewFrames = std::move(loaded.previewFrames);
					item.frameReferences = std::move(loaded.frameReferences);
					item.fingerprints = std::move(loaded.fingerprints);
					item.frameHashes = std::move(loaded.frameHashes);
					for(const QImage & preview : loaded.previews)
						item.previewPngs.push_back(encodePng(preview));
					items.push_back(std::move(item));
				}
			};

			loadSide(leftFiles, result.leftItems);
			loadSide(rightFiles, result.rightItems);
			if(result.leftItems.isEmpty() || result.rightItems.isEmpty())
			{
				result.error = QStringLiteral(
					"No supported DEF or image files were found."
				);
				QMutexLocker locker(&requestMutex);
				finishScan(std::move(result));
				return;
			}

			QVector<QVector<double>> scores(
				result.leftItems.size(),
				QVector<double>(result.rightItems.size(), 0.0)
			);
			for(int leftIndex = 0; leftIndex < result.leftItems.size(); ++leftIndex)
			{
				const PairingItem & leftItem = result.leftItems.at(leftIndex);
				LoadedVisual leftVisual;
				leftVisual.sourceSize = leftItem.sourceSize;
				leftVisual.fingerprints = leftItem.fingerprints;
				for(int rightIndex = 0; rightIndex < result.rightItems.size(); ++rightIndex)
				{
					const PairingItem & rightItem = result.rightItems.at(rightIndex);
					if(isSamePairingItem(leftItem, rightItem))
					{
						scores[leftIndex][rightIndex] = -1.0;
						continue;
					}
					LoadedVisual rightVisual;
					rightVisual.sourceSize = rightItem.sourceSize;
					rightVisual.fingerprints = rightItem.fingerprints;
					scores[leftIndex][rightIndex] = visualScore(
						leftVisual,
						rightVisual
					);
				}
			}

			for(int index = 0; index < result.leftItems.size(); ++index)
				result.leftCandidates.push_back(
					rankedCandidates(index, scores, true)
				);
			for(int index = 0; index < result.rightItems.size(); ++index)
				result.rightCandidates.push_back(
					rankedCandidates(index, scores, false)
				);

			QVector<Pairing> autoPairs;
			for(const auto & [leftIndex, rightIndex] : optimalAssignment(scores))
			{
				const PairingItem & leftItem =
					result.leftItems.at(leftIndex);
				const PairingItem & rightItem =
					result.rightItems.at(rightIndex);
				if(isSamePairingItem(leftItem, rightItem))
					continue;
				const int frameCount = std::min(
					std::max(1, leftItem.sourceFrameCount),
					std::max(1, rightItem.sourceFrameCount)
				);
				for(int frame = 0; frame < frameCount; ++frame)
				{
					autoPairs.push_back({
						leftIndex,
						frame,
						rightIndex,
						frame,
						scores[leftIndex][rightIndex],
						false
					});
				}
			}

			{
				QMutexLocker locker(&requestMutex);
				invalidatePairingData();
				leftItems = std::move(result.leftItems);
				rightItems = std::move(result.rightItems);
				leftCandidates = std::move(result.leftCandidates);
				rightCandidates = std::move(result.rightCandidates);
				scanError = std::move(result.error);
				pairs = std::move(autoPairs);
				if(scanError.isEmpty())
					applySavedPairings();
				scanning = false;
				scanProgress.store(100);
			}
		}
	);
	return true;
}

void DefPairingEditorServer::finishScan(ScanResult result)
{
	invalidatePairingData();
	leftItems = std::move(result.leftItems);
	rightItems = std::move(result.rightItems);
	leftCandidates = std::move(result.leftCandidates);
	rightCandidates = std::move(result.rightCandidates);
	scanError = std::move(result.error);
	if(scanError.isEmpty())
		applySavedPairings();
	scanning = false;
	scanProgress.store(100);
}

void DefPairingEditorServer::savePairs(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid pairing JSON.")}}
		);
		return;
	}

	const QString requestedMapping = validatedMappingName(
		document.object().value("mapping").toString()
	);
	if(
		!requestedMapping.isEmpty()
		&& !activeMappingName.isEmpty()
		&& requestedMapping.compare(activeMappingName, Qt::CaseInsensitive) != 0
	)
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"当前服务端已切换到其他映射 (%1)，已阻止覆盖保存；请刷新当前页面后重试。"
					).arg(activeMappingName),
				},
			}
		);
		return;
	}

	QHash<QString, int> leftByName;
	QHash<QString, int> rightByName;
	for(const PairingItem & item : leftItems)
		leftByName.insert(item.fileName, item.id);
	for(const PairingItem & item : rightItems)
		rightByName.insert(item.fileName, item.id);

	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QVector<Pairing> updated;
	const QJsonArray incomingPairs = document.object().value("pairs").toArray();
	for(const QJsonValue & value : incomingPairs)
	{
		const QJsonObject object = value.toObject();
		const QString leftName = object.value("left").toString();
		const QString rightName = object.value("right").toString();
		const auto left = leftByName.constFind(leftName);
		const auto right = rightByName.constFind(rightName);
		if(left == leftByName.constEnd() || right == rightByName.constEnd())
			continue;
		const PairingItem & leftItem = leftItems.at(left.value());
		const PairingItem & rightItem = rightItems.at(right.value());
		int leftFrame = object.value("leftFrameIndex").toInt(-1);
		int rightFrame = object.value("rightFrameIndex").toInt(-1);
		if(leftFrame < 0 && object.contains("leftGroup"))
		{
			leftFrame = frameIndexForReference(
				leftItem,
				object.value("leftGroup").toInt(0),
				object.value("leftFrame").toInt(0)
			);
		}
		if(rightFrame < 0 && object.contains("rightGroup"))
		{
			rightFrame = frameIndexForReference(
				rightItem,
				object.value("rightGroup").toInt(0),
				object.value("rightFrame").toInt(0)
			);
		}
		if(
			leftFrame < 0
			|| leftFrame >= leftItem.sourceFrameCount
			|| rightFrame < 0
			|| rightFrame >= rightItem.sourceFrameCount
			|| (isSamePairingItem(leftItem, rightItem) && leftFrame == rightFrame)
		)
			continue;
		const QString leftKey = frameKey(
			QStringLiteral("left"),
			left.value(),
			leftFrame
		);
		QJsonObject process = object.value("process").toObject();
		if(usedLeft.contains(leftKey))
			continue;
		usedLeft.insert(leftKey);
		const QString documentAlgorithm = documentProcess
			.value(QStringLiteral("algorithm"))
			.toString()
			.trimmed();
		const bool documentHasBuiltin = isBuiltinAlgorithm(documentAlgorithm);
		QString cutoutMode = object.value(QStringLiteral("cutoutMode"))
			.toString(QStringLiteral("none"))
			.trimmed()
			.toLower();
		if(cutoutMode == QStringLiteral("auto"))
			cutoutMode = QStringLiteral("manual");
		if(
			cutoutMode != QStringLiteral("manual")
			&& cutoutMode != QStringLiteral("builtin")
		)
			cutoutMode = QStringLiteral("none");
		const QString processAlgorithm = process
			.value(QStringLiteral("algorithm"))
			.toString()
			.trimmed();
		const bool hasExplicitAlgorithm =
			process.contains(QStringLiteral("algorithm"));
		if(
			cutoutMode == QStringLiteral("none")
			&& !hasExplicitAlgorithm
			&& documentHasBuiltin
		)
		{
			cutoutMode = QStringLiteral("builtin");
		}
		if(cutoutMode == QStringLiteral("builtin"))
		{
			if(isBuiltinAlgorithm(processAlgorithm))
				process[QStringLiteral("algorithm")] = processAlgorithm;
			else if(documentHasBuiltin)
				process[QStringLiteral("algorithm")] = documentAlgorithm;
			else
				cutoutMode = explicitCutoutFromProcess(process);
		}
		if(cutoutMode == QStringLiteral("builtin"))
		{
			if(documentProcess.contains(QStringLiteral("cutout")))
			{
				process[QStringLiteral("cutout")] =
					documentProcess.value(QStringLiteral("cutout"));
			}
			else
			{
				process.remove(QStringLiteral("cutout"));
			}
			if(documentProcess.contains(QStringLiteral("operations")))
			{
				process[QStringLiteral("operations")] =
					documentProcess.value(QStringLiteral("operations"));
			}
			if(documentProcess.contains(QStringLiteral("inputs")))
			{
				process[QStringLiteral("inputs")] =
					documentProcess.value(QStringLiteral("inputs"));
			}
			if(documentProcess.contains(QStringLiteral("mode")))
			{
				process[QStringLiteral("mode")] =
					documentProcess.value(QStringLiteral("mode"));
			}
		}
		else
		{
			const bool keepSpecialForegroundManual =
				processAlgorithm == QStringLiteral("special.foreground")
				&& cutoutMode == QStringLiteral("manual");
			if(
				!keepSpecialForegroundManual
				&& (isBuiltinAlgorithm(processAlgorithm)
					|| (documentHasBuiltin && !hasExplicitAlgorithm))
			)
			{
				process[QStringLiteral("algorithm")] =
					QStringLiteral("precomposed");
			}
			if(documentHasBuiltin && !keepSpecialForegroundManual)
			{
				if(
					!documentProcess.value(QStringLiteral("operations"))
						.toArray()
						.isEmpty()
					&& !process.contains(QStringLiteral("operations"))
				)
				{
					process[QStringLiteral("operations")] = QJsonArray{};
				}
				if(
					!documentProcess.value(QStringLiteral("inputs"))
						.toArray()
						.isEmpty()
					&& !process.contains(QStringLiteral("inputs"))
				)
				{
					process[QStringLiteral("inputs")] = QJsonArray{};
				}
				if(
					documentProcess.value(QStringLiteral("mode"))
						.toString()
						.compare(QStringLiteral("compose"), Qt::CaseInsensitive) == 0
					&& !process.contains(QStringLiteral("mode"))
				)
				{
					process[QStringLiteral("mode")] = QStringLiteral("replace");
				}
			}
			if(cutoutMode == QStringLiteral("none"))
			{
				if(
					explicitCutoutFromProcess(documentProcess)
					!= QStringLiteral("none")
				)
					process[QStringLiteral("cutout")] = QStringLiteral("NONE");
				else
					process.remove(QStringLiteral("cutout"));
			}
			else
			{
				if(!process.contains(QStringLiteral("fit")))
					process[QStringLiteral("fit")] = QStringLiteral("ASPECT_FIT");
				process[QStringLiteral("cutout")] = cutoutMode.toUpper();
			}
		}
		updated.push_back({
			left.value(),
			leftFrame,
			right.value(),
			rightFrame,
			object.value("score").toDouble(),
			object.value("locked").toBool(false),
			cutoutMode,
			process
		});
	}

	if(!incomingPairs.isEmpty() && updated.isEmpty())
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"提交的配对项与当前载入的映射 (%1) 不匹配，已阻止清空保存。"
					).arg(activeMappingName),
				},
			}
		);
		return;
	}

	const auto externalTargets = collectExternalTargetMappings(
		effectiveActiveMappingName()
	);
	QVector<QPair<QString, QStringList>> externalConflicts;
	for(const Pairing & pairing : updated)
	{
		const QString targetRef = normalizedMappingReference(
			referenceForItem(leftItems.at(pairing.leftId), pairing.leftFrame)
		);
		if(targetRef.isEmpty())
			continue;
		const auto it = externalTargets.constFind(targetRef);
		if(it == externalTargets.constEnd() || it.value().isEmpty())
			continue;
		QStringList owners;
		for(const ExternalMappingEntry & entry : it.value())
			owners.push_back(entry.mappingName);
		externalConflicts.push_back({targetRef, owners});
	}
	if(!externalConflicts.isEmpty())
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"目标帧已在其他映射中配置，已阻止重复保存：%1（请先在对应映射中解绑后再绑定）。"
					).arg(formatTargetConflictSummary(externalConflicts)),
				},
			}
		);
		return;
	}

	pairs = std::move(updated);
	invalidatePairingData();
	QString saveError;
	saveMappingsFile(saveError);
	if(!saveError.isEmpty())
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", saveError}}
		);
		return;
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(mappingsPath())},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"count", pairs.size()}
		}
	);
}

void DefPairingEditorServer::saveMappingsFile(QString & error) const
{
	const QString path = mappingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open mapping file: %1")
			.arg(QDir::toNativeSeparators(path));
		return;
	}
	file.write(
		QJsonDocument(mappingsDocument()).toJson(QJsonDocument::Indented)
	);
	if(!file.commit())
	{
		error = QStringLiteral("Failed to save mapping file: %1")
			.arg(QDir::toNativeSeparators(path));
	}
}

void DefPairingEditorServer::sendConfig(httplib::Response & response)
{
	const QString path = mappingsPath();
	QFile file(path);
	QByteArray data;
	if(file.open(QIODevice::ReadOnly))
	{
		data = file.readAll();
	}
	if(data.isEmpty())
	{
		data = QJsonDocument(mappingsDocument())
			.toJson(QJsonDocument::Indented);
	}
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(path)},
			{"text", QString::fromUtf8(data)},
		}
	);
}

void DefPairingEditorServer::saveConfig(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError requestError;
	const QJsonDocument request = QJsonDocument::fromJson(body, &requestError);
	if(
		requestError.error != QJsonParseError::NoError
		|| !request.isObject()
	)
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid config request.")}}
		);
		return;
	}

	const QString text = request.object().value("text").toString();
	QJsonParseError configError;
	const QJsonDocument config = QJsonDocument::fromJson(
		text.toUtf8(),
		&configError
	);
	if(
		configError.error != QJsonParseError::NoError
		|| !config.isObject()
	)
	{
		sendJson(
			response,
			400,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral("Invalid mapping JSON: %1")
						.arg(configError.errorString())
				}
			}
		);
		return;
	}

	const QJsonArray mappingEntries = config.object().value("mapping").toArray();
	QSet<QString> seenTargets;
	QStringList duplicateTargets;
	const auto externalTargets = collectExternalTargetMappings(
		effectiveActiveMappingName()
	);
	QVector<QPair<QString, QStringList>> externalConflicts;
	QSet<QString> reportedConflicts;
	for(const QJsonValue & entryValue : mappingEntries)
	{
		const QString targetRef = normalizedMappingReference(
			entryValue.toObject().value("target").toString()
		);
		if(targetRef.isEmpty())
			continue;
		if(seenTargets.contains(targetRef))
		{
			const QString shortName = shortMappingReferenceName(targetRef);
			if(!duplicateTargets.contains(shortName))
				duplicateTargets.push_back(shortName);
			continue;
		}
		seenTargets.insert(targetRef);
		const auto it = externalTargets.constFind(targetRef);
		if(
			it != externalTargets.constEnd()
			&& !it.value().isEmpty()
			&& !reportedConflicts.contains(targetRef)
		)
		{
			reportedConflicts.insert(targetRef);
			QStringList owners;
			for(const ExternalMappingEntry & entry : it.value())
				owners.push_back(entry.mappingName);
			externalConflicts.push_back({targetRef, owners});
		}
	}
	if(!duplicateTargets.isEmpty())
	{
		const int previewLimit = 5;
		QString summary = duplicateTargets.mid(0, previewLimit)
			.join(QStringLiteral("、"));
		if(duplicateTargets.size() > previewLimit)
			summary += QStringLiteral(" 等共 %1 项").arg(duplicateTargets.size());
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"当前 JSON 存在重复的目标帧映射：%1（每个目标帧只能有一个唯一映射）。"
					).arg(summary),
				},
			}
		);
		return;
	}
	if(!externalConflicts.isEmpty())
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"目标帧已在其他映射中配置，已阻止重复保存：%1（请先在对应映射中解绑后再保存）。"
					).arg(formatTargetConflictSummary(externalConflicts)),
				},
			}
		);
		return;
	}

	if(!applyMappingsDocument(config.object()))
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"The JSON does not match the current target and source files."
					)
				},
			}
		);
		return;
	}
	invalidatePairingData();

	const QString path = mappingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
	{
		QFile::copy(path, path + QStringLiteral(".backup"));
	}
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to open mapping file.")}}
		);
		return;
	}
	file.write(text.toUtf8());
	if(!file.commit())
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to save mapping file.")}}
		);
		return;
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(path)},
			{"data", buildData()},
		}
	);
}

void DefPairingEditorServer::setResourcePickerTree(
	const QJsonArray & groups,
	const QString & sourceLabel
)
{
	QMutexLocker locker(&resourcePickerSyncMutex);
	pendingResourcePickerTree = groups;
	pendingResourcePickerLabel = sourceLabel.trimmed();
	pendingResourcePickerUpdate = true;
}

void DefPairingEditorServer::sendPairingData(httplib::Response & response)
{
	sendJson(response, 200, buildData());
}

void DefPairingEditorServer::sendStatus(httplib::Response & response)
{
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"scanning", scanning},
			{"progress", scanProgress.load()},
			{"error", scanError},
			{"leftCount", leftItems.size()},
			{"rightCount", rightItems.size()},
			{"pairCount", pairs.size()}
		}
	);
}

QJsonObject DefPairingEditorServer::resourcePickerFileJson(
	const ResourcePath & resource
) const
{
	const QString entryName = resourceEntryName(resource);
	return {
		{"id", resourcePickerId(resource)},
		{"name", QFileInfo(entryName).fileName()},
		{
			"path",
			QString::fromStdString(resource.getOriginalName())
		},
		{"extension", QFileInfo(entryName).suffix().toLower()},
		{"type", static_cast<int>(resource.getType())},
		{"animation", resource.getType() == EResType::ANIMATION},
	};
}

QJsonObject DefPairingEditorServer::resourcePickerDetailJson(
	const ResourcePath & resource
) const
{
	QVector<QImage> frames;
	HighResModGenerator::ResourceInfo info;
	if(
		!HighResModGenerator::loadResourcePreview(
			resource,
			frames,
			info
		)
		|| frames.isEmpty()
	)
	{
		return {};
	}

	const auto firstFrame = std::find_if(
		frames.cbegin(),
		frames.cend(),
		[](const QImage & frame)
		{
			return !frame.isNull();
		}
	);
	if(firstFrame == frames.cend())
		return {};

	const QJsonObject file = resourcePickerFileJson(resource);
	return {
		{"id", file.value("id")},
		{"name", file.value("name")},
		{"path", file.value("path")},
		{"type", file.value("type")},
		{"animation", file.value("animation")},
		{"width", info.dimensions.width()},
		{"height", info.dimensions.height()},
		{
			"frameCount",
			info.frameCount > 0 ? info.frameCount : frames.size()
		},
		{"size", info.byteSize},
		{
			"preview",
			QStringLiteral("data:image/png;base64,")
				+ QString::fromLatin1(
					encodePng(centeredPreview(*firstFrame)).toBase64()
				)
		},
	};
}

bool DefPairingEditorServer::resourcePickerItem(
	const ResourcePath & resource,
	PairingItem & item,
	QString & error
) const
{
	QVector<QImage> frames;
	HighResModGenerator::ResourceInfo info;
	if(
		!HighResModGenerator::loadResourcePreview(
			resource,
			frames,
			info
		)
		|| frames.isEmpty()
	)
	{
		error = QStringLiteral("Unable to load %1.")
			.arg(QString::fromStdString(resource.getOriginalName()));
		return false;
	}

	const QString entryName = resourceEntryName(resource);
	item.fileName = QFileInfo(entryName).fileName();
	item.extension = QFileInfo(entryName).suffix().toLower();
	item.fileSize = info.byteSize;
	item.sourceSize = info.dimensions.isValid()
		? info.dimensions
		: frames.front().size();
	item.sourceFrameCount = frames.size();
	item.animation = info.animation;
	item.resource = resource;
	item.localPath = localResourcePath(resource);
	item.sourcePath = resourceSourcePath(resource);
	item.sourceEntry = entryName;

	std::vector<HighResModGenerator::ResourceFrameReference> references;
	if(HighResModGenerator::resourceFrameReferences(resource, references))
	{
		for(const auto & reference : references)
		{
			item.frameReferences.push_back({
				static_cast<int>(reference.groupIndex),
				static_cast<int>(reference.frameIndex)
			});
		}
	}
	if(item.frameReferences.size() != item.sourceFrameCount)
	{
		item.frameReferences.clear();
		for(int frame = 0; frame < item.sourceFrameCount; ++frame)
			item.frameReferences.push_back({0, frame});
	}

	item.thumbnailPngs.resize(item.sourceFrameCount);
	item.frameHashes.reserve(item.sourceFrameCount);
	for(const QImage & frame : frames)
		item.frameHashes.push_back(imageContentHash(frame));
	for(const int frame :
		sampledFrames(item.sourceFrameCount, maxPreviewFrames))
	{
		const QImage & image = frames.at(frame);
		item.previewFrames.push_back(frame);
		item.previewPngs.push_back(encodePng(centeredPreview(image)));
		item.thumbnailPngs[frame] = encodeThumbnail(image);
		item.fingerprints.push_back(fingerprint(image));
	}
	return !item.previewPngs.isEmpty();
}

void DefPairingEditorServer::ensureResourcePicker()
{
	{
		QMutexLocker locker(&resourcePickerSyncMutex);
		if(pendingResourcePickerUpdate)
		{
			resourcePickerSourceTree = pendingResourcePickerTree;
			resourcePickerSourceLabel = pendingResourcePickerLabel;
			pendingResourcePickerUpdate = false;
			resourcePickerReady = false;
		}
	}
	if(resourcePickerReady)
		return;

	resourcePickerGroups.clear();
	resourcePickerFilesByNode.clear();
	resourcePickerResources.clear();
	resourcePickerDetailCache.clear();
	resourcePickerAllResources.clear();
	resourcePickerError.clear();

	const auto catalog = HighResModGenerator::categorizedResources();
	QHash<QString, ResourcePath> catalogLookup;
	for(const auto & [category, resources] : catalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
			catalogLookup.insert(resourcePickerKey(resource), resource);
	}

	QSet<QString> assignedResources;
	const auto appendResource = [](
		ResourcePickerNode & node,
		const QString & resourceName,
		int resourceType,
		const QHash<QString, ResourcePath> & lookup,
		QSet<QString> & assigned,
		QVector<ResourcePath> & allResources
	)
	{
		if(
			resourceName.isEmpty()
			|| resourceType < static_cast<int>(EResType::TEXT)
			|| resourceType > static_cast<int>(EResType::UNDEFINED)
		)
		{
			return;
		}
		const ResourcePath requested(
			resourceName.toStdString(),
			static_cast<EResType>(resourceType)
		);
		const QString key = resourcePickerKey(requested);
		const auto resource = lookup.constFind(key);
		if(assigned.contains(key))
			return;
		assigned.insert(key);
		const ResourcePath selected = resource == lookup.constEnd()
			? requested
			: resource.value();
		allResources.push_back(selected);
		node.files.push_back(selected);
	};

	QJsonArray treeGroups = resourcePickerSourceTree;
	if(treeGroups.isEmpty())
	{
		QStringList treeFiles{
			QDir(modConfigRootPath()).filePath(
				QStringLiteral("category.json")
			),
		};
		if(activeModId.compare(QStringLiteral("data"), Qt::CaseInsensitive) == 0)
		{
			treeFiles.push_back(
				QDir(QCoreApplication::applicationDirPath()).filePath(
					QStringLiteral("config/highres-resource-tree.json")
				)
			);
		}

		for(const QString & treePath : treeFiles)
		{
			QFile file(treePath);
			if(!file.open(QIODevice::ReadOnly))
				continue;
			QJsonParseError parseError;
			const QJsonDocument document = QJsonDocument::fromJson(
				file.readAll(),
				&parseError
			);
			if(
				parseError.error == QJsonParseError::NoError
				&& document.isObject()
			)
			{
				const QJsonObject root = document.object();
				if(root.value("dirs").isArray())
				{
					treeGroups = root.value("dirs").toArray();
					const QJsonArray rootFiles = root.value("files").toArray();
					if(!rootFiles.isEmpty())
					{
						treeGroups.prepend(
							QJsonObject{
								{"name", root.value("name").toString(
									QStringLiteral("Root directory")
								)},
								{"files", rootFiles},
								{"dirs", QJsonArray()},
							}
						);
					}
				}
				else
				{
					treeGroups = root.value("groups").toArray();
				}
				if(!treeGroups.isEmpty())
					break;
			}
			else
			{
				qWarning(
					"DEF pairing resource tree: failed to parse %s: %s",
					qPrintable(QDir::toNativeSeparators(treePath)),
					qPrintable(parseError.errorString())
				);
			}
		}
		if(treeGroups.isEmpty())
		{
			qWarning(
				"DEF pairing resource tree: no category.json found under %s",
				qPrintable(QDir::toNativeSeparators(modConfigRootPath()))
			);
		}
	}

	std::function<ResourcePickerNode(const QJsonObject &, const QString &)>
		loadNode;
	loadNode = [&](const QJsonObject & object, const QString & id)
	{
		ResourcePickerNode node;
		node.id = id;
		node.name = object.value("name").toString().trimmed();
		for(const QJsonValue & value : object.value("files").toArray())
		{
			const QJsonObject fileObject = value.toObject();
			appendResource(
				node,
				fileObject.value("name").toString(),
				fileObject.value("type").toInt(-1),
				catalogLookup,
				assignedResources,
				resourcePickerAllResources
			);
		}

		QJsonArray children = object.value("dirs").toArray();
		for(const QJsonValue & child : object.value("folders").toArray())
			children.append(child);
		for(const QJsonValue & child : object.value("children").toArray())
			children.append(child);
		for(int index = 0; index < children.size(); ++index)
		{
			ResourcePickerNode child = loadNode(
				children.at(index).toObject(),
				id + QLatin1Char('-') + QString::number(index)
			);
			if(!child.name.isEmpty())
				node.children.push_back(std::move(child));
		}
		return node;
	};
	for(int index = 0; index < treeGroups.size(); ++index)
	{
		ResourcePickerNode group = loadNode(
			treeGroups.at(index).toObject(),
			QStringLiteral("g") + QString::number(index)
		);
		if(!group.name.isEmpty())
			resourcePickerGroups.push_back(std::move(group));
	}

	if(resourcePickerGroups.isEmpty())
	{
		ResourcePickerNode root;
		root.id = QStringLiteral("g0");
		root.name = QStringLiteral("资源");
		QHash<QString, int> categoryIndexes;
		for(const auto & [category, resources] : catalog)
		{
			if(resources.empty())
				continue;
			const QString categoryName = HighResModGenerator::categoryKey(
				HighResModGenerator::semanticCategoryForResource(
					resources.front()
				)
			);
			const QString displayName = categoryName.isEmpty()
				? QStringLiteral("other")
				: categoryName;
			auto categoryIndex = categoryIndexes.find(displayName);
			if(categoryIndex == categoryIndexes.end())
			{
				ResourcePickerNode child;
				child.id = QStringLiteral("g0-")
					+ QString::number(root.children.size());
				child.name = displayName;
				categoryIndexes.insert(
					displayName,
					root.children.size()
				);
				root.children.push_back(std::move(child));
				categoryIndex = categoryIndexes.find(displayName);
			}
			ResourcePickerNode & child = root.children[categoryIndex.value()];
			for(const ResourcePath & resource : resources)
			{
				const QString key = resourcePickerKey(resource);
				if(assignedResources.contains(key))
					continue;
				assignedResources.insert(key);
				child.files.push_back(resource);
				resourcePickerAllResources.push_back(resource);
			}
		}
		if(!root.children.empty())
			resourcePickerGroups.push_back(std::move(root));
	}

	QVector<ResourcePath> unassigned;
	for(auto resource = catalogLookup.cbegin();
		resource != catalogLookup.cend();
		++resource)
	{
		if(!assignedResources.contains(resource.key()))
			unassigned.push_back(resource.value());
	}
	if(!unassigned.empty())
	{
		ResourcePickerNode group;
		group.id = QStringLiteral("g-unclassified");
		group.name = QStringLiteral("文件结构");
		QHash<QString, int> categoryIndexes;
		for(const ResourcePath & resource : unassigned)
		{
			QString categoryName = HighResModGenerator::categoryKey(
				HighResModGenerator::semanticCategoryForResource(resource)
			);
			if(categoryName.isEmpty())
				categoryName = QStringLiteral("other");
			auto categoryIndex = categoryIndexes.find(categoryName);
			if(categoryIndex == categoryIndexes.end())
			{
				ResourcePickerNode child;
				child.id = group.id + QLatin1Char('-')
					+ QString::number(group.children.size());
				child.name = categoryName;
				categoryIndexes.insert(
					categoryName,
					group.children.size()
				);
				group.children.push_back(std::move(child));
				categoryIndex = categoryIndexes.find(categoryName);
			}
			group.children[categoryIndex.value()].files.push_back(resource);
			const QString key = resourcePickerKey(resource);
			assignedResources.insert(key);
			resourcePickerAllResources.push_back(resource);
		}
		resourcePickerGroups.push_back(std::move(group));
	}

	const auto sortFiles = [](QVector<ResourcePath> & files)
	{
		std::sort(
			files.begin(),
			files.end(),
			[](const ResourcePath & left, const ResourcePath & right)
			{
				const QString leftName = QString::fromStdString(
					left.getOriginalName()
				);
				const QString rightName = QString::fromStdString(
					right.getOriginalName()
				);
				const int comparison = leftName.compare(
					rightName,
					Qt::CaseInsensitive
				);
				return comparison != 0
					? comparison < 0
					: leftName < rightName;
			}
		);
	};
	std::function<bool(ResourcePickerNode &)> prepareNode;
	prepareNode = [&](ResourcePickerNode & node)
	{
		sortFiles(node.files);
		for(size_t index = 0; index < node.children.size();)
		{
			if(prepareNode(node.children[index]))
				++index;
			else
				node.children.erase(node.children.begin() + index);
		}
		resourcePickerFilesByNode.insert(node.id, node.files);
		for(const ResourcePath & resource : node.files)
			resourcePickerResources.insert(
				resourcePickerId(resource),
				resource
			);
		return !node.files.empty() || !node.children.empty();
	};
	for(size_t index = 0; index < resourcePickerGroups.size();)
	{
		if(prepareNode(resourcePickerGroups[index]))
			++index;
		else
			resourcePickerGroups.erase(
				resourcePickerGroups.begin() + index
			);
	}
	sortFiles(resourcePickerAllResources);
	if(resourcePickerGroups.empty())
	{
		resourcePickerError = QStringLiteral(
			"No image or animation resources were found."
		);
	}
	resourcePickerReady = true;
}

void DefPairingEditorServer::setActiveModId(
	const QString & modId,
	const QString & configName
)
{
	QMutexLocker locker(&requestMutex);
	setActiveModIdLocked(modId, configName);
}

void DefPairingEditorServer::setActiveModIdLocked(
	const QString & modId,
	const QString & configName
)
{
	QString normalized = safeConfigDirectoryName(modId);
	if(normalized.isEmpty())
		normalized = QStringLiteral("data");
	QString normalizedConfig = safeConfigDirectoryName(configName);
	if(normalizedConfig.isEmpty())
		normalizedConfig = QStringLiteral("Real-ESRGAN");
	if(
		activeModId.compare(normalized, Qt::CaseInsensitive) == 0
		&& activeConfigName.compare(
			normalizedConfig,
			Qt::CaseInsensitive
		) == 0
	)
		return;

	activeModId = normalized;
	activeConfigName = normalizedConfig;
	activeMappingName.clear();
	leftItems.clear();
	rightItems.clear();
	leftCandidates.clear();
	rightCandidates.clear();
	pairs.clear();
	animationPairs.clear();
	documentProcess = {};
	maskPaths.clear();
	decodedItemCache.clear();
	scanError.clear();
	resourcePickerGroups.clear();
	resourcePickerFilesByNode.clear();
	resourcePickerResources.clear();
	resourcePickerDetailCache.clear();
	resourcePickerAllResources.clear();
	resourcePickerError.clear();
	resourcePickerReady = false;
	invalidatePairingData();
	migrateLegacyConfig();
}

void DefPairingEditorServer::sendResourcePickerTree(
	httplib::Response & response
)
{
	ensureResourcePicker();
	std::function<QJsonObject(const ResourcePickerNode &)> nodeJson;
	nodeJson = [&](const ResourcePickerNode & node)
	{
		int totalCount = node.files.size();
		QJsonArray children;
		for(const ResourcePickerNode & child : node.children)
		{
			const QJsonObject childObject = nodeJson(child);
			totalCount += childObject.value("totalCount").toInt();
			children.append(childObject);
		}
		return QJsonObject{
			{"id", node.id},
			{"name", node.name},
			{"count", node.files.size()},
			{"totalCount", totalCount},
			{"children", children},
		};
	};

	QJsonArray groups;
	for(const ResourcePickerNode & group : resourcePickerGroups)
		groups.append(nodeJson(group));
	sendJson(
		response,
		resourcePickerError.isEmpty() ? 200 : 500,
		{
			{"ok", resourcePickerError.isEmpty()},
			{"error", resourcePickerError},
			{"source", resourcePickerSourceLabel},
			{"groups", groups},
		}
	);
}

void DefPairingEditorServer::sendResourcePickerFiles(
	httplib::Response & response,
	const QByteArray & body
)
{
	ensureResourcePicker();
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid resource query.")}}
		);
		return;
	}

	const QString nodeId = document.object()
		.value("node")
		.toString()
		.trimmed();
	const QString query = document.object()
		.value("search")
		.toString()
		.trimmed();
	QVector<ResourcePath> files;
	if(query.isEmpty())
	{
		files = resourcePickerFilesByNode.value(nodeId);
	}
	else
	{
		for(const ResourcePath & resource : resourcePickerAllResources)
		{
			const QString originalName = QString::fromStdString(
				resource.getOriginalName()
			);
			const QString resolvedName = QString::fromStdString(
				resource.getName()
			);
			if(
				originalName.contains(query, Qt::CaseInsensitive)
				|| resolvedName.contains(query, Qt::CaseInsensitive)
			)
			{
				files.push_back(resource);
			}
		}
	}

	QJsonArray items;
	for(const ResourcePath & resource : files)
		items.append(resourcePickerFileJson(resource));
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"node", nodeId},
			{"search", query},
			{"total", items.size()},
			{"items", items},
		}
	);
}

void DefPairingEditorServer::sendResourcePickerDetail(
	httplib::Response & response,
	const QString & id
)
{
	ensureResourcePicker();
	const auto resource = resourcePickerResources.constFind(id);
	if(resource == resourcePickerResources.constEnd())
	{
		sendNotFound(response);
		return;
	}
	const auto cached = resourcePickerDetailCache.constFind(id);
	if(cached != resourcePickerDetailCache.constEnd())
	{
		sendJson(response, 200, cached.value());
		return;
	}

	QJsonObject detail = resourcePickerDetailJson(resource.value());
	if(detail.isEmpty())
	{
		sendJson(
			response,
			422,
			{{"ok", false}, {"error", QStringLiteral("Preview is unavailable.")}}
		);
		return;
	}
	detail.insert("ok", true);
	if(resourcePickerDetailCache.size() >= 128)
		resourcePickerDetailCache.clear();
	resourcePickerDetailCache.insert(id, detail);
	sendJson(response, 200, detail);
}

void DefPairingEditorServer::addResources(
	httplib::Response & response,
	const QByteArray & body
)
{
	ensureResourcePicker();
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid resource selection.")}}
		);
		return;
	}

	const QString side = document.object().value("side").toString();
	if(side != QStringLiteral("left") && side != QStringLiteral("right"))
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Unknown target list.")}}
		);
		return;
	}

	QVector<PairingItem> & items =
		side == QStringLiteral("left") ? leftItems : rightItems;
	QVector<QVector<QPair<int, double>>> & candidates =
		side == QStringLiteral("left") ? leftCandidates : rightCandidates;
	if(candidates.size() < items.size())
		candidates.resize(items.size());

	const auto itemKey = [](const PairingItem & item)
	{
		if(item.resource)
			return resourcePickerKey(*item.resource);
		return (
			item.sourcePath.toUpper()
			+ QLatin1Char('|')
			+ item.sourceEntry.toUpper()
		);
	};
	QHash<QString, int> existingItems;
	for(const PairingItem & item : items)
		existingItems.insert(itemKey(item), item.id);

	QVector<int> itemIds;
	QJsonArray failures;
	QString firstError;
	for(const QJsonValue & value :
		document.object().value("ids").toArray())
	{
		const QString id = value.toString();
		const auto resource = resourcePickerResources.constFind(id);
		if(resource == resourcePickerResources.constEnd())
		{
			failures.append(QJsonObject{
				{"id", id},
				{"error", QStringLiteral("Resource was not found.")},
			});
			if(firstError.isEmpty())
				firstError = QStringLiteral("Resource was not found.");
			continue;
		}

		const QString key = resourcePickerKey(resource.value());
		const auto existing = existingItems.constFind(key);
		if(existing != existingItems.constEnd())
		{
			itemIds.push_back(existing.value());
			continue;
		}

		PairingItem item;
		QString error;
		if(!resourcePickerItem(resource.value(), item, error))
		{
			failures.append(QJsonObject{
				{
					"id",
					QString::fromStdString(
						resource.value().getOriginalName()
					)
				},
				{"error", error},
			});
			if(firstError.isEmpty())
				firstError = error;
			continue;
		}
		item.id = items.size();
		const int itemId = item.id;
		items.push_back(std::move(item));
		candidates.push_back({});
		existingItems.insert(key, itemId);
		itemIds.push_back(itemId);
	}

	if(itemIds.isEmpty())
	{
		sendJson(
			response,
			422,
			{
				{"ok", false},
				{
					"error",
					firstError.isEmpty()
						? QStringLiteral("No resources were selected.")
						: firstError
				},
				{"failures", failures},
			}
		);
		return;
	}
	invalidatePairingData();

	const auto addCandidate = [](
		QVector<QPair<int, double>> & values,
		int candidateId,
		double score
	)
	{
		const auto existing = std::find_if(
			values.begin(),
			values.end(),
			[candidateId](const QPair<int, double> & value)
			{
				return value.first == candidateId;
			}
		);
		if(existing != values.end())
			values.erase(existing);
		values.push_back({candidateId, score});
		std::sort(
			values.begin(),
			values.end(),
			[](const QPair<int, double> & left, const QPair<int, double> & right)
			{
				return left.second != right.second
					? left.second > right.second
					: left.first < right.first;
			}
		);
		if(values.size() > maxCandidates)
			values.resize(maxCandidates);
	};

	if(side == QStringLiteral("left"))
	{
		for(const int leftId : itemIds)
		{
			if(
				leftId < 0
				|| leftId >= leftItems.size()
				|| leftId >= leftCandidates.size()
			)
				continue;
			const PairingItem & leftItem = leftItems.at(leftId);
			LoadedVisual leftVisual;
			leftVisual.sourceSize = leftItem.sourceSize;
			leftVisual.fingerprints = leftItem.fingerprints;
			for(int rightId = 0; rightId < rightItems.size(); ++rightId)
			{
				const PairingItem & rightItem = rightItems.at(rightId);
				if(isSamePairingItem(leftItem, rightItem))
					continue;
				LoadedVisual rightVisual;
				rightVisual.sourceSize = rightItem.sourceSize;
				rightVisual.fingerprints = rightItem.fingerprints;
				const double score = visualScore(leftVisual, rightVisual);
				addCandidate(leftCandidates[leftId], rightId, score);
				if(rightId < rightCandidates.size())
					addCandidate(rightCandidates[rightId], leftId, score);
			}
		}
	}
	else
	{
		for(const int rightId : itemIds)
		{
			if(
				rightId < 0
				|| rightId >= rightItems.size()
				|| rightId >= rightCandidates.size()
			)
				continue;
			const PairingItem & rightItem = rightItems.at(rightId);
			LoadedVisual rightVisual;
			rightVisual.sourceSize = rightItem.sourceSize;
			rightVisual.fingerprints = rightItem.fingerprints;
			for(int leftId = 0; leftId < leftItems.size(); ++leftId)
			{
				const PairingItem & leftItem = leftItems.at(leftId);
				if(isSamePairingItem(leftItem, rightItem))
					continue;
				LoadedVisual leftVisual;
				leftVisual.sourceSize = leftItem.sourceSize;
				leftVisual.fingerprints = leftItem.fingerprints;
				const double score = visualScore(leftVisual, rightVisual);
				addCandidate(rightCandidates[rightId], leftId, score);
				if(leftId < leftCandidates.size())
					addCandidate(leftCandidates[leftId], rightId, score);
			}
		}
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"side", side},
			{"itemIds", QJsonArray::fromVariantList(
				[&itemIds]()
				{
					QVariantList values;
					for(const int id : itemIds)
						values.push_back(id);
					return values;
				}()
			)},
			{"failures", failures},
			{"data", buildData()},
		}
	);
}

void DefPairingEditorServer::sendThumbnail(
	httplib::Response & response,
	const QString & side,
	int id,
	int frame
)
{
	PairingItem * item = mutableItemForSide(side, id);
	if(item == nullptr || frame < 0 || frame >= item->sourceFrameCount)
	{
		sendNotFound(response);
		return;
	}

	QString error;
	if(
		!ensureItemFrames(*item, error, false)
		|| frame >= item->thumbnailPngs.size()
		|| item->thumbnailPngs.at(frame).isEmpty()
	)
	{
		sendNotFound(response);
		return;
	}
	sendBytes(
		response,
		200,
		item->thumbnailPngs.at(frame),
		"image/png"
	);
}

void DefPairingEditorServer::sendThumbnailAtlas(
	httplib::Response & response,
	const QString & side,
	int id
)
{
	PairingItem * item = mutableItemForSide(side, id);
	if(item == nullptr || item->sourceFrameCount <= 0)
	{
		sendNotFound(response);
		return;
	}
	QString error;
	if(!ensureItemFrames(*item, error, false))
	{
		sendNotFound(response);
		return;
	}

	const int columns = std::min(item->sourceFrameCount, thumbnailColumns);
	const int rows = (
		item->sourceFrameCount + thumbnailColumns - 1
	) / thumbnailColumns;
	QImage atlas(
		columns * thumbnailSize,
		rows * thumbnailSize,
		QImage::Format_RGBA8888
	);
	atlas.fill(Qt::transparent);
	QPainter painter(&atlas);
	for(int frame = 0; frame < item->thumbnailPngs.size(); ++frame)
	{
		if(item->thumbnailPngs.at(frame).isEmpty())
			continue;
		const QImage thumbnail = QImage::fromData(
			item->thumbnailPngs.at(frame),
			"PNG"
		);
		if(thumbnail.isNull())
			continue;
		painter.drawImage(
			(frame % thumbnailColumns) * thumbnailSize,
			(frame / thumbnailColumns) * thumbnailSize,
			thumbnail
		);
	}
	painter.end();
	sendBytes(response, 200, encodePng(atlas), "image/png");
}

void DefPairingEditorServer::sendPreview(
	httplib::Response & response,
	const QString & side,
	int id,
	int previewFrame
)
{
	const PairingItem * item = itemForSide(side, id);
	if(
		item == nullptr
		|| previewFrame < 0
		|| previewFrame >= item->previewPngs.size()
	)
	{
		sendNotFound(response);
		return;
	}
	sendBytes(response, 200, item->previewPngs.at(previewFrame), "image/png");
}

void DefPairingEditorServer::sendFrame(
	httplib::Response & response,
	const QString & side,
	int id,
	int frame
)
{
	PairingItem * item = mutableItemForSide(side, id);
	QString error;
	if(
		item == nullptr
		|| frame < 0
		|| !ensureItemFrames(*item, error)
		|| frame >= item->framePngs.size()
	)
	{
		sendNotFound(response);
		return;
	}
	sendBytes(response, 200, item->framePngs.at(frame), "image/png");
}

void DefPairingEditorServer::sendCutoutPreview(
	httplib::Response & response,
	const QString & side,
	int id,
	int frame,
	bool showEdges
)
{
	PairingItem * item = mutableItemForSide(side, id);
	QString error;
	if(
		item == nullptr
		|| frame < 0
		|| !ensureItemFrames(*item, error)
		|| frame >= item->framePngs.size()
	)
	{
		sendNotFound(response);
		return;
	}

	const QString maskPath = maskPathForItem(*item, frame);
	QImage mask(maskPath);
	if(!QFileInfo(maskPath).isFile() || mask.isNull())
	{
		sendNotFound(response);
		return;
	}
	mask = mask.convertToFormat(QImage::Format_Grayscale8);

	QImage source = QImage::fromData(item->framePngs.at(frame), "PNG");
	if(source.isNull())
	{
		sendNotFound(response);
		return;
	}

	if(source.size() != mask.size())
	{
		mask = mask.scaled(
			source.size(),
			Qt::IgnoreAspectRatio,
			Qt::FastTransformation
		);
	}
	source = source.convertToFormat(QImage::Format_RGBA8888);

	QImage output(mask.size(), QImage::Format_RGBA8888);
	output.fill(Qt::transparent);
	if(showEdges)
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * maskLine = mask.constScanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				if(maskLine[x] == 0)
					continue;
				const bool boundary =
					x == 0
					|| y == 0
					|| x + 1 == mask.width()
					|| y + 1 == mask.height()
					|| mask.constScanLine(y)[x - 1] == 0
					|| mask.constScanLine(y)[x + 1] == 0
					|| mask.constScanLine(y - 1)[x] == 0
					|| mask.constScanLine(y + 1)[x] == 0;
				if(boundary)
				{
					output.setPixelColor(x, y, QColor(255, 0, 190, 255));
				}
			}
		}
	}
	else
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * sourceLine = source.constScanLine(y);
			const uchar * maskLine = mask.constScanLine(y);
			uchar * outputLine = output.scanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				const int sourceOffset = x * 4;
				const int alpha = sourceLine[sourceOffset + 3] * maskLine[x] / 255;
				outputLine[sourceOffset] = sourceLine[sourceOffset];
				outputLine[sourceOffset + 1] = sourceLine[sourceOffset + 1];
				outputLine[sourceOffset + 2] = sourceLine[sourceOffset + 2];
				outputLine[sourceOffset + 3] = static_cast<uchar>(alpha);
			}
		}
	}

	sendBytes(response, 200, encodePng(output), "image/png");
}

void DefPairingEditorServer::sendFlagPortPreview(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(response, 400, {
			{"ok", false},
			{"error", QStringLiteral("Invalid FlagPort preview request body.")},
		});
		return;
	}

	const QJsonObject object = document.object();
	const int leftId = object.value(QStringLiteral("leftId")).toInt(-1);
	const int leftFrame = object.value(QStringLiteral("leftFrame")).toInt(0);
	const int rightId = object.value(QStringLiteral("rightId")).toInt(-1);
	const int rightFrame = object.value(QStringLiteral("rightFrame")).toInt(0);

	PairingItem * leftItem = mutableItemForSide(QStringLiteral("left"), leftId);
	PairingItem * rightItem = mutableItemForSide(QStringLiteral("right"), rightId);
	QString error;
	if(leftItem == nullptr || rightItem == nullptr
		|| leftFrame < 0 || rightFrame < 0
		|| !ensureItemFrames(*leftItem, error)
		|| !ensureItemFrames(*rightItem, error)
		|| leftFrame >= leftItem->framePngs.size()
		|| rightFrame >= rightItem->framePngs.size())
	{
		sendJson(response, 404, {
			{"ok", false},
			{"error", error.isEmpty()
				? QStringLiteral("FlagPort preview frames are unavailable.")
				: error},
		});
		return;
	}

	const QImage guideImage = QImage::fromData(leftItem->framePngs.at(leftFrame), "PNG");
	const QImage sourceImage = QImage::fromData(rightItem->framePngs.at(rightFrame), "PNG");
	if(guideImage.isNull() || sourceImage.isNull())
	{
		sendJson(response, 500, {
			{"ok", false},
			{"error", QStringLiteral("Failed to decode source or guide frame.")},
		});
		return;
	}

	const HighResFlagPortComposer::Options docOptions =
		HighResFlagPortComposer::parseOptions(
			documentProcess.value(QStringLiteral("flagport")).toObject()
		);
	const HighResFlagPortComposer::Options options =
		object.contains(QStringLiteral("options")) && object.value(QStringLiteral("options")).isObject()
			? HighResFlagPortComposer::parseOptions(
				object.value(QStringLiteral("options")).toObject(),
				HighResFlagPortComposer::Options{}
			)
			: docOptions;

	const int targetFrameIndex =
		leftFrame < leftItem->frameReferences.size()
			? leftItem->frameReferences.at(leftFrame).second
			: leftFrame;

	QImage removalMask;
	if(options.removeFlag)
	{
		QByteArray rawDefBytes;
		const QFileInfo localFile(rightItem->localPath);
		const QString localSuffix = localFile.suffix().toLower();
		const bool archiveSource =
			localFile.isFile()
			&& !rightItem->sourceEntry.isEmpty()
			&& (localSuffix == QStringLiteral("lod")
				|| localSuffix == QStringLiteral("pac")
				|| localSuffix == QStringLiteral("zip"));
		const QString providerSourcePath = rightItem->resource
			? resourceSourcePath(*rightItem->resource)
			: QString();
		const QString providerPath = rightItem->resource
			? localResourcePath(*rightItem->resource)
			: QString();
		const bool useProvider =
			rightItem->resource
			&& !providerPath.isEmpty()
			&& normalizedMappingPart(providerSourcePath)
				== normalizedMappingPart(rightItem->sourcePath);

		const auto tryLoadProviderDef = [&]()
		{
			if(!rightItem->resource || rightItem->resource->getType() != EResType::ANIMATION)
				return;
			try
			{
				const ISimpleResourceLoader * loader =
					CResourceHandler::get(ModScope::scopeBuiltin());
				if(!loader || !loader->existsResource(*rightItem->resource))
					return;
				const auto stream = loader->load(*rightItem->resource);
				if(!stream)
					return;
				const auto raw = stream->readAll();
				if(raw.second > 0 && raw.second <= std::numeric_limits<int>::max())
				{
					rawDefBytes = QByteArray(
						reinterpret_cast<const char *>(raw.first.get()),
						static_cast<int>(raw.second)
					);
				}
			}
			catch(const std::exception & ex)
			{
				logGlobal->warn("FlagPort preview: failed to read provider DEF %s: %s", rightItem->fileName.toStdString(), ex.what());
			}
		};

		if(useProvider)
		{
			tryLoadProviderDef();
		}
		else if(archiveSource && rightItem->sourceEntry.endsWith(QStringLiteral(".def"), Qt::CaseInsensitive))
		{
			try
			{
				const ResourcePath entryResource(rightItem->sourceEntry.toStdString());
				std::unique_ptr<CInputStream> stream;
				if(localSuffix == QStringLiteral("zip"))
				{
					const CZipLoader loader(
						std::string(),
						boost::filesystem::path(rightItem->localPath.toStdWString())
					);
					if(loader.existsResource(entryResource))
						stream = loader.load(entryResource);
				}
				else
				{
					const CArchiveLoader loader(
						std::string(),
						boost::filesystem::path(rightItem->localPath.toStdWString())
					);
					if(loader.existsResource(entryResource))
						stream = loader.load(entryResource);
				}
				if(stream)
				{
					const auto raw = stream->readAll();
					if(raw.second > 0 && raw.second <= std::numeric_limits<int>::max())
					{
						rawDefBytes = QByteArray(
							reinterpret_cast<const char *>(raw.first.get()),
							static_cast<int>(raw.second)
						);
					}
				}
			}
			catch(const std::exception & ex)
			{
				logGlobal->warn("FlagPort preview: failed to read archive DEF %s: %s", rightItem->sourceEntry.toStdString(), ex.what());
			}
		}
		else if(localFile.isFile() && localSuffix == QStringLiteral("def"))
		{
			QFile file(rightItem->localPath);
			if(file.open(QIODevice::ReadOnly))
				rawDefBytes = file.readAll();
		}
		else if(rightItem->resource)
		{
			tryLoadProviderDef();
		}

		if(!rawDefBytes.isEmpty())
		{
			std::map<size_t, std::vector<QImage>> decodedGroups;
			std::map<size_t, std::vector<QImage>> flagRemovalMasks;
			QString decodeError;
			if(HighResGenerationInternal::decodeDefAnimation(
				rawDefBytes,
				decodedGroups,
				decodeError,
				&flagRemovalMasks,
				targetFrameIndex
			))
			{
				const QPair<int, int> ref =
					rightFrame < rightItem->frameReferences.size()
						? rightItem->frameReferences.at(rightFrame)
						: QPair<int, int>{0, rightFrame};
				const auto groupIt = flagRemovalMasks.find(static_cast<size_t>(ref.first));
				if(groupIt != flagRemovalMasks.end()
					&& ref.second >= 0
					&& static_cast<size_t>(ref.second) < groupIt->second.size())
				{
					removalMask = groupIt->second.at(static_cast<size_t>(ref.second));
				}
			}
		}

		if(removalMask.isNull())
		{
			removalMask = HighResFlagPortMaskBuilder::build(
				sourceImage,
				{},
				sourceImage.width(),
				sourceImage.height(),
				0,
				0,
				targetFrameIndex
			);
		}
	}

	HighResFlagPortComposer::Composition composition;
	const QImage composed = HighResFlagPortComposer::composePreview(
		sourceImage,
		guideImage,
		removalMask,
		options,
		&composition
	);

	QImage maskOverlay(sourceImage.size(), QImage::Format_RGBA8888);
	maskOverlay.fill(Qt::transparent);
	const QImage shadowMask = composition.shadowMask.isNull()
		? QImage()
		: composition.shadowMask.convertToFormat(QImage::Format_RGBA8888);
	const QImage flagMask = composition.effectiveRemovalMask.isNull()
		? QImage()
		: composition.effectiveRemovalMask.convertToFormat(QImage::Format_RGBA8888);
	const bool hasShadowMask = !shadowMask.isNull() && shadowMask.size() == maskOverlay.size();
	const bool hasFlagMask = !flagMask.isNull() && flagMask.size() == maskOverlay.size();

	if(hasShadowMask)
	{
		for(int y = 0; y < maskOverlay.height(); ++y)
		{
			const uchar * shadowRow = shadowMask.constScanLine(y);
			uchar * outRow = maskOverlay.scanLine(y);
			for(int x = 0; x < maskOverlay.width(); ++x)
			{
				if(shadowRow[x * 4 + 3] == 0)
					continue;
				outRow[x * 4 + 0] = 56;
				outRow[x * 4 + 1] = 189;
				outRow[x * 4 + 2] = 248;
				outRow[x * 4 + 3] = 150;
			}
		}
	}
	if(hasFlagMask)
	{
		const int w = maskOverlay.width();
		const int h = maskOverlay.height();
		for(int y = 0; y < h; ++y)
		{
			const uchar * flagRow = flagMask.constScanLine(y);
			uchar * outRow = maskOverlay.scanLine(y);
			for(int x = 0; x < w; ++x)
			{
				if(flagRow[x * 4 + 3] == 0)
					continue;
				const bool isEdge =
					x == 0 || y == 0 || x + 1 == w || y + 1 == h
					|| flagRow[(x - 1) * 4 + 3] == 0
					|| flagRow[(x + 1) * 4 + 3] == 0
					|| flagMask.constScanLine(y - 1)[x * 4 + 3] == 0
					|| flagMask.constScanLine(y + 1)[x * 4 + 3] == 0;
				if(isEdge)
				{
					outRow[x * 4 + 0] = 255;
					outRow[x * 4 + 1] = 224;
					outRow[x * 4 + 2] = 102;
					outRow[x * 4 + 3] = 245;
				}
				else
				{
					outRow[x * 4 + 0] = 255;
					outRow[x * 4 + 1] = 48;
					outRow[x * 4 + 2] = 112;
					outRow[x * 4 + 3] = 175;
				}
			}
		}
	}

	const auto & d = composition.diagnostics;
	QImage guideOverlay(sourceImage.size(), QImage::Format_RGBA8888);
	guideOverlay.fill(Qt::transparent);
	if(!d.fallbackToGuide && d.frameInSourceWidth > 0.0 && d.frameInSourceHeight > 0.0)
	{
		QImage placedGuide(sourceImage.size(), QImage::Format_RGBA8888);
		placedGuide.fill(Qt::transparent);
		{
			QPainter painter(&placedGuide);
			painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
			painter.drawImage(
				QRectF(
					d.frameInSourceX,
					d.frameInSourceY,
					d.frameInSourceWidth,
					d.frameInSourceHeight
				),
				guideImage.convertToFormat(QImage::Format_RGBA8888)
			);
		}
		const int w = guideOverlay.width();
		const int h = guideOverlay.height();
		for(int y = 0; y < h; ++y)
		{
			const uchar * srcRow = placedGuide.constScanLine(y);
			uchar * outRow = guideOverlay.scanLine(y);
			for(int x = 0; x < w; ++x)
			{
				const int offset = x * 4;
				const uchar alpha = srcRow[offset + 3];
				if(alpha < 96)
					continue;
				const bool isEdge =
					x == 0 || y == 0 || x + 1 == w || y + 1 == h
					|| srcRow[(x - 1) * 4 + 3] < 96
					|| srcRow[(x + 1) * 4 + 3] < 96
					|| placedGuide.constScanLine(y - 1)[offset + 3] < 96
					|| placedGuide.constScanLine(y + 1)[offset + 3] < 96;
				if(isEdge)
				{
					outRow[offset + 0] = 16;
					outRow[offset + 1] = 220;
					outRow[offset + 2] = 140;
					outRow[offset + 3] = 245;
				}
				else
				{
					outRow[offset + 0] = static_cast<uchar>((static_cast<int>(srcRow[offset + 0]) * 2 + 16) / 3);
					outRow[offset + 1] = static_cast<uchar>((static_cast<int>(srcRow[offset + 1]) * 2 + 210) / 3);
					outRow[offset + 2] = static_cast<uchar>((static_cast<int>(srcRow[offset + 2]) * 2 + 135) / 3);
					outRow[offset + 3] = 95;
				}
			}
		}
	}

	const auto toDataUrl = [](const QImage & img) -> QString
	{
		if(img.isNull())
			return {};
		const QByteArray bytes = encodePng(img);
		if(bytes.isEmpty())
			return {};
		return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
	};

	sendJson(response, 200, {
		{"ok", true},
		{"composedDataUrl", toDataUrl(composed)},
		{"maskOverlayDataUrl", toDataUrl(maskOverlay)},
		{"guideOverlayDataUrl", toDataUrl(guideOverlay)},
		{"sourceWidth", sourceImage.width()},
		{"sourceHeight", sourceImage.height()},
		{"guideWidth", guideImage.width()},
		{"guideHeight", guideImage.height()},
		{"options", HighResFlagPortComposer::optionsToJson(options, false)},
		{"metrics", QJsonObject{
			{"guideScale", std::round(d.guideScale * 1000.0) / 1000.0},
			{"alignmentIou", std::round(d.alignmentIou * 10000.0) / 10000.0},
			{"alignmentOffsetX", std::round(d.alignmentOffsetX * 100.0) / 100.0},
			{"alignmentOffsetY", std::round(d.alignmentOffsetY * 100.0) / 100.0},
			{"sourceScale", std::round(d.sourceScale * 1000.0) / 1000.0},
			{"effectivePlacement", HighResFlagPortComposer::placementModeToString(d.effectivePlacement)},
			{"targetFrameRect", QJsonObject{
				{"x", std::round(d.frameInSourceX * 100.0) / 100.0},
				{"y", std::round(d.frameInSourceY * 100.0) / 100.0},
				{"width", std::round(d.frameInSourceWidth * 100.0) / 100.0},
				{"height", std::round(d.frameInSourceHeight * 100.0) / 100.0},
			}},
			{"flagPixels", d.flagPixels},
			{"extendedPolePixels", d.extendedPolePixels},
			{"shadowPixels", d.shadowPixels},
			{"filledPixels", d.filledPixels},
			{"colorCorrected", d.colorCorrected},
			{"fallbackToGuide", d.fallbackToGuide},
		}},
	});
}

void DefPairingEditorServer::sendH3ShadowPreview(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(response, 400, {
			{"ok", false},
			{"error", QStringLiteral("Invalid H3 shadow preview request body.")},
		});
		return;
	}

	const QJsonObject object = document.object();
	const int leftId = object.value(QStringLiteral("leftId")).toInt(-1);
	const int leftFrame = object.value(QStringLiteral("leftFrame")).toInt(0);
	const int rightId = object.value(QStringLiteral("rightId")).toInt(-1);
	const int rightFrame = object.value(QStringLiteral("rightFrame")).toInt(0);

	PairingItem * leftItem = mutableItemForSide(QStringLiteral("left"), leftId);
	PairingItem * rightItem = mutableItemForSide(QStringLiteral("right"), rightId);
	QString error;
	if(leftItem == nullptr || rightItem == nullptr
		|| leftFrame < 0 || rightFrame < 0
		|| !ensureItemFrames(*leftItem, error)
		|| !ensureItemFrames(*rightItem, error)
		|| leftFrame >= leftItem->framePngs.size()
		|| rightFrame >= rightItem->framePngs.size())
	{
		sendJson(response, 404, {
			{"ok", false},
			{"error", error.isEmpty()
				? QStringLiteral("H3 shadow preview frames are unavailable.")
				: error},
		});
		return;
	}

	QImage guideImage = QImage::fromData(leftItem->framePngs.at(leftFrame), "PNG");
	QImage sourceImage = QImage::fromData(rightItem->framePngs.at(rightFrame), "PNG");
	if(guideImage.isNull() || sourceImage.isNull())
	{
		sendJson(response, 500, {
			{"ok", false},
			{"error", QStringLiteral("Failed to decode source or guide frame.")},
		});
		return;
	}
	guideImage = guideImage.convertToFormat(QImage::Format_RGBA8888);
	sourceImage = sourceImage.convertToFormat(QImage::Format_RGBA8888);

	const QString rawShadowMode = object.value(QStringLiteral("shadowMode"))
		.toString(documentProcess.value(QStringLiteral("shadowMode")).toString(QStringLiteral("auto")))
		.trimmed()
		.toLower();
	const HighResH3Shadow::Mode shadowMode =
		HighResH3Shadow::parseMode(rawShadowMode.toStdString(), HighResH3Shadow::Mode::Auto);
	const bool flipX = object.value(QStringLiteral("flipX")).toBool(false);
	const QString fitRaw = object.value(QStringLiteral("fit"))
		.toString(documentProcess.value(QStringLiteral("fit")).toString(QStringLiteral("ASPECT_FIT")))
		.trimmed()
		.toUpper()
		.replace(QLatin1Char('-'), QLatin1Char('_'))
		.replace(QLatin1Char(' '), QLatin1Char('_'));
	const int previewScale = std::clamp(
		object.value(QStringLiteral("previewScale")).toInt(4),
		1,
		4
	);

	const auto packContiguousRgba = [](const QImage & img) -> std::vector<unsigned char>
	{
		const int w = img.width();
		const int h = img.height();
		std::vector<unsigned char> buf(static_cast<size_t>(w) * h * 4, 0);
		for(int y = 0; y < h; ++y)
		{
			std::memcpy(
				buf.data() + static_cast<size_t>(y) * w * 4,
				img.constScanLine(y),
				static_cast<size_t>(w) * 4
			);
		}
		return buf;
	};
	const auto unpackContiguousRgba = [](
		const std::vector<unsigned char> & buf,
		int w,
		int h
	) -> QImage
	{
		QImage img(w, h, QImage::Format_RGBA8888);
		for(int y = 0; y < h; ++y)
		{
			std::memcpy(
				img.scanLine(y),
				buf.data() + static_cast<size_t>(y) * w * 4,
				static_cast<size_t>(w) * 4
			);
		}
		return img;
	};

	const std::vector<unsigned char> guideRgba = packContiguousRgba(guideImage);
	std::vector<unsigned char> sourceRgba = packContiguousRgba(sourceImage);
	const size_t sourceShadowPixels = HighResH3Shadow::countShadowPixelsRgba(
		sourceRgba.data(),
		static_cast<uint32_t>(sourceImage.width()),
		static_cast<uint32_t>(sourceImage.height())
	);
	const size_t guideShadowPixels = HighResH3Shadow::countShadowPixelsRgba(
		guideRgba.data(),
		static_cast<uint32_t>(guideImage.width()),
		static_cast<uint32_t>(guideImage.height())
	);

	if(shadowMode == HighResH3Shadow::Mode::Auto
		|| shadowMode == HighResH3Shadow::Mode::Guide
		|| shadowMode == HighResH3Shadow::Mode::None)
	{
		HighResH3Shadow::stripShadowRgba(
			sourceRgba.data(),
			static_cast<uint32_t>(sourceImage.width()),
			static_cast<uint32_t>(sourceImage.height())
		);
	}
	QImage workingSource = unpackContiguousRgba(
		sourceRgba,
		sourceImage.width(),
		sourceImage.height()
	);

	bool hasCrop = false;
	if(object.value(QStringLiteral("crop")).isObject())
	{
		const QJsonObject cropObj = object.value(QStringLiteral("crop")).toObject();
		const int cx = static_cast<int>(std::lround(cropObj.value(QStringLiteral("x")).toDouble()));
		const int cy = static_cast<int>(std::lround(cropObj.value(QStringLiteral("y")).toDouble()));
		const int cw = static_cast<int>(std::lround(cropObj.value(QStringLiteral("width")).toDouble()));
		const int ch = static_cast<int>(std::lround(cropObj.value(QStringLiteral("height")).toDouble()));
		if(cw > 0 && ch > 0)
		{
			hasCrop = true;
			QImage cropped(cw, ch, QImage::Format_RGBA8888);
			cropped.fill(Qt::transparent);
			QPainter painter(&cropped);
			painter.drawImage(-cx, -cy, workingSource);
			painter.end();
			workingSource = std::move(cropped);
		}
	}
	if(!hasCrop && object.contains(QStringLiteral("trim")) && object.value(QStringLiteral("trim")).isDouble())
	{
		const int threshold = std::clamp(object.value(QStringLiteral("trim")).toInt(0), 0, 255);
		const std::vector<unsigned char> workRgba = packContiguousRgba(workingSource);
		const HighResH3Shadow::BodyRect bounds = HighResH3Shadow::alphaBoundsRgba(
			workRgba.data(),
			static_cast<uint32_t>(workingSource.width()),
			static_cast<uint32_t>(workingSource.height()),
			static_cast<unsigned char>(threshold)
		);
		if(!bounds.empty())
			workingSource = workingSource.copy(bounds.x, bounds.y, bounds.width, bounds.height);
	}

	const int outW = std::max(1, guideImage.width() * previewScale);
	const int outH = std::max(1, guideImage.height() * previewScale);
	QImage composed(outW, outH, QImage::Format_RGBA8888);
	composed.fill(Qt::transparent);
	if(workingSource.width() > 0 && workingSource.height() > 0)
	{
		QPainter painter(&composed);
		painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
		QRectF targetRect(0.0, 0.0, static_cast<double>(outW), static_cast<double>(outH));
		if(fitRaw == QStringLiteral("STRETCH") || fitRaw == QStringLiteral("FILL"))
		{
			// Full output rect.
		}
		else if(fitRaw == QStringLiteral("COVER")
			|| fitRaw == QStringLiteral("CROP")
			|| fitRaw == QStringLiteral("CROP_FIT"))
		{
			const double s = std::max(
				static_cast<double>(outW) / workingSource.width(),
				static_cast<double>(outH) / workingSource.height()
			);
			const double dw = workingSource.width() * s;
			const double dh = workingSource.height() * s;
			targetRect = QRectF((outW - dw) / 2.0, (outH - dh) / 2.0, dw, dh);
		}
		else if(fitRaw == QStringLiteral("WIDTH_FIT") || fitRaw == QStringLiteral("FIT_WIDTH"))
		{
			const double s = std::min(
				static_cast<double>(outW) / workingSource.width(),
				static_cast<double>(outH) / workingSource.height()
			);
			const double dw = workingSource.width() * s;
			const double dh = workingSource.height() * s;
			targetRect = QRectF((outW - dw) / 2.0, (outH - dh) / 2.0, dw, dh);
		}
		else
		{
			const double s = std::min(
				static_cast<double>(outW) / workingSource.width(),
				static_cast<double>(outH) / workingSource.height()
			);
			const double dw = workingSource.width() * s;
			const double dh = workingSource.height() * s;
			targetRect = QRectF((outW - dw) / 2.0, (outH - dh) / 2.0, dw, dh);
		}
		painter.drawImage(targetRect, workingSource);
		painter.end();
	}
	if(flipX)
		composed = composed.mirrored(true, false);

	std::vector<unsigned char> outRgba = packContiguousRgba(composed);
	const HighResH3Shadow::ProjectionFit fit = HighResH3Shadow::fitProjectionRgba(
		guideRgba.data(),
		static_cast<uint32_t>(guideImage.width()),
		static_cast<uint32_t>(guideImage.height())
	);
	const HighResH3Shadow::BodyRect outputBody = HighResH3Shadow::findCreatureBodyBoundsRgba(
		outRgba.data(),
		static_cast<uint32_t>(outW),
		static_cast<uint32_t>(outH)
	);
	const double outputGroundY = !outputBody.empty()
		? static_cast<double>(outputBody.y + outputBody.height)
		: static_cast<double>(outH);

	const auto scaleAlphaMask = [](
		const std::vector<unsigned char> & srcAlpha,
		int srcW,
		int srcH,
		int dstW,
		int dstH
	) -> std::vector<unsigned char>
	{
		QImage maskImg(srcW, srcH, QImage::Format_Grayscale8);
		for(int y = 0; y < srcH; ++y)
		{
			std::memcpy(
				maskImg.scanLine(y),
				srcAlpha.data() + static_cast<size_t>(y) * srcW,
				static_cast<size_t>(srcW)
			);
		}
		const QImage scaled = maskImg.scaled(
			dstW,
			dstH,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		).convertToFormat(QImage::Format_Grayscale8);
		std::vector<unsigned char> out(static_cast<size_t>(dstW) * dstH, 0);
		for(int y = 0; y < dstH; ++y)
		{
			std::memcpy(
				out.data() + static_cast<size_t>(y) * dstW,
				scaled.constScanLine(y),
				static_cast<size_t>(dstW)
			);
		}
		return out;
	};

	std::vector<unsigned char> appliedShadowAlpha;
	bool fallbackToGuide = false;
	QString effectiveMode = QStringLiteral("none");
	if(shadowMode == HighResH3Shadow::Mode::Source)
	{
		effectiveMode = QStringLiteral("source");
	}
	else if(shadowMode == HighResH3Shadow::Mode::Auto
		|| shadowMode == HighResH3Shadow::Mode::Guide)
	{
		if(guideShadowPixels > 0)
		{
			bool usedProjected = false;
			if(shadowMode == HighResH3Shadow::Mode::Auto && fit.valid)
			{
				usedProjected = HighResH3Shadow::renderProjectedShadowRgba(
					outRgba.data(),
					static_cast<uint32_t>(outW),
					static_cast<uint32_t>(outH),
					fit,
					outputGroundY,
					static_cast<double>(previewScale),
					static_cast<double>(previewScale),
					appliedShadowAlpha
				);
				if(usedProjected)
					effectiveMode = QStringLiteral("projected");
			}
			if(!usedProjected)
			{
				if(shadowMode == HighResH3Shadow::Mode::Auto)
					fallbackToGuide = true;
				std::vector<unsigned char> dilatedGuide;
				if(HighResH3Shadow::extractSeamDilatedGuideShadowRgba(
					guideRgba.data(),
					static_cast<uint32_t>(guideImage.width()),
					static_cast<uint32_t>(guideImage.height()),
					dilatedGuide
				))
				{
					appliedShadowAlpha = scaleAlphaMask(
						dilatedGuide,
						guideImage.width(),
						guideImage.height(),
						outW,
						outH
					);
					effectiveMode = QStringLiteral("guide");
				}
			}
		}
	}

	size_t outputShadowPixels = 0;
	if(!appliedShadowAlpha.empty())
	{
		for(const unsigned char a : appliedShadowAlpha)
		{
			if(a > 8)
				++outputShadowPixels;
		}
		HighResH3Shadow::blendShadowUnderRgba(
			outRgba.data(),
			static_cast<uint32_t>(outW),
			static_cast<uint32_t>(outH),
			appliedShadowAlpha
		);
	}
	composed = unpackContiguousRgba(outRgba, outW, outH);
	const QString rawBg = object.value(QStringLiteral("background"))
		.toString(documentProcess.value(QStringLiteral("background")).toString())
		.trimmed();
	const QString bgLower = rawBg.toLower();
	if(!rawBg.isEmpty()
		&& bgLower != QStringLiteral("clean-target")
		&& bgLower != QStringLiteral("target"))
	{
		QString bgResource = rawBg;
		const int pipePos = bgResource.indexOf(QLatin1Char('|'));
		if(pipePos > 0)
		{
			const QString physicalPart = bgResource.left(pipePos);
			QString restPart = bgResource.mid(pipePos + 1);
			int bgGroup = 0;
			int bgFrame = 0;
			const int lastColon = restPart.lastIndexOf(QLatin1Char(':'));
			const int prevColon = lastColon > 0 ? restPart.lastIndexOf(QLatin1Char(':'), lastColon - 1) : -1;
			if(prevColon > 0)
			{
				bool gOk = false;
				bool fOk = false;
				const int parsedG = restPart.mid(prevColon + 1, lastColon - prevColon - 1).toInt(&gOk);
				const int parsedF = restPart.mid(lastColon + 1).toInt(&fOk);
				if(gOk && fOk && parsedG >= 0 && parsedF >= 0)
				{
					bgGroup = parsedG;
					bgFrame = parsedF;
					restPart = restPart.left(prevColon);
				}
			}
			std::map<size_t, std::vector<QImage>> bgGroups;
			HighResModGenerator::ResourceInfo bgInfo;
			QString bgResolved;
			QString bgError;
			if(loadArchiveGroups(physicalPart, restPart, bgGroups, bgInfo, bgResolved, bgError))
			{
				const auto gIt = bgGroups.find(static_cast<size_t>(bgGroup));
				if(gIt != bgGroups.end()
					&& bgFrame >= 0
					&& bgFrame < static_cast<int>(gIt->second.size())
					&& !gIt->second.at(bgFrame).isNull())
				{
					const QImage bgImg = gIt->second.at(bgFrame).convertToFormat(QImage::Format_RGBA8888);
					const double bgScale = std::max(
						static_cast<double>(outW) / std::max(1, bgImg.width()),
						static_cast<double>(outH) / std::max(1, bgImg.height())
					);
					const QImage bgScaled = bgImg.scaled(
						std::max(1, static_cast<int>(std::lround(bgImg.width() * bgScale))),
						std::max(1, static_cast<int>(std::lround(bgImg.height() * bgScale))),
						Qt::IgnoreAspectRatio,
						Qt::SmoothTransformation
					);
					QImage bgCanvas = bgScaled.copy(
						std::max(0, (bgScaled.width() - outW) / 2),
						std::max(0, (bgScaled.height() - outH) / 2),
						outW,
						outH
					).convertToFormat(QImage::Format_RGBA8888);
					QPainter bgPainter(&bgCanvas);
					bgPainter.drawImage(0, 0, composed);
					bgPainter.end();
					composed = std::move(bgCanvas);
				}
			}
		}
	}

	// Build diagnostic overlay comparing original guide shadow (cyan), new shadow (magenta),
	// overlap (violet), and the fitted groundY baseline (amber).
	std::vector<unsigned char> rawGuideShadow(
		static_cast<size_t>(guideImage.width()) * guideImage.height(),
		0
	);
	for(size_t i = 0; i < rawGuideShadow.size(); ++i)
	{
		const unsigned char * px = guideRgba.data() + i * 4;
		if(HighResH3Shadow::isShadowPixel(px))
			rawGuideShadow[i] = px[3];
	}
	const std::vector<unsigned char> scaledGuideShadow = scaleAlphaMask(
		rawGuideShadow,
		guideImage.width(),
		guideImage.height(),
		outW,
		outH
	);
	QImage shadowOverlay(outW, outH, QImage::Format_RGBA8888);
	shadowOverlay.fill(Qt::transparent);
	for(int y = 0; y < outH; ++y)
	{
		uchar * dst = shadowOverlay.scanLine(y);
		const size_t rowOffset = static_cast<size_t>(y) * outW;
		for(int x = 0; x < outW; ++x)
		{
			const size_t idx = rowOffset + static_cast<size_t>(x);
			const bool hasOld = scaledGuideShadow[idx] > 12;
			const bool hasNew = !appliedShadowAlpha.empty() && appliedShadowAlpha[idx] > 12;
			uchar * outPx = dst + x * 4;
			if(hasOld && hasNew)
			{
				outPx[0] = 168;
				outPx[1] = 85;
				outPx[2] = 247;
				outPx[3] = 170;
			}
			else if(hasNew)
			{
				outPx[0] = 244;
				outPx[1] = 63;
				outPx[2] = 94;
				outPx[3] = 195;
			}
			else if(hasOld)
			{
				outPx[0] = 34;
				outPx[1] = 211;
				outPx[2] = 238;
				outPx[3] = 165;
			}
		}
	}
	const int groundLineY = std::clamp(
		static_cast<int>(std::lround(outputGroundY)),
		0,
		outH - 1
	);
	uchar * line = shadowOverlay.scanLine(groundLineY);
	for(int x = 0; x < outW; ++x)
	{
		if((x / 4) % 2 == 0)
		{
			uchar * outPx = line + x * 4;
			outPx[0] = 251;
			outPx[1] = 191;
			outPx[2] = 36;
			outPx[3] = 235;
		}
	}

	const auto toDataUrl = [](const QImage & img) -> QString
	{
		if(img.isNull())
			return {};
		const QByteArray bytes = encodePng(img);
		if(bytes.isEmpty())
			return {};
		return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
	};

	sendJson(response, 200, {
		{"ok", true},
		{"composedDataUrl", toDataUrl(composed)},
		{"shadowOverlayDataUrl", toDataUrl(shadowOverlay)},
		{"guideWidth", guideImage.width()},
		{"guideHeight", guideImage.height()},
		{"outputWidth", outW},
		{"outputHeight", outH},
		{"shadowMode", QString::fromLatin1(HighResH3Shadow::modeToString(shadowMode))},
		{"metrics", QJsonObject{
			{"hasGuideShadow", guideShadowPixels > 0},
			{"hasSourceShadow", sourceShadowPixels > 0},
			{"guideShadowPixels", static_cast<qint64>(guideShadowPixels)},
			{"sourceShadowPixels", static_cast<qint64>(sourceShadowPixels)},
			{"outputShadowPixels", static_cast<qint64>(outputShadowPixels)},
			{"effectiveMode", effectiveMode},
			{"fallbackToGuide", fallbackToGuide},
			{"fitValid", fit.valid},
			{"iou", std::round(fit.iou * 10000.0) / 10000.0},
			{"kx", std::round(fit.kx * 1000.0) / 1000.0},
			{"ky", std::round(fit.ky * 1000.0) / 1000.0},
			{"tx", std::round(fit.tx * 100.0) / 100.0},
			{"ty", std::round(fit.ty * 100.0) / 100.0},
			{"groundY", std::round(fit.groundY * 100.0) / 100.0},
			{"outputGroundY", std::round(outputGroundY * 100.0) / 100.0},
			{"coreAlpha", static_cast<int>(fit.coreAlpha)},
		}},
	});
}

void DefPairingEditorServer::sendCleanBackgroundPreview(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(response, 400, {
			{"ok", false},
			{"error", QStringLiteral("Invalid clean background preview request body.")},
		});
		return;
	}

	const QJsonObject object = document.object();
	const int leftId = object.value(QStringLiteral("leftId")).toInt(-1);
	const int leftFrame = object.value(QStringLiteral("leftFrame")).toInt(0);

	PairingItem * leftItem = mutableItemForSide(QStringLiteral("left"), leftId);
	QString error;
	if(leftItem == nullptr
		|| leftFrame < 0
		|| !ensureItemFrames(*leftItem, error)
		|| leftFrame >= leftItem->framePngs.size())
	{
		sendJson(response, 404, {
			{"ok", false},
			{"error", error.isEmpty()
				? QStringLiteral("Clean background preview frame is unavailable.")
				: error},
		});
		return;
	}

	QImage baseImage = QImage::fromData(leftItem->framePngs.at(leftFrame), "PNG");
	if(baseImage.isNull())
	{
		sendJson(response, 500, {
			{"ok", false},
			{"error", QStringLiteral("Failed to decode target frame.")},
		});
		return;
	}
	baseImage = baseImage.convertToFormat(QImage::Format_RGBA8888);

	const int w = baseImage.width();
	const int h = baseImage.height();
	const auto packContiguousRgba = [](const QImage & img) -> std::vector<unsigned char>
	{
		const int width = img.width();
		const int height = img.height();
		std::vector<unsigned char> buf(static_cast<size_t>(width) * height * 4, 0);
		for(int y = 0; y < height; ++y)
		{
			std::memcpy(
				buf.data() + static_cast<size_t>(y) * width * 4,
				img.constScanLine(y),
				static_cast<size_t>(width) * 4
			);
		}
		return buf;
	};

	const std::vector<unsigned char> baseRgba = packContiguousRgba(baseImage);
	std::vector<std::vector<unsigned char>> siblingStorage;
	siblingStorage.reserve(static_cast<size_t>(leftItem->framePngs.size()));
	std::vector<const unsigned char *> siblingPtrs;
	siblingPtrs.reserve(static_cast<size_t>(leftItem->framePngs.size()));
	for(int i = 0; i < leftItem->framePngs.size(); ++i)
	{
		if(i == leftFrame)
			continue;
		QImage sibling = QImage::fromData(leftItem->framePngs.at(i), "PNG");
		if(sibling.isNull() || sibling.width() != w || sibling.height() != h)
			continue;
		sibling = sibling.convertToFormat(QImage::Format_RGBA8888);
		siblingStorage.push_back(packContiguousRgba(sibling));
		siblingPtrs.push_back(siblingStorage.back().data());
	}

	HighResCleanBackground::Result result;
	if(!HighResCleanBackground::reconstructCleanBackgroundRgba(
		baseRgba.data(),
		static_cast<uint32_t>(w),
		static_cast<uint32_t>(h),
		siblingPtrs,
		result
	))
	{
		sendJson(response, 500, {
			{"ok", false},
			{"error", QStringLiteral("Failed to reconstruct clean background.")},
		});
		return;
	}

	QImage cleanImage(w, h, QImage::Format_RGBA8888);
	for(int y = 0; y < h; ++y)
	{
		std::memcpy(
			cleanImage.scanLine(y),
			result.pixels.data() + static_cast<size_t>(y) * w * 4,
			static_cast<size_t>(w) * 4
		);
	}
	const QByteArray pngBytes = encodePng(cleanImage);
	const QString dataUrl = pngBytes.isEmpty()
		? QString()
		: QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());

	sendJson(response, 200, {
		{"ok", true},
		{"cleanBackgroundDataUrl", dataUrl},
		{"width", w},
		{"height", h},
		{"metrics", QJsonObject{
			{"candidateFrames", static_cast<qint64>(result.candidateFrameCount)},
			{"knownBackgroundPixels", static_cast<qint64>(result.knownBackgroundPixels)},
			{"inpaintedPixels", static_cast<qint64>(result.inpaintedPixels)},
			{"totalPixels", static_cast<qint64>(static_cast<size_t>(w) * h)},
		}},
	});
}

void DefPairingEditorServer::sendJson(
	httplib::Response & response,
	int status,
	const QJsonObject & payload
)
{
	sendBytes(
		response,
		status,
		QJsonDocument(payload).toJson(QJsonDocument::Compact),
		"application/json"
	);
}

void DefPairingEditorServer::sendBytes(
	httplib::Response & response,
	int status,
	const QByteArray & data,
	const QByteArray & contentType
)
{
	response.status = status;
	response.set_header("Cache-Control", "no-store");
	response.set_header("Content-Type", contentType.constData());
	response.body.assign(data.constData(), data.size());
}

void DefPairingEditorServer::handleImageRequest(
	httplib::Response & response,
	const QByteArray & method,
	const QString & path,
	const QString & query
)
{
	if(method != "GET")
	{
		sendJson(
			response,
			405,
			{{"ok", false}, {"error", QStringLiteral("Method not allowed.")}}
		);
		return;
	}

	const QStringList pathParts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	if(pathParts.size() != 2)
	{
		sendNotFound(response);
		return;
	}
	const QString modId = safeConfigDirectoryName(pathParts[0]);
	if(modId.isEmpty())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid mod id.")}}
		);
		return;
	}

	ParsedImageResource imageResource;
	if(!parseImageResource(pathParts[1], imageResource))
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid image resource path.")}}
		);
		return;
	}

	const QUrlQuery parameters(query);
	const QString variant = parameters
		.queryItemValue(QStringLiteral("variant"))
		.trimmed()
		.toLower();

	if(
		variant == QStringLiteral("hd-info")
		|| variant == QStringLiteral("hd")
		|| variant == QStringLiteral("generated")
	)
	{
		bool scaleOk = false;
		const int requestedScale = parameters
			.queryItemValue(QStringLiteral("scale"))
			.toInt(&scaleOk);
		const int preferredScale = scaleOk && requestedScale > 0 ? requestedScale : 0;
		const bool extractFile = variant != QStringLiteral("hd-info");
		const auto lookup = lookupGeneratedImageFrame(
			modId,
			parameters.queryItemValue(
				QStringLiteral("config"),
				QUrl::FullyDecoded
			),
			imageResource.entry,
			imageResource.group,
			imageResource.frame,
			preferredScale,
			extractFile
		);
		if(variant == QStringLiteral("hd-info"))
		{
			QJsonArray scales;
			for(const int scale : lookup.availableScales)
				scales.append(scale);
			sendJson(
				response,
				200,
				{
					{"ok", true},
					{"available", lookup.found},
					{"scale", lookup.found ? lookup.scale : 0},
					{"scales", scales},
					{"updatedAt", lookup.found ? static_cast<double>(lookup.updatedAtMs) : 0.0},
				}
			);
			return;
		}
		if(!lookup.found || lookup.filePath.isEmpty())
		{
			sendNotFound(response);
			return;
		}
		QFile hdFile(lookup.filePath);
		if(!hdFile.open(QIODevice::ReadOnly))
		{
			sendNotFound(response);
			return;
		}
		const QByteArray bytes = hdFile.readAll();
		if(bytes.isEmpty())
		{
			sendNotFound(response);
			return;
		}
		if(lookup.scale > 0)
			response.set_header("X-VCMI-HD-Scale", std::to_string(lookup.scale));
		sendBytes(response, 200, bytes, "image/png");
		return;
	}

	std::map<size_t, std::vector<QImage>> groups;
	HighResModGenerator::ResourceInfo info;
	QString resolvedPath;
	QString error;
	if(!loadArchiveGroups(
		imageResource.physicalPath,
		imageResource.entry,
		groups,
		info,
		resolvedPath,
		error
	))
	{
		sendJson(
			response,
			404,
			{{"ok", false}, {"error", error}}
		);
		return;
	}

	if(variant == QStringLiteral("atlas"))
	{
		bool tileOk = false;
		bool columnsOk = false;
		const int tile = std::clamp(
			parameters.queryItemValue(QStringLiteral("tile")).toInt(&tileOk),
			8,
			128
		);
		const int columns = std::clamp(
			parameters.queryItemValue(QStringLiteral("columns")).toInt(&columnsOk),
			1,
			64
		);
		const int actualTile = tileOk ? tile : thumbnailSize;
		const int actualColumns = columnsOk ? columns : thumbnailColumns;
		int frameCount = 0;
		for(const auto & [group, frames] : groups)
		{
			Q_UNUSED(group);
			frameCount += static_cast<int>(std::count_if(
				frames.cbegin(),
				frames.cend(),
				[](const QImage & frame)
				{
					return !frame.isNull();
				}
			));
		}
		if(frameCount <= 0)
		{
			sendNotFound(response);
			return;
		}

		const int rows = (frameCount + actualColumns - 1) / actualColumns;
		QImage atlas(
			actualColumns * actualTile,
			rows * actualTile,
			QImage::Format_RGBA8888
		);
		atlas.fill(Qt::transparent);
		QPainter painter(&atlas);
		int index = 0;
		for(const auto & [group, frames] : groups)
		{
			Q_UNUSED(group);
			for(const QImage & frame : frames)
			{
				if(frame.isNull())
					continue;
				const QImage thumbnail = frame.scaled(
					actualTile,
					actualTile,
					Qt::KeepAspectRatio,
					Qt::SmoothTransformation
				);
				const int x =
					(index % actualColumns) * actualTile
					+ (actualTile - thumbnail.width()) / 2;
				const int y =
					(index / actualColumns) * actualTile
					+ (actualTile - thumbnail.height()) / 2;
				painter.drawImage(x, y, thumbnail);
				++index;
			}
		}
		painter.end();
		sendBytes(response, 200, encodePng(atlas), "image/png");
		return;
	}

	const auto group = groups.find(static_cast<size_t>(imageResource.group));
	if(
		group == groups.end()
		|| imageResource.frame < 0
		|| imageResource.frame >= static_cast<int>(group->second.size())
		|| group->second.at(imageResource.frame).isNull()
	)
	{
		sendNotFound(response);
		return;
	}
	const QImage source = group->second.at(imageResource.frame);
	if(variant.isEmpty() || variant == QStringLiteral("original"))
	{
		sendBytes(response, 200, encodePng(source), "image/png");
		return;
	}
	if(variant == QStringLiteral("preview"))
	{
		sendBytes(
			response,
			200,
			encodePng(centeredPreview(source)),
			"image/png"
		);
		return;
	}
	if(variant == QStringLiteral("thumbnail"))
	{
		sendBytes(response, 200, encodeThumbnail(source), "image/png");
		return;
	}

	const QString maskPath = maskPathForImageResource(
		modId,
		parameters.queryItemValue(
			QStringLiteral("config"),
			QUrl::FullyDecoded
		),
		imageResource.physicalPath,
		imageResource.entry,
		imageResource.group,
		imageResource.frame
	);
	QImage mask(maskPath);
	if(maskPath.isEmpty() || mask.isNull())
	{
		sendNotFound(response);
		return;
	}
	mask = mask.convertToFormat(QImage::Format_Grayscale8);
	if(variant == QStringLiteral("mask"))
	{
		sendBytes(response, 200, encodePng(mask), "image/png");
		return;
	}
	if(
		variant != QStringLiteral("cutout")
		&& variant != QStringLiteral("edge")
		&& variant != QStringLiteral("cutout-edge")
	)
	{
		sendNotFound(response);
		return;
	}

	if(mask.size() != source.size())
	{
		mask = mask.scaled(
			source.size(),
			Qt::IgnoreAspectRatio,
			Qt::FastTransformation
		);
	}
	QImage masked = source.convertToFormat(QImage::Format_RGBA8888);
	QImage output(mask.size(), QImage::Format_RGBA8888);
	output.fill(Qt::transparent);
	if(variant == QStringLiteral("cutout"))
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * sourceLine = masked.constScanLine(y);
			const uchar * maskLine = mask.constScanLine(y);
			uchar * outputLine = output.scanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				const int offset = x * 4;
				outputLine[offset] = sourceLine[offset];
				outputLine[offset + 1] = sourceLine[offset + 1];
				outputLine[offset + 2] = sourceLine[offset + 2];
				outputLine[offset + 3] =
					sourceLine[offset + 3] * maskLine[x] / 255;
			}
		}
	}
	else
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * maskLine = mask.constScanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				if(maskLine[x] == 0)
					continue;
				const bool boundary =
					x == 0
					|| y == 0
					|| x + 1 == mask.width()
					|| y + 1 == mask.height()
					|| mask.constScanLine(y)[x - 1] == 0
					|| mask.constScanLine(y)[x + 1] == 0
					|| mask.constScanLine(y - 1)[x] == 0
					|| mask.constScanLine(y + 1)[x] == 0;
				if(boundary)
					output.setPixelColor(x, y, QColor(255, 0, 190, 255));
			}
		}
	}
	sendBytes(response, 200, encodePng(output), "image/png");
}

void DefPairingEditorServer::sendNotFound(httplib::Response & response)
{
	sendJson(response, 404, {{"ok", false}, {"error", QStringLiteral("Not found.")}});
}

QByteArray DefPairingEditorServer::resourceData(const QString & path) const
{
	return HighResWebAssets::read(
		HighResWebAssetGroup::DefPairing,
		path.isEmpty() ? QStringLiteral("index.html") : path
	);
}

QString DefPairingEditorServer::configRootPath() const
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("config/aihd"));
}

QString DefPairingEditorServer::modConfigRootPath() const
{
	const QString mod = activeModId.isEmpty()
		? QStringLiteral("data")
		: activeModId;
	QString config = safeConfigDirectoryName(activeConfigName);
	if(config.isEmpty())
		config = QStringLiteral("Real-ESRGAN");
	return QDir(QDir(configRootPath()).filePath(mod)).filePath(config);
}

void DefPairingEditorServer::migrateLegacyConfig() const
{
	const QString mod = activeModId.isEmpty()
		? QStringLiteral("data")
		: activeModId;
	const QString sourceRoot = QDir(configRootPath()).filePath(mod);
	const QString realEsrganRoot =
		QDir(sourceRoot).filePath(QStringLiteral("Real-ESRGAN"));
	const QString realEsrganMappingRoot =
		QDir(realEsrganRoot).filePath(QStringLiteral("Mapping"));
	QDir().mkpath(realEsrganMappingRoot);

	const QDir sourceDir(sourceRoot);
	if(sourceDir.exists())
	{
		for(const QFileInfo & entry : sourceDir.entryInfoList(
			QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
			QDir::Name | QDir::IgnoreCase
		))
		{
			const QString name = entry.fileName();
			if(
				entry.isDir()
				&& name.compare(
					QStringLiteral("Real-ESRGAN"),
					Qt::CaseInsensitive
				) != 0
				&& name.compare(
					QStringLiteral("SeedVR2"),
					Qt::CaseInsensitive
				) != 0
				&& QFileInfo(
					QDir(entry.absoluteFilePath())
						.filePath(QStringLiteral("MAPPING.JSON"))
				).isFile()
			)
			{
				copyMissingDirectoryContents(
					entry.absoluteFilePath(),
					QDir(realEsrganMappingRoot).filePath(name)
				);
			}
			else if(
				entry.isFile()
				&& name.compare(
					QStringLiteral("category.json"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				copyFileIfMissing(
					entry.absoluteFilePath(),
					QDir(realEsrganRoot).filePath(name)
				);
			}
			else if(
				entry.isFile()
				&& name.compare(
					QStringLiteral("legacy-def-pairings.json"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				copyFileIfMissing(
					entry.absoluteFilePath(),
					QDir(realEsrganMappingRoot).filePath(name)
				);
			}
			else if(entry.isDir())
			{
				const QDir planDir(entry.absoluteFilePath());
				const QString planMappingDir =
					planDir.filePath(QStringLiteral("Mapping"));
				for(const QFileInfo & child : planDir.entryInfoList(
					QDir::Dirs | QDir::NoDotAndDotDot,
					QDir::Name | QDir::IgnoreCase
				))
				{
					const QString childName = child.fileName();
					if(
						childName.compare(QStringLiteral("Mapping"), Qt::CaseInsensitive) == 0
						|| childName.compare(QStringLiteral("Processing"), Qt::CaseInsensitive) == 0
					)
						continue;
					if(QFileInfo(
						QDir(child.absoluteFilePath())
							.filePath(QStringLiteral("MAPPING.JSON"))
					).isFile())
					{
						copyMissingDirectoryContents(
							child.absoluteFilePath(),
							QDir(planMappingDir).filePath(childName)
						);
					}
				}
				copyFileIfMissing(
					planDir.filePath(QStringLiteral("legacy-def-pairings.json")),
					QDir(planMappingDir).filePath(QStringLiteral("legacy-def-pairings.json"))
				);
			}
		}
	}

	if(mod.compare(QStringLiteral("data"), Qt::CaseInsensitive) != 0)
		return;

	const QDir legacyMappings(
		QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/mappings"))
	);
	if(legacyMappings.exists())
	{
		const QFileInfoList directories = legacyMappings.entryInfoList(
			QDir::Dirs | QDir::NoDotAndDotDot,
			QDir::Name | QDir::IgnoreCase
		);
		for(const QFileInfo & directory : directories)
		{
			const QString target =
				QDir(realEsrganMappingRoot).filePath(directory.fileName());
			copyMissingDirectoryContents(directory.absoluteFilePath(), target);
		}
	}

	const QString legacyCategory =
		QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/highres-resource-tree.json"));
	const QString targetCategory =
		QDir(realEsrganRoot).filePath(QStringLiteral("category.json"));
	copyFileIfMissing(legacyCategory, targetCategory);

	const QString legacyPairings =
		QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/def-pairings.json"));
	const QString targetPairings =
		QDir(realEsrganMappingRoot)
			.filePath(QStringLiteral("legacy-def-pairings.json"));
	copyFileIfMissing(legacyPairings, targetPairings);
}

QString DefPairingEditorServer::pairingsPath() const
{
	const QString canonical = QDir(mappingsRootPath())
		.filePath(QStringLiteral("legacy-def-pairings.json"));
	if(QFileInfo(canonical).isFile())
		return canonical;
	const QString legacy = QDir(modConfigRootPath())
		.filePath(QStringLiteral("legacy-def-pairings.json"));
	return QFileInfo(legacy).isFile() ? legacy : canonical;
}

QString DefPairingEditorServer::mappingsPath() const
{
	if(!activeMappingName.isEmpty())
		return mappingPathForName(activeMappingName);

	const auto itemName = [](const PairingItem & item)
	{
		const QString fileName = item.sourceEntry.isEmpty()
			? item.fileName
			: item.sourceEntry;
		return QFileInfo(fileName).completeBaseName().toUpper();
	};
	QString leftName;
	QString rightName;
	if(!leftItems.isEmpty())
		leftName = itemName(leftItems.front());
	if(!rightItems.isEmpty())
		rightName = itemName(rightItems.front());
	if(leftName.isEmpty())
		leftName = QStringLiteral("TARGET");
	if(rightName.isEmpty())
		rightName = QStringLiteral("SOURCE");
	return QDir(mappingsRootPath()).filePath(
		QStringLiteral("%1_TO_%2/MAPPING.JSON")
			.arg(leftName, rightName)
	);
}

QString DefPairingEditorServer::mappingsRootPath() const
{
	return QDir(modConfigRootPath()).filePath(QStringLiteral("Mapping"));
}

QString DefPairingEditorServer::validatedMappingName(
	const QString & name
) const
{
	const QString normalized = name.trimmed();
	if(
		normalized.isEmpty()
		|| normalized.size() > 100
		|| normalized == QStringLiteral(".")
		|| normalized == QStringLiteral("..")
		|| normalized.endsWith(QLatin1Char('.'))
		|| normalized.endsWith(QLatin1Char(' '))
	)
	{
		return {};
	}

	const QString invalidCharacters = QStringLiteral("<>:\"/\\|?*");
	for(const QChar character : normalized)
	{
		if(character.unicode() < 32 || invalidCharacters.contains(character))
			return {};
	}

	static const QSet<QString> reservedNames = {
		QStringLiteral("CON"),
		QStringLiteral("PRN"),
		QStringLiteral("AUX"),
		QStringLiteral("NUL"),
		QStringLiteral("COM1"),
		QStringLiteral("COM2"),
		QStringLiteral("COM3"),
		QStringLiteral("COM4"),
		QStringLiteral("COM5"),
		QStringLiteral("COM6"),
		QStringLiteral("COM7"),
		QStringLiteral("COM8"),
		QStringLiteral("COM9"),
		QStringLiteral("LPT1"),
		QStringLiteral("LPT2"),
		QStringLiteral("LPT3"),
		QStringLiteral("LPT4"),
		QStringLiteral("LPT5"),
		QStringLiteral("LPT6"),
		QStringLiteral("LPT7"),
		QStringLiteral("LPT8"),
		QStringLiteral("LPT9"),
	};
	if(reservedNames.contains(normalized.section(QLatin1Char('.'), 0, 0).toUpper()))
		return {};
	return normalized;
}

QString DefPairingEditorServer::mappingPathForName(const QString & name) const
{
	const QString normalized = QDir::cleanPath(
		QDir::fromNativeSeparators(name.trimmed())
	);
	if(
		normalized.isEmpty()
		|| normalized == QStringLiteral(".")
		|| normalized.startsWith(QStringLiteral("../"))
		|| normalized == QStringLiteral("..")
	)
		return {};

	const QDir root(mappingsRootPath());
	const QFileInfo file(root.filePath(normalized + QStringLiteral("/MAPPING.JSON")));
	if(!file.isFile())
		return {};
	const QString rootPath = QDir::cleanPath(root.absolutePath());
	const QString filePath = QDir::cleanPath(file.absoluteFilePath());
	if(
		filePath.compare(rootPath, Qt::CaseInsensitive) == 0
		|| !filePath.startsWith(
			rootPath + QLatin1Char('/'),
			Qt::CaseInsensitive
		)
	)
		return {};
	return file.absoluteFilePath();
}

QString DefPairingEditorServer::effectiveActiveMappingName() const
{
	if(!activeMappingName.isEmpty())
		return activeMappingName;
	const QFileInfo mappingFile(mappingsPath());
	return mappingFile.isFile() ? mappingFile.dir().dirName() : QString();
}

QString DefPairingEditorServer::externalMappingsStamp(
	const QString & excludeMappingName
) const
{
	const QDir root(mappingsRootPath());
	const QFileInfoList directories = root.entryInfoList(
		QStringList(),
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name | QDir::IgnoreCase
	);
	QStringList parts;
	parts.reserve(directories.size());
	for(const QFileInfo & directory : directories)
	{
		const QString name = directory.fileName();
		if(
			!excludeMappingName.isEmpty()
			&& name.compare(excludeMappingName, Qt::CaseInsensitive) == 0
		)
			continue;
		const QFileInfo mappingFile(
			QDir(directory.absoluteFilePath())
				.filePath(QStringLiteral("MAPPING.JSON"))
		);
		if(!mappingFile.isFile())
			continue;
		parts.push_back(
			QStringLiteral("%1|%2|%3")
				.arg(name)
				.arg(mappingFile.size())
				.arg(mappingFile.lastModified().toMSecsSinceEpoch())
		);
	}
	return parts.join(QLatin1Char(';'));
}

QHash<QString, QVector<DefPairingEditorServer::ExternalMappingEntry>>
DefPairingEditorServer::collectExternalTargetMappings(
	const QString & excludeMappingName
) const
{
	QHash<QString, QVector<ExternalMappingEntry>> result;
	const QDir root(mappingsRootPath());
	const QFileInfoList directories = root.entryInfoList(
		QStringList(),
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name | QDir::IgnoreCase
	);
	for(const QFileInfo & directory : directories)
	{
		const QString mappingName = directory.fileName();
		if(
			!excludeMappingName.isEmpty()
			&& mappingName.compare(excludeMappingName, Qt::CaseInsensitive) == 0
		)
			continue;
		const QFileInfo mappingFile(
			QDir(directory.absoluteFilePath())
				.filePath(QStringLiteral("MAPPING.JSON"))
		);
		if(!mappingFile.isFile())
			continue;
		QFile file(mappingFile.absoluteFilePath());
		if(!file.open(QIODevice::ReadOnly))
			continue;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
		if(!document.isObject())
			continue;
		const QJsonArray entries = document.object()
			.value(QStringLiteral("mapping"))
			.toArray();
		for(const QJsonValue & entryValue : entries)
		{
			const QJsonObject entry = entryValue.toObject();
			const QString targetRef = normalizedMappingReference(
				entry.value(QStringLiteral("target")).toString()
			);
			if(targetRef.isEmpty())
				continue;
			const QString rawSource = entry.value(QStringLiteral("source")).toString();
			const QString normalizedSource = normalizedMappingReference(rawSource);
			const QString sourceRef = normalizedSource.isEmpty()
				? rawSource.trimmed()
				: normalizedSource;
			auto & owners = result[targetRef];
			const bool alreadyRecorded = std::any_of(
				owners.begin(),
				owners.end(),
				[&mappingName](const ExternalMappingEntry & existing)
				{
					return existing.mappingName.compare(
						mappingName,
						Qt::CaseInsensitive
					) == 0;
				}
			);
			if(!alreadyRecorded)
			{
				owners.push_back({
					mappingName,
					sourceRef,
					shortMappingReferenceName(sourceRef),
				});
			}
		}
	}
	return result;
}

QJsonArray DefPairingEditorServer::buildExternalPairsArray(
	const QString & excludeMappingName
) const
{
	QJsonArray externalPairArray;
	if(leftItems.isEmpty())
		return externalPairArray;

	const auto externalTargets = collectExternalTargetMappings(excludeMappingName);
	if(externalTargets.isEmpty())
		return externalPairArray;

	for(int leftId = 0; leftId < leftItems.size(); ++leftId)
	{
		const PairingItem & leftItem = leftItems.at(leftId);
		for(int frameIndex = 0; frameIndex < leftItem.sourceFrameCount; ++frameIndex)
		{
			const QString targetRef = normalizedMappingReference(
				referenceForItem(leftItem, frameIndex)
			);
			if(targetRef.isEmpty())
				continue;
			const auto it = externalTargets.constFind(targetRef);
			if(it == externalTargets.constEnd() || it.value().isEmpty())
				continue;
			QJsonArray mappingNames;
			QJsonArray entries;
			for(const ExternalMappingEntry & entry : it.value())
			{
				mappingNames.append(entry.mappingName);
				entries.append(QJsonObject{
					{"mappingName", entry.mappingName},
					{"source", entry.source},
					{"sourceName", entry.sourceName},
				});
			}
			const ExternalMappingEntry & primary = it.value().front();
			externalPairArray.append(QJsonObject{
				{"leftId", leftId},
				{"leftFrameIndex", frameIndex},
				{"target", targetRef},
				{"mappingName", primary.mappingName},
				{"mappingNames", mappingNames},
				{"source", primary.source},
				{"sourceName", primary.sourceName},
				{"entries", entries},
			});
		}
	}
	return externalPairArray;
}

QString DefPairingEditorServer::referenceForItem(
	const PairingItem & item,
	int frameIndex
) const
{
	const QPair<int, int> reference =
		frameIndex >= 0 && frameIndex < item.frameReferences.size()
		? item.frameReferences.at(frameIndex)
		: QPair<int, int>{0, frameIndex};
	const QString entry = item.sourceEntry.isEmpty()
		? item.fileName
		: item.sourceEntry;
	const QString physical = !item.sourcePath.isEmpty()
		? item.sourcePath
		: !item.localPath.isEmpty()
			? item.localPath
			: entry;
	return mappingReference(
		physical,
		entry,
		reference.first,
		reference.second
	);
}

QString DefPairingEditorServer::animationReferenceForItem(
	const PairingItem & item
) const
{
	const QString physical = !item.sourcePath.isEmpty()
		? item.sourcePath
		: item.localPath;
	const QString entry = !item.sourceEntry.isEmpty()
		? item.sourceEntry
		: item.fileName;
	if(physical.isEmpty() || entry.isEmpty())
		return {};
	return normalizedMappingPart(physical)
		+ QLatin1Char('|')
		+ normalizedMappingPart(entry);
}

QString DefPairingEditorServer::maskPathForItem(
	const PairingItem & item,
	int frameIndex
) const
{
	const QString reference = referenceForItem(item, frameIndex);
	if(reference.isEmpty())
		return {};
	const QString configured = maskPaths.value(
		reference,
		defaultMaskPath(reference)
	);
	if(configured.isEmpty())
		return {};
	const QString mappingRoot = QFileInfo(mappingsPath()).absolutePath();
	const auto resolvePath = [&mappingRoot](const QString & value)
	{
		const QFileInfo pathInfo(value);
		return pathInfo.isAbsolute()
			? QDir::cleanPath(value)
			: QDir::cleanPath(QDir(mappingRoot).filePath(value));
	};

	const QString normalized = normalizedMaskPath(configured);
	const QString path = resolvePath(normalized);
	if(QFileInfo(path).isFile())
		return path;

	QString legacy = normalized;
	if(legacy.startsWith(QStringLiteral("mask/"), Qt::CaseInsensitive))
		legacy.replace(0, 5, QStringLiteral("MASK/"));
	const QString legacyPath = resolvePath(legacy);
	return QFileInfo(legacyPath).isFile() ? legacyPath : path;
}

QString DefPairingEditorServer::maskPathForImageResource(
	const QString & modId,
	const QString & configName,
	const QString & physicalPath,
	const QString & entry,
	int group,
	int frame
) const
{
	const QString mod = safeConfigDirectoryName(modId);
	QString config = safeConfigDirectoryName(configName);
	if(config.isEmpty())
		config = QStringLiteral("Real-ESRGAN");
	if(mod.isEmpty() || QDir::isAbsolutePath(physicalPath))
		return {};

	const QDir modRoot(
		QDir(QDir(configRootPath()).filePath(mod)).filePath(config)
	);
	const QString mappingSubDir = modRoot.filePath(QStringLiteral("Mapping"));
	const QDir searchRoot(QFileInfo(mappingSubDir).isDir() ? mappingSubDir : modRoot.absolutePath());
	const QString relativeMask =
		QDir::fromNativeSeparators(physicalPath)
		+ QLatin1Char('/')
		+ entry
		+ QLatin1Char('/')
		+ QString::number(group)
		+ QLatin1Char('_')
		+ QString::number(frame)
		+ QStringLiteral(".PNG");
	const QFileInfoList mappings = searchRoot.entryInfoList(
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name
	);
	for(const QFileInfo & mapping : mappings)
	{
		const QString path = QDir(mapping.absoluteFilePath()).filePath(
			QStringLiteral("mask/") + relativeMask
		);
		if(QFileInfo(path).isFile())
			return QDir::cleanPath(path);
	}
	return {};
}

bool DefPairingEditorServer::itemHasCutout(
	const PairingItem & item,
	int frameIndex
) const
{
	const QString path = maskPathForItem(item, frameIndex);
	return !path.isEmpty() && QFileInfo(path).isFile();
}

QJsonObject DefPairingEditorServer::mappingsDocument() const
{
	const auto referenceFor = [this](
		const PairingItem & item,
		int frameIndex
	)
	{
		return referenceForItem(item, frameIndex);
	};

	QJsonArray mapping;
	QJsonObject masks;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;

		const QString target = referenceFor(
			leftItems.at(pairing.leftId),
			pairing.leftFrame
		);
		const QString source = referenceFor(
			rightItems.at(pairing.rightId),
			pairing.rightFrame
		);
		if(target.isEmpty() || source.isEmpty())
			continue;

		QJsonObject entry{
			{"target", target},
			{"source", source},
		};
		QJsonObject process = pairing.process;
		if(pairing.cutoutMode == QStringLiteral("builtin"))
		{
			if(
				!isBuiltinAlgorithm(
					process.value(QStringLiteral("algorithm")).toString()
				)
				&& isBuiltinAlgorithm(
					documentProcess.value(QStringLiteral("algorithm")).toString()
				)
			)
			{
				process[QStringLiteral("algorithm")] =
					documentProcess.value(QStringLiteral("algorithm"));
			}
			if(documentProcess.contains(QStringLiteral("cutout")))
			{
				process[QStringLiteral("cutout")] =
					documentProcess.value(QStringLiteral("cutout"));
			}
			else
			{
				process.remove(QStringLiteral("cutout"));
			}
		}
		else if(pairing.cutoutMode != QStringLiteral("none"))
		{
			if(
				!process.contains(QStringLiteral("fit"))
				&& !process.contains(QStringLiteral("crop"))
			)
				process[QStringLiteral("fit")] = QStringLiteral("ASPECT_FIT");
			process[QStringLiteral("cutout")] = pairing.cutoutMode.toUpper();
		}
		else if(
			explicitCutoutFromProcess(documentProcess)
			!= QStringLiteral("none")
		)
		{
			process[QStringLiteral("cutout")] = QStringLiteral("NONE");
		}
		else
		{
			process.remove(QStringLiteral("cutout"));
		}
		if(
			process.contains(QStringLiteral("flipX"))
			&& !process.value(QStringLiteral("flipX")).toBool(false)
			&& !documentProcess.value(QStringLiteral("flipX")).toBool(false)
		)
		{
			process.remove(QStringLiteral("flipX"));
		}
		const bool effectiveKeepBlackBorder = process.contains(
			QStringLiteral("keepBlackBorder")
		)
			? process.value(QStringLiteral("keepBlackBorder")).toBool(false)
			: documentProcess.value(QStringLiteral("keepBlackBorder")).toBool(false);
		if(
			process.contains(QStringLiteral("keepBlackBorder"))
			&& !process.value(QStringLiteral("keepBlackBorder")).toBool(false)
			&& !documentProcess.value(QStringLiteral("keepBlackBorder")).toBool(false)
		)
		{
			process.remove(QStringLiteral("keepBlackBorder"));
		}
		if(!effectiveKeepBlackBorder)
		{
			process.remove(QStringLiteral("blackBorderMode"));
			process.remove(QStringLiteral("blackBorderColor"));
		}
		else
		{
			if(process.contains(QStringLiteral("blackBorderMode")))
			{
				const QString mode = process.value(QStringLiteral("blackBorderMode"))
					.toString()
					.trimmed()
					.toLower();
				const QString docMode =
					documentProcess.value(QStringLiteral("blackBorderMode"))
						.toString()
						.trimmed()
						.toLower();
				const QString effectiveDocMode = docMode.isEmpty()
					? QStringLiteral("color")
					: docMode;
				if(mode.isEmpty()
					|| (mode != QStringLiteral("original")
						&& mode != QStringLiteral("color"))
					|| mode == effectiveDocMode)
				{
					process.remove(QStringLiteral("blackBorderMode"));
				}
				else
				{
					process[QStringLiteral("blackBorderMode")] = mode;
				}
			}
			const QString effectiveBorderMode = process.contains(
				QStringLiteral("blackBorderMode")
			)
				? process.value(QStringLiteral("blackBorderMode")).toString()
				: documentProcess.value(QStringLiteral("blackBorderMode"))
					.toString()
					.trimmed()
					.toLower();
			if(effectiveBorderMode == QStringLiteral("original"))
			{
				process.remove(QStringLiteral("blackBorderColor"));
			}
			else if(process.contains(QStringLiteral("blackBorderColor")))
			{
				const QString color = process.value(QStringLiteral("blackBorderColor"))
					.toString()
					.trimmed()
					.toLower();
				const QString docColor =
					documentProcess.value(QStringLiteral("blackBorderColor"))
						.toString()
						.trimmed()
						.toLower();
				const QString effectiveDocColor = docColor.isEmpty()
					? QStringLiteral("#000000")
					: docColor;
				if(color.size() != 7
					|| !color.startsWith(QLatin1Char('#'))
					|| color == effectiveDocColor)
				{
					process.remove(QStringLiteral("blackBorderColor"));
				}
				else
				{
					process[QStringLiteral("blackBorderColor")] = color;
				}
			}
		}
		if(process.contains(QStringLiteral("shadowMode")))
		{
			const QString mode = process.value(QStringLiteral("shadowMode"))
				.toString()
				.trimmed()
				.toLower();
			const QString docMode =
				documentProcess.value(QStringLiteral("shadowMode"))
					.toString()
					.trimmed()
					.toLower();
			const QString effectiveDocMode = docMode.isEmpty()
				? QStringLiteral("off")
				: docMode;
			const bool validMode =
				mode == QStringLiteral("auto")
				|| mode == QStringLiteral("guide")
				|| mode == QStringLiteral("source")
				|| mode == QStringLiteral("none")
				|| mode == QStringLiteral("off");
			if(mode.isEmpty() || !validMode || mode == effectiveDocMode)
				process.remove(QStringLiteral("shadowMode"));
			else
				process[QStringLiteral("shadowMode")] = mode;
		}
		const QString effectiveAlgorithm = process.contains(QStringLiteral("algorithm"))
			? process.value(QStringLiteral("algorithm")).toString().trimmed()
			: documentProcess.value(QStringLiteral("algorithm")).toString().trimmed();
		if(effectiveAlgorithm != QStringLiteral("special.flagport"))
		{
			process.remove(QStringLiteral("flagport"));
		}
		else if(process.contains(QStringLiteral("flagport")))
		{
			const HighResFlagPortComposer::Options docOpts =
				HighResFlagPortComposer::parseOptions(
					documentProcess.value(QStringLiteral("flagport")).toObject()
				);
			const HighResFlagPortComposer::Options pairOpts =
				HighResFlagPortComposer::parseOptions(
					process.value(QStringLiteral("flagport")).toObject(),
					docOpts
				);
			const QJsonObject docJson = HighResFlagPortComposer::optionsToJson(docOpts, false);
			const QJsonObject pairJson = HighResFlagPortComposer::optionsToJson(pairOpts, false);
			QJsonObject diff;
			for(auto it = pairJson.begin(); it != pairJson.end(); ++it)
			{
				if(docJson.value(it.key()) != it.value())
					diff[it.key()] = it.value();
			}
			if(diff.isEmpty())
				process.remove(QStringLiteral("flagport"));
			else
				process[QStringLiteral("flagport")] = diff;
		}
		if(
			process.contains(QStringLiteral("trim"))
			&& (process.value(QStringLiteral("trim")).isNull()
				|| (process.value(QStringLiteral("trim")).isBool()
					&& !process.value(QStringLiteral("trim")).toBool()))
			&& !documentProcess.value(QStringLiteral("trim")).isDouble()
		)
		{
			process.remove(QStringLiteral("trim"));
		}
		if(
			process.contains(QStringLiteral("background"))
			&& process.value(QStringLiteral("background")).toString().trimmed().isEmpty()
			&& documentProcess.value(QStringLiteral("background")).toString().trimmed().isEmpty()
		)
		{
			process.remove(QStringLiteral("background"));
		}
		if(
			process.contains(QStringLiteral("placements"))
			&& process.value(QStringLiteral("placements")).toArray().isEmpty()
			&& documentProcess.value(QStringLiteral("placements")).toArray().isEmpty()
		)
		{
			process.remove(QStringLiteral("placements"));
		}
		for(auto it = documentProcess.begin(); it != documentProcess.end(); ++it)
		{
			if(process.contains(it.key()) && process.value(it.key()) == it.value())
				process.remove(it.key());
		}
		if(!process.isEmpty())
			entry["process"] = process;
		mapping.append(entry);
		if(pairing.cutoutMode == QStringLiteral("manual"))
		{
			masks[source] = normalizedMaskPath(
				maskPaths.value(
					source,
					defaultMaskPath(source)
				)
			);
			const QJsonArray extraInputs =
				pairing.process.value(QStringLiteral("inputs")).toArray();
			for(const QJsonValue & inputValue : extraInputs)
			{
				const QString inputRef = normalizedMappingReference(
					inputValue.toObject().value(QStringLiteral("source")).toString()
				);
				if(inputRef.isEmpty())
					continue;
				masks[inputRef] = normalizedMaskPath(
					maskPaths.value(
						inputRef,
						defaultMaskPath(inputRef)
					)
				);
			}
		}
	}

	QJsonArray animations;
	for(const AnimationPairing & animation : animationPairs)
	{
		if(
			animation.leftId < 0
			|| animation.leftId >= leftItems.size()
			|| animation.rightId < 0
			|| animation.rightId >= rightItems.size()
		)
			continue;
		const PairingItem & leftItem = leftItems.at(animation.leftId);
		const PairingItem & rightItem = rightItems.at(animation.rightId);
		if(!leftItem.animation || !rightItem.animation)
			continue;
		const QString target = animationReferenceForItem(leftItem);
		const QString source = animationReferenceForItem(rightItem);
		if(target.isEmpty() || source.isEmpty())
			continue;
		QJsonObject entry{
			{"target", target},
			{"source", source},
		};
		if(!animation.process.isEmpty())
			entry["process"] = animation.process;
		animations.append(entry);
	}

	QJsonObject process = documentProcess;
	if(process.isEmpty())
	{
		process = {
			{"fit", QStringLiteral("ASPECT_FIT")},
			{"cutout", QStringLiteral("NONE")},
		};
	}
	QJsonObject result{
		{"version", 1},
		{"process", process},
		{"mapping", mapping},
		{"masks", masks},
	};
	if(!animations.isEmpty() || !animationPairs.isEmpty())
		result["animations"] = animations;
	return result;
}

QJsonObject DefPairingEditorServer::pairingsDocument() const
{
	QJsonArray pairArray;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;
		const PairingItem & leftItem = leftItems.at(pairing.leftId);
		const PairingItem & rightItem = rightItems.at(pairing.rightId);
		const QPair<int, int> leftReference =
			pairing.leftFrame < leftItem.frameReferences.size()
			? leftItem.frameReferences.at(pairing.leftFrame)
			: QPair<int, int>{0, pairing.leftFrame};
		const QPair<int, int> rightReference =
			pairing.rightFrame < rightItem.frameReferences.size()
			? rightItem.frameReferences.at(pairing.rightFrame)
			: QPair<int, int>{0, pairing.rightFrame};
		pairArray.append(QJsonObject{
			{"left", leftItem.fileName},
			{"leftGroup", leftReference.first},
			{"leftFrame", leftReference.second},
			{"right", rightItem.fileName},
			{"rightGroup", rightReference.first},
			{"rightFrame", rightReference.second},
			{"score", pairing.score},
			{"locked", pairing.locked},
			{"cutoutMode", pairing.cutoutMode},
			{"process", pairing.process}
		});
	}

	return {
		{"version", 2},
		{"leftDirectory", QDir::toNativeSeparators(leftDirectory)},
		{"rightDirectory", QDir::toNativeSeparators(rightDirectory)},
		{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
		{"pairs", pairArray}
	};
}

void DefPairingEditorServer::invalidatePairingData()
{
	++pairingDataRevision;
	pairingDataCacheValid = false;
	pairingDataCache = {};
	pairingDataCacheLiteValid = false;
	pairingDataCacheLite = {};
	pairingDataExternalStamp.clear();
}

QJsonObject DefPairingEditorServer::buildData(bool includeFrameHashes) const
{
	const QString mappingName = effectiveActiveMappingName();
	const QString externalStamp = externalMappingsStamp(mappingName);
	if(!scanning)
	{
		if(includeFrameHashes && pairingDataCacheValid)
		{
			if(pairingDataExternalStamp != externalStamp)
			{
				const QJsonArray externalPairs = buildExternalPairsArray(mappingName);
				pairingDataCache["externalPairs"] = externalPairs;
				if(pairingDataCacheLiteValid)
					pairingDataCacheLite["externalPairs"] = externalPairs;
				pairingDataExternalStamp = externalStamp;
			}
			return pairingDataCache;
		}
		if(!includeFrameHashes && pairingDataCacheLiteValid)
		{
			if(pairingDataExternalStamp != externalStamp)
			{
				const QJsonArray externalPairs = buildExternalPairsArray(mappingName);
				pairingDataCacheLite["externalPairs"] = externalPairs;
				if(pairingDataCacheValid)
					pairingDataCache["externalPairs"] = externalPairs;
				pairingDataExternalStamp = externalStamp;
			}
			return pairingDataCacheLite;
		}
	}

	auto itemJson = [includeFrameHashes](const PairingItem & item)
	{
		QJsonObject obj{
			{"id", item.id},
			{"name", item.fileName},
			{"extension", item.extension},
			{"size", item.fileSize},
			{"width", item.sourceSize.width()},
			{"height", item.sourceSize.height()},
			{"sourceFrameCount", item.sourceFrameCount},
			{"sourcePath", item.sourcePath},
			{"localPath", item.localPath},
			{
				"resourcePath",
				imageResourceBase(item.sourcePath, item.sourceEntry)
			},
			{"previewCount", item.previewPngs.size()},
			{"previewFrames", QJsonArray::fromVariantList(
				[&item]()
				{
					QVariantList values;
					for(const int frame : item.previewFrames)
						values.push_back(frame);
					return values;
				}()
			)},
			{"frames", frameReferenceArray(item.frameReferences)},
			{"animation", item.animation}
		};
		if(includeFrameHashes)
		{
			QJsonArray frameHashes;
			for(const QByteArray & hash : item.frameHashes)
				frameHashes.append(QString::fromLatin1(hash.toHex()));
			obj.insert(QStringLiteral("frameHashes"), frameHashes);
		}
		return obj;
	};

	auto candidateArray = [](
		const PairingItem & owner,
		const QVector<PairingItem> & counterpartItems,
		const QVector<QPair<int, double>> & candidates
	)
	{
		Q_UNUSED(owner);
		QJsonArray array;
		for(const auto & [id, score] : candidates)
		{
			if(
				id < 0
				|| id >= counterpartItems.size()
			)
				continue;
			array.append(QJsonObject{{"id", id}, {"score", score}});
		}
		return array;
	};

	QJsonArray leftArray;
	for(int index = 0; index < leftItems.size(); ++index)
	{
		QJsonObject object = itemJson(leftItems.at(index));
		object["candidates"] = candidateArray(
			leftItems.at(index),
			rightItems,
			leftCandidates.value(index)
		);
		leftArray.append(object);
	}

	QJsonArray rightArray;
	for(int index = 0; index < rightItems.size(); ++index)
	{
		QJsonObject object = itemJson(rightItems.at(index));
		object["candidates"] = candidateArray(
			rightItems.at(index),
			leftItems,
			rightCandidates.value(index)
		);
		rightArray.append(object);
	}

	const QString mappingRoot = QFileInfo(mappingsPath()).absolutePath();
	QSet<QString> existingMaskFiles;
	const auto collectMaskDir = [&existingMaskFiles](const QString & dirPath)
	{
		if(!QDir(dirPath).exists())
			return;
		QDirIterator it(
			dirPath,
			QDir::Files,
			QDirIterator::Subdirectories
		);
		while(it.hasNext())
			existingMaskFiles.insert(QDir::cleanPath(it.next()).toLower());
	};
	collectMaskDir(QDir(mappingRoot).filePath(QStringLiteral("mask")));
	collectMaskDir(QDir(mappingRoot).filePath(QStringLiteral("MASK")));
	for(auto it = maskPaths.constBegin(); it != maskPaths.constEnd(); ++it)
	{
		const QString value = normalizedMaskPath(it.value());
		const QFileInfo info(value);
		const QString resolved = info.isAbsolute()
			? QDir::cleanPath(value)
			: QDir::cleanPath(QDir(mappingRoot).filePath(value));
		const QString key = resolved.toLower();
		if(!existingMaskFiles.contains(key) && QFileInfo(resolved).isFile())
			existingMaskFiles.insert(key);
	}
	const auto fastItemHasCutout = [&](
		const PairingItem & item,
		int frameIndex
	) -> bool
	{
		if(existingMaskFiles.isEmpty())
			return false;
		const QString reference = referenceForItem(item, frameIndex);
		if(reference.isEmpty())
			return false;
		const QString configured = maskPaths.value(
			reference,
			defaultMaskPath(reference)
		);
		if(configured.isEmpty())
			return false;
		const QString normalized = normalizedMaskPath(configured);
		const auto resolvePath = [&mappingRoot](const QString & value)
		{
			const QFileInfo pathInfo(value);
			return pathInfo.isAbsolute()
				? QDir::cleanPath(value)
				: QDir::cleanPath(QDir(mappingRoot).filePath(value));
		};
		if(existingMaskFiles.contains(resolvePath(normalized).toLower()))
			return true;
		QString legacy = normalized;
		if(legacy.startsWith(QStringLiteral("mask/"), Qt::CaseInsensitive))
			legacy.replace(0, 5, QStringLiteral("MASK/"));
		return existingMaskFiles.contains(resolvePath(legacy).toLower());
	};

	QJsonArray pairArray;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;
		pairArray.append(QJsonObject{
			{"leftId", pairing.leftId},
			{"leftFrameIndex", pairing.leftFrame},
			{"rightId", pairing.rightId},
			{"rightFrameIndex", pairing.rightFrame},
			{"score", pairing.score},
			{"locked", pairing.locked},
			{"cutoutMode", pairing.cutoutMode},
			{"process", pairing.process},
			{
				"hasCutout",
				fastItemHasCutout(
					rightItems.at(pairing.rightId),
					pairing.rightFrame
				)
			}
		});
	}

	QJsonArray animationArray;
	for(const AnimationPairing & animation : animationPairs)
	{
		if(
			animation.leftId < 0
			|| animation.leftId >= leftItems.size()
			|| animation.rightId < 0
			|| animation.rightId >= rightItems.size()
		)
			continue;
		animationArray.append(QJsonObject{
			{"leftId", animation.leftId},
			{"rightId", animation.rightId},
			{"score", animation.score},
			{"process", animation.process},
		});
	}

	QSettings settings;
	QJsonObject result{
		{"ok", true},
		{"dataRevision", pairingDataRevision},
		{"documentProcess", documentProcess},
		{"scanning", scanning},
		{"progress", scanProgress.load()},
		{"error", scanError},
		{"leftDirectory", leftDirectory.isEmpty()
			? settings.value(QStringLiteral("highres/defPairing/leftDirectory")).toString()
			: QDir::toNativeSeparators(leftDirectory)},
		{"rightDirectory", rightDirectory.isEmpty()
			? settings.value(QStringLiteral("highres/defPairing/rightDirectory")).toString()
			: QDir::toNativeSeparators(rightDirectory)},
		{"leftItems", leftArray},
		{"rightItems", rightArray},
		{"pairs", pairArray},
		{"externalPairs", buildExternalPairsArray(mappingName)},
		{"animations", animationArray},
		{"mappingName", mappingName},
		{"pairingsPath", QDir::toNativeSeparators(mappingsPath())},
		{
			"maskRevision",
			static_cast<qint64>(HighResMapping::currentRevision())
		}
	};
	if(!scanning)
	{
		if(includeFrameHashes)
		{
			pairingDataCache = result;
			pairingDataCacheValid = true;
		}
		else
		{
			pairingDataCacheLite = result;
			pairingDataCacheLiteValid = true;
		}
		pairingDataExternalStamp = externalStamp;
	}
	return result;
}

bool DefPairingEditorServer::applySavedPairings()
{
	QFile mappingFile(mappingsPath());
	if(mappingFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument mappingDocument = QJsonDocument::fromJson(
			mappingFile.readAll()
		);
		return mappingDocument.isObject()
			&& applyMappingsDocument(mappingDocument.object());
	}

	QFile legacyFile(pairingsPath());
	if(!legacyFile.open(QIODevice::ReadOnly))
		return false;
	const QJsonDocument legacyDocument = QJsonDocument::fromJson(
		legacyFile.readAll()
	);
	if(!legacyDocument.isObject())
		return false;
	return applyLegacyPairingsDocument(legacyDocument.object());
}

bool DefPairingEditorServer::applyMappingsDocument(const QJsonObject & object)
{
	if(leftItems.isEmpty() || rightItems.isEmpty())
		return false;
	const QJsonValue mappingValue = object.value("mapping");
	if(!mappingValue.isArray())
		return false;
	const QJsonObject defaultProcess = object.value("process").toObject();
	documentProcess = defaultProcess;

	const auto buildFileNameIndex = [](const QVector<PairingItem> & items)
	{
		QHash<QString, int> index;
		index.reserve(items.size() * 2);
		for(int i = 0; i < items.size(); ++i)
		{
			const PairingItem & item = items.at(i);
			const QString nameKey = item.fileName.toLower();
			if(!nameKey.isEmpty() && !index.contains(nameKey))
				index.insert(nameKey, i);
			const QString entryNameKey = QFileInfo(item.sourceEntry).fileName().toLower();
			if(!entryNameKey.isEmpty() && !index.contains(entryNameKey))
				index.insert(entryNameKey, i);
		}
		return index;
	};
	const QHash<QString, int> leftByFileName = buildFileNameIndex(leftItems);
	const QHash<QString, int> rightByFileName = buildFileNameIndex(rightItems);

	const auto buildFrameIndexMaps = [](const QVector<PairingItem> & items)
	{
		QVector<QHash<quint64, int>> maps(items.size());
		for(int i = 0; i < items.size(); ++i)
		{
			const auto & refs = items.at(i).frameReferences;
			auto & map = maps[i];
			map.reserve(refs.size());
			for(int f = 0; f < refs.size(); ++f)
			{
				const quint64 key = (static_cast<quint64>(static_cast<quint32>(refs.at(f).first)) << 32)
					| static_cast<quint32>(refs.at(f).second);
				if(!map.contains(key))
					map.insert(key, f);
			}
		}
		return maps;
	};
	const QVector<QHash<quint64, int>> leftFrameMaps = buildFrameIndexMaps(leftItems);
	const QVector<QHash<quint64, int>> rightFrameMaps = buildFrameIndexMaps(rightItems);
	const auto fastFrameIndex = [](
		const PairingItem & item,
		const QHash<quint64, int> & frameMap,
		int group,
		int frame
	) -> int
	{
		if(!frameMap.isEmpty())
		{
			const quint64 key = (static_cast<quint64>(static_cast<quint32>(group)) << 32)
				| static_cast<quint32>(frame);
			const auto it = frameMap.constFind(key);
			return it != frameMap.constEnd() ? it.value() : -1;
		}
		return group == 0 && frame >= 0 && frame < item.sourceFrameCount
			? frame
			: -1;
	};
	const auto parseReference = [](
		const QString & value,
		QString & entry,
		int & group,
		int & frame
	)
	{
		const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
		if(frameSeparator <= 0)
			return false;
		const int groupSeparator = value.lastIndexOf(
			QLatin1Char(':'),
			frameSeparator - 1
		);
		if(groupSeparator <= 0)
			return false;
		const int pathSeparator = value.lastIndexOf(
			QLatin1Char('|'),
			groupSeparator
		);
		if(pathSeparator <= 0 || pathSeparator >= groupSeparator)
			return false;

		bool groupOk = false;
		bool frameOk = false;
		group = value.mid(
			groupSeparator + 1,
			frameSeparator - groupSeparator - 1
		).toInt(&groupOk);
		frame = value.mid(frameSeparator + 1).toInt(&frameOk);
		if(!groupOk || !frameOk)
			return false;
		entry = value.mid(
			pathSeparator + 1,
			groupSeparator - pathSeparator - 1
		);
		return true;
	};

	const auto extractFileNameLower = [](const QString & entry)
	{
		const int slash = std::max(entry.lastIndexOf(QLatin1Char('/')), entry.lastIndexOf(QLatin1Char('\\')));
		return (slash >= 0 ? entry.mid(slash + 1) : entry).toLower();
	};

	const QJsonArray mappingArray = mappingValue.toArray();
	QVector<Pairing> loadedPairs;
	loadedPairs.reserve(mappingArray.size());
	QSet<quint64> usedLeft;
	usedLeft.reserve(mappingArray.size());
	for(const QJsonValue & value : mappingArray)
	{
		const QJsonObject mapping = value.toObject();
		QString targetEntry;
		QString sourceEntry;
		int targetGroup = 0;
		int targetFrame = 0;
		int sourceGroup = 0;
		int sourceFrame = 0;
		if(
			!parseReference(
				mapping.value("target").toString(),
				targetEntry,
				targetGroup,
				targetFrame
			)
			|| !parseReference(
				mapping.value("source").toString(),
				sourceEntry,
				sourceGroup,
				sourceFrame
			)
		)
			continue;

		const auto leftIt = leftByFileName.constFind(extractFileNameLower(targetEntry));
		const auto rightIt = rightByFileName.constFind(extractFileNameLower(sourceEntry));
		if(leftIt == leftByFileName.constEnd() || rightIt == rightByFileName.constEnd())
			continue;
		const PairingItem & left = leftItems.at(leftIt.value());
		const PairingItem & right = rightItems.at(rightIt.value());
		const int leftFrame = fastFrameIndex(
			left,
			leftFrameMaps.at(leftIt.value()),
			targetGroup,
			targetFrame
		);
		const int rightFrame = fastFrameIndex(
			right,
			rightFrameMaps.at(rightIt.value()),
			sourceGroup,
			sourceFrame
		);
		if(leftFrame < 0 || rightFrame < 0)
			continue;
		if(isSamePairingItem(left, right) && leftFrame == rightFrame)
			continue;
		const quint64 leftKey = (static_cast<quint64>(static_cast<quint32>(left.id)) << 32)
			| static_cast<quint32>(leftFrame);
		if(usedLeft.contains(leftKey))
			continue;
		usedLeft.insert(leftKey);

		QJsonObject process = defaultProcess;
		const QJsonObject override = mapping.value("process").toObject();
		for(auto it = override.begin(); it != override.end(); ++it)
			process[it.key()] = it.value();

		loadedPairs.push_back({
			left.id,
			leftFrame,
			right.id,
			rightFrame,
			100.0,
			false,
			cutoutModeFromProcess(process),
			process,
		});
	}

	animationPairs.clear();
	QSet<int> usedAnimationLeft;
	QSet<int> usedAnimationRight;
	const auto animationItem = [](
		const QVector<PairingItem> & items,
		const QString & reference
	) -> const PairingItem *
	{
		const int separator = reference.lastIndexOf(QLatin1Char('|'));
		if(separator <= 0)
			return nullptr;
		const QString physical = normalizedMappingPart(reference.left(separator));
		const QString entry = reference.mid(separator + 1);
		const QString fileName = QFileInfo(entry).fileName();
		for(const PairingItem & item : items)
		{
			if(!item.animation)
				continue;
			const QString itemEntry = !item.sourceEntry.isEmpty()
				? item.sourceEntry
				: item.fileName;
			if(QFileInfo(itemEntry).fileName().compare(
				fileName,
				Qt::CaseInsensitive
			) != 0)
				continue;
			if(
				!item.sourcePath.isEmpty()
				&& normalizedMappingPart(item.sourcePath) != physical
			)
				continue;
			return &item;
		}
		return nullptr;
	};
	const QJsonValue animationsValue = object.value("animations");
	if(animationsValue.isArray())
	{
		for(const QJsonValue & value : animationsValue.toArray())
		{
			const QJsonObject animation = value.toObject();
			const PairingItem * left = animationItem(
				leftItems,
				animation.value("target").toString()
			);
			const PairingItem * right = animationItem(
				rightItems,
				animation.value("source").toString()
			);
			if(
				left == nullptr
				|| right == nullptr
				|| usedAnimationLeft.contains(left->id)
				|| usedAnimationRight.contains(right->id)
			)
				continue;
			usedAnimationLeft.insert(left->id);
			usedAnimationRight.insert(right->id);
			animationPairs.push_back({
				left->id,
				right->id,
				animation.value("score").toDouble(100.0),
				animation.value("process").toObject(),
			});
		}
	}
	else
	{
		for(const Pairing & pairing : loadedPairs)
		{
			if(
				pairing.leftId < 0
				|| pairing.leftId >= leftItems.size()
				|| pairing.rightId < 0
				|| pairing.rightId >= rightItems.size()
			)
				continue;
			const PairingItem & left = leftItems.at(pairing.leftId);
			const PairingItem & right = rightItems.at(pairing.rightId);
			if(
				!left.animation
				|| !right.animation
				|| isSamePairingItem(left, right)
				|| usedAnimationLeft.contains(left.id)
				|| usedAnimationRight.contains(right.id)
			)
				continue;
			usedAnimationLeft.insert(left.id);
			usedAnimationRight.insert(right.id);
			QJsonObject process;
			if(pairing.process.value(QStringLiteral("flipX")).toBool(false))
				process[QStringLiteral("flipX")] = true;
			if(pairing.process.value(QStringLiteral("keepBlackBorder")).toBool(false))
			{
				process[QStringLiteral("keepBlackBorder")] = true;
				const QString borderMode =
					pairing.process.value(QStringLiteral("blackBorderMode"))
						.toString()
						.trimmed()
						.toLower();
				if(borderMode == QStringLiteral("original"))
				{
					process[QStringLiteral("blackBorderMode")] = borderMode;
				}
				else
				{
					const QString borderColor =
						pairing.process.value(QStringLiteral("blackBorderColor"))
							.toString()
							.trimmed()
							.toLower();
					if(borderColor.size() == 7
						&& borderColor.startsWith(QLatin1Char('#'))
						&& borderColor != QStringLiteral("#000000"))
					{
						process[QStringLiteral("blackBorderColor")] = borderColor;
					}
				}
			}
			const QString shadowMode =
				pairing.process.value(QStringLiteral("shadowMode"))
					.toString()
					.trimmed()
					.toLower();
			if(shadowMode == QStringLiteral("auto")
				|| shadowMode == QStringLiteral("guide")
				|| shadowMode == QStringLiteral("source")
				|| shadowMode == QStringLiteral("none")
				|| shadowMode == QStringLiteral("off"))
				process[QStringLiteral("shadowMode")] = shadowMode;
			animationPairs.push_back({
				left.id,
				right.id,
				pairing.score,
				process,
			});
		}
	}

	QHash<QString, QString> loadedMasks;
	const QJsonObject masks = object.contains("masks")
		? object.value("masks").toObject()
		: object.value("mask").toObject();
	for(auto it = masks.begin(); it != masks.end(); ++it)
	{
		const QString reference = normalizedMappingReference(it.key());
		if(!reference.isEmpty() && it.value().isString())
			loadedMasks[reference] = normalizedMaskPath(it.value().toString());
	}

	pairs = std::move(loadedPairs);
	maskPaths = std::move(loadedMasks);
	return true;
}

bool DefPairingEditorServer::applyLegacyPairingsDocument(const QJsonObject & object)
{
	const QString savedLeftDirectory =
		object.value("leftDirectory").toString().trimmed();
	const QString savedRightDirectory =
		object.value("rightDirectory").toString().trimmed();
	if(
		(
			!savedLeftDirectory.isEmpty()
			&& !leftDirectory.trimmed().isEmpty()
			&& !sameDirectory(savedLeftDirectory, leftDirectory)
		)
		|| (
			!savedRightDirectory.isEmpty()
			&& !rightDirectory.trimmed().isEmpty()
			&& !sameDirectory(savedRightDirectory, rightDirectory)
		)
	)
		return false;

	QHash<QString, int> leftByName;
	QHash<QString, int> rightByName;
	for(const PairingItem & item : leftItems)
		leftByName.insert(item.fileName, item.id);
	for(const PairingItem & item : rightItems)
		rightByName.insert(item.fileName, item.id);

	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QVector<Pairing> saved;
	const int version = object.value("version").toInt(1);
	for(const QJsonValue & value : object.value("pairs").toArray())
	{
		const QJsonObject pairing = value.toObject();
		const auto left = leftByName.constFind(pairing.value("left").toString());
		const auto right = rightByName.constFind(pairing.value("right").toString());
		if(left == leftByName.constEnd() || right == rightByName.constEnd())
			continue;
		const PairingItem & leftItem = leftItems.at(left.value());
		const PairingItem & rightItem = rightItems.at(right.value());
		QString cutoutMode = pairing.value("cutoutMode").toString("none");
		if(cutoutMode == "auto")
			cutoutMode = "manual";
		if(cutoutMode != "manual" && cutoutMode != "builtin")
			cutoutMode = "none";
		const QJsonObject process = pairing.value("process").toObject();
		const auto appendFrame = [&](int leftFrame, int rightFrame)
		{
			if(
				leftFrame < 0
				|| leftFrame >= leftItem.sourceFrameCount
				|| rightFrame < 0
				|| rightFrame >= rightItem.sourceFrameCount
				|| (isSamePairingItem(leftItem, rightItem) && leftFrame == rightFrame)
			)
				return;
			const QString leftKey = frameKey(
				QStringLiteral("left"),
				left.value(),
				leftFrame
			);
			if(usedLeft.contains(leftKey))
				return;
			usedLeft.insert(leftKey);
			saved.push_back({
				left.value(),
				leftFrame,
				right.value(),
				rightFrame,
				pairing.value("score").toDouble(),
				pairing.value("locked").toBool(false),
				cutoutMode,
				process
			});
		};

		if(version < 2)
		{
			const int frameCount = std::min(
				std::max(1, leftItem.sourceFrameCount),
				std::max(1, rightItem.sourceFrameCount)
			);
			for(int frame = 0; frame < frameCount; ++frame)
				appendFrame(frame, frame);
		}
		else
		{
			appendFrame(
				frameIndexForReference(
					leftItem,
					pairing.value("leftGroup").toInt(0),
					pairing.value("leftFrame").toInt(0)
				),
				frameIndexForReference(
					rightItem,
					pairing.value("rightGroup").toInt(0),
					pairing.value("rightFrame").toInt(0)
				)
			);
		}
	}
	pairs = std::move(saved);
	animationPairs.clear();
	documentProcess = {
		{"fit", QStringLiteral("ASPECT_FIT")},
		{"cutout", QStringLiteral("NONE")},
	};
	QSet<int> usedAnimationLeft;
	QSet<int> usedAnimationRight;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
		)
			continue;
		const PairingItem & left = leftItems.at(pairing.leftId);
		const PairingItem & right = rightItems.at(pairing.rightId);
		if(
			!left.animation
			|| !right.animation
			|| usedAnimationLeft.contains(left.id)
			|| usedAnimationRight.contains(right.id)
		)
			continue;
		usedAnimationLeft.insert(left.id);
		usedAnimationRight.insert(right.id);
		animationPairs.push_back({
			left.id,
			right.id,
			pairing.score,
			{},
		});
	}
	maskPaths.clear();
	return true;
}

void DefPairingEditorServer::fillAnimationPairsAutomatically()
{
	QVector<AnimationPairing> retained;
	QSet<int> usedLeft;
	QSet<int> usedRight;
	for(const AnimationPairing & animation : animationPairs)
	{
		if(
			animation.leftId < 0
			|| animation.leftId >= leftItems.size()
			|| animation.rightId < 0
			|| animation.rightId >= rightItems.size()
			|| !leftItems.at(animation.leftId).animation
			|| !rightItems.at(animation.rightId).animation
			|| usedLeft.contains(animation.leftId)
			|| usedRight.contains(animation.rightId)
		)
			continue;
		usedLeft.insert(animation.leftId);
		usedRight.insert(animation.rightId);
		retained.push_back(animation);
	}
	animationPairs = std::move(retained);

	QVector<int> pendingLeft;
	QVector<int> pendingRight;
	for(const PairingItem & item : leftItems)
	{
		if(item.animation && !usedLeft.contains(item.id))
			pendingLeft.push_back(item.id);
	}
	for(const PairingItem & item : rightItems)
	{
		if(item.animation && !usedRight.contains(item.id))
			pendingRight.push_back(item.id);
	}
	if(pendingLeft.isEmpty() || pendingRight.isEmpty())
		return;

	QHash<int, int> rightColumn;
	for(int column = 0; column < pendingRight.size(); ++column)
		rightColumn.insert(pendingRight.at(column), column);
	QVector<QVector<double>> scores(
		pendingLeft.size(),
		QVector<double>(pendingRight.size(), 0.0)
	);
	for(int row = 0; row < pendingLeft.size(); ++row)
	{
		const int leftId = pendingLeft.at(row);
		if(leftId < 0 || leftId >= leftCandidates.size())
			continue;
		for(const auto & [rightId, score] : leftCandidates.at(leftId))
		{
			const auto column = rightColumn.constFind(rightId);
			if(column == rightColumn.constEnd())
				continue;
			scores[row][column.value()] = std::max(
				scores[row][column.value()],
				score
			);
		}
	}

	for(const auto & [row, column] : optimalAssignment(scores))
	{
		if(
			row < 0
			|| row >= pendingLeft.size()
			|| column < 0
			|| column >= pendingRight.size()
			|| isSamePairingItem(
				leftItems.at(pendingLeft.at(row)),
				rightItems.at(pendingRight.at(column))
			)
		)
			continue;
		animationPairs.push_back({
			pendingLeft.at(row),
			pendingRight.at(column),
			scores.at(row).at(column),
			{},
		});
	}
}

void DefPairingEditorServer::fillUnpairedAutomatically()
{
	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QSet<QString> usedRight;
	for(const Pairing & pairing : pairs)
	{
		usedLeft.insert(frameKey(
			QStringLiteral("left"),
			pairing.leftId,
			pairing.leftFrame
		));
		usedRight.insert(frameKey(
			QStringLiteral("right"),
			pairing.rightId,
			pairing.rightFrame
		));
	}

	const auto appendPair = [&](
		int leftId,
		int leftFrame,
		int rightId,
		int rightFrame,
		double score
	)
	{
		usedLeft.insert(frameKey(
			QStringLiteral("left"),
			leftId,
			leftFrame
		));
		usedRight.insert(frameKey(
			QStringLiteral("right"),
			rightId,
			rightFrame
		));
		pairs.push_back({
			leftId,
			leftFrame,
			rightId,
			rightFrame,
			score,
			false
		});
	};

	const auto externalTargets = collectExternalTargetMappings(
		effectiveActiveMappingName()
	);

	for(int leftId = 0; leftId < leftItems.size(); ++leftId)
	{
		const PairingItem & leftItem = leftItems.at(leftId);
		if(leftItem.animation)
			continue;
		for(int leftFrame = 0; leftFrame < leftItem.sourceFrameCount; ++leftFrame)
		{
			const QString leftKey = frameKey(
				QStringLiteral("left"),
				leftId,
				leftFrame
			);
			if(usedLeft.contains(leftKey))
				continue;
			const QString targetRef = normalizedMappingReference(
				referenceForItem(leftItem, leftFrame)
			);
			if(!targetRef.isEmpty() && externalTargets.contains(targetRef))
				continue;

			bool paired = false;
			for(const auto & [rightId, score] : leftCandidates.value(leftId))
			{
				if(
					!isSamePairingItem(leftItem, rightItems.at(rightId))
					&& !rightItems.at(rightId).animation
					&& leftFrame < rightItems.at(rightId).sourceFrameCount
					&& !usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						leftFrame
					))
				)
				{
					appendPair(leftId, leftFrame, rightId, leftFrame, score);
					paired = true;
					break;
				}
			}
			if(paired)
				continue;

			for(const auto & [rightId, score] : leftCandidates.value(leftId))
			{
				const PairingItem & rightItem = rightItems.at(rightId);
				if(rightItem.animation || isSamePairingItem(leftItem, rightItem))
					continue;
				for(int rightFrame = 0; rightFrame < rightItem.sourceFrameCount; ++rightFrame)
				{
					if(usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						rightFrame
					)))
						continue;
					appendPair(leftId, leftFrame, rightId, rightFrame, score);
					paired = true;
					break;
				}
				if(paired)
					break;
			}
			if(paired)
				continue;

			for(int rightId = 0; rightId < rightItems.size() && !paired; ++rightId)
			{
				const PairingItem & rightItem = rightItems.at(rightId);
				if(rightItem.animation || isSamePairingItem(leftItem, rightItem))
					continue;
				for(int rightFrame = 0; rightFrame < rightItem.sourceFrameCount; ++rightFrame)
				{
					if(usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						rightFrame
					)))
						continue;
					appendPair(leftId, leftFrame, rightId, rightFrame, 0);
					paired = true;
					break;
				}
			}
			if(!paired)
				return;
		}
	}
}

bool DefPairingEditorServer::ensureItemFrames(
	PairingItem & item,
	QString & error,
	bool includeFullFrames
)
{
	if(
		includeFullFrames
		&& !item.framePngs.isEmpty()
	)
		return true;
	if(
		!includeFullFrames
		&& item.sourceFrameCount > 0
		&& item.thumbnailPngs.size() == item.sourceFrameCount
		&& std::none_of(
			item.thumbnailPngs.cbegin(),
			item.thumbnailPngs.cend(),
			[](const QByteArray & thumbnail)
			{
				return thumbnail.isEmpty();
			}
		)
	)
		return true;

	QVector<QImage> frames;
	QVector<QPair<int, int>> frameReferences;
	std::map<size_t, std::vector<QImage>> groups;
	bool loaded = false;
	const QFileInfo localFile(item.localPath);
	const QString localSuffix = localFile.suffix().toLower();
	const bool archiveSource =
		localFile.isFile()
		&& !item.sourceEntry.isEmpty()
		&& (
			localSuffix == QStringLiteral("lod")
			|| localSuffix == QStringLiteral("pac")
			|| localSuffix == QStringLiteral("zip")
		);
	const QString providerSourcePath = item.resource
		? resourceSourcePath(*item.resource)
		: QString();
	const QString providerPath = item.resource
		? localResourcePath(*item.resource)
		: QString();
	const bool useProvider =
		item.resource
		&& !providerPath.isEmpty()
		&& normalizedMappingPart(providerSourcePath)
			== normalizedMappingPart(item.sourcePath);
	if(useProvider)
	{
		HighResModGenerator::ResourceInfo info;
		loaded = HighResModGenerator::loadResourceFrames(
			*item.resource,
			groups,
			info
		);
		if(loaded)
		{
			loaded = framesFromGroups(
				groups,
				frames,
				frameReferences,
				error
			);
		}
		if(loaded)
		{
			item.localPath = providerPath;
			item.sourceSize = item.sourceSize.isValid()
				? item.sourceSize
				: info.dimensions;
			item.sourceFrameCount = frames.size();
			item.animation = info.animation;
		}
	}
	else if(archiveSource)
	{
		HighResModGenerator::ResourceInfo info;
		loaded = HighResModGenerator::loadResourceFramesFromFile(
			item.localPath,
			ResourcePath(item.sourceEntry.toStdString()),
			groups,
			info
		);
		if(loaded)
		{
			loaded = framesFromGroups(
				groups,
				frames,
				frameReferences,
				error
			);
		}
		if(loaded)
		{
			item.sourceSize = item.sourceSize.isValid()
				? item.sourceSize
				: info.dimensions;
			item.sourceFrameCount = frames.size();
			item.animation = info.animation;
		}
	}
	else if(localFile.isFile())
	{
		loaded = loadLocalFrames(
			item.localPath,
			frames,
			frameReferences,
			error
		);
		if(loaded)
			item.sourceFrameCount = frames.size();
	}
	else if(item.resource)
	{
		HighResModGenerator::ResourceInfo info;
		loaded = HighResModGenerator::loadResourcePreview(
			*item.resource,
			frames,
			info
		);
		if(loaded)
		{
			item.sourceSize = info.dimensions;
			item.sourceFrameCount = info.frameCount > 0
				? info.frameCount
				: frames.size();
			item.animation = info.animation;
			if(info.animation)
			{
				std::vector<HighResModGenerator::ResourceFrameReference> references;
				if(HighResModGenerator::resourceFrameReferences(
					*item.resource,
					references
				))
				{
					for(const auto & reference : references)
					{
						frameReferences.push_back({
							static_cast<int>(reference.groupIndex),
							static_cast<int>(reference.frameIndex)
						});
					}
				}
			}
		}
	}
	else
	{
		error = QStringLiteral("The selected item has no readable source.");
	}

	if(!loaded || frames.isEmpty())
		return false;
	if(frameReferences.size() != frames.size())
	{
		frameReferences.clear();
		for(int frame = 0; frame < frames.size(); ++frame)
			frameReferences.push_back({0, frame});
	}
	item.frameReferences = std::move(frameReferences);
	item.frameHashes.clear();
	item.frameHashes.reserve(frames.size());
	for(const QImage & frame : frames)
		item.frameHashes.push_back(imageContentHash(frame));
	if(includeFullFrames)
	{
		item.framePngs.clear();
		item.framePngs.reserve(frames.size());
		for(const QImage & frame : frames)
			item.framePngs.push_back(encodePng(frame));
	}
	else
	{
		item.thumbnailPngs.clear();
		item.thumbnailPngs.reserve(frames.size());
		for(const QImage & frame : frames)
			item.thumbnailPngs.push_back(encodeThumbnail(frame));
	}
	return true;
}

const DefPairingEditorServer::PairingItem * DefPairingEditorServer::itemForSide(
	const QString & side,
	int id
) const
{
	const QVector<PairingItem> & items =
		side == QStringLiteral("left") ? leftItems : rightItems;
	if(id < 0 || id >= items.size())
		return nullptr;
	return &items.at(id);
}

DefPairingEditorServer::PairingItem *
DefPairingEditorServer::mutableItemForSide(const QString & side, int id)
{
	QVector<PairingItem> & items =
		side == QStringLiteral("left") ? leftItems : rightItems;
	if(id < 0 || id >= items.size())
		return nullptr;
	return &items[id];
}

bool DefPairingEditorServer::isSamePairingItem(
	const PairingItem & left,
	const PairingItem & right
)
{
	if(
		!left.sourcePath.isEmpty()
		&& !left.sourceEntry.isEmpty()
		&& !right.sourcePath.isEmpty()
		&& !right.sourceEntry.isEmpty()
	)
	{
		return imageResourceBase(left.sourcePath, left.sourceEntry).compare(
			imageResourceBase(right.sourcePath, right.sourceEntry),
			Qt::CaseInsensitive
		) == 0;
	}
	if(left.resource && right.resource)
		return *left.resource == *right.resource;
	if(!left.localPath.isEmpty() && !right.localPath.isEmpty())
	{
		return QDir::cleanPath(left.localPath).compare(
			QDir::cleanPath(right.localPath),
			Qt::CaseInsensitive
		) == 0;
	}
	return !left.fileName.isEmpty()
		&& left.fileName.compare(right.fileName, Qt::CaseInsensitive) == 0;
}

int DefPairingEditorServer::frameIndexForReference(
	const PairingItem & item,
	int group,
	int frame
) const
{
	const auto found = std::find_if(
		item.frameReferences.begin(),
		item.frameReferences.end(),
		[group, frame](const QPair<int, int> & reference)
		{
			return reference.first == group && reference.second == frame;
		}
	);
	if(found != item.frameReferences.end())
		return static_cast<int>(found - item.frameReferences.begin());
	if(group == 0 && frame >= 0 && frame < item.sourceFrameCount)
		return frame;
	return -1;
}
