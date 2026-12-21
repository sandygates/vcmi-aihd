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
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace
{
std::string trimField(std::string value)
{
	const auto isSpace = [](unsigned char ch)
	{
		return std::isspace(ch) != 0;
	};
	value.erase(
		value.begin(),
		std::find_if_not(value.begin(), value.end(), isSpace)
	);
	value.erase(
		std::find_if_not(value.rbegin(), value.rend(), isSpace).base(),
		value.end()
	);
	return value;
}

bool parseDoubleField(const std::string & text, double & value)
{
	const std::string trimmed = trimField(text);
	if(trimmed.empty())
		return false;
	errno = 0;
	char * end = nullptr;
	const double candidate = std::strtod(trimmed.c_str(), &end);
	if(end == trimmed.c_str()
		|| end != trimmed.c_str() + trimmed.size()
		|| errno == ERANGE
		|| !std::isfinite(candidate))
	{
		return false;
	}
	value = candidate;
	return true;
}

bool parseIntField(const std::string & text, int & value)
{
	double numeric = 0.0;
	if(!parseDoubleField(text, numeric))
		return false;
	value = static_cast<int>(std::llround(numeric));
	return true;
}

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
		if(line.find(',') != std::string::npos)
		{
			std::vector<std::string> fields;
			std::istringstream stream(line);
			std::string field;
			while(std::getline(stream, field, ','))
				fields.push_back(trimField(std::move(field)));
			if(fields.size() >= 4)
			{
				GpuStatus status;
				if(parseIntField(fields[0], status.memoryUsedMb)
					&& parseIntField(fields[1], status.memoryTotalMb)
					&& parseIntField(fields[2], status.utilizationPercent)
					&& parseIntField(fields[3], status.memoryUtilizationPercent))
				{
					if(fields.size() >= 5)
					{
						double powerDraw = -1.0;
						if(parseDoubleField(fields[4], powerDraw) && powerDraw >= 0.0)
							status.powerDrawWatts = powerDraw;
					}
					if(fields.size() >= 6)
					{
						double powerLimit = -1.0;
						if(parseDoubleField(fields[5], powerLimit) && powerLimit > 0.0)
							status.powerLimitWatts = powerLimit;
					}
					if(fields.size() >= 7)
					{
						int tempC = -1;
						if(parseIntField(fields[6], tempC) && tempC >= 0)
							status.temperatureC = tempC;
					}
					return status;
				}
			}
			continue;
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
