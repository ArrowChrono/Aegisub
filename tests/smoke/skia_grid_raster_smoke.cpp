#include "grid_column_painter.h"
#include "grid_raster_renderer.h"

#include <libaegisub/color.h>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/font.h>
#include <wx/init.h>
#include <wx/rawbmp.h>
#include <wx/region.h>

#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

// GTK font/bitmap APIs need a real GUI app, not wxInitializer's console fallback.
#ifdef __WXGTK__
wxIMPLEMENT_APP_NO_MAIN(wxApp);
#endif

namespace {

struct Rgb {
	unsigned char red = 0;
	unsigned char green = 0;
	unsigned char blue = 0;
};

Rgb ReadPixel(wxBitmap& bitmap, int x, int y) {
	wxAlphaPixelData data(bitmap);
	if (!data)
		throw std::runtime_error("failed to map smoke output bitmap");
	wxAlphaPixelData::Iterator pixel(data);
	pixel.MoveTo(data, x, y);
	return {pixel.Red(), pixel.Green(), pixel.Blue()};
}

bool Near(Rgb actual, Rgb expected, int tolerance = 3) {
	auto close = [tolerance](unsigned char lhs, unsigned char rhs) {
		return std::abs(static_cast<int>(lhs) - static_cast<int>(rhs)) <= tolerance;
	};
	return close(actual.red, expected.red)
		&& close(actual.green, expected.green)
		&& close(actual.blue, expected.blue);
}

int CountNonWhitePixels(wxBitmap& bitmap, wxRect const& area) {
	wxAlphaPixelData data(bitmap);
	if (!data)
		throw std::runtime_error("failed to map smoke text area");
	int count = 0;
	for (int y = area.y; y < area.y + area.height; ++y) {
		wxAlphaPixelData::Iterator pixel(data);
		pixel.MoveTo(data, area.x, y);
		for (int x = 0; x < area.width; ++x, ++pixel) {
			if (pixel.Red() < 245 || pixel.Green() < 245 || pixel.Blue() < 245)
				++count;
		}
	}
	return count;
}

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

} // namespace

