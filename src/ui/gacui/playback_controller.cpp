#include "playback_controller.h"
#include "translation_service.h"

#include "audio_window.h"
#include "video_window.h"
#include "threaded_ui_timer.h"
#include "ui_timer.h"
#include "video_playback_policy.h"

#include <libaegisub/exception.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto gate_timeout = std::chrono::seconds(10);

int ClampMilliseconds(std::int64_t milliseconds) {
	return static_cast<int>(std::clamp<std::int64_t>(milliseconds, 0, std::numeric_limits<int>::max()));
}

}

PlaybackController::PlaybackController(VideoWindow& video, AudioWindow& audio,
									   PlaybackClock now, std::shared_ptr<UiTimerHost> timers)
	: video(video), audio(audio), now(now ? std::move(now) : PlaybackClock([] { return Clock::now(); })) {
	if (!timers)
		timers = GetUiTimerHost();
	if (!timers)
		timers = CreateThreadedUiTimerHost();
	timer = timers->CreateTimer([this] { Tick(); });
}

PlaybackController::~PlaybackController() { Stop(PlaybackDiagnosticCause::Destruction); }

void PlaybackController::SetDiagnosticCallback(std::function<void(PlaybackDiagnosticEvent const&)> callback) {
	diagnostic = std::move(callback);
}

void PlaybackController::Observe(PlaybackDiagnosticKind kind, PlaybackDiagnosticCause cause, PlaybackPhase next_phase,
								 int requested_frame, std::optional<int> requested_range_end) const noexcept {
	if (!diagnostic)
		return;
	auto const& v = video.Snapshot();
	auto const& a = audio.Snapshot();
	diagnostic({.timestamp = Clock::now(), .kind = kind, .cause = cause, .phase = snapshot.phase, .next_phase = next_phase, .audio_clock = snapshot.audio_clock, .uses_audio = uses_audio, .target_frame = snapshot.target_frame, .requested_frame = requested_frame, .start_ms = start_ms, .audio_end_ms = audio_end_ms, .end_frame = end_frame, .range_end_ms = range_end_ms, .requested_range_end_ms = requested_range_end, .expected_audio_id = audio_playback, .video_generation = video_generation, .audio_generation = audio_generation, .observed_audio_id = a.playback_id, .observed_video_generation = v.source_generation, .observed_audio_generation = a.source_generation, .observed_audio_starting = a.starting, .observed_audio_playing = a.playing, .observed_audio_stopping = a.stopping, .observed_audio_completed = a.completed, .observed_audio_sampled_at = a.position_sampled_at, .observed_audio_current_sample = a.current_sample, .observed_audio_range_start_sample = a.range_start_sample, .observed_audio_range_end_sample = a.range_end_sample, .observed_audio_sample_rate = a.sample_rate});
}

void PlaybackController::SetPhase(PlaybackPhase phase, PlaybackDiagnosticCause cause) {
	if (snapshot.phase != phase)
		Observe(PlaybackDiagnosticKind::Phase, cause, phase);
	snapshot.phase = phase;
}

bool PlaybackController::Active() const {
	return snapshot.phase != PlaybackPhase::Stopped && snapshot.phase != PlaybackPhase::Error;
}

void PlaybackController::RefreshRangeState() {
	std::string text;
	switch (snapshot.phase) {
		case PlaybackPhase::Stopped: text = _("Stopped"); break;
		case PlaybackPhase::WaitingForVideo: text = _("Waiting for first video draw..."); break;
		case PlaybackPhase::WaitingForAudio: text = _("Starting audio..."); break;
		case PlaybackPhase::Playing: text = snapshot.audio_clock ? _("Playing | audio clock") : _("Playing | video clock"); break;
		case PlaybackPhase::Finishing: text = _("Drawing final frame..."); break;
		case PlaybackPhase::Error: text = snapshot.error; break;
	}
	auto range = line_range ? line_range() : std::nullopt;
	video.SetPlaybackStatus(text, Active(), range && range->first >= 0 && range->second > range->first);
}

void PlaybackController::SetRangeCallback(std::function<std::optional<std::pair<int, int>>()> callback) {
	line_range = std::move(callback);
	RefreshRangeState();
}

