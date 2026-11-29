/*
 * BatchingTransformStage.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "highresgen/pipeline/batching/BatchingTransformStage.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace HighResPipeline
{
BatchingTransformStage::BatchingTransformStage(
	std::string stageName,
	BatchOptions options,
	BatchProcessor processor
)
	: stageName(std::move(stageName))
	, options(std::move(options))
	, processor(std::move(processor))
{
	if(this->options.maxItems == 0)
		throw std::invalid_argument("Batch maxItems must be greater than zero.");
	if(this->options.maxConcurrentGroups == 0)
		throw std::invalid_argument("Batch maxConcurrentGroups must be greater than zero.");
	if(this->options.maxPendingItems < this->options.maxItems)
		throw std::invalid_argument("Batch maxPendingItems must be at least maxItems.");
	if(this->options.maxWait.count() < 0)
		throw std::invalid_argument("Batch maxWait cannot be negative.");

	openGroup = Group{
		.openedAt = std::chrono::steady_clock::now(),
	};
	coordinator = std::jthread([this](std::stop_token stopToken) { coordinatorLoop(std::move(stopToken)); });
}

BatchingTransformStage::~BatchingTransformStage()
{
	coordinator.request_stop();
	{
		std::lock_guard lock(mutex);
		stopping = true;
		canceled = true;
		inputClosed = true;
		failOpenAndSealedLocked();
	}
	changed.notify_all();
	if(coordinator.joinable())
		coordinator.join();

	for(std::jthread & thread : groupThreads)
	{
		if(thread.joinable())
			thread.join();
	}
}

std::string BatchingTransformStage::name() const
{
	return stageName;
}

std::future<Result<AssetPayload>> BatchingTransformStage::submit(
	AssetPayload input,
	StageContext & stageContext
)
{
	auto promise = std::make_shared<std::promise<Result<AssetPayload>>>();
	std::future<Result<AssetPayload>> future = promise->get_future();

	std::lock_guard lock(mutex);
	if(inputClosed || canceled || stopping || stageContext.cancellation.isCancelled())
	{
		promise->set_value(cancelledError(stageName, input.id));
		return future;
	}
	if(context == nullptr)
		context = &stageContext;
	if(pendingLocked() >= options.maxPendingItems)
	{
		promise->set_value(StageError{
			ErrorKind::FATAL,
			stageName,
			input.id,
			"Batch stage pending limit was reached.",
		});
		return future;
	}

	if(openGroup.items.empty())
		openGroup.openedAt = std::chrono::steady_clock::now();

	PendingItem item;
	item.input = std::move(input);
	item.promise = std::move(*promise);
	openGroup.items.push_back(std::move(item));
	++pendingItems;

	if(openGroup.items.size() >= options.maxItems)
		sealOpenGroupLocked();

	changed.notify_all();
	return future;
}

void BatchingTransformStage::closeInput()
{
	{
		std::lock_guard lock(mutex);
		if(inputClosed)
			return;
		inputClosed = true;
		sealOpenGroupLocked();
	}
	changed.notify_all();
}

void BatchingTransformStage::cancel()
{
	{
		std::lock_guard lock(mutex);
		canceled = true;
		inputClosed = true;
		failOpenAndSealedLocked();
	}
	changed.notify_all();
}

size_t BatchingTransformStage::pending() const
{
	std::lock_guard lock(mutex);
	return pendingLocked();
}

void BatchingTransformStage::coordinatorLoop(std::stop_token stopToken)
{
	std::unique_lock lock(mutex);
	while(!stopToken.stop_requested() && !stopping)
	{
		if(!canceled && !openGroup.items.empty() && options.maxWait.count() > 0)
		{
			const auto deadline = openGroup.openedAt + options.maxWait;
			if(std::chrono::steady_clock::now() >= deadline)
				sealOpenGroupLocked();
		}

		if(canceled)
			failOpenAndSealedLocked();

		dispatchReadyGroupsLocked();

		if(inputClosed && openGroup.items.empty() && sealedGroups.empty() && inFlightGroups == 0)
			break;

		if(!openGroup.items.empty() && options.maxWait.count() > 0)
		{
			changed.wait_until(lock, openGroup.openedAt + options.maxWait);
		}
		else
		{
			changed.wait(lock);
		}
	}
}

void BatchingTransformStage::sealOpenGroupLocked()
{
	if(openGroup.items.empty())
		return;
	sealedGroups.push_back(std::move(openGroup));
	openGroup = Group{
		.openedAt = std::chrono::steady_clock::now(),
	};
}

void BatchingTransformStage::dispatchReadyGroupsLocked()
{
	while(!canceled
		&& inFlightGroups < options.maxConcurrentGroups
		&& !sealedGroups.empty())
	{
		Group group = std::move(sealedGroups.front());
		sealedGroups.pop_front();
		++inFlightGroups;
		groupThreads.emplace_back(
			[this, group = std::move(group)]() mutable
			{
				runGroup(std::move(group));
			}
		);
	}
}

void BatchingTransformStage::runGroup(Group group)
{
	std::vector<Result<AssetPayload>> results;
	results.reserve(group.items.size());

	try
	{
		if(context == nullptr || context->cancellation.isCancelled())
		{
			for(PendingItem & item : group.items)
				results.push_back(cancelledError(stageName, item.input.id));
		}
		else
		{
			std::vector<AssetPayload> inputs;
			inputs.reserve(group.items.size());
			for(const PendingItem & item : group.items)
				inputs.push_back(item.input);

			Result<std::vector<Result<AssetPayload>>> batchResult = processor(inputs, *context);
			if(!batchResult.hasValue())
			{
				for(PendingItem & item : group.items)
				{
					StageError error = batchResult.error();
					error.assetId = item.input.id;
					results.push_back(std::move(error));
				}
			}
			else if(batchResult.value().size() != group.items.size())
			{
				for(PendingItem & item : group.items)
				{
					results.push_back(StageError{
						ErrorKind::FATAL,
						stageName,
						item.input.id,
						"Batch processor returned an unexpected result count.",
					});
				}
			}
			else
			{
				results = std::move(batchResult).value();
			}
		}
	}
	catch(const std::exception & exception)
	{
		for(PendingItem & item : group.items)
		{
			results.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				item.input.id,
				exception.what(),
			});
		}
	}
	catch(...)
	{
		for(PendingItem & item : group.items)
		{
			results.push_back(StageError{
				ErrorKind::FATAL,
				stageName,
				item.input.id,
				"Unknown exception in batch processor.",
			});
		}
	}

	for(size_t index = 0; index < group.items.size(); ++index)
	{
		if(results[index].hasValue())
			group.items[index].promise.set_value(std::move(results[index]).value());
		else
			group.items[index].promise.set_value(std::move(results[index]).error());
	}

	{
		std::lock_guard lock(mutex);
		--inFlightGroups;
		pendingItems -= group.items.size();
	}
	changed.notify_all();
}

void BatchingTransformStage::failOpenAndSealedLocked()
{
	pendingItems -= openGroup.items.size();
	for(PendingItem & item : openGroup.items)
		failItem(item, cancelledError(stageName, item.input.id));
	openGroup.items.clear();

	for(Group & group : sealedGroups)
	{
		pendingItems -= group.items.size();
		for(PendingItem & item : group.items)
			failItem(item, cancelledError(stageName, item.input.id));
	}
	sealedGroups.clear();
}

void BatchingTransformStage::failItem(PendingItem & item, StageError error)
{
	item.promise.set_value(std::move(error));
}

size_t BatchingTransformStage::pendingLocked() const
{
	return pendingItems;
}
}
