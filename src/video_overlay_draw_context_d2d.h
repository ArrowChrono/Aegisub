#pragma once

#include "video_d3d11_scene.h"
#include <d2d1effects.h>
#include <dwrite.h>
#ifdef DrawText
#undef DrawText
#endif
#include "video_overlay_draw_context.h"
#include "video_overlay_helpers.h"
#include <libaegisub/charset_conv_win.h>
#include <libaegisub/scope_exit.h>
#include <cmath>

namespace video_d3d11 {
struct UnsupportedTool {};

// The window returns to the GL path when a tool needs unsupported operations.
class ToolContext final : public VideoOverlayDrawContext {
	ComPtr<ID2D1DeviceContext> dc;
	ComPtr<ID2D1Factory> factory;
	ComPtr<IDWriteFactory> write;
	ComPtr<ID2D1SolidColorBrush> line, fill, ink, outline;
	ComPtr<ID2D1ImageBrush> inverted;
	D2D1_ANTIALIAS_MODE saved_antialias{};
	float width = 1;
	static D2D1_POINT_2F Point(Vector2D p) { return D2D1::Point2F(p.X(), p.Y()); }
	static D2D1_COLOR_F Color(agi::Color const& c, float a) { return D2D1::ColorF(c.r / 255.f, c.g / 255.f, c.b / 255.f, a); }
	[[nodiscard]] ComPtr<IDWriteTextLayout> Layout(std::string const& text, VideoOverlayTextStyle const& style) const {
		auto face = agi::charset::ConvertW(style.face.empty() ? "Segoe UI" : style.face);
		auto value = agi::charset::ConvertW(text);
		if (value.size() > UINT32_MAX) throw std::length_error("Text too long for DirectWrite");
		ComPtr<IDWriteTextFormat> format;
		Check(write->CreateTextFormat(face.c_str(), nullptr, style.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, style.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, style.size * 96.f / 72.f, L"", &format), "CreateTextFormat");
		Check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "Disable wrapping");
		ComPtr<IDWriteTextLayout> layout;
		Check(write->CreateTextLayout(value.data(), static_cast<UINT32>(value.size()), format.Get(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), &layout), "CreateTextLayout");
		return layout;
	}
	template <class AddFigures>
	[[nodiscard]] ComPtr<ID2D1PathGeometry> Path(AddFigures add) const {
		ComPtr<ID2D1PathGeometry> path;
		Check(factory->CreatePathGeometry(&path), "CreatePathGeometry");
		ComPtr<ID2D1GeometrySink> sink;
		Check(path->Open(&sink), "Open path");
		sink->SetFillMode(D2D1_FILL_MODE_WINDING);
		add(*sink.Get());
		Check(sink->Close(), "Close path");
		return path;
	}

