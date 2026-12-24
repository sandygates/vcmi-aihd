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
#include <QMetaObject>
#include <QProcess>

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
#include <chrono>
#include <string>

namespace
{
#ifdef _WIN32
struct NvmlUtilization
{
	unsigned int gpu = 0;
	unsigned int memory = 0;
};

struct NvmlMemory
{
	unsigned long long total = 0;
	unsigned long long free = 0;
	unsigned long long used = 0;
};

using NvmlInitFn = int (*)();
using NvmlShutdownFn = int (*)();
using NvmlDeviceGetCountFn = int (*)(unsigned int *);
using NvmlDeviceGetHandleByIndexFn = int (*)(unsigned int, void **);
using NvmlDeviceGetUtilizationRatesFn = int (*)(void *, NvmlUtilization *);
using NvmlDeviceGetMemoryInfoFn = int (*)(void *, NvmlMemory *);
using NvmlDeviceGetPowerUsageFn = int (*)(void *, unsigned int *);
using NvmlDeviceGetEnforcedPowerLimitFn = int (*)(void *, unsigned int *);
using NvmlDeviceGetTemperatureFn = int (*)(void *, unsigned int, unsigned int *);
#endif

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
}

HighResPerformanceSampler::~HighResPerformanceSampler()
{
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		stopRequested = true;
	}
	stopCondition.notify_all();
	if(samplerThread.joinable())
		samplerThread.join();
	if(!telemetryFilePath.isEmpty())
		QFile::remove(telemetryFilePath);
}

bool HighResPerformanceSampler::initNvml()
{
#ifdef _WIN32
	if(nvmlInitialized)
		return nvmlDevice != nullptr;

	HMODULE module = LoadLibraryW(L"nvml.dll");
	if(module == nullptr)
	{
		wchar_t sysDir[MAX_PATH] = {};
		const UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
		if(len > 0 && len < MAX_PATH)
		{
			const std::wstring path = std::wstring(sysDir) + L"\\nvml.dll";
			module = LoadLibraryW(path.c_str());
		}
	}
	if(module == nullptr)
		return false;

	auto initFn = reinterpret_cast<NvmlInitFn>(GetProcAddress(module, "nvmlInit_v2"));
	if(initFn == nullptr)
		initFn = reinterpret_cast<NvmlInitFn>(GetProcAddress(module, "nvmlInit"));
	auto countFn = reinterpret_cast<NvmlDeviceGetCountFn>(GetProcAddress(module, "nvmlDeviceGetCount_v2"));
	if(countFn == nullptr)
		countFn = reinterpret_cast<NvmlDeviceGetCountFn>(GetProcAddress(module, "nvmlDeviceGetCount"));
	auto handleFn = reinterpret_cast<NvmlDeviceGetHandleByIndexFn>(GetProcAddress(module, "nvmlDeviceGetHandleByIndex_v2"));
	if(handleFn == nullptr)
		handleFn = reinterpret_cast<NvmlDeviceGetHandleByIndexFn>(GetProcAddress(module, "nvmlDeviceGetHandleByIndex"));
	auto memFn = reinterpret_cast<NvmlDeviceGetMemoryInfoFn>(GetProcAddress(module, "nvmlDeviceGetMemoryInfo"));

	if(initFn == nullptr || countFn == nullptr || handleFn == nullptr || initFn() != 0)
	{
		FreeLibrary(module);
		return false;
	}

	unsigned int deviceCount = 0;
	if(countFn(&deviceCount) != 0 || deviceCount == 0)
	{
		if(auto shutdownFn = reinterpret_cast<NvmlShutdownFn>(GetProcAddress(module, "nvmlShutdown")))
			shutdownFn();
		FreeLibrary(module);
		return false;
	}

	void * bestDevice = nullptr;
	unsigned long long bestMemory = 0;
	for(unsigned int i = 0; i < deviceCount; ++i)
	{
		void * candidate = nullptr;
		if(handleFn(i, &candidate) != 0 || candidate == nullptr)
			continue;
		NvmlMemory mem{};
		const unsigned long long total =
			(memFn != nullptr && memFn(candidate, &mem) == 0) ? mem.total : 0;
		if(bestDevice == nullptr || total > bestMemory)
		{
			bestDevice = candidate;
			bestMemory = total;
		}
	}
	if(bestDevice == nullptr)
	{
		if(auto shutdownFn = reinterpret_cast<NvmlShutdownFn>(GetProcAddress(module, "nvmlShutdown")))
			shutdownFn();
		FreeLibrary(module);
		return false;
	}

	nvmlModule = module;
	nvmlDevice = bestDevice;
	nvmlUtilFn = reinterpret_cast<void *>(GetProcAddress(module, "nvmlDeviceGetUtilizationRates"));
	nvmlMemFn = reinterpret_cast<void *>(memFn);
	nvmlPowerFn = reinterpret_cast<void *>(GetProcAddress(module, "nvmlDeviceGetPowerUsage"));
	nvmlPowerLimitFn = reinterpret_cast<void *>(GetProcAddress(module, "nvmlDeviceGetEnforcedPowerLimit"));
	nvmlTempFn = reinterpret_cast<void *>(GetProcAddress(module, "nvmlDeviceGetTemperature"));
	nvmlInitialized = true;
	return true;
#else
	return false;
#endif
}

