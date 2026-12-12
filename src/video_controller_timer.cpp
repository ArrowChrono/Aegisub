// Copyright (c) 2026
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include "video_controller_timer.h"

#include "async_video_trace.h"
#include "perf_trace.h"
#include "threaded_ui_timer.h"
#include "ui_timer.h"

#include <chrono>
#include <utility>

namespace {

std::shared_ptr<UiTimerHost> ResolveUiTimerHost() {
	if (auto host = GetUiTimerHost())
		return host;
	return CreateThreadedUiTimerHost();
}

class DispatchVideoControllerTimer final : public VideoControllerTimer {
	std::unique_ptr<UiTimer> playback_timer;
	VideoPlaybackTimerSchedule schedule;

public:
	explicit DispatchVideoControllerTimer(std::function<void()> on_play_timer)
	: playback_timer(ResolveUiTimerHost()->CreateTimer(std::move(on_play_timer))) {
	}

	void StartOnce(int delay_ms) override {
		schedule = {};
		playback_timer->StartOnce(delay_ms);
	}

	void Start(int interval_ms) override {
		schedule = {};
		if (perf_trace::IsCategoryEnabled(perf_trace::Category::Video)) {
			// The UI timer exposes the requested cadence. Its native delivery
			// deadlines can drift or coalesce independently of this schedule.
			auto const armed_ns = aegisub::async_video_trace::CaptureTimestamp();
			if (armed_ns) {
				auto const interval_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
					std::chrono::milliseconds(interval_ms)).count();
				schedule = {.nominal_first_due_ns = armed_ns + interval_ns, .interval_ms = interval_ms};
			}
		}
		playback_timer->StartRepeating(interval_ms);
	}

	void Stop() override {
		schedule = {};
		playback_timer->Stop();
	}

	bool IsRunning() const override {
		return playback_timer->IsRunning();
	}

	[[nodiscard]] VideoPlaybackTimerSchedule GetRepeatingSchedule() const override {
		return schedule;
	}
};

}

std::unique_ptr<VideoControllerTimer> CreateVideoControllerTimer(
	std::function<void()> on_play_timer) {
	return std::make_unique<DispatchVideoControllerTimer>(std::move(on_play_timer));
}
