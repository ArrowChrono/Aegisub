#include "audio_waveform.h"
#include "audio_seconds_markers.h"
#include "audio_waveform_colors.h"

#include "ui_dispatch.h"
#include "options.h"
#include "audio_marker_drag_dead_zone.h"
#include "threaded_ui_timer.h"
#include "ui_timer.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <GacUI.Windows.h>
#include <CommCtrl.h>

#include <libaegisub/scope_exit.h>
#include <libaegisub/ass/time.h>
#include <libaegisub/signal.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using Microsoft::WRL::ComPtr;
constexpr float ruler_height = 22.0f;

void Check(HRESULT result) {
	if (FAILED(result)) {
		throw std::runtime_error("Direct2D waveform resource creation failed");
	}
}

}

class AudioWaveform::Impl {
	enum class Drag : std::uint8_t { None,
									 Start,
									 End,
									 NewRange,
									 Translate,
									 Timeline,
									 Seek };
	enum class CancelFocus : std::uint8_t { Preserve,
											Changing,
											Release };
	struct PaintSettings {
		AudioRgb start{};
		AudioRgb end{};
		AudioRgb inactive{};
		AudioRgb cursor{};
		AudioRgb seconds{};
		float gain = 1.f;
		float marker_width = 2.f;
		bool draw_seconds = false;
		bool draw_video_position = false;
		bool draw_cursor_time = false;
	};
	PaintSettings paint;
	std::optional<AudioWaveformColors> waveform_colors;
	GuiCustomControl *control;
	GuiBoundsComposition *composition;
	vl::Ptr<elements::GuiDirect2DElement> element;
	AudioWaveformCallbacks callbacks;
	std::function<void(AudioWaveformSeekEvent const&)> seek_diagnostic;
	std::uint64_t seek_gesture_serial = 0;
	std::uint64_t seek_gesture_id = 0;
	std::function<void(std::exception_ptr)> report_error;
	std::vector<std::function<void()>> disconnect;
	std::vector<agi::signal::Connection> option_connections;
	AudioWaveformSnapshot snapshot;
	std::shared_ptr<std::vector<AudioWaveformSummary> const> columns;
	double first_ms = 0.0;
	double column_ms = 1.0;
	Drag drag = Drag::None;
	std::optional<WaveformRange> original_range;
	std::int64_t anchor_ms = 0;
	vl::vint anchor_x = 0;
	std::int64_t anchor_viewport = 0;
	NativeMouseButton drag_button = NativeMouseButton::Left;
	vl::vint wheel_zoom_accumulator = 0;
	vl::vint wheel_amplitude_accumulator = 0;
	bool pointer_moved = false;
	std::vector<std::int64_t> snap_points;
	AudioTimingEdit timing_edit;
	AudioMarkerDragDeadZone marker_drag;
	bool auto_commit_gesture = false;
	std::vector<AudioWaveformContextRange> original_context;
	std::unique_ptr<UiTimer> edge_timer;
	vl::vint pointer_x = 0;
	bool pointer_shift = false;
	ComPtr<ID2D1SolidColorBrush> brush;
	ComPtr<IDWriteTextFormat> text_format;
	ComPtr<ID2D1StrokeStyle> seconds_style;
	std::string text_face;
	float text_size = 0;
	ID2D1RenderTarget *brush_target = nullptr;
	HWND native_handle = nullptr;
	bool releasing_mouse = false;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	std::uint64_t capture_loss_serial = 0;
	bool capture_loss_pending = false;

	void ClearPendingCaptureLoss() {
		capture_loss_pending = false;
		++capture_loss_serial;
	}

	void DeferCaptureLoss() {
		if (!snapshot.dragging || capture_loss_pending)
			return;
		capture_loss_pending = true;
		auto serial = ++capture_loss_serial;
		agi::ui::MainAsyncIfAlive(lifetime, [this, serial] {
			if (capture_loss_pending && capture_loss_serial == serial)
				CancelSafely(this, AudioWaveformSeekCancelCause::CaptureLost);
		});
	}

	static void CancelSafely(Impl *self, AudioWaveformSeekCancelCause cause, CancelFocus focus = CancelFocus::Preserve) noexcept {
		try {
			auto error = self->report_error;
			try {
				self->CancelInteraction(focus, cause);
			}
			catch (...) {
				if (error) {
					error(std::current_exception());
				}
			}
		}
		catch (...) {
		}
	}

