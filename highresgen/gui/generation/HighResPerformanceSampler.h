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

class QProcess;
class QTimer;

/// Samples system resource usage continuously in the GUI process.
class HighResPerformanceSampler final : public QObject
{
	Q_OBJECT

public:
	explicit HighResPerformanceSampler(QObject * parent = nullptr);
	~HighResPerformanceSampler() override;

	void start();

signals:
	void sampleReady(
		double cpuPercent,
		double memoryPercent,
		int memoryUsedMb,
		int memoryTotalMb,
		double gpuPercent,
		double vramBandwidthPercent,
		double vramUsedPercent,
		int vramUsedMb,
		int vramTotalMb
	);

private:
	void sampleNext();
	void finishGpuQuery();
	void emitSample(const HighResMvp::GpuStatus & gpu);

	QTimer * timer = nullptr;
	QProcess * gpuQuery = nullptr;
	HighResMvp::CpuTimes previousCpuTimes;
	HighResMvp::SystemMetrics pendingSystemMetrics;
	bool hasPreviousCpuTimes = false;
	bool gpuQueryPending = false;
};
