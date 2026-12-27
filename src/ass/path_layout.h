#pragma once

#include "../geometry/layout_path.h"

#include <optional>
#include <string>
#include <vector>

namespace agi {
struct Color;
}
class AssDialogue;
class AssFile;

namespace aegisub::path_layout {
using agi::ass::drawing::Point;

struct Inspection {
	std::optional<Point> position;
	std::string error;
	// Complete event texts in document order. Empty units reserve space only.
	std::vector<std::string> units;
	bool clip = false;
	bool origin = false;
	int alignment = 0;
	std::optional<double> angle;
	std::vector<std::string> measurement_units;
};

struct Change {
	int id;
	std::string source;
	std::vector<std::string> texts;
	bool stack_layers = false;
	bool operator==(Change const&) const = default;
};

struct Placement {
	std::string text, error;
};

PathData LocalDrawing(AssFile const&, AssDialogue const&, size_t caret);
std::string ReplaceLocalDrawing(AssFile const&, AssDialogue const&, size_t caret, PathData const&);
// Transient live Boolean frames only. Recompute with NewDrawing before enabling Apply.
std::string PreviewLiveDrawing(AssFile const&, AssDialogue const&, PathData const&);
std::string NewDrawing(AssFile const&, AssDialogue const&, PathData const&, std::optional<Point> anchor = {}, agi::Color const *color = nullptr, double *rounding_error = nullptr);
std::string ReplaceDrawing(AssFile const&, AssDialogue const&, PathData const&, bool pin);
std::string SetVectorClip(AssDialogue const&, PathData const&, bool inverse);
enum class ClipSlot : uint8_t { Automatic,
								Rectangle,
								Vector };
std::string SetRectangleClip(AssDialogue const&, PathData const&);
std::string ShadedPreview(std::string text);
std::string BypassClip(AssDialogue const&, ClipSlot);
Imported Reference(AssFile const& file, AssDialogue const& line, bool body, ClipSlot slot = ClipSlot::Automatic, bool *inverse = nullptr);
Inspection Inspect(AssFile const& file, AssDialogue const& line, bool split);
Placement ScaleWidth(AssFile const& file, AssDialogue const& line, double factor);
Placement Place(AssFile const& file, AssDialogue const& line, Point position, bool fix_x, bool fix_y,
				std::optional<double> angle, bool link, double layout_aspect = 0);
}
