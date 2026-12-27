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
#include "../common/HighResLocalization.h"
#include "../dialog/HighResModDialog.h"
#include "../mappings/HighResMappingModel.h"
#include "../schemes/HighResSchemeManager.h"

#include "DefAnimationClassifier.h"
#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../core/generation/HighResEdgeFeatherDetector.h"
#include "../../core/web/HighResWebTypes.h"

#include "../../../client/filters/xBRZ/xbrz.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/CZipLoader.h"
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
	const ResourcePath & resource,
	const ISimpleResourceLoader * explicitLoader = nullptr
)
{
	const ISimpleResourceLoader * loader = explicitLoader != nullptr
		? explicitLoader
		: CResourceHandler::get(ModScope::scopeBuiltin());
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
	QString * entry = nullptr,
	const ISimpleResourceLoader * explicitLoader = nullptr
)
{
	const auto found = sources.find(resource);
	if(found == sources.end() || found->second.empty())
	{
		if(allowBuiltinFallback)
		{
			const auto [path, builtinEntry] =
				builtinSourceLocation(resource, explicitLoader);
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

const ISimpleResourceLoader * findProviderForSource(
	const ISimpleResourceLoader * loader,
	const ResourcePath & resource,
	const QString & sourcePath,
	const QString & sourceEntry
)
{
	if(loader == nullptr || sourcePath.isEmpty())
		return nullptr;

	const QString targetPath = QDir::cleanPath(
		QDir::fromNativeSeparators(sourcePath)
	);
	const QString targetEntry = QDir::fromNativeSeparators(sourceEntry).trimmed();

	const auto providers = loader->getResourcesWithName(resource);
	for(const ISimpleResourceLoader * provider : providers)
	{
		if(provider == nullptr)
			continue;

		QString providerPath;
		QString providerEntry;
		if(const auto * archive = dynamic_cast<const CArchiveLoader *>(provider))
		{
			providerPath = QFileInfo(pathToQString(archive->getArchivePath())).absoluteFilePath();
			const auto found = archive->getEntries().find(resource);
			providerEntry = found == archive->getEntries().end()
				? QString::fromStdString(resource.getOriginalName())
				: QString::fromStdString(found->second.name);
		}
		else if(const auto * zip = dynamic_cast<const CZipLoader *>(provider))
		{
			providerPath = QFileInfo(pathToQString(zip->getArchivePath())).absoluteFilePath();
			providerEntry = QString::fromStdString(zip->getEntryName(resource));
		}
		else if(const auto file = provider->getResourceName(resource))
		{
			providerPath = QFileInfo(pathToQString(*file)).absoluteFilePath();
		}
		else
		{
			continue;
		}

		const QString normalizedPath = QDir::cleanPath(
			QDir::fromNativeSeparators(providerPath)
		);
		const QString normalizedEntry =
			QDir::fromNativeSeparators(providerEntry).trimmed();
		if(
			normalizedPath.compare(targetPath, Qt::CaseInsensitive) == 0
			&& normalizedEntry.compare(targetEntry, Qt::CaseInsensitive) == 0
		)
		{
			return provider;
		}
	}
	return nullptr;
}

QString normalizedGuiSourceId(const QString & modId)
{
	return modId.isEmpty() ? QStringLiteral("data") : modId;
}

QString configuredMappingNameForWeb(
	const HighResMappingDefinition & definition
)
{
	const QString prefix = QStringLiteral("configured:");
	if(!definition.groupId.startsWith(prefix))
		return {};
	const QString value = definition.groupId.mid(prefix.size());
	const qsizetype separator = value.indexOf(QLatin1Char(':'));
	return separator > 0 ? value.left(separator) : value;
}

QString generatedModPathForContext(
	const QString & sourceModId,
	const QString & sourceDirectory,
	const QString & configName,
	HighResModGenerator::EAlgorithm algorithm
)
{
	const QString resolvedConfig = sourceConfigName(configName);
	if(sourceModId.isEmpty())
	{
		const QString overridePath =
			qEnvironmentVariable("VCMI_HD_MOD_OUTPUT_DIR").trimmed();
		if(!overridePath.isEmpty())
			return QDir::cleanPath(QDir(overridePath).absolutePath());
		return pathToQString(
			VCMIDirs::get().userDataPath()
				/ "Mods"
				/ (QStringLiteral("AIHD-") + resolvedConfig).toStdString()
		);
	}

	QString directory = sourceDirectory;
	if(directory.isEmpty())
		directory = sourceModId;
	const QString base =
		directory + QStringLiteral("-AIHD-") + resolvedConfig;
	const QString modId =
		algorithm == HighResModGenerator::EAlgorithm::REALESRGAN
			? base
			: base + QLatin1Char('-') + algorithmTreeKey(algorithm);
	return pathToQString(
		VCMIDirs::get().userDataPath() / "Mods" / modId.toStdString()
	);
}

QString normalizedPreviewMode(const QString & requestedMode)
{
	if(
		requestedMode == QStringLiteral("original")
		|| requestedMode == QStringLiteral("scaled")
		|| requestedMode == QStringLiteral("ai")
		|| requestedMode == QStringLiteral("split")
		|| requestedMode == QStringLiteral("side-by-side")
	)
	{
		return requestedMode;
	}
	return QStringLiteral("original");
}

template<typename Fn>
bool invokeOnDialogThread(HighResModDialog * dialog, Fn && fn)
{
	if(QThread::currentThread() == dialog->thread())
	{
		fn();
		return true;
	}
	return QMetaObject::invokeMethod(
		dialog,
		std::forward<Fn>(fn),
		Qt::BlockingQueuedConnection
	);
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
		{"matting", refine.matting.value_or(false)},
		{"preserveColor", refine.preserveColor.value_or(false)},
		{"referenceImage", refine.referenceImage},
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

constexpr double defaultEdgeFeatherWidthValue = 2.0;

QJsonObject serializeSingleEdgeFeatherConfig(
	const HighResGeneration::ResourceEdgeFeatherConfig & feather
)
{
	QJsonArray contoursArray;
	for(const HighResGeneration::RefineContour & contour : feather.contours)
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
		{"width", feather.width},
		{"contours", contoursArray},
	};
	if(!feather.background.isEmpty())
		obj.insert("background", feather.background);
	if(feather.offsetX.has_value())
		obj.insert("offsetX", *feather.offsetX);
	if(feather.offsetY.has_value())
		obj.insert("offsetY", *feather.offsetY);
	return obj;
}

QJsonObject serializeResourceEdgeFeatherConfig(
	const HighResGeneration::ResourceEdgeFeatherOverrides * config
)
{
	QJsonObject frameFeathersObject;
	if(config != nullptr)
	{
		for(const auto & [frameNumber, frameFeather] : config->frameEdgeFeathers)
		{
			if(frameNumber >= 1 && !frameFeather.empty())
			{
				frameFeathersObject.insert(
					QString::number(frameNumber),
					serializeSingleEdgeFeatherConfig(frameFeather)
				);
			}
		}
	}
	return {
		{
			"edgeFeather",
			config != nullptr && config->edgeFeather.has_value() && !config->edgeFeather->empty()
				? QJsonValue(serializeSingleEdgeFeatherConfig(*config->edgeFeather))
				: QJsonValue(QJsonValue::Null)
		},
		{"frameEdgeFeathers", frameFeathersObject},
	};
}

QString resourceUpperStemForWeb(const ResourcePath & resource)
{
	QString name = QString::fromStdString(resource.getOriginalName());
	name.replace(QLatin1Char('\\'), QLatin1Char('/'));
	return name.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, 0).toUpper();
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
	const auto * edgeFeatherConfig = resourceModel->edgeFeatherConfigForResource(*resource);
	const QJsonObject edgeFeatherState = serializeResourceEdgeFeatherConfig(edgeFeatherConfig);
	const qint64 generatedUpdatedAt = generated.updatedAtMs > 0
		? generated.updatedAtMs
		: (generatedMask != 0 ? generatedUpdatedAtForResource(*resource) : 0);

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
		{"edgeFeather", edgeFeatherState.value("edgeFeather")},
		{"frameEdgeFeathers", edgeFeatherState.value("frameEdgeFeathers")},
		{"sourcePath", sourcePath},
		{"sourceEntry", sourceEntry},
		{"reference", resourceModel->resourceReferences.value(key)},
		{"generated", generated.generated},
		{
			"generatedUpdatedAt",
			generatedUpdatedAt > 0
				? QJsonValue(generatedUpdatedAt)
				: QJsonValue(QJsonValue::Null)
		},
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

QString HighResModDialog::publishGuiPreviewSnapshot(
	const QString & cacheKey,
	const ResourcePath & resource,
	const QSize & originalSize,
	const QSize & generatedSize,
	int generatedFactor,
	const QByteArray & sourceData,
	const std::vector<HighResModGenerator::ResourceFrameReference> & frameReferences,
	const QImage & firstFrame,
	int frameCount,
	const QStringList & generatedPaths,
	std::shared_ptr<GuiPreviewSnapshot> * published,
	const QString & resourceIdOverride
)
{
	const QString id = resourceIdOverride.isEmpty()
		? resourceWebId(resource)
		: resourceIdOverride;
	const QString version = buildPreviewVersion(
		generatedFactor,
		generatedPaths,
		sourceData.size()
	);
	const int normalizedFrameCount = std::max(1, frameCount);

	const std::lock_guard lock(guiPreviewSnapshotMutex);
	for(auto it = guiPreviewSnapshots.begin(); it != guiPreviewSnapshots.end(); ++it)
	{
		if(
			*it
			&& (*it)->key == cacheKey
			&& (*it)->version == version
			&& (*it)->generatedPaths == generatedPaths
			&& (*it)->frameCount == normalizedFrameCount
		)
		{
			auto existing = *it;
			guiPreviewSnapshots.erase(it);
			if(published != nullptr)
				*published = existing;
			guiPreviewSnapshots.push_back(std::move(existing));
			return version;
		}
	}

	auto snapshot = std::make_shared<GuiPreviewSnapshot>();
	snapshot->key = cacheKey;
	snapshot->resourceId = id;
	snapshot->version = version;
	snapshot->isAnimation = resource.getType() == EResType::ANIMATION;
	snapshot->frameCount = normalizedFrameCount;
	snapshot->originalSize = originalSize;
	snapshot->generatedSize = generatedSize;
	snapshot->generatedFactor = generatedFactor;
	snapshot->sourceData = sourceData;
	snapshot->frameReferences = frameReferences;
	snapshot->firstFrame = firstFrame;
	snapshot->generatedPaths = generatedPaths;
	if(published != nullptr)
		*published = snapshot;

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

	QImage firstFrame;
	for(const QImage & frame : guiPreviewFrames)
	{
		if(!frame.isNull())
		{
			firstFrame = frame;
			break;
		}
	}

	return publishGuiPreviewSnapshot(
		cacheKey,
		resource,
		originalSize,
		generatedSize,
		guiPreviewGeneratedFactor,
		guiPreviewSourceData,
		guiPreviewFrameReferences,
		firstFrame,
		static_cast<int>(guiPreviewFrames.size()),
		guiPreviewGeneratedPaths
	);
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
	const QJsonObject detail = guiResourceDetailOffThread(
		{
			{"mod", mod},
			{"config", config},
			{"id", id},
		},
		detailStatus,
		&snapshot,
		false
	);
	if(detailStatus != 200)
	{
		status = detailStatus;
		error = detail.value("error").toString();
		return {};
	}
	if(!snapshot)
	{
		status = 422;
		error = tr("Preview is unavailable.");
		return {};
	}
	status = 200;
	error.clear();
	return snapshot;
}

QJsonObject HighResModDialog::guiResourceDetailOffThread(
	const QJsonObject & payload,
	int & status,
	std::shared_ptr<GuiPreviewSnapshot> * publishedSnapshot,
	bool includePreviewDataUrl
)
{
	struct DetailSnapshot
	{
		bool foundContext = false;
		bool foundResource = false;
		bool isDuplicate = false;
		HighResResourceModel::DuplicateResource duplicate;
		QString currentSourceId;
		QString currentConfigName;
		QString resolvedMod;
		QString resolvedConfig;
		QString sourceModId;
		QString sourceDirectory;
		ResourcePath resource;
		QString id;
		QString key;
		std::shared_ptr<CResourceHandler> sourceFs;
		const ISimpleResourceLoader * loader = nullptr;
		HighResModGenerator::ResourceInfo cachedInfo;
		HighResModGenerator::EAlgorithm algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
		QString outputModPath;
		std::vector<HighResGeneration::ResourceSourceLocation> sourceLocations;
		std::optional<quint8> cachedGeneratedMask;
		qint64 cachedGeneratedUpdatedAt = 0;
		bool animation = false;
		QJsonObject seedState;
		QJsonObject refineState;
		QJsonObject edgeFeatherState;
		QString reference;
		bool selected = false;
		bool excluded = false;
		bool unavailable = false;
	};

	DetailSnapshot snap;
	const QString requestedId = payload.value("id").toString();
	const QString requestedSourceId = normalizedGuiSourceId(payload.value("mod").toString());
	const QString payloadConfig = payload.value("config").toString().trimmed();

	if(!invokeOnDialogThread(this, [&, this]()
	{
		snap.currentSourceId = normalizedGuiSourceId(selectedSourceModId());
		snap.currentConfigName = selectedConfigName();
		const QString requestedConfig = payloadConfig.isEmpty()
			? snap.currentConfigName
			: sourceConfigName(payloadConfig);

		const HighResResourceModel * model = nullptr;
		if(
			requestedSourceId.compare(snap.currentSourceId, Qt::CaseInsensitive) == 0
			&& requestedConfig.compare(snap.currentConfigName, Qt::CaseInsensitive) == 0
		)
		{
			snap.foundContext = true;
			snap.resolvedMod = snap.currentSourceId;
			snap.resolvedConfig = snap.currentConfigName;
			snap.sourceModId = activeSourceModId;
			snap.sourceDirectory = activeSourceDirectory;
			snap.sourceFs = sourceFilesystem;
			model = resourceModel.get();
		}
		else
		{
			const auto ctxIt = webSourceContexts.find(
				webSourceContextKey(requestedSourceId, requestedConfig)
			);
			if(ctxIt != webSourceContexts.end() && ctxIt->second.resourceModel)
			{
				snap.foundContext = true;
				snap.resolvedMod = ctxIt->second.sourceId;
				snap.resolvedConfig = sourceConfigName(ctxIt->second.configName);
				snap.sourceModId = ctxIt->second.sourceModId;
				snap.sourceDirectory = ctxIt->second.sourceDirectory;
				snap.sourceFs = ctxIt->second.sourceFilesystem;
				model = ctxIt->second.resourceModel.get();
			}
		}

		if(!snap.foundContext || model == nullptr)
			return;

		snap.loader = snap.sourceFs
			? snap.sourceFs->getLoader(ModScope::scopeBuiltin())
			: CResourceHandler::get(ModScope::scopeBuiltin());

		for(const auto & [category, resources] : model->resourceCatalog)
		{
			Q_UNUSED(category);
			for(const ResourcePath & candidate : resources)
			{
				if(resourceWebId(candidate) == requestedId)
				{
					snap.foundResource = true;
					snap.resource = candidate;
					break;
				}
			}
			if(snap.foundResource)
				break;
		}
		if(!snap.foundResource)
		{
			const auto dupIt = model->duplicateResourceLookup.constFind(requestedId);
			if(
				dupIt != model->duplicateResourceLookup.constEnd()
				&& dupIt.value() >= 0
				&& dupIt.value() < static_cast<int>(model->duplicateResources.size())
			)
			{
				snap.foundResource = true;
				snap.isDuplicate = true;
				snap.duplicate = model->duplicateResources[static_cast<size_t>(dupIt.value())];
				snap.resource = snap.duplicate.resource;
				snap.id = snap.duplicate.id;
				snap.key = snap.duplicate.id;
				snap.cachedInfo = model->duplicateInfoCache.value(snap.id);
				snap.animation = model->animationForResource(snap.resource);
				snap.excluded = true;
			}
			return;
		}

		snap.id = resourceWebId(snap.resource);
		snap.key = resourceCacheKey(snap.resource);
		snap.cachedInfo = model->resourceInfoCache.value(snap.key);
		snap.algorithm = model->algorithmForResource(snap.resource);
		snap.outputModPath = generatedModPathForContext(
			snap.sourceModId,
			snap.sourceDirectory,
			snap.resolvedConfig,
			snap.algorithm
		);
		const auto srcIt = model->resourceSources.find(snap.resource);
		if(srcIt != model->resourceSources.end())
			snap.sourceLocations = srcIt->second;
		const auto maskIt = model->generatedScaleMasks.constFind(snap.key);
		if(maskIt != model->generatedScaleMasks.constEnd())
		{
			snap.cachedGeneratedMask = maskIt.value();
			snap.cachedGeneratedUpdatedAt =
				model->generatedUpdatedAtMs.value(snap.key, 0);
		}
		snap.animation = model->animationForResource(snap.resource);
		snap.seedState = serializeResourceSeedConfig(
			model->seedConfigForResource(snap.resource)
		);
		snap.refineState = serializeResourceRefineConfig(
			model->refineConfigForResource(snap.resource)
		);
		snap.edgeFeatherState = serializeResourceEdgeFeatherConfig(
			model->edgeFeatherConfigForResource(snap.resource)
		);
		snap.reference = model->resourceReferences.value(snap.key);
		snap.selected = model->selectedResourceKeys.contains(snap.key);
		snap.excluded = model->generationExcludedResourceKeys.contains(snap.key);
		snap.unavailable = model->unavailableResourceKeys.contains(snap.key);
	}))
	{
		status = 503;
		return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
	}

	if(!snap.foundContext)
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", snap.currentSourceId},
			{"config", snap.currentConfigName},
		};
	}
	if(!snap.foundResource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}

	const QString cacheKey = webSourceContextKey(
		snap.resolvedMod,
		snap.resolvedConfig
	) + QLatin1Char('|') + snap.id;

	HighResModGenerator::ResourceInfo info = snap.cachedInfo;
	QByteArray sourceData;
	std::vector<HighResModGenerator::ResourceFrameReference> frameReferences;
	QImage firstFrame;
	int frameCount = 1;
	bool infoUpdated = false;

	const auto existingSnapshot = lookupGuiPreviewSnapshot(cacheKey);
	if(existingSnapshot && !existingSnapshot->sourceData.isEmpty())
	{
		sourceData = existingSnapshot->sourceData;
		frameReferences = existingSnapshot->frameReferences;
		firstFrame = existingSnapshot->firstFrame;
		frameCount = existingSnapshot->frameCount;
		if(!info.dimensions.isValid())
			info.dimensions = existingSnapshot->originalSize;
		if(info.frameCount <= 0)
			info.frameCount = frameCount;
		if(info.byteSize <= 0)
			info.byteSize = sourceData.size();
	}
	else
	{
		const ISimpleResourceLoader * effectiveLoader = snap.isDuplicate
			? findProviderForSource(
				snap.loader,
				snap.resource,
				snap.duplicate.sourcePath,
				snap.duplicate.sourceEntry
			)
			: snap.loader;
		HighResModGenerator::ResourceInfo snapshotInfo;
		if(HighResModGenerator::loadResourcePreviewSnapshot(
			   snap.resource,
			   sourceData,
			   snapshotInfo,
			   frameReferences,
			   firstFrame,
			   effectiveLoader
		   ))
		{
			info = snapshotInfo;
			frameCount = std::max<int>(
				1,
				info.animation
					? static_cast<int>(frameReferences.size())
					: 1
			);
			info.frameCount = frameCount;
			infoUpdated = true;
		}
		else
		{
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(
				   snap.resource,
				   inspected,
				   effectiveLoader
			   ))
			{
				info = inspected;
				infoUpdated = true;
			}
			frameCount = std::max(1, info.frameCount);
			info.frameCount = frameCount;
		}
	}

	quint8 generatedMask = 0;
	qint64 generatedMaskUpdatedAt = snap.cachedGeneratedUpdatedAt;
	bool maskComputed = false;
	std::vector<int> generatedScales;
	QJsonArray generatedScaleArray;
	HighResModGenerator::GeneratedResourceInfo generated;
	QStringList generatedPaths;
	QSize firstGeneratedSize;
	int generatedFactor = 1;
	HighResModGenerator::ResourceInfo conflictInfo;
	if(snap.isDuplicate)
	{
		const ISimpleResourceLoader * conflictLoader = findProviderForSource(
			snap.loader,
			snap.resource,
			snap.duplicate.conflictSourcePath,
			snap.duplicate.conflictEntry
		);
		HighResModGenerator::inspectResource(
			snap.resource,
			conflictInfo,
			conflictLoader != nullptr ? conflictLoader : snap.loader
		);
	}
	if(!snap.isDuplicate)
	{
		if(snap.cachedGeneratedMask.has_value())
		{
			generatedMask = *snap.cachedGeneratedMask;
		}
		else
		{
			HighResModGenerator::ResourceGenerationStatusQuery query;
			query.resource = snap.resource;
			query.outputModPath = snap.outputModPath;
			query.algorithm = snap.algorithm;
			query.sourceLocations = snap.sourceLocations;
			const std::vector<int> supportedScales(
				HighResModGenerator::supportedScales.begin(),
				HighResModGenerator::supportedScales.end()
			);
			const auto statuses = HighResModGenerator::generatedResourceStatuses(
				{query},
				supportedScales
			);
			const auto computed = statuses.find(snap.resource);
			if(computed != statuses.end())
			{
				generatedMask = computed->second.scaleMask;
				generatedMaskUpdatedAt = computed->second.updatedAtMs;
			}
			maskComputed = true;
		}

		for(const int scale : HighResModGenerator::supportedScales)
		{
			if(generatedMask & (1u << scale))
			{
				generatedScales.push_back(scale);
				generatedScaleArray.append(scale);
			}
		}
		generated = HighResModGenerator::generatedResourceInfo(
			snap.resource,
			snap.algorithm,
			generatedScales,
			true,
			snap.outputModPath
		);
		generatedPaths = generatedPreviewPaths(
			snap.resource,
			generated,
			&frameReferences
		);
		for(const QString & path : generatedPaths)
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
				generatedFactor = std::max(
					2,
					qRound(
						static_cast<double>(generatedSize.width())
						/ info.dimensions.width()
					)
				);
			}
			break;
		}
	}

	const QString previewVersion = publishGuiPreviewSnapshot(
		cacheKey,
		snap.resource,
		info.dimensions,
		firstGeneratedSize,
		generatedFactor,
		sourceData,
		frameReferences,
		firstFrame,
		frameCount,
		generatedPaths,
		publishedSnapshot,
		snap.id
	);

	if(infoUpdated || maskComputed)
	{
		QMetaObject::invokeMethod(
			this,
			[
				this,
				resolvedMod = snap.resolvedMod,
				resolvedConfig = snap.resolvedConfig,
				key = snap.key,
				isDuplicate = snap.isDuplicate,
				info,
				infoUpdated,
				maskComputed,
				generatedMask,
				generatedMaskUpdatedAt
			]()
			{
				HighResResourceModel * targetModel = nullptr;
				const QString currentMod = normalizedGuiSourceId(selectedSourceModId());
				const QString currentCfg = selectedConfigName();
				if(
					resolvedMod.compare(currentMod, Qt::CaseInsensitive) == 0
					&& resolvedConfig.compare(currentCfg, Qt::CaseInsensitive) == 0
				)
				{
					targetModel = resourceModel.get();
				}
				else
				{
					const auto it = webSourceContexts.find(
						webSourceContextKey(resolvedMod, resolvedConfig)
					);
					if(it != webSourceContexts.end())
						targetModel = it->second.resourceModel.get();
				}
				if(targetModel == nullptr)
					return;
				if(infoUpdated)
				{
					if(isDuplicate)
						targetModel->duplicateInfoCache.insert(key, info);
					else
						targetModel->resourceInfoCache.insert(key, info);
				}
				if(!isDuplicate && maskComputed && !targetModel->generatedScaleMasks.contains(key))
				{
					targetModel->generatedScaleMasks.insert(key, generatedMask);
					if(generatedMaskUpdatedAt > 0)
						targetModel->generatedUpdatedAtMs.insert(key, generatedMaskUpdatedAt);
				}
			},
			Qt::QueuedConnection
		);
	}

	QString sourceEntry;
	QString sourcePath;
	if(snap.isDuplicate)
	{
		sourcePath = snap.duplicate.displayPath;
		sourceEntry = snap.duplicate.sourceEntry.isEmpty()
			? QStringLiteral("-")
			: snap.duplicate.sourceEntry;
	}
	else
	{
		std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> singleSource;
		if(!snap.sourceLocations.empty())
			singleSource.emplace(snap.resource, snap.sourceLocations);
		sourcePath = sourcePathForResource(
			singleSource,
			snap.resource,
			snap.sourceModId.isEmpty(),
			&sourceEntry,
			snap.loader
		);
	}
	const int effectiveFrameCount = std::max<int>(
		1,
		info.frameCount > 0 ? info.frameCount : frameCount
	);
	const qint64 generatedUpdatedAt = generated.updatedAtMs > 0
		? generated.updatedAtMs
		: (generatedMask != 0 ? generatedMaskUpdatedAt : 0);

	status = 200;
	QJsonObject response{
		{"ok", true},
		{"id", snap.id},
		{
			"name",
			snap.isDuplicate
				? snap.duplicate.fileName
				: QFileInfo(QString::fromStdString(
					  snap.resource.getOriginalName()
				  )).fileName()
		},
		{
			"path",
			snap.isDuplicate
				? snap.duplicate.displayPath
				: QString::fromStdString(snap.resource.getOriginalName())
		},
		{"resourcePath", QString::fromStdString(snap.resource.getOriginalName())},
		{"duplicate", snap.isDuplicate},
		{
			"diffLevel",
			snap.isDuplicate
				? HighResGeneration::duplicateDiffLevelKey(snap.duplicate.diffLevel)
				: QString()
		},
		{"conflictPath", snap.isDuplicate ? snap.duplicate.conflictPath : QString()},
		{"conflictResourceId", snap.isDuplicate ? snap.duplicate.conflictResourceId : QString()},
		{"conflictWidth", snap.isDuplicate && conflictInfo.dimensions.isValid() ? conflictInfo.dimensions.width() : 0},
		{"conflictHeight", snap.isDuplicate && conflictInfo.dimensions.isValid() ? conflictInfo.dimensions.height() : 0},
		{"conflictFrameCount", snap.isDuplicate ? std::max(1, conflictInfo.frameCount) : 0},
		{"conflictSize", snap.isDuplicate ? static_cast<double>(conflictInfo.byteSize) : 0.0},
		{"width", info.dimensions.width()},
		{"height", info.dimensions.height()},
		{"frameCount", effectiveFrameCount},
		{"size", static_cast<double>(info.byteSize)},
		{"isDef", snap.resource.getType() == EResType::ANIMATION},
		{"animation", snap.animation},
		{"defaultSeed", HighResGeneration::defaultSeedVr2Seed},
		{"seed", snap.seedState.value("seed")},
		{"frameSeeds", snap.seedState.value("frameSeeds")},
		{"defaultRefineSeed", defaultRefineSeedValue},
		{"refine", snap.refineState.value("refine")},
		{"frameRefines", snap.refineState.value("frameRefines")},
		{"edgeFeather", snap.edgeFeatherState.value("edgeFeather")},
		{"frameEdgeFeathers", snap.edgeFeatherState.value("frameEdgeFeathers")},
		{"sourcePath", sourcePath},
		{"sourceEntry", sourceEntry},
		{"reference", snap.reference},
		{"generated", generated.generated},
		{
			"generatedUpdatedAt",
			generatedUpdatedAt > 0
				? QJsonValue(generatedUpdatedAt)
				: QJsonValue(QJsonValue::Null)
		},
		{"generatedScales", generatedScaleArray},
		{"generatedFactor", generatedFactor},
		{"generatedWidth", firstGeneratedSize.isValid() ? firstGeneratedSize.width() : 0},
		{"generatedHeight", firstGeneratedSize.isValid() ? firstGeneratedSize.height() : 0},
		{"previewVersion", previewVersion},
		{"selected", snap.selected},
		{"excluded", snap.excluded},
		{"unavailable", snap.unavailable},
	};
	if(includePreviewDataUrl)
		response["preview"] = imageDataUrl(firstFrame);
	return response;
}

