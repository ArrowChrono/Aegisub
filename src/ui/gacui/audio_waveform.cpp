#include "audio_waveform.h"

#include "ui_dispatch.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <GacUI.Windows.h>
#include <CommCtrl.h>

#include <libaegisub/scope_exit.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <format>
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
									 NewRange };
	enum class CancelFocus : std::uint8_t { Preserve,
											Changing,
											Release };
	GuiCustomControl *control;
	GuiBoundsComposition *composition;
	vl::Ptr<elements::GuiDirect2DElement> element;
	AudioWaveformCallbacks callbacks;
	std::function<void(std::exception_ptr)> report_error;
	std::vector<std::function<void()>> disconnect;
	AudioWaveformSnapshot snapshot;
	std::shared_ptr<std::vector<AudioWaveformSummary> const> columns;
	double first_ms = 0.0;
	double column_ms = 1.0;
	Drag drag = Drag::None;
	std::optional<WaveformRange> original_range;
	std::int64_t anchor_ms = 0;
	ComPtr<ID2D1SolidColorBrush> brush;
	ComPtr<IDWriteTextFormat> text_format;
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
				CancelSafely(this);
		});
	}

	static void CancelSafely(Impl *self, CancelFocus focus = CancelFocus::Preserve) noexcept {
		try {
			auto error = self->report_error;
			try {
				self->CancelInteraction(focus);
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
			CancelSafely(self, CancelFocus::Release);
			return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		// Retire a prior dispatch's loss before routing the next real input:
		// a later up cannot commit it, or a move be sent to its old capture.
		if (self->capture_loss_pending &&
			((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
			 (message >= WM_KEYFIRST && message <= WM_KEYLAST))) {
			CancelSafely(self);
			DWORD_PTR current = 0;
			if (!GetWindowSubclass(hwnd, CaptureProc, id, &current) || current != data)
				return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		// GacUI releases native capture before delivering the routed mouseUp.
		// That nested notification is completion, not unexpected capture loss.
		if (message == WM_LBUTTONUP) {
			self->releasing_mouse = true;
		}
		if (message == WM_CANCELMODE) {
			CancelSafely(self);
		}
		else if (message == WM_CAPTURECHANGED && !self->releasing_mouse && reinterpret_cast<HWND>(lparam) != hwnd) {
			if (lparam) {
				CancelSafely(self);
			}
			else {
				// Official GacUI native IO routes MouseUp without WM_LBUTTONUP.
				// Let that same dispatch finish before interpreting a null capture
				// owner as loss. MouseUp revokes this task; real loss still cancels.
				try {
					self->DeferCaptureLoss();
				}
				catch (...) {
					CancelSafely(self);
				}
			}
		}
		auto result = DefSubclassProc(hwnd, message, wparam, lparam);
		DWORD_PTR current = 0;
		// Routed callbacks can destroy the adapter. Do not touch it after the
		// framework returns unless this exact subclass is still installed.
		if (message == WM_LBUTTONUP && GetWindowSubclass(hwnd, CaptureProc, id, &current) && current == data) {
			self->releasing_mouse = false;
		}
		return result;
	}

	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	void RequestRender() {
		if (callbacks.on_visual_changed)
			callbacks.on_visual_changed();
		if (auto *host = composition->GetRelatedGraphicsHost()) {
			host->RequestRender();
		}
	}

	void PublishViewport() {
		RequestRender();
		if (callbacks.on_viewport_changed && snapshot.width > 0) {
			callbacks.on_viewport_changed(snapshot.viewport_start_ms, snapshot.viewport_end_ms, snapshot.width);
		}
	}

	[[nodiscard]] std::int64_t TimeAt(vl::vint x) const {
		auto fraction = std::clamp(static_cast<long double>(x) / std::max(1, snapshot.width), 0.0L, 1.0L);
		auto time = static_cast<long double>(snapshot.viewport_start_ms) + fraction * static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto rounded = std::max(0.0L, std::round(time));
		return rounded >= static_cast<long double>(snapshot.duration_ms) ? snapshot.duration_ms : static_cast<std::int64_t>(rounded);
	}

	[[nodiscard]] float XAt(long double time) const {
		return static_cast<float>((time - static_cast<long double>(snapshot.viewport_start_ms)) * snapshot.width /
								  static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms));
	}

	void Preview(vl::vint x) {
		auto time = TimeAt(x);
		if (drag == Drag::Start) {
			snapshot.range->first = std::min(time, snapshot.range->second);
		}
		else if (drag == Drag::End) {
			snapshot.range->second = std::max(time, snapshot.range->first);
		}
		else if (drag == Drag::NewRange) {
			snapshot.range = std::minmax(anchor_ms, time);
		}
		RequestRender();
		if (callbacks.on_range_preview) {
			callbacks.on_range_preview(snapshot.range->first, snapshot.range->second);
		}
	}

	void MouseDown(GuiMouseEventArgs& args) {
		if (args.button != NativeMouseButton::Left || !snapshot.enabled || snapshot.duration_ms <= 0 || snapshot.width <= 0) {
			return;
		}
		CancelInteraction();
		if (auto *host = composition->GetRelatedGraphicsHost()) {
			host->SetFocus(composition);
		}
		original_range = snapshot.range;
		anchor_ms = TimeAt(args.x);
		drag = Drag::NewRange;
		if (snapshot.range) {
			auto start_distance = std::abs(XAt(static_cast<long double>(snapshot.range->first)) - static_cast<float>(args.x));
			auto end_distance = std::abs(XAt(static_cast<long double>(snapshot.range->second)) - static_cast<float>(args.x));
			if (std::min(start_distance, end_distance) <= 6.0f) {
				drag = start_distance <= end_distance ? Drag::Start : Drag::End;
			}
		}
		snapshot.dragging = true;
		args.handled = true;
		Preview(args.x);
	}

	void MouseUp(GuiMouseEventArgs& args) {
		if (!snapshot.dragging || args.button != NativeMouseButton::Left) {
			return;
		}
		ClearPendingCaptureLoss();
		args.handled = true;
		Preview(args.x);
		// A preview callback can cancel/rebind this interaction.
		if (!snapshot.dragging) {
			return;
		}
		auto range = *snapshot.range;
		snapshot.dragging = false;
		drag = Drag::None;
		original_range.reset();
		if (callbacks.on_range_commit) {
			callbacks.on_range_commit(range.first, range.second);
		}
	}

	void Wheel(GuiMouseEventArgs& args) {
		if (!snapshot.enabled || snapshot.duration_ms <= 0 || args.wheel == 0) {
			return;
		}
		CancelInteraction();
		auto span = static_cast<long double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto start = static_cast<long double>(snapshot.viewport_start_ms);
		if (args.shift) {
			start -= span * args.wheel / 1200.0L;
		}
		else {
			auto fraction = std::clamp(static_cast<long double>(args.x) / std::max(1, snapshot.width), 0.0L, 1.0L);
			auto next = std::clamp(span * std::pow(1.25L, -static_cast<long double>(args.wheel) / 120.0L),
								   1.0L, static_cast<long double>(snapshot.duration_ms));
			start += fraction * (span - next);
			span = std::round(next);
		}
		start = std::clamp(std::round(start), 0.0L, static_cast<long double>(snapshot.duration_ms) - span);
		SetViewport(static_cast<std::int64_t>(start), static_cast<std::int64_t>(start + span));
		args.handled = true;
	}

	void Color(float red, float green, float blue, float alpha = 1.0f) {
		brush->SetColor(D2D1::ColorF(red, green, blue, alpha));
	}

	void Draw(elements::GuiDirect2DElementEventArgs const& args) {
		if (!args.rt || args.bounds.Width() <= 0 || args.bounds.Height() <= 0) {
			return;
		}
		if (brush_target != args.rt) {
			brush.Reset();
			Check(args.rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), brush.GetAddressOf()));
			brush_target = args.rt;
		}
		if (!text_format) {
			Check(args.factoryDWrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
													   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.0f, L"", text_format.GetAddressOf()));
			Check(text_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
		}
		auto left = static_cast<float>(args.bounds.x1);
		auto right = static_cast<float>(args.bounds.x2);
		auto top = static_cast<float>(args.bounds.y1);
		auto bottom = static_cast<float>(args.bounds.y2);
		auto body_top = std::min(bottom, top + ruler_height);
		auto mid = (body_top + bottom) * 0.5f;
		auto amplitude = std::max(0.0f, (bottom - body_top) * 0.5f - 3.0f);
		args.rt->PushAxisAlignedClip(D2D1::RectF(left, top, right, bottom), D2D1_ANTIALIAS_MODE_ALIASED);
		auto pop = agi::make_scope_exit([&] { args.rt->PopAxisAlignedClip(); });
		Color(0.10f, 0.12f, 0.15f);
		args.rt->FillRectangle(D2D1::RectF(left, top, right, bottom), brush.Get());
		Color(0.23f, 0.25f, 0.29f);
		auto stripes = static_cast<int>(std::ceil((right - left + bottom - body_top) / 12.0f));
		for (int stripe = 0; stripe < stripes; ++stripe) {
			auto x = left - (bottom - body_top) + static_cast<float>(stripe) * 12.0f;
			args.rt->DrawLine(D2D1::Point2F(x, bottom), D2D1::Point2F(x + bottom - body_top, body_top), brush.Get());
		}
		auto span = static_cast<double>(snapshot.viewport_end_ms - snapshot.viewport_start_ms);
		auto width = static_cast<int>(args.bounds.Width());
		for (int x = 0; columns && x < width; ++x) {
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
			Color(0.06f, 0.08f, 0.10f);
			args.rt->FillRectangle(D2D1::RectF(left + x, body_top, left + x + 1.0f, bottom), brush.Get());
			Color(0.18f, 0.25f, 0.27f);
			args.rt->DrawLine(D2D1::Point2F(left + x, mid), D2D1::Point2F(left + x + 1.0f, mid), brush.Get());
			auto y = [&](float sample) { return mid - std::clamp(sample, -1.0f, 1.0f) * amplitude; };
			Color(0.19f, 0.65f, 0.48f);
			args.rt->DrawLine(D2D1::Point2F(left + x + 0.5f, y(value.peak_max)),
							  D2D1::Point2F(left + x + 0.5f, y(value.peak_min)), brush.Get());
			Color(0.44f, 0.88f, 0.67f);
			args.rt->DrawLine(D2D1::Point2F(left + x + 0.5f, y(value.avg_max)),
							  D2D1::Point2F(left + x + 0.5f, y(value.avg_min)), brush.Get());
		}
		if (snapshot.range) {
			auto start = left + XAt(static_cast<long double>(snapshot.range->first));
			auto end = left + XAt(static_cast<long double>(snapshot.range->second));
			Color(0.30f, 0.48f, 0.90f, 0.23f);
			args.rt->FillRectangle(D2D1::RectF(start, body_top, end, bottom), brush.Get());
			Color(0.86f, 0.61f, 0.31f);
			args.rt->DrawLine(D2D1::Point2F(start, body_top), D2D1::Point2F(start, bottom), brush.Get(), 2.0f);
			args.rt->DrawLine(D2D1::Point2F(end, body_top), D2D1::Point2F(end, bottom), brush.Get(), 2.0f);
		}
		if (snapshot.cursor_ms) {
			auto x = left + XAt(static_cast<long double>(*snapshot.cursor_ms));
			Color(1.0f, 0.91f, 0.39f);
			args.rt->DrawLine(D2D1::Point2F(x, body_top), D2D1::Point2F(x, bottom), brush.Get(), 1.5f);
		}
		auto rough_step = std::max(1.0, span / 6.0);
		auto decade = std::pow(10.0, std::floor(std::log10(rough_step)));
		auto step = decade * (rough_step / decade <= 2.0 ? 2.0 : rough_step / decade <= 5.0 ? 5.0
																							: 10.0);
		Color(0.82f, 0.86f, 0.90f);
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
							  D2D1::RectF(x + 3.0f, top + 1.0f, x + 112.0f, body_top), brush.Get());
			args.rt->DrawLine(D2D1::Point2F(x, body_top - 4.0f), D2D1::Point2F(x, body_top), brush.Get());
		}
		++snapshot.draw_count;
	}

	public:
	Impl(GuiWindow& window, GuiControl& container, AudioWaveformCallbacks callbacks,
		 std::function<void(std::exception_ptr)> report_error, bool external_rendering)
		: control(new GuiCustomControl(theme::ThemeName::CustomControl)),
		  composition(control->GetBoundsComposition()), callbacks(std::move(callbacks)), report_error(std::move(report_error)) {
		container.AddChild(control);
		control->SetFocusableComposition(composition);
		if (!external_rendering) {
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
			if (snapshot.dragging) {
				if (!args.left || capture_loss_pending)
					CancelInteraction();
				else {
					args.handled = true;
					Preview(args.x);
				}
			}
		});
		Listen(events->verticalWheel, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { Wheel(args); });
		Listen(events->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_ESCAPE && snapshot.dragging) {
				args.handled = true;
				CancelInteraction();
			}
		});
		Listen(events->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { CancelInteraction(CancelFocus::Changing); });
		Listen(window.WindowLostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { CancelInteraction(); });
		try {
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
		lifetime.reset();
		callbacks = {};
		if (native_handle) {
			RemoveWindowSubclass(native_handle, CaptureProc, reinterpret_cast<UINT_PTR>(this));
		}
		CancelInteraction(CancelFocus::Release);
		for (auto const& detach : disconnect) {
			detach();
		}
		if (composition->GetOwnedElement().Obj() == element.Obj()) {
			composition->SetOwnedElement(nullptr);
		}
	}

	void CancelInteraction(CancelFocus focus = CancelFocus::Preserve) {
		ClearPendingCaptureLoss();
		if (!snapshot.dragging) {
			return;
		}
		snapshot.dragging = false;
		drag = Drag::None;
		snapshot.range = original_range;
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
		CancelInteraction();
		snapshot.duration_ms = duration;
		SetViewport(snapshot.viewport_start_ms, snapshot.viewport_end_ms, true);
	}

	void SetViewport(std::int64_t start, std::int64_t end, bool publish_unchanged = false) {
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
		else {
			CancelInteraction();
		}
		snapshot.viewport_start_ms = start;
		snapshot.viewport_end_ms = end;
		PublishViewport();
	}

	void SetRange(std::optional<WaveformRange> value) {
		if (value && (value->first < 0 || value->second < value->first)) {
			throw std::invalid_argument("Waveform timing range must be nonnegative and ordered");
		}
		if (snapshot.dragging && value == original_range) {
			return;
		}
		CancelInteraction();
		snapshot.range = value;
		RequestRender();
	}

	void SetCursor(std::optional<std::int64_t> value) {
		if (value == snapshot.cursor_ms) {
			return;
		}
		snapshot.cursor_ms = value;
		RequestRender();
	}

	void SetEnabled(bool enabled) {
		if (!enabled) {
			CancelInteraction(CancelFocus::Release);
		}
		snapshot.enabled = enabled;
		control->SetEnabled(enabled);
		RequestRender();
	}

	[[nodiscard]] AudioWaveformSnapshot const& Snapshot() const { return snapshot; }
	[[nodiscard]] GuiControl *GetControl() const { return control; }
	[[nodiscard]] GuiBoundsComposition *GetComposition() const { return composition; }
};

