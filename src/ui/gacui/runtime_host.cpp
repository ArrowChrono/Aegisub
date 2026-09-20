#include "runtime_host.h"

#include <GacUI.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {

using vl::presentation::GetCurrentController;
using vl::presentation::INativeAsyncService;
using vl::presentation::INativeDelay;

void VerifyMainThread(INativeAsyncService *service) {
	if (!service->IsInMainThread(nullptr))
		throw std::logic_error("GacUI host operation requires the main thread");
}

class GacUiTimer final : public UiTimer {
	struct State : std::enable_shared_from_this<State> {
		INativeAsyncService *service;
		std::function<void()> callback;
		ExceptionHandler on_exception;
		vl::Ptr<INativeDelay> delay;
		std::uint64_t generation = 0;
		int interval_ms = 0;
		bool repeating = false;
		bool running = false;

		State(std::function<void()> callback, ExceptionHandler on_exception)
			: service(GetCurrentController()->AsyncService()), callback(std::move(callback)), on_exception(std::move(on_exception)) {}

		void Stop() {
			++generation;
			running = false;
			if (delay) {
				// Cancel can fail after GacUI snapshots due timers. The generation
				// check below also invalidates those already-scheduled callbacks.
				delay->Cancel();
				delay = {};
			}
		}

		void Schedule() {
			delay = service->DelayExecuteInMainThread([weak = weak_from_this(), expected = generation] {
				auto state = weak.lock();
				if (!state || !state->running || state->generation != expected)
					return;
				state->delay = {};
				state->running = state->repeating;
				try {
					state->callback();
				}
				catch (...) {
					state->Stop();
					state->on_exception(std::current_exception());
				}
				// The callback may stop, restart, or destroy its timer.
				if (state->running && state->generation == expected)
					state->Schedule();
			},
													  interval_ms);
		}
	};

	std::shared_ptr<State> state;

	void Start(int delay_ms, bool repeating) {
		VerifyMainThread(state->service);
		state->Stop();
		state->interval_ms = std::max(repeating ? 1 : 0, delay_ms);
		state->repeating = repeating;
		state->running = true;
		state->Schedule();
	}

	public:
	GacUiTimer(std::function<void()> callback, ExceptionHandler on_exception)
		: state(std::make_shared<State>(std::move(callback), std::move(on_exception))) {}

	~GacUiTimer() override { Stop(); }
	void StartOnce(int delay_ms) override { Start(delay_ms, false); }
	void StartRepeating(int interval_ms) override { Start(interval_ms, true); }
	void Stop() override {
		VerifyMainThread(state->service);
		state->Stop();
	}
	[[nodiscard]] bool IsRunning() const override {
		VerifyMainThread(state->service);
		return state->running;
	}
};

class GacUiTimerHost final : public UiTimerHost {
	ExceptionHandler on_exception;

	public:
	explicit GacUiTimerHost(ExceptionHandler on_exception)
		: on_exception(std::move(on_exception)) {}

	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		VerifyMainThread(GetCurrentController()->AsyncService());
		return std::make_unique<GacUiTimer>(std::move(callback), on_exception);
	}
};

}

struct MainQueue::State : std::enable_shared_from_this<State> {
	INativeAsyncService *service = GetCurrentController()->AsyncService();
	ExceptionHandler on_exception;
	std::mutex mutex;
	std::deque<agi::dispatch::Thunk> jobs;
	bool wake_pending = false;
	bool closed = false;

	explicit State(ExceptionHandler on_exception)
		: on_exception(std::move(on_exception)) {}

	void Post(agi::dispatch::Thunk thunk) {
		std::scoped_lock lock(mutex);
		if (closed)
			throw std::logic_error("GacUI main queue is closed");
		jobs.push_back(std::move(thunk));
		if (wake_pending)
			return;
		wake_pending = true;
		service->InvokeInMainThread(nullptr, [weak = weak_from_this()] {
			if (auto state = weak.lock())
				state->Flush();
		});
	}

	std::size_t Flush() {
		VerifyMainThread(service);
		std::size_t count;
		{
			std::scoped_lock lock(mutex);
			wake_pending = false;
			count = jobs.size();
		}
		std::size_t ran = 0;
		// Bound each drain to the entry count so self-posting work cannot starve
		// the event loop. Pop individually to permit nested modal message loops.
		for (; ran < count; ++ran) {
			agi::dispatch::Thunk thunk;
			{
				std::scoped_lock lock(mutex);
				if (jobs.empty())
					break;
				thunk = std::move(jobs.front());
				jobs.pop_front();
			}
			try {
				thunk();
			}
			catch (...) {
				on_exception(std::current_exception());
			}
		}
		return ran;
	}
};

MainQueue::MainQueue(ExceptionHandler on_exception)
	: state(std::make_shared<State>(std::move(on_exception))) {
	VerifyMainThread(state->service);
}

MainQueue::~MainQueue() { Close(); }

AppRuntimeMainQueueHooks MainQueue::Hooks() const {
	return {
		.invoke_main = [state = state](agi::dispatch::Thunk thunk) { state->Post(std::move(thunk)); },
		.is_main_thread = [state = state] { return state->service->IsInMainThread(nullptr); },
		.flush_main_jobs = [state = state] { return state->Flush(); },
	};
}

std::size_t MainQueue::Flush() { return state->Flush(); }

void MainQueue::Close() {
	VerifyMainThread(state->service);
	{
		std::scoped_lock lock(state->mutex);
		if (state->closed)
			return;
		// Seal before draining: a queued job may post a successor even after
		// external producers have stopped. Reject it instead of leaving an
		// undrained synchronous waiter or spinning on self-posting work.
		state->closed = true;
	}
	state->Flush();
}

std::shared_ptr<UiTimerHost> CreateUiTimerHost(ExceptionHandler on_exception) {
	VerifyMainThread(GetCurrentController()->AsyncService());
	return std::make_shared<GacUiTimerHost>(std::move(on_exception));
}

}
