#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <ostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace perf_trace::detail {
struct WriteStats {
	uint64_t written_entries = 0;
	uint64_t buffered_flushes = 0;
	uint64_t immediate_flushes = 0;
};

// The session serializes submissions. Only the worker touches the stream and
// write counters until destruction joins it. It never takes the session lock.
class BatchWriter {
	struct Batch {
		std::vector<std::string> lines;
		bool immediate;
	};
	std::ostream& stream;
	WriteStats& stats;
	std::atomic<bool> failed{false};
	std::mutex mutex;
	std::condition_variable_any changed;
	std::deque<Batch> pending;
	// Destroy first so the stop request drains pending batches before the join.
	std::jthread worker;

	void Run(std::stop_token const& stop) {
		std::unique_lock lock(mutex);
		while (changed.wait(lock, stop, [this] { return !pending.empty(); })) {
			// Keep the slot occupied until the flush completes, including during shutdown.
			auto batch = std::move(pending.front());
			lock.unlock();
			for (auto const& line : batch.lines) {
				stream << line << '\n';
			}
			stream.flush();
			lock.lock();
			if (!stream) {
				// A failed batch may have written a prefix. Never replay it or count it as complete.
				failed.store(true, std::memory_order_relaxed);
				pending.clear();
				changed.notify_all();
				return;
			}
			stats.written_entries += batch.lines.size();
			if (batch.immediate) {
				++stats.immediate_flushes;
			}
			else {
				++stats.buffered_flushes;
			}
			pending.pop_front();
			changed.notify_all();
		}
	}

	public:
	static constexpr std::size_t capacity = 16;

	BatchWriter(std::ostream& stream, WriteStats& stats)
		: stream(stream), stats(stats), worker([this](std::stop_token const& stop) { Run(stop); }) {}

	[[nodiscard]] bool Failed() const { return failed.load(std::memory_order_relaxed); }

	void Submit(std::vector<std::string> lines, bool immediate) {
		std::unique_lock lock(mutex);
		changed.wait(lock, [this] { return pending.size() < capacity; });
		if (Failed()) {
			return;
		}
		pending.push_back({.lines = std::move(lines), .immediate = immediate});
		changed.notify_one();
		if (immediate) {
			changed.wait(lock, [this] { return pending.empty(); });
		}
	}
};
}
