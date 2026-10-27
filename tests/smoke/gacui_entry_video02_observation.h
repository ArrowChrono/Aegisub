#pragma once

#include "../../src/ui/gacui/audio_window.h"
#include "../../src/ui/gacui/composited_video_surface.h"
#include "../../src/ui/gacui/playback_controller.h"
#include "../../src/ui/gacui/video_window.h"
#include "../../src/ui/gacui/workspace_window.h"
#include <libaegisub/cajun/elements.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <type_traits>
#include <variant>
#include <vector>

namespace aegisub::gacui::smoke {

inline json::Integer Video02Time(std::chrono::steady_clock::time_point time) {
	return std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch()).count();
}

inline json::UnknownElement Video02Version(std::optional<VideoRenderDeliveryVersion> const& value) {
	if (!value) return json::Null();
	json::Object result;
	result["provider"] = static_cast<json::Integer>(value->provider);
	result["content"] = static_cast<json::Integer>(value->content);
	result["request"] = static_cast<json::Integer>(value->request);
	return result;
}

inline char const *Video02Phase(PlaybackPhase phase) {
	constexpr std::array names{"Stopped", "WaitingForVideo", "WaitingForAudio", "Playing", "Finishing", "Error"};
	return names.at(static_cast<std::size_t>(phase));
}

class EntryVideo02Trace final {
	using Event = std::variant<AudioWaveformSeekEvent, WorkspaceSeekEvent, PlaybackDiagnosticEvent,
							   VideoSessionDeliveryEvent, CompositedVideoDeliveryEvent>;
	static constexpr std::size_t capacity = 32768;
	WorkspaceWindow& workspace;
	std::vector<Event> events;
	bool enabled = false;
	bool overflow = false;

	template <class T>
	void Record(T const& value) noexcept {
		if (events.size() == capacity) {
			overflow = true;
			return;
		}
		events.emplace_back(value);
	}

	public:
	explicit EntryVideo02Trace(WorkspaceWindow& workspace, bool enable) : workspace(workspace), enabled(enable) {
		if (!enabled) return;
		events.reserve(capacity);
		workspace.Audio().Waveform().SetSeekDiagnosticCallback([this](auto const& value) noexcept { Record(value); });
		workspace.SetSeekDiagnosticCallback([this](auto const& value) noexcept { Record(value); });
		workspace.Playback().SetDiagnosticCallback([this](auto const& value) noexcept { Record(value); });
		workspace.Video().SetSessionDeliveryObserver([this](auto const& value) noexcept { Record(value); });
		workspace.Video().SetSurfaceDeliveryObserver([this](auto const& value) noexcept { Record(value); });
	}

	~EntryVideo02Trace() {
		if (!enabled) return;
		workspace.Audio().Waveform().SetSeekDiagnosticCallback({});
		workspace.SetSeekDiagnosticCallback({});
		workspace.Playback().SetDiagnosticCallback({});
		workspace.Video().SetSessionDeliveryObserver({});
		workspace.Video().SetSurfaceDeliveryObserver({});
	}
	EntryVideo02Trace(EntryVideo02Trace const&) = delete;
	EntryVideo02Trace& operator=(EntryVideo02Trace const&) = delete;
	[[nodiscard]] bool Enabled() const { return enabled; }

