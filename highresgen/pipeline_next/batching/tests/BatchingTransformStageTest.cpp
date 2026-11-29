/*
 * BatchingTransformStageTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "highresgen/pipeline/batching/BatchingTransformStage.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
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

template<typename Predicate>
void waitUntil(Predicate predicate, std::chrono::milliseconds timeout = 5000ms)
{
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while(!predicate())
	{
		if(std::chrono::steady_clock::now() >= deadline)
			throw TestFailure("Timed out waiting for a condition.");
		std::this_thread::sleep_for(1ms);
	}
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

void testBatchRunsWhenFull()
{
	std::vector<size_t> groupSizes;
	std::mutex groupMutex;
	BatchingTransformStage stage(
		"Upscale",
		BatchOptions{
			.maxItems = 2,
			.maxWait = 1h,
			.maxConcurrentGroups = 1,
			.maxPendingItems = 8,
		},
		[&](const std::vector<AssetPayload> & inputs, StageContext &) -> Result<std::vector<Result<AssetPayload>>>
		{
			{
				std::lock_guard lock(groupMutex);
				groupSizes.push_back(inputs.size());
			}

			std::vector<Result<AssetPayload>> results;
			for(const AssetPayload & input : inputs)
				results.emplace_back(input);
			return results;
		}
	);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	auto first = stage.submit(makePayload("one", Extent{1, 1}, Extent{1, 1}), context);
	auto second = stage.submit(makePayload("two", Extent{1, 1}, Extent{1, 1}), context);

	const Result<AssetPayload> firstResult = await(first);
	const Result<AssetPayload> secondResult = await(second);
	CHECK(firstResult.hasValue());
	CHECK(secondResult.hasValue());

	{
		std::lock_guard lock(groupMutex);
		CHECK(groupSizes == std::vector<size_t>{2});
	}

	stage.closeInput();
	waitUntil([&stage]() { return stage.pending() == 0; });
}

void testBatchFlushesPartialGroup()
{
	std::vector<size_t> groupSizes;
	BatchingTransformStage stage(
		"Reconstruct",
		BatchOptions{
			.maxItems = 4,
			.maxWait = 1h,
			.maxConcurrentGroups = 1,
			.maxPendingItems = 8,
		},
		[&](const std::vector<AssetPayload> & inputs, StageContext &) -> Result<std::vector<Result<AssetPayload>>>
		{
			groupSizes.push_back(inputs.size());
			std::vector<Result<AssetPayload>> results;
			for(const AssetPayload & input : inputs)
				results.emplace_back(input);
			return results;
		}
	);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	auto future = stage.submit(makePayload("partial", Extent{1, 1}, Extent{1, 1}), context);
	CHECK(future.wait_for(50ms) == std::future_status::timeout);

	stage.closeInput();
	const Result<AssetPayload> result = await(future);
	CHECK(result.hasValue());
	CHECK(groupSizes == std::vector<size_t>{1});
	waitUntil([&stage]() { return stage.pending() == 0; });
}

void testBatchGroupsOverlapCollectionAndRunSequentially()
{
	std::mutex gateMutex;
	std::condition_variable gateChanged;
	std::vector<size_t> startedGroups;
	int activeGroups = 0;
	int maxActiveGroups = 0;
	bool releaseGroups = false;

	BatchingTransformStage stage(
		"Reconstruct",
		BatchOptions{
			.maxItems = 2,
			.maxWait = 1h,
			.maxConcurrentGroups = 1,
			.maxPendingItems = 8,
		},
		[&](const std::vector<AssetPayload> & inputs, StageContext & context) -> Result<std::vector<Result<AssetPayload>>>
		{
			{
				std::unique_lock lock(gateMutex);
				startedGroups.push_back(inputs.size());
				++activeGroups;
				maxActiveGroups = std::max(maxActiveGroups, activeGroups);
			}
			gateChanged.notify_all();

			{
				std::unique_lock lock(gateMutex);
				gateChanged.wait(lock, [&]()
				{
					return releaseGroups || context.cancellation.isCancelled();
				});
				--activeGroups;
			}
			gateChanged.notify_all();

			std::vector<Result<AssetPayload>> results;
			for(const AssetPayload & input : inputs)
				results.emplace_back(input);
			return results;
		}
	);

	CancellationToken cancellation;
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	std::vector<std::future<Result<AssetPayload>>> futures;
	futures.push_back(stage.submit(makePayload("one", Extent{1, 1}, Extent{1, 1}), context));
	futures.push_back(stage.submit(makePayload("two", Extent{1, 1}, Extent{1, 1}), context));

	waitUntil([&]()
	{
		std::lock_guard lock(gateMutex);
		return startedGroups.size() == 1;
	});

	futures.push_back(stage.submit(makePayload("three", Extent{1, 1}, Extent{1, 1}), context));
	futures.push_back(stage.submit(makePayload("four", Extent{1, 1}, Extent{1, 1}), context));
	waitUntil([&stage]() { return stage.pending() == 4; });

	futures.push_back(stage.submit(makePayload("five", Extent{1, 1}, Extent{1, 1}), context));
	CHECK(stage.pending() == 5);
	stage.closeInput();

	{
		std::lock_guard lock(gateMutex);
		releaseGroups = true;
	}
	gateChanged.notify_all();

	for(auto & future : futures)
	{
		const Result<AssetPayload> result = await(future);
		CHECK(result.hasValue());
	}

	{
		std::lock_guard lock(gateMutex);
		CHECK(startedGroups == std::vector<size_t>({2, 2, 1}));
		CHECK(maxActiveGroups == 1);
	}
	waitUntil([&stage]() { return stage.pending() == 0; });
}

void testBatchCancellation()
{
	bool processorCalled = false;
	BatchingTransformStage stage(
		"Reconstruct",
		BatchOptions{
			.maxItems = 1,
			.maxWait = 1h,
			.maxConcurrentGroups = 1,
			.maxPendingItems = 4,
		},
		[&processorCalled](const std::vector<AssetPayload> &, StageContext &)
		{
			processorCalled = true;
			return Result<std::vector<Result<AssetPayload>>>(
				std::vector<Result<AssetPayload>>{}
			);
		}
	);

	CancellationToken cancellation;
	cancellation.cancel();
	NullProgressSink progress;
	StageContext context{cancellation, progress};
	auto future = stage.submit(makePayload("cancelled", Extent{1, 1}, Extent{1, 1}), context);
	stage.closeInput();

	const Result<AssetPayload> result = await(future);
	CHECK(!result.hasValue());
	CHECK(result.error().kind == ErrorKind::CANCELLED);
	CHECK(!processorCalled);
	waitUntil([&stage]() { return stage.pending() == 0; });
}

void testBatchRejectsInvalidOptions()
{
	bool rejected = false;
	try
	{
		BatchingTransformStage stage(
			"invalid",
			BatchOptions{
				.maxItems = 0,
				.maxWait = 1h,
				.maxConcurrentGroups = 1,
				.maxPendingItems = 1,
			},
			[](const std::vector<AssetPayload> &, StageContext &)
			{
				return Result<std::vector<Result<AssetPayload>>>(
					std::vector<Result<AssetPayload>>{}
				);
			}
		);
	}
	catch(const std::invalid_argument &)
	{
		rejected = true;
	}
	CHECK(rejected);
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
		runTest("batchRunsWhenFull", testBatchRunsWhenFull);
		runTest("batchFlushesPartialGroup", testBatchFlushesPartialGroup);
		runTest("batchGroups", testBatchGroupsOverlapCollectionAndRunSequentially);
		runTest("batchCancellation", testBatchCancellation);
		runTest("batchInvalidOptions", testBatchRejectsInvalidOptions);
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
