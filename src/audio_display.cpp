// Copyright (c) 2005, Rodrigo Braz Monteiro
// Copyright (c) 2009-2010, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "theme/wx_theme_helpers.h"
#include "audio_display.h"

#include "audio_controller.h"
#include "audio_display_analysis.h"
#include "audio_display_invalidation_planner.h"
#include "audio_marker_drag_dead_zone.h"
#include "audio_marker_pixel_aggregation.h"
#include "audio_renderer.h"
#include "audio_renderer_spectrum.h"
#include "audio_renderer_waveform.h"
#include "audio_scroll_position.h"
#include "audio_timing.h"
#include "compat.h"
#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/hotkey.h"
#include "options.h"
#include "perf_trace.h"
#include "project.h"
#include "utils.h"
#include "video_controller.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/audio/provider.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <bit>
#include <deque>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>

#include <chrono>

#include <wx/app.h>
#include <wx/dcbuffer.h>
#include <wx/mousestate.h>

/// @class AudioDisplayInteractionObject
/// @brief Interface for objects on the audio display that can respond to mouse events
class AudioDisplayInteractionObject {
public:
	/// @brief The user is interacting with the object using the mouse
	/// @param event Mouse event data
	/// @return True to take mouse capture, false to release mouse capture
	///
	/// Assuming no object has the mouse capture, the audio display uses other methods
	/// in the object implementing this interface to determine whether a mouse event
	/// should go to the object. If the mouse event goes to the object, this method
	/// is called.
	///
	/// If this method returns true, the audio display takes the mouse capture and
	/// stores a pointer to the AudioDisplayInteractionObject interface for the object
	/// and redirects the next mouse event to that object.
	///
	/// If the object that has the mouse capture returns false from this method, the
	/// capture is released and regular processing is done for the next event.
	///
	/// If the object does not have mouse capture and returns false from this method,
	/// no capture is taken or released and regular processing is done for the next
	/// mouse event.
	virtual bool OnMouseEvent(wxMouseEvent &event) = 0;

	/// @brief Destructor
	///
	/// Empty virtual destructor for the cases that need it.
	virtual ~AudioDisplayInteractionObject() = default;
};

namespace {
/// @brief Colourscheme-based UI colour provider
///
/// This class provides UI colours corresponding to the supplied audio colour
/// scheme.
///
/// SetColourScheme must be called to set the active colour scheme before
/// colours can be retrieved
class UIColours {
	wxColour light_colour;         ///< Light unfocused colour from the colour scheme
	wxColour dark_colour;          ///< Dark unfocused colour from the colour scheme
	wxColour sel_colour;           ///< Selection unfocused colour from the colour scheme
	wxColour light_focused_colour; ///< Light focused colour from the colour scheme
	wxColour dark_focused_colour;  ///< Dark focused colour from the colour scheme
	wxColour sel_focused_colour;   ///< Selection focused colour from the colour scheme

	bool focused = false; ///< Use the focused colours?
public:
	/// Set the colour scheme to load colours from
	/// @param name Name of the colour scheme
	void SetColourScheme(std::string const& name)
	{
		auto const& audio = aegisub::theme::Themes().Current().audio;
		auto const& chrome = audio.chrome.at(audio.Scheme(name));
		light_colour = to_wx(chrome[0].light);
		dark_colour = to_wx(chrome[0].dark);
		sel_colour = to_wx(chrome[0].selection);
		light_focused_colour = to_wx(chrome[1].light);
		dark_focused_colour = to_wx(chrome[1].dark);
		sel_focused_colour = to_wx(chrome[1].selection);
	}

	/// Set whether to use the focused or unfocused colours
	/// @param focused If true, focused colours will be returned
	void SetFocused(bool focused) { this->focused = focused; }

	/// Get the current Light colour
	wxColour Light() const { return focused ? light_focused_colour : light_colour; }
	/// Get the current Dark colour
	wxColour Dark() const { return focused ? dark_focused_colour : dark_colour; }
	/// Get the current Selection colour
	wxColour Selection() const { return focused ? sel_focused_colour : sel_colour; }
};
}

class AudioDisplay::AudioDisplayScrollbar final : public AudioDisplayInteractionObject {
	static const int height = 15;
	static const int min_width = 10;

	wxRect bounds;
	wxRect thumb;

	bool dragging = false;   ///< user is dragging with the primary mouse button

	int data_length = 1; ///< total amount of data in control
	int page_length = 1; ///< amount of data in one page
	int position    = 0; ///< first item displayed

	int sel_start  = -1; ///< first data item in selection
	int sel_length = 0;  ///< number of data items in selection

	UIColours colours; ///< Colour provider

	/// Containing display to send scroll events to
	AudioDisplay *display;

	// Recalculate thumb bounds from position and length data
	void RecalculateThumb()
	{
		thumb.width = int((int64_t)bounds.width * page_length / data_length);
		thumb.height = height;
		thumb.x = int((int64_t)bounds.width * position / data_length);
		thumb.y = bounds.y;
	}

public:
	AudioDisplayScrollbar(AudioDisplay *display)
	: display(display)
	{
	}

	/// The audio display has changed size
	void SetDisplaySize(const wxSize &display_size)
	{
		bounds.x = 0;
		bounds.y = display_size.y - height;
		bounds.width = display_size.x;
		bounds.height = height;
		page_length = display_size.x;

		RecalculateThumb();
	}

	void SetColourScheme(std::string const& name)
	{
		colours.SetColourScheme(name);
	}

	const wxRect & GetBounds() const { return bounds; }
	int GetPosition() const { return position; }

	int SetPosition(int new_position)
	{
		// These two conditionals can't be swapped, otherwise the position can become
		// negative if the entire data is shorter than one page.
		if (new_position + page_length >= data_length)
			new_position = data_length - page_length - 1;
		if (new_position < 0)
			new_position = 0;

		position = new_position;
		RecalculateThumb();

		return position;
	}

	void SetSelection(int new_start, int new_length)
	{
		sel_start = (int64_t)new_start * bounds.width / data_length;
		sel_length = (int64_t)new_length * bounds.width / data_length;
	}

	void ChangeLengths(int new_data_length, int new_page_length)
	{
		data_length = new_data_length;
		page_length = new_page_length;

		RecalculateThumb();
	}

	bool OnMouseEvent(wxMouseEvent &event) override
	{
		if (event.LeftIsDown())
		{
			const int thumb_left = event.GetPosition().x - thumb.width/2;
			const int data_length_less_page = data_length - page_length;
			const int shaft_length_less_thumb = bounds.width - thumb.width;

			display->ScrollPixelToLeft((int64_t)data_length_less_page * thumb_left / shaft_length_less_thumb);

			dragging = true;
		}
		else if (event.LeftUp() && dragging)
		{
			dragging = false;
			display->FinishScrollDrag();
		}

		return dragging;
	}

	[[nodiscard]] int GetLoadMarkerX(double progress) const
	{
		return progress > 0 && progress < 1 ? static_cast<int>(bounds.width * progress) : 0;
	}

	void Paint(wxDC &dc, bool has_focus, double load_progress)
	{
		colours.SetFocused(has_focus);

		dc.SetPen(wxPen(colours.Light()));
		dc.SetBrush(wxBrush(colours.Dark()));
		dc.DrawRectangle(bounds);

		if (sel_length > 0 && sel_start >= 0)
		{
			dc.SetPen(wxPen(colours.Selection()));
			dc.SetBrush(wxBrush(colours.Selection()));
			dc.DrawRectangle(wxRect(sel_start, bounds.y, sel_length, bounds.height));
		}

		dc.SetPen(wxPen(colours.Light()));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRectangle(bounds);

		if (int const x = GetLoadMarkerX(load_progress))
		{
			wxRect marker(x - 25, bounds.y + 1, 25, bounds.height - 2);
			dc.GradientFillLinear(marker, colours.Dark(), colours.Light());
		}

		dc.SetPen(wxPen(colours.Light()));
		dc.SetBrush(wxBrush(colours.Light()));

		// Paint the thumb at least min_width, expand to both left and right
		if (thumb.width < min_width)
			dc.DrawRectangle(wxRect(thumb.x - (min_width - thumb.width) / 2, thumb.y, min_width, thumb.height));
		else
			dc.DrawRectangle(thumb);
	}
};

const int AudioDisplay::AudioDisplayScrollbar::min_width;

class AudioDisplay::AudioDisplayTimeline final : public AudioDisplayInteractionObject {
	int duration = 0;          ///< Total duration in ms
	double ms_per_pixel = 1.0; ///< Milliseconds per pixel
	int pixel_left = 0;        ///< Leftmost visible pixel (i.e. scroll position)

	wxRect bounds;

	wxPoint drag_lastpos;
	bool dragging = false;

	enum Scale {
		Sc_Millisecond,
		Sc_Centisecond,
		Sc_Decisecond,
		Sc_Second,
		Sc_Decasecond,
		Sc_Minute,
		Sc_Decaminute,
		Sc_Hour,
		Sc_Decahour, // If anyone needs this they should reconsider their project
		Sc_MAX = Sc_Decahour
	};
	Scale scale_minor;
	int scale_major_modulo; ///< If minor_scale_mark_index % scale_major_modulo == 0 the mark is a major mark
	double scale_minor_divisor; ///< Absolute scale-mark index multiplied by this number gives sample index for scale mark

	AudioDisplay *display; ///< Containing audio display

	UIColours colours; ///< Colour provider

public:
	AudioDisplayTimeline(AudioDisplay *display)
	: display(display)
	{
		int width, height;
		display->GetTextExtent(wxS("0123456789:."), &width, &height);
		bounds.height = height + 4;
	}

	void SetColourScheme(std::string const& name)
	{
		colours.SetColourScheme(name);
	}

	void SetDisplaySize(const wxSize &display_size)
	{
		// The size is without anything that goes below the timeline (like scrollbar)
		bounds.width = display_size.x;
		bounds.x = 0;
		bounds.y = 0;
	}

	int GetHeight() const { return bounds.height; }
	const wxRect & GetBounds() const { return bounds; }

	void ChangeAudio(int new_duration)
	{
		duration = new_duration;
	}

	void ChangeZoom(double new_ms_per_pixel)
	{
		ms_per_pixel = new_ms_per_pixel;

		double px_sec = 1000.0 / ms_per_pixel;

		if (px_sec > 3000) {
			scale_minor = Sc_Millisecond;
			scale_minor_divisor = 1.0;
			scale_major_modulo = 10;
		} else if (px_sec > 300) {
			scale_minor = Sc_Centisecond;
			scale_minor_divisor = 10.0;
			scale_major_modulo = 10;
		} else if (px_sec > 30) {
			scale_minor = Sc_Decisecond;
			scale_minor_divisor = 100.0;
			scale_major_modulo = 10;
		} else if (px_sec > 3) {
			scale_minor = Sc_Second;
			scale_minor_divisor = 1000.0;
			scale_major_modulo = 10;
		} else if (px_sec > 1.0/3.0) {
			scale_minor = Sc_Decasecond;
			scale_minor_divisor = 10000.0;
			scale_major_modulo = 6;
		} else if (px_sec > 1.0/9.0) {
			scale_minor = Sc_Minute;
			scale_minor_divisor = 60000.0;
			scale_major_modulo = 10;
		} else if (px_sec > 1.0/90.0) {
			scale_minor = Sc_Decaminute;
			scale_minor_divisor = 600000.0;
			scale_major_modulo = 6;
		} else {
			scale_minor = Sc_Hour;
			scale_minor_divisor = 3600000.0;
			scale_major_modulo = 10;
		}
	}

