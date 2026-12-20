/*
 * HighResGenerationWebApi.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../schemes/HighResSchemeManager.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../core/web/HighResWebTypes.h"

#include "../../../client/filters/xBRZ/xbrz.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QMetaObject>
#include <QPainter>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <thread>

using namespace HighResUi;

namespace
{
QByteArray encodeFastPng(const QImage & image)
{
	if(image.isNull())
		return {};
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	QImageWriter writer(&buffer, "png");
	writer.setCompression(1);
	if(!writer.write(image))
		return {};
	return data;
}

QByteArray readFileBytes(const QString & path)
{
	if(path.isEmpty())
		return {};
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

QString pngBytesDataUrl(const QByteArray & pngBytes)
{
	if(pngBytes.isEmpty())
		return {};
	return QStringLiteral("data:image/png;base64,")
		+ QString::fromLatin1(pngBytes.toBase64());
}

QString imageDataUrl(const QImage & image)
{
	return pngBytesDataUrl(encodeFastPng(image));
}

QSize readImageSizeFromPath(const QString & path)
{
	if(path.isEmpty())
		return {};
	QImageReader reader(path);
	reader.setDecideFormatFromContent(true);
	return reader.size();
}

QString buildPreviewVersion(
	int generatedFactor,
	const QStringList & generatedPaths,
	qsizetype sourceBytes
)
{
	QString version = QStringLiteral("%1:%2:%3")
		.arg(generatedFactor)
		.arg(generatedPaths.size())
		.arg(sourceBytes);
	const auto appendPathStamp = [&version](const QString & path)
	{
		if(path.isEmpty())
			return;
		const QFileInfo info(path);
		if(!info.exists())
			return;
		version += QStringLiteral(":%1:%2")
			.arg(info.size())
			.arg(info.lastModified().toMSecsSinceEpoch());
	};
	QString firstPath;
	QString lastPath;
	for(const QString & path : generatedPaths)
	{
		if(path.isEmpty())
			continue;
		if(firstPath.isEmpty())
			firstPath = path;
		lastPath = path;
	}
	appendPathStamp(firstPath);
	if(lastPath != firstPath)
		appendPathStamp(lastPath);
	return version;
}

QVariantList treePath(const QJsonObject & payload)
{
	QVariantList result;
	for(const QJsonValue & value : payload.value("path").toArray())
		result.push_back(value.toInt());
	return result;
}

bool samePathPrefix(
	const QVariantList & left,
	const QVariantList & right
)
{
	if(left.size() != right.size())
		return false;
	for(int index = 0; index + 1 < left.size(); ++index)
	{
		if(left[index].toInt() != right[index].toInt())
			return false;
	}
	return true;
}

QString relativeSourcePath(const boost::filesystem::path & value)
{
	const QString absolute = QDir::fromNativeSeparators(pathToQString(value));
	if(!QDir::isAbsolutePath(absolute))
		return QDir::cleanPath(absolute);

	const auto relativeTo = [&absolute](const boost::filesystem::path & basePath)
	{
		const QString base = QDir::fromNativeSeparators(pathToQString(basePath));
		const QString relative = QDir::fromNativeSeparators(
			QDir(base).relativeFilePath(absolute)
		);
		if(
			!QDir::isAbsolutePath(relative)
			&& !relative.startsWith(QStringLiteral("../"))
			&& relative != QStringLiteral("..")
		)
		{
			return QDir::cleanPath(relative);
		}
		return QString();
	};

	QString relative = relativeTo(VCMIDirs::get().userDataPath());
	if(!relative.isEmpty())
		return relative;
	for(const boost::filesystem::path & dataPath : VCMIDirs::get().dataPaths())
	{
		relative = relativeTo(dataPath);
		if(!relative.isEmpty())
			return relative;
	}
	return QDir::cleanPath(absolute);
}

std::pair<QString, QString> builtinSourceLocation(
	const ResourcePath & resource
)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return {};

	const std::vector<const ISimpleResourceLoader *> providers =
		loader->getResourcesWithName(resource);
	const ISimpleResourceLoader * provider =
		providers.empty() ? loader : providers.back();
	if(const auto * archive = dynamic_cast<const CArchiveLoader *>(provider))
	{
		const auto & entries = archive->getEntries();
		const auto entry = entries.find(resource);
		return {
			relativeSourcePath(archive->getArchivePath()),
			entry == entries.end()
				? QString::fromStdString(resource.getOriginalName())
				: QString::fromStdString(entry->second.name),
		};
	}
	if(const auto file = provider->getResourceName(resource))
		return {relativeSourcePath(*file), QStringLiteral("-")};

	try
	{
		return {
			QString::fromStdString(provider->getFullFileURI(resource)),
			QString::fromStdString(resource.getName()),
		};
	}
	catch(const std::exception &)
	{
		return {};
	}
}

QString sourcePathForResource(
	const std::map<
		ResourcePath,
		std::vector<HighResGeneration::ResourceSourceLocation>
	> & sources,
	const ResourcePath & resource,
	bool allowBuiltinFallback,
	QString * entry = nullptr
)
{
	const auto found = sources.find(resource);
	if(found == sources.end() || found->second.empty())
	{
		if(allowBuiltinFallback)
		{
			const auto [path, builtinEntry] = builtinSourceLocation(resource);
			if(entry)
				*entry = builtinEntry;
			return path;
		}
		if(entry)
			entry->clear();
		return {};
	}
	if(entry)
		*entry = found->second.back().entry;
	return found->second.back().path;
}

bool parseNonNegativeSeedJsonValue(const QJsonValue & value, int & seedOut)
{
	if(!value.isDouble())
		return false;
	const double raw = value.toDouble(-1.0);
	if(
		!std::isfinite(raw)
		|| raw < 0.0
		|| raw > static_cast<double>(std::numeric_limits<int>::max())
		|| std::floor(raw) != raw
	)
	{
		return false;
	}
	seedOut = static_cast<int>(raw);
	return true;
}

QJsonObject serializeResourceSeedConfig(
	const HighResGeneration::ResourceSeedConfig * config
)
{
	QJsonObject frameSeedsObject;
	if(config != nullptr)
	{
		for(const auto & [frameNumber, frameSeed] : config->frameSeeds)
		{
			if(frameNumber >= 1 && frameSeed >= 0)
				frameSeedsObject.insert(QString::number(frameNumber), frameSeed);
		}
	}
	return {
		{
			"seed",
			config != nullptr && config->seed.has_value()
				? QJsonValue(*config->seed)
				: QJsonValue(QJsonValue::Null)
		},
		{"frameSeeds", frameSeedsObject},
	};
}

constexpr int defaultRefineSeedValue = 42;
constexpr int defaultRefineStepsValue = 4;
constexpr double defaultRefineCfgValue = 1.0;
constexpr int defaultRefineResolutionValue = 640;
constexpr bool defaultRefineTiledValue = false;
constexpr int defaultRefineTileOverlapValue = 256;
constexpr int defaultRefineContextPaddingValue = 160;
constexpr int defaultRefineFeatherValue = 16;

QJsonObject serializeSingleRefineConfig(
	const HighResGeneration::ResourceRefineConfig & refine
)
{
	QJsonArray contoursArray;
	for(const HighResGeneration::RefineContour & contour : refine.contours)
	{
		if(contour.points.size() < 3)
			continue;
		QJsonArray pointsArray;
		for(const HighResGeneration::RefineContourPoint & point : contour.points)
			pointsArray.append(QJsonArray{point.x, point.y});
		contoursArray.append(QJsonObject{
			{"include", contour.include},
			{"points", pointsArray},
		});
	}
	QJsonObject obj{
		{"prompt", refine.prompt},
		{"seed", refine.seed.value_or(defaultRefineSeedValue)},
		{"model", refine.model.isEmpty() ? QStringLiteral("flux2-klein-4b") : refine.model},
		{"steps", refine.steps.value_or(defaultRefineStepsValue)},
		{"cfg", refine.cfg.value_or(defaultRefineCfgValue)},
		{"resolution", refine.resolution.value_or(defaultRefineResolutionValue)},
		{"tiled", refine.tiled.value_or(defaultRefineTiledValue)},
		{"tileOverlap", refine.tileOverlap.value_or(defaultRefineTileOverlapValue)},
		{"contextPadding", refine.contextPadding.value_or(defaultRefineContextPaddingValue)},
		{"feather", refine.feather.value_or(defaultRefineFeatherValue)},
		{"contours", contoursArray},
	};
	return obj;
}

QJsonObject serializeResourceRefineConfig(
	const HighResGeneration::ResourcePostRefineConfig * config
)
{
	QJsonObject frameRefinesObject;
	if(config != nullptr)
	{
		for(const auto & [frameNumber, frameRefine] : config->frameRefines)
		{
			if(frameNumber >= 1 && !frameRefine.empty())
			{
				frameRefinesObject.insert(
					QString::number(frameNumber),
					serializeSingleRefineConfig(frameRefine)
				);
			}
		}
	}
	return {
		{
			"refine",
			config != nullptr && config->refine.has_value() && !config->refine->empty()
				? QJsonValue(serializeSingleRefineConfig(*config->refine))
				: QJsonValue(QJsonValue::Null)
		},
		{"frameRefines", frameRefinesObject},
	};
}
}

std::optional<ResourcePath> HighResModDialog::guiResourceById(
	const QString & id
) const
{
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(resourceWebId(resource) == id)
				return resource;
		}
	}
	return std::nullopt;
}

std::vector<ResourcePath> HighResModDialog::guiResourcesByIds(
	const QJsonArray & ids
) const
{
	std::vector<ResourcePath> resources;
	QHash<QString, ResourcePath> lookup;
	for(const auto & [category, categoryResources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : categoryResources)
			lookup.insert(resourceWebId(resource), resource);
	}
	QSet<QString> seen;
	for(const QJsonValue & value : ids)
	{
		const QString id = value.toString();
		if(id.isEmpty() || seen.contains(id))
			continue;
		const auto resource = lookup.constFind(id);
		if(resource != lookup.constEnd())
		{
			seen.insert(id);
			resources.push_back(resource.value());
		}
	}
	return resources;
}

QJsonArray HighResModDialog::guiSelectedResourceIds() const
{
	QJsonArray result;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(
				resourceModel->selectedResourceKeys.contains(
					resourceCacheKey(resource)
				)
			)
			{
				result.append(resourceWebId(resource));
			}
		}
	}
	return result;
}

QJsonObject HighResModDialog::guiResourceMetadata(
	const QJsonObject & payload,
	int & status
)
{
	const QJsonArray ids = payload.value("ids").toArray();
	if(ids.size() > 256)
	{
		status = 400;
		return {
			{"ok", false},
			{"error", tr("Too many resource metadata requests.")},
		};
	}

	QJsonArray result;
	for(const ResourcePath & resource : guiResourcesByIds(ids))
	{
		const QString key = resourceCacheKey(resource);
		auto info = resourceModel->resourceInfoCache.value(key);
		if(!resourceModel->resourceInfoCache.contains(key))
		{
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(resource, inspected))
			{
				info = inspected;
				resourceModel->resourceInfoCache.insert(key, info);
			}
		}

		const bool available = info.dimensions.isValid();
		result.append(QJsonObject{
			{"id", resourceWebId(resource)},
			{"available", available},
			{"width", available ? info.dimensions.width() : 0},
			{"height", available ? info.dimensions.height() : 0},
			{"frameCount", available ? std::max(1, info.frameCount) : 0},
		});
	}

	status = 200;
	return {
		{"ok", true},
		{"resources", result},
	};
}

QJsonObject HighResModDialog::guiResourceDetail(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}

	const QString id = resourceWebId(*resource);
	const QString key = resourceCacheKey(*resource);
	HighResModGenerator::ResourceInfo info =
		resourceModel->resourceInfoCache.value(key);
	if(guiPreviewResourceId != id)
	{
		guiPreviewResourceId = id;
		guiPreviewFrames.clear();
		guiPreviewFrameReferences.clear();
		guiPreviewSourceData.clear();
		guiPreviewGeneratedPaths.clear();
		guiPreviewGeneratedFactor = 1;
		QImage firstFrame;
		HighResModGenerator::ResourceInfo snapshotInfo;
		if(HighResModGenerator::loadResourcePreviewSnapshot(
			   *resource,
			   guiPreviewSourceData,
			   snapshotInfo,
			   guiPreviewFrameReferences,
			   firstFrame
		   ))
		{
			info = snapshotInfo;
			const int frameCount = std::max<int>(
				1,
				info.animation
					? static_cast<int>(guiPreviewFrameReferences.size())
					: 1
			);
			info.frameCount = frameCount;
			guiPreviewFrames.resize(frameCount);
			guiPreviewFrames[0] = std::move(firstFrame);
		}
		else
		{
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(*resource, inspected))
				info = inspected;
			info.frameCount = std::max(1, info.frameCount);
			guiPreviewFrames.resize(info.frameCount);
		}
	}
	else if(
		guiPreviewFrames.isEmpty()
		|| guiPreviewSourceData.isEmpty()
	)
	{
		HighResModGenerator::ResourceInfo inspected;
		if(HighResModGenerator::inspectResource(*resource, inspected))
			info = inspected;
		info.frameCount = std::max(1, info.frameCount);
		guiPreviewFrames.resize(info.frameCount);
	}
	resourceModel->resourceInfoCache.insert(key, info);

	const quint8 generatedMask = generatedScaleMaskForResource(*resource);
	std::vector<int> generatedScales;
	QJsonArray generatedScaleArray;
	for(const int scale : HighResModGenerator::supportedScales)
	{
		if(generatedMask & (1u << scale))
		{
			generatedScales.push_back(scale);
			generatedScaleArray.append(scale);
		}
	}
	const auto generated = HighResModGenerator::generatedResourceInfo(
		*resource,
		resourceModel->algorithmForResource(*resource),
		generatedScales,
		true,
		generatedModPathForSelection(
			resourceModel->algorithmForResource(*resource)
		)
	);
	guiPreviewGeneratedPaths = generatedPreviewPaths(
		*resource,
		generated,
		&guiPreviewFrameReferences
	);
	QSize firstGeneratedSize;
	for(const QString & path : guiPreviewGeneratedPaths)
	{
		if(path.isEmpty())
			continue;
		const QSize generatedSize = readImageSizeFromPath(path);
		if(generatedSize.isValid())
			firstGeneratedSize = generatedSize;
		if(
			generatedSize.width() > 0
			&& info.dimensions.width() > 0
		)
		{
			guiPreviewGeneratedFactor = std::max(
				2,
				qRound(
					static_cast<double>(generatedSize.width())
					/ info.dimensions.width()
				)
			);
		}
		break;
	}

	const QString previewVersion = publishCurrentGuiPreviewSnapshot(
		*resource,
		info.dimensions,
		firstGeneratedSize
	);

	QString sourceEntry;
	const QString sourcePath = sourcePathForResource(
		resourceModel->resourceSources,
		*resource,
		isDataSourceSelected(),
		&sourceEntry
	);
	const int frameCount = std::max<int>(
		1,
		info.frameCount > 0
			? info.frameCount
			: static_cast<int>(guiPreviewFrames.size())
	);
	QImage firstFrame;
	for(const QImage & frame : guiPreviewFrames)
	{
		if(!frame.isNull())
		{
			firstFrame = frame;
			break;
		}
	}

	const auto * seedConfig = resourceModel->seedConfigForResource(*resource);
	const QJsonObject seedState = serializeResourceSeedConfig(seedConfig);
	const auto * refineConfig = resourceModel->refineConfigForResource(*resource);
	const QJsonObject refineState = serializeResourceRefineConfig(refineConfig);

	status = 200;
	return {
		{"ok", true},
		{"id", id},
		{"name", QFileInfo(QString::fromStdString(
			resource->getOriginalName()
		)).fileName()},
		{"path", QString::fromStdString(resource->getOriginalName())},
		{"width", info.dimensions.width()},
		{"height", info.dimensions.height()},
		{"frameCount", frameCount},
		{"size", static_cast<double>(info.byteSize)},
		{"isDef", resource->getType() == EResType::ANIMATION},
		{"animation", resourceModel->animationForResource(*resource)},
		{"defaultSeed", HighResGeneration::defaultSeedVr2Seed},
		{"seed", seedState.value("seed")},
		{"frameSeeds", seedState.value("frameSeeds")},
		{"defaultRefineSeed", defaultRefineSeedValue},
		{"refine", refineState.value("refine")},
		{"frameRefines", refineState.value("frameRefines")},
		{"sourcePath", sourcePath},
		{"sourceEntry", sourceEntry},
		{"reference", resourceModel->resourceReferences.value(key)},
		{"generated", generated.generated},
		{"generatedScales", generatedScaleArray},
		{"generatedFactor", guiPreviewGeneratedFactor},
		{"generatedWidth", firstGeneratedSize.isValid() ? firstGeneratedSize.width() : 0},
		{"generatedHeight", firstGeneratedSize.isValid() ? firstGeneratedSize.height() : 0},
		{"previewVersion", previewVersion},
		{"selected", resourceModel->selectedResourceKeys.contains(key)},
		{"excluded", resourceModel->generationExcludedResourceKeys.contains(key)},
		{"unavailable", resourceModel->unavailableResourceKeys.contains(key)},
		{"preview", imageDataUrl(firstFrame)},
	};
}

struct HighResModDialog::GuiPreviewSnapshot
{
	static constexpr qint64 maxCachedBytes = 64ll * 1024 * 1024;
	static constexpr int maxDecodedFrames = 32;

	QString key;
	QString resourceId;
	QString version;
	bool isAnimation = false;
	int frameCount = 1;
	QSize originalSize;
	QSize generatedSize;
	int generatedFactor = 1;
	QByteArray sourceData;
	std::vector<HighResModGenerator::ResourceFrameReference> frameReferences;
	QImage firstFrame;
	QStringList generatedPaths;

	mutable std::mutex cacheMutex;
	mutable QHash<int, QImage> decodedFrames;
	mutable QHash<int, QByteArray> originalPngs;
	mutable QHash<quint64, QByteArray> scaledPngs;
	mutable qint64 cachedBytes = 0;

	int normalizeFrame(int requestedFrame) const
	{
		const int count = std::max(1, frameCount);
		return ((requestedFrame % count) + count) % count;
	}

	QString generatedPathForFrame(int requestedFrame) const
	{
		if(generatedPaths.isEmpty())
			return {};
		const int frameIndex = normalizeFrame(requestedFrame);
		const int generatedIndex =
			((frameIndex % generatedPaths.size()) + generatedPaths.size())
			% generatedPaths.size();
		return generatedPaths.at(generatedIndex);
	}

	QImage decodeOriginalFrame(int requestedFrame) const
	{
		const int frameIndex = normalizeFrame(requestedFrame);
		if(frameIndex == 0 && !firstFrame.isNull())
			return firstFrame;
		{
			const std::lock_guard lock(cacheMutex);
			const auto cached = decodedFrames.constFind(frameIndex);
			if(cached != decodedFrames.constEnd() && !cached->isNull())
				return *cached;
		}

		QImage loadedFrame;
		if(
			isAnimation
			&& frameIndex < static_cast<int>(frameReferences.size())
			&& !sourceData.isEmpty()
		)
		{
			const auto & reference = frameReferences.at(frameIndex);
			if(HighResModGenerator::decodeResourceFrame(
				   sourceData,
				   reference,
				   loadedFrame
			   ))
			{
				if(
					!firstFrame.isNull()
					&& firstFrame.size() != loadedFrame.size()
				)
				{
					loadedFrame = loadedFrame.scaled(
						firstFrame.size(),
						Qt::IgnoreAspectRatio,
						Qt::SmoothTransformation
					);
				}
			}
		}
		if(loadedFrame.isNull())
			return firstFrame;

		{
			const std::lock_guard lock(cacheMutex);
			if(
				decodedFrames.size() < maxDecodedFrames
				&& !decodedFrames.contains(frameIndex)
			)
			{
				decodedFrames.insert(frameIndex, loadedFrame);
			}
		}
		return loadedFrame;
	}

	QByteArray encodedOriginalPng(int requestedFrame) const
	{
		const int frameIndex = normalizeFrame(requestedFrame);
		{
			const std::lock_guard lock(cacheMutex);
			const auto cached = originalPngs.constFind(frameIndex);
			if(cached != originalPngs.constEnd())
				return *cached;
		}

		const QImage frame = decodeOriginalFrame(frameIndex);
		if(frame.isNull())
			return {};
		const QByteArray png = encodeFastPng(frame);
		if(png.isEmpty())
			return {};

		{
			const std::lock_guard lock(cacheMutex);
			if(
				!originalPngs.contains(frameIndex)
				&& cachedBytes + png.size() <= maxCachedBytes
			)
			{
				originalPngs.insert(frameIndex, png);
				cachedBytes += png.size();
			}
		}
		return png;
	}

	QByteArray encodedScaledPng(int requestedFrame, int requestedFactor) const
	{
		const int frameIndex = normalizeFrame(requestedFrame);
		const int factor = std::clamp(
			requestedFactor > 0 ? requestedFactor : std::max(2, generatedFactor),
			2,
			xbrz::SCALE_FACTOR_MAX
		);
		const quint64 cacheKey =
			(static_cast<quint64>(frameIndex) << 8)
			| static_cast<quint64>(factor);
		{
			const std::lock_guard lock(cacheMutex);
			const auto cached = scaledPngs.constFind(cacheKey);
			if(cached != scaledPngs.constEnd())
				return *cached;
		}

		const QImage original = decodeOriginalFrame(frameIndex);
		if(original.isNull())
			return {};
		QImage scaled = scaleWithXbrz(original, factor);
		if(scaled.isNull())
			return {};
		if(generatedSize.isValid() && scaled.size() != generatedSize)
		{
			scaled = scaled.scaled(
				generatedSize,
				Qt::KeepAspectRatio,
				Qt::SmoothTransformation
			);
		}
		const QByteArray png = encodeFastPng(scaled);
		if(png.isEmpty())
			return {};

		{
			const std::lock_guard lock(cacheMutex);
			if(
				!scaledPngs.contains(cacheKey)
				&& cachedBytes + png.size() <= maxCachedBytes
			)
			{
				scaledPngs.insert(cacheKey, png);
				cachedBytes += png.size();
			}
		}
		return png;
	}

	QByteArray readGeneratedPng(int requestedFrame) const
	{
		return readFileBytes(generatedPathForFrame(requestedFrame));
	}

	QJsonObject renderLegacyFramePayload(
		const QString & mode,
		int requestedFrame,
		int & status
	) const
	{
		const int frameIndex = normalizeFrame(requestedFrame);
		const QImage original = decodeOriginalFrame(frameIndex);
		if(original.isNull())
		{
			status = 422;
			return {
				{"ok", false},
				{"error", QStringLiteral("Preview is unavailable.")},
			};
		}

		const bool generatedAvailable = !generatedPaths.isEmpty();
		const QString aiPath = generatedPathForFrame(frameIndex);
		const int scaleFactor = std::max(2, generatedFactor);

		if(mode == QStringLiteral("original"))
		{
			status = 200;
			return {
				{"ok", true},
				{"id", resourceId},
				{"mode", mode},
				{"frame", frameIndex},
				{"frameCount", frameCount},
				{"width", original.width()},
				{"height", original.height()},
				{"generatedFactor", generatedFactor},
				{"generatedAvailable", generatedAvailable},
				{"image", pngBytesDataUrl(encodedOriginalPng(frameIndex))},
			};
		}

		if(mode == QStringLiteral("scaled"))
		{
			const QByteArray scaledPng = encodedScaledPng(frameIndex, scaleFactor);
			const QSize scaledSize = generatedSize.isValid()
				? generatedSize
				: QSize(
					original.width() * scaleFactor,
					original.height() * scaleFactor
				);
			status = 200;
			return {
				{"ok", true},
				{"id", resourceId},
				{"mode", mode},
				{"frame", frameIndex},
				{"frameCount", frameCount},
				{"width", scaledSize.width()},
				{"height", scaledSize.height()},
				{"generatedFactor", generatedFactor},
				{"generatedAvailable", generatedAvailable},
				{"image", pngBytesDataUrl(scaledPng)},
			};
		}

		if(mode == QStringLiteral("ai") && !aiPath.isEmpty())
		{
			const QByteArray aiBytes = readFileBytes(aiPath);
			if(!aiBytes.isEmpty())
			{
				const QSize aiSize = readImageSizeFromPath(aiPath);
				status = 200;
				return {
					{"ok", true},
					{"id", resourceId},
					{"mode", mode},
					{"frame", frameIndex},
					{"frameCount", frameCount},
					{"width", aiSize.isValid() ? aiSize.width() : original.width()},
					{"height", aiSize.isValid() ? aiSize.height() : original.height()},
					{"generatedFactor", generatedFactor},
					{"generatedAvailable", generatedAvailable},
					{"image", pngBytesDataUrl(aiBytes)},
				};
			}
		}

		if(mode == QStringLiteral("split") && !aiPath.isEmpty())
		{
			const QByteArray aiBytes = readFileBytes(aiPath);
			if(!aiBytes.isEmpty())
			{
				const QSize aiSize = readImageSizeFromPath(aiPath);
				QImage scaled = scaleWithXbrz(original, scaleFactor);
				if(aiSize.isValid() && !scaled.isNull() && scaled.size() != aiSize)
				{
					scaled = scaled.scaled(
						aiSize,
						Qt::IgnoreAspectRatio,
						Qt::FastTransformation
					);
				}
				const QString rightUrl = pngBytesDataUrl(aiBytes);
				status = 200;
				return {
					{"ok", true},
					{"id", resourceId},
					{"mode", mode},
					{"frame", frameIndex},
					{"frameCount", frameCount},
					{"width", aiSize.isValid() ? aiSize.width() : scaled.width()},
					{"height", aiSize.isValid() ? aiSize.height() : scaled.height()},
					{"generatedFactor", generatedFactor},
					{"generatedAvailable", generatedAvailable},
					{"image", rightUrl},
					{"left", imageDataUrl(scaled)},
					{"right", rightUrl},
				};
			}
		}

		if(mode == QStringLiteral("side-by-side") && !aiPath.isEmpty())
		{
			const QImage ai(aiPath);
			if(!ai.isNull())
			{
				QImage scaled = scaleWithXbrz(original, scaleFactor);
				const QImage left =
					(!scaled.isNull() && scaled.size() == ai.size())
						? scaled
						: scaled.scaled(
							ai.size(),
							Qt::KeepAspectRatio,
							Qt::SmoothTransformation
						);
				QImage composite(
					ai.width() * 2 + 2,
					ai.height(),
					QImage::Format_ARGB32_Premultiplied
				);
				composite.fill(Qt::transparent);
				QPainter painter(&composite);
				painter.drawImage(
					0,
					(ai.height() - left.height()) / 2,
					left
				);
				painter.fillRect(
					ai.width(),
					0,
					2,
					ai.height(),
					QColor(110, 120, 130)
				);
				painter.drawImage(ai.width() + 2, 0, ai);
				painter.end();
				status = 200;
				return {
					{"ok", true},
					{"id", resourceId},
					{"mode", mode},
					{"frame", frameIndex},
					{"frameCount", frameCount},
					{"width", composite.width()},
					{"height", composite.height()},
					{"generatedFactor", generatedFactor},
					{"generatedAvailable", generatedAvailable},
					{"image", imageDataUrl(composite)},
				};
			}
		}

		status = 200;
		return {
			{"ok", true},
			{"id", resourceId},
			{"mode", mode},
			{"frame", frameIndex},
			{"frameCount", frameCount},
			{"width", original.width()},
			{"height", original.height()},
			{"generatedFactor", generatedFactor},
			{"generatedAvailable", generatedAvailable},
			{"image", pngBytesDataUrl(encodedOriginalPng(frameIndex))},
		};
	}
};

std::shared_ptr<HighResModDialog::GuiPreviewSnapshot>
HighResModDialog::lookupGuiPreviewSnapshot(const QString & cacheKey) const
{
	const std::lock_guard lock(guiPreviewSnapshotMutex);
	for(const auto & entry : guiPreviewSnapshots)
	{
		if(entry && entry->key == cacheKey)
			return entry;
	}
	return {};
}

QString HighResModDialog::publishCurrentGuiPreviewSnapshot(
	const ResourcePath & resource,
	const QSize & originalSize,
	const QSize & generatedSize
)
{
	const QString id = resourceWebId(resource);
	const QString cacheKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	) + QLatin1Char('|') + id;
	const QString version = buildPreviewVersion(
		guiPreviewGeneratedFactor,
		guiPreviewGeneratedPaths,
		guiPreviewSourceData.size()
	);

	QImage firstFrame;
	for(const QImage & frame : guiPreviewFrames)
	{
		if(!frame.isNull())
		{
			firstFrame = frame;
			break;
		}
	}

	const std::lock_guard lock(guiPreviewSnapshotMutex);
	for(auto it = guiPreviewSnapshots.begin(); it != guiPreviewSnapshots.end(); ++it)
	{
		if(
			*it
			&& (*it)->key == cacheKey
			&& (*it)->version == version
			&& (*it)->generatedPaths == guiPreviewGeneratedPaths
			&& (*it)->frameCount == std::max<int>(1, static_cast<int>(guiPreviewFrames.size()))
		)
		{
			auto existing = *it;
			guiPreviewSnapshots.erase(it);
			guiPreviewSnapshots.push_back(std::move(existing));
			return version;
		}
	}

	auto snapshot = std::make_shared<GuiPreviewSnapshot>();
	snapshot->key = cacheKey;
	snapshot->resourceId = id;
	snapshot->version = version;
	snapshot->isAnimation = resource.getType() == EResType::ANIMATION;
	snapshot->frameCount = std::max<int>(
		1,
		static_cast<int>(guiPreviewFrames.size())
	);
	snapshot->originalSize = originalSize;
	snapshot->generatedSize = generatedSize;
	snapshot->generatedFactor = guiPreviewGeneratedFactor;
	snapshot->sourceData = guiPreviewSourceData;
	snapshot->frameReferences = guiPreviewFrameReferences;
	snapshot->firstFrame = firstFrame;
	snapshot->generatedPaths = guiPreviewGeneratedPaths;

	guiPreviewSnapshots.erase(
		std::remove_if(
			guiPreviewSnapshots.begin(),
			guiPreviewSnapshots.end(),
			[&cacheKey](const std::shared_ptr<GuiPreviewSnapshot> & entry)
			{
				return !entry || entry->key == cacheKey;
			}
		),
		guiPreviewSnapshots.end()
	);
	guiPreviewSnapshots.push_back(std::move(snapshot));
	while(guiPreviewSnapshots.size() > 8)
		guiPreviewSnapshots.erase(guiPreviewSnapshots.begin());
	return version;
}

void HighResModDialog::invalidateGuiPreviewSnapshots()
{
	const std::lock_guard lock(guiPreviewSnapshotMutex);
	guiPreviewSnapshots.clear();
}

std::shared_ptr<HighResModDialog::GuiPreviewSnapshot>
HighResModDialog::ensureGuiPreviewSnapshot(
	const QString & mod,
	const QString & config,
	const QString & id,
	int & status,
	QString & error
)
{
	const QString trimmedConfig = config.trimmed();
	if(!trimmedConfig.isEmpty())
	{
		const QString fastKey =
			webSourceContextKey(mod, trimmedConfig) + QLatin1Char('|') + id;
		if(auto cached = lookupGuiPreviewSnapshot(fastKey))
		{
			status = 200;
			return cached;
		}
	}

	std::shared_ptr<GuiPreviewSnapshot> snapshot;
	int detailStatus = 200;
	QString detailError;
	const auto loadOnMainThread = [&]()
	{
		const QJsonObject detail = guiRequest(
			QStringLiteral("detail"),
			{
				{"mod", mod},
				{"config", config},
				{"id", id},
			},
			detailStatus
		);
		if(detailStatus != 200)
		{
			detailError = detail.value("error").toString();
			return;
		}
		const QString resolvedKey = webSourceContextKey(
			mod.isEmpty() ? selectedSourceModId() : mod,
			trimmedConfig.isEmpty() ? selectedConfigName() : trimmedConfig
		) + QLatin1Char('|') + id;
		snapshot = lookupGuiPreviewSnapshot(resolvedKey);
		if(!snapshot)
		{
			detailStatus = 422;
			detailError = tr("Preview is unavailable.");
		}
	};

	if(QThread::currentThread() == thread())
	{
		loadOnMainThread();
	}
	else if(!QMetaObject::invokeMethod(
				this,
				loadOnMainThread,
				Qt::BlockingQueuedConnection
			))
	{
		status = 503;
		error = QStringLiteral("Server is stopping.");
		return {};
	}

	status = detailStatus;
	error = detailError;
	return snapshot;
}

void HighResModDialog::guiBinaryRequest(
	const QString & action,
	const QJsonObject & payload,
	HighResWebResponse & response
)
{
	if(action != QStringLiteral("preview-image"))
	{
		setHighResWebJson(
			response,
			404,
			{{"ok", false}, {"error", QStringLiteral("Unknown binary route.")}}
		);
		return;
	}

	const QString variant = payload.value("variant").toString();
	if(
		variant != QStringLiteral("original")
		&& variant != QStringLiteral("scaled")
		&& variant != QStringLiteral("ai")
	)
	{
		setHighResWebJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid preview image variant.")}}
		);
		return;
	}

	int status = 200;
	QString error;
	const auto snapshot = ensureGuiPreviewSnapshot(
		payload.value("mod").toString(),
		payload.value("config").toString(),
		payload.value("id").toString(),
		status,
		error
	);
	if(!snapshot)
	{
		setHighResWebJson(
			response,
			status == 200 ? 404 : status,
			{
				{"ok", false},
				{
					"error",
					error.isEmpty()
						? QStringLiteral("Preview is unavailable.")
						: error
				},
			}
		);
		return;
	}

	const int frame = payload.value("frame").toInt(0);
	QByteArray pngBytes;
	if(variant == QStringLiteral("ai"))
	{
		pngBytes = snapshot->readGeneratedPng(frame);
		if(pngBytes.isEmpty())
		{
			setHighResWebJson(
				response,
				404,
				{{"ok", false}, {"error", QStringLiteral("Generated preview image is unavailable.")}}
			);
			return;
		}
	}
	else if(variant == QStringLiteral("original"))
	{
		pngBytes = snapshot->encodedOriginalPng(frame);
		if(pngBytes.isEmpty())
		{
			setHighResWebJson(
				response,
				422,
				{{"ok", false}, {"error", QStringLiteral("Original preview image is unavailable.")}}
			);
			return;
		}
	}
	else
	{
		const int requestedScale = payload.value("scale").toInt(0);
		pngBytes = snapshot->encodedScaledPng(frame, requestedScale);
		if(pngBytes.isEmpty())
		{
			setHighResWebJson(
				response,
				422,
				{{"ok", false}, {"error", QStringLiteral("Scaled preview image is unavailable.")}}
			);
			return;
		}
	}

	setHighResWebBytes(response, 200, pngBytes, "image/png");
	response.headers.insert("Cache-Control", "private, max-age=3600");
}

QJsonObject HighResModDialog::guiPreviewRequest(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}
	const QString id = resourceWebId(*resource);
	if(guiPreviewResourceId != id)
	{
		int detailStatus = 200;
		const QJsonObject detail = guiResourceDetail(
			{{"id", id}},
			detailStatus
		);
		if(detailStatus != 200)
			return detail;
	}
	if(guiPreviewFrames.empty())
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}

	QString mode = payload.value("mode").toString(
		QStringLiteral("original")
	);
	if(
		mode != QStringLiteral("original")
		&& mode != QStringLiteral("scaled")
		&& mode != QStringLiteral("ai")
		&& mode != QStringLiteral("split")
		&& mode != QStringLiteral("side-by-side")
	)
	{
		mode = QStringLiteral("original");
	}

	const QString cacheKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	) + QLatin1Char('|') + id;
	if(const auto snapshot = lookupGuiPreviewSnapshot(cacheKey))
	{
		return snapshot->renderLegacyFramePayload(
			mode,
			payload.value("frame").toInt(0),
			status
		);
	}

	return guiPreviewFramePayload(
		*resource,
		mode,
		payload.value("frame").toInt(0),
		status
	);
}

QJsonObject HighResModDialog::guiPreviewSequenceRequest(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}

	QString mode = payload.value("mode").toString(
		QStringLiteral("original")
	);
	if(
		mode != QStringLiteral("original")
		&& mode != QStringLiteral("scaled")
		&& mode != QStringLiteral("ai")
		&& mode != QStringLiteral("split")
		&& mode != QStringLiteral("side-by-side")
	)
	{
		mode = QStringLiteral("original");
	}

	const QString id = resourceWebId(*resource);
	int firstStatus = 200;
	const QJsonObject first = guiPreviewRequest(
		{
			{"id", id},
			{"mode", mode},
			{"frame", 0},
		},
		firstStatus
	);
	if(firstStatus != 200)
	{
		status = firstStatus;
		return first;
	}

	const int frameCount = std::max(1, first.value("frameCount").toInt(1));
	QJsonArray frames;
	const auto appendFrame = [&frames](const QJsonObject & rendered)
	{
		QJsonObject frame{
			{"width", rendered.value("width")},
			{"height", rendered.value("height")},
			{"image", rendered.value("image")},
		};
		if(rendered.contains("left"))
			frame["left"] = rendered.value("left");
		if(rendered.contains("right"))
			frame["right"] = rendered.value("right");
		frames.append(frame);
	};
	appendFrame(first);

	const QString cacheKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	) + QLatin1Char('|') + id;
	const auto snapshot = lookupGuiPreviewSnapshot(cacheKey);
	if(snapshot && frameCount > 1)
	{
		std::vector<QJsonObject> renderedFrames(
			static_cast<size_t>(frameCount - 1)
		);
		std::vector<int> frameStatuses(
			static_cast<size_t>(frameCount - 1),
			200
		);
		std::atomic<int> nextFrame{1};
		const int workerCount = std::min({
			frameCount - 1,
			6,
			std::max(1, static_cast<int>(std::thread::hardware_concurrency())),
		});
		std::vector<std::thread> workers;
		workers.reserve(static_cast<size_t>(std::max(0, workerCount - 1)));
		auto processFrames = [&]()
		{
			while(true)
			{
				const int frameIndex = nextFrame.fetch_add(1);
				if(frameIndex >= frameCount)
					break;
				int frameStatus = 200;
				renderedFrames[static_cast<size_t>(frameIndex - 1)] =
					snapshot->renderLegacyFramePayload(
						mode,
						frameIndex,
						frameStatus
					);
				frameStatuses[static_cast<size_t>(frameIndex - 1)] = frameStatus;
			}
		};
		for(int worker = 0; worker + 1 < workerCount; ++worker)
			workers.emplace_back(processFrames);
		processFrames();
		for(std::thread & worker : workers)
			worker.join();

		for(int frameIndex = 1; frameIndex < frameCount; ++frameIndex)
		{
			const int frameStatus =
				frameStatuses[static_cast<size_t>(frameIndex - 1)];
			if(frameStatus != 200)
			{
				status = frameStatus;
				return renderedFrames[static_cast<size_t>(frameIndex - 1)];
			}
			appendFrame(renderedFrames[static_cast<size_t>(frameIndex - 1)]);
		}
	}
	else
	{
		for(int frameIndex = 1; frameIndex < frameCount; ++frameIndex)
		{
			int frameStatus = 200;
			const QJsonObject rendered = guiPreviewFramePayload(
				*resource,
				mode,
				frameIndex,
				frameStatus
			);
			if(frameStatus != 200)
			{
				status = frameStatus;
				return rendered;
			}
			appendFrame(rendered);
		}
	}

	status = 200;
	return {
		{"ok", true},
		{"id", id},
		{"mode", mode},
		{"frameCount", frameCount},
		{"width", first.value("width")},
		{"height", first.value("height")},
		{"generatedFactor", first.value("generatedFactor")},
		{"generatedAvailable", first.value("generatedAvailable")},
		{"frames", frames},
	};
}

QJsonObject HighResModDialog::guiPreviewFramePayload(
	const ResourcePath & resource,
	const QString & mode,
	int requestedFrame,
	int & status
)
{
	const int frameCount = static_cast<int>(guiPreviewFrames.size());
	if(frameCount <= 0)
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}
	const int frameIndex = ((requestedFrame % frameCount) + frameCount) % frameCount;
	QImage original = guiPreviewFrames.at(frameIndex);
	if(
		original.isNull()
		&& resource.getType() == EResType::ANIMATION
		&& frameIndex < static_cast<int>(guiPreviewFrameReferences.size())
		&& !guiPreviewSourceData.isEmpty()
	)
	{
		const auto & reference = guiPreviewFrameReferences.at(frameIndex);
		QImage loadedFrame;
		if(HighResModGenerator::decodeResourceFrame(
			   guiPreviewSourceData,
			   reference,
			   loadedFrame
		   ))
		{
			QImage firstFrame;
			for(const QImage & candidate : guiPreviewFrames)
			{
				if(!candidate.isNull())
				{
					firstFrame = candidate;
					break;
				}
			}
			if(
				!firstFrame.isNull()
				&& firstFrame.size() != loadedFrame.size()
			)
			{
				loadedFrame = loadedFrame.scaled(
					firstFrame.size(),
					Qt::IgnoreAspectRatio,
					Qt::SmoothTransformation
				);
			}
			guiPreviewFrames[frameIndex] = loadedFrame;
			original = std::move(loadedFrame);
		}
	}
	if(original.isNull())
	{
		const auto found = std::find_if(
			guiPreviewFrames.cbegin(),
			guiPreviewFrames.cend(),
			[](const QImage & candidate)
			{
				return !candidate.isNull();
			}
		);
		if(found != guiPreviewFrames.cend())
			original = *found;
	}
	if(original.isNull())
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}

	QImage ai;
	const bool usesGeneratedImage =
		mode == QStringLiteral("ai")
		|| mode == QStringLiteral("split")
		|| mode == QStringLiteral("side-by-side");
	if(usesGeneratedImage && !guiPreviewGeneratedPaths.isEmpty())
	{
		const int generatedIndex = ((frameIndex % guiPreviewGeneratedPaths.size())
			+ guiPreviewGeneratedPaths.size()) % guiPreviewGeneratedPaths.size();
		const QString path = guiPreviewGeneratedPaths.at(generatedIndex);
		if(!path.isEmpty())
			ai = QImage(path);
	}

	const int scaleFactor = std::max(2, guiPreviewGeneratedFactor);
	QImage scaled;
	if(
		mode == QStringLiteral("scaled")
		|| (
			(mode == QStringLiteral("split")
				|| mode == QStringLiteral("side-by-side"))
			&& !ai.isNull()
		)
	)
	{
		scaled = scaleWithXbrz(original, scaleFactor);
	}
	QImage result = original;
	QImage splitLeft;
	QImage splitRight;
	if(mode == QStringLiteral("scaled") && !scaled.isNull())
	{
		result = scaled;
	}
	else if(
		(mode == QStringLiteral("ai") || mode == QStringLiteral("split"))
		&& !ai.isNull()
	)
	{
		result = ai;
		if(mode == QStringLiteral("split"))
		{
			splitLeft = scaled.scaled(
				ai.size(),
				Qt::IgnoreAspectRatio,
				Qt::FastTransformation
			);
			splitRight = ai;
		}
	}
	else if(mode == QStringLiteral("side-by-side") && !ai.isNull())
	{
		const QImage left = scaled.scaled(
			ai.size(),
			Qt::KeepAspectRatio,
			Qt::SmoothTransformation
		);
		QImage composite(
			ai.width() * 2 + 2,
			ai.height(),
			QImage::Format_ARGB32_Premultiplied
		);
		composite.fill(Qt::transparent);
		QPainter painter(&composite);
		painter.drawImage(
			0,
			(ai.height() - left.height()) / 2,
			left
		);
		painter.fillRect(ai.width(), 0, 2, ai.height(), QColor(110, 120, 130));
		painter.drawImage(ai.width() + 2, 0, ai);
		painter.end();
		result = composite;
	}

	status = 200;
	QJsonObject response{
		{"ok", true},
		{"id", resourceWebId(resource)},
		{"mode", mode},
		{"frame", frameIndex},
		{"frameCount", frameCount},
		{"width", result.width()},
		{"height", result.height()},
		{"generatedFactor", guiPreviewGeneratedFactor},
		{"generatedAvailable", !guiPreviewGeneratedPaths.isEmpty()},
		{"image", imageDataUrl(result)},
	};
	if(!splitLeft.isNull() && !splitRight.isNull())
	{
		response["left"] = imageDataUrl(splitLeft);
		response["right"] = imageDataUrl(splitRight);
	}
	return response;
}

QJsonObject HighResModDialog::guiTreeRequest(
	const QJsonObject & payload,
	int & status
)
{
	if(selectionLocked || sourceLoading || !resourceModel->treeReady)
	{
		status = 423;
		return {
			{"ok", false},
			{"error", tr("The resource tree is locked.")},
		};
	}

	const QString operation = payload.value("operation").toString();
	const int groupIndex = payload.value("groupIndex").toInt(-1);
	QVariantList path = treePath(payload);
	bool changed = false;
	std::vector<ResourcePath> animationChangedResources;

	if(operation == QStringLiteral("save"))
	{
		QString error;
		if(!writeResourceTree(error))
		{
			logGlobal->error(
				"Failed to save resource tree: %s",
				error.toStdString()
			);
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to save resource tree: %1").arg(error)},
			};
		}
		status = 200;
		return {
			{"ok", true},
		};
	}
	if(operation == QStringLiteral("animation"))
	{
		if(!payload.value("animation").isBool())
		{
			status = 400;
			return {
				{"ok", false},
				{"error", tr("Animation state must be a boolean.")},
			};
		}
		const std::vector<ResourcePath> resources = guiResourcesByIds(
			payload.value("ids").toArray()
		);
		if(resources.empty())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Resources were not found.")},
			};
		}
		const bool animation = payload.value("animation").toBool();
		for(const ResourcePath & resource : resources)
		{
			if(animation == (resource.getType() == EResType::ANIMATION))
				resourceModel->resourceAnimationOverrides.erase(resource);
			else
				resourceModel->resourceAnimationOverrides.insert_or_assign(
					resource,
					animation
				);
			animationChangedResources.push_back(resource);
		}
		changed = true;
	}
	if(operation == QStringLiteral("seed"))
	{
		const QJsonValue seedValue = payload.value(QStringLiteral("seed"));
		std::optional<int> parsedSeed;
		if(!seedValue.isUndefined() && !seedValue.isNull())
		{
			int numericSeed = 0;
			if(seedValue.isDouble() && seedValue.toDouble() == -1.0)
			{
				parsedSeed.reset();
			}
			else if(parseNonNegativeSeedJsonValue(seedValue, numericSeed))
			{
				parsedSeed = numericSeed;
			}
			else
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("Seed must be a non-negative integer or empty for default.")},
				};
			}
		}

		std::vector<ResourcePath> resources;
		if(payload.contains(QStringLiteral("ids")))
			resources = guiResourcesByIds(payload.value(QStringLiteral("ids")).toArray());
		else if(const auto single = guiResourceById(payload.value(QStringLiteral("id")).toString()))
			resources.push_back(*single);

		if(resources.empty())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Resources were not found.")},
			};
		}

		const bool hasFrameNumber = payload.contains(QStringLiteral("frameNumber"))
			&& !payload.value(QStringLiteral("frameNumber")).isNull();
		const bool hasFrameIndex = !hasFrameNumber
			&& payload.contains(QStringLiteral("frameIndex"))
			&& !payload.value(QStringLiteral("frameIndex")).isNull();
		const bool perFrame = hasFrameNumber || hasFrameIndex;
		int frameNumber = 0;
		if(hasFrameNumber)
		{
			if(!parseNonNegativeSeedJsonValue(payload.value(QStringLiteral("frameNumber")), frameNumber)
				|| frameNumber < 1)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("Invalid 1-based frame number.")},
				};
			}
		}
		else if(hasFrameIndex)
		{
			int frameIndex = -1;
			if(!parseNonNegativeSeedJsonValue(payload.value(QStringLiteral("frameIndex")), frameIndex))
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("Invalid frame index.")},
				};
			}
			frameNumber = frameIndex + 1;
		}

		const bool clearFrameSeeds =
			payload.value(QStringLiteral("clearFrameSeeds")).toBool(false);
		const bool updateResourceSeed =
			!perFrame && payload.contains(QStringLiteral("seed"));

		QJsonObject updatedById;
		for(const ResourcePath & resource : resources)
		{
			auto it = resourceModel->resourceSeedOverrides.find(resource);
			HighResGeneration::ResourceSeedConfig config =
				it == resourceModel->resourceSeedOverrides.end()
					? HighResGeneration::ResourceSeedConfig{}
					: it->second;
			if(perFrame)
			{
				if(parsedSeed.has_value())
					config.frameSeeds[frameNumber] = *parsedSeed;
				else
					config.frameSeeds.erase(frameNumber);
			}
			else
			{
				if(updateResourceSeed)
					config.seed = parsedSeed;
				if(clearFrameSeeds)
					config.frameSeeds.clear();
			}

			if(config.empty())
				resourceModel->resourceSeedOverrides.erase(resource);
			else
				resourceModel->resourceSeedOverrides.insert_or_assign(resource, std::move(config));

			updatedById.insert(
				resourceWebId(resource),
				serializeResourceSeedConfig(
					resourceModel->seedConfigForResource(resource)
				)
			);
		}

		QString saveError;
		if(!writeResourceTree(saveError))
		{
			logGlobal->error(
				"Failed to save resource tree: %s",
				saveError.toStdString()
			);
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to save resource tree: %1").arg(saveError)},
			};
		}
		status = 200;
		return {
			{"ok", true},
			{"defaultSeed", HighResGeneration::defaultSeedVr2Seed},
			{"updated", updatedById},
		};
	}
	if(operation == QStringLiteral("refine"))
	{
		std::vector<ResourcePath> resources;
		if(payload.contains(QStringLiteral("ids")))
			resources = guiResourcesByIds(payload.value(QStringLiteral("ids")).toArray());
		else if(const auto single = guiResourceById(payload.value(QStringLiteral("id")).toString()))
			resources.push_back(*single);

		if(resources.empty())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Resources were not found.")},
			};
		}

		const bool hasFrameNumber = payload.contains(QStringLiteral("frameNumber"))
			&& !payload.value(QStringLiteral("frameNumber")).isNull();
		const bool hasFrameIndex = !hasFrameNumber
			&& payload.contains(QStringLiteral("frameIndex"))
			&& !payload.value(QStringLiteral("frameIndex")).isNull();
		const bool perFrame = hasFrameNumber || hasFrameIndex;
		int frameNumber = 0;
		if(hasFrameNumber)
		{
			if(!parseNonNegativeSeedJsonValue(payload.value(QStringLiteral("frameNumber")), frameNumber)
				|| frameNumber < 1)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("Invalid 1-based frame number.")},
				};
			}
		}
		else if(hasFrameIndex)
		{
			int frameIndex = -1;
			if(!parseNonNegativeSeedJsonValue(payload.value(QStringLiteral("frameIndex")), frameIndex))
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("Invalid frame index.")},
				};
			}
			frameNumber = frameIndex + 1;
		}

		const bool clearFrameRefines =
			payload.value(QStringLiteral("clearFrameRefines")).toBool(false);
		std::optional<HighResGeneration::ResourceRefineConfig> parsedRefine;
		if(payload.contains(QStringLiteral("refine")))
		{
			const QJsonValue refineValue = payload.value(QStringLiteral("refine"));
			if(!refineValue.isNull() && !refineValue.isUndefined())
			{
				if(!refineValue.isObject())
				{
					status = 400;
					return {
						{"ok", false},
						{"error", tr("Refine config must be an object or null.")},
					};
				}
				const QJsonObject obj = refineValue.toObject();
				const QString prompt = obj.value(QStringLiteral("prompt")).toString().trimmed();
				if(!prompt.isEmpty())
				{
					HighResGeneration::ResourceRefineConfig cfg;
					cfg.prompt = prompt;
					if(obj.contains(QStringLiteral("seed")) && !obj.value(QStringLiteral("seed")).isNull())
					{
						int parsedSeed = defaultRefineSeedValue;
						if(!parseNonNegativeSeedJsonValue(obj.value(QStringLiteral("seed")), parsedSeed))
						{
							status = 400;
							return {
								{"ok", false},
								{"error", tr("Refine seed must be a non-negative integer.")},
							};
						}
						cfg.seed = parsedSeed;
					}
					if(obj.contains(QStringLiteral("model")))
					{
						const QString model = obj.value(QStringLiteral("model")).toString().trimmed();
						if(!model.isEmpty())
							cfg.model = model;
					}
					if(obj.contains(QStringLiteral("steps")) && obj.value(QStringLiteral("steps")).isDouble())
						cfg.steps = std::clamp(obj.value(QStringLiteral("steps")).toInt(defaultRefineStepsValue), 1, 30);
					if(obj.contains(QStringLiteral("cfg")) && obj.value(QStringLiteral("cfg")).isDouble())
						cfg.cfg = std::clamp(obj.value(QStringLiteral("cfg")).toDouble(defaultRefineCfgValue), 0.0, 20.0);
					if(obj.contains(QStringLiteral("resolution")) && obj.value(QStringLiteral("resolution")).isDouble())
						cfg.resolution = std::clamp(obj.value(QStringLiteral("resolution")).toInt(defaultRefineResolutionValue), 256, 1536);
					if(obj.contains(QStringLiteral("tiled")) && obj.value(QStringLiteral("tiled")).isBool())
						cfg.tiled = obj.value(QStringLiteral("tiled")).toBool(defaultRefineTiledValue);
					if(obj.contains(QStringLiteral("tileOverlap")) && obj.value(QStringLiteral("tileOverlap")).isDouble())
						cfg.tileOverlap = std::clamp(obj.value(QStringLiteral("tileOverlap")).toInt(defaultRefineTileOverlapValue), 0, 1024);
					if(obj.contains(QStringLiteral("contextPadding")) && obj.value(QStringLiteral("contextPadding")).isDouble())
						cfg.contextPadding = std::clamp(obj.value(QStringLiteral("contextPadding")).toInt(defaultRefineContextPaddingValue), 0, 2048);
					if(obj.contains(QStringLiteral("feather")) && obj.value(QStringLiteral("feather")).isDouble())
						cfg.feather = std::clamp(obj.value(QStringLiteral("feather")).toInt(defaultRefineFeatherValue), 0, 256);
					if(obj.contains(QStringLiteral("contours")) && obj.value(QStringLiteral("contours")).isArray())
					{
						for(const QJsonValue & contourValue : obj.value(QStringLiteral("contours")).toArray())
						{
							if(!contourValue.isObject())
								continue;
							const QJsonObject contourObj = contourValue.toObject();
							const QJsonArray pointsArray = contourObj.value(QStringLiteral("points")).toArray();
							HighResGeneration::RefineContour contour;
							contour.include = contourObj.value(QStringLiteral("include")).toBool(true);
							contour.points.reserve(static_cast<size_t>(pointsArray.size()));
							for(const QJsonValue & pointValue : pointsArray)
							{
								if(!pointValue.isArray())
									continue;
								const QJsonArray pair = pointValue.toArray();
								if(pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble())
									continue;
								const double x = pair.at(0).toDouble();
								const double y = pair.at(1).toDouble();
								if(std::isfinite(x) && std::isfinite(y))
									contour.points.push_back(HighResGeneration::RefineContourPoint{x, y});
							}
							if(contour.points.size() >= 3)
								cfg.contours.push_back(std::move(contour));
						}
					}
					parsedRefine = std::move(cfg);
				}
			}
		}

		QJsonObject updatedById;
		for(const ResourcePath & resource : resources)
		{
			auto it = resourceModel->resourceRefineOverrides.find(resource);
			HighResGeneration::ResourcePostRefineConfig config =
				it == resourceModel->resourceRefineOverrides.end()
					? HighResGeneration::ResourcePostRefineConfig{}
					: it->second;
			if(perFrame)
			{
				if(parsedRefine.has_value())
					config.frameRefines[frameNumber] = *parsedRefine;
				else
					config.frameRefines.erase(frameNumber);
			}
			else
			{
				if(payload.contains(QStringLiteral("refine")))
					config.refine = parsedRefine;
				if(clearFrameRefines)
					config.frameRefines.clear();
			}

			if(config.empty())
				resourceModel->resourceRefineOverrides.erase(resource);
			else
				resourceModel->resourceRefineOverrides.insert_or_assign(resource, std::move(config));

			updatedById.insert(
				resourceWebId(resource),
				serializeResourceRefineConfig(
					resourceModel->refineConfigForResource(resource)
				)
			);
		}

		QString saveError;
		if(!writeResourceTree(saveError))
		{
			logGlobal->error(
				"Failed to save resource tree: %s",
				saveError.toStdString()
			);
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to save resource tree: %1").arg(saveError)},
			};
		}
		status = 200;
		return {
			{"ok", true},
			{"defaultRefineSeed", defaultRefineSeedValue},
			{"updated", updatedById},
		};
	}
	if(operation == QStringLiteral("auto-detect-animations"))
	{
		const DefAnimationAutoDetectResult detected =
			autoDetectDefAnimations(false, false);
		int toAnimationCount = 0;
		int toPackedCount = 0;
		QJsonArray changesArray;
		for(const DefAnimationAutoDetectChange & change : detected.changes)
		{
			if(change.animation)
				++toAnimationCount;
			else
				++toPackedCount;
			const QString resourceName =
				QString::fromStdString(change.resource.getOriginalName());
			changesArray.append(QJsonObject{
				{"id", resourceWebId(change.resource)},
				{"name", resourceName},
				{"fileName", QFileInfo(resourceName).fileName()},
				{"path", resourceName},
				{"previousAnimation", change.previousAnimation},
				{"animation", change.animation},
				{"kind", change.kind},
				{"frameCount", change.frameCount},
				{"groupCount", change.groupCount},
				{"reason", change.reason},
			});
		}
		status = 200;
		return {
			{"ok", true},
			{"totalDefCount", detected.totalDefCount},
			{"classifiedCount", detected.classifiedCount},
			{"skippedCount", detected.skippedCount},
			{"changedCount", static_cast<int>(detected.changes.size())},
			{"toAnimationCount", toAnimationCount},
			{"toPackedCount", toPackedCount},
			{"changes", changesArray},
		};
	}

	const auto targetsVirtualGroup = [this](int index)
	{
		return index >= 0
			&& index < static_cast<int>(resourceModel->resourceTreeGroups.size())
			&& resourceModel->resourceTreeGroups[index].virtualGroup;
	};
	if(targetsVirtualGroup(groupIndex))
	{
		status = 409;
		return {
			{"ok", false},
			{"error", tr("The physical directory structure is read-only.")},
		};
	}
	if(
		operation == QStringLiteral("move-node")
		&& targetsVirtualGroup(payload.value("targetGroupIndex").toInt(-1))
	)
	{
		status = 409;
		return {
			{"ok", false},
			{"error", tr("The physical directory structure is read-only.")},
		};
	}

	if(operation == QStringLiteral("rename-root"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		resourceModel->resourceTreeRootName = name;
		changed = true;
	}
	if(operation == QStringLiteral("add-group"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Group name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		ResourceTreeGroup group;
		group.name = name;
		resourceModel->resourceTreeGroups.push_back(std::move(group));
		changed = true;
	}
	else if(operation == QStringLiteral("add-folder"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(
			name.isEmpty()
			|| groupIndex < 0
			|| groupIndex >= static_cast<int>(
				resourceModel->resourceTreeGroups.size()
			)
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid folder location.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		std::vector<ResourceTreeFolder> * siblings = nullptr;
		if(path.isEmpty())
		{
			siblings = &resourceModel->resourceTreeGroups[groupIndex].folders;
		}
		else if(ResourceTreeFolder * parent = nodeForPath(groupIndex, path))
		{
			siblings = &parent->children;
		}
		if(!siblings)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Parent folder was not found.")}};
		}
		ResourceTreeFolder folder;
		folder.name = name;
		folder.selectedByDefault = true;
		siblings->push_back(std::move(folder));
		changed = true;
	}
	else if(operation == QStringLiteral("rename"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		if(path.isEmpty())
		{
			resourceModel->resourceTreeGroups[groupIndex].name = name;
			changed = true;
		}
		else if(ResourceTreeFolder * node = nodeForPath(groupIndex, path))
		{
			node->name = name;
			changed = true;
		}
	}
	else if(operation == QStringLiteral("delete"))
	{
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		std::function<void(
			const ResourceTreeFolder &,
			bool,
			std::vector<ResourcePath> &,
			std::optional<HighResModGenerator::EAlgorithm> &,
			bool &
		)> collectSubtree;
		collectSubtree = [&collectSubtree](
			const ResourceTreeFolder & node,
			bool inheritedSkip,
			std::vector<ResourcePath> & outFiles,
			std::optional<HighResModGenerator::EAlgorithm> & uniformAlgorithm,
			bool & mixedAlgorithms
		)
		{
			const bool skipped = inheritedSkip || node.skipGeneration;
			if(!node.files.empty())
			{
				outFiles.insert(outFiles.end(), node.files.begin(), node.files.end());
				if(!skipped)
				{
					if(!uniformAlgorithm)
						uniformAlgorithm = node.algorithm;
					else if(*uniformAlgorithm != node.algorithm)
						mixedAlgorithms = true;
				}
			}
			for(const ResourceTreeFolder & child : node.children)
				collectSubtree(child, skipped, outFiles, uniformAlgorithm, mixedAlgorithms);
		};
		const auto appendMovedFiles = [](
			std::vector<ResourcePath> & destination,
			std::vector<ResourcePath> && movedFiles
		)
		{
			if(movedFiles.empty())
				return;
			QSet<QString> existingKeys;
			existingKeys.reserve(static_cast<int>(destination.size()));
			for(const ResourcePath & resource : destination)
				existingKeys.insert(resourceCacheKey(resource));
			for(ResourcePath & resource : movedFiles)
			{
				const QString key = resourceCacheKey(resource);
				if(existingKeys.contains(key))
					continue;
				existingKeys.insert(key);
				destination.push_back(std::move(resource));
			}
			std::sort(
				destination.begin(),
				destination.end(),
				[](const ResourcePath & left, const ResourcePath & right)
				{
					return resourceNameLess(
						left.getOriginalName(),
						right.getOriginalName()
					);
				}
			);
		};
		if(path.isEmpty())
		{
			ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
			std::vector<ResourcePath> movedFiles = group.files;
			std::optional<HighResModGenerator::EAlgorithm> uniformAlgorithm;
			bool mixedAlgorithms = false;
			for(const ResourceTreeFolder & folder : group.folders)
			{
				collectSubtree(
					folder,
					group.skipGeneration,
					movedFiles,
					uniformAlgorithm,
					mixedAlgorithms
				);
			}
			appendMovedFiles(
				resourceModel->resourceTreeRootFiles,
				std::move(movedFiles)
			);
			resourceModel->resourceTreeGroups.erase(
				resourceModel->resourceTreeGroups.begin() + groupIndex
			);
			changed = true;
		}
		else
		{
			QVariantList parentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * siblings = nullptr;
			std::vector<ResourcePath> * parentFiles = nullptr;
			HighResModGenerator::EAlgorithm * parentAlgorithm = nullptr;
			bool parentSkipGeneration = false;
			if(parentPath.isEmpty())
			{
				ResourceTreeGroup & parentGroup =
					resourceModel->resourceTreeGroups[groupIndex];
				siblings = &parentGroup.folders;
				parentFiles = &parentGroup.files;
				parentAlgorithm = &parentGroup.algorithm;
				parentSkipGeneration = parentGroup.skipGeneration;
			}
			else if(ResourceTreeFolder * parent = nodeForPath(groupIndex, parentPath))
			{
				siblings = &parent->children;
				parentFiles = &parent->files;
				parentAlgorithm = &parent->algorithm;
				parentSkipGeneration = parent->skipGeneration;
			}
			const int nodeIndex = path.back().toInt();
			if(
				!siblings
				|| !parentFiles
				|| !parentAlgorithm
				|| nodeIndex < 0
				|| nodeIndex >= static_cast<int>(siblings->size())
			)
			{
				status = 404;
				return {{"ok", false}, {"error", tr("Folder was not found.")}};
			}
			std::vector<ResourcePath> movedFiles;
			std::optional<HighResModGenerator::EAlgorithm> uniformAlgorithm;
			bool mixedAlgorithms = false;
			collectSubtree(
				siblings->at(nodeIndex),
				false,
				movedFiles,
				uniformAlgorithm,
				mixedAlgorithms
			);
			if(
				parentFiles->empty()
				&& !parentSkipGeneration
				&& uniformAlgorithm
				&& !mixedAlgorithms
			)
			{
				*parentAlgorithm = *uniformAlgorithm;
			}
			siblings->erase(siblings->begin() + nodeIndex);
			appendMovedFiles(*parentFiles, std::move(movedFiles));
			changed = true;
		}
	}
	else if(
		operation == QStringLiteral("algorithm")
		|| operation == QStringLiteral("mark")
	)
	{
		const QString algorithm = payload.value("algorithm").toString(
			QStringLiteral("realesrgan")
		);
		const bool skip = algorithm.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0
			|| algorithm.compare(QStringLiteral("skip"), Qt::CaseInsensitive) == 0
			|| algorithm == QStringLiteral("-1");
		std::optional<HighResModGenerator::EAlgorithm> selectedAlgorithm;
		if(!skip)
		{
			selectedAlgorithm = HighResGeneration::algorithmFromKey(algorithm);
			if(!selectedAlgorithm
				|| !HighResGeneration::isGeneratorCoreAlgorithm(*selectedAlgorithm))
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is unknown.")},
				};
			}
			if(schemeManager->schemeForAlgorithm(*selectedAlgorithm) == nullptr)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is no longer available.")},
				};
			}
			if(!schemeManager->isReady(*selectedAlgorithm))
			{
				status = 409;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is not installed. Install it from Model schemes in the Qt window.")},
				};
			}
		}
		const bool marked = payload.value("marked").toBool(false);
		std::function<void(ResourceTreeFolder &)> updateNode;
		updateNode = [&](ResourceTreeFolder & node)
		{
			if(operation == QStringLiteral("mark"))
				node.marked = marked;
			if(operation == QStringLiteral("algorithm"))
			{
				node.skipGeneration = skip;
				if(selectedAlgorithm)
					node.algorithm = *selectedAlgorithm;
			}
			for(ResourceTreeFolder & child : node.children)
				updateNode(child);
		};
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		if(path.isEmpty())
		{
			ResourceTreeGroup & group =
				resourceModel->resourceTreeGroups[groupIndex];
			if(operation == QStringLiteral("mark"))
				group.marked = marked;
			if(operation == QStringLiteral("algorithm"))
			{
				group.skipGeneration = skip;
				if(selectedAlgorithm)
					group.algorithm = *selectedAlgorithm;
			}
			for(ResourceTreeFolder & folder :
				group.folders)
			{
				updateNode(folder);
			}
			changed = true;
		}
		else if(ResourceTreeFolder * node = nodeForPath(groupIndex, path))
		{
			updateNode(*node);
			changed = true;
		}
	}
	else if(operation == QStringLiteral("move-resources"))
	{
		const bool rootTarget = groupIndex == -1 && path.isEmpty();
		if(
			!rootTarget
			&& (
				groupIndex < 0
				|| groupIndex >= static_cast<int>(
					resourceModel->resourceTreeGroups.size()
				)
			)
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid target folder.")}};
		}
		ResourceTreeFolder * target = path.isEmpty()
			? nullptr
			: nodeForPath(groupIndex, path);
		std::vector<ResourcePath> * targetFiles = rootTarget
			? &resourceModel->resourceTreeRootFiles
			: target
			? &target->files
			: path.isEmpty()
				? &resourceModel->resourceTreeGroups[groupIndex].files
				: nullptr;
		const std::vector<ResourcePath> resources = guiResourcesByIds(
			payload.value("ids").toArray()
		);
		if(!targetFiles || resources.empty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resources or target were not found.")}};
		}
		QSet<QString> movedKeys;
		for(const ResourcePath & resource : resources)
			movedKeys.insert(resourceCacheKey(resource));
		std::function<void(ResourceTreeFolder &)> removeResources;
		removeResources = [&](ResourceTreeFolder & node)
		{
			node.files.erase(
				std::remove_if(
					node.files.begin(),
					node.files.end(),
					[&](const ResourcePath & resource)
					{
						return movedKeys.contains(resourceCacheKey(resource));
					}
				),
				node.files.end()
			);
			for(ResourceTreeFolder & child : node.children)
				removeResources(child);
		};
		resourceModel->resourceTreeRootFiles.erase(
			std::remove_if(
				resourceModel->resourceTreeRootFiles.begin(),
				resourceModel->resourceTreeRootFiles.end(),
				[&](const ResourcePath & resource)
				{
					return movedKeys.contains(resourceCacheKey(resource));
				}
			),
			resourceModel->resourceTreeRootFiles.end()
		);
		for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		{
			group.files.erase(
				std::remove_if(
					group.files.begin(),
					group.files.end(),
					[&](const ResourcePath & resource)
					{
						return movedKeys.contains(resourceCacheKey(resource));
					}
				),
				group.files.end()
			);
			for(ResourceTreeFolder & folder : group.folders)
				removeResources(folder);
		}
		targetFiles->insert(
			targetFiles->end(),
			resources.begin(),
			resources.end()
		);
		std::sort(
			targetFiles->begin(),
			targetFiles->end(),
			[](const ResourcePath & left, const ResourcePath & right)
			{
				return resourceNameLess(
					left.getOriginalName(),
					right.getOriginalName()
				);
			}
		);
		changed = true;
	}
	else if(operation == QStringLiteral("move-node"))
	{
		const int targetGroupIndex =
			payload.value("targetGroupIndex").toInt(-1);
		QVariantList targetPath;
		for(const QJsonValue & value : payload.value("targetPath").toArray())
			targetPath.push_back(value.toInt());
		const bool after = payload.value("after").toBool(false);
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
			|| targetGroupIndex < 0
			|| targetGroupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid move request.")}};
		}
		const auto moveItem = [](auto & values, size_t from, size_t insertion)
		{
			const size_t adjusted = insertion > from ? insertion - 1 : insertion;
			if(adjusted == from)
				return;
			auto value = std::move(values[from]);
			values.erase(values.begin() + from);
			values.insert(values.begin() + adjusted, std::move(value));
		};
		if(path.isEmpty() && targetPath.isEmpty())
		{
			const size_t insertion =
				static_cast<size_t>(targetGroupIndex) + (after ? 1 : 0);
			moveItem(
				resourceModel->resourceTreeGroups,
				static_cast<size_t>(groupIndex),
				insertion
			);
			changed = true;
		}
		else if(
			!path.isEmpty()
			&& !targetPath.isEmpty()
			&& groupIndex == targetGroupIndex
			&& samePathPrefix(path, targetPath)
		)
		{
			QVariantList parentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * siblings =
				parentPath.isEmpty()
					? &resourceModel->resourceTreeGroups[groupIndex].folders
					: nullptr;
			if(!parentPath.isEmpty())
			{
				if(ResourceTreeFolder * parent = nodeForPath(groupIndex, parentPath))
					siblings = &parent->children;
			}
			if(siblings)
			{
				const size_t insertion =
					static_cast<size_t>(targetPath.back().toInt())
					+ (after ? 1 : 0);
				moveItem(
					*siblings,
					static_cast<size_t>(path.back().toInt()),
					insertion
				);
				changed = true;
			}
		}
		else if(!path.isEmpty())
		{
			QVariantList sourceParentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * sourceParentChildren = nullptr;
			if(sourceParentPath.isEmpty())
			{
				sourceParentChildren =
					&resourceModel->resourceTreeGroups[groupIndex].folders;
			}
			else if(ResourceTreeFolder * sourceParent = nodeForPath(
				groupIndex,
				sourceParentPath
			))
			{
				sourceParentChildren = &sourceParent->children;
			}

			std::vector<ResourceTreeFolder> * targetParentChildren = nullptr;
			if(targetPath.isEmpty())
			{
				targetParentChildren =
					&resourceModel->resourceTreeGroups[targetGroupIndex].folders;
			}
			else if(ResourceTreeFolder * targetParent = nodeForPath(
				targetGroupIndex,
				targetPath
			))
			{
				targetParentChildren = &targetParent->children;
			}
			const int sourceIndex = path.back().toInt();
			if(
				groupIndex == targetGroupIndex
				&& targetPath.size() > path.size()
			)
			{
				bool targetInsideSource = true;
				for(int index = 0; index < path.size(); ++index)
				{
					if(path[index].toInt() != targetPath[index].toInt())
					{
						targetInsideSource = false;
						break;
					}
				}
				if(targetInsideSource)
				{
					status = 400;
					return {{"ok", false}, {"error", tr("A directory cannot be moved into itself.")}};
				}
			}
			if(
				sourceParentChildren
				&& targetParentChildren
				&& sourceIndex >= 0
				&& sourceIndex < static_cast<int>(sourceParentChildren->size())
				&& sourceParentChildren != targetParentChildren
			)
			{
				ResourceTreeFolder moved = std::move(
					(*sourceParentChildren)[sourceIndex]
				);
				sourceParentChildren->erase(
					sourceParentChildren->begin() + sourceIndex
				);
				targetParentChildren->push_back(std::move(moved));
				changed = true;
			}
		}
	}

	if(!changed)
	{
		status = 400;
		return {
			{"ok", false},
			{"error", tr("Unknown or invalid resource tree operation.")},
		};
	}

	refreshUnmappedResources();
	refreshGenerationExcludedResources();
	rebuildResourceTreeWidget();
	updateTreeSelectionStates();
	refreshGenerationStatus();
	for(const ResourcePath & resource : animationChangedResources)
	{
		const auto row = resourceModel->listedResourceRows.constFind(
			resourceCacheKey(resource)
		);
		if(row != resourceModel->listedResourceRows.constEnd())
			updateResourceTypeCell(row.value());
	}
	if(!animationChangedResources.empty())
		resourceTable->resizeColumnToContents(7);
	QString saveError;
	if(!writeResourceTree(saveError))
	{
		logGlobal->error(
			"Failed to save resource tree: %s",
			saveError.toStdString()
		);
		status = 500;
		return {
			{"ok", false},
			{"error", tr("Failed to save resource tree: %1").arg(saveError)},
		};
	}
	status = 200;
	return {
		{"ok", true},
		{"selectedIds", guiSelectedResourceIds()},
	};
}

QJsonObject HighResModDialog::guiResourceActionRequest(
	const QJsonObject & payload,
	int & status
)
{
	const QString command = payload.value("command").toString();
	const QString currentId = payload.value("currentId").toString();
	const auto current = guiResourceById(currentId);
	if(command == QStringLiteral("delete-generated"))
	{
		std::vector<ResourcePath> resources;
		if(payload.contains(QStringLiteral("ids")))
			resources = guiResourcesByIds(payload.value("ids").toArray());
		else if(current)
			resources.push_back(*current);
		if(resources.empty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		resources.erase(
			std::remove_if(
				resources.begin(),
				resources.end(),
				[this](const ResourcePath & resource)
				{
					return generatedScaleMaskForResource(resource) == 0;
				}
			),
			resources.end()
		);
		if(resources.empty())
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		if(
			selectionLocked
			|| deletionRunning
		)
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		const int count = static_cast<int>(resources.size());
		invalidateGuiPreviewSnapshots();
		deleteResources(resources, false);
		if(!deletionRunning)
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		status = 200;
		return {{"ok", true}, {"started", true}, {"count", count}};
	}
	if(command == QStringLiteral("open-directory"))
	{
		if(!current)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		const std::vector<int> scales(
			HighResModGenerator::supportedScales.begin(),
			HighResModGenerator::supportedScales.end()
		);
		const auto generated = HighResModGenerator::generatedResourceInfo(
			*current,
			resourceModel->algorithmForResource(*current),
			scales,
			false,
			generatedModPathForSelection(
				resourceModel->algorithmForResource(*current)
			)
		);
		const QString directory = generated.targetDirectory.isEmpty()
			? generated.outputDirectory
			: generated.targetDirectory;
		if(directory.isEmpty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("No generated directory is available.")}};
		}
		revealInFileBrowser(directory);
		status = 200;
		return {{"ok", true}};
	}
	if(command == QStringLiteral("mapping"))
	{
		QMetaObject::invokeMethod(
			this,
			[this, current]()
			{
				openMappingSelection(current);
			},
			Qt::QueuedConnection
		);
		status = 200;
		return {{"ok", true}};
	}
	if(command == QStringLiteral("cutout"))
	{
		if(!current)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		const QString error = openCutoutBoundaryEditor(*current, 0, false);
		if(!error.isEmpty())
		{
			status = 500;
			return {{"ok", false}, {"error", error}};
		}
		status = 200;
		return {{"ok", true}};
	}

	status = 400;
	return {
		{"ok", false},
		{"error", tr("Unknown resource action.")},
	};
}
