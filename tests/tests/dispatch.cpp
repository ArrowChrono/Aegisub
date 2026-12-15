#include <main.h>

#include "../../src/audio_controller_timer.h"
#include "../../src/ui_timer.h"
#include "../../src/video_controller_timer.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/scope_exit.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string_view>
#endif

namespace {
class DispatchFixture : public TestWithCustomDispatch {
protected:
	std::mutex mutex;
	std::condition_variable cv;
	std::deque<agi::dispatch::Thunk> main_queue;
	std::thread::id main_thread_id = std::this_thread::get_id();

	void SetUp() override {
		agi::dispatch::Init([this](agi::dispatch::Thunk thunk) {
			std::scoped_lock lock(mutex);
			main_queue.emplace_back(std::move(thunk));
			cv.notify_all();
		}, [this] {
			return std::this_thread::get_id() == main_thread_id;
		}, [this] {
			return PumpMainTasks();
		});
	}

	bool WaitForMainTasks(size_t count) {
		std::unique_lock<std::mutex> lock(mutex);
		return cv.wait_for(lock, std::chrono::seconds(2), [&] { return main_queue.size() >= count; });
	}

	std::size_t PumpMainTasks() {
		std::size_t executed = 0;
		while (true) {
			agi::dispatch::Thunk thunk;
			{
				std::lock_guard<std::mutex> lock(mutex);
				if (main_queue.empty())
					return executed;

				thunk = std::move(main_queue.front());
				main_queue.pop_front();
			}
			++executed;
			thunk();
		}
	}
};
}

TEST_F(DispatchFixture, background_executor_runs_tasks) {
	std::mutex done_mutex;
	std::condition_variable done_cv;
	bool done = false;

	agi::dispatch::BackgroundExecutor().Post([&] {
		std::scoped_lock lock(done_mutex);
		done = true;
		done_cv.notify_one();
	});

	std::unique_lock<std::mutex> lock(done_mutex);
	ASSERT_TRUE(done_cv.wait_for(lock, std::chrono::seconds(2), [&] { return done; }));
}

TEST_F(DispatchFixture, serial_queue_preserves_order) {
	auto queue = agi::dispatch::Create();
	std::mutex done_mutex;
	std::condition_variable done_cv;
	std::vector<int> values;

	for (int i = 0; i < 6; ++i) {
		queue->Async([&, i] {
			std::scoped_lock lock(done_mutex);
			values.push_back(i);
			if (i == 5)
				done_cv.notify_one();
		});
	}

	std::unique_lock<std::mutex> lock(done_mutex);
	ASSERT_TRUE(done_cv.wait_for(lock, std::chrono::seconds(2), [&] { return values.size() == 6; }));
	EXPECT_EQ((std::vector<int>{0, 1, 2, 3, 4, 5}), values);
}

TEST_F(DispatchFixture, shutdown_drains_accepted_work_before_reinitialization) {
	auto queue = agi::dispatch::Create();
	std::atomic<int> completed{0};
	for (int i = 0; i < 128; ++i) {
		agi::dispatch::Background().Async([&] { ++completed; });
		queue->Async([&] { ++completed; });
	}
	agi::dispatch::Shutdown();
	ASSERT_EQ(256, completed.load());

	// Late posts must not start a new worker generation.
	agi::dispatch::Background().Sync([&] { EXPECT_EQ(main_thread_id, std::this_thread::get_id()); });
	// Log teardown still synchronizes with its existing queue after shutdown.
	queue->Sync([&] { ++completed; });
	EXPECT_EQ(257, completed.load());
	SetUp();
	queue->Sync([&] {
		EXPECT_NE(main_thread_id, std::this_thread::get_id());
		++completed;
	});
	EXPECT_EQ(258, completed.load());
}

TEST_F(DispatchFixture, sync_propagates_exceptions) {
	auto queue = agi::dispatch::Create();
	EXPECT_THROW(queue->Sync([] { throw std::runtime_error("boom"); }), std::runtime_error);
}

TEST_F(DispatchFixture, background_executor_does_not_drop_tasks) {
	std::mutex done_mutex;
	std::condition_variable done_cv;
	int completed = 0;

	for (int i = 0; i < 64; ++i) {
		agi::dispatch::Background().Async([&] {
			std::lock_guard<std::mutex> lock(done_mutex);
			++completed;
			if (completed == 64)
				done_cv.notify_one();
		});
	}

	std::unique_lock<std::mutex> lock(done_mutex);
	ASSERT_TRUE(done_cv.wait_for(lock, std::chrono::seconds(2), [&] { return completed == 64; }));
}

TEST_F(DispatchFixture, async_exception_is_bridged_to_main_executor) {
	agi::dispatch::Background().Async([] { throw std::runtime_error("bridge"); });

	ASSERT_TRUE(WaitForMainTasks(1));
	EXPECT_THROW(agi::dispatch::RunMainJobsForTests(), std::runtime_error);
}

