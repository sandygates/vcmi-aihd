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
#include <map>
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
	SEEDVR2,
	KANDINSKY_IMAGESR_20_FLASH,
	NONE,
};

enum class ReconstructMethod
{
	NONE,
};

enum class FaceRestorationDevice
{
	AUTO,
	CPU,
	GPU,
};

enum class DownscaleMethod
{
	AREA,
};

enum class CategoryAlgorithm
{
	INHERIT,
	REALESRGAN,
	GFPGAN,
	SEEDVR2_3B,
	KANDINSKY_IMAGESR_20_FLASH,
	TERRAIN_SEAM_HD,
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
	std::string modelDirectory;
	std::string model = "realesrgan-x4plus";
	int gpuDevice = -1;
};

struct ManifestFaceRestoration
{
	bool enabled = false;
	FaceRestorationDevice device = FaceRestorationDevice::AUTO;
	std::string modelPath;
};

struct ManifestQuantization
{
	QuantizationMode mode = QuantizationMode::SOURCE;
	int bits = 8;
};

struct ManifestDenoise
{
	std::optional<bool> enabled;
	int radius = 2;
	float spatialSigma = 1.8f;
	float colorSigma = 18.0f;
};

struct GenerationProcessingConfig
{
	std::optional<ManifestQuantization> quantization;
	std::optional<ManifestDenoise> denoise;
};

struct ManifestAnimations
{
	bool enabled = true;
	bool writeLayouts = true;
};

struct ManifestImageRefineRuntime
{
	std::string configPath;
	std::string comfyDir;
	std::string pythonExecutable;
	std::string modelsDir;
	std::string defaultModel = "flux2-klein-4b";
};

struct ManifestGeneration
{
	std::vector<int> scales;
	ManifestPipeline pipeline;
	ManifestRealEsrgan realesrgan;
	ManifestFaceRestoration faceRestoration;
	ManifestQuantization quantization;
	ManifestDenoise denoise;
	ManifestAnimations animations;
	ManifestImageRefineRuntime imageRefine;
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
	std::string originPath;
	std::string originEntry;
};

struct ManifestRefineContourPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct ManifestRefineContour
{
	bool include = true;
	/// Polygon vertices in 1x source pixel coordinates.
	std::vector<ManifestRefineContourPoint> points;
};

struct ManifestRefine
{
	std::string prompt;
	std::string model;
	std::optional<int> seed;
	std::optional<int> steps;
	std::optional<double> cfg;
	std::optional<int> resolution;
	std::optional<bool> tiled;
	std::optional<int> tileOverlap;
	std::optional<int> contextPadding;
	std::optional<int> feather;
	std::optional<bool> matting;
	std::optional<bool> preserveColor;
	std::string referenceImage;
	std::vector<ManifestRefineContour> contours;

	bool empty() const
	{
		return prompt.empty();
	}
};

struct ManifestEdgeFeather
{
	/// Feather width in 1x source pixels (multiplied by output scale).
	double width = 2.0;
	std::vector<ManifestRefineContour> contours;

	bool empty() const
	{
		for(const ManifestRefineContour & contour : contours)
		{
			if(contour.include && contour.points.size() >= 3)
				return false;
		}
		return true;
	}
};

struct ManifestInput
{
	std::string id;
	GenerationSource source;
	ManifestInputMode mode = ManifestInputMode::AUTO;
	ManifestInputType type = ManifestInputType::AUTO;
	std::optional<bool> animation;
	std::optional<int> seed;
	/// 1-based frame index -> fixed seed.
	std::map<int, int> frameSeeds;
	std::optional<ManifestRefine> refine;
	/// 1-based frame index -> per-frame post-processing refine configuration.
	std::map<int, ManifestRefine> frameRefines;
	std::optional<ManifestEdgeFeather> edgeFeather;
	/// 1-based frame index -> per-frame boundary feather configuration.
	std::map<int, ManifestEdgeFeather> frameEdgeFeathers;
	std::optional<ManifestQuantization> quantization;
	std::optional<ManifestDenoise> denoise;
	bool recursive = false;
	std::vector<std::string> include;
	std::vector<std::string> exclude;
	std::string output;
	std::vector<int> scales;
	bool skip = false;
};

struct ManifestCategory
{
	std::string id;
	CategoryAlgorithm algorithm = CategoryAlgorithm::INHERIT;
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
	std::string category;
	std::string file;
	std::string role = "base";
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
	std::string category;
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

struct ManifestMappingContourPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct ManifestMappingContour
{
	bool include = true;
	std::vector<ManifestMappingContourPoint> points;
};

struct ManifestMappingOperation
{
	std::string type;
	std::string input;
	std::string output;
	std::string guide;
	std::string fit = "contain";
	std::string anchor;
	std::string mode;
	std::string color;
	double x = 0.0;
	double y = 0.0;
	double width = 0.0;
	double height = 0.0;
	double left = 0.0;
	double top = 0.0;
	double opacity = 1.0;
	double angle = 0.0;
	int tolerance = 0;
	int threshold = 0;
	int sourceWidth = 0;
	int sourceHeight = 0;
	std::vector<ManifestMappingContour> contours;
	bool horizontal = false;
	bool vertical = false;
	bool scaleWithOutput = false;
};

struct ManifestMapping
{
	bool generic = false;
	bool enabled = true;
	std::string id;
	std::string action;
	std::string mode;
	std::string scope;
	ManifestMappingSource source;
	std::vector<ManifestMappingSource> sources;
	ManifestMappingTarget target;
	std::vector<int> scales;
	std::vector<ManifestMappingOperation> operations;
	ManifestMappingProcessing processing;
	std::string metadataJson = "{}";
};

struct ManifestExecution
{
	CacheMode cacheMode = CacheMode::REUSE;
	bool continueOnError = false;
	std::string cancelFile;
};

using GenerationInput = ManifestInput;
using GenerationCategory = ManifestCategory;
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
	std::vector<ManifestCategory> categories;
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
GenerationProcessingConfig loadProcessingConfig(
	const std::filesystem::path & path
);
GenerationProcessingConfig parseProcessingConfig(
	std::string_view json,
	const std::filesystem::path & path
);

std::filesystem::path resolveManifestPath(
	const GenerationJob & manifest,
	const std::string & value
);

std::string resolveManifestRelativePath(
	const GenerationJob & manifest,
	const std::string & value
);
}
