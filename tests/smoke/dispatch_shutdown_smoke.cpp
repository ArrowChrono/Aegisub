#include <libaegisub/dispatch.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;

void Require(bool condition, char const *message) {
	if (!condition) {
		std::cerr << "FAIL " << message << '\n'
				  << std::flush;
		// A regression can strand Sync or shutdown itself. Do not let thread or
		// future destructors turn this bounded process check into an endless wait.
		std::_Exit(1);
	}
}

struct DiscardSignal {
	std::promise<void>& promise;
	~DiscardSignal() { promise.set_value(); }
};

}

int main() {
	agi::dispatch::Init([](agi::dispatch::Thunk const& thunk) { thunk(); });
	auto serial = agi::dispatch::Create();
	std::promise<void> release_workers;
	auto release = release_workers.get_future().share();
	std::mutex started_mutex;
	std::condition_variable started_cv;
	unsigned started = 0;
	// Match the pool's documented-in-implementation provisioning so every
	// worker is occupied before its queued drain is deliberately discarded.
	unsigned const worker_count = std::max(4U, std::thread::hardware_concurrency());
	for (unsigned i = 0; i < worker_count; ++i) {
		agi::dispatch::Background().Async([&] {
			{
				std::scoped_lock lock(started_mutex);
				++started;
			}
			started_cv.notify_one();
			Require(release.wait_for(5s) == std::future_status::ready, "held worker exceeded its deadline");
		});
	}
	{
		std::unique_lock lock(started_mutex);
		Require(started_cv.wait_for(lock, 5s, [&] { return started == worker_count; }),
				"not all background workers reached the barrier");
	}

	std::vector<int> order;
	serial->Async([&] { order.push_back(1); });
	serial->Async([&] { order.push_back(2); });
	std::promise<void> discarded;
	auto discarded_future = discarded.get_future();
	auto marker = std::make_shared<DiscardSignal>(discarded);
	agi::dispatch::Background().Async([marker] { Require(false, "discard marker unexpectedly executed"); });
	marker.reset();

	std::promise<void> stopped;
	auto stopped_future = stopped.get_future();
	std::thread shutdown([&] {
		agi::dispatch::Shutdown();
		stopped.set_value();
	});
	Require(discarded_future.wait_for(5s) == std::future_status::ready,
			"shutdown did not discard the queued marker");
	Require(order.empty(), "a serial task ran despite all workers being held");
	release_workers.set_value();
	Require(stopped_future.wait_for(5s) == std::future_status::ready, "shutdown did not join the released workers");
	shutdown.join();

	std::promise<void> synchronized;
	auto synchronized_future = synchronized.get_future();
	std::thread resume([&] {
		serial->Sync([&] { order.push_back(3); });
		synchronized.set_value();
	});
	Require(synchronized_future.wait_for(5s) == std::future_status::ready,
			"a discarded drain stranded the serial queue after restart");
	resume.join();
	Require(order == std::vector<int>{1, 2, 3}, "restarted serial queue lost, duplicated, or reordered retained work");
	agi::dispatch::Shutdown();
	std::cout << "PASS SerialQueueRestartsAfterDiscardedDrain\n";
}
