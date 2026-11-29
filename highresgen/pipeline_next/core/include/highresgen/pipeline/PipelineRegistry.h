/*
 * PipelineRegistry.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Pipeline.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace HighResPipeline
{
enum class PipelineSlot
{
	Decode,
	Prepare,
	Upscale,
	Reconstruct,
	Postprocess,
	Downscale,
	Encode,
	Commit,
};

std::string pipelineSlotName(PipelineSlot slot);

struct PipelinePlan
{
	std::string name;
	std::string decode;
	std::string prepare;
	std::string upscale;
	std::string reconstruct;
	std::string postprocess;
	std::string downscale;
	std::string encode;
	std::string commit;
};

class PipelineRegistry
{
public:
	using DecodeFactory = std::function<std::shared_ptr<Stage<AssetRequest, AssetPayload>>()>;
	using TransformFactory = std::function<std::shared_ptr<Stage<AssetPayload, AssetPayload>>()>;
	using DownscaleFactory = std::function<std::shared_ptr<Stage<AssetPayload, ScaledAsset>>()>;
	using EncodeFactory = std::function<std::shared_ptr<Stage<ScaledAsset, EncodedAsset>>()>;
	using CommitFactory = std::function<std::shared_ptr<Stage<EncodedAsset, CommittedAsset>>()>;

	void registerDecode(std::string name, DecodeFactory factory);
	void registerTransform(PipelineSlot slot, std::string name, TransformFactory factory);
	void registerDownscale(std::string name, DownscaleFactory factory);
	void registerEncode(std::string name, EncodeFactory factory);
	void registerCommit(std::string name, CommitFactory factory);

	Result<PipelineRecipe> build(const PipelinePlan & plan) const;

private:
	std::map<std::string, DecodeFactory> decodeFactories;
	std::map<std::string, TransformFactory> prepareFactories;
	std::map<std::string, TransformFactory> upscaleFactories;
	std::map<std::string, TransformFactory> reconstructFactories;
	std::map<std::string, TransformFactory> postprocessFactories;
	std::map<std::string, DownscaleFactory> downscaleFactories;
	std::map<std::string, EncodeFactory> encodeFactories;
	std::map<std::string, CommitFactory> commitFactories;
};
}