	void SetPosition(int new_pixel_left)
	{
		pixel_left = std::max(new_pixel_left, 0);
	}

	bool OnMouseEvent(wxMouseEvent &event) override
	{
		if (event.LeftDown())
		{
			drag_lastpos = event.GetPosition();
			dragging = true;
		}
		else if (event.LeftIsDown())
		{
			display->ScrollBy(drag_lastpos.x - event.GetPosition().x);

			drag_lastpos = event.GetPosition();
			dragging = true;
		}
		else if (event.LeftUp() && dragging)
		{
			dragging = false;
			display->FinishScrollDrag();
		}

		return dragging;
	}

	void Paint(wxDC &dc)
	{
		int bottom = bounds.y + bounds.height;

		// Background
		dc.SetPen(wxPen(colours.Dark()));
		dc.SetBrush(wxBrush(colours.Dark()));
		dc.DrawRectangle(bounds);

		// Top line
		dc.SetPen(wxPen(colours.Light()));
		dc.DrawLine(bounds.x, bottom-1, bounds.x+bounds.width, bottom-1);

		// Prepare for writing text
		dc.SetTextBackground(colours.Dark());
		dc.SetTextForeground(colours.Light());

		// Figure out the first scale mark to show
		int ms_left = int(pixel_left * ms_per_pixel);
		int next_scale_mark = int(ms_left / scale_minor_divisor);
		if (next_scale_mark * scale_minor_divisor < ms_left)
			next_scale_mark += 1;
		assert(next_scale_mark * scale_minor_divisor >= ms_left);

		// Draw scale marks
		int next_scale_mark_pos;
		int last_text_right = -1;
		int last_hour = std::chrono::milliseconds(duration) < std::chrono::hours(1) ? 0 : -1;
		int last_minute = -1;
		do {
			next_scale_mark_pos = int(next_scale_mark * scale_minor_divisor / ms_per_pixel) - pixel_left;
			bool mark_is_major = next_scale_mark % scale_major_modulo == 0;

			if (mark_is_major)
				dc.DrawLine(next_scale_mark_pos, bottom-6, next_scale_mark_pos, bottom-1);
			else
				dc.DrawLine(next_scale_mark_pos, bottom-4, next_scale_mark_pos, bottom-1);

			// Print time labels on major scale marks
			if (mark_is_major && next_scale_mark_pos > last_text_right)
			{
				double mark_time = next_scale_mark * scale_minor_divisor / 1000.0;
				int mark_hour = (int)(mark_time / 3600);
				int mark_minute = (int)(mark_time / 60) % 60;
				double mark_second = mark_time - mark_hour*3600.0 - mark_minute*60.0;

				wxString time_string;
				bool changed_hour = mark_hour != last_hour;
				bool changed_minute = mark_minute != last_minute;

				if (changed_hour)
				{
					time_string = fmt_wx("%d:%02d:", mark_hour, mark_minute);
					last_hour = mark_hour;
					last_minute = mark_minute;
				}
				else if (changed_minute)
				{
					time_string = fmt_wx("%d:", mark_minute);
					last_minute = mark_minute;
				}
				if (scale_minor >= Sc_Decisecond)
					time_string += fmt_wx("%02d", mark_second);
				else if (scale_minor == Sc_Centisecond)
					time_string += fmt_wx("%02.1f", mark_second);
				else
					time_string += fmt_wx("%02.2f", mark_second);

				int tw, th;
				dc.GetTextExtent(time_string, &tw, &th);
				last_text_right = next_scale_mark_pos + tw;

				dc.DrawText(time_string, next_scale_mark_pos, 0);
			}

			next_scale_mark += 1;

		} while (next_scale_mark_pos < bounds.width);
	}
};

namespace {
class AudioStyleRangeMerger final : public AudioRenderingStyleRanges {
	typedef std::map<int, AudioRenderingStyle> style_map;
public:
	typedef style_map::iterator iterator;

private:
	style_map points;

	void Split(int point)
	{
		auto it = points.lower_bound(point);
		if (it == points.end() || it->first != point)
		{
			assert(it != points.begin());
			points[point] = (--it)->second;
		}
	}

	void Restyle(int start, int end, AudioRenderingStyle style)
	{
		assert(points.lower_bound(end) != points.end());
		for (auto pt = points.lower_bound(start); pt->first < end; ++pt)
		{
			if (style > pt->second)
				pt->second = style;
		}
	}

public:
	AudioStyleRangeMerger()
	{
		points[0] = AudioStyle_Normal;
	}

	void AddRange(int start, int end, AudioRenderingStyle style) override
	{

		if (start < 0) start = 0;
		if (end < start) return;

		Split(start);
		Split(end);
		Restyle(start, end, style);
	}

	iterator begin() { return points.begin(); }
	iterator end() { return points.end(); }
};

}

class AudioMarkerInteractionObject final : public AudioDisplayInteractionObject {
	// Object-pair being interacted with
	std::vector<AudioMarker*> markers;
	AudioTimingController *timing_controller;
	// Audio display drag is happening on
	AudioDisplay *display;
	// Mouse button used to initiate the drag
	wxMouseButton button_used;
	// Default to snapping to snappable markers
	bool default_snap = OPT_GET("Audio/Snap/Enable")->GetBool();
	// Range in pixels to snap at
	int snap_range = OPT_GET("Audio/Snap/Distance")->GetInt();
	AudioMarkerDragDeadZone drag_dead_zone;

public:
	AudioMarkerInteractionObject(std::vector<AudioMarker*> markers, AudioTimingController *timing_controller, AudioDisplay *display, wxMouseButton button_used, int initial_x)
	: markers(std::move(markers))
	, timing_controller(timing_controller)
	, display(display)
	, button_used(button_used)
	, drag_dead_zone(initial_x, OPT_GET("Audio/Drag Dead Zone")->GetInt())
	{
	}

	bool OnMouseEvent(wxMouseEvent &event) override
	{
		if (event.Dragging() && drag_dead_zone.ShouldDrag(event.GetPosition().x))
		{
			timing_controller->OnMarkerDrag(
				markers,
				display->TimeFromRelativeX(event.GetPosition().x),
				default_snap != event.ShiftDown() ? display->TimeFromAbsoluteX(snap_range) : 0);
		}

		// We lose the marker drag if the button used to initiate it goes up
		return !event.ButtonUp(button_used);
	}

	/// Get the position in milliseconds of this group of markers
	int GetPosition() const { return markers.front()->GetPosition(); }
};

AudioDisplay::AudioDisplay(wxWindow *parent, AudioController *controller, agi::Context *context)
: wxWindow(parent, -1, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS|wxBORDER_SIMPLE)
, audio_open_connection(context->project->AddAudioProviderListener(&AudioDisplay::OnAudioOpen, this))
, context(context)
, audio_renderer(agi::make_unique<AudioRenderer>())
, controller(controller)
, scrollbar(agi::make_unique<AudioDisplayScrollbar>(this))
, timeline(agi::make_unique<AudioDisplayTimeline>(this))
, style_ranges({{0, 0}})
{
	audio_renderer->SetAmplitudeScale(scale_amplitude);
	SetZoomLevel(0);

	SetMinClientSize(wxSize(-1, 70));
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	SetThemeEnabled(false);

	Bind(wxEVT_LEFT_DOWN, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_MIDDLE_DOWN, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_RIGHT_DOWN, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_LEFT_UP, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_MIDDLE_UP, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_RIGHT_UP, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_AUX1_DOWN, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_AUX2_DOWN, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_MOTION, &AudioDisplay::OnMouseEvent, this);
	Bind(wxEVT_ENTER_WINDOW, &AudioDisplay::OnMouseEnter, this);
	Bind(wxEVT_LEAVE_WINDOW, &AudioDisplay::OnMouseLeave, this);
	Bind(wxEVT_MOUSE_CAPTURE_LOST, &AudioDisplay::OnMouseCaptureLost, this);
	Bind(wxEVT_PAINT, &AudioDisplay::OnPaint, this);
	Bind(wxEVT_SIZE, &AudioDisplay::OnSize, this);
	Bind(wxEVT_KILL_FOCUS, &AudioDisplay::OnFocus, this);
	Bind(wxEVT_SET_FOCUS, &AudioDisplay::OnFocus, this);
	Bind(wxEVT_CHAR_HOOK, &AudioDisplay::OnKeyDown, this);
	Bind(wxEVT_KEY_DOWN, &AudioDisplay::OnKeyDown, this);
	scroll_timer.Bind(wxEVT_TIMER, &AudioDisplay::OnScrollTimer, this);
	load_timer.Bind(wxEVT_TIMER, &AudioDisplay::OnLoadTimer, this);
	// Prefer idle time between input events. The timer also makes progress
	// when the window receives no idle events during a sustained drag.
	analysis_timer.Bind(wxEVT_TIMER, [this](wxTimerEvent&) { DrainAnalysis(); });
	Bind(wxEVT_IDLE, [this](wxIdleEvent& event) {
		event.Skip();
		if (!analysis_timer.IsRunning()) {
			return;
		}
		analysis_timer.Stop();
		DrainAnalysis();
		if (analysis_timer.IsRunning()) {
			event.RequestMore();
		}
	});
	middle_seek_timer.Bind(wxEVT_TIMER, &AudioDisplay::OnMiddleSeekTimer, this);
}

AudioDisplay::~AudioDisplay()
{
	DetachAnalysis();
	CancelMiddleSeekPreview();
}

void AudioDisplay::ScrollBy(int pixel_amount)
{
	ScrollPixelToLeft(scroll_target + pixel_amount);
}

void AudioDisplay::ScrollBy(int pixel_amount, int mouse_x)
{
	ScrollPixelToLeft(scroll_target + pixel_amount);
	UpdateTrackCursorFromMouse(mouse_x);
}

void AudioDisplay::ScrollPixelToLeft(int pixel_position)
{
	perf_trace::AudioUiDurationScope trace("audio_display.scroll");
	const wxSize client_size = GetClientSize();
	const int client_width = client_size.GetWidth();

	const int previous = scroll_target;
	scroll_target = std::clamp(pixel_position, 0, std::max(0, pixel_audio_width - client_width));
	const int delta = scroll_target - previous;
	if (delta) request.direction = delta < 0 ? -1 : 1;
	const auto serial = analysis_serial;
	const bool defer = analysis && request.spectrum && request.pixel_ms == ms_per_pixel &&
		scroll_target != scroll_left && !reveal && IsShownOnScreen() &&
		provider->GetDecodedSamples() == provider->GetNumSamples();
	// A thumb drag can cross a whole viewport between two events. Finish
	// one frame and retain only the latest destination so that input faster
	// than analysis cannot continuously cancel every visible update.
	if (defer && staged_left != scroll_left) {
		trace.SetDetails(std::abs(delta), 0);
		return;
	}
	RequestAnalysis();
	// Keep the old timeline, markers and hit testing together until the new
	// spectrum is drawable. A coalesced, already completed view won't notify again.
	bool scrolled = false;
	if (!defer || last_missing_bitmap < 0 || serial == analysis_serial)
		scrolled = PresentScroll();
	trace.SetDetails(std::abs(delta), scrolled ? 1 : 0);
}

