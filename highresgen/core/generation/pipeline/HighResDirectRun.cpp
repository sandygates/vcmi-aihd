/*
 * HighResDirectRun.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"
#include "HighResDirectCoordinator.h"
#include "HighResDirectFrame.h"
#include "HighResDirectRuntime.h"

using namespace HighResGenerationInternal;
using namespace HighResDirect;
using namespace HighResDirectCoordinator;
using namespace HighResDirectRuntime;

void HighResModGenerator::runDirectGeneration()
{
	if(!running)
		return;
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	const int totalWork = directTotalSteps;
	const auto updateProgress = [this, totalWork](int completed, const QString & status)
	{
		const qint64 totalUs = plannedTotalWorkload.totalUs();
		const double fraction = totalUs > 0   ? std::clamp(1.0 - static_cast<double>(remainingWorkload.totalUs()) / totalUs, 0.0, 1.0)
							  : totalWork > 0 ? static_cast<double>(completed) / totalWork
											  : 1.0;
		const int percent = std::clamp(static_cast<int>(std::llround(1.0 + fraction * 98.0)), 1, 99);
		const double effectivePercent = 1.0 + fraction * 98.0;
		emitProgress(percent, status, effectivePercent);
		if(completed % 50 == 0 || completed == totalWork)
		{
			appendGenerationTextLog(QStringLiteral("  PROGRESS generate completed=%1/%2 generated=%3 skipped=%4 failed=%5 "
												   "samples=%6 overall_speedup=%7")
										.arg(completed)
										.arg(totalWork)
										.arg(generatedImageCount)
										.arg(skippedImageCount)
										.arg(failedInputCount)
										.arg(sampledWorkloadCount)
										.arg(overallSpeedup > 0 ? QString::number(overallSpeedup, 'f', 3) : QStringLiteral("-")));
		}
	};

	Coordinator coordinator;
	quint64 nextSequence = 0;
	BoundedQueue<AnimationLayoutTask> layoutQueue(
		std::max<size_t>(8, selectedScales.size() * 2),
		cancelRequested,
		generationFailed
	);

	const size_t instanceCount = std::min(realEsrganPool.size(), static_cast<size_t>(std::max(1, realEsrganInstanceCount)));
	const size_t cpuWorkerCount = static_cast<size_t>(std::max(1, generationThreadCount));
	BoundedSequenceQueue<DirectPreparedStage> inferenceQueue(instanceCount + 2, cancelRequested, generationFailed);
	const qint64 availableMemory = std::max<qint64>(0, hardwareProfile.memoryAvailableBytes);
	const qint64 pipelineMemoryLimit = availableMemory > 0
		? std::clamp<qint64>(availableMemory / 4, 256LL * 1024 * 1024, 2LL * 1024 * 1024 * 1024)
		: 512LL * 1024 * 1024;
	DirectMemoryBudget memoryBudget(pipelineMemoryLimit, cancelRequested, generationFailed);
	const size_t cpuQueueCapacity = std::max<size_t>(
		16,
		static_cast<size_t>(directPipelineCapacity()) + cpuWorkerCount * (selectedScales.size() + 2)
	);
	SharedTaskExecutor cpuExecutor(cpuWorkerCount, cpuQueueCapacity, cancelRequested, generationFailed);
	std::atomic<size_t> pendingPreprocessTasks = 0;
	std::atomic_bool producerFinishedSubmitting = false;
	const auto closeInferenceQueueWhenDrained = [&inferenceQueue, &pendingPreprocessTasks, &producerFinishedSubmitting]()
	{
		if(producerFinishedSubmitting.load() && pendingPreprocessTasks.load() == 0)
			inferenceQueue.close();
	};
	appendGenerationTextLog(
		QStringLiteral("  MEMORY-BUDGET pipeline_mib=%1 non_cacheable_hashes=%2")
			.arg(pipelineMemoryLimit / (1024.0 * 1024.0), 0, 'f', 1)
			.arg(nonCacheableContentHashes.size())
	);

	const auto publishCompleted = [
		this,
		&coordinator,
		&layoutQueue,
		&inferenceQueue,
		&cpuExecutor,
		&memoryBudget
	](CompletedTask task)
	{
		const bool fatal = !task.result.success && !task.result.canceled;
		coordinator.publishCompleted(std::move(task));
		if(fatal)
		{
			generationFailed.store(true);
			layoutQueue.wakeAll();
			inferenceQueue.wakeAll();
			cpuExecutor.wakeAll();
			memoryBudget.wakeAll();
			directX4FlightsCondition.notify_all();
		}
	};

	const auto completeAnimationFrame = [this, &coordinator, &layoutQueue](
		const std::string & name,
		bool succeeded,
		const QString & error
	)
	{
		for(AnimationLayoutTask & task : coordinator.completeAnimationFrame(name, succeeded, error, selectedScales))
			layoutQueue.push(std::move(task));
	};

	const auto failAnimationDependency = [&coordinator](const std::string & name, const QString & error)
	{
		coordinator.failAnimationDependency(name, error);
	};

	HighResCutoutBoundary::BoundaryMap manualCutoutBoundaries;
	QString manualCutoutBoundaryError;
	if(!HighResCutoutBoundary::load(manualCutoutBoundaries, manualCutoutBoundaryError))
		logGlobal->warn("HD mod generation: %s", manualCutoutBoundaryError.toStdString());

	ForegroundFrames foregroundFrames;
	QString foregroundError;
	if(!prepareDirectForegroundFrames(foregroundFrames, foregroundError))
	{
		finishWithError(foregroundError);
		return;
	}

	const auto drainLayouts = [this, &coordinator, totalWork, &updateProgress]()
	{
		for(CompletedAnimationLayout & layout : coordinator.takeLayouts())
		{
			if(!layout.result.error.isEmpty())
			{
				appendGenerationTextLog(
					QStringLiteral("  LAYOUT-FAILURE resource=%1 scale=%2 error=%3")
						.arg(csvField(QString::fromStdString(layout.animation.resource.getName())))
						.arg(layout.result.scale)
						.arg(csvField(layout.result.error))
				);
				coordinator.recordFailure(layout.result.error);
				generationFailed.store(true);
				continue;
			}
			if(layout.result.ignored)
				continue;

			logAnimationDecodeOnce(layout.animation);
			logAnimationLayout(
				layout.animation, layout.result.scale, layout.result.relativePath, layout.result.encodeNs, layout.result.commitNs, layout.result.skipped
			);
			if(layout.result.skipped)
				++skippedOutputCount;
			emit resourceGenerated(QString::fromStdString(layout.animation.resource.getName()), static_cast<int>(EResType::ANIMATION), layout.result.scale);
			++directCompletedSteps;
			updateProgress(directCompletedSteps, tr("Writing animation layouts... %1/%2").arg(directCompletedSteps).arg(totalWork));
		}
	};

	const auto drainCompleted = [this, &coordinator, &completeAnimationFrame, totalWork, &updateProgress]()
	{
		for(CompletedTask & task : coordinator.takeCompleted())
		{
			const bool animationFrame =
				task.result.animationFrame || task.result.prepared.type == PreparedImage::EType::ANIMATION_FRAME;
			const std::string animationName = task.result.animationFrame
				? task.result.animationName
				: animationFrame ? task.result.prepared.animation.getName() : std::string();
			const QString resourceName = !animationName.empty()
				? QString::fromStdString(animationName)
				: task.result.prepared.type == PreparedImage::EType::ANIMATION_FRAME
					? QString::fromStdString(task.result.prepared.animation.getName())
					: QString::fromStdString(task.result.prepared.resource.getName());
			if(!task.result.success)
			{
				appendGenerationTextLog(
					QStringLiteral("  FAILED-TASK sequence=%1 type=%2 resource=%3 error=%4")
						.arg(task.sequence)
						.arg(static_cast<int>(task.result.prepared.type))
						.arg(csvField(resourceName))
						.arg(csvField(task.result.error))
				);
				if(animationFrame && !animationName.empty())
					completeAnimationFrame(animationName, false, task.result.error);
				if(!task.result.canceled)
					coordinator.recordFailure(task.result.error);
				continue;
			}

			try
			{
				commitDirectProcessResult(task.plannedWorkload, std::move(task.result));
				subtractWorkload(task.plannedWorkload);
				++directCompletedSteps;
				completeWorkloadResource();
				updateProgress(directCompletedSteps, tr("Generating HD resources... %1/%2").arg(directCompletedSteps).arg(totalWork));
				if(!animationName.empty())
					completeAnimationFrame(animationName, true, {});
			}
			catch(const std::exception & exception)
			{
				appendGenerationTextLog(
					QStringLiteral("  COMMIT-FAILURE sequence=%1 resource=%2 error=%3")
						.arg(task.sequence)
						.arg(csvField(resourceName))
						.arg(csvField(QString::fromUtf8(exception.what())))
				);
				generationFailed.store(true);
				if(animationFrame && !animationName.empty())
					completeAnimationFrame(animationName, false, QString::fromUtf8(exception.what()));
				coordinator.recordFailure(tr("Failed to record generated resource: %1").arg(QString::fromUtf8(exception.what())));
			}
		}
	};
	const auto waitWhileDraining = [&drainCompleted, &drainLayouts](auto & future)
	{
		while(future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
		{
			drainCompleted();
			drainLayouts();
		}
		future.get();
		drainCompleted();
		drainLayouts();
	};

	auto processScaleTask = std::make_shared<std::function<void(DirectScaleTask)>>();
	*processScaleTask = [this, &publishCompleted](DirectScaleTask task)
	{
		processDirectScaleTask(std::move(task), publishCompleted);
	};

	std::vector<std::thread> inferenceWorkers;
	inferenceWorkers.reserve(instanceCount);
	for(size_t worker = 0; worker < instanceCount; ++worker)
	{
		RealESRGANUpscaler * upscaler = realEsrganPool[worker].get();
		inferenceWorkers.emplace_back(
			[this, upscaler, &inferenceQueue, &cpuExecutor, &publishCompleted, processScaleTask]()
			{
				DirectPreparedStage prepared;
				while(inferenceQueue.pop(prepared))
				{
					const quint64 sequence = prepared.sequence;
					const Workload plannedWorkload = prepared.plannedWorkload;
					const bool animationFrame = prepared.metadata.type == PreparedImage::EType::ANIMATION_FRAME;
					const std::string animationName =
						animationFrame ? prepared.metadata.animation.getName() : std::string();
					const QString itemName = prepared.metadata.type == PreparedImage::EType::ANIMATION_FRAME
											   ? QString::fromStdString(prepared.metadata.animation.getName())
											   : QString::fromStdString(prepared.metadata.resource.getName());
					try
					{
						DirectUpscaledStage upscaled = upscaleDirectImageData(std::move(prepared), *upscaler);
						if(!upscaled.success)
						{
							DirectProcessResult result;
							result.error = upscaled.error;
							result.canceled = upscaled.canceled;
							result.prepared = std::move(upscaled.prepared.metadata);
							result.animationFrame = animationFrame;
							result.animationName = animationName;
							publishCompleted({sequence, plannedWorkload, std::move(result)});
							continue;
						}
						if(!cpuExecutor.submit(
							   0,
							   sequence,
							   [this, upscaled = std::move(upscaled), &cpuExecutor, &publishCompleted, processScaleTask]() mutable
							   {
								   const quint64 sequence = upscaled.prepared.sequence;
								   const Workload plannedWorkload = upscaled.prepared.plannedWorkload;
								   const bool animationFrame =
									   upscaled.prepared.metadata.type == PreparedImage::EType::ANIMATION_FRAME;
								   const std::string animationName = animationFrame
									   ? upscaled.prepared.metadata.animation.getName()
									   : std::string();
								   const bool canceled = cancelRequested.load();
								   if(canceled || generationFailed.load())
								   {
									   DirectProcessResult result;
									   result.error = canceled ? tr("Canceled") : tr("Generation stopped after another task failed.");
									   result.canceled = canceled;
									   result.animationFrame = animationFrame;
									   result.animationName = animationName;
									   publishCompleted({sequence, plannedWorkload, std::move(result)});
									   return;
								   }
								   try
								   {
									   DirectPostprocessBase base = prepareDirectPostprocessBase(std::move(upscaled));
									   if(!base.success)
									   {
										   DirectProcessResult result;
										   result.error = base.error;
										   result.canceled = base.canceled;
										   result.animationFrame = animationFrame;
										   result.animationName = animationName;
										   if(base.group)
										   {
											   const std::lock_guard lock(base.group->mutex);
											   base.group->remainingScales = 0;
											   base.group->failed = true;
											   base.group->error = base.error;
											   result.prepared = std::move(base.group->prepared);
										   }
										   publishCompleted({sequence, plannedWorkload, std::move(result)});
										   return;
									   }

									   for(int scale : selectedScales)
									   {
										   DirectScaleTask task{base.group, base.image, base.mask, scale};
										   if(!cpuExecutor.submitOrRun(
												  1,
												  sequence * 4 + static_cast<quint64>(scale),
												  [task, processScaleTask]() mutable
												  {
													  (*processScaleTask)(std::move(task));
												  }
											  ))
										   {
											   (*processScaleTask)(std::move(task));
										   }
									   }
								   }
								   catch(const std::exception & exception)
								   {
									   DirectProcessResult result;
									   result.error =
										   tr("Failed to write generated image: %1").arg(QString::fromUtf8(exception.what()));
									   result.animationFrame = animationFrame;
									   result.animationName = animationName;
									   publishCompleted({sequence, plannedWorkload, std::move(result)});
								   }
							   }
						   ))
						{
							DirectProcessResult result;
							result.error = cancelRequested.load() ? tr("Canceled")
																 : tr("Generation stopped after another task failed.");
							result.canceled = cancelRequested.load();
							result.animationFrame = animationFrame;
							result.animationName = animationName;
							publishCompleted({sequence, plannedWorkload, std::move(result)});
						}
					}
					catch(const std::exception & exception)
					{
						DirectProcessResult result;
						result.error = tr("Failed to upscale %1: %2").arg(itemName, QString::fromUtf8(exception.what()));
						result.animationFrame = animationFrame;
						result.animationName = animationName;
						publishCompleted({sequence, plannedWorkload, std::move(result)});
					}
				}
			}
		);
	}

	std::thread layoutWorker(
		[this, &layoutQueue, &coordinator]()
		{
			AnimationLayoutTask task;
			while(layoutQueue.pop(task))
			{
				CompletedAnimationLayout completed;
				completed.animation = task.animation;
				completed.result.scale = task.scale;
				try
				{
					if(!writeAnimationLayoutFile(task.animation, task.scale, completed.result) && completed.result.error.isEmpty())
					{
						completed.result.error = tr("Failed to write animation layout for %1 at x%2.")
													 .arg(QString::fromStdString(task.animation.resource.getName()))
													 .arg(task.scale);
					}
				}
				catch(const std::exception & exception)
				{
					completed.result.error = tr("Failed to write animation layout for %1 at x%2: %3")
												 .arg(QString::fromStdString(task.animation.resource.getName()))
												 .arg(task.scale)
												 .arg(QString::fromUtf8(exception.what()));
				}
				coordinator.publishLayout(std::move(completed));
			}
		}
	);

	const auto taskMemoryCost = [](const QImage & image)
	{
		const qint64 pixels = static_cast<qint64>(image.width()) * image.height();
		return pixels * 32 + 64 * 1024;
	};
	const auto submitTask = [
		this,
		&cpuExecutor,
		&inferenceQueue,
		&publishCompleted,
		&completeAnimationFrame,
		&nextSequence,
		&drainCompleted,
		&drainLayouts,
		&pendingPreprocessTasks,
		&closeInferenceQueueWhenDrained
	](DirectTask task)
	{
		task.sequence = nextSequence;
		const quint64 sequence = task.sequence;
		const Workload plannedWorkload = task.plannedWorkload;
		const bool taskAnimationFrame = task.prepared.type == PreparedImage::EType::ANIMATION_FRAME;
		const std::string taskAnimationName =
			taskAnimationFrame ? task.prepared.animation.getName() : std::string();
		pendingPreprocessTasks.fetch_add(1);
		if(!cpuExecutor.submit(
			   2,
			   sequence,
			   [this,
				item = std::move(task),
				&inferenceQueue,
				&publishCompleted,
				&pendingPreprocessTasks,
				&closeInferenceQueueWhenDrained]() mutable
			   {
				   const auto finishPreprocess = vstd::makeScopeGuard(
					   [&pendingPreprocessTasks, &closeInferenceQueueWhenDrained]()
					   {
						   pendingPreprocessTasks.fetch_sub(1);
						   closeInferenceQueueWhenDrained();
					   }
				   );
				   const bool animationFrame = item.prepared.type == PreparedImage::EType::ANIMATION_FRAME;
				   const std::string animationName =
					   animationFrame ? item.prepared.animation.getName() : std::string();
				   const QString itemName = animationFrame ? QString::fromStdString(animationName)
														  : QString::fromStdString(item.prepared.resource.getName());
				   DirectProcessResult result;
				   result.animationFrame = animationFrame;
				   result.animationName = animationName;
				   if(cancelRequested.load() || generationFailed.load())
				   {
					   result.error = cancelRequested.load() ? tr("Canceled")
															: tr("Generation stopped after another task failed.");
					   result.canceled = cancelRequested.load();
					   publishCompleted({item.sequence, item.plannedWorkload, std::move(result)});
					   return;
				   }
				   try
				   {
					   DirectPreparedStage prepared =
						   prepareDirectImageData(
							   item.image,
							   std::move(item.prepared),
							   item.sourceReadNs,
							   item.sourceDecodeNs,
							   item.preUpscaled
						   );
					   prepared.sequence = item.sequence;
					   prepared.plannedWorkload = item.plannedWorkload;
					   prepared.memoryReservation = std::move(item.memoryReservation);
					   if(!prepared.success)
					   {
						   result.error = prepared.error;
						   result.canceled = prepared.canceled;
						   result.prepared = std::move(prepared.metadata);
						   publishCompleted({item.sequence, item.plannedWorkload, std::move(result)});
						   return;
					   }
					   if(!inferenceQueue.push(std::move(prepared)))
					   {
						   result.error = cancelRequested.load() ? tr("Canceled")
																 : tr("Generation stopped after another task failed.");
						   result.canceled = cancelRequested.load();
						   publishCompleted({item.sequence, item.plannedWorkload, std::move(result)});
					   }
				   }
				   catch(const std::exception & exception)
				   {
					   result.error = tr("Failed to prepare %1: %2").arg(itemName, QString::fromUtf8(exception.what()));
					   publishCompleted({item.sequence, item.plannedWorkload, std::move(result)});
				   }
			   }
		   ))
		{
			pendingPreprocessTasks.fetch_sub(1);
			closeInferenceQueueWhenDrained();
			if(taskAnimationFrame)
			{
				completeAnimationFrame(
					taskAnimationName,
					false,
					cancelRequested.load() ? tr("Canceled") : tr("Generation stopped before preprocessing.")
				);
			}
			return false;
		}
		++nextSequence;
		drainCompleted();
		drainLayouts();
		return true;
	};

	for(; directResourceIndex < resources.size(); ++directResourceIndex)
	{
		if(cancelRequested || generationFailed || coordinator.hasFailure())
			break;
		drainCompleted();
		drainLayouts();
		if(cancelRequested || generationFailed || coordinator.hasFailure())
			break;

		const ResourcePath resource = resources[directResourceIndex];
		const auto plannedIt = resourceWorkloads.find(resource);
		const Workload plannedWorkload = plannedIt != resourceWorkloads.end() ? plannedIt->second : Workload{};
		PreparedImage prepared;
		prepared.resource = resource;
		prepared.category = categoryForResource(resource);
		ResourceInfo resourceInfo;
		if(inspectResource(resource, resourceInfo) && resourceInfo.dimensions.isValid())
			prepared.sourceSize = resourceInfo.dimensions;

		bool completedImmediately = false;
		if(areAllOutputsComplete(prepared))
		{
			for(int scale : selectedScales)
			{
				logReusedOutput(prepared, scale, relativeOutputPath(prepared, scale));
				++skippedOutputCount;
			}
			completedImmediately = true;
		}
		else
		{
			try
			{
				const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
				QElapsedTimer sourceReadTimer;
				sourceReadTimer.start();
				auto rawData = loader->load(resource)->readAll();
				const qint64 sourceReadNs = sourceReadTimer.nsecsElapsed();
				if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
				{
					logGlobal->warn("HD mod generation: invalid resource size for %s", resource.getName());
					++failedInputCount;
					completedImmediately = true;
				}
				else
				{
					const QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
					QImage image;
					QElapsedTimer sourceDecodeTimer;
					sourceDecodeTimer.start();
					if(!decodeImage(data, image))
					{
						logGlobal->warn("HD mod generation: failed to decode %s", resource.getName());
						++failedInputCount;
						completedImmediately = true;
					}
					else
					{
						prepared.sourceBytes = rawData.second;
						prepared.quantizationBits = h3PcxQuantizationBits(data).value_or(8);
						DirectTask task;
						task.image = std::move(image);
						task.prepared = std::move(prepared);
						task.plannedWorkload = plannedWorkload;
						task.sourceReadNs = sourceReadNs;
						task.sourceDecodeNs = sourceDecodeTimer.nsecsElapsed();
						task.memoryReservation = memoryBudget.reserve(taskMemoryCost(task.image));
						if(!task.memoryReservation)
							break;
						if(!submitTask(std::move(task)))
							break;
					}
				}
			}
			catch(const std::exception & exception)
			{
				logGlobal->warn("HD mod generation: failed to load %s: %s", resource.getName(), exception.what());
				++failedInputCount;
				completedImmediately = true;
			}
		}

		if(completedImmediately)
		{
			subtractWorkload(plannedWorkload);
			++directCompletedSteps;
			completeWorkloadResource();
			updateProgress(directCompletedSteps, tr("Generating HD resources... %1/%2").arg(directCompletedSteps).arg(totalWork));
		}
	}

	bool stopProduction = cancelRequested || generationFailed || coordinator.hasFailure();
	for(; directAnimationIndex < animations.size() && !stopProduction; ++directAnimationIndex)
	{
		drainCompleted();
		drainLayouts();
		if(cancelRequested || generationFailed || coordinator.hasFailure())
			break;

		const AnimationPath resource = animations[directAnimationIndex];
		const auto plannedIt = resourceWorkloads.find(resource);
		const Workload plannedWorkload = plannedIt != resourceWorkloads.end() ? plannedIt->second : Workload{};
		bool animationDecoded = false;
		try
		{
			AnimationData animationData;
			QString animationError;
			const AnimationPreparationResult animationPreparation =
				prepareDirectAnimation(resource, animationData, animationError);
			if(animationPreparation == AnimationPreparationResult::FATAL_ERROR)
			{
				if(cancelRequested.load())
					finishCanceled();
				else
					finishWithError(animationError);
				return;
			}
			const QString & sourceDecodeError = animationData.sourceDecodeError;
			const ResourcePath & upscaleSource = animationData.upscaleSource;
			const QByteArray & sourceData = animationData.sourceData;
			const auto & targetFrames = animationData.targetFrames;
			const auto & sourceOrder = animationData.sourceOrder;
			const auto & targetOrder = animationData.targetOrder;
			const auto & sourceMapping = animationData.sourceMapping;
			const bool sourceDecoded = animationData.sourceDecoded;
			const bool mapped = animationData.mapped;
			const bool adventureFromBattle = animationData.adventureFromBattle;
			const qint64 sourceReadNs = animationData.sourceReadNs;
			const qint64 sourceDecodeNs = animationData.sourceDecodeNs;

			if(animationPreparation == AnimationPreparationResult::FAILED_INPUT
				|| !sourceDecoded
				|| sourceOrder.empty()
				|| targetOrder.empty())
			{
				const QString & detailedError =
					animationPreparation == AnimationPreparationResult::FAILED_INPUT
						? animationError
						: sourceDecodeError;
				logGlobal->warn("HD mod generation: failed to decode %s: %s", upscaleSource.getName(), detailedError.toStdString());
			}
			else
			{
				coordinator.beginAnimation(resource.getName(), targetOrder.size());
				AnimationDependency & dependency = coordinator.animationDependency(resource.getName());
				PreparedAnimation & preparedAnimation = dependency.animation;
				preparedAnimation.resource = resource;
				preparedAnimation.sourceBytes = sourceData.size();
				preparedAnimation.sourceReadNs = sourceReadNs;
				preparedAnimation.sourceDecodeNs = sourceDecodeNs;
				logAnimationDecodeOnce(preparedAnimation);
				++directCompletedSteps;
				updateProgress(directCompletedSteps, tr("Decoding animation... %1/%2").arg(directCompletedSteps).arg(totalWork));

				const size_t decodedFrameCount = targetOrder.size();
				Workload frameWorkload;
				frameWorkload.cpuUs = plannedWorkload.cpuUs / static_cast<qint64>(decodedFrameCount);
				frameWorkload.gpuUs = plannedWorkload.gpuUs / static_cast<qint64>(decodedFrameCount);
				frameWorkload.ioUs = plannedWorkload.ioUs / static_cast<qint64>(decodedFrameCount);
				frameWorkload.bytes = plannedWorkload.bytes / static_cast<qint64>(decodedFrameCount);
				const auto fallbackFrames = std::count_if(
					sourceMapping.begin(),
					sourceMapping.end(),
					[](const std::optional<std::pair<size_t, size_t>> & frame)
					{
						return !frame.has_value();
					}
				);
				if(mapped && fallbackFrames > 0 && !adventureFromBattle)
				{
					logGlobal->warn(
						"HD mod generation: %lld of %lld frames in %s have no matching frame in %s; using the target atlas for them",
						static_cast<long long>(fallbackFrames),
						static_cast<long long>(targetOrder.size()),
						resource.getName(),
						upscaleSource.getName()
					);
				}

				for(size_t frameIndex = 0; frameIndex < targetOrder.size(); ++frameIndex)
				{
					drainCompleted();
					drainLayouts();
					if(cancelRequested || generationFailed || coordinator.hasFailure())
					{
						stopProduction = true;
						break;
					}
					const auto & [group, frame] = targetOrder.at(frameIndex);
					FrameComposition composition = composeAnimationFrame(
						resource,
						animationData,
						frameIndex,
						foregroundFrames,
						manualCutoutBoundaries
					);

					Workload currentFrameWorkload = frameWorkload;
					if(frameIndex + 1 == targetOrder.size())
					{
						currentFrameWorkload.cpuUs = plannedWorkload.cpuUs - frameWorkload.cpuUs * static_cast<qint64>(decodedFrameCount - 1);
						currentFrameWorkload.gpuUs = plannedWorkload.gpuUs - frameWorkload.gpuUs * static_cast<qint64>(decodedFrameCount - 1);
						currentFrameWorkload.ioUs = plannedWorkload.ioUs - frameWorkload.ioUs * static_cast<qint64>(decodedFrameCount - 1);
						currentFrameWorkload.bytes = plannedWorkload.bytes - frameWorkload.bytes * static_cast<qint64>(decodedFrameCount - 1);
					}

					PreparedImage prepared;
					prepared.type = PreparedImage::EType::ANIMATION_FRAME;
					prepared.animation = resource;
					prepared.group = group;
					prepared.frame = frame;
					prepared.category = categoryForResource(resource);
					prepared.quantizationBits = 5;
					prepared.sourceBytes = sourceData.size();
					prepared.sourceSize = composition.image.size();
					prepared.outputSize = targetFrames.at(group).at(frame).size();
					prepared.outputMask = std::move(composition.outputMask);
					preparedAnimation.frames[group].push_back(animationFrameFileName(group, frame));

					if(areAllOutputsComplete(prepared))
					{
						for(int scale : selectedScales)
						{
							logReusedOutput(prepared, scale, relativeOutputPath(prepared, scale));
							++skippedOutputCount;
						}
						subtractWorkload(currentFrameWorkload);
						++directCompletedSteps;
						completeWorkloadResource();
						updateProgress(directCompletedSteps, tr("Generating animation frames... %1/%2").arg(directCompletedSteps).arg(totalWork));
						completeAnimationFrame(resource.getName(), true, {});
						drainLayouts();
						continue;
					}

					DirectTask task;
					task.image = std::move(composition.image);
					task.prepared = std::move(prepared);
					task.plannedWorkload = currentFrameWorkload;
					task.sourceReadNs = -1;
					task.sourceDecodeNs = 0;
					task.preUpscaled = composition.preUpscaledForeground || composition.preUpscaledSpellInt;
					task.memoryReservation = memoryBudget.reserve(taskMemoryCost(task.image));
					if(!task.memoryReservation)
					{
						completeAnimationFrame(
							resource.getName(),
							false,
							cancelRequested.load() ? tr("Canceled") : tr("Generation stopped before frame preprocessing.")
						);
						stopProduction = true;
						break;
					}
					if(!submitTask(std::move(task)))
					{
						stopProduction = true;
						break;
					}
				}
				if(!stopProduction)
				{
					animationDecoded = true;
				}
			}
		}
		catch(const std::exception & exception)
		{
			logGlobal->warn("HD mod generation: failed to load animation %s: %s", resource.getName(), exception.what());
			failAnimationDependency(resource.getName(), QString::fromUtf8(exception.what()));
		}

		if(!animationDecoded && !stopProduction)
		{
			failAnimationDependency(resource.getName(), tr("Animation generation did not complete."));
			++failedInputCount;
			subtractWorkload(plannedWorkload);
			const int expectedFrames =
				directAnimationIndex < static_cast<int>(animationFrameCounts.size()) ? std::max(1, animationFrameCounts[directAnimationIndex]) : 1;
			directCompletedSteps += 1 + expectedFrames + static_cast<int>(selectedScales.size());
			updateProgress(directCompletedSteps, tr("Generating animation frames... %1/%2").arg(directCompletedSteps).arg(totalWork));
		}
	}

	producerFinishedSubmitting.store(true);
	closeInferenceQueueWhenDrained();
	appendGenerationTextLog(QStringLiteral("  PIPELINE-DRAIN started"));
	auto inferenceJoin = std::async(
		std::launch::async,
		[&inferenceWorkers]()
		{
			for(std::thread & worker : inferenceWorkers)
				worker.join();
		}
	);
	waitWhileDraining(inferenceJoin);

	auto cpuClose = std::async(std::launch::async, [&cpuExecutor]() { cpuExecutor.close(); });
	waitWhileDraining(cpuClose);

	layoutQueue.close();
	auto layoutJoin = std::async(std::launch::async, [&layoutWorker]() { layoutWorker.join(); });
	waitWhileDraining(layoutJoin);
	appendGenerationTextLog(QStringLiteral("  PIPELINE-DRAIN finished"));
	{
		const std::lock_guard lock(directX4CacheMutex);
		appendGenerationTextLog(
			QStringLiteral("  X4-DEDUP reused=%1 non_cacheable_owners=%2 cache_entries=%3 "
						   "cache_mib=%4 cache_limit_mib=%5 cache_percent=%6")
				.arg(deduplicatedX4Count.load())
				.arg(nonCacheableHashCount.load())
				.arg(directX4Cache.size())
				.arg(directX4CacheBytes / (1024.0 * 1024.0), 0, 'f', 1)
				.arg(directX4CacheLimit / (1024.0 * 1024.0), 0, 'f', 1)
				.arg(directX4CacheBytes * 100.0 / directX4CacheLimit, 0, 'f', 2)
		);
	}

	if(cancelRequested)
	{
		finishCanceled();
		return;
	}
	if(!coordinator.hasFailure())
	{
		const std::string workerFailure = cpuExecutor.firstFailure();
		if(!workerFailure.empty())
			coordinator.recordFailure(tr("Generation worker failed: %1").arg(QString::fromStdString(workerFailure)));
	}
	if(!coordinator.hasFailure())
		coordinator.recordFailure(coordinator.animationFailure(
			tr("Animation frame generation failed: %1"),
			tr("Animation dependencies were not completed: %1")
		));
	if(coordinator.hasFailure())
	{
		finishWithError(coordinator.failure());
		return;
	}
	if(!writeModJson())
	{
		finishWithError(tr("Failed to write mod.json in the generated mod."));
		return;
	}
	if(generatedImageCount == 0 && skippedImageCount == 0 && failedInputCount > 0)
	{
		finishWithError(tr("No image resources or animation frames could be decoded."));
		return;
	}
	finishGenerationSuccess();
}