int main() {
	try {
		wxInitializer wx;
		Require(wx.IsOk(), "wxWidgets initialization failed");

		constexpr int width = 220;
		constexpr int height = 90;
		wxBitmap output(width, height, 32);
		Require(output.IsOk(), "failed to allocate smoke output bitmap");
		wxMemoryDC target(output);
		Require(target.IsOk(), "failed to select smoke output bitmap");

		wxFont font(wxFontInfo(12).Family(wxFONTFAMILY_SWISS));
#ifdef AEGISUB_WITH_SKIA_SUBTITLE_GRID
		constexpr auto backend = aegisub::grid::SubtitleGridRendererBackend::Skia;
#else
		constexpr auto backend = aegisub::grid::SubtitleGridRendererBackend::Native;
#endif
		aegisub::grid::GridRasterRenderer renderer(backend);
		std::string error;
		wxRegion full(0, 0, width, height);
		auto painted = renderer.Paint(
			target, wxSize(width, height), full, font,
			[](GridColumnPainter& painter) {
				painter.Clear(agi::Color(255, 255, 255));
				painter.FillRectangle(4, 4, 20, 10, agi::Color(220, 30, 40));
				painter.DrawLine(30, 2, 30, 25, agi::Color(20, 70, 220));
				painter.StrokeRectangle(36, 3, 28, 18, agi::Color(20, 150, 70));
				painter.SetTextColor(agi::Color(0, 0, 0));
				painter.DrawText(L"DirectWrite: Latin \u4e2d\u6587 \u0645\u0631\u062d\u0628\u0627", 8, 34);
			}, 0.0, error);
		Require(painted, error.c_str());
		target.SelectObject(wxNullBitmap);

		Require(Near(ReadPixel(output, 1, 1), {255, 255, 255}),
			"opaque clear color mismatch");
		Require(Near(ReadPixel(output, 8, 8), {220, 30, 40}),
			"filled rectangle mismatch");
		Require(Near(ReadPixel(output, 30, 8), {20, 70, 220}),
			"vertical 1px rule mismatch");
		Require(Near(ReadPixel(output, 36, 3), {20, 150, 70}),
			"outline rectangle mismatch");
		Require(CountNonWhitePixels(output, wxRect(8, 34, 200, 30)) > 30,
			"DirectWrite produced no visible multilingual glyph pixels");
		wxRegion partial(0, 0, 3, 3);
		error.clear();
		// Raw readback marks a 32bpp wxBitmap as alpha-bearing. The production
		// paint target is opaque, so restore the same contract before reselecting
		// this test bitmap into a memory DC.
		output.ResetAlpha();
		target.SelectObject(output);
		painted = renderer.Paint(
			 target, wxSize(width, height), partial, font,
			[](GridColumnPainter& painter) {
				painter.Clear(agi::Color(20, 180, 120));
				painter.SetTextColor(agi::Color(0, 0, 0));
				painter.DrawText(L"clip clip clip", 0, 0);
			}, 0.0, error);
		Require(painted, error.c_str());
		target.SelectObject(wxNullBitmap);
		Require(Near(ReadPixel(output, 1, 1), {20, 180, 120}),
			"partial dirty clear did not update its clipped pixels");
		Require(Near(ReadPixel(output, 8, 8), {220, 30, 40}),
			"partial dirty frame changed retained pixels outside the clip");

		auto const misses_before_font_change =
			renderer.Stats().last_frame.text_cache.layout_misses;
		renderer.InvalidateSystemFonts();
		wxRect const text_rect(8, 34, 200, 30);
		wxRegion text_region(text_rect);
		output.ResetAlpha();
		target.SelectObject(output);
		error.clear();
		painted = renderer.Paint(
			target, wxSize(width, height), text_region, font,
			[](GridColumnPainter& painter) {
				painter.Clear(agi::Color(255, 255, 255));
				painter.SetTextColor(agi::Color(0, 0, 0));
				painter.DrawText(L"DirectWrite: Latin \u4e2d\u6587 \u0645\u0631\u062d\u0628\u0627", 8, 34);
			}, 0.0, error);
		Require(painted, error.c_str());
		target.SelectObject(wxNullBitmap);
		Require(CountNonWhitePixels(output, text_rect) > 30,
			"font invalidation repaint produced no text");
		Require(renderer.Stats().last_frame.text_cache.layout_misses > misses_before_font_change,
			"font invalidation reused a stale layout");
		auto const partial_text = output.ConvertToImage().GetSubImage(text_rect);
		output.ResetAlpha();
		target.SelectObject(output);
		error.clear();
		painted = renderer.Paint(
			target, wxSize(width, height), full, font,
			[](GridColumnPainter& painter) {
				painter.Clear(agi::Color(255, 255, 255));
				painter.SetTextColor(agi::Color(0, 0, 0));
				painter.DrawText(L"DirectWrite: Latin \u4e2d\u6587 \u0645\u0631\u062d\u0628\u0627", 8, 34);
			}, 0.0, error);
		Require(painted, error.c_str());
		target.SelectObject(wxNullBitmap);
		auto const full_text = output.ConvertToImage().GetSubImage(text_rect);
		Require(std::memcmp(partial_text.GetData(), full_text.GetData(), text_rect.width * text_rect.height * 3) == 0,
			"partial text repaint and full repaint disagree");

		auto const stats = renderer.Stats();
		Require(stats.surface_allocations == 1,
			"stable-size repaint unexpectedly reallocated the raster target");
		Require(stats.frames_presented == 4,
			"not every smoke frame was presented");
#ifdef _WIN32
		Require(stats.copied_bytes == 0,
			"Windows shared DirectWrite DIB unexpectedly copied pixels");
#else
		Require(stats.copied_bytes
			== static_cast<unsigned long long>(
				2 * width * height * 4 + 3 * 3 * 4
				+ text_rect.width * text_rect.height * 4),
			"dirty-region copied-byte accounting mismatch");
#endif
		Require(stats.last_frame.valid
			&& stats.last_frame.dirty_rectangles == 1
			&& stats.last_frame.dirty_pixels == width * height
#ifdef _WIN32
			&& stats.last_frame.copied_bytes == 0,
#else
			&& stats.last_frame.copied_bytes
				== static_cast<unsigned long long>(width * height * 4),
#endif
			"last-frame dirty-region instrumentation mismatch");
		Require(stats.last_frame.text_cache.layout_entries > 0,
			"DirectWrite layout cache instrumentation reported no retained entries");
		Require(stats.last_frame.text_cache.layout_hits > stats.last_frame.text_before.layout_hits,
			"repeated text missed the shared layout cache");

#ifdef _WIN32
		// The native window measures x from the right. The retained DIB stores
		// physical pixels, including the normally oriented glyphs in each cell.
		wxBitmap ltr(width, height, 32);
		wxBitmap rtl(width, height, 32);
		int text_width = 0;
		int text_height = 0;
		auto paint_marker = [&](GridColumnPainter& painter) {
			painter.Clear(agi::Color(255, 255, 255));
			painter.FillRectangle(4, 4, 20, 10, agi::Color(220, 30, 40));
			painter.SetTextColor(agi::Color(0, 0, 0));
			painter.MeasureText(L"Fold", text_width, text_height);
			painter.DrawText(L"Fold", 4, 34);
		};
		for (auto direction : {wxLayout_LeftToRight, wxLayout_RightToLeft}) {
			target.SelectObject(direction == wxLayout_LeftToRight ? ltr : rtl);
			target.SetLayoutDirection(direction);
			painted = renderer.Paint(target, wxSize(width, height), full, font, paint_marker, 0.0, error);
			Require(painted, error.c_str());
			target.SelectObject(wxNullBitmap);
		}
		constexpr Rgb marker{.red = 220, .green = 30, .blue = 40};
		constexpr Rgb background{.red = 255, .green = 255, .blue = 255};
		Require(Near(ReadPixel(rtl, width - 9, 8), marker) && Near(ReadPixel(rtl, 8, 8), background),
			"RTL grid marker is not at its right-origin hit target");
		wxRect const ltr_text(4, 34, text_width, text_height);
		wxRect const rtl_text(width - 4 - text_width, 34, text_width, text_height);
		Require(CountNonWhitePixels(ltr, ltr_text) > 0, "missing reference glyphs");
		auto const reference = ltr.ConvertToImage().GetSubImage(ltr_text);
		auto const actual = rtl.ConvertToImage().GetSubImage(rtl_text);
		Require(std::memcmp(reference.GetData(), actual.GetData(), text_width * text_height * 3) == 0,
			"RTL grid glyph pixels differ from the unmirrored LTR text");
		rtl.ResetAlpha();
		target.SelectObject(rtl);
		target.SetLayoutDirection(wxLayout_RightToLeft);
		painted = renderer.Paint(target, wxSize(width, height), wxRegion(6, 6, 3, 3), font,
			[](GridColumnPainter& painter) { painter.Clear(agi::Color(20, 180, 120)); }, 0.0, error);
		target.SelectObject(wxNullBitmap);
		Require(painted, error.c_str());
		constexpr Rgb updated{.red = 20, .green = 180, .blue = 120};
		Require(Near(ReadPixel(rtl, width - 8, 7), updated) && Near(ReadPixel(rtl, width - 6, 7), marker),
			"partial RTL repaint did not update exactly the dirty area on the right");

		output.ResetAlpha();
		target.SelectObject(output);
		target.SetLayoutDirection(wxLayout_LeftToRight);
		wxRegion overlap(0, 0, 20, 12);
		overlap.Union(10, 0, 20, 12);
		overlap.Union(40, 0, 10, 12);
		auto blend = [](GridColumnPainter& painter) {
			painter.Clear(agi::Color(255, 255, 255));
			painter.FillRectangle(-4, 0, 64, 10, agi::Color(255, 0, 0, 128));
			painter.StrokeRectangle(2, 2, 8, 6, agi::Color(0, 0, 0, 128));
		};
		painted = renderer.Paint(target, wxSize(width, height), overlap, font, blend, 0, error);
		Require(painted, error.c_str());
		target.SelectObject(wxNullBitmap);
		Require(Near(ReadPixel(output, 15, 5), {.red = 255, .green = 128, .blue = 128}, 1), "overlap blended twice");
		Require(Near(ReadPixel(output, 2, 2), {.red = 128, .green = 64, .blue = 64}, 1), "outline corner blended twice");
		Require(Near(ReadPixel(output, 30, 5), background), "disjoint clip gap changed");
		output.ResetAlpha();
		target.SelectObject(output);
		for (unsigned index : {1u, 2u}) {
			auto before = renderer.Stats();
			renderer.FailBlitForTest(index);
			Require(!renderer.Paint(target, wxSize(width, height), overlap, font, blend, 0, error), "failed blit presented");
			auto after = renderer.Stats();
			Require(!after.last_frame.valid && after.frames_presented == before.frames_presented
				&& after.fallback_count == before.fallback_count + 1, "blit failure accounting mismatch");
			Require(renderer.NeedsFullPaint(wxSize(width, height)), "partially submitted frame retained as valid");
		}
		Require(!renderer.Paint(target, wxSize(32768, 32768), full, font, blend, 0, error), "excessive target accepted");
		Require(!renderer.Paint(target, wxSize(width, height), full, font, [](GridColumnPainter& p) {
			p.SetTextColor(agi::Color(0, 0, 0, 128));
			p.DrawText(L"unsupported", 0, 0);
		}, 0, error), "failed text draw presented");
		Require(!renderer.Stats().last_frame.valid, "failed draw reported a valid frame");
		auto measure = renderer.CreateMeasurementPainter(font, error);
		Require(measure != nullptr, error.c_str());
		int w = 0, h = 0;
		measure->MeasureText(L"a\u0301 \u4e2d \u05d0\u05d1", w, h);
		Require(w > 0 && h > 0, "mixed script measurement is empty");
		for (int i = 0; i < 520; ++i) measure->MeasureText(std::to_wstring(i), w, h);
		painted = renderer.Paint(target, wxSize(width, height), full, font, paint_marker, 0, error);
		Require(painted, error.c_str());
		auto cache = renderer.Stats().last_frame.text_cache;
		Require(cache.layout_evictions > 0 && cache.layout_entries <= 512 && cache.layout_bytes <= 8u * 1024u * 1024u,
			"measurement and painting did not share a bounded cache");
		auto resources = [] {
			auto process = GetCurrentProcess();
			DWORD handles = 0;
			PROCESS_MEMORY_COUNTERS_EX memory{};
			Require(GetProcessHandleCount(process, &handles) &&
				K32GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory), sizeof(memory)),
				"cannot sample grid process resources");
			auto gdi = GetGuiResources(process, GR_GDIOBJECTS);
			Require(gdi > 0, "cannot sample grid GDI objects");
			std::cout << "gdi=" << gdi << " handles=" << handles << " private=" << memory.PrivateUsage << '\n';
			return gdi;
		};
		auto const initial_gdi = resources();
		for (int cycle = 0; cycle < 8; ++cycle) {
			aegisub::grid::GridRasterRenderer resized(backend);
			for (int delta : {0, 16, 1, 0}) {
				wxSize size(width - delta, height - delta);
				Require(resized.NeedsFullPaint(size), "resize did not invalidate the surface");
				painted = resized.Paint(target, size, partial, font, paint_marker, 0, error);
				Require(painted, error.c_str());
				Require(!resized.NeedsFullPaint(size) && resized.Stats().last_frame.dirty_pixels == 9,
					"initialization changed the submitted dirty region");
			}
		}
		Require(resources() == initial_gdi, "GDI object count changed after repeated resize and destruction");
		target.SelectObject(wxNullBitmap);
#endif

		std::cout << aegisub::grid::SubtitleGridRendererBackendName(backend) << " grid raster smoke passed\n";
		return 0;
	}
	catch (std::exception const& error) {
		std::cerr << "grid raster smoke failed: " << error.what() << '\n';
		return 1;
	}
}