void AudioDisplay::FinishScrollDrag() {
	// Motion must let a frame finish. On release the last target can safely
	// supersede an intermediate frame without starving visible updates.
	if (staged_left == scroll_left || staged_left == scroll_target) {
		return;
	}
	RequestAnalysis();
	if (last_missing_bitmap < 0) {
		PresentScroll();
	}
}

bool AudioDisplay::PresentScroll()
{
	const int client_width = GetClientSize().GetWidth();
	const int old_scroll_left = scroll_left;
	scroll_left = staged_left;
	scrollbar->SetPosition(scroll_left);
	timeline->SetPosition(scroll_left);

	const int scroll_delta = scroll_left - old_scroll_left;
	visible_marker_rects_precise = UpdateVisibleMarkerRectsForScroll(old_scroll_left, scroll_delta, client_width);

	const wxRect audio_bounds(0, audio_top, client_width, audio_height);
	bool const used_scroll_window = scroll_delta != 0
		&& audio_bounds.GetWidth() > 0
		&& audio_bounds.GetHeight() > 0
		&& scroll_delta > -audio_bounds.GetWidth()
		&& scroll_delta < audio_bounds.GetWidth()
		&& track_cursor_label.empty()
		&& !audio_renderer->HasPendingBitmaps();
	if (used_scroll_window)
	{
		ScrollWindow(-scroll_delta, 0, &audio_bounds);
		if (scroll_delta > 0)
			RefreshRect(wxRect(audio_bounds.GetRight() - scroll_delta + 1, audio_top, scroll_delta, audio_height), false);
		else
			RefreshRect(wxRect(audio_bounds.GetLeft(), audio_top, -scroll_delta, audio_height), false);
		RefreshRect(timeline->GetBounds(), false);
		RefreshRect(scrollbar->GetBounds(), false);
	}
	else
	{
		Refresh();
	}
	return used_scroll_window;
}

void AudioDisplay::ScrollToTime(int time_ms)
{
	ScrollPixelToLeft(aegisub::audio::CenteredScrollLeft(
		time_ms, GetClientRect().GetWidth(), ms_per_pixel));
}

void AudioDisplay::ScrollTimeRangeInView(const TimeRange &range)
{
	int client_width = GetClientRect().GetWidth();
	int range_begin = AbsoluteXFromTime(range.begin());
	int range_end = AbsoluteXFromTime(range.end());
	int range_len = range_end - range_begin;

	// Remove 5 % from each side of the client area.
	int leftadjust = client_width / 20;
	int client_left = scroll_target + leftadjust;
	client_width = client_width * 9 / 10;

	// Is everything already in view?
	if (range_begin >= client_left && range_end <= client_left+client_width)
		return;

	// The entire range can fit inside the view, center it
	if (range_len < client_width)
	{
		ScrollPixelToLeft(range_begin - (client_width-range_len)/2 - leftadjust);
	}

	// Range doesn't fit in view and we're viewing a middle part of it, just leave it alone
	else if (range_begin < client_left && range_end > client_left+client_width)
	{
		// nothing
	}

	// Right edge is in view, scroll it as far to the right as possible
	else if (range_end >= client_left && range_end < client_left+client_width)
	{
		ScrollPixelToLeft(range_end - client_width - leftadjust);
	}

	// Nothing is in view or the left edge is in view, scroll left edge as far to the left as possible
	else
	{
		ScrollPixelToLeft(range_begin - leftadjust);
	}
}

void AudioDisplay::SetZoomLevel(int new_zoom_level)
{
	zoom_level = new_zoom_level;

	const int factor = GetZoomLevelFactor(zoom_level);
	const int base_pixels_per_second = 50; /// @todo Make this customisable
	const double base_ms_per_pixel = 1000.0 / base_pixels_per_second;
	const double new_ms_per_pixel = 100.0 * base_ms_per_pixel / factor;

	if (ms_per_pixel == new_ms_per_pixel) return;

	int client_width = GetClientSize().GetWidth();
	double cursor_pos = track_cursor_pos >= 0 ? track_cursor_pos - scroll_left : client_width / 2.0;
	double cursor_time = (scroll_target + cursor_pos) * ms_per_pixel;

	ms_per_pixel = new_ms_per_pixel;
	pixel_audio_width = provider ? static_cast<int>(std::clamp<size_t>(GetAudioDisplayBlockCount(
		provider->GetNumSamples(), provider->GetSampleRate(), ms_per_pixel, 1), 1, std::numeric_limits<int>::max())) : 1;

	audio_renderer->SetMillisecondsPerPixel(ms_per_pixel);
	scrollbar->ChangeLengths(pixel_audio_width, client_width);
	timeline->ChangeZoom(ms_per_pixel);

	ScrollPixelToLeft(AbsoluteXFromTime(cursor_time) - cursor_pos);
	if (track_cursor_pos >= 0)
		track_cursor_pos = AbsoluteXFromTime(cursor_time);
	Refresh();
}

int AudioDisplay::GetZoomLevelFactor(int level)
{
	int factor = 100;

	if (level > 0)
	{
		factor += 25 * level;
	}
	else if (level < 0)
	{
		if (level >= -5)
			factor += 10 * level;
		else if (level >= -11)
			factor = 50 + (level+5) * 5;
		else
			factor = 20 + level + 11;
		if (factor <= 0)
			factor = 1;
	}

	return factor;
}

void AudioDisplay::SetAmplitudeScale(float scale)
{
	audio_renderer->SetAmplitudeScale(scale);
	Refresh();
}

namespace {
unsigned AvailableProcessors() {
#ifdef _WIN32
	DWORD_PTR process = 0, system = 0;
	if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system))
		return std::popcount(process);
	return 0;
#else
	return std::thread::hardware_concurrency();
#endif
}

int SpectrumThreads() {
	auto const setting = OPT_GET("Audio/Renderer/Spectrum/Threads")->GetInt();
	return SpectrumThreadLimit(setting, setting == 0 ? AvailableProcessors() : 0);
}
}

void AudioDisplay::UpdateSpectrumThreads() {
	if (!request.spectrum) return;
	request.spectrum_threads = SpectrumThreads();
	RequestAnalysis();
}

