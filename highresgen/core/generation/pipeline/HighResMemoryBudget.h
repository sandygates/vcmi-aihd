/*
 * HighResMemoryBudget.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QtGlobal>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace HighResDirectRuntime
{
class DirectMemoryBudget;

class DirectMemoryReservation
{
public:
	~DirectMemoryReservation();

private:
	friend class DirectMemoryBudget;

	DirectMemoryReservation(DirectMemoryBudget & budget, qint64 bytes) : budget(budget), bytes(bytes) {}

	DirectMemoryBudget & budget;
	qint64 bytes = 0;
};

class DirectMemoryBudget
{
public:
	DirectMemoryBudget(
		qint64 limit,
		const std::atomic_bool & canceled,
		const std::atomic_bool & failed
	)
		: limit(limit), canceled(canceled), failed(failed)
	{}

	std::shared_ptr<DirectMemoryReservation> reserve(qint64 bytes)
	{
		bytes = std::max<qint64>(0, bytes);
		std::unique_lock lock(mutex);
		while(true)
		{
			if(canceled.load() || failed.load())
				return {};
			if(usedBytes + bytes <= limit || (usedBytes == 0 && bytes > limit))
			{
				usedBytes += bytes;
				return std::shared_ptr<DirectMemoryReservation>(new DirectMemoryReservation(*this, bytes));
			}
			notEnough.wait_for(lock, std::chrono::milliseconds(50));
		}
	}

	void release(qint64 bytes)
	{
		{
			const std::lock_guard lock(mutex);
			usedBytes = std::max<qint64>(0, usedBytes - bytes);
		}
		notEnough.notify_all();
	}

	void wakeAll()
	{
		notEnough.notify_all();
	}

private:
	const qint64 limit;
	const std::atomic_bool & canceled;
	const std::atomic_bool & failed;
	std::mutex mutex;
	std::condition_variable notEnough;
	qint64 usedBytes = 0;
};

inline DirectMemoryReservation::~DirectMemoryReservation()
{
	budget.release(bytes);
}
}
