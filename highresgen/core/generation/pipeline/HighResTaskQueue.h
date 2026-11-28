/*
 * HighResTaskQueue.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../../../lib/logging/CLogger.h"

#include <QtGlobal>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace HighResDirectRuntime
{
template<typename T>
class BoundedQueue
{
public:
	BoundedQueue(size_t capacity, const std::atomic_bool & canceled, const std::atomic_bool & failed)
		: capacity(capacity), canceled(canceled), failed(failed)
	{}

	bool push(T value)
	{
		std::unique_lock lock(mutex);
		notFull.wait_for(
			lock,
			std::chrono::milliseconds(50),
			[this]()
			{
				return stopped() || values.size() < capacity;
			}
		);
		if(stopped())
			return false;
		values.push_back(std::move(value));
		notEmpty.notify_one();
		return true;
	}

	bool pop(T & value)
	{
		std::unique_lock lock(mutex);
		while(true)
		{
			notEmpty.wait_for(
				lock,
				std::chrono::milliseconds(50),
				[this]()
				{
					return closed || stopped() || !values.empty();
				}
			);
			if(canceled.load())
				return false;
			if(!values.empty())
			{
				value = std::move(values.front());
				values.pop_front();
				notFull.notify_one();
				return true;
			}
			if(closed || failed.load())
				return false;
		}
	}

	void close()
	{
		{
			const std::lock_guard lock(mutex);
			closed = true;
		}
		notEmpty.notify_all();
		notFull.notify_all();
	}

	void wakeAll()
	{
		notEmpty.notify_all();
		notFull.notify_all();
	}

private:
	bool stopped() const
	{
		return canceled.load() || failed.load();
	}

	const size_t capacity;
	const std::atomic_bool & canceled;
	const std::atomic_bool & failed;
	std::mutex mutex;
	std::condition_variable notEmpty;
	std::condition_variable notFull;
	std::deque<T> values;
	bool closed = false;
};

template<typename T>
class BoundedSequenceQueue
{
public:
	BoundedSequenceQueue(size_t capacity, const std::atomic_bool & canceled, const std::atomic_bool & failed)
		: capacity(capacity), canceled(canceled), failed(failed)
	{}

	bool push(T value)
	{
		std::unique_lock lock(mutex);
		notFull.wait_for(
			lock,
			std::chrono::milliseconds(50),
			[this]()
			{
				return stopped() || values.size() < capacity;
			}
		);
		if(stopped())
			return false;
		const quint64 sequence = value.sequence;
		values.emplace(sequence, std::move(value));
		notEmpty.notify_one();
		return true;
	}

	bool pop(T & value)
	{
		std::unique_lock lock(mutex);
		while(true)
		{
			notEmpty.wait_for(
				lock,
				std::chrono::milliseconds(50),
				[this]()
				{
					return closed || stopped() || !values.empty();
				}
			);
			if(canceled.load())
				return false;
			if(!values.empty())
			{
				auto first = values.begin();
				value = std::move(first->second);
				values.erase(first);
				notFull.notify_one();
				return true;
			}
			if(closed || failed.load())
				return false;
		}
	}

	void close()
	{
		{
			const std::lock_guard lock(mutex);
			closed = true;
		}
		notEmpty.notify_all();
		notFull.notify_all();
	}

	void wakeAll()
	{
		notEmpty.notify_all();
		notFull.notify_all();
	}

private:
	bool stopped() const
	{
		return canceled.load() || failed.load();
	}

	const size_t capacity;
	const std::atomic_bool & canceled;
	const std::atomic_bool & failed;
	std::mutex mutex;
	std::condition_variable notEmpty;
	std::condition_variable notFull;
	std::map<quint64, T> values;
	bool closed = false;
};

class SharedTaskExecutor
{
public:
	using Task = std::function<void()>;

	SharedTaskExecutor(
		size_t workerCount,
		size_t capacity,
		const std::atomic_bool & canceled,
		std::atomic_bool & failed
	)
		: workerCount(workerCount), capacity(capacity), canceled(canceled), failed(failed)
	{
		threads.reserve(workerCount);
		for(size_t index = 0; index < workerCount; ++index)
			threads.emplace_back([this]() { run(); });
	}

	~SharedTaskExecutor()
	{
		close();
	}

	bool submit(int priority, quint64 sequence, Task task)
	{
		{
			std::unique_lock lock(mutex);
			notFull.wait_for(
				lock,
				std::chrono::milliseconds(50),
				[this]()
				{
					return closing || stopped() || tasks.size() < capacity;
				}
			);
			if(closing || stopped())
				return false;
			pushLocked(priority, sequence, std::move(task));
		}
		notEmpty.notify_one();
		return true;
	}

	bool submitOrRun(int priority, quint64 sequence, Task task)
	{
		{
			std::unique_lock lock(mutex);
			if(closing || stopped())
				return false;
			if(tasks.size() < capacity)
			{
				pushLocked(priority, sequence, std::move(task));
				notEmpty.notify_one();
				return true;
			}
		}
		execute(std::move(task));
		return true;
	}

	void wakeAll()
	{
		notEmpty.notify_all();
		notFull.notify_all();
	}

	std::string firstFailure() const
	{
		const std::lock_guard lock(failureMutex);
		return firstFailureText;
	}

	void close()
	{
		if(closed.exchange(true))
			return;
		{
			const std::lock_guard lock(mutex);
			closing = true;
		}
		wakeAll();
		for(std::thread & thread : threads)
		{
			if(thread.joinable())
				thread.join();
		}
	}

private:
	struct Entry
	{
		int priority = 0;
		quint64 sequence = 0;
		Task task;
	};

	struct EntryGreater
	{
		bool operator()(const Entry & lhs, const Entry & rhs) const
		{
			if(lhs.priority != rhs.priority)
				return lhs.priority > rhs.priority;
			return lhs.sequence > rhs.sequence;
		}
	};

	bool stopped() const
	{
		return canceled.load() || failed.load();
	}

	void pushLocked(int priority, quint64 sequence, Task task)
	{
		tasks.push({priority, sequence, std::move(task)});
	}

	void run()
	{
		while(true)
		{
			Task task;
			{
				std::unique_lock lock(mutex);
				notEmpty.wait_for(
					lock,
					std::chrono::milliseconds(50),
					[this]()
					{
						return closing || canceled.load() || !tasks.empty();
					}
				);
				if(canceled.load())
					return;
				if(tasks.empty())
				{
					if(closing || failed.load())
						return;
					continue;
				}
				task = std::move(tasks.top().task);
				tasks.pop();
				notFull.notify_one();
			}
			execute(std::move(task));
		}
	}

	void execute(Task task)
	{
		try
		{
			task();
		}
		catch(const std::exception & exception)
		{
			{
				const std::lock_guard lock(failureMutex);
				if(firstFailureText.empty())
					firstFailureText = exception.what();
			}
			failed.store(true);
			logGlobal->error("HD mod generation: shared CPU task failed: %s", exception.what());
		}
		catch(...)
		{
			{
				const std::lock_guard lock(failureMutex);
				if(firstFailureText.empty())
					firstFailureText = "Unknown exception";
			}
			failed.store(true);
			logGlobal->error("HD mod generation: shared CPU task failed with an unknown exception");
		}
	}

	const size_t workerCount;
	const size_t capacity;
	const std::atomic_bool & canceled;
	std::atomic_bool & failed;
	std::atomic_bool closed = false;
	std::mutex mutex;
	mutable std::mutex failureMutex;
	std::string firstFailureText;
	std::condition_variable notEmpty;
	std::condition_variable notFull;
	std::priority_queue<Entry, std::vector<Entry>, EntryGreater> tasks;
	std::vector<std::thread> threads;
	bool closing = false;
};
}
