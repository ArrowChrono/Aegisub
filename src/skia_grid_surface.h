#pragma once

#include <include/core/SkCanvas.h>
#include <include/core/SkColor.h>
#include <include/core/SkImageInfo.h>
#include <include/core/SkPaint.h>
#include <include/core/SkPixmap.h>
#include <include/core/SkRegion.h>
#include <include/core/SkSurface.h>

#include <libaegisub/color.h>
#include <wx/gdicmn.h>

#include <span>

namespace aegisub::grid {

/// The Windows adapter borrows the bitmap owned by DirectWrite.
class SkiaGridSurface {
	sk_sp<SkSurface> surface;

	static SkColor Color(agi::Color const& color) noexcept {
		return SkColorSetARGB(255 - color.a, color.r, color.g, color.b);
	}

	public:
#ifdef _WIN32
	bool Wrap(int width, int height, void *pixels, std::size_t stride) {
		surface = SkSurfaces::WrapPixels(SkImageInfo::Make(width, height, kBGRA_8888_SkColorType, kOpaque_SkAlphaType), pixels, stride);
		return surface != nullptr;
	}
	void BeforeText() { surface->notifyContentWillChange(SkSurface::kRetain_ContentChangeMode); }
#else
	bool Allocate(int width, int height) {
		surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height));
		return surface != nullptr;
	}
	bool PeekPixels(SkPixmap& pixels) const { return surface->peekPixels(&pixels); }
#endif
	SkCanvas& Canvas() { return *surface->getCanvas(); }
	void Begin(std::span<wxRect const> rects) {
		SkRegion clip;
		for (auto const& r : rects)
			clip.op(SkIRect::MakeXYWH(r.x, r.y, r.width, r.height), SkRegion::kUnion_Op);
		Canvas().save();
		Canvas().clipRegion(clip);
	}
	void End() { Canvas().restore(); }
	void Clear(agi::Color const& color) { Canvas().drawColor(Color(color), SkBlendMode::kSrc); }
	void Fill(wxRect const& rect, agi::Color const& color) {
		SkPaint paint;
		paint.setColor(Color(color));
		Canvas().drawRect(SkRect::MakeXYWH(rect.x, rect.y, rect.width, rect.height), paint);
	}
	void Line(int x0, int y0, int x1, int y1, agi::Color const& color) {
		SkPaint paint;
		paint.setStyle(SkPaint::kStroke_Style);
		paint.setStrokeWidth(1.f);
		paint.setColor(Color(color));
		Canvas().drawLine(x0, y0, x1, y1, paint);
	}
};

} // namespace aegisub::grid
