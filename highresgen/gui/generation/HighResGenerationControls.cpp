/*
 * HighResGenerationControls.cpp, part of VCMI engine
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
#include "../logging/HighResGuiLogTarget.h"
#include "../mappings/HighResMappingDialog.h"
#include "../mappings/HighResMappingModel.h"
#include "../schemes/HighResSchemeDialog.h"
#include "../schemes/HighResSchemeManager.h"
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"
#include "../../core/editors/cutout-boundary/CutoutBoundaryEditorServer.h"
#include "../../core/editors/def-pairing/DefPairingEditorServer.h"
#include "../../core/web/HighResContourEditorModule.h"
#include "../../core/web/HighResGuiEditorServer.h"
#include "../../core/web/HighResWebServer.h"
#include "../../realesrgan_mvp/src/Manifest.h"

#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/logging/CLogger.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSaveFile>
#include <QScrollBar>
#include <QThread>
#include <QUrlQuery>

#include <cmath>
#include <filesystem>

using namespace HighResUi;

namespace
{
QByteArray encodeGuiPreview(const QImage & image)
{
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return data;
}

QString guiSourceId(const QString & modId)
{
	return modId.isEmpty() ? QStringLiteral("data") : modId;
}

QString configuredMappingName(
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
}

bool HighResModDialog::ensureWebServer(QString & error)
{
	if(webServer != nullptr && webServer->isStarted())
	{
		logGlobal->debug("Local HTTP services are already running");
		return true;
	}

	QElapsedTimer startupTimer;
	startupTimer.start();
	logGlobal->info("Preparing local HTTP services");
	if(webServer == nullptr)
	{
		auto candidate = std::make_unique<HighResWebServer>();
		if(animationMappingServer == nullptr)
		{
			logGlobal->debug("Creating animation mapping HTTP module");
			animationMappingServer =
				std::make_unique<AnimationMappingEditorServer>();
		}
		if(cutoutBoundaryServer == nullptr)
		{
			logGlobal->debug("Creating cutout boundary HTTP module");
			cutoutBoundaryServer = std::make_unique<CutoutBoundaryEditorServer>(
				defaultRealEsrganModelDirectory()
			);
		}
		if(defPairingServer == nullptr)
		{
			logGlobal->debug("Creating DEF pairing HTTP module");
			defPairingServer = std::make_unique<DefPairingEditorServer>();
			defPairingServer->setManualCutoutHandler(
				[this](
					const ResourcePath &,
					const QString & mappingName,
					const QString & pair,
					int frame
				)
				{
					if(QThread::currentThread() == thread())
						return openManualContourEditor(mappingName, pair, frame);
					QString error;
					if(!QMetaObject::invokeMethod(
						this,
						[this, &error, mappingName, pair, frame]()
						{
							error = openManualContourEditor(mappingName, pair, frame);
						},
						Qt::BlockingQueuedConnection
					))
					{
						return QStringLiteral("Server is stopping.");
					}
					return error;
				}
			);
			syncDefPairingResourceTree();
		}
		if(guiEditorServer == nullptr)
		{
			logGlobal->debug("Creating main GUI HTTP module");
			guiEditorServer = std::make_unique<HighResGuiEditorServer>();
			guiEditorServer->setRequestHandler(
				[this](
					const QString & action,
					const QJsonObject & payload,
					int & status
				)
				{
					return guiRequest(action, payload, status);
				}
			);
			guiEditorServer->setBinaryRequestHandler(
				[this](
					const QString & action,
					const QJsonObject & payload,
					HighResWebResponse & response
				)
				{
					guiBinaryRequest(action, payload, response);
				}
			);
		}
		if(contourEditorModule == nullptr)
		{
			logGlobal->debug("Creating contour editor HTTP module");
			contourEditorModule = std::make_unique<HighResContourEditorModule>(
				QString(),
				defaultRealEsrganModelDirectory()
			);
		}
		for(HighResWebModule * module :
			{
				static_cast<HighResWebModule *>(animationMappingServer.get()),
				static_cast<HighResWebModule *>(cutoutBoundaryServer.get()),
				static_cast<HighResWebModule *>(defPairingServer.get()),
				static_cast<HighResWebModule *>(contourEditorModule.get()),
				static_cast<HighResWebModule *>(guiEditorServer.get()),
			})
		{
			if(!candidate->mount(module, error))
			{
				logGlobal->error(
					"Failed to initialize local HTTP services: %s",
					error.toStdString()
				);
				return false;
			}
		}
		webServer = std::move(candidate);
	}
	if(!webServer->start(error))
	{
		logGlobal->error(
			"Failed to start local HTTP services: %s",
			error.toStdString()
		);
		return false;
	}
	logGlobal->info(
		"Local HTTP services ready at %s in %lld ms",
		webServer->url().toString().toStdString(),
		startupTimer.elapsed()
	);
	return true;
}

void HighResModDialog::syncDefPairingResourceTree()
{
	if(defPairingServer == nullptr)
		return;

	const auto filesJson = [](const std::vector<ResourcePath> & files)
	{
		QJsonArray result;
		for(const ResourcePath & resource : files)
		{
			result.append(QJsonObject{
				{
					"name",
					QString::fromStdString(resource.getOriginalName())
				},
				{"type", static_cast<int>(resource.getType())},
			});
		}
		return result;
	};

	std::function<QJsonObject(const ResourceTreeFolder &)> folderJson;
	folderJson = [&](const ResourceTreeFolder & folder)
	{
		QJsonArray children;
		for(const ResourceTreeFolder & child : folder.children)
			children.append(folderJson(child));
		return QJsonObject{
			{"name", folder.name},
			{"files", filesJson(folder.files)},
			{"children", children},
		};
	};

	QJsonArray groups;
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		QJsonArray folders;
		for(const ResourceTreeFolder & folder : group.folders)
			folders.append(folderJson(folder));
		groups.append(QJsonObject{
			{"name", group.name},
			{"files", filesJson(group.files)},
			{"folders", folders},
		});
	}
	defPairingServer->setResourcePickerTree(
		groups,
		sourceModCombo->currentText()
	);
}

QJsonArray HighResModDialog::guiResourceTreeGroups(
	QHash<QString, ResourcePath> & resources
) const
{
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

	const auto countFiles = [this](const std::vector<ResourcePath> & files)
	{
		Counts result;
		for(const ResourcePath & resource : files)
		{
			const QString key = resourceCacheKey(resource);
			const bool generated =
				resourceModel->generatedResourceKeys.contains(key);
			const bool excluded =
				resourceModel->generationExcludedResourceKeys.contains(key);
			const bool unavailable =
				resourceModel->unavailableResourceKeys.contains(key);
			const bool selectable = !generated && !excluded && !unavailable;
			++result.total;
			result.generated += generated ? 1 : 0;
			result.excluded += excluded ? 1 : 0;
			result.unavailable += unavailable ? 1 : 0;
			result.selectable += selectable ? 1 : 0;
			result.selected +=
				selectable && resourceModel->selectedResourceKeys.contains(key)
					? 1
					: 0;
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

	const auto encodeProcessing = [](const HighResGeneration::ResourceProcessingConfig & proc)
	{
		return QJsonObject{
			{"quantization", QJsonObject{
				{"mode", proc.quantizationMode},
				{"bits", proc.quantizationBits},
			}},
			{"denoise", QJsonObject{
				{"enabled", proc.denoiseEnabled},
				{"radius", proc.denoiseRadius},
				{"spatialSigma", std::round(proc.denoiseSpatialSigma * 100.0) / 100.0},
				{"colorSigma", std::round(proc.denoiseColorSigma * 100.0) / 100.0},
			}},
		};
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
		const QJsonArray path = [&parentPath]()
		{
			QJsonArray result = parentPath;
			return result;
		}();
		for(int index = 0; index < static_cast<int>(folder.children.size()); ++index)
		{
			const ResourceTreeFolder & child = folder.children[index];
			const QJsonArray childPath = [&path, index]()
			{
				QJsonArray result = path;
				result.append(index);
				return result;
			}();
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
			{"path", path},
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
			json["processing"] = encodeProcessing(*folder.processing);
		if(!folder.processingProfileName.isEmpty())
			json["processingProfile"] = folder.processingProfileName;
		return FolderResult{std::move(json), counts};
	};

	QJsonArray groups;
	for(int groupIndex = 0;
		groupIndex < static_cast<int>(resourceModel->resourceTreeGroups.size());
		++groupIndex)
	{
		const ResourceTreeGroup & group =
			resourceModel->resourceTreeGroups[groupIndex];
		QJsonArray children;
		Counts counts = countFiles(group.files);
		for(int folderIndex = 0;
			folderIndex < static_cast<int>(group.folders.size());
			++folderIndex)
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
			groupJson["processing"] = encodeProcessing(*group.processing);
		if(!group.processingProfileName.isEmpty())
			groupJson["processingProfile"] = group.processingProfileName;
		groups.append(groupJson);
	}
	return groups;
}

QJsonObject HighResModDialog::guiGenerationState() const
{
	const int maximum = progressBar->maximum();
	const int progress = maximum > 0
		? std::clamp(progressBar->value() * 100 / maximum, 0, 100)
		: 0;
	return {
		{"running", generationController->workerProcess->isRunning()},
		{"canGenerate", startButton->isEnabled()},
		{"selectedCount", resourceModel->selectedResourceKeys.size()},
		{"progress", progress},
		{"status", currentStatus},
		{"error", generationStatusError},
	};
}

HighResModDialog::WebSourceContext
HighResModDialog::currentWebSourceContextSnapshot() const
{
	WebSourceContext context;
	context.sourceId = activeSourceModId.isEmpty()
		? QStringLiteral("data")
		: activeSourceModId;
	context.configName = selectedConfigName();
	context.sourceModId = activeSourceModId;
	context.sourceDirectory = activeSourceDirectory;
	context.sourceLabel = activeSourceLabel;
	if(context.sourceLabel.isEmpty() && sourceModCombo != nullptr)
		context.sourceLabel = sourceModCombo->itemText(activeSourceIndex);
	context.sourceIndex = activeSourceIndex;
	context.sourceModGroups = sourceModGroups;
	context.sourceFilesystem = sourceFilesystem;
	if(resourceModel)
	{
		context.resourceModel =
			std::make_unique<HighResResourceModel>(*resourceModel);
	}
	if(mappingModel)
	{
		context.mappingModel =
			std::make_unique<HighResMappingModel>(*mappingModel);
	}
	context.previewResourceId = guiPreviewResourceId;
	context.previewFrames = guiPreviewFrames;
	context.previewFrameReferences = guiPreviewFrameReferences;
	context.previewSourceData = guiPreviewSourceData;
	context.previewGeneratedPaths = guiPreviewGeneratedPaths;
	context.previewGeneratedFactor = guiPreviewGeneratedFactor;
	return context;
}

QString HighResModDialog::webSourceContextKey(
	const QString & sourceId,
	const QString & configName
) const
{
	return guiSourceId(sourceId).toCaseFolded()
		+ QLatin1Char('|')
		+ sourceConfigName(configName).toCaseFolded();
}

bool HighResModDialog::switchWebSourceContext(
	const QString & sourceId,
	const QString & configName
)
{
	auto context = webSourceContexts.find(
		webSourceContextKey(sourceId, configName)
	);
	if(context == webSourceContexts.end())
		return false;

	std::swap(sourceFilesystem, context->second.sourceFilesystem);
	std::swap(resourceModel, context->second.resourceModel);
	std::swap(mappingModel, context->second.mappingModel);
	std::swap(activeSourceModId, context->second.sourceModId);
	std::swap(activeConfigName, context->second.configName);
	std::swap(activeSourceDirectory, context->second.sourceDirectory);
	std::swap(activeSourceLabel, context->second.sourceLabel);
	std::swap(activeSourceIndex, context->second.sourceIndex);
	std::swap(sourceModGroups, context->second.sourceModGroups);
	std::swap(guiPreviewResourceId, context->second.previewResourceId);
	std::swap(guiPreviewFrames, context->second.previewFrames);
	std::swap(
		guiPreviewFrameReferences,
		context->second.previewFrameReferences
	);
	std::swap(
		guiPreviewSourceData,
		context->second.previewSourceData
	);
	std::swap(
		guiPreviewGeneratedPaths,
		context->second.previewGeneratedPaths
	);
	std::swap(
		guiPreviewGeneratedFactor,
		context->second.previewGeneratedFactor
	);
	CResourceHandler::setCurrent(sourceFilesystem.get());
	return true;
}

QJsonObject HighResModDialog::guiRequest(
	const QString & action,
	const QJsonObject & payload,
	int & status
)
{
	if(QThread::currentThread() != thread())
	{
		if(action == QStringLiteral("bootstrap"))
			return guiBootstrapOffThread(payload, status);
		if(action == QStringLiteral("detail"))
			return guiResourceDetailOffThread(payload, status);
		if(action == QStringLiteral("metadata"))
			return guiResourceMetadataOffThread(payload, status);
		if(action == QStringLiteral("preview"))
			return guiPreviewOffThread(payload, status);
		if(action == QStringLiteral("preview-sequence"))
			return guiPreviewSequenceOffThread(payload, status);
		if(
			action == QStringLiteral("tree")
			&& payload.value("operation").toString()
				== QStringLiteral("auto-detect-animations")
		)
		{
			return guiAutoDetectAnimationsOffThread(payload, status);
		}
		QJsonObject result;
		if(!QMetaObject::invokeMethod(
			this,
			[this, &result, &status, action, payload]()
			{
				result = guiRequest(action, payload, status);
			},
			Qt::BlockingQueuedConnection
		))
		{
			status = 503;
			return {{"ok", false}, {"error", QStringLiteral("Server is stopping.")}};
		}
		return result;
	}

	const QString currentSourceId = guiSourceId(selectedSourceModId());
	const QString currentConfigName = selectedConfigName();
	const QString requestedSourceId = guiSourceId(
		payload.value("mod").toString()
	);
	const QString payloadConfig = payload.value("config").toString().trimmed();
	const QString requestedConfigName = payloadConfig.isEmpty()
		? currentConfigName
		: sourceConfigName(payloadConfig);
	if(
		requestedSourceId.compare(currentSourceId, Qt::CaseInsensitive) == 0
		&& requestedConfigName.compare(
			currentConfigName,
			Qt::CaseInsensitive
		) == 0
	)
	{
		return guiRequestForCurrentSource(action, payload, status);
	}

	if(!switchWebSourceContext(requestedSourceId, requestedConfigName))
	{
		status = 410;
		return {
			{"ok", false},
			{"error", tr("The requested source is no longer available.")},
			{"sourceId", currentSourceId},
			{"config", currentConfigName},
		};
	}
	try
	{
		QJsonObject result = guiRequestForCurrentSource(
			action,
			payload,
			status
		);
		switchWebSourceContext(requestedSourceId, requestedConfigName);
		return result;
	}
	catch(...)
	{
		switchWebSourceContext(requestedSourceId, requestedConfigName);
		throw;
	}
}

QJsonObject HighResModDialog::guiRequestForCurrentSource(
	const QString & action,
	const QJsonObject & payload,
	int & status
)
{
	const QString currentSourceId = guiSourceId(selectedSourceModId());
	const QString currentConfigName = selectedConfigName();
	if(action == QStringLiteral("bootstrap"))
	{
		if(!resourceModel->generatedScaleCacheComplete)
			primeGenerationStatusCache();
		QHash<QString, ResourcePath> resources;
		const QJsonArray groups = guiResourceTreeGroups(resources);
		QHash<QString, QSet<QString>> mappingNamesByResource;
		for(const HighResMappingGroup & group : mappingModel->groups())
		{
			for(const HighResMappingDefinition & mapping : group.mappings)
			{
				const QString mappingName = configuredMappingName(mapping);
				if(!mappingName.isEmpty())
				{
					mappingNamesByResource[resourceCacheKey(mapping.target)]
						.insert(mappingName);
				}
			}
		}
		QJsonArray rootFileIds;
		for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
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
			const auto source = resourceModel->resourceSources.find(resource);
			if(
				source != resourceModel->resourceSources.end()
				&& !source->second.empty()
			)
			{
				sourcePath = source->second.back().path;
				sourceEntry = source->second.back().entry;
			}
			const bool generated =
				resourceModel->generatedResourceKeys.contains(key);
			const bool hasGeneratedFiles =
				generatedScaleMaskForResource(resource) != 0;
			const qint64 generatedUpdatedAt = hasGeneratedFiles
				? generatedUpdatedAtForResource(resource)
				: 0;
			const bool excluded =
				resourceModel->generationExcludedResourceKeys.contains(key);
			const bool unavailable =
				resourceModel->unavailableResourceKeys.contains(key);
			QStringList mappingNames =
				mappingNamesByResource.value(key).values();
			std::sort(
				mappingNames.begin(),
				mappingNames.end(),
				[](const QString & left, const QString & right)
				{
					return left.compare(right, Qt::CaseInsensitive) < 0;
				}
			);
			QJsonObject resourceObject{
				{"id", id},
				{"name", resourceName},
				{"path", resourceName},
				{"fileName", QFileInfo(resourceName).fileName()},
				{"type", static_cast<int>(resource.getType())},
				{"isDef", resource.getType() == EResType::ANIMATION},
				{"animation", resourceModel->animationForResource(resource)},
				{"selected", resourceModel->selectedResourceKeys.contains(key)},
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
				{"reference", resourceModel->resourceReferences.value(key)},
				{
					"algorithm",
					excluded
						? QStringLiteral("none")
						: algorithmTreeKey(resourceModel->algorithmForResource(resource))
				},
			};
			const auto cachedInfo = resourceModel->resourceInfoCache.constFind(key);
			if(cachedInfo != resourceModel->resourceInfoCache.constEnd())
			{
				const bool available = cachedInfo->dimensions.isValid();
				resourceObject["width"] = available
					? cachedInfo->dimensions.width()
					: 0;
				resourceObject["height"] = available
					? cachedInfo->dimensions.height()
					: 0;
				resourceObject["frameCount"] = available
					? std::max(1, cachedInfo->frameCount)
					: 0;
				resourceObject["metadataAvailable"] = available;
			}
			if(const auto * seedConfig = resourceModel->seedConfigForResource(resource))
			{
				if(seedConfig->seed.has_value())
					resourceObject["seed"] = *seedConfig->seed;
				if(!seedConfig->frameSeeds.empty())
				{
					QJsonObject frameSeedsObject;
					for(const auto & [frameNumber, frameSeed] : seedConfig->frameSeeds)
					{
						if(frameNumber >= 1 && frameSeed >= 0)
							frameSeedsObject.insert(QString::number(frameNumber), frameSeed);
					}
					if(!frameSeedsObject.isEmpty())
						resourceObject["frameSeeds"] = frameSeedsObject;
				}
			}
			if(const auto * refineConfig = resourceModel->refineConfigForResource(resource))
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
				if(refineConfig->refine.has_value() && !refineConfig->refine->empty())
					resourceObject["refine"] = encodeRefine(*refineConfig->refine);
				if(!refineConfig->frameRefines.empty())
				{
					QJsonObject frameRefinesObject;
					for(const auto & [frameNumber, frameRefine] : refineConfig->frameRefines)
					{
						if(frameNumber >= 1 && !frameRefine.empty())
							frameRefinesObject.insert(QString::number(frameNumber), encodeRefine(frameRefine));
					}
					if(!frameRefinesObject.isEmpty())
						resourceObject["frameRefines"] = frameRefinesObject;
				}
			}
			if(const auto * edgeFeatherConfig = resourceModel->edgeFeatherConfigForResource(resource))
			{
				const auto encodeEdgeFeather = [](const HighResGeneration::ResourceEdgeFeatherConfig & feather)
				{
					QJsonObject obj{
						{"width", feather.width},
					};
					if(!feather.background.isEmpty())
						obj.insert("background", feather.background);
					if(feather.offsetX.has_value())
						obj.insert("offsetX", *feather.offsetX);
					if(feather.offsetY.has_value())
						obj.insert("offsetY", *feather.offsetY);
					if(!feather.contours.empty())
					{
						QJsonArray contoursArray;
						for(const HighResGeneration::RefineContour & contour : feather.contours)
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
				if(edgeFeatherConfig->edgeFeather.has_value()
					&& !edgeFeatherConfig->edgeFeather->empty())
				{
					resourceObject["edgeFeather"] = encodeEdgeFeather(*edgeFeatherConfig->edgeFeather);
				}
				if(!edgeFeatherConfig->frameEdgeFeathers.empty())
				{
					QJsonObject frameFeathersObject;
					for(const auto & [frameNumber, frameFeather] : edgeFeatherConfig->frameEdgeFeathers)
					{
						if(frameNumber >= 1 && !frameFeather.empty())
							frameFeathersObject.insert(QString::number(frameNumber), encodeEdgeFeather(frameFeather));
					}
					if(!frameFeathersObject.isEmpty())
						resourceObject["frameEdgeFeathers"] = frameFeathersObject;
				}
			}
			if(const auto * procConfig = resourceModel->directProcessingConfigForResource(resource))
			{
				resourceObject["processing"] = QJsonObject{
					{"quantization", QJsonObject{
						{"mode", procConfig->quantizationMode},
						{"bits", procConfig->quantizationBits},
					}},
					{"denoise", QJsonObject{
						{"enabled", procConfig->denoiseEnabled},
						{"radius", procConfig->denoiseRadius},
						{"spatialSigma", std::round(procConfig->denoiseSpatialSigma * 100.0) / 100.0},
						{"colorSigma", std::round(procConfig->denoiseColorSigma * 100.0) / 100.0},
					}},
				};
			}
			const auto procProfileIt =
				resourceModel->resourceProcessingProfileNames.find(resource);
			if(procProfileIt != resourceModel->resourceProcessingProfileNames.end()
				&& !procProfileIt->second.isEmpty())
			{
				resourceObject["processingProfile"] = procProfileIt->second;
			}
			resourceObject["mappingNames"] =
				QJsonArray::fromStringList(mappingNames);
			resourceArray.append(resourceObject);
		}

		QJsonArray scales;
		for(const int scale : selectedScales())
			scales.append(scale);
		QJsonObject result{
			{"ok", true},
			{"sourceId", currentSourceId},
			{"source", activeSourceLabel.isEmpty()
				? sourceModCombo->currentText()
				: activeSourceLabel},
			{"mod", currentSourceId},
			{"config", currentConfigName},
		};
		result["groups"] = groups;
		result["treeRoot"] = QJsonObject{
			{"id", QStringLiteral("root")},
			{"name", resourceModel->resourceTreeRootName},
			{"fileIds", rootFileIds},
		};
		result["resources"] = resourceArray;
		result["scales"] = scales;
		result["defaultSeed"] = HighResGeneration::defaultSeedVr2Seed;
		const QString procDirPath = processingDirectoryPath();
		QJsonArray profilesArray;
		QString defaultProfileName;
		QJsonObject defaultProfileConfig;
		for(const auto & profile : resourceModel->processingProfiles)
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
				defaultProfileName = profile.name;
				defaultProfileConfig = cfgJson;
			}
			profilesArray.append(QJsonObject{
				{"name", profile.name},
				{"path", QDir::toNativeSeparators(profile.filePath)},
				{"isDefault", profile.isDefault},
				{"quantization", cfgJson.value(QStringLiteral("quantization"))},
				{"denoise", cfgJson.value(QStringLiteral("denoise"))},
				{"folders", foldersArray},
				{"resourceIds", resIdsArray},
			});
		}
		result["processingDirectory"] = QDir::toNativeSeparators(procDirPath);
		result["processingProfiles"] = profilesArray;
		result["defaultProcessingName"] = defaultProfileName;
		result["hasProcessingConfig"] = !defaultProfileName.isEmpty();
		if(!defaultProfileName.isEmpty())
			result["processingConfig"] = defaultProfileConfig;
		result["generation"] = guiGenerationState();
		QJsonArray schemes;
		for(const auto & status : schemeManager->statuses())
		{
			if(!status.scheme.isUpscaleScheme())
				continue;
			const bool ready =
				status.state == HighResSchemeManager::EState::BUILT_IN
				|| status.state == HighResSchemeManager::EState::READY;
			schemes.append(QJsonObject{
				{"id", status.scheme.id},
				{"algorithm", algorithmTreeKey(status.scheme.algorithm)},
				{"name", HighResGeneration::algorithmDisplayName(status.scheme.algorithm)},
				{"summary", status.scheme.summary},
				{"tags", status.scheme.tags},
				{"installed", ready},
				{"builtIn", status.scheme.builtIn},
				{"sizeBytes", status.scheme.downloadBytes()},
				{"status", status.message},
			});
		}
		result["schemes"] = schemes;
		result["workerPath"] =
			generationController->state.workerExecutablePath;
		status = 200;
		return result;
	}

	if(action == QStringLiteral("processing"))
	{
		const QString operation = payload.value(QStringLiteral("operation"))
			.toString()
			.trimmed();
		const auto encodeProfile = [](const HighResResourceModel::ProcessingProfile & profile)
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
			return QJsonObject{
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
			};
		};
		const auto buildProfilesResponse = [this, &encodeProfile]()
		{
			QJsonArray profilesArray;
			QString defaultName;
			for(const auto & profile : resourceModel->processingProfiles)
			{
				if(profile.isDefault)
					defaultName = profile.name;
				profilesArray.append(encodeProfile(profile));
			}
			return QJsonObject{
				{"ok", true},
				{"directory", QDir::toNativeSeparators(processingDirectoryPath())},
				{"defaultName", defaultName},
				{"profiles", profilesArray},
			};
		};
		const auto parseAndValidateConfig = [](
			const QJsonObject & source,
			HighResGeneration::ResourceProcessingConfig & out,
			QString & errOut
		) -> bool
		{
			const QJsonObject quantObj = source.value(QStringLiteral("quantization")).toObject();
			const QString quantMode = quantObj
				.value(QStringLiteral("mode"))
				.toString(QStringLiteral("source"))
				.trimmed()
				.toLower();
			if(quantMode != QStringLiteral("source")
				&& quantMode != QStringLiteral("fixed")
				&& quantMode != QStringLiteral("none"))
			{
				errOut = QStringLiteral("quantization.mode must be source, fixed, or none.");
				return false;
			}
			const int quantBits = quantObj.value(QStringLiteral("bits")).toInt(8);
			if(quantBits < 1 || quantBits > 8)
			{
				errOut = QStringLiteral("quantization.bits must be between 1 and 8.");
				return false;
			}
			const QJsonObject denoiseObj = source.value(QStringLiteral("denoise")).toObject();
			const bool denoiseEnabled = denoiseObj.value(QStringLiteral("enabled")).toBool(false);
			const int denoiseRadius = denoiseObj.value(QStringLiteral("radius")).toInt(2);
			if(denoiseRadius < 0 || denoiseRadius > 8)
			{
				errOut = QStringLiteral("denoise.radius must be between 0 and 8.");
				return false;
			}
			const double spatialSigma = denoiseObj.value(QStringLiteral("spatialSigma")).toDouble(1.8);
			const double colorSigma = denoiseObj.value(QStringLiteral("colorSigma")).toDouble(18.0);
			if(!std::isfinite(spatialSigma) || spatialSigma <= 0.0 || spatialSigma > 50.0)
			{
				errOut = QStringLiteral("denoise.spatialSigma must be between 0 and 50.");
				return false;
			}
			if(!std::isfinite(colorSigma) || colorSigma <= 0.0 || colorSigma > 255.0)
			{
				errOut = QStringLiteral("denoise.colorSigma must be between 0 and 255.");
				return false;
			}
			out.quantizationMode = quantMode;
			out.quantizationBits = quantBits;
			out.denoiseEnabled = denoiseEnabled;
			out.denoiseRadius = denoiseRadius;
			out.denoiseSpatialSigma = std::round(spatialSigma * 100.0) / 100.0;
			out.denoiseColorSigma = std::round(colorSigma * 100.0) / 100.0;
			return true;
		};
		const auto findProfileIndex = [this](const QString & name) -> int
		{
			for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
			{
				if(resourceModel->processingProfiles[i].name.compare(name, Qt::CaseInsensitive) == 0)
					return i;
			}
			return -1;
		};

		if(operation == QStringLiteral("get"))
		{
			loadProcessingProfiles();
			status = 200;
			return buildProfilesResponse();
		}

		if(operation == QStringLiteral("create"))
		{
			const QString name = validatedProcessingProfileName(
				payload.value(QStringLiteral("name")).toString()
			);
			if(name.isEmpty())
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("Configuration name must be a valid filename without path separators.")},
				};
			}
			if(findProfileIndex(name) >= 0)
			{
				status = 409;
				return {
					{"ok", false},
					{"error", QStringLiteral("A post-processing configuration with this name already exists.")},
				};
			}

			HighResResourceModel::ProcessingProfile profile;
			profile.name = name;
			profile.filePath = sourceConfigProcessingProfilePath(
				selectedSourceModId(),
				selectedConfigName(),
				name
			);
			profile.isDefault = payload.value(QStringLiteral("isDefault")).toBool(false);

			const QString copyFrom = payload.value(QStringLiteral("copyFrom")).toString().trimmed();
			if(!copyFrom.isEmpty())
			{
				const int srcIdx = findProfileIndex(copyFrom);
				if(srcIdx >= 0)
					profile.config = resourceModel->processingProfiles[srcIdx].config;
			}
			if(payload.contains(QStringLiteral("quantization")) || payload.contains(QStringLiteral("denoise")))
			{
				QString valErr;
				if(!parseAndValidateConfig(payload, profile.config, valErr))
				{
					status = 400;
					return {{"ok", false}, {"error", valErr}};
				}
			}
			else if(copyFrom.isEmpty())
			{
				profile.config.quantizationMode = QStringLiteral("source");
				profile.config.quantizationBits = 8;
				profile.config.denoiseEnabled = true;
				profile.config.denoiseRadius = 2;
				profile.config.denoiseSpatialSigma = 1.8;
				profile.config.denoiseColorSigma = 18.0;
			}

			QString saveError;
			if(profile.isDefault)
			{
				for(auto & other : resourceModel->processingProfiles)
				{
					if(other.isDefault)
					{
						other.isDefault = false;
						if(!writeProcessingProfile(other, saveError))
						{
							status = 500;
							return {{"ok", false}, {"error", saveError}};
						}
					}
				}
			}
			if(!writeProcessingProfile(profile, saveError))
			{
				status = 500;
				return {{"ok", false}, {"error", saveError}};
			}
			resourceModel->processingProfiles.push_back(profile);
			std::sort(
				resourceModel->processingProfiles.begin(),
				resourceModel->processingProfiles.end(),
				[](const auto & a, const auto & b)
				{
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				}
			);
			syncProcessingBindingsFromProfiles();
			generationOptionsChanged();
			QJsonObject resp = buildProfilesResponse();
			resp["profile"] = encodeProfile(profile);
			status = 200;
			return resp;
		}

		if(operation == QStringLiteral("save"))
		{
			const QString originalName = payload.value(QStringLiteral("name")).toString().trimmed();
			const QString requestedNewName = payload.value(QStringLiteral("newName")).toString().trimmed();
			const QString targetName = validatedProcessingProfileName(
				requestedNewName.isEmpty() ? originalName : requestedNewName
			);
			if(targetName.isEmpty())
			{
				status = 400;
				return {
					{"ok", false},
					{"error", QStringLiteral("Configuration name must be a valid filename without path separators.")},
				};
			}

			int idx = originalName.isEmpty() ? findProfileIndex(targetName) : findProfileIndex(originalName);
			const bool isRename = idx >= 0
				&& targetName.compare(resourceModel->processingProfiles[idx].name, Qt::CaseInsensitive) != 0;
			if(isRename && findProfileIndex(targetName) >= 0)
			{
				status = 409;
				return {
					{"ok", false},
					{"error", QStringLiteral("Another post-processing configuration already uses that name.")},
				};
			}

			HighResGeneration::ResourceProcessingConfig parsedCfg;
			QString valErr;
			if(!parseAndValidateConfig(payload, parsedCfg, valErr))
			{
				status = 400;
				return {{"ok", false}, {"error", valErr}};
			}

			QString oldFilePath;
			if(idx < 0)
			{
				HighResResourceModel::ProcessingProfile created;
				created.name = targetName;
				created.filePath = sourceConfigProcessingProfilePath(
					selectedSourceModId(),
					selectedConfigName(),
					targetName
				);
				resourceModel->processingProfiles.push_back(std::move(created));
				idx = static_cast<int>(resourceModel->processingProfiles.size()) - 1;
			}
			else
			{
				oldFilePath = resourceModel->processingProfiles[idx].filePath;
			}

			auto & profile = resourceModel->processingProfiles[idx];
			profile.name = targetName;
			profile.filePath = sourceConfigProcessingProfilePath(
				selectedSourceModId(),
				selectedConfigName(),
				targetName
			);
			profile.config = parsedCfg;
			if(payload.contains(QStringLiteral("isDefault")))
				profile.isDefault = payload.value(QStringLiteral("isDefault")).toBool(false);

			QSet<int> extraDirty;
			if(payload.contains(QStringLiteral("folders")) && payload.value(QStringLiteral("folders")).isArray())
			{
				std::vector<QStringList> nextFolders;
				for(const QJsonValue & val : payload.value(QStringLiteral("folders")).toArray())
				{
					QStringList parts;
					for(const QJsonValue & seg : val.toArray())
					{
						const QString s = seg.toString().trimmed();
						if(!s.isEmpty())
							parts.push_back(s);
					}
					if(!parts.isEmpty()
						&& std::find(nextFolders.begin(), nextFolders.end(), parts) == nextFolders.end())
					{
						nextFolders.push_back(std::move(parts));
					}
				}
				profile.folders = std::move(nextFolders);
				for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
				{
					if(i == idx)
						continue;
					auto & other = resourceModel->processingProfiles[i];
					const size_t before = other.folders.size();
					other.folders.erase(
						std::remove_if(
							other.folders.begin(),
							other.folders.end(),
							[&profile](const QStringList & fp)
							{
								return std::find(profile.folders.begin(), profile.folders.end(), fp) != profile.folders.end();
							}
						),
						other.folders.end()
					);
					if(other.folders.size() != before)
						extraDirty.insert(i);
				}
			}

			if(payload.contains(QStringLiteral("resourceIds")) && payload.value(QStringLiteral("resourceIds")).isArray())
			{
				const std::vector<ResourcePath> nextResources =
					guiResourcesByIds(payload.value(QStringLiteral("resourceIds")).toArray());
				profile.resources = nextResources;
				for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
				{
					if(i == idx)
						continue;
					auto & other = resourceModel->processingProfiles[i];
					const size_t before = other.resources.size();
					other.resources.erase(
						std::remove_if(
							other.resources.begin(),
							other.resources.end(),
							[&nextResources](const ResourcePath & res)
							{
								return std::find(nextResources.begin(), nextResources.end(), res) != nextResources.end();
							}
						),
						other.resources.end()
					);
					if(other.resources.size() != before)
						extraDirty.insert(i);
				}
			}

			if(profile.isDefault)
			{
				for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
				{
					if(i != idx && resourceModel->processingProfiles[i].isDefault)
					{
						resourceModel->processingProfiles[i].isDefault = false;
						extraDirty.insert(i);
					}
				}
			}

			QString saveError;
			if(!writeProcessingProfile(profile, saveError))
			{
				status = 500;
				return {{"ok", false}, {"error", saveError}};
			}
			for(int otherIdx : extraDirty)
			{
				if(!writeProcessingProfile(resourceModel->processingProfiles[otherIdx], saveError))
				{
					status = 500;
					return {{"ok", false}, {"error", saveError}};
				}
			}
			if(isRename && !oldFilePath.isEmpty()
				&& oldFilePath.compare(profile.filePath, Qt::CaseInsensitive) != 0
				&& QFileInfo(oldFilePath).isFile())
			{
				QFile::remove(oldFilePath);
			}
			const QString legacyRootProcessing = QDir(
				sourceConfigDirectory(selectedSourceModId(), selectedConfigName())
			).filePath(QStringLiteral("processing.json"));
			if(QFileInfo(legacyRootProcessing).isFile())
				QFile::remove(legacyRootProcessing);

			const QJsonObject savedEncoded = encodeProfile(profile);
			std::sort(
				resourceModel->processingProfiles.begin(),
				resourceModel->processingProfiles.end(),
				[](const auto & a, const auto & b)
				{
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				}
			);
			syncProcessingBindingsFromProfiles();
			generationOptionsChanged();
			QJsonObject resp = buildProfilesResponse();
			resp["profile"] = savedEncoded;
			status = 200;
			return resp;
		}

		if(operation == QStringLiteral("delete"))
		{
			const QString name = payload.value(QStringLiteral("name")).toString().trimmed();
			const int idx = findProfileIndex(name);
			if(idx < 0)
			{
				status = 404;
				return {
					{"ok", false},
					{"error", QStringLiteral("Post-processing configuration was not found.")},
				};
			}
			const QString filePath = resourceModel->processingProfiles[idx].filePath;
			if(QFileInfo(filePath).isFile() && !QFile::remove(filePath))
			{
				status = 500;
				return {
					{"ok", false},
					{"error", QStringLiteral("Failed to remove post-processing configuration file.")},
				};
			}
			resourceModel->processingProfiles.erase(
				resourceModel->processingProfiles.begin() + idx
			);
			syncProcessingBindingsFromProfiles();
			generationOptionsChanged();
			status = 200;
			return buildProfilesResponse();
		}
	}

	if(action == QStringLiteral("image-process"))
	{
		const QString operation = payload.value(QStringLiteral("operation"))
			.toString()
			.trimmed();
		const QString dirPath = sourceConfigImageProcessDirectory(
			currentSourceId,
			currentConfigName
		);
		const auto readProcessDocument = [](const QString & filePath, QJsonObject & outObj) -> bool
		{
			QFile file(filePath);
			if(!file.open(QIODevice::ReadOnly))
				return false;
			QJsonParseError err;
			const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
			if(err.error != QJsonParseError::NoError || !doc.isObject())
				return false;
			outObj = doc.object();
			return true;
		};
		const auto listPresets = [&]() -> QJsonArray
		{
			QJsonArray presets;
			const QDir dir(dirPath);
			if(!dir.exists())
				return presets;
			const QFileInfoList entries = dir.entryInfoList(
				{QStringLiteral("*.json")},
				QDir::Files,
				QDir::Name
			);
			for(const QFileInfo & info : entries)
			{
				QJsonObject doc;
				if(!readProcessDocument(info.absoluteFilePath(), doc))
					continue;
				const QJsonArray items = doc.value(QStringLiteral("items")).toArray();
				QStringList opTypes;
				QJsonArray itemRefs;
				for(const QJsonValue & iv : items)
				{
					const QJsonObject itemObj = iv.toObject();
					itemRefs.append(QJsonObject{
						{"source", itemObj.value(QStringLiteral("source")).toString()},
						{"target", itemObj.value(QStringLiteral("target")).toString()},
					});
					const QJsonArray ops = itemObj.value(QStringLiteral("operations")).toArray();
					for(const QJsonValue & ov : ops)
					{
						const QString t = ov.toObject().value(QStringLiteral("type")).toString().trimmed();
						if(!t.isEmpty() && !opTypes.contains(t))
							opTypes.push_back(t);
					}
				}
				const QJsonObject firstItem = items.isEmpty() ? QJsonObject{} : items.first().toObject();
				presets.append(QJsonObject{
					{"name", info.completeBaseName()},
					{"title", doc.value(QStringLiteral("name")).toString(info.completeBaseName())},
					{"description", doc.value(QStringLiteral("description")).toString()},
					{"filePath", QDir::toNativeSeparators(info.absoluteFilePath())},
					{"itemCount", items.size()},
					{"firstSource", firstItem.value(QStringLiteral("source")).toString()},
					{"firstTarget", firstItem.value(QStringLiteral("target")).toString()},
					{"items", itemRefs},
					{"operationTypes", QJsonArray::fromStringList(opTypes)},
					{"updatedAtMs", info.lastModified().toMSecsSinceEpoch()},
				});
			}
			return presets;
		};

		if(operation == QStringLiteral("list"))
		{
			status = 200;
			return {
				{"ok", true},
				{"directory", QDir::toNativeSeparators(dirPath)},
				{"presets", listPresets()},
			};
		}

		if(operation == QStringLiteral("get"))
		{
			const QString rawName = payload.value(QStringLiteral("name")).toString();
			const QString safeName = validatedProcessingProfileName(rawName);
			if(safeName.isEmpty())
			{
				status = 400;
				return {{"ok", false}, {"error", QStringLiteral("Invalid image process preset name.")}};
			}
			const QString filePath = sourceConfigImageProcessProfilePath(
				currentSourceId,
				currentConfigName,
				safeName
			);
			QJsonObject doc;
			if(!readProcessDocument(filePath, doc))
			{
				status = 404;
				return {{"ok", false}, {"error", QStringLiteral("Image process preset was not found.")}};
			}
			status = 200;
			return {
				{"ok", true},
				{"name", safeName},
				{"filePath", QDir::toNativeSeparators(filePath)},
				{"document", doc},
			};
		}

		if(operation == QStringLiteral("save"))
		{
			const QString rawName = payload.value(QStringLiteral("name")).toString();
			const QString rawNewName = payload.value(QStringLiteral("newName")).toString().trimmed();
			const QString safeName = validatedProcessingProfileName(rawName);
			const QString targetName = rawNewName.isEmpty()
				? safeName
				: validatedProcessingProfileName(rawNewName);
			if(targetName.isEmpty())
			{
				status = 400;
				return {{"ok", false}, {"error", QStringLiteral("Invalid image process preset name.")}};
			}
			const QJsonObject incomingDoc = payload.contains(QStringLiteral("document"))
				? payload.value(QStringLiteral("document")).toObject()
				: payload;
			QJsonObject doc;
			doc["version"] = 1;
			doc["name"] = incomingDoc.value(QStringLiteral("name")).toString(targetName).trimmed();
			if(doc["name"].toString().isEmpty())
				doc["name"] = targetName;
			const QString desc = incomingDoc.value(QStringLiteral("description")).toString().trimmed();
			if(!desc.isEmpty())
				doc["description"] = desc;
			doc["items"] = incomingDoc.value(QStringLiteral("items")).toArray();

			QDir().mkpath(dirPath);
			const QString oldPath = safeName.isEmpty()
				? QString()
				: sourceConfigImageProcessProfilePath(currentSourceId, currentConfigName, safeName);
			const QString targetPath = sourceConfigImageProcessProfilePath(
				currentSourceId,
				currentConfigName,
				targetName
			);
			if(!oldPath.isEmpty()
				&& oldPath.compare(targetPath, Qt::CaseInsensitive) != 0
				&& QFileInfo(targetPath).isFile())
			{
				status = 409;
				return {{"ok", false}, {"error", QStringLiteral("An image process preset with that name already exists.")}};
			}
			QFile outFile(targetPath);
			if(!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
			{
				status = 500;
				return {{"ok", false}, {"error", QStringLiteral("Failed to write image process preset file.")}};
			}
			outFile.write(QJsonDocument(doc).toJson(QJsonDocument::Indented));
			outFile.close();
			if(!oldPath.isEmpty()
				&& oldPath.compare(targetPath, Qt::CaseInsensitive) != 0
				&& QFileInfo(oldPath).isFile())
			{
				QFile::remove(oldPath);
			}
			QString mappingReloadError;
			mappingModel->load(currentSourceId, currentConfigName, mappingReloadError);
			generationOptionsChanged();
			status = 200;
			return {
				{"ok", true},
				{"name", targetName},
				{"filePath", QDir::toNativeSeparators(targetPath)},
				{"document", doc},
				{"presets", listPresets()},
			};
		}

		if(operation == QStringLiteral("delete"))
		{
			const QString safeName = validatedProcessingProfileName(
				payload.value(QStringLiteral("name")).toString()
			);
			if(safeName.isEmpty())
			{
				status = 400;
				return {{"ok", false}, {"error", QStringLiteral("Invalid image process preset name.")}};
			}
			const QString filePath = sourceConfigImageProcessProfilePath(
				currentSourceId,
				currentConfigName,
				safeName
			);
			if(!QFileInfo(filePath).isFile())
			{
				status = 404;
				return {{"ok", false}, {"error", QStringLiteral("Image process preset was not found.")}};
			}
			if(!QFile::remove(filePath))
			{
				status = 500;
				return {{"ok", false}, {"error", QStringLiteral("Failed to delete image process preset file.")}};
			}
			QString mappingReloadError;
			mappingModel->load(currentSourceId, currentConfigName, mappingReloadError);
			generationOptionsChanged();
			status = 200;
			return {
				{"ok", true},
				{"presets", listPresets()},
			};
		}
	}

	if(action == QStringLiteral("generation-status"))
	{
		status = 200;
		return {
			{"ok", true},
			{"generation", guiGenerationState()},
		};
	}

	if(action == QStringLiteral("generate"))
	{
		if(!startButton->isEnabled())
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("Select at least one category with ungenerated resources.")},
				{"generation", guiGenerationState()},
			};
		}
		const QString error = startGenerationInternal(false, true);
		if(!error.isEmpty() || !generationController->workerProcess->isRunning())
		{
			QString errorMessage = error;
			if(errorMessage.isEmpty())
			{
				errorMessage = currentStatus.isEmpty()
					? tr("Generation could not be started.")
					: currentStatus;
			}
			status = 409;
			return {
				{"ok", false},
				{"error", errorMessage},
				{"generation", guiGenerationState()},
			};
		}
		status = 200;
		return {
			{"ok", true},
			{"generation", guiGenerationState()},
		};
	}

	if(action == QStringLiteral("detail"))
		return guiResourceDetail(payload, status);

	if(action == QStringLiteral("metadata"))
		return guiResourceMetadata(payload, status);

	if(action == QStringLiteral("preview"))
		return guiPreviewRequest(payload, status);

	if(action == QStringLiteral("preview-sequence"))
		return guiPreviewSequenceRequest(payload, status);

	if(action == QStringLiteral("tree"))
		return guiTreeRequest(payload, status);

	if(action == QStringLiteral("resource-action"))
		return guiResourceActionRequest(payload, status);

	if(action == QStringLiteral("deletion-status"))
	{
		status = 200;
		return {
			{"ok", true},
			{"running", deletionRunning.load()},
			{"error", deletionStatusError},
		};
	}

	if(action == QStringLiteral("select"))
	{
		resourceModel->selectedResourceKeys.clear();
		for(const ResourcePath & resource : guiResourcesByIds(payload.value("ids").toArray()))
		{
			const QString key = resourceCacheKey(resource);
			if(
				!resourceModel->generatedResourceKeys.contains(key)
				&& !resourceModel->generationExcludedResourceKeys.contains(key)
				&& !resourceModel->unavailableResourceKeys.contains(key)
			)
			{
				resourceModel->selectedResourceKeys.insert(key);
			}
		}
		if(
			!resourceModel->selectedResourceKeys.isEmpty()
			&& categoryTreeEnabledCheckBox != nullptr
			&& !categoryTreeEnabledCheckBox->isChecked()
		)
		{
			const QSignalBlocker blocker(categoryTreeEnabledCheckBox);
			categoryTreeEnabledCheckBox->setChecked(true);
			updateGenerationScopeEnabledState();
		}
		resourceModel->selectionInitialized = true;
		refreshGenerationStatus();
		updateEstimateLabel();
		if(!resourceModel->selectedResourceKeys.isEmpty() && !startButton->isEnabled())
		{
			logGlobal->warn(
				"Web selection saved (%d resources) but startButton remains disabled: treeReady=%d categoryTreeEnabled=%d scales=%d running=%d benchmark=%d targets=%d",
				static_cast<int>(resourceModel->selectedResourceKeys.size()),
				static_cast<int>(resourceModel->treeReady),
				static_cast<int>(isCategoryTreeEnabled()),
				static_cast<int>(selectedScales().size()),
				static_cast<int>(generationController->workerProcess->isRunning()),
				static_cast<int>(generationController->state.benchmarkRunning),
				static_cast<int>(effectiveGenerationSelection().allTargetResources.size())
			);
		}
		status = 200;
		QJsonObject result{{"ok", true}};
		result["selectedIds"] = guiSelectedResourceIds();
		result["generation"] = guiGenerationState();
		return result;
	}

	if(action == QStringLiteral("scales"))
	{
		QJsonArray values = payload.value("values").toArray();
		const QSignalBlocker blocker2(scale2CheckBox);
		const QSignalBlocker blocker3(scale3CheckBox);
		const QSignalBlocker blocker4(scale4CheckBox);
		QSet<int> selected;
		for(const QJsonValue & value : values)
			selected.insert(value.toInt());
		scale2CheckBox->setChecked(selected.contains(2));
		scale3CheckBox->setChecked(selected.contains(3));
		scale4CheckBox->setChecked(selected.contains(4));
		scalesChanged();
		status = 200;
		return {{"ok", true}, {"scales", values}};
	}

	if(action == QStringLiteral("action"))
	{
		const QString command = payload.value("command").toString();
		if(command == QStringLiteral("mapping"))
		{
			std::optional<ResourcePath> initial;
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
						initial = resource;
						break;
					}
				}
				if(initial)
					break;
			}
			QMetaObject::invokeMethod(
				this,
				[this, initial]()
				{
					openMappingSelection(initial);
				},
				Qt::QueuedConnection
			);
		}
		else if(command == QStringLiteral("def-pairing"))
		{
			QMetaObject::invokeMethod(
				this,
				[this]()
				{
					openDefPairingEditor();
				},
				Qt::QueuedConnection
			);
		}
		else if(command == QStringLiteral("recommended"))
		{
			selectRecommendedTreeResources();
		}
		else if(command == QStringLiteral("worker"))
		{
			QMetaObject::invokeMethod(
				this,
				[this]()
				{
					chooseWorkerExecutable();
				},
				Qt::QueuedConnection
			);
		}
		else if(command == QStringLiteral("save-tree"))
		{
			QMetaObject::invokeMethod(
				this,
				[this]()
				{
					QString error;
					if(!writeResourceTree(error))
					{
						logGlobal->error(
							"Failed to save resource tree: %s",
							error.toStdString()
						);
					}
				},
				Qt::QueuedConnection
			);
		}
		else
		{
			status = 400;
			return {
				{"ok", false},
				{"error", tr("Unknown GUI action.")},
			};
		}
		status = 200;
		QJsonObject result{{"ok", true}};
		if(command == QStringLiteral("recommended"))
			result["selectedIds"] = guiSelectedResourceIds();
		return result;
	}

	status = 400;
	return {
		{"ok", false},
		{"error", tr("Unknown GUI request.")},
	};
}

void HighResModDialog::openAdvancedGui()
{
	QString error;
	if(!ensureWebServer(error))
	{
		QMessageBox::critical(
			this,
			tr("Advanced GUI"),
			tr("Failed to start the Advanced GUI: %1").arg(error)
		);
		return;
	}

	QUrl url = webServer->url(
		QStringLiteral("main/") + guiSourceId(selectedSourceModId())
	);
	QUrlQuery query;
	query.addQueryItem("config", selectedConfigName());
	const QString guiLanguage = HighResLocalization::currentState().languageId;
	if(!guiLanguage.isEmpty())
		query.addQueryItem(QStringLiteral("lang"), guiLanguage);
	url.setQuery(query);
	logGlobal->info("Opening Advanced GUI in browser: %s", url.toString().toStdString());
	if(!QDesktopServices::openUrl(url))
	{
		logGlobal->warn(
			"Failed to open Advanced GUI in browser: %s",
			url.toString().toStdString()
		);
		QMessageBox::warning(
			this,
			tr("Advanced GUI"),
			tr("Failed to open the Advanced GUI in the default browser.")
		);
	}
}

void HighResModDialog::updateEstimateLabel()
{
	if(estimateLabel == nullptr || estimateLabel->isHidden())
		return;
	if(generationController->state.showLastRunSummary && generationController->state.lastRunDurationMs >= 0 && generationController->state.lastRunSizeBytes >= 0)
	{
		estimateLabel->setText(
			tr("Last run: actual time %1 | output size %2")
				.arg(formatEstimatedDuration(generationController->state.lastRunDurationMs))
				.arg(formatEstimatedSize(generationController->state.lastRunSizeBytes))
		);
		return;
	}

	const qint64 displayedResourceCount =
		generationController->state.currentResourceUnitCount;
	if(displayedResourceCount == 0)
	{
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Outputs %3 | Size %4 | Time %5")
				.arg(0)
				.arg(0)
				.arg(0)
				.arg(QStringLiteral("-"))
				.arg(QStringLiteral("-"))
		);
		return;
	}
	QString timeText;
	if(selectionLocked)
	{
		const size_t activeMappings =
			static_cast<size_t>(generationController->state.activeMappingCount);
		const QString finish = generationController->state.expectedFinishAt.isValid()
			? formatRunStartTime(generationController->state.expectedFinishAt)
			: tr("pending measurement");
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Outputs %3 | Size %4 | Start %5 | Finish %6")
				.arg(displayedResourceCount)
				.arg(activeMappings)
				.arg(generationController->state.currentTaskCount)
				.arg(formatEstimatedSize(generationController->state.frozenEstimateBytes))
				.arg(formatRunStartTime(generationController->state.runStartedAt))
				.arg(finish)
		);
		return;
	}
	const size_t activeMappings =
		effectiveGenerationSelection().activeMappingGroupCount;
	if(generationController->state.currentEstimateMs > 0)
	{
		QString duration = formatEstimatedDuration(generationController->state.currentEstimateMs);
		if(generationController->state.benchmarkRunning)
			timeText = tr("Time %1 (calibrating)").arg(duration);
		else if(generationController->state.benchmarkFailed)
			timeText = tr("Time %1 (reference)").arg(duration);
		else
			timeText = tr("Time %1").arg(duration);
	}
	else if(generationController->state.benchmarkRunning)
		timeText = tr("Calibrating...");
	else
		timeText = tr("Timing failed");
	estimateLabel->setText(
		tr("Resources %1 | Mappings %2 | Outputs %3 | Size %4 | %5")
			.arg(displayedResourceCount)
			.arg(activeMappings)
			.arg(generationController->state.currentTaskCount)
			.arg(formatEstimatedSize(generationController->state.currentEstimateBytes))
			.arg(timeText)
	);
}


void HighResModDialog::updateElapsedTime()
{
	if(!selectionLocked || !generationController->state.runElapsedTimer.isValid())
	{
		progressBar->clearGenerationMetrics();
		return;
	}

	const QDateTime now = QDateTime::currentDateTime();
	qint64 remainingMs = generationController->state.expectedFinishAt.isValid()
		? std::max<qint64>(0, now.msecsTo(generationController->state.expectedFinishAt))
		: -1;
	if(progressBar->value() >= progressBar->maximum())
		remainingMs = 0;

	QString center;
	if(generationController->state.currentTotal > 0)
		center = tr("Outputs %1/%2")
			.arg(generationController->state.currentCompleted)
			.arg(generationController->state.currentTotal);
	progressBar->setGenerationMetrics(
		tr("Elapsed %1").arg(formatEstimatedDuration(std::max<qint64>(0, generationController->state.runElapsedTimer.elapsed()))),
		center,
		remainingMs >= 0
			? tr("ETA %1").arg(formatEstimatedDuration(remainingMs))
			: tr("ETA --")
	);
}


void HighResModDialog::updateStartButtonState()
{
	const bool hasTasks =
		resourceModel->treeReady
		&& !effectiveGenerationSelection().allTargetResources.empty();
	startButton->setEnabled(
		hasTasks
		&& !generationController->workerProcess->isRunning()
		&& !generationController->state.benchmarkRunning
		&& !selectedScales().empty()
	);
	updateGenerationScopeSummaries();
	scheduleEstimate();
}


void HighResModDialog::setStatusText(const QString & status)
{
	currentStatus = status;
	QString display = status.simplified();
	progressBar->setStatusText(display);
	progressBar->setToolTip(display);
}


void HighResModDialog::logStartupInfo(const QString & message) const
{
	logGlobal->info("Qt GUI startup info: %s", message.toStdString());
	QMetaObject::invokeMethod(
		generationController->generator,
		[generator = generationController->generator, message]()
		{
			generator->logSessionInfo(message);
		},
		Qt::QueuedConnection
	);
}

void HighResModDialog::appendUiLog(int level, const QString & message)
{
	uiLogEntries.push_back({level, message});
	constexpr int maxBufferedEntries = 5000;
	if(uiLogEntries.size() > maxBufferedEntries)
		uiLogEntries.remove(0, uiLogEntries.size() - maxBufferedEntries);
	if(level >= uiLogLevelThreshold)
		appendPlainTextPreservingScroll(logView, message);
}

void HighResModDialog::flushUiLogs()
{
	if(guiLogTargetPtr == nullptr)
		return;
	const auto batch = guiLogTargetPtr->takePending();
	if(batch.isEmpty())
		return;

	const bool logVisible = logView != nullptr && logView->isVisible();
	QStringList visible;
	if(logVisible)
		visible.reserve(batch.size());
	for(const auto & entry : batch)
	{
		uiLogEntries.push_back({entry.level, entry.message});
		if(logVisible && entry.level >= uiLogLevelThreshold)
			visible.push_back(entry.message);
	}
	constexpr int maxBufferedEntries = 5000;
	if(uiLogEntries.size() > maxBufferedEntries)
		uiLogEntries.remove(0, uiLogEntries.size() - maxBufferedEntries);
	if(!logVisible)
	{
		uiLogViewDirty = true;
		return;
	}
	if(!visible.isEmpty())
		appendPlainTextPreservingScroll(logView, visible.join(QLatin1Char('\n')));
}

void HighResModDialog::rebuildUiLogView()
{
	QStringList visible;
	for(const UiLogEntry & entry : uiLogEntries)
	{
		if(entry.level >= uiLogLevelThreshold)
			visible.push_back(entry.message);
	}
	setPlainTextPreservingScroll(logView, visible.join(QLatin1Char('\n')));
}


void HighResModDialog::benchmarkPerformance()
{
	generationController->state.benchmarkRunning = true;
	generationController->state.benchmarkSucceeded = false;
	generationController->state.benchmarkFailed = false;
	if(generationController->state.realEsrganModelDirectory.isEmpty())
	{
		generationController->state.benchmarkRunning = false;
		generationController->state.benchmarkFailed = true;
		setStatusText(tr("Performance benchmark failed; using reference timing."));
		updateStartButtonState();
		return;
	}

	setStatusText(tr("Benchmarking the current Real-ESRGAN backend..."));
	QMetaObject::invokeMethod(
		generationController->generator,
		[generator = generationController->generator, modelDirectory = generationController->state.realEsrganModelDirectory]()
		{
			generator->benchmark(modelDirectory);
		},
		Qt::QueuedConnection
	);
}

void HighResModDialog::openSchemeManager()
{
	setAdvancedPanelVisible(true);
	if(diagnosticTabs != nullptr && schemesPanel != nullptr)
		diagnosticTabs->setCurrentWidget(schemesPanel);
}

void HighResModDialog::refreshSchemePresentation()
{
	int readyCount = 0;
	const auto statuses = schemeManager->statuses();
	QStringList tooltipLines;
	for(const auto & status : statuses)
	{
		const bool ready =
			status.state == HighResSchemeManager::EState::BUILT_IN
			|| status.state == HighResSchemeManager::EState::READY;
		if(ready)
			++readyCount;
		tooltipLines.push_back(
			QStringLiteral("%1: %2").arg(status.scheme.name, status.message)
		);
	}
	if(diagnosticTabs != nullptr && schemesPanel != nullptr)
	{
		const int idx = diagnosticTabs->indexOf(schemesPanel);
		if(idx >= 0)
		{
			diagnosticTabs->setTabText(
				idx,
				tr("Required software (%1/%2)")
					.arg(readyCount)
					.arg(statuses.size())
			);
			diagnosticTabs->setTabToolTip(idx, tooltipLines.join(QLatin1Char('\n')));
		}
	}

	const auto realEsrgan = schemeManager->statusForAlgorithm(
		HighResModGenerator::EAlgorithm::REALESRGAN
	);
	const bool realEsrganReady =
		realEsrgan.state == HighResSchemeManager::EState::BUILT_IN
		|| realEsrgan.state == HighResSchemeManager::EState::READY;
	generationController->state.realEsrganModelDirectory = realEsrganReady
		? schemeManager->modelDirectoryFor(
			HighResModGenerator::EAlgorithm::REALESRGAN
		)
		: QString();
}


void HighResModDialog::openAnimationMappingEditor()
{
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;

	QString error;
	if(!ensureWebServer(error))
	{
		QMessageBox::critical(
			messageParent,
			tr("Animation frame mapping"),
			tr("Failed to start the local mapping page: %1").arg(error)
		);
		return;
	}
	const QUrl url = webServer->url(QStringLiteral("mapping/animation"));
	logGlobal->info(
		"Opening animation mapping editor in browser: %s",
		url.toString().toStdString()
	);
	if(!QDesktopServices::openUrl(url))
	{
		logGlobal->warn(
			"Failed to open animation mapping editor in browser: %s",
			url.toString().toStdString()
		);
		QMessageBox::warning(
			messageParent,
			tr("Animation frame mapping"),
			tr("Failed to open the mapping page in the default browser.")
		);
	}
}

void HighResModDialog::openDefPairingEditor()
{
	QString error;
	if(!ensureWebServer(error))
	{
		logGlobal->error(
			"Failed to start the local DEF pairing page: %s",
			error.toStdString()
		);
		return;
	}
	defPairingServer->setManualCutoutHandler(
		[this](
			const ResourcePath &,
			const QString & mappingName,
			const QString & pair,
			int frame
		)
		{
			if(QThread::currentThread() == thread())
				return openManualContourEditor(mappingName, pair, frame);
			QString error;
			if(!QMetaObject::invokeMethod(
				this,
				[this, &error, mappingName, pair, frame]()
				{
					error = openManualContourEditor(mappingName, pair, frame);
				},
				Qt::BlockingQueuedConnection
			))
			{
				return QStringLiteral("Server is stopping.");
			}
			return error;
		}
	);
	defPairingServer->setActiveModId(
		guiSourceId(selectedSourceModId()),
		selectedConfigName()
	);
	syncDefPairingResourceTree();

	QUrl url = webServer->url(QStringLiteral("mapping/def-pairing"));
	QUrlQuery query;
	query.addQueryItem("mod", guiSourceId(selectedSourceModId()));
	query.addQueryItem("config", selectedConfigName());
	url.setQuery(query);
	logGlobal->info(
		"Opening DEF pairing editor in browser: %s",
		url.toString().toStdString()
	);
	if(!QDesktopServices::openUrl(url))
	{
		logGlobal->warn(
			"Failed to open the DEF pairing page in the default browser: %s",
			url.toString().toStdString()
		);
	}
}

QString HighResModDialog::openCutoutBoundaryEditor(
	const ResourcePath & source,
	int frame,
	bool showDialogs,
	bool openInBrowser
)
{
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;
	QString error;
	if(!ensureWebServer(error))
	{
		const QString message = tr("Failed to start the local cutout editor: %1").arg(error);
		logGlobal->error("%s", message.toStdString());
		if(showDialogs)
			QMessageBox::critical(messageParent, tr("Manual cutout"), message);
		return message;
	}
	const HighResModGenerator::ForegroundCutoutSource extra{
		source,
		{},
		4,
	};
	if(openInBrowser)
		cutoutBoundaryServer->setExtraSources({extra});
	else
		cutoutBoundaryServer->addExtraSource(extra);
	if(!openInBrowser)
		return {};
	QUrl url = webServer->url(QStringLiteral("cutout/boundary"));
	url.setQuery(QStringLiteral("frame=%1").arg(frame));
	logGlobal->info(
		"Opening cutout boundary editor in browser: %s",
		url.toString().toStdString()
	);
	if(!QDesktopServices::openUrl(url))
	{
		const QString message = tr("Failed to open the cutout editor in the default browser.");
		logGlobal->warn("%s", message.toStdString());
		if(showDialogs)
			QMessageBox::warning(messageParent, tr("Manual cutout"), message);
		return message;
	}
	return {};
}

QString HighResModDialog::openManualContourEditor(
	const QString & mappingName,
	const QString & pair,
	int frame
)
{
	QString error;
	if(!ensureWebServer(error))
	{
		const QString message = tr("Failed to start the contour editor: %1").arg(error);
		logGlobal->error("%s", message.toStdString());
		return message;
	}
	QUrl url = webServer->url(QStringLiteral("cutout/contour"));
	if(!mappingName.isEmpty())
	{
		url.setQuery(
			QStringLiteral("mapping=%1").arg(
				QString::fromLatin1(QUrl::toPercentEncoding(mappingName))
			)
		);
	}
	if(!pair.isEmpty())
	{
		url.setFragment(
			QStringLiteral("pair=%1").arg(
				QString::fromLatin1(QUrl::toPercentEncoding(pair))
			)
		);
	}
	else
	{
		url.setFragment(QStringLiteral("frame=%1").arg(std::max(0, frame)));
	}
	logGlobal->info(
		"Opening manual contour editor in browser: %s",
		url.toString().toStdString()
	);
	if(!QDesktopServices::openUrl(url))
	{
		const QString message = tr("Failed to open the contour editor in the default browser.");
		logGlobal->warn("%s", message.toStdString());
		return message;
	}
	return {};
}

void HighResModDialog::openMappingSelection(
	std::optional<ResourcePath> initialSource
)
{
	HighResMappingDialog dialog(
		*mappingModel,
		[this]()
		{
			openAnimationMappingEditor();
		},
		[this](const ResourcePath & source)
		{
			openCutoutBoundaryEditor(source);
		},
		std::move(initialSource),
		this
	);
	if(dialog.exec() != QDialog::Accepted)
		return;
	*mappingModel = dialog.resultModel();
	mappingModel->setSelectedGroupIds(dialog.selectedGroupIds());
	mappingModel->saveSelection();
	QString saveError;
	if(!mappingModel->saveUserMappings(saveError))
	{
		QMessageBox::warning(
			this,
			tr("Generation mappings"),
			tr("Could not save the mapping configuration: %1").arg(saveError)
		);
	}
	rebuildMappingScopeTree();
	updateStartButtonState();
}

void HighResModDialog::setBusy(bool busy)
{
	selectionLocked = busy;
	scale2CheckBox->setEnabled(!busy);
	scale3CheckBox->setEnabled(!busy);
	scale4CheckBox->setEnabled(!busy);
	sourceModCombo->setEnabled(!busy && !sourceLoading);
	sourceConfigCombo->setEnabled(
		!busy && !sourceLoading && !deletionRunning
	);
	if(schemesPanel != nullptr)
		schemesPanel->setEnabled(!busy);
	updateGenerationScopeEnabledState();
	saveTreeButton->setEnabled(resourceModel->treeReady && !busy);
	resourceTable->setEnabled(true);
	previewScrollArea->setEnabled(true);
	previewZoom->setEnabled(true);
	estimateLabel->setEnabled(!busy);
	startButton->setEnabled(false);
	cancelButton->setEnabled(busy);
	setSelectionLocked(busy);
	updateElapsedTime();
	if(busy)
		updateEstimateLabel();
	updatePreviewPlaybackControls();
	if(!busy)
	{
		updateStartButtonState();
		if(!previewPanel->isHidden() && resourceTable->currentRow() >= 0)
			resourceSelected(resourceTable->currentRow(), 0);
	}
}


void HighResModDialog::setSelectionLocked(bool locked)
{
	selectionLocked = locked;
	sourceModCombo->setEnabled(!locked && !sourceLoading);
	sourceConfigCombo->setEnabled(
		!locked && !sourceLoading && !deletionRunning
	);
	updateGenerationScopeEnabledState();
	saveTreeButton->setEnabled(resourceModel->treeReady && !locked);
	resourceTable->setEnabled(true);
	if(!locked)
	{
		if(!resourceTable->isHidden())
			updateResourceTableHeaderState();
		if(resourceModel->treeReady)
			refreshGenerationStatusAsync();
		return;
	}
	if(!resourceTable->isHidden())
		updateResourceTableHeaderState();
}
