#pragma once
#include "../ass/measure.h"
#include <memory>
#include <optional>
#include <string>
namespace aegisub::ink {
using measure::Canvas;
using measure::Environment;
using measure::InkMetrics;
enum class Axis : unsigned char { Height,
								  Width };
struct Fit {
	double size, reference, current, height;
	bool accepted;
};
class Meter {
	struct State;
	std::unique_ptr<State> state;

	public:
	explicit Meter(Environment env);
	~Meter();
	// Throws invalid_argument if catalog coverage requires substitution or is ambiguous.
	void VerifyFont(AssStyle const& style, std::string const& text) const;
	Fit Solve(AssStyle const& reference, AssStyle const& target, std::string const& from, std::string const& to,
			  double ratio, Axis axis = Axis::Height);
	int Observe(AssStyle const& style, std::string const& text);
	// An empty or clipped probe has no usable span. Font and sample errors still throw.
	std::optional<int> TryMedianInk(AssStyle const& style, std::string const& text, Axis axis);
	int MedianInk(AssStyle const& style, std::string const& text, Axis axis);
	// Require a verified single face. Density includes internal whitespace.
	InkMetrics MeasureInk(AssStyle const& style, std::string const& text);
};
}
