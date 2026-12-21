/*
 * SystemMetrics.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstdint>
#include <string>

namespace HighResMvp
{
struct GpuStatus
{
	int memoryUsedMb = -1;
	int memoryTotalMb = -1;
	int utilizationPercent = -1;
	int memoryUtilizationPercent = -1;
	double powerDrawWatts = -1.0;
	double powerLimitWatts = -1.0;
	int temperatureC = -1;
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

SystemMetrics querySystemMetrics(
	CpuTimes & previousCpuTimes,
	bool & hasPreviousCpuTimes
);
GpuStatus parseNvidiaGpuStatus(const std::string & output);
}