QJsonObject HighResModDialog::guiResourceMetadataOffThread(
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

	struct MetadataRequestItem
	{
		QString id;
		QString key;
		ResourcePath resource;
		bool isDuplicate = false;
		QString sourcePath;
		QString sourceEntry;
		HighResModGenerator::ResourceInfo info;
		bool cached = false;
	};
	struct MetadataSnapshot
	{
		bool foundContext = false;
		QString currentSourceId;
		QString currentConfigName;
		QString resolvedMod;
		QString resolvedConfig;
		std::shared_ptr<CResourceHandler> sourceFs;
		const ISimpleResourceLoader * loader = nullptr;
		std::vector<MetadataRequestItem> items;
	};

	MetadataSnapshot snap;
	const QString requestedSourceId = normalizedGuiSourceId(payload.value("mod").toString());
	const QString payloadConfig = payload.value("config").toString().trimmed();

	if(!invokeOnDialogThread(this, [&, this]()
	{
		snap.currentSourceId = normalizedGuiSourceId(selectedSourceModId());
		snap.currentConfigName = selectedConfigName();
		const QString requestedConfig = payloadConfig.isEmpty()
			? snap.currentConfigName
			: sourceConfigName(payloadConfig);

		const HighResResourceModel * model = nullptr;
		if(
			requestedSourceId.compare(snap.currentSourceId, Qt::CaseInsensitive) == 0
			&& requestedConfig.compare(snap.currentConfigName, Qt::CaseInsensitive) == 0
		)
		{
			snap.foundContext = true;
			snap.resolvedMod = snap.currentSourceId;
			snap.resolvedConfig = snap.currentConfigName;
			snap.sourceFs = sourceFilesystem;
			model = resourceModel.get();
		}
		else
		{
			const auto ctxIt = webSourceContexts.find(
				webSourceContextKey(requestedSourceId, requestedConfig)
			);
			if(ctxIt != webSourceContexts.end() && ctxIt->second.resourceModel)
			{
				snap.foundContext = true;
				snap.resolvedMod = ctxIt->second.sourceId;
				snap.resolvedConfig = sourceConfigName(ctxIt->second.configName);
				snap.sourceFs = ctxIt->second.sourceFilesystem;
				model = ctxIt->second.resourceModel.get();
			}
		}

		if(!snap.foundContext || model == nullptr)
			return;

		snap.loader = snap.sourceFs
			? snap.sourceFs->getLoader(ModScope::scopeBuiltin())
			: CResourceHandler::get(ModScope::scopeBuiltin());

		QHash<QString, ResourcePath> lookup;
		for(const auto & [category, categoryResources] : model->resourceCatalog)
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
			const auto found = lookup.constFind(id);
			if(found != lookup.constEnd())
			{
				seen.insert(id);
				MetadataRequestItem item;
				item.id = id;
				item.resource = found.value();
				item.key = resourceCacheKey(item.resource);
				const auto cached = model->resourceInfoCache.constFind(item.key);
				if(cached != model->resourceInfoCache.constEnd())
				{
					item.info = cached.value();
					item.cached = true;
				}
				snap.items.push_back(std::move(item));
				continue;
			}
			const auto dupFound = model->duplicateResourceLookup.constFind(id);
			if(
				dupFound != model->duplicateResourceLookup.constEnd()
				&& dupFound.value() >= 0
				&& dupFound.value() < static_cast<int>(model->duplicateResources.size())
			)
			{
				seen.insert(id);
				const auto & dup = model->duplicateResources[static_cast<size_t>(dupFound.value())];
				MetadataRequestItem item;
				item.id = id;
				item.key = dup.id;
				item.resource = dup.resource;
				item.isDuplicate = true;
				item.sourcePath = dup.sourcePath;
				item.sourceEntry = dup.sourceEntry;
				const auto cached = model->duplicateInfoCache.constFind(item.key);
				if(cached != model->duplicateInfoCache.constEnd())
				{
					item.info = cached.value();
					item.cached = true;
				}
				snap.items.push_back(std::move(item));
			}
		}
	}))
	{
		status = 503;
		return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
	}

	if(!snap.foundContext)
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", snap.currentSourceId},
			{"config", snap.currentConfigName},
		};
	}

	struct NewlyInspectedMetadata
	{
		QString key;
		bool isDuplicate = false;
		HighResModGenerator::ResourceInfo info;
	};
	QVector<NewlyInspectedMetadata> newlyInspected;
	QJsonArray result;
	for(MetadataRequestItem & item : snap.items)
	{
		if(!item.cached)
		{
			const ISimpleResourceLoader * itemLoader = item.isDuplicate
				? findProviderForSource(
					snap.loader,
					item.resource,
					item.sourcePath,
					item.sourceEntry
				)
				: snap.loader;
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(
				   item.resource,
				   inspected,
				   itemLoader
			   ))
			{
				item.info = inspected;
				newlyInspected.push_back({item.key, item.isDuplicate, inspected});
			}
		}
		const bool available = item.info.dimensions.isValid();
		result.append(QJsonObject{
			{"id", item.id},
			{"available", available},
			{"width", available ? item.info.dimensions.width() : 0},
			{"height", available ? item.info.dimensions.height() : 0},
			{"frameCount", available ? std::max(1, item.info.frameCount) : 0},
		});
	}

	if(!newlyInspected.isEmpty())
	{
		QMetaObject::invokeMethod(
			this,
			[
				this,
				resolvedMod = snap.resolvedMod,
				resolvedConfig = snap.resolvedConfig,
				newlyInspected = std::move(newlyInspected)
			]()
			{
				HighResResourceModel * targetModel = nullptr;
				const QString currentMod = normalizedGuiSourceId(selectedSourceModId());
				const QString currentCfg = selectedConfigName();
				if(
					resolvedMod.compare(currentMod, Qt::CaseInsensitive) == 0
					&& resolvedConfig.compare(currentCfg, Qt::CaseInsensitive) == 0
				)
				{
					targetModel = resourceModel.get();
				}
				else
				{
					const auto it = webSourceContexts.find(
						webSourceContextKey(resolvedMod, resolvedConfig)
					);
					if(it != webSourceContexts.end())
						targetModel = it->second.resourceModel.get();
				}
				if(targetModel == nullptr)
					return;
				for(const auto & entry : newlyInspected)
				{
					if(entry.isDuplicate)
						targetModel->duplicateInfoCache.insert(entry.key, entry.info);
					else
						targetModel->resourceInfoCache.insert(entry.key, entry.info);
				}
			},
			Qt::QueuedConnection
		);
	}

	status = 200;
	return {
		{"ok", true},
		{"resources", result},
	};
}

