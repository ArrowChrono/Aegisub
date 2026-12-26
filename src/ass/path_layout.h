#pragma once

#include "../geometry/layout_path.h"

#include <optional>
#include <string>
#include <vector>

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
	bool operator==(Change const&) const = default;
};

struct Placement {
	std::string text, error;
};

Imported Reference(AssFile const& file, AssDialogue const& line, bool body);
Inspection Inspect(AssFile const& file, AssDialogue const& line, bool split);
Placement ScaleWidth(AssFile const& file, AssDialogue const& line, double factor);
Placement Place(AssFile const& file, AssDialogue const& line, Point position, bool fix_x, bool fix_y,
				std::optional<double> angle, bool link, double layout_aspect = 0);
}
