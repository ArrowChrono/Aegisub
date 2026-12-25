#ifdef WITH_LIBPLACEBO

#ifdef _WIN32

#include "../../src/video_frame.h"
#include "../../src/subtitle_overlay.h"
#include "../../src/video_renderer_error.h"
#include "../../src/video_renderer_placebo_runtime.h"
#include <libaegisub/scope_exit.h>
#include "../../src/video_renderer_placebo_d3d11.h"
#include "placebo_dxgi_window.h"

#include <libaegisub/exception.h>
#include <libaegisub/log.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <eh.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include "placebo_yuv_smoke.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace placebo_smoke;
void SehTranslator(unsigned int code, EXCEPTION_POINTERS *) {
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "SEH exception 0x%08X", code);
	throw std::runtime_error(buffer);
}

std::vector<unsigned char> Capture(PlaceboRendererD3D11& renderer, int width, int height) {
	std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 3);
	renderer.CaptureImage(width, height, pixels);
	return pixels;
}

std::array<RgbColor, 4> QuadrantColors(int frame_index) {
	int const bias = frame_index * 9;
	return {{{
				 .r = static_cast<unsigned char>(std::min(230, 150 + bias)),
				 .g = 30,
				 .b = 40,
			 },
			 {
				 .r = 40,
				 .g = static_cast<unsigned char>(std::min(230, 180 + bias)),
				 .b = 50,
			 },
			 {
				 .r = 50,
				 .g = 60,
				 .b = static_cast<unsigned char>(std::min(230, 190 + bias)),
			 },
			 {
				 .r = static_cast<unsigned char>(std::min(240, 180 + bias)),
				 .g = static_cast<unsigned char>(std::min(235, 190 + bias)),
				 .b = 40,
			 }}};
}

struct BgraScenario {
	VideoFrame storage;
	SourceFrame frame;
};

void FillQuadrantBgraScenario(BgraScenario& scenario, int width, int height, int frame_index) {
	scenario.storage.width = static_cast<std::size_t>(width);
	scenario.storage.height = static_cast<std::size_t>(height);
	scenario.storage.pitch = static_cast<std::size_t>(width + 16) * 4;
	scenario.storage.flipped = false;
	scenario.storage.data.assign(scenario.storage.pitch * (static_cast<std::size_t>(height) + 2), 0);

	auto const colors = QuadrantColors(frame_index);
	for (int y = 0; y < height; ++y) {
		auto *row = scenario.storage.data.data() + static_cast<std::size_t>(y) * scenario.storage.pitch;
		for (int x = 0; x < width; ++x) {
			auto const& color = colors[static_cast<std::size_t>((y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0))];
			auto *pixel = row + static_cast<std::size_t>(x) * 4;
			pixel[0] = color.b;
			pixel[1] = color.g;
			pixel[2] = color.r;
			pixel[3] = 255;
		}
	}
	scenario.frame = MakeSourceFrameView(
		scenario.storage,
		SourceFrameColorMetadata{
			.matrix = "RGB",
			.primaries = "BT.709",
			.transfer = "BT.1886",
			.range = SourceFrameColorRange::Full});
}

BgraScenario MakeQuadrantBgraScenario(int width, int height, int frame_index = 0) {
	BgraScenario scenario;
	FillQuadrantBgraScenario(scenario, width, height, frame_index);
	return scenario;
}

bool ValidateQuadrantCorners(
	std::vector<unsigned char> const& pixels,
	int width,
	int height,
	std::array<RgbColor, 4> const& colors,
	char const *label) {
	return ValidatePixel(pixels, width, 5, 5, colors[0], label, 3) && ValidatePixel(pixels, width, width - 5, 5, colors[1], label, 3) && ValidatePixel(pixels, width, 5, height - 5, colors[2], label, 3) && ValidatePixel(pixels, width, width - 5, height - 5, colors[3], label, 3);
}