QJsonObject HighResModDialog::guiPreviewOffThread(
	const QJsonObject & payload,
	int & status
)
{
	const QString mod = payload.value("mod").toString();
	const QString config = payload.value("config").toString();
	const QString id = payload.value("id").toString();
	const QString mode = normalizedPreviewMode(
		payload.value("mode").toString(QStringLiteral("original"))
	);
	int snapshotStatus = 200;
	QString snapshotError;
	const auto snapshot = ensureGuiPreviewSnapshot(
		mod,
		config,
		id,
		snapshotStatus,
		snapshotError
	);
	if(!snapshot)
	{
		status = snapshotStatus == 200 ? 404 : snapshotStatus;
		return {
			{"ok", false},
			{
				"error",
				snapshotError.isEmpty()
					? tr("Preview is unavailable.")
					: snapshotError
			},
		};
	}
	return snapshot->renderLegacyFramePayload(
		mode,
		payload.value("frame").toInt(0),
		status
	);
}

QJsonObject HighResModDialog::guiPreviewSequenceOffThread(
	const QJsonObject & payload,
	int & status
)
{
	const QString mod = payload.value("mod").toString();
	const QString config = payload.value("config").toString();
	const QString id = payload.value("id").toString();
	const QString mode = normalizedPreviewMode(
		payload.value("mode").toString(QStringLiteral("original"))
	);

	int snapshotStatus = 200;
	QString snapshotError;
	const auto snapshot = ensureGuiPreviewSnapshot(
		mod,
		config,
		id,
		snapshotStatus,
		snapshotError
	);
	if(!snapshot)
	{
		status = snapshotStatus == 200 ? 404 : snapshotStatus;
		return {
			{"ok", false},
			{
				"error",
				snapshotError.isEmpty()
					? tr("Preview is unavailable.")
					: snapshotError
			},
		};
	}

	int firstStatus = 200;
	const QJsonObject first = snapshot->renderLegacyFramePayload(
		mode,
		0,
		firstStatus
	);
	if(firstStatus != 200)
	{
		status = firstStatus;
		return first;
	}

	const int frameCount = std::max(1, snapshot->frameCount);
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

	if(frameCount > 1)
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

	status = 200;
	return {
		{"ok", true},
		{"id", snapshot->resourceId},
		{"mode", mode},
		{"frameCount", frameCount},
		{"width", first.value("width")},
		{"height", first.value("height")},
		{"generatedFactor", first.value("generatedFactor")},
		{"generatedAvailable", first.value("generatedAvailable")},
		{"frames", frames},
	};
}