	static LRESULT CALLBACK CaptureProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
										UINT_PTR id, DWORD_PTR data) noexcept {
		auto *self = reinterpret_cast<Impl *>(data);
		if (message == WM_NCDESTROY) {
			RemoveWindowSubclass(hwnd, CaptureProc, id);
			self->native_handle = nullptr;
			CancelSafely(self, AudioWaveformSeekCancelCause::NativeDestroyed, CancelFocus::Release);
			return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		// Retire a prior dispatch's loss before routing the next real input:
		// a later up cannot commit it, or a move be sent to its old capture.
		if (self->capture_loss_pending &&
			((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
			 (message >= WM_KEYFIRST && message <= WM_KEYLAST))) {
			CancelSafely(self, AudioWaveformSeekCancelCause::CaptureLost);
			DWORD_PTR current = 0;
			if (!GetWindowSubclass(hwnd, CaptureProc, id, &current) || current != data)
				return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		// GacUI releases native capture before delivering the routed mouseUp.
		// That nested notification is completion, not unexpected capture loss.
		if ((message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP)) {
			self->releasing_mouse = true;
		}
		if (message == WM_CANCELMODE) {
			CancelSafely(self, AudioWaveformSeekCancelCause::CancelMode);
		}
		else if (message == WM_CAPTURECHANGED && !self->releasing_mouse && reinterpret_cast<HWND>(lparam) != hwnd) {
			if (lparam) {
				CancelSafely(self, AudioWaveformSeekCancelCause::CaptureLost);
			}
			else {
				// Official GacUI native IO routes MouseUp without WM_LBUTTONUP.
				// Let that same dispatch finish before interpreting a null capture
				// owner as loss. MouseUp revokes this task; real loss still cancels.
				try {
					self->DeferCaptureLoss();
				}
				catch (...) {
					CancelSafely(self, AudioWaveformSeekCancelCause::CaptureLost);
				}
			}
		}
		auto result = DefSubclassProc(hwnd, message, wparam, lparam);
		DWORD_PTR current = 0;
		// Routed callbacks can destroy the adapter. Do not touch it after the
		// framework returns unless this exact subclass is still installed.
		if ((message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP) && GetWindowSubclass(hwnd, CaptureProc, id, &current) && current == data) {
			self->releasing_mouse = false;
		}
		return result;
	}

	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	void InvalidatePaint() {
		if (auto *host = composition->GetRelatedGraphicsHost())
			host->RequestRender();
	}

	void RequestRender() {
		if (callbacks.on_visual_changed)
			callbacks.on_visual_changed();
		InvalidatePaint();
	}

	void PublishViewport() {
		RequestRender();
		if (callbacks.on_viewport_changed && snapshot.width > 0) {
			callbacks.on_viewport_changed(snapshot.viewport_start_ms, snapshot.viewport_end_ms, snapshot.width);
		}
	}

	[[nodiscard]] std::int64_t TimeAt(vl::vint x) const {
		auto fraction = static_cast<long double>(x) / std::max(1, snapshot.width);
		auto time = static_cast<long double>(snapshot.viewport_start_ms) + fraction * static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto rounded = std::max(0.0L, std::round(time));
		return rounded >= static_cast<long double>(snapshot.duration_ms) ? snapshot.duration_ms : static_cast<std::int64_t>(rounded);
	}

	[[nodiscard]] float XAt(long double time) const {
		return static_cast<float>((time - static_cast<long double>(snapshot.viewport_start_ms)) * snapshot.width /
								  static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms));
	}

	[[nodiscard]] AudioTimingEdit CurrentEdit(bool finish) const {
		auto edit = timing_edit;
		if (drag == Drag::NewRange && pointer_moved)
			edit.kind = AudioTimingEditKind::Range;
		if (snapshot.range) {
			edit.start = snapshot.range->first;
			edit.end = snapshot.range->second;
		}
		edit.finish = finish;
		return edit;
	}
	void PublishTiming(bool finish) {
		if (!snapshot.range || !callbacks.on_timing_edit)
			return;
		snapshot.publishing_timing = true;
		auto reset = agi::make_scope_exit([&] { snapshot.publishing_timing = false; });
		callbacks.on_timing_edit(CurrentEdit(finish));
		timing_edit.begin = false;
	}
	[[nodiscard]] std::int64_t SnapOffset(std::int64_t time, bool translating) const {
		auto const edit = CurrentEdit(false);
		auto candidates = snap_points; // External markers, including coincident keyframes.
		std::vector<std::int64_t> moving;
		auto add = [&](WaveformRange range, bool active, bool selected) {
			auto grabbed = [&](bool start) {
				if (edit.coincident)
					return (start ? range.first : range.second) ==
						   (edit.kind == AudioTimingEditKind::End ? edit.original_end : edit.original_start);
				if (!active && !(edit.selected && selected))
					return false;
				return edit.kind == AudioTimingEditKind::Translate || edit.kind == AudioTimingEditKind::Range ||
					   (edit.kind == AudioTimingEditKind::Start) == start;
			};
			(grabbed(true) ? moving : candidates).push_back(range.first);
			(grabbed(false) ? moving : candidates).push_back(range.second);
		};
		if (original_range)
			add(*original_range, true, true);
		for (auto const& range : original_context)
			add(range.range, false, range.selected);
		if (snapshot.video_position_ms && OPT_GET("Audio/Display/Draw/Video Position")->GetBool())
			candidates.push_back(*snapshot.video_position_ms);
		if (candidates.empty())
			return 0;
		std::ranges::sort(candidates);
		auto sensitivity = static_cast<std::int64_t>(std::llround(OPT_GET("Audio/Snap/Distance")->GetInt() *
																  static_cast<double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms) / std::max(1, snapshot.width)));
		auto distance = sensitivity + 1;
		std::int64_t offset = 0;
		auto inspect = [&](std::int64_t position) {
			auto next = std::ranges::lower_bound(candidates, position);
			auto target = next == candidates.end() ? candidates.back() : *next;
			if (next != candidates.begin() && position - *std::prev(next) <= std::abs(target - position))
				target = *std::prev(next);
			if (std::abs(target - position) < distance) {
				distance = std::abs(target - position);
				offset = target - position;
			}
		};
		if (translating) {
			for (auto endpoint : moving)
				inspect(endpoint + time - anchor_ms);
		}
		else
			inspect(time);
		return distance <= sensitivity ? offset : 0;
	}

	[[nodiscard]] bool ShouldEdgeScroll() const {
		return snapshot.dragging && snapshot.enabled && pointer_moved && drag != Drag::Timeline && drag != Drag::Seek &&
			   (pointer_x < 0 || pointer_x >= snapshot.width) && OPT_GET("Audio/Auto/Scroll")->GetBool();
	}
	void UpdateEdgeTimer() {
		if (ShouldEdgeScroll()) {
			if (!edge_timer->IsRunning())
				edge_timer->StartRepeating(50);
		}
		else
			edge_timer->Stop();
	}
	void ScrollEdge() {
		if (!ShouldEdgeScroll()) {
			edge_timer->Stop();
			return;
		}
		auto span = snapshot.viewport_end_ms - snapshot.viewport_start_ms;
		auto amount = std::max<std::int64_t>(1, span / 20) * (pointer_x < 0 ? -1 : 1);
		auto first = std::clamp(snapshot.viewport_start_ms + amount, std::int64_t{0}, std::max<std::int64_t>(0, snapshot.duration_ms - span));
		if (first == snapshot.viewport_start_ms) {
			edge_timer->Stop();
			return;
		}
		SetViewport(first, first + span, false, true);
		Preview(pointer_x, pointer_shift);
	}

	void Preview(vl::vint x, bool shift = false) {
		if (drag == Drag::Seek) {
			if (callbacks.on_video_seek)
				callbacks.on_video_seek(TimeAt(x));
			return;
		}
		if (drag == Drag::Timeline) {
			auto span = snapshot.viewport_end_ms - snapshot.viewport_start_ms;
			auto start = anchor_viewport + static_cast<std::int64_t>(std::llround(
											   static_cast<double>(anchor_x - x) * span / std::max(1, snapshot.width)));
			SetViewport(std::max<std::int64_t>(0, start), std::max<std::int64_t>(0, start) + span, false, true);
			return;
		}
		auto time = TimeAt(x);
		if (OPT_GET("Audio/Snap/Enable")->GetBool() != shift)
			time += SnapOffset(time, drag == Drag::Translate);
		timing_edit.target_ms = time;
		if (drag == Drag::Translate) {
			auto delta = time - anchor_ms;
			auto first = original_range->first, last = original_range->second;
			for (auto const& context : original_context)
				if (context.selected) {
					first = std::min(first, context.range.first);
					last = std::max(last, context.range.second);
				}
			delta = std::clamp(delta, -first, std::max<std::int64_t>(0, snapshot.duration_ms - last));
			snapshot.range = WaveformRange{original_range->first + delta, original_range->second + delta};
		}
		else if (drag == Drag::Start || drag == Drag::End) {
			// wx swaps the endpoint roles when a boundary crosses the other one.
			auto other = drag == Drag::Start ? snapshot.range->second : snapshot.range->first;
			snapshot.range = std::minmax(time, other);
			drag = time <= other ? Drag::Start : Drag::End;
		}
		else if (drag == Drag::NewRange) {
			if (pointer_moved)
				snapshot.range = std::minmax(anchor_ms, time);
			else {
				anchor_ms = time;
				snapshot.range = original_range ? WaveformRange{std::min(time, original_range->second), std::max(time, original_range->second)} : WaveformRange{time, time};
			}
		}
		RequestRender();
		if (callbacks.on_range_preview && snapshot.range)
			callbacks.on_range_preview(snapshot.range->first, snapshot.range->second);
		if (auto_commit_gesture)
			PublishTiming(false);
	}

	void ObserveSeek(AudioWaveformSeekKind kind, vl::vint x, bool routes_seek,
					 AudioWaveformSeekCancelCause cause = AudioWaveformSeekCancelCause::None) const noexcept {
		if (seek_diagnostic && drag == Drag::Seek) {
			seek_diagnostic({.timestamp = std::chrono::steady_clock::now(), .kind = kind, .gesture_id = seek_gesture_id, .target_ms = TimeAt(x), .moved = pointer_moved, .routes_seek = routes_seek, .cancel_cause = cause});
		}
	}

	void MouseDown(GuiMouseEventArgs& args) {
		if ((args.button != NativeMouseButton::Left && args.button != NativeMouseButton::Right && args.button != NativeMouseButton::Middle) ||
			!snapshot.enabled || snapshot.duration_ms <= 0 || snapshot.width <= 0)
			return;
		CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::NewPress);
		if (auto *host = composition->GetRelatedGraphicsHost())
			host->SetFocus(composition);
		original_range = snapshot.range;
		original_context = snapshot.context_ranges;
		auto_commit_gesture = OPT_GET("Audio/Auto/Commit")->GetBool();
		anchor_ms = TimeAt(args.x);
		anchor_x = args.x;
		pointer_x = args.x;
		pointer_shift = args.shift;
		marker_drag.Reset(static_cast<int>(args.x), static_cast<int>(OPT_GET("Audio/Drag Dead Zone")->GetInt()));
		anchor_viewport = snapshot.viewport_start_ms;
		drag_button = args.button;
		pointer_moved = false;
		timing_edit = {};
		timing_edit.begin = true;
		timing_edit.original_start = snapshot.range ? snapshot.range->first : anchor_ms;
		timing_edit.original_end = snapshot.range ? snapshot.range->second : anchor_ms;
		if (args.button == NativeMouseButton::Middle) {
			if (!callbacks.on_video_seek)
				return;
			drag = Drag::Seek;
			seek_gesture_id = ++seek_gesture_serial;
		}
		else if (args.y < ruler_height) {
			if (args.button != NativeMouseButton::Left)
				return;
			drag = Drag::Timeline;
		}
		else if (args.button == NativeMouseButton::Right) {
			if (!snapshot.range)
				snapshot.range = WaveformRange{anchor_ms, anchor_ms};
			drag = Drag::End;
			timing_edit.kind = AudioTimingEditKind::End;
			timing_edit.selected = true;
		}
		else if (args.alt && snapshot.range) {
			drag = Drag::Translate;
			timing_edit.kind = AudioTimingEditKind::Translate;
			timing_edit.selected = true;
		}
		else if (snapshot.range) {
			auto start_distance = std::abs(XAt(static_cast<long double>(snapshot.range->first)) - static_cast<float>(args.x));
			auto end_distance = std::abs(XAt(static_cast<long double>(snapshot.range->second)) - static_cast<float>(args.x));
			auto sensitivity = static_cast<float>(OPT_GET("Audio/Start Drag Sensitivity")->GetInt());
			if (std::min(start_distance, end_distance) <= sensitivity) {
				drag = start_distance <= end_distance ? Drag::Start : Drag::End;
				timing_edit.kind = drag == Drag::Start ? AudioTimingEditKind::Start : AudioTimingEditKind::End;
				timing_edit.coincident = args.ctrl;
				timing_edit.target_ms = drag == Drag::Start ? snapshot.range->first : snapshot.range->second;
			}
			else {
				timing_edit.kind = AudioTimingEditKind::Start;
				timing_edit.selected = true;
				// A click sets start without destroying end. Only an actual drag
				// begins a fresh range when wx's Drag Timing preference is enabled.
				snapshot.range = std::minmax(anchor_ms, snapshot.range->second);
				drag = OPT_GET("Audio/Drag Timing")->GetBool() ? Drag::NewRange : (anchor_ms <= original_range->second ? Drag::Start : Drag::End);
			}
		}
		else {
			snapshot.range = WaveformRange{anchor_ms, anchor_ms};
			drag = Drag::NewRange;
			timing_edit.kind = AudioTimingEditKind::Range;
			timing_edit.selected = true;
		}
		snapshot.dragging = true;
		if (!snapshot.playback_cursor)
			SetCursor({});
		args.handled = true;
		ObserveSeek(AudioWaveformSeekKind::Press, args.x, true);
		// wx does not jump an end marker merely because left-down is nearby.
		if (drag == Drag::Translate) {
			if (auto_commit_gesture)
				PublishTiming(false);
		}
		else if (drag != Drag::End || args.button == NativeMouseButton::Right)
			Preview(args.x, args.shift);
	}

	void MouseUp(GuiMouseEventArgs& args) {
		if (!snapshot.dragging || args.button != drag_button)
			return;
		ClearPendingCaptureLoss();
		edge_timer->Stop();
		args.handled = true;
		bool const timing = drag != Drag::Timeline && drag != Drag::Seek;
		ObserveSeek(AudioWaveformSeekKind::Release, args.x, pointer_moved);
		if (pointer_moved || drag_button == NativeMouseButton::Right)
			Preview(args.x, args.shift);
		if (!snapshot.dragging)
			return;
		auto range = snapshot.range;
		auto edit = CurrentEdit(true);
		snapshot.dragging = false;
		drag = Drag::None;
		seek_gesture_id = 0;
		original_range.reset();
		original_context.clear();
		if (timing && range) {
			if (callbacks.on_timing_edit)
				callbacks.on_timing_edit(edit);
			else if (callbacks.on_range_commit)
				callbacks.on_range_commit(range->first, range->second);
		}
		if (timing && OPT_GET("Audio/Auto/Scroll")->GetBool()) {
			int direction = args.x < snapshot.width / 20 ? -1 : snapshot.width - args.x < snapshot.width / 20 ? 1
																											  : 0;
			if (direction) {
				auto span = snapshot.viewport_end_ms - snapshot.viewport_start_ms;
				auto first = std::max<std::int64_t>(0, snapshot.viewport_start_ms + direction * span / 3);
				SetViewport(first, first + span);
			}
		}
	}

	void Wheel(GuiMouseEventArgs& args, bool horizontal) {
		if (!snapshot.enabled || snapshot.duration_ms <= 0 || args.wheel == 0)
			return;
		CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::Wheel);
		if (args.shift && !horizontal) {
			wheel_zoom_accumulator = 0;
			wheel_amplitude_accumulator += args.wheel;
			auto const ticks = wheel_amplitude_accumulator / 120;
			wheel_amplitude_accumulator %= 120;
			if (ticks != 0 && callbacks.on_amplitude_zoom)
				callbacks.on_amplitude_zoom(3 * static_cast<int>(std::clamp<vl::vint>(ticks, -80, 80)));
			args.handled = true;
			return;
		}
		wheel_amplitude_accumulator = 0;
		auto span = static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto start = static_cast<long double>(snapshot.viewport_start_ms);
		bool const zoom = args.ctrl != OPT_GET("Audio/Wheel Default to Zoom")->GetBool();
		if (!zoom) {
			wheel_zoom_accumulator = 0;
			start += (horizontal ? 1 : -1) * args.wheel * span / std::max(1, snapshot.width);
		}
		else if (!horizontal) {
			wheel_zoom_accumulator += args.wheel;
			auto ticks = wheel_zoom_accumulator / 120;
			wheel_zoom_accumulator %= 120;
			SetZoomLevel(snapshot.zoom_level + static_cast<int>(std::clamp<vl::vint>(ticks, -80, 80)), static_cast<long double>(args.x) / std::max(1, snapshot.width));
			args.handled = true;
			return;
		}
		start = std::clamp(std::round(start), 0.0L, static_cast<long double>(snapshot.duration_ms) - span);
		SetViewport(static_cast<std::int64_t>(start), static_cast<std::int64_t>(start + span));
		args.handled = true;
	}

	void RefreshPalette() {
		try {
			// The legacy renderer always shows the average stroke.
			waveform_colors = ReadAudioWaveformColors(true);
		}
		catch (agi::Exception const&) {
			if (!report_error)
				throw;
			report_error(std::current_exception());
			return;
		}
		InvalidatePaint();
	}

	void RefreshPaintSettings() {
		paint = {
			.start = OpaqueRgb(OPT_GET(start_color_option)->GetColor()),
			.end = OpaqueRgb(OPT_GET(end_color_option)->GetColor()),
			.inactive = OpaqueRgb(OPT_GET(inactive_color_option)->GetColor()),
			.cursor = OpaqueRgb(OPT_GET(cursor_color_option)->GetColor()),
			.seconds = OpaqueRgb(OPT_GET("Colour/Audio Display/Seconds Line")->GetColor()),
			.gain = static_cast<float>(std::pow(std::clamp<std::int64_t>(OPT_GET("Audio/Zoom/Vertical")->GetInt(), 1, 100) / 50.0, 3)),
			.marker_width = static_cast<float>(std::clamp<std::int64_t>(OPT_GET("Audio/Line Boundaries Thickness")->GetInt(), 1, std::numeric_limits<int>::max())),
			.draw_seconds = OPT_GET("Audio/Display/Draw/Seconds")->GetBool(),
			.draw_video_position = OPT_GET("Audio/Display/Draw/Video Position")->GetBool(),
			.draw_cursor_time = OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool(),
		};
		InvalidatePaint();
	}

	void Color(AudioRgb const& rgb) {
		brush->SetColor(D2D1::ColorF(rgb[0] / 255.f, rgb[1] / 255.f, rgb[2] / 255.f));
	}

	void Draw(elements::GuiDirect2DElementEventArgs const& args) {
		if (!waveform_colors || !args.rt || args.bounds.Width() <= 0 || args.bounds.Height() <= 0) {
			return;
		}
		if (brush_target != args.rt) {
			brush.Reset();
			Check(args.rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), brush.GetAddressOf()));
			brush_target = args.rt;
		}
		float dpi_x = 96, dpi_y = 96;
		args.rt->GetDpi(&dpi_x, &dpi_y);
		auto const scale_x = std::max(1.f, dpi_x / 96.f);
		auto const scale_y = std::max(1.f, dpi_y / 96.f);
		auto face = OPT_GET("Audio/Karaoke/Font Face")->GetString();
		if (face.empty())
			face = "Segoe UI";
		// The shared option is in points; both audio consumers cap the final
		// device-pixel em at the presenter's existing safe 4..256 range.
		auto const size = static_cast<float>(std::clamp(OPT_GET("Audio/Karaoke/Font Size")->GetInt() * (96.0 / 72.0) * scale_y, 4.0, 256.0) / scale_y);
		if (!text_format || face != text_face || size != text_size) {
			text_format.Reset();
			auto const wide_face = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(face.data()), static_cast<vl::vint>(face.size())));
			Check(args.factoryDWrite->CreateTextFormat(wide_face.Buffer(), nullptr, DWRITE_FONT_WEIGHT_NORMAL,
													   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", text_format.GetAddressOf()));
			Check(text_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
			text_face = std::move(face);
			text_size = size;
		}
		snapshot.overlay_font_face = text_face;
		snapshot.overlay_font_size = text_format->GetFontSize();
		snapshot.overlay_scale_y = scale_y;
		snapshot.cursor_time_drawn = false;
		snapshot.cursor_label_bounds = {};
		snapshot.ruler_label_bounds = {};
		auto left = static_cast<float>(args.bounds.x1);
		auto right = static_cast<float>(args.bounds.x2);
		auto top = static_cast<float>(args.bounds.y1);
		auto bottom = static_cast<float>(args.bounds.y2);
		auto body_top = std::min(bottom, top + ruler_height);
		auto mid = (body_top + bottom) * 0.5f;
		auto amplitude = std::max(0.0f, (bottom - body_top) * 0.5f - 3.0f);
		args.rt->PushAxisAlignedClip(D2D1::RectF(left, top, right, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
		auto pop = agi::make_scope_exit([&] { args.rt->PopAxisAlignedClip(); });
		auto *host = composition->GetRelatedGraphicsHost();
		auto const& chrome = waveform_colors->chrome[host && host->GetFocusedComposition() == composition];
		Color(chrome.dark);
		args.rt->FillRectangle(D2D1::RectF(left, top, right, body_top), brush.Get());
		// Only available columns receive a palette background. Missing data
		// retains its hatching even inside a selected interval.
		Color({26, 31, 38});
		args.rt->FillRectangle(D2D1::RectF(left, body_top, right, bottom), brush.Get());
		Color({59, 64, 74});
		auto stripes = static_cast<int>(std::ceil((right - left + bottom - body_top) / 12.0f));
		for (int stripe = 0; stripe < stripes; ++stripe) {
			auto x = left - (bottom - body_top) + static_cast<float>(stripe) * 12.0f;
			args.rt->DrawLine(D2D1::Point2F(x, bottom), D2D1::Point2F(x + bottom - body_top, body_top), brush.Get());
		}
		auto const span = static_cast<double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto const width = static_cast<int>(args.bounds.Width());
		bool columns_drawn = false;
		if (columns && bottom > body_top) {
			auto y = [&](float sample) { return mid - std::clamp(sample * paint.gain, -1.0f, 1.0f) * amplitude; };
			// A logical column has one role, chosen at the same center as its signal stroke.
			auto project = [this](std::int64_t time) { return std::ceil(XAt(static_cast<long double>(time)) - 0.5f); };
			ForEachAudioStyleSpan(snapshot, static_cast<float>(width), project, [&](int style, float begin, float end) {
				auto const& colors = waveform_colors->styles[style];
				for (auto x = static_cast<int>(begin); x < static_cast<int>(end); ++x) {
					auto time = static_cast<double>(snapshot.viewport_start_ms) + span * x / width;
					auto next_time = static_cast<double>(snapshot.viewport_start_ms) + span * (x + 1) / width;
					auto index = std::floor((time - first_ms) / column_ms);
					auto end_index = std::ceil((next_time - first_ms) / column_ms);
					if (index < 0.0 || index >= static_cast<double>(columns->size()) ||
						end_index > static_cast<double>(columns->size())) {
						continue;
					}
					auto value = columns->at(static_cast<std::size_t>(index));
					// A resize/zoom can temporarily reuse more detailed columns. Preserve
					// their extrema rather than dropping narrow peaks between sample points.
					for (auto i = static_cast<std::size_t>(index) + 1; i < static_cast<std::size_t>(end_index); ++i) {
						auto const& next = columns->at(i);
						value.peak_min = std::min(value.peak_min, next.peak_min);
						value.peak_max = std::max(value.peak_max, next.peak_max);
						value.avg_min = std::min(value.avg_min, next.avg_min);
						value.avg_max = std::max(value.avg_max, next.avg_max);
					}
					Color(colors.background);
					args.rt->FillRectangle(D2D1::RectF(left + x, body_top, left + x + 1.0f, bottom), brush.Get());
					Color(colors.zero);
					args.rt->DrawLine(D2D1::Point2F(left + x, mid), D2D1::Point2F(left + x + 1.0f, mid), brush.Get());
					Color(colors.peak);
					args.rt->DrawLine(D2D1::Point2F(left + x + 0.5f, y(value.peak_max)),
									  D2D1::Point2F(left + x + 0.5f, y(value.peak_min)), brush.Get());
					Color(colors.average);
					args.rt->DrawLine(D2D1::Point2F(left + x + 0.5f, y(value.avg_max)),
									  D2D1::Point2F(left + x + 0.5f, y(value.avg_min)), brush.Get());
					columns_drawn = true;
				}
			});
		}
		snapshot.seconds_enabled = snapshot.enabled && snapshot.duration_ms > 0 && paint.draw_seconds;
		snapshot.seconds_markers = snapshot.seconds_enabled ? BuildAudioSecondsColumns(snapshot.viewport_start_ms, snapshot.viewport_end_ms, static_cast<int>(std::lround((right - left) * scale_x))) : std::vector<int>{};
		auto const [red, green, blue] = paint.seconds;
		snapshot.seconds_color = 0xFF000000u | (static_cast<std::uint32_t>(red) << 16) | (static_cast<std::uint32_t>(green) << 8) | blue;
		snapshot.seconds_scale_x = scale_x;
		snapshot.seconds_body_top = (body_top - top) * scale_y;
		snapshot.seconds_body_bottom = (bottom - top) * scale_y;
		if (!snapshot.seconds_markers.empty()) {
			// Dots are one device-pixel strokes, independent of timing-boundary
			// thickness. Reuse the body clip and the existing native paint pass.
			if (!seconds_style) {
				float const dots[]{1.f, 1.f};
				Check(args.factoryD2D->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
																					 D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.f, D2D1_DASH_STYLE_CUSTOM),
														 dots, 2, seconds_style.GetAddressOf()));
			}
			Color(paint.seconds);
			auto const old_antialias = args.rt->GetAntialiasMode();
			args.rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
			for (auto const pixel : snapshot.seconds_markers) {
				auto const x = (std::round(left * scale_x) + pixel + 0.5f) / scale_x;
				args.rt->DrawLine(D2D1::Point2F(x, body_top), D2D1::Point2F(x, bottom), brush.Get(), 1.f / scale_x, seconds_style.Get());
			}
			args.rt->SetAntialiasMode(old_antialias);
		}
		// Timing and cursor strokes retain priority at coincident columns.
		Color(paint.inactive);
		for (auto const& context : snapshot.context_ranges) {
			auto const start = left + XAt(static_cast<long double>(context.range.first));
			auto const end = left + XAt(static_cast<long double>(context.range.second));
			args.rt->DrawLine(D2D1::Point2F(start, body_top), D2D1::Point2F(start, bottom), brush.Get(), paint.marker_width);
			args.rt->DrawLine(D2D1::Point2F(end, body_top), D2D1::Point2F(end, bottom), brush.Get(), paint.marker_width);
		}
		if (snapshot.range) {
			auto const start = left + XAt(static_cast<long double>(snapshot.range->first));
			auto const end = left + XAt(static_cast<long double>(snapshot.range->second));
			Color(paint.start);
			args.rt->DrawLine(D2D1::Point2F(start, body_top), D2D1::Point2F(start, bottom), brush.Get(), paint.marker_width);
			Color(paint.end);
			args.rt->DrawLine(D2D1::Point2F(end, body_top), D2D1::Point2F(end, bottom), brush.Get(), paint.marker_width);
		}
		if (snapshot.video_position_ms && paint.draw_video_position) {
			auto x = left + XAt(static_cast<long double>(*snapshot.video_position_ms));
			Color(paint.cursor);
			args.rt->DrawLine(D2D1::Point2F(x, body_top), D2D1::Point2F(x, bottom), brush.Get());
		}

		if (snapshot.cursor_ms) {
			auto x = left + XAt(static_cast<long double>(*snapshot.cursor_ms));
			Color(paint.cursor);
			args.rt->DrawLine(D2D1::Point2F(x, body_top), D2D1::Point2F(x, bottom), brush.Get(), 1.5f);
		}
		auto rough_step = std::max(1.0, span / 6.0);
		auto decade = std::pow(10.0, std::floor(std::log10(rough_step)));
		auto step = decade * (rough_step / decade <= 2.0 ? 2.0 : rough_step / decade <= 5.0 ? 5.0
																							: 10.0);
		Color(chrome.light);
		auto first_tick = std::ceil(static_cast<double>(snapshot.viewport_start_ms) / step) * step;
		// The nice-step rule produces at most seven visible ticks. Count them
		// explicitly instead of relying on floating-point time progress.
		for (int tick = 0; tick < 7; ++tick) {
			auto time = first_tick + tick * step;
			if (time >= static_cast<double>(snapshot.viewport_end_ms)) {
				break;
			}
			auto x = left + XAt(time);
			auto label = std::format(L"{:.3f}s", time / 1000.0);
			args.rt->DrawText(label.data(), static_cast<UINT32>(label.size()), text_format.Get(),
							  D2D1::RectF(x + 3.0f, top + 1.0f, x + 112.0f, body_top), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
			if (tick == 0)
				snapshot.ruler_label_bounds = {x + 3.f - left, 1.f, x + 112.f - left, body_top - top};
			args.rt->DrawLine(D2D1::Point2F(x, body_top - 4.0f), D2D1::Point2F(x, body_top), brush.Get());
		}
		if (snapshot.cursor_ms && !snapshot.playback_cursor && paint.draw_cursor_time) {
			auto const time = agi::Time(static_cast<int>(std::clamp<std::int64_t>(*snapshot.cursor_ms, 0, std::numeric_limits<int>::max()))).GetAssFormatted();
			std::wstring const label(time.begin(), time.end());
			ComPtr<IDWriteTextLayout> layout;
			Check(args.factoryDWrite->CreateTextLayout(label.data(), static_cast<UINT32>(label.size()), text_format.Get(),
													   std::max(1.f, right - left), std::max(1.f, bottom - body_top), layout.GetAddressOf()));
			DWRITE_TEXT_METRICS metrics{};
			Check(layout->GetMetrics(&metrics));
			auto const label_width = std::ceil(metrics.widthIncludingTrailingWhitespace);
			auto const label_height = std::ceil(metrics.height);
			auto const x = std::clamp(left + XAt(static_cast<long double>(*snapshot.cursor_ms)) - label_width * 0.5f,
									  left + 2.f, std::max(left + 2.f, right - label_width - 2.f));
			Color(chrome.dark);
			args.rt->FillRectangle(D2D1::RectF(x, body_top + 2.f, x + label_width, body_top + 2.f + label_height), brush.Get());
			Color(chrome.light);
			args.rt->DrawTextLayout(D2D1::Point2F(x, body_top + 2.f), layout.Get(), brush.Get());
			snapshot.cursor_label_bounds = {x - left, body_top + 2.f - top, x + label_width - left, body_top + 2.f + label_height - top};
			snapshot.cursor_time_drawn = true;
		}
		snapshot.current_columns_drawn = columns_drawn;
		++snapshot.draw_count;
	}

	public:
	Impl(GuiWindow& window, GuiControl& container, AudioWaveformCallbacks callbacks,
		 std::function<void(std::exception_ptr)> report_error, bool external_rendering, std::shared_ptr<UiTimerHost> timers)
		: control(new GuiCustomControl(theme::ThemeName::CustomControl)),
		  composition(control->GetBoundsComposition()), callbacks(std::move(callbacks)), report_error(std::move(report_error)) {
		snapshot.zoom_level = static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Audio/Zoom/Horizontal")->GetInt(), -30, 50));
		if (!timers)
			timers = GetUiTimerHost();
		if (!timers)
			timers = CreateThreadedUiTimerHost();
		edge_timer = timers->CreateTimer([this, weak = agi::ui::WeakLifetime(lifetime)] {
			if (weak.expired())
				return;
			try {
				ScrollEdge();
			}
			catch (...) {
				edge_timer->Stop();
				if (this->report_error)
					this->report_error(std::current_exception());
			}
		});
		container.AddChild(control);
		control->SetFocusableComposition(composition);
		if (!external_rendering) {
			for (auto const *name : {start_color_option, end_color_option, inactive_color_option, cursor_color_option,
									 "Colour/Audio Display/Seconds Line", "Audio/Display/Draw/Seconds", "Audio/Display/Draw/Video Position",
									 "Audio/Display/Draw/Cursor Time", "Audio/Line Boundaries Thickness", "Audio/Zoom/Vertical"})
				option_connections.emplace_back(OPT_SUB(name, &Impl::RefreshPaintSettings, this));
			for (auto const *name : {"Audio/Karaoke/Font Face", "Audio/Karaoke/Font Size"})
				option_connections.emplace_back(OPT_SUB(name, &Impl::InvalidatePaint, this));
			option_connections.emplace_back(OPT_SUB(waveform_scheme_option, &Impl::RefreshPalette, this));
			element = vl::Ptr(elements::GuiDirect2DElement::Create());
			composition->SetOwnedElement(element);
			Listen(element->BeforeRenderTargetChanged, [this](GuiGraphicsComposition *, elements::GuiDirect2DElementEventArgs&) {
				brush.Reset();
				brush_target = nullptr;
			});
			Listen(element->Rendering, [this](GuiGraphicsComposition *, elements::GuiDirect2DElementEventArgs& args) {
				try {
					Draw(args);
				}
				catch (...) {
					if (this->report_error)
						this->report_error(std::current_exception());
				}
			});
		}
		Listen(composition->CachedBoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			auto bounds = composition->GetCachedBounds();
			auto width = static_cast<int>(bounds.Width());
			auto height = static_cast<int>(bounds.Height());
			if (snapshot.width != width || snapshot.height != height) {
				snapshot.width = width;
				snapshot.height = height;
				SetViewport(snapshot.viewport_start_ms, snapshot.viewport_end_ms, true);
			}
		});
		auto *events = composition->GetEventReceiver();
		Listen(events->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { MouseDown(args); });
		Listen(events->mouseUp, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { MouseUp(args); });
		Listen(events->mouseMove, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			pointer_x = args.x;
			pointer_shift = args.shift;
			if (snapshot.dragging) {
				if (!(drag_button == NativeMouseButton::Right ? args.right : drag_button == NativeMouseButton::Middle ? args.middle
																													  : args.left) ||
					capture_loss_pending)
					CancelInteraction(CancelFocus::Preserve, capture_loss_pending ? AudioWaveformSeekCancelCause::CaptureLost : AudioWaveformSeekCancelCause::ButtonNotHeld);
				else {
					args.handled = true;
					if (drag == Drag::Timeline || drag == Drag::Seek || marker_drag.ShouldDrag(static_cast<int>(args.x))) {
						pointer_moved = true;
						ObserveSeek(AudioWaveformSeekKind::HeldMove, args.x, true);
						Preview(args.x, args.shift);
						UpdateEdgeTimer();
					}
				}
			}
			else if (!snapshot.playback_cursor)
				SetCursor(TimeAt(args.x));
		});
		Listen(events->mouseEnter, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			if (snapshot.enabled && OPT_GET("Audio/Auto/Focus")->GetBool())
				if (auto *host = composition->GetRelatedGraphicsHost())
					host->SetFocus(composition);
		});
		Listen(events->mouseLeave, [this](GuiGraphicsComposition *, GuiEventArgs&) { if (!snapshot.playback_cursor) SetCursor({}); });
		Listen(events->verticalWheel, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { Wheel(args, false); });
		Listen(events->horizontalWheel, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { Wheel(args, true); });
		Listen(events->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_ESCAPE && snapshot.dragging) {
				args.handled = true;
				CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::Escape);
			}
		});
		if (element)
			Listen(events->gotFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { InvalidatePaint(); });
		Listen(events->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			CancelInteraction(CancelFocus::Changing, AudioWaveformSeekCancelCause::FocusLost);
			if (element)
				InvalidatePaint();
		});
		Listen(window.WindowLostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::WindowFocusLost); });
		try {
			if (element) {
				RefreshPaintSettings();
				RefreshPalette();
			}
			auto *native = window.GetNativeWindow();
			auto *form = native ? windows::GetWindowsForm(native) : nullptr;
			native_handle = form ? form->GetWindowHandle() : nullptr;
			if (!native_handle || !SetWindowSubclass(native_handle, CaptureProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) {
				throw std::runtime_error("Waveform capture cancellation requires a native Windows GacUI host");
			}
		}
		catch (...) {
			for (auto const& detach : disconnect) {
				detach();
			}
			composition->SetOwnedElement(nullptr);
			throw;
		}
	}

	~Impl() {
		option_connections.clear();
		lifetime.reset();
		callbacks = {};
		if (native_handle) {
			RemoveWindowSubclass(native_handle, CaptureProc, reinterpret_cast<UINT_PTR>(this));
		}
		CancelInteraction(CancelFocus::Release, AudioWaveformSeekCancelCause::Shutdown);
		for (auto const& detach : disconnect) {
			detach();
		}
		if (composition->GetOwnedElement().Obj() == element.Obj()) {
			composition->SetOwnedElement(nullptr);
		}
	}

	void CancelInteraction(CancelFocus focus = CancelFocus::Preserve, AudioWaveformSeekCancelCause cause = AudioWaveformSeekCancelCause::External) {
		edge_timer->Stop();
		ClearPendingCaptureLoss();
		if (!snapshot.dragging) {
			return;
		}
		ObserveSeek(AudioWaveformSeekKind::Cancel, pointer_x, false, cause);
		bool const retain = auto_commit_gesture && !timing_edit.begin && drag != Drag::Timeline && drag != Drag::Seek;
		auto edit = CurrentEdit(true);
		snapshot.dragging = false;
		drag = Drag::None;
		seek_gesture_id = 0;
		if (!retain)
			snapshot.range = original_range;
		original_context.clear();
		if (retain && callbacks.on_timing_edit)
			callbacks.on_timing_edit(edit);
		original_range.reset();
		if (auto *host = composition->GetRelatedGraphicsHost()) {
			bool const focused_here = host->GetFocusedComposition() == composition;
			bool const restore_focus = focus == CancelFocus::Preserve && focused_here && native_handle && control->GetVisuallyEnabled();
			// Native capture loss does not clear the pinned GacUI host's captured
			// composition or button states. Retire this subtree's interaction
			// associations through its public bookkeeping API, not synthetic input.
			// During routed lostFocus, the host is already transferring focus and
			// another ClearFocus/SetFocus would interfere with that operation.
			if (focused_here && focus != CancelFocus::Changing) {
				host->ClearFocus();
			}
			host->DisconnectComposition(composition);
			if (restore_focus) {
				host->SetFocus(composition);
			}
		}
		RequestRender();
		if (callbacks.on_range_cancel) {
			callbacks.on_range_cancel();
		}
	}

	void SetData(std::shared_ptr<std::vector<AudioWaveformSummary> const> value, double first, double step) {
		if (!std::isfinite(first) || first < 0.0 || !std::isfinite(step) || step <= 0.0) {
			throw std::invalid_argument("Waveform columns require a nonnegative finite origin and positive finite interval");
		}
		if (columns != value || first_ms != first || column_ms != step)
			snapshot.current_columns_drawn = false;
		columns = std::move(value);
		first_ms = first;
		column_ms = step;
		snapshot.ready_columns = columns ? columns->size() : 0;
		RequestRender();
	}

	void SetDuration(std::int64_t duration) {
		if (duration < 0) {
			throw std::invalid_argument("Audio duration must be nonnegative");
		}
		if (snapshot.duration_ms == duration) {
			return;
		}
		CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::DurationChanged);
		snapshot.duration_ms = duration;
		SetViewport(snapshot.viewport_start_ms, snapshot.viewport_end_ms, true);
	}

	void SetZoomLevel(int level, long double anchor = .5L) {
		level = std::clamp(level, -30, 50);
		snapshot.zoom_level = level;
		OPT_SET("Audio/Zoom/Horizontal")->SetInt(level);
		// wx AudioDisplay::GetZoomLevelFactor: +25 above unity, then -10/-5/-1.
		int const factor = level > 0 ? 100 + 25 * level : level >= -5 ? 100 + 10 * level
													  : level >= -11  ? 50 + (level + 5) * 5
																	  : std::max(1, 31 + level);
		auto span = std::max<std::int64_t>(1, std::llround(2000.0 * std::max(1, snapshot.width) / factor));
		auto const point = std::clamp(anchor, 0.0L, 1.0L);
		auto first = std::max<std::int64_t>(0, std::llround(snapshot.viewport_start_ms +
															point * (snapshot.viewport_end_ms - snapshot.viewport_start_ms - span)));
		SetViewport(first, first + span, true);
	}

	void SetViewport(std::int64_t start, std::int64_t end, bool publish_unchanged = false, bool preserve_drag = false) {
		if (start < 0 || end <= start) {
			throw std::invalid_argument("Waveform viewport must have positive ordered bounds");
		}
		auto extent = snapshot.duration_ms > 0 ? snapshot.duration_ms : std::int64_t{20000};
		// The shared request permits 8192 columns with at most one second each.
		// Reserve one leading partial column, and visibly clamp the viewport
		// instead of silently truncating data requested for very wide controls.
		auto maximum_span = snapshot.width > 0 ? std::min(extent, static_cast<std::int64_t>(std::min(snapshot.width, 8191)) * 1000) : extent;
		auto span = std::min(end - start, maximum_span);
		start = std::clamp(start, std::int64_t{0}, extent - span);
		end = start + span;
		if (snapshot.viewport_start_ms == start && snapshot.viewport_end_ms == end) {
			if (!publish_unchanged) {
				return;
			}
		}
		else if (!preserve_drag) {
			CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::ViewportChanged);
		}
		snapshot.viewport_start_ms = start;
		snapshot.viewport_end_ms = end;
		PublishViewport();
	}

	void SetRange(std::optional<WaveformRange> value) {
		if (value && (value->first < 0 || value->second < value->first)) {
			throw std::invalid_argument("Waveform timing range must be nonnegative and ordered");
		}
		if (snapshot.dragging && (value == original_range || (snapshot.publishing_timing && value == snapshot.range))) {
			return;
		}
		CancelInteraction(CancelFocus::Preserve, AudioWaveformSeekCancelCause::RangeRebound);
		snapshot.range = value;
		RequestRender();
	}

	void SetVideoPosition(std::optional<std::int64_t> position) {
		if (snapshot.video_position_ms == position)
			return;
		snapshot.video_position_ms = position;
		RequestRender();
	}
	void SetKeyframes(std::vector<std::int64_t> positions) {
		if (snapshot.keyframes == positions)
			return;
		snapshot.keyframes = std::move(positions);
		RequestRender();
	}
	void SetContextRanges(std::vector<AudioWaveformContextRange> ranges) {
		if (snapshot.context_ranges == ranges)
			return;
		snapshot.context_ranges = std::move(ranges);
		RequestRender();
	}

	void SetSnapPoints(std::vector<std::int64_t> points) {
		std::erase_if(points, [](auto time) { return time < 0; });
		std::ranges::sort(points);
		auto unique = std::ranges::unique(points);
		points.erase(unique.begin(), unique.end());
		snap_points = std::move(points);
	}

	void SetCursor(std::optional<std::int64_t> value, bool playback = false) {
		if (playback && drag == Drag::Seek)
			return;
		if (value == snapshot.cursor_ms && playback == snapshot.playback_cursor) {
			return;
		}
		snapshot.playback_cursor = playback;
		snapshot.cursor_ms = value;
		RequestRender();
	}

	void SetEnabled(bool enabled) {
		if (!enabled) {
			CancelInteraction(CancelFocus::Release, AudioWaveformSeekCancelCause::Disabled);
		}
		snapshot.enabled = enabled;
		control->SetEnabled(enabled);
		RequestRender();
	}

	[[nodiscard]] AudioWaveformSnapshot const& Snapshot() const { return snapshot; }
	void SetSeekDiagnosticCallback(std::function<void(AudioWaveformSeekEvent const&)> callback) { seek_diagnostic = std::move(callback); }
	[[nodiscard]] std::uint64_t CurrentSeekGestureId() const { return seek_gesture_id; }
	[[nodiscard]] GuiControl *GetControl() const { return control; }
	[[nodiscard]] GuiBoundsComposition *GetComposition() const { return composition; }
};

