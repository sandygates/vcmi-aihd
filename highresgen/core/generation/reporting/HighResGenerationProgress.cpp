/*
 * HighResGenerationProgress.cpp, part of VCMI engine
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

namespace
{
constexpr int minimumSpeedupSamples = 100;

struct CalibrationTiming
{
	qint64 sourceReadNs = -1;
	qint64 decodeNs = -1;
	qint64 backendNs = -1;
	std::array<qint64, 3> maskNs = {-1, -1, -1};
	std::array<qint64, 3> encodeNs = {-1, -1, -1};
	std::array<qint64, 3> commitNs = {-1, -1, -1};
};

struct CalibrationCoefficients
{
	std::array<CalibrationTiming, 5> image;
	std::array<CalibrationTiming, 5> frame;
	bool valid = false;
};

const CalibrationCoefficients & calibrationCoefficients()
{
	static const CalibrationCoefficients coefficients = []()
	{
		CalibrationCoefficients result;
		QFile file(estimationModelPath(QStringLiteral("realesrgan")));
		if(!file.open(QIODevice::ReadOnly))
			return result;
		const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
		const auto loadBuckets = [](const QJsonArray & array, std::array<CalibrationTiming, 5> & target)
		{
			if(array.size() != 5)
				return false;
			for(int index = 0; index < 5; ++index)
			{
				const QJsonObject bucket = array[index].toObject();
				target[index].sourceReadNs = static_cast<qint64>(bucket.value("sourceReadNsPerPixel").toDouble(-1));
				target[index].decodeNs = static_cast<qint64>(bucket.value("decodePrepareNsPerPixel").toDouble(-1));
				target[index].backendNs = static_cast<qint64>(bucket.value("backendNsPerPixel").toDouble(-1));
				const QJsonArray scaleModels = bucket.value("scales").toArray();
				if(scaleModels.isEmpty())
				{
					const qint64 maskNs = static_cast<qint64>(bucket.value("maskNsPerPixel").toDouble(-1));
					const qint64 encodeNs = static_cast<qint64>(bucket.value("encodeNsPerOutputPixel").toDouble(-1));
					const qint64 commitNs = static_cast<qint64>(bucket.value("commitNsPerOutputPixel").toDouble(-1));
					target[index].maskNs.fill(maskNs);
					target[index].encodeNs.fill(encodeNs);
					target[index].commitNs.fill(commitNs);
					continue;
				}
				if(scaleModels.size() != 3)
					return false;
				for(int scaleIndex = 0; scaleIndex < 3; ++scaleIndex)
				{
					const QJsonObject scaleModel = scaleModels[scaleIndex].toObject();
					if(scaleModel.value("scale").toInt() != HighResModGenerator::supportedScales[scaleIndex])
						return false;
					target[index].maskNs[scaleIndex] = static_cast<qint64>(scaleModel.value("maskNsPerPixel").toDouble(-1));
					target[index].encodeNs[scaleIndex] = static_cast<qint64>(scaleModel.value("encodeNsPerOutputPixel").toDouble(-1));
					target[index].commitNs[scaleIndex] = static_cast<qint64>(scaleModel.value("commitNsPerOutputPixel").toDouble(-1));
				}
			}
			return true;
		};
		result.valid = loadBuckets(root.value("imageBuckets").toArray(), result.image)
			&& loadBuckets(root.value("frameBuckets").toArray(), result.frame);
		return result;
	}();
	return coefficients;
}

int calibrationBucketIndex(qint64 pixels)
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

struct MemorySnapshot
{
	qint64 totalBytes = 0;
	qint64 availableBytes = 0;
};

MemorySnapshot systemMemory()
{
	MemorySnapshot result;
#if defined(_WIN32)
	MEMORYSTATUSEX status = {};
	status.dwLength = sizeof(status);
	if(GlobalMemoryStatusEx(&status))
	{
		result.totalBytes = static_cast<qint64>(status.ullTotalPhys);
		result.availableBytes = static_cast<qint64>(status.ullAvailPhys);
	}
#elif defined(__linux__)
	struct sysinfo status = {};
	if(sysinfo(&status) == 0)
	{
		const qint64 unit = status.mem_unit;
		result.totalBytes = static_cast<qint64>(status.totalram) * unit;
		result.availableBytes = static_cast<qint64>(status.freeram) * unit;
	}
#elif defined(__APPLE__)
	size_t size = sizeof(result.totalBytes);
	sysctlbyname("hw.memsize", &result.totalBytes, &size, nullptr, 0);
#endif
	return result;
}

QString gpuNameFromLog(const QString & log)
{
	for(const QString & line : log.split('\n'))
	{
		const QString trimmed = line.trimmed();
		if(!trimmed.startsWith('['))
			continue;
		const int closing = trimmed.indexOf(']');
		if(closing <= 1)
			continue;
		const QString device = trimmed.mid(1, closing - 1).trimmed();
		const int separator = device.indexOf(' ');
		if(separator <= 0)
			continue;
		bool numeric = false;
		device.left(separator).toInt(&numeric);
		if(!numeric)
			continue;
		const QString name = device.mid(separator + 1).trimmed();
		if(!name.isEmpty())
			return name;
	}
	return {};
}
}

void HighResModGenerator::refreshHardwareProfile()
{
	const MemorySnapshot memory = systemMemory();
	hardwareProfile.cpuThreads = std::max(1, QThread::idealThreadCount());
	hardwareProfile.memoryTotalBytes = memory.totalBytes;
	hardwareProfile.memoryAvailableBytes = memory.availableBytes;

	const QStorageInfo storage(pathToQString(VCMIDirs::get().userCachePath()));
	if(storage.isValid())
		hardwareProfile.diskFreeBytes = storage.bytesAvailable();
}

void HighResModGenerator::updateBackendGpu()
{
	const QString gpuName = gpuNameFromLog(processLog);
	if(!gpuName.isEmpty())
		hardwareProfile.gpuName = gpuName;
}

void HighResModGenerator::logHardwareProfile(const QString & phase)
{
	appendGenerationTextLog(
		QStringLiteral(
			"  PROFILE phase=%1 cpu_threads=%2 memory_total_bytes=%3 memory_available_bytes=%4 "
			"disk_free_bytes=%5 gpu=%6"
		)
			.arg(phase)
			.arg(hardwareProfile.cpuThreads)
			.arg(hardwareProfile.memoryTotalBytes)
			.arg(hardwareProfile.memoryAvailableBytes)
			.arg(hardwareProfile.diskFreeBytes)
			.arg(hardwareProfile.gpuName.isEmpty() ? QStringLiteral("unknown") : csvField(hardwareProfile.gpuName))
	);
}

void HighResModGenerator::emitProgress(int percent, const QString & status, double effectivePercent)
{
	const double sampledProgress = std::clamp(effectivePercent >= 0.0 ? effectivePercent : percent, 0.0, 100.0);
	lastEffectiveProgress = std::max(lastEffectiveProgress, sampledProgress);
	lastProgress = percent;
	lastProgressStatus = status;

	qint64 remaining = -1;
	if(overallTimer.isValid())
	{
		const qint64 elapsed = overallTimer.elapsed();
		if(recentProgress.empty()
			|| lastEffectiveProgress > recentProgress.last().second + 0.0001
			|| elapsed - recentProgress.last().first >= 1000)
			recentProgress.enqueue({elapsed, lastEffectiveProgress});
		while(!recentProgress.empty() && elapsed - recentProgress.head().first > 300000)
			recentProgress.dequeue();
	}
	remaining = updateRemainingEstimate(lastEffectiveProgress);
	if(activeGenerationPhase == QStringLiteral("generate")
		&& sampledWorkloadCount >= minimumSpeedupSamples
		&& expectedTotalMs > 0
		&& preparePhaseTimer.isValid()
		&& remaining >= 0)
	{
		const qint64 projectedTotalMs = std::max<qint64>(
			1,
			preparePhaseTimer.elapsed() + remaining
		);
		const double measuredOverallSpeedup = std::clamp(
			static_cast<double>(expectedTotalMs) / projectedTotalMs,
			0.1,
			10.0
		);
		overallSpeedup = overallSpeedup > 0
			? (overallSpeedup * 2.0 + measuredOverallSpeedup) / 3.0
			: measuredOverallSpeedup;
		if(!overallSpeedupMeasured)
		{
			overallSpeedupMeasured = true;
			appendGenerationTextLog(
				QStringLiteral(
					"  SPEEDUP-MEASURED samples=%1 speedup=%2 projected_total_ms=%3"
				)
					.arg(sampledWorkloadCount)
					.arg(QString::number(overallSpeedup, 'f', 3))
					.arg(projectedTotalMs)
			);
		}
	}
	emit progress(percent, statusWithSpeedup(status));
	emit progressDetails(directCompletedSteps, directTotalSteps, remaining, overallSpeedup);
}

void HighResModGenerator::subtractWorkload(const Workload & workload)
{
	remainingWorkload.cpuUs = std::max<qint64>(0, remainingWorkload.cpuUs - workload.cpuUs);
	remainingWorkload.gpuUs = std::max<qint64>(0, remainingWorkload.gpuUs - workload.gpuUs);
	remainingWorkload.ioUs = std::max<qint64>(0, remainingWorkload.ioUs - workload.ioUs);
	remainingWorkload.bytes = std::max<qint64>(0, remainingWorkload.bytes - workload.bytes);
}

void HighResModGenerator::recordActualWorkload(const Workload & planned, const Workload & actual)
{
	currentResourceActualWorkload += actual;
	currentResourcePlannedWorkload += planned;
}

void HighResModGenerator::completeWorkloadResource()
{
	if(currentResourceActualWorkload.totalUs() > 0)
	{
		++sampledWorkloadCount;
		workloadCalibrationSamples.enqueue({currentResourcePlannedWorkload, currentResourceActualWorkload});
		while(workloadCalibrationSamples.size() > 300)
			workloadCalibrationSamples.dequeue();
	}
	currentResourcePlannedWorkload = {};
	currentResourceActualWorkload = {};

	++workloadCalibrationResourcesSinceUpdate;
	if(workloadCalibrationResourcesSinceUpdate >= 100)
		applyWorkloadCorrections();
}

void HighResModGenerator::applyWorkloadCorrections()
{
	Workload planned;
	Workload actual;
	for(const auto & sample : workloadCalibrationSamples)
	{
		planned += sample.first;
		actual += sample.second;
	}
	const auto updateCorrection = [](double & correction, qint64 actualUs, qint64 plannedUs)
	{
		if(actualUs <= 0 || plannedUs <= 0)
			return;
		const double observed = std::clamp(static_cast<double>(actualUs) / plannedUs, 0.1, 10.0);
		correction = std::clamp(correction * 0.75 + observed * 0.25, 0.1, 10.0);
	};
	updateCorrection(cpuWorkCorrection, actual.cpuUs, planned.cpuUs);
	updateCorrection(gpuWorkCorrection, actual.gpuUs, planned.gpuUs);
	updateCorrection(ioWorkCorrection, actual.ioUs, planned.ioUs);
	appendGenerationTextLog(
		QStringLiteral("  WORKLOAD-CALIBRATION completed=%1 samples=%2 cpu_speed=%3 gpu_speed=%4 io_speed=%5")
			.arg(workloadCalibrationResourcesSinceUpdate)
			.arg(workloadCalibrationSamples.size())
			.arg(QString::number(speedFromTimeScale(cpuWorkCorrection), 'f', 4))
			.arg(QString::number(speedFromTimeScale(gpuWorkCorrection), 'f', 4))
			.arg(QString::number(speedFromTimeScale(ioWorkCorrection), 'f', 4))
	);
	workloadCalibrationResourcesSinceUpdate = 0;
	if(lastProgress > 0 && lastProgress < 100)
		emitProgress(lastProgress, lastProgressStatus, lastEffectiveProgress);
}

qint64 HighResModGenerator::updateRemainingEstimate(double effectivePercent)
{
	if(lastProgress >= 100 || effectivePercent >= 99.999)
	{
		smoothedEtaMs = -1;
		return -1;
	}
	if(currentOptions.multithreaded && sampledWorkloadCount < minimumSpeedupSamples)
	{
		smoothedEtaMs = -1;
		return -1;
	}

	const qint64 now = overallTimer.isValid() ? overallTimer.elapsed() : 0;
	qint64 workloadEta = -1;
	if(plannedTotalWorkload.totalUs() > 0)
	{
		Workload adjusted = remainingWorkload;
		adjusted.cpuUs = std::llround(adjusted.cpuUs * cpuWorkCorrection);
		adjusted.gpuUs = std::llround(adjusted.gpuUs * gpuWorkCorrection);
		adjusted.ioUs = std::llround(adjusted.ioUs * ioWorkCorrection);
		workloadEta = std::max<qint64>(
			0,
			std::llround(pipelineWallTimeUs(adjusted, generationThreadCount) / 1000.0)
		);
	}

	qint64 observed = -1;
	if(recentProgress.size() >= 3)
	{
		const qint64 baseTime = recentProgress.head().first;
		const double baseProgress = recentProgress.head().second;
		double sumTime = 0.0;
		double sumProgress = 0.0;
		double sumTimeSquared = 0.0;
		double sumTimeProgress = 0.0;
		for(const auto & sample : recentProgress)
		{
			const double time = static_cast<double>(sample.first - baseTime);
			const double progress = sample.second - baseProgress;
			sumTime += time;
			sumProgress += progress;
			sumTimeSquared += time * time;
			sumTimeProgress += time * progress;
		}
		const double count = static_cast<double>(recentProgress.size());
		const double denominator = count * sumTimeSquared - sumTime * sumTime;
		if(denominator > 0.0)
		{
			const double progressPerMs = (count * sumTimeProgress - sumTime * sumProgress) / denominator;
			if(progressPerMs > 0.0)
				observed = static_cast<qint64>((100.0 - effectivePercent) / progressPerMs);
		}
	}

	qint64 historical = -1;
	if(expectedTotalMs > 0 && effectivePercent > 0.0)
		historical = static_cast<qint64>(expectedTotalMs * (100.0 - effectivePercent) / 100.0);

	qint64 candidate = -1;
	if(workloadEta >= 0 && observed > 0)
	{
		const double observedWeight = std::clamp((now - 30000.0) / 300000.0, 0.0, 0.5);
		candidate = static_cast<qint64>(workloadEta * (1.0 - observedWeight) + observed * observedWeight);
	}
	else if(workloadEta >= 0)
		candidate = workloadEta;
	else if(observed > 0 && historical > 0)
	{
		const double observedWeight = std::clamp(now / 30000.0, 0.25, 0.85);
		candidate = static_cast<qint64>(historical * (1.0 - observedWeight) + observed * observedWeight);
	}
	else if(observed > 0)
		candidate = observed;
	else if(historical > 0)
		candidate = historical;

	if(candidate <= 0)
	{
		if(smoothedEtaMs > 0)
			smoothedEtaMs = std::max<qint64>(0, smoothedEtaMs - std::max<qint64>(0, now - lastEtaUpdateMs));
		lastEtaUpdateMs = now;
		return smoothedEtaMs;
	}

	candidate = std::max<qint64>(0, candidate);
	if(smoothedEtaMs > 0)
	{
		candidate = std::clamp(candidate, smoothedEtaMs * 3 / 4, smoothedEtaMs * 5 / 4);
		candidate = (smoothedEtaMs * 4 + candidate) / 5;
	}
	smoothedEtaMs = candidate;
	lastEtaUpdateMs = now;
	return smoothedEtaMs;
}

QString HighResModGenerator::statusWithSpeedup(const QString & status) const
{
	QString result = status;
	if(overallSpeedup > 0)
	{
		result = tr("%1 | overall acceleration %2x")
					 .arg(result)
					 .arg(QString::number(overallSpeedup, 'f', 2));
	}
	return result;
}

void HighResModGenerator::updateHistoricalProjection()
{
	historicalTotalMs = -1;
	if(timingStats.empty() || preparedImages.empty())
		return;

	qint64 total = overallTimer.elapsed();
	for(int scale : selectedScales)
	{
		const qint64 backend = estimatePhaseMs(scale, &TimingStats::backendMs);
		const qint64 finalize = estimatePhaseMs(scale, &TimingStats::finalizeMs);
		if(backend < 0 || finalize < 0)
			return;
		total += backend + finalize;
	}
	historicalTotalMs = total;
}

qint64 HighResModGenerator::estimatePhaseMs(int scale, qint64 TimingStats::*phase) const
{
	const QString prefix = QStringLiteral("%1|%2|").arg(algorithmKey(currentOptions.algorithm)).arg(scale);
	TimingStats global;
	QMap<QString, TimingStats> byBucket;

	for(auto it = timingStats.begin(); it != timingStats.end(); ++it)
	{
		if(!it.key().startsWith(prefix))
			continue;

		const TimingStats & source = it.value();
		const QString bucket = it.key().section('|', 3, 3);
		TimingStats & bucketStats = byBucket[bucket];
		const auto add = [&source](TimingStats & target)
		{
			target.items += source.items;
			target.pixels += source.pixels;
			target.prepareMs += source.prepareMs;
			target.sourceReadMs += source.sourceReadMs;
			target.sourceDecodeMs += source.sourceDecodeMs;
			target.prepareCpuMs += source.prepareCpuMs;
			target.inputWriteMs += source.inputWriteMs;
			target.backendMs += source.backendMs;
			target.backendReadMs += source.backendReadMs;
			target.finalizeMs += source.finalizeMs;
			target.resizeMs += source.resizeMs;
			target.maskMs += source.maskMs;
			target.encodeMs += source.encodeMs;
			target.commitMs += source.commitMs;
		};
		add(bucketStats);
		add(global);
	}

	if(global.items == 0 || global.pixels == 0)
		return -1;

	qint64 total = 0;
	for(const PreparedImage & item : preparedImages)
	{
		const QString key = timingKey(currentOptions.algorithm, scale, item.category, item.pixelCount);
		const auto exactStats = timingStats.constFind(key);
		const TimingStats * source = exactStats != timingStats.end() ? &exactStats.value() : nullptr;
		const QString bucket = sizeBucket(item.pixelCount);
		if(!source && byBucket.contains(bucket))
			source = &byBucket[bucket];
		if(!source)
			source = &global;

		if(source->pixels > 0)
			total += static_cast<qint64>(source->*phase) * item.pixelCount / source->pixels;
		else if(source->items > 0)
			total += static_cast<qint64>(source->*phase) / source->items;
	}
	return total;
}

void HighResModGenerator::calibrateTimeScales(
	bool animation,
	qint64 pixels,
	int scale,
	qint64 sourceReadNs,
	qint64 decodeNs,
	qint64 backendNs,
	qint64 maskNs,
	qint64 encodeNs,
	qint64 commitNs
)
{
	const CalibrationCoefficients & references = calibrationCoefficients();
	if(!references.valid || pixels <= 0 || scale <= 0)
		return;

	const CalibrationTiming & reference = animation
		? references.frame[calibrationBucketIndex(pixels)]
		: references.image[calibrationBucketIndex(pixels)];
	const auto scaleIndex = std::find(HighResModGenerator::supportedScales.begin(), HighResModGenerator::supportedScales.end(), scale);
	if(scaleIndex == HighResModGenerator::supportedScales.end())
		return;
	const size_t index = static_cast<size_t>(std::distance(HighResModGenerator::supportedScales.begin(), scaleIndex));
	const qint64 outputPixels = pixels * scale * scale;
	const auto accumulate = [](double & sum, int & count, double sample)
	{
		if(sample <= 0)
			return;
		sample = std::clamp(sample, 0.25, 4.0);
		sum += sample;
		++count;
	};

	if(backendNs > 0 && reference.backendNs > 0)
		accumulate(
			calibrationGpuRatioSum,
			calibrationGpuRatioCount,
			static_cast<double>(backendNs) / pixels / reference.backendNs
		);

	if(decodeNs >= 0 && maskNs >= 0 && encodeNs >= 0)
	{
		const double referenceNs = pixels * static_cast<double>(
			std::max<qint64>(0, reference.decodeNs) + std::max<qint64>(0, reference.maskNs[index])
		) + outputPixels * std::max<qint64>(0, reference.encodeNs[index]) / 1000000.0;
		const double actualNs = decodeNs + maskNs + encodeNs;
		if(referenceNs > 0)
			accumulate(calibrationCpuRatioSum, calibrationCpuRatioCount, actualNs / referenceNs);
	}

	if(sourceReadNs >= 0 && commitNs >= 0)
	{
		const double referenceNs = pixels * std::max<qint64>(0, reference.sourceReadNs)
			+ outputPixels * std::max<qint64>(0, reference.commitNs[index]) / 1000000.0;
		const double actualNs = sourceReadNs + commitNs;
		if(referenceNs > 0)
			accumulate(calibrationIoRatioSum, calibrationIoRatioCount, actualNs / referenceNs);
	}

	++calibrationSampleCount;
	if(calibrationSampleCount % 1000 != 0)
		return;

	const auto applyBatch = [](std::atomic<double> & target, double sum, int count)
	{
		if(count <= 0)
			return;
		const double sample = sum / count;
		const double previous = target.load();
		target.store(std::clamp(previous * 0.5 + sample * 0.5, 0.1, 10.0));
	};
	applyBatch(gpuTimeScale, calibrationGpuRatioSum, calibrationGpuRatioCount);
	applyBatch(ioTimeScale, calibrationIoRatioSum, calibrationIoRatioCount);
	applyBatch(cpuTimeScale, calibrationCpuRatioSum, calibrationCpuRatioCount);
	calibrationGpuRatioSum = 0.0;
	calibrationIoRatioSum = 0.0;
	calibrationCpuRatioSum = 0.0;
	calibrationGpuRatioCount = 0;
	calibrationIoRatioCount = 0;
	calibrationCpuRatioCount = 0;

	const double gpuSpeed = speedFromTimeScale(gpuTimeScale.load());
	const double ioSpeed = speedFromTimeScale(ioTimeScale.load());
	const double cpuSpeed = speedFromTimeScale(cpuTimeScale.load());
	emit calibrationUpdated(gpuSpeed, ioSpeed, cpuSpeed);
	appendGenerationTextLog(
		QStringLiteral("  CALIBRATION samples=%1 gpu_speed=%2 io_speed=%3 cpu_speed=%4")
			.arg(calibrationSampleCount)
			.arg(QString::number(gpuSpeed, 'f', 4))
			.arg(QString::number(ioSpeed, 'f', 4))
			.arg(QString::number(cpuSpeed, 'f', 4))
	);
}
