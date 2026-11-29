/*
 * GenerationWorkerClient.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ManifestRunner.h"

#include <filesystem>

namespace HighResMvp
{
class GenerationWorkerClient final : public GenerationService
{
public:
	explicit GenerationWorkerClient(std::filesystem::path workerExecutable);

	GenerationRunSummary run(
		const GenerationJob & job,
		const GenerationRunOptions & options,
		GenerationEventSink & events,
		HighResPipeline::CancellationToken & cancellation
	) override;

private:
	GenerationRunSummary runImpl(
		const GenerationJob & job,
		const GenerationRunOptions & options,
		GenerationEventSink & events,
		HighResPipeline::CancellationToken & cancellation
	);

	std::filesystem::path workerExecutable;
};
}