void PlaybackController::Stop(PlaybackDiagnosticCause cause) {
	Observe(PlaybackDiagnosticKind::Stop, cause, PlaybackPhase::Stopped);
	timer->Stop();
	SetPhase(PlaybackPhase::Stopped, cause);
	snapshot = {};
	video.CancelPlaybackFrames();
	auto const& state = audio.Snapshot();
	if (audio_playback || state.starting || state.playing)
		audio.StopForVideo();
	audio_playback = 0;
	uses_audio = false;
	RefreshRangeState();
}

void PlaybackController::Fail(std::string error) {
	Stop(PlaybackDiagnosticCause::Error);
	SetPhase(PlaybackPhase::Error, PlaybackDiagnosticCause::Error);
	snapshot.error = std::move(error);
	RefreshRangeState();
}

void PlaybackController::Begin(int frame, std::optional<int> range_end) {
	auto const cause = Active() ? PlaybackDiagnosticCause::ActiveRestart : PlaybackDiagnosticCause::None;
	Observe(PlaybackDiagnosticKind::Begin, cause, PlaybackPhase::WaitingForVideo, frame, range_end);
	Stop(cause);
	auto const& v = video.Snapshot();
	auto const& a = audio.Snapshot();
	if (!v.loaded || v.opening || a.opening) {
		Fail(_("Finish opening media before playback"));
		return;
	}
	frame = std::clamp(frame, 0, v.frame_count - 1);
	start_ms = v.summary.timecodes.TimeAtFrame(frame);
	range_end_ms = range_end;
	end_frame = std::clamp(video_playback_policy::CalculatePlaybackEndFrame(v.summary.timecodes, v.frame_count, range_end), 1, v.frame_count);
	audio_end_ms = std::min(range_end.value_or(v.summary.timecodes.TimeAtFrame(v.frame_count)), v.summary.timecodes.TimeAtFrame(v.frame_count));
	if (frame >= end_frame || start_ms >= audio_end_ms) {
		Fail(_("The playback range is outside the video source"));
		return;
	}
	video_generation = v.source_generation;
	audio_generation = a.source_generation;
	uses_audio = a.loaded;
	SetPhase(PlaybackPhase::WaitingForVideo, cause);
	snapshot.target_frame = frame;
	phase_started = now();
	// Reuse an accepted frame only if the session's content version is current.
	// The independent draw gate below must still acknowledge that exact upload.
	video.RequestPlaybackFrame(frame);
	timer->StartRepeating(15);
	RefreshRangeState();
}

void PlaybackController::Play() {
	auto const& state = video.Snapshot();
	Begin(std::max(0, state.requested_frame), std::nullopt);
}

void PlaybackController::PlayRange(int first_ms, int last_ms) {
	if (first_ms < 0 || last_ms <= first_ms) {
		Fail(_("Playback requires a positive, ordered range"));
		return;
	}
	auto const& state = video.Snapshot();
	if (!state.loaded) {
		Fail(_("Open a video before playback"));
		return;
	}
	int frame = state.summary.timecodes.FrameAtTime(first_ms, agi::vfr::START);
	if (frame >= state.frame_count) {
		Fail(_("The playback range is outside the video source"));
		return;
	}
	Begin(frame, last_ms);
}

void PlaybackController::PlayLine() {
	if (auto range = line_range ? line_range() : std::nullopt)
		PlayRange(range->first, range->second);
}

void PlaybackController::Seek(int frame) {
	Observe(PlaybackDiagnosticKind::Seek, PlaybackDiagnosticCause::None, snapshot.phase, frame);
	if (Active()) {
		if (frame < end_frame) {
			Begin(frame, range_end_ms);
			return;
		}
		Stop(PlaybackDiagnosticCause::RangeExit);
	}
	video.SeekForPlayback(frame);
}

void PlaybackController::Finish(int frame) {
	Observe(PlaybackDiagnosticKind::Finish, PlaybackDiagnosticCause::NaturalCompletion, PlaybackPhase::Finishing, frame);
	SetPhase(PlaybackPhase::Finishing, PlaybackDiagnosticCause::NaturalCompletion);
	snapshot.target_frame = frame;
	phase_started = now();
	if (audio_playback)
		audio.StopForVideo();
	audio_playback = 0;
	video.RequestPlaybackFrame(frame);
}

