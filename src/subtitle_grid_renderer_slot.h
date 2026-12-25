#pragma once

#include "grid_core/subtitle_grid_renderer_contract.h"
#include "grid_text_backend.h"

#include <functional>
#include <memory>

class GridColumnPainter;
class wxDC;
class wxFont;
class wxRegion;
class wxSize;

namespace aegisub::grid {

class GridRasterRenderer;

/// Owns runtime selection and permanent per-window failure suppression.
class SubtitleGridRendererSlot final {
	SubtitleGridRendererState state_;
	std::unique_ptr<GridRasterRenderer> renderer_;
	unsigned long long generation_ = 1;
public:
	SubtitleGridRendererSlot();
	~SubtitleGridRendererSlot();

	SubtitleGridRendererSlot(SubtitleGridRendererSlot const&) = delete;
	SubtitleGridRendererSlot& operator=(SubtitleGridRendererSlot const&) = delete;

	bool UsesRaster() const noexcept;
	bool NeedsFullPaint(wxSize const& size) const noexcept;
	char const *BackendName() const noexcept { return SubtitleGridRendererBackendName(state_.Active()); }
	bool SupportsContentScale(double content_scale) const noexcept;
	unsigned long long Generation() const noexcept { return generation_; }

	enum class PaintResult { Presented, Failed };
	[[nodiscard]] PaintResult Paint(
		wxDC& target,
		wxSize const& size,
		wxRegion const& update_region,
		wxFont const& font,
		std::function<void(GridColumnPainter&)> const& paint,
		double plan_ms);

	std::unique_ptr<GridColumnPainter> CreateMeasurementPainter(wxFont const& font);
	void FallbackToWx(std::string_view error);
	void InvalidatePalette() noexcept;
	void InvalidateSystemFonts() noexcept;
};

} // namespace aegisub::grid