AudioWaveform::AudioWaveform(GuiWindow& window, GuiControl& container, AudioWaveformCallbacks callbacks,
							 std::function<void(std::exception_ptr)> report_error, bool external_rendering)
	: impl(std::make_unique<Impl>(window, container, std::move(callbacks), std::move(report_error), external_rendering)) {}
AudioWaveform::~AudioWaveform() = default;
void AudioWaveform::SetData(std::shared_ptr<std::vector<AudioWaveformSummary> const> columns, double first, double step) { impl->SetData(std::move(columns), first, step); }
void AudioWaveform::SetDuration(std::int64_t duration) { impl->SetDuration(duration); }
void AudioWaveform::SetViewport(std::int64_t start, std::int64_t end) { impl->SetViewport(start, end); }
void AudioWaveform::SetRange(std::optional<WaveformRange> range) { impl->SetRange(range); }
void AudioWaveform::SetCursor(std::optional<std::int64_t> value) { impl->SetCursor(value); }
void AudioWaveform::SetEnabled(bool enabled) { impl->SetEnabled(enabled); }
void AudioWaveform::CancelInteraction() { impl->CancelInteraction(); }
AudioWaveformSnapshot const& AudioWaveform::Snapshot() const { return impl->Snapshot(); }
GuiControl *AudioWaveform::GetControl() const { return impl->GetControl(); }
GuiBoundsComposition *AudioWaveform::GetComposition() const { return impl->GetComposition(); }

}
