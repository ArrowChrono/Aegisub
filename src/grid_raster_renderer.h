#pragma once

#include "grid_text_backend.h"
#include "grid_core/subtitle_grid_renderer_contract.h"

#include <functional>
#include <memory>
#include <string>

class GridColumnPainter;
class wxDC;
class wxFont;
class wxRegion;
class wxSize;

namespace aegisub::grid {

struct GridRasterFrameTrace {
	bool valid = false;
	double plan_ms = 0.0;
	double paint_ms = 0.0;
	double text_layout_ms = 0.0;
	double text_raster_ms = 0.0;
	double geometry_raster_ms = 0.0;
	double copy_ms = 0.0;
	double present_ms = 0.0;
	double total_ms = 0.0;
	unsigned long long dirty_rectangles = 0;
	unsigned long long dirty_pixels = 0;
	unsigned long long copied_bytes = 0;
	GridTextBackendStats text_before;
	GridTextBackendStats text_cache;
};

struct GridRasterRendererStats {
	unsigned long long frame_attempts = 0;
	unsigned long long frames_presented = 0;
	unsigned long long surface_allocations = 0;
	unsigned long long copied_bytes = 0;
	unsigned long long fallback_count = 0;
	GridRasterFrameTrace last_frame;
};

/// Persistent CPU-raster renderer and wx presentation bridge.
class GridRasterRenderer final {
	struct Impl;
	std::unique_ptr<Impl> impl_;

	public:
	explicit GridRasterRenderer(SubtitleGridRendererBackend backend);
	~GridRasterRenderer();

	GridRasterRenderer(GridRasterRenderer const&) = delete;
	GridRasterRenderer& operator=(GridRasterRenderer const&) = delete;

	bool Paint(
		wxDC& target,
		wxSize const& size,
		wxRegion const& update_region,
		wxFont const& font,
		std::function<void(GridColumnPainter&)> const& paint,
		double plan_ms,
		std::string& error);

	std::unique_ptr<GridColumnPainter> CreateMeasurementPainter(
		wxFont const& font,
		std::string& error);
	void InvalidateSystemFonts() noexcept;
	/// The host must project the whole viewport before painting a fresh surface.
	bool NeedsFullPaint(wxSize const& size) const noexcept;
#ifdef AEGISUB_GRID_RASTER_SMOKE
	void FailBlitForTest(unsigned index) noexcept;
#endif
	GridRasterRendererStats Stats() const noexcept;
};

} // namespace aegisub::grid
