/*
 * Pipeline.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Stage.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace HighResPipeline
{
struct PipelineRecipe
{
	std::string name;

	std::shared_ptr<Stage<AssetRequest, AssetPayload>> decode;
	std::shared_ptr<Stage<AssetPayload, AssetPayload>> prepare;
	std::shared_ptr<Stage<AssetPayload, AssetPayload>> upscale;
	std::shared_ptr<Stage<AssetPayload, AssetPayload>> reconstruct;
	std::shared_ptr<Stage<AssetPayload, AssetPayload>> postprocess;
	std::shared_ptr<Stage<AssetPayload, ScaledAsset>> downscale;
	std::shared_ptr<Stage<ScaledAsset, EncodedAsset>> encode;
	std::shared_ptr<Stage<EncodedAsset, CommittedAsset>> commit;
};

struct RunReport
{
	struct AssetTiming
	{
		std::string contentHash;
		int64_t sourceReadUs = -1;
		int64_t decodeUs = -1;
		std::map<std::string, int64_t> stageUs;
	};

	std::vector<CommittedAsset> committed;
	std::vector<StageError> failures;
	std::map<AssetId, AssetTiming> timings;
	size_t requestedAssets = 0;
};

class PipelineRunner
{
public:
	RunReport run(
		const PipelineRecipe & recipe,
		std::vector<AssetRequest> requests,
		StageContext & context
	) const;
};
}
