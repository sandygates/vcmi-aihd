/*
 * BatchingTransformStage.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "highresgen/pipeline/Stage.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace HighResPipeline
{
struct BatchOptions
{
	size_t maxItems = 8;
	std::chrono::milliseconds maxWait = std::chrono::milliseconds(2000);
	size_t maxConcurrentGroups = 1;
	size_t maxPendingItems = 1024;
};

using BatchProcessor = std::function<Result<std::vector<Result<AssetPayload>>>(
	const std::vector<AssetPayload> &,
	StageContext &
)>;

class BatchingTransformStage final : public Stage<AssetPayload, AssetPayload>
{
public:
	BatchingTransformStage(
		std::string stageName,
		BatchOptions options,
		BatchProcessor processor
	);
	~BatchingTransformStage() override;

	std::string name() const override;
	std::future<Result<AssetPayload>> submit(AssetPayload input, StageContext & context) override;
	void closeInput() override;
	void cancel() override;

	size_t pending() const;

private:
	struct PendingItem
	{
		AssetPayload input;
		std::promise<Result<AssetPayload>> promise;
	};

	struct Group
	{
		std::vector<PendingItem> items;
		std::chrono::steady_clock::time_point openedAt;
	};

	void coordinatorLoop(std::stop_token stopToken);
	void sealOpenGroupLocked();
	void dispatchReadyGroupsLocked();
	void runGroup(Group group);
	void failOpenAndSealedLocked();
	void failItem(PendingItem & item, StageError error);
	size_t pendingLocked() const;

	std::string stageName;
	BatchOptions options;
	BatchProcessor processor;
	StageContext * context = nullptr;

	mutable std::mutex mutex;
	std::condition_variable changed;
	Group openGroup;
	std::deque<Group> sealedGroups;
	size_t inFlightGroups = 0;
	size_t pendingItems = 0;
	bool inputClosed = false;
	bool canceled = false;
	bool stopping = false;
	std::jthread coordinator;
	std::vector<std::jthread> groupThreads;
};
}
