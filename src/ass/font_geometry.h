#pragma once

#include "tag_definition.h"

namespace aegisub::ass {
struct RawTag;

[[nodiscard]] constexpr bool IsRelativeFontSize(std::string_view argument) {
	return argument.starts_with('+') || argument.starts_with('-');
}

// A signed ASS size changes the current height in tenths. The caller owns
// the target's fallback style when the sampled height is nonpositive.
[[nodiscard]] constexpr double RelativeFontSize(double current, double delta, double progress = 1.0) {
	return current * (1.0 + progress * delta / 10.0);
}

// The query may further restrict the range it can model. Font backends
// map the two binary values to their own physical weights.
[[nodiscard]] constexpr bool IsSwitchValue(Fields key, double value) noexcept {
	return value == 0 || value == 1 || (key == field::Weight && value >= 100);
}

struct FontGeometryEffect {
	// Only a direct assignment has an argument the editor can replace.
	Fields assigned = 0;
	Fields reset = 0;
	Fields transformed = 0;
};

// Static inputs at an editor caret, before time sampling. An absent override
// uses the active libass style. The reset name borrows the source block.
struct FontGeometryOverrides {
	std::string_view reset_style;
	std::optional<double> scale_x, scale_y, spacing;
	Fields animated = 0;

	FontGeometryEffect Consume(RawTag const& tag);
};
}
