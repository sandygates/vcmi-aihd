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
	PACK_GENERATED,
	METRICS,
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
	int64_t durationMs = -1;
	int64_t sourceBytes = -1;
	int64_t outputBytes = -1;
	std::string contentHash;
	int64_t sourceReadUs = -1;
	int64_t decodeUs = -1;
	int64_t prepareUs = -1;
	int64_t upscaleUs = -1;
	int64_t reconstructUs = -1;
	int64_t postprocessUs = -1;
	int64_t downscaleUs = -1;
	int64_t encodeUs = -1;
	int64_t commitUs = -1;
	std::string sourcePath;
	std::string resourcePath;
	std::string category;
	std::string sourceArchive;
	std::string sourceEntry;
	std::string resourceType;
	double cpuUtilizationPercent = -1.0;
	double memoryUtilizationPercent = -1.0;
	double gpuUtilizationPercent = -1.0;
	double gpuMemoryBandwidthUtilizationPercent = -1.0;
	int64_t cacheFileCount = -1;
	int64_t cacheSizeBytes = -1;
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
	std::filesystem::path modelDirectory;
	std::filesystem::path sessionLogPath;
	std::filesystem::path sessionCsvPath;
	std::optional<std::wstring> model;
	std::optional<int> gpu;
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
