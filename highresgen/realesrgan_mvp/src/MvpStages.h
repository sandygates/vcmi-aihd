/*
 * MvpStages.h, part of VCMI engine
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

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>

class GFPGANFaceRestorer;

namespace HighResMvp
{
struct DecodedImage;
class IRealEsrganBackend;
class ISeedVr2Backend;
class ImageMemoryCache;
struct TerrainTileFamily;

struct MvpConfig
{
	std::filesystem::path inputPath;
	std::filesystem::path outputPath;
	std::filesystem::path modelDirectory;
	std::shared_ptr<const DecodedImage> inputImage;
	std::shared_ptr<IRealEsrganBackend> realEsrganBackend;
	std::shared_ptr<ISeedVr2Backend> seedVr2Backend;
	std::shared_ptr<ImageMemoryCache> cache;
	std::shared_ptr<ImageMemoryCache> seedVr2Precomputed;
	std::shared_ptr<GFPGANFaceRestorer> faceRestorer;
	std::shared_ptr<const TerrainTileFamily> terrainFamily;
	std::wstring model;
	int scale = 4;
	int gpu = -1;
	std::optional<int> seedVr2Seed;
	int quantizationBits = 0;
	int denoiseRadius = 2;
	float denoiseSpatialSigma = 1.8f;
	float denoiseColorSigma = 18.0f;
	uint32_t terrainFrameIndex = 0;
	bool terrainTile = false;
	bool preserveMineDetail = false;
	bool restoreCutoutEdgeColors = false;
	std::optional<ManifestEdgeFeather> edgeFeather;
};

/// Feathers sprite outer alpha boundaries inward inside configured 1x contour regions.
void applyEdgeFeatherRegions(
	DecodedImage & image,
	int scale,
	const ManifestEdgeFeather & edgeFeather
);

std::string seedVr2CacheKey(
	const std::wstring & model,
	int outputScale,
	int seed,
	const std::string & contentHash
);

class InputDecodeStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetRequest,
	HighResPipeline::AssetPayload>
{
public:
	explicit InputDecodeStage(
		std::filesystem::path inputPath,
		int quantizationBits = 0,
		std::shared_ptr<const DecodedImage> inputImage = {}
	);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> submit(
		HighResPipeline::AssetRequest input,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	std::filesystem::path inputPath;
	std::shared_ptr<const DecodedImage> inputImage;
	int quantizationBits = 0;
	std::atomic_bool cancelled = false;
};

class RealEsrganStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::AssetPayload>
{
public:
	explicit RealEsrganStage(MvpConfig config);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> submit(
		HighResPipeline::AssetPayload payload,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class SeedVr2Stage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::AssetPayload>
{
public:
	explicit SeedVr2Stage(MvpConfig config);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> submit(
		HighResPipeline::AssetPayload payload,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class GfpganStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::AssetPayload>
{
public:
	explicit GfpganStage(MvpConfig config);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> submit(
		HighResPipeline::AssetPayload payload,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class DenoiseStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::AssetPayload>
{
public:
	explicit DenoiseStage(MvpConfig config = {});

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> submit(
		HighResPipeline::AssetPayload payload,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class FinalizeScaleStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::ScaledAsset>
{
public:
	explicit FinalizeScaleStage(MvpConfig config = {});

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::ScaledAsset>> submit(
		HighResPipeline::AssetPayload payload,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class PngEncodeStage final : public HighResPipeline::Stage<
	HighResPipeline::ScaledAsset,
	HighResPipeline::EncodedAsset>
{
public:
	explicit PngEncodeStage(MvpConfig config);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::EncodedAsset>> submit(
		HighResPipeline::ScaledAsset input,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};

class FileCommitStage final : public HighResPipeline::Stage<
	HighResPipeline::EncodedAsset,
	HighResPipeline::CommittedAsset>
{
public:
	explicit FileCommitStage(MvpConfig config);

	std::string name() const override;
	std::future<HighResPipeline::Result<HighResPipeline::CommittedAsset>> submit(
		HighResPipeline::EncodedAsset input,
		HighResPipeline::StageContext & context
	) override;
	void closeInput() override;
	void cancel() override;

private:
	MvpConfig config;
	std::atomic_bool cancelled = false;
};
}