QJsonObject HighResModDialog::guiAutoDetectAnimationsOffThread(
	const QJsonObject & payload,
	int & status
)
{
	struct DefEntry
	{
		ResourcePath resource;
		bool previousAnimation = false;
	};
	struct AutoDetectSnapshot
	{
		bool foundContext = false;
		bool locked = false;
		QString currentSourceId;
		QString currentConfigName;
		std::shared_ptr<CResourceHandler> sourceFs;
		const ISimpleResourceLoader * loader = nullptr;
		std::vector<DefEntry> entries;
	};

	AutoDetectSnapshot snap;
	const QString requestedSourceId = normalizedGuiSourceId(payload.value("mod").toString());
	const QString payloadConfig = payload.value("config").toString().trimmed();

	if(!invokeOnDialogThread(this, [&, this]()
	{
		snap.currentSourceId = normalizedGuiSourceId(selectedSourceModId());
		snap.currentConfigName = selectedConfigName();
		const QString requestedConfig = payloadConfig.isEmpty()
			? snap.currentConfigName
			: sourceConfigName(payloadConfig);

		const HighResResourceModel * model = nullptr;
		if(
			requestedSourceId.compare(snap.currentSourceId, Qt::CaseInsensitive) == 0
			&& requestedConfig.compare(snap.currentConfigName, Qt::CaseInsensitive) == 0
		)
		{
			snap.foundContext = true;
			snap.sourceFs = sourceFilesystem;
			model = resourceModel.get();
		}
		else
		{
			const auto ctxIt = webSourceContexts.find(
				webSourceContextKey(requestedSourceId, requestedConfig)
			);
			if(ctxIt != webSourceContexts.end() && ctxIt->second.resourceModel)
			{
				snap.foundContext = true;
				snap.sourceFs = ctxIt->second.sourceFilesystem;
				model = ctxIt->second.resourceModel.get();
			}
		}

		if(!snap.foundContext || model == nullptr)
			return;
		if(selectionLocked || sourceLoading || !model->treeReady)
		{
			snap.locked = true;
			return;
		}

		snap.loader = snap.sourceFs
			? snap.sourceFs->getLoader("root")
			: CResourceHandler::get();

		QSet<QString> seenKeys;
		for(const auto & [category, resources] : model->resourceCatalog)
		{
			Q_UNUSED(category);
			for(const ResourcePath & resource : resources)
			{
				if(resource.getType() != EResType::ANIMATION)
					continue;
				const QString key = resourceCacheKey(resource);
				if(seenKeys.contains(key))
					continue;
				seenKeys.insert(key);
				snap.entries.push_back({
					resource,
					model->animationForResource(resource),
				});
			}
		}
	}))
	{
		status = 503;
		return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
	}

	if(!snap.foundContext)
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", snap.currentSourceId},
			{"config", snap.currentConfigName},
		};
	}
	if(snap.locked)
	{
		status = 423;
		return {
			{"ok", false},
			{"error", tr("The resource tree is locked.")},
		};
	}

	std::sort(
		snap.entries.begin(),
		snap.entries.end(),
		[](const DefEntry & lhs, const DefEntry & rhs)
		{
			return resourceNameLess(
				lhs.resource.getOriginalName(),
				rhs.resource.getOriginalName()
			);
		}
	);

	DefAnimationAutoDetectResult detected;
	detected.totalDefCount = static_cast<int>(snap.entries.size());

	if(snap.loader != nullptr)
	{
		struct BatchItem
		{
			ResourcePath resource;
			bool previousAnimation = false;
			std::vector<unsigned char> bytes;
			HighResMvp::DefAnimationClassification classification;
			std::string error;
		};

		constexpr size_t batchSize = 64;
		const size_t hardwareThreads = std::max<size_t>(
			1,
			std::min<size_t>(std::thread::hardware_concurrency(), 8)
		);

		for(size_t offset = 0; offset < snap.entries.size(); offset += batchSize)
		{
			const size_t end = std::min(offset + batchSize, snap.entries.size());
			std::vector<BatchItem> batch;
			batch.reserve(end - offset);
			for(size_t index = offset; index < end; ++index)
			{
				const DefEntry & entry = snap.entries[index];
				const auto resourceStream = snap.loader->load(entry.resource);
				if(!resourceStream)
				{
					++detected.skippedCount;
					continue;
				}
				const auto rawData = resourceStream->readAll();
				if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
				{
					++detected.skippedCount;
					continue;
				}
				BatchItem item;
				item.resource = entry.resource;
				item.previousAnimation = entry.previousAnimation;
				item.bytes.assign(
					rawData.first.get(),
					rawData.first.get() + rawData.second
				);
				batch.push_back(std::move(item));
			}

			const size_t workerCount = std::min(hardwareThreads, batch.size());
			if(workerCount <= 1)
			{
				for(BatchItem & item : batch)
				{
					item.classification = HighResMvp::classifyDefAnimationFromMemory(
						item.bytes,
						item.error
					);
				}
			}
			else
			{
				std::atomic<size_t> nextIndex{0};
				std::vector<std::thread> workers;
				workers.reserve(workerCount);
				for(size_t worker = 0; worker < workerCount; ++worker)
				{
					workers.emplace_back([&batch, &nextIndex]()
					{
						while(true)
						{
							const size_t itemIndex = nextIndex.fetch_add(1);
							if(itemIndex >= batch.size())
								break;
							BatchItem & item = batch[itemIndex];
							item.classification = HighResMvp::classifyDefAnimationFromMemory(
								item.bytes,
								item.error
							);
						}
					});
				}
				for(std::thread & worker : workers)
					worker.join();
			}

			for(const BatchItem & item : batch)
			{
				if(item.classification.kind == HighResMvp::DefAnimationKind::INVALID)
				{
					++detected.skippedCount;
					continue;
				}
				++detected.classifiedCount;
				const bool detectedAnimation = item.classification.animation;
				if(detectedAnimation != item.previousAnimation)
				{
					DefAnimationAutoDetectChange change;
					change.resource = item.resource;
					change.previousAnimation = item.previousAnimation;
					change.animation = detectedAnimation;
					change.kind = QString::fromLatin1(
						HighResMvp::defAnimationKindName(item.classification.kind)
					);
					change.frameCount = static_cast<int>(item.classification.frameCount);
					change.groupCount = static_cast<int>(item.classification.groupCount);
					change.reason = QString::fromStdString(item.classification.reason);
					detected.changes.push_back(std::move(change));
				}
			}
		}
	}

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