void PlaybackController::Update() {
	if (!Active())
		return;
	auto const& v = video.Snapshot();
	auto const& a = audio.Snapshot();
	if (!v.loaded || v.opening || v.source_generation != video_generation || a.opening || a.source_generation != audio_generation) {
		Stop(PlaybackDiagnosticCause::SourceReplacement);
		return;
	}
	if (!v.last_frame_error.empty()) {
		Fail(v.last_frame_error);
		return;
	}
	if (video.HasPresentationFailed()) {
		Fail(_("Video presentation failed; playback stopped"));
		return;
	}
	auto time = now();
	if (snapshot.phase == PlaybackPhase::WaitingForVideo || snapshot.phase == PlaybackPhase::Finishing) {
		if (v.displayed_frame != snapshot.target_frame || !video.IsCurrentFrameDrawn()) {
			if (time - phase_started >= gate_timeout)
				Fail(_("Timed out waiting for a video draw; playback stopped"));
			return;
		}
		if (snapshot.phase == PlaybackPhase::Finishing) {
			Stop(PlaybackDiagnosticCause::NaturalCompletion);
			return;
		}
		if (uses_audio) {
			SetPhase(PlaybackPhase::WaitingForAudio);
			phase_started = time;
			// No controller callback is run synchronously from this operation.
			// The returned command ID is checked against the next worker update.
			audio_playback = audio.PlayRangeForVideo(start_ms, audio_end_ms);
			Observe(PlaybackDiagnosticKind::AudioStart, PlaybackDiagnosticCause::None, snapshot.phase);
			return;
		}
		clock_started = time;
		SetPhase(PlaybackPhase::Playing);
	}

	std::int64_t authority_ms = start_ms;
	int clock_end_frame = end_frame;
	if (uses_audio) {
		if (!a.error.empty()) {
			Fail(a.error);
			return;
		}
		if (a.playback_id != audio_playback) {
			Stop(PlaybackDiagnosticCause::OwnershipLoss);
			return;
		}
		auto audio_end = (a.range_end_sample * 1000 + a.sample_rate - 1) / a.sample_rate;
		clock_end_frame = std::clamp(video_playback_policy::CalculatePlaybackEndFrame(v.summary.timecodes, v.frame_count, ClampMilliseconds(audio_end)), 1, end_frame);
		if (a.completed) {
			// A shorter audio source is authoritative too: finish at its boundary,
			// not at the distant end of the video or selected subtitle line.
			Finish(clock_end_frame - 1);
			return;
		}
		if (a.starting || a.stopping || !a.playing || a.position_sampled_at == Clock::time_point{}) {
			if (time - phase_started >= gate_timeout)
				Fail(_("Timed out starting audio; playback stopped"));
			return;
		}
		snapshot.audio_clock = true;
		SetPhase(PlaybackPhase::Playing);
		// Use the worker's sample time, not callback delivery time. A delayed UI
		// notification must not restart an already advancing clock at an old sample.
		auto elapsed = std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(time - a.position_sampled_at).count());
		authority_ms = std::min(a.range_end_sample * 1000 / a.sample_rate, a.current_sample * 1000 / a.sample_rate + elapsed);
	}
	else {
		authority_ms += std::chrono::duration_cast<std::chrono::milliseconds>(time - clock_started).count();
	}
	auto target = video_playback_policy::AdvancePlaybackFrame(v.summary.timecodes, ClampMilliseconds(authority_ms), clock_end_frame);
	if (target.reached_end && !uses_audio) {
		Finish(std::max(0, target.frame));
		return;
	}
	snapshot.target_frame = std::max(0, target.frame);
	video.RequestPlaybackFrame(snapshot.target_frame);
}

void PlaybackController::Tick() {
	try {
		Update();
	}
	catch (agi::Exception const& error) {
		Fail(error.GetMessage());
	}
	catch (std::exception const& error) {
		Fail(error.what());
	}
	RefreshRangeState();
}

}
