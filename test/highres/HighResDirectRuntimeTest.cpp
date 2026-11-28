/*
 * HighResDirectRuntimeTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/generation/pipeline/HighResDirectRuntime.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace HighResDirectRuntime;

TEST(HighResDirectRuntimeTest, BoundedQueuePreservesFifoAndDrainsAfterClose)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	BoundedQueue<int> queue(4, canceled, failed);

	ASSERT_TRUE(queue.push(1));
	ASSERT_TRUE(queue.push(2));
	ASSERT_TRUE(queue.push(3));

	int value = 0;
	ASSERT_TRUE(queue.pop(value));
	EXPECT_EQ(value, 1);
	queue.close();
	ASSERT_TRUE(queue.pop(value));
	EXPECT_EQ(value, 2);
	ASSERT_TRUE(queue.pop(value));
	EXPECT_EQ(value, 3);
	EXPECT_FALSE(queue.pop(value));
}

TEST(HighResDirectRuntimeTest, BoundedSequenceQueueOrdersBySequence)
{
	struct Entry
	{
		quint64 sequence = 0;
		int value = 0;
	};

	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	BoundedSequenceQueue<Entry> queue(4, canceled, failed);

	ASSERT_TRUE(queue.push({2, 20}));
	ASSERT_TRUE(queue.push({0, 0}));
	ASSERT_TRUE(queue.push({1, 10}));

	Entry entry;
	ASSERT_TRUE(queue.pop(entry));
	EXPECT_EQ(entry.value, 0);
	ASSERT_TRUE(queue.pop(entry));
	EXPECT_EQ(entry.value, 10);
	ASSERT_TRUE(queue.pop(entry));
	EXPECT_EQ(entry.value, 20);
	queue.close();
	EXPECT_FALSE(queue.pop(entry));
}

TEST(HighResDirectRuntimeTest, BoundedSequenceQueueStopsOnCancellation)
{
	struct Entry
	{
		quint64 sequence = 0;
	};

	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	BoundedSequenceQueue<Entry> queue(2, canceled, failed);
	canceled = true;
	queue.wakeAll();

	Entry entry;
	EXPECT_FALSE(queue.pop(entry));
}

TEST(HighResDirectRuntimeTest, SharedTaskExecutorUsesPriorityThenSequence)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	SharedTaskExecutor executor(1, 8, canceled, failed);
	std::promise<void> firstStarted;
	std::promise<void> releaseFirst;
	auto firstStartedFuture = firstStarted.get_future();
	auto releaseFirstFuture = releaseFirst.get_future().share();

	ASSERT_TRUE(executor.submit(
		0,
		0,
		[&firstStarted, releaseFirstFuture]()
		{
			firstStarted.set_value();
			releaseFirstFuture.wait();
		}
	));
	ASSERT_EQ(firstStartedFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);

	std::mutex orderMutex;
	std::vector<int> order;
	std::promise<void> completed;
	auto completedFuture = completed.get_future();
	std::atomic<int> remaining = 3;
	const auto record = [&orderMutex, &order, &completed, &remaining](int value)
	{
		{
			const std::lock_guard lock(orderMutex);
			order.push_back(value);
		}
		if(remaining.fetch_sub(1) == 1)
			completed.set_value();
	};

	ASSERT_TRUE(executor.submit(2, 0, [record]() { record(20); }));
	ASSERT_TRUE(executor.submit(1, 2, [record]() { record(12); }));
	ASSERT_TRUE(executor.submit(1, 1, [record]() { record(11); }));
	releaseFirst.set_value();

	ASSERT_EQ(completedFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
	executor.close();
	EXPECT_EQ(order, (std::vector<int>{11, 12, 20}));
}

TEST(HighResDirectRuntimeTest, SharedTaskExecutorRecordsTaskFailure)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	SharedTaskExecutor executor(1, 4, canceled, failed);
	std::promise<void> started;
	auto startedFuture = started.get_future();

	ASSERT_TRUE(executor.submit(
		0,
		0,
		[&started]()
		{
			started.set_value();
			throw std::runtime_error("synthetic worker failure");
		}
	));
	ASSERT_EQ(startedFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);

	for(int attempt = 0; attempt < 200 && !failed.load(); ++attempt)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));

	EXPECT_TRUE(failed.load());
	EXPECT_NE(executor.firstFailure().find("synthetic worker failure"), std::string::npos);
	executor.close();
}

TEST(HighResDirectRuntimeTest, MemoryBudgetWaitsUntilReservationIsReleased)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	DirectMemoryBudget budget(8, canceled, failed);
	auto first = budget.reserve(8);
	ASSERT_TRUE(first);

	std::promise<void> secondReturned;
	auto secondFuture = secondReturned.get_future();
	std::thread waiter(
		[&budget, &secondReturned]()
		{
			auto second = budget.reserve(1);
			secondReturned.set_value();
		}
	);

	const std::future_status blocked = secondFuture.wait_for(std::chrono::milliseconds(100));
	first.reset();
	if(blocked != std::future_status::timeout)
	{
		canceled = true;
		budget.wakeAll();
	}
	EXPECT_EQ(blocked, std::future_status::timeout);
	EXPECT_EQ(secondFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
	waiter.join();
}

TEST(HighResDirectRuntimeTest, MemoryBudgetRejectsReservationAfterCancellation)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	DirectMemoryBudget budget(8, canceled, failed);
	canceled = true;

	EXPECT_FALSE(budget.reserve(1));
}

TEST(HighResDirectRuntimeTest, MemoryBudgetAllowsSingleOversizedReservation)
{
	std::atomic_bool canceled = false;
	std::atomic_bool failed = false;
	DirectMemoryBudget budget(8, canceled, failed);

	const auto reservation = budget.reserve(16);
	EXPECT_TRUE(reservation);
}
