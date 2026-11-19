#pragma once

#include "audio_display_analysis.h"
#include "audio_timing_edit.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class UiTimerHost;

namespace vl::presentation::controls {
class GuiControl;
class GuiWindow;
}
namespace vl::presentation::compositions {
class GuiBoundsComposition;
}

namespace aegisub::gacui {

using WaveformRange = std::pair<std::int64_t, std::int64_t>;

enum class AudioWaveformSeekKind : std::uint8_t { Press,
												  HeldMove,
												  Release,
												  Cancel };
enum class AudioWaveformSeekCancelCause : std::uint8_t { None,
														 External,
														 NewPress,
														 Escape,
														 FocusLost,
														 WindowFocusLost,
														 CaptureLost,
														 CancelMode,
														 ButtonNotHeld,
														 Wheel,
														 DurationChanged,
														 ViewportChanged,
														 RangeRebound,
														 Disabled,
														 NativeDestroyed,
														 Shutdown };

struct AudioWaveformSeekEvent {
	std::chrono::steady_clock::time_point timestamp;
	AudioWaveformSeekKind kind;
	std::uint64_t gesture_id = 0;
	std::int64_t target_ms = 0;
	bool moved = false;
	bool routes_seek = false;
	AudioWaveformSeekCancelCause cancel_cause = AudioWaveformSeekCancelCause::None;
};

struct AudioWaveformContextRange {
	WaveformRange range;
	bool selected = false;
	friend bool operator==(AudioWaveformContextRange const&, AudioWaveformContextRange const&) = default;
};

struct AudioWaveformCallbacks {
	std::function<void(std::int64_t, std::int64_t, int)> on_viewport_changed;
	// Manual preview is visual only; release stages a draft. Automatic timing
	// publishes each update through on_timing_edit within one begin/finish gesture.
	std::function<void(std::int64_t, std::int64_t)> on_range_preview;
	std::function<void(std::int64_t, std::int64_t)> on_range_commit;
	std::function<void()> on_range_cancel;
	// Rendering adapters observe the same state as the existing input control.
	// This does not request content or change timing by itself.
	std::function<void()> on_visual_changed;
	std::function<void(std::int64_t)> on_video_seek;
	std::function<void(AudioTimingEdit const&)> on_timing_edit;
	std::function<void(int)> on_amplitude_zoom;
};

struct AudioWaveformSnapshot {
	std::int64_t duration_ms = 0;
	std::int64_t viewport_start_ms = 0;
	std::int64_t viewport_end_ms = 20000;
	std::optional<WaveformRange> range;
	std::optional<std::int64_t> cursor_ms;
	std::vector<AudioWaveformContextRange> context_ranges;
	std::optional<std::int64_t> video_position_ms;
	std::vector<std::int64_t> keyframes;
	int zoom_level = 0;
	bool playback_cursor = false;
	bool publishing_timing = false;
	bool enabled = true;
	bool dragging = false;
	int width = 0;
	int height = 0;
	std::size_t ready_columns = 0;
	bool current_columns_drawn = false;
	std::uint64_t draw_count = 0;
	std::string overlay_font_face;
	float overlay_font_size = 0;
	float overlay_scale_y = 1;
	std::array<float, 4> cursor_label_bounds{};
	std::array<float, 4> ruler_label_bounds{};
	bool cursor_time_drawn = false;
	bool seconds_enabled = false;
	std::vector<int> seconds_markers;
	std::uint32_t seconds_color = 0;
	float seconds_scale_x = 1;
	float seconds_body_top = 0;
	float seconds_body_bottom = 0;
};

// UI-only view over immutable, already computed columns. The parent owns the
// GacUI control; destroy this adapter before the control and native window.
// It performs no provider access, decoding, cache building or independent present.
class AudioWaveform final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AudioWaveform(vl::presentation::controls::GuiWindow& window,
				  vl::presentation::controls::GuiControl& container,
				  AudioWaveformCallbacks callbacks = {},
				  std::function<void(std::exception_ptr)> report_error = {},
				  bool external_rendering = false, std::shared_ptr<UiTimerHost> timers = {});
	~AudioWaveform();
	AudioWaveform(AudioWaveform const&) = delete;
	AudioWaveform& operator=(AudioWaveform const&) = delete;

	// Column i covers [first + i * step, first + (i + 1) * step). A missing
	// column is visibly unavailable, never rendered as known silence.
	void SetData(std::shared_ptr<std::vector<AudioWaveformSummary> const> columns,
				 double first_column_time_ms, double milliseconds_per_column);
	void SetDuration(std::int64_t duration_ms);
	void SetZoomLevel(int level);
	void SetViewport(std::int64_t start_ms, std::int64_t end_ms);
	void SetRange(std::optional<WaveformRange> range);
	void SetVideoPosition(std::optional<std::int64_t> position);
	void SetKeyframes(std::vector<std::int64_t> positions);
	void SetContextRanges(std::vector<AudioWaveformContextRange> ranges);
	void SetSnapPoints(std::vector<std::int64_t> points);
	void SetCursor(std::optional<std::int64_t> milliseconds, bool playback = false);
	void SetEnabled(bool enabled);
	void CancelInteraction();
	void SetSeekDiagnosticCallback(std::function<void(AudioWaveformSeekEvent const&)> callback);
	[[nodiscard]] std::uint64_t CurrentSeekGestureId() const;
	[[nodiscard]] AudioWaveformSnapshot const& Snapshot() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl() const;
	[[nodiscard]] vl::presentation::compositions::GuiBoundsComposition *GetComposition() const;
};

}
