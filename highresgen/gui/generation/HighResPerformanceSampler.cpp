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

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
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

namespace
{
bool isProcessAlive(qint64 pid)
{
	if(pid <= 0)
		return false;
#ifdef _WIN32
	HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
	if(handle == nullptr)
		return false;
	const DWORD waitResult = WaitForSingleObject(handle, 0);
	CloseHandle(handle);
	return waitResult == WAIT_TIMEOUT;
#else
	return true;
#endif
}
}

HighResPerformanceSampler::HighResPerformanceSampler(QObject * parent)
	: QObject(parent)
{
	telemetryFilePath = QDir::toNativeSeparators(
		QDir::tempPath()
		+ QStringLiteral("/vcmi-seedvr2-telemetry-%1.json")
			.arg(QCoreApplication::applicationPid())
	);
	QFile::remove(telemetryFilePath);
	qputenv("VCMI_SEEDVR2_TELEMETRY_FILE", telemetryFilePath.toUtf8());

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
	if(!telemetryFilePath.isEmpty())
		QFile::remove(telemetryFilePath);
}

void HighResPerformanceSampler::start()
{
	if(!timer->isActive())
		timer->start();
	sampleNext();
}

void HighResPerformanceSampler::resetWorkerTelemetry()
{
	if(!telemetryFilePath.isEmpty())
		QFile::remove(telemetryFilePath);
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
				"--query-gpu=memory.used,memory.total,utilization.gpu,utilization.memory,"
				"power.draw,enforced.power.limit,temperature.gpu"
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

void HighResPerformanceSampler::readWorkerTelemetry(
	HighResPerformanceSnapshot & snapshot
) const
{
	if(telemetryFilePath.isEmpty())
		return;
	QFile file(telemetryFilePath);
	if(!file.open(QIODevice::ReadOnly))
		return;
	const QByteArray raw = file.readAll();
	if(raw.isEmpty())
		return;
	QJsonParseError parseError{};
	const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
	if(parseError.error != QJsonParseError::NoError || !doc.isObject())
		return;
	const QJsonObject obj = doc.object();
	if(!obj.value(QStringLiteral("active")).toBool(false))
		return;
	const qint64 pid = static_cast<qint64>(obj.value(QStringLiteral("pid")).toDouble(0.0));
	if(!isProcessAlive(pid))
		return;

	const double oomCount = obj.value(QStringLiteral("oomCount")).toDouble(-1.0);
	if(oomCount >= 0.0)
		snapshot.oomCount = oomCount;

	const int residentOff = obj.value(QStringLiteral("residentOff")).toInt(-1);
	if(residentOff >= 0)
		snapshot.residentOffPercent = residentOff > 0 ? 100.0 : 0.0;

	const double blocksToSwap = obj.value(QStringLiteral("blocksToSwap")).toDouble(-1.0);
	if(blocksToSwap >= 0.0)
		snapshot.blocksToSwap = blocksToSwap;

	const int cpuDecodeActive = obj.value(QStringLiteral("cpuDecodeActive")).toInt(-1);
	if(cpuDecodeActive >= 0)
		snapshot.cpuDecodePercent = cpuDecodeActive > 0 ? 100.0 : 0.0;

	const double cpuDecodeCount = obj.value(QStringLiteral("cpuDecodeCount")).toDouble(-1.0);
	if(cpuDecodeCount >= 0.0)
		snapshot.cpuDecodeCount = cpuDecodeCount;

	const double batchSize = obj.value(QStringLiteral("batchSize")).toDouble(-1.0);
	if(batchSize > 0.0)
		snapshot.batchSize = batchSize;

	const double torchAlloc = obj.value(QStringLiteral("torchVramAllocatedMb")).toDouble(-1.0);
	if(torchAlloc >= 0.0)
		snapshot.torchVramAllocatedMb = torchAlloc;

	const double torchReserved = obj.value(QStringLiteral("torchVramReservedMb")).toDouble(-1.0);
	if(torchReserved >= 0.0)
		snapshot.torchVramReservedMb = torchReserved;

	const double stepMs = obj.value(QStringLiteral("lastStepMs")).toDouble(-1.0);
	if(stepMs >= 0.0)
		snapshot.stepSeconds = stepMs / 1000.0;

	const double vaeDecodeMs = obj.value(QStringLiteral("lastVaeDecodeMs")).toDouble(-1.0);
	if(vaeDecodeMs >= 0.0)
		snapshot.vaeDecodeSeconds = vaeDecodeMs / 1000.0;
}

void HighResPerformanceSampler::emitSample(const HighResMvp::GpuStatus & gpu)
{
	HighResPerformanceSnapshot snapshot;
	snapshot.cpuPercent = static_cast<double>(pendingSystemMetrics.cpuUtilizationPercent);
	snapshot.memoryPercent = static_cast<double>(pendingSystemMetrics.memoryUtilizationPercent);
	snapshot.memoryUsedMb = pendingSystemMetrics.memoryUsedMb;
	snapshot.memoryTotalMb = pendingSystemMetrics.memoryTotalMb;
	snapshot.gpuPercent = static_cast<double>(gpu.utilizationPercent);
	snapshot.vramBandwidthPercent = static_cast<double>(gpu.memoryUtilizationPercent);
	snapshot.vramUsedMb = gpu.memoryUsedMb;
	snapshot.vramTotalMb = gpu.memoryTotalMb;
	snapshot.vramUsedPercent =
		gpu.memoryUsedMb >= 0 && gpu.memoryTotalMb > 0
			? std::clamp(
				static_cast<double>(gpu.memoryUsedMb) * 100.0
					/ static_cast<double>(gpu.memoryTotalMb),
				0.0,
				100.0
			)
			: -1.0;
	snapshot.gpuPowerWatts = gpu.powerDrawWatts;
	snapshot.gpuPowerLimitWatts = gpu.powerLimitWatts;
	snapshot.gpuTempC = gpu.temperatureC >= 0 ? static_cast<double>(gpu.temperatureC) : -1.0;
	readWorkerTelemetry(snapshot);
	emit sampleReady(snapshot);
}
