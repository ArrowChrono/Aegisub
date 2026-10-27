#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

class UiTimer;
class UiTimerHost;

namespace aegisub::gacui {

class VideoWindow;
class AudioWindow;

// Injected clocks must use the steady_clock epoch also used by AudioSession.
using PlaybackClock = std::function<std::chrono::steady_clock::time_point()>;
enum class PlaybackPhase { Stopped,
						   WaitingForVideo,
						   WaitingForAudio,
						   Playing,
						   Finishing,
						   Error };

struct PlaybackSnapshot {
	PlaybackPhase phase = PlaybackPhase::Stopped;
	bool audio_clock = false;
	int target_frame = -1;
	std::string error;
};

enum class PlaybackDiagnosticKind : std::uint8_t { Begin,
												   Seek,
												   Phase,
												   Finish,
												   Stop,
												   AudioStart };
enum class PlaybackDiagnosticCause : std::uint8_t { None,
													External,
													UserStop,
													UserCommand,
													ActiveRestart,
													NaturalCompletion,
													RangeExit,
													SourceReplacement,
													OwnershipLoss,
													Error,
													Destruction };

struct PlaybackDiagnosticEvent {
	std::chrono::steady_clock::time_point timestamp;
	PlaybackDiagnosticKind kind;
	PlaybackDiagnosticCause cause;
	PlaybackPhase phase;
	PlaybackPhase next_phase;
	bool audio_clock = false;
	bool uses_audio = false;
	int target_frame = -1;
	int requested_frame = -1;
	int start_ms = 0;
	int audio_end_ms = 0;
	int end_frame = 0;
	std::optional<int> range_end_ms;
	std::optional<int> requested_range_end_ms;
	std::uint64_t expected_audio_id = 0;
	std::uint64_t video_generation = 0;
	std::uint64_t audio_generation = 0;
	std::uint64_t observed_audio_id = 0;
	std::uint64_t observed_video_generation = 0;
	std::uint64_t observed_audio_generation = 0;
	bool observed_audio_starting = false;
	bool observed_audio_playing = false;
	bool observed_audio_stopping = false;
	bool observed_audio_completed = false;
	std::chrono::steady_clock::time_point observed_audio_sampled_at{};
	std::int64_t observed_audio_current_sample = 0;
	std::int64_t observed_audio_range_start_sample = 0;
	std::int64_t observed_audio_range_end_sample = 0;
	int observed_audio_sample_rate = 0;
};

// UI-thread transport for the host's existing sessions. A timer observes draw
// acknowledgements outside D2D transactions; it never renders synchronously.
class PlaybackController {
	VideoWindow& video;
	AudioWindow& audio;
	PlaybackClock now;
	std::unique_ptr<UiTimer> timer;
	PlaybackSnapshot snapshot;
	std::function<std::optional<std::pair<int, int>>()> line_range;
	std::chrono::steady_clock::time_point phase_started{};
	std::chrono::steady_clock::time_point clock_started{};
	std::uint64_t video_generation = 0;
	std::uint64_t audio_generation = 0;
	std::uint64_t audio_playback = 0;
	bool uses_audio = false;
	int start_ms = 0;
	int audio_end_ms = 0;
	int end_frame = 0;
	std::optional<int> range_end_ms;
	std::function<void(PlaybackDiagnosticEvent const&)> diagnostic;

	void Observe(PlaybackDiagnosticKind kind, PlaybackDiagnosticCause cause, PlaybackPhase next_phase,
				 int requested_frame = -1, std::optional<int> requested_range_end = std::nullopt) const noexcept;
	void SetPhase(PlaybackPhase phase, PlaybackDiagnosticCause cause = PlaybackDiagnosticCause::None);
	void Begin(int frame, std::optional<int> range_end);
	void Finish(int frame);
	void Fail(std::string error);
	void Update();
	[[nodiscard]] bool Active() const;

	public:
	PlaybackController(VideoWindow& video, AudioWindow& audio,
					   PlaybackClock now = {}, std::shared_ptr<UiTimerHost> timers = {});
	~PlaybackController();
	PlaybackController(PlaybackController const&) = delete;
	PlaybackController& operator=(PlaybackController const&) = delete;

	void Play();
	void PlayRange(int first_ms, int last_ms);
	void PlayLine();
	void Stop(PlaybackDiagnosticCause cause = PlaybackDiagnosticCause::External);
	void Seek(int frame);
	// Also a deterministic timer seam: do not call from a draw callback.
	void Tick();
	void SetRangeCallback(std::function<std::optional<std::pair<int, int>>()> callback);
	void RefreshRangeState();
	void SetDiagnosticCallback(std::function<void(PlaybackDiagnosticEvent const&)> callback);
	[[nodiscard]] PlaybackSnapshot const& Snapshot() const { return snapshot; }
};

}
