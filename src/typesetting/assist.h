#pragma once
#include "../perspective_ass_bounds.h"
#include "../ass_style.h"
#include "ink.h"
#include <set>
#include <vector>
class AssFile;
namespace aegisub::typesetting {
struct Glyph {
	size_t start, end;
	std::string font;
	double size, sx, sy;
	bool split = false;
	double dx = 0, dy = 0;
};
struct Draft {
	std::string text, extra;
};
std::string Number(double value);
[[nodiscard]] ink::Environment MeasurementEnvironment(AssFile const& file, ink::Canvas video, measure::Backend backend = measure::Backend::Libass);
struct ScreenFit {
	double x, y, size, scale;
};
ScreenFit FitScreen(ink::Environment const& env, AssStyle style, std::string const& text, double w, double h, double x, double y);
class Source {
	AssStyle base_style;
	std::string original;
	std::vector<std::pair<std::string, std::string>> commands;
	double x, y, available;
	bool wrap;
	[[nodiscard]] std::string Keep(std::set<std::string> const& replaced) const;

	public:
	AssStyle style;
	std::string plain;
	Source(AssFile& file, AssDialogue const& line);
	[[nodiscard]] size_t CountSelection(size_t start, size_t end) const;
	[[nodiscard]] Draft Replace(Glyph const& glyph, perspective::AssTextExtentsProvider measure) const;
	[[nodiscard]] Draft Edit(std::string const& tags) const;
};
}
