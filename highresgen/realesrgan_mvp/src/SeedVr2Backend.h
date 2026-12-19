/*
 * SeedVr2Backend.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ImageCodec.h"

#include "highresgen/pipeline/Stage.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace HighResMvp
{
inline constexpr int defaultSeedVr2Seed = 0;

enum class SeedVr2BackendStatus
{
	COMPLETED,
	CANCELLED,
	FAILED,
};

class ISeedVr2Backend
{
public:
	virtual ~ISeedVr2Backend() = default;

	virtual std::string name() const = 0;
	virtual int defaultSeed() const = 0;
	virtual SeedVr2BackendStatus upscale(
		const DecodedImage & source,
		DecodedImage & output,
		int scale,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		std::optional<int> seedOverride = std::nullopt
	) = 0;
	virtual SeedVr2BackendStatus upscaleAnimation(
		const std::vector<const DecodedImage *> & sources,
		std::vector<DecodedImage> & outputs,
		int scale,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		std::optional<int> seedOverride = std::nullopt
	) = 0;
};

struct SeedVr2BackendConfiguration
{
	std::filesystem::path modelDirectory;
	std::wstring model = L"seedvr2_3b_int8";
	int gpu = -1;
	int seed = defaultSeedVr2Seed;
};

std::shared_ptr<ISeedVr2Backend> makeSeedVr2Backend(
	const SeedVr2BackendConfiguration & configuration,
	std::string & error
);
}
