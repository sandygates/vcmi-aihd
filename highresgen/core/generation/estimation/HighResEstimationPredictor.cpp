/*
 * HighResEstimationPredictor.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResEstimationPredictor.h"

#include <QHash>
#include <QString>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace HighResEstimation
{
Predictor::Predictor(
	const Cache & cache,
	std::vector<int> scales,
	TimeScales timeScales,
	ResourceResolver resolver
)
	: cache(cache)
	, scales(std::move(scales))
	, timeScales(timeScales)
	, resolver(std::move(resolver))
{
	requestedScaleIndices.reserve(this->scales.size());
	for(int scale : this->scales)
	{
		const auto scaleIndex = std::find(
			HighResGeneration::supportedScales.begin(),
			HighResGeneration::supportedScales.end(),
			scale
		);
		if(scaleIndex != HighResGeneration::supportedScales.end())
		{
			requestedScaleIndices.push_back(
				static_cast<size_t>(std::distance(HighResGeneration::supportedScales.begin(), scaleIndex))
			);
		}
	}
}

qint64 Predictor::median(std::vector<qint64> values)
{
	if(values.empty())
		return -1;
	const auto middle = values.begin() + static_cast<ptrdiff_t>(values.size() / 2);
	std::nth_element(values.begin(), middle, values.end());
	return *middle;
}

qint64 Predictor::nanosecondsToMicroseconds(qint64 nanoseconds)
{
	return nanoseconds > 0 ? (nanoseconds + 500) / 1000 : qint64(0);
}

int Predictor::pipelineWorkerCount(bool multithreaded)
{
	const int idealThreadCount = std::max(1, QThread::idealThreadCount());
	return multithreaded
		? std::clamp(idealThreadCount / 2, 2, 8)
		: std::min(4, idealThreadCount);
}

qint64 Predictor::pipelineWallTimeUs(Workload workload, int workerCount)
{
	const qint64 workers = std::max(1, workerCount);
	const qint64 cpuAndIoUs = workload.cpuUs + workload.ioUs;
	const qint64 parallelCpuUs = (cpuAndIoUs + workers - 1) / workers;
	return std::max(workload.gpuUs, parallelCpuUs);
}

int Predictor::bucketIndex(qint64 pixels) const
{
	if(pixels <= 64 * 64)
		return 0;
	if(pixels <= 256 * 256)
		return 1;
	if(pixels <= 640 * 480)
		return 2;
	if(pixels <= 1024 * 1024)
		return 3;
	return 4;
}

int Predictor::densityBucketIndex(bool animation, qint64 pixels, qint64 sourceBytes, int frameCount) const
{
	if(sourceBytes <= 0 || pixels <= 0)
		return -1;
	const double frames = animation ? std::max(1, frameCount) : 1;
	const double density = static_cast<double>(sourceBytes) / pixels / frames;
	const auto & thresholds = animation
		? cache.model.frameSourceDensityThresholds
		: cache.model.imageSourceDensityThresholds;
	int index = 0;
	while(index < 3 && density > thresholds[index])
		++index;
	return index;
}

qint64 Predictor::modelValue(
	bool animation,
	qint64 pixels,
	qint64 sourceBytes,
	int frameCount,
	ESharedModelField field
) const
{
	const auto & buckets = animation ? cache.model.frameBuckets : cache.model.imageBuckets;
	const int bucket = bucketIndex(pixels);
	const int density = densityBucketIndex(animation, pixels, sourceBytes, frameCount);
	if(density >= 0)
	{
		const auto valuesFor = [field](const SourceDensityModelBucket & candidate) -> const std::vector<qint64> &
		{
			switch(field)
			{
			case ESharedModelField::SOURCE_READ:
				return candidate.sourceReadNsPerPixel;
			case ESharedModelField::DECODE_PREPARE:
				return candidate.decodePrepareNsPerPixel;
			case ESharedModelField::BACKEND:
				break;
			}
			static const std::vector<qint64> empty;
			return empty;
		};
		std::vector<qint64> values = valuesFor(buckets[bucket].sourceDensityBuckets[density]);
		if(values.empty())
		{
			for(const ModelBucket & candidate : buckets)
			{
				const auto & source = valuesFor(candidate.sourceDensityBuckets[density]);
				values.insert(values.end(), source.begin(), source.end());
			}
		}
		if(!values.empty())
			return median(std::move(values));
	}
	const auto baseValuesFor = [field](const ModelBucket & candidate) -> const std::vector<qint64> &
	{
		switch(field)
		{
		case ESharedModelField::SOURCE_READ:
			return candidate.sourceReadNsPerPixel;
		case ESharedModelField::DECODE_PREPARE:
			return candidate.decodePrepareNsPerPixel;
		case ESharedModelField::BACKEND:
			return candidate.backendNsPerPixel;
		}
		static const std::vector<qint64> empty;
		return empty;
	};
	std::vector<qint64> values = baseValuesFor(buckets[bucket]);
	if(values.empty())
	{
		for(const ModelBucket & candidate : buckets)
		{
			const auto & source = baseValuesFor(candidate);
			values.insert(values.end(), source.begin(), source.end());
		}
	}
	return median(std::move(values));
}

qint64 Predictor::scaleModelValue(
	bool animation,
	qint64 pixels,
	qint64 sourceBytes,
	int frameCount,
	size_t scaleIndex,
	std::vector<qint64> ScaleModelBucket::*field
) const
{
	const auto & buckets = animation ? cache.model.frameBuckets : cache.model.imageBuckets;
	const int bucket = bucketIndex(pixels);
	const int density = densityBucketIndex(animation, pixels, sourceBytes, frameCount);
	if(density >= 0)
	{
		std::vector<qint64> values = buckets[bucket].sourceDensityBuckets[density].scales[scaleIndex].*field;
		if(values.empty())
		{
			for(const ModelBucket & candidate : buckets)
			{
				values.insert(
					values.end(),
					(candidate.sourceDensityBuckets[density].scales[scaleIndex].*field).begin(),
					(candidate.sourceDensityBuckets[density].scales[scaleIndex].*field).end()
				);
			}
		}
		if(!values.empty())
			return median(std::move(values));
	}
	std::vector<qint64> values = buckets[bucket].scales[scaleIndex].*field;
	if(values.empty())
	{
		for(const ModelBucket & candidate : buckets)
			values.insert(values.end(), (candidate.scales[scaleIndex].*field).begin(), (candidate.scales[scaleIndex].*field).end());
	}
	if(values.empty())
	{
		for(const ModelBucket & candidate : buckets)
		{
			for(const ScaleModelBucket & scaleCandidate : candidate.scales)
				values.insert(values.end(), (scaleCandidate.*field).begin(), (scaleCandidate.*field).end());
		}
	}
	return median(std::move(values));
}

bool Predictor::resourceComplete(const ResourceSample & sample) const
{
	if(requestedScaleIndices.empty())
		return false;
	constexpr size_t x4Index = 2;
	if(sample.hasX4Anchor && !sample.present[x4Index])
		return false;
	return std::all_of(
		requestedScaleIndices.begin(),
		requestedScaleIndices.end(),
		[&sample](size_t index)
		{
			return index == 2 && sample.hasX4Anchor ? true : sample.present[index];
		}
	);
}

qint64 Predictor::resourceBytes(const ResourceSample & sample) const
{
	qint64 bytes = 0;
	for(size_t index : requestedScaleIndices)
	{
		if(sample.present[index])
			bytes += sample.bytes[index];
	}
	return bytes;
}

qint64 Predictor::exactMilliseconds(const ResourceSample & sample) const
{
	constexpr size_t x4Index = 2;
	if(std::find(requestedScaleIndices.begin(), requestedScaleIndices.end(), x4Index) == requestedScaleIndices.end())
		return -1;

	qint64 milliseconds = 0;
	for(size_t index : requestedScaleIndices)
	{
		if(sample.present[index])
			milliseconds += sample.milliseconds[index];
	}
	return milliseconds;
}

Workload Predictor::predictWorkload(
	bool animation,
	qint64 pixels,
	int frameCount,
	qint64 sourceBytes,
	qint64 observedBackendNs
) const
{
	Workload workload;
	if(pixels <= 0 || scales.empty())
		return workload;

	const qint64 sourceReadNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::SOURCE_READ)
	);
	const qint64 decodeNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::DECODE_PREPARE)
	);
	const qint64 backendNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::BACKEND)
	);

	qint64 cpuNs = pixels * static_cast<qint64>(decodeNs * timeScales.cpu);
	qint64 gpuNs = observedBackendNs >= 0
		? std::llround(observedBackendNs * timeScales.gpu)
		: pixels * static_cast<qint64>(backendNs * timeScales.gpu) * std::max(1, frameCount);
	qint64 ioNs = pixels * static_cast<qint64>(sourceReadNs * timeScales.io);
	for(int scale : scales)
	{
		const auto scaleIndex = std::find(
			HighResGeneration::supportedScales.begin(),
			HighResGeneration::supportedScales.end(),
			scale
		);
		if(scaleIndex == HighResGeneration::supportedScales.end())
			return workload;
		const size_t index = static_cast<size_t>(
			std::distance(HighResGeneration::supportedScales.begin(), scaleIndex)
		);
		const qint64 bytesPerOutputPixelScaled = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::bytesPerOutputPixel
		);
		const qint64 maskNs = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::maskNsPerPixel
		);
		const qint64 encodeNsScaled = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::encodeNsPerOutputPixel
		);
		const qint64 commitNsScaled = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::commitNsPerOutputPixel
		);
		if(bytesPerOutputPixelScaled < 0 || maskNs < 0 || encodeNsScaled < 0 || commitNsScaled < 0)
			return workload;

		const qint64 outputPixels = pixels * scale * scale;
		workload.bytes += outputPixels * bytesPerOutputPixelScaled / 1000000;
		cpuNs += pixels * static_cast<qint64>(maskNs * timeScales.cpu);
		cpuNs += outputPixels * static_cast<qint64>(encodeNsScaled * timeScales.cpu) / 1000000;
		ioNs += outputPixels * static_cast<qint64>(commitNsScaled * timeScales.io) / 1000000;
	}

	const qint64 frames = std::max(1, frameCount);
	workload.bytes *= frames;
	cpuNs *= frames;
	ioNs *= frames;
	if(animation)
	{
		const qint64 animationDecodeNs = static_cast<qint64>(median(cache.model.animationDecodeNs) * timeScales.cpu);
		const qint64 layoutBytes = std::max<qint64>(0, median(cache.model.layoutBytes));
		const qint64 layoutNs = static_cast<qint64>(std::max<qint64>(0, median(cache.model.layoutNs)) * timeScales.cpu);
		workload.bytes += layoutBytes * static_cast<qint64>(scales.size());
		cpuNs += std::max<qint64>(0, animationDecodeNs) + layoutNs * static_cast<qint64>(scales.size());
	}
	workload.cpuUs = nanosecondsToMicroseconds(cpuNs);
	workload.gpuUs = nanosecondsToMicroseconds(gpuNs);
	workload.ioUs = nanosecondsToMicroseconds(ioNs);
	return workload;
}

Workload Predictor::predictedWorkload(const ResourceSample & sample) const
{
	return predictWorkload(
		sample.animation,
		sample.pixels,
		sample.animation ? std::max(1, static_cast<int>(sample.frameKeys.size())) : 1,
		sample.sourceBytes,
		-1
	);
}

double Predictor::hardwareTimeScale(bool animation, qint64 pixels, int frameCount, qint64 sourceBytes) const
{
	const double fallback = (timeScales.gpu + timeScales.io + timeScales.cpu) / 3.0;
	if(pixels <= 0 || scales.empty())
		return fallback;

	const qint64 sourceReadNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::SOURCE_READ)
	);
	const qint64 decodeNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::DECODE_PREPARE)
	);
	const qint64 backendNs = std::max<qint64>(
		0,
		modelValue(animation, pixels, sourceBytes, frameCount, ESharedModelField::BACKEND)
	);

	double referenceNs = pixels * static_cast<double>(sourceReadNs + decodeNs + backendNs);
	double adjustedNs = pixels * (
		sourceReadNs * timeScales.io
		+ decodeNs * timeScales.cpu
		+ backendNs * timeScales.gpu
	);
	for(int scale : scales)
	{
		const auto scaleIndex = std::find(
			HighResGeneration::supportedScales.begin(),
			HighResGeneration::supportedScales.end(),
			scale
		);
		if(scaleIndex == HighResGeneration::supportedScales.end())
			return fallback;
		const size_t index = static_cast<size_t>(
			std::distance(HighResGeneration::supportedScales.begin(), scaleIndex)
		);
		const qint64 maskNs = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::maskNsPerPixel
		);
		const qint64 encodeNsScaled = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::encodeNsPerOutputPixel
		);
		const qint64 commitNsScaled = scaleModelValue(
			animation,
			pixels,
			sourceBytes,
			frameCount,
			index,
			&ScaleModelBucket::commitNsPerOutputPixel
		);
		if(maskNs < 0 || encodeNsScaled < 0 || commitNsScaled < 0)
			return fallback;

		const qint64 outputPixels = pixels * scale * scale;
		referenceNs += pixels * static_cast<double>(maskNs);
		referenceNs += outputPixels * static_cast<double>(encodeNsScaled + commitNsScaled) / 1000000.0;
		adjustedNs += pixels * maskNs * timeScales.cpu;
		adjustedNs += outputPixels * encodeNsScaled * timeScales.cpu / 1000000.0;
		adjustedNs += outputPixels * commitNsScaled * timeScales.io / 1000000.0;
	}
	return referenceNs > 0 ? adjustedNs / referenceNs : fallback;
}

Workload Predictor::scaleWorkloadTime(Workload workload, qint64 targetUs)
{
	const qint64 predictedUs = workload.totalUs();
	if(targetUs <= 0)
		return workload;
	if(predictedUs <= 0)
	{
		workload.gpuUs = targetUs;
		return workload;
	}
	const double factor = static_cast<double>(targetUs) / predictedUs;
	workload.cpuUs = std::llround(workload.cpuUs * factor);
	workload.gpuUs = std::llround(workload.gpuUs * factor);
	workload.ioUs = std::llround(workload.ioUs * factor);
	const qint64 residual = targetUs - workload.totalUs();
	qint64 * largest = &workload.cpuUs;
	if(workload.gpuUs > *largest)
		largest = &workload.gpuUs;
	if(workload.ioUs > *largest)
		largest = &workload.ioUs;
	*largest = std::max<qint64>(0, *largest + residual);
	return workload;
}

double Predictor::physicalScaleFactor() const
{
	const PhysicalModel & pm = cache.model.physicalModel;
	if(requestedScaleIndices.empty())
		return 1.0;
	size_t maxIdx = 0;
	for(size_t idx : requestedScaleIndices)
		maxIdx = std::max(maxIdx, idx);
	size_t refIdx = 2;
	if(pm.referenceScale == 2)
		refIdx = 0;
	else if(pm.referenceScale == 3)
		refIdx = 1;
	const double refMult = std::max(0.05, pm.scaleTimeMultipliers[refIdx]);
	const double reqMult = std::max(0.05, pm.scaleTimeMultipliers[maxIdx]);
	const double extraDownscales = 0.05 * static_cast<double>(requestedScaleIndices.size() - 1);
	return std::max(0.05, (reqMult / refMult) + extraDownscales);
}

double Predictor::physicalBytesScaleFactor(int scale) const
{
	const PhysicalModel & pm = cache.model.physicalModel;
	const auto indexForScale = [](int value) -> size_t
	{
		if(value == 2)
			return 0;
		if(value == 3)
			return 1;
		return 2;
	};
	const double refMult = std::max(0.05, pm.scaleBytesMultipliers[indexForScale(pm.referenceScale)]);
	const double reqMult = std::max(0.05, pm.scaleBytesMultipliers[indexForScale(scale)]);
	return reqMult / refMult;
}

double Predictor::physicalGpuRatio() const
{
	const PhysicalModel & pm = cache.model.physicalModel;
	if(!pm.applyBenchmarkGpuScale)
		return 1.0;
	return std::clamp(
		timeScales.gpu / std::max(0.05, pm.referenceGpuTimeScale),
		0.1,
		10.0
	);
}

double Predictor::predictPhysicalWallMs(
	EPhysicalRegime regime,
	qint64 pixels,
	int frames,
	int groups,
	qint64 sourceBytes
) const
{
	const PhysicalModel & pm = cache.model.physicalModel;
	const double px5 = static_cast<double>(std::max<qint64>(1, pixels)) / 100000.0;
	const double f = static_cast<double>(std::max(1, frames));
	const double g = static_cast<double>(std::max(1, groups));
	const double sbMb = static_cast<double>(std::max<qint64>(0, sourceBytes)) / 1000000.0;
	double ms = 0.0;
	switch(regime)
	{
	case EPhysicalRegime::IMAGE:
		ms = pm.imageCoef[0] + pm.imageCoef[1] * px5 + pm.imageCoef[2] * px5 * px5;
		break;
	case EPhysicalRegime::ANIM_SINGLE:
		ms = pm.animSingleCoef[0]
			+ pm.animSingleCoef[1] * f
			+ pm.animSingleCoef[2] * (f * px5)
			+ pm.animSingleCoef[3] * (f * px5 * px5);
		break;
	case EPhysicalRegime::ANIM_BATCHED:
		ms = pm.animBatchedCoef[0]
			+ pm.animBatchedCoef[1] * g
			+ pm.animBatchedCoef[2] * f
			+ pm.animBatchedCoef[3] * (g * px5)
			+ pm.animBatchedCoef[4] * (f * px5)
			+ pm.animBatchedCoef[5] * sbMb
			+ pm.animBatchedCoef[6] * std::sqrt(std::max(0.0, f * px5));
		break;
	case EPhysicalRegime::MAPPING:
		ms = pm.mappingCoef[0]
			+ pm.mappingCoef[1] * f
			+ pm.mappingCoef[2] * (f * px5);
		break;
	}
	return std::max(1.0, ms);
}

HighResGeneration::GenerationEstimate Predictor::estimateResourcesPhysical(
	const std::vector<ResourcePath> & selectedResources,
	HighResGeneration::EAlgorithm algorithm,
	const HighResGeneration::EstimateContext & context
) const
{
	const PhysicalModel & pm = cache.model.physicalModel;
	const double scaleFactor = physicalScaleFactor();
	const double gpuRatio = physicalGpuRatio();
	const double timeMultiplier = scaleFactor * gpuRatio;

	HighResGeneration::GenerationEstimate result;
	result.modelProfiles = cache.model.resourceProfiles.size();
	double totalResourceMs = 0.0;
	bool hasNonMappingResource = false;

	for(const ResourcePath & resource : selectedResources)
	{
		if(algorithm == HighResGeneration::EAlgorithm::DIFFBIR && resource.getType() == EResType::ANIMATION)
			continue;
		++result.selectedResources;

		const QString resourceKey = QString::fromStdString(resource.getName());
		const QString profileKey = QStringLiteral("%1|%2")
			.arg(resourceKey.toUpper())
			.arg(static_cast<int>(resource.getType()));
		const auto profile = cache.model.resourceProfiles.constFind(profileKey);
		const auto exact = cache.database.byResource.constFind(resourceKey);

		const bool isAnimationType = resource.getType() == EResType::ANIMATION;
		const bool isMapping = context.mappingTargets != nullptr
			&& context.mappingTargets->contains(resource);
		if(!isMapping)
			hasNonMappingResource = true;

		qint64 pixels = 0;
		int frames = 1;
		int groups = 1;
		qint64 sourceBytes = 0;
		bool knownBatched = false;
		bool hasBatchedHint = false;
		bool profileIsMapping = false;

		if(profile != cache.model.resourceProfiles.constEnd())
		{
			pixels = profile->pixels;
			frames = std::max(1, profile->frames);
			sourceBytes = profile->sourceBytes;
			if(profile->groups > 0)
				groups = profile->groups;
			if(profile->isBatched == 2)
			{
				profileIsMapping = true;
			}
			else if(profile->isBatched >= 0)
			{
				knownBatched = profile->isBatched > 0;
				hasBatchedHint = true;
			}
		}
		else if(exact != cache.database.byResource.constEnd() && exact.value().pixels > 0)
		{
			pixels = exact.value().pixels;
			frames = isAnimationType
				? std::max(1, static_cast<int>(exact.value().frameKeys.size()))
				: 1;
			sourceBytes = exact.value().sourceBytes;
		}
		else
		{
			HighResGeneration::ResourceInfo info;
			if(resolver.inspectResource && resolver.inspectResource(resource, info) && info.dimensions.isValid())
			{
				pixels = static_cast<qint64>(info.dimensions.width()) * info.dimensions.height();
				frames = info.animation ? std::max(1, info.frameCount) : 1;
				sourceBytes = info.byteSize;
			}
			else
			{
				pixels = isAnimationType ? 96 * 96 : 128 * 128;
				frames = isAnimationType ? 16 : 1;
				++result.defaultResources;
			}
		}

		if(isAnimationType)
		{
			result.sourceUnits += frames;
			result.resourceUnits[resource] = frames;
			result.taskCount += 1 + frames + static_cast<qint64>(scales.size());
		}
		else
		{
			++result.sourceUnits;
			result.resourceUnits[resource] = 1;
			++result.taskCount;
		}

		bool isBatched = false;
		if(pm.supportsBatchedAnimations && isAnimationType && !isMapping)
		{
			if(context.resourceAnimations != nullptr)
			{
				const auto animIt = context.resourceAnimations->find(resource);
				if(animIt != context.resourceAnimations->end())
					isBatched = animIt->second;
				else if(hasBatchedHint)
					isBatched = knownBatched;
			}
			else if(hasBatchedHint)
			{
				isBatched = knownBatched;
			}
		}

		EPhysicalRegime regime = EPhysicalRegime::IMAGE;
		if(isMapping)
			regime = EPhysicalRegime::MAPPING;
		else if(isAnimationType)
			regime = isBatched ? EPhysicalRegime::ANIM_BATCHED : EPhysicalRegime::ANIM_SINGLE;

		if(regime == EPhysicalRegime::ANIM_BATCHED && (profile == cache.model.resourceProfiles.constEnd() || profile->groups <= 0))
		{
			groups = std::max(1, static_cast<int>(std::lround(frames / pm.defaultFramesPerGroup)));
		}

		double wallMs = 0.0;
		const bool profileRegimeCompatible =
			profile != cache.model.resourceProfiles.constEnd()
			&& (isMapping ? profileIsMapping : !profileIsMapping)
			&& (!isAnimationType || isMapping || !pm.supportsBatchedAnimations || !hasBatchedHint || knownBatched == isBatched);
		const bool profileMatchesRegime =
			profileRegimeCompatible && profile->observedWallMs > 0;
		if(exact != cache.database.byResource.constEnd() && resourceComplete(exact.value()))
		{
			const qint64 exactMs = exactMilliseconds(exact.value());
			if(exactMs > 0)
			{
				wallMs = static_cast<double>(exactMs);
				++result.exactResources;
			}
		}
		if(wallMs <= 0.0)
		{
			if(profileMatchesRegime)
			{
				wallMs = static_cast<double>(profile->observedWallMs) * timeMultiplier;
				++result.exactResources;
			}
			else
			{
				wallMs = predictPhysicalWallMs(regime, pixels, frames, groups, sourceBytes) * timeMultiplier;
				++result.fallbackResources;
			}
		}

		const double bpp = pm.outputBytesPerOutputPixel[static_cast<size_t>(regime)];
		const double refScaleSq = static_cast<double>(pm.referenceScale * pm.referenceScale);
		const bool useObservedBytes =
			profile != cache.model.resourceProfiles.constEnd()
			&& profile->observedBytes > 0
			&& (isMapping ? profileIsMapping : !profileIsMapping);
		qint64 resourceBytes = 0;
		for(int scale : scales)
		{
			const double bytesScaleMult = physicalBytesScaleFactor(scale);
			if(useObservedBytes)
			{
				const double pixelRatio = static_cast<double>(scale * scale) / refScaleSq;
				resourceBytes += std::llround(
					static_cast<double>(profile->observedBytes) * pixelRatio * bytesScaleMult
				);
			}
			else
			{
				const double outPixels = static_cast<double>(pixels) * frames * scale * scale;
				resourceBytes += std::llround(outPixels * bpp * bytesScaleMult);
			}
		}
		if(exact != cache.database.byResource.constEnd() && resourceComplete(exact.value()))
		{
			const qint64 observedBytes = this->resourceBytes(exact.value());
			if(observedBytes > 0)
				resourceBytes = observedBytes;
		}

		Workload workload;
		workload.gpuUs = std::max<qint64>(1000, std::llround(wallMs * 1000.0));
		workload.bytes = std::max<qint64>(0, resourceBytes);
		result.totalWorkload += workload;
		result.resourceWorkloads[resource] = workload;
		result.estimatedBytes += workload.bytes;
		totalResourceMs += wallMs;
	}

	if(result.selectedResources > 0)
	{
		const double estimatedMb = static_cast<double>(result.estimatedBytes) / (1024.0 * 1024.0);
		const qint64 refineImages = std::max<qint64>(0, context.refineImageCount);
		const qint64 refineFrames = std::max<qint64>(0, context.refineFrameCount);
		const double startupMs = (!hasNonMappingResource && pm.mappingBatchStartupMs >= 0.0)
			? pm.mappingBatchStartupMs
			: pm.batchStartupMs;
		const double zipMs =
			static_cast<double>(std::max<qint64>(0, context.packedCategoryCount)) * pm.zipOverheadMs
			+ estimatedMb * pm.zipMsPerMb;
		const double refineMs = (refineImages + refineFrames > 0 ? pm.refineStartupMs : 0.0)
			+ static_cast<double>(refineImages) * pm.refineImageMs
			+ static_cast<double>(refineFrames) * pm.refineFrameMs;
		result.estimatedStartupMs = std::max<qint64>(0, std::llround(startupMs));
		result.estimatedZipMs = std::max<qint64>(0, std::llround(zipMs));
		result.estimatedRefineMs = std::max<qint64>(0, std::llround(refineMs));
		result.estimatedMs = std::max<qint64>(1, std::llround(totalResourceMs + startupMs + zipMs + refineMs));
	}
	return result;
}

HighResGeneration::GenerationEstimate Predictor::estimateResources(
	const std::vector<ResourcePath> & selectedResources,
	HighResGeneration::EAlgorithm algorithm,
	bool multithreaded,
	const HighResGeneration::EstimateContext & context
) const
{
	if(cache.model.physicalModel.enabled)
		return estimateResourcesPhysical(selectedResources, algorithm, context);
	QHash<QString, qint64> bytesByCategory;
	QHash<QString, qint64> millisecondsByCategory;
	QHash<QString, Workload> workloadByCategory;
	QHash<QString, int> categoryResourceCount;
	QHash<QString, int> categoryTimingResourceCount;
	for(const ResourceSample & sample : cache.database.byResource)
	{
		if(!resourceComplete(sample))
			continue;

		const qint64 bytes = resourceBytes(sample);
		const qint64 exactMs = exactMilliseconds(sample);
		const int frameCount = sample.animation ? std::max(1, static_cast<int>(sample.frameKeys.size())) : 1;
		const qint64 milliseconds = exactMs >= 0
			? std::llround(exactMs * hardwareTimeScale(sample.animation, sample.pixels, frameCount, sample.sourceBytes))
			: (predictedWorkload(sample).totalUs() + 500) / 1000;
		bytesByCategory[sample.category] += bytes;
		millisecondsByCategory[sample.category] += milliseconds;
		if(sample.pixels > 0)
			workloadByCategory[sample.category] += predictedWorkload(sample);
		++categoryResourceCount[sample.category];
		if(milliseconds > 0)
			++categoryTimingResourceCount[sample.category];
	}

	HighResGeneration::GenerationEstimate result;
	result.modelProfiles = cache.model.resourceProfiles.size();
	const int workerCount = pipelineWorkerCount(multithreaded);
	const auto registerWorkload = [&result](const ResourcePath & resource, const Workload & workload)
	{
		if(workload.totalUs() <= 0 && workload.bytes <= 0)
			return;
		result.totalWorkload += workload;
		result.resourceWorkloads[resource] = workload;
	};

	for(const ResourcePath & resource : selectedResources)
	{
		if(algorithm == HighResGeneration::EAlgorithm::DIFFBIR && resource.getType() == EResType::ANIMATION)
			continue;
		++result.selectedResources;

		const QString resourceKey = QString::fromStdString(resource.getName());
		const auto exact = cache.database.byResource.constFind(resourceKey);
		const QString profileKey = QStringLiteral("%1|%2")
			.arg(resourceKey.toUpper())
			.arg(static_cast<int>(resource.getType()));
		const auto profile = cache.model.resourceProfiles.constFind(profileKey);
		HighResGeneration::ResourceInfo info;
		bool inspected = false;
		if(resource.getType() == EResType::ANIMATION)
		{
			int frameCount = 1;
			if(exact != cache.database.byResource.end() && !exact.value().frameKeys.isEmpty())
				frameCount = std::max(1, static_cast<int>(exact.value().frameKeys.size()));
			else if(profile != cache.model.resourceProfiles.constEnd())
				frameCount = profile->frames;
			else
			{
				inspected = resolver.inspectResource && resolver.inspectResource(resource, info) && info.dimensions.isValid();
				if(inspected && info.frameCount > 0)
					frameCount = info.frameCount;
			}
			result.sourceUnits += frameCount;
			result.resourceUnits[resource] = frameCount;
			result.taskCount += 1 + frameCount + static_cast<qint64>(scales.size());
		}
		else
		{
			++result.sourceUnits;
			result.resourceUnits[resource] = 1;
			++result.taskCount;
		}

		if(exact != cache.database.byResource.end() && resourceComplete(exact.value()))
		{
			const qint64 bytes = resourceBytes(exact.value());
			const qint64 exactMs = exactMilliseconds(exact.value());
			Workload workload = predictedWorkload(exact.value());
			if(exactMs >= 0)
				workload = scaleWorkloadTime(workload, exactMs * 1000);
			workload.bytes = bytes;
			registerWorkload(resource, workload);
			result.estimatedBytes += bytes;
			++result.exactResources;
			continue;
		}

		++result.fallbackResources;
		if(exact != cache.database.byResource.end())
		{
			const Workload workload = predictedWorkload(exact.value());
			if(workload.totalUs() > 0)
			{
				result.estimatedBytes += workload.bytes;
				registerWorkload(resource, workload);
				continue;
			}
		}

		if(profile != cache.model.resourceProfiles.constEnd())
		{
			const bool animation = resource.getType() == EResType::ANIMATION;
			const Workload workload = predictWorkload(
				animation,
				profile->pixels,
				profile->frames,
				profile->sourceBytes,
				profile->backendNs
			);
			if(workload.totalUs() > 0)
			{
				result.estimatedBytes += workload.bytes;
				registerWorkload(resource, workload);
				continue;
			}
		}

		if(!inspected)
			inspected = resolver.inspectResource && resolver.inspectResource(resource, info) && info.dimensions.isValid();
		if(inspected)
		{
			const qint64 pixels = static_cast<qint64>(info.dimensions.width()) * info.dimensions.height();
			const int frameCount = info.animation ? std::max(1, info.frameCount) : 1;
			const Workload workload = predictWorkload(info.animation, pixels, frameCount, info.byteSize, -1);
			if(workload.totalUs() > 0)
			{
				result.estimatedBytes += workload.bytes;
				registerWorkload(resource, workload);
				continue;
			}
		}

		const auto categoryForResource = resolver.categoryForResource
			? resolver.categoryForResource(resource)
			: HighResGeneration::EResourceCategory::UNKNOWN;
		const QString category = resolver.categoryKey
			? resolver.categoryKey(categoryForResource)
			: QString();
		const int resourceCount = categoryResourceCount.value(category, 0);
		const int timingCount = categoryTimingResourceCount.value(category, 0);
		qint64 fallbackBytes = 0;
		qint64 fallbackMs = 0;
		Workload workload;
		if(resourceCount > 0)
		{
			fallbackBytes = bytesByCategory.value(category, 0) / resourceCount;
			if(timingCount > 0)
				fallbackMs = millisecondsByCategory.value(category, 0) / timingCount;
			else
			{
				fallbackMs = std::llround(
					(resource.getType() == EResType::ANIMATION ? 1500 : 150) * timeScales.gpu
				);
			}
			const Workload categoryWorkload = workloadByCategory.value(category);
			workload.cpuUs = categoryWorkload.cpuUs / resourceCount;
			workload.gpuUs = categoryWorkload.gpuUs / resourceCount;
			workload.ioUs = categoryWorkload.ioUs / resourceCount;
		}
		else
		{
			const bool animation = resource.getType() == EResType::ANIMATION;
			workload = predictWorkload(animation, animation ? 96 * 96 : 128 * 128, animation ? 16 : 1, 0, -1);
			if(workload.totalUs() > 0)
			{
				fallbackBytes = workload.bytes;
				fallbackMs = (workload.totalUs() + 500) / 1000;
			}
			else
			{
				fallbackBytes = animation ? 4ll * 1024 * 1024 : 512ll * 1024;
				fallbackMs = std::llround((animation ? 1500 : 150) * timeScales.gpu);
			}
			++result.defaultResources;
		}
		if(workload.totalUs() <= 0 && fallbackMs > 0)
			workload.gpuUs = fallbackMs * 1000;
		else
			workload = scaleWorkloadTime(workload, fallbackMs * 1000);
		workload.bytes = fallbackBytes;
		registerWorkload(resource, workload);
		result.estimatedBytes += fallbackBytes;
	}

	result.estimatedBytes = std::llround(
		result.estimatedBytes * cache.model.outputSizeCorrection
	);
	const qint64 wallTimeUs = std::llround(
		pipelineWallTimeUs(result.totalWorkload, workerCount)
			* cache.model.wallTimeCorrection
	);
	result.estimatedMs = (wallTimeUs + 500) / 1000;
	return result;
}
}
