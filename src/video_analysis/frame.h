#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aegisub::video_analysis {

enum class FrameReadStatus : std::uint8_t {
	Ok,
	ProviderChanged,
	FrameUnavailable,
	DecodeError,
	Error,
};

struct FrameReadResult {
	FrameReadStatus status = FrameReadStatus::Error;
	std::string message;
};

// Axis-aligned ROI in storage pixels, half-open [x, x+w) x [y, y+h).
struct RoiRect {
	int x = 0, y = 0, w = 0, h = 0;
};

// Non-owning. Copy pixels before returning from a frame callback.
struct GrayView {
	std::uint8_t const *data = nullptr;
	int stride = 0;
	int width = 0;
	int height = 0;
};

struct GrayPatch {
	int frame = -1;
	int origin_x = 0; // requested top-left corner in storage pixels; may be
	int origin_y = 0; // negative and is never rewritten by clamping
	int width = 0;
	int height = 0;
	int stride = 0;
	std::vector<std::uint8_t> gray; // owning, stride >= width rows

	[[nodiscard]] GrayView View() const {
		return {.data = gray.data(), .stride = stride, .width = width, .height = height};
	}
};

// View over any caller-supplied BGRA buffer, 4 bytes per pixel.
struct BgraView {
	std::uint8_t const *data = nullptr;
	int stride = 0; // bytes per row, >= width*4
	int width = 0;
	int height = 0;
	bool flipped = false;
};

// The provider owns the BGRA pixels. The next fetch or the end of the
// batch callback invalidates the view, whichever comes first.
struct RawBgraView {
	std::uint8_t const *data = nullptr;
	int width = 0;
	int height = 0;
	int pitch = 0; // bytes per row
	bool flipped = false;
};

// Borrows a provider frame as a plain BgraView. Does not extend the frame's
// lifetime: the result dies with the RawBgraView it came from.
constexpr BgraView AsBgraView(RawBgraView const& view) {
	return {.data = view.data, .stride = view.pitch, .width = view.width, .height = view.height, .flipped = view.flipped};
}

// Physical row that stores logical row logical_y in a frame of the given
// height: a vertically flipped BGRA source stores row 0 last. The single
// definition of the flipped-row mapping -- BgraToGray, the raw batch reader
// and NormalizeFrameY all route through it so their row orders can never
// drift apart. Pure mapping: callers keep their own bounds checks.
constexpr int LogicalRowToPhysicalRow(int logical_y, int height, bool flipped) {
	return flipped ? height - 1 - logical_y : logical_y;
}

// Gray value of one BGRA pixel.
// Formula: Y = (77*R + 150*G + 29*B) >> 8 (BT.601, integer exact).
// The single definition of the formula: every path that grays a pixel goes
// through here.
inline std::uint8_t BgraPixelToGray(std::uint8_t const *px) {
	// BGRA byte order: [0]=B, [1]=G, [2]=R.
	return static_cast<std::uint8_t>(
		(77u * px[2] + 150u * px[1] + 29u * px[0]) >> 8);
}

} // namespace aegisub::video_analysis
