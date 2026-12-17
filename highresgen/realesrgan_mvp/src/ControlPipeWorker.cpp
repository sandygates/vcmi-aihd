/*
 * ControlPipeWorker.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ControlPipeWorker.h"

#include "ControlProtocol.h"
#include "ImageCodec.h"
#include "ManifestCodec.h"
#include "PathUtils.h"
#include "WorkerProtocol.h"

#include "json.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

namespace
{
class PipeHandle
{
public:
	explicit PipeHandle(HANDLE value)
		: value(value)
	{}

	~PipeHandle()
	{
		if(value != INVALID_HANDLE_VALUE)
			CloseHandle(value);
	}

	PipeHandle(const PipeHandle &) = delete;
	PipeHandle & operator=(const PipeHandle &) = delete;

	HANDLE get() const
	{
		return value;
	}

private:
	HANDLE value;
};

struct GpuStatus
{
	int memoryUsedMb = -1;
	int memoryTotalMb = -1;
	int utilizationPercent = -1;
	int memoryUtilizationPercent = -1;
};

struct SystemMetrics
{
	int cpuUtilizationPercent = -1;
	int memoryUtilizationPercent = -1;
	int memoryUsedMb = -1;
	int memoryTotalMb = -1;
};

struct CpuTimes
{
	uint64_t idle = 0;
	uint64_t kernel = 0;
	uint64_t user = 0;
};

struct GpuStatistics
{
	GpuStatus latest;
	size_t samples = 0;
	size_t utilizationSamples = 0;
	size_t memoryUtilizationSamples = 0;
	size_t idleSamples = 0;
	size_t busySamples = 0;
	double utilizationSum = 0.0;
	double memoryUtilizationSum = 0.0;
	int utilizationMax = -1;
	int memoryUtilizationMax = -1;
	int memoryUsedMaxMb = -1;
};

uint64_t fileTimeValue(const FILETIME & value)
{
	ULARGE_INTEGER result{};
	result.LowPart = value.dwLowDateTime;
	result.HighPart = value.dwHighDateTime;
	return result.QuadPart;
}

bool queryCpuTimes(CpuTimes & result)
{
	FILETIME idle{};
	FILETIME kernel{};
	FILETIME user{};
	if(!GetSystemTimes(&idle, &kernel, &user))
		return false;
	result.idle = fileTimeValue(idle);
	result.kernel = fileTimeValue(kernel);
	result.user = fileTimeValue(user);
	return true;
}

SystemMetrics querySystemMetrics(
	CpuTimes & previousCpuTimes,
	bool & hasPreviousCpuTimes
)
{
	SystemMetrics result;
	CpuTimes currentCpuTimes;
	if(queryCpuTimes(currentCpuTimes))
	{
		if(hasPreviousCpuTimes)
		{
			const uint64_t idleDelta =
				currentCpuTimes.idle >= previousCpuTimes.idle
				? currentCpuTimes.idle - previousCpuTimes.idle
				: 0;
			const uint64_t kernelDelta =
				currentCpuTimes.kernel >= previousCpuTimes.kernel
				? currentCpuTimes.kernel - previousCpuTimes.kernel
				: 0;
			const uint64_t userDelta =
				currentCpuTimes.user >= previousCpuTimes.user
				? currentCpuTimes.user - previousCpuTimes.user
				: 0;
			const uint64_t totalDelta = kernelDelta + userDelta;
			if(totalDelta > 0)
			{
				const uint64_t busyDelta =
					totalDelta > idleDelta ? totalDelta - idleDelta : 0;
				result.cpuUtilizationPercent = static_cast<int>(
					(busyDelta * 100 + totalDelta / 2) / totalDelta
				);
			}
		}
		previousCpuTimes = currentCpuTimes;
		hasPreviousCpuTimes = true;
	}

	MEMORYSTATUSEX memory{};
	memory.dwLength = sizeof(memory);
	if(GlobalMemoryStatusEx(&memory) && memory.ullTotalPhys > 0)
	{
		const uint64_t total = memory.ullTotalPhys;
		const uint64_t available = std::min(memory.ullAvailPhys, total);
		const uint64_t used = total - available;
		result.memoryUsedMb = static_cast<int>(used / (1024 * 1024));
		result.memoryTotalMb = static_cast<int>(total / (1024 * 1024));
		result.memoryUtilizationPercent = static_cast<int>(
			(used * 100 + total / 2) / total
		);
	}
	return result;
}

GpuStatus queryNvidiaGpuStatus()
{
	SECURITY_ATTRIBUTES securityAttributes{};
	securityAttributes.nLength = sizeof(securityAttributes);
	securityAttributes.bInheritHandle = TRUE;

	HANDLE readPipe = INVALID_HANDLE_VALUE;
	HANDLE writePipe = INVALID_HANDLE_VALUE;
	if(!CreatePipe(&readPipe, &writePipe, &securityAttributes, 0))
		return {};
	PipeHandle readHandle(readPipe);
	SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW startupInfo{};
	startupInfo.cb = sizeof(startupInfo);
	startupInfo.dwFlags = STARTF_USESTDHANDLES;
	startupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	startupInfo.hStdOutput = writePipe;
	startupInfo.hStdError = writePipe;
	PROCESS_INFORMATION processInfo{};
	std::wstring commandLine =
		L"nvidia-smi.exe --query-gpu=memory.used,memory.total,utilization.gpu,utilization.memory "
		L"--format=csv,noheader,nounits";
	if(!CreateProcessW(
		nullptr,
		commandLine.data(),
		nullptr,
		nullptr,
		TRUE,
		CREATE_NO_WINDOW,
		nullptr,
		nullptr,
		&startupInfo,
		&processInfo))
	{
		CloseHandle(writePipe);
		return {};
	}
	PipeHandle processHandle(processInfo.hProcess);
	PipeHandle threadHandle(processInfo.hThread);
	CloseHandle(writePipe);

	std::string output;
	std::array<char, 4096> buffer{};
	DWORD bytesRead = 0;
	while(ReadFile(
		readPipe,
		buffer.data(),
		static_cast<DWORD>(buffer.size()),
		&bytesRead,
		nullptr
	) && bytesRead > 0)
	{
		output.append(buffer.data(), bytesRead);
	}
	WaitForSingleObject(processInfo.hProcess, INFINITE);

	std::istringstream lines(output);
	std::string line;
	while(std::getline(lines, line))
	{
		if(line.empty())
			continue;
		for(char & character : line)
		{
			if(character == ',')
				character = ' ';
		}
		std::istringstream values(line);
		GpuStatus status;
		if(values >> status.memoryUsedMb
			>> status.memoryTotalMb
			>> status.utilizationPercent
			>> status.memoryUtilizationPercent)
		{
			return status;
		}
	}
	return {};
}

class PipeEventSink final : public HighResMvp::GenerationEventSink
{
public:
	PipeEventSink(
		HANDLE pipe,
		HighResPipeline::CancellationToken & cancellation,
		const HighResMvp::GenerationJob & job,
		std::filesystem::path logPath,
		std::filesystem::path csvPath
	)
		: pipe(pipe)
		, cancellation(cancellation)
		, logPath(std::move(logPath))
		, csvPath(std::move(csvPath))
		, manifestBaseDirectory(job.baseDirectory)
		, outputDirectory(
			HighResMvp::resolveManifestPath(job, job.output.directory)
		)
		, started(std::chrono::steady_clock::now())
	{
		ensureDirectory(logPath);
		ensureDirectory(csvPath);
		appendLog("BEGIN core-run");
		size_t files = 0;
		for(const HighResMvp::ManifestCategory & category : job.categories)
			files += category.files.size();
		std::string scales;
		for(const int scale : job.generation.scales)
		{
			if(!scales.empty())
				scales += ',';
			scales += 'x' + std::to_string(scale);
		}
		appendLog(
			"  JOB id=" + job.jobId
			+ " categories=" + std::to_string(job.categories.size())
			+ " files=" + std::to_string(files)
			+ " mappings=" + std::to_string(job.mappings.size())
		);
		appendLog(
			"  OUTPUT "
			+ HighResMvp::pathToUtf8(outputDirectory)
		);
		appendLog("  SETTINGS scales=" + scales);
		appendLog(
			"  PIPELINE-MODEL scheduler=asset-overlap postprocess_threads="
			+ std::to_string(std::clamp(
				std::thread::hardware_concurrency(),
				1u,
				8u
			))
		);
		appendLog("  CSV " + HighResMvp::pathToUtf8(this->csvPath));
		appendCsvHeader();
		startGpuMonitor();
	}

	~PipeEventSink()
	{
		stopGpuMonitor();
	}

	void report(const HighResMvp::GenerationEvent & event) override
	{
		if(finished.load(std::memory_order_acquire))
			return;
		std::lock_guard lock(eventMutex);
		if(finished.load(std::memory_order_acquire))
			return;
		std::string error;
		if(!HighResMvp::writeControlMessage(
			pipe,
			HighResMvp::generationEventToJson(event),
			error))
		{
			cancellation.cancel();
		}
		writeEvent(event);
	}

	void finish(const HighResMvp::GenerationRunSummary & summary)
	{
		{
			std::lock_guard lock(eventMutex);
			if(finished.exchange(true, std::memory_order_acq_rel))
				return;
		}
		stopGpuMonitor();
		if(gpuStatisticsSnapshot().samples == 0)
			sampleGpuOnce();
		const int64_t durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - started
		).count();
		appendPipelineUtilization(true);
		appendLog(
			"SUMMARY status="
			+ std::string(
				summary.cancelled
					? "canceled"
					: summary.exitCode == 0 ? "complete" : "failed"
			)
			+ " generated=" + std::to_string(summary.generated)
			+ " skipped=" + std::to_string(summary.skipped)
			+ " failed=" + std::to_string(summary.failed)
			+ " duration_ms=" + std::to_string(durationMs)
			+ " output_bytes=" + std::to_string(outputBytes)
			+ " csv=" + HighResMvp::pathToUtf8(csvPath)
		);
	}

private:
	void startGpuMonitor()
	{
		gpuMonitor = std::jthread([this](std::stop_token stopToken)
		{
			while(!stopToken.stop_requested())
			{
				if(finished.load(std::memory_order_acquire))
					break;
				sampleMetricsOnce();
				for(int tick = 0; tick < 5 && !stopToken.stop_requested(); ++tick)
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}
		});
	}

	void stopGpuMonitor()
	{
		if(gpuMonitor.joinable())
		{
			gpuMonitor.request_stop();
			gpuMonitor.join();
		}
	}

	void sampleGpuOnce()
	{
		const GpuStatus status = queryNvidiaGpuStatus();
		updateGpuStatistics(status);
	}

	void updateGpuStatistics(const GpuStatus & status)
	{
		if(status.memoryUsedMb < 0
			&& status.utilizationPercent < 0
			&& status.memoryUtilizationPercent < 0)
		{
			return;
		}

		std::lock_guard lock(gpuMutex);
		gpuStatistics.latest = status;
		++gpuStatistics.samples;
		if(status.memoryUsedMb >= 0)
		{
			gpuStatistics.memoryUsedMaxMb = std::max(
				gpuStatistics.memoryUsedMaxMb,
				status.memoryUsedMb
			);
		}
		if(status.utilizationPercent >= 0)
		{
			gpuStatistics.utilizationSum += status.utilizationPercent;
			gpuStatistics.utilizationMax = std::max(
				gpuStatistics.utilizationMax,
				status.utilizationPercent
			);
			if(status.utilizationPercent <= 10)
				++gpuStatistics.idleSamples;
			else if(status.utilizationPercent >= 80)
				++gpuStatistics.busySamples;
			++gpuStatistics.utilizationSamples;
		}
		if(status.memoryUtilizationPercent >= 0)
		{
			gpuStatistics.memoryUtilizationSum += status.memoryUtilizationPercent;
			gpuStatistics.memoryUtilizationMax = std::max(
				gpuStatistics.memoryUtilizationMax,
				status.memoryUtilizationPercent
			);
			++gpuStatistics.memoryUtilizationSamples;
		}
	}

	void sampleMetricsOnce()
	{
		const GpuStatus gpu = queryNvidiaGpuStatus();
		updateGpuStatistics(gpu);
		const SystemMetrics system = querySystemMetrics(
			previousSystemCpuTimes,
			hasPreviousSystemCpuTimes
		);
		if(
			system.cpuUtilizationPercent < 0
			&& system.memoryUtilizationPercent < 0
			&& gpu.utilizationPercent < 0
			&& gpu.memoryUtilizationPercent < 0
		)
		{
			return;
		}
		HighResMvp::GenerationEvent event;
		event.kind = HighResMvp::GenerationEventKind::METRICS;
		event.cpuUtilizationPercent = system.cpuUtilizationPercent;
		event.memoryUtilizationPercent = system.memoryUtilizationPercent;
		event.gpuUtilizationPercent = gpu.utilizationPercent;
		event.gpuMemoryBandwidthUtilizationPercent =
			gpu.memoryUtilizationPercent;
		const auto now = std::chrono::steady_clock::now();
		if(
			lastMetricsLog.time_since_epoch().count() == 0
			|| now - lastMetricsLog >= std::chrono::seconds(30)
		)
		{
			std::ostringstream line;
			line
				<< "METRICS cpu=" << system.cpuUtilizationPercent
				<< "% ram=" << system.memoryUtilizationPercent
				<< "% gpu=" << gpu.utilizationPercent
				<< "% vram_bandwidth=" << gpu.memoryUtilizationPercent
				<< '%';
			appendLog(line.str());
			lastMetricsLog = now;
		}
		report(event);
	}

	GpuStatistics gpuStatisticsSnapshot()
	{
		std::lock_guard lock(gpuMutex);
		return gpuStatistics;
	}

	static std::string timestamp()
	{
		const auto now = std::chrono::system_clock::now();
		const std::time_t time = std::chrono::system_clock::to_time_t(now);
		std::tm local{};
		localtime_s(&local, &time);
		const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
			now.time_since_epoch()
		).count() % 1000;
		std::ostringstream result;
		result << std::put_time(&local, "%Y-%m-%dT%H:%M:%S")
			<< '.' << std::setw(3) << std::setfill('0') << milliseconds;
		return result.str();
	}

	static void ensureDirectory(const std::filesystem::path & path)
	{
		if(!path.empty())
			std::filesystem::create_directories(path.parent_path());
	}

	static std::string csvField(std::string value)
	{
		size_t position = 0;
		while((position = value.find('"', position)) != std::string::npos)
		{
			value.insert(position, 1, '"');
			position += 2;
		}
		return '"' + value + '"';
	}

	static std::string relativeOutputPath(const std::filesystem::path & path)
	{
		const std::string value = HighResMvp::pathToUtf8(path);
		const size_t marker = value.find("/category-");
		if(marker == std::string::npos)
			return value;
		const size_t separator = value.find('/', marker + 10);
		return separator == std::string::npos ? value : value.substr(separator + 1);
	}

	static std::string relativeCsvPath(
		const std::filesystem::path & path,
		const std::filesystem::path & base
	)
	{
		if(path.empty())
			return {};
		if(base.empty() || !path.is_absolute())
			return HighResMvp::pathToUtf8(path.lexically_normal());

		std::error_code error;
		std::filesystem::path relative =
			std::filesystem::relative(path, base, error);
		if(error || relative.empty())
			return HighResMvp::pathToUtf8(path.lexically_normal());

		const auto startsOutside = [](const std::filesystem::path & value)
		{
			for(const std::filesystem::path & part : value)
				return part == L"..";
			return false;
		};
		std::filesystem::path commonBase = base;
		while(startsOutside(relative))
		{
			const std::filesystem::path parent = commonBase.parent_path();
			if(parent.empty() || parent == commonBase)
				break;
			commonBase = parent;
			relative = path.lexically_relative(commonBase);
			if(relative.empty())
				break;
		}
		return HighResMvp::pathToUtf8(relative.lexically_normal());
	}

	void appendLog(const std::string & message)
	{
		if(logPath.empty())
			return;
		std::lock_guard lock(mutex);
		std::ofstream log(logPath, std::ios::binary | std::ios::app);
		if(!log)
			return;
		log << timestamp() << ' ' << message << '\n';
	}

	void appendCsvHeader()
	{
		if(csvPath.empty())
			return;
		std::error_code error;
		if(std::filesystem::exists(csvPath, error)
			&& std::filesystem::file_size(csvPath, error) > 0)
		{
			return;
		}
		std::lock_guard lock(mutex);
		std::ofstream csv(csvPath, std::ios::binary | std::ios::app);
		if(!csv)
			return;
		csv << "no,timestamp,category,path,entry,resource,type,frame_group,frame_index,content_hash,width,height,scale,status,"
			   "source_bytes,output,output_bytes,source_read_us,decode_us,prepare_us,upscale_us,"
			   "reconstruct_us,postprocess_us,downscale_us,encode_us,commit_us,total_us\n";
	}

	void appendCsvRow(
		const HighResMvp::GenerationEvent & event,
		const std::string & status
	)
	{
		if(csvPath.empty())
			return;
		uint32_t outputWidth = 0;
		uint32_t outputHeight = 0;
		std::string imageError;
		const bool hasSize = event.scale > 0
			&& HighResMvp::imageInfo(
				HighResMvp::pathFromUtf8(event.outputPath),
				outputWidth,
				outputHeight,
				imageError
			);
		const uint32_t sourceWidth = hasSize
			? std::max<uint32_t>(1, outputWidth / static_cast<uint32_t>(event.scale))
			: 0;
		const uint32_t sourceHeight = hasSize
			? std::max<uint32_t>(1, outputHeight / static_cast<uint32_t>(event.scale))
			: 0;
		const std::string assetId = event.assetId.substr(0, event.assetId.find(' '));
		std::string frameGroup;
		std::string frameIndex;
		const size_t groupMarker = event.assetId.find(" group ");
		if(groupMarker != std::string::npos)
		{
			const size_t begin = groupMarker + 7;
			size_t end = event.assetId.find(' ', begin);
			if(end == std::string::npos)
				end = event.assetId.size();
			frameGroup = event.assetId.substr(begin, end - begin);
		}
		const size_t frameMarker = event.assetId.find(" frame ");
		if(frameMarker != std::string::npos)
		{
			const size_t begin = frameMarker + 7;
			size_t end = event.assetId.find(' ', begin);
			if(end == std::string::npos)
				end = event.assetId.size();
			frameIndex = event.assetId.substr(begin, end - begin);
		}
		const int64_t totalUs = event.durationMs >= 0
			? event.durationMs * 1000
			: -1;
		const std::filesystem::path sourceLocation =
			HighResMvp::pathFromUtf8(event.sourceArchive);
		const std::string path = relativeCsvPath(
			sourceLocation,
			event.resourceType == "zip" ? outputDirectory : manifestBaseDirectory
		);
		const std::vector<std::string> values{
			std::to_string(++csvRowNumber),
			timestamp(),
			event.category,
			path,
			event.sourceEntry,
			event.resourcePath.empty() ? assetId : event.resourcePath,
			event.resourceType.empty() ? "image" : event.resourceType,
			frameGroup,
			frameIndex,
			event.contentHash,
			std::to_string(sourceWidth),
			std::to_string(sourceHeight),
			std::to_string(event.scale),
			status,
			std::to_string(event.sourceBytes),
			relativeCsvPath(
				HighResMvp::pathFromUtf8(event.outputPath),
				outputDirectory
			),
			std::to_string(event.outputBytes),
			std::to_string(event.sourceReadUs),
			std::to_string(event.decodeUs),
			std::to_string(event.prepareUs),
			std::to_string(event.upscaleUs),
			std::to_string(event.reconstructUs),
			std::to_string(event.postprocessUs),
			std::to_string(event.downscaleUs),
			std::to_string(event.encodeUs),
			std::to_string(event.commitUs),
			std::to_string(totalUs),
		};
		std::string row;
		for(const std::string & value : values)
			row += csvField(value) + ',';
		if(!row.empty())
			row.back() = '\n';

		std::lock_guard lock(mutex);
		std::ofstream csv(csvPath, std::ios::binary | std::ios::app);
		if(csv)
			csv << row;
	}

	void recordPipelineUtilization(const HighResMvp::GenerationEvent & event)
	{
		if(event.durationMs < 0)
			return;

		const auto eventFinished = std::chrono::steady_clock::now();
		++pipelineTaskCount;
		pipelineTaskTotalUs += event.durationMs * 1000;

		std::array<int64_t, 8> stageDurations{};
		stageDurations[0] = std::max<int64_t>(0, event.sourceReadUs)
			+ std::max<int64_t>(0, event.decodeUs);
		stageDurations[1] = std::max<int64_t>(0, event.prepareUs);
		stageDurations[2] = std::max<int64_t>(0, event.upscaleUs);
		stageDurations[3] = std::max<int64_t>(0, event.reconstructUs);
		stageDurations[4] = std::max<int64_t>(0, event.postprocessUs);
		stageDurations[5] = std::max<int64_t>(0, event.downscaleUs);
		stageDurations[6] = std::max<int64_t>(0, event.encodeUs);
		stageDurations[7] = std::max<int64_t>(0, event.commitUs);

		int64_t suffixUs = 0;
		for(size_t index = stageDurations.size(); index > 0; --index)
		{
			const size_t stageIndex = index - 1;
			const int64_t durationUs = stageDurations[stageIndex];
			if(durationUs <= 0)
				continue;

			const auto stageFinished =
				eventFinished - std::chrono::microseconds(suffixUs);
			const auto stageStarted =
				stageFinished - std::chrono::microseconds(durationUs);
			pipelineStageBusyUs[stageIndex] += durationUs;
			if(!pipelineStageFirstStart[stageIndex])
				pipelineStageFirstStart[stageIndex] = stageStarted;
			pipelineStageLastEnd[stageIndex] = stageFinished;
			suffixUs += durationUs;
		}

		if(pipelineTaskCount % 100 == 0)
			appendPipelineUtilization();
	}

	void appendPipelineUtilization(bool final = false)
	{
		static constexpr std::array<const char *, 8> stageNames{
			"decode",
			"prepare",
			"upscale",
			"reconstruct",
			"postprocess",
			"downscale",
			"encode",
			"commit",
		};

		const int64_t wallUs = std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::steady_clock::now() - started
		).count();
		std::ostringstream line;
		line
			<< "PIPELINE utilization tasks=" << pipelineTaskCount
			<< " window_ms=" << wallUs / 1000
			<< " task_sum_ms=" << pipelineTaskTotalUs / 1000;
		if(final)
			line << " final=1";
		const GpuStatistics gpu = gpuStatisticsSnapshot();
		if(gpu.latest.memoryUsedMb >= 0 && gpu.latest.memoryTotalMb > 0)
		{
			line
				<< " gpu_vram_used_mb=" << gpu.latest.memoryUsedMb
				<< " gpu_vram_total_mb=" << gpu.latest.memoryTotalMb
				<< " gpu_vram_used=" << std::fixed << std::setprecision(1)
				<< 100.0 * static_cast<double>(gpu.latest.memoryUsedMb)
					/ static_cast<double>(gpu.latest.memoryTotalMb)
				<< '%'
				<< " gpu_vram_used_max="
				<< 100.0 * static_cast<double>(gpu.memoryUsedMaxMb)
					/ static_cast<double>(gpu.latest.memoryTotalMb)
				<< '%';
		}
		else
		{
			line << " gpu_vram_used=unavailable";
		}
		const auto append = [&line, this, wallUs](const char * name, size_t index)
		{
			const int64_t busyUs = pipelineStageBusyUs[index];
			const int64_t spanUs =
				pipelineStageFirstStart[index] && pipelineStageLastEnd[index]
				? std::max<int64_t>(
					1,
					std::chrono::duration_cast<std::chrono::microseconds>(
						*pipelineStageLastEnd[index]
							- *pipelineStageFirstStart[index]
					).count()
				)
				: 0;
			const double percent = spanUs > 0
				? 100.0 * static_cast<double>(busyUs)
					/ static_cast<double>(spanUs)
				: 0.0;
			const double wallPercent = wallUs > 0
				? 100.0 * static_cast<double>(busyUs)
					/ static_cast<double>(wallUs)
				: 0.0;
			line
				<< ' ' << name << "_busy_ms=" << busyUs / 1000
				<< ' ' << name << "_span_ms=" << spanUs / 1000
				<< ' ' << name << '=' << std::fixed << std::setprecision(1)
				<< percent << '%'
				<< ' ' << name << "_wall="
				<< std::fixed << std::setprecision(1)
				<< wallPercent << '%';
		};
		for(size_t index = 0; index < stageNames.size(); ++index)
			append(stageNames[index], index);
		appendLog(line.str());

		if(final)
		{
			size_t bottleneck = 0;
			int64_t cpuBusyUs = 0;
			for(size_t index = 0; index < pipelineStageBusyUs.size(); ++index)
			{
				if(index != 2)
					cpuBusyUs += pipelineStageBusyUs[index];
				if(pipelineStageBusyUs[index] > pipelineStageBusyUs[bottleneck])
					bottleneck = index;
			}
			const double upscaleWallPercent = wallUs > 0
				? 100.0 * static_cast<double>(pipelineStageBusyUs[2])
					/ static_cast<double>(wallUs)
				: 0.0;
			const double cpuWallPercent = wallUs > 0
				? 100.0 * static_cast<double>(cpuBusyUs)
					/ static_cast<double>(wallUs)
				: 0.0;
			const double gpuNonUpscaleWall = std::clamp(
				100.0 - upscaleWallPercent,
				0.0,
				100.0
			);
			const double gpuIdleEstimate = gpu.utilizationSamples > 0
				? 100.0 * static_cast<double>(gpu.idleSamples)
					/ static_cast<double>(gpu.utilizationSamples)
				: gpuNonUpscaleWall;
			std::ostringstream summary;
			summary
				<< "PERF bottleneck=" << stageNames[bottleneck]
				<< " scheduler=asset-overlap"
				<< " wall_ms=" << wallUs / 1000
				<< " gpu_upscale_wall=" << std::fixed << std::setprecision(1)
				<< upscaleWallPercent << '%'
				<< " gpu_idle_estimate=" << gpuIdleEstimate << '%'
				<< " gpu_non_upscale_wall=" << gpuNonUpscaleWall << '%'
				<< " cpu_stage_wall=" << cpuWallPercent << '%'
				<< " asset_workers=4"
				<< " postprocess_threads=" << std::clamp(
					std::thread::hardware_concurrency(),
					1u,
					8u
				);
			appendLog(summary.str());
		}
	}

	void writeEvent(const HighResMvp::GenerationEvent & event)
	{
		switch(event.kind)
		{
		case HighResMvp::GenerationEventKind::RESOURCE_GENERATED:
			outputBytes += event.outputBytes >= 0 ? event.outputBytes : 0;
			appendCsvRow(event, "generated");
			recordPipelineUtilization(event);
			break;
		case HighResMvp::GenerationEventKind::SKIPPED:
			outputBytes += event.outputBytes >= 0 ? event.outputBytes : 0;
			appendCsvRow(event, "reused");
			break;
		case HighResMvp::GenerationEventKind::PACK_GENERATED:
			outputBytes += event.outputBytes >= 0 ? event.outputBytes : 0;
			appendCsvRow(event, "generated");
			appendLog(
				"TASK status=generated type=zip category=" + event.category
				+ " duration_ms=" + std::to_string(event.durationMs)
				+ " output_bytes=" + std::to_string(event.outputBytes)
				+ " output=" + relativeOutputPath(
					HighResMvp::pathFromUtf8(event.outputPath)
				)
			);
			break;
		case HighResMvp::GenerationEventKind::PROGRESS:
			if(event.stage == "Run"
				&& event.total > 0
				&& (event.completed >= event.total
					|| event.completed >= lastLoggedCompleted + 50))
			{
				lastLoggedCompleted = event.completed;
				appendLog(
					"PROGRESS completed=" + std::to_string(event.completed)
					+ "/" + std::to_string(event.total)
					+ " asset=" + event.assetId
				);
			}
			break;
		case HighResMvp::GenerationEventKind::WARNING:
			appendLog("WARNING stage=" + event.stage + " asset=" + event.assetId + " " + event.message);
			break;
		case HighResMvp::GenerationEventKind::ERROR_MESSAGE:
			appendLog("ERROR stage=" + event.stage + " asset=" + event.assetId + " " + event.message);
			break;
		case HighResMvp::GenerationEventKind::LOG:
			appendLog(event.message);
			break;
		case HighResMvp::GenerationEventKind::METRICS:
			break;
		}
	}

	HANDLE pipe;
	HighResPipeline::CancellationToken & cancellation;
	std::filesystem::path logPath;
	std::filesystem::path csvPath;
	std::filesystem::path manifestBaseDirectory;
	std::filesystem::path outputDirectory;
	std::chrono::steady_clock::time_point started;
	std::mutex mutex;
	std::mutex eventMutex;
	size_t csvRowNumber = 0;
	size_t lastLoggedCompleted = 0;
	size_t pipelineTaskCount = 0;
	std::array<int64_t, 8> pipelineStageBusyUs{};
	std::array<
		std::optional<std::chrono::steady_clock::time_point>,
		8
	> pipelineStageFirstStart;
	std::array<
		std::optional<std::chrono::steady_clock::time_point>,
		8
	> pipelineStageLastEnd;
	int64_t pipelineTaskTotalUs = 0;
	int64_t outputBytes = 0;
	std::atomic_bool finished{false};
	std::mutex gpuMutex;
	GpuStatistics gpuStatistics;
	CpuTimes previousSystemCpuTimes;
	bool hasPreviousSystemCpuTimes = false;
	std::chrono::steady_clock::time_point lastMetricsLog;
	std::jthread gpuMonitor;
};

bool readSubmit(
	HANDLE pipe,
	HighResMvp::GenerationJob & job,
	std::filesystem::path & logPath,
	std::filesystem::path & csvPath,
	std::string & error
)
{
	std::string message;
	if(!HighResMvp::readControlMessage(pipe, message, error))
		return false;

	discord::json::Value root;
	if(!discord::json::parse(message, root) || !root.is_object())
	{
		error = "Invalid submit message.";
		return false;
	}
	const discord::json::Value * type = root.get("type");
	const discord::json::Value * baseDirectory = root.get("baseDirectory");
	const discord::json::Value * jobValue = root.get("job");
	if(type == nullptr || !type->is_string() || type->str() != "submit"
		|| baseDirectory == nullptr || !baseDirectory->is_string()
		|| jobValue == nullptr || !jobValue->is_object())
	{
		error = "Control pipe expected a submit message.";
		return false;
	}

	const std::filesystem::path base = HighResMvp::pathFromUtf8(
		baseDirectory->str()
	);
	job = HighResMvp::decodeGenerationJob(
		discord::json::stringify(*jobValue),
		base / L".control-pipe-job.json"
	);
	job.baseDirectory = base;
	const auto readOptionalPath = [&root](const char * key) -> std::filesystem::path
	{
		const discord::json::Value * value = root.get(key);
		if(value == nullptr || !value->is_string() || value->str().empty())
			return {};
		return HighResMvp::pathFromUtf8(value->str());
	};
	logPath = readOptionalPath("logPath");
	csvPath = readOptionalPath("csvPath");
	return true;
}

bool readHelloAck(HANDLE pipe, std::string & error)
{
	std::string message;
	if(!HighResMvp::readControlMessage(pipe, message, error))
		return false;

	discord::json::Value root;
	if(!discord::json::parse(message, root) || !root.is_object())
	{
		error = "Invalid control protocol handshake.";
		return false;
	}
	const discord::json::Value * type = root.get("type");
	const discord::json::Value * version = root.get("protocolVersion");
	if(type == nullptr || !type->is_string() || type->str() != "helloAck"
		|| version == nullptr || !version->is_number()
		|| static_cast<int>(version->num()) != HighResMvp::controlProtocolVersion)
	{
		error = "Unsupported control protocol version.";
		return false;
	}
	return true;
}

void readControlMessages(
	HANDLE pipe,
	HighResPipeline::CancellationToken & cancellation,
	std::atomic_bool & finished
)
{
	while(!finished.load(std::memory_order_acquire))
	{
		DWORD available = 0;
		if(!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
		{
			if(!finished.load(std::memory_order_acquire))
				cancellation.cancel();
			return;
		}
		if(available == 0)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			continue;
		}

		std::string message;
		std::string error;
		if(!HighResMvp::readControlMessage(pipe, message, error))
		{
			if(!finished.load(std::memory_order_acquire))
				cancellation.cancel();
			return;
		}

		discord::json::Value root;
		if(!discord::json::parse(message, root) || !root.is_object())
			continue;
		const discord::json::Value * type = root.get("type");
		if(type != nullptr && type->is_string() && type->str() == "cancel")
		{
			cancellation.cancel();
			return;
		}
	}
}
}

namespace HighResMvp
{
int runControlPipeWorker(
	const std::wstring & pipeName,
	const GenerationRunOptions & options
)
{
	PipeHandle pipe(CreateNamedPipeW(
		pipeName.c_str(),
		PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
			| PIPE_REJECT_REMOTE_CLIENTS,
		1,
		64 * 1024,
		64 * 1024,
		0,
		nullptr
	));
	if(pipe.get() == INVALID_HANDLE_VALUE)
	{
		std::cerr << "Failed to create the control pipe: "
			<< GetLastError() << '\n';
		return 1;
	}

	if(!ConnectNamedPipe(pipe.get(), nullptr)
		&& GetLastError() != ERROR_PIPE_CONNECTED)
	{
		std::cerr << "Failed to connect the control pipe: "
			<< GetLastError() << '\n';
		return 1;
	}

	GenerationJob job;
	std::filesystem::path logPath;
	std::filesystem::path csvPath;
	std::string error;
	if(!HighResMvp::writeControlMessage(
		pipe.get(),
		HighResMvp::generationHelloToJson(),
		error))
	{
		std::cerr << error << '\n';
		return 1;
	}
	if(!readHelloAck(pipe.get(), error))
	{
		std::cerr << error << '\n';
		return 1;
	}
	if(!readSubmit(pipe.get(), job, logPath, csvPath, error))
	{
		std::cerr << error << '\n';
		return 1;
	}

	HighResPipeline::CancellationToken cancellation;
	std::atomic_bool finished = false;
	std::jthread reader([&]()
	{
		readControlMessages(pipe.get(), cancellation, finished);
	});

	PipeEventSink events(
		pipe.get(),
		cancellation,
		job,
		std::move(logPath),
		std::move(csvPath)
	);
	LocalGenerationService service;
	GenerationRunSummary result;
	try
	{
		result = service.run(
			job,
			options,
			events,
			cancellation
		);
	}
	catch(const std::exception & exception)
	{
		std::cerr << "Error: " << exception.what() << std::endl;
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			"Core",
			{},
			exception.what(),
		});
		result.exitCode = 1;
		result.modId = job.output.mod.id;
	}
	catch(...)
	{
		std::cerr << "Error: unknown failure." << std::endl;
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			"Core",
			{},
			"Unknown core failure.",
		});
		result.exitCode = 1;
		result.modId = job.output.mod.id;
	}
	events.finish(result);

	finished.store(true, std::memory_order_release);
	reader.join();

	std::string writeError;
	writeControlMessage(
		pipe.get(),
		generationResultToJson(result),
		writeError
	);
	FlushFileBuffers(pipe.get());
	DisconnectNamedPipe(pipe.get());
	return result.exitCode;
}
}
