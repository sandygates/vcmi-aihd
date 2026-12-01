/*
 * RealEsrganProcess.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "highresgen/pipeline/Stage.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace HighResMvp
{
enum class ProcessStatus
{
	Completed,
	Cancelled,
	Failed,
};

struct ProcessResult
{
	ProcessStatus status = ProcessStatus::Failed;
	uint32_t exitCode = 0;
	std::string error;
};

ProcessResult runProcess(
	const std::filesystem::path & executable,
	const std::vector<std::wstring> & arguments,
	HighResPipeline::CancellationToken & cancellation
);

ProcessResult runProcessInDirectory(
	const std::filesystem::path & executable,
	const std::vector<std::wstring> & arguments,
	HighResPipeline::CancellationToken & cancellation,
	const std::filesystem::path & workingDirectory,
	std::string_view processName
);

std::filesystem::path executableDirectory();
std::string wideToUtf8(std::wstring_view text);
}