bool ValidateNativeSubtitles() {
	PlaceboRendererD3D11 renderer;
	if (!renderer.SupportsDirectOverlay()) {
		std::cerr << "Native subtitles unavailable\n";
		return false;
	}
	auto bgra = MakeQuadrantBgraScenario(64, 64);
	renderer.UploadFrame(bgra.frame);
	SubtitleOverlayStorage storage;
	storage.Reset(64, 64, false);
	storage.has_visible_content = true;
	auto overlay = storage.MakeView(true);
	auto paint = [&](int x, int y, unsigned char blue, unsigned char alpha) {
		for (int row = y; row < y + 8; ++row) {
			for (int col = x; col < x + 8; ++col) {
				auto *pixel = storage.pixels.data() + row * storage.pitch + col * 4;
				pixel[0] = blue;
				pixel[3] = alpha;
			}
		}
	};
	auto draw = [&](SubtitleOverlay const *layer) {
		renderer.UploadOverlay(layer);
		return Capture(renderer, 64, 64);
	};
	paint(4, 4, 128, 128);
	auto pixels = draw(&overlay);
	if (!ValidatePixel(pixels, 64, 8, 8, {.r = 75, .g = 15, .b = 148}, "premultiplied"))
		return false;
	paint(4, 4, 0, 0);
	paint(16, 4, 255, 255);
	SubtitleOverlayDirtyRect dirty[] = {
		{.x = 4, .y = 4, .width = 16, .height = 8},
		{.x = 12, .y = 4, .width = 12, .height = 8}};
	overlay.dirty_rects = dirty;
	overlay.dirty_rect_count = 2;
	pixels = draw(&overlay);
	if (!ValidatePixel(pixels, 64, 8, 8, QuadrantColors(0)[0], "cleared region")
		|| !ValidatePixel(pixels, 64, 18, 8, {.b = 255}, "overlapping dirty rectangles"))
		return false;
	pixels = draw(nullptr);
	if (!ValidatePixel(pixels, 64, 18, 8, QuadrantColors(0)[0], "hide"))
		return false;
	storage.Reset(8, 8, true);
	storage.has_visible_content = true;
	paint(0, 0, 255, 255);
	overlay = storage.MakeView(true);
	overlay.canvas_width = overlay.canvas_height = 64;
	overlay.target_x = 4;
	overlay.target_y = 8;
	pixels = draw(&overlay);
	if (!ValidatePixel(pixels, 64, 8, 52, {.b = 255}, "flipped canvas offset")
		|| !ValidatePixel(pixels, 64, 8, 12, QuadrantColors(0)[0], "flipped original position"))
		return false;
	storage.Reset(64, 64, false);
	storage.has_visible_content = true;
	overlay = storage.MakeView();
	overlay.composition_mode = SubtitleOverlayCompositionMode::OpaqueReplace;
	overlay.premultiplied_alpha = false;
	paint(4, 4, 200, 0);
	pixels = draw(&overlay);
	if (!ValidatePixel(pixels, 64, 8, 8, {.b = 200}, "opaque replacement"))
		return false;
	overlay.has_visible_content = false;
	pixels = draw(&overlay);
	return ValidatePixel(pixels, 64, 8, 8, QuadrantColors(0)[0], "empty overlay");
}

