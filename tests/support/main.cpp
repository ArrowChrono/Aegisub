// Copyright (c) 2010, Amar Takhar <verm@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include "main.h"
#include "util.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/log.h>

#include <atomic>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

namespace {
std::mutex main_queue_mutex;
std::deque<agi::dispatch::Thunk> main_queue;

std::size_t FlushMainQueue() {
	std::size_t executed = 0;
	while (true) {
		agi::dispatch::Thunk thunk;
		{
			std::lock_guard<std::mutex> lock(main_queue_mutex);
			if (main_queue.empty())
				return executed;

			thunk = std::move(main_queue.front());
			main_queue.pop_front();
		}

		++executed;
		thunk();
	}
}
}

void InitTestDispatch() {
	agi::dispatch::Init([](agi::dispatch::Thunk f) {
		std::scoped_lock lock(main_queue_mutex);
		main_queue.emplace_back(std::move(f));
	}, [main_thread = std::this_thread::get_id()] {
		return std::this_thread::get_id() == main_thread;
	}, FlushMainQueue);
}

void TestWithCustomDispatch::TearDown() {
	EXPECT_NO_THROW(agi::dispatch::RunMainJobsForTests());
	InitTestDispatch();
}

void TestWithCustomDispatch::TearDownTestSuite() {
	EXPECT_TRUE(agi::dispatch::IsMainThread());
	auto const main_thread = std::this_thread::get_id();
	auto calls = std::make_shared<std::atomic<int>>(0);
	agi::dispatch::Background().Sync([main_thread, calls] {
		EXPECT_FALSE(agi::dispatch::IsMainThread());
		agi::dispatch::Main().Async([main_thread, calls] {
			EXPECT_EQ(main_thread, std::this_thread::get_id());
			++*calls;
		});
	});
	EXPECT_EQ(0, calls->load());
	EXPECT_GT(agi::dispatch::RunMainJobsForTests(), 0U);
	EXPECT_EQ(1, calls->load());
	EXPECT_EQ(0U, agi::dispatch::RunMainJobsForTests());
}

int main(int argc, char **argv) {
	InitTestDispatch();

	agi::log::LogSink sink;
	agi::log::log = &sink;
	::testing::InitGoogleTest(&argc, argv);
	srand(time(nullptr));

	auto result = RUN_ALL_TESTS();
	if (util::test_flag("AEGISUB_REQUIRE_TESTS")) {
		auto const* tests = ::testing::UnitTest::GetInstance();
		if (tests->skipped_test_count() != 0 || tests->test_to_run_count() == 0) {
			std::cerr << "Strict verification requires a nonempty selection with no skipped tests.\n";
			result = 1;
		}
	}
	if (result != 0) {
		// Discovery and passing workers need only the sink's bounded history.
		agi::log::JsonEmitter output("./");
		for (auto const& message : sink.GetMessages())
			output.log(message);
	}
	agi::log::log = nullptr;
	return result;
}
