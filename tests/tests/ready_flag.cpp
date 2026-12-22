#include <main.h>

#include "../../src/ready_flag.h"

#include <atomic>
#include <chrono>
#include <latch>
#include <thread>

TEST(ready_flag, wait_for_observes_signal) {
	using Clock = std::chrono::steady_clock;
	ReadyFlag flag;
	std::latch started(1);
	std::latch release(1);
	auto const origin = Clock::now();
	auto elapsed = [&] {
		return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - origin).count();
	};
	std::chrono::microseconds::rep worker_start{};
	std::chrono::microseconds::rep signal_begin{};
	std::chrono::microseconds::rep signal_end{};
	std::jthread signaler([&] {
		worker_start = elapsed();
		started.count_down();
		release.wait();
		signal_begin = elapsed();
		flag.Signal();
		signal_end = elapsed();
	});

	// Keep thread startup outside the timeout and allow either ordering at WaitFor entry.
	started.wait();
	release.count_down();
	auto const wait_begin = elapsed();
	bool const observed = flag.WaitFor(std::chrono::milliseconds(250));
	auto const wait_end = elapsed();
	signaler.join();

	::testing::Message timeline;
	timeline << "worker_start=" << worker_start << " wait_begin=" << wait_begin
	         << " signal_begin=" << signal_begin << " signal_end=" << signal_end << " wait_end=" << wait_end;
	RecordProperty("timeline_us", timeline.GetString());
	EXPECT_TRUE(observed) << "Timeline (us): " << timeline.GetString();
}

TEST(ready_flag, wait_for_times_out_without_signal) {
	ReadyFlag flag;
	auto const timeout = std::chrono::milliseconds(25);
	auto const start = std::chrono::steady_clock::now();
	EXPECT_FALSE(flag.WaitFor(timeout));
	EXPECT_GE(std::chrono::steady_clock::now() - start, timeout);
}

TEST(ready_flag, wait_blocks_until_signal) {
	ReadyFlag flag;
	std::atomic<bool> completed = false;

	std::jthread waiter([&](std::stop_token) {
		flag.Wait();
		completed = true;
	});

	std::this_thread::sleep_for(std::chrono::milliseconds(25));
	EXPECT_FALSE(completed.load());
	flag.Signal();
	waiter.join();
	EXPECT_TRUE(completed.load());
}
