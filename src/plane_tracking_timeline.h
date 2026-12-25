#pragma once

#include "motion_track/session.h"

#include <wx/panel.h>
#include <libaegisub/signal.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class VideoBox;

class PlaneTrackingTimeline final : public wxPanel {
	agi::signal::Connection theme_connection;
	using Range = aegisub::motion_track::FrameInterval;
	using Snapshot = aegisub::motion_track::MotionTrackSnapshot;
	VideoBox& box;
	std::function<void(int, int)> select_range;
	std::shared_ptr<Snapshot const> snapshot;
	struct Band {
		Range frames;
		bool held;
	};
	std::vector<Band> bands;
	std::optional<Range> interval;
	std::optional<Range> range_drag;
	int presented = -1;
	void Paint();
	void CancelDrag();

	public:
	bool AcceptsFocus() const override { return true; }
	PlaneTrackingTimeline(VideoBox& box, std::function<void(int, int)> select);
	void SetTrack(std::shared_ptr<Snapshot const> track,
				  std::optional<Range> selection, int frame, bool editable);
	void SetFrame(int frame);
};
