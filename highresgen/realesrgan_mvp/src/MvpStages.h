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

#include "highresgen/pipeline/Stage.h"

#include <atomic>
#include <filesystem>
#include <future>
#include <string>

namespace HighResMvp
{
struct MvpConfig
{
	std::filesystem::path inputPath;
	std::filesystem::path outputPath;
	std::filesystem::path temporaryImagePath;
	std::filesystem::path realEsrganExecutable;
	std::filesystem::path modelDirectory;
	std::filesystem::path diffBirDirectory;
	std::filesystem::path diffBirPython;
	std::filesystem::path cacheDirectory;
	std::filesystem::path workDirectory;
	std::wstring model;
	int scale = 4;
	int gpu = -1;
	int diffBirSteps = 10;
	std::string diffBirDevice = "cuda";
	std::string diffBirPrecision = "fp32";
	double diffBirCfgScale = 4.0;
	int quantizationBits = 0;
};

class InputDecodeStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetRequest,
	HighResPipeline::AssetPayload>
{
public:
	explicit InputDecodeStage(
		std::filesystem::path inputPath,
		int quantizationBits = 0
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

class FinalizeScaleStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::ScaledAsset>
{
public:
	explicit FinalizeScaleStage(MvpConfig config);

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

class DiffBirStage final : public HighResPipeline::Stage<
	HighResPipeline::AssetPayload,
	HighResPipeline::AssetPayload>
{
public:
	explicit DiffBirStage(MvpConfig config);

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
