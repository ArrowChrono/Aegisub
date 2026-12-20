#pragma once

#include "../../src/video_d3d11_presenter.h"
#include "../../src/video_renderer_placebo_common.h"
#include "../../src/video_overlay_draw_context_d2d.h"
#include "../../src/visual_tool_drag_snapshot.h"
#include "../../src/visual_tool_transform_overlay.h"
#include <chrono>
#include <dxgi1_2.h>
#include <iostream>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace video_d3d11::prototype {
inline void Require(bool ok, char const *message) {
	if (!ok) throw std::runtime_error(message);
}

template <class Redraw>
void ValidateTools(ID3D11Texture2D *image, WindowPresenter& presenter, int width, Redraw redraw) {
	ToolContext tools(image);
	VisualToolDragSnapshot drag(std::make_shared<VisualToolRenderContext>());
	drag.grid_colour = drag.line_colour = 0xffffff;
	drag.features = {{.type = DRAG_BIG_CIRCLE, .pos = {40, 35}, .parent = std::nullopt, .fill_colour = 0xffffff, .line_id = 7}, {.type = DRAG_BIG_TRIANGLE, .pos = {130, 35}, .parent = Vector2D(40, 35), .fill_colour = 0xffffff, .line_id = 9}};
	VideoOverlayTextStyle style;
	std::string const text = "\u5B57\u5E55 123 \u0645\u0631\u062D\u0628\u0627";
	auto extent = tools.MeasureText(text, style);
	Require(extent.width > 40 && extent.height > 8, "Measure mixed text");
	for (float dpi : {96.f, 120.f, 144.f}) {
		float scale = dpi / 96;
		auto hit = drag.HitTest(Vector2D(40 * scale, 35 * scale) / scale);
		Require(hit && hit->line_id == 7 && !drag.HitTest({80, 90}), "Drag hit test");
		redraw();
		tools.Draw(dpi, [&](ToolContext& ctx) {
			ctx.SetLineColour({255, 255, 255});
			ctx.SetFillColour({0, 0, 0}, 1);
			ctx.DrawMultiPolygon({20, 15, 150, 15, 150, 55, 20, 55}, {0}, {4}, {0, 0}, {160, 60}, true);
			drag.Draw(ctx);
			ctx.DrawText(text, 5, 66, style);
		});
		auto pixels = ReadPixels(image);
		auto rgb = [&](int x, int y) { auto offset = 4 * (static_cast<size_t>(y * scale) * width + static_cast<size_t>(x * scale));
			Require(offset + 3 < pixels.size(), "Tool sample outside image");
			return pixels.data() + offset; };
		Require(rgb(5, 5)[0] < 5 && rgb(28, 22)[0] > 120, "Inverted crop mask");
		Require(rgb(40, 35)[1] > 100 && rgb(130, 35)[1] > 100, "Control points");
		Require(rgb(52, 35)[1] > rgb(59, 35)[1] + 30, "Dashed connector");
		int white = 0;
		for (int y = 66; y < 66 + extent.height; ++y)
			for (int x = 5; x < 5 + extent.width; ++x) {
				auto p = rgb(x, y);
				if (p[0] > 200 && p[1] > 200 && p[2] > 200) ++white;
			}
		Require(white > 12, "Mixed text did not rasterize");
		Require(presenter.Present(image), "Present tools");

		redraw();
		tools.Draw(dpi, [&](ToolContext& ctx) {
			ctx.SetFillColour({40, 90, 170});
			ctx.DrawRectangle({2, 2}, {110, 48});
			ctx.SetInvert();
			ctx.SetLineColour({255, 255, 255});
			float const cross[] = {5, 24.5f, 105, 24.5f, 40.5f, 5, 40.5f, 45};
			ctx.DrawLines(2, cross, 4);
			ctx.ClearInvert();
			ctx.SetLineColour({0, 255, 0}, 1, 4);
			ctx.DrawLine({50, 40}, {90, 40});
		});
		pixels = ReadPixels(image);
		auto inverted = [&](int x, int y) {
			auto p = rgb(x, y);
			return std::abs(p[0] - 215) <= 2 && std::abs(p[1] - 165) <= 2 && std::abs(p[2] - 85) <= 2;
		};
		Require(inverted(20, 24) && inverted(40, 12) && inverted(40, 24), "Crosshair strokes and intersection must invert once");
		Require(rgb(44, 28)[2] == 170 && rgb(70, 40)[1] > 250, "Crosshair bounds and ClearInvert");

		tools.Draw(dpi, [&](ToolContext& ctx) {
			ctx.SetFillColour({0, 0, 0});
			ctx.DrawRectangle({0, 0}, {208, 116});
			using namespace aegisub::visual_transform;
			RotateXYOverlayState state{.origin = {100, 52}, .angle_y = 60, .perspective_z_scale = 8, .primary_colour = {0, 255, 0}, .secondary_colour = {0, 0, 255}, .feature_fill_colour = {}};
			VideoOverlayPreparedPerspectiveBatches prepared(GetRotateXYOverlayGeometry(), state.secondary_colour);
			DrawRotateXYOverlay(ctx, state, prepared);
		});
		pixels = ReadPixels(image);
		Require(rgb(115, 52)[1] > 200 && rgb(135, 52)[1] < 20, "RotateXY projected X axis length");
		Require(rgb(70, 52)[1] > 200 && rgb(100, 77)[1] > 200, "RotateXY Z and Y axes");
		Require(rgb(100, 109)[1] > 80 || rgb(99, 109)[1] > 80, "RotateXY Y arrow");
		Require(rgb(135, 52)[2] > 90, "RotateXY prepared grid");

		tools.Draw(dpi, [&](ToolContext& ctx) {
			ctx.SetFillColour({0, 0, 0});
			ctx.DrawRectangle({0, 0}, {208, 116});
			// At w = 1 the crossing segment starts at x = 180 with opacity 0.5.
			// Its other endpoint has w = 3 and projects to x = 60.
			VideoOverlayPerspectiveVertex const grid[] = {
				{.096f, 0, -2501, 0}, {0, 0, -2497, 1}, {.01f, 0, -2501, 1}, {.02f, 0, -2501, 1}, {0, -40, 0, 0}, {120, -40, 0, 1}};
			VideoOverlayPerspectiveVertex const axes[] = {{0, 15, 0, 1}, {30, 15, 0, 1}};
			VideoOverlayPerspectiveVertex const arrows[] = {{30, 15, 0, 1}, {40, 5, 0, 1}};
			ctx.DrawPerspectiveBatches(grid, axes, arrows, {.origin = {60, 80}, .perspective_z_scale = 1},
									   {0, 255, 0}, {0, 0, 255}, 4);
		});
		pixels = ReadPixels(image);
		Require(rgb(75, 40)[2] < 50 && rgb(165, 40)[2] > 200, "Grid opacity gradient");
		Require(rgb(65, 80)[2] > 220 && rgb(175, 80)[2] > 120 && rgb(175, 80)[2] < 145, "Near-plane opacity interpolation");
		Require(rgb(120, 80)[2] > 150 && rgb(120, 80)[2] < 170, "Perspective-correct midpoint opacity");
		Require(rgb(190, 80)[2] < 5 && rgb(20, 80)[2] < 5, "Near-plane bounds and hidden segment");
		Require(rgb(75, 95)[1] > 240 && rgb(95, 90)[1] > 240, "Perspective axes and arrows");
		Require(presenter.Present(image), "Present perspective tools");
	}
	std::vector<double> timings;
	for (int i = 0; i < 24; ++i) {
		auto start = std::chrono::steady_clock::now();
		drag.features[0].pos = Vector2D(40 + i, 35);
		redraw();
		tools.Draw(96, [&](ToolContext& ctx) { drag.Draw(ctx); });
		Require(presenter.Present(image), "Drag present");
		timings.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	std::ranges::sort(timings);
	std::cout << "Native drag width=" << width << " update to Present return ms P50=" << timings[11] << " P95=" << timings[22] << '\n';
}

inline void ValidateWindow(SourceFrame const& source) {
	auto const& api = placebo::runtime::GetApi();
	pl_d3d11_params params{};
	params.flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
	Require(api.d3d11_create && api.d3d11_destroy && api.d3d11_wrap, "Missing D3D11 runtime entry points");
	auto d3d = api.d3d11_create(nullptr, &params);
	Require(d3d != nullptr, "No hardware D3D11 device");
	auto release = agi::make_scope_exit([&] { api.d3d11_destroy(&d3d); });
	auto renderer = api.renderer_create(nullptr, d3d->gpu);
	Require(renderer != nullptr, "No native renderer");
	auto destroy = agi::make_scope_exit([&] { api.renderer_destroy(&renderer); });
	placebo_renderer::PreparedFrame prepared(api, d3d->gpu);
	prepared.Upload(source);
	Scene scene(d3d->device);
	scene.SourceChanged(source);
	HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	Require(hwnd != nullptr, "Create native smoke window");
	auto close = agi::make_scope_exit([&] { if (hwnd) DestroyWindow(hwnd); });
	{
		PlaceboRendererD3D11 native;
		native.UploadFrame(source);
		std::vector<unsigned char> rgb(320 * 180 * 3);
		Require(native.DrawWindow(hwnd, {.x = 32, .y = 18, .width = 256, .height = 144}, 320, 180, 96, [](VideoOverlayDrawContext& ctx) {
			ctx.SetInvert();
			ctx.SetLineColour({255, 255, 255}, 1, 1);
			ctx.DrawLine({0.f, 8.5f}, {320.f, 8.5f});
			ctx.DrawLine({8.5f, 0.f}, {8.5f, 180.f});
			ctx.ClearInvert();
		}, rgb), "Draw native subrect");
		auto white = [&](int x, int y) {
			auto offset = (y * 320 + x) * 3;
			return rgb[offset] > 250 && rgb[offset + 1] > 250 && rgb[offset + 2] > 250;
		};
		Require(white(8, 8) && white(100, 8) && white(8, 100) && rgb[0] == 0, "Invert crosshair across black bars");
	}
	WindowPresenter presenter(hwnd, d3d->device);
	std::vector<RECT> screens;
	Require(EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT rect, LPARAM data) -> BOOL {
		reinterpret_cast<std::vector<RECT> *>(data)->push_back(*rect);
		return TRUE; }, reinterpret_cast<LPARAM>(&screens)) != 0, "Enumerate monitors");
	Require(!screens.empty(), "No display");
	for (int width : {320, 480}) {
		int height = width * 9 / 16;
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = width;
		desc.Height = height;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		ComPtr<ID3D11Texture2D> image;
		Check(d3d->device->CreateTexture2D(&desc, nullptr, &image), "Create video target");
		pl_d3d11_wrap_params wrap{};
		wrap.tex = image.Get();
		auto target = api.d3d11_wrap(d3d->gpu, &wrap);
		Require(target != nullptr, "Wrap native target");
		auto unwrap = agi::make_scope_exit([&] {
			scene.ReleaseTarget();
			api.tex_destroy(d3d->gpu, &target);
		});
		scene.SetTarget(image.Get());
		RenderViewport viewport{.width = width, .height = height};
		int fills = 0;
		auto render = [&] {
			scene.Render(viewport, height, [&] {
				++fills;
				prepared.Render(renderer, target, false, viewport, width, height);
			});
		};
		render();
		auto clean = ReadPixels(image.Get());
		Require(clean[0] > 140 && clean[1] < 40 && clean[2] < 50, "Native video color");
		ShowWindow(hwnd, SW_HIDE);
		Require(!presenter.Present(image.Get()), "Presented hidden window");
		for (auto const& screen : screens) {
			Require(SetWindowPos(hwnd, nullptr, screen.left + 8, screen.top + 8, width, height, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW) != 0, "Move window");
			Require(presenter.Present(image.Get()), "Visible window did not present");
		}
		SubtitleOverlayStorage storage;
		storage.Reset(16, 16, false);
		storage.has_visible_content = true;
		std::ranges::fill(storage.pixels, 255);
		auto overlay = storage.MakeView(true);
		overlay.canvas_width = width;
		overlay.canvas_height = height;
		scene.Upload(&overlay);
		render();
		Require(ReadPixels(image.Get())[1] == 255 && fills == 1, "Subtitle refresh did not reuse video");
		scene.Upload(nullptr);
		render();
		ValidateTools(image.Get(), presenter, width, render);
		render();
		Require(fills == 1 && clean == ReadPixels(image.Get()), "Native repaint changed cached frame");
	}
	Require(DestroyWindow(hwnd) != 0, "Close native window");
	hwnd = nullptr;
	std::cout << "Native DXGI window: " << screens.size() << " display(s), hidden/resume, resize, cached repaint and close passed\n";
}
}
