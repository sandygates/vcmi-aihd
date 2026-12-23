/*
 * ImageRefineBackend.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "highresgen/pipeline/Stage.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace HighResMvp
{
enum class ImageRefineStatus
{
	COMPLETED,
	CANCELLED,
	FAILED,
};

struct ImageRefineContourPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct ImageRefineContour
{
	bool include = true;
	/// Polygon vertices in 1x source pixel coordinates.
	std::vector<ImageRefineContourPoint> points;
};

struct ImageRefineRequest
{
	std::filesystem::path inputPath;
	std::filesystem::path outputPath;
	std::string prompt;
	std::string model = "flux2-klein-4b";
	int seed = 42;
	int steps = 4;
	double cfg = 1.0;
	int resolution = 640;
	int scale = 1;
	bool tiled = false;
	int tileOverlap = 256;
	int contextPadding = 160;
	int feather = 16;
	bool matting = false;
	bool preserveColor = false;
	std::filesystem::path referencePath;
	std::vector<ImageRefineContour> contours;
};

struct ImageRefineBackendConfiguration
{
	std::filesystem::path configPath;
	std::filesystem::path pythonExecutable;
	std::filesystem::path comfyDirectory;
	std::filesystem::path modelsDirectory;
	std::wstring unetModel = L"flux-2-klein-4b-Q4_K_M.gguf";
	std::wstring clipModel = L"qwen_3_4b_fp8_mixed.safetensors";
	std::wstring vaeModel = L"flux2-vae.safetensors";
	std::vector<std::string> requiredModels;
	bool requireBiRefNet = false;
	int gpu = -1;
};

class IImageRefineBackend
{
public:
	virtual ~IImageRefineBackend() = default;

	virtual std::string name() const = 0;
	virtual ImageRefineStatus refineImage(
		const ImageRefineRequest & request,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	) = 0;
};

std::shared_ptr<IImageRefineBackend> makeImageRefineBackend(
	const ImageRefineBackendConfiguration & configuration,
	std::string & error
);
}