bool ValidateBgra8PlaybackAndResize() {
	constexpr int width = 96;
	constexpr int height = 64;
	auto colors = QuadrantColors(0);

	PlaceboRendererD3D11 renderer;
	BgraScenario bgra = MakeQuadrantBgraScenario(width, height, 0);

	for (int frame_index = 0; frame_index < 4; ++frame_index) {
		FillQuadrantBgraScenario(bgra, width, height, frame_index);
		colors = QuadrantColors(frame_index);

		renderer.UploadFrame(bgra.frame);
		if (renderer.EstimateTextureBytes() == 0) {
			std::cerr << "EstimateTextureBytes returned 0 after upload.\n";
			return false;
		}
		renderer.UploadOverlay(nullptr);
		auto pixels = Capture(renderer, width, height);
		std::cout << "bgra8 frame=" << frame_index << '\n';
		if (!ValidateQuadrantCorners(pixels, width, height, colors, "bgra8"))
			return false;
	}

	// Target recreation across canvas sizes.
	BgraScenario resized = MakeQuadrantBgraScenario(128, 80, 2);
	auto const resized_colors = QuadrantColors(2);
	renderer.UploadFrame(resized.frame);
	auto pixels = Capture(renderer, 128, 80);
	std::cout << "resize 128x80\n";
	if (!ValidateQuadrantCorners(pixels, 128, 80, resized_colors, "resized"))
		return false;

	// Viewport subrect uses bottom-left coordinates and leaves the rest black.
	HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 128, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	if (!hwnd) throw std::runtime_error("Create subrect window");
	auto close = agi::make_scope_exit([&] { DestroyWindow(hwnd); });
	auto check_bars = [&](int w, int h) {
		std::cout << "viewport subrect " << w << 'x' << h << '\n';
		pixels.resize(static_cast<size_t>(w) * h * 3);
		// Inverting premultiplied black produces white only if the bar is opaque.
		auto invert = [](VideoOverlayDrawContext& ctx) {
			ctx.SetInvert();
			ctx.SetLineColour({255, 255, 255}, 1, 1);
			ctx.DrawLine({8.5F, 0.F}, {8.5F, 16.F});
			ctx.ClearInvert();
		};
		RenderViewport const viewport{.x = 16, .y = 16, .width = 64, .height = 32};
		return renderer.DrawWindow(hwnd, viewport, w, h, 96, invert, pixels)
			&& ValidatePixel(pixels, w, 5, 5, {}, "top bar")
			&& ValidatePixel(pixels, w, w - 6, h - 6, {}, "bottom bar")
			&& ValidatePixel(pixels, w, 8, 8, {.r = 255, .g = 255, .b = 255}, "inverted bar")
			&& ValidatePixel(pixels, w, 32, h - 40, resized_colors[0], "subrect top left", 4)
			&& ValidatePixel(pixels, w, 72, h - 24, resized_colors[3], "subrect bottom right", 4);
	};
	// Warp the subtitle and video together without modifying the clean scene.
	SubtitleOverlayStorage marker;
	marker.Reset(8, 8, false);
	marker.has_visible_content = true;
	std::ranges::fill(marker.pixels, 255);
	auto overlay = marker.MakeView(true);
	overlay.canvas_width = 128;
	overlay.canvas_height = 80;
	overlay.target_x = 40;
	overlay.target_y = 12;
	renderer.UploadOverlay(&overlay);
	std::array<float, 9> const warp{1, 0, 32, 0, 1, 12, 0, 0, 1};
	if (!renderer.DrawWindow(hwnd, {.width = 128, .height = 80}, 128, 80, 96, [](VideoOverlayDrawContext&) {}, pixels, &warp)
		|| !ValidatePixel(pixels, 128, 20, 20, {}, "uncovered bar")
		|| !ValidatePixel(pixels, 128, 80, 45, resized_colors[0], "translated top left", 4)
		|| !ValidatePixel(pixels, 128, 76, 28, {.r = 255, .g = 255, .b = 255}, "translated subtitle")
		|| !ValidatePixel(pixels, 128, 44, 16, resized_colors[0], "original subtitle position", 4))
		return false;
	renderer.UploadOverlay(nullptr);
	if (!renderer.DrawWindow(hwnd, {.width = 128, .height = 80}, 128, 80, 96, [](VideoOverlayDrawContext&) {}, pixels)
		|| !ValidatePixel(pixels, 128, 76, 28, resized_colors[1], "clean scene after warp", 4))
		return false;
	if (!check_bars(128, 80)
		|| !renderer.DrawWindow(hwnd, {.width = 128, .height = 80}, 128, 80, 96, [](VideoOverlayDrawContext&) {}, pixels)
		|| !ValidateQuadrantCorners(pixels, 128, 80, resized_colors, "full window")) {
		return false;
	}
	if (SetWindowPos(hwnd, nullptr, 0, 0, 160, 96, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) == FALSE) {
		throw std::runtime_error("Resize subrect window");
	}
	if (!check_bars(160, 96)) {
		return false;
	}

	// libplacebo may log a failed clear even when the native clear left valid pixels.
	for (auto const& entry : agi::log::log->GetMessages()) {
		if (entry.severity <= agi::log::Warning || entry.message.starts_with("Using ")) {
			std::cerr << entry.section << ": " << entry.message << '\n';
		}
		if (entry.severity <= agi::log::Assert) {
			return false;
		}
	}

	// Reset tears the device resources down and reinitializes on demand.
	renderer.Reset();
	if (renderer.EstimateTextureBytes() != 0) {
		std::cerr << "EstimateTextureBytes was not cleared by Reset.\n";
		return false;
	}
	BgraScenario after_reset = MakeQuadrantBgraScenario(96, 64, 1);
	auto const after_reset_colors = QuadrantColors(1);
	renderer.UploadFrame(after_reset.frame);
	pixels = Capture(renderer, 96, 64);
	std::cout << "after reset\n";
	if (!ValidateQuadrantCorners(pixels, 96, 64, after_reset_colors, "after reset"))
		return false;

	// Invalid frame drops the uploaded frame without tearing down the device
	// or the canvas-sized render target.
	renderer.UploadFrame(SourceFrame{});
	if (renderer.EstimateTextureBytes() != static_cast<size_t>(96 * 64 * 4)) {
		std::cerr << "EstimateTextureBytes did not drop the uploaded frame on invalid UploadFrame.\n";
		return false;
	}
	return !renderer.DrawWindow(hwnd, {.width = 96, .height = 64}, 96, 64, 96, [](VideoOverlayDrawContext&) {}, {});
}

