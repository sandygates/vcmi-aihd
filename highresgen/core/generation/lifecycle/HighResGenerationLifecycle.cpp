/*
 * HighResGenerationLifecycle.cpp, part of VCMI engine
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

std::atomic<double> HighResModGenerator::gpuTimeScale{1.0};
std::atomic<double> HighResModGenerator::ioTimeScale{1.0};
std::atomic<double> HighResModGenerator::cpuTimeScale{1.0};

HighResModGenerator::HighResModGenerator(QObject * parent)
	: QObject(parent)
{
	process = new QProcess(this);
	pollTimer = new QTimer(this);
	pollTimer->setInterval(500);
#if defined(VCMI_INPROCESS_REALESRGAN)
	realEsrganPool.push_back(std::make_unique<RealESRGANUpscaler>());
#endif

	connect(pollTimer, &QTimer::timeout, this, &HighResModGenerator::pollBackendOutput);
	connect(
		process,
		&QProcess::readyReadStandardOutput,
		this,
		[this]()
		{
			processLog += process->readAllStandardOutput();
			if(processLog.size() > 32768)
				processLog = processLog.right(32768);
		}
	);
	connect(
		process,
		&QProcess::readyReadStandardError,
		this,
		[this]()
		{
			processLog += process->readAllStandardError();
			if(processLog.size() > 32768)
				processLog = processLog.right(32768);
		}
	);
	connect(
		process,
		QOverload<QProcess::ProcessError>::of(&QProcess::errorOccurred),
		this,
		[this](QProcess::ProcessError error)
		{
			if(!running || cancelRequested || error == QProcess::Crashed)
				return;
			finishWithError(tr("Failed to run image upscaler: %1").arg(process->errorString()));
		}
	);
	connect(
		process,
		QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this,
		[this](int exitCode, QProcess::ExitStatus exitStatus)
		{
			backendFinished(exitCode, exitStatus);
		}
	);

	loadNonCacheableContentHashes();
	loadTimingStats();
}

void HighResModGenerator::loadNonCacheableContentHashes()
{
	nonCacheableContentHashes.clear();
	QFile file(QStringLiteral(":/highres/non-cacheable-content-hashes.json"));
	if(!file.open(QIODevice::ReadOnly))
	{
		logGlobal->warn("HD mod generation: non-cacheable content hash list is unavailable");
		return;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		logGlobal->warn(
			"HD mod generation: failed to parse non-cacheable content hash list: %s",
			parseError.errorString().toStdString()
		);
		return;
	}

	const QJsonObject root = document.object();
	if(root.value("schemaVersion").toInt() != 1
		|| root.value("hashAlgorithm").toString() != QStringLiteral("sha256-rgba8888-mask-v1"))
	{
		logGlobal->warn("HD mod generation: unsupported non-cacheable content hash list");
		return;
	}

	const QJsonValue hashesValue = root.value("hashes");
	if(!hashesValue.isArray())
	{
		logGlobal->warn("HD mod generation: non-cacheable content hash list has no hashes array");
		return;
	}

	for(const QJsonValue & value : hashesValue.toArray())
	{
		if(value.isString())
			nonCacheableContentHashes.insert(value.toString());
	}
	logGlobal->info(
		"HD mod generation: loaded %d non-cacheable content hashes",
		nonCacheableContentHashes.size()
	);
}

bool HighResModGenerator::isRunning() const
{
	return running.load();
}

bool HighResModGenerator::isBusy() const
{
	return running.load() || backgroundBusy.load();
}

void HighResModGenerator::start(const Options & options)
{
	if(running)
		return;
	if(shutdownRequested)
	{
		emit canceled();
		return;
	}

	selectedScales.clear();
	for(int scale : options.scales)
	{
		if(std::find(supportedScales.begin(), supportedScales.end(), scale) != supportedScales.end()
			&& std::find(selectedScales.begin(), selectedScales.end(), scale) == selectedScales.end())
			selectedScales.push_back(scale);
	}
	std::sort(selectedScales.begin(), selectedScales.end(), [](int lhs, int rhs) { return lhs > rhs; });
	if(selectedScales.empty())
	{
		emit failed(tr("Select at least one output scale."));
		return;
	}

	currentOptions = options;
	currentOptions.scales = selectedScales;
	faceRestorationManifestFinalized = false;
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
	{
		appendGenerationTextLog(
			QStringLiteral("  STARTUP denoise=bilateral radius=2 spatial_sigma=1.8 color_sigma=18")
		);
	}
	if(currentOptions.faceRestoration && currentOptions.faceRestorationModelPath.isEmpty())
		currentOptions.faceRestorationModelPath = GFPGANFaceRestorer::findModelPath(currentOptions.backendPath);
	cancelRequested = false;
	running = true;
	prepareIndex = 0;
	animationPrepareIndex = 0;
	finalizeIndex = 0;
	scaleIndex = 0;
	directResourceIndex = 0;
	directAnimationIndex = 0;
	directCompletedSteps = 0;
	directTotalSteps = 0;
	overallSpeedup = -1.0;
	sampledWorkloadCount = 0;
	overallSpeedupMeasured = false;
	if(options.multithreaded)
	{
		bool threadCountValid = false;
		const int requestedThreadCount = qEnvironmentVariableIntValue(
			"VCMI_HD_GENERATION_THREADS",
			&threadCountValid
		);
		generationThreadCount = threadCountValid && requestedThreadCount > 0
			? requestedThreadCount
			: std::clamp(QThread::idealThreadCount() / 2, 2, 8);
		generationThreadCount = std::min(
			generationThreadCount,
			std::max(1, QThread::idealThreadCount())
		);

		bool instanceCountValid = false;
		const int requestedInstanceCount = qEnvironmentVariableIntValue(
			"VCMI_HD_REALESRGAN_INSTANCES",
			&instanceCountValid
		);
		realEsrganInstanceCount = instanceCountValid && requestedInstanceCount > 0
			? std::clamp(requestedInstanceCount, 1, generationThreadCount)
			: std::min(2, generationThreadCount);
	}
	else
	{
		generationThreadCount = std::min(4, std::max(1, QThread::idealThreadCount()));
		realEsrganInstanceCount = 1;
	}
	calibrationSampleCount = 0;
	calibrationGpuRatioSum = 0.0;
	calibrationIoRatioSum = 0.0;
	calibrationCpuRatioSum = 0.0;
	calibrationGpuRatioCount = 0;
	calibrationIoRatioCount = 0;
	calibrationCpuRatioCount = 0;
	animationFrameCounts.clear();
	expectedOutputCount = 0;
	lastProgress = 0;
	lastProgressStatus.clear();
	historicalTotalMs = -1;
	expectedTotalMs = options.expectedDurationMs;
	plannedTotalWorkload = options.totalWorkload;
	remainingWorkload = options.totalWorkload;
	resourceWorkloads = options.resourceWorkloads;
	cpuWorkCorrection = 1.0;
	gpuWorkCorrection = 1.0;
	ioWorkCorrection = 1.0;
	currentResourcePlannedWorkload = {};
	currentResourceActualWorkload = {};
	workloadCalibrationSamples.clear();
	workloadCalibrationResourcesSinceUpdate = 0;
	smoothedEtaMs = -1;
	lastEtaUpdateMs = 0;
	lastEffectiveProgress = 0;
	recentProgress.clear();
	skippedOutputCount = 0;
	failedInputCount = 0;
	lastBackendProgressLogged = -1;
	lastPrepareProgressLogged = -1;
	generatedImageCount = 0;
	skippedImageCount = 0;
	deduplicatedX4Count = 0;
	nonCacheableHashCount = 0;
	generationFailed = false;
	directX4Cache.clear();
	directX4CacheOrder.clear();
	directX4CacheBytes = 0;
	directX4Flights.clear();
	activeGenerationPhase.clear();
	currentRunId = QDateTime::currentDateTime().toString(QStringLiteral("yyMMddHHssmm"));
	overallTimer.start();
	backendTimer.invalidate();
	preparePhaseTimer.invalidate();
	finalizePhaseTimer.invalidate();
	processLog.clear();
	resources.clear();
	animations.clear();
	preparedImages.clear();
	preparedAnimations.clear();
	preparedContentHashes.clear();
	backendHashes.clear();
	loggedAnimationDecodes.clear();
	loggedOutputs.clear();

	const QString id = modId(options.algorithm);
	const QString cacheRoot = pathToQString(VCMIDirs::get().userCachePath() / "hd-mod-generation");
	finalModDir = generatedModPath(options.algorithm);
	regenerateOutdatedOutputs = !generatedModIsCurrent(QDir(finalModDir));
	generationStartedAt = regenerateOutdatedOutputs
		? QDateTime::currentDateTimeUtc().toMSecsSinceEpoch()
		: generatedModGenerationStart(QDir(finalModDir));
	generatedModFaceRestoration = readGeneratedModFaceRestoration(QDir(finalModDir));
	tempRoot = QDir(cacheRoot).filePath(id + "-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
	inputDir = QDir(tempRoot).filePath("input");
	outputDir.clear();
	masksDir = QDir(tempRoot).filePath("masks");
	cacheDir = QDir(cacheRoot).filePath("cache-v1");

	QStringList requiredDirectories = {cacheRoot, finalModDir, QDir(finalModDir).filePath("content")};
	if(options.algorithm != EAlgorithm::REALESRGAN)
	{
		requiredDirectories.push_back(inputDir);
		requiredDirectories.push_back(masksDir);
		for(int scale : selectedScales)
			requiredDirectories.push_back(QDir(tempRoot).filePath(QStringLiteral("output%1x").arg(scale)));
	}

	for(const QString & path : requiredDirectories)
	{
		if(!QDir().mkpath(path))
		{
			finishWithError(tr("Failed to create directory: %1").arg(path));
			return;
		}
	}

	if(options.algorithm == EAlgorithm::REALESRGAN)
	{
#if defined(VCMI_INPROCESS_REALESRGAN)
		if(realEsrganPool.empty())
		{
			finishWithError(tr("The in-process Real-ESRGAN backend is not available."));
			return;
		}
		if(!QFileInfo(QDir(options.backendPath).filePath(QStringLiteral("realesrgan-x4plus.param"))).isFile()
			|| !QFileInfo(QDir(options.backendPath).filePath(QStringLiteral("realesrgan-x4plus.bin"))).isFile())
		{
			finishWithError(tr("The bundled Real-ESRGAN models were not found."));
			return;
		}
#else
		finishWithError(tr("The in-process Real-ESRGAN backend is not available on this platform."));
		return;
#endif
		if(currentOptions.faceRestoration)
		{
			QString faceError;
			if(!ensureFaceRestorerLoaded(faceError))
			{
				finishWithError(faceError);
				return;
			}
		}
	}
	else
	{
		if(!QFileInfo(QDir(options.backendPath).filePath("inference.py")).isFile())
		{
			finishWithError(tr("Select the DiffBIR directory containing inference.py first."));
			return;
		}
		if(findPythonExecutable().isEmpty())
		{
			finishWithError(tr("Python 3 was not found. Install Python 3 and add it to PATH."));
			return;
		}
	}

	if(options.selectedResources.empty() && options.categories.empty())
	{
		finishWithError(tr("Select at least one resource."));
		return;
	}

	const ISimpleResourceLoader * builtinResources = CResourceHandler::get(ModScope::scopeBuiltin());
	if(!builtinResources)
	{
		finishWithError(tr("The game resource filesystem is not available."));
		return;
	}
	loadInterfaceKeyingReferences();

	const QSet<QString> terrainTiles = terrainTilePaths();
	if(!options.selectedResources.empty())
	{
		for(const ResourcePath & resource : options.selectedResources)
		{
			if(isTerrainResource(resource, terrainTiles))
				continue;
			if(resource.getType() == EResType::IMAGE && !scaledResourcePath(resource, supportedScales.front()).isEmpty())
				resources.push_back(resource);
			else if(resource.getType() == EResType::ANIMATION && options.algorithm == EAlgorithm::REALESRGAN)
				animations.push_back(AnimationPath::fromResource(resource));
		}
	}
	else
	{
		const auto foundResources = builtinResources->getFilteredFiles(
			[&terrainTiles](const ResourcePath & resource)
			{
				return !isTerrainResource(resource, terrainTiles)
					&& resource.getType() == EResType::IMAGE;
			}
		);
		resources.reserve(static_cast<int>(foundResources.size()));
		for(const ResourcePath & resource : foundResources)
		{
			if(!scaledResourcePath(resource, supportedScales.front()).isEmpty()
				&& options.categories.contains(categoryForResource(resource)))
				resources.push_back(resource);
		}

		if(options.algorithm == EAlgorithm::REALESRGAN)
		{
			const auto foundAnimations = builtinResources->getFilteredFiles(
				[&terrainTiles](const ResourcePath & resource)
				{
					return !isTerrainResource(resource, terrainTiles)
						&& resource.getType() == EResType::ANIMATION;
				}
			);
			animations.reserve(static_cast<int>(foundAnimations.size()));
			for(const ResourcePath & resource : foundAnimations)
			{
				if(options.categories.contains(categoryForResource(resource)))
					animations.push_back(AnimationPath::fromResource(resource));
			}
		}
	}

	std::sort(
		resources.begin(),
		resources.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getName(), rhs.getName());
		}
	);
	std::sort(
		animations.begin(),
		animations.end(),
		[](const AnimationPath & lhs, const AnimationPath & rhs)
		{
			return resourceNameLess(lhs.getName(), rhs.getName());
		}
	);

	if(currentOptions.algorithm == EAlgorithm::REALESRGAN && !animations.empty())
	{
		emitProgress(0, tr("Scanning animation frames..."));
		animationFrameCounts.reserve(animations.size());
		int totalAnimationFrames = 0;
		for(const AnimationPath & animation : animations)
		{
			ResourceInfo info;
			int frameCount = 1;
			if(inspectResource(animation, info) && info.animation && info.frameCount > 0)
				frameCount = info.frameCount;
			else
				logGlobal->warn("HD mod generation: failed to inspect animation frame count for %s", animation.getName());
			animationFrameCounts.push_back(frameCount);
			totalAnimationFrames += frameCount;
		}
		directTotalSteps = static_cast<int>(resources.size())
			+ totalAnimationFrames
			+ static_cast<int>(animations.size())
			+ static_cast<int>(animations.size() * selectedScales.size());
		emitProgress(
			0,
			tr("Found %1 image(s), %2 animation frame(s), and %3 task(s).")
				.arg(resources.size())
				.arg(totalAnimationFrames)
				.arg(directTotalSteps)
		);
	}
	else
	{
		directTotalSteps = static_cast<int>(resources.size() + animations.size());
	}

	const QString catalogPath = qEnvironmentVariable("VCMI_HD_EXPORT_RESOURCE_CATALOG").trimmed();
	if(!catalogPath.isEmpty())
	{
		QSaveFile catalog(catalogPath);
		if(catalog.open(QIODevice::WriteOnly))
		{
			catalog.write("resource,category,type\n");
			const auto foundCatalogResources = builtinResources->getFilteredFiles(
				[&terrainTiles](const ResourcePath & resource)
				{
					if(isTerrainResource(resource, terrainTiles))
						return false;
					if(resource.getType() == EResType::IMAGE)
						return !scaledResourcePath(resource, supportedScales.front()).isEmpty();
					return resource.getType() == EResType::ANIMATION;
				}
			);
			std::vector<ResourcePath> catalogResources(foundCatalogResources.begin(), foundCatalogResources.end());
			std::sort(
				catalogResources.begin(),
				catalogResources.end(),
				[](const ResourcePath & lhs, const ResourcePath & rhs)
				{
					return resourceNameLess(lhs.getName(), rhs.getName());
				}
			);
			for(const ResourcePath & resource : catalogResources)
			{
				catalog.write(
					QStringLiteral("%1,%2,%3\n")
						.arg(
							QString::fromStdString(resource.getName()),
							HighResModGenerator::categoryKey(categoryForResource(resource)),
							resource.getType() == EResType::ANIMATION ? QStringLiteral("animation") : QStringLiteral("image")
						)
						.toUtf8()
				);
			}
			if(!catalog.commit())
				logGlobal->warn("HD mod generation: failed to commit exported resource catalog");
		}
	}

	if(resources.empty() && animations.empty())
	{
		finishWithError(tr("No imported resources were found for the current selection."));
		return;
	}

	if(!writeModJson())
	{
		finishWithError(tr("Failed to initialize mod.json in the generated mod."));
		return;
	}

	loadGenerationLog();

	refreshHardwareProfile();
	beginLoggedOperation(QStringLiteral("run"));
	appendGenerationTextLog(QStringLiteral("  RUN id=%1").arg(currentRunId));
	logHardwareProfile(QStringLiteral("start"));
	emitProgress(
		0,
		tr("Found %1 image(s), %2 animation(s), and %3 task(s). Existing completed files will be reused.")
			.arg(resources.size())
			.arg(animations.size())
			.arg(directTotalSteps)
	);
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
		startDirectGeneration();
	else
	{
		beginLoggedOperation(QStringLiteral("prepare"));
		preparePhaseTimer.start();
		QTimer::singleShot(0, this, &HighResModGenerator::prepareNext);
	}
}

void HighResModGenerator::cancel()
{
	cancelRequested.store(true);
	QMetaObject::invokeMethod(
		this,
		[this]()
		{
			if(running.load() && process->state() != QProcess::NotRunning)
				process->kill();
		},
		Qt::QueuedConnection
	);
}

void HighResModGenerator::requestShutdown()
{
	shutdownRequested.store(true);
	cancel();
}

void HighResModGenerator::finishGenerationSuccess()
{
	if(!running)
		return;
	faceRestorationManifestFinalized = true;
	generatedModFaceRestoration = currentOptions.faceRestoration ? 1 : 0;
	if(!writeModJson())
	{
		finishWithError(tr("Failed to finalize mod.json in the generated mod."));
		return;
	}

	if(skippedOutputCount == 0)
		recordTimingStats();
	if(!activeGenerationPhase.isEmpty())
	{
		endLoggedOperation(activeGenerationPhase, preparePhaseTimer.elapsed(), QStringLiteral("complete"));
		preparePhaseTimer.invalidate();
		activeGenerationPhase.clear();
	}
	saveTimingStats();
	refreshHardwareProfile();
	logHardwareProfile(QStringLiteral("finish"));
	const qint64 totalDuration = overallTimer.elapsed();
	endLoggedOperation(QStringLiteral("run"), totalDuration, QStringLiteral("complete"));
	logGenerationSummary(QStringLiteral("complete"));
	running = false;
	cleanupTemporaryFiles();
	emitProgress(
		100,
		skippedOutputCount == 0
			? tr("HD mod generated successfully. %1 image file(s) processed.").arg(generatedImageCount)
			: tr("HD mod completed. %1 image file(s) processed; %2 reused.").arg(generatedImageCount).arg(skippedImageCount)
	);
	emit modInstalled(modId(currentOptions.algorithm));
}

void HighResModGenerator::finishWithError(const QString & message)
{
	if(!running.load())
		return;
	if(cancelRequested.load())
	{
		finishCanceled();
		return;
	}

	const qint64 totalDuration = overallTimer.elapsed();
	if(!activeGenerationPhase.isEmpty())
	{
		endLoggedOperation(activeGenerationPhase, preparePhaseTimer.elapsed(), QStringLiteral("failed"));
		activeGenerationPhase.clear();
	}
	else if(preparePhaseTimer.isValid())
		endLoggedOperation(QStringLiteral("prepare"), preparePhaseTimer.elapsed(), QStringLiteral("failed"));
	if(backendTimer.isValid())
		endLoggedOperation(
			QStringLiteral("backend-x%1").arg(backendScale()), backendTimer.elapsed(), QStringLiteral("failed")
		);
	if(finalizePhaseTimer.isValid())
		endLoggedOperation(
			currentOptions.algorithm == EAlgorithm::REALESRGAN
				? finalizeOperationName(selectedScales)
				: QStringLiteral("finalize-x%1").arg(currentScale()),
			finalizePhaseTimer.elapsed(),
			QStringLiteral("failed")
		);
	endLoggedOperation(QStringLiteral("run"), totalDuration, QStringLiteral("failed"));
	logGenerationSummary(QStringLiteral("failed"));
	running = false;
	pollTimer->stop();
	if(process->state() != QProcess::NotRunning)
	{
		process->kill();
		process->waitForFinished(2000);
	}
	cleanupTemporaryFiles();
	emit failed(message);
}

void HighResModGenerator::finishCanceled()
{
	if(!running)
		return;

	const qint64 totalDuration = overallTimer.elapsed();
	if(!activeGenerationPhase.isEmpty())
	{
		endLoggedOperation(activeGenerationPhase, preparePhaseTimer.elapsed(), QStringLiteral("canceled"));
		activeGenerationPhase.clear();
	}
	else if(preparePhaseTimer.isValid())
		endLoggedOperation(QStringLiteral("prepare"), preparePhaseTimer.elapsed(), QStringLiteral("canceled"));
	if(backendTimer.isValid())
		endLoggedOperation(
			QStringLiteral("backend-x%1").arg(backendScale()), backendTimer.elapsed(), QStringLiteral("canceled")
		);
	if(finalizePhaseTimer.isValid())
		endLoggedOperation(
			currentOptions.algorithm == EAlgorithm::REALESRGAN
				? finalizeOperationName(selectedScales)
				: QStringLiteral("finalize-x%1").arg(currentScale()),
			finalizePhaseTimer.elapsed(),
			QStringLiteral("canceled")
		);
	endLoggedOperation(QStringLiteral("run"), totalDuration, QStringLiteral("canceled"));
	logGenerationSummary(QStringLiteral("canceled"));
	running = false;
	pollTimer->stop();
	if(process->state() != QProcess::NotRunning)
	{
		process->kill();
		process->waitForFinished(2000);
	}
	cleanupTemporaryFiles();
	emit canceled();
}

void HighResModGenerator::cleanupTemporaryFiles()
{
	directX4Cache.clear();
	directX4CacheOrder.clear();
	directX4CacheBytes = 0;
	directX4Flights.clear();
	if(!tempRoot.isEmpty())
		QDir(tempRoot).removeRecursively();
}