QJsonObject HighResModDialog::guiBootstrapOffThread(
	const QJsonObject & payload,
	int & status
)
{
	const QString requestedSourceId = normalizedGuiSourceId(payload.value("mod").toString());
	const QString payloadConfig = payload.value("config").toString().trimmed();

	struct StatusPrimePlan
	{
		bool foundContext = false;
		QString currentSourceId;
		QString currentConfigName;
		QString resolvedMod;
		QString resolvedConfig;
		std::vector<HighResModGenerator::ResourceGenerationStatusQuery> queries;
	};

	StatusPrimePlan primePlan;
	if(!invokeOnDialogThread(this, [&, this]()
	{
		primePlan.currentSourceId = normalizedGuiSourceId(selectedSourceModId());
		primePlan.currentConfigName = selectedConfigName();
		const QString requestedConfig = payloadConfig.isEmpty()
			? primePlan.currentConfigName
			: sourceConfigName(payloadConfig);

		const HighResResourceModel * model = nullptr;
		QString sourceModId;
		QString sourceDirectory;
		if(
			requestedSourceId.compare(primePlan.currentSourceId, Qt::CaseInsensitive) == 0
			&& requestedConfig.compare(primePlan.currentConfigName, Qt::CaseInsensitive) == 0
		)
		{
			primePlan.foundContext = true;
			primePlan.resolvedMod = primePlan.currentSourceId;
			primePlan.resolvedConfig = primePlan.currentConfigName;
			sourceModId = activeSourceModId;
			sourceDirectory = activeSourceDirectory;
			model = resourceModel.get();
		}
		else
		{
			const auto ctxIt = webSourceContexts.find(
				webSourceContextKey(requestedSourceId, requestedConfig)
			);
			if(ctxIt != webSourceContexts.end() && ctxIt->second.resourceModel)
			{
				primePlan.foundContext = true;
				primePlan.resolvedMod = ctxIt->second.sourceId;
				primePlan.resolvedConfig = sourceConfigName(ctxIt->second.configName);
				sourceModId = ctxIt->second.sourceModId;
				sourceDirectory = ctxIt->second.sourceDirectory;
				model = ctxIt->second.resourceModel.get();
			}
		}

		if(!primePlan.foundContext || model == nullptr || model->generatedScaleCacheComplete)
			return;

		QSet<QString> seenResources;
		for(const auto & [category, resources] : model->resourceCatalog)
		{
			Q_UNUSED(category);
			for(const ResourcePath & resource : resources)
			{
				const QString key = resourceCacheKey(resource);
				if(seenResources.contains(key))
					continue;
				seenResources.insert(key);
				const auto algorithm = model->algorithmForResource(resource);
				HighResModGenerator::ResourceGenerationStatusQuery query;
				query.resource = resource;
				query.outputModPath = generatedModPathForContext(
					sourceModId,
					sourceDirectory,
					primePlan.resolvedConfig,
					algorithm
				);
				query.algorithm = algorithm;
				const auto srcIt = model->resourceSources.find(resource);
				if(srcIt != model->resourceSources.end())
					query.sourceLocations = srcIt->second;
				primePlan.queries.push_back(std::move(query));
			}
		}
	}))
	{
		status = 503;
		return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
	}

	if(!primePlan.foundContext)
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", primePlan.currentSourceId},
			{"config", primePlan.currentConfigName},
		};
	}

	std::map<ResourcePath, HighResModGenerator::ResourceGenerationStatus> computedStatuses;
	if(!primePlan.queries.empty())
	{
		const std::vector<int> supportedScales(
			HighResModGenerator::supportedScales.begin(),
			HighResModGenerator::supportedScales.end()
		);
		computedStatuses = HighResModGenerator::generatedResourceStatuses(
			primePlan.queries,
			supportedScales
		);
	}

	struct BootstrapSnapshot
	{
		bool foundContext = false;
		QString currentSourceId;
		QString currentConfigName;
		QString sourceId;
		QString sourceLabel;
		QString configName;
		QString treeRootName;
		std::vector<ResourcePath> treeRootFiles;
		std::vector<ResourceTreeGroup> treeGroups;
		QSet<QString> selectedResourceKeys;
		QSet<QString> generatedResourceKeys;
		QSet<QString> generationExcludedResourceKeys;
		QSet<QString> unavailableResourceKeys;
		QHash<QString, quint8> generatedScaleMasks;
		QHash<QString, qint64> generatedUpdatedAtMs;
		std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> resourceSources;
		std::vector<HighResResourceModel::DuplicateResource> duplicateResources;
		QHash<QString, HighResModGenerator::ResourceInfo> duplicateInfoCache;
		QHash<QString, QString> resourceReferences;
		QHash<QString, HighResModGenerator::ResourceInfo> resourceInfoCache;
		std::map<ResourcePath, HighResModGenerator::EAlgorithm> resourceAlgorithms;
		std::map<ResourcePath, bool> resourceAnimationOverrides;
		std::map<ResourcePath, HighResGeneration::ResourceSeedConfig> resourceSeedOverrides;
		std::map<ResourcePath, HighResGeneration::ResourcePostRefineConfig> resourceRefineOverrides;
		std::map<ResourcePath, HighResGeneration::ResourceEdgeFeatherOverrides> resourceEdgeFeatherOverrides;
		std::map<ResourcePath, HighResGeneration::ResourceProcessingConfig> resourceProcessingOverrides;
		std::map<ResourcePath, QString> resourceProcessingProfileNames;
		std::vector<HighResResourceModel::ProcessingProfile> processingProfiles;
		QString processingDirectory;
		QHash<QString, QSet<QString>> mappingNamesByResource;
		std::vector<int> scales;
		QJsonObject generationState;
		QVector<HighResSchemeManager::Status> schemeStatuses;
		QString workerPath;
		QString language;
	};

	BootstrapSnapshot snap;
	if(!invokeOnDialogThread(this, [&, this]()
	{
		snap.currentSourceId = normalizedGuiSourceId(selectedSourceModId());
		snap.currentConfigName = selectedConfigName();
		const QString requestedConfig = payloadConfig.isEmpty()
			? snap.currentConfigName
			: sourceConfigName(payloadConfig);

		HighResResourceModel * model = nullptr;
		const HighResUi::HighResMappingModel * mappings = nullptr;
		if(
			requestedSourceId.compare(snap.currentSourceId, Qt::CaseInsensitive) == 0
			&& requestedConfig.compare(snap.currentConfigName, Qt::CaseInsensitive) == 0
		)
		{
			snap.foundContext = true;
			snap.sourceId = snap.currentSourceId;
			snap.configName = snap.currentConfigName;
			snap.sourceLabel = activeSourceLabel.isEmpty()
				? sourceModCombo->currentText()
				: activeSourceLabel;
			model = resourceModel.get();
			mappings = mappingModel.get();
		}
		else
		{
			const auto ctxIt = webSourceContexts.find(
				webSourceContextKey(requestedSourceId, requestedConfig)
			);
			if(ctxIt != webSourceContexts.end() && ctxIt->second.resourceModel)
			{
				snap.foundContext = true;
				snap.sourceId = ctxIt->second.sourceId;
				snap.configName = sourceConfigName(ctxIt->second.configName);
				snap.sourceLabel = ctxIt->second.sourceLabel;
				model = ctxIt->second.resourceModel.get();
				mappings = ctxIt->second.mappingModel.get();
			}
		}

		if(!snap.foundContext || model == nullptr)
			return;

		if(!computedStatuses.empty() && !model->generatedScaleCacheComplete)
		{
			model->generatedScaleMasks.clear();
			model->generatedUpdatedAtMs.clear();
			for(const auto & [resource, resourceStatus] : computedStatuses)
			{
				const QString key = resourceCacheKey(resource);
				model->generatedScaleMasks.insert(key, resourceStatus.scaleMask);
				if(resourceStatus.updatedAtMs > 0)
					model->generatedUpdatedAtMs.insert(key, resourceStatus.updatedAtMs);
			}
			model->generatedScaleCacheComplete = true;
		}

		snap.treeRootName = model->resourceTreeRootName;
		snap.treeRootFiles = model->resourceTreeRootFiles;
		snap.treeGroups = model->resourceTreeGroups;
		snap.selectedResourceKeys = model->selectedResourceKeys;
		snap.generatedResourceKeys = model->generatedResourceKeys;
		snap.generationExcludedResourceKeys = model->generationExcludedResourceKeys;
		snap.unavailableResourceKeys = model->unavailableResourceKeys;
		snap.generatedScaleMasks = model->generatedScaleMasks;
		snap.generatedUpdatedAtMs = model->generatedUpdatedAtMs;
		snap.resourceSources = model->resourceSources;
		snap.duplicateResources = model->duplicateResources;
		snap.duplicateInfoCache = model->duplicateInfoCache;
		snap.resourceReferences = model->resourceReferences;
		snap.resourceInfoCache = model->resourceInfoCache;
		snap.resourceAlgorithms = model->resourceAlgorithms;
		snap.resourceAnimationOverrides = model->resourceAnimationOverrides;
		snap.resourceSeedOverrides = model->resourceSeedOverrides;
		snap.resourceRefineOverrides = model->resourceRefineOverrides;
		snap.resourceEdgeFeatherOverrides = model->resourceEdgeFeatherOverrides;
		snap.resourceProcessingOverrides = model->resourceProcessingOverrides;
		snap.resourceProcessingProfileNames = model->resourceProcessingProfileNames;
		snap.processingProfiles = model->processingProfiles;
		snap.processingDirectory = sourceConfigProcessingDirectory(
			snap.sourceId,
			snap.configName
		);
		if(mappings != nullptr)
		{
			for(const HighResMappingGroup & group : mappings->groups())
			{
				for(const HighResMappingDefinition & mapping : group.mappings)
				{
					const QString mappingName = configuredMappingNameForWeb(mapping);
					if(!mappingName.isEmpty())
					{
						snap.mappingNamesByResource[resourceCacheKey(mapping.target)]
							.insert(mappingName);
					}
				}
			}
		}
		snap.scales = selectedScales();
		snap.generationState = guiGenerationState();
		snap.schemeStatuses = schemeManager->statuses();
		snap.workerPath = generationController->state.workerExecutablePath;
		snap.language = HighResLocalization::currentState().languageId;
	}))
	{
		status = 503;
		return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
	}

	if(!snap.foundContext)
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", snap.currentSourceId},
			{"config", snap.currentConfigName},
		};
	}

	struct Counts
	{
		int total = 0;
		int generated = 0;
		int selected = 0;
		int selectable = 0;
		int excluded = 0;
		int unavailable = 0;

		void add(const Counts & other)
		{
			total += other.total;
			generated += other.generated;
			selected += other.selected;
			selectable += other.selectable;
			excluded += other.excluded;
			unavailable += other.unavailable;
		}
	};
	struct FolderResult
	{
		QJsonObject json;
		Counts counts;
	};

	QHash<QString, ResourcePath> resources;
	const auto countFiles = [&snap](const std::vector<ResourcePath> & files)
	{
		Counts result;
		for(const ResourcePath & resource : files)
		{
			const QString key = resourceCacheKey(resource);
			const bool generated = snap.generatedResourceKeys.contains(key);
			const bool excluded = snap.generationExcludedResourceKeys.contains(key);
			const bool unavailable = snap.unavailableResourceKeys.contains(key);
			const bool selectable = !generated && !excluded && !unavailable;
			++result.total;
			result.generated += generated ? 1 : 0;
			result.excluded += excluded ? 1 : 0;
			result.unavailable += unavailable ? 1 : 0;
			result.selectable += selectable ? 1 : 0;
			result.selected +=
				selectable && snap.selectedResourceKeys.contains(key) ? 1 : 0;
		}
		return result;
	};
	const auto fileIds = [&resources](const std::vector<ResourcePath> & files)
	{
		QJsonArray result;
		for(const ResourcePath & resource : files)
		{
			const QString id = resourceWebId(resource);
			resources.insert(id, resource);
			result.append(id);
		}
		return result;
	};

	std::function<FolderResult(
		const ResourceTreeFolder &,
		const QString &,
		int,
		const QJsonArray &
	)> folderJson;
	folderJson = [&](
		const ResourceTreeFolder & folder,
		const QString & id,
		int groupIndex,
		const QJsonArray & parentPath
	)
	{
		QJsonArray children;
		Counts counts = countFiles(folder.files);
		for(int index = 0; index < static_cast<int>(folder.children.size()); ++index)
		{
			const ResourceTreeFolder & child = folder.children[index];
			QJsonArray childPath = parentPath;
			childPath.append(index);
			FolderResult childResult = folderJson(
				child,
				id + QLatin1Char('-') + QString::number(index),
				groupIndex,
				childPath
			);
			counts.add(childResult.counts);
			children.append(childResult.json);
		}
		QJsonObject json{
			{"id", id},
			{"name", folder.name},
			{"groupIndex", groupIndex},
			{"path", parentPath},
			{"fileIds", fileIds(folder.files)},
			{"totalCount", counts.total},
			{"generatedCount", counts.generated},
			{"selectedCount", counts.selected},
			{"selectableCount", counts.selectable},
			{"excludedCount", counts.excluded},
			{"unavailableCount", counts.unavailable},
			{"algorithm", folder.skipGeneration ? QStringLiteral("none") : algorithmTreeKey(folder.algorithm)},
			{"skipGeneration", folder.skipGeneration},
			{"marked", folder.marked},
			{"children", children},
		};
		if(folder.processing.has_value())
		{
			json["processing"] = QJsonObject{
				{"quantization", QJsonObject{
					{"mode", folder.processing->quantizationMode},
					{"bits", folder.processing->quantizationBits},
				}},
				{"denoise", QJsonObject{
					{"enabled", folder.processing->denoiseEnabled},
					{"radius", folder.processing->denoiseRadius},
					{"spatialSigma", std::round(folder.processing->denoiseSpatialSigma * 100.0) / 100.0},
					{"colorSigma", std::round(folder.processing->denoiseColorSigma * 100.0) / 100.0},
				}},
			};
		}
		if(!folder.processingProfileName.isEmpty())
			json["processingProfile"] = folder.processingProfileName;
		return FolderResult{std::move(json), counts};
	};

	QJsonArray groups;
	for(int groupIndex = 0; groupIndex < static_cast<int>(snap.treeGroups.size()); ++groupIndex)
	{
		const ResourceTreeGroup & group = snap.treeGroups[groupIndex];
		QJsonArray children;
		Counts counts = countFiles(group.files);
		for(int folderIndex = 0; folderIndex < static_cast<int>(group.folders.size()); ++folderIndex)
		{
			FolderResult child = folderJson(
				group.folders[folderIndex],
				QStringLiteral("g%1-%2").arg(groupIndex).arg(folderIndex),
				groupIndex,
				QJsonArray{folderIndex}
			);
			counts.add(child.counts);
			children.append(child.json);
		}
		if(group.virtualGroup)
		{
			QJsonArray visualDiffIds;
			QJsonArray pixelEqualIds;
			QJsonArray identicalIds;
			QJsonArray unknownIds;
			for(const auto & dup : snap.duplicateResources)
			{
				switch(dup.diffLevel)
				{
					case HighResModGenerator::EDuplicateDiffLevel::VISUAL_DIFF:
						visualDiffIds.append(dup.id);
						break;
					case HighResModGenerator::EDuplicateDiffLevel::PIXEL_EQUAL:
						pixelEqualIds.append(dup.id);
						break;
					case HighResModGenerator::EDuplicateDiffLevel::IDENTICAL:
						identicalIds.append(dup.id);
						break;
					case HighResModGenerator::EDuplicateDiffLevel::UNKNOWN:
					default:
						unknownIds.append(dup.id);
						break;
				}
			}

			const auto makeDuplicateTierNode = [groupIndex](
				const QString & suffix,
				const QString & name,
				const QString & diffLevelKey,
				const QJsonArray & ids
			)
			{
				const int count = static_cast<int>(ids.size());
				return QJsonObject{
					{"id", QStringLiteral("g%1-duplicates-%2").arg(groupIndex).arg(suffix)},
					{"name", name},
					{"groupIndex", groupIndex},
					{"path", QJsonArray()},
					{"fileIds", ids},
					{"totalCount", count},
					{"generatedCount", 0},
					{"selectedCount", 0},
					{"selectableCount", 0},
					{"excludedCount", count},
					{"unavailableCount", 0},
					{"algorithm", QStringLiteral("none")},
					{"skipGeneration", true},
					{"virtualGroup", true},
					{"duplicateNode", true},
					{"duplicateDiffLevel", diffLevelKey},
					{"marked", false},
					{"children", QJsonArray()},
				};
			};

			QJsonArray duplicateTierChildren;
			duplicateTierChildren.append(makeDuplicateTierNode(
				QStringLiteral("visual-diff"),
				QStringLiteral("画面不同"),
				QStringLiteral("visual-diff"),
				visualDiffIds
			));
			duplicateTierChildren.append(makeDuplicateTierNode(
				QStringLiteral("pixel-equal"),
				QStringLiteral("视觉等价"),
				QStringLiteral("pixel-equal"),
				pixelEqualIds
			));
			duplicateTierChildren.append(makeDuplicateTierNode(
				QStringLiteral("identical"),
				QStringLiteral("完全一致"),
				QStringLiteral("identical"),
				identicalIds
			));
			if(!unknownIds.isEmpty())
			{
				duplicateTierChildren.append(makeDuplicateTierNode(
					QStringLiteral("unknown"),
					QStringLiteral("无法比对"),
					QStringLiteral("unknown"),
					unknownIds
				));
			}

			const int totalDuplicates = static_cast<int>(snap.duplicateResources.size());
			children.append(QJsonObject{
				{"id", QStringLiteral("g%1-duplicates").arg(groupIndex)},
				{"name", QStringLiteral("重复素材")},
				{"groupIndex", groupIndex},
				{"path", QJsonArray()},
				{"fileIds", QJsonArray()},
				{"totalCount", totalDuplicates},
				{"generatedCount", 0},
				{"selectedCount", 0},
				{"selectableCount", 0},
				{"excludedCount", totalDuplicates},
				{"unavailableCount", 0},
				{"algorithm", QStringLiteral("none")},
				{"skipGeneration", true},
				{"virtualGroup", true},
				{"duplicateNode", true},
				{"duplicateGroup", true},
				{"marked", false},
				{"children", duplicateTierChildren},
			});
		}
		QJsonObject groupJson{
			{"id", QStringLiteral("g%1").arg(groupIndex)},
			{"name", group.name},
			{"groupIndex", groupIndex},
			{"path", QJsonArray()},
			{"fileIds", fileIds(group.files)},
			{"totalCount", counts.total},
			{"generatedCount", counts.generated},
			{"selectedCount", counts.selected},
			{"selectableCount", counts.selectable},
			{"excludedCount", counts.excluded},
			{"unavailableCount", counts.unavailable},
			{"algorithm", group.skipGeneration ? QStringLiteral("none") : algorithmTreeKey(group.algorithm)},
			{"skipGeneration", group.skipGeneration},
			{"virtualGroup", group.virtualGroup},
			{"marked", group.marked},
			{"children", children},
		};
		if(group.processing.has_value())
		{
			groupJson["processing"] = QJsonObject{
				{"quantization", QJsonObject{
					{"mode", group.processing->quantizationMode},
					{"bits", group.processing->quantizationBits},
				}},
				{"denoise", QJsonObject{
					{"enabled", group.processing->denoiseEnabled},
					{"radius", group.processing->denoiseRadius},
					{"spatialSigma", std::round(group.processing->denoiseSpatialSigma * 100.0) / 100.0},
					{"colorSigma", std::round(group.processing->denoiseColorSigma * 100.0) / 100.0},
				}},
			};
		}
		if(!group.processingProfileName.isEmpty())
			groupJson["processingProfile"] = group.processingProfileName;
		groups.append(groupJson);
	}

	QJsonArray rootFileIds;
	for(const ResourcePath & resource : snap.treeRootFiles)
	{
		const QString id = resourceWebId(resource);
		resources.insert(id, resource);
		rootFileIds.append(id);
	}

	QStringList ids = resources.keys();
	std::sort(ids.begin(), ids.end());
	QJsonArray resourceArray;
	for(const QString & id : ids)
	{
		const ResourcePath & resource = resources[id];
		const QString key = resourceCacheKey(resource);
		const QString resourceName =
			QString::fromStdString(resource.getOriginalName());
		QString sourcePath;
		QString sourceEntry;
		const auto source = snap.resourceSources.find(resource);
		if(source != snap.resourceSources.end() && !source->second.empty())
		{
			sourcePath = source->second.back().path;
			sourceEntry = source->second.back().entry;
		}
		const bool generated = snap.generatedResourceKeys.contains(key);
		const bool hasGeneratedFiles = snap.generatedScaleMasks.value(key, 0) != 0;
		const qint64 generatedUpdatedAt = hasGeneratedFiles
			? snap.generatedUpdatedAtMs.value(key, 0)
			: 0;
		const bool excluded = snap.generationExcludedResourceKeys.contains(key);
		const bool unavailable = snap.unavailableResourceKeys.contains(key);
		QStringList mappingNames = snap.mappingNamesByResource.value(key).values();
		std::sort(
			mappingNames.begin(),
			mappingNames.end(),
			[](const QString & left, const QString & right)
			{
				return left.compare(right, Qt::CaseInsensitive) < 0;
			}
		);
		const auto animOverride = snap.resourceAnimationOverrides.find(resource);
		const bool isAnimation = animOverride != snap.resourceAnimationOverrides.end()
			? animOverride->second
			: resource.getType() == EResType::ANIMATION;
		const auto algIt = snap.resourceAlgorithms.find(resource);
		const HighResModGenerator::EAlgorithm algorithm =
			algIt != snap.resourceAlgorithms.end()
				? algIt->second
				: HighResModGenerator::EAlgorithm::REALESRGAN;

		QJsonObject resourceObject{
			{"id", id},
			{"name", resourceName},
			{"path", resourceName},
			{"fileName", QFileInfo(resourceName).fileName()},
			{"type", static_cast<int>(resource.getType())},
			{"isDef", resource.getType() == EResType::ANIMATION},
			{"animation", isAnimation},
			{"selected", snap.selectedResourceKeys.contains(key)},
			{"generated", generated},
			{"hasGeneratedFiles", hasGeneratedFiles},
			{
				"generatedUpdatedAt",
				generatedUpdatedAt > 0
					? QJsonValue(generatedUpdatedAt)
					: QJsonValue(QJsonValue::Null)
			},
			{"excluded", excluded},
			{"unavailable", unavailable},
			{"selectable", !generated && !excluded && !unavailable},
			{"sourcePath", sourcePath},
			{"sourceEntry", sourceEntry},
			{"reference", snap.resourceReferences.value(key)},
			{
				"algorithm",
				excluded
					? QStringLiteral("none")
					: algorithmTreeKey(algorithm)
			},
		};
		const auto cachedInfo = snap.resourceInfoCache.constFind(key);
		if(cachedInfo != snap.resourceInfoCache.constEnd())
		{
			const bool available = cachedInfo->dimensions.isValid();
			resourceObject["width"] = available ? cachedInfo->dimensions.width() : 0;
			resourceObject["height"] = available ? cachedInfo->dimensions.height() : 0;
			resourceObject["frameCount"] = available
				? std::max(1, cachedInfo->frameCount)
				: 0;
			resourceObject["metadataAvailable"] = available;
		}
		const auto seedIt = snap.resourceSeedOverrides.find(resource);
		if(seedIt != snap.resourceSeedOverrides.end())
		{
			const auto & seedConfig = seedIt->second;
			if(seedConfig.seed.has_value())
				resourceObject["seed"] = *seedConfig.seed;
			if(!seedConfig.frameSeeds.empty())
			{
				QJsonObject frameSeedsObject;
				for(const auto & [frameNumber, frameSeed] : seedConfig.frameSeeds)
				{
					if(frameNumber >= 1 && frameSeed >= 0)
						frameSeedsObject.insert(QString::number(frameNumber), frameSeed);
				}
				if(!frameSeedsObject.isEmpty())
					resourceObject["frameSeeds"] = frameSeedsObject;
			}
		}
		const auto refineIt = snap.resourceRefineOverrides.find(resource);
		if(refineIt != snap.resourceRefineOverrides.end())
		{
			const auto encodeRefine = [](const HighResGeneration::ResourceRefineConfig & refine)
			{
				QJsonObject obj{
					{"prompt", refine.prompt},
					{"seed", refine.seed.value_or(42)},
				};
				if(!refine.model.isEmpty() && refine.model != QStringLiteral("flux2-klein-4b"))
					obj.insert("model", refine.model);
				if(refine.steps.has_value() && *refine.steps != 4)
					obj.insert("steps", *refine.steps);
				if(refine.cfg.has_value() && std::abs(*refine.cfg - 1.0) > 1e-6)
					obj.insert("cfg", *refine.cfg);
				if(refine.resolution.has_value() && *refine.resolution != 640)
					obj.insert("resolution", *refine.resolution);
				if(refine.tiled.has_value() && *refine.tiled)
					obj.insert("tiled", *refine.tiled);
				if(refine.tileOverlap.has_value() && *refine.tileOverlap != 256)
					obj.insert("tileOverlap", *refine.tileOverlap);
				if(refine.contextPadding.has_value() && *refine.contextPadding != 160)
					obj.insert("contextPadding", *refine.contextPadding);
				if(refine.feather.has_value() && *refine.feather != 16)
					obj.insert("feather", *refine.feather);
				if(refine.matting.has_value() && *refine.matting)
					obj.insert("matting", *refine.matting);
				if(refine.preserveColor.has_value() && *refine.preserveColor)
					obj.insert("preserveColor", *refine.preserveColor);
				if(!refine.referenceImage.isEmpty())
					obj.insert("referenceImage", refine.referenceImage);
				if(!refine.contours.empty())
				{
					QJsonArray contoursArray;
					for(const HighResGeneration::RefineContour & contour : refine.contours)
					{
						if(contour.points.size() < 3)
							continue;
						QJsonArray pointsArray;
						for(const HighResGeneration::RefineContourPoint & pt : contour.points)
							pointsArray.append(QJsonArray{pt.x, pt.y});
						contoursArray.append(QJsonObject{
							{"include", contour.include},
							{"points", pointsArray},
						});
					}
					if(!contoursArray.isEmpty())
						obj.insert("contours", contoursArray);
				}
				return obj;
			};
			const auto & refineConfig = refineIt->second;
			if(refineConfig.refine.has_value() && !refineConfig.refine->empty())
				resourceObject["refine"] = encodeRefine(*refineConfig.refine);
			if(!refineConfig.frameRefines.empty())
			{
				QJsonObject frameRefinesObject;
				for(const auto & [frameNumber, frameRefine] : refineConfig.frameRefines)
				{
					if(frameNumber >= 1 && !frameRefine.empty())
						frameRefinesObject.insert(QString::number(frameNumber), encodeRefine(frameRefine));
				}
				if(!frameRefinesObject.isEmpty())
					resourceObject["frameRefines"] = frameRefinesObject;
			}
		}
		const auto featherIt = snap.resourceEdgeFeatherOverrides.find(resource);
		if(featherIt != snap.resourceEdgeFeatherOverrides.end())
		{
			const QJsonObject serializedFeather =
				serializeResourceEdgeFeatherConfig(&featherIt->second);
			if(!serializedFeather.value("edgeFeather").isNull())
				resourceObject["edgeFeather"] = serializedFeather.value("edgeFeather");
			if(!serializedFeather.value("frameEdgeFeathers").toObject().isEmpty())
				resourceObject["frameEdgeFeathers"] = serializedFeather.value("frameEdgeFeathers");
		}
		const auto procIt = snap.resourceProcessingOverrides.find(resource);
		if(procIt != snap.resourceProcessingOverrides.end())
		{
			resourceObject["processing"] = QJsonObject{
				{"quantization", QJsonObject{
					{"mode", procIt->second.quantizationMode},
					{"bits", procIt->second.quantizationBits},
				}},
				{"denoise", QJsonObject{
					{"enabled", procIt->second.denoiseEnabled},
					{"radius", procIt->second.denoiseRadius},
					{"spatialSigma", std::round(procIt->second.denoiseSpatialSigma * 100.0) / 100.0},
					{"colorSigma", std::round(procIt->second.denoiseColorSigma * 100.0) / 100.0},
				}},
			};
		}
		const auto procProfileIt = snap.resourceProcessingProfileNames.find(resource);
		if(procProfileIt != snap.resourceProcessingProfileNames.end()
			&& !procProfileIt->second.isEmpty())
		{
			resourceObject["processingProfile"] = procProfileIt->second;
		}
		resourceObject["mappingNames"] = QJsonArray::fromStringList(mappingNames);
		resourceArray.append(resourceObject);
	}

	QJsonArray scalesArray;
	for(const int scale : snap.scales)
		scalesArray.append(scale);

	QJsonArray schemesArray;
	for(const auto & schemeStatus : snap.schemeStatuses)
	{
		if(!schemeStatus.scheme.isUpscaleScheme())
			continue;
		const bool ready =
			schemeStatus.state == HighResSchemeManager::EState::BUILT_IN
			|| schemeStatus.state == HighResSchemeManager::EState::READY;
		schemesArray.append(QJsonObject{
			{"id", schemeStatus.scheme.id},
			{"algorithm", algorithmTreeKey(schemeStatus.scheme.algorithm)},
			{"name", HighResGeneration::algorithmDisplayName(schemeStatus.scheme.algorithm)},
			{"summary", schemeStatus.scheme.summary},
			{"tags", schemeStatus.scheme.tags},
			{"installed", ready},
			{"builtIn", schemeStatus.scheme.builtIn},
			{"sizeBytes", schemeStatus.scheme.downloadBytes()},
			{"status", schemeStatus.message},
		});
	}

	QJsonArray duplicateResourceArray;
	for(const auto & dup : snap.duplicateResources)
	{
		const auto animOverride = snap.resourceAnimationOverrides.find(dup.resource);
		const bool isAnimation = animOverride != snap.resourceAnimationOverrides.end()
			? animOverride->second
			: dup.resource.getType() == EResType::ANIMATION;
		QJsonObject dupObject{
			{"id", dup.id},
			{"name", dup.fileName},
			{"fileName", dup.fileName},
			{"path", dup.displayPath},
			{"resourcePath", QString::fromStdString(dup.resource.getOriginalName())},
			{"type", static_cast<int>(dup.resource.getType())},
			{"isDef", dup.resource.getType() == EResType::ANIMATION},
			{"animation", isAnimation},
			{"duplicate", true},
			{"selected", false},
			{"generated", false},
			{"hasGeneratedFiles", false},
			{"generatedUpdatedAt", QJsonValue(QJsonValue::Null)},
			{"excluded", true},
			{"unavailable", false},
			{"selectable", false},
			{"sourcePath", dup.displayPath},
			{"sourceEntry", dup.sourceEntry.isEmpty() ? QStringLiteral("-") : dup.sourceEntry},
			{"diffLevel", HighResGeneration::duplicateDiffLevelKey(dup.diffLevel)},
			{"conflictPath", dup.conflictPath},
			{"conflictResourceId", dup.conflictResourceId},
			{"reference", QString()},
			{"algorithm", QStringLiteral("none")},
			{"mappingNames", QJsonArray()},
		};
		const auto cachedInfo = snap.duplicateInfoCache.constFind(dup.id);
		if(cachedInfo != snap.duplicateInfoCache.constEnd())
		{
			const bool available = cachedInfo->dimensions.isValid();
			dupObject["width"] = available ? cachedInfo->dimensions.width() : 0;
			dupObject["height"] = available ? cachedInfo->dimensions.height() : 0;
			dupObject["frameCount"] = available
				? std::max(1, cachedInfo->frameCount)
				: 0;
			dupObject["metadataAvailable"] = available;
		}
		duplicateResourceArray.append(dupObject);
	}

	QJsonObject result{
		{"ok", true},
		{"sourceId", snap.sourceId},
		{"source", snap.sourceLabel},
		{"mod", snap.sourceId},
		{"config", snap.configName},
		{"language", snap.language},
	};
	result["groups"] = groups;
	result["treeRoot"] = QJsonObject{
		{"id", QStringLiteral("root")},
		{"name", snap.treeRootName},
		{"fileIds", rootFileIds},
	};
	result["resources"] = resourceArray;
	result["duplicateResources"] = duplicateResourceArray;
	result["scales"] = scalesArray;
	result["defaultSeed"] = HighResGeneration::defaultSeedVr2Seed;
	QJsonArray processingProfilesArray;
	QString defaultProcessingName;
	QJsonObject defaultProcessingConfig;
	for(const auto & profile : snap.processingProfiles)
	{
		QJsonArray foldersArray;
		for(const QStringList & fp : profile.folders)
		{
			QJsonArray segs;
			for(const QString & seg : fp)
				segs.append(seg);
			foldersArray.append(segs);
		}
		QJsonArray resIdsArray;
		for(const ResourcePath & res : profile.resources)
			resIdsArray.append(resourceWebId(res));
		const QJsonObject cfgJson{
			{"quantization", QJsonObject{
				{"mode", profile.config.quantizationMode},
				{"bits", profile.config.quantizationBits},
			}},
			{"denoise", QJsonObject{
				{"enabled", profile.config.denoiseEnabled},
				{"radius", profile.config.denoiseRadius},
				{"spatialSigma", std::round(profile.config.denoiseSpatialSigma * 100.0) / 100.0},
				{"colorSigma", std::round(profile.config.denoiseColorSigma * 100.0) / 100.0},
			}},
		};
		if(profile.isDefault)
		{
			defaultProcessingName = profile.name;
			defaultProcessingConfig = cfgJson;
		}
		processingProfilesArray.append(QJsonObject{
			{"name", profile.name},
			{"path", QDir::toNativeSeparators(profile.filePath)},
			{"isDefault", profile.isDefault},
			{"quantization", cfgJson.value(QStringLiteral("quantization"))},
			{"denoise", cfgJson.value(QStringLiteral("denoise"))},
			{"folders", foldersArray},
			{"resourceIds", resIdsArray},
		});
	}
	result["processingDirectory"] = QDir::toNativeSeparators(snap.processingDirectory);
	result["processingProfiles"] = processingProfilesArray;
	result["defaultProcessingName"] = defaultProcessingName;
	result["hasProcessingConfig"] = !defaultProcessingName.isEmpty();
	if(!defaultProcessingName.isEmpty())
		result["processingConfig"] = defaultProcessingConfig;
	result["generation"] = snap.generationState;
	result["schemes"] = schemesArray;
	result["workerPath"] = snap.workerPath;
	status = 200;
	return result;
}

