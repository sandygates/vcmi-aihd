/*
 * HighResGenerationStart.cpp, part of VCMI engine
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
#include "../mappings/HighResMappingModel.h"
#include "../schemes/HighResSchemeManager.h"
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"

using namespace HighResUi;

namespace
{
qint64 directorySizeBytes(const QDir & directory)
{
	qint64 result = 0;
	QDirIterator iterator(
		directory.absolutePath(),
		QDir::Files | QDir::NoSymLinks,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		iterator.next();
		result += iterator.fileInfo().size();
	}
	return result;
}
}

HighResModGenerator::EAlgorithm HighResModDialog::selectedAlgorithm() const
{
	const auto algorithms = selectedResourceAlgorithms();
	if(algorithms.empty())
		return HighResModGenerator::EAlgorithm::REALESRGAN;

	const auto first = algorithms.begin()->second;
	if(std::all_of(
		   algorithms.begin(),
		   algorithms.end(),
		   [first](const auto & item)
		   {
			   return item.second == first;
		   }
	   ))
	{
		return first;
	}

	// Mixed selections use the Real-ESRGAN mod as their temporary staging root;
	// each resource is still generated into its own algorithm's output mod.
	return HighResModGenerator::EAlgorithm::REALESRGAN;
}


std::map<ResourcePath, HighResModGenerator::EAlgorithm>
HighResModDialog::selectedResourceAlgorithms() const
{
	return resourceModel->resourceAlgorithmsFor(
		effectiveGenerationSelection().allTargetResources
	);
}


std::vector<int> HighResModDialog::selectedScales() const
{
	std::vector<int> result;
	if(scale2CheckBox->isChecked())
		result.push_back(2);
	if(scale3CheckBox->isChecked())
		result.push_back(3);
	if(scale4CheckBox->isChecked())
		result.push_back(4);
	return result;
}


QString HighResModDialog::defaultRealEsrganModelDirectory() const
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QString modelDirectory = applicationDir.filePath("highres/realesrgan/models");
	if(QFileInfo(modelDirectory + "/realesrgan-x4plus.param").isFile()
		&& QFileInfo(modelDirectory + "/realesrgan-x4plus.bin").isFile())
	{
		return QDir::cleanPath(modelDirectory);
	}
	return {};
}


void HighResModDialog::chooseWorkerExecutable()
{
	const QString selected = QFileDialog::getOpenFileName(
		this,
		tr("Select high-resolution generator core"),
		generationController->state.workerExecutablePath,
		tr("Executable files (*.exe);;All files (*)")
	);
	if(selected.isEmpty())
		return;

	generationController->workerProcess->setExecutablePath(selected);
	generationController->state.workerExecutablePath = generationController->workerProcess->executablePath();
	updateStartButtonState();
}


QString HighResModDialog::availableDiskSpaceError(
	const EffectiveGenerationSelection & selection,
	const std::map<ResourcePath, HighResModGenerator::EAlgorithm> & resourceAlgorithms,
	const std::set<HighResModGenerator::EAlgorithm> & targetAlgorithms
) const
{
	struct VolumeRequirement
	{
		QStorageInfo storage;
		QString path;
		qint64 outputBytes = 0;
		qint64 maxPackingWorkingBytes = 0;
		qint64 tempWorkingBytes = 0;
		qint64 logReserveBytes = 0;
		bool isOutputVolume = false;
		bool isTempVolume = false;
	};

	QHash<QString, VolumeRequirement> volumes;
	QStringList volumeOrder;
	auto touchVolume = [&](const QString & path) -> VolumeRequirement *
	{
		const QStorageInfo storage = storageInfoForPath(path);
		if(!storage.isValid() || !storage.isReady())
		{
			logGlobal->warn(
				"HD mod generation: unable to query free disk space for %s",
				path.toStdString()
			);
			return nullptr;
		}
		const QString key = storageVolumeKey(storage);
		if(!volumes.contains(key))
		{
			VolumeRequirement requirement;
			requirement.storage = storage;
			requirement.path = path;
			volumes.insert(key, requirement);
			volumeOrder.push_back(key);
		}
		return &volumes[key];
	};

	std::map<HighResModGenerator::EAlgorithm, QString> algorithmVolumeKeys;
	for(const auto algorithm : targetAlgorithms)
	{
		const QString targetPath = generatedModPathForSelection(algorithm);
		if(VolumeRequirement * requirement = touchVolume(targetPath))
		{
			requirement->isOutputVolume = true;
			algorithmVolumeKeys.emplace(
				algorithm,
				storageVolumeKey(requirement->storage)
			);
		}
	}

	const auto defaultAlgorithm = selectedAlgorithm();
	const auto categoryPaths =
		resourceModel->resourceCategoryPathsFor(selection.allTargetResources);
	const auto resourceOutputDirectories =
		resourceModel->resourceOutputDirectoriesFor(selection.allTargetResources);
	const auto & workloads = generationController->state.currentResourceWorkloads;

	struct PackKey
	{
		HighResModGenerator::EAlgorithm algorithm =
			HighResModGenerator::EAlgorithm::REALESRGAN;
		QString packPath;

		bool operator<(const PackKey & other) const
		{
			if(algorithm != other.algorithm)
				return algorithm < other.algorithm;
			return packPath.compare(other.packPath, Qt::CaseInsensitive) < 0;
		}
	};
	std::map<PackKey, qint64> packNewBytes;
	qint64 assignedOutputBytes = 0;
	for(const ResourcePath & resource : selection.allTargetResources)
	{
		const auto algoIt = resourceAlgorithms.find(resource);
		const auto algorithm = algoIt == resourceAlgorithms.end()
			? defaultAlgorithm
			: algoIt->second;
		qint64 bytes = 0;
		if(const auto workloadIt = workloads.find(resource);
			workloadIt != workloads.end())
		{
			bytes = std::max<qint64>(0, workloadIt->second.bytes);
		}

		QString packPath;
		if(const auto outIt = resourceOutputDirectories.find(resource);
			outIt != resourceOutputDirectories.end())
		{
			packPath = outIt->second.isEmpty()
				? QStringLiteral("content.zip")
				: outIt->second + QStringLiteral("/content.zip");
		}
		else if(const auto catIt = categoryPaths.find(resource);
			catIt != categoryPaths.end())
		{
			packPath = categoryPathPackPath(catIt->second);
		}
		else
		{
			packPath = categoryPathPackPath({
				HighResModGenerator::categoryKey(
					HighResModGenerator::categoryForResource(resource)
				)
			});
		}
		packNewBytes[{algorithm, packPath}] += bytes;
		if(const auto keyIt = algorithmVolumeKeys.find(algorithm);
			keyIt != algorithmVolumeKeys.end())
		{
			volumes[keyIt->second].outputBytes += bytes;
			assignedOutputBytes += bytes;
		}
	}

	if(assignedOutputBytes == 0
		&& generationController->state.currentEstimateBytes > 0
		&& !algorithmVolumeKeys.empty())
	{
		VolumeRequirement & primary = volumes[algorithmVolumeKeys.begin()->second];
		primary.outputBytes = generationController->state.currentEstimateBytes;
		primary.maxPackingWorkingBytes =
			std::max(primary.maxPackingWorkingBytes, primary.outputBytes);
	}

	for(const auto & [packKey, categoryNewBytes] : packNewBytes)
	{
		const auto keyIt = algorithmVolumeKeys.find(packKey.algorithm);
		if(keyIt == algorithmVolumeKeys.end())
			continue;
		const QString fullPackPath = QDir(
			generatedModPathForSelection(packKey.algorithm)
		).filePath(packKey.packPath);
		const QFileInfo existingPack(fullPackPath);
		const qint64 existingPackBytes = existingPack.isFile()
			? std::max<qint64>(0, existingPack.size())
			: 0;
		// During ZIP packing, staged files and pack.zip.tmp coexist with any existing pack.zip.
		const qint64 packingWorkingBytes = categoryNewBytes + existingPackBytes;
		VolumeRequirement & volume = volumes[keyIt->second];
		volume.maxPackingWorkingBytes = std::max(
			volume.maxPackingWorkingBytes,
			packingWorkingBytes
		);
	}

	const bool usesExternalTempWorkers =
		!selection.refines.empty()
		|| targetAlgorithms.contains(HighResModGenerator::EAlgorithm::SEEDVR2_3B)
		|| targetAlgorithms.contains(
			HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH
		);
	if(usesExternalTempWorkers)
	{
		constexpr qint64 externalTempWorkingBytes = 512ll * 1024 * 1024;
		if(VolumeRequirement * tempVolume = touchVolume(QDir::tempPath()))
		{
			tempVolume->isTempVolume = true;
			tempVolume->tempWorkingBytes = std::max(
				tempVolume->tempWorkingBytes,
				externalTempWorkingBytes
			);
		}
	}

	const QString logDirectory = HighResUi::generationLogDirectory();
	const QStorageInfo logStorage = storageInfoForPath(logDirectory);
	if(logStorage.isValid() && logStorage.isReady())
	{
		const QString logKey = storageVolumeKey(logStorage);
		if(!volumes.contains(logKey))
		{
			VolumeRequirement requirement;
			requirement.storage = logStorage;
			requirement.path = logDirectory;
			requirement.logReserveBytes = 64ll * 1024 * 1024;
			volumes.insert(logKey, requirement);
			volumeOrder.push_back(logKey);
		}
	}

	for(const QString & key : volumeOrder)
	{
		const VolumeRequirement & volume = volumes[key];
		qint64 requiredBytes = 0;
		if(volume.isOutputVolume)
		{
			const qint64 workingBytes = std::max(
				volume.maxPackingWorkingBytes,
				volume.tempWorkingBytes
			);
			const qint64 reserve = std::max<qint64>(
				256ll * 1024 * 1024,
				volume.outputBytes / 10
			);
			requiredBytes = volume.outputBytes + workingBytes + reserve;
		}
		else if(volume.isTempVolume)
		{
			requiredBytes = volume.tempWorkingBytes;
		}
		else
		{
			requiredBytes = volume.logReserveBytes;
		}

		const qint64 availableBytes = volume.storage.bytesAvailable();
		const QString label = storageVolumeLabel(volume.storage, volume.path);
		if(availableBytes < requiredBytes)
		{
			logGlobal->warn(
				"HD mod generation: insufficient disk space on %s; required=%lld available=%lld (output=%lld working=%lld temp=%lld)",
				label.toStdString(),
				static_cast<long long>(requiredBytes),
				static_cast<long long>(availableBytes),
				static_cast<long long>(volume.outputBytes),
				static_cast<long long>(volume.maxPackingWorkingBytes),
				static_cast<long long>(volume.tempWorkingBytes)
			);
			if(volume.isOutputVolume)
			{
				return tr("The generated mod needs about %1 including working space, but only %2 is available on %3.")
					.arg(formatEstimatedSize(requiredBytes))
					.arg(formatEstimatedSize(availableBytes))
					.arg(label);
			}
			if(volume.isTempVolume)
			{
				return tr("Temporary working files need at least %1, but only %2 is available on %3.")
					.arg(formatEstimatedSize(requiredBytes))
					.arg(formatEstimatedSize(availableBytes))
					.arg(label);
			}
			return tr("Generation logs need at least %1, but only %2 is available on %3.")
				.arg(formatEstimatedSize(requiredBytes))
				.arg(formatEstimatedSize(availableBytes))
				.arg(label);
		}

		logGlobal->info(
			"HD mod generation: disk check passed for %s; required=%lld available=%lld (output=%lld working=%lld temp=%lld)",
			label.toStdString(),
			static_cast<long long>(requiredBytes),
			static_cast<long long>(availableBytes),
			static_cast<long long>(volume.outputBytes),
			static_cast<long long>(volume.maxPackingWorkingBytes),
			static_cast<long long>(volume.tempWorkingBytes)
		);
	}
	return {};
}


void HighResModDialog::scalesChanged()
{
	scheduleEstimate();
	refreshGenerationStatusAsync();
}


void HighResModDialog::generationOptionsChanged()
{
	updateGenerationScopeEnabledState();
	updateGenerationScopeSummaries();
	updateStartButtonState();
	updateEstimateLabel();
}


void HighResModDialog::startGeneration()
{
	startGenerationInternal(true, false);
}

QString HighResModDialog::startGenerationInternal(
	bool confirmExistingMod,
	bool fromWeb
)
{
	generationStartedFromWeb = fromWeb;
	generationStatusError.clear();
	const auto failStart = [this, fromWeb](
		const QString & title,
		const QString & message,
		bool critical = false
	)
	{
		logGlobal->warn(
			"HD generation start rejected: %s",
			message.toStdString()
		);
		if(!fromWeb)
		{
			if(critical)
				QMessageBox::critical(this, title, message);
			else
				QMessageBox::warning(this, title, message);
		}
		return message;
	};

	const std::vector<int> scales = selectedScales();
	if(scales.empty())
		return failStart(
			tr("Output scale not selected"),
			tr("Select at least one output scale.")
		);
	const bool enableCategoryTree = isCategoryTreeEnabled();
	const bool enableMapping = isMappingEnabled();
	const bool enablePostProcessing = isPostProcessingEnabled();
	if(enableMapping)
		loadMappingsForSource();
	const EffectiveGenerationSelection selection = effectiveGenerationSelection();
	if(selection.allTargetResources.empty())
		return failStart(
			tr("No generation tasks selected"),
			tr("Select at least one category, mapping, or post-processing task before starting generation.")
		);
	const std::vector<ResourcePath> & resources = selection.directResources;
	const std::vector<HighResMappingDefinition> & mappings = selection.mappings;
	estimateUpToDate = false;

	const auto resourceAlgorithms =
		resourceModel->resourceAlgorithmsFor(selection.allTargetResources);
	QStringList unsupportedAlgorithms;
	QStringList missingSchemes;
	std::set<HighResModGenerator::EAlgorithm> targetAlgorithms;
	QSet<QString> requiredRefineSchemes;
	const auto appendMissingWithDeps = [&](const QString & schemeId, const QString & fallbackName)
	{
		const auto * scheme = schemeManager->schemeById(schemeId);
		const QString label = scheme != nullptr ? scheme->name : fallbackName;
		const QStringList missingDeps = schemeManager->missingDependencies(schemeId);
		if(!missingDeps.isEmpty())
		{
			QStringList depNames;
			for(const QString & depId : missingDeps)
			{
				const auto * dep = schemeManager->schemeById(depId);
				depNames.push_back(dep != nullptr ? dep->name : depId);
			}
			missingSchemes.push_back(
				tr("%1 (missing dependencies: %2)")
					.arg(label, depNames.join(QStringLiteral(", ")))
			);
		}
		else
		{
			missingSchemes.push_back(label);
		}
	};
	const auto collectRefineSchemes = [&requiredRefineSchemes](
		const HighResGeneration::ResourceRefineConfig & refine
	)
	{
		if(refine.empty())
			return;
		const QString model = refine.model.trimmed();
		if(model == HighResSchemeManager::qwenEdit2511SchemeId())
			requiredRefineSchemes.insert(HighResSchemeManager::qwenEdit2511SchemeId());
		else if(model == HighResSchemeManager::qwen21SchemeId())
			requiredRefineSchemes.insert(HighResSchemeManager::qwen21SchemeId());
		else
			requiredRefineSchemes.insert(HighResSchemeManager::flux2SchemeId());
		if(refine.matting.value_or(false))
			requiredRefineSchemes.insert(HighResSchemeManager::birefnetSchemeId());
	};
	const auto & selectedRefines = selection.refines;
	for(const auto & [resource, algorithm] : resourceAlgorithms)
	{
		if(!HighResGeneration::isGeneratorCoreAlgorithm(algorithm))
		{
			unsupportedAlgorithms.push_back(HighResUi::algorithmDisplayName(algorithm));
			continue;
		}
		const auto * algorithmScheme = schemeManager->schemeForAlgorithm(algorithm);
		if(algorithmScheme == nullptr)
		{
			unsupportedAlgorithms.push_back(HighResUi::algorithmDisplayName(algorithm));
			continue;
		}
		targetAlgorithms.insert(algorithm);
		if(!schemeManager->isReady(algorithm))
		{
			appendMissingWithDeps(
				algorithmScheme->id,
				HighResUi::algorithmDisplayName(algorithm)
			);
		}
		const auto refineIt = selectedRefines.find(resource);
		if(refineIt != selectedRefines.end() && !refineIt->second.empty())
		{
			if(refineIt->second.refine.has_value())
				collectRefineSchemes(*refineIt->second.refine);
			for(const auto & [frameNumber, frameRefine] : refineIt->second.frameRefines)
			{
				Q_UNUSED(frameNumber);
				collectRefineSchemes(frameRefine);
			}
		}
	}
	unsupportedAlgorithms.removeDuplicates();
	if(!unsupportedAlgorithms.isEmpty())
		return failStart(
			tr("Unsupported algorithm"),
			tr("The new generator core does not implement: %1").arg(
				unsupportedAlgorithms.join(QStringLiteral(", "))
			)
		);
	for(const QString & schemeId : requiredRefineSchemes)
	{
		if(!schemeManager->isSchemeReady(schemeId))
			appendMissingWithDeps(schemeId, schemeId);
	}
	missingSchemes.removeDuplicates();
	if(!missingSchemes.isEmpty())
		return failStart(
			tr("Required software not installed"),
			tr("Install the required components from Required software before generating:\n%1")
				.arg(missingSchemes.join(QStringLiteral(", ")))
		);

	const auto algorithm = selectedAlgorithm();
	const QString targetMod = generatedModPathForSelection(algorithm);
	const QString outputModId = generatedModIdForSelection(algorithm);
	if(targetAlgorithms.empty())
		return failStart(
			tr("No generation tasks selected"),
			tr("Select at least one file before starting generation.")
		);
	for(const auto targetAlgorithm : targetAlgorithms)
	{
		if(!schemeManager->isReady(targetAlgorithm))
			return failStart(
				tr("Required software not installed"),
				tr("The selected required software is not installed: %1")
					.arg(HighResUi::algorithmDisplayName(targetAlgorithm))
			);
	}
	generationController->state.showLastRunSummary = false;
	if(!estimateUpToDate)
		updateEstimateSync();
	const QString diskSpaceError = availableDiskSpaceError(
		selection,
		resourceAlgorithms,
		targetAlgorithms
	);
	if(!diskSpaceError.isEmpty())
		return failStart(
			tr("Insufficient disk space"),
			diskSpaceError,
			true
		);

	QStringList existingMods;
	for(const auto targetAlgorithm : targetAlgorithms)
	{
		if(QDir(generatedModPathForSelection(targetAlgorithm)).exists())
			existingMods.push_back(generatedModIdForSelection(targetAlgorithm));
	}
	existingMods.removeDuplicates();
	if(confirmExistingMod && !existingMods.isEmpty())
	{
		const auto result = QMessageBox::question(
			this,
			tr("Continue generated mod"),
			tr("Generated mods already exist (%1). Continue? Completed files are reused when their format is current; outdated files will be replaced.")
				.arg(existingMods.join(QStringLiteral(", "))),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::Yes
		);
		if(result != QMessageBox::Yes)
			return {};
	}

	updateSessionPaths();
	resetGenerationSpeedTracking();
	generationController->state.runStartedAt = QDateTime::currentDateTime();
	generationController->state.runElapsedTimer.start();
	generationController->state.activeAlgorithms.assign(
		targetAlgorithms.begin(),
		targetAlgorithms.end()
	);
	generationController->state.currentCompleted = 0;
	generationController->state.currentTotal = static_cast<int>(std::max<qint64>(0, generationController->state.currentTaskCount));
	generationController->state.activeMappingCount =
		static_cast<int>(selection.activeMappingGroupCount);
	generationController->state.currentResourceCompleted = 0;
	generationController->state.currentResourceTotal =
		static_cast<int>(std::max<qint64>(0, generationController->state.currentResourceUnitCount));
	generationController->state.currentAcceleration = -1.0;
	generationController->state.expectedFinishAt = QDateTime();
	generationController->state.frozenEstimateBytes = generationController->state.currentEstimateBytes;
	generationController->state.frozenEstimateMs = generationController->state.currentEstimateMs;
	const QString startTime = formatRunStartTime(generationController->state.runStartedAt);
	const QString expectedSummary = tr("output %1 | estimated time %2")
										.arg(formatEstimatedSize(generationController->state.frozenEstimateBytes))
										.arg(generationController->state.frozenEstimateMs > 0 ? formatEstimatedDuration(generationController->state.frozenEstimateMs) : tr("unknown"));
	logGlobal->info(
		"HD mod generation: start=%s category_tree=%s mapping=%s post_processing=%s expected %s",
		startTime.toStdString(),
		enableCategoryTree ? "on" : "off",
		enableMapping ? "on" : "off",
		enablePostProcessing ? "on" : "off",
		expectedSummary.toStdString()
	);
	progressBar->setRange(
		0,
		std::max(1, generationController->state.currentTotal)
	);
	progressBar->setValue(0);
	setStatusText(tr("Starting... output %1 | start %2").arg(formatEstimatedSize(generationController->state.frozenEstimateBytes), startTime));
	setBusy(true);

	HighResModGenerator::Options options;
	options.algorithm = algorithm;
	options.configDirectory = sourceConfigDirectory(
		isDataSourceSelected() ? QStringLiteral("data") : selectedSourceModId(),
		selectedConfigName()
	);
	options.backendPath =
		schemeManager->isReady(HighResModGenerator::EAlgorithm::REALESRGAN)
		? schemeManager->modelDirectoryFor(
			HighResModGenerator::EAlgorithm::REALESRGAN
		)
		: generationController->state.realEsrganModelDirectory;
	for(const auto targetAlgorithm : targetAlgorithms)
	{
		options.algorithmBackendPaths[targetAlgorithm] =
			schemeManager->modelDirectoryFor(targetAlgorithm);
		options.algorithmOutputModDirectories[targetAlgorithm] =
			generatedModPathForSelection(targetAlgorithm);
		options.algorithmOutputModIds[targetAlgorithm] =
			generatedModIdForSelection(targetAlgorithm);
	}
	options.selectedResources = resources;
	options.resourceSources = resourceModel->resourceSources;
	options.resourceCategoryPaths =
		resourceModel->resourceCategoryPathsFor(selection.allTargetResources);
	options.resourceOutputModDirectories =
		resourceModel->resourceOutputDirectoriesFor(selection.allTargetResources);
	options.resourceAnimations =
		resourceModel->resourceAnimationsFor(selection.allTargetResources);
	options.resourceSeeds =
		resourceModel->resourceSeedsFor(selection.allTargetResources);
	options.resourceRefines = selectedRefines;
	options.resourceEdgeFeathers =
		resourceModel->resourceEdgeFeathersFor(selection.allTargetResources);
	options.resourceProcessings =
		resourceModel->resourceProcessingsFor(selection.allTargetResources);
	if(!selectedRefines.empty() && schemeManager->hasAnyComfySchemeReady())
	{
		options.imageRefineComfyDirectory = schemeManager->flux2ComfyDirectory();
		options.imageRefinePythonExecutable = schemeManager->flux2PythonExecutable();
		options.imageRefineModelsDirectory = schemeManager->flux2ModelsDirectory();
	}
	options.sourceModOutputDirectories = selectedSourceSubmodDirectories();
	options.resourceAlgorithms = resourceAlgorithms;
	options.scales = scales;
	options.expectedDurationMs = generationController->state.frozenEstimateMs;
	options.totalWorkload = generationController->state.currentTotalWorkload;
	options.resourceWorkloads = generationController->state.currentResourceWorkloads;
	options.resourceUnits = generationController->state.currentResourceUnits;
	options.algorithmEtaOverheads = generationController->state.currentAlgorithmEtaOverheads;
	generationController->workerProcess->setExecutablePath(generationController->state.workerExecutablePath);
	generationController->workerProcess->setMappings(mappings);
	QString error;
	if(!generationController->workerProcess->start(
		   options,
		   targetMod,
		   outputModId,
		   generationController->state.sessionLogPath,
		   generationController->state.sessionCsvPath,
		   error
	   ))
	{
		generationFailed(error);
		return error;
	}
	setStatusText(tr("Starting high-resolution generator core..."));
	return {};
}


void HighResModDialog::cancelGeneration()
{
	if(!generationController->workerProcess->isRunning())
		return;

	setStatusText(tr("Canceling..."));
	cancelButton->setEnabled(false);
	generationController->workerProcess->cancel();
}


void HighResModDialog::scheduleProgressUiFlush()
{
	if(progressUiFlushTimer != nullptr && !progressUiFlushTimer->isActive())
		progressUiFlushTimer->start();
}


void HighResModDialog::flushProgressUi()
{
	if(generationController->state.currentTotal > 0)
	{
		const int total = std::max(1, generationController->state.currentTotal);
		const int value = std::clamp(
			generationController->state.currentCompleted,
			0,
			total
		);
		if(progressBar->minimum() != 0 || progressBar->maximum() != total)
			progressBar->setRange(0, total);
		if(progressBar->value() != value)
			progressBar->setValue(value);
	}
	else
	{
		const int value = std::clamp(pendingProgressPercent, 0, 100);
		if(progressBar->minimum() != 0 || progressBar->maximum() != 100)
			progressBar->setRange(0, 100);
		if(progressBar->value() != value)
			progressBar->setValue(value);
	}
	if(pendingProgressHasStatus)
		setStatusText(pendingProgressStatus);
	updateElapsedTime();
	updateEstimateLabel();
}


void HighResModDialog::updateProgress(int percent, const QString & status)
{
	pendingProgressPercent = std::clamp(percent, 0, 100);
	pendingProgressStatus = status;
	pendingProgressHasStatus = true;
	scheduleProgressUiFlush();
}


void HighResModDialog::updateProgressDetails(int completed, int total, qint64 remainingMs, double acceleration)
{
	generationController->state.currentCompleted = std::max(0, completed);
	generationController->state.currentTotal = std::max(0, total);
	generationController->state.currentAcceleration = acceleration;
	if(remainingMs >= 0)
		generationController->state.expectedFinishAt = QDateTime::currentDateTime().addMSecs(remainingMs);
	else if(generationController->state.currentTotal > 0 && generationController->state.currentCompleted >= generationController->state.currentTotal)
		generationController->state.expectedFinishAt = QDateTime::currentDateTime();
	else
		generationController->state.expectedFinishAt = QDateTime();
	scheduleProgressUiFlush();
}


void HighResModDialog::generationFinished(const QString & modId)
{
	treeRefreshTimer->stop();
	estimateTimer->stop();
	if(progressUiFlushTimer != nullptr)
		progressUiFlushTimer->stop();
	pendingPackStatusRefresh = false;
	pendingProgressHasStatus = false;
	invalidateGuiPreviewSnapshots();
	const qint64 durationMs = generationController->state.runStartedAt.isValid()
		? std::max<qint64>(
			0,
			generationController->state.runStartedAt.msecsTo(QDateTime::currentDateTime())
		)
		: -1;
	generationController->state.lastRunDurationMs = durationMs;

	QStringList countedPaths;
	std::set<QString> seenPaths;
	for(const auto algorithm : generationController->state.activeAlgorithms)
	{
		const QString path = generatedModPathForSelection(algorithm);
		if(seenPaths.insert(path).second)
			countedPaths.push_back(path);
	}

	const quint64 generation = ++statusIndexGeneration;
	const QString expectedContextKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	);
	auto queries = buildGenerationStatusQueries();
	const std::vector<int> supportedScales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	const bool fromWeb = generationStartedFromWeb;
	const auto alive = dialogAlive;
	setStatusText(tr("Indexing generated mod: %1...").arg(modId));

	asyncTasksPool.start(
		[
			this,
			alive,
			generation,
			expectedContextKey,
			modId,
			fromWeb,
			countedPaths,
			queries = std::move(queries),
			supportedScales
		]() mutable
		{
			if(!alive->load(std::memory_order_acquire))
				return;
			QElapsedTimer timer;
			timer.start();
			auto statuses = HighResModGenerator::generatedResourceStatuses(
				queries,
				supportedScales
			);
			const qint64 indexElapsedMs = timer.elapsed();
			qint64 totalBytes = 0;
			for(const QString & path : countedPaths)
				totalBytes += directorySizeBytes(QDir(path));
			if(!alive->load(std::memory_order_acquire))
				return;
			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					expectedContextKey,
					modId,
					fromWeb,
					statuses = std::move(statuses),
					indexElapsedMs,
					totalBytes
				]()
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					if(
						generation == statusIndexGeneration
						&& webSourceContextKey(
							selectedSourceModId(),
							selectedConfigName()
						) == expectedContextKey
					)
					{
						applyGenerationStatusCache(statuses, indexElapsedMs);
					}
					generationController->state.lastRunSizeBytes = totalBytes;
					setBusy(false);
					estimateTimer->stop();
					generationController->state.showLastRunSummary = true;
					progressBar->setValue(progressBar->maximum());
					updateEstimateLabel();
					const QString actualSummary = tr("actual time %1 | size %2")
						.arg(formatEstimatedDuration(generationController->state.lastRunDurationMs))
						.arg(formatEstimatedSize(generationController->state.lastRunSizeBytes));
					logGlobal->info("HD mod generation: %s; %s", modId.toStdString(), actualSummary.toStdString());
					generationStatusError.clear();
					setStatusText(tr("Generated mod installed: %1 | %2").arg(modId, actualSummary));
					refreshGenerationStatus();
					refreshDiagnostics();
					if(!fromWeb)
					{
						QMessageBox::information(
							this,
							tr("HD mod generated"),
							tr("The generated mod was installed successfully: %1\n%2").arg(modId, actualSummary)
						);
					}
				},
				Qt::QueuedConnection
			);
		}
	);
}


void HighResModDialog::generationFailed(const QString & message)
{
	treeRefreshTimer->stop();
	invalidateGuiPreviewSnapshots();
	resourceModel->generatedScaleCacheComplete = false;
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	generationStatusError = message;
	logGlobal->error("HD mod generation failed: %s", message.toStdString());
	setStatusText(tr("Generation failed: %1").arg(message));
	refreshDiagnostics();
	if(!generationStartedFromWeb)
		QMessageBox::critical(this, tr("HD mod generation failed"), message);
}


void HighResModDialog::generationCanceled()
{
	treeRefreshTimer->stop();
	invalidateGuiPreviewSnapshots();
	resourceModel->generatedScaleCacheComplete = false;
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	generationStatusError.clear();
	setStatusText(tr("Generation canceled."));
	refreshDiagnostics();
}
