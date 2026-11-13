#include "secondary_subtitle_watch.h"
#include "directory_changes.h"

#include "subtitle_document.h"
#include "../../watched_file.h"
#include "../../ui_timer.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>

#include <array>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
struct SecondarySubtitleWatch::State {
	SecondarySubtitleWatch *owner = nullptr;
	std::optional<std::array<std::uint64_t, 4>> source_fingerprint;
	std::optional<std::array<std::uint64_t, 4>> companion_fingerprint;
	std::uint64_t generation = 0;
	bool busy = false;
	bool scan_pending = false;
};

SecondarySubtitleWatch::SecondarySubtitleWatch(std::shared_ptr<UiTimerHost> timers,
											   std::function<bool()> ready,
											   std::function<void(agi::fs::path const&, std::uint64_t)> reload,
											   std::function<void(std::string const&)> report_error)
	: async_state(std::make_shared<State>()), ready(std::move(ready)), reload(std::move(reload)), report_error(std::move(report_error)), source_watcher(std::make_unique<WatchedFile>(CreateDirectoryChangesBackend([this] { return source_path; }))), companion_watcher(std::make_unique<WatchedFile>(CreateDirectoryChangesBackend([this] { return companion_path; }))) {
	async_state->owner = this;
	if (!timers)
		timers = GetUiTimerHost();
	if (!this->ready || !this->reload)
		throw std::invalid_argument("Secondary subtitle watch requires readiness and reload callbacks");
	if (timers)
		retry_timer = timers->CreateTimer([this] { ProcessPending(); });

	source_watcher->SetChangedCallback([this](auto const&) { OnChanged(state.Generation()); });
	companion_watcher->SetChangedCallback([this](auto const&) { OnChanged(state.Generation()); });
	auto const on_error = [this](auto const& message) {
		if (this->report_error)
			this->report_error(message);
	};
	source_watcher->SetErrorCallback(on_error);
	companion_watcher->SetErrorCallback(on_error);
}

SecondarySubtitleWatch::~SecondarySubtitleWatch() {
	async_state->owner = nullptr;
	Clear();
	scan_worker.request_stop();
	if (scan_worker.joinable())
		scan_worker.join();
}

void SecondarySubtitleWatch::SetSource(agi::fs::path source, agi::fs::path companion) {
	if (retry_timer)
		retry_timer->Stop();
	source_watcher->ClearTargetPath();
	companion_watcher->ClearTargetPath();
	if (scan_worker.joinable()) {
		scan_worker.request_stop();
		scan_worker.join();
	}
	auto const generation = state.SelectSource();
	async_state->generation = generation;
	async_state->source_fingerprint.reset();
	async_state->companion_fingerprint.reset();
	async_state->busy = false;
	async_state->scan_pending = false;
	source_path = std::move(source);
	companion_path = std::move(companion);
	if (source_path.empty())
		return;

	source_watcher->SetChangedCallback([this, generation](auto const&) { OnChanged(generation); });
	companion_watcher->SetChangedCallback([this, generation](auto const&) { OnChanged(generation); });
	source_watcher->SetTargetPath(source_path);
	if (!companion_path.empty())
		companion_watcher->SetTargetPath(companion_path);
	state.MarkChanged(generation);
	Scan(generation);
}

void SecondarySubtitleWatch::OnChanged(std::uint64_t generation) {
	if (generation != state.Generation())
		return;
	if (!async_state->source_fingerprint)
		state.MarkChanged(generation);
	Scan(generation);
}

void SecondarySubtitleWatch::Scan(std::uint64_t generation) {
	if (generation != state.Generation() || source_path.empty())
		return;
	if (async_state->busy) {
		async_state->scan_pending = true;
		return;
	}
	async_state->busy = true;
	async_state->scan_pending = false;
	auto const source = source_path;
	auto const companion = companion_path;
	auto const weak = std::weak_ptr<State>(async_state);
	scan_worker = std::jthread([weak, generation, source, companion](std::stop_token const& stop) {
		std::optional<std::array<std::uint64_t, 4>> source_fingerprint;
		std::optional<std::array<std::uint64_t, 4>> companion_fingerprint;
		auto const key = [](SubtitleDocument::FileFingerprint const& fingerprint) {
			return std::array<std::uint64_t, 4>{fingerprint.exists ? 1u : 0u,
												static_cast<std::uint64_t>(fingerprint.modified_time), fingerprint.size, fingerprint.hash};
		};
		std::string error;
		try {
			source_fingerprint = key(SubtitleDocument::Fingerprint(source, stop));
			if (!stop.stop_requested() && !companion.empty())
				companion_fingerprint = key(SubtitleDocument::Fingerprint(companion, stop));
		}
		catch (agi::UserCancelException const&) {
			return;
		}
		catch (agi::Exception const& exception) {
			error = exception.GetMessage();
		}
		catch (std::exception const& exception) {
			error = exception.what();
		}
		if (stop.stop_requested())
			return;
		agi::dispatch::Main().Async([weak, generation, source_fingerprint, companion_fingerprint, error = std::move(error)] {
			if (auto state = weak.lock(); state && state->owner) {
				auto& owner = *state->owner;
				if (state->generation != generation || owner.state.Generation() != generation)
					return;
				state->busy = false;
				if (!error.empty()) {
					if (owner.report_error)
						owner.report_error(error);
				}
				else if (source_fingerprint) {
					bool const changed = state->source_fingerprint &&
										 (*state->source_fingerprint != *source_fingerprint || state->companion_fingerprint != companion_fingerprint);
					state->source_fingerprint = source_fingerprint;
					state->companion_fingerprint = companion_fingerprint;
					if (changed)
						owner.state.MarkChanged(generation);
					owner.ProcessPending();
				}
				if (state->scan_pending)
					owner.Scan(generation);
			}
		});
	});
}

void SecondarySubtitleWatch::NotifyReady() {
	ProcessPending();
}

void SecondarySubtitleWatch::ProcessPending() {
	auto const generation = state.Generation();
	if (!state.Pending() || !async_state->source_fingerprint)
		return;
	if (!state.TryConsume(generation, ready())) {
		if (retry_timer)
			retry_timer->StartOnce(100);
		return;
	}
	if (retry_timer)
		retry_timer->Stop();
	if (state.Generation() == generation && !source_path.empty()) {
		auto const path = source_path;
		reload(path, generation);
	}
}

void SecondarySubtitleWatch::Clear() {
	if (retry_timer)
		retry_timer->Stop();
	if (scan_worker.joinable())
		scan_worker.request_stop();
	source_watcher->ClearTargetPath();
	companion_watcher->ClearTargetPath();
	state.SelectSource();
	async_state->generation = state.Generation();
	async_state->source_fingerprint.reset();
	async_state->companion_fingerprint.reset();
	async_state->busy = false;
	async_state->scan_pending = false;
	source_path.clear();
	companion_path.clear();
}

}
