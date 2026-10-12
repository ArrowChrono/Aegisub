#pragma once

#include <libaegisub/signal.h>

#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class UiTimer;
class UiTimerHost;

namespace aegisub::gacui {
class SubtitleDocument;

class PeriodicAutosave final {
	struct State;
	std::shared_ptr<State> state;
	std::unique_ptr<UiTimer> timer;
	std::vector<agi::signal::Connection> connections;
	std::jthread worker;

	void ResetTimer();
	void Tick();

	public:
	PeriodicAutosave(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers = {},
					 std::function<void(std::string const&)> status = {});
	~PeriodicAutosave();
	PeriodicAutosave(PeriodicAutosave const&) = delete;
	PeriodicAutosave& operator=(PeriodicAutosave const&) = delete;
};
}