void AudioDisplay::ReloadRenderingSettings()
{
	std::string colour_scheme_name;

	request.spectrum = OPT_GET("Audio/Spectrum")->GetBool();
	request.spectrum_threads = request.spectrum ? SpectrumThreads() : 1;
	if (request.spectrum)
	{
		colour_scheme_name = aegisub::theme::Themes().Current().audio.Scheme(OPT_GET("Colour/Audio Display/Spectrum")->GetString());
		auto audio_spectrum_renderer = agi::make_unique<AudioSpectrumRenderer>(colour_scheme_name);

		int64_t spectrum_quality = OPT_GET("Audio/Renderer/Spectrum/Quality")->GetInt();
#if defined(WITH_PFFFT) || defined(WITH_FFTW3)
		// Fast FFT backends can afford to upgrade quality by two levels
		spectrum_quality += 2;
#endif
		spectrum_quality = mid<int64_t>(0, spectrum_quality, 5);

		// Quality indexes:        0  1  2  3   4   5
		int spectrum_width[]    = {8, 9, 9, 9, 10, 11};
		int spectrum_distance[] = {8, 8, 7, 6,  6,  5};

		request.size = spectrum_width[spectrum_quality];
		request.distance = spectrum_distance[spectrum_quality];
		request.format = static_cast<AudioSpectrumInputFormat>(mid<int>(0, OPT_GET("Audio/Renderer/Spectrum/Input Format")->GetInt(), 1));
		request.mix = static_cast<AudioSpectrumMonoMixMode>(mid<int>(0, OPT_GET("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt(), 2));
		audio_spectrum_renderer->SetResolution(request.size, request.distance);
		audio_spectrum_renderer->SetInputFormat(request.format);
		audio_spectrum_renderer->SetComputationMode(static_cast<AudioSpectrumComputationMode>(
			mid<int>(0, OPT_GET("Audio/Renderer/Spectrum/Computation Mode")->GetInt(), 1)));
		audio_spectrum_renderer->SetFrequencyCurvePreset(
			OPT_GET("Audio/Renderer/Spectrum/FreqCurve")->GetInt());
		audio_spectrum_renderer->SetMonoMixMode(request.mix);

		audio_renderer_provider = std::move(audio_spectrum_renderer);
	}
	else
	{
		colour_scheme_name = aegisub::theme::Themes().Current().audio.Scheme(OPT_GET("Colour/Audio Display/Waveform")->GetString());
		audio_renderer_provider = agi::make_unique<AudioWaveformRenderer>(colour_scheme_name);
	}

	audio_renderer->SetRenderer(audio_renderer_provider.get());
	UpdateAnalysisBudget();
	scrollbar->SetColourScheme(colour_scheme_name);
	timeline->SetColourScheme(colour_scheme_name);
	RequestAnalysis();
	if (scroll_target != scroll_left) PresentScroll();

	Refresh();
}

void AudioDisplay::ReloadSpectrumRenderingSettings()
{
	// Rebuild the spectrum renderer rather than mutating the live instance in place.
	// CH menu toggles can flip sample path, mono aggregation, and cache topology together,
	// so swapping in a fresh renderer avoids transient reuse of stale internal cache state.
	ReloadRenderingSettings();
}

struct AudioDisplay::AnalysisQueue {
	struct Tile {
		int first, count;
		std::shared_ptr<AudioSpectrumRenderer::Rasterizer const> rasterizer;
		std::array<std::vector<unsigned char>, AudioStyle_MAX> pixels;
		size_t bytes = 0;
	};
	std::mutex mutex;
	std::deque<Tile> tiles;
	uint64_t serial = 0;
	size_t bytes = 0, limit = 0;
	bool posted = false;
	std::shared_ptr<AudioSpectrumRenderer::Rasterizer const> rasterizer;
	std::vector<unsigned> styles;
	int origin = 0;

	// Keep FFT and UI work in parallel. Spend worker time on coloring only
	// when the UI still has another tile to upload.
	bool Push(AudioAnalysisSession& session, uint64_t id, int first, int count) {
		constexpr int width = AudioAnalysisBlock::width;
		std::unique_lock lock(mutex);
		if (id != serial) {
			return false;
		}
		Tile tile{.first = first, .count = count};
		auto const mask = rasterizer && !tiles.empty() ? styles[(first - origin) / width] : 0U;
		auto const cost = mask == 0 ? 0 : static_cast<size_t>(rasterizer->Height()) * width * 3 * std::popcount(mask);
		if (cost != 0 && bytes + cost <= limit) {
			// Pin under the same lock as Submit. The next view may use
			// a different FFT size at the same column.
			auto const block = session.TryAcquire(first, count, false);
			if (block.status == AudioAnalysisStatus::Ready) {
				tile.rasterizer = rasterizer;
				lock.unlock();
				for (unsigned style = 0; style < AudioStyle_MAX; ++style) {
					if ((mask & (1U << style)) != 0) {
						tile.pixels[style] = tile.rasterizer->Render(block, static_cast<AudioRenderingStyle>(style));
					}
				}
				lock.lock();
				if (id != serial) {
					return false;
				}
				if (bytes + cost <= limit) {
					tile.bytes = cost;
					bytes += cost;
				}
				else {
					tile.pixels = {};
				}
			}
		}
		tiles.push_back(std::move(tile));
		return !std::exchange(posted, true);
	}
};

void AudioDisplay::DetachAnalysis() {
	analysis_timer.Stop();
	analysis_ready.reset();
	if (auto queue = std::move(analysis_queue)) {
		// A replacement display can submit a different FFT size to this
		// same session while our final worker notification is still running.
		std::scoped_lock lock(queue->mutex);
		queue->serial = 0;
		analysis->Detach();
	}
}

void AudioDisplay::UpdateAnalysisBudget() {
	auto const mib = std::max<int64_t>(0, OPT_GET("Audio/Renderer/Spectrum/Memory Max")->GetInt());
	auto const bytes = static_cast<size_t>(mib) * 1024 * 1024;
	size_t reserve = 0;
	if (analysis_queue) {
		std::scoped_lock lock(analysis_queue->mutex);
		if (request.spectrum) {
			reserve = std::min<size_t>(bytes / 32, 1U << 20);
		}
		analysis_queue->limit = reserve;
		if (analysis_queue->bytes > reserve) {
			for (auto& tile : analysis_queue->tiles) {
				tile.pixels = {};
				tile.bytes = 0;
			}
			analysis_queue->bytes = 0;
		}
	}
	audio_renderer->SetCacheMaxSize(bytes, reserve);
}

namespace {
// Clip in absolute pixels so cache hints, staging and painting agree on the
// styles needed by a tile straddling a selection or a viewport edge.
template<class F>
void ForEachAudioStyle(std::vector<std::pair<int, int>> const& ranges, double pixel_ms, int first, int end, F visit) {
	auto it = std::upper_bound(ranges.begin(), ranges.end(), first,
		[pixel_ms](int x, auto const& range) { return x < static_cast<int>(range.first / pixel_ms); });
	if (it != ranges.begin()) --it;
	while (it != ranges.end() && first < end) {
		auto const style = static_cast<AudioRenderingStyle>(it->second);
		int const next = ++it == ranges.end() ? end : std::min(end, static_cast<int>(it->first / pixel_ms));
		if (first < next) visit(first, next, style);
		first = next;
	}
}
}

void AudioDisplay::RequestAnalysis() {
	staged_left = scroll_target;
	last_missing_bitmap = -1;
	if (!analysis || !analysis_ready || !provider || ms_per_pixel <= 0) return;
	// A timing controller can scroll during source notification, before our
	// OnAudioOpen replaces the stopped session and requests the new view.
	if (analysis != context->GetCore().project->AudioAnalysis()) {
		return;
	}
	int const visible = GetClientSize().GetWidth();
	if (visible <= 0) return;
	constexpr int width = AudioRenderer::cache_bitmap_width;
	// For small pans the worker can prepare the leading tile while the
	// current view is painted. A large jump is unlikely to use its neighbors.
	int const delta = scroll_target - scroll_left;
	request.prefetch = request.spectrum && request.pixel_ms == ms_per_pixel && delta != 0 && std::abs(delta) <= 2 * width;
	request.first = scroll_target - scroll_target % width;
	auto const end = static_cast<int64_t>(scroll_target) + visible + width - 1;
	request.count = static_cast<int>(std::min<int64_t>(pixel_audio_width, end - end % width) - request.first);
	if (request.count <= 0) return;
	audio_renderer->SetAnalysisViewport(request.first, request.count);
	std::vector<bool> cached;
	std::shared_ptr<AudioSpectrumRenderer::Rasterizer const> rasterizer;
	std::vector<unsigned> styles;
	auto const tiles = (request.count + width - 1) / width;
	request.pixel_ms = ms_per_pixel;
	request.zoom_factor = GetZoomLevelFactor(zoom_level);
	// For multi-window columns FFT is already the limiting stage. Putting
	// RGB on the same worker would delay the next tile's analysis.
	if (request.spectrum && audio_height > 0 && !style_ranges.empty() && !reveal &&
		request.SpectrumWindowsPerColumn(provider->GetSampleRate()) == 1) {
		auto& spectrum = static_cast<AudioSpectrumRenderer&>(*audio_renderer_provider);
		rasterizer = spectrum.GetRasterizer(audio_height);
		styles.resize(tiles);
	}
	if (!style_ranges.empty() && !reveal && IsShownOnScreen()) {
		cached.assign(tiles, true);
	}
	if (!cached.empty() || rasterizer) {
		ForEachAudioStyle(style_ranges, ms_per_pixel, scroll_target, std::min(pixel_audio_width, scroll_target + visible),
			[&](int first, int last, AudioRenderingStyle style) {
				for (int i = first / width; i <= (last - 1) / width; ++i) {
					auto const offset = i - (request.first / width);
					if (!cached.empty()) {
						if (audio_renderer->TouchBitmap(i, style)) {
							continue;
						}
						cached[offset] = false;
						last_missing_bitmap = i;
					}
					if (rasterizer) {
						styles[offset] |= 1U << style;
					}
				}
			});
	}
	// The session joins this worker before releasing the source. Only the
	// UI thread locks the weak window callback or touches native bitmaps.
	auto queue = analysis_queue;
	std::weak_ptr<std::function<void()>> weak = analysis_ready;
	AudioAnalysisSession::Ready ready = [queue, weak, session = analysis](uint64_t serial, int first, int count) {
		if (queue->Push(*session, serial, first, count)) {
			wxTheApp->CallAfter([weak] {
				if (auto callback = weak.lock()) {
					(*callback)();
				}
			});
		}
	};
	std::scoped_lock lock(queue->mutex);
	queue->rasterizer = std::move(rasterizer);
	queue->styles = std::move(styles);
	queue->origin = request.first;
	analysis_serial = analysis->Submit(request, std::move(ready), std::move(cached));
	if (queue->serial != analysis_serial) {
		queue->serial = analysis_serial;
		queue->tiles.clear();
		queue->bytes = 0;
	}
}

void AudioDisplay::DrainAnalysis() {
	auto queue = analysis_queue;
	if (!queue) {
		return;
	}
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3);
	for (;;) {
		std::unique_lock lock(queue->mutex);
		if (queue->tiles.empty()) {
			queue->posted = false;
			return;
		}
		auto tile = std::move(queue->tiles.front());
		queue->tiles.pop_front();
		queue->bytes -= tile.bytes;
		auto const serial = queue->serial;
		lock.unlock();
		if (tile.rasterizer && request.spectrum && request.pixel_ms == ms_per_pixel && audio_height > 0 &&
			tile.rasterizer == static_cast<AudioSpectrumRenderer&>(*audio_renderer_provider).GetRasterizer(audio_height)) {
			for (int style = 0; style < AudioStyle_MAX; ++style) {
				if (!tile.pixels[style].empty()) {
					static_cast<void>(audio_renderer->PrepareBitmap(tile.first / AudioAnalysisBlock::width,
						static_cast<AudioRenderingStyle>(style), tile.pixels[style]));
				}
			}
		}
		OnAnalysisReady(serial, tile.first, tile.count);
		if (queue != analysis_queue) {
			return;
		}
		if (std::chrono::steady_clock::now() >= deadline) {
			// CallAfter can run again in the same dispatch. Yield to mouse
			// events before resuming a backlog of bitmap uploads.
			std::scoped_lock guard(queue->mutex);
			if (queue->tiles.empty()) {
				queue->posted = false;
			}
			else if (!analysis_timer.StartOnce(1)) {
				CallAfter(&AudioDisplay::DrainAnalysis);
			}
			return;
		}
	}
}

void AudioDisplay::OnAnalysisReady(uint64_t serial, int first, int count) {
	if (serial != analysis_serial || !analysis) return;
	auto const pending = analysis->PendingPresentation(serial, first, count);
	auto const end = first + count;
	if (staged_left != scroll_left) {
		constexpr int width = AudioRenderer::cache_bitmap_width;
		bool ready = true;
		ForEachAudioStyle(style_ranges, ms_per_pixel, std::max(first, staged_left),
			std::min(end, staged_left + GetClientSize().GetWidth()), [&](int begin, int last, AudioRenderingStyle style) {
				for (int i = begin / width; ready && i <= (last - 1) / width; ++i)
					ready = audio_renderer->PrepareBitmap(i, style);
			});
		// A tiny budget or a failed read must still allow progressive painting.
		if (!ready || (end - 1) / width >= last_missing_bitmap) {
			PresentScroll();
			if (track_cursor_pos >= 0) UpdateTrackCursorFromCurrentMouse();
		}
		bool const advance = staged_left == scroll_left && scroll_target != scroll_left;
		// Start the next analysis while the complete frame is painted.
		// DrainAnalysis yields before processing the accumulated uploads.
		if (advance && ready && !pending) {
			ScrollPixelToLeft(scroll_target);
			Update();
			return;
		}
		if (advance || (pending && !ready)) Update();
		if (analysis && serial == analysis_serial) {
			if (pending) analysis->Presented(serial, *pending);
			if (advance) ScrollPixelToLeft(scroll_target);
		}
		return;
	}
	int dirty_start = -1;
	auto flush = [&](int right) {
		if (dirty_start < 0) return;
		auto const dirty = AudioDisplayInvalidationPlanner::LoadDirtyRect(dirty_start, right,
			scroll_left, GetClientSize().GetWidth(), audio_top, audio_height);
		if (!dirty.IsEmpty()) RefreshRect(wxRect(dirty.x, dirty.y, dirty.width, dirty.height), false);
		dirty_start = -1;
	};
	for (int x = first; x < end; x += AudioAnalysisBlock::width) {
		if (reveal && audio_renderer->PinFirstBitmap(x))
			std::exchange(reveal, {})();
		if (!audio_renderer->ConsumePending(x)) flush(x);
		else if (dirty_start < 0) dirty_start = x;
	}
	flush(end);
	if (pending) {
		Update();
		if (analysis && serial == analysis_serial) analysis->Presented(serial, *pending);
	}
}

void AudioDisplay::RevealWhenReady(std::function<void()> callback) {
	if (!analysis || !request.count || !provider || provider->GetNumSamples() == 0) {
		callback();
		return;
	}
	reveal = std::move(callback);
	OnAnalysisReady(analysis_serial, request.first, std::min(request.count, AudioAnalysisBlock::width));
}

void AudioDisplay::OnLoadTimer(wxTimerEvent&)
{
	using namespace std::chrono;
	if (provider == nullptr) {
		return;
	}

	const auto decoded = provider->GetDecodedSamples();
	const auto total = provider->GetNumSamples();
	const int old_marker = scrollbar->GetLoadMarkerX(audio_load_progress);
	if (analysis) analysis->UpdateDecoded(analysis->Epoch(), decoded);
	if (decoded >= total) {
		load_timer.Stop();
		audio_load_progress = 0.0;
	}
	else {
		const auto elapsed = duration_cast<milliseconds>(steady_clock::now() - audio_load_start_time).count();
		if (elapsed > 0 && decoded != last_sample_decoded) {
			const double speed = static_cast<double>(decoded) / elapsed;
			audio_load_speed = (audio_load_speed + speed) / 2;
		}
		// During a stall the estimate can catch up to the decoder, but must not pass it.
		const double estimated = std::min<double>(decoded, elapsed * audio_load_speed);
		audio_load_progress = std::max(audio_load_progress, estimated / total);
	}

	// Both endpoints must use the current zoom and renderer, even after an offscreen update.
	if (!analysis && decoded > last_sample_decoded) {
		auto const dirty = AudioDisplayInvalidationPlanner::LoadDirtyRect(
			audio_renderer->GetRenderReadyColumns(last_sample_decoded), audio_renderer->GetRenderReadyColumns(decoded),
			scroll_left, GetClientSize().GetWidth(), audio_top, audio_height);
		if (!dirty.IsEmpty())
			RefreshRect(wxRect(dirty.x, dirty.y, dirty.width, dirty.height), false);
	}
	if (old_marker != scrollbar->GetLoadMarkerX(audio_load_progress)) {
		RefreshRect(scrollbar->GetBounds(), false);
	}
	last_sample_decoded = decoded;
}

void AudioDisplay::OnPaint(wxPaintEvent&)
{
	if (!audio_renderer_provider || !provider) return;
	{
		perf_trace::AudioUiDurationScope trace("audio_display.paint");
		wxAutoBufferedPaintDC dc(this);

		wxRect audio_bounds(0, audio_top, GetClientSize().GetWidth(), audio_height);
		bool redraw_scrollbar = false;
		bool redraw_timeline = false;
		int region_count = 0;
		int audio_region_count = 0;
		bool has_prefetch_range = false;
		int prefetch_first = 0;
		int prefetch_last = 0;

		for (wxRegionIterator region(GetUpdateRegion()); region; ++region)
		{
			++region_count;
			wxRect updrect = region.GetRect();

			redraw_scrollbar |= scrollbar->GetBounds().Intersects(updrect);
			redraw_timeline |= timeline->GetBounds().Intersects(updrect);

			if (audio_bounds.Intersects(updrect))
			{
				++audio_region_count;
				wxRect audio_update = updrect;
				audio_update.Intersect(audio_bounds);
				if (!has_prefetch_range) {
					has_prefetch_range = true;
					prefetch_first = audio_update.GetLeft();
					prefetch_last = audio_update.GetRight() + 1;
				}
				else {
					prefetch_first = std::min(prefetch_first, audio_update.GetLeft());
					prefetch_last = std::max(prefetch_last, audio_update.GetRight() + 1);
				}
				PaintAudio(dc, updrect);
			}
		}

		// The paint DC clips to the entire update region. Drawing overlays per
		// rectangle can blend the same glyph twice or reorder overlapping feet.
		if (has_prefetch_range) {
			TimeRange const updtime(
				std::max(0, TimeFromRelativeX(prefetch_first - foot_size)),
				std::max(0, TimeFromRelativeX(prefetch_last + foot_size)));
			PaintMarkers(dc, updtime);
			PaintLabels(dc, updtime);
		}

		if (track_cursor_pos >= 0)
			PaintTrackCursor(dc);

		if (redraw_scrollbar)
			scrollbar->Paint(dc, HasFocus(), audio_load_progress);
		if (redraw_timeline)
			timeline->Paint(dc);
		if (has_prefetch_range && prefetch_last > prefetch_first)
			audio_renderer->Prefetch(prefetch_first + scroll_left, prefetch_last - prefetch_first);

		if (audio_region_count) audio_renderer->ReleaseFirstBitmap();
		trace.SetDetails(region_count, audio_region_count);
	}

	if (perf_trace::IsCategoryEnabled(perf_trace::Category::Audio)) {
		AudioRendererCacheMetrics metrics;
		if (audio_renderer->GetCacheMetrics(metrics)) {
			perf_trace::AudioDisplaySnapshot snapshot;
			snapshot.renderer_name = "wx";
			snapshot.content_kind = metrics.content_kind == AudioRendererContentKind::Spectrum
				? "spectrum" : "waveform";
			snapshot.frame_id = ++perf_trace_frame_id;
			snapshot.analysis_generation = metrics.generation;
			snapshot.content_scale = std::max(
				1.0,
				static_cast<double>(GetContentScaleFactor()));
			snapshot.viewport_first_column = static_cast<std::uint64_t>(std::max(0, scroll_left));
			snapshot.viewport_column_count = static_cast<std::uint64_t>(std::max(0, GetClientSize().GetWidth()));
			snapshot.target_width = snapshot.viewport_column_count;
			snapshot.target_height = static_cast<std::uint64_t>(std::max(0, audio_height));
			snapshot.focused = HasFocus();
			snapshot.middle_seek_active = middle_seek_active;
			if (track_cursor_pos >= 0) {
				snapshot.cursor_source = controller->IsPlaying() ? "playback" : "mouse";
				snapshot.cursor_position_ms = TimeFromAbsoluteX(track_cursor_pos);
				snapshot.cursor_device_x = track_cursor_pos - scroll_left;
				snapshot.cursor_label_visible = !track_cursor_label.empty();
			}
			snapshot.swap_attempted = false;
			snapshot.bitmap_cache_hits = metrics.bitmap_cache_hits;
			snapshot.bitmap_cache_misses = metrics.bitmap_cache_misses;
			snapshot.source_cache_budget_bytes = metrics.cache_budget_bytes;
			snapshot.source_cache_bytes = metrics.cache_bytes;
			snapshot.source_cache_entries = metrics.cache_entries;
			snapshot.source_cache_hits = metrics.source_cache_hits;
			snapshot.source_cache_misses = metrics.source_cache_misses;
			snapshot.source_cache_visible_builds = metrics.visible_builds;
			snapshot.source_cache_visible_lock_contention = metrics.visible_lock_contention;
			snapshot.source_cache_prefetch_requests = metrics.prefetch_requests;
			snapshot.source_cache_prefetch_builds = metrics.prefetch_builds;
			snapshot.source_cache_prefetch_busy_skips = metrics.prefetch_busy_skips;
			snapshot.source_cache_stale_drops = metrics.stale_drops;
			snapshot.source_cache_evictions = metrics.evictions;
			snapshot.source_cache_prefetch_enabled = metrics.prefetch_enabled;
			perf_trace::ObserveAudioDisplaySnapshot(snapshot);
		}
	}
}

void AudioDisplay::PaintAudio(wxDC &dc, const wxRect updrect)
{
	perf_trace::AudioUiDurationScope trace("audio_display.paint_audio");
	int rendered_segment_count = 0;
	ForEachAudioStyle(style_ranges, ms_per_pixel, scroll_left + updrect.x, scroll_left + updrect.x + updrect.width,
		[&](int first, int end, AudioRenderingStyle style) {
			++rendered_segment_count;
			audio_renderer->Render(dc, wxPoint(first - scroll_left, audio_top), first, end - first, style);
		});
	trace.SetDetails(updrect.width, rendered_segment_count);
}

#ifdef __WXMSW__
namespace {
// wxMSW uses a geometric pen for dots. On a pixel-aligned vertical line
// PS_ALTERNATE gives the same one-on, one-off pattern without stroking a path.
bool DrawDottedMarker(wxDC& dc, wxPen const& pen, int x, int top, int height) {
	if (pen.GetStyle() != wxPENSTYLE_DOT || pen.GetWidth() != 1 || pen.GetQuality() == wxPEN_QUALITY_LOW ||
		pen.GetCap() != wxCAP_ROUND || dc.GetMapMode() != wxMM_TEXT || dc.GetLogicalFunction() != wxCOPY) {
		return false;
	}
	auto hdc = static_cast<HDC>(dc.GetHDC());
	if (!hdc || GetGraphicsMode(hdc) != GM_COMPATIBLE || GetMapMode(hdc) != MM_TEXT) {
		return false;
	}

	LOGBRUSH const brush{.lbStyle = BS_SOLID, .lbColor = pen.GetColour().GetPixel(), .lbHatch = 0};
	auto dots = ExtCreatePen(PS_COSMETIC | PS_ALTERNATE, 1, &brush, 0, nullptr);
	if (!dots) {
		return false;
	}
	auto cleanup = agi::make_scope_exit([dots] { DeleteObject(dots); });
	auto previous = SelectObject(hdc, dots);
	if (!previous) {
		return false;
	}
	auto restore_pen = agi::make_scope_exit([=] { SelectObject(hdc, previous); });
	int const mode = SetBkMode(hdc, TRANSPARENT);
	if (!mode) {
		return false;
	}
	auto restore_mode = agi::make_scope_exit([=] { SetBkMode(hdc, mode); });
	POINT const line[] = {{.x = x, .y = top}, {.x = x, .y = top + height}};
	return Polyline(hdc, line, 2) != 0;
}
}
#endif

void AudioDisplay::PaintMarkers(wxDC &dc, TimeRange updtime)
{
	if (!controller->GetTimingController() || !controller->GetTimingController()->IsSubtitleRowBindingReady()) return;
	AudioMarkerVector markers;
	controller->GetTimingController()->GetMarkers(updtime, markers);
	if (markers.empty()) return;
	auto const pixels = AggregateAudioMarkersByPixel(
		markers,
		-foot_size,
		GetClientSize().GetWidth() + foot_size,
		[this](AudioMarker const& marker) { return RelativeXFromTime(marker.GetPosition()); });

	wxDCPenChanger pen_retainer(dc, wxPen());
	wxDCBrushChanger brush_retainer(dc, wxBrush());
	for (auto const& pixel : pixels)
	{
		auto const *marker = pixel.marker;
		int marker_x = pixel.x;

		auto const pen = marker->GetStyle();
#ifdef __WXMSW__
		if (pixel.feet == AudioMarker::Feet_None && DrawDottedMarker(dc, pen, marker_x, audio_top, audio_height)) {
			continue;
		}
#endif
		dc.SetPen(pen);
		dc.DrawLine(marker_x, audio_top, marker_x, audio_top+audio_height);

		if (pixel.feet == AudioMarker::Feet_None) continue;

		dc.SetPen(*wxTRANSPARENT_PEN);

		if (pixel.left_foot_marker) {
			dc.SetBrush(wxBrush(pixel.left_foot_marker->GetStyle().GetColour()));
			PaintFoot(dc, marker_x, -1);
		}
		if (pixel.right_foot_marker) {
			dc.SetBrush(wxBrush(pixel.right_foot_marker->GetStyle().GetColour()));
			PaintFoot(dc, marker_x, 1);
		}
	}
}

void AudioDisplay::PaintFoot(wxDC &dc, int marker_x, int dir)
{
	wxPoint foot_top[3] = { wxPoint(foot_size * dir, 0), wxPoint(0, 0), wxPoint(0, foot_size) };
	wxPoint foot_bot[3] = { wxPoint(foot_size * dir, 0), wxPoint(0, -foot_size), wxPoint(0, 0) };
	dc.DrawPolygon(3, foot_top, marker_x, audio_top);
	dc.DrawPolygon(3, foot_bot, marker_x, audio_top+audio_height);
}

void AudioDisplay::PaintLabels(wxDC &dc, TimeRange updtime)
{
	if (!controller->GetTimingController() || !controller->GetTimingController()->IsSubtitleRowBindingReady()) return;
	std::vector<AudioLabelProvider::AudioLabel> labels;
	controller->GetTimingController()->GetLabels(updtime, labels);
	if (labels.empty()) return;

	wxDCFontChanger fc(dc);
	wxFont font = dc.GetFont();
	font.SetWeight(wxFONTWEIGHT_BOLD);
	fc.Set(font);
	dc.SetTextForeground(to_wx(aegisub::theme::Themes().Current().audio.label));
	for (auto const& label : labels)
	{
		wxSize extent = dc.GetTextExtent(label.text);
		int left = RelativeXFromTime(label.range.begin());
		int width = AbsoluteXFromTime(label.range.length());

		// If it doesn't fit, truncate
		if (width < extent.GetWidth())
		{
			dc.SetClippingRegion(left, audio_top + 4, width, extent.GetHeight());
			dc.DrawText(label.text, left, audio_top + 4);
			dc.DestroyClippingRegion();
		}
		// Otherwise center in the range
		else
		{
			dc.DrawText(label.text, left + (width - extent.GetWidth()) / 2, audio_top + 4);
		}
	}
}

void AudioDisplay::PaintTrackCursor(wxDC &dc) {
	wxDCPenChanger penchanger(dc, wxPen(to_wx(aegisub::theme::Themes().Current().audio.label)));
	dc.DrawLine(track_cursor_pos-scroll_left, audio_top, track_cursor_pos-scroll_left, audio_top+audio_height);

	if (track_cursor_label.empty()) return;

	wxDCFontChanger fc(dc);
	wxFont font = dc.GetFont();
	wxString face_name = FontFace("Audio/Track Cursor");
	if (!face_name.empty())
		font.SetFaceName(face_name);
	font.SetWeight(wxFONTWEIGHT_BOLD);
	fc.Set(font);

	auto const extent = dc.GetTextExtent(track_cursor_label);
	auto const bounds = AudioDisplayInvalidationPlanner::TrackCursorLabelRect(
		track_cursor_pos - scroll_left, GetClientSize().x, audio_top, extent.x, extent.y);
	wxPoint const label_pos(bounds.x + 2, bounds.y + 2);

	int old_bg_mode = dc.GetBackgroundMode();
	dc.SetBackgroundMode(wxTRANSPARENT);

	// Draw border
	dc.SetTextForeground(to_wx(aegisub::theme::Themes().Current().audio.outline));
	dc.DrawText(track_cursor_label, label_pos.x+1, label_pos.y+1);
	dc.DrawText(track_cursor_label, label_pos.x+1, label_pos.y-1);
	dc.DrawText(track_cursor_label, label_pos.x-1, label_pos.y+1);
	dc.DrawText(track_cursor_label, label_pos.x-1, label_pos.y-1);

	// Draw fill
	dc.SetTextForeground(to_wx(aegisub::theme::Themes().Current().audio.label));
	dc.DrawText(track_cursor_label, label_pos.x, label_pos.y);
	dc.SetBackgroundMode(old_bg_mode);

	wxRect const actual(bounds.x, bounds.y, bounds.width, bounds.height);
	if (track_cursor_label_rect != actual) {
		track_cursor_label_rect = actual;
		RefreshRect(actual, false);
	}
}

TimeRange AudioDisplay::VisibleTimeRange() const
{
	return TimeRange(
		std::max(0, TimeFromRelativeX(-foot_size)),
		std::max(0, TimeFromRelativeX(GetClientSize().GetWidth() + foot_size)));
}

TimeRange AudioDisplay::TimeRangeFromAbsolutePixels(int left, int right) const
{
	left = std::max(0, left);
	right = std::max(left, right);
	return TimeRange(TimeFromAbsoluteX(left), TimeFromAbsoluteX(right));
}

bool AudioDisplay::HasLabels(TimeRange const& range) const
{
	if (!controller->GetTimingController() || !controller->GetTimingController()->IsSubtitleRowBindingReady() || audio_height <= 0)
		return false;
	std::vector<AudioLabelProvider::AudioLabel> labels;
	controller->GetTimingController()->GetLabels(range, labels);
	return !labels.empty();
}

bool AudioDisplay::HasVisibleLabels() const
{
	return HasLabels(VisibleTimeRange());
}

bool AudioDisplay::AppendMarkerRects(TimeRange const& range, std::vector<wxRect> &rects) const
{
	constexpr size_t max_marker_rects = 96;
	if (!controller->GetTimingController() || !controller->GetTimingController()->IsSubtitleRowBindingReady() || audio_height <= 0)
		return true;
	if (HasLabels(range))
		return false;

	AudioMarkerVector markers;
	controller->GetTimingController()->GetMarkers(range, markers);
	auto const pixels = AggregateAudioMarkersByPixel(
		markers,
		-foot_size,
		GetClientSize().GetWidth() + foot_size,
		[this](AudioMarker const& marker) { return RelativeXFromTime(marker.GetPosition()); });
	if (rects.size() + pixels.size() > max_marker_rects)
		return false;

	rects.reserve(rects.size() + pixels.size());
	for (auto const& pixel : pixels)
	{
		int const marker_x = pixel.x;
		int const pen_width = std::max(1, pixel.marker->GetStyle().GetWidth());
		int const left = marker_x - (pen_width + 1) / 2 - foot_size;
		int const width = pen_width + foot_size * 2 + 2;
		rects.emplace_back(left, audio_top, width, audio_height);
	}
	return true;
}

bool AudioDisplay::CaptureVisibleMarkerRects(std::vector<wxRect> &rects) const
{
	rects.clear();
	return AppendMarkerRects(VisibleTimeRange(), rects);
}

bool AudioDisplay::UpdateVisibleMarkerRectsForScroll(int old_scroll_left, int scroll_delta, int client_width)
{
	if (scroll_delta == 0)
		return CaptureVisibleMarkerRects(visible_marker_rects);
	if (!visible_marker_rects_precise || std::abs(scroll_delta) >= client_width)
		return CaptureVisibleMarkerRects(visible_marker_rects);

	for (auto &rect : visible_marker_rects)
		rect.Offset(-scroll_delta, 0);

	visible_marker_rects.erase(
		std::remove_if(visible_marker_rects.begin(), visible_marker_rects.end(), [client_width](wxRect const& rect) {
			return rect.GetRight() < 0 || rect.GetLeft() >= client_width;
		}),
		visible_marker_rects.end());

	if (scroll_delta > 0)
		return AppendMarkerRects(
			TimeRangeFromAbsolutePixels(old_scroll_left + client_width + foot_size, scroll_left + client_width + foot_size),
			visible_marker_rects);
	return AppendMarkerRects(
		TimeRangeFromAbsolutePixels(scroll_left - foot_size, old_scroll_left - foot_size),
		visible_marker_rects);
}

void AudioDisplay::RefreshChangedStyleRanges(std::vector<std::pair<int, int>> const& old_ranges, std::vector<std::pair<int, int>> const& new_ranges)
{
	constexpr size_t max_style_rects = 64;
	if (old_ranges.empty() || new_ranges.empty() || HasVisibleLabels()) {
		RefreshRect(wxRect(0, audio_top, GetClientSize().GetWidth(), audio_height), false);
		return;
	}

	const int client_width = GetClientSize().GetWidth();
	auto old_it = old_ranges.begin();
	auto new_it = new_ranges.begin();
	size_t refresh_count = 0;
	std::vector<wxRect> dirty_rects;

	while (old_it != old_ranges.end() && new_it != new_ranges.end())
	{
		const int next_old = old_it + 1 != old_ranges.end() ? (old_it + 1)->first : GetDuration();
		const int next_new = new_it + 1 != new_ranges.end() ? (new_it + 1)->first : GetDuration();
		const int begin_ms = std::max(old_it->first, new_it->first);
		const int end_ms = std::min(next_old, next_new);

		if (end_ms > begin_ms && old_it->second != new_it->second)
		{
			const int left = std::max(0, RelativeXFromTime(begin_ms) - foot_size);
			const int right = std::min(client_width, RelativeXFromTime(end_ms) + foot_size);
			if (right > left)
			{
				if (dirty_rects.empty() || left > dirty_rects.back().GetRight() + 1)
					dirty_rects.emplace_back(left, audio_top, right - left, audio_height);
				else
					dirty_rects.back().SetRight(std::max(dirty_rects.back().GetRight(), right - 1));

				if (++refresh_count > max_style_rects || dirty_rects.size() > max_style_rects) {
					RefreshRect(wxRect(0, audio_top, client_width, audio_height), false);
					return;
				}
			}
		}

		if (next_old <= end_ms)
			++old_it;
		if (next_new <= end_ms)
			++new_it;
	}

	for (auto const& rect : dirty_rects)
		RefreshRect(rect, false);
}

void AudioDisplay::RefreshVisibleMarkerRects(
	std::vector<wxRect> const& old_rects,
	bool old_precise,
	std::vector<wxRect> const& new_rects,
	bool new_precise)
{
	if (!old_precise || !new_precise) {
		RefreshRect(wxRect(0, audio_top, GetClientSize().GetWidth(), audio_height), false);
		return;
	}

	for (auto const& rect : old_rects)
		RefreshRect(rect, false);
	for (auto const& rect : new_rects)
		RefreshRect(rect, false);
}

void AudioDisplay::SetDraggedObject(AudioDisplayInteractionObject *new_obj)
{
	dragged_object = new_obj;

	if (dragged_object && !HasCapture())
		CaptureMouse();
	else if (!dragged_object && HasCapture())
		ReleaseMouse();

	if (!dragged_object)
		audio_marker.reset();
}

void AudioDisplay::SetTrackCursor(int new_pos, bool show_time)
{
	if (new_pos == track_cursor_pos) return;
	perf_trace::AudioUiDurationScope trace(
		"audio_display.cursor_update", 0, show_time ? 1 : 0);

	int old_pos = track_cursor_pos;
	track_cursor_pos = new_pos;

	for (int pos : {old_pos, new_pos}) {
		auto const line = AudioDisplayInvalidationPlanner::TrackCursorLineRect(pos, scroll_left, audio_top, audio_height);
		if (!line.IsEmpty()) {
			RefreshRect(wxRect(line.x, line.y, line.width, line.height), false);
		}
	}
	if (!track_cursor_label_rect.IsEmpty()) {
		RefreshRect(track_cursor_label_rect, false);
	}

	if (show_time)
	{
		agi::Time new_label_time = TimeFromAbsoluteX(track_cursor_pos);
		track_cursor_label = to_wx(new_label_time.GetAssFormatted());
		// Reuse the last size as a prediction only. Paint checks the actual DC.
		if (!track_cursor_label_rect.IsEmpty()) {
			auto const bounds = AudioDisplayInvalidationPlanner::TrackCursorLabelRect(
				new_pos - scroll_left, GetClientSize().x, audio_top, track_cursor_label_rect.width - 4, track_cursor_label_rect.height - 4);
			track_cursor_label_rect = wxRect(bounds.x, bounds.y, bounds.width, bounds.height);
			RefreshRect(track_cursor_label_rect, false);
		}
	}
	else
	{
		track_cursor_label_rect.SetSize(wxSize(0,0));
		track_cursor_label.Clear();
	}
}

void AudioDisplay::UpdateTrackCursorFromMouse(int mouse_x)
{
	if (!controller->IsPlaying())
		SetTrackCursor(scroll_left + mouse_x, OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool());
}

void AudioDisplay::UpdateTrackCursorFromCurrentMouse()
{
	wxPoint const mouse_pos = ScreenToClient(wxGetMousePosition());
	if (controller->IsPlaying() || !GetClientRect().Contains(mouse_pos))
		return;
	UpdateTrackCursorFromMouse(mouse_pos.x);
}

void AudioDisplay::RemoveTrackCursor()
{
	SetTrackCursor(-1, false);
}

void AudioDisplay::OnMouseEnter(wxMouseEvent&)
{
	if (OPT_GET("Audio/Auto/Focus")->GetBool())
		SetFocus();
}

void AudioDisplay::OnMouseLeave(wxMouseEvent&)
{
	if (middle_seek_active && !wxGetMouseState().MiddleIsDown())
		CancelMiddleSeekPreview();
	if (!controller->IsPlaying())
		RemoveTrackCursor();
}

void AudioDisplay::EmitMiddleSeekOutput(NavigationPreviewPolicy::Output const& output)
{
	auto core = context->GetCore();
	if (!core.videoController || !core.project->VideoProvider())
		return;

	int const frame = core.videoController->FrameAtTime(output.target, agi::vfr::EXACT);
	if (output.kind == NavigationPreviewPolicy::OutputKind::Commit) {
		perf_trace::TraceAudioMiddleSeek("commit", output.target, frame);
		core.videoController->CommitInteractiveSeekPreviewToTime(output.target, agi::vfr::EXACT);
	}
	else {
		perf_trace::TraceAudioMiddleSeek("preview", output.target, frame);
		core.videoController->PreviewToFrameLatest(frame);
	}
}

void AudioDisplay::ScheduleMiddleSeekTimer()
{
	if (!middle_seek_active) {
		if (middle_seek_timer.IsRunning())
			middle_seek_timer.Stop();
		return;
	}

	// Detect middle button release when the cursor is outside the window
	// (without mouse capture, MiddleUp events won't arrive in that case).
	if (!wxGetMouseState().MiddleIsDown()) {
		HandleMiddleSeekRelease(MiddleSeekTimeFromCurrentMouse());
		return;
	}

	auto next = middle_seek_preview_policy.NextPreviewTime();
	if (!next) {
		// No preview pending but seek is still active; keep polling for
		// release and for motion outside the window.
		if (!middle_seek_timer.IsRunning())
			middle_seek_timer.Start(33, true);
		return;
	}

	auto const now = NavigationPreviewPolicy::Clock::now();
	auto const remaining = *next > now
		? std::chrono::duration_cast<std::chrono::milliseconds>(*next - now).count()
		: 1;
	middle_seek_timer.Start(std::max(1, static_cast<int>(remaining)), true);
}

void AudioDisplay::HandleMiddleSeekMotion(int time_ms, bool force)
{
	CaptureMiddleSeekMouse();
	SetTrackCursor(AbsoluteXFromTime(time_ms), OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool());
	if (!middle_seek_active) {
		context->videoController->BeginInteractiveSeekPreview();
		bool const was_playing = context->videoController->IsPlaying();
		middle_seek_preview_policy.BeginGesture(
			was_playing, TimeFromAbsoluteX(3));
		if (was_playing)
			context->videoController->PrefetchFrame(context->videoController->FrameAtTime(time_ms));
	}
	middle_seek_active = true;
	auto output = middle_seek_preview_policy.OnMotion(time_ms, NavigationPreviewPolicy::Clock::now(), force);
	if (output)
		EmitMiddleSeekOutput(*output);
	ScheduleMiddleSeekTimer();
}

void AudioDisplay::HandleMiddleSeekRelease(int time_ms)
{
	if (!middle_seek_active)
		return;

	if (middle_seek_timer.IsRunning())
		middle_seek_timer.Stop();
	auto output = middle_seek_preview_policy.OnRelease(time_ms, NavigationPreviewPolicy::Clock::now());
	middle_seek_active = false;
	ReleaseMiddleSeekMouse();
	RemoveTrackCursor();
	EmitMiddleSeekOutput(output);
	UpdateTrackCursorFromCurrentMouse();
}

int AudioDisplay::MiddleSeekTimeFromCurrentMouse() const
{
	return TimeFromRelativeX(ScreenToClient(wxGetMousePosition()).x);
}

void AudioDisplay::CancelMiddleSeekPreview()
{
	if (middle_seek_timer.IsRunning())
		middle_seek_timer.Stop();
	middle_seek_preview_policy.Cancel();
	middle_seek_active = false;
	ReleaseMiddleSeekMouse();
	RemoveTrackCursor();
	context->videoController->CancelInteractiveSeekPreview();
}

void AudioDisplay::OnMiddleSeekTimer(wxTimerEvent&)
{
	if (middle_seek_active) {
		if (!wxGetMouseState().MiddleIsDown()) {
			HandleMiddleSeekRelease(MiddleSeekTimeFromCurrentMouse());
			return;
		}

		int const time_ms = MiddleSeekTimeFromCurrentMouse();
		SetTrackCursor(AbsoluteXFromTime(time_ms), OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool());
		auto motion_output = middle_seek_preview_policy.OnMotion(time_ms, NavigationPreviewPolicy::Clock::now(), false);
		if (motion_output)
			EmitMiddleSeekOutput(*motion_output);
	}

	auto output = middle_seek_preview_policy.OnTimer(NavigationPreviewPolicy::Clock::now());
	if (output)
		EmitMiddleSeekOutput(*output);
	ScheduleMiddleSeekTimer();
}

void AudioDisplay::CaptureMiddleSeekMouse()
{
	// Intentionally not calling CaptureMouse() here. Mouse capture on Windows
	// prevents keyboard events from reaching this window, breaking shortcuts
	// like Ctrl+3/4 during middle seek.
}

void AudioDisplay::ReleaseMiddleSeekMouse()
{
}

void AudioDisplay::OnMouseCaptureLost(wxMouseCaptureLostEvent&)
{
	CancelMiddleSeekPreview();
}

void AudioDisplay::OnMouseEvent(wxMouseEvent& event)
{
	if (auto timing = controller->GetTimingController(); timing && !timing->IsSubtitleRowBindingReady()) {
		ForwardMouseEvent(event);
		return;
	}
	if (hotkey::check("Audio", context, event))
		return;

	const int mouse_x = event.GetPosition().x;

	if (middle_seek_active && event.MiddleUp())
	{
		HandleMiddleSeekRelease(TimeFromRelativeX(mouse_x));
		return;
	}

	if (middle_seek_active && event.MiddleIsDown())
	{
		HandleMiddleSeekMotion(TimeFromRelativeX(mouse_x), false);
		return;
	}

	if (middle_seek_active) {
		HandleMiddleSeekRelease(TimeFromRelativeX(mouse_x));
		return;
	}

	// If we have focus, we get mouse move events on Mac even when the mouse is
	// outside our client rectangle, we don't want those.
	if (event.Moving() && !GetClientRect().Contains(event.GetPosition()))
	{
		event.Skip();
		return;
	}

	if (event.IsButton())
		SetFocus();

	// Scroll the display after a mouse-up near one of the edges
	if ((event.LeftUp() || event.RightUp()) && OPT_GET("Audio/Auto/Scroll")->GetBool())
	{
		const int width = GetClientSize().GetWidth();
		if (mouse_x < width / 20) {
			ScrollBy(-width / 3);
		}
		else if (width - mouse_x < width / 20) {
			ScrollBy(width / 3);
		}
	}

	if (ForwardMouseEvent(event))
		return;

	if (event.MiddleIsDown())
	{
		HandleMiddleSeekMotion(TimeFromRelativeX(mouse_x), event.MiddleDown());
		return;
	}

	if (event.Moving())
		UpdateTrackCursorFromMouse(mouse_x);

	AudioTimingController *timing = controller->GetTimingController();
	if (!timing) return;
	const int drag_sensitivity = int(OPT_GET("Audio/Start Drag Sensitivity")->GetInt() * ms_per_pixel);
	const int snap_sensitivity = OPT_GET("Audio/Snap/Enable")->GetBool() != event.ShiftDown() ? int(OPT_GET("Audio/Snap/Distance")->GetInt() * ms_per_pixel) : 0;

	// Not scrollbar, not timeline, no button action
	if (event.Moving())
	{
		const int timepos = TimeFromRelativeX(mouse_x);

		if (timing->IsNearbyMarker(timepos, drag_sensitivity, event.AltDown()))
			SetCursor(wxCursor(wxCURSOR_SIZEWE));
		else
			SetCursor(wxNullCursor);
		return;
	}

	if (event.LeftDown() || event.RightDown())
	{
		// Hit testing and the ensuing drag must stay on the visible spectrum.
		if (staged_left != scroll_left || scroll_target != scroll_left) {
			ScrollPixelToLeft(scroll_left);
		}

		const int timepos = TimeFromRelativeX(mouse_x);
		std::vector<AudioMarker*> markers;
		{
			// Timing publishes the selection synchronously, before audio_marker exists.
			const bool previous = std::exchange(placing_marker, true);
			auto restore = agi::make_scope_exit([this, previous] { placing_marker = previous; });
			markers = event.LeftDown()
				? timing->OnLeftClick(timepos, event.CmdDown(), event.AltDown(), drag_sensitivity, snap_sensitivity)
				: timing->OnRightClick(timepos, event.CmdDown(), drag_sensitivity, snap_sensitivity);
		}

		if (markers.size())
		{
			RemoveTrackCursor();
			audio_marker = agi::make_unique<AudioMarkerInteractionObject>(markers, timing, this, (wxMouseButton)event.GetButton(), mouse_x);
			SetDraggedObject(audio_marker.get());
			return;
		}
	}
}

bool AudioDisplay::ForwardMouseEvent(wxMouseEvent &event) {
	if (auto timing = controller->GetTimingController(); timing && !timing->IsSubtitleRowBindingReady()) {
		if (event.ButtonUp() && !event.LeftIsDown() && !event.MiddleIsDown() && !event.RightIsDown()) {
			if (HasCapture()) ReleaseMouse();
			SetCursor(wxNullCursor);
		}
		return true;
	}
	// Handle any ongoing drag
	if (dragged_object && HasCapture())
	{
		if (!dragged_object->OnMouseEvent(event))
		{
			scroll_timer.Stop();
			SetDraggedObject(nullptr);
			SetCursor(wxNullCursor);
		}
		return true;
	}
	else
	{
		// Something is wrong, we might have lost capture somehow.
		// Fix state and pretend it didn't happen.
		SetDraggedObject(nullptr);
		SetCursor(wxNullCursor);
	}

	const wxPoint mousepos = event.GetPosition();
	AudioDisplayInteractionObject *new_obj = nullptr;
	// Check for scrollbar action
	if (scrollbar->GetBounds().Contains(mousepos))
	{
		new_obj = scrollbar.get();
	}
	// Check for timeline action
	else if (timeline->GetBounds().Contains(mousepos))
	{
		SetCursor(wxCursor(wxCURSOR_SIZEWE));
		new_obj = timeline.get();
	}
	else
	{
		return false;
	}

	if (!controller->IsPlaying())
		RemoveTrackCursor();
	if (new_obj->OnMouseEvent(event))
		SetDraggedObject(new_obj);
	return true;
}

void AudioDisplay::OnKeyDown(wxKeyEvent& event)
{
	hotkey::check("Audio", context, event);
}

void AudioDisplay::OnSize(wxSizeEvent &)
{
	// We changed size, update the sub-controls' internal data and redraw
	wxSize size = GetClientSize();

	timeline->SetDisplaySize(wxSize(size.x, scrollbar->GetBounds().y));
	scrollbar->SetDisplaySize(size);

	if (controller->GetTimingController())
	{
		TimeRange sel(controller->GetTimingController()->GetPrimaryPlaybackRange());
		scrollbar->SetSelection(AbsoluteXFromTime(sel.begin()), AbsoluteXFromTime(sel.length()));
	}

	audio_height = size.GetHeight();
	audio_height -= scrollbar->GetBounds().GetHeight();
	audio_height -= timeline->GetHeight();
	audio_renderer->SetHeight(audio_height);

	audio_top = timeline->GetHeight();
	scroll_target = std::min(scroll_target, std::max(0, pixel_audio_width - size.x));
	RequestAnalysis();
	if (scroll_target != scroll_left) PresentScroll();
	visible_marker_rects_precise = CaptureVisibleMarkerRects(visible_marker_rects);

	Refresh();
}

void AudioDisplay::OnFocus(wxFocusEvent &)
{
	// The scrollbar indicates focus so repaint that
	RefreshRect(scrollbar->GetBounds(), false);
}

int AudioDisplay::GetDuration() const
{
	if (!provider) return 0;
	return (provider->GetNumSamples() * 1000 + provider->GetSampleRate() - 1) / provider->GetSampleRate();
}

void AudioDisplay::OnAudioOpen(agi::AudioProvider *provider)
{
	load_timer.Stop();
	audio_load_progress = 0.0;
	DetachAnalysis();
	staged_left = scroll_left;
	scroll_target = scroll_left;
	this->provider = provider;
	analysis = provider ? context->GetCore().project->AudioAnalysis() : nullptr;
	if (!provider) audio_renderer->SetAudioProvider(nullptr);
	audio_renderer->SetAnalysisSession(analysis);
	if (!audio_renderer_provider)
		ReloadRenderingSettings();
	else if (provider && request.spectrum)
		request.spectrum_threads = SpectrumThreads();

	audio_renderer->SetAudioProvider(provider);
	if (analysis) {
		analysis_queue = std::make_shared<AnalysisQueue>();
		analysis_ready = std::make_shared<std::function<void()>>([this] { DrainAnalysis(); });
	}
	UpdateAnalysisBudget();
	timeline->ChangeAudio(GetDuration());

	ms_per_pixel = 0;
	SetZoomLevel(zoom_level);

	Refresh();

	if (provider)
	{
		if (connections.empty())
		{
			connections = agi::signal::make_vector({
				controller->AddPlaybackPositionListener(&AudioDisplay::OnPlaybackPosition, this),
				controller->AddPlaybackStopListener(&AudioDisplay::RemoveTrackCursor, this),
				controller->AddTimingControllerListener(&AudioDisplay::OnTimingController, this),
				OPT_SUB("Audio/Spectrum", &AudioDisplay::ReloadRenderingSettings, this),
				OPT_SUB("Audio/Display/Waveform Style", &AudioDisplay::ReloadRenderingSettings, this),
				OPT_SUB("Colour/Audio Display/Spectrum", &AudioDisplay::ReloadRenderingSettings, this),
				OPT_SUB("Colour/Audio Display/Waveform", &AudioDisplay::ReloadRenderingSettings, this),
				OPT_SUB("Audio/Renderer/Spectrum/Memory Max", &AudioDisplay::UpdateAnalysisBudget, this),
				OPT_SUB("Audio/Renderer/Spectrum/Threads", &AudioDisplay::UpdateSpectrumThreads, this),
				OPT_SUB("Audio/Renderer/Spectrum/Quality", &AudioDisplay::ReloadSpectrumRenderingSettings, this),
				OPT_SUB("Audio/Renderer/Spectrum/Input Format", &AudioDisplay::ReloadSpectrumRenderingSettings, this),
				OPT_SUB("Audio/Renderer/Spectrum/Computation Mode", &AudioDisplay::ReloadSpectrumRenderingSettings, this),
				OPT_SUB("Audio/Renderer/Spectrum/FreqCurve", &AudioDisplay::ReloadSpectrumRenderingSettings, this),
				OPT_SUB("Audio/Renderer/Spectrum/Mono Mix Mode", &AudioDisplay::ReloadSpectrumRenderingSettings, this),
			});
			connections.push_back(aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Audio, [this] {
				auto const& scheme = OPT_GET(request.spectrum ? "Colour/Audio Display/Spectrum" : "Colour/Audio Display/Waveform")->GetString();
				scrollbar->SetColourScheme(scheme);
				timeline->SetColourScheme(scheme);
				Refresh(false);
			}));
			OnTimingController();
		}

		last_sample_decoded = provider->GetDecodedSamples();
		if (analysis) analysis->UpdateDecoded(analysis->Epoch(), last_sample_decoded);
		audio_load_speed = 0;
		audio_load_start_time = std::chrono::steady_clock::now();
		if (last_sample_decoded < provider->GetNumSamples()) {
			load_timer.Start(100);
		}
	}
	else
	{
		connections.clear();
		if (reveal) std::exchange(reveal, {})();
	}
}

void AudioDisplay::SyncToCurrentAudioProvider()
{
	OnAudioOpen(context->GetCore().project->AudioProvider());
}

void AudioDisplay::OnTimingController()
{
	AudioTimingController *timing_controller = controller->GetTimingController();
	if (timing_controller)
	{
		timing_controller->AddMarkerMovedListener(&AudioDisplay::OnMarkerMoved, this);
		timing_controller->AddUpdatedPrimaryRangeListener(&AudioDisplay::OnSelectionChanged, this);
		timing_controller->AddUpdatedStyleRangesListener(&AudioDisplay::OnStyleRangesChanged, this);

		OnStyleRangesChanged();
		OnMarkerMoved();
		OnSelectionChanged();
	}
	else
	{
		visible_marker_rects.clear();
		visible_marker_rects_precise = true;
	}
}

void AudioDisplay::OnPlaybackPosition(int ms)
{
	// Keep the pressed time stable while a playing middle click is pending.
	if (middle_seek_active) {
		return;
	}
	int pixel_position = AbsoluteXFromTime(ms);

	if (OPT_GET("Audio/Lock Scroll on Cursor")->GetBool())
	{
		int client_width = GetClientSize().GetWidth();
		int edge_size = client_width / 20;
		if (scroll_left > 0 && pixel_position < scroll_left + edge_size)
		{
			ScrollPixelToLeft(std::max(pixel_position - edge_size, 0));
		}
		else if (scroll_left + client_width < std::min(pixel_audio_width - 1, pixel_position + edge_size))
		{
			ScrollPixelToLeft(std::min(pixel_position - client_width + edge_size, pixel_audio_width - client_width - 1));
		}
	}

	SetTrackCursor(pixel_position, false);
}

void AudioDisplay::OnSelectionChanged()
{
	if (auto timing = controller->GetTimingController(); timing && !timing->IsSubtitleRowBindingReady()) return;
	TimeRange sel(controller->GetPrimaryPlaybackRange());
	scrollbar->SetSelection(AbsoluteXFromTime(sel.begin()), AbsoluteXFromTime(sel.length()));

	if (audio_marker)
	{
		if (!scroll_timer.IsRunning())
		{
			// If the dragged object is outside the visible area, start the
			// scroll timer to shift it back into view
			int rel_x = RelativeXFromTime(audio_marker->GetPosition());
			if (rel_x < 0 || rel_x >= GetClientSize().GetWidth())
			{
				// 50ms is the default for this on Windows (hardcoded since
				// wxSystemSettings doesn't expose DragScrollDelay etc.)
				scroll_timer.Start(50, true);
			}
		}
	}
	else if (!placing_marker && OPT_GET("Audio/Auto/Scroll")->GetBool() && sel.end() != 0)
	{
		ScrollTimeRangeInView(sel);
		UpdateTrackCursorFromCurrentMouse();
	}

	RefreshRect(scrollbar->GetBounds(), false);
}

void AudioDisplay::OnScrollTimer(wxTimerEvent &event)
{
	if (auto timing = controller->GetTimingController(); timing && !timing->IsSubtitleRowBindingReady()) return;
	if (!audio_marker) return;

	int rel_x = RelativeXFromTime(audio_marker->GetPosition());
	int width = GetClientSize().GetWidth();

	// If the dragged object is outside the visible area, scroll it into
	// view with a 5% margin
	if (rel_x < 0)
	{
		ScrollPixelToLeft(scroll_left + rel_x - width / 20);
	}
	else if (rel_x >= width)
	{
		ScrollPixelToLeft(scroll_left + rel_x - width + width / 20);
	}
}

void AudioDisplay::OnStyleRangesChanged()
{
	if (!controller->GetTimingController() || !controller->GetTimingController()->IsSubtitleRowBindingReady()) return;
	std::vector<std::pair<int, int>> old_ranges = style_ranges;

	AudioStyleRangeMerger asrm;
	controller->GetTimingController()->GetRenderingStyles(asrm);

	style_ranges.clear();
	for (auto pair : asrm) style_ranges.push_back(pair);

	RefreshChangedStyleRanges(old_ranges, style_ranges);
}

void AudioDisplay::OnMarkerMoved()
{
	std::vector<wxRect> new_marker_rects;
	bool const new_marker_rects_precise = CaptureVisibleMarkerRects(new_marker_rects);
	RefreshVisibleMarkerRects(visible_marker_rects, visible_marker_rects_precise, new_marker_rects, new_marker_rects_precise);
	visible_marker_rects = std::move(new_marker_rects);
	visible_marker_rects_precise = new_marker_rects_precise;
}

void AudioDisplay::RetireSubtitleRowBorrows() noexcept {
	scroll_timer.Stop();
	dragged_object = nullptr;
	audio_marker.reset();
	style_ranges.clear();
	visible_marker_rects.clear();
	visible_marker_rects_precise = true;
}