bool ValidateNativeBgr24Upload() {
	constexpr int width = 17;
	constexpr int height = 12;
	constexpr int pitch = 52;
	constexpr std::array<std::array<unsigned char, 3>, 4> colors = {{{{13, 87, 221}}, {{255, 191, 3}}, {{178, 42, 0}}, {{61, 207, 129}}}};
	auto color_at = [&](int x, int y) -> auto const& {
		return colors[static_cast<std::size_t>((y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0))];
	};
	auto channel_matches = [](int want, int got) { return std::abs(got - want) <= 1; };
	std::array<unsigned char, pitch * height> bgr = {};
	for (int y = 0; y < height; ++y) {
		auto *pixel = bgr.data() + (y * pitch);
		for (int x = 0; x < width; ++x, pixel += 3) {
			auto const& rgb = color_at(x, y);
			pixel[0] = rgb[2];
			pixel[1] = rgb[1];
			pixel[2] = rgb[0];
		}
	}

	SourceFrame frame;
	frame.output_mode = SourceFrameOutputMode::Native;
	frame.native_format = {
		.format_namespace = SourceFrameNativeFormatNamespace::FFmpegAVPixelFormat,
		.format_id = 3 // AV_PIX_FMT_BGR24
	};
	frame.format_info.color_family = SourceFrameColorFamily::Rgb;
	frame.format_info.plane_count = 1;
	frame.format_info.planes[0] = {
		.components_per_sample = 3,
		.bytes_per_sample = 3,
		.bits_per_component = 8,
		.component_shift = {16, 8, 0, 0}};
	frame.width = width;
	frame.height = height;
	frame.plane_count = 1;
	frame.color.range = SourceFrameColorRange::Full;
	frame.geometry = MakeDefaultSourceFrameGeometry(width, height);

	PlaceboRendererD3D11 renderer;
	for (bool negative_stride : {false, true}) {
		int const first_row = negative_stride ? height - 1 : 0;
		frame.planes[0] = {
			.data = bgr.data() + (first_row * pitch),
			.stride = negative_stride ? -pitch : pitch,
			.width = width,
			.height = height};
		std::cout << "native_bgr24 stride=" << frame.planes[0].stride << '\n';
		renderer.UploadFrame(frame);
		auto const pixels = Capture(renderer, width, height);

		for (int y = 0; y < height; ++y) {
			int const source_y = negative_stride ? height - 1 - y : y;
			auto const *actual = pixels.data() + (y * width * 3);
			for (int x = 0; x < width; ++x, actual += 3) {
				auto const& expected = color_at(x, source_y);
				if (!std::equal(expected.begin(), expected.end(), actual, channel_matches)) {
					std::cerr << "native_bgr24 pixel (" << x << ',' << y << ") expected RGB "
							  << +expected[0] << ',' << +expected[1] << ',' << +expected[2] << ", got "
							  << +actual[0] << ',' << +actual[1] << ',' << +actual[2] << '\n';
					return false;
				}
			}
		}
	}
	return true;
}

}

int main(int argc, char **argv) try {
	std::cout.setf(std::ios::unitbuf);
	std::cerr.setf(std::ios::unitbuf);
	_set_se_translator(SehTranslator);
	agi::log::log = new agi::log::LogSink;

	if (argc == 2 && std::strcmp(argv[1], "--native-window") == 0) {
		auto source = MakeQuadrantBgraScenario(320, 180);
		video_d3d11::prototype::ValidateWindow(source.frame);
	}
	PlaceboRendererD3D11 renderer;
	bool const passed = ValidateNativeSubtitles() && ValidateBgra8PlaybackAndResize() && ValidateNativeBgr24Upload()
		&& ValidateYuvUpload(renderer, [&](int size) { return Capture(renderer, size, size); });
	std::cout << "API " << PL_API_VER << " DLL " << placebo::runtime::GetLoadedLibrary() << " version " << placebo::runtime::GetLoadedVersion() << '\n';
	delete agi::log::log;
	agi::log::log = nullptr;
	std::cout << "placebo-d3d11-smoke " << (passed ? "PASS" : "FAIL") << '\n';
	return passed ? 0 : 3;
}
catch (std::exception const& err) {
	std::cerr << "placebo-d3d11-smoke failed: " << err.what() << '\n';
	return 2;
}
catch (agi::Exception const& err) {
	std::cerr << "placebo-d3d11-smoke failed: " << err.GetMessage() << '\n';
	return 2;
}
catch (...) {
	std::cerr << "placebo-d3d11-smoke failed: unknown exception" << '\n';
	return 2;
}

#else

int main() {
	std::cout << "placebo-d3d11-smoke is currently only implemented on Windows builds." << '\n';
	return 0;
}

#endif

#else

int main() {
	return 0;
}

#endif
