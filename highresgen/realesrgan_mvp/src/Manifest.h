/*
 * Manifest.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace HighResMvp
{
enum class ManifestInputMode
{
	AUTO,
	FILE,
	DIRECTORY,
};

enum class ManifestInputType
{
	AUTO,
	IMAGE,
	ANIMATION,
};

enum class OutputFormat
{
	PNG,
};

enum class ArchiveFormat
{
	ZIP,
};

enum class UpscaleMethod
{
	REALESRGAN,
	XBRZ,
	NONE,
};

enum class ReconstructMethod
{
	NONE,
	DIFFBIR,
	DIFFBIR_STABLE,
};

enum class DownscaleMethod
{
	AREA,
};

enum class InputAlgorithm
{
	INHERIT,
	REALESRGAN,
	XBRZ,
	SKIP,
};

enum class QuantizationMode
{
	SOURCE,
	FIXED,
	NONE,
};

enum class UnsupportedPolicy
{
	REJECT,
	WARN,
	IGNORE_UNSUPPORTED,
};

enum class CacheMode
{
	REUSE,
	REFRESH,
	DISABLED,
};

struct ManifestMod
{
	std::string id;
	std::string name;
	std::string description;
	std::string author;
	std::string version;
	std::string contact;
};

struct ManifestOutput
{
	std::string directory;
	std::string contentDirectory = "content";
	OutputFormat format = OutputFormat::PNG;
	bool resume = true;
	bool overwrite = false;
	std::string cacheDirectory;
	std::string workDirectory;
	ManifestMod mod;
};

struct ManifestPipeline
{
	UpscaleMethod upscale = UpscaleMethod::REALESRGAN;
	ReconstructMethod reconstruct = ReconstructMethod::NONE;
	DownscaleMethod downscale = DownscaleMethod::AREA;
};

struct ManifestRealEsrgan
{
	std::string executable;
	std::string modelDirectory;
	std::string model = "realesrgan-x4plus";
	int gpuDevice = -1;
	int tileSize = 0;
	bool tta = false;
};

struct ManifestQuantization
{
	QuantizationMode mode = QuantizationMode::SOURCE;
	int bits = 8;
};

struct ManifestAnimations
{
	bool enabled = true;
	bool writeLayouts = true;
};

struct ManifestGeneration
{
	std::vector<int> scales;
	ManifestPipeline pipeline;
	ManifestRealEsrgan realesrgan;
	ManifestQuantization quantization;
	ManifestAnimations animations;
	UnsupportedPolicy unsupportedPolicy = UnsupportedPolicy::REJECT;
};

struct ManifestPack
{
	std::string path;
	ArchiveFormat format = ArchiveFormat::ZIP;
	bool deterministic = true;
};

struct GenerationSource
{
	std::string path;
	std::optional<std::string> entry;
};

struct ManifestInput
{
	std::string id;
	GenerationSource source;
	ManifestInputMode mode = ManifestInputMode::AUTO;
	ManifestInputType type = ManifestInputType::AUTO;
	bool recursive = false;
	std::vector<std::string> include;
	std::vector<std::string> exclude;
	std::string output;
	std::string category;
	InputAlgorithm algorithm = InputAlgorithm::INHERIT;
	std::vector<int> scales;
	bool skip = false;
};

struct ManifestGroup
{
	std::string id;
	std::optional<ManifestPack> pack;
	std::string outputDirectory;
	std::vector<ManifestInput> files;
};

struct ManifestSelection
{
	std::vector<std::string> categories;
	std::vector<std::string> includeResources;
	std::vector<std::string> excludeResources;
};

struct ManifestMappingSource
{
	std::string group;
	std::string file;
	std::optional<size_t> groupIndex;
	std::optional<size_t> frameIndex;
};

struct ManifestCanvas
{
	uint32_t width = 0;
	uint32_t height = 0;
	int left = 0;
	int top = 0;
};

struct ManifestMappingTarget
{
	std::string group;
	std::string file;
	std::string resourceId;
	std::string kind;
	std::optional<size_t> groupIndex;
	std::optional<size_t> frameIndex;
	std::optional<ManifestCanvas> canvas;
};

struct ManifestMappingProcessing
{
	std::string algorithm;
	std::vector<std::string> operationTypes;
};

struct ManifestMapping
{
	std::string action;
	ManifestMappingSource source;
	ManifestMappingTarget target;
	std::vector<int> scales;
	ManifestMappingProcessing processing;
};

struct ManifestExecution
{
	bool multithreaded = false;
	int maxInferenceWorkers = 1;
	int maxCpuWorkers = 1;
	CacheMode cacheMode = CacheMode::REUSE;
	bool continueOnError = false;
	std::string cancelFile;
};

using GenerationInput = ManifestInput;
using GenerationGroup = ManifestGroup;
using GenerationMapping = ManifestMapping;
using GenerationInputMode = ManifestInputMode;
using GenerationInputType = ManifestInputType;

struct GenerationJob
{
	std::filesystem::path manifestPath;
	std::filesystem::path baseDirectory;
	int manifestVersion = 1;
	std::string jobId;
	std::string jobName;
	std::string jobDescription;
	std::vector<std::string> requiredCapabilities;
	std::vector<ManifestGroup> groups;
	std::vector<ManifestMapping> mappings;
	ManifestSelection selection;
	ManifestOutput output;
	ManifestGeneration generation;
	ManifestExecution execution;
};

using Manifest = GenerationJob;

GenerationJob loadManifest(const std::filesystem::path & path);
GenerationJob parseManifest(std::string_view json, const std::filesystem::path & path);
void validateManifest(const GenerationJob & manifest);

std::filesystem::path resolveManifestPath(
	const GenerationJob & manifest,
	const std::string & value
);

std::string resolveManifestRelativePath(
	const GenerationJob & manifest,
	const std::string & value
);
}