void HighResModDialog::guiBinaryRequest(
	const QString & action,
	const QJsonObject & payload,
	HighResWebResponse & response
)
{
	if(action == QStringLiteral("image-process-asset"))
	{
		QString rawPath = payload.value(QStringLiteral("path")).toString().trimmed();
		if(rawPath.isEmpty())
		{
			setHighResWebJson(
				response,
				400,
				{{"ok", false}, {"error", QStringLiteral("Image path is required.")}}
			);
			return;
		}
		const qsizetype pipePos = rawPath.indexOf(QLatin1Char('|'));
		if(pipePos >= 0)
			rawPath = rawPath.mid(pipePos + 1).trimmed();

		std::optional<size_t> groupIdx;
		std::optional<size_t> frameIdx;
		const qsizetype lastColon = rawPath.lastIndexOf(QLatin1Char(':'));
		if(lastColon > 0)
		{
			const qsizetype prevColon = rawPath.lastIndexOf(QLatin1Char(':'), lastColon - 1);
			if(prevColon > 0)
			{
				bool gOk = false;
				bool fOk = false;
				const qulonglong g = rawPath.mid(prevColon + 1, lastColon - prevColon - 1).toULongLong(&gOk);
				const qulonglong f = rawPath.mid(lastColon + 1).toULongLong(&fOk);
				if(gOk && fOk)
				{
					rawPath = rawPath.left(prevColon);
					groupIdx = static_cast<size_t>(g);
					frameIdx = static_cast<size_t>(f);
				}
			}
		}
		if(!frameIdx.has_value() && payload.contains(QStringLiteral("frame")))
		{
			groupIdx = 0;
			frameIdx = static_cast<size_t>(std::max(0, payload.value(QStringLiteral("frame")).toInt(0)));
		}

		const QString entryName = QFileInfo(rawPath).fileName();
		ResourcePath parsed(entryName.toStdString());
		const EResType parsedType = parsed.getType();
		QVector<EResType> typesToTry;
		if(parsedType != EResType::OTHER)
		{
			typesToTry.push_back(parsedType);
		}
		else
		{
			if(rawPath.startsWith(QStringLiteral("SPRITES/"), Qt::CaseInsensitive))
			{
				typesToTry.push_back(EResType::ANIMATION);
				typesToTry.push_back(EResType::IMAGE);
			}
			else
			{
				typesToTry.push_back(EResType::IMAGE);
				typesToTry.push_back(EResType::ANIMATION);
			}
		}
		QStringList candidates{
			rawPath,
			QStringLiteral("DATA/") + entryName,
			QStringLiteral("SPRITES/") + entryName,
		};
		candidates.removeDuplicates();
		ResourcePath resolved;
		HighResModGenerator::ResourceInfo info;
		bool found = false;
		for(const EResType resType : typesToTry)
		{
			for(const QString & cand : candidates)
			{
				const ResourcePath candidate(cand.toStdString(), resType);
				if(HighResModGenerator::inspectResource(candidate, info))
				{
					resolved = candidate;
					found = true;
					break;
				}
			}
			if(found)
				break;
		}
		if(!found)
		{
			setHighResWebJson(
				response,
				404,
				{{"ok", false}, {"error", QStringLiteral("Resource was not found.")}}
			);
			return;
		}

		const QString variant = payload.value(QStringLiteral("variant")).toString(QStringLiteral("original"));
		const int preferredScale = payload.value(QStringLiteral("scale")).toInt(4);
		if(variant == QStringLiteral("ai"))
		{
			const QString outputModPath = generatedModPathForSelection(
				resourceModel->algorithmForResource(resolved)
			);
			const QString ext = resolved.getType() == EResType::ANIMATION
				? QStringLiteral(".DEF")
				: QStringLiteral(".PCX");
			QString lookupName = QString::fromStdString(resolved.getName());
			if(!lookupName.endsWith(ext, Qt::CaseInsensitive))
				lookupName += ext;
			const auto generated = HighResModGenerator::findGeneratedResourceFrame(
				outputModPath,
				lookupName,
				static_cast<int>(groupIdx.value_or(0)),
				static_cast<int>(frameIdx.value_or(0)),
				preferredScale,
				true
			);
			if(generated.found && !generated.filePath.isEmpty())
			{
				QFile generatedFile(generated.filePath);
				if(generatedFile.open(QIODevice::ReadOnly))
				{
					const QByteArray bytes = generatedFile.readAll();
					if(!bytes.isEmpty())
					{
						setHighResWebBytes(response, 200, bytes, "image/png");
						response.headers.insert("Cache-Control", "no-store");
						return;
					}
				}
			}
			setHighResWebJson(
				response,
				404,
				{{"ok", false}, {"error", QStringLiteral("Generated HD image is unavailable.")}}
			);
			return;
		}

		QImage img;
		if(!HighResModGenerator::loadResourceFrame(
			resolved,
			groupIdx,
			frameIdx,
			img,
			info
		) || img.isNull())
		{
			setHighResWebJson(
				response,
				422,
				{{"ok", false}, {"error", QStringLiteral("Failed to decode image frame.")}}
			);
			return;
		}
		QByteArray pngBytes;
		QBuffer buffer(&pngBytes);
		buffer.open(QIODevice::WriteOnly);
		img.save(&buffer, "PNG");
		setHighResWebBytes(response, 200, pngBytes, "image/png");
		response.headers.insert("Cache-Control", "private, max-age=3600");
		return;
	}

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
					if(obj.contains(QStringLiteral("matting")) && obj.value(QStringLiteral("matting")).isBool())
						cfg.matting = obj.value(QStringLiteral("matting")).toBool(false);
					if(obj.contains(QStringLiteral("preserveColor")) && obj.value(QStringLiteral("preserveColor")).isBool())
						cfg.preserveColor = obj.value(QStringLiteral("preserveColor")).toBool(false);
					if(obj.contains(QStringLiteral("referenceImage")))
					{
						const QString referenceImage = obj.value(QStringLiteral("referenceImage")).toString().trimmed();
						if(!referenceImage.isEmpty())
							cfg.referenceImage = referenceImage;
					}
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
		rebuildPostProcessingScopeTree();
		generationOptionsChanged();
		status = 200;
		return {
			{"ok", true},
			{"defaultRefineSeed", defaultRefineSeedValue},
			{"updated", updatedById},
		};
	}
	if(operation == QStringLiteral("processing"))
	{
		const bool clearOverride = payload.value(QStringLiteral("clear")).toBool(false);
		QString requestedProfileName = clearOverride
			? QString()
			: payload.value(QStringLiteral("profileName")).toString().trimmed();
		if(!clearOverride && !requestedProfileName.isEmpty())
		{
			requestedProfileName = validatedProcessingProfileName(requestedProfileName);
			if(requestedProfileName.isEmpty())
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("Configuration name must be a valid filename without path separators.")},
				};
			}
		}

		// Optionally create or update the target profile when processing parameters are supplied.
		const bool hasInlineConfig = !clearOverride
			&& payload.value(QStringLiteral("processing")).isObject()
			&& !requestedProfileName.isEmpty();
		if(hasInlineConfig)
		{
			const QJsonObject procObj =
				payload.value(QStringLiteral("processing")).toObject();
			const QJsonObject quantObj =
				procObj.value(QStringLiteral("quantization")).toObject();
			const QString quantMode = quantObj
				.value(QStringLiteral("mode"))
				.toString(QStringLiteral("source"))
				.trimmed()
				.toLower();
			if(quantMode != QStringLiteral("source")
				&& quantMode != QStringLiteral("fixed")
				&& quantMode != QStringLiteral("none"))
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("quantization.mode must be source, fixed, or none.")},
				};
			}
			const int quantBits = quantObj.value(QStringLiteral("bits")).toInt(8);
			if(quantBits < 1 || quantBits > 8)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("quantization.bits must be between 1 and 8.")},
				};
			}
			const QJsonObject denoiseObj =
				procObj.value(QStringLiteral("denoise")).toObject();
			const bool denoiseEnabled =
				denoiseObj.value(QStringLiteral("enabled")).toBool(false);
			const int denoiseRadius =
				denoiseObj.value(QStringLiteral("radius")).toInt(2);
			if(denoiseRadius < 0 || denoiseRadius > 8)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("denoise.radius must be between 0 and 8.")},
				};
			}
			const double spatialSigma =
				denoiseObj.value(QStringLiteral("spatialSigma")).toDouble(1.8);
			const double colorSigma =
				denoiseObj.value(QStringLiteral("colorSigma")).toDouble(18.0);
			if(!std::isfinite(spatialSigma) || spatialSigma <= 0.0 || spatialSigma > 50.0)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("denoise.spatialSigma must be between 0 and 50.")},
				};
			}
			if(!std::isfinite(colorSigma) || colorSigma <= 0.0 || colorSigma > 255.0)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("denoise.colorSigma must be between 0 and 255.")},
				};
			}
			HighResGeneration::ResourceProcessingConfig cfg;
			cfg.quantizationMode = quantMode;
			cfg.quantizationBits = quantBits;
			cfg.denoiseEnabled = denoiseEnabled;
			cfg.denoiseRadius = denoiseRadius;
			cfg.denoiseSpatialSigma = std::round(spatialSigma * 100.0) / 100.0;
			cfg.denoiseColorSigma = std::round(colorSigma * 100.0) / 100.0;

			auto existing = std::find_if(
				resourceModel->processingProfiles.begin(),
				resourceModel->processingProfiles.end(),
				[&requestedProfileName](const auto & p)
				{
					return p.name.compare(requestedProfileName, Qt::CaseInsensitive) == 0;
				}
			);
			QString profileErr;
			if(existing == resourceModel->processingProfiles.end())
			{
				HighResResourceModel::ProcessingProfile created;
				created.name = requestedProfileName;
				created.filePath = sourceConfigProcessingProfilePath(
					selectedSourceModId(),
					selectedConfigName(),
					requestedProfileName
				);
				created.isDefault = false;
				created.config = cfg;
				if(!writeProcessingProfile(created, profileErr))
				{
					status = 500;
					return {{"ok", false}, {"error", profileErr}};
				}
				resourceModel->processingProfiles.push_back(std::move(created));
				std::sort(
					resourceModel->processingProfiles.begin(),
					resourceModel->processingProfiles.end(),
					[](const auto & a, const auto & b)
					{
						return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
					}
				);
			}
			else if(payload.value(QStringLiteral("updateProfile")).toBool(true))
			{
				existing->config = cfg;
				if(!writeProcessingProfile(*existing, profileErr))
				{
					status = 500;
					return {{"ok", false}, {"error", profileErr}};
				}
			}
		}

		const auto buildProfilesList = [this]()
		{
			QJsonArray profilesArray;
			QString defaultName;
			for(const auto & profile : resourceModel->processingProfiles)
			{
				if(profile.isDefault)
					defaultName = profile.name;
				QJsonArray foldersArray;
				for(const QStringList & fp : profile.folders)
				{
					QJsonArray segs;
					for(const QString & seg : fp)
						segs.append(seg);
					foldersArray.append(segs);
				}
				QJsonArray resIdsArray;
				for(const ResourcePath & res : profile.resources)
					resIdsArray.append(resourceWebId(res));
				profilesArray.append(QJsonObject{
					{"name", profile.name},
					{"path", QDir::toNativeSeparators(profile.filePath)},
					{"isDefault", profile.isDefault},
					{"quantization", QJsonObject{
						{"mode", profile.config.quantizationMode},
						{"bits", profile.config.quantizationBits},
					}},
					{"denoise", QJsonObject{
						{"enabled", profile.config.denoiseEnabled},
						{"radius", profile.config.denoiseRadius},
						{"spatialSigma", std::round(profile.config.denoiseSpatialSigma * 100.0) / 100.0},
						{"colorSigma", std::round(profile.config.denoiseColorSigma * 100.0) / 100.0},
					}},
					{"folders", foldersArray},
					{"resourceIds", resIdsArray},
				});
			}
			return QJsonObject{
				{"directory", QDir::toNativeSeparators(processingDirectoryPath())},
				{"defaultName", defaultName},
				{"profiles", profilesArray},
			};
		};

		if(payload.contains(QStringLiteral("ids")) || payload.contains(QStringLiteral("id")))
		{
			std::vector<ResourcePath> resources;
			if(payload.contains(QStringLiteral("ids")))
				resources = guiResourcesByIds(payload.value(QStringLiteral("ids")).toArray());
			else if(const auto single = guiResourceById(payload.value(QStringLiteral("id")).toString()))
				resources.push_back(*single);

			if(resources.empty())
			{
				status = 404;
				return {{"ok", false}, {"error", tr("Resource was not found.")}};
			}
			QString saveError;
			if(!assignResourcesProcessingProfile(resources, requestedProfileName, saveError))
			{
				status = 500;
				return {
					{"ok", false},
					{"error", tr("Failed to assign post-processing configuration: %1").arg(saveError)},
				};
			}
			generationOptionsChanged();
			QJsonObject resp = buildProfilesList();
			resp["ok"] = true;
			resp["profileName"] = requestedProfileName;
			status = 200;
			return resp;
		}

		const int groupIndex = payload.value(QStringLiteral("groupIndex")).toInt(-1);
		const QJsonArray pathArray = payload.value(QStringLiteral("path")).toArray();
		if(groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid folder target.")}};
		}
		const ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
		QStringList folderPath{group.name};
		if(!pathArray.isEmpty())
		{
			const std::vector<ResourceTreeFolder> * currentList = &group.folders;
			for(const QJsonValue & seg : pathArray)
			{
				const int idx = seg.toInt(-1);
				if(idx < 0 || idx >= static_cast<int>(currentList->size()))
				{
					status = 404;
					return {{"ok", false}, {"error", tr("Folder was not found.")}};
				}
				const ResourceTreeFolder & folder = (*currentList)[idx];
				folderPath.push_back(folder.name);
				currentList = &folder.children;
			}
		}
		QString saveError;
		if(!assignFolderProcessingProfile(folderPath, requestedProfileName, saveError))
		{
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to assign post-processing configuration: %1").arg(saveError)},
			};
		}
		generationOptionsChanged();
		QJsonObject resp = buildProfilesList();
		resp["ok"] = true;
		resp["profileName"] = requestedProfileName;
		status = 200;
		return resp;
	}

	if(operation == QStringLiteral("feather"))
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

		const bool clearFrameFeathers =
			payload.value(QStringLiteral("clearFrameEdgeFeathers")).toBool(false);
		std::optional<HighResGeneration::ResourceEdgeFeatherConfig> parsedFeather;
		if(payload.contains(QStringLiteral("edgeFeather")))
		{
			const QJsonValue featherValue = payload.value(QStringLiteral("edgeFeather"));
			if(!featherValue.isNull() && !featherValue.isUndefined())
			{
				if(!featherValue.isObject())
				{
					status = 400;
					return {
						{"ok", false},
						{"error", tr("Edge feather config must be an object or null.")},
					};
				}
				const QJsonObject obj = featherValue.toObject();
				HighResGeneration::ResourceEdgeFeatherConfig cfg;
				if(obj.contains(QStringLiteral("width")) && obj.value(QStringLiteral("width")).isDouble())
				{
					const double width = obj.value(QStringLiteral("width")).toDouble(defaultEdgeFeatherWidthValue);
					if(std::isfinite(width))
						cfg.width = std::clamp(width, 0.5, 32.0);
				}
				if(obj.contains(QStringLiteral("background")))
					cfg.background = obj.value(QStringLiteral("background")).toString().trimmed();
				if(obj.contains(QStringLiteral("offsetX")) && obj.value(QStringLiteral("offsetX")).isDouble())
					cfg.offsetX = obj.value(QStringLiteral("offsetX")).toInt();
				if(obj.contains(QStringLiteral("offsetY")) && obj.value(QStringLiteral("offsetY")).isDouble())
					cfg.offsetY = obj.value(QStringLiteral("offsetY")).toInt();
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
				if(!cfg.empty())
					parsedFeather = std::move(cfg);
			}
		}

		QJsonObject updatedById;
		for(const ResourcePath & resource : resources)
		{
			auto it = resourceModel->resourceEdgeFeatherOverrides.find(resource);
			HighResGeneration::ResourceEdgeFeatherOverrides config =
				it == resourceModel->resourceEdgeFeatherOverrides.end()
					? HighResGeneration::ResourceEdgeFeatherOverrides{}
					: it->second;
			if(perFrame)
			{
				if(parsedFeather.has_value())
					config.frameEdgeFeathers[frameNumber] = *parsedFeather;
				else
					config.frameEdgeFeathers.erase(frameNumber);
			}
			else
			{
				if(payload.contains(QStringLiteral("edgeFeather")))
					config.edgeFeather = parsedFeather;
				if(clearFrameFeathers)
					config.frameEdgeFeathers.clear();
			}

			if(config.empty())
				resourceModel->resourceEdgeFeatherOverrides.erase(resource);
			else
				resourceModel->resourceEdgeFeatherOverrides.insert_or_assign(resource, std::move(config));

			updatedById.insert(
				resourceWebId(resource),
				serializeResourceEdgeFeatherConfig(
					resourceModel->edgeFeatherConfigForResource(resource)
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
		generationOptionsChanged();
		status = 200;
		return {
			{"ok", true},
			{"updated", updatedById},
		};
	}
	if(operation == QStringLiteral("auto-detect-feather"))
	{
		const ISimpleResourceLoader * loader =
			sourceFilesystem
				? sourceFilesystem->getLoader(ModScope::scopeBuiltin())
				: CResourceHandler::get(ModScope::scopeBuiltin());
		const auto placements =
			HighResGeneration::loadTownBuildingBackgroundPlacements(loader);

		HighResGeneration::EdgeFeatherAutoDetectOptions detectOptions;
		if(payload.contains(QStringLiteral("width")) && payload.value(QStringLiteral("width")).isDouble())
		{
			const double w = payload.value(QStringLiteral("width")).toDouble(defaultEdgeFeatherWidthValue);
			if(std::isfinite(w))
				detectOptions.width = std::clamp(w, 0.5, 32.0);
		}
		if(payload.contains(QStringLiteral("threshold")) && payload.value(QStringLiteral("threshold")).isDouble())
		{
			const double th = payload.value(QStringLiteral("threshold")).toDouble(24.0);
			if(std::isfinite(th))
				detectOptions.threshold = std::clamp(th, 4.0, 96.0);
		}

		const auto decodeResourceAtFrame = [loader](
			const ResourcePath & resource,
			int frameIndex,
			QImage & outImage,
			int & outFrameCount
		) -> bool
		{
			QByteArray sourceData;
			HighResModGenerator::ResourceInfo info;
			std::vector<HighResModGenerator::ResourceFrameReference> refs;
			QImage firstFrame;
			if(!HighResModGenerator::loadResourcePreviewSnapshot(
				resource,
				sourceData,
				info,
				refs,
				firstFrame,
				loader
			))
			{
				return false;
			}
			outFrameCount = std::max(1, std::max(info.frameCount, static_cast<int>(refs.size())));
			if(frameIndex > 0 && frameIndex < static_cast<int>(refs.size()) && !sourceData.isEmpty())
			{
				QImage loaded;
				if(HighResModGenerator::decodeResourceFrame(sourceData, refs.at(frameIndex), loaded)
					&& !loaded.isNull())
				{
					outImage = std::move(loaded);
					return true;
				}
			}
			outImage = std::move(firstFrame);
			return !outImage.isNull();
		};

		const bool isBatch = payload.value(QStringLiteral("batch")).toBool(false);
		if(isBatch)
		{
			const bool overwrite = payload.value(QStringLiteral("overwrite")).toBool(false);
			std::vector<ResourcePath> candidates;
			if(payload.contains(QStringLiteral("ids")) && payload.value(QStringLiteral("ids")).isArray())
				candidates = guiResourcesByIds(payload.value(QStringLiteral("ids")).toArray());
			else
				candidates = resourceModel->availableResources();

			std::map<ResourcePath, QImage> backgroundCache;
			QJsonObject updatedById;
			int processedCount = 0;
			int updatedCount = 0;
			int skippedCount = 0;
			int emptyCount = 0;

			for(const ResourcePath & resource : candidates)
			{
				const QString stem = resourceUpperStemForWeb(resource);
				const auto placementIt = placements.find(stem);
				if(placementIt == placements.end())
					continue;
				++processedCount;
				if(!overwrite && resourceModel->edgeFeatherConfigForResource(resource) != nullptr)
				{
					++skippedCount;
					continue;
				}
				const auto & placement = placementIt->second;
				QImage bgImage;
				auto bgIt = backgroundCache.find(placement.backgroundResource);
				if(bgIt != backgroundCache.end())
				{
					bgImage = bgIt->second;
				}
				else
				{
					int bgFrames = 1;
					if(decodeResourceAtFrame(placement.backgroundResource, 0, bgImage, bgFrames))
						backgroundCache.emplace(placement.backgroundResource, bgImage);
					else
						backgroundCache.emplace(placement.backgroundResource, QImage());
				}
				if(bgImage.isNull())
				{
					++skippedCount;
					continue;
				}
				QImage spriteImage;
				int frameCount = 1;
				if(!decodeResourceAtFrame(resource, 0, spriteImage, frameCount))
				{
					++skippedCount;
					continue;
				}
				const auto detected = HighResGeneration::detectBackgroundEdgeFeatherRegions(
					spriteImage,
					bgImage,
					placement.offsetX,
					placement.offsetY,
					detectOptions
				);
				if(detected.contours.empty())
				{
					++emptyCount;
					continue;
				}
				HighResGeneration::ResourceEdgeFeatherConfig cfg;
				cfg.width = detectOptions.width;
				cfg.background = placement.backgroundName;
				cfg.offsetX = placement.offsetX;
				cfg.offsetY = placement.offsetY;
				cfg.contours = detected.contours;

				auto existingIt = resourceModel->resourceEdgeFeatherOverrides.find(resource);
				HighResGeneration::ResourceEdgeFeatherOverrides overrides =
					existingIt == resourceModel->resourceEdgeFeatherOverrides.end()
						? HighResGeneration::ResourceEdgeFeatherOverrides{}
						: existingIt->second;
				if(frameCount > 1)
					overrides.frameEdgeFeathers[1] = std::move(cfg);
				else
					overrides.edgeFeather = std::move(cfg);
				resourceModel->resourceEdgeFeatherOverrides.insert_or_assign(
					resource,
					std::move(overrides)
				);
				updatedById.insert(
					resourceWebId(resource),
					serializeResourceEdgeFeatherConfig(
						resourceModel->edgeFeatherConfigForResource(resource)
					)
				);
				++updatedCount;
			}

			if(updatedCount > 0)
			{
				QString saveError;
				if(!writeResourceTree(saveError))
				{
					status = 500;
					return {
						{"ok", false},
						{"error", tr("Failed to save resource tree: %1").arg(saveError)},
					};
				}
				generationOptionsChanged();
			}
			status = 200;
			return {
				{"ok", true},
				{"batch", true},
				{"processedCount", processedCount},
				{"updatedCount", updatedCount},
				{"skippedCount", skippedCount},
				{"emptyCount", emptyCount},
				{"updated", updatedById},
			};
		}

		// Single-resource auto-detect
		const auto single = guiResourceById(payload.value(QStringLiteral("id")).toString());
		if(!single.has_value())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Resources were not found.")},
			};
		}

		int frameIndex = 0;
		if(payload.contains(QStringLiteral("frameIndex")) && payload.value(QStringLiteral("frameIndex")).isDouble())
			frameIndex = std::max(0, payload.value(QStringLiteral("frameIndex")).toInt(0));
		else if(payload.contains(QStringLiteral("frameNumber")) && payload.value(QStringLiteral("frameNumber")).isDouble())
			frameIndex = std::max(0, payload.value(QStringLiteral("frameNumber")).toInt(1) - 1);

		const QString stem = resourceUpperStemForWeb(*single);
		const auto placementIt = placements.find(stem);
		ResourcePath backgroundResource;
		QString backgroundName;
		int offsetX = 0;
		int offsetY = 0;
		if(placementIt != placements.end())
		{
			backgroundResource = placementIt->second.backgroundResource;
			backgroundName = placementIt->second.backgroundName;
			offsetX = placementIt->second.offsetX;
			offsetY = placementIt->second.offsetY;
		}
		if(payload.contains(QStringLiteral("background")))
		{
			const QString customBg = payload.value(QStringLiteral("background")).toString().trimmed();
			if(!customBg.isEmpty())
			{
				backgroundName = customBg;
				QString normalized = customBg;
				normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
				const QString bgStem = normalized.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, 0);
				backgroundResource = ResourcePath(
					(QStringLiteral("DATA/") + bgStem).toStdString(),
					EResType::IMAGE
				);
			}
		}
		if(payload.contains(QStringLiteral("offsetX")) && payload.value(QStringLiteral("offsetX")).isDouble())
			offsetX = payload.value(QStringLiteral("offsetX")).toInt(offsetX);
		if(payload.contains(QStringLiteral("offsetY")) && payload.value(QStringLiteral("offsetY")).isDouble())
			offsetY = payload.value(QStringLiteral("offsetY")).toInt(offsetY);

		if(backgroundName.isEmpty())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("No town background placement was found for this resource.")},
			};
		}

		QImage spriteImage;
		QImage bgImage;
		int frameCount = 1;
		int bgFrameCount = 1;
		if(!decodeResourceAtFrame(*single, frameIndex, spriteImage, frameCount))
		{
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to decode source frame for edge feather detection.")},
			};
		}
		if(!decodeResourceAtFrame(backgroundResource, 0, bgImage, bgFrameCount))
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Failed to decode town background image: %1").arg(backgroundName)},
			};
		}

		const auto detected = HighResGeneration::detectBackgroundEdgeFeatherRegions(
			spriteImage,
			bgImage,
			offsetX,
			offsetY,
			detectOptions
		);

		HighResGeneration::ResourceEdgeFeatherConfig cfg;
		cfg.width = detectOptions.width;
		cfg.background = backgroundName;
		cfg.offsetX = offsetX;
		cfg.offsetY = offsetY;
		cfg.contours = detected.contours;

		QJsonObject response{
			{"ok", true},
			{"background", backgroundName},
			{"backgroundId", resourceWebId(backgroundResource)},
			{"offsetX", offsetX},
			{"offsetY", offsetY},
			{"width", cfg.width},
			{"seamPixelCount", detected.seamPixelCount},
			{"edgeFeather", serializeSingleEdgeFeatherConfig(cfg)},
		};
		if(payload.value(QStringLiteral("save")).toBool(false) && !cfg.empty())
		{
			auto existingIt = resourceModel->resourceEdgeFeatherOverrides.find(*single);
			HighResGeneration::ResourceEdgeFeatherOverrides overrides =
				existingIt == resourceModel->resourceEdgeFeatherOverrides.end()
					? HighResGeneration::ResourceEdgeFeatherOverrides{}
					: existingIt->second;
			if(frameCount > 1)
				overrides.frameEdgeFeathers[frameIndex + 1] = cfg;
			else
				overrides.edgeFeather = cfg;
			resourceModel->resourceEdgeFeatherOverrides.insert_or_assign(
				*single,
				std::move(overrides)
			);
			QString saveError;
			if(!writeResourceTree(saveError))
			{
				status = 500;
				return {
					{"ok", false},
					{"error", tr("Failed to save resource tree: %1").arg(saveError)},
				};
			}
			generationOptionsChanged();
			QJsonObject updatedById;
			updatedById.insert(
				resourceWebId(*single),
				serializeResourceEdgeFeatherConfig(
					resourceModel->edgeFeatherConfigForResource(*single)
				)
			);
			response.insert("updated", updatedById);
		}
		status = 200;
		return response;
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
			{"error", tr("The file structure is read-only.")},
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
			{"error", tr("The file structure is read-only.")},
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
					{"error", tr("The selected HD scheme is not installed. Install it from Required software in the Qt window.")},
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
		const bool openInBrowser = payload.value(QStringLiteral("openInBrowser")).toBool(true);
		const QString error = openCutoutBoundaryEditor(*current, 0, false, openInBrowser);
		if(!error.isEmpty())
		{
			status = 500;
			return {{"ok", false}, {"error", error}};
		}
		status = 200;
		return {
			{"ok", true},
			{"source", QString::fromStdString(current->getName())},
			{"frame", 0},
		};
	}

	status = 400;
	return {
		{"ok", false},
		{"error", tr("Unknown resource action.")},
	};
}
