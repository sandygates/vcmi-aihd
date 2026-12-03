/*
 * Pipeline.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "highresgen/pipeline/Pipeline.h"

#include <charconv>
#include <chrono>
#include <exception>
#include <limits>
#include <map>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace HighResPipeline
{
Extent scaledExtent(const Extent & source, int scale)
{
	if(!source.isValid())
		throw std::invalid_argument("Source extent must be positive.");
	if(scale <= 0)
		throw std::invalid_argument("Scale must be positive.");

	const uint64_t width = static_cast<uint64_t>(source.width) * static_cast<uint64_t>(scale);
	const uint64_t height = static_cast<uint64_t>(source.height) * static_cast<uint64_t>(scale);
	const uint64_t maxExtent = std::numeric_limits<uint32_t>::max();
	if(width > maxExtent || height > maxExtent)
		throw std::overflow_error("Scaled extent exceeds the supported image size.");

	return Extent{
		static_cast<uint32_t>(width),
		static_cast<uint32_t>(height),
	};
}

namespace
{
struct FrameGeometry
{
	Extent sourceExtent;
	Extent currentExtent;

	bool operator==(const FrameGeometry &) const = default;
};

using FrameGeometries = std::map<AssetId, std::vector<FrameGeometry>>;

StageError stageMissingError(std::string stage, std::string message)
{
	return StageError{
		ErrorKind::FATAL,
		std::move(stage),
		{},
		std::move(message),
	};
}

StageError normalizeError(StageError error, const std::string & stage, const AssetId & assetId)
{
	if(error.stage.empty())
		error.stage = stage;
	if(error.assetId.empty())
		error.assetId = assetId;
	if(error.message.empty())
		error.message = "Pipeline stage failed.";
	return error;
}

FrameGeometries captureFrameGeometries(const std::vector<AssetPayload> & payloads)
{
	FrameGeometries geometries;
	for(const AssetPayload & payload : payloads)
	{
		std::vector<FrameGeometry> frameGeometries;
		frameGeometries.reserve(payload.frames.size());
		for(const FrameData & frame : payload.frames)
		{
			frameGeometries.push_back(FrameGeometry{
				frame.sourceExtent,
				frame.currentExtent,
			});
		}
		geometries[payload.id] = std::move(frameGeometries);
	}
	return geometries;
}

std::vector<AssetPayload> enforceGeometryPreservation(
	std::vector<AssetPayload> payloads,
	const FrameGeometries & expectedGeometries,
	RunReport & report
)
{
	std::vector<AssetPayload> validPayloads;
	validPayloads.reserve(payloads.size());
	for(AssetPayload & payload : payloads)
	{
		const auto expected = expectedGeometries.find(payload.id);
		bool valid = expected != expectedGeometries.end() && payload.frames.size() == expected->second.size();
		if(valid)
		{
			for(size_t index = 0; index < payload.frames.size(); ++index)
			{
				const FrameGeometry actual{
					payload.frames[index].sourceExtent,
					payload.frames[index].currentExtent,
				};
				if(actual != expected->second[index])
				{
					valid = false;
					break;
				}
			}
		}

		if(valid)
		{
			validPayloads.push_back(std::move(payload));
		}
		else
		{
			report.failures.push_back(StageError{
				ErrorKind::FATAL,
				"Postprocess",
				payload.id,
				"Postprocess changed frame geometry or frame count.",
			});
		}
	}
	return validPayloads;
}

template<typename Input, typename Output>
std::vector<Output> runStage(
	const std::shared_ptr<Stage<Input, Output>> & stage,
	const std::string & fallbackName,
	std::vector<Input> inputs,
	StageContext & context,
	RunReport & report
)
{
	std::vector<Output> outputs;
	if(inputs.empty())
		return outputs;

	if(!stage)
	{
		report.failures.push_back(stageMissingError(fallbackName, "Pipeline stage is not configured."));
		return outputs;
	}

	const std::string stageName = stage->name();
	std::vector<std::pair<AssetId, std::future<Result<Output>>>> futures;
	futures.reserve(inputs.size());

	for(Input & input : inputs)
	{
		const AssetId assetId = input.id;
		try
		{
			futures.emplace_back(assetId, stage->submit(std::move(input), context));
		}
		catch(const std::exception & exception)
		{
			report.failures.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				assetId,
				exception.what(),
			});
		}
		catch(...)
		{
			report.failures.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				assetId,
				"Unknown exception while submitting a pipeline stage.",
			});
		}
	}

	stage->closeInput();

	for(auto & [assetId, future] : futures)
	{
		try
		{
			const auto stageStarted = std::chrono::steady_clock::now();
			Result<Output> result = future.get();
			const int64_t elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - stageStarted
			).count();
			report.timings[assetId].stageUs[stageName] += elapsedUs;
			if(result.hasValue())
				outputs.push_back(std::move(result).value());
			else
				report.failures.push_back(normalizeError(std::move(result).error(), stageName, assetId));
		}
		catch(const std::exception & exception)
		{
			report.failures.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				assetId,
				exception.what(),
			});
		}
		catch(...)
		{
			report.failures.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				assetId,
				"Unknown exception while waiting for a pipeline stage.",
			});
		}
	}

	return outputs;
}

void captureDecodeTimings(
	const std::vector<AssetPayload> & payloads,
	RunReport & report
)
{
	for(const AssetPayload & payload : payloads)
	{
		RunReport::AssetTiming & timing = report.timings[payload.id];
		const auto contentHash = payload.attributes.find("contentHash");
		if(contentHash != payload.attributes.end())
			timing.contentHash = contentHash->second;
		const auto captureInteger = [&payload](const char * name, int64_t & target)
		{
			const auto value = payload.attributes.find(name);
			if(value == payload.attributes.end())
				return;
			const char * begin = value->second.data();
			const char * end = begin + value->second.size();
			const auto [parsedEnd, error] = std::from_chars(begin, end, target);
			if(error != std::errc{} || parsedEnd != end)
				target = -1;
		};
		captureInteger("sourceReadUs", timing.sourceReadUs);
		captureInteger("decodeUs", timing.decodeUs);
	}
}
}
RunReport PipelineRunner::run(
	const PipelineRecipe & recipe,
	std::vector<AssetRequest> requests,
	StageContext & context
) const
{
	RunReport report;
	report.requestedAssets = requests.size();
	if(requests.empty())
		return report;

	auto decoded = runStage(recipe.decode, "Decode", std::move(requests), context, report);
	captureDecodeTimings(decoded, report);
	if(context.cancellation.isCancelled())
		return report;

	auto prepared = runStage(recipe.prepare, "Prepare", std::move(decoded), context, report);
	if(context.cancellation.isCancelled())
		return report;

	auto upscaled = runStage(recipe.upscale, "Upscale", std::move(prepared), context, report);
	if(context.cancellation.isCancelled())
		return report;

	auto reconstructed = runStage(recipe.reconstruct, "Reconstruct", std::move(upscaled), context, report);
	if(context.cancellation.isCancelled())
		return report;

	const FrameGeometries reconstructedGeometries = captureFrameGeometries(reconstructed);
	auto postprocessed = runStage(recipe.postprocess, "Postprocess", std::move(reconstructed), context, report);
	postprocessed = enforceGeometryPreservation(std::move(postprocessed), reconstructedGeometries, report);
	if(context.cancellation.isCancelled())
		return report;

	auto scaled = runStage(recipe.downscale, "Downscale", std::move(postprocessed), context, report);
	if(context.cancellation.isCancelled())
		return report;

	auto encoded = runStage(recipe.encode, "Encode", std::move(scaled), context, report);
	if(context.cancellation.isCancelled())
		return report;

	report.committed = runStage(recipe.commit, "Commit", std::move(encoded), context, report);
	return report;
}
}
