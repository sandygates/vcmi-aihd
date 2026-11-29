/*
 * CorePipelineTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "highresgen/pipeline/Pipeline.h"
#include "highresgen/pipeline/PipelineRegistry.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace std::chrono_literals;
using namespace HighResPipeline;

class TestFailure final : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

void check(bool condition, const char * expression, const char * file, int line)
{
	if(!condition)
		throw TestFailure(std::string(file) + ":" + std::to_string(line) + ": check failed: " + expression);
}

#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __FILE__, __LINE__)

template<typename T>
T await(std::future<T> & future, std::chrono::milliseconds timeout = 5000ms)
{
	const std::future_status status = future.wait_for(timeout);
	if(status == std::future_status::timeout)
		throw TestFailure("Timed out waiting for an asynchronous result.");
	return future.get();
}

AssetPayload makePayload(
	const AssetId & id,
	Extent sourceExtent,
	Extent currentExtent,
	int targetScale = 4
)
{
	FrameData frame;
	frame.sourceExtent = sourceExtent;
	frame.currentExtent = currentExtent;

	AssetPayload payload;
	payload.id = id;
	payload.targetScale = targetScale;
	payload.frames.push_back(std::move(frame));
	return payload;
}

std::shared_ptr<Stage<AssetPayload, AssetPayload>> makePassStage(
	std::string name,
	std::function<void(AssetPayload &)> operation = {}
)
{
	return std::make_shared<CallbackStage<AssetPayload, AssetPayload>>(
		std::move(name),
		[operation = std::move(operation)](AssetPayload && input, StageContext &) -> Result<AssetPayload>
		{
			if(operation)
				operation(input);
			return Result<AssetPayload>(std::move(input));
		}
	);
}

PipelineRecipe makePassRecipe(std::vector<std::string> & calls)
{
	PipelineRecipe recipe;
	recipe.name = "test";
	recipe.decode = std::make_shared<CallbackStage<AssetRequest, AssetPayload>>(
		"Decode",
		[&calls](AssetRequest && request, StageContext &) -> Result<AssetPayload>
		{
			calls.push_back("Decode");
			return Result<AssetPayload>(makePayload(
				request.id,
				Extent{4, 3},
				Extent{4, 3},
				request.targetScale
			));
		}
	);
	recipe.prepare = makePassStage(
		"Prepare",
		[&calls](AssetPayload &) { calls.push_back("Prepare"); }
	);
	recipe.upscale = makePassStage(
		"Upscale",
		[&calls](AssetPayload &) { calls.push_back("Upscale"); }
	);
	recipe.reconstruct = makePassStage(
		"Reconstruct",
		[&calls](AssetPayload & payload)
		{
			calls.push_back("Reconstruct");
			payload.frames.front().currentExtent = Extent{32, 24};
			payload.frames.front().nominalScale = 8.0;
		}
	);
	recipe.postprocess = makePassStage(
		"Postprocess",
		[&calls](AssetPayload &) { calls.push_back("Postprocess"); }
	);
	recipe.downscale = std::make_shared<CallbackStage<AssetPayload, ScaledAsset>>(
		"Downscale",
		[&calls](AssetPayload && payload, StageContext &) -> Result<ScaledAsset>
		{
			calls.push_back("Downscale");
			ScaledAsset output;
			output.id = payload.id;
			output.kind = payload.kind;
			for(FrameData & frame : payload.frames)
			{
				frame.currentExtent = scaledExtent(frame.sourceExtent, payload.targetScale);
				output.frames.push_back(ScaledFrame{
					payload.targetScale,
					frame.image,
					frame.mask,
				});
				CHECK(frame.currentExtent == scaledExtent(frame.sourceExtent, payload.targetScale));
			}
			return Result<ScaledAsset>(std::move(output));
		}
	);
	recipe.encode = std::make_shared<CallbackStage<ScaledAsset, EncodedAsset>>(
		"Encode",
		[&calls](ScaledAsset && input, StageContext &) -> Result<EncodedAsset>
		{
			calls.push_back("Encode");
			return Result<EncodedAsset>(EncodedAsset{
				input.id,
				{EncodedArtifact{"image.png", "image", {}}},
			});
		}
	);
	recipe.commit = std::make_shared<CallbackStage<EncodedAsset, CommittedAsset>>(
		"Commit",
		[&calls](EncodedAsset && input, StageContext &) -> Result<CommittedAsset>
		{
			calls.push_back("Commit");
			return Result<CommittedAsset>(CommittedAsset{
				input.id,
				{"image.png"},
			});
		}
	);
	return recipe;
}

void testScaledExtent()
{
	CHECK(scaledExtent(Extent{10, 20}, 2) == Extent{20, 40});
	CHECK(scaledExtent(Extent{10, 20}, 3) == Extent{30, 60});
	CHECK(scaledExtent(Extent{10, 20}, 4) == Extent{40, 80});

	bool invalidScaleRejected = false;
	try
	{
		(void)scaledExtent(Extent{1, 1}, 0);
	}
	catch(const std::invalid_argument &)
	{
		invalidScaleRejected = true;
	}
	CHECK(invalidScaleRejected);

	bool overflowRejected = false;
	try
	{
		(void)scaledExtent(
			Extent{std::numeric_limits<uint32_t>::max(), 1},
			2
		);
	}
	catch(const std::overflow_error &)
	{
		overflowRejected = true;
	}
	CHECK(overflowRejected);
}

void testPipelineOrderAndResize()
{
	std::vector<std::string> calls;
	PipelineRecipe recipe = makePassRecipe(calls);
	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};

	AssetRequest request;
	request.id = "castle-creature";
	request.targetScale = 3;

	PipelineRunner runner;
	const RunReport report = runner.run(recipe, {request}, context);

	const std::vector<std::string> expectedCalls = {
		"Decode",
		"Prepare",
		"Upscale",
		"Reconstruct",
		"Postprocess",
		"Downscale",
		"Encode",
		"Commit",
	};
	CHECK(calls == expectedCalls);
	CHECK(report.failures.empty());
	CHECK(report.requestedAssets == 1);
	CHECK(report.committed.size() == 1);
	CHECK(report.committed.front().id == request.id);
}

void testNoOpStagesForwardPayload()
{
	IdentityTransformStage upscale("Upscale");
	IdentityTransformStage reconstruct("Reconstruct");
	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};

	const AssetPayload input = makePayload("no-op", Extent{2, 2}, Extent{2, 2}, 2);
	auto upscaleFuture = upscale.submit(input, context);
	upscale.closeInput();
	const Result<AssetPayload> upscaleResult = await(upscaleFuture);
	CHECK(upscaleResult.hasValue());
	CHECK(upscaleResult.value().frames.front().currentExtent == Extent{2, 2});

	auto reconstructFuture = reconstruct.submit(std::move(upscaleResult).value(), context);
	reconstruct.closeInput();
	const Result<AssetPayload> reconstructResult = await(reconstructFuture);
	CHECK(reconstructResult.hasValue());
	CHECK(reconstructResult.value().frames.front().currentExtent == Extent{2, 2});
}

void testPostprocessCannotResize()
{
	std::vector<std::string> calls;
	PipelineRecipe recipe = makePassRecipe(calls);
	recipe.postprocess = makePassStage(
		"Postprocess",
		[&calls](AssetPayload & payload)
		{
			calls.push_back("Postprocess");
			payload.frames.front().currentExtent.width += 1;
		}
	);
	recipe.downscale = std::make_shared<CallbackStage<AssetPayload, ScaledAsset>>(
		"Downscale",
		[&calls](AssetPayload && input, StageContext &) -> Result<ScaledAsset>
		{
			calls.push_back("Downscale");
			return Result<ScaledAsset>(ScaledAsset{input.id, input.kind, {}});
		}
	);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	AssetRequest request;
	request.id = "invalid-postprocess";

	PipelineRunner runner;
	const RunReport report = runner.run(recipe, {request}, context);

	CHECK(report.committed.empty());
	CHECK(report.failures.size() == 1);
	CHECK(report.failures.front().stage == "Postprocess");
	CHECK(report.failures.front().assetId == request.id);
	CHECK(std::find(calls.begin(), calls.end(), "Downscale") == calls.end());
	CHECK(std::find(calls.begin(), calls.end(), "Postprocess") != calls.end());
}

void testStageFailureStopsFlow()
{
	bool commitCalled = false;
	PipelineRecipe recipe;
	recipe.decode = std::make_shared<CallbackStage<AssetRequest, AssetPayload>>(
		"Decode",
		[](AssetRequest && request, StageContext &) -> Result<AssetPayload>
		{
			return StageError{
				ErrorKind::UNSUPPORTED,
				"Decode",
				request.id,
				"Unsupported source.",
			};
		}
	);
	recipe.commit = std::make_shared<CallbackStage<EncodedAsset, CommittedAsset>>(
		"Commit",
		[&commitCalled](EncodedAsset && input, StageContext &) -> Result<CommittedAsset>
		{
			commitCalled = true;
			return Result<CommittedAsset>(CommittedAsset{input.id, {}});
		}
	);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	AssetRequest request;
	request.id = "unsupported";

	PipelineRunner runner;
	const RunReport report = runner.run(recipe, {request}, context);

	CHECK(report.failures.size() == 1);
	CHECK(report.failures.front().kind == ErrorKind::UNSUPPORTED);
	CHECK(report.failures.front().assetId == request.id);
	CHECK(!commitCalled);
}

void testCancellation()
{
	CancellationToken cancellation;
	cancellation.cancel();
	NullProgressSink progress;
	StageContext context{cancellation, progress};

	bool decodeCalled = false;
	PipelineRecipe recipe;
	recipe.decode = std::make_shared<CallbackStage<AssetRequest, AssetPayload>>(
		"Decode",
		[&decodeCalled](AssetRequest && request, StageContext &) -> Result<AssetPayload>
		{
			decodeCalled = true;
			return Result<AssetPayload>(makePayload(request.id, Extent{1, 1}, Extent{1, 1}));
		}
	);
	AssetRequest request;
	request.id = "cancelled";

	PipelineRunner runner;
	const RunReport report = runner.run(recipe, {request}, context);

	CHECK(!decodeCalled);
	CHECK(report.failures.size() == 1);
	CHECK(report.failures.front().kind == ErrorKind::CANCELLED);
}

void testRegistryBuildsCompletePipeline()
{
	PipelineRegistry registry;
	int upscaleFactoryCalls = 0;

	registry.registerDecode(
		"decode.test",
		[]()
		{
			return std::make_shared<CallbackStage<AssetRequest, AssetPayload>>(
				"Decode",
				[](AssetRequest && request, StageContext &) -> Result<AssetPayload>
				{
					return Result<AssetPayload>(makePayload(
						request.id,
						Extent{8, 6},
						Extent{8, 6},
						request.targetScale
					));
				}
			);
		}
	);
	registry.registerTransform(
		PipelineSlot::Prepare,
		"identity",
		[]() { return std::make_shared<IdentityTransformStage>("Prepare"); }
	);
	registry.registerTransform(
		PipelineSlot::Upscale,
		"counting",
		[&upscaleFactoryCalls]()
		{
			++upscaleFactoryCalls;
			return std::make_shared<IdentityTransformStage>("Upscale");
		}
	);
	registry.registerTransform(
		PipelineSlot::Reconstruct,
		"identity",
		[]() { return std::make_shared<IdentityTransformStage>("Reconstruct"); }
	);
	registry.registerTransform(
		PipelineSlot::Postprocess,
		"identity",
		[]() { return std::make_shared<IdentityTransformStage>("Postprocess"); }
	);
	registry.registerDownscale(
		"downscale.test",
		[]()
		{
			return std::make_shared<CallbackStage<AssetPayload, ScaledAsset>>(
				"Downscale",
				[](AssetPayload && payload, StageContext &) -> Result<ScaledAsset>
				{
					ScaledAsset output;
					output.id = payload.id;
					output.kind = payload.kind;
					for(const FrameData & frame : payload.frames)
					{
						output.frames.push_back(ScaledFrame{
							payload.targetScale,
							frame.image,
							frame.mask,
						});
					}
					return Result<ScaledAsset>(std::move(output));
				}
			);
		}
	);
	registry.registerEncode(
		"encode.test",
		[]()
		{
			return std::make_shared<CallbackStage<ScaledAsset, EncodedAsset>>(
				"Encode",
				[](ScaledAsset && input, StageContext &) -> Result<EncodedAsset>
				{
					return Result<EncodedAsset>(EncodedAsset{
						input.id,
						{EncodedArtifact{"image.png", "image", {}}},
					});
				}
			);
		}
	);
	registry.registerCommit(
		"commit.test",
		[]()
		{
			return std::make_shared<CallbackStage<EncodedAsset, CommittedAsset>>(
				"Commit",
				[](EncodedAsset && input, StageContext &) -> Result<CommittedAsset>
				{
					return Result<CommittedAsset>(CommittedAsset{input.id, {"image.png"}});
				}
			);
		}
	);

	const PipelinePlan plan{
		.name = "registered-pipeline",
		.decode = "decode.test",
		.prepare = "identity",
		.upscale = "counting",
		.reconstruct = "identity",
		.postprocess = "identity",
		.downscale = "downscale.test",
		.encode = "encode.test",
		.commit = "commit.test",
	};

	Result<PipelineRecipe> firstBuild = registry.build(plan);
	Result<PipelineRecipe> secondBuild = registry.build(plan);
	CHECK(firstBuild.hasValue());
	CHECK(secondBuild.hasValue());
	CHECK(upscaleFactoryCalls == 2);

	PipelineRecipe recipe = std::move(firstBuild).value();
	const PipelineRecipe secondRecipe = std::move(secondBuild).value();
	CHECK(recipe.name == plan.name);
	CHECK(recipe.decode != nullptr);
	CHECK(recipe.upscale != nullptr);
	CHECK(recipe.commit != nullptr);
	CHECK(recipe.upscale != secondRecipe.upscale);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	AssetRequest request;
	request.id = "registered-asset";
	request.targetScale = 2;

	PipelineRunner runner;
	const RunReport report = runner.run(recipe, {request}, context);
	CHECK(report.failures.empty());
	CHECK(report.committed.size() == 1);
	CHECK(report.committed.front().id == request.id);
}

void testRegistryRejectsConfigurationErrors()
{
	PipelineRegistry registry;
	PipelineRegistry::DecodeFactory decodeFactory = []()
	{
		return std::make_shared<CallbackStage<AssetRequest, AssetPayload>>(
			"Decode",
			[](AssetRequest && request, StageContext &) -> Result<AssetPayload>
			{
				return Result<AssetPayload>(makePayload(
					request.id,
					Extent{1, 1},
					Extent{1, 1}
				));
			}
		);
	};
	registry.registerDecode("decode", decodeFactory);

	bool duplicateRejected = false;
	try
	{
		registry.registerDecode("decode", decodeFactory);
	}
	catch(const std::invalid_argument &)
	{
		duplicateRejected = true;
	}
	CHECK(duplicateRejected);

	bool wrongSlotRejected = false;
	try
	{
		registry.registerTransform(
			PipelineSlot::Decode,
			"invalid-transform",
			[]() { return std::make_shared<IdentityTransformStage>("Invalid"); }
		);
	}
	catch(const std::invalid_argument &)
	{
		wrongSlotRejected = true;
	}
	CHECK(wrongSlotRejected);

	const PipelinePlan plan{
		.name = "missing-stage",
		.decode = "decode",
		.prepare = "missing",
	};
	const Result<PipelineRecipe> build = registry.build(plan);
	CHECK(!build.hasValue());
	CHECK(build.error().kind == ErrorKind::INVALID_INPUT);
	CHECK(build.error().stage == "Prepare");
}

void runTest(const char * name, void (*test)())
{
	test();
	std::cout << "[PASS] " << name << '\n';
}
}

int main()
{
	try
	{
		runTest("scaledExtent", testScaledExtent);
		runTest("pipelineOrderAndResize", testPipelineOrderAndResize);
		runTest("noOpStages", testNoOpStagesForwardPayload);
		runTest("postprocessCannotResize", testPostprocessCannotResize);
		runTest("stageFailure", testStageFailureStopsFlow);
		runTest("cancellation", testCancellation);
		runTest("registryBuildsPipeline", testRegistryBuildsCompletePipeline);
		runTest("registryConfigurationErrors", testRegistryRejectsConfigurationErrors);
	}
	catch(const std::exception & exception)
	{
		std::cerr << "[FAIL] " << exception.what() << '\n';
		return 1;
	}
	catch(...)
	{
		std::cerr << "[FAIL] Unknown exception.\n";
		return 1;
	}
	return 0;
}
