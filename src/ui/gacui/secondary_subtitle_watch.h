#pragma once

#include "../../secondary_subtitle_reload_policy.h"

#include <libaegisub/signal.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

class UiTimer;
class UiTimerHost;
class WatchedFile;

namespace aegisub::gacui {

class SecondarySubtitleWatch final {
	struct State;
	std::shared_ptr<State> async_state;
	SecondarySubtitleWatchState state;
	std::function<bool()> ready;
	std::function<void(agi::fs::path const&, std::uint64_t)> reload;
	std::function<void(std::string const&)> report_error;
	std::unique_ptr<WatchedFile> source_watcher;
	std::unique_ptr<WatchedFile> companion_watcher;
	std::unique_ptr<WatchedFile> catalog_watcher;
	std::optional<agi::signal::Connection> catalog_connection;
	std::unique_ptr<UiTimer> retry_timer;
	std::jthread scan_worker;
	agi::fs::path source_path;
	agi::fs::path companion_path;
	agi::fs::path catalog_path;

	void OnChanged(std::uint64_t generation);
	void Scan(std::uint64_t generation);
	void ProcessPending();

	public:
	SecondarySubtitleWatch(std::shared_ptr<UiTimerHost> timers,
						   std::function<bool()> ready,
						   std::function<void(agi::fs::path const&, std::uint64_t)> reload,
						   std::function<void(std::string const&)> report_error = {});
	~SecondarySubtitleWatch();

	SecondarySubtitleWatch(SecondarySubtitleWatch const&) = delete;
	SecondarySubtitleWatch& operator=(SecondarySubtitleWatch const&) = delete;

	void SetSource(agi::fs::path source, agi::fs::path companion = {});
	void NotifyReady();
	void Clear();

	[[nodiscard]] std::uint64_t Generation() const noexcept { return state.Generation(); }
	[[nodiscard]] bool Pending() const noexcept { return state.Pending(); }
};

}
