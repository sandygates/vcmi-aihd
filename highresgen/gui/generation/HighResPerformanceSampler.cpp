/*
 * HighResPerformanceSampler.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResPerformanceSampler.h"

#include <QProcess>
#include <QTimer>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#endif

#include <algorithm>
#include <string>

HighResPerformanceSampler::HighResPerformanceSampler(QObject * parent)
	: QObject(parent)
{
	timer = new QTimer(this);
	timer->setInterval(500);
	connect(
		timer,
		&QTimer::timeout,
		this,
		&HighResPerformanceSampler::sampleNext
	);

	gpuQuery = new QProcess(this);
#ifdef _WIN32
	gpuQuery->setCreateProcessArgumentsModifier(
		[](QProcess::CreateProcessArguments * arguments)
		{
			arguments->flags |= CREATE_NO_WINDOW;
		}
	);
#endif
	connect(
		gpuQuery,
		QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this,
		[this](int, QProcess::ExitStatus)
		{
			finishGpuQuery();
		}
	);
	connect(
		gpuQuery,
		&QProcess::errorOccurred,
		this,
		[this](QProcess::ProcessError error)
		{
			if(error == QProcess::FailedToStart)
				finishGpuQuery();
		}
	);
}

HighResPerformanceSampler::~HighResPerformanceSampler()
{
	if(gpuQuery != nullptr && gpuQuery->state() != QProcess::NotRunning)
	{
		gpuQuery->kill();
		gpuQuery->waitForFinished(1000);
	}
}

void HighResPerformanceSampler::start()
{
	if(!timer->isActive())
		timer->start();
	sampleNext();
}

void HighResPerformanceSampler::sampleNext()
{
	if(
		gpuQueryPending
		|| gpuQuery == nullptr
		|| gpuQuery->state() != QProcess::NotRunning
	)
	{
		return;
	}

	pendingSystemMetrics = HighResMvp::querySystemMetrics(
		previousCpuTimes,
		hasPreviousCpuTimes
	);
	gpuQueryPending = true;
	gpuQuery->start(
		QStringLiteral("nvidia-smi.exe"),
		{
			QStringLiteral(
				"--query-gpu=memory.used,memory.total,utilization.gpu,utilization.memory"
			),
			QStringLiteral("--format=csv,noheader,nounits"),
		}
	);
}

void HighResPerformanceSampler::finishGpuQuery()
{
	if(!gpuQueryPending)
		return;
	gpuQueryPending = false;

	const QByteArray output = gpuQuery->readAllStandardOutput();
	const HighResMvp::GpuStatus gpu = HighResMvp::parseNvidiaGpuStatus(
		std::string(
			output.constData(),
			static_cast<size_t>(output.size())
		)
	);
	emitSample(gpu);
}

void HighResPerformanceSampler::emitSample(const HighResMvp::GpuStatus & gpu)
{
	const double vramUsedPercent =
		gpu.memoryUsedMb >= 0 && gpu.memoryTotalMb > 0
			? std::clamp(
				static_cast<double>(gpu.memoryUsedMb) * 100.0
					/ static_cast<double>(gpu.memoryTotalMb),
				0.0,
				100.0
			)
			: -1.0;
	emit sampleReady(
		static_cast<double>(pendingSystemMetrics.cpuUtilizationPercent),
		static_cast<double>(pendingSystemMetrics.memoryUtilizationPercent),
		pendingSystemMetrics.memoryUsedMb,
		pendingSystemMetrics.memoryTotalMb,
		static_cast<double>(gpu.utilizationPercent),
		static_cast<double>(gpu.memoryUtilizationPercent),
		vramUsedPercent,
		gpu.memoryUsedMb,
		gpu.memoryTotalMb
	);
}
