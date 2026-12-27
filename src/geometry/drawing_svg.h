#pragma once

#include "drawing_ops.h"
#include <libaegisub/color.h>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::drawing {
struct SvgLimits {
	std::size_t max_bytes = 4 * 1024 * 1024;
	std::size_t max_use_depth = 32;
	std::size_t max_primitives = 16384;
	std::size_t max_segments = 250000;
	std::size_t max_conics = 16384;
	std::size_t max_layers = 1024;
};

struct SvgLayer {
	PathData path;
	agi::Color color; // ASS transparency (0 is opaque).
};

struct SvgDocument {
	// Back to front, with strokes expanded into separate filled paths.
	std::vector<SvgLayer> layers;
	[[nodiscard]] PathData CombinedPath() const;
};

// UTF-8, solid paints only. Malformed or unsupported input and exceeded
// budgets throw instead of returning a partially rendered document.
SvgDocument ImportSvg(std::string_view xml, SvgLimits limits = {});
std::string ExportSvg(std::span<SvgLayer const> layers, SvgLimits limits = {});
} // namespace aegisub::drawing
