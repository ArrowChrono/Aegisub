#pragma once

#include "app_runtime.h"
#include "ui_timer.h"

#include <exception>
#include <functional>
#include <memory>

namespace aegisub::gacui {

// The handler runs on the UI thread and must not throw across GacUI's event loop.
using ExceptionHandler = std::function<void(std::exception_ptr)>;

class MainQueue {
	struct State;
	std::shared_ptr<State> state;

	public:
	explicit MainQueue(ExceptionHandler on_exception);
	~MainQueue();
	MainQueue(MainQueue const&) = delete;
	MainQueue& operator=(MainQueue const&) = delete;

	AppRuntimeMainQueueHooks Hooks() const;
	std::size_t Flush();
	// Quiesce background producers before closing, while GacUI is still alive.
	// Seals the queue and drains accepted jobs (including synchronous waiters).
	// Posts from those jobs are rejected, like all subsequent posts.
	void Close();
};

// Creation and all timer operations, including destruction, are UI-thread-only.
std::shared_ptr<UiTimerHost> CreateUiTimerHost(ExceptionHandler on_exception);

}
