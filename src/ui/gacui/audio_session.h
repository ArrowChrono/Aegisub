#pragma once

#include "audio_display_analysis.h"
#include "audio_content.h"
#include "media_open_contract.h"
#include "ui_services.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class AudioPlayer;
namespace agi {
class AudioProvider;
}

namespace aegisub::gacui {

struct AudioOpenProgress {
	std::string title;
	std::string message;
	std::optional<double> fraction;
};

struct AudioSessionSnapshot {
	bool loaded = false;
	bool opening = false;
	bool starting = false;
	bool stopping = false;
	bool playing = false;
	bool completed = false;
	std::uint64_t open_revision = 0;
	std::uint64_t source_generation = 0;
	// Nonzero only while the current play command may authorize a clock.
	std::uint64_t playback_id = 0;
	std::chrono::steady_clock::time_point position_sampled_at{};
	agi::fs::path path;
	agi::fs::path opening_path;
	std::string selected_provider;
	std::string storage_kind;
	int sample_rate = 0;
	std::int64_t total_samples = 0;
	std::int64_t decoded_samples = 0;
	std::int64_t current_sample = 0;
	std::int64_t range_start_sample = 0;
	std::int64_t range_end_sample = 0;
	double volume = 1.0;
	media_open::MediaOpenResult last_open{.kind = media_open::MediaKind::Audio};
	AudioOpenProgress progress;
	std::string error;
};

struct AudioWaveformDataSnapshot {
	std::uint64_t request_id = 0;
	std::uint64_t source_generation = 0;
	int first_column = 0;
	int column_count = 0;
	double milliseconds_per_column = 0.0;
	int ready_columns = 0;
	std::int64_t decoded_samples = 0;
	bool pending = false;
	// Only the ready prefix is present. An undecoded column is not silence.
	std::shared_ptr<std::vector<AudioWaveformSummary> const> columns;
	std::string error;
	bool operator==(AudioWaveformDataSnapshot const&) const = default;
};

enum class AudioClipExportStatus { NotStarted,
								   Running,
								   Completed,
								   Failed };

struct AudioClipExportSnapshot {
	std::uint64_t request_id = 0;
	std::uint64_t source_generation = 0;
	agi::fs::path source_path;
	agi::fs::path path;
	int start_ms = 0;
	int end_ms = 0;
	AudioClipExportStatus status = AudioClipExportStatus::NotStarted;
	std::string error;
};

struct AudioSessionCallbacks {
	std::function<void(AudioSessionSnapshot const&)> on_state_changed;
	std::function<void(std::string const&)> on_error;
	std::function<void(agi::SingleChoiceInteractionRequest const&,
					   std::function<void(std::optional<int>)>)>
		on_choice;
	std::function<void(AudioWaveformDataSnapshot const&)> on_waveform_changed;
	std::function<void(AudioContentDataSnapshot const&)> on_content_changed;
	std::function<void(AudioClipExportSnapshot const&)> on_clip_export_changed;
};

using AudioSessionSourceFactory = std::function<std::unique_ptr<agi::AudioProvider>(
	media_open::MediaOpenRequest const&, agi::BackgroundRunner *, agi::NotificationSink&,
	std::shared_ptr<agi::SingleChoiceInteractionSink>)>;
using AudioSessionPlayerFactory = std::function<std::unique_ptr<AudioPlayer>(agi::AudioProvider *)>;

// Public operations and callbacks are UI-thread-only. All provider/player
// ownership and playback operations live on an owned worker. Injected players
// must implement AudioPlayer::PlayWithCancellation, including cancellation
// before their audible start. Injected providers must support concurrent content
// analysis/playback reads like the production factory's locked/cache providers.
// Keep runtime dispatch alive through Shutdown.
class AudioSession {
	struct Impl;
	std::shared_ptr<Impl> impl;

	public:
	explicit AudioSession(AudioSessionCallbacks callbacks = {},
						  AudioSessionSourceFactory source_factory = {}, AudioSessionPlayerFactory player_factory = {});
	~AudioSession();
	AudioSession(AudioSession const&) = delete;
	AudioSession& operator=(AudioSession const&) = delete;

	void Open(agi::fs::path path, std::string preferred_provider = {});
	void CancelOpen();
	std::uint64_t SaveClip(agi::fs::path path, std::int64_t start_ms, std::int64_t end_ms);
	[[nodiscard]] AudioClipExportSnapshot const& ClipExportSnapshot() const;
	// Millisecond half-open range; like AudioController, sample start and
	// duration are rounded up separately. A range beyond the decoded cache
	// frontier is rejected rather than played as uncached silence.
	// Returns the command identity published synchronously before callbacks.
	std::uint64_t PlayRange(std::int64_t start_ms, std::int64_t end_ms);
	// Update only the identified audition, without restarting its output clock.
	// Stale/stopped commands return false; an undecoded extension is rejected.
	bool UpdatePlaybackEnd(std::uint64_t playback_id, std::int64_t end_ms);
	void Stop();
	// wx Audio Box uses cubic gain: slider 50 is unity and 100 is eight.
	void SetVolume(double volume);
	// Global column coordinates match the shared waveform cache. Requests use
	// 1..8192 columns and one sample..1000 ms per column; invalid inputs throw.
	// Open/Close discard old data. Play/Stop/CancelWaveform cancel work but retain
	// its ready prefix; a caller can request the desired viewport again.
	std::uint64_t RequestWaveform(int first_column, int column_count, double milliseconds_per_column);
	void CancelWaveform();
	[[nodiscard]] AudioWaveformDataSnapshot const& WaveformSnapshot() const;
	// Existing CPU ContentWorker output for the Skia presenter. The session
	// supplies viewport.generation; the caller supplies immutable analysis and
	// band-plan inputs. Provider reads never run on the UI thread. A replacement
	// request supersedes old publications without discarding reusable caches.
	// Play/Stop leave this independent content request running. Open/Close clear
	// it; a failed/cancelled open allows a new request against the retained source.
	std::uint64_t RequestContent(AudioContentRequest request);
	// Revoke publications immediately, retain ready tiles, and asynchronously
	// join the content worker. A native provider read may delay that join.
	void CancelContent();
	[[nodiscard]] AudioContentDataSnapshot const& ContentSnapshot() const;
	void Close();
	// Terminal, idempotent join. Native driver/decoder calls which cannot be
	// interrupted may delay shutdown, but never wait on a UI callback.
	void Shutdown();
	[[nodiscard]] AudioSessionSnapshot const& Snapshot() const;
};

}
