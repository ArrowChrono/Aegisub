#include "theme/wx_theme_helpers.h"
#include "compat.h"
#include "plane_tracking_timeline.h"

#include "video_box.h"

#include <wx/dcbuffer.h>
#include <wx/translation.h>

#include <algorithm>
#include <utility>

using namespace aegisub::motion_track;

void PlaneTrackingTimeline::SetTrack(std::shared_ptr<Snapshot const> track,
									 std::optional<Range> selection, int frame, bool editable) {
	if (!editable || snapshot != track) CancelDrag();
	if (snapshot != track) {
		snapshot = std::move(track);
		bands.clear();
		if (snapshot) {
			auto const domain = snapshot->direction_domain;
			auto const coverage = ResolveCoverage(snapshot->samples, snapshot->decode_interval, domain);
			for (int frame = domain.first; frame <= domain.last; ++frame) {
				auto const *pose = coverage[frame - domain.first];
				if (!pose) continue;
				bool const held = pose->frame != frame;
				if (!bands.empty() && bands.back().held == held && bands.back().frames.last == frame - 1)
					bands.back().frames.last = frame;
				else
					bands.push_back({.frames = {.first = frame, .last = frame}, .held = held});
			}
		}
	}
	interval = selection;
	Enable(editable);
	SetFrame(frame);
	box.ShowVisualToolRow(this, snapshot != nullptr);
}

void PlaneTrackingTimeline::SetFrame(int frame) {
	presented = frame;
	if (IsShown()) Refresh();
}

void PlaneTrackingTimeline::CancelDrag() {
	if (!range_drag) return;
	range_drag.reset();
	if (HasCapture()) ReleaseMouse();
	Refresh();
}

PlaneTrackingTimeline::PlaneTrackingTimeline(VideoBox& owner, std::function<void(int, int)> select)
	: wxPanel(&owner, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS), box(owner), select_range(std::move(select)) {
	Hide();
	SetMinSize(wxSize(1, FromDIP(26) + GetCharHeight()));
	Bind(wxEVT_DPI_CHANGED, [this](wxDPIChangedEvent& event) {
		SetMinSize(wxSize(1, FromDIP(26) + GetCharHeight()));
		event.Skip();
	});
	Bind(wxEVT_SHOW, [this](wxShowEvent& event) {
		if (!event.IsShown()) CancelDrag();
		event.Skip();
	});
	SetLabel(_("Tracking coverage"));
	SetToolTip(_("Green: tracked. Amber: held. Red: missing. Gray: outside tracking. Drag between fixed frames to repair the current line or choose Retrack range. Use arrows for the start and Shift+arrows for the end."));
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Video, [this] { Refresh(false); });
	Bind(wxEVT_PAINT, [this](wxPaintEvent&) { Paint(); });
	auto frame_at = [this](int x) {
		auto const span = snapshot->decode_interval;
		int const width = std::max(1, GetClientSize().x);
		if (x >= width - 1) return span.last;
		return span.first + static_cast<int>(static_cast<double>(std::clamp(x, 0, width - 1)) * (span.last - span.first + 1) / width);
	};
	Bind(wxEVT_LEFT_DOWN, [this, frame_at](wxMouseEvent& event) {
		if (range_drag || !snapshot || !IsEnabled()) return;
		SetFocus();
		if (!snapshot || !IsShown() || !IsEnabled()) return;
		int const frame = frame_at(event.GetX());
		range_drag = FrameInterval{.first = frame, .last = frame};
		CaptureMouse();
		Refresh();
	});
	Bind(wxEVT_MOTION, [this, frame_at](wxMouseEvent& event) {
		if (!range_drag) return;
		range_drag->last = frame_at(event.GetX());
		Refresh();
	});
	Bind(wxEVT_LEFT_UP, [this, frame_at](wxMouseEvent& event) {
		if (!range_drag) return;
		int const first = range_drag->first;
		int const last = frame_at(event.GetX());
		CancelDrag();
		select_range(std::min(first, last), std::max(first, last));
	});
	Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { CancelDrag(); });
	Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) {
		Refresh();
		event.Skip();
	});
	Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) {
		CancelDrag();
		Refresh();
		event.Skip();
	});
	Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event) {
		int const key = event.GetKeyCode();
		if (key == WXK_ESCAPE) {
			if (range_drag) return CancelDrag();
			return box.SetFocus();
		}
		if (!interval || range_drag || (key != WXK_LEFT && key != WXK_RIGHT)) return event.Skip();
		int const step = key == WXK_LEFT ? -1 : 1;
		if (event.ShiftDown())
			select_range(interval->first, interval->last + step);
		else
			select_range(interval->first + step, interval->last);
	});
}