AudioWaveform::AudioWaveform(GuiWindow& window, GuiControl& container, AudioWaveformCallbacks callbacks,
							 std::function<void(std::exception_ptr)> report_error, bool external_rendering, std::shared_ptr<UiTimerHost> timers)
	: impl(std::make_unique<Impl>(window, container, std::move(callbacks), std::move(report_error), external_rendering, std::move(timers))) {}
AudioWaveform::~AudioWaveform() = default;
void AudioWaveform::SetData(std::shared_ptr<std::vector<AudioWaveformSummary> const> columns, double first, double step) { impl->SetData(std::move(columns), first, step); }
void AudioWaveform::SetDuration(std::int64_t duration) { impl->SetDuration(duration); }
void AudioWaveform::SetZoomLevel(int level) { impl->SetZoomLevel(level); }
void AudioWaveform::SetViewport(std::int64_t start, std::int64_t end) { impl->SetViewport(start, end); }
void AudioWaveform::SetRange(std::optional<WaveformRange> range) { impl->SetRange(range); }
void AudioWaveform::SetVideoPosition(std::optional<std::int64_t> position) { impl->SetVideoPosition(position); }
void AudioWaveform::SetKeyframes(std::vector<std::int64_t> positions) { impl->SetKeyframes(std::move(positions)); }
void AudioWaveform::SetContextRanges(std::vector<AudioWaveformContextRange> ranges) { impl->SetContextRanges(std::move(ranges)); }
void AudioWaveform::SetSnapPoints(std::vector<std::int64_t> points) { impl->SetSnapPoints(std::move(points)); }
void AudioWaveform::SetCursor(std::optional<std::int64_t> value, bool playback) { impl->SetCursor(value, playback); }
void AudioWaveform::SetEnabled(bool enabled) { impl->SetEnabled(enabled); }
void AudioWaveform::CancelInteraction() { impl->CancelInteraction(); }
void AudioWaveform::SetSeekDiagnosticCallback(std::function<void(AudioWaveformSeekEvent const&)> callback) { impl->SetSeekDiagnosticCallback(std::move(callback)); }
std::uint64_t AudioWaveform::CurrentSeekGestureId() const { return impl->CurrentSeekGestureId(); }
AudioWaveformSnapshot const& AudioWaveform::Snapshot() const { return impl->Snapshot(); }
GuiControl *AudioWaveform::GetControl() const { return impl->GetControl(); }
GuiBoundsComposition *AudioWaveform::GetComposition() const { return impl->GetComposition(); }

}
