#include "grid_raster_renderer.h"

#include "grid_column_painter.h"
#include "grid_paint_trace.h"
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
#include "skia_grid_surface.h"
#endif
#ifdef _WIN32
#include "skia_runtime/dwrite_runtime.h"
#endif

#include <libaegisub/color.h>
#include <libaegisub/scope_exit.h>

#include <wx/bitmap.h>
#include <wx/dc.h>
#include <wx/dcmemory.h>
#include <wx/font.h>
#ifndef _WIN32
#include <wx/rawbmp.h>
#endif
#include <wx/region.h>

#ifdef _WIN32
#include <dwrite.h>
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace aegisub::grid {
namespace {

constexpr int MaxRasterDimension = 32768;
constexpr std::size_t MaxRasterStorageBytes = 512u * 1024u * 1024u;
#ifdef _WIN32
constexpr std::size_t RasterBufferCount = 1u;
#else
constexpr std::size_t RasterBufferCount = 2u;
#endif

#ifdef _WIN32
template <class T>
struct ComRelease {
	void operator()(T *value) const noexcept {
		if (value) value->Release();
	}
};

template <class T>
using ComPtr = std::unique_ptr<T, ComRelease<T>>;

struct GdiRegionRelease {
	void operator()(std::remove_pointer_t<HRGN> *value) const noexcept {
		if (value) DeleteObject(value);
	}
};

using GdiRegionPtr = std::unique_ptr<std::remove_pointer_t<HRGN>, GdiRegionRelease>;

class NativeDcClip final {
	HDC dc_ = nullptr;
	int saved_state_ = 0;
	GdiRegionPtr region_;
	bool valid_ = false;

	public:
	NativeDcClip(
		IDWriteBitmapRenderTarget *target,
		std::span<wxRect const> clip,
		std::string& error) {
		dc_ = target ? target->GetMemoryDC() : nullptr;
		if (!dc_) {
			error = "DirectWrite grid raster DC is unavailable";
			return;
		}

		region_.reset(CreateRectRgn(0, 0, 0, 0));
		if (!region_) {
			error = "failed to allocate DirectWrite grid clip region";
			return;
		}
		for (auto const& rect : clip) {
			GdiRegionPtr part(CreateRectRgn(rect.x, rect.y, rect.x + rect.width, rect.y + rect.height));
			if (!part || CombineRgn(region_.get(), region_.get(), part.get(), RGN_OR) == ERROR) {
				error = "failed to build DirectWrite grid clip region";
				return;
			}
		}

		saved_state_ = SaveDC(dc_);
		if (!saved_state_ || SelectClipRgn(dc_, region_.get()) == ERROR) {
			error = "failed to apply DirectWrite grid clip region";
			return;
		}
		valid_ = true;
	}

	~NativeDcClip() {
		if (saved_state_)
			RestoreDC(dc_, saved_state_);
	}

	[[nodiscard]] bool valid() const noexcept { return valid_; }
};
#endif

double ElapsedMilliseconds(std::chrono::steady_clock::time_point started) noexcept {
	return std::chrono::duration<double, std::milli>(
			   std::chrono::steady_clock::now() - started)
		.count();
}

// wxMSW supplies right-origin coordinates for mirrored windows. The raster
// surface always stores pixels from the left, with glyphs in reading order.
struct GridRasterLayout {
	int width = 0;
	bool right_to_left = false;

	[[nodiscard]] int RasterX(int x, int extent) const noexcept {
		return right_to_left ? width - x - extent : x;
	}
};

#ifdef _WIN32
struct NativePixels {
	std::uint32_t *top = nullptr;
	int stride = 0;

	void Fill(wxRect const& rect, agi::Color const& color) const {
		if (rect.IsEmpty() || color.a == 255) return;
		auto const rgb = (color.r << 16) | (color.g << 8) | color.b;
		auto const blend = [alpha = color.a](unsigned src, unsigned dst) {
			return (src * (255 - alpha) + (dst & 255) * alpha + 127) / 255;
		};
		for (int y = rect.y; y < rect.y + rect.height; ++y) {
			auto *row = top + y * stride + rect.x;
			if (!color.a) {
				std::fill_n(row, rect.width, 0xff000000u | rgb);
				continue;
			}
			for (int x = 0; x < rect.width; ++x) {
				auto const dst = row[x];
				row[x] = 0xff000000u | (blend(color.r, dst >> 16) << 16) | (blend(color.g, dst >> 8) << 8) | blend(color.b, dst);
			}
		}
	}
};
#endif

struct RasterSurface {
#ifdef _WIN32
	NativePixels pixels;
	ComPtr<IDWriteBitmapRenderTarget> bitmap;
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
	// Release the borrowed Skia surface before the bitmap owning its pixels.
	std::unique_ptr<SkiaGridSurface> skia;
#endif
	[[nodiscard]] GridTextTarget& TextTarget() const {
#ifdef _WIN32
		return *bitmap;
#else
		return skia->Canvas();
#endif
	}
};

class GridRasterColumnPainter final : public GridColumnPainter {
	RasterSurface *surface_;
	std::span<wxRect const> clip_;
	GridTextBackend& text_;
	GridRasterLayout layout_;
	agi::Color text_color_;
	agi::Color row_background_;
	std::string error_;

	void ThrowIfFailed(bool ok) {
		if (!ok)
			throw std::runtime_error(error_.empty() ? "grid text backend failed" : error_);
	}

#ifdef _WIN32
	bool pending_gdi_ = false;
	void SynchronizePixels() {
		if (pending_gdi_ && !GdiFlush())
			throw std::runtime_error("DirectWrite grid flush failed");
		pending_gdi_ = false;
	}
#endif

	public:
	GridRasterColumnPainter(GridTextBackend& text, RasterSurface *surface = nullptr,
							std::span<wxRect const> clip = {}, GridRasterLayout layout = {})
		: surface_(surface), clip_(clip), text_(text), layout_(layout) {}

	void SetFont(wxFont const& font) override {
		error_.clear();
		ThrowIfFailed(text_.SetFont(font, error_));
	}

	void Clear(agi::Color const& color) override {
		if (!surface_) return;
#ifdef _WIN32
		SynchronizePixels();
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (surface_->skia) return surface_->skia->Clear(color);
#endif
#ifdef _WIN32
		for (auto const& rect : clip_) surface_->pixels.Fill(rect, color);
#endif
	}

	void MeasureText(std::string const& utf8, int& width, int& height) override {
		if (utf8.empty()) return;
		wxString const converted = wxString::FromUTF8(utf8);
		MeasureText(std::wstring(converted.wx_str()), width, height);
	}

	void MeasureText(std::wstring const& text, int& width, int& height) override {
		if (text.empty()) return;
		error_.clear();
		if (!text_.Measure(text, width, height, error_)) throw GridMeasurementError(error_);
	}

	void DrawText(std::string const& utf8, int x, int y) override {
		if (utf8.empty() || !surface_) return;
		wxString const converted = wxString::FromUTF8(utf8);
		DrawText(std::wstring(converted.wx_str()), x, y);
	}

	void DrawText(std::wstring const& text, int x, int y) override {
		if (text.empty() || !surface_) return;
		error_.clear();
		if (layout_.right_to_left) {
			int width = 0;
			int height = 0;
			MeasureText(text, width, height);
			x = layout_.RasterX(x, width);
		}
#ifdef _WIN32
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (surface_->skia) surface_->skia->BeforeText();
#endif
		pending_gdi_ = true;
#endif
		ThrowIfFailed(text_.Draw(surface_->TextTarget(), text, x, y, text_color_, error_));
	}

	void FillRectangle(int x, int y, int width, int height, agi::Color const& color) override {
		if (!surface_ || width <= 0 || height <= 0) return;
		wxRect const rect(layout_.RasterX(x, width), y, width, height);
#ifdef _WIN32
		SynchronizePixels();
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (surface_->skia) return surface_->skia->Fill(rect, color);
#endif
#ifdef _WIN32
		// wxRegionIterator enumerates a disjoint decomposition of the union.
		for (auto const& clip : clip_) surface_->pixels.Fill(rect.Intersect(clip), color);
#endif
	}

	void DrawLine(int x0, int y0, int x1, int y1, agi::Color const& color) override {
		if (!surface_) return;
		if (y0 == y1) {
			FillRectangle(std::min(x0, x1), y0, std::abs(x1 - x0) + 1, 1, color);
			return;
		}
		if (x0 == x1) {
			FillRectangle(x0, std::min(y0, y1), 1, std::abs(y1 - y0) + 1, color);
			return;
		}
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (surface_->skia) {
#ifdef _WIN32
			SynchronizePixels();
#endif
			return surface_->skia->Line(layout_.RasterX(x0, 1), y0, layout_.RasterX(x1, 1), y1, color);
		}
#endif
		int const dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
		int const sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
		int error = dx + dy;
		for (;;) {
			FillRectangle(x0, y0, 1, 1, color);
			if (x0 == x1 && y0 == y1) break;
			int const twice = 2 * error;
			if (twice >= dy) {
				error += dy;
				x0 += sx;
			}
			if (twice <= dx) {
				error += dx;
				y0 += sy;
			}
		}
	}

	void StrokeRectangle(int x, int y, int width, int height, agi::Color const& color) override {
		if (width <= 0 || height <= 0) return;
		FillRectangle(x, y, width, 1, color);
		if (height > 1) FillRectangle(x, y + height - 1, width, 1, color);
		FillRectangle(x, y + 1, 1, height - 2, color);
		if (width > 1) FillRectangle(x + width - 1, y + 1, 1, height - 2, color);
	}

	void SetTextColor(agi::Color const& color) override { text_color_ = color; }
	[[nodiscard]] agi::Color CurrentTextColor() const override { return text_color_; }
	void SetRowBackground(agi::Color const& color) override { row_background_ = color; }
	[[nodiscard]] agi::Color CurrentRowBackground() const override { return row_background_; }
};

bool ValidRasterSize(int width, int height) noexcept {
	if (width <= 0 || height <= 0 || width > MaxRasterDimension || height > MaxRasterDimension)
		return false;
	auto const pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
	return pixels <= MaxRasterStorageBytes / (4u * RasterBufferCount);
}

} // namespace

struct GridRasterRenderer::Impl {
#ifdef _WIN32
	std::shared_ptr<aegisub::font::DWriteRuntime const> dwrite_runtime;
#ifdef AEGISUB_GRID_RASTER_SMOKE
	unsigned fail_blit = 0;
#endif
#else
	wxBitmap bitmap;
#endif
	SubtitleGridRendererBackend backend;
	RasterSurface surface;
	bool initialized = false;
	std::unique_ptr<GridTextBackend> text;
	GridRasterRendererStats stats;
	int width = 0;
	int height = 0;

	explicit Impl(SubtitleGridRendererBackend backend) : backend(backend) {
#ifdef _WIN32
		if (backend == SubtitleGridRendererBackend::Native) return;
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (backend == SubtitleGridRendererBackend::Skia) return;
#endif
		throw std::invalid_argument("unavailable grid renderer");
	}

	bool EnsureTarget(wxSize const& size, std::string& error) {
		auto const new_width = size.GetWidth();
		auto const new_height = size.GetHeight();
		if (!ValidRasterSize(new_width, new_height)) {
			error = "invalid or excessive subtitle grid raster dimensions";
			return false;
		}
		if (width == new_width && height == new_height) return true;
		initialized = false;
		RasterSurface candidate;
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (backend == SubtitleGridRendererBackend::Skia) candidate.skia = std::make_unique<SkiaGridSurface>();
#endif
#ifdef _WIN32
		if (!dwrite_runtime)
			dwrite_runtime = aegisub::font::DWriteRuntime::Acquire(
				aegisub::font::DWriteRuntimeMode::SystemOnly);
		if (!dwrite_runtime || !dwrite_runtime->available()) {
			error = "system DirectWrite bitmap raster target is unavailable";
			return false;
		}

		IDWriteBitmapRenderTarget *raw_target = nullptr;
		if (FAILED(dwrite_runtime->gdi_interop()->CreateBitmapRenderTarget(
				nullptr, new_width, new_height, &raw_target)) ||
			!raw_target) {
			error = "failed to allocate DirectWrite subtitle grid bitmap target";
			return false;
		}
		ComPtr<IDWriteBitmapRenderTarget> candidate_target(raw_target);
		if (FAILED(candidate_target->SetPixelsPerDip(1.f))) {
			error = "failed to configure DirectWrite subtitle grid bitmap target";
			return false;
		}

		auto const memory_dc = candidate_target->GetMemoryDC();
		auto const bitmap_handle = memory_dc
									   ? static_cast<HBITMAP>(GetCurrentObject(memory_dc, OBJ_BITMAP))
									   : nullptr;
		DIBSECTION section{};
		auto const object_bytes = bitmap_handle
									  ? GetObjectW(bitmap_handle, sizeof(section), &section)
									  : 0;
		auto const& bitmap = section.dsBm;
		auto const& header = section.dsBmih;
		bool const valid_size = bitmap.bmWidth == new_width && bitmap.bmHeight == new_height && (header.biHeight == new_height || header.biHeight == -new_height);
		bool const valid_stride = bitmap.bmWidthBytes >= new_width * 4 && bitmap.bmWidthBytes % 4 == 0 && static_cast<std::size_t>(bitmap.bmWidthBytes) <= MaxRasterStorageBytes / new_height;
		bool const valid_format = bitmap.bmBitsPixel == 32 && bitmap.bmPlanes == 1 && header.biCompression == BI_RGB;
		if (object_bytes != sizeof(section) || !bitmap.bmBits || !valid_size || !valid_stride || !valid_format) {
			error = "unsupported DirectWrite grid DIB, expected 32bpp RGB with matching dimensions and stride";
			return false;
		}

		// GetObject may report an unsigned DIB height even for a top-down DC.
		// Check the physical first row once, before the initial complete paint.
		auto *bits = static_cast<std::uint32_t *>(bitmap.bmBits);
		int const stride = bitmap.bmWidthBytes / 4;
		if (!SetPixelV(memory_dc, 0, 0, RGB(1, 2, 3)) || (new_height > 1 && !SetPixelV(memory_dc, 0, new_height - 1, RGB(3, 2, 1))) || !GdiFlush()) {
			error = "failed to verify grid bitmap orientation";
			return false;
		}
		bool const top_down = (*bits & 0xffffff) == 0x010203;
		auto *last = bits + (new_height - 1) * stride;
		if (!top_down && ((*bits & 0xffffff) != 0x030201 || (*last & 0xffffff) != 0x010203)) {
			error = "unsupported DirectWrite bitmap pixel layout";
			return false;
		}
		candidate.pixels = {.top = top_down ? bits : last, .stride = top_down ? stride : -stride};
		candidate.bitmap = std::move(candidate_target);
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (candidate.skia && (!top_down || !candidate.skia->Wrap(new_width, new_height, bits, bitmap.bmWidthBytes))) {
			error = "failed to wrap DirectWrite grid bitmap";
			return false;
		}
#endif
#else
		wxBitmap candidate_bitmap(new_width, new_height, 32);
		if (!candidate_bitmap.IsOk() || !candidate.skia->Allocate(new_width, new_height)) {
			error = "failed to allocate subtitle grid raster surface";
			return false;
		}
		bitmap = std::move(candidate_bitmap);
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		surface.skia.reset();
#endif
		surface = std::move(candidate);
		width = new_width;
		height = new_height;
		++stats.surface_allocations;
		return true;
	}

	bool EnsureText(std::string& error) {
		if (text) return true;
		text = CreateGridTextBackend(error);
		return text != nullptr;
	}

	bool CopyAndPresent(
		wxDC& target,
		wxRegion const& update_region,
		GridRasterLayout layout,
		GridRasterFrameTrace& trace,
		std::string& error) {
#ifndef _WIN32
		SkPixmap source;
		if (!surface.skia->PeekPixels(source)) {
			error = "subtitle grid raster pixels are unavailable";
			return false;
		}
		if (source.colorType() != kBGRA_8888_SkColorType && source.colorType() != kRGBA_8888_SkColorType) {
			error = "unexpected subtitle grid raster pixel format";
			return false;
		}
#endif

		std::vector<wxRect> rects;
		for (wxRegionIterator it(update_region); it; ++it) {
			auto rect = it.GetRect().Intersect(wxRect(0, 0, layout.width, height));
			if (rect.width > 0 && rect.height > 0)
				rects.push_back(rect);
		}
		if (rects.empty())
			return true;
		trace.dirty_rectangles = rects.size();
		for (auto const& rect : rects)
			trace.dirty_pixels += static_cast<unsigned long long>(rect.width) * static_cast<unsigned long long>(rect.height);

		auto const copy_started = std::chrono::steady_clock::now();
#ifdef _WIN32
		trace.copy_ms = ElapsedMilliseconds(copy_started);
		auto const source_dc = surface.bitmap->GetMemoryDC();
		auto const destination_dc = static_cast<HDC>(target.GetHandle());
		if (!source_dc || !destination_dc) {
			error = "subtitle grid native presentation DC is unavailable";
			return false;
		}
#else
		{
			wxAlphaPixelData destination(bitmap);
			if (!destination) {
				error = "subtitle grid presentation bitmap cannot be mapped";
				return false;
			}

			for (auto const& rect : rects) {
				for (int y = rect.y; y < rect.y + rect.height; ++y) {
					wxAlphaPixelData::Iterator out(destination);
					out.MoveTo(destination, rect.x, y);
					auto const *in = static_cast<std::uint8_t const *>(source.addr(rect.x, y));
					for (int x = 0; x < rect.width; ++x, ++out, in += 4) {
						if (source.colorType() == kBGRA_8888_SkColorType) {
							out.Red() = in[2];
							out.Green() = in[1];
							out.Blue() = in[0];
						}
						else {
							out.Red() = in[0];
							out.Green() = in[1];
							out.Blue() = in[2];
						}
						out.Alpha() = 255;
					}
				}
				stats.copied_bytes += static_cast<unsigned long long>(rect.width) * static_cast<unsigned long long>(rect.height) * 4ull;
				trace.copied_bytes += static_cast<unsigned long long>(rect.width) * static_cast<unsigned long long>(rect.height) * 4ull;
			}
		}
		bitmap.ResetAlpha();
		trace.copy_ms = ElapsedMilliseconds(copy_started);
#endif

		auto const present_started = std::chrono::steady_clock::now();
#ifdef _WIN32
		for (auto const& rect : rects) {
			// BitBlt takes an exclusive right edge on a mirrored DC. Logical x=0 maps to the last pixel.
			int const dest_x = layout.right_to_left ? rect.x - 1 : rect.x;
			auto dc = destination_dc;
#ifdef AEGISUB_GRID_RASTER_SMOKE
			if (fail_blit && --fail_blit == 0) dc = nullptr;
#endif
			if (BitBlt(dc, dest_x, rect.y, rect.width, rect.height,
					   source_dc, layout.RasterX(rect.x, rect.width), rect.y, SRCCOPY | NOMIRRORBITMAP) == FALSE) {
				error = "subtitle grid native bitmap blit failed";
				return false;
			}
		}
		// Complete queued reads of the DIB before its next CPU write or destruction.
		if (!GdiFlush()) {
			error = "subtitle grid native bitmap submission failed";
			return false;
		}
#else
		wxMemoryDC memory(bitmap);
		if (!memory.IsOk()) {
			error = "failed to select subtitle grid presentation bitmap";
			return false;
		}
		for (auto const& rect : rects) {
			if (!target.Blit(rect.x, rect.y, rect.width, rect.height,
							 &memory, rect.x, rect.y, wxCOPY, false)) {
				error = "subtitle grid bitmap blit failed";
				return false;
			}
		}
		memory.SelectObject(wxNullBitmap);
#endif
		trace.present_ms = ElapsedMilliseconds(present_started);
		return true;
	}
};

GridRasterRenderer::GridRasterRenderer(SubtitleGridRendererBackend backend)
	: impl_(std::make_unique<Impl>(backend)) {
}

GridRasterRenderer::~GridRasterRenderer() = default;

bool GridRasterRenderer::Paint(
	wxDC& target,
	wxSize const& size,
	wxRegion const& update_region,
	wxFont const& font,
	std::function<void(GridColumnPainter&)> const& paint,
	double plan_ms,
	std::string& error) {
	auto const frame_started = std::chrono::steady_clock::now();
	GridRasterFrameTrace trace;
	trace.plan_ms = std::max(0.0, plan_ms);
	++impl_->stats.frame_attempts;
	bool const initialize = NeedsFullPaint(size);
	impl_->initialized = false;
	auto fail = [&] {
		++impl_->stats.fallback_count;
		trace.total_ms = trace.plan_ms + ElapsedMilliseconds(frame_started);
		impl_->stats.last_frame = trace;
		return false;
	};
	if (!impl_->EnsureTarget(size, error) || !impl_->EnsureText(error)) return fail();
	trace.text_before = impl_->text->Stats();
	auto const& text_before = trace.text_before;
	PaintTrace::Timer clipping(PaintStage::Clip);

	GridRasterLayout layout{.width = impl_->width};
#ifdef _WIN32
	layout.right_to_left = target.GetLayoutDirection() == wxLayout_RightToLeft;
#endif
	std::vector<wxRect> clip;
	wxRect const bounds(0, 0, layout.width, impl_->height);
	if (initialize)
		clip.push_back(bounds);
	else {
		for (wxRegionIterator it(update_region); it; ++it) {
			auto rect = it.GetRect().Intersect(bounds);
			if (rect.IsEmpty()) continue;
			rect.x = layout.RasterX(rect.x, rect.width);
			clip.push_back(rect);
		}
	}
	auto& surface = impl_->surface;
	auto const paint_started = std::chrono::steady_clock::now();
	try {
#ifdef _WIN32
		NativeDcClip native_clip(surface.bitmap.get(), clip, error);
		if (!native_clip.valid()) return fail();
#endif
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		if (surface.skia) surface.skia->Begin(clip);
		auto restore = agi::make_scope_exit([&] { if (surface.skia) surface.skia->End(); });
#endif
		clipping.Stop();
		GridRasterColumnPainter painter(*impl_->text, &surface, clip, layout);
		painter.SetFont(font);
		paint(painter);
	}
	catch (std::exception const& e) {
		error = e.what();
		trace.paint_ms = ElapsedMilliseconds(paint_started);
		return fail();
	}
	trace.paint_ms = ElapsedMilliseconds(paint_started);
	auto const text_after = impl_->text->Stats();
	trace.text_layout_ms = std::max(0.0, text_after.layout_ms - text_before.layout_ms);
	trace.text_raster_ms = std::max(0.0, text_after.raster_ms - text_before.raster_ms);
	trace.geometry_raster_ms = std::max(
		0.0, trace.paint_ms - trace.text_layout_ms - trace.text_raster_ms);
	trace.text_cache = text_after;

	if (!impl_->CopyAndPresent(target, update_region, layout, trace, error)) return fail();
	impl_->initialized = true;
	++impl_->stats.frames_presented;
	trace.valid = true;
	trace.total_ms = trace.plan_ms + ElapsedMilliseconds(frame_started);
	impl_->stats.last_frame = trace;
	return true;
}

std::unique_ptr<GridColumnPainter> GridRasterRenderer::CreateMeasurementPainter(
	wxFont const& font,
	std::string& error) {
	if (!impl_->EnsureText(error))
		return {};
	auto painter = std::make_unique<GridRasterColumnPainter>(*impl_->text);
	try {
		painter->SetFont(font);
	}
	catch (std::exception const& e) {
		error = e.what();
		return {};
	}
	return painter;
}

void GridRasterRenderer::InvalidateSystemFonts() noexcept {
	impl_->initialized = false;
	if (impl_->text) impl_->text->InvalidateSystemFonts();
}

bool GridRasterRenderer::NeedsFullPaint(wxSize const& size) const noexcept {
	return !impl_->initialized || impl_->width != size.GetWidth() || impl_->height != size.GetHeight();
}

#if defined(AEGISUB_GRID_RASTER_SMOKE) && defined(_WIN32)
void GridRasterRenderer::FailBlitForTest(unsigned index) noexcept {
	impl_->fail_blit = index;
}
#endif

GridRasterRendererStats GridRasterRenderer::Stats() const noexcept {
	return impl_->stats;
}

} // namespace aegisub::grid
