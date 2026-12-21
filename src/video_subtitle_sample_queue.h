#pragma once
#include "video_render_packet.h"
#include <functional>
#include <optional>
#include <stop_token>
#include <utility>

// Owner-thread state. A cancelled worker still has to drain before the
// latest request can run. The caller's stop callback only touches its token.
class VideoSubtitleSampleQueue {
	using Work = std::function<VideoSubtitleSample()>;
	using Complete = std::function<void(VideoSubtitleSample)>;
	std::stop_source stop{std::nostopstate};
	std::optional<std::stop_callback<std::function<void()>>> cancel;
	Complete complete;
	Work pending;

	public:
	void Cancel() {
		stop.request_stop();
		cancel.reset();
		pending = {};
	}
	[[nodiscard]] Work Submit(std::stop_source source, std::stop_token caller, Work work, Complete done) {
		Cancel();
		stop = std::move(source);
		cancel.emplace(caller, [source = stop]() mutable { source.request_stop(); });
		// Registration invokes the callback immediately for an already stopped caller.
		// Keep any previous completion until its worker drains.
		if (stop.stop_requested()) {
			cancel.reset();
			return {};
		}
		bool running = static_cast<bool>(complete);
		complete = std::move(done);
		if (!running) return work;
		pending = std::move(work);
		return {};
	}
	[[nodiscard]] Work Finish(VideoSubtitleSample result) {
		if (auto next = std::exchange(pending, {}); next && !stop.stop_requested()) return next;
		cancel.reset();
		auto done = std::exchange(complete, {});
		if (!stop.stop_requested()) done(std::move(result));
		return {};
	}
};