void HighResPerformanceSampler::shutdownNvml()
{
#ifdef _WIN32
	if(nvmlModule != nullptr)
	{
		auto module = static_cast<HMODULE>(nvmlModule);
		if(nvmlInitialized)
		{
			if(auto shutdownFn = reinterpret_cast<NvmlShutdownFn>(GetProcAddress(module, "nvmlShutdown")))
				shutdownFn();
		}
		FreeLibrary(module);
		nvmlModule = nullptr;
	}
	nvmlDevice = nullptr;
	nvmlUtilFn = nullptr;
	nvmlMemFn = nullptr;
	nvmlPowerFn = nullptr;
	nvmlPowerLimitFn = nullptr;
	nvmlTempFn = nullptr;
	nvmlInitialized = false;
#endif
}

bool HighResPerformanceSampler::queryNvmlGpuStatus(HighResMvp::GpuStatus & gpu)
{
#ifdef _WIN32
	if(!nvmlInitialized || nvmlDevice == nullptr)
		return false;

	auto utilFn = reinterpret_cast<NvmlDeviceGetUtilizationRatesFn>(nvmlUtilFn);
	auto memFn = reinterpret_cast<NvmlDeviceGetMemoryInfoFn>(nvmlMemFn);
	auto powerFn = reinterpret_cast<NvmlDeviceGetPowerUsageFn>(nvmlPowerFn);
	auto powerLimitFn = reinterpret_cast<NvmlDeviceGetEnforcedPowerLimitFn>(nvmlPowerLimitFn);
	auto tempFn = reinterpret_cast<NvmlDeviceGetTemperatureFn>(nvmlTempFn);

	bool anyOk = false;
	NvmlUtilization util{};
	if(utilFn != nullptr && utilFn(nvmlDevice, &util) == 0)
	{
		gpu.utilizationPercent = static_cast<int>(util.gpu);
		gpu.memoryUtilizationPercent = static_cast<int>(util.memory);
		anyOk = true;
	}
	NvmlMemory mem{};
	if(memFn != nullptr && memFn(nvmlDevice, &mem) == 0)
	{
		gpu.memoryUsedMb = static_cast<int>(mem.used / (1024ull * 1024ull));
		gpu.memoryTotalMb = static_cast<int>(mem.total / (1024ull * 1024ull));
		anyOk = true;
	}
	unsigned int powerMw = 0;
	if(powerFn != nullptr && powerFn(nvmlDevice, &powerMw) == 0)
	{
		gpu.powerDrawWatts = static_cast<double>(powerMw) / 1000.0;
		anyOk = true;
	}
	unsigned int powerLimitMw = 0;
	if(powerLimitFn != nullptr && powerLimitFn(nvmlDevice, &powerLimitMw) == 0)
	{
		gpu.powerLimitWatts = static_cast<double>(powerLimitMw) / 1000.0;
		anyOk = true;
	}
	unsigned int tempC = 0;
	if(tempFn != nullptr && tempFn(nvmlDevice, 0u, &tempC) == 0)
	{
		gpu.temperatureC = static_cast<int>(tempC);
		anyOk = true;
	}
	return anyOk;
#else
	Q_UNUSED(gpu);
	return false;
#endif
}

