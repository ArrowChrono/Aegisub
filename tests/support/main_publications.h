#pragma once

#include <libaegisub/dispatch.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <utility>

class MainPublications {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	bool closing = false;

	public:
	void Post(agi::dispatch::Thunk thunk) {
		{
			std::scoped_lock lock(mutex);
			if (!closing) {
				pending.emplace_back(std::move(thunk));
				changed.notify_all();
				return;
			}
		}
		thunk();
	}

	bool WaitFor(std::size_t count) {
		std::unique_lock lock(mutex);
		return changed.wait_for(lock, std::chrono::seconds(5), [&] { return pending.size() >= count; }) && pending.size() == count;
	}

	std::size_t Size() {
		std::scoped_lock lock(mutex);
		return pending.size();
	}

	void Run(bool newest = false) {
		agi::dispatch::Thunk thunk;
		{
			std::scoped_lock lock(mutex);
			if (pending.empty())
				throw std::logic_error("No main-thread publication is pending");
			if (newest) {
				thunk = std::move(pending.back());
				pending.pop_back();
			}
			else {
				thunk = std::move(pending.front());
				pending.pop_front();
			}
		}
		thunk();
	}

	std::deque<agi::dispatch::Thunk> Close() {
		std::scoped_lock lock(mutex);
		closing = true;
		return std::move(pending);
	}
};
