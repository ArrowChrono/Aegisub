#pragma once

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace agi {
struct Color;
}
class wxFont;

struct IDWriteBitmapRenderTarget;

namespace aegisub::grid {

class GridMeasurementError : public std::runtime_error {
	public:
	using std::runtime_error::runtime_error;
};

struct GridTextBackendStats {
	unsigned long long layout_hits = 0;
	unsigned long long layout_misses = 0;
	unsigned long long layout_evictions = 0;
	std::size_t layout_entries = 0;
	std::size_t layout_bytes = 0;
	double layout_ms = 0.0;
	double raster_ms = 0.0;
};

/// Measurement and drawing share the same font, layout cache and metrics.
class GridTextBackend {
	public:
	virtual ~GridTextBackend() = default;
	virtual bool SetFont(wxFont const& font, std::string& error) = 0;
	virtual bool Measure(std::wstring_view text, int& width, int& height, std::string& error) = 0;
	virtual bool Draw(IDWriteBitmapRenderTarget& target, std::wstring_view text, int x, int top,
					  agi::Color const& color, std::string& error) = 0;
	virtual void InvalidateSystemFonts() noexcept = 0;
	virtual GridTextBackendStats Stats() const noexcept = 0;
};

std::unique_ptr<GridTextBackend> CreateGridTextBackend(std::string& error);

} // namespace aegisub::grid