HighResMvp::GpuStatus HighResPerformanceSampler::queryNvidiaSmiFallback()
{
	QProcess process;
#ifdef _WIN32
	process.setCreateProcessArgumentsModifier(
		[](QProcess::CreateProcessArguments * arguments)
		{
			arguments->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
		}
	);
#endif
	process.start(
		QStringLiteral("nvidia-smi.exe"),
		{
			QStringLiteral(
				"--query-gpu=memory.used,memory.total,utilization.gpu,utilization.memory,"
				"power.draw,enforced.power.limit,temperature.gpu"
			),
			QStringLiteral("--format=csv,noheader,nounits"),
		}
	);
	if(!process.waitForFinished(2000))
	{
		process.kill();
		process.waitForFinished(500);
		return {};
	}
	const QByteArray output = process.readAllStandardOutput();
	return HighResMvp::parseNvidiaGpuStatus(
		std::string(output.constData(), static_cast<size_t>(output.size()))
	);
}

void HighResPerformanceSampler::start()
{
	if(started.exchange(true, std::memory_order_acq_rel))
		return;
	samplerThread = std::thread(&HighResPerformanceSampler::samplerLoop, this);
}

void HighResPerformanceSampler::resetWorkerTelemetry()
{
	if(!telemetryFilePath.isEmpty())
		QFile::remove(telemetryFilePath);
}

void HighResPerformanceSampler::samplerLoop()
{
#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
	const bool hasNvml = initNvml();
	HighResMvp::CpuTimes previousCpuTimes;
	bool hasPreviousCpuTimes = false;

	while(true)
	{
		{
			std::lock_guard<std::mutex> lock(stateMutex);
			if(stopRequested)
				break;
		}

		HighResPerformanceSnapshot snapshot = collectSnapshot(
			previousCpuTimes,
			hasPreviousCpuTimes
		);
		if(!hasNvml && snapshot.gpuPercent < 0.0 && snapshot.vramUsedMb < 0)
		{
			const HighResMvp::GpuStatus fallbackGpu = queryNvidiaSmiFallback();
			snapshot.gpuPercent = static_cast<double>(fallbackGpu.utilizationPercent);
			snapshot.vramBandwidthPercent = static_cast<double>(fallbackGpu.memoryUtilizationPercent);
			snapshot.vramUsedMb = fallbackGpu.memoryUsedMb;
			snapshot.vramTotalMb = fallbackGpu.memoryTotalMb;
			snapshot.vramUsedPercent =
				fallbackGpu.memoryUsedMb >= 0 && fallbackGpu.memoryTotalMb > 0
					? std::clamp(
						static_cast<double>(fallbackGpu.memoryUsedMb) * 100.0
							/ static_cast<double>(fallbackGpu.memoryTotalMb),
						0.0,
						100.0
					)
					: -1.0;
			snapshot.gpuPowerWatts = fallbackGpu.powerDrawWatts;
			snapshot.gpuPowerLimitWatts = fallbackGpu.powerLimitWatts;
			snapshot.gpuTempC =
				fallbackGpu.temperatureC >= 0
					? static_cast<double>(fallbackGpu.temperatureC)
					: -1.0;
		}

		bool stopped = false;
		{
			std::lock_guard<std::mutex> lock(stateMutex);
			stopped = stopRequested;
		}
		if(stopped)
			break;

		QMetaObject::invokeMethod(
			this,
			[this, snapshot]()
			{
				emit sampleReady(snapshot);
			},
			Qt::QueuedConnection
		);

		std::unique_lock<std::mutex> lock(stateMutex);
		stopCondition.wait_for(
			lock,
			std::chrono::milliseconds(1000),
			[this]()
			{
				return stopRequested;
			}
		);
		if(stopRequested)
			break;
	}

	shutdownNvml();
}

HighResPerformanceSnapshot HighResPerformanceSampler::collectSnapshot(
	HighResMvp::CpuTimes & previousCpuTimes,
	bool & hasPreviousCpuTimes
)
{
	const HighResMvp::SystemMetrics systemMetrics = HighResMvp::querySystemMetrics(
		previousCpuTimes,
		hasPreviousCpuTimes
	);

	HighResMvp::GpuStatus gpu;
	queryNvmlGpuStatus(gpu);

	HighResPerformanceSnapshot snapshot;
	snapshot.cpuPercent = static_cast<double>(systemMetrics.cpuUtilizationPercent);
	snapshot.memoryPercent = static_cast<double>(systemMetrics.memoryUtilizationPercent);
	snapshot.memoryUsedMb = systemMetrics.memoryUsedMb;
	snapshot.memoryTotalMb = systemMetrics.memoryTotalMb;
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
	return snapshot;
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
