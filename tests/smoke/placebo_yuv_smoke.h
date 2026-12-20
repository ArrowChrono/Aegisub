#pragma once

#include "../../src/ffms_native_format_info.h"
#include "../../src/ivideo_renderer.h"
#include "../../src/video_renderer_placebo_runtime.h"
#include "../../src/video_renderer_placebo_source_frame.h"
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

namespace placebo_smoke {
struct RgbColor {
	unsigned char r = 0;
	unsigned char g = 0;
	unsigned char b = 0;
};

inline bool PixelMatchesRgb(
	std::vector<unsigned char> const& pixels,
	int width,
	int x,
	int y,
	RgbColor expected,
	int tolerance = 2) {
	auto const sample_index = static_cast<std::size_t>(y * width + x) * 3;
	int const dr = std::abs(static_cast<int>(pixels[sample_index + 0]) - expected.r);
	int const dg = std::abs(static_cast<int>(pixels[sample_index + 1]) - expected.g);
	int const db = std::abs(static_cast<int>(pixels[sample_index + 2]) - expected.b);
	return dr <= tolerance && dg <= tolerance && db <= tolerance;
}

inline bool ValidatePixel(
	std::vector<unsigned char> const& pixels,
	int width,
	int x,
	int y,
	RgbColor expected,
	char const *label,
	int tolerance = 3) {
	if (!PixelMatchesRgb(pixels, width, x, y, expected, tolerance)) {
		auto const index = static_cast<std::size_t>(y * width + x) * 3;
		std::cerr << label << " at (" << x << ',' << y << ") expected RGB "
				  << +expected.r << ',' << +expected.g << ',' << +expected.b << ", got "
				  << +pixels[index + 0] << ',' << +pixels[index + 1] << ',' << +pixels[index + 2] << '\n';
		return false;
	}
	return true;
}

template <class Capture>
bool ValidateYuvUpload(IVideoRenderer& renderer, Capture capture) {
	constexpr int size = 32;
	constexpr FFMSNativeFormatIds ids{.nv12 = 1, .p010le = 2, .yuv420p = 3};
	for (int format : {ids.yuv420p, ids.nv12, ids.p010le}) {
		SourceFrame frame;
		frame.output_mode = SourceFrameOutputMode::Native;
		frame.native_format = {.format_namespace = SourceFrameNativeFormatNamespace::FFmpegAVPixelFormat, .format_id = format};
		if (!TryGetFFMSNativeSourceFrameFormatInfo(format, ids, frame.format_info))
			return false;
		frame.width = frame.height = size;
		frame.geometry = MakeDefaultSourceFrameGeometry(size, size);
		frame.color.matrix = "TV.709";
		frame.color.range = SourceFrameColorRange::Limited;
		frame.plane_count = frame.format_info.plane_count;
		std::array<std::vector<unsigned char>, 3> storage;
		for (int p = 0; p < frame.plane_count; ++p) {
			int const side = p ? size / 2 : size;
			int const pitch = side * frame.format_info.planes[p].bytes_per_sample;
			auto& bytes = storage[p];
			bytes.resize(side * pitch);
			// Limited-range BT.709 red and blue, with the same code values scaled to 10 bits.
			for (int row = 0; row < side; ++row) {
				bool const red = row < side / 2;
				for (int x = 0; x < pitch; ++x) {
					bool const cb = format == ids.yuv420p ? p == 1 : (x / (format == ids.p010le ? 2 : 1)) % 2 == 0;
					int const value = !p ? (red ? 63 : 32) : cb ? (red ? 102 : 240)
																: (red ? 240 : 118);
					bytes[row * pitch + x] = format == ids.p010le && x % 2 == 0 ? 0 : value;
				}
			}
			frame.planes[p] = {.data = bytes.data(), .stride = pitch, .width = side, .height = side};
		}
		if (format == ids.p010le) {
			pl_plane_data data = {};
			pl_bit_encoding bits = {};
			if (!BuildPlaceboNativePlaneData(frame, 1, data) || !placebo::runtime::GetApi().plane_data_align(&data, &bits) || bits.sample_depth != 16 || bits.color_depth != 10 || bits.bit_shift != 6 || data.component_size[1] != 16) {
				std::cerr << "Incorrect P010 chroma alignment\n";
				return false;
			}
		}
		for (bool flipped : {false, true}) {
			if (flipped) {
				for (int p = 0; p < frame.plane_count; ++p) {
					auto& plane = frame.planes[p];
					plane.data += (plane.height - 1) * plane.stride;
					plane.stride = -plane.stride;
				}
			}
			std::cout << renderer.GetDebugName() << " YUV format=" << format << " negative=" << flipped << '\n';
			renderer.UploadFrame(frame);
			auto pixels = capture(size);
			if (!ValidatePixel(pixels, size, 16, flipped ? 24 : 8, {.r = 255}, "red", 4) || !ValidatePixel(pixels, size, 16, flipped ? 8 : 24, {.b = 255}, "blue", 4))
				return false;
		}

		// After a quarter turn the bands are vertical. A display-space
		// vertical flip must leave their left/right order unchanged.
		for (int rotation : {90, 270}) {
			frame.geometry.rotation = rotation;
			frame.geometry.display_vflip = false;
			renderer.UploadFrame(frame);
			auto reference = capture(size);
			frame.geometry.display_vflip = true;
			renderer.UploadFrame(frame);
			auto pixels = capture(size);
			for (int x : {8, 24}) {
				auto const i = (16 * size + x) * 3;
				RgbColor const expected{.r = reference[i], .g = reference[i + 1], .b = reference[i + 2]};
				if (!ValidatePixel(pixels, size, x, 16, expected, "rotated flip", 4))
					return false;
			}
		}

		// The top storage half is blue with negative stride. Crop it before
		// the display flip and keep it after the provider recycles the source.
		frame.geometry.rotation = 0;
		frame.geometry.display_vflip = true;
		renderer.UploadFrame(frame);
		auto upright = capture(size);
		if (!ValidatePixel(upright, size, 16, 8, {.r = 255}, "display flip top", 4) || !ValidatePixel(upright, size, 16, 24, {.b = 255}, "display flip bottom", 4))
			return false;

		frame.geometry.visible_rect.height = size / 2;
		renderer.UploadFrame(frame);
		frame = {};
		for (auto& bytes : storage)
			std::ranges::fill(bytes, 0);
		for (int pass = 0; pass < 2; ++pass) {
			auto pixels = capture(size);
			if (!ValidatePixel(pixels, size, 16, 8, {.b = 255}, "cropped repaint top", 4) || !ValidatePixel(pixels, size, 16, 24, {.b = 255}, "cropped repaint bottom", 4))
				return false;
		}
	}
	return true;
}
}
