#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

class AssFile;
namespace aegisub::measure {
struct Options {
	std::string provider = "kasane";
	bool external_fonts = false;
	bool isolated = false, output = false, play_canvas = false;
	bool logical = false, ink = false, coverage = true;
	int output_width = 0, output_height = 0, storage_width = 0, storage_height = 0;
	int play_width = 0, play_height = 0, layout_width = 0, layout_height = 0;
};
struct Status {
	const char *state = "render_failed", *reason = "render_failed";
};
struct Rectangle {
	double left, top, right, bottom;
};
struct Bound {
	Status status;
	std::optional<Rectangle> rect;
};
struct LineBounds {
	Bound logical, ink;
};
struct Sample {
	int index, video_ms;
	int event_id = -1;
	Status status;
	Bound logical, ink, coverage;
	std::optional<unsigned> lines;
	std::vector<LineBounds> line_bounds;
};
// The snapshot uses the staged one-based row number as its event ID.
void Measure(AssFile const& file, Options& options, std::vector<Sample>& samples, std::function<void()> const& check_cancel);
}
