/*
 * SystemMetrics.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SystemMetrics.h"

#include <windows.h>

#include <algorithm>
#include <sstream>

namespace
{
uint64_t fileTimeValue(const FILETIME & value)
{
	ULARGE_INTEGER result{};
	result.LowPart = value.dwLowDateTime;
	result.HighPart = value.dwHighDateTime;
	return result.QuadPart;
}

bool queryCpuTimes(HighResMvp::CpuTimes & result)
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
}

namespace HighResMvp
{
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

GpuStatus parseNvidiaGpuStatus(const std::string & output)
{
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
}
