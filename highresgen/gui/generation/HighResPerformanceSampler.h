/*
 * HighResPerformanceSampler.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../realesrgan_mvp/src/SystemMetrics.h"

#include <QObject>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

/// Combined host, GPU, and SeedVR2 worker metrics for one sampling interval.
struct HighResPerformanceSnapshot
{
	double cpuPercent = -1.0;
	double memoryPercent = -1.0;
	int memoryUsedMb = -1;
	int memoryTotalMb = -1;
	double gpuPercent = -1.0;
	double vramBandwidthPercent = -1.0;
	double vramUsedPercent = -1.0;
	int vramUsedMb = -1;
	int vramTotalMb = -1;
	double gpuPowerWatts = -1.0;
	double gpuPowerLimitWatts = -1.0;
	double gpuTempC = -1.0;
	double oomCount = -1.0;
	double residentOffPercent = -1.0;
	double blocksToSwap = -1.0;
	double cpuDecodePercent = -1.0;
	double cpuDecodeCount = -1.0;
	double batchSize = -1.0;
	double torchVramAllocatedMb = -1.0;
	double torchVramReservedMb = -1.0;
	double stepSeconds = -1.0;
	double vaeDecodeSeconds = -1.0;
};

/// Samples system resource usage continuously on a background thread.
class HighResPerformanceSampler final : public QObject
{
	Q_OBJECT

public:
	explicit HighResPerformanceSampler(QObject * parent = nullptr);
	~HighResPerformanceSampler() override;

	void start();
	void resetWorkerTelemetry();

signals:
	void sampleReady(const HighResPerformanceSnapshot & snapshot);

private:
	void samplerLoop();
	HighResPerformanceSnapshot collectSnapshot(
		HighResMvp::CpuTimes & previousCpuTimes,
		bool & hasPreviousCpuTimes
	);
	void readWorkerTelemetry(HighResPerformanceSnapshot & snapshot) const;
	bool initNvml();
	void shutdownNvml();
	bool queryNvmlGpuStatus(HighResMvp::GpuStatus & gpu);
	HighResMvp::GpuStatus queryNvidiaSmiFallback();

	QString telemetryFilePath;
	std::mutex stateMutex;
	std::condition_variable stopCondition;
	bool stopRequested = false;
	std::atomic<bool> started{false};
	std::thread samplerThread;
	bool nvmlInitialized = false;
	void * nvmlModule = nullptr;
	void * nvmlDevice = nullptr;
	void * nvmlUtilFn = nullptr;
	void * nvmlMemFn = nullptr;
	void * nvmlPowerFn = nullptr;
	void * nvmlPowerLimitFn = nullptr;
	void * nvmlTempFn = nullptr;
};
