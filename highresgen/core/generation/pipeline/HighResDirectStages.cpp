/*
 * HighResDirectStages.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"
#include "HighResDirectRuntime.h"

using namespace HighResGenerationInternal;
using namespace HighResDirectRuntime;

HighResModGenerator::DirectPreparedStage
HighResModGenerator::prepareDirectImageData(
	const QImage & source,
	PreparedImage prepared,
	qint64 sourceReadNs,
	qint64 sourceDecodeNs,
	bool preUpscaled
)
{
	DirectPreparedStage result;
#if defined(VCMI_INPROCESS_REALESRGAN)
	result.preUpscaled = preUpscaled;
	const QString itemName = prepared.type == PreparedImage::EType::ANIMATION_FRAME ? QString::fromStdString(prepared.animation.getName())
																					: QString::fromStdString(prepared.resource.getName());
	QString contentHash;
	QElapsedTimer prepareTimer;
	prepareTimer.start();
	const QSize outputSize = source.size();
	QImage contextSource = source;
	prepareMenuBackgroundContext(prepared, contextSource);
	const QImage backgroundReference = interfaceBackgroundReference(prepared, contextSource);
	if(!prepareImageForUpscaling(
		contextSource,
		backgroundReference,
		result.image,
		result.mask,
		prepared.hasMask,
		contentHash
	))
	{
		result.error = tr("Failed to prepare %1 for upscaling.").arg(itemName);
		result.metadata = std::move(prepared);
		return result;
	}

	prepared.contentHash = contentHash;
	if(!prepared.outputSize.isValid())
		prepared.outputSize = outputSize;
	prepared.sourceSize = result.image.size();
	prepared.pixelCount = static_cast<qint64>(prepared.sourceSize.width()) * prepared.sourceSize.height();
	prepared.sourceReadNs = sourceReadNs;
	prepared.sourceDecodeNs = sourceDecodeNs;
	prepared.prepareCpuNs = prepareTimer.nsecsElapsed();
	prepared.inputWriteNs = 0;

	if(!result.mask.isNull())
		result.mask = cropPreparedContext(prepared, result.mask);
	result.metadata = std::move(prepared);
	result.success = true;
	return result;
#else
	Q_UNUSED(source);
	Q_UNUSED(sourceReadNs);
	Q_UNUSED(sourceDecodeNs);
	result.metadata = std::move(prepared);
	result.error = tr("The in-process Real-ESRGAN backend is not available on this platform.");
	return result;
#endif
}

HighResModGenerator::DirectUpscaledStage HighResModGenerator::upscaleDirectImageData(DirectPreparedStage prepared, RealESRGANUpscaler & upscaler)
{
	DirectUpscaledStage result;
#if defined(VCMI_INPROCESS_REALESRGAN)
	result.prepared = std::move(prepared);
	if(result.prepared.preUpscaled)
	{
		result.image = std::move(result.prepared.image);
		result.success = !result.image.isNull();
		if(!result.success)
			result.error = tr("Pre-upscaled image is empty.");
		return result;
	}
	if(cancelRequested.load() || generationFailed.load())
	{
		result.canceled = cancelRequested.load();
		result.error = result.canceled ? tr("Canceled") : tr("Generation stopped after another task failed.");
		result.prepared.image = {};
		return result;
	}
	const QString contentHash = result.prepared.metadata.contentHash;
	const bool cacheable = !nonCacheableContentHashes.contains(contentHash);
	HighResUpscale::CacheRequest persistentCacheRequest;
	if(cacheable)
	{
		const std::lock_guard<std::mutex> lock(directX4CacheMutex);
		auto cached = directX4Cache.find(contentHash);
		if(cached != directX4Cache.end())
		{
			result.image = cached->image;
			directX4CacheOrder.splice(directX4CacheOrder.begin(), directX4CacheOrder, cached->lruPosition);
			cached->lruPosition = directX4CacheOrder.begin();
			++deduplicatedX4Count;
		}
	}
	if(cacheable && result.image.isNull())
	{
		const auto & metadata = result.prepared.metadata;
		persistentCacheRequest.source = result.prepared.image;
		persistentCacheRequest.sourceReference = !metadata.inputPath.isEmpty()
			? metadata.inputPath
			: metadata.type == PreparedImage::EType::ANIMATION_FRAME
				? QString::fromStdString(metadata.animation.getName())
				: QString::fromStdString(metadata.resource.getName());
		persistentCacheRequest.group = static_cast<int>(metadata.group);
		persistentCacheRequest.frame = static_cast<int>(metadata.frame);
		persistentCacheRequest.modelDirectory = currentOptions.backendPath;
		persistentCacheRequest.modelName = QStringLiteral("realesrgan-x4plus");
		persistentCacheRequest.scale = 4;
		persistentCacheRequest.contentHash = contentHash;
		if(const auto cached = upscaleCache.lookup(persistentCacheRequest))
		{
			QImage image(cached->nativePath);
			if(!image.isNull())
			{
				result.image = std::move(image);
				++deduplicatedX4Count;
			}
		}
	}

	qint64 backendNs = -1;
	if(result.image.isNull())
	{
		std::shared_ptr<DirectX4Flight> flight;
		bool owner = false;
		{
			std::unique_lock lock(directX4FlightsMutex);
			while(true)
			{
				if(cancelRequested.load() || generationFailed.load())
				{
					result.canceled = cancelRequested.load();
					result.error = result.canceled ? tr("Canceled") : tr("Generation stopped after another task failed.");
					return result;
				}

				auto existing = directX4Flights.find(contentHash);
				if(existing == directX4Flights.end())
				{
					flight = std::make_shared<DirectX4Flight>();
					directX4Flights.insert(contentHash, flight);
					owner = true;
					break;
				}

				flight = existing.value();
				directX4FlightsCondition.wait_for(
					lock,
					std::chrono::milliseconds(50),
					[this, &flight]()
					{
						return flight->done || cancelRequested.load() || generationFailed.load();
					}
				);
				if(flight->done)
				{
					result.image = flight->image;
					result.error = flight->error;
					result.canceled = flight->canceled;
					break;
				}
			}
		}

		if(!owner)
		{
			result.prepared.metadata.backendX4Ns = -1;
			result.prepared.image = {};
			result.success = !result.image.isNull();
			if(result.success)
				++deduplicatedX4Count;
			return result;
		}

		constexpr int x4InferenceAttempts = 2;
		for(int attempt = 0; attempt < x4InferenceAttempts; ++attempt)
		{
			QElapsedTimer backendTimer;
			backendTimer.start();
			result.image = upscaler.upscale(
				result.prepared.image,
				result.error,
				[this]()
				{
					return cancelRequested.load() || generationFailed.load();
				}
			);
			backendNs = backendTimer.nsecsElapsed();
			if(!result.image.isNull())
				break;
			if(cancelRequested.load() || generationFailed.load())
				break;
			if(attempt + 1 < x4InferenceAttempts)
			{
				logGlobal->warn(
					"HD mod generation: retrying X4 inference for %s: %s",
					contentHash.toStdString(),
					result.error.toStdString()
				);
				result.error.clear();
			}
		}
		if(result.image.isNull())
		{
			result.canceled = cancelRequested.load();
			if(generationFailed.load() && !result.canceled && result.error.isEmpty())
				result.error = tr("Generation stopped after another task failed.");
			if(result.error.isEmpty() && !result.canceled)
				result.error = tr("Real-ESRGAN failed to generate an X4 image.");

			{
				const std::lock_guard lock(directX4FlightsMutex);
				flight->done = true;
				flight->canceled = result.canceled;
				flight->error = result.error;
				directX4Flights.remove(contentHash);
			}
			directX4FlightsCondition.notify_all();
			return result;
		}
		if(cacheable)
		{
			QString cacheError;
			if(!upscaleCache.store(
				persistentCacheRequest,
				result.image,
				cacheError
			))
			{
				logGlobal->warn(
					"HD mod generation: failed to store upscale cache: %s",
					cacheError.toStdString()
				);
			}
		}

		const qint64 cacheCost = static_cast<qint64>(result.image.sizeInBytes());
		if(cacheable)
		{
			const std::lock_guard<std::mutex> lock(directX4CacheMutex);
			auto existing = directX4Cache.find(contentHash);
			if(existing != directX4Cache.end())
			{
				directX4CacheBytes -= static_cast<qint64>(existing->image.sizeInBytes());
				directX4CacheOrder.erase(existing->lruPosition);
				directX4Cache.erase(existing);
			}
			if(cacheCost <= directX4CacheLimit)
			{
				while(directX4CacheBytes + cacheCost > directX4CacheLimit && !directX4CacheOrder.empty())
				{
					const QString oldest = directX4CacheOrder.back();
					auto oldestEntry = directX4Cache.find(oldest);
					if(oldestEntry != directX4Cache.end())
					{
						directX4CacheBytes -= static_cast<qint64>(oldestEntry->image.sizeInBytes());
						directX4Cache.erase(oldestEntry);
					}
					directX4CacheOrder.pop_back();
				}
				directX4CacheOrder.push_front(contentHash);
				directX4Cache.insert(contentHash, {result.image, directX4CacheOrder.begin()});
				directX4CacheBytes += cacheCost;
			}
		}
		else
		{
			++nonCacheableHashCount;
		}

		{
			const std::lock_guard lock(directX4FlightsMutex);
			flight->done = true;
			flight->image = result.image;
			directX4Flights.remove(contentHash);
		}
		directX4FlightsCondition.notify_all();
	}
	result.prepared.metadata.backendX4Ns = backendNs;
	result.prepared.image = {};
	result.success = true;
	return result;
#else
	Q_UNUSED(upscaler);
	result.prepared = std::move(prepared);
	result.error = tr("The in-process Real-ESRGAN backend is not available on this platform.");
	return result;
#endif
}

HighResModGenerator::DirectPostprocessBase HighResModGenerator::prepareDirectPostprocessBase(DirectUpscaledStage upscaled)
{
	DirectPostprocessBase result;
#if defined(VCMI_INPROCESS_REALESRGAN)
	const bool preUpscaled = upscaled.prepared.preUpscaled;
	result.group = std::make_shared<DirectPostprocessGroup>();
	result.group->sequence = upscaled.prepared.sequence;
	result.group->plannedWorkload = upscaled.prepared.plannedWorkload;
	result.group->prepared = std::move(upscaled.prepared.metadata);
	result.group->memoryReservation = std::move(upscaled.prepared.memoryReservation);
	result.group->remainingScales = static_cast<int>(selectedScales.size());

	PreparedImage & prepared = result.group->prepared;
	const QString itemName = prepared.type == PreparedImage::EType::ANIMATION_FRAME ? QString::fromStdString(prepared.animation.getName())
																					: QString::fromStdString(prepared.resource.getName());
	QImage x4Image = std::move(upscaled.image);
	QImage maskImage = std::move(upscaled.prepared.mask);

	if(currentOptions.faceRestoration && prepared.type == PreparedImage::EType::STATIC_IMAGE && isHeroPortrait(prepared.category))
	{
		QElapsedTimer faceTimer;
		faceTimer.start();
		GFPGANFaceRestorer::RestoreResult faceResult;
		{
			const std::lock_guard<std::mutex> lock(faceRestorerMutex);
			if(!faceRestorer)
			{
				result.error = tr("Face restoration model is not initialized.");
				return result;
			}
			faceResult = faceRestorer->restore(
				x4Image,
				result.error,
				[this]()
				{
					return cancelRequested.load();
				}
			);
		}
		prepared.prepareCpuNs += faceTimer.nsecsElapsed();
		if(faceResult.image.isNull())
		{
			result.canceled = cancelRequested.load();
			if(result.error.isEmpty() && !result.canceled)
				result.error = tr("Face restoration failed for %1.").arg(itemName);
			return result;
		}
		if(faceResult.applied)
			x4Image = std::move(faceResult.image);
	}

	if(!preUpscaled)
	{
		QElapsedTimer denoiseTimer;
		denoiseTimer.start();
		x4Image = ImageDenoiser::denoise(x4Image);
		if(x4Image.isNull())
		{
			result.error = tr("Failed to denoise generated image for %1.").arg(itemName);
			return result;
		}
		prepared.prepareCpuNs += denoiseTimer.nsecsElapsed();
	}

	x4Image = cropPreparedContext(prepared, x4Image);
	result.image = std::make_shared<const QImage>(std::move(x4Image));
	if(prepared.hasMask)
		result.mask = std::make_shared<const QImage>(std::move(maskImage));
	result.success = true;
	return result;
#else
	Q_UNUSED(upscaled);
	result.error = tr("The in-process Real-ESRGAN backend is not available on this platform.");
	return result;
#endif
}

HighResModGenerator::FinalizeScaleResult HighResModGenerator::finalizeDirectScale(const DirectScaleTask & task) const
{
	FinalizeScaleResult scaleResult;
	scaleResult.scale = task.scale;
	if(cancelRequested.load())
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Canceled");
		return scaleResult;
	}
	if(generationFailed.load())
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Generation stopped after another task failed.");
		return scaleResult;
	}

	const PreparedImage & prepared = task.group->prepared;
	scaleResult.relativePath = relativeOutputPath(prepared, task.scale);
	if(scaleResult.relativePath.isEmpty())
	{
		scaleResult.ignored = true;
		return scaleResult;
	}
	const QString destination = absoluteOutputPath(prepared, task.scale);
	if(destination.isEmpty())
	{
		scaleResult.ignored = true;
		return scaleResult;
	}
	if(isOutputComplete(prepared, task.scale))
	{
		scaleResult.skipped = true;
		return scaleResult;
	}
	const QString destinationDirectory = QFileInfo(destination).absolutePath();
	if(!QDir().mkpath(destinationDirectory))
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Failed to create mod image directory: %1").arg(destinationDirectory);
		return scaleResult;
	}

	QElapsedTimer finalizeTimer;
	finalizeTimer.start();
	QImage image = *task.image;
	const QSize outputSize = outputSizeFor(prepared);
	const QSize expectedSize(outputSize.width() * task.scale, outputSize.height() * task.scale);
	const QSize contentSize = image.size();
	QElapsedTimer transformTimer;
	transformTimer.start();
	if(image.size() != expectedSize)
	{
		if(!resizeSmooth(image, expectedSize))
		{
			scaleResult.failed = true;
			scaleResult.error = tr("Failed to resize generated image for x%1.").arg(task.scale);
			return scaleResult;
		}
	}
	applyHeroInfoSkillIconsHighResolution(image, prepared, task.scale);
	if(!prepared.outputMask.isNull())
	{
		const QImage outputMask =
			HighResFlagPortComposer::buildOutputMask(prepared.outputMask, expectedSize)
				.convertToFormat(QImage::Format_RGBA8888);
		if(outputMask.isNull())
		{
			scaleResult.failed = true;
			scaleResult.error = tr("Failed to prepare the FlagPort output mask for x%1.").arg(task.scale);
			return scaleResult;
		}
		image = image.convertToFormat(QImage::Format_RGBA8888);
		for(int y = 0; y < image.height(); ++y)
		{
			uchar * output = image.scanLine(y);
			const uchar * maskRow = outputMask.constScanLine(y);
			for(int x = 0; x < image.width(); ++x)
				output[x * 4 + 3] = maskRow[x * 4 + 3];
		}
	}
	else if(prepared.hasMask && task.mask)
		applySourceMaskImage(*task.mask, contentSize, image);
	scaleResult.scaleMaskNs += transformTimer.nsecsElapsed();
	if(image.size() != expectedSize)
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Generated image for x%1 has size %2 x %3; expected %4 x %5.")
								.arg(task.scale)
								.arg(image.width())
								.arg(image.height())
								.arg(expectedSize.width())
								.arg(expectedSize.height());
		return scaleResult;
	}
	if(!writeImageAtomic(
		   destination,
		   image,
		   prepared.quantizationBits,
		   scaleResult.encodeNs,
		   scaleResult.commitNs
	   ))
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Failed to write generated image: %1").arg(destination);
		return scaleResult;
	}
	scaleResult.durationNs = finalizeTimer.nsecsElapsed();
	return scaleResult;
}

void HighResModGenerator::processDirectScaleTask(
	DirectScaleTask task,
	const std::function<void(DirectCompletedTask)> & publishCompleted
)
{
	FinalizeScaleResult scaleResult;
	scaleResult.scale = task.scale;
	try
	{
		scaleResult = finalizeDirectScale(task);
	}
	catch(const std::exception & exception)
	{
		scaleResult.failed = true;
		scaleResult.error = tr("Failed to finalize generated image: %1").arg(QString::fromUtf8(exception.what()));
	}

	const auto scalePosition = std::find(selectedScales.begin(), selectedScales.end(), task.scale);
	const bool validScale = scalePosition != selectedScales.end();
	const size_t scaleIndex = validScale ? static_cast<size_t>(std::distance(selectedScales.begin(), scalePosition)) : 0;
	bool groupComplete = false;
	{
		const std::lock_guard lock(task.group->mutex);
		if(validScale)
			task.group->scaleResults[scaleIndex] = std::move(scaleResult);
		else
		{
			task.group->failed = true;
			task.group->error = tr("Generated an unsupported output scale");
		}
		--task.group->remainingScales;
		groupComplete = task.group->remainingScales == 0;
	}
	if(!groupComplete)
		return;

	DirectProcessResult completed;
	const bool animationFrame = task.group->prepared.type == PreparedImage::EType::ANIMATION_FRAME;
	const std::string animationName =
		animationFrame ? task.group->prepared.animation.getName() : std::string();
	completed.animationFrame = animationFrame;
	completed.animationName = animationName;
	try
	{
		completed = completeDirectResourceGroup(*task.group);
	}
	catch(const std::exception & exception)
	{
		completed.error = tr("Failed to complete generated resource: %1").arg(QString::fromUtf8(exception.what()));
		completed.animationFrame = animationFrame;
		completed.animationName = animationName;
	}
	publishCompleted({task.group->sequence, task.group->plannedWorkload, std::move(completed)});
}

HighResModGenerator::DirectProcessResult HighResModGenerator::completeDirectResourceGroup(DirectPostprocessGroup & group) const
{
	DirectProcessResult result;
	result.animationFrame = group.prepared.type == PreparedImage::EType::ANIMATION_FRAME;
	if(result.animationFrame)
		result.animationName = group.prepared.animation.getName();
	for(size_t index = 0; index < selectedScales.size(); ++index)
	{
		const FinalizeScaleResult & scaleResult = group.scaleResults[index];
		group.prepared.finalizeNs[index] += scaleResult.durationNs;
		group.prepared.scaleMaskNs[index] += scaleResult.scaleMaskNs;
		group.prepared.encodeNs[index] += scaleResult.encodeNs;
		group.prepared.commitNs[index] += scaleResult.commitNs;
		result.scaleResults[result.scaleCount++] = scaleResult;
		if(scaleResult.failed)
		{
			group.failed = true;
			if(group.error.isEmpty())
				group.error = scaleResult.error;
		}
	}

	if(group.failed)
	{
		result.error = group.error;
		result.canceled = cancelRequested.load();
		result.prepared = std::move(group.prepared);
		return result;
	}

	qint64 cpuNs = std::max<qint64>(0, group.prepared.sourceDecodeNs) + std::max<qint64>(0, group.prepared.prepareCpuNs)
				 + std::max<qint64>(0, group.prepared.inputWriteNs);
	qint64 ioNs = std::max<qint64>(0, group.prepared.sourceReadNs);
	for(size_t index = 0; index < selectedScales.size(); ++index)
	{
		cpuNs += std::max<qint64>(0, group.prepared.scaleMaskNs[index]);
		cpuNs += std::max<qint64>(0, group.prepared.encodeNs[index]);
		ioNs += std::max<qint64>(0, group.prepared.commitNs[index]);
	}
	const auto toUs = [](qint64 nanoseconds)
	{
		return nanoseconds > 0 ? (nanoseconds + 500) / 1000 : qint64(0);
	};
	result.actualWorkload.cpuUs = toUs(cpuNs);
	result.actualWorkload.gpuUs = toUs(std::max<qint64>(0, group.prepared.backendX4Ns));
	result.actualWorkload.ioUs = toUs(ioNs);
	result.prepared = std::move(group.prepared);
	result.success = true;
	return result;
}

QImage HighResModGenerator::prepareSourceMaskForOutput(
	const QImage & sourceMask,
	const QSize & contentSize,
	const QSize & targetSize
) const
{
	QImage mask = sourceMask.convertToFormat(QImage::Format_ARGB32);
	if(mask.isNull() || !targetSize.isValid())
		return {};

	if(contentSize.isValid() && mask.size() != contentSize)
	{
		const int factorX = contentSize.width() / mask.width();
		const int factorY = contentSize.height() / mask.height();
		if(factorX == factorY
			&& factorX >= 2
			&& factorX <= xbrz::SCALE_FACTOR_MAX
			&& contentSize.width() == mask.width() * factorX
			&& contentSize.height() == mask.height() * factorY)
		{
			mask = scaleAlphaMask(mask, contentSize);
			if(mask.isNull())
				return {};
		}
	}
	if(mask.size() != targetSize && !resizeSmooth(mask, targetSize))
		return {};
	return mask;
}

void HighResModGenerator::applySourceMaskImage(
	const QImage & sourceMask,
	const QSize & contentSize,
	QImage & image
) const
{
	if(sourceMask.isNull() || image.isNull())
		return;

	const QImage mask = prepareSourceMaskForOutput(sourceMask, contentSize, image.size());
	if(mask.isNull())
		return;

	image = image.convertToFormat(QImage::Format_RGBA8888);
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * output = image.scanLine(y);
		const QRgb * maskRow = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
		for(int x = 0; x < image.width(); ++x)
			output[x * 4 + 3] = qAlpha(maskRow[x]);
	}
}
