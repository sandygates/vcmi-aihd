/*
 * ManifestRunner.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Manifest.h"

#include "highresgen/pipeline/Stage.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace HighResMvp
{
enum class GenerationEventKind
{
	PROGRESS,
	LOG,
	WARNING,
	ERROR_MESSAGE,
	RESOURCE_GENERATED,
	SKIPPED,
};

struct GenerationEvent
{
	GenerationEventKind kind = GenerationEventKind::LOG;
	std::string stage;
	std::string assetId;
	std::string message;
	size_t completed = 0;
	size_t total = 0;
	int scale = 0;
	std::optional<int64_t> estimatedRemainingMs;
	std::string outputPath;
};

class GenerationEventSink
{
public:
	virtual ~GenerationEventSink() = default;
	virtual void report(const GenerationEvent & event) = 0;
};

class NullGenerationEventSink final : public GenerationEventSink
{
public:
	void report(const GenerationEvent &) override
	{}
};

struct GenerationRunOptions
{
	std::filesystem::path realEsrganPath;
	std::filesystem::path modelDirectory;
	std::filesystem::path diffBirDirectory;
	std::filesystem::path diffBirPython;
	std::optional<std::wstring> model;
	std::optional<int> gpu;
	std::optional<int> diffBirSteps;
	std::optional<std::string> diffBirDevice;
	std::optional<std::string> diffBirPrecision;
	bool force = false;
};

using ManifestRunOverrides = GenerationRunOptions;

struct GenerationRunSummary
{
	int exitCode = 1;
	bool cancelled = false;
	size_t generated = 0;
	size_t skipped = 0;
	size_t failed = 0;
	std::filesystem::path outputDirectory;
	std::string modId;
};

GenerationRunSummary runGenerationJob(
	const GenerationJob & job,
	const GenerationRunOptions & options,
	GenerationEventSink & events,
	HighResPipeline::CancellationToken & cancellation
);

class GenerationService
{
public:
	virtual ~GenerationService() = default;
	virtual GenerationRunSummary run(
		const GenerationJob & job,
		const GenerationRunOptions & options,
		GenerationEventSink & events,
		HighResPipeline::CancellationToken & cancellation
	) = 0;
};

class LocalGenerationService final : public GenerationService
{
public:
	GenerationRunSummary run(
		const GenerationJob & job,
		const GenerationRunOptions & options,
		GenerationEventSink & events,
		HighResPipeline::CancellationToken & cancellation
	) override;
};

int runManifest(
	const std::filesystem::path & manifestPath,
	const GenerationRunOptions & overrides
);
}