TEST_F(DispatchFixture, run_main_jobs_for_tests_drains_pending_queue) {
	auto values = std::make_shared<std::vector<int>>();

	agi::dispatch::Main().Async([values] { values->push_back(1); });
	agi::dispatch::Main().Async([values] { values->push_back(2); });

	ASSERT_TRUE(WaitForMainTasks(2));
	EXPECT_EQ(2u, agi::dispatch::RunMainJobsForTests());
	EXPECT_EQ((std::vector<int>{1, 2}), *values);
	EXPECT_EQ(0u, agi::dispatch::RunMainJobsForTests());
}

TEST_F(DispatchFixture, controller_timers_without_a_host_cancel_queued_ticks_on_stop) {
	auto previous = GetUiTimerHost();
	auto restore = agi::make_scope_exit([&] { InstallUiTimerHost(previous); });
	ResetUiTimerHost();

	auto check_timer = [&](auto create_timer) {
		int ticks = 0;
		auto timer = create_timer([&] { ++ticks; });
		timer->Start(10);
		EXPECT_FALSE(GetUiTimerHost());
		ASSERT_TRUE(WaitForMainTasks(1));
		PumpMainTasks();
		ASSERT_GT(ticks, 0);

		ASSERT_TRUE(WaitForMainTasks(1));
		timer->Stop();
		auto const delivered = ticks;
		PumpMainTasks();
		EXPECT_EQ(delivered, ticks);
		EXPECT_FALSE(GetUiTimerHost());
	};

	check_timer(CreateAudioControllerTimer);
	PumpMainTasks(); // Drain any posts racing with audio timer shutdown.
	check_timer(CreateVideoControllerTimer);
}

TEST_F(DispatchFixture, is_main_thread_uses_registered_checker) {
	EXPECT_TRUE(agi::dispatch::IsMainThread());

	std::mutex done_mutex;
	std::condition_variable done_cv;
	bool is_main = true;
	bool done = false;

	agi::dispatch::Background().Async([&] {
		std::scoped_lock lock(done_mutex);
		is_main = agi::dispatch::IsMainThread();
		done = true;
		done_cv.notify_one();
	});

	std::unique_lock<std::mutex> lock(done_mutex);
	ASSERT_TRUE(done_cv.wait_for(lock, std::chrono::seconds(2), [&] { return done; }));
	EXPECT_FALSE(is_main);
}