	[[nodiscard]] json::Object Observe() const {
		json::Object result;
		result["enabled"] = enabled;
		result["overflow"] = overflow;
		result["capacity"] = static_cast<json::Integer>(capacity);
		json::Array values;
		json::Integer sequence = 0;
		for (auto const& event : events) {
			json::Object value;
			value["sequence"] = ++sequence;
			std::visit([&](auto const& item) {
				using T = std::decay_t<decltype(item)>;
				value["timestamp_us"] = Video02Time(item.timestamp);
				if constexpr (std::is_same_v<T, AudioWaveformSeekEvent>) {
					constexpr std::array kinds{"Press", "HeldMove", "Release", "Cancel"};
					constexpr std::array causes{"None", "External", "NewPress", "Escape", "FocusLost", "WindowFocusLost",
												"CaptureLost", "CancelMode", "ButtonNotHeld", "Wheel", "DurationChanged", "ViewportChanged",
												"RangeRebound", "Disabled", "NativeDestroyed", "Shutdown"};
					value["kind"] = kinds.at(static_cast<std::size_t>(item.kind));
					value["cancel_cause"] = causes.at(static_cast<std::size_t>(item.cancel_cause));
					value["gesture_id"] = static_cast<json::Integer>(item.gesture_id);
					value["target_ms"] = static_cast<json::Integer>(item.target_ms);
					value["moved"] = item.moved;
					value["routes_seek"] = item.routes_seek;
				}
				else if constexpr (std::is_same_v<T, WorkspaceSeekEvent>) {
					value["kind"] = "WorkspaceSeek";
					value["gesture_id"] = static_cast<json::Integer>(item.gesture_id);
					value["target_ms"] = static_cast<json::Integer>(item.target_ms);
					value["mapped_frame"] = item.mapped_frame;
					value["video_generation"] = static_cast<json::Integer>(item.video_generation);
					value["audio_generation"] = static_cast<json::Integer>(item.audio_generation);
				}
				else if constexpr (std::is_same_v<T, PlaybackDiagnosticEvent>) {
					constexpr std::array kinds{"PlaybackBegin", "PlaybackSeek", "PlaybackPhase", "PlaybackFinish", "PlaybackStop", "PlaybackAudioStart"};
					constexpr std::array causes{"None", "External", "UserStop", "UserCommand", "ActiveRestart", "NaturalCompletion",
												"RangeExit", "SourceReplacement", "OwnershipLoss", "Error", "Destruction"};
					value["kind"] = kinds.at(static_cast<std::size_t>(item.kind));
					value["cause"] = causes.at(static_cast<std::size_t>(item.cause));
					value["phase"] = Video02Phase(item.phase);
					value["next_phase"] = Video02Phase(item.next_phase);
					value["audio_clock"] = item.audio_clock;
					value["uses_audio"] = item.uses_audio;
					value["target_frame"] = item.target_frame;
					value["requested_frame"] = item.requested_frame;
					value["start_ms"] = item.start_ms;
					value["audio_end_ms"] = item.audio_end_ms;
					value["end_frame"] = item.end_frame;
					value["range_end_ms"] = item.range_end_ms ? json::UnknownElement(*item.range_end_ms) : json::UnknownElement(json::Null());
					value["requested_range_end_ms"] = item.requested_range_end_ms ? json::UnknownElement(*item.requested_range_end_ms) : json::UnknownElement(json::Null());
					value["expected_audio_id"] = static_cast<json::Integer>(item.expected_audio_id);
					value["video_generation"] = static_cast<json::Integer>(item.video_generation);
					value["audio_generation"] = static_cast<json::Integer>(item.audio_generation);
					value["observed_audio_id"] = static_cast<json::Integer>(item.observed_audio_id);
					value["observed_video_generation"] = static_cast<json::Integer>(item.observed_video_generation);
					value["observed_audio_generation"] = static_cast<json::Integer>(item.observed_audio_generation);
					value["observed_audio_starting"] = item.observed_audio_starting;
					value["observed_audio_playing"] = item.observed_audio_playing;
					value["observed_audio_stopping"] = item.observed_audio_stopping;
					value["observed_audio_completed"] = item.observed_audio_completed;
					value["observed_audio_sampled_at_us"] = item.observed_audio_sampled_at == std::chrono::steady_clock::time_point{}
																? json::UnknownElement(json::Null())
																: json::UnknownElement(Video02Time(item.observed_audio_sampled_at));
					value["observed_audio_current_sample"] = static_cast<json::Integer>(item.observed_audio_current_sample);
					value["observed_audio_range_start_sample"] = static_cast<json::Integer>(item.observed_audio_range_start_sample);
					value["observed_audio_range_end_sample"] = static_cast<json::Integer>(item.observed_audio_range_end_sample);
					value["observed_audio_sample_rate"] = item.observed_audio_sample_rate;
				}
				else if constexpr (std::is_same_v<T, VideoSessionDeliveryEvent>) {
					constexpr std::array kinds{"VideoRequested", "VideoAccepted", "VideoReusedAccepted", "VideoRejectedBeforeUpload", "VideoRejectedAfterUpload"};
					value["kind"] = kinds.at(static_cast<std::size_t>(item.stage));
					value["source_generation"] = static_cast<json::Integer>(item.source_generation);
					value["current_source_generation"] = static_cast<json::Integer>(item.current_source_generation);
					value["frame_revision"] = static_cast<json::Integer>(item.frame_revision);
					value["frame_number"] = item.frame_number;
					value["requested_frame"] = item.requested_frame;
					value["time_ms"] = item.time_ms;
					value["version"] = Video02Version(item.version);
					value["frame_pending"] = item.frame_pending;
					value["playback_request_pending"] = item.playback_request_pending;
				}
				else {
					constexpr std::array kinds{"VideoUploaded", "VideoDrawn", "VideoCleared"};
					value["kind"] = kinds.at(static_cast<std::size_t>(item.stage));
					value["frame_number"] = item.frame_number;
					value["version"] = Video02Version(item.version);
					value["upload_revision"] = static_cast<json::Integer>(item.upload_revision);
					value["drawn_revision"] = static_cast<json::Integer>(item.drawn_revision);
					value["source_reused"] = item.source_reused;
				}
			},
					   event);
			values.emplace_back(std::move(value));
		}
		result["events"] = std::move(values);
		return result;
	}
};

}
