/*
 * Stage.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Result.h"
#include "Types.h"

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <utility>

namespace HighResPipeline
{
class CancellationToken
{
public:
	void cancel()
	{
		cancelled.store(true, std::memory_order_release);
	}

	bool isCancelled() const
	{
		return cancelled.load(std::memory_order_acquire);
	}

private:
	std::atomic_bool cancelled = false;
};

struct ProgressEvent
{
	std::string stage;
	std::string assetId;
	size_t completed = 0;
	size_t total = 0;
};

class ProgressSink
{
public:
	virtual ~ProgressSink() = default;
	virtual void report(const ProgressEvent & event) = 0;
};

class NullProgressSink final : public ProgressSink
{
public:
	void report(const ProgressEvent &) override
	{}
};

struct StageContext
{
	CancellationToken & cancellation;
	ProgressSink & progress;
};

template<typename Input, typename Output>
class Stage
{
public:
	virtual ~Stage() = default;

	virtual std::string name() const = 0;
	virtual std::future<Result<Output>> submit(Input input, StageContext & context) = 0;
	virtual void closeInput() = 0;
	virtual void cancel() = 0;
};

template<typename Input, typename Output>
class CallbackStage final : public Stage<Input, Output>
{
public:
	using Callback = std::function<Result<Output>(Input &&, StageContext &)>;

	CallbackStage(std::string stageName, Callback callback)
		: stageName(std::move(stageName))
		, callback(std::move(callback))
	{}

	std::string name() const override
	{
		return stageName;
	}

	std::future<Result<Output>> submit(Input input, StageContext & context) override
	{
		return std::async(
			std::launch::deferred,
			[this, input = std::move(input), &context]() mutable -> Result<Output>
			{
				if(cancelled.load(std::memory_order_acquire) || context.cancellation.isCancelled())
					return cancelledError(stageName, input.id);
				return callback(std::move(input), context);
			}
		);
	}

	void closeInput() override
	{}

	void cancel() override
	{
		cancelled.store(true, std::memory_order_release);
	}

private:
	std::string stageName;
	Callback callback;
	std::atomic_bool cancelled = false;
};

class IdentityTransformStage final : public Stage<AssetPayload, AssetPayload>
{
public:
	explicit IdentityTransformStage(std::string stageName)
		: stageName(std::move(stageName))
	{}

	std::string name() const override
	{
		return stageName;
	}

	std::future<Result<AssetPayload>> submit(AssetPayload payload, StageContext & context) override
	{
		if(cancelled.load(std::memory_order_acquire) || context.cancellation.isCancelled())
			return std::async(
				std::launch::deferred,
				[this, id = payload.id]() -> Result<AssetPayload>
				{
					return cancelledError(stageName, id);
				}
			);

		return std::async(
			std::launch::deferred,
			[this, payload = std::move(payload), &context]() mutable -> Result<AssetPayload>
			{
				if(cancelled.load(std::memory_order_acquire) || context.cancellation.isCancelled())
					return cancelledError(stageName, payload.id);
				return Result<AssetPayload>(std::move(payload));
			}
		);
	}

	void closeInput() override
	{}

	void cancel() override
	{
		cancelled.store(true, std::memory_order_release);
	}

private:
	std::string stageName;
	std::atomic_bool cancelled = false;
};
}
