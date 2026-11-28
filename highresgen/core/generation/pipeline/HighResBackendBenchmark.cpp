/*
 * HighResBackendBenchmark.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../HighResModGenerator.h"
#include "../internal/HighResGenerationInternal.h"

#include "../../../../lib/VCMIDirs.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <vector>

using namespace HighResGenerationInternal;

void HighResModGenerator::benchmark(const QString & backendPath)
{
#if defined(VCMI_INPROCESS_REALESRGAN)
	const ScopedAtomicFlag busyGuard(backgroundBusy);
	QElapsedTimer benchmarkTimer;
	benchmarkTimer.start();
	const auto failBenchmark = [this, &benchmarkTimer](const QString & message)
	{
		appendGenerationTextLog(
			QStringLiteral("  BENCHMARK status=failed elapsed_ms=%1 error=%2")
				.arg(QString::number(benchmarkTimer.nsecsElapsed() / 1000000.0, 'f', 3))
				.arg(csvField(message))
		);
		emit benchmarkFailed(message);
	};
	const auto canceled = [this, &failBenchmark]()
	{
		if(!cancelRequested.load())
			return false;
		failBenchmark(tr("Canceled."));
		return true;
	};
	if(canceled())
		return;
	if(running.load() || realEsrganPool.empty())
	{
		failBenchmark(tr("Cannot benchmark while generation is running."));
		return;
	}

	const QString modelPath = estimationModelPath(QStringLiteral("realesrgan"));
	QFile configFile(modelPath);
	if(!configFile.open(QIODevice::ReadOnly))
	{
		failBenchmark(tr("The estimation model was not found."));
		return;
	}
	const QJsonObject root = QJsonDocument::fromJson(configFile.readAll()).object();
	const QJsonObject benchmarkConfig = root.value("benchmark").toObject();
	const auto clampedScale = [](double measured, double reference, double maximum)
	{
		if(measured <= 0 || reference <= 0)
			return 1.0;
		return std::clamp(measured / reference, 0.1, maximum);
	};
	const QJsonObject gpuConfig = benchmarkConfig.value("gpu").toObject();
	const qint64 referenceGpuNsPerPixel = static_cast<qint64>(
		gpuConfig.value("referenceNsPerPixel").toDouble(-1)
	);
	const int benchmarkWidth = gpuConfig.value("sourceWidth").toInt(128);
	const int benchmarkHeight = gpuConfig.value("sourceHeight").toInt(128);
	if(referenceGpuNsPerPixel <= 0 || benchmarkWidth <= 0 || benchmarkHeight <= 0)
	{
		failBenchmark(tr("The GPU benchmark configuration is invalid."));
		return;
	}

	const QString modelDirectory = QDir(QFileInfo(backendPath).absolutePath()).filePath(QStringLiteral("models"));
	QString error;
	if(!ensureInferencePool(1, modelDirectory, error))
	{
		failBenchmark(error);
		return;
	}
	if(canceled())
		return;
	const bool cpuFallback = realEsrganPool.front()->isCpu();
	const QString backendName = realEsrganPool.front()->deviceName();

	QImage gpuSource(benchmarkWidth, benchmarkHeight, QImage::Format_RGBA8888);
	for(int y = 0; y < benchmarkHeight; ++y)
	{
		uchar * row = gpuSource.scanLine(y);
		for(int x = 0; x < benchmarkWidth; ++x)
		{
			row[x * 4 + 0] = static_cast<uchar>((x * 7 + y * 3) & 0xFF);
			row[x * 4 + 1] = static_cast<uchar>((x * 2 + y * 11) & 0xFF);
			row[x * 4 + 2] = static_cast<uchar>((x * 13 + y * 5) & 0xFF);
			row[x * 4 + 3] = 255;
		}
	}
	QElapsedTimer firstInferenceTimer;
	firstInferenceTimer.start();
	if(realEsrganPool.front()->upscale(gpuSource, error).isNull())
	{
		failBenchmark(error);
		return;
	}
	if(canceled())
		return;
	std::vector<qint64> gpuTimings;
	if(cpuFallback)
		gpuTimings.push_back(firstInferenceTimer.nsecsElapsed());
	else
	{
		gpuTimings.reserve(startupCalibrationSamples);
		for(int iteration = 0; iteration < startupCalibrationSamples; ++iteration)
		{
			QElapsedTimer gpuTimer;
			gpuTimer.start();
			if(realEsrganPool.front()->upscale(gpuSource, error).isNull())
			{
				failBenchmark(error);
				return;
			}
			if(canceled())
				return;
			gpuTimings.push_back(gpuTimer.nsecsElapsed());
		}
	}
	const qint64 measuredGpuNsPerPixel = medianDuration(gpuTimings)
		/ (static_cast<qint64>(benchmarkWidth) * benchmarkHeight);
	const double gpuScale = clampedScale(measuredGpuNsPerPixel, referenceGpuNsPerPixel, cpuFallback ? 100.0 : 10.0);
	const int gpuSampleCount = static_cast<int>(gpuTimings.size());
	const auto & imagesMatch = imagesMatchWithinTolerance;
	QString baselineError;
	const QImage benchmarkBaseline = cpuFallback ? QImage() : realEsrganPool.front()->upscale(gpuSource, baselineError);
	if(!cpuFallback && benchmarkBaseline.isNull())
	{
		appendGenerationTextLog(
			QStringLiteral("  BENCHMARK baseline status=failed error=%1").arg(csvField(baselineError))
		);
	}

	bool imageCountValid = false;
	const int requestedImageCount = qEnvironmentVariableIntValue(
		"VCMI_HD_BENCHMARK_IMAGES",
		&imageCountValid
	);
	const auto benchmarkImageCount = [&](int concurrency)
	{
		return imageCountValid && requestedImageCount > 0
			? requestedImageCount
			: std::max(4, concurrency * 2);
	};
	const QString instanceBenchmark = qEnvironmentVariable("VCMI_HD_BENCHMARK_INSTANCES").trimmed();
	if(!cpuFallback && !instanceBenchmark.isEmpty() && !benchmarkBaseline.isNull())
	{
		double singleInstanceThroughput = 0.0;
		for(const QString & token : instanceBenchmark.split(',', Qt::SkipEmptyParts))
		{
			bool countValid = false;
			const int instanceCount = std::clamp(token.trimmed().toInt(&countValid), 1, 32);
			if(!countValid)
				continue;

			QElapsedTimer loadTimer;
			loadTimer.start();
			if(!ensureInferencePool(instanceCount, modelDirectory, error))
			{
				appendGenerationTextLog(
					QStringLiteral("  INSTANCE-BENCH instances=%1 load_ms=%2 status=load-failed error=%3")
						.arg(instanceCount)
						.arg(loadTimer.elapsed())
						.arg(csvField(error))
				);
				continue;
			}
			const qint64 loadMs = loadTimer.elapsed();
			const int imageCount = benchmarkImageCount(instanceCount);
			const auto runBatch = [this, &gpuSource, &benchmarkBaseline, &imagesMatch](
									  int count,
									  int workers
								  )
			{
				std::vector<std::future<QPair<bool, QString>>> futures;
				futures.reserve(workers);
				for(int worker = 0; worker < workers; ++worker)
				{
					RealESRGANUpscaler * upscaler = realEsrganPool[worker].get();
					futures.push_back(std::async(
						std::launch::async,
						[upscaler, source = gpuSource, &benchmarkBaseline, &imagesMatch, worker, count, workers]()
						{
							for(int index = worker; index < count; index += workers)
							{
								QString workerError;
								const QImage image = upscaler->upscale(source, workerError);
								if(image.isNull())
									return QPair<bool, QString>(false, workerError);
								if(!imagesMatch(image, benchmarkBaseline))
									return QPair<bool, QString>(false, QStringLiteral("output mismatch"));
							}
							return QPair<bool, QString>(true, QString());
						}
					));
				}

				for(auto & future : futures)
				{
					const QPair<bool, QString> result = future.get();
					if(!result.first)
						return result;
				}
				return QPair<bool, QString>(true, QString());
			};

			const QPair<bool, QString> warmup = runBatch(
				std::min(imageCount, instanceCount),
				instanceCount
			);
			if(!warmup.first)
			{
				appendGenerationTextLog(
					QStringLiteral("  INSTANCE-BENCH instances=%1 load_ms=%2 status=warmup-failed error=%3")
						.arg(instanceCount)
						.arg(loadMs)
						.arg(csvField(warmup.second))
				);
				continue;
			}

			QElapsedTimer timer;
			timer.start();
			const QPair<bool, QString> result = runBatch(imageCount, instanceCount);
			const qint64 elapsedMs = timer.elapsed();
			const double throughput = elapsedMs > 0
				? imageCount * 1000.0 / elapsedMs
				: std::numeric_limits<double>::infinity();
			if(instanceCount == 1)
				singleInstanceThroughput = throughput;
			const double speedup = instanceCount != 1
					&& singleInstanceThroughput > 0
					&& std::isfinite(throughput)
				? throughput / singleInstanceThroughput
				: 0.0;
			appendGenerationTextLog(
				QStringLiteral(
					"  INSTANCE-BENCH instances=%1 images=%2 load_ms=%3 elapsed_ms=%4 "
					"images_per_sec=%5 speedup=%6 status=%7"
				)
					.arg(instanceCount)
					.arg(imageCount)
					.arg(loadMs)
					.arg(elapsedMs)
					.arg(
						std::isfinite(throughput)
							? QString::number(throughput, 'f', 3)
							: QStringLiteral("inf")
					)
					.arg(speedup > 0 ? QString::number(speedup, 'f', 3) : QStringLiteral("-"))
					.arg(
						result.first
							? QStringLiteral("complete")
							: QStringLiteral("mismatch")
					)
			);
			if(!result.first)
			{
				appendGenerationTextLog(
					QStringLiteral("  INSTANCE-BENCH instances=%1 error=%2")
						.arg(instanceCount)
						.arg(csvField(result.second))
				);
			}
		}
	}

	const QString parallelBenchmark = qEnvironmentVariable("VCMI_HD_BENCHMARK_THREADS").trimmed();
	if(!cpuFallback && !parallelBenchmark.isEmpty() && !benchmarkBaseline.isNull())
	{
		for(const QString & token : parallelBenchmark.split(',', Qt::SkipEmptyParts))
		{
			bool countValid = false;
			const int threadCount = std::max(1, token.trimmed().toInt(&countValid));
			if(!countValid)
				continue;
			const int imageCount = benchmarkImageCount(threadCount);
			const auto runBatch = [this, &gpuSource, &benchmarkBaseline, &imagesMatch](int count)
			{
				std::vector<std::future<QImage>> futures;
				futures.reserve(count);
				for(int index = 0; index < count; ++index)
				{
					futures.push_back(std::async(
						std::launch::async,
						[this, source = gpuSource]()
						{
							QString error;
							return realEsrganPool.front()->upscale(source, error);
						}
					));
				}
				bool success = true;
				for(auto & future : futures)
				{
					const QImage image = future.get();
					success = !image.isNull() && imagesMatch(image, benchmarkBaseline) && success;
				}
				return success;
			};
			if(!runBatch(std::min(8, imageCount)))
			{
				appendGenerationTextLog(
					QStringLiteral("  PARALLEL-BENCH threads=%1 status=warmup-failed").arg(threadCount)
				);
				continue;
			}
			QElapsedTimer timer;
			timer.start();
			const bool success = runBatch(imageCount);
			const qint64 elapsedMs = timer.elapsed();
			appendGenerationTextLog(
				QStringLiteral(
					"  PARALLEL-BENCH threads=%1 images=%2 elapsed_ms=%3 images_per_sec=%4 status=%5"
				)
					.arg(threadCount)
					.arg(imageCount)
					.arg(elapsedMs)
					.arg(elapsedMs > 0 ? QString::number(imageCount * 1000.0 / elapsedMs, 'f', 3) : QStringLiteral("inf"))
					.arg(success ? QStringLiteral("complete") : QStringLiteral("mismatch"))
			);
		}
	}

	const QJsonObject ioConfig = benchmarkConfig.value("io").toObject();
	const int ioBufferBytes = std::max(1, ioConfig.value("bufferBytes").toInt(4 * 1024 * 1024));
	const qint64 referenceIoNs = static_cast<qint64>(ioConfig.value("referenceNs").toDouble(-1));
	double ioScale = 1.0;
	qint64 measuredIoNs = -1;
	int ioSampleCount = 0;
	const QString ioDirectory = pathToQString(VCMIDirs::get().userCachePath() / "hd-mod-generation");
	if(referenceIoNs > 0 && QDir().mkpath(ioDirectory))
	{
		const QString ioPath = QDir(ioDirectory).filePath(
			QStringLiteral("io-benchmark-%1.bin").arg(QUuid::createUuid().toString(QUuid::WithoutBraces))
		);
		QByteArray buffer(ioBufferBytes, '\0');
		for(int index = 0; index < buffer.size(); index += 4096)
			buffer[index] = static_cast<char>(index / 4096);
		std::vector<qint64> ioTimings;
		ioTimings.reserve(startupCalibrationSamples);
		for(int iteration = 0; iteration < startupCalibrationSamples; ++iteration)
		{
			QElapsedTimer timer;
			timer.start();
			QFile file(ioPath);
			if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
				|| file.write(buffer) != buffer.size()
				|| !file.flush())
				break;
			file.close();
			if(!file.open(QIODevice::ReadOnly) || file.readAll().size() != buffer.size())
				break;
			file.close();
			ioTimings.push_back(timer.nsecsElapsed());
		}
		QFile::remove(ioPath);
		if(!ioTimings.empty())
		{
			ioSampleCount = static_cast<int>(ioTimings.size());
			measuredIoNs = medianDuration(ioTimings);
			ioScale = clampedScale(measuredIoNs, referenceIoNs, 10.0);
		}
	}

	const QJsonObject cpuConfig = benchmarkConfig.value("cpu").toObject();
	const int cpuWidth = cpuConfig.value("sourceWidth").toInt(128);
	const int cpuHeight = cpuConfig.value("sourceHeight").toInt(128);
	const qint64 referenceCpuNsPerPixel = static_cast<qint64>(
		cpuConfig.value("referenceNsPerPixel").toDouble(-1)
	);
	double cpuScale = 1.0;
	qint64 measuredCpuNs = -1;
	qint64 measuredCpuNsPerPixel = -1;
	int cpuSampleCount = 0;
	if(cpuWidth > 0 && cpuHeight > 0 && referenceCpuNsPerPixel > 0)
	{
		QImage cpuSource(cpuWidth, cpuHeight, QImage::Format_RGBA8888);
		for(int y = 0; y < cpuHeight; ++y)
		{
			uchar * row = cpuSource.scanLine(y);
			for(int x = 0; x < cpuWidth; ++x)
			{
				row[x * 4 + 0] = static_cast<uchar>((x * 17 + y * 5) & 0xFF);
				row[x * 4 + 1] = static_cast<uchar>((x * 3 + y * 19) & 0xFF);
				row[x * 4 + 2] = static_cast<uchar>((x * 11 + y * 7) & 0xFF);
				row[x * 4 + 3] = 255;
			}
		}

		std::vector<qint64> cpuTimings;
		cpuTimings.reserve(startupCalibrationSamples);
		for(int iteration = 0; iteration < startupCalibrationSamples; ++iteration)
		{
			QElapsedTimer timer;
			timer.start();
			QBuffer encoded;
			encoded.open(QIODevice::WriteOnly);
			QImageWriter writer(&encoded, "PNG");
			if(!writer.write(cpuSource))
				break;
			const QImage decoded = QImage::fromData(encoded.data());
			if(decoded.isNull())
				break;
			const QImage resized = decoded.scaled(
				cpuWidth * 2,
				cpuHeight * 2,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			);
			if(resized.isNull())
				break;
			cpuTimings.push_back(timer.nsecsElapsed());
		}
		if(!cpuTimings.empty())
		{
			cpuSampleCount = static_cast<int>(cpuTimings.size());
			measuredCpuNs = medianDuration(cpuTimings);
			measuredCpuNsPerPixel = measuredCpuNs
				/ (static_cast<qint64>(cpuWidth) * cpuHeight);
			cpuScale = clampedScale(measuredCpuNsPerPixel, referenceCpuNsPerPixel, 10.0);
		}
	}

	gpuTimeScale.store(gpuScale);
	ioTimeScale.store(ioScale);
	cpuTimeScale.store(cpuScale);
	const double gpuSpeed = 1.0 / gpuScale;
	const double ioSpeed = speedFromTimeScale(ioScale);
	const double cpuSpeed = speedFromTimeScale(cpuScale);
	appendGenerationTextLog(
		QStringLiteral(
			"  BENCHMARK total_ms=%1 backend=%2 cpu_fallback=%3 gpu_speed=%4 io_speed=%5 cpu_speed=%6 "
			"gpu_samples=%7 io_samples=%8 cpu_samples=%9"
		)
			.arg(QString::number(benchmarkTimer.nsecsElapsed() / 1000000.0, 'f', 3))
			.arg(cpuFallback ? QStringLiteral("cpu") : QStringLiteral("vulkan"))
			.arg(cpuFallback ? QStringLiteral("true") : QStringLiteral("false"))
			.arg(QString::number(gpuSpeed, 'f', 4))
			.arg(QString::number(ioSpeed, 'f', 4))
			.arg(QString::number(cpuSpeed, 'f', 4))
			.arg(gpuSampleCount)
			.arg(ioSampleCount)
			.arg(cpuSampleCount)
	);
	appendGenerationTextLog(
		QStringLiteral("  CALIBRATION-SAMPLES gpu=%1 io=%2 cpu=%3")
			.arg(gpuSampleCount)
			.arg(ioSampleCount)
			.arg(cpuSampleCount)
	);
	emit benchmarkFinished(gpuSpeed, ioSpeed, cpuSpeed, cpuFallback, backendName);
#else
	Q_UNUSED(backendPath);
	appendGenerationTextLog(QStringLiteral("  BENCHMARK status=failed error=backend-unavailable"));
	emit benchmarkFailed(tr("The in-process Real-ESRGAN backend is not available."));
#endif
}