#ifdef _WIN32
namespace {
constexpr DWORD kMsVcThreadNameException = 0x406D1388;

#pragma pack(push, 8)
struct ExpectedThreadNameInfo {
	DWORD dwType;
	LPCSTR szName;
	DWORD dwThreadID;
	DWORD dwFlags;
};
#pragma pack(pop)

constexpr DWORD kExpectedThreadNameParamCount =
	static_cast<DWORD>(sizeof(ExpectedThreadNameInfo) / sizeof(ULONG_PTR));

struct CapturedDispatchThreadNameEvent {
	DWORD thread_id = 0;
	DWORD number_of_parameters = 0;
	DWORD dw_type = 0;
	DWORD dw_thread_id = 0;
	DWORD dw_flags = 0;
	char name[64]{};
	std::atomic<bool> ready{false};
};

struct DispatchThreadNameCapture {
	std::atomic<bool> active{false};
	std::atomic<size_t> count{0};
	CapturedDispatchThreadNameEvent *events = nullptr;
	size_t capacity = 0;
};

DispatchThreadNameCapture g_dispatch_thread_name_capture;

LONG CALLBACK CaptureDispatchThreadNameVeh(EXCEPTION_POINTERS *exception_info) {
	if (exception_info == nullptr || exception_info->ExceptionRecord == nullptr)
		return EXCEPTION_CONTINUE_SEARCH;

	auto const& record = *exception_info->ExceptionRecord;
	if (record.ExceptionCode != kMsVcThreadNameException)
		return EXCEPTION_CONTINUE_SEARCH;

	if (!g_dispatch_thread_name_capture.active.load(std::memory_order_acquire))
		return EXCEPTION_CONTINUE_SEARCH;

	auto const slot = g_dispatch_thread_name_capture.count.fetch_add(1, std::memory_order_relaxed);
	if (slot < g_dispatch_thread_name_capture.capacity) {
		auto& entry = g_dispatch_thread_name_capture.events[slot];
		entry.thread_id = GetCurrentThreadId();
		entry.number_of_parameters = record.NumberParameters;

		ExpectedThreadNameInfo payload{};
		auto const bytes_to_copy = std::min(
			sizeof(payload),
			static_cast<size_t>(record.NumberParameters) * sizeof(ULONG_PTR));
		std::memcpy(&payload, record.ExceptionInformation, bytes_to_copy);
		entry.dw_type = payload.dwType;
		entry.dw_thread_id = payload.dwThreadID;
		entry.dw_flags = payload.dwFlags;

		size_t i = 0;
		if (payload.szName != nullptr) {
			for (; i + 1 < sizeof(entry.name) && payload.szName[i] != '\0'; ++i)
				entry.name[i] = payload.szName[i];
		}
		entry.name[i] = '\0';
		entry.ready.store(true, std::memory_order_release);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

class ScopedDispatchThreadNameCapture {
	std::unique_ptr<CapturedDispatchThreadNameEvent[]> storage;
	size_t storage_capacity = 0;
	PVOID handle = nullptr;
	bool stopped = false;

	public:
	ScopedDispatchThreadNameCapture() {
		agi::dispatch::Shutdown();
		auto const hardware_threads = static_cast<size_t>(std::thread::hardware_concurrency());
		storage_capacity = std::max<size_t>(64U, hardware_threads * 2U + 16U);
		storage = std::make_unique<CapturedDispatchThreadNameEvent[]>(storage_capacity);
		g_dispatch_thread_name_capture.events = storage.get();
		g_dispatch_thread_name_capture.capacity = storage_capacity;
		g_dispatch_thread_name_capture.count.store(0, std::memory_order_relaxed);
		g_dispatch_thread_name_capture.active.store(true, std::memory_order_release);
		handle = AddVectoredExceptionHandler(1, CaptureDispatchThreadNameVeh);
	}

	~ScopedDispatchThreadNameCapture() { Stop(); }

	ScopedDispatchThreadNameCapture(ScopedDispatchThreadNameCapture const&) = delete;
	ScopedDispatchThreadNameCapture& operator=(ScopedDispatchThreadNameCapture const&) = delete;

	void Stop() {
		if (stopped)
			return;
		stopped = true;
		agi::dispatch::Shutdown();
		g_dispatch_thread_name_capture.active.store(false, std::memory_order_release);
		if (handle != nullptr) {
			RemoveVectoredExceptionHandler(handle);
			handle = nullptr;
		}
		g_dispatch_thread_name_capture.events = nullptr;
		g_dispatch_thread_name_capture.capacity = 0;
	}

	[[nodiscard]] bool installed() const { return handle != nullptr; }
	[[nodiscard]] size_t capacity() const { return storage_capacity; }
	[[nodiscard]] CapturedDispatchThreadNameEvent const *events() const { return storage.get(); }
};
} // namespace

TEST_F(DispatchFixture, worker_pool_and_serial_queue_set_thread_names) {
	DWORD worker_tid = 0;
	DWORD serial_tid = 0;

	ScopedDispatchThreadNameCapture capture;
	ASSERT_TRUE(capture.installed());

	SetUp();

	agi::dispatch::Background().Sync([&] {
		worker_tid = GetCurrentThreadId();
	});

	auto queue = agi::dispatch::Create();
	queue->Sync([&] {
		serial_tid = GetCurrentThreadId();
	});

	capture.Stop();

	ASSERT_NE(0U, worker_tid);
	ASSERT_NE(0U, serial_tid);

	auto const captured_count = g_dispatch_thread_name_capture.count.load(std::memory_order_acquire);
	if (captured_count == 0U && IsDebuggerPresent() != FALSE)
		GTEST_SKIP() << "Attached debugger consumed MS_VC_EXCEPTION before the vectored exception handler ran";

	ASSERT_GT(captured_count, 0U);
	ASSERT_LE(captured_count, capture.capacity());

	size_t worker_name_count = 0;
	bool saw_worker_on_worker_tid = false;
	bool saw_serial_on_serial_tid = false;

	auto const *events = capture.events();
	for (size_t i = 0; i < captured_count; ++i) {
		auto const& event = events[i];
		ASSERT_TRUE(event.ready.load(std::memory_order_acquire));
		EXPECT_EQ(kExpectedThreadNameParamCount, event.number_of_parameters);
		EXPECT_EQ(0x1000U, event.dw_type);
		EXPECT_EQ(static_cast<DWORD>(-1), event.dw_thread_id);
		EXPECT_EQ(0U, event.dw_flags);

		auto const name = std::string_view(event.name);
		if (name == "Dispatch Worker") {
			++worker_name_count;
			if (event.thread_id == worker_tid)
				saw_worker_on_worker_tid = true;
		}
		else if (name == "Dispatch Serial" && event.thread_id == serial_tid) {
			saw_serial_on_serial_tid = true;
		}
	}

	EXPECT_GE(worker_name_count, 1U);
	EXPECT_TRUE(saw_worker_on_worker_tid);
	EXPECT_TRUE(saw_serial_on_serial_tid);
}
#endif