	public:
	explicit ToolContext(ID3D11Texture2D *output) {
		ComPtr<IDXGISurface> surface;
		Check(output->QueryInterface(IID_PPV_ARGS(&surface)), "Query tool surface");
		Check(D2D1CreateDeviceContext(surface.Get(), nullptr, &dc), "Create tool context");
		dc->GetFactory(&factory);
		Check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(write.GetAddressOf())), "DWriteCreateFactory");
		Check(dc->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &line), "Line brush");
		Check(dc->CreateSolidColorBrush(D2D1::ColorF(0, 0.f), &fill), "Fill brush");
		Check(dc->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &ink), "Text brush");
		dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
	}
	template <class DrawTools>
	void Draw(float dpi, DrawTools const& draw) {
		dc->SetDpi(dpi, dpi);
		dc->BeginDraw();
		auto finish = agi::make_scope_exit([&] {
			ClearInvert();
			dc->EndDraw();
		});
		draw(*this);
		ClearInvert();
		finish.release();
		Check(dc->EndDraw(), "Draw visual tools");
	}
	void SetLineColour(agi::Color const& c, float alpha = 1, int w = 1) override {
		line->SetColor(Color(c, alpha));
		if (outline_colour && alpha > 0) {
			auto tool_outline = outline_colour(c);
			if (!outline) Check(dc->CreateSolidColorBrush(Color(tool_outline, alpha), &outline), "Tool outline brush");
			else outline->SetColor(Color(tool_outline, alpha));
		}
		else outline.Reset();
		width = static_cast<float>(w);
	}
	void SetFillColour(agi::Color const& c, float alpha = 1) override { fill->SetColor(Color(c, alpha)); }
	void SetInvert() override {
		if (inverted) return;
		// Sample one immutable background for both strokes so the crossing stays inverted.
		float x, y;
		dc->GetDpi(&x, &y);
		auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, dc->GetPixelFormat(), x, y);
		ComPtr<ID2D1Bitmap1> background;
		Check(dc->CreateBitmap(dc->GetPixelSize(), nullptr, 0, &props, &background), "Create crosshair background");
		Check(background->CopyFromRenderTarget(nullptr, dc.Get(), nullptr), "Copy crosshair background");
		ComPtr<ID2D1Effect> effect;
		Check(dc->CreateEffect(CLSID_D2D1ColorMatrix, &effect), "Create inversion effect");
		effect->SetInput(0, background.Get());
		D2D1_MATRIX_5X4_F matrix = D2D1::Matrix5x4F();
		matrix._11 = matrix._22 = matrix._33 = -1;
		matrix._51 = matrix._52 = matrix._53 = 1;
		Check(effect->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, matrix), "Set inversion matrix");
		ComPtr<ID2D1Image> image;
		effect->GetOutput(&image);
		auto size = background->GetSize();
		auto brush = D2D1::ImageBrushProperties(D2D1::RectF(0, 0, size.width, size.height));
		brush.interpolationMode = D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
		Check(dc->CreateImageBrush(image.Get(), brush, &inverted), "Create inversion brush");
		saved_antialias = dc->GetAntialiasMode();
		dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
	}
	void ClearInvert() override {
		if (!inverted) return;
		dc->SetAntialiasMode(saved_antialias);
		inverted.Reset();
	}
	void DrawPerspectiveBatches(std::span<VideoOverlayPerspectiveVertex const> grid,
								std::span<VideoOverlayPerspectiveVertex const> axes, std::span<VideoOverlayPerspectiveVertex const> arrows,
								VideoOverlayPerspectiveTransform const& transform, agi::Color const& primary, agi::Color const& secondary, int stroke) override {
		using namespace video_overlay_helpers;
		for (float value : {transform.origin.X(), transform.origin.Y(), transform.angle_x, transform.angle_y,
							transform.angle_z, transform.fax, transform.fay, transform.perspective_z_scale})
			if (!std::isfinite(value)) throw VideoOutRenderException("Non-finite perspective transform");
		if (stroke <= 0 || transform.perspective_z_scale <= 0) throw VideoOutRenderException("Invalid perspective scale or width");
		for (auto batch : {grid, axes, arrows}) {
			if (batch.empty() || batch.size() % 2) throw VideoOutRenderException("Invalid perspective batch");
			for (auto v : batch)
				if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) || !(v.opacity >= 0 && v.opacity <= 1))
					throw VideoOutRenderException("Invalid perspective vertex");
		}
		auto view = [&](VideoOverlayPerspectiveVertex v) {
			auto p = ApplyShear({.x = v.x, .y = v.y, .z = v.z}, transform.fax, transform.fay);
			p = RotateZNeg(p, transform.angle_z);
			p = RotateXNeg(p, transform.angle_x);
			p = RotateYNeg(p, transform.angle_y);
			p.z *= transform.perspective_z_scale;
			if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) throw VideoOutRenderException("Perspective transform overflow");
			return p;
		};
		std::vector<D2D1_GRADIENT_STOP> stops;
		auto draw = [&](std::span<VideoOverlayPerspectiveVertex const> batch, bool fade) {
			for (size_t i = 0; i < batch.size(); i += 2) {
				auto a = view(batch[i]), b = view(batch[i + 1]);
				float from = batch[i].opacity, to = batch[i + 1].opacity;
				if (a.z > b.z) {
					std::swap(a, b);
					std::swap(from, to);
				}
				// GL clips at w = distance + z >= 1, before the perspective divide.
				constexpr float near_z = 1 - kPerspectiveDistance;
				if (b.z < near_z) continue;
				if (a.z < near_z) {
					auto t = static_cast<float>((near_z - static_cast<double>(a.z)) / (static_cast<double>(b.z) - a.z));
					a = {.x = std::lerp(a.x, b.x, t), .y = std::lerp(a.y, b.y, t), .z = near_z};
					from = std::lerp(from, to, t);
				}
				auto start = Point(ProjectPerspective(a, transform.origin, 1));
				auto end = Point(ProjectPerspective(b, transform.origin, 1));
				if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(end.x) || !std::isfinite(end.y))
					throw VideoOutRenderException("Perspective projection overflow");
				if (start.x == end.x && start.y == end.y) continue;
				if (!fade) {
					dc->DrawLine(start, end, line.Get(), width);
					continue;
				}
				// D2D interpolates in screen space. Space stops geometrically in depth
				// to approximate perspective-correct opacity even near the clip plane.
				stops.clear();
				stops.push_back({.position = 0, .color = Color(secondary, from)});
				double w0 = kPerspectiveDistance + a.z, w1 = kPerspectiveDistance + b.z;
				double w = w0;
				while ((w *= 1.25) < w1) {
					double t = (w - w0) / (w1 - w0);
					auto position = static_cast<float>(t * w1 / w);
					if (position >= 1) break;
					stops.push_back({.position = position, .color = Color(secondary, std::lerp(from, to, static_cast<float>(t)))});
				}
				stops.push_back({.position = 1, .color = Color(secondary, to)});
				ComPtr<ID2D1GradientStopCollection> colours;
				Check(dc->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), &colours), "Create grid stops");
				ComPtr<ID2D1LinearGradientBrush> gradient;
				Check(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(start, end), colours.Get(), &gradient), "Create grid gradient");
				dc->DrawLine(start, end, gradient.Get(), width);
			}
		};
		SetLineColour(primary, 1, stroke);
		draw(grid, true);
		draw(axes, false);
		draw(arrows, false);
	}
	template<class Draw>
	void DrawStrokes(Draw draw) {
		if (line->GetColor().a <= 0) return;
		if (inverted) return draw(inverted.Get(), width);
		if (outline) draw(outline.Get(), width + 2);
		draw(line.Get(), width);
	}
	void DrawLine(Vector2D a, Vector2D b) override {
		DrawStrokes([&](ID2D1Brush *brush, float w) { dc->DrawLine(Point(a), Point(b), brush, w); });
	}
	void DrawLines(size_t dim, float const *points, size_t n) override {
		if (dim != 2) throw UnsupportedTool{};
		DrawStrokes([&](ID2D1Brush *brush, float w) {
			for (size_t i = 0; i + 1 < n; i += 2) {
				auto p = points + i * dim;
				dc->DrawLine(Point({p[0], p[1]}), Point({p[2], p[3]}), brush, w);
			}
		});
	}
	void DrawLineStrip(Vector2D const *points, size_t n) override {
		DrawStrokes([&](ID2D1Brush *brush, float w) {
			for (size_t i = 1; i < n; ++i) dc->DrawLine(Point(points[i - 1]), Point(points[i]), brush, w);
		});
	}
	void DrawRectangle(Vector2D a, Vector2D b) override {
		auto r = D2D1::RectF(std::min(a.X(), b.X()), std::min(a.Y(), b.Y()), std::max(a.X(), b.X()), std::max(a.Y(), b.Y()));
		dc->FillRectangle(r, fill.Get());
		DrawStrokes([&](ID2D1Brush *brush, float w) { dc->DrawRectangle(r, brush, w); });
	}
	void DrawPolygon(Vector2D const *points, size_t n) override {
		if (n < 3) return;
		auto path = Path([&](ID2D1GeometrySink& sink) {
			sink.BeginFigure(Point(points[0]), D2D1_FIGURE_BEGIN_FILLED);
			for (size_t i = 1; i < n; ++i) sink.AddLine(Point(points[i]));
			sink.EndFigure(D2D1_FIGURE_END_CLOSED);
		});
		dc->FillGeometry(path.Get(), fill.Get());
		DrawStrokes([&](ID2D1Brush *brush, float w) { dc->DrawGeometry(path.Get(), brush, w); });
	}
	void DrawMultiPolygon(std::vector<float> const& points, std::vector<int> const& starts, std::vector<int> const& counts, Vector2D pos, Vector2D size, bool invert) override {
		if (starts.size() != counts.size()) throw VideoOutRenderException("Invalid clip contours");
		auto path = Path([&](ID2D1GeometrySink& sink) {
			for (size_t i = 0; i < starts.size(); ++i) {
				if (starts[i] < 0 || counts[i] < 0 || static_cast<size_t>(starts[i]) + counts[i] > points.size() / 2)
					throw VideoOutRenderException("Invalid clip vertices");
				if (counts[i] < 3) continue;
				auto p = points.data() + static_cast<size_t>(starts[i]) * 2;
				sink.BeginFigure(D2D1::Point2F(p[0], p[1]), D2D1_FIGURE_BEGIN_FILLED);
				for (int j = 1; j < counts[i]; ++j) {
					p += 2;
					sink.AddLine(D2D1::Point2F(p[0], p[1]));
				}
				sink.EndFigure(D2D1_FIGURE_END_CLOSED);
			}
		});
		ComPtr<ID2D1RectangleGeometry> bounds;
		Check(factory->CreateRectangleGeometry(D2D1::RectF(pos.X(), pos.Y(), pos.X() + size.X(), pos.Y() + size.Y()), &bounds), "Create video bounds");
		auto mask = Path([&](ID2D1GeometrySink& sink) { Check(bounds->CombineWithGeometry(path.Get(), invert ? D2D1_COMBINE_MODE_EXCLUDE : D2D1_COMBINE_MODE_INTERSECT, nullptr, &sink), "Combine clip mask"); });
		dc->FillGeometry(mask.Get(), fill.Get());
		DrawStrokes([&](ID2D1Brush *brush, float w) { dc->DrawGeometry(path.Get(), brush, w); });
	}
	void DrawCircle(Vector2D center, float radius) override {
		auto e = D2D1::Ellipse(Point(center), radius, radius);
		dc->FillEllipse(e, fill.Get());
		DrawStrokes([&](ID2D1Brush *brush, float w) { dc->DrawEllipse(e, brush, w); });
	}
	void DrawTriangle(Vector2D a, Vector2D b, Vector2D c) override {
		Vector2D points[] = {a, b, c};
		DrawPolygon(points, 3);
	}
	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override {
		DWRITE_TEXT_METRICS metrics{};
		Check(Layout(text, style)->GetMetrics(&metrics), "GetMetrics");
		return {static_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace)), static_cast<int>(std::ceil(metrics.height))};
	}
	void DrawText(std::string const& text, int x, int y, VideoOverlayTextStyle const& style) override {
		auto layout = Layout(text, style);
		float opacity = (255 - style.colour.a) / 255.f;
		if (style.outline) {
			ink->SetColor(D2D1::ColorF(D2D1::ColorF::Black, opacity));
			for (int dx = -1; dx <= 1; ++dx)
				for (int dy = -1; dy <= 1; ++dy)
					if (dx || dy) dc->DrawTextLayout(D2D1::Point2F(static_cast<float>(x + dx), static_cast<float>(y + dy)), layout.Get(), ink.Get());
		}
		ink->SetColor(Color(style.colour, opacity));
		dc->DrawTextLayout(D2D1::Point2F(static_cast<float>(x), static_cast<float>(y)), layout.Get(), ink.Get());
	}
};
}