void PlaneTrackingTimeline::Paint() {
	wxAutoBufferedPaintDC dc(this);
	auto const& video = aegisub::theme::Themes().Current().video;
	dc.SetBackground(wxBrush(to_wx(video.timeline)));
	dc.Clear();
	if (!snapshot) return;
	auto const span = snapshot->decode_interval;
	auto const size = GetClientSize();
	if (span.last < span.first || size.x < 1 || size.y < 1) return;
	auto x = [&](int frame) {
		return static_cast<int>(static_cast<double>(frame - span.first) * size.x / (span.last - span.first + 1));
	};
	dc.SetPen(*wxTRANSPARENT_PEN);
	int const height = std::max(1, size.y - GetCharHeight() - FromDIP(4));
	wxBrush const tracked(to_wx(video.tracked)), held(to_wx(video.held)), missing(to_wx(video.missing));
	auto paint = [&](wxRect rect, wxBrush const& brush, wxBrushStyle pattern) {
		dc.SetBrush(brush);
		dc.DrawRectangle(rect);
		if (pattern != wxBRUSHSTYLE_SOLID) {
			dc.SetBrush(wxBrush(to_wx(video.pattern), pattern));
			dc.DrawRectangle(rect);
		}
	};
	int offset = FromDIP(4);
	dc.SetTextForeground(to_wx(video.label));
	auto legend = [&](wxString const& text, wxBrush const& brush, wxBrushStyle pattern) {
		paint(wxRect(offset, height + FromDIP(3), FromDIP(16), GetCharHeight() - 2), brush, pattern);
		offset += FromDIP(20);
		dc.DrawText(text, offset, height + FromDIP(2));
		offset += dc.GetTextExtent(text).x + FromDIP(12);
	};
	legend(_("Tracked"), tracked, wxBRUSHSTYLE_SOLID);
	legend(_("Held"), held, wxBRUSHSTYLE_FDIAGONAL_HATCH);
	legend(_("Missing"), missing, wxBRUSHSTYLE_CROSSDIAG_HATCH);
	auto band = [&](int first, int last, wxBrush const& brush, wxBrushStyle pattern) {
		paint(wxRect(x(first), 0, std::max(1, x(last + 1) - x(first)), height), brush, pattern);
	};
	auto const domain = snapshot->direction_domain;
	band(domain.first, domain.last, missing, wxBRUSHSTYLE_CROSSDIAG_HATCH);
	for (auto const& run : bands)
		band(run.frames.first, run.frames.last, run.held ? held : tracked, run.held ? wxBRUSHSTYLE_FDIAGONAL_HATCH : wxBRUSHSTYLE_SOLID);
	if (HasFocus()) {
		dc.SetPen(wxPen(to_wx(video.label), 1, wxPENSTYLE_DOT));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRectangle(0, 0, size.x, height);
	}
	dc.SetPen(wxPen(to_wx(video.label)));
	if (presented >= span.first && presented <= span.last) dc.DrawLine(x(presented), 0, x(presented), height);
	if (auto selected = range_drag ? range_drag : interval) {
		auto const [first, last] = std::minmax(selected->first, selected->last);
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.SetPen(wxPen(to_wx(video.label), FromDIP(2)));
		dc.DrawRectangle(x(first), 0, std::max(1, x(last + 1) - x(first)), height);
		auto const label = wxString::Format(wxS("%d – %d"), first, last);
		dc.SetTextForeground(to_wx(video.label));
		dc.SetTextBackground(to_wx(video.pattern));
		dc.SetBackgroundMode(wxSOLID);
		auto const extent = dc.GetTextExtent(label);
		dc.DrawText(label, std::clamp(x(first) + 3, 0, std::max(0, size.x - extent.x)), (height - extent.y) / 2);
	}
}
