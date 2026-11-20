#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_attachment.h"
#include "ass_style.h"
#include "automation/automation_text_extents.h"
#include "options.h"
#include "source_frame.h"
#include "video_frame.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/video_measure.h"
#include "ui/gacui/video_window.h"
#include "visual_tool_drag_snapshot.h"
#include "visual_tool_shear_shared.h"
#include "visual_tool_vector_clip_shared.h"
#include "video_overlay_draw_context.h"
#include "video_overlay_text_win.h"

#include <libaegisub/exception.h>
#include <libaegisub/charset_conv_win.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <locale>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace aegisub::gacui::visual_tools_smoke {
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using namespace aegisub::gacui::smoke;
using Clock = std::chrono::steady_clock;

void Require(bool value, std::string_view message) {
	if (!value)
		throw std::runtime_error(std::string(message));
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& failure) {
		return failure.GetMessage();
	}
	catch (std::exception const& failure) {
		return failure.what();
	}
	catch (vl::Error const& failure) {
		auto const bytes = vl::wtou8(vl::WString(failure.Description()));
		return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
	}
	catch (...) {
		return "Unexpected non-standard visual-tools smoke exception";
	}
}

std::vector<std::string> Texts(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back(line.Text.get());
	return result;
}

std::vector<double> Tag(std::string const& text, std::string const& name) {
	std::regex const expression("\\\\" + name + R"(\(([^)]*)\))");
	std::smatch match;
	Require(std::regex_search(text, match, expression), "The edited line lost its expected " + name + " tag: " + text);
	std::vector<double> values;
	std::string body = match[1];
	std::size_t position = 0;
	while (position < body.size()) {
		std::size_t consumed = 0;
		values.push_back(std::stod(body.substr(position), &consumed));
		position += consumed;
		if (position < body.size()) {
			Require(body[position] == ',', "An edited visual tag contains an invalid separator");
			++position;
		}
	}
	return values;
}

void Near(std::vector<double> const& actual, std::vector<double> const& expected, double tolerance, std::string_view context) {
	Require(actual.size() == expected.size(), std::string(context) + ": tag argument count changed");
	for (std::size_t i = 0; i < actual.size(); ++i)
		Require(std::abs(actual[i] - expected[i]) <= tolerance,
				std::string(context) + ": argument " + std::to_string(i) + " expected " + std::to_string(expected[i]) + ", got " + std::to_string(actual[i]));
}

void WholeText(std::string const& actual, std::string const& tag, std::string const& expected) {
	std::regex const expression("\\\\" + tag + R"(\([^)]*\))");
	Require(std::regex_replace(actual, expression, "<edited>") == expected,
			"A visual edit changed non-target ASS text, duplicated its tag, or lost the expected normalization: " + actual);
}

std::vector<std::string> Fixture() {
	std::vector<std::string> lines{
		R"({\pos(80,60)\org(70,50)\clip(30,20,280,160)}mixed position)",
		R"({\move(120,70,220,100,0,1600)\org(110,60)\clip(20,15,300,170)}moving line)",
		R"({\pos(180,100)\iclip(40,25,270,155)}inverse crop)",
	};
	for (int i = 3; i < 48; ++i)
		lines.push_back("{\\pos(" + std::to_string(25 + (i % 8) * 35) + "," + std::to_string(90 + (i / 8) * 12) + ")}selected " + std::to_string(i));
	for (int i = 48; i < 144; ++i)
		lines.push_back("{\\pos(160,160)}unselected sentinel " + std::to_string(i));
	std::ofstream subtitle("visual-tools-fixture.ass", std::ios::binary);
	subtitle << "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\n[V4+ Styles]\n"
				"Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
				"Style: Default,Arial,10,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,7,10,10,10,1\n[Events]\n"
				"Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
	for (std::size_t i = 0; i < lines.size(); ++i)
		subtitle << "Dialogue: " << i % 3 << ',' << (i < 48 ? "0:00:00.00,0:00:02.00" : "0:00:03.00,0:00:04.00") << ",Default,,0,0,0,," << lines[i] << '\n';
	subtitle.close();
	Require(static_cast<bool>(subtitle), "Could not finish the visual-tools subtitle fixture");
	std::ofstream video("visual-tools.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	for (int frame = 0; frame < 60; ++frame) {
		video << "FRAME\n";
		for (int plane = 0; plane < 3; ++plane) {
			int const width = plane == 0 ? 320 : 160;
			int const height = plane == 0 ? 180 : 90;
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
					video.put(static_cast<char>(plane == 0 ? 40 + ((x / 20 + y / 20 + frame) % 2) * 30 : 128));
		}
	}
	video.close();
	Require(static_cast<bool>(video), "Could not finish the real Y4M video fixture");
	return lines;
}

void WriteScenarioFixture(char const *filename, std::string_view events, std::string_view script_info = {}) {
	std::ofstream output(filename, std::ios::binary);
	output << "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\n"
		   << script_info << "[V4+ Styles]\n"
							 "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
							 "Style: Default,Arial,10,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,7,10,10,10,1\n"
							 "Style: Anchored,Arial,14,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,3,17,31,23,1\n"
							 "Style: Transform,Arial,18,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,120,80,0,17,1,1,0,5,12,13,14,1\n[Events]\n"
							 "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
		   << events;
	output.close();
	Require(static_cast<bool>(output), "Could not finish the styled visual scenario fixture");
}

std::vector<std::string> NearCameraFixture() {
	std::vector<std::string> lines{R"({\pos(250,200)\org(220,180)\frx75\fry80\frz15\fax0.2\fay-0.1\fscx135\fscy75}near-camera visible front ray)"};
	std::ofstream subtitle("visual-tools-near-camera.ass", std::ios::binary);
	subtitle << "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 480\nLayoutResX: 640\nLayoutResY: 38400\n[V4+ Styles]\n"
				"Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
				"Style: Default,Arial,18,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,5,10,10,10,1\n[Events]\n"
				"Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			 << "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,," << lines.front() << '\n';
	subtitle.close();
	Require(static_cast<bool>(subtitle), "Could not finish the near-camera subtitle fixture");
	std::ofstream media("visual-tools-near-camera.y4m", std::ios::binary);
	media << "YUV4MPEG2 W640 H480 F25:1 Ip A1:1 C420jpeg\n";
	std::vector<char> const luma(640 * 480, 64), chroma(320 * 240, static_cast<char>(128));
	for (int frame = 0; frame < 2; ++frame) {
		media << "FRAME\n";
		media.write(luma.data(), static_cast<std::streamsize>(luma.size()));
		media.write(chroma.data(), static_cast<std::streamsize>(chroma.size()));
		media.write(chroma.data(), static_cast<std::streamsize>(chroma.size()));
	}
	media.close();
	Require(static_cast<bool>(media), "Could not finish the near-camera real Y4M fixture");
	return lines;
}

class NearCameraLineWitness final : public VideoOverlayDrawContext {
	agi::Color colour;
	float alpha = 1;
	int width = 1;

	public:
	struct Line {
		Vector2D first, second;
		agi::Color colour;
		float alpha;
		int width;
	};
	std::vector<Line> lines;
	struct PerspectiveBatch {
		std::vector<VideoOverlayPerspectiveVertex> grid;
		VideoOverlayPerspectiveTransform transform;
		agi::Color primary, secondary;
		int width = 0;
	};
	std::vector<PerspectiveBatch> batches;
	void DrawPerspectiveBatches(std::span<VideoOverlayPerspectiveVertex const> grid,
		std::span<VideoOverlayPerspectiveVertex const>, std::span<VideoOverlayPerspectiveVertex const>,
		VideoOverlayPerspectiveTransform const& transform, agi::Color const& primary, agi::Color const& secondary, int thickness) override {
		PerspectiveBatch batch;
		batch.grid.assign(grid.begin(), grid.end());
		batch.transform = transform;
		batch.primary = primary;
		batch.secondary = secondary;
		batch.width = thickness;
		batches.push_back(std::move(batch));
	}
	void SetLineColour(agi::Color const& value, float opacity, int thickness) override {
		colour = value;
		alpha = opacity;
		width = thickness;
	}
	void SetFillColour(agi::Color const&, float) override {}
	void SetInvert() override {}
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override {
		lines.push_back({.first = first, .second = second, .colour = colour, .alpha = alpha, .width = width});
	}
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && points && count % 2 == 0, "The near-camera line witness received an unsupported line batch");
		for (size_t i = 0; i < count; i += 2)
			DrawLine(Vector2D(points[i * 2], points[i * 2 + 1]), Vector2D(points[i * 2 + 2], points[i * 2 + 3]));
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i)
			DrawLine(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D, Vector2D) override {}
	void DrawPolygon(Vector2D const *, size_t) override {}
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override {}
	void DrawCircle(Vector2D, float) override {}
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override {}
	VideoOverlayTextExtent MeasureText(std::string const&, VideoOverlayTextStyle const&) override { return {}; }
	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override {}
};

class IsolatedPerspectiveGrid final : public VisualToolRenderSnapshot {
	std::vector<VideoOverlayPerspectiveVertex> grid;
	VideoOverlayPerspectiveTransform transform;
	agi::Color primary, secondary;
	int width;
public:
	IsolatedPerspectiveGrid(std::shared_ptr<const VisualToolRenderContext> context,
		std::vector<VideoOverlayPerspectiveVertex> vertices, VideoOverlayPerspectiveTransform const& projection,
		agi::Color const& primary_colour, agi::Color const& secondary_colour, int thickness)
		: VisualToolRenderSnapshot(std::move(context)), grid(std::move(vertices)), transform(projection),
		  primary(primary_colour), secondary(secondary_colour), width(thickness) {}
	void Draw(VideoOverlayDrawContext& target) const override {
		std::array<VideoOverlayPerspectiveVertex, 2> const origin{{{.x = 0.f, .y = 0.f, .z = 0.f, .opacity = 1.f},
																   {.x = 0.f, .y = 0.f, .z = 0.f, .opacity = 1.f}}};
		target.DrawPerspectiveBatches(grid, origin, origin, transform, primary, secondary, width);
	}
};

class IsolatedTextOverlay final : public VisualToolRenderSnapshot {
	public:
	struct Label {
		char const *name;
		std::string text;
		int x, y;
		VideoOverlayTextStyle style;
	};
	std::array<Label, 5> labels{{
		{.name = "unicode_multiline", .text = "定位 Caf\u00e9 e\u0301\n字幕 مرحبا", .x = 24, .y = 24, .style = {.face = "Segoe UI", .size = 16, .colour = agi::Color(40, 230, 240), .outline = false}},
		{.name = "italic", .text = "Italic fj", .x = 24, .y = 95, .style = {.face = "Segoe UI", .size = 20, .italic = true, .colour = agi::Color(230, 60, 220), .outline = false}},
		{.name = "bold_outline", .text = "Bold 42", .x = 24, .y = 145, .style = {.face = "Segoe UI", .size = 18, .bold = true, .colour = agi::Color(255, 170, 40), .outline = true}},
		{.name = "transparent", .text = "Invisible outline", .x = 24, .y = 195, .style = {.face = "Segoe UI", .size = 16, .colour = agi::Color(255, 255, 255, 255), .outline = true}},
		{.name = "half_alpha_default_face", .text = "Default 50%", .x = 24, .y = 245, .style = {.size = 16, .colour = agi::Color(240, 40, 40, 128), .outline = false}},
	}};
	mutable std::array<VideoOverlayTextExtent, 5> measured;
	mutable VideoOverlayTextExtent empty, trailing, single_line;
	mutable std::uint64_t draw_count = 0;

	explicit IsolatedTextOverlay(bool outline)
		: VisualToolRenderSnapshot(std::make_shared<VisualToolRenderContext>()) {
		labels[2].style.outline = outline;
	}
	void Draw(VideoOverlayDrawContext& target) const override {
		target.SetLineColour(agi::Color(30, 240, 30), 0, 1);
		target.SetFillColour(agi::Color(30, 240, 30));
		target.DrawRectangle(Vector2D(360, 28), Vector2D(390, 58));
		for (std::size_t i = 0; i < labels.size(); ++i) {
			auto const& label = labels[i];
			measured[i] = target.MeasureText(label.text, label.style);
			target.DrawText(label.text, label.x, label.y, label.style);
		}
		empty = target.MeasureText("", labels[1].style);
		trailing = target.MeasureText(labels[1].text + "   ", labels[1].style);
		single_line = target.MeasureText("定位 Caf\u00e9 e\u0301", labels[0].style);
		target.DrawText("", 360, 195, labels[1].style);
		target.SetLineColour(agi::Color(240, 240, 30), 0, 1);
		target.SetFillColour(agi::Color(240, 240, 30));
		target.DrawRectangle(Vector2D(360, 98), Vector2D(390, 128));
		++draw_count;
	}
};

class CrossDrawWitness final : public VideoOverlayDrawContext {
	VideoOverlayTextRenderer& text_renderer;
	bool inverted = false;
	agi::Color line_colour;
	int line_width = 0;

	public:
	struct Segment {
		Vector2D first, second;
		bool inverted;
		agi::Color colour;
		int width;
	};
	struct Label {
		std::string text;
		int x, y;
		VideoOverlayTextStyle style;
		VideoOverlayTextExtent extent;
		bool inverted;
	};
	std::vector<Segment> segments;
	std::vector<Label> labels;
	int line_batches = 0;
	explicit CrossDrawWitness(VideoOverlayTextRenderer& renderer) : text_renderer(renderer) {}
	void SetLineColour(agi::Color const& colour, float, int width) override {
		line_colour = colour;
		line_width = width;
	}
	void SetFillColour(agi::Color const&, float) override {}
	void SetInvert() override { inverted = true; }
	void ClearInvert() override { inverted = false; }
	void DrawLine(Vector2D first, Vector2D second) override {
		segments.push_back({.first = first, .second = second, .inverted = inverted, .colour = line_colour, .width = line_width});
	}
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && count == 4 && points, "The Cross snapshot changed its two-ray batch contract");
		++line_batches;
		for (size_t i = 0; i < count; i += 2)
			DrawLine(Vector2D(points[i * 2], points[i * 2 + 1]), Vector2D(points[i * 2 + 2], points[i * 2 + 3]));
	}
	void DrawLineStrip(Vector2D const *, size_t) override { throw std::runtime_error("Cross emitted a line strip"); }
	void DrawRectangle(Vector2D, Vector2D) override { throw std::runtime_error("Cross emitted a rectangle"); }
	void DrawPolygon(Vector2D const *, size_t) override { throw std::runtime_error("Cross emitted a polygon"); }
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override { throw std::runtime_error("Cross emitted a multipolygon"); }
	void DrawCircle(Vector2D, float) override { throw std::runtime_error("Cross emitted a circle"); }
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override { throw std::runtime_error("Cross emitted a triangle"); }
	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override { return text_renderer.MeasureText(text, style); }
	void DrawText(std::string const& text, int x, int y, VideoOverlayTextStyle const& style) override {
		labels.push_back({.text = text, .x = x, .y = y, .style = style, .extent = text_renderer.MeasureText(text, style), .inverted = inverted});
	}
};

class ShearDrawWitness final : public VideoOverlayDrawContext {
	VideoOverlayTextRenderer& renderer;
	agi::Color colour;
	float alpha = 1;
	int width = 1;

	public:
	struct Segment {
		Vector2D first, second;
		agi::Color colour;
		float alpha;
		int width;
	};
	struct Label {
		std::string text;
		int x, y;
		VideoOverlayTextStyle style;
		VideoOverlayTextExtent extent;
	};
	std::vector<Segment> segments;
	std::vector<Label> labels;
	std::vector<Vector2D> squares, circles;
	explicit ShearDrawWitness(VideoOverlayTextRenderer& renderer) : renderer(renderer) {}
	void SetLineColour(agi::Color const& value, float opacity, int thickness) override {
		colour = value;
		alpha = opacity;
		width = thickness;
	}
	void SetFillColour(agi::Color const&, float) override {}
	void SetInvert() override { throw std::runtime_error("Shear unexpectedly enabled inversion"); }
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override { segments.push_back({.first = first, .second = second, .colour = colour, .alpha = alpha, .width = width}); }
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && points && count % 2 == 0, "Shear emitted an invalid line batch");
		for (size_t i = 0; i < count; i += 2)
			DrawLine({points[i * 2], points[i * 2 + 1]}, {points[i * 2 + 2], points[i * 2 + 3]});
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i) DrawLine(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D first, Vector2D second) override {
		Require(second - first == Vector2D(12, 12), "Shear X handle changed its independent square dimensions");
		squares.push_back((first + second) / 2);
	}
	void DrawCircle(Vector2D center, float radius) override {
		Require(radius == 6, "Shear Y handle changed its independent circle radius");
		circles.push_back(center);
	}
	void DrawPolygon(Vector2D const *, size_t) override { throw std::runtime_error("Shear emitted an unexpected polygon"); }
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override { throw std::runtime_error("Shear emitted an unexpected multipolygon"); }
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override { throw std::runtime_error("Shear emitted an unexpected triangle"); }
	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override { return renderer.MeasureText(text, style); }
	void DrawText(std::string const& text, int x, int y, VideoOverlayTextStyle const& style) override {
		labels.push_back({.text = text, .x = x, .y = y, .style = style, .extent = renderer.MeasureText(text, style)});
	}
};

class VectorClipDrawWitness final : public VideoOverlayDrawContext {
	agi::Color fill;
	float fill_alpha = 0;

	public:
	struct Handle {
		Vector2D position;
		agi::Color colour;
		bool square;
	};
	struct Polygon {
		std::vector<float> points;
		std::vector<int> starts, counts;
		Vector2D origin, size;
		bool inverted;
		agi::Color fill;
		float alpha;
	};
	std::vector<Handle> handles;
	std::vector<Polygon> polygons;
	std::vector<Vector2D> insert_markers;
	std::size_t segments = 0;
	void SetLineColour(agi::Color const&, float, int) override {}
	void SetFillColour(agi::Color const& value, float alpha) override {
		fill = value;
		fill_alpha = alpha;
	}
	void SetInvert() override { throw std::runtime_error("Vector Clip unexpectedly enabled line inversion"); }
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override {
		Require(std::isfinite(first.X()) && std::isfinite(first.Y()) && std::isfinite(second.X()) && std::isfinite(second.Y()),
				"Vector Clip emitted a nonfinite line");
		++segments;
	}
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && points && count % 2 == 0, "Vector Clip emitted an invalid line batch");
		for (size_t i = 0; i < count; i += 2)
			DrawLine({points[i * 2], points[i * 2 + 1]}, {points[i * 2 + 2], points[i * 2 + 3]});
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i) DrawLine(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D first, Vector2D second) override {
		Require(second - first == Vector2D(6, 6), "Vector Clip control handle lost its independent six-unit square");
		handles.push_back({.position = (first + second) / 2, .colour = fill, .square = true});
	}
	void DrawCircle(Vector2D center, float radius) override {
		Require(radius == 3 || radius == 4, "Vector Clip emitted an unexpected circle size");
		if (radius == 3)
			handles.push_back({.position = center, .colour = fill, .square = false});
		else
			insert_markers.push_back(center);
	}
	void DrawPolygon(Vector2D const *, size_t) override { throw std::runtime_error("Vector Clip lost its multipolygon batch"); }
	void DrawMultiPolygon(std::vector<float> const& points, std::vector<int> const& starts, std::vector<int> const& counts,
						  Vector2D origin, Vector2D size, bool inverted) override {
		Require(points.size() % 2 == 0 && starts.size() == counts.size() &&
					std::ranges::all_of(points, [](float value) { return std::isfinite(value); }),
				"Vector Clip emitted invalid tessellation or subpath ranges");
		polygons.push_back({.points = points, .starts = starts, .counts = counts, .origin = origin, .size = size, .inverted = inverted, .fill = fill, .alpha = fill_alpha});
	}
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override { throw std::runtime_error("Vector Clip emitted an unexpected triangle"); }
	VideoOverlayTextExtent MeasureText(std::string const&, VideoOverlayTextStyle const&) override { return {}; }
	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override {}
};

class MeasureDrawWitness final : public VideoOverlayDrawContext {
	VideoOverlayTextRenderer& renderer;

	public:
	struct Label {
		std::string text;
		int x, y;
		VideoOverlayTextExtent extent;
	};
	std::vector<Label> labels;
	std::size_t primitives = 0;
	explicit MeasureDrawWitness(VideoOverlayTextRenderer& renderer) : renderer(renderer) {}
	void SetLineColour(agi::Color const&, float, int) override {}
	void SetFillColour(agi::Color const&, float) override {}
	void SetInvert() override {}
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override {
		Require(std::isfinite(first.X()) && std::isfinite(first.Y()) && std::isfinite(second.X()) && std::isfinite(second.Y()),
				"Measure emitted nonfinite overlay geometry");
		++primitives;
	}
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && points && count % 2 == 0, "Measure emitted an invalid line batch");
		for (size_t i = 0; i < count; i += 2)
			DrawLine({points[i * 2], points[i * 2 + 1]}, {points[i * 2 + 2], points[i * 2 + 3]});
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i) DrawLine(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D first, Vector2D second) override { DrawLine(first, second); }
	void DrawCircle(Vector2D center, float radius) override {
		Require(std::isfinite(radius) && radius > 0, "Measure emitted an invalid handle radius");
		DrawLine(center, center);
	}
	void DrawPolygon(Vector2D const *points, size_t count) override {
		Require(points && count >= 3, "Measure emitted an invalid polygon");
		DrawLineStrip(points, count);
	}
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override {
		throw std::runtime_error("Measure unexpectedly emitted a clip mask");
	}
	void DrawTriangle(Vector2D first, Vector2D second, Vector2D third) override {
		DrawLine(first, second);
		DrawLine(second, third);
	}
	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override { return renderer.MeasureText(text, style); }
	void DrawText(std::string const& text, int x, int y, VideoOverlayTextStyle const& style) override {
		labels.push_back({.text = text, .x = x, .y = y, .extent = renderer.MeasureText(text, style)});
	}
};

class VisualAppearanceWitness final : public VideoOverlayDrawContext {
	VideoOverlayTextRenderer& renderer;
	agi::Color line, fill;
	float fill_alpha = 0;

	public:
	struct Shape {
		Vector2D first, second;
		agi::Color line, fill;
		float alpha;
		bool operator==(Shape const&) const = default;
	};
	struct PerspectiveBatch {
		std::vector<VideoOverlayPerspectiveVertex> grid, axes, arrows;
		VideoOverlayPerspectiveTransform transform;
		agi::Color primary, secondary;
		int width;
	};
	std::vector<Shape> shapes;
	std::vector<PerspectiveBatch> batches;
	explicit VisualAppearanceWitness(VideoOverlayTextRenderer& renderer) : renderer(renderer) {}
	void DrawPerspectiveBatches(std::span<VideoOverlayPerspectiveVertex const> grid,
								std::span<VideoOverlayPerspectiveVertex const> axes, std::span<VideoOverlayPerspectiveVertex const> arrows,
								VideoOverlayPerspectiveTransform const& transform, agi::Color const& primary, agi::Color const& secondary, int width) override {
		Require(width > 0 && transform.perspective_z_scale > 0 &&
					std::isfinite(transform.origin.X()) && std::isfinite(transform.origin.Y()) &&
					std::isfinite(transform.angle_x) && std::isfinite(transform.angle_y) && std::isfinite(transform.angle_z) &&
					std::isfinite(transform.fax) && std::isfinite(transform.fay) && std::isfinite(transform.perspective_z_scale),
				"Appearance perspective batch has an invalid projective transform or line width");
		for (auto const vertices : {grid, axes, arrows})
			Require(!vertices.empty() && vertices.size() % 2 == 0 && std::ranges::all_of(vertices, [](auto const& vertex) {
				return std::isfinite(vertex.x) && std::isfinite(vertex.y) && std::isfinite(vertex.z) &&
					   std::isfinite(vertex.opacity) && vertex.opacity >= 0 && vertex.opacity <= 1;
			}),
					"Appearance perspective batch has invalid line vertices or opacity");
		batches.push_back({.grid = {grid.begin(), grid.end()}, .axes = {axes.begin(), axes.end()}, .arrows = {arrows.begin(), arrows.end()}, .transform = transform, .primary = primary, .secondary = secondary, .width = width});
	}
	[[nodiscard]] bool Empty() const { return shapes.empty() && batches.empty(); }
	[[nodiscard]] bool SameGeometry(VisualAppearanceWitness const& other) const {
		auto vertices_equal = [](auto const& first, auto const& second) {
			return std::ranges::equal(first, second, [](auto const& a, auto const& b) {
				return a.x == b.x && a.y == b.y && a.z == b.z && a.opacity == b.opacity;
			});
		};
		return shapes == other.shapes && std::ranges::equal(batches, other.batches, [&](auto const& a, auto const& b) {
				   return vertices_equal(a.grid, b.grid) && vertices_equal(a.axes, b.axes) && vertices_equal(a.arrows, b.arrows) &&
						  a.transform.origin == b.transform.origin && a.transform.angle_x == b.transform.angle_x &&
						  a.transform.angle_y == b.transform.angle_y && a.transform.angle_z == b.transform.angle_z &&
						  a.transform.fax == b.transform.fax && a.transform.fay == b.transform.fay &&
						  a.transform.perspective_z_scale == b.transform.perspective_z_scale &&
						  a.primary == b.primary && a.secondary == b.secondary && a.width == b.width;
			   });
	}
	void SetLineColour(agi::Color const& value, float, int) override { line = value; }
	void SetFillColour(agi::Color const& value, float alpha) override {
		fill = value;
		fill_alpha = alpha;
	}
	void SetInvert() override {}
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override { shapes.push_back({.first = first, .second = second, .line = line, .fill = fill, .alpha = fill_alpha}); }
	void DrawLines(size_t dimensions, float const *points, size_t count) override {
		Require(dimensions == 2 && points && count % 2 == 0, "Appearance witness received an invalid line batch");
		for (size_t i = 0; i < count; i += 2) DrawLine({points[i * 2], points[i * 2 + 1]}, {points[i * 2 + 2], points[i * 2 + 3]});
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i) DrawLine(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D first, Vector2D second) override { DrawLine(first, second); }
	void DrawCircle(Vector2D center, float radius) override { DrawLine(center - radius, center + radius); }
	void DrawPolygon(Vector2D const *points, size_t count) override { DrawLineStrip(points, count); }
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D origin, Vector2D size, bool) override { DrawLine(origin, origin + size); }
	void DrawTriangle(Vector2D first, Vector2D second, Vector2D third) override {
		DrawLine(first, second);
		DrawLine(second, third);
	}
	VideoOverlayTextExtent MeasureText(std::string const& text, VideoOverlayTextStyle const& style) override { return renderer.MeasureText(text, style); }
	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override {}
};

struct SubtitleActivation {
	std::uint64_t sequence = 0;
	std::int64_t time = 0;
	std::string message;
};

class SubtitleActivationState final {
	mutable std::mutex mutex;
	SubtitleActivation latest;

	public:
	void Observe(agi::log::SinkMessage const& message) {
		if (!message.section || std::string_view(message.section) != "subtitle/provider/use")
			return;
		std::scoped_lock lock(mutex);
		++latest.sequence;
		latest.time = message.time;
		latest.message = message.message;
	}
	SubtitleActivation Latest() const {
		std::scoped_lock lock(mutex);
		return latest;
	}
};

class SubtitleActivationEmitter final : public agi::log::Emitter {
	std::shared_ptr<SubtitleActivationState> state;

	public:
	explicit SubtitleActivationEmitter(std::shared_ptr<SubtitleActivationState> state) : state(std::move(state)) {}
	void log(agi::log::SinkMessage const& message) override { state->Observe(message); }
};

class Smoke final {
	std::ofstream report{"visual-tools-result.txt"};
	std::exception_ptr failure;
	MainQueue queue{[this](std::exception_ptr const& error) { if (!failure) failure = error; }};
	AppRuntime runtime;
	SubtitleDocument document;
	std::unique_ptr<GuiWindow> window;
	GuiCustomControl *video_host = nullptr;
	std::unique_ptr<VideoWindow> video;
	std::unique_ptr<OwnedKeyIo> input;
	std::vector<std::function<void()>> pointer_disconnect;
	Point delivered_pointer;
	bool delivered_shift = false, delivered_control = false, delivered_alt = false;
	std::uint64_t pointer_event_count = 0;
	std::ofstream pointer_trace{"visual-tools-pointer.tsv"};
	std::ofstream state_trace{"visual-tools-state.tsv"};
	std::vector<std::string> original;
	std::string requested_backend;
	std::shared_ptr<SubtitleActivationState> subtitle_activation = std::make_shared<SubtitleActivationState>();
	bool completed = false;
	bool near_camera_only = false;
	std::string motion_apply_case;
	Clock::time_point const suite_deadline = Clock::now() + std::chrono::seconds(std::getenv("AEGISUB_GACUI_VISUAL_MOTION_APPLY") ? 90 : 150);

	void TraceState(char const *stage, Point point) {
		auto const surface = video->DebugSurfaceSnapshot();
		auto const& session = video->Snapshot();
		auto const *line = document.ActiveLine();
		auto hit = surface.drawn_visual_tool_snapshot ? surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(point.x), static_cast<float>(point.y))) : std::nullopt;
		state_trace << stage << '\t' << video->DebugAcceptedFrameCount() << '\t' << session.frame_revision << '\t' << session.keyframe_revision << '\t'
					<< surface.upload_revision << '\t' << surface.drawn_revision << '\t' << session.frame_pending << '\t' << session.requested_frame << '\t' << session.displayed_frame << '\t'
					<< document.Revision() << '\t' << video->DebugVisualInteractionPending() << '\t' << document.ActiveRow() << '\t' << (line ? line->Id : -1) << '\t'
					<< point.x << '\t' << point.y << '\t' << static_cast<bool>(surface.drawn_visual_tool_snapshot) << '\t' << static_cast<bool>(hit) << '\t';
		if (hit && hit->line_id)
			state_trace << *hit->line_id;
		else
			state_trace << "none";
		state_trace << '\t';
		for (int row : document.SelectedRows())
			state_trace << row << ',';
		state_trace << '\t';
		if (auto const *drag = dynamic_cast<VisualToolDragSnapshot const *>(surface.drawn_visual_tool_snapshot.get())) {
			for (auto const& feature : drag->features)
				if (line && feature.line_id == line->Id)
					state_trace << feature.type << ':' << feature.pos.X() << ',' << feature.pos.Y() << ';';
		}
		state_trace << '\t' << document.ActiveText() << '\n'
					<< std::flush;
	}
	void Check() {
		Require(Clock::now() < suite_deadline, "The visual-tools scenario exceeded its non-resettable total deadline");
		if (failure)
			std::rethrow_exception(failure);
		Require(!video->HasPresentationFailed(), "The real composited video surface failed");
	}
	void Tick() {
		queue.Flush();
		FlushOwnedWindowTasks(*window);
		window->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Check();
	}
	template <class Predicate>
	void Until(Predicate done, std::string_view message) {
		auto const deadline = std::min(suite_deadline, Clock::now() + std::chrono::seconds(10));
		do {
			Tick();
			if (done())
				return;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		} while (Clock::now() < deadline);
		throw std::runtime_error(std::string(message));
	}
	void Settled(std::uint64_t accepted_before) {
		TraceState("settled-begin", delivered_pointer);
		try {
			Until([&] { return video->DebugAcceptedFrameCount() > accepted_before && video->IsCurrentFrameDrawn(); },
				  "The subtitle/tool render did not reach the real parent before its deadline");
		}
		catch (...) {
			TraceState("settled-failed", delivered_pointer);
			throw;
		}
		TraceState("settled-drawn", delivered_pointer);
	}
	void Pass(char const *name) {
		Check();
		report << "PASS " << name << '\n'
			   << std::flush;
	}
	void AlignNativeGestureViewport() {
		auto *native = window->GetNativeWindow();
		auto *display = video->GetDisplayComposition();
		std::ofstream geometry("visual-tools-native-layout.tsv", std::ios::app);
		if (geometry.tellp() == 0)
			geometry << "phase\tnative_width\tnative_height\tclient_width\tclient_height\tbounds_x\tbounds_y\tarea_width\tarea_height"
						"\tsurface_logical_width\tsurface_logical_height\tframebuffer_width\tframebuffer_height\tupload_revision\tdrawn_revision"
						"\ttarget_width\ttarget_height\trequested_native_width\trequested_native_height\n";
		vl::vint width = 0, height = 0;
		NativeSize requested(0, 0);
		auto record = [&](char const *phase) {
			auto const actual = video->DebugSurfaceSnapshot();
			auto const native_client = native->GetClientSize();
			auto const client = window->GetClientSize();
			auto const bounds = display->GetGlobalBounds();
			auto const area = display->GetCachedClientArea();
			geometry << phase << '\t' << native_client.x.value << '\t' << native_client.y.value << '\t' << client.x << '\t' << client.y
					 << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << area.Width() << '\t' << area.Height()
					 << '\t' << actual.logical_width << '\t' << actual.logical_height << '\t' << actual.width << '\t' << actual.height
					 << '\t' << actual.upload_revision << '\t' << actual.drawn_revision << '\t' << width << '\t' << height
					 << '\t' << requested.x.value << '\t' << requested.y.value << '\n'
					 << std::flush;
		};
		auto retain_final = agi::make_scope_exit([&] { record("final"); });
		record("entry");
		Require(static_cast<bool>(geometry), "Cannot retain the native visual fixture layout operands");
		Until([&] {
			auto const actual = video->DebugSurfaceSnapshot();
			auto const area = display->GetCachedClientArea();
			return area.Width() > 0 && area.Height() > 0 && video->IsCurrentFrameDrawn() && actual.drawn_revision == actual.upload_revision &&
				   actual.logical_width == area.Width() && actual.logical_height == area.Height();
		},
			  "The visual fixture did not draw its current host allocation before preparing exact gesture geometry");
		record("layout_ready");
		auto const surface = video->DebugSurfaceSnapshot();
		auto const scale_reference = native->Convert(Size(9600, 9600));
		double const scale_x = scale_reference.x.value / 9600.0, scale_y = scale_reference.y.value / 9600.0;
		Require(scale_x == 1.25 && scale_y == 1.25, "Exact visual gestures require the declared 125-percent native host");
		auto const client = window->GetClientSize();
		width = (static_cast<vl::vint>(surface.logical_width) + 7) / 8 * 8;
		height = (static_cast<vl::vint>(surface.logical_height) + 7) / 8 * 8;
		requested = NativeSize(
			static_cast<vl::vint>(std::ceil((client.x + width - surface.logical_width) * scale_x)),
			static_cast<vl::vint>(std::ceil((client.y + height - surface.logical_height) * scale_y)));
		record("request");
		native->SetClientSize(requested);
		Until([&] {
			auto const actual = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && actual.logical_width == width && actual.logical_height == height &&
				   actual.width * 4 == width * 5 && actual.height * 4 == height * 5;
		},
			  "The visual fixture did not reach its exact native-representable display allocation");
		record("extent_ready");
		auto const unaligned = display->GetGlobalBounds();
		auto *host_bounds = video_host->GetBoundsComposition();
		auto const old = host_bounds->GetAlignmentToParent();
		auto const left = 4 + (4 - (unaligned.x1 - old.left) % 4) % 4;
		auto const top = 4 + (4 - (unaligned.y1 - old.top) % 4) % 4;
		auto const shift_x = left - old.left, shift_y = top - old.top;
		host_bounds->SetAlignmentToParent(Margin(left, top, 8 - left, 8 - top));
		Until([&] {
			auto const bounds = display->GetGlobalBounds();
			auto const actual = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && bounds.x1 == unaligned.x1 + shift_x && bounds.y1 == unaligned.y1 + shift_y &&
				   actual.logical_width == width && actual.logical_height == height && actual.width * 4 == width * 5 && actual.height * 4 == height * 5;
		},
			  "The visual fixture did not reach its native-representable absolute origin");
		Require(static_cast<bool>(geometry), "Cannot finish the native visual fixture layout operands");
	}
	[[nodiscard]] Point PointAt(double x, double y) const {
		auto const state = video->DebugSurfaceSnapshot();
		auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		std::ostringstream geometry;
		geometry << "Visual input geometry does not describe the actual open native host and completed display allocation: opening=" << window->GetOpening()
				 << " visible=" << state.visible << " pixels=" << state.width << ',' << state.height << " logical=" << state.logical_width << ',' << state.logical_height
				 << " scale=" << state.scale_x << ',' << state.scale_y << " area=" << area.x1 << ',' << area.y1 << ',' << area.x2 << ',' << area.y2
				 << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
				 << " viewport=" << state.viewport.x << ',' << state.viewport.y << ',' << state.viewport.width << ',' << state.viewport.height;
		if (auto native = window->GetNativeWindow()) {
			auto const client = native->GetClientSize();
			geometry << " native_client=" << client.x.value << ',' << client.y.value;
		}
		Require(window->GetNativeWindow() && window->GetOpening() && state.visible && state.width > 0 && state.height > 0 &&
					state.viewport.width > 0 && state.viewport.height > 0 && state.logical_width == area.Width() && state.logical_height == area.Height(),
				geometry.str());
		double const px = state.viewport.x + x * state.viewport.width / 320.0;
		double const py = state.height - state.viewport.y - state.viewport.height + y * state.viewport.height / 180.0;
		return {bounds.x1 + static_cast<vl::vint>(std::lround(px * state.logical_width / state.width)),
				bounds.y1 + static_cast<vl::vint>(std::lround(py * state.logical_height / state.height))};
	}
	[[nodiscard]] std::array<double, 2> ScriptDelta(Point start, Point end) const {
		auto const state = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		return {static_cast<double>(end.x - start.x) * 320 * state.width / (state.viewport.width * area.Width()),
				static_cast<double>(end.y - start.y) * 180 * state.height / (state.viewport.height * area.Height())};
	}
	void Mouse(wchar_t const *action, Point point, wchar_t const *modifiers = L"") {
		input->Run(vl::WString(action) + vl::itow(point.x) + L"," + vl::itow(point.y) + modifiers);
		Check();
		TraceState(vl::wtoa(vl::WString(action)).Buffer(), delivered_pointer);
		auto const state = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		pointer_trace << vl::wtoa(vl::WString(action)).Buffer() << '\t' << point.x << '\t' << point.y << '\t'
					  << delivered_pointer.x << '\t' << delivered_pointer.y << '\t' << pointer_event_count << '\t'
					  << area.Width() << '\t' << area.Height() << '\t' << state.width << '\t' << state.height << '\t'
					  << state.viewport.width << '\t' << state.viewport.height << '\t' << delivered_shift << '\t' << delivered_control << '\t' << delivered_alt << '\n'
					  << std::flush;
	}
	std::array<double, 2> Drag(double x1, double y1, double x2, double y2, bool release = true) {
		Mouse(L"!MouseMove:", PointAt(x1, y1));
		auto const ready_deadline = std::min(suite_deadline, Clock::now() + std::chrono::seconds(10));
		for (;;) {
			Tick();
			auto const surface = video->DebugSurfaceSnapshot();
			if (surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot &&
				surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y))))
				break;
			Require(Clock::now() < ready_deadline, "The intended visual handle was not actually drawn under the delivered pointer before its deadline");
		}
		TraceState("pre-press-drawn-handle", delivered_pointer);
		auto const event_count = pointer_event_count;
		Mouse(L"!LeftDown:", PointAt(x1, y1));
		Require(pointer_event_count > event_count, "Native visual press did not reach the display event receiver");
		auto const actual_start = delivered_pointer;
		Require(window->GetNativeWindow()->IsCapturing(), "Native visual pointer press did not acquire capture");
		Require(video->DebugVisualInteractionPending(), "Native capture was acquired but the visual tool did not accept the pointer press");
		Mouse(L"!MouseMove:", PointAt(x2, y2));
		if (release) {
			Mouse(L"!LeftUp:", PointAt(x2, y2));
			Require(!window->GetNativeWindow()->IsCapturing(), "Native visual release retained capture");
		}
		return ScriptDelta(actual_start, delivered_pointer);
	}
	void Reset(std::vector<int> selection = {0, 1, 2}) {
		video->SetVisualTool(VideoVisualTool::None);
		auto const accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-fixture.ass");
		document.ApplyAutomationSelection(std::move(selection), 0);
		video->Seek(0);
		Settled(accepted);
		Require(Texts(document) == original && !document.CanUndo(), "Loading a scenario did not reset the document baseline");
	}
	void CheckOtherRows(std::size_t begin) {
		auto const current = Texts(document);
		Require(current.size() == original.size(), "A visual edit changed the event count");
		for (std::size_t i = begin; i < current.size(); ++i)
			Require(current[i] == original[i], "A visual edit altered an unselected row " + std::to_string(i));
	}
	void History(std::vector<std::string> const& expected, char const *artifact) {
		document.SaveAs(std::string(artifact) + ".ass");
		auto const revision = document.Revision();
		auto const committed_revision = document.CommittedRevision();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow();
		auto const caret = document.TextSelection();
		auto require_bookmark = [&] {
			auto const current = document.TextSelection();
			Require(document.SelectedRows() == selected && document.ActiveRow() == active && current.insertion_point == caret.insertion_point &&
						current.selection_start == caret.selection_start && current.selection_end == caret.selection_end,
					"Visual history changed the selected rows, active row, or complete caret bookmark");
		};
		auto accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "One Undo did not restore all gesture rows and its exact history baseline");
		Require(document.Revision() == revision + 1 && document.CommittedRevision() == committed_revision + 1 && document.CanRedo(), "Undo did not publish exactly one restored visual-edit revision");
		require_bookmark();
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == expected && !document.CanRedo(), "One Redo did not restore the complete gesture");
		Require(document.Revision() == revision + 2 && document.CommittedRevision() == committed_revision + 2 && !document.IsModified(), "Redo did not restore the saved visual-edit checkpoint in exactly one revision");
		require_bookmark();
		Settled(accepted);
		CaptureWindow(*window, std::string(artifact) + ".bmp");
	}
	void RotateXYNearCamera() {
		Require(video->Snapshot().width == 640 && video->Snapshot().height == 480, "The near-camera consumer did not open the canonical source dimensions");
		video->SetVisualTool(VideoVisualTool::None);
		document.ApplyAutomationSelection({0}, 0);
		Require(video->SetZoom(1), "The near-camera consumer rejected its explicit native zoom");
		Until([&] {
			auto const state = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && state.drawn_revision == state.upload_revision && !state.drawn_visual_tool_snapshot &&
				   video->Snapshot().subtitles_ready && !video->Snapshot().subtitles_pending;
		},
			  "The plain near-camera frame did not reach its actual-drawn baseline");
		auto const activation = subtitle_activation->Latest();
		Require(video->Snapshot().subtitles_provider == "libass" && activation.sequence > 0 && activation.message == "Activated subtitles provider: libass (mode=PremultipliedOverlay)",
				"The near-camera fixture did not actually activate the requested libass overlay provider");
		auto const baseline = video->DebugSurfaceSnapshot();
		auto const plain = video->CaptureRgba();
		auto const revision = document.Revision();
		auto const active_id = document.ActiveLine()->Id;
		video->SetVisualTool(VideoVisualTool::RotateXY);
		Until([&] {
			auto const state = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && state.drawn_revision == state.upload_revision && state.drawn_visual_tool_snapshot &&
				   state.drawn_frame_version && state.drawn_frame_version == state.uploaded_frame_version && state.drawn_frame_number == 0;
		},
			  "The near-camera RotateXY overlay did not acquire an immutable actually-drawn snapshot");
		auto const before = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
		Require(window->GetOpening() && window->GetNativeWindow() && before.visible && before.width > 0 && before.height > 0 &&
					before.logical_width == area.Width() && before.logical_height == area.Height() && before.viewport.width > 0 && before.viewport.height > 0,
				"The near-camera surface does not describe the actual allocated native display");
		double const sx = before.logical_width / before.width, sy = before.logical_height / before.height;
		Vector2D const origin(static_cast<float>((before.viewport.x + 220.0 * before.viewport.width / 640.0) * sx),
							  static_cast<float>((before.height - before.viewport.y - before.viewport.height + 180.0 * before.viewport.height / 480.0) * sy));
		auto const marker = before.drawn_visual_tool_snapshot->HitTest(origin);
		Require(marker && marker->line_id && *marker->line_id == active_id, "The near-camera drawn origin marker does not address the actual active subtitle source");
		NearCameraLineWitness witness;
		before.drawn_visual_tool_snapshot->Draw(witness);
		Require(witness.batches.size() == 1, "The near-camera snapshot did not retain one perspective grid model");
		auto const& model = witness.batches.front();
		Require((model.transform.origin - origin).Len() <= .01f && model.transform.angle_x == 75.f && model.transform.angle_y == 80.f &&
				model.transform.angle_z == 15.f && std::abs(model.transform.fax - .2f) <= .000001f &&
				std::abs(model.transform.fay + .1f) <= .000001f && model.transform.perspective_z_scale == 640.f &&
				model.primary == agi::Color(255, 0, 255) && model.secondary == agi::Color(0, 255, 0) && model.width == 2 && model.grid.size() == 248,
			"The near-camera snapshot model differs from the fixed independently calibrated scene");
		std::array<std::array<bool, 31>, 4> seen{};
		int matching_rays = 0;
		std::vector<VideoOverlayPerspectiveVertex> target_ray, other_rays;
		std::ofstream geometry("visual-tools-near-camera-lines.tsv");
		geometry << "x1\ty1\tz1\topacity1\tx2\ty2\tz2\topacity2\tnegative_x_front_ray\n" << std::setprecision(12);
		for (size_t i = 0; i < model.grid.size(); i += 2) {
			auto const& a = model.grid[i];
			auto const& b = model.grid[i + 1];
			bool const vertical = a.x == b.x && ((a.y == 0 && std::abs(b.y) == 320) || (b.y == 0 && std::abs(a.y) == 320));
			bool const horizontal = a.y == b.y && ((a.x == 0 && std::abs(b.x) == 320) || (b.x == 0 && std::abs(a.x) == 320));
			Require(a.z == 0 && b.z == 0 && vertical != horizontal, "The near-camera grid contains an unexpected model segment");
			auto const& center = (vertical ? a.y == 0 : a.x == 0) ? a : b;
			auto const& edge = &center == &a ? b : a;
			float const fixed = vertical ? center.x : center.y;
			Require(std::isfinite(fixed) && fixed >= -300.f && fixed <= 300.f, "The near-camera grid has an invalid fixed coordinate");
			int const offset = static_cast<int>(fixed / 20.f);
			Require(offset >= -15 && offset <= 15 && fixed == offset * 20.f && edge.opacity == 0.f &&
					std::abs(center.opacity - (1.f - std::abs(offset) * .06f)) <= .000001f,
				"The near-camera grid has an unexpected spacing or endpoint opacity");
			int const direction = (vertical ? 0 : 2) + ((vertical ? edge.y : edge.x) < 0 ? 1 : 0);
			Require(!seen[direction][offset + 15], "The near-camera grid duplicated a model ray");
			seen[direction][offset + 15] = true;
			bool const front = !vertical && offset == 0 && edge.x == -320;
			matching_rays += front;
			auto& selected_rays = front ? target_ray : other_rays;
			selected_rays.push_back(a);
			selected_rays.push_back(b);
			geometry << a.x << '\t' << a.y << '\t' << a.z << '\t' << a.opacity << '\t' << b.x << '\t' << b.y << '\t' << b.z << '\t' << b.opacity << '\t' << front << '\n';
		}
		geometry.close();
		Require(static_cast<bool>(geometry), "Could not retain the near-camera perspective model witness");
		auto const overlay = video->CaptureRgba();
		auto const after = video->DebugSurfaceSnapshot();
		Require(plain.size() == overlay.size() && overlay.size() == static_cast<std::size_t>(before.width) * before.height * 4,
				"The near-camera comparison did not capture both actual allocated RGBA surfaces");
		auto write_rgba = [](char const *name, std::vector<unsigned char> const& bytes) {
			std::ofstream output(name, std::ios::binary);
			output.write(reinterpret_cast<char const *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			output.close();
			Require(static_cast<bool>(output), "Could not retain the near-camera actual framebuffer bytes");
		};
		write_rgba("visual-tools-near-camera-plain.rgba", plain);
		write_rgba("visual-tools-near-camera-overlay.rgba", overlay);
		Check();
		CaptureWindow(*window, "visual-tools-near-camera.bmp");
		auto image = GetCurrentController()->ImageService()->CreateImageFromFile(vl::WString(L"visual-tools-near-camera.bmp"));
		Require(image && image->GetFrameCount() == 1 && image->GetFrame(0), "The owned near-camera final composition could not be decoded");
		vl::stream::MemoryStream encoded;
		image->SaveToStream(encoded, INativeImage::Png);
		std::vector<unsigned char> png(static_cast<std::size_t>(encoded.Size()));
		encoded.SeekFromBegin(0);
		Require(encoded.Read(png.data(), static_cast<vl::vint>(png.size())) == static_cast<vl::vint>(png.size()) && png.size() >= 20 &&
					std::memcmp(png.data(), "\x89PNG\r\n\x1a\n", 8) == 0 && std::memcmp(png.data() + png.size() - 12, "\0\0\0\0IEND\xae\x42\x60\x82", 12) == 0,
				"The owned near-camera composition could not be encoded as complete PNG bytes");
		auto verified = GetCurrentController()->ImageService()->CreateImageFromMemory(png.data(), static_cast<vl::vint>(png.size()));
		Require(verified && verified->GetFrameCount() == 1 && verified->GetFrame(0) && verified->GetFrame(0)->GetSize() == image->GetFrame(0)->GetSize(),
				"The retained near-camera PNG does not decode to the owned final composition dimensions");
		write_rgba("visual-tools-near-camera.png", png);
		auto const after_png = video->DebugSurfaceSnapshot();
		auto same_drawn_identity = [&](CompositedVideoSurfaceSnapshot const& state) {
			return before.drawn_visual_tool_snapshot && before.drawn_visual_tool_snapshot->context && state.drawn_visual_tool_snapshot &&
				   before.drawn_visual_tool_snapshot == state.drawn_visual_tool_snapshot && before.drawn_visual_tool_snapshot->context == state.drawn_visual_tool_snapshot->context &&
				   before.uploaded_frame_version && before.drawn_frame_version && state.uploaded_frame_version == before.uploaded_frame_version && state.drawn_frame_version == before.drawn_frame_version &&
				   before.uploaded_frame_version == before.drawn_frame_version && state.drawn_revision == before.drawn_revision && state.upload_revision == before.upload_revision && state.drawn_revision == state.upload_revision &&
				   state.drawn_frame_number == before.drawn_frame_number && state.frame_number == before.frame_number && state.width == before.width && state.height == before.height &&
				   state.logical_width == before.logical_width && state.logical_height == before.logical_height && state.viewport.x == before.viewport.x && state.viewport.y == before.viewport.y && state.viewport.width == before.viewport.width && state.viewport.height == before.viewport.height;
		};
		bool const stable_identity = same_drawn_identity(after) && same_drawn_identity(after_png) && before.drawn_frame_number == video->Snapshot().displayed_frame &&
									 video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() && document.Revision() == revision && Texts(document) == original && document.ActiveLine()->Id == active_id &&
									 baseline.drawn_frame_version && baseline.drawn_frame_version == before.drawn_frame_version && baseline.drawn_frame_number == before.drawn_frame_number;
		Require(target_ray.size() == 2 && other_rays.size() == 246, "The isolated near-camera model has the wrong ray partition");
		auto isolation_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		isolation_window->GetNativeWindow()->SetBounds(window->GetNativeWindow()->GetBounds());
		auto *isolation_area = new GuiBoundsComposition;
		isolation_area->SetExpectedBounds(bounds);
		isolation_window->GetBoundsComposition()->AddChild(isolation_area);
		std::exception_ptr isolation_failure;
		CompositedVideoSurface isolation(*isolation_window, *isolation_area, [&](std::exception_ptr const& error) { if (!isolation_failure) isolation_failure = error; }, requested_backend);
		VideoFrame isolation_frame{.data = std::vector<unsigned char>(640 * 480 * 4, 64), .width = 640, .height = 480, .pitch = 640 * 4, .flipped = false};
		for (std::size_t alpha = 3; alpha < isolation_frame.data.size(); alpha += 4) isolation_frame.data[alpha] = 255;
		isolation.Present(MakeSourceFrameView(isolation_frame), 0);
		isolation.SetZoom(1, true);
		isolation_window->ShowDeactivated();
		isolation_window->ForceCalculateSizeImmediately();
		auto check_isolation = [&] {
			FlushOwnedWindowTasks(*isolation_window);
			isolation_window->ForceCalculateSizeImmediately();
			if (isolation_failure) std::rethrow_exception(isolation_failure);
			Require(!isolation.DebugSnapshot().failed, "The independent Gac isolation surface failed");
		};
		auto matches_surface = [&](CompositedVideoSurfaceSnapshot const& surface) {
			return surface.width == before.width && surface.height == before.height &&
				surface.logical_width == before.logical_width && surface.logical_height == before.logical_height &&
				surface.viewport.x == before.viewport.x && surface.viewport.y == before.viewport.y &&
				surface.viewport.width == before.viewport.width && surface.viewport.height == before.viewport.height &&
				surface.renderer_backend == requested_backend && surface.drawn_frame_number == 0 && surface.drawn_revision == surface.upload_revision;
		};
		Until([&] {
			check_isolation();
			auto const surface = isolation.DebugSnapshot();
			return isolation.DebugInteropRenderCount() > 0 && surface.visible && !surface.drawn_visual_tool_snapshot && matches_surface(surface);
		}, "The Gac isolation surface did not draw the matching plain frame");
		Require(isolation_area->GetGlobalBounds() == bounds &&
					isolation.DebugSnapshot().scale_x == before.scale_x && isolation.DebugSnapshot().scale_y == before.scale_y,
				"The isolation surface did not preserve the original client-relative allocation and DPI");
		{
			auto const isolated = isolation.DebugSnapshot();
			std::ofstream geometry_state("visual-tools-near-camera-isolation.tsv");
			geometry_state << "surface\twidth\theight\tlogical_width\tlogical_height\tscale_x\tscale_y\tviewport_x\tviewport_y\tviewport_width\tviewport_height\tdrawn_frame\tupload_revision\tdrawn_revision\n";
			auto write_state = [&](char const *name, CompositedVideoSurfaceSnapshot const& state) {
				geometry_state << name << '\t' << state.width << '\t' << state.height << '\t' << state.logical_width << '\t' << state.logical_height
							   << '\t' << state.scale_x << '\t' << state.scale_y << '\t' << state.viewport.x << '\t' << state.viewport.y
							   << '\t' << state.viewport.width << '\t' << state.viewport.height << '\t' << state.drawn_frame_number
							   << '\t' << state.upload_revision << '\t' << state.drawn_revision << '\n';
			};
			write_state("original", before);
			write_state("isolation", isolated);
			geometry_state.close();
			Require(static_cast<bool>(geometry_state), "Could not retain the matched isolation geometry");
		}
		auto const isolation_plain = isolation.CaptureRgba();
		auto capture_isolated = [&](std::vector<VideoOverlayPerspectiveVertex> const& rays) {
			auto snapshot = std::make_shared<IsolatedPerspectiveGrid>(before.drawn_visual_tool_snapshot->context,
																	  rays, model.transform, model.primary, model.secondary, model.width);
			auto const previous = isolation.DebugInteropRenderCount();
			isolation.SetVisualToolSnapshot(snapshot);
			Until([&] {
				check_isolation();
				auto const surface = isolation.DebugSnapshot();
				return isolation.DebugInteropRenderCount() > previous && surface.drawn_visual_tool_snapshot == snapshot && matches_surface(surface);
			}, "The isolated Gac grid did not reach its own matching drawn snapshot");
			auto const pixels = isolation.CaptureRgba();
			Require(matches_surface(isolation.DebugSnapshot()) && isolation.DebugSnapshot().drawn_visual_tool_snapshot == snapshot,
				"Isolated Gac readback changed its frame or snapshot identity");
			return pixels;
		};
		auto const isolation_others = capture_isolated(other_rays);
		auto const isolation_target = capture_isolated(target_ray);
		auto const isolation_full = capture_isolated(model.grid);
		Require(isolation_plain.size() == plain.size() && isolation_others.size() == plain.size() &&
			isolation_target.size() == plain.size() && isolation_full.size() == plain.size(), "The isolated Gac buffers have inconsistent dimensions");
		write_rgba("visual-tools-near-camera-isolation-plain.rgba", isolation_plain);
		write_rgba("visual-tools-near-camera-isolation-others.rgba", isolation_others);
		write_rgba("visual-tools-near-camera-isolation-target.rgba", isolation_target);
		write_rgba("visual-tools-near-camera-isolation-full.rgba", isolation_full);
		Require(same_drawn_identity(video->DebugSurfaceSnapshot()), "The separate Gac isolation surface changed the original drawn snapshot");

		std::ofstream state("visual-tools-near-camera-state.json");
		state << std::boolalpha << std::setprecision(12) << R"({"case":"VisualToolsNativeRotateXYNearCameraPreservesVisibleFrontRay","backend":")" << requested_backend
			  << R"(","subtitle_provider":"libass","subtitle_activation_sequence":)" << activation.sequence << ",\"active_source_id\":" << active_id << ",\"document_revision\":" << revision
			  << R"(,"pose":{"frx":75,"fry":80,"frz":15,"fax":0.2,"fay":-0.1,"layout_res_y":38400,"perspective_scale":640},"canonical_origin":[220,180],"canonical_right_edge":[640,400.9604],"logical_origin":[)"
			  << origin.X() << ',' << origin.Y() << R"(],"logical_ray_delta":[420,220.9604],"matching_secondary_front_model_rays":)" << matching_rays << ",\"stable_drawn_identity\":" << stable_identity;
		auto write_surface = [&](char const *stage, CompositedVideoSurfaceSnapshot const& surface) {
			state << ",\"" << stage << R"(":{"physical":[)" << surface.width << ',' << surface.height << "],\"logical\":[" << surface.logical_width << ',' << surface.logical_height
				  << "],\"scale\":[" << surface.scale_x << ',' << surface.scale_y << "],\"viewport\":[" << surface.viewport.x << ',' << surface.viewport.y << ',' << surface.viewport.width << ',' << surface.viewport.height
				  << "],\"upload_revision\":" << surface.upload_revision << ",\"drawn_revision\":" << surface.drawn_revision << ",\"uploaded_frame\":" << surface.frame_number << ",\"drawn_frame\":" << surface.drawn_frame_number
				  << ",\"snapshot\":" << reinterpret_cast<std::uintptr_t>(surface.drawn_visual_tool_snapshot.get()) << ",\"context\":" << reinterpret_cast<std::uintptr_t>(surface.drawn_visual_tool_snapshot ? surface.drawn_visual_tool_snapshot->context.get() : nullptr);
			auto write_version = [&](char const *name, auto const& version) {
				state << ",\"" << name << "\":";
				if (version)
					state << "{\"provider\":" << version->provider << ",\"content\":" << version->content << ",\"request\":" << version->request << '}';
				else
					state << "null";
			};
			write_version("uploaded_version", surface.uploaded_frame_version);
			write_version("drawn_version", surface.drawn_frame_version);
			state << '}';
		};
		write_surface("plain", baseline);
		write_surface("before_readback", before);
		write_surface("after_readback", after);
		write_surface("after_final_png", after_png);
		state << R"(,"isolation_surface":{"ownership":"separate","gl_context_identity":"not_observed"})";
		state << ",\"display_bounds\":[" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << R"(],"pixel_contract":{"logical_half_extent":2,"minimum_new_green_pixels":4,"green_minimum":200,"green_channel_advantage":100},"bands":[)";
		bool bands_unclipped = true, raster_visible = true, isolated_ray = true;
		for (int index = 0; int const offset : {80, 160, 240, 320}) {
			Vector2D const center = origin + Vector2D(static_cast<float>(offset), static_cast<float>(offset * 220.9604 / 420));
			int const x1 = static_cast<int>(std::floor((center.X() - 2) / sx)), x2 = static_cast<int>(std::ceil((center.X() + 2) / sx));
			int const y1 = static_cast<int>(std::floor((center.Y() - 2) / sy)), y2 = static_cast<int>(std::ceil((center.Y() + 2) / sy));
			bool unclipped = x1 >= 0 && y1 >= 0 && x2 <= before.width && y2 <= before.height;
			for (GuiGraphicsComposition *ancestor = video->GetDisplayComposition(); ancestor; ancestor = ancestor->GetParent()) {
				auto const clip = ancestor->GetGlobalBounds();
				unclipped = unclipped && bounds.x1 + center.X() - 2 >= clip.x1 && bounds.y1 + center.Y() - 2 >= clip.y1 &&
							bounds.x1 + center.X() + 2 <= clip.x2 && bounds.y1 + center.Y() + 2 <= clip.y2;
			}
			int green_pixels = 0, plain_green_pixels = 0;
			int other_changed_pixels = 0, full_target_mismatches = 0, shared_target_pixels = 0;
			if (unclipped) {
				auto is_green = [](auto const& pixels, std::size_t pixel) {
					return pixels[pixel + 1] >= 200 && static_cast<int>(pixels[pixel + 1]) - pixels[pixel] >= 100 && static_cast<int>(pixels[pixel + 1]) - pixels[pixel + 2] >= 100;
				};
				for (int y = y1; y < y2; ++y)
					for (int x = x1; x < x2; ++x) {
						auto const pixel = (static_cast<std::size_t>(y) * before.width + x) * 4;
						bool const actual_new_green = is_green(overlay, pixel) && !is_green(plain, pixel);
						bool const isolated_new_green = is_green(isolation_target, pixel) && !is_green(isolation_plain, pixel);
						plain_green_pixels += is_green(plain, pixel);
						green_pixels += actual_new_green;
						shared_target_pixels += actual_new_green && isolated_new_green;
						bool other_changed = false, full_differs = false;
						for (std::size_t channel = 0; channel < 3; ++channel) {
							other_changed = isolation_others[pixel + channel] != isolation_plain[pixel + channel] || other_changed;
							full_differs = isolation_full[pixel + channel] != isolation_target[pixel + channel] || full_differs;
						}
						other_changed_pixels += other_changed;
						full_target_mismatches += full_differs;
					}
			}
			bands_unclipped = bands_unclipped && unclipped;
			raster_visible = raster_visible && green_pixels >= 4 && plain_green_pixels == 0;
			isolated_ray = isolated_ray && other_changed_pixels == 0 && full_target_mismatches == 0 && shared_target_pixels >= 4;
			state << (index++ ? "," : "") << "{\"offset_x\":" << offset << ",\"logical_center\":[" << center.X() << ',' << center.Y() << "],\"physical_band\":[" << x1 << ',' << y1 << ',' << x2 << ',' << y2
				  << "],\"unclipped\":" << unclipped << ",\"new_green_pixels\":" << green_pixels << ",\"plain_green_pixels\":" << plain_green_pixels << ",\"other_changed_pixels\":" << other_changed_pixels << ",\"full_target_mismatches\":" << full_target_mismatches
				  << ",\"shared_target_pixels\":" << shared_target_pixels << '}';
		}
		state << "],\"bands_unclipped\":" << bands_unclipped << ",\"isolated_expected_ray\":" << isolated_ray << ",\"raster_visible\":" << raster_visible << "}\n";
		state.close();
		Require(static_cast<bool>(state), "Could not retain complete near-camera geometry, identity and pixel evidence");
		Check();
		Require(stable_identity, "Near-camera readback or final capture changed the positive actually-drawn frame/snapshot/context identity");
		Require(bands_unclipped, "A predeclared near-camera stroke band does not fit the actual native display and ancestor clipping");
		Require(isolated_ray, "Another grid segment changed the isolated near-camera stroke band or the original frame did not overlap the isolated target ray");
		Require(matching_rays == 1, "The actually-drawn RotateXY snapshot lost the continuous secondary width2 negative-X front ray toward canonical (640,400.9604)");
		Require(raster_visible, "The actual RotateXY framebuffer lost the independently expected green front-ray stroke in one or more fixed bands");
		Pass("VisualToolsNativeRotateXYNearCameraPreservesVisibleFrontRay");
	}
	void RenderedHandles() {
		video->SetVisualTool(VideoVisualTool::None);
		Tick();
		auto const plain = video->CaptureRgba();
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		auto const drawn = video->CaptureRgba();
		auto const state = video->DebugSurfaceSnapshot();
		Require(video->IsCurrentFrameDrawn() && state.drawn_revision == state.upload_revision && state.drawn_frame_number == video->Snapshot().displayed_frame &&
					dynamic_cast<VisualToolDragSnapshot const *>(state.drawn_visual_tool_snapshot.get()),
				"Handle pixels do not belong to the matching actually drawn Drag snapshot and displayed frame");
		auto const projected = PointAt(80, 60);
		auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
		auto const hit = state.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(projected.x - bounds.x1), static_cast<float>(projected.y - bounds.y1)));
		Require(hit && hit->line_id && *hit->line_id == document.ActiveLine()->Id,
				"The independently projected handle pixels and drawn hit-test snapshot address different subtitle identities");
		Require(plain.size() == drawn.size() && drawn.size() == static_cast<std::size_t>(state.width) * state.height * 4,
				"Tool comparison did not capture the allocated real surface");
		auto const center_x = state.viewport.x + 80 * state.viewport.width / 320;
		auto const center_y = state.height - state.viewport.y - state.viewport.height + 60 * state.viewport.height / 180;
		int changed = 0;
		for (int y = std::max(0, center_y - 10); y < std::min(state.height, center_y + 11); ++y)
			for (int x = std::max(0, center_x - 10); x < std::min(state.width, center_x + 11); ++x) {
				auto const pixel = (static_cast<std::size_t>(y) * state.width + x) * 4;
				if (!std::equal(plain.begin() + pixel, plain.begin() + pixel + 3, drawn.begin() + pixel))
					++changed;
			}
		Require(changed >= 12, "Enabling Drag did not draw its handle at the independently projected script position");
		CaptureWindow(*window, "visual-tools-handles.bmp");
	}
	void DrawnStartAt(int row, double x, double y, std::vector<unsigned char> const *plain = nullptr) {
		auto const state = video->DebugSurfaceSnapshot();
		Require(video->IsCurrentFrameDrawn() && state.drawn_revision == state.upload_revision && state.drawn_frame_number == video->Snapshot().displayed_frame &&
					dynamic_cast<VisualToolDragSnapshot const *>(state.drawn_visual_tool_snapshot.get()),
				"An independently expected start handle has no matching completed Drag draw");
		auto const point = PointAt(x, y);
		auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
		auto const hit = state.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(point.x - bounds.x1), static_cast<float>(point.y - bounds.y1)));
		auto const& line = *std::next(document.ReadOnlyFile()->Events.begin(), row);
		Require(hit && hit->line_id && *hit->line_id == line.Id && hit->type == DRAG_BIG_SQUARE,
				"The drawn start handle did not match its independently projected script position and subtitle identity");
		if (!plain)
			return;
		auto const drawn = video->CaptureRgba();
		Require(plain->size() == drawn.size() && drawn.size() == static_cast<std::size_t>(state.width) * state.height * 4,
				"Styled handle pixel comparison used different real surface allocations");
		auto const px = static_cast<int>(std::lround(state.viewport.x + x * state.viewport.width / 320));
		auto const py = static_cast<int>(std::lround(state.height - state.viewport.y - state.viewport.height + y * state.viewport.height / 180));
		int changed = 0;
		for (int yy = std::max(0, py - 10); yy < std::min(state.height, py + 11); ++yy)
			for (int xx = std::max(0, px - 10); xx < std::min(state.width, px + 11); ++xx) {
				auto const offset = (static_cast<std::size_t>(yy) * state.width + xx) * 4;
				if (!std::equal(plain->begin() + offset, plain->begin() + offset + 3, drawn.begin() + offset))
					++changed;
			}
		Require(changed >= 12, "No real Drag handle pixels were drawn near the independently expected style/margin anchor");
	}
	void StyledFallbackDrag() {
		WriteScenarioFixture("visual-tools-styled.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Anchored,Speaker A,0,0,0,,{\\bord2}style fallback\n"
							 "Dialogue: 1,0:00:00.00,0:00:02.00,Anchored,Speaker B,41,0,35,,{\\an7\\i1}dialogue upper-left\n"
							 "Dialogue: 2,0:00:00.00,0:00:02.00,Anchored,Speaker C,0,71,0,,dialogue right margin\n"
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Sentinel,0,0,0,,{\\an5\\b1}unselected sentinel\n");
		std::vector<std::string> const before{R"({\bord2}style fallback)", R"({\an7\i1}dialogue upper-left)", "dialogue right margin", R"({\an5\b1}unselected sentinel)"};
		video->SetVisualTool(VideoVisualTool::None);
		auto accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-styled.ass");
		document.ApplyAutomationSelection({0, 1, 2}, 0);
		video->Seek(0);
		Settled(accepted);
		Require(Texts(document) == before && !document.CanUndo() && !document.IsModified(), "The styled fallback fixture did not load its exact baseline");
		auto const plain = video->CaptureRgba();
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		DrawnStartAt(0, 289, 157, &plain);
		DrawnStartAt(1, 41, 35, &plain);
		DrawnStartAt(2, 249, 157, &plain);
		CaptureWindow(*window, "visual-tools-styled-anchors.bmp");
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(289, 157, 277, 145);
		Settled(accepted);
		auto const result = Texts(document);
		Near(Tag(result[0], "pos"), {289 + delta[0], 157 + delta[1]}, 0.002, "Inherited bottom-right style anchor");
		Near(Tag(result[1], "pos"), {41 + delta[0], 35 + delta[1]}, 0.002, "Dialogue margins and alignment override");
		Near(Tag(result[2], "pos"), {249 + delta[0], 157 + delta[1]}, 0.002, "Dialogue right margin with inherited vertical margin");
		WholeText(result[0], "pos", R"({\bord2<edited>}style fallback)");
		WholeText(result[1], "pos", R"({\an7\i1<edited>}dialogue upper-left)");
		WholeText(result[2], "pos", "{<edited>}dialogue right margin");
		Require(result[3] == before[3] && document.Revision() == revision + 1 && document.SelectedRows() == selected && document.ActiveRow() == 0,
				"Styled multiline Drag changed an unselected row, selection, or transaction count");
		auto require_metadata = [&] {
			int row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				std::array<int, 3> const margins = row == 1 ? std::array{41, 0, 35} : row == 2 ? std::array{0, 71, 0}
																							   : std::array{0, 0, 0};
				Require(line.Row == row && line.Margin == margins && line.Style.get() == (row < 3 ? "Anchored" : "Default") && line.Start.GetMillisecond() == 0 && line.End.GetMillisecond() == 2000,
						"Styled visual editing or history changed non-text style, margin, timing, or row metadata");
				++row;
			}
		};
		require_metadata();
		document.SaveAs("visual-tools-styled-output.ass");
		Require(document.Revision() == revision + 2 && !document.IsModified(), "Saving the styled edit did not publish exactly one saved checkpoint revision");
		auto const saved_revision = document.Revision();
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == before && !document.CanUndo() && document.SelectedRows() == selected && document.ActiveRow() == 0,
				"One Undo did not restore every styled row and selection bookmark");
		Require(document.Revision() == saved_revision + 1, "Styled Undo did not publish exactly one restored document revision");
		require_metadata();
		Settled(accepted);
		DrawnStartAt(0, 289, 157);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == result && !document.CanRedo() && !document.IsModified() && document.Revision() == saved_revision + 2,
				"One Redo did not restore the exact styled multiline edit and saved checkpoint");
		require_metadata();
		Settled(accepted);
		CaptureWindow(*window, "visual-tools-styled-drag.bmp");
		Pass("VisualToolsNativeStyledFallbackUsesAlignmentAndDialogueMargins");
		Reset();
	}
	void MixedMotionDoubleClick() {
		WriteScenarioFixture("visual-tools-mixed-motion.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\pos(80,60)\\move(120,70,220,100,0,1600)\\org(70,50)\\bord2}mixed motion\n"
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\pos(30,140)}untouched sentinel\n");
		std::vector<std::string> const before{R"({\pos(80,60)\move(120,70,220,100,0,1600)\org(70,50)\bord2}mixed motion)", R"({\pos(30,140)}untouched sentinel)"};
		video->SetVisualTool(VideoVisualTool::None);
		auto accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-mixed-motion.ass");
		document.ApplyAutomationSelection({0}, 0);
		video->Seek(0);
		Settled(accepted);
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		DrawnStartAt(0, 80, 60);
		auto const revision = document.Revision();
		auto const surface = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!LeftDbClick:", PointAt(160, 125));
		double const dx = (delivered_pointer.x * static_cast<double>(surface.width) / area.Width() - surface.viewport.x) * 320 / surface.viewport.width - 80;
		double const dy = (delivered_pointer.y * static_cast<double>(surface.height) / area.Height() - (surface.height - surface.viewport.y - surface.viewport.height)) * 180 / surface.viewport.height - 60;
		Until([&] { return document.Revision() == revision + 1 && video->DebugAcceptedFrameCount() > accepted && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
			  "Native double-click did not commit and present its discrete mixed-motion edit");
		auto const doubled = Texts(document);
		Near(Tag(doubled[0], "move"), {120 + dx, 70 + dy, 220 + dx, 100 + dy, 0, 1600}, 0.002, "Double-click translates both motion endpoints");
		Near(Tag(doubled[0], "org"), {70 + dx, 50 + dy}, 0.002, "Double-click translates explicit origin");
		Require(doubled[0].find("\\pos(") == std::string::npos && doubled[1] == before[1], "Double-click retained mutually exclusive position or changed another row");
		std::regex const move_tag(R"(\\move\([^)]*\))");
		std::regex const origin_tag(R"(\\org\([^)]*\))");
		auto normalized_text = [&](std::string const& text) {
			return std::regex_replace(std::regex_replace(text, move_tag, "<move>"), origin_tag, "<org>");
		};
		Require(normalized_text(doubled[0]) == "{\\bord2<move><org>}mixed motion",
				"Double-click changed non-target ASS or lost exact move/origin normalization");
		DrawnStartAt(0, 120 + dx, 70 + dy);
		CaptureWindow(*window, "visual-tools-double-click-normalized.bmp");
		accepted = video->DebugAcceptedFrameCount();
		auto const next_delta = Drag(120 + dx, 70 + dy, 126 + dx, 74 + dy);
		Settled(accepted);
		auto const dragged = Texts(document);
		Near(Tag(dragged[0], "move"), {120 + dx + next_delta[0], 70 + dy + next_delta[1], 220 + dx, 100 + dy, 0, 1600}, 0.002, "Drag following normalized mixed-motion double-click");
		Near(Tag(dragged[0], "org"), {70 + dx, 50 + dy}, 0.002, "Subsequent start drag preserves translated origin");
		Require(normalized_text(dragged[0]) == "{\\bord2<org><move>}mixed motion", "The subsequent start drag changed non-target ASS text or exact tag normalization");
		Require(dragged[1] == before[1] && document.Revision() == revision + 2 && !window->GetNativeWindow()->IsCapturing(), "The following drag changed another row, transaction count, or capture ownership");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == doubled && document.Undo() && Texts(document) == before && !document.CanUndo(),
				"Double-click and following drag did not retain two exact independent Undo boundaries");
		Require(document.Redo() && Texts(document) == doubled && document.Redo() && Texts(document) == dragged && !document.CanRedo(),
				"Redo did not restore both complete mixed-motion transactions");
		Settled(accepted);
		DrawnStartAt(0, 120 + dx + next_delta[0], 70 + dy + next_delta[1]);
		document.SaveAs("visual-tools-double-click-output.ass");
		CaptureWindow(*window, "visual-tools-double-click-following-drag.bmp");
		Pass("VisualToolsNativeMixedMotionDoubleClickKeepsCanonicalHandlesAndHistory");
		Reset();
	}
	void MixedDrag() {
		Reset();
		RenderedHandles();
		auto const accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(80, 60, 104, 72);
		Settled(accepted);
		auto const result = Texts(document);
		Near(Tag(result[0], "pos"), {80 + delta[0], 60 + delta[1]}, 0.002, "Selected static position");
		Near(Tag(result[1], "move"), {120 + delta[0], 70 + delta[1], 220, 100, 0, 1600}, 0.002, "Only selected move start");
		Near(Tag(result[2], "pos"), {180 + delta[0], 100 + delta[1]}, 0.002, "Second selected static position");
		Near(Tag(result[0], "org"), {70, 50}, 0, "Unselected origin");
		Near(Tag(result[1], "org"), {110, 60}, 0, "Unselected moving origin");
		Near(Tag(result[2], "iclip"), {40, 25, 270, 155}, 0, "Unchanged inverse clip");
		WholeText(result[0], "pos", R"({\org(70,50)\clip(30,20,280,160)<edited>}mixed position)");
		WholeText(result[1], "move", R"({\org(110,60)\clip(20,15,300,170)<edited>}moving line)");
		WholeText(result[2], "pos", R"({\iclip(40,25,270,155)<edited>}inverse crop)");
		CheckOtherRows(3);
		History(result, "visual-tools-mixed-drag");
		Pass("VisualToolsNativeMixedDragCommitsOneUndoAndRendersHandles");
	}
	void RectClip() {
		Reset();
		video->SetVisualTool(VideoVisualTool::RectClip);
		Tick();
		auto const accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(30, 20, 48, 32);
		Settled(accepted);
		auto const result = Texts(document);
		Near(Tag(result[0], "clip"), {30 + delta[0], 20 + delta[1], 280, 160}, 0.002, "Active rectangle corner");
		Near(Tag(result[1], "clip"), {30 + delta[0], 20 + delta[1], 280, 160}, 0.002, "Selected regular clip");
		Near(Tag(result[2], "iclip"), {30 + delta[0], 20 + delta[1], 280, 160}, 0.002, "Selected inverse clip retains polarity");
		Require(result[2].find("\\clip(") == std::string::npos && result[0].find("\\iclip(") == std::string::npos,
				"Rectangular clipping introduced mutually exclusive tags");
		Near(Tag(result[1], "move"), {120, 70, 220, 100, 0, 1600}, 0, "Clip edit preserves motion");
		WholeText(result[0], "clip", R"({\pos(80,60)\org(70,50)<edited>}mixed position)");
		WholeText(result[1], "clip", R"({\move(120,70,220,100,0,1600)\org(110,60)<edited>}moving line)");
		WholeText(result[2], "iclip", R"({\pos(180,100)<edited>}inverse crop)");
		CheckOtherRows(3);
		History(result, "visual-tools-rect-clip");
		Pass("VisualToolsNativeRectClipPreservesInverseAndOneUndo");
	}
	void MotionApplyPublicationRecovery(bool clip) {
		namespace mt = aegisub::motion_track;
		auto const *name = clip ? "VisualToolsNativeMotionApplyPublicationFailureRetiresRectClipAndRecovers"
								: "VisualToolsNativeMotionApplyPublicationFailureRetiresDragAndRecovers";
		auto const artifact = std::string("visual-tools-motion-apply-") + (clip ? "rect-clip" : "drag");
		Reset();
		mt::ApplyPlanInput plan_input;
		plan_input.timecodes = video->Snapshot().summary.timecodes;
		plan_input.video_frame_count = video->Snapshot().frame_count;
		plan_input.decode_interval = plan_input.direction_domain = {.first = 0, .last = 49};
		plan_input.storage_width = plan_input.script_width = 320;
		plan_input.storage_height = plan_input.script_height = 180;
		plan_input.options.mode = mt::ApplyMode::Exact;
		for (int frame = 0; frame < 50; ++frame) {
			mt::TrackSample sample;
			sample.frame = frame;
			sample.status = mt::TrackStatus::Ok;
			sample.center_x = frame * 1.25;
			sample.center_y = frame * .5;
			plan_input.samples.push_back(sample);
		}
		auto captured = document.CaptureMotionTrackSource(plan_input.timecodes, plan_input.video_frame_count, false);
		Require(captured.has_value(), "Cannot capture the native visual gesture Motion source");
		auto const plan = document.BuildMotionTrackPlan(captured->identity, plan_input);
		Require(plan.has_mutations() && plan.lines.size() == 3, "Motion recovery must replace all three selected gesture sources");
		std::size_t expected_rows = original.size() - plan.lines.size();
		for (auto const& line : plan.lines) {
			Require(line.parts.size() > 1, "Motion recovery must exercise split-row identity replacement");
			expected_rows += line.parts.size();
		}
		auto accepted = video->DebugAcceptedFrameCount();
		auto const overlay_before = video->DebugSurfaceSnapshot().upload_revision;
		video->SetVisualTool(clip ? VideoVisualTool::RectClip : VideoVisualTool::Drag);
		Until([&] {
			auto const surface = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && surface.drawn_visual_tool_snapshot &&
				   surface.upload_revision > overlay_before && surface.drawn_revision == surface.upload_revision;
		},
			  "The selected visual tool overlay did not reach its actual drawn revision");
		double const x = clip ? 30 : 80;
		double const y = clip ? 20 : 60;
		auto const before_hold = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
		Mouse(L"!MouseMove:", PointAt(x, y));
		auto const feature = before_hold->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y)));
		Require(feature.has_value(), "The held preview source feature was not actually drawn");
		Drag(x, y, x + 18, y + 12, false);
		auto const held_endpoint = Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y));
		Require(!before_hold->HitTest(held_endpoint), "The held preview endpoint still overlaps an original drawn feature");
		Until([&] {
			auto const surface = video->DebugSurfaceSnapshot();
			if (video->DebugAcceptedFrameCount() <= accepted || !video->IsCurrentFrameDrawn() ||
				!surface.drawn_visual_tool_snapshot || surface.drawn_revision != surface.upload_revision)
				return false;
			auto const moved = surface.drawn_visual_tool_snapshot->HitTest(held_endpoint);
			return moved && moved->line_id == feature->line_id && moved->type == feature->type && moved->index == feature->index;
		},
			  "The held native gesture did not draw the same feature at its changed draft endpoint");
		auto const held = video->DebugVisualInteractionSnapshot();
		Require(held.controller_interacting && held.captured && held.interaction_id != 0 && window->GetNativeWindow()->IsCapturing(),
				"The fault case did not establish a real held native visual draft");
		Require(Texts(document) == original && !document.CanUndo(), "The held visual preview committed before Motion Apply");
		TraceState("motion-apply-held-before-fault", delivered_pointer);
		struct PublicationFailure {};
		int notifications = 0;
		agi::signal::Connection observer = document.AddContentChangedListener([&] {
			++notifications;
			throw PublicationFailure{};
		});
		std::string message;
		bool committed_failure = false;
		try {
			document.ApplyMotionTrackPlan(captured->identity, captured->revision, plan, plan_input.timecodes, message);
		}
		catch (mt::MotionTrackApplyPublicationError const& error) {
			try {
				std::rethrow_exception(error.Cause());
			}
			catch (PublicationFailure const&) {
				committed_failure = true;
			}
		}
		observer.Disconnect();
		Require(committed_failure && notifications == 1, "The early Motion observer did not report one committed publication failure");
		Require(std::cmp_equal(document.RowCount(), expected_rows) && document.CanUndo() && !document.CanRedo(),
				"The failed publication did not install split rows and history together");
		auto const committed = Texts(document);
		auto const revision = document.Revision();
		auto const committed_revision = document.CommittedRevision();
		std::ofstream state(artifact + "-recovery.tsv");
		auto record = [&](char const *phase) {
			auto const interaction = video->DebugVisualInteractionSnapshot();
			state << phase << '\t' << document.RowCount() << '\t' << document.Revision() << '\t' << document.CommittedRevision()
				  << '\t' << interaction.controller_interacting << '\t' << interaction.captured << '\t' << interaction.interaction_id
				  << '\t' << window->GetNativeWindow()->IsCapturing() << '\t' << video->DebugVisualInteractionPending() << '\n'
				  << std::flush;
		};
		record("after-committed-publication-failure");
		Mouse(L"!LeftUp:", PointAt(x + 18, y + 12));
		record("after-stale-native-release");
		Require(Texts(document) == committed && document.Revision() == revision && document.CommittedRevision() == committed_revision,
				"A stale visual release changed the installed Motion transaction");
		auto const retired = video->DebugVisualInteractionSnapshot();
		Require(!retired.controller_interacting && !retired.captured && !window->GetNativeWindow()->IsCapturing(),
				"The stale native release retained the interrupted gesture or capture");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == original && !document.CanUndo() && document.CanRedo(),
				"One Undo did not restore the pre-Motion source and history");
		Settled(accepted);
		record("after-undo-rebind-drawn");
		accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(x, y, x + 24, y + 16);
		Settled(accepted);
		auto const edited = Texts(document);
		Require(document.Revision() == revision + 2 && document.CommittedRevision() == committed_revision + 2 && document.CanUndo() && !document.CanRedo(),
				"The recovered native gesture did not create exactly one new history transaction");
		Near(Tag(edited[0], clip ? "clip" : "pos"), clip ? std::vector<double>{30 + delta[0], 20 + delta[1], 280, 160} : std::vector<double>{80 + delta[0], 60 + delta[1]}, .002, "Recovered native visual edit");
		Require(edited != original, "The recovered native gesture did not change its target");
		CheckOtherRows(3);
		record("after-new-native-edit-drawn");
		document.SaveAs(artifact + "-recovered.ass");
		record("after-new-edit-save");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "Recovered native edit did not undo as exactly one transaction");
		Settled(accepted);
		record("after-new-edit-undo-drawn");
		Pass(name);
	}
	void RotateAndScale(VideoVisualTool mode) {
		bool const xy = mode == VideoVisualTool::RotateXY;
		bool const rotation = mode != VideoVisualTool::Scale;
		auto artifact = [&](char const *suffix) { return std::string("visual-tools-") + (xy ? "rotate-xy" : rotation ? "rotate"
																													 : "scale") +
														 suffix; };
		WriteScenarioFixture("visual-tools-transform.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,甲,0,0,0,,{\\pos(110,90)\\org(90,70)\\frx15\\fry25\\frz30\\fax0.2\\fay-0.1\\fscx135\\fscy75\\bord2}旋转 café\\Nالعربية\n"
							 "Dialogue: 1,0:00:00.00,0:00:02.00,Transform,乙,0,0,0,,{\\pos(200,110)\\clip(10,15,290,165)\\i1}inherited 日本語\n"
							 "Dialogue: 2,0:00:03.00,0:00:04.00,Default,Sentinel,0,0,0,,{\\pos(40,150)\\frz270\\fscx50\\fscy150}untouched future row\n");
		video->SetVisualTool(VideoVisualTool::None);
		auto accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-transform.ass");
		document.ApplyAutomationSelection({0, 1}, rotation ? 0 : 1);
		video->Seek(0);
		Settled(accepted);
		auto const before = Texts(document);
		auto const revision = document.Revision();
		auto const selection = document.SelectedRows();
		auto const active = document.ActiveRow();
		auto const active_id = document.ActiveLine()->Id;
		std::vector<std::string> baseline_events, baseline_styles, baseline_info;
		for (auto const& line : document.ReadOnlyFile()->Events)
			baseline_events.push_back(line.GetEntryData());
		for (auto const& style : document.ReadOnlyFile()->Styles)
			baseline_styles.push_back(style.GetEntryData());
		for (auto const& info : document.ReadOnlyFile()->Info)
			baseline_info.push_back(info.GetEntryData());
		Require(document.ReadOnlyFile()->Attachments.empty() && document.ReadOnlyFile()->Extradata.empty(), "The controlled transform fixture unexpectedly contains attachments or extradata");
		auto require_info_sections = [&](SubtitleDocument const& current) {
			std::vector<std::string> info_entries;
			for (auto const& info : current.ReadOnlyFile()->Info)
				info_entries.push_back(info.GetEntryData());
			Require(info_entries == baseline_info, "Transform or save/reopen changed complete Script Info entries");
			Require(current.ReadOnlyFile()->Attachments.empty() && current.ReadOnlyFile()->Extradata.empty(), "Transform or save/reopen introduced attachments or extradata into the controlled fixture");
		};
		if (!rotation) {
			OPT_SET("Video/Scroll Action")->SetInt(ZOOM_VIDEO);
			auto const center = PointAt(160, 90);
			Mouse(L"!MouseMove:", center);
			input->Run(L"!MouseWheelUp:1");
			Tick();
			Mouse(L"!MiddleDown:", center);
			Mouse(L"!MouseMove:", Point(center.x + 16, center.y + 8));
			Mouse(L"!MiddleUp:", Point(center.x + 16, center.y + 8));
			Tick();
			auto const transformed = video->DebugSurfaceSnapshot().content_transform;
			Require(transformed.zoom > 1 && transformed.pan_x != 0 && transformed.pan_y != 0, "Scale setup did not establish an actual nondefault zoom/pan viewport");
		}
		auto const plain = video->CaptureRgba();
		video->SetVisualTool(mode);
		Tick();
		auto baseline = video->DebugSurfaceSnapshot();
		Require(video->IsCurrentFrameDrawn() && baseline.drawn_revision == baseline.upload_revision && baseline.drawn_visual_tool_snapshot,
				"A transform tool did not publish its actually completed immutable snapshot");
		auto const baseline_pixels = video->CaptureFrameRgba().rgba;
		auto const overlay = video->CaptureRgba();
		Require(overlay.size() == plain.size() && overlay != plain, "The transform overlay did not change actual composited pixels");
		auto const begin = PointAt(rotation ? 145 : 170, rotation ? 70 : 85);
		auto const end = PointAt(rotation ? 90 : 194, rotation ? 125 : 73);
		Mouse(L"!MouseMove:", begin);
		Tick();
		Mouse(L"!LeftDown:", begin);
		Mouse(L"!LeftUp:", begin);
		Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); }, "An empty transform hold did not retire its presentation");
		Require(Texts(document) == before && document.Revision() == revision && !document.CanUndo(), "An empty transform hold normalized text or created history");
		Mouse(L"!LeftDown:", begin);
		auto const start = delivered_pointer;
		Require(window->GetNativeWindow()->IsCapturing() && video->DebugVisualInteractionPending(), "A transform hold did not capture its owning native window");
		accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!MouseMove:", end);
		auto const finish = delivered_pointer;
		Settled(accepted);
		auto const preview = video->DebugSurfaceSnapshot();
		auto const preview_pixels = video->CaptureFrameRgba().rgba;
		Require(preview_pixels.size() == baseline_pixels.size() && preview_pixels != baseline_pixels, "Transform preview did not change real subtitle pixels independently of its tool overlay");
		std::ofstream raw_pixels(artifact("-preview.rgba"), std::ios::binary);
		raw_pixels.write(reinterpret_cast<char const *>(preview_pixels.data()), static_cast<std::streamsize>(preview_pixels.size()));
		raw_pixels.close();
		Require(static_cast<bool>(raw_pixels), "Could not retain actual transform subtitle preview pixels");
		Require(Texts(document) == before && document.Revision() == revision && !document.CanUndo(), "A transform preview mutated committed text or history");
		Require(preview.drawn_visual_tool_snapshot && preview.drawn_visual_tool_snapshot != baseline.drawn_visual_tool_snapshot &&
					preview.drawn_revision == preview.upload_revision && preview.drawn_frame_version == preview.uploaded_frame_version &&
					preview.drawn_frame_number == video->Snapshot().displayed_frame,
				"A transform preview did not replace the completed snapshot and exact drawn frame identity");
		bool const captured = window->GetNativeWindow()->IsCapturing();
		Require(captured && video->DebugVisualInteractionPending(), "Presented transform preview lost live native capture or its interaction owner");
		CaptureWindow(*window, artifact("-preview.bmp"));
		std::ofstream evidence(artifact("-drawn.json"));
		evidence << "{\"mode\":" << static_cast<int>(mode) << ",\"active_id\":" << active_id << ",\"source_generation\":" << video->Snapshot().source_generation
				 << ",\"committed_revision\":" << revision << ",\"preview_upload_revision\":" << preview.upload_revision << ",\"preview_drawn_revision\":" << preview.drawn_revision
				 << ",\"drawn_frame\":" << preview.drawn_frame_number << ",\"captured\":" << (captured ? "true" : "false") << ",\"preview_only\":true}\n";
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not retain transform draw/document/native-capture evidence");
		accepted = video->DebugAcceptedFrameCount();
		auto const preview_frame_revision = video->Snapshot().frame_revision;
		bool final_press_checked = false;
		std::uint64_t retired_final_id = 0;
		bool release_delivered = false;
		auto clear_final_observer = agi::make_scope_exit([&] { video->SetStateChangedCallback({}); });
		video->SetStateChangedCallback([&] {
			if (final_press_checked || document.Revision() != revision + 1 || video->Snapshot().frame_revision <= preview_frame_revision)
				return;
			final_press_checked = true;
			if (!release_delivered) {
				release_delivered = true;
				Mouse(L"!LeftUp:", end);
			}
			auto const final_upload = video->DebugSurfaceSnapshot();
			auto const final_interaction = video->DebugVisualInteractionSnapshot();
			retired_final_id = final_interaction.interaction_id;
			Require(video->DebugVisualInteractionPending() && final_upload.drawn_revision != final_upload.upload_revision && !final_interaction.controller_interacting && !final_interaction.captured && retired_final_id != 0 && !window->GetNativeWindow()->IsCapturing(), "The deterministic transform Final callback did not expose an undrawn, retired-controller pending transaction");
			auto const final_text = Texts(document);
			Mouse(L"!LeftDown:", end);
			auto const after_press = video->DebugSurfaceSnapshot();
			auto const pressed_interaction = video->DebugVisualInteractionSnapshot();
			bool const sdk_captured = window->GetNativeWindow()->IsCapturing();
			bool const final_pending = video->DebugVisualInteractionPending();
			bool const text_equal = Texts(document) == final_text;
			auto const press_revision = document.Revision();
			bool const final_draw_invalidated = final_upload.drawn_revision != final_upload.upload_revision && final_upload.drawn_frame_number == -1 && !final_upload.drawn_visual_tool_snapshot;
			bool const after_draw_invalidated = after_press.drawn_revision != after_press.upload_revision && after_press.drawn_frame_number == -1 && !after_press.drawn_visual_tool_snapshot;
			std::ofstream down_evidence(artifact("-final-admission-down.json"));
			auto write_version = [&](auto const& version) {
				if (version)
					down_evidence << "{\"provider\":" << version->provider << ",\"content\":" << version->content << ",\"request\":" << version->request << '}';
				else
					down_evidence << "null";
			};
			down_evidence << "{\"expected_interaction_id\":" << retired_final_id << ",\"actual_interaction_id\":" << pressed_interaction.interaction_id
						  << ",\"controller_interacting\":" << (pressed_interaction.controller_interacting ? "true" : "false") << ",\"visual_captured\":" << (pressed_interaction.captured ? "true" : "false")
						  << ",\"sdk_captured\":" << (sdk_captured ? "true" : "false") << ",\"final_pending\":" << (final_pending ? "true" : "false") << ",\"text_equal\":" << (text_equal ? "true" : "false")
						  << ",\"expected_document_revision\":" << revision + 1 << ",\"actual_document_revision\":" << press_revision << ",\"final_upload_revision\":" << final_upload.upload_revision << ",\"after_upload_revision\":" << after_press.upload_revision
						  << ",\"final_drawn_revision\":" << final_upload.drawn_revision << ",\"after_drawn_revision\":" << after_press.drawn_revision << ",\"final_uploaded_frame\":" << final_upload.frame_number << ",\"after_uploaded_frame\":" << after_press.frame_number
						  << ",\"final_drawn_frame\":" << final_upload.drawn_frame_number << ",\"after_drawn_frame\":" << after_press.drawn_frame_number
						  << ",\"final_drawn_snapshot\":" << reinterpret_cast<std::uintptr_t>(final_upload.drawn_visual_tool_snapshot.get()) << ",\"after_drawn_snapshot\":" << reinterpret_cast<std::uintptr_t>(after_press.drawn_visual_tool_snapshot.get())
						  << ",\"final_draw_invalidated\":" << (final_draw_invalidated ? "true" : "false") << ",\"after_draw_invalidated\":" << (after_draw_invalidated ? "true" : "false") << ",\"final_uploaded_version\":";
			write_version(final_upload.uploaded_frame_version);
			down_evidence << ",\"after_uploaded_version\":";
			write_version(after_press.uploaded_frame_version);
			down_evidence << ",\"final_drawn_version\":";
			write_version(final_upload.drawn_frame_version);
			down_evidence << ",\"after_drawn_version\":";
			write_version(after_press.drawn_frame_version);
			down_evidence << "}\n";
			down_evidence.flush();
			down_evidence.close();
			Require(static_cast<bool>(down_evidence), "Could not retain all pending-Final Down operands before checking admission");
			Require(sdk_captured, "Ordinary native Down did not acquire the SDK-owned mouse capture");
			Require(!pressed_interaction.controller_interacting, "A press during undrawn Final restarted the visual controller");
			Require(!pressed_interaction.captured, "A press during undrawn Final acquired visual-tool capture");
			Require(pressed_interaction.interaction_id == retired_final_id, "A press during undrawn Final replaced its presentation interaction identity");
			Require(final_pending, "A press during undrawn Final retired the still-pending presentation");
			Require(text_equal && press_revision == revision + 1, "A press during undrawn Final changed committed document text or revision");
			Require(after_press.upload_revision == final_upload.upload_revision && after_press.uploaded_frame_version == final_upload.uploaded_frame_version, "A press during undrawn Final replaced its upload or frame version");
			Require(final_draw_invalidated && after_draw_invalidated, "The pending-Final surface must expose invalidated draw geometry before and after the rejected press");
			Mouse(L"!LeftUp:", end);
			auto const released_interaction = video->DebugVisualInteractionSnapshot();
			Require(!window->GetNativeWindow()->IsCapturing() && !released_interaction.controller_interacting && !released_interaction.captured && released_interaction.interaction_id == retired_final_id && video->DebugVisualInteractionPending() && document.Revision() == revision + 1, "SDK pointer release changed the pending Final owner or retained native capture");
			std::ofstream admission(artifact("-final-admission.json"));
			admission << "{\"interaction_id_before\":" << retired_final_id << ",\"interaction_id_after_down\":" << pressed_interaction.interaction_id << ",\"interaction_id_after_up\":" << released_interaction.interaction_id
					  << ",\"controller_interacting_after_down\":" << (pressed_interaction.controller_interacting ? "true" : "false") << ",\"visual_captured_after_down\":" << (pressed_interaction.captured ? "true" : "false")
					  << ",\"sdk_captured_after_down\":" << (sdk_captured ? "true" : "false") << ",\"upload_revision\":" << after_press.upload_revision << ",\"drawn_revision\":" << after_press.drawn_revision << ",\"document_revision\":" << document.Revision() << "}\n";
			admission.close();
			Require(static_cast<bool>(admission), "Could not retain owner-specific Final admission evidence");
		});
		if (rotation) {
			window->GetNativeWindow()->ReleaseCapture();
			Tick();
			Require(!window->GetNativeWindow()->IsCapturing() && document.Revision() == revision + 1, "Rotation capture loss did not finish exactly one valid transaction before late release");
		}
		if (!release_delivered) {
			release_delivered = true;
			Mouse(L"!LeftUp:", end);
		}
		Settled(accepted);
		Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); }, "Transform Final was not acknowledged after its immediate next press was rejected");
		Require(final_press_checked, "The transform never observed the deterministic pending-Final admission boundary");
		video->SetStateChangedCallback({});
		clear_final_observer.release();
		auto const retired_interaction = video->DebugVisualInteractionSnapshot();
		Require(!retired_interaction.controller_interacting && !retired_interaction.captured && retired_interaction.interaction_id == 0, "The drawn Final did not fully retire its visual owner");
		Mouse(L"!LeftDown:", end);
		auto const next_interaction = video->DebugVisualInteractionSnapshot();
		Require(window->GetNativeWindow()->IsCapturing() && next_interaction.controller_interacting && next_interaction.captured && next_interaction.interaction_id != 0 && next_interaction.interaction_id != retired_final_id, "A transform press did not acquire a new visual owner after the matching Final was actually drawn");
		Mouse(L"!LeftUp:", end);
		Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); }, "The post-Final empty transform did not retire");
		auto const result = Texts(document);
		Require(document.Revision() == revision + 1 && document.CanUndo() && !document.CanRedo() && !window->GetNativeWindow()->IsCapturing(),
				"A transform release did not commit exactly one transaction and retire capture");
		auto scalar = [&](std::string const& text, char const *name) {
			std::regex expression(std::string("\\\\") + name + R"((-?[0-9]+(?:\.[0-9]+)?))");
			std::smatch match;
			Require(std::regex_search(text, match, expression), std::string("Transform output lacks ") + name);
			Require(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1, "Transform output duplicated a scalar override");
			return std::stod(match[1]);
		};
		std::regex const owned(xy ? R"(\\fr[xy]-?[0-9]+(?:\.[0-9]+)?)" : rotation ? R"(\\frz-?[0-9]+(?:\.[0-9]+)?)"
																				  : R"(\\fsc[xy]-?[0-9]+(?:\.[0-9]+)?)");
		for (int row = 0; row < 2; ++row) {
			Require(std::regex_replace(result[row], owned, "") == std::regex_replace(before[row], owned, ""), "Transform changed non-owned ASS overrides or multilingual body bytes");
			if (xy) {
				auto serialized_angle = [](double value) {
					std::ostringstream output;
					output.imbue(std::locale::classic());
					output << std::setprecision(4) << std::fmod(value + 360, 360);
					return std::stod(output.str());
				};
				Near({scalar(result[row], "frx"), scalar(result[row], "fry")},
					 {serialized_angle(15 - (finish.y - start.y) * 2), serialized_angle(25 + (finish.x - start.x) * 2)}, 0,
					 "Native XY rotation uses logical display displacement and four-significant-digit ASS serialization");
			}
			else if (rotation) {
				double const ox = (baseline.viewport.x + 90.0 * baseline.viewport.width / 320.0) * baseline.logical_width / baseline.width;
				double const oy = (baseline.height - baseline.viewport.y - baseline.viewport.height + 70.0 * baseline.viewport.height / 180.0) * baseline.logical_height / baseline.height;
				double angle = 30 + (std::atan2(oy - start.y, ox - start.x) - std::atan2(oy - finish.y, ox - finish.x)) * 180 / std::acos(-1.0);
				angle = std::fmod(angle + 360, 360);
				std::ostringstream serialized;
				serialized.imbue(std::locale::classic());
				serialized << std::setprecision(4) << angle;
				Near({scalar(result[row], "frz")}, {std::stod(serialized.str())}, 0, "Native rotation uses the continuous logical origin and four-significant-digit ASS serialization");
			}
			else {
				Near({scalar(result[row], "fscx"), scalar(result[row], "fscy")},
					 {static_cast<double>(static_cast<int>(std::max(0.0, 120 + (finish.x - start.x) * 1.25))), static_cast<double>(static_cast<int>(std::max(0.0, 80 - (finish.y - start.y) * 1.25)))},
					 0, "Native scale uses inherited active percentages and logical pointer displacement");
			}
		}
		Require(result[2] == before[2], "A transform changed an unselected future row");
		int row = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			auto expected = baseline_events[row].substr(0, baseline_events[row].size() - before[row].size()) + result[row];
			Require(line.GetEntryData() == expected, "Transform altered timing/style/actor/layer/margins or complete ASS metadata");
			++row;
		}
		Require(document.SelectedRows() == selection && document.ActiveRow() == active && document.ActiveLine()->Id == active_id, "Transform changed selected or active subtitle identity");
		auto const path = artifact("-output.ass");
		require_info_sections(document);
		document.SaveAs(path);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == before && !document.CanUndo(), "One transform Undo did not exactly restore all selected ASS text");
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == result && !document.CanRedo() && !document.IsModified(), "One transform Redo did not restore the exact saved transaction");
		Settled(accepted);
		SubtitleDocument reopened;
		reopened.Load(path);
		require_info_sections(reopened);
		Require(Texts(reopened) == result && !reopened.CanUndo() && !reopened.IsModified(), "Saved transform did not reopen with exact complete text and pristine history");
		row = 0;
		for (auto const& line : reopened.ReadOnlyFile()->Events) {
			Require(line.GetEntryData() == baseline_events[row].substr(0, baseline_events[row].size() - before[row].size()) + result[row], "Reopened transform changed complete ASS event metadata");
			++row;
		}
		std::vector<std::string> reopened_styles;
		for (auto const& style : reopened.ReadOnlyFile()->Styles)
			reopened_styles.push_back(style.GetEntryData());
		Require(reopened_styles == baseline_styles, "Transform save/reopen altered complete styles");
		CaptureWindow(*window, artifact("-history.bmp"));
		auto begin_preview = [&] {
			Mouse(L"!MouseMove:", begin);
			Tick();
			auto const accepted_before = video->DebugAcceptedFrameCount();
			Mouse(L"!LeftDown:", begin);
			Mouse(L"!MouseMove:", end);
			Settled(accepted_before);
			Require(window->GetNativeWindow()->IsCapturing() && video->DebugVisualInteractionPending(), "Transform invalidation setup did not retain a real presented preview");
		};
		std::ofstream boundaries(artifact("-boundaries.tsv"));
		boundaries << "boundary\tdocument_before\tdocument_after\tsource_generation\tframe\tzoom\tupload\tdrawn\tnative_capture\tcontroller_interacting\tvisual_capture\tinteraction_id\n";
		for (int boundary = 0; boundary < 3; ++boundary) {
			begin_preview();
			auto const boundary_revision = document.Revision();
			auto const boundary_generation = video->Snapshot().source_generation;
			auto const previous_zoom = video->DebugSurfaceSnapshot().content_transform.zoom;
			if (boundary == 0)
				video->Seek(1);
			else if (boundary == 1)
				video->SetSubtitles(document.ReadOnlyFile());
			else {
				OPT_SET("Video/Scroll Action")->SetInt(ZOOM_VIDEO);
				input->Run(L"!MouseWheelUp:1");
			}
			Until([&] { return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() && video->Snapshot().displayed_frame == (boundary == 0 ? 1 : 0) && (boundary != 2 || video->DebugSurfaceSnapshot().content_transform.zoom > previous_zoom); }, "Transform frame/rebind/viewport boundary did not finish and draw its intended new state");
			auto const boundary_result = Texts(document);
			auto const surface = video->DebugSurfaceSnapshot();
			auto const interaction = video->DebugVisualInteractionSnapshot();
			bool const native_capture = window->GetNativeWindow()->IsCapturing();
			boundaries << boundary << '\t' << boundary_revision << '\t' << document.Revision() << '\t' << video->Snapshot().source_generation << '\t' << video->Snapshot().displayed_frame << '\t'
					   << surface.content_transform.zoom << '\t' << surface.upload_revision << '\t' << surface.drawn_revision << '\t' << native_capture << '\t' << interaction.controller_interacting << '\t' << interaction.captured << '\t' << interaction.interaction_id << '\n'
					   << std::flush;
			Require(document.Revision() == boundary_revision + 1 && boundary_result != result && !native_capture && !interaction.controller_interacting && !interaction.captured && interaction.interaction_id == 0,
					"Transform frame/rebind/viewport boundary did not finish exactly one valid transaction and retire its owner");
			Require(video->Snapshot().source_generation == boundary_generation && surface.drawn_revision == surface.upload_revision && surface.drawn_frame_version == surface.uploaded_frame_version && surface.drawn_frame_number == video->Snapshot().displayed_frame && surface.drawn_visual_tool_snapshot,
					"Transform frame/rebind/viewport boundary lost its exact actual drawn source/frame/snapshot identity");
			Mouse(L"!LeftUp:", end);
			Tick();
			Require(Texts(document) == boundary_result && document.Revision() == boundary_revision + 1 && !window->GetNativeWindow()->IsCapturing(), "Late transform input added another frame/rebind/viewport boundary commit");
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == result, "Frame/rebind/viewport transform boundary did not undo exactly to its prior complete ASS");
			Settled(accepted);
			if (boundary == 0) {
				video->Seek(0);
				Until([&] { return video->Snapshot().displayed_frame == 0 && video->IsCurrentFrameDrawn(); }, "Could not restore the transform frame after its boundary check");
			}
			if (boundary == 2) {
				video->ExecuteContextCommand("video/pan_reset");
				Until([&] { auto const transform = video->DebugSurfaceSnapshot().content_transform; return video->IsCurrentFrameDrawn() && transform.zoom == 1 && transform.pan_x == 0 && transform.pan_y == 0; }, "Could not restore the transform viewport after its boundary check");
			}
		}
		boundaries.close();
		Require(static_cast<bool>(boundaries), "Could not retain transform frame/rebind/viewport boundary evidence");
		begin_preview();
		auto const old_generation = video->Snapshot().source_generation;
		auto const before_source_revision = document.Revision();
		video->Open("visual-tools.y4m", "YUV4MPEG");
		Until([&] { return video->Snapshot().loaded && !video->Snapshot().opening && video->Snapshot().source_generation > old_generation && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); }, "Transform source replacement did not retire and draw its new generation");
		auto const source_result = Texts(document);
		Require(document.Revision() == before_source_revision + 1 && source_result != result && !window->GetNativeWindow()->IsCapturing(), "Source replacement did not finish exactly one valid transform before changing generation");
		Mouse(L"!MouseMove:", end);
		Mouse(L"!LeftUp:", end);
		Tick();
		Require(Texts(document) == source_result && document.Revision() == before_source_revision + 1, "Old transform input overwrote the new source generation or committed twice");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == result, "Source-boundary transform was not exactly one undoable transaction");
		Settled(accepted);
		begin_preview();
		accepted = video->DebugAcceptedFrameCount();
		Require(document.ApplyText(rotation ? "{\\pos(50,40)}external rotation wins" : "{\\pos(50,40)}external scale wins"), "Could not publish a newer document revision during a transform preview");
		auto const external = Texts(document);
		auto const external_revision = document.Revision();
		Mouse(L"!MouseMove:", end);
		Mouse(L"!LeftUp:", end);
		Settled(accepted);
		Require(Texts(document) == external && document.Revision() == external_revision && !window->GetNativeWindow()->IsCapturing(), "A stale transform preview overwrote a newer document revision");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == result, "A stale transform added history after the external edit");
		Settled(accepted);
		begin_preview();
		accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-fixture.ass");
		auto const replacement_id = document.ActiveLine()->Id;
		Mouse(L"!MouseMove:", end);
		Mouse(L"!LeftUp:", end);
		Settled(accepted);
		Require(replacement_id != active_id && document.ActiveLine()->Id == replacement_id && Texts(document) == original && !document.CanUndo() && !window->GetNativeWindow()->IsCapturing(), "A stale transform resurrected old line identities or history after document replacement");
		video->ExecuteContextCommand("video/pan_reset");
		Tick();
		Pass(xy ? "VisualToolsNativeRotateXYUsesProjectedPreviewAndExactHistory" : rotation ? "VisualToolsNativeRotateZPreservesPreviewIdentityAndExactHistory"
																							: "VisualToolsNativeScaleUsesInheritedPercentagesAndExactHistory");
		Reset();
	}
	void TransformOriginsModifiersAndFoldedSources() {
		struct Case {
			char const *name;
			VideoVisualTool mode;
			bool origin = false;
			bool shift = false;
			bool control = false;
			bool alt = false;
		};
		std::array const cases{
			Case{.name = "xy-origin-shift", .mode = VideoVisualTool::RotateXY, .origin = true, .shift = true},
			Case{.name = "z-origin", .mode = VideoVisualTool::RotateZ, .origin = true},
			Case{.name = "xy-shift-control", .mode = VideoVisualTool::RotateXY, .shift = true, .control = true},
			Case{.name = "z-control", .mode = VideoVisualTool::RotateZ, .control = true},
			Case{.name = "scale-shift", .mode = VideoVisualTool::Scale, .shift = true},
			Case{.name = "scale-control", .mode = VideoVisualTool::Scale, .control = true},
			Case{.name = "scale-alt", .mode = VideoVisualTool::Scale, .alt = true},
			Case{.name = "scale-shift-control-alt", .mode = VideoVisualTool::Scale, .shift = true, .control = true, .alt = true},
		};
		WriteScenarioFixture("visual-tools-folded-transforms.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,甲,0,0,0,,{\\pos(110,90)\\org(90,70)\\frx15\\fry25\\frz30\\fax0.2\\fay-0.1\\fscx135\\fscy75\\bord2}原点 café\\Nالعربية\n"
							 "Dialogue: 1,0:00:00.00,0:00:02.00,Transform,乙,0,0,0,,{\\pos(200,110)\\clip(10,15,290,165)\\i1}hidden selected 日本語\n"
							 "Dialogue: 2,0:00:03.00,0:00:04.00,Anchored,丙,0,0,0,,{\\move(40,130,70,145,0,1000)\\frx-10\\fry12\\frz7}hidden selected future\n"
							 "Dialogue: 0,0:00:03.00,0:00:04.00,Default,Sentinel,0,0,0,,{\\pos(160,150)\\fscx65}unselected future sentinel\n");
		std::ofstream evidence("visual-tools-folded-transforms.tsv");
		evidence << "case\trow\tsource_id\tdisplay_row\tselected\tbefore_revision\tafter_revision\tshift\tcontrol\talt\ttext\n";
		for (auto const& test : cases) {
			video->SetVisualTool(VideoVisualTool::None);
			auto accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-folded-transforms.ass");
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Could not create the actual collapsed transform fold");
			video->Seek(0);
			Settled(accepted);
			auto const before = Texts(document);
			auto const selected = document.SelectedRows();
			auto const revision = document.Revision();
			std::vector<int> source_ids;
			std::vector<std::string> baseline_events;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				source_ids.push_back(line.Id);
				baseline_events.push_back(line.GetEntryData());
			}
			Require(selected == std::vector<int>({0, 1, 2}) && document.ActiveRow() == 0 && document.DisplayRowCount() == 2 &&
						document.SourceToDisplayRow(0) == 0 && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0 &&
						document.FoldGroups().size() == 1 && document.FoldGroups().front().collapsed,
					"The transform fixture did not retain selected hidden source rows in its actual collapsed projection");
			video->SetVisualTool(test.mode);
			Tick();
			auto const begin = PointAt(test.origin ? 90 : 145, 70);
			auto const end = test.mode == VideoVisualTool::RotateZ && !test.origin ? PointAt(90, 125) : Point(begin.x + 27, begin.y - 5);
			std::wstring modifiers;
			if (test.shift) modifiers += L",shift";
			if (test.control) modifiers += L",ctrl";
			if (test.alt) modifiers += L",alt";
			Mouse(L"!MouseMove:", begin, modifiers.c_str());
			Tick();
			auto const baseline = video->DebugSurfaceSnapshot();
			Require(baseline.drawn_visual_tool_snapshot && baseline.drawn_revision == baseline.upload_revision && video->IsCurrentFrameDrawn(),
					"Folded transform did not have an actual completed baseline snapshot");
			auto const hit = baseline.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y)));
			Require(test.origin ? hit && hit->line_id && *hit->line_id == source_ids[0] : !hit,
					"The actual drawn transform geometry disagrees with the intended origin/body input target");
			auto const pixels = video->CaptureFrameRgba().rgba;
			Mouse(L"!LeftDown:", begin, modifiers.c_str());
			auto const start = delivered_pointer;
			Require(video->DebugVisualInteractionSnapshot().controller_interacting && video->DebugVisualInteractionSnapshot().captured &&
						video->DebugVisualInteractionSnapshot().interaction_id != 0,
					"Folded transform did not acquire a real visual interaction owner");
			accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!MouseMove:", end, modifiers.c_str());
			auto const finish = delivered_pointer;
			Require(delivered_shift == test.shift && delivered_control == test.control && delivered_alt == test.alt,
					"The actual delivered transform mouse event did not contain the requested modifier combination");
			Settled(accepted);
			auto const preview = video->DebugSurfaceSnapshot();
			Require(preview.drawn_visual_tool_snapshot && preview.drawn_visual_tool_snapshot != baseline.drawn_visual_tool_snapshot &&
						preview.drawn_revision == preview.upload_revision && preview.drawn_frame_version == preview.uploaded_frame_version &&
						video->CaptureFrameRgba().rgba != pixels && Texts(document) == before && document.Revision() == revision,
					"Folded transform did not present a distinct actual subtitle preview while preserving its committed baseline");
			CaptureWindow(*window, std::string("visual-tools-") + test.name + "-preview.bmp");
			accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!LeftUp:", end, modifiers.c_str());
			Settled(accepted);
			Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); }, "Folded transform did not retire its drawn Final");
			auto const result = Texts(document);
			Require(document.Revision() == revision + 1 && document.SelectedRows() == selected && document.ActiveLine()->Id == source_ids[0] &&
						result[3] == before[3] && !window->GetNativeWindow()->IsCapturing(),
					"Folded transform lost source identity, selection, sentinel or its one-transaction boundary");
			auto scalar = [&](std::string const& text, char const *name) {
				std::regex const expression(std::string("\\\\") + name + R"((-?[0-9]+(?:\.[0-9]+)?))");
				std::smatch match;
				Require(std::regex_search(text, match, expression) && std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1,
						"Folded transform output lacks exactly one expected scalar tag");
				return std::stod(match[1]);
			};
			std::regex const owned(test.origin ? R"(\\org\([^)]*\))" : test.mode == VideoVisualTool::RotateXY ? R"(\\fr[xy]-?[0-9]+(?:\.[0-9]+)?)"
																   : test.mode == VideoVisualTool::RotateZ    ? R"(\\frz-?[0-9]+(?:\.[0-9]+)?)"
																											  : R"(\\fsc[xy]-?[0-9]+(?:\.[0-9]+)?)");
			auto dx = static_cast<double>(finish.x - start.x), dy = static_cast<double>(finish.y - start.y);
			if (test.shift) {
				if (std::abs(dx) > std::abs(dy))
					dy = 0;
				else
					dx = 0;
			}
			int row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				Require(line.Id == source_ids[row] && line.GetEntryData() == baseline_events[row].substr(0, baseline_events[row].size() - before[row].size()) + result[row],
						"Folded transform replaced a stable source ID or changed complete event metadata");
				evidence << test.name << '\t' << row << '\t' << line.Id << '\t' << document.SourceToDisplayRow(row) << '\t' << (row < 3) << '\t'
						 << revision << '\t' << document.Revision() << '\t' << test.shift << '\t' << test.control << '\t' << test.alt << '\t' << line.Text.get() << '\n'
						 << std::flush;
				if (row < 3) {
					Require(result[row] != before[row] && std::regex_replace(result[row], owned, "") == std::regex_replace(before[row], owned, ""),
							"A selected hidden source was not transformed or non-owned ASS tags/body bytes changed");
					if (test.origin) {
						auto delta = ScriptDelta(start, finish);
						if (test.shift) {
							if (std::abs(finish.x - start.x) > std::abs(finish.y - start.y))
								delta[1] = 0;
							else
								delta[0] = 0;
						}
						std::array<std::array<double, 2>, 3> const origins{{{90, 70}, {200, 110}, {40, 130}}};
						auto coordinate = [](double value) { return std::round(value * 1000) / 1000; };
						Near(Tag(result[row], "org"), {coordinate(origins[row][0] + delta[0]), coordinate(origins[row][1] + delta[1])}, 0,
							 "Origin drag translates every selected source's own explicit origin or position fallback with three-decimal serialization");
					}
					else if (test.mode == VideoVisualTool::RotateXY) {
						double rx = 15 - dy * 2, ry = 25 + dx * 2;
						if (test.control) {
							rx = std::floor(rx / 30 + .5) * 30;
							ry = std::floor(ry / 30 + .5) * 30;
						}
						Near({scalar(result[row], "frx"), scalar(result[row], "fry")}, {std::fmod(rx + 360, 360), std::fmod(ry + 360, 360)}, 0,
							 "XY Shift and Ctrl use the dominant logical axis and nearest thirty degrees for every selected source");
					}
					else if (test.mode == VideoVisualTool::RotateZ) {
						double const ox = (baseline.viewport.x + 90.0 * baseline.viewport.width / 320.0) * baseline.logical_width / baseline.width;
						double const oy = (baseline.height - baseline.viewport.y - baseline.viewport.height + 70.0 * baseline.viewport.height / 180.0) * baseline.logical_height / baseline.height;
						double const angle = 30 + (std::atan2(oy - start.y, ox - start.x) - std::atan2(oy - finish.y, ox - finish.x)) * 180 / std::acos(-1.0);
						Near({scalar(result[row], "frz")}, {std::fmod(std::floor(angle / 30 + .5) * 30 + 360, 360)}, 0, "Z Ctrl snaps the continuous logical-origin angle for all selected sources");
					}
					else {
						double sx_delta = dx, sy_delta = -dy;
						if (test.alt) {
							if (std::abs(sx_delta) > std::abs(sy_delta))
								sy_delta = sx_delta * (75.0 / 135);
							else
								sx_delta = sy_delta * (135.0 / 75);
						}
						double sx = std::max(0.0, 135 + sx_delta * 1.25), sy = std::max(0.0, 75 + sy_delta * 1.25);
						if (test.control) {
							sx = std::floor(sx / 25 + .5) * 25;
							sy = std::floor(sy / 25 + .5) * 25;
						}
						Near({scalar(result[row], "fscx"), scalar(result[row], "fscy")}, {static_cast<double>(static_cast<int>(sx)), static_cast<double>(static_cast<int>(sy))}, 0,
							 "Scale modifiers use active percentages, logical displacement, dominant axis, ratio and twenty-five-percent snapping");
					}
				}
				++row;
			}
			auto const path = std::string("visual-tools-") + test.name + "-output.ass";
			document.SaveAs(path);
			SubtitleDocument reopened;
			reopened.Load(path);
			Require(Texts(reopened) == result && reopened.SourceToDisplayRow(1) < 0 && reopened.SourceToDisplayRow(2) < 0, "Saved transform lost exact source text or its collapsed fold on reopen");
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == before && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
					"One transform Undo did not restore exact text while retaining the earlier collapsed fold");
			Settled(accepted);
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Redo() && Texts(document) == result && !document.CanRedo(), "One transform Redo did not restore exact hidden-source edits");
			Settled(accepted);
		}
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not retain source-ID, projection, modifier and committed-text transform evidence");
		Pass("VisualToolsNativeTransformOriginsModifiersAndFoldedSources");
		Reset();
	}
	void DiscreteCommands() {
		using Axis = visual_tool_scale_policy::Axis;
		struct Setting {
			char const *name;
			double value;
			double original;
		};
		std::array settings{
			Setting{.name = "Tool/Visual/Nudge/Rotate Step", .value = 0.25, .original = 0},
			Setting{.name = "Tool/Visual/Nudge/Rotate Step Large", .value = 2.5, .original = 0},
			Setting{.name = "Tool/Visual/Nudge/Scale Step", .value = 0.5, .original = 0},
			Setting{.name = "Tool/Visual/Nudge/Scale Step Large", .value = 12.5, .original = 0},
			Setting{.name = "Tool/Visual/Nudge/Origin Step", .value = 0.25, .original = 0},
			Setting{.name = "Tool/Visual/Nudge/Origin Step Large", .value = 2.5, .original = 0},
		};
		for (auto& setting : settings) {
			setting.original = OPT_GET(setting.name)->GetDouble();
			OPT_SET(setting.name)->SetDouble(setting.value);
		}
		auto restore_settings = agi::make_scope_exit([&] {
			for (auto const& setting : settings)
				OPT_SET(setting.name)->SetDouble(setting.original);
		});
		WriteScenarioFixture("visual-tools-commands.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,甲,0,0,0,,{\\pos(110,90)\\org(90,70)\\frx15\\fry25\\frz30\\fscx150\\fscy75\\fax0.2\\bord2}active café\n"
							 "Dialogue: 1,0:00:00.00,0:00:02.00,Default,乙,0,0,0,,{\\move(40,70,100,90,0,1500)\\org(40,70)\\frx-5\\fry10\\frz7\\fscx80\\fscy120\\iclip(10,15,290,165)}hidden 日本語\n"
							 "Dialogue: 2,0:00:03.00,0:00:04.00,Default,丙,0,0,0,,{\\pos(200,110)\\org(200,110)\\frx7\\fry-3\\frz15\\fscx50\\fscy25\\i1}hidden future\n"
							 "Dialogue: 0,0:00:03.00,0:00:04.00,Default,Sentinel,0,0,0,,{\\pos(160,150)\\fscx65}unselected future sentinel\n");
		std::ofstream evidence("visual-tools-commands.tsv");
		evidence << "case\trow\tsource_id\tdisplay_row\tbefore_revision\tafter_revision\ttext\texpected\n";
		auto load = [&] {
			video->SetVisualTool(VideoVisualTool::None);
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-commands.ass");
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Could not create the discrete-command collapsed fold");
			video->Seek(0);
			Settled(accepted);
			Require(document.SelectedRows() == std::vector<int>({0, 1, 2}) && document.ActiveRow() == 0 &&
						document.DisplayRowCount() == 2 && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
					"Discrete commands lack the intended hidden selected source rows");
		};
		auto set_scalar = [](std::string& text, char const *name, char const *value) {
			std::regex const expression(std::string("\\\\") + name + R"([-+]?[0-9]+(?:\.[0-9]+)?)");
			Require(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1,
					"The independent discrete-command oracle must replace exactly one scalar tag");
			text = std::regex_replace(text, expression, "");
			text.insert(text.find('}'), std::string("\\") + name + value);
		};
		auto ready = [&] {
			Until([&] { return video->CanNudgeVisualTool() && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
				  "The discrete-command tool did not reach a genuinely drawn editable baseline");
		};
		auto verify_history = [&](std::vector<std::string> const& before, std::vector<std::string> const& expected,
								  std::uint64_t revision, std::uint64_t committed, char const *name) {
			Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); },
				  "The discrete-command Final did not reach the actual renderer");
			int row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				evidence << name << '\t' << row << '\t' << line.Id << '\t' << document.SourceToDisplayRow(row) << '\t'
						 << revision << '\t' << document.Revision() << '\t' << line.Text.get() << '\t' << expected.at(row) << '\n'
						 << std::flush;
				++row;
			}
			Require(Texts(document) == expected && document.Revision() == revision + 1 && document.CommittedRevision() == committed + 1 &&
						document.SelectedRows() == std::vector<int>({0, 1, 2}) && document.ActiveRow() == 0,
					"Discrete commands did not produce the exact selected-source result in one history transaction");
			auto const path = std::string("visual-tools-") + name + ".ass";
			document.SaveAs(path);
			auto const saved_revision = document.Revision();
			auto accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == before && document.Revision() == saved_revision + 1,
					"One discrete-command Undo did not restore every selected source and its exact text");
			Settled(accepted);
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Redo() && Texts(document) == expected && !document.CanRedo() && !document.IsModified() &&
						document.Revision() == saved_revision + 2,
					"One discrete-command Redo did not restore the saved transaction");
			Settled(accepted);
			SubtitleDocument reopened;
			reopened.Load(path);
			Require(Texts(reopened) == expected && !reopened.CanUndo() && !reopened.IsModified(),
					"Saved discrete-command text did not reopen with pristine history");
			CaptureWindow(*window, std::string("visual-tools-") + name + ".bmp");
		};
		for (auto mode : {VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale}) {
			load();
			video->SetVisualTool(mode);
			ready();
			auto const before = Texts(document);
			auto expected = before;
			auto const revision = document.Revision();
			auto const committed = document.CommittedRevision();
			bool allowed = false;
			video->SetVisualEditCallbacks([&] { return allowed; }, {});
			auto reset_callback = agi::make_scope_exit([&] { video->SetVisualEditCallbacks({}, {}); });
			Require(!video->CanNudgeVisualTool(), "The owning editor gate did not disable Nudge");
			video->NudgeVisualTool({1, 0}, false);
			Require(Texts(document) == before && document.Revision() == revision && !video->DebugVisualInteractionPending(),
					"A rejected Nudge changed content, history, or presentation");
			allowed = true;
			Require(video->CanNudgeVisualTool(), "The owning editor gate did not re-enable Nudge");
			video->NudgeVisualTool({1, 0}, false);
			Require(video->CanNudgeVisualTool(), "A pending Nudge preview rejected the next repeat");
			video->NudgeVisualTool({1, 0}, false);
			video->NudgeVisualTool({0, -1}, true);
			Require(Texts(document) == before && document.Revision() == revision && document.CommittedRevision() == committed &&
						video->DebugVisualInteractionPending() && !window->GetNativeWindow()->IsCapturing(),
					"The rapid Nudge burst did not retain one uncaptured draft until idle");
			for (std::size_t row = 0; row < 3; ++row) {
				if (mode == VideoVisualTool::RotateZ) {
					set_scalar(expected[row], "frz", "30.5");
					std::array const origins{"\\org(90,67.5)", "\\org(40,67.5)", "\\org(200,107.5)"};
					expected[row] = std::regex_replace(expected[row], std::regex(R"(\\org\([^)]*\))"), "");
					expected[row].insert(expected[row].find('}'), origins[row]);
				}
				else if (mode == VideoVisualTool::RotateXY) {
					set_scalar(expected[row], "frx", "17.5");
					set_scalar(expected[row], "fry", "25.5");
				}
				else {
					set_scalar(expected[row], "fscx", "151");
					set_scalar(expected[row], "fscy", "87.5");
				}
			}
			char const *name = mode == VideoVisualTool::RotateZ ? "nudge-z" : mode == VideoVisualTool::RotateXY ? "nudge-xy"
																												: "nudge-scale";
			verify_history(before, expected, revision, committed, name);
		}
		Pass("VisualToolsNativeRepeatedNudgeUsesSettingsHiddenSourcesAndOneIdleCommit");
		load();
		video->SetVisualTool(VideoVisualTool::Scale);
		ready();
		auto const before = Texts(document);
		auto expected = before;
		auto const revision = document.Revision();
		auto const committed = document.CommittedRevision();
		for (std::size_t row = 0; row < 3; ++row) {
			set_scalar(expected[row], "fscx", "100");
			set_scalar(expected[row], "fscy", row == 1 ? "150" : "50");
		}
		Require(video->CanNormalizeVisualScale(Axis::X), "A valid folded selection could not normalize X scale");
		video->NormalizeVisualScale(Axis::X);
		verify_history(before, expected, revision, committed, "normalize-scale-x");
		ready();
		auto const normalized_revision = document.Revision();
		auto const normalized_committed = document.CommittedRevision();
		video->NormalizeVisualScale(Axis::X);
		Tick();
		Require(Texts(document) == expected && document.Revision() == normalized_revision &&
					document.CommittedRevision() == normalized_committed && !video->DebugVisualInteractionPending() && !document.IsModified(),
				"Repeated Normalize created history, presentation, or text changes for an exact no-op");
		Pass("VisualToolsNativeNormalizeUsesEachHiddenSourceRatioAndExactHistory");
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		Require(!video->CanNudgeVisualTool() && !video->CanNormalizeVisualScale(Axis::X),
				"An unsupported visual mode enabled a discrete transform command");
		video->NudgeVisualTool({1, 0}, false);
		video->NormalizeVisualScale(Axis::X);
		Require(Texts(document) == expected && document.Revision() == normalized_revision && !video->DebugVisualInteractionPending(),
				"An unsupported visual mode accepted a discrete transform command");
		load();
		video->SetVisualTool(VideoVisualTool::Scale);
		ready();
		auto const scale_before = Texts(document);
		auto scale_nudged = scale_before;
		auto scale_normalized = scale_before;
		for (std::size_t row = 0; row < 3; ++row) {
			set_scalar(scale_nudged[row], "fscx", "150.5");
			set_scalar(scale_nudged[row], "fscy", "75");
			set_scalar(scale_normalized[row], "fscx", "200.667");
			set_scalar(scale_normalized[row], "fscy", "100");
		}
		auto const boundary_revision = document.Revision();
		auto const boundary_committed = document.CommittedRevision();
		video->NudgeVisualTool({1, 0}, false);
		Require(video->DebugVisualInteractionPending() && document.Revision() == boundary_revision,
				"Normalize boundary fixture did not begin with an uncommitted Nudge");
		Require(video->CanNormalizeVisualScale(Axis::Y), "Pending Nudge disabled its explicit Normalize boundary");
		video->NormalizeVisualScale(Axis::Y);
		Require(document.Revision() == boundary_revision + 1 && Texts(document) == scale_nudged &&
					video->DebugVisualInteractionPending() && !video->CanNudgeVisualTool(),
				"Immediate Normalize failed to commit the Nudge and await its actual Final before beginning another edit");
		Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); },
			  "Nudge then Normalize did not complete both actual presentation boundaries");
		Require(Texts(document) == scale_normalized && document.Revision() == boundary_revision + 2 &&
					document.CommittedRevision() == boundary_committed + 2,
				"Nudge and Normalize did not produce two independent exact transactions");
		auto accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == scale_nudged, "First chained Undo failed to restore the Nudge result");
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == scale_before, "Second chained Undo failed to restore the pre-Nudge baseline");
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == scale_nudged && document.Redo() && Texts(document) == scale_normalized &&
					!document.CanRedo(),
				"Chained Redo did not restore the Nudge and Normalize in their original order");
		Settled(accepted);
		load();
		video->SetVisualTool(VideoVisualTool::RotateZ);
		ready();
		auto const press_before = Texts(document);
		auto press_expected = press_before;
		for (std::size_t row = 0; row < 3; ++row)
			set_scalar(press_expected[row], "frz", "30.25");
		auto const press_revision = document.Revision();
		auto const press_point = PointAt(145, 80);
		Mouse(L"!MouseMove:", press_point);
		Tick();
		video->NudgeVisualTool({1, 0}, false);
		auto const burst_identity = video->DebugVisualInteractionSnapshot().interaction_id;
		Mouse(L"!LeftDown:", press_point);
		auto const pressed = video->DebugVisualInteractionSnapshot();
		Require(Texts(document) == press_expected && document.Revision() == press_revision + 1 &&
					video->DebugVisualInteractionPending() && !pressed.controller_interacting && !pressed.captured &&
					pressed.interaction_id == burst_identity,
				"A press after Nudge failed to close the burst or started a new interaction before its Final was drawn");
		Mouse(L"!LeftUp:", press_point);
		Until([&] { return !video->DebugVisualInteractionPending() && video->IsCurrentFrameDrawn(); },
			  "A rejected post-Nudge press did not retire its committed Final");
		Require(Texts(document) == press_expected && document.Revision() == press_revision + 1 &&
					!window->GetNativeWindow()->IsCapturing(),
				"Late post-Nudge release committed another edit or retained native capture");
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not retain discrete-command source and history evidence");
		Pass("VisualToolsNativeDiscreteCommandsRejectOwnerGateAndUnsupportedModes");
		Pass("VisualToolsNativeNudgeNormalizeAndPressRespectFinalHistoryBoundaries");
		Reset();
	}
	void VectorClipWorkflow() {
		using Mode = visual_vector_clip::Mode;
		auto *native = window->GetNativeWindow();
		auto *display = video->GetDisplayComposition();
		auto const original_client = native->GetClientSize();
		auto *host_bounds = video_host->GetBoundsComposition();
		auto const original_alignment = host_bounds->GetAlignmentToParent();
		auto restore = agi::make_scope_exit([&] {
			video->SetStateChangedCallback({});
			video->SetVisualTool(VideoVisualTool::None);
			host_bounds->SetAlignmentToParent(original_alignment);
			native->SetClientSize(original_client);
		});
		bool exact_gesture_viewport = false;
		double gesture_zoom = 2;
		std::string const polygon = "m 40 40 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 ";
		std::string const curved = "m 40 40 l 240 40 b 260 40 280 80 240 120 l 40 120 m 360 80 l 520 80 520 240 360 240 ";
		std::ofstream evidence("visual-tools-vector.tsv");
		evidence << "case\trow\trevision\tcommitted\tmode\ttext\n";
		auto done = [&] {
			Until([&] { return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
				  "Vector Clip did not finish its actual Final presentation");
		};
		auto ready = [&](bool has_snapshot = true) {
			Until([&] {
				auto const surface = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() &&
					   surface.drawn_revision == surface.upload_revision && static_cast<bool>(surface.drawn_visual_tool_snapshot) == has_snapshot;
			},
				  "Vector Clip did not publish its matching actually drawn snapshot");
		};
		auto read = [&] {
			auto const surface = video->DebugSurfaceSnapshot();
			Require(video->IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot &&
						surface.drawn_frame_number == video->Snapshot().displayed_frame,
					"Vector Clip witness was not taken from the actual completed frame");
			VectorClipDrawWitness result;
			surface.drawn_visual_tool_snapshot->Draw(result);
			return result;
		};
		auto load = [&](std::string const& path, bool inverse = true, bool active_selected = false, bool editable_path = true) {
			video->SetVisualTool(VideoVisualTool::None);
			WriteScenarioFixture("visual-tools-vector.ass",
								 R"(Dialogue: 0,0:00:00.00,0:00:02.00,Default,Anchor,1,2,3,active,{\pos(25,150)\bord2\)" +
									 std::string(inverse ? "iclip" : "clip") + "(2," + path + ")}anchor Ω\n"
																							  "Dialogue: 1,0:00:00.00,0:00:02.00,Default,Hidden,4,5,6,hidden,{\\pos(60,150)\\clip(m 2 3 l 14 3 14 15)\\i1}hidden café\n"
																							  "Comment: 2,0:00:03.00,0:00:04.00,Default,Off frame,7,8,9,comment,{\\move(70,100,90,110,100,900)\\iclip(10,15,290,165)\\bord3}comment\n"
																							  "Dialogue: 3,0:00:00.00,0:00:02.00,Default,Sentinel,10,11,12,sentinel,{\\pos(220,150)\\clip(1,2,30,40)}unchanged\n");
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-vector.ass");
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Vector Clip fixture could not fold the selected source rows");
			document.ApplyAutomationSelection(active_selected ? std::vector<int>{0, 1, 2} : std::vector<int>{1, 2}, 0);
			video->Seek(0);
			Settled(accepted);
			video->ExecuteContextCommand("video/pan_reset");
			Require(video->SetZoom(gesture_zoom), "Vector Clip rejected the explicit native viewport");
			video->SetVisualTool(VideoVisualTool::VectorClip);
			ready(editable_path);
			if (exact_gesture_viewport) {
				auto const surface = video->DebugSurfaceSnapshot();
				float const sx = static_cast<float>(surface.logical_width) / surface.width;
				float const sy = static_cast<float>(surface.logical_height) / surface.height;
				Vector2D const origin(surface.viewport.x * sx, (surface.height - surface.viewport.y - surface.viewport.height) * sy);
				Vector2D const extent(surface.viewport.width * sx, surface.viewport.height * sy);
				auto const bounds = display->GetGlobalBounds();
				Point const absolute_origin(bounds.x1 + static_cast<vl::vint>(origin.X()), bounds.y1 + static_cast<vl::vint>(origin.Y()));
				evidence << "gesture_viewport\t" << surface.logical_width << '\t' << surface.logical_height << '\t' << surface.width << '\t' << surface.height
						 << '\t' << origin.X() << ',' << origin.Y() << '\t' << extent.X() << ',' << extent.Y()
						 << '\t' << absolute_origin.x << ',' << absolute_origin.y << '\n'
						 << std::flush;
				Require(extent == Vector2D(640, 360) && origin.X() == std::floor(origin.X()) && origin.Y() == std::floor(origin.Y()) &&
							absolute_origin.x % 4 == 0 && absolute_origin.y % 4 == 0,
						"Vector literal ASS fixture requires a two-unit logical scale and a native-representable absolute viewport origin");
			}
			Require(document.ActiveRow() == 0 && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0 &&
						!video->GetDisplayComposition()->GetAssociatedCursor(),
					"Vector Clip lost hidden sources, its independent active anchor, or the ordinary cursor");
		};
		auto set_mode = [&](Mode mode) {
			// Revealing the rail can change the viewport after the first Vector Clip draw.
			if (!video->CanSetVisualVectorClipMode(mode)) {
				TraceState("vector-submode-awaiting-current-viewport", delivered_pointer);
				Until([&] {
					return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() && video->CanSetVisualVectorClipMode(mode);
				}, "An idle Vector Clip submode did not become available on the current drawn viewport");
			}
			video->SetVisualVectorClipMode(mode);
			ready();
			Require(video->GetVisualVectorClipMode() == mode, "Vector Clip published the wrong requested submode");
		};
		auto local = [&](double x, double y) {
			auto const surface = video->DebugSurfaceSnapshot();
			return Vector2D(static_cast<float>((surface.viewport.x + x * surface.viewport.width / 320.0) * surface.logical_width / surface.width),
							static_cast<float>((surface.height - surface.viewport.y - surface.viewport.height + y * surface.viewport.height / 180.0) * surface.logical_height / surface.height));
		};
		auto hover = [&](double x, double y, bool handle) {
			Mouse(L"!MouseMove:", PointAt(x, y));
			Until([&] {
				auto const surface = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision &&
					   (!handle || (surface.drawn_visual_tool_snapshot &&
									surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y)))));
			},
				  "Vector Clip hover did not reach the actual admitted handle or background snapshot");
		};
		auto click = [&](double x, double y, bool handle = false, wchar_t const *modifiers = L"") {
			hover(x, y, handle);
			Mouse(L"!LeftDown:", PointAt(x, y), modifiers);
			Mouse(L"!LeftUp:", PointAt(x, y), modifiers);
			done();
		};
		auto drag = [&](double x1, double y1, double x2, double y2, bool handle, wchar_t const *modifiers = L"") {
			hover(x1, y1, handle);
			Mouse(L"!LeftDown:", PointAt(x1, y1), modifiers);
			Require(video->DebugVisualInteractionSnapshot().controller_interacting && window->GetNativeWindow()->IsCapturing(),
					"Vector Clip native press did not acquire its controller and actual host capture");
			Mouse(L"!MouseMove:", PointAt(x2, y2), modifiers);
			Mouse(L"!LeftUp:", PointAt(x2, y2), modifiers);
			done();
			Require(!window->GetNativeWindow()->IsCapturing(), "Vector Clip release retained native capture");
		};
		auto changed = [&](std::vector<std::string> source, std::string const& path, std::vector<int> const& selection) {
			Require(!path.empty() && path.back() == ' ', "The independent Vector path oracle must retain its codec separator");
			auto const parameter = path.substr(0, path.size() - 1);
			for (int row : selection) {
				std::regex const expression(R"(\\i?clip\([^)]*\))");
				auto& text = source.at(row);
				Require(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1,
						"Vector Clip independent ASS oracle requires exactly one original clip");
				bool const inverse = text.find("\\iclip(") != std::string::npos;
				text = std::regex_replace(text, expression, "");
				text.insert(text.find('}'), std::string(inverse ? "\\iclip(2," : "\\clip(2,") + parameter + ")");
			}
			return source;
		};
		auto record = [&](char const *name) {
			int row = 0;
			for (auto const& text : Texts(document))
				evidence << name << '\t' << row++ << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t'
						 << static_cast<int>(video->GetVisualVectorClipMode()) << '\t' << text << '\n';
			evidence.flush();
			Require(static_cast<bool>(evidence), "Cannot retain exact Vector Clip document and history evidence");
		};
		auto history = [&](std::vector<std::string> const& source, std::vector<std::string> const& expected, std::uint64_t revision, char const *name,
						   std::vector<int> const& selection = std::vector<int>{1, 2}) {
			record(name);
			std::ofstream operands(std::string(name) + "-history.tsv");
			operands << "revision\t" << document.Revision() << "\texpected\t" << revision + 1
					 << "\nactive\t" << document.ActiveRow() << "\ncontrol_capture\t" << window->GetNativeWindow()->IsCapturing() << "\nselected";
			for (int row : document.SelectedRows()) operands << '\t' << row;
			operands << "\nexpected_selected";
			for (int row : selection) operands << '\t' << row;
			auto const actual = Texts(document);
			for (std::size_t row = 0; row < expected.size(); ++row)
				operands << "\nexpected\t" << row << '\t' << expected[row];
			for (std::size_t row = 0; row < actual.size(); ++row)
				operands << "\nactual\t" << row << '\t' << actual[row];
			operands << '\n'
					 << std::flush;
			Require(static_cast<bool>(operands), "Cannot retain exact Vector Clip history operands");
			Require(Texts(document) == expected && document.Revision() == revision + 1 && document.SelectedRows() == selection &&
						document.ActiveRow() == 0 && !window->GetNativeWindow()->IsCapturing(),
					"Vector Clip changed unrelated bytes, source selection, inverse choice, or its one-transaction boundary");
			auto accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == source, "Vector Clip Undo did not restore all original row bytes");
			Settled(accepted);
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Redo() && Texts(document) == expected, "Vector Clip Redo did not restore its complete exact edit");
			Settled(accepted);
			document.SaveAs(std::string(name) + ".ass");
			SubtitleDocument reopened;
			reopened.Load(std::string(name) + ".ass");
			Require(Texts(reopened) == expected, "Vector Clip saved result did not reopen with exact ASS bytes");
		};
		for (bool inverse : {false, true}) {
			load(curved, inverse);
			set_mode(Mode::Drag);
			auto const drawn = read();
			auto const surface = video->DebugSurfaceSnapshot();
			Require(drawn.polygons.size() == 1 && drawn.polygons[0].starts.size() == 2 && drawn.handles.size() == 10 &&
						drawn.polygons[0].inverted == !inverse && drawn.polygons[0].fill == agi::Color(0, 0, 0) &&
						drawn.polygons[0].alpha == static_cast<float>(OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble()),
					"Scaled multi-subpath Vector Clip lost its single shade batch, independent contours, or inverse direction");
			std::array<std::array<double, 2>, 10> const positions{{{20, 20}, {120, 20}, {130, 20}, {140, 40}, {120, 60}, {20, 60}, {180, 40}, {260, 40}, {260, 120}, {180, 120}}};
			for (std::size_t i = 0; i < positions.size(); ++i) {
				Require((drawn.handles[i].position - local(positions[i][0], positions[i][1])).Len() < .001f &&
							drawn.handles[i].square == (i == 2 || i == 3),
						"Scaled Vector Clip controls differ from independent literal coordinates or shapes");
			}
			auto const overlay = video->CaptureRgba();
			CaptureWindow(*window, inverse ? "visual-tools-vector-inverse.bmp" : "visual-tools-vector-normal.bmp");
			video->SetVisualTool(VideoVisualTool::None);
			Tick();
			auto const plain = video->CaptureRgba();
			Require(overlay.size() == plain.size() && overlay.size() == static_cast<std::size_t>(surface.width) * surface.height * 4,
					"Vector Clip pixel evidence lost its actual framebuffer dimensions");
			std::ofstream samples(inverse ? "visual-tools-vector-inverse-pixels.tsv" : "visual-tools-vector-normal-pixels.tsv");
			samples << "script_x\tscript_y\tpixel_x\tpixel_y\tshaded\tplain_r\tplain_g\tplain_b\tplain_a\toverlay_r\toverlay_g\toverlay_b\toverlay_a"
					   "\tlogical_width\tlogical_height\tframe_width\tframe_height\tviewport_x\tviewport_y\tviewport_width\tviewport_height\n";
			auto pixel = [&](double x, double y) {
				auto const p = local(x, y);
				int const px = static_cast<int>(std::lround(p.X() * surface.width / surface.logical_width));
				int const py = static_cast<int>(std::lround(p.Y() * surface.height / surface.logical_height));
				return (static_cast<std::size_t>(py) * surface.width + px) * 4;
			};
			for (auto const position : {std::array<double, 2>{60, 35}, std::array<double, 2>{220, 80}, std::array<double, 2>{160, 145}}) {
				auto const offset = pixel(position[0], position[1]);
				bool const inside = position[0] != 160;
				bool const shaded = inverse ? inside : !inside;
				samples << position[0] << '\t' << position[1] << '\t' << (offset / 4) % surface.width << '\t'
						<< (offset / 4) / surface.width << '\t' << shaded;
				for (int channel = 0; channel < 4; ++channel) samples << '\t' << static_cast<int>(plain[offset + channel]);
				for (int channel = 0; channel < 4; ++channel) samples << '\t' << static_cast<int>(overlay[offset + channel]);
				samples << '\t' << surface.logical_width << '\t' << surface.logical_height << '\t' << surface.width << '\t' << surface.height
						<< '\t' << surface.viewport.x << '\t' << surface.viewport.y << '\t' << surface.viewport.width << '\t' << surface.viewport.height << '\n'
						<< std::flush;
				Require(static_cast<bool>(samples), "Cannot retain independent Vector Clip pixel operands");
				for (int channel = 0; channel < 3; ++channel)
					Require(shaded ? overlay[offset + channel] < plain[offset + channel] : overlay[offset + channel] == plain[offset + channel],
							"Actual Vector Clip native pixels shade the wrong independent contour region");
			}
			for (auto const& handle : drawn.handles) {
				int const px = static_cast<int>(std::lround(handle.position.X() * surface.width / surface.logical_width));
				int const py = static_cast<int>(std::lround(handle.position.Y() * surface.height / surface.logical_height));
				std::size_t coloured = 0;
				for (int y = py - 4; y <= py + 4; ++y)
					for (int x = px - 4; x <= px + 4; ++x) {
						auto const offset = (static_cast<std::size_t>(y) * surface.width + x) * 4;
						if (overlay[offset] != overlay[offset + 1] || overlay[offset + 1] != overlay[offset + 2]) ++coloured;
					}
				Require(coloured > 2, "A Vector Clip control has no independently observed native colour pixels");
			}
		}
		Pass("VisualToolsNativeVectorClipDrawsScaledInverseContoursAndHandlePixels");
		AlignNativeGestureViewport();
		gesture_zoom = OPT_GET("Video/Scale with DPI")->GetBool() ? 2 : 2.5;
		exact_gesture_viewport = true;

		struct EditCase {
			Mode mode;
			double x1, y1, x2, y2;
			bool handle, held;
			char const *path;
			char const *artifact;
		};
		std::array const edits{
			EditCase{.mode = Mode::Drag, .x1 = 20, .y1 = 20, .x2 = 30, .y2 = 30, .handle = true, .held = true, .path = "m 60 60 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 ", .artifact = "visual-tools-vector-drag"},
			EditCase{.mode = Mode::Line, .x1 = 275, .y1 = 135, .x2 = 280, .y2 = 140, .handle = false, .held = true, .path = "m 40 40 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 560 280 ", .artifact = "visual-tools-vector-line"},
			EditCase{.mode = Mode::Move, .x1 = 280, .y1 = 140, .x2 = 280, .y2 = 140, .handle = false, .held = false, .path = "m 40 40 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 m 560 280 ", .artifact = "visual-tools-vector-move"},
			EditCase{.mode = Mode::Bicubic, .x1 = 275, .y1 = 120, .x2 = 280, .y2 = 120, .handle = false, .held = true, .path = "m 40 40 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 b 310 240 510 240 560 240 ", .artifact = "visual-tools-vector-bicubic"},
			EditCase{.mode = Mode::Convert, .x1 = 70, .y1 = 20, .x2 = 70, .y2 = 20, .handle = false, .held = false, .path = "m 40 40 b 90 40 190 40 240 40 l 240 120 40 120 m 360 80 l 520 80 520 240 360 240 ", .artifact = "visual-tools-vector-convert"},
			EditCase{.mode = Mode::Insert, .x1 = 70, .y1 = 20, .x2 = 70, .y2 = 20, .handle = false, .held = false, .path = "m 40 40 l 140 40 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 ", .artifact = "visual-tools-vector-insert"},
			EditCase{.mode = Mode::Remove, .x1 = 120, .y1 = 20, .x2 = 120, .y2 = 20, .handle = true, .held = false, .path = "m 40 40 l 240 120 40 120 m 360 80 l 520 80 520 240 360 240 ", .artifact = "visual-tools-vector-remove"}};
		for (auto const& edit : edits) {
			load(polygon);
			set_mode(edit.mode);
			auto const source = Texts(document);
			auto const revision = document.Revision();
			std::vector<std::string> entries;
			for (auto const& line : document.ReadOnlyFile()->Events) entries.push_back(line.GetEntryData());
			if (edit.held)
				drag(edit.x1, edit.y1, edit.x2, edit.y2, edit.handle);
			else
				click(edit.x1, edit.y1, edit.handle);
			auto const expected = changed(source, edit.path, {1, 2});
			std::ofstream entry_evidence(std::string(edit.artifact) + "-entries.tsv");
			entry_evidence << "row\texpected\tactual\n";
			int row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				auto expected_entry = entries[row];
				expected_entry.replace(expected_entry.size() - source[row].size(), source[row].size(), expected[row]);
				entry_evidence << row << '\t' << expected_entry << '\t' << line.GetEntryData() << '\n'
							   << std::flush;
				Require(static_cast<bool>(entry_evidence), "Cannot retain Vector Clip exact event comparison");
				Require(line.GetEntryData() == expected_entry, "Vector Clip altered timing, comment, style, margins, or other event metadata");
				++row;
			}
			history(source, expected, revision, edit.artifact);
		}
		load(polygon);
		set_mode(Mode::Insert);
		auto source = Texts(document);
		auto revision = document.Revision();
		click(180, 80);
		history(source, changed(source, "m 40 40 l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240 360 160 ", {1, 2}),
				revision, "visual-tools-vector-closing-insert");
		video->SetVisualTool(VideoVisualTool::None);
		WriteScenarioFixture("visual-tools-vector-create.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,1,2,3,,{\\pos(25,150)\\bord2}new path\n"
							 "Comment: 1,0:00:03.00,0:00:04.00,Default,Selected,4,5,6,,{\\iclip(10,15,290,165)\\i1}inverse source\n"
							 "Dialogue: 2,0:00:00.00,0:00:02.00,Default,Sentinel,7,8,9,,{\\clip(5,5,30,30)}untouched\n");
		auto create_accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-vector-create.ass");
		document.ApplyAutomationSelection({0, 1}, 0);
		Settled(create_accepted);
		video->SetVisualTool(VideoVisualTool::VectorClip);
		ready();
		Require(video->GetVisualVectorClipMode() == Mode::Line && read().handles.empty() && read().polygons.empty(),
				"A subtitle without a clip did not start with an empty native Line editor");
		auto const create_source = Texts(document);
		auto const create_revision = document.Revision();
		drag(40, 80, 40, 80, false);
		std::vector<std::string> first_point{
			R"({\pos(25,150)\bord2\clip(m 40 80)}new path)",
			R"({\i1\iclip(m 40 80)}inverse source)", create_source[2]};
		Require(Texts(document) == first_point && document.Revision() == create_revision + 1 && read().handles.size() == 1,
				"The first native Line press did not create its exact point with each source's inverse choice");
		drag(100, 95, 120, 100, false);
		std::vector<std::string> first_segment{
			R"({\pos(25,150)\bord2\clip(m 40 80 l 120 100)}new path)",
			R"({\i1\iclip(m 40 80 l 120 100)}inverse source)", create_source[2]};
		Require(Texts(document) == first_segment && document.Revision() == create_revision + 2 &&
					document.SelectedRows() == std::vector<int>({0, 1}) && read().handles.size() == 2,
				"The next native Line gesture did not extend the newly created path as a separate transaction");
		create_accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == first_point && document.Undo() && Texts(document) == create_source && !document.CanUndo(),
				"Undo did not restore both native path-creation boundaries and the original absent clip");
		Settled(create_accepted);
		create_accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == first_point && document.Redo() && Texts(document) == first_segment,
				"Redo did not recreate both exact native path boundaries");
		Settled(create_accepted);
		document.SaveAs("visual-tools-vector-created.ass");
		SubtitleDocument created;
		created.Load("visual-tools-vector-created.ass");
		Require(Texts(created) == first_segment, "A newly created native Vector path did not reopen exactly");
		record("created_from_absent_clip");
		Pass("VisualToolsNativeVectorClipEditsSevenModesHiddenRowsAndExactHistory");

		for (auto mode : {Mode::Freehand, Mode::FreehandSmooth}) {
			load(polygon, true, true);
			set_mode(mode);
			source = Texts(document);
			revision = document.Revision();
			hover(40, 80, false);
			Mouse(L"!LeftDown:", PointAt(40, 80));
			Require(window->GetNativeWindow()->IsCapturing() && video->DebugVisualInteractionSnapshot().controller_interacting,
					"Vector freehand did not own its actual native capture");
			Mouse(L"!MouseMove:", PointAt(80, 80));
			Mouse(L"!MouseMove:", PointAt(120, 80));
			Require(Texts(document) == source && document.Revision() == revision, "Vector freehand preview mutated committed source bytes");
			Mouse(L"!LeftUp:", PointAt(124, 80));
			done();
			auto const expected = changed(source, mode == Mode::Freehand ? "m 80 160 l 160 160 240 160 248 160 " : "m 80 160 b 120 160 120 160 160 160 200 160 200 160 240 160 244 160 251 160 248 160 ", {0, 1, 2});
			Require(video->GetVisualVectorClipMode() == Mode::Drag, "Vector freehand release did not publish automatic Drag mode");
			auto const drawing = read();
			Require(drawing.handles.size() == (mode == Mode::Freehand ? 4 : 10) &&
						std::count_if(drawing.handles.begin(), drawing.handles.end(), [](auto const& handle) { return handle.square; }) ==
							(mode == Mode::Freehand ? 0 : 6),
					"Vector freehand release did not rebuild the final residual endpoint and smoothed controls");
			history(source, expected, revision, mode == Mode::Freehand ? "visual-tools-vector-freehand" : "visual-tools-vector-freehand-smooth", {0, 1, 2});
		}
		Pass("VisualToolsNativeVectorClipFreehandReleaseSmoothsAndReturnsToDrag");

		load("m 40 40  l 240 40 240 120 40 120 m 360 80 l 520 80 520 240 360 240", true, true);
		set_mode(Mode::Drag);
		source = Texts(document);
		revision = document.Revision();
		bool const selection_can_undo = document.CanUndo(), selection_can_redo = document.CanRedo();
		drag(10, 10, 130, 30, false);
		auto selected_handles = read();
		auto const selected_colour = OPT_GET("Colour/Visual Tools/Highlight Secondary")->GetColor();
		Require(std::count_if(selected_handles.handles.begin(), selected_handles.handles.end(), [&](auto const& handle) {
					return handle.colour == selected_colour;
				}) == 2 &&
					Texts(document) == source && document.Revision() == revision,
				"Vector box selection rewrote ASS bytes or failed to select exactly its two enclosed controls");
		click(120, 20, true, L",ctrl");
		hover(150, 100, false);
		selected_handles = read();
		Require(std::count_if(selected_handles.handles.begin(), selected_handles.handles.end(), [&](auto const& handle) {
					return handle.colour == selected_colour;
				}) == 1 &&
					Texts(document) == source && document.Revision() == revision,
				"Ctrl handle selection did not toggle independently of the document");
		hover(20, 20, true);
		Mouse(L"!LeftDown:", PointAt(20, 20));
		auto accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!MouseMove:", PointAt(38, 32), L",shift");
		Settled(accepted);
		Require(Texts(document) == source && document.Revision() == revision,
				"Vector handle preview mutated committed ASS bytes");
		auto const constrained = read();
		Require(!constrained.handles.empty() && (constrained.handles.front().position - local(38, 20)).Len() < .001f,
				"Shift Vector handle drag did not constrain the native diagonal displacement to the dominant logical axis");
		Mouse(L"!MouseMove:", PointAt(20, 20));
		Mouse(L"!LeftUp:", PointAt(20, 20));
		done();
		Require(Texts(document) == source && document.Revision() == revision && document.CanUndo() == selection_can_undo &&
					document.CanRedo() == selection_can_redo &&
					document.SelectedRows() == std::vector<int>({0, 1, 2}),
				"Vector return-to-origin normalized original ASS spelling, changed document selection, or created history");
		record("selection_and_return");
		Pass("VisualToolsNativeVectorClipPointSelectionAndReturnPreserveOriginalBytes");

		load(polygon);
		set_mode(Mode::Drag);
		source = Texts(document);
		revision = document.Revision();
		hover(20, 20, true);
		Mouse(L"!LeftDown:", PointAt(20, 20));
		accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!MouseMove:", PointAt(30, 30));
		Settled(accepted);
		auto const preview_frame = video->Snapshot().frame_revision;
		bool checked_final = false;
		video->SetStateChangedCallback([&] {
			if (checked_final || document.Revision() != revision + 1 || video->Snapshot().frame_revision <= preview_frame)
				return;
			checked_final = true;
			Mouse(L"!LeftUp:", PointAt(30, 30));
			auto const before = video->DebugSurfaceSnapshot();
			auto const interaction = video->DebugVisualInteractionSnapshot();
			Require(video->DebugVisualInteractionPending() && before.drawn_revision != before.upload_revision &&
						!interaction.controller_interacting && !interaction.captured && interaction.interaction_id != 0 &&
						!window->GetNativeWindow()->IsCapturing(),
					"Vector Clip did not expose the undrawn Final owned by the just-finished gesture");
			auto const texts = Texts(document);
			Mouse(L"!LeftDown:", PointAt(30, 30));
			auto const rejected = video->DebugVisualInteractionSnapshot();
			Require(!rejected.controller_interacting && !rejected.captured && rejected.interaction_id == interaction.interaction_id &&
						Texts(document) == texts && document.Revision() == revision + 1,
					"Vector Clip admitted stale drawn handle geometry while its Final was still pending");
			Mouse(L"!LeftUp:", PointAt(30, 30));
		});
		Require(video->CanSetVisualVectorClipMode(Mode::Line), "Vector Clip could not queue a submode during its own gesture");
		video->SetVisualVectorClipMode(Mode::Line);
		Require(document.Revision() == revision + 1 && video->DebugVisualInteractionPending() &&
					video->GetVisualVectorClipMode() == Mode::Drag,
				"Vector Clip submode selection did not finish once and wait for the actual Final draw");
		done();
		video->SetStateChangedCallback({});
		Require(checked_final && video->GetVisualVectorClipMode() == Mode::Line,
				"Vector Clip never checked its undrawn Final or failed to publish the queued submode");
		history(source, changed(source, edits.front().path, {1, 2}), revision, "visual-tools-vector-queued-mode");
		Pass("VisualToolsNativeVectorClipQueuesModeAfterFinalAndRejectsStalePress");

		for (int boundary = 0; boundary < 6; ++boundary) {
			load(polygon);
			set_mode(Mode::Drag);
			source = Texts(document);
			revision = document.Revision();
			hover(20, 20, true);
			Mouse(L"!LeftDown:", PointAt(20, 20));
			accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!MouseMove:", PointAt(30, 30));
			Settled(accepted);
			auto const release = PointAt(30, 30);
			auto const source_generation = video->Snapshot().source_generation;
			Require(Texts(document) == source && document.Revision() == revision &&
						video->DebugVisualInteractionSnapshot().controller_interacting,
					"Vector retirement fixture did not hold a real uncommitted preview");
			if (boundary == 0)
				window->GetNativeWindow()->ReleaseCapture();
			else {
				video->SetVisualVectorClipMode(Mode::Line);
				Require(document.Revision() == revision + 1 && video->DebugVisualInteractionPending(),
						"Vector retirement fixture did not own a queued submode and undrawn Final");
				if (boundary == 1)
					video->SetVisualTool(VideoVisualTool::Cross);
				else if (boundary == 2)
					video->Seek(10);
				else if (boundary == 3)
					Require(video->SetZoom(1.5), "Vector retirement fixture could not change the actual viewport");
				else if (boundary == 4)
					video->Open("visual-tools.y4m", "YUV4MPEG");
				else
					document.Load("visual-tools-fixture.ass");
			}
			Tick();
			Mouse(L"!LeftUp:", release);
			done();
			if (boundary == 5)
				Require(Texts(document) == original && !document.CanUndo(), "Vector stale Final overwrote the replacement document");
			else
				Require(Texts(document) == changed(source, edits.front().path, {1, 2}) && document.Revision() == revision + 1 &&
							!window->GetNativeWindow()->IsCapturing(),
						"Vector capture/source/frame/viewport/tool retirement lost its edit or committed a late release twice");
			if (boundary != 0 && boundary != 1 && boundary != 5)
				Require(video->GetVisualVectorClipMode() == Mode::Drag, "A queued Vector submode crossed its source/frame/viewport identity boundary");
			if (boundary == 4)
				Require(video->Snapshot().source_generation != source_generation && video->Snapshot().loaded,
						"Vector source retirement did not actually replace and present the media generation");
			record(("boundary_" + std::to_string(boundary)).c_str());
		}
		Pass("VisualToolsNativeVectorClipRetiresCaptureSourceFrameViewportAndToolOwners");

		for (auto const& invalid : {std::string("m 40 40 s 80 40 100 80 60 80"), std::string("m 40 40 l nan 60"),
									std::string("m 40 40 b 60 40 80 60"), std::string("m 40 40 l 1e40 60")}) {
			load(invalid, true, false, false);
			source = Texts(document);
			revision = document.Revision();
			bool const can_undo = document.CanUndo(), can_redo = document.CanRedo();
			Require(!video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot, "Unsupported Vector input published editable geometry");
			click(20, 20);
			click(280, 140);
			Require(Texts(document) == source && document.Revision() == revision && document.CanUndo() == can_undo && document.CanRedo() == can_redo &&
						!video->DebugVisualInteractionSnapshot().controller_interacting && !window->GetNativeWindow()->IsCapturing(),
					"Unsupported/nonfinite Vector input was partially rewritten by native input");
		}
		load(polygon);
		video->SetVisualTool(VideoVisualTool::None);
		WriteScenarioFixture("visual-tools-vector-invalid-selected.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,1,2,3,,{\\clip(m 20 20 l 120 20 120 60 20 60)}valid active\n"
							 "Comment: 1,0:00:03.00,0:00:04.00,Default,Hidden,4,5,6,,{\\iclip(m 1 2 s 3 4 5 6 7 8)}unsupported selected\n"
							 "Dialogue: 2,0:00:00.00,0:00:02.00,Default,Other,7,8,9,,{\\clip(10,10,30,30)}valid selected\n");
		accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-vector-invalid-selected.ass");
		document.ApplyAutomationSelection({1, 2}, 0);
		Settled(accepted);
		video->SetVisualTool(VideoVisualTool::VectorClip);
		ready();
		source = Texts(document);
		revision = document.Revision();
		auto const invalid_selection = read();
		Require(invalid_selection.handles.size() == 4 && invalid_selection.polygons.size() == 1,
				"An invalid selected source hid the valid active Vector path");
		for (auto const& handle : invalid_selection.handles)
			Require(!video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot->HitTest(handle.position),
					"An unsupported off-frame comment left the active Vector handles editable");
		bool const rejected_can_undo = document.CanUndo(), rejected_can_redo = document.CanRedo();
		click(20, 20);
		click(280, 140);
		Require(Texts(document) == source && document.Revision() == revision && document.SelectedRows() == std::vector<int>({1, 2}) &&
					document.CanUndo() == rejected_can_undo && document.CanRedo() == rejected_can_redo &&
					!video->DebugVisualInteractionSnapshot().controller_interacting && !window->GetNativeWindow()->IsCapturing(),
				"Vector admission edited the valid subset or replaced the hidden invalid selection");
		record("unsupported_selected");
		Pass("VisualToolsNativeVectorClipRejectsUnsupportedAndNonfiniteSourcesAtomically");
		evidence.close();
		Require(static_cast<bool>(evidence), "Cannot finish the Vector Clip source/history evidence");
		Reset();
	}
	void MeasureWorkflow() {
		auto *native = window->GetNativeWindow();
		auto *display = video->GetDisplayComposition();
		auto const original_client = native->GetClientSize();
		auto *host_bounds = video_host->GetBoundsComposition();
		auto const original_alignment = host_bounds->GetAlignmentToParent();
		auto const saved_fit = OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool();
		auto const saved_best = OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool();
		auto const saved_fax = OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool();
		auto const saved_decimals = OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt();
		auto const saved_tolerance = OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble();
		auto const saved_step = OPT_GET("Tool/Visual/Nudge/Perspective Step")->GetDouble();
		auto const saved_large_step = OPT_GET("Tool/Visual/Nudge/Perspective Step Large")->GetDouble();
		auto const saved_font = OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt();
		auto restore = agi::make_scope_exit([&] {
			video->SetStateChangedCallback({});
			video->SetVisualTool(VideoVisualTool::None);
			host_bounds->SetAlignmentToParent(original_alignment);
			native->SetClientSize(original_client);
			OPT_SET("Tool/Visual/Perspective/Fit Text")->SetBool(saved_fit);
			OPT_SET("Tool/Visual/Perspective/Best Fit")->SetBool(saved_best);
			OPT_SET("Tool/Visual/Perspective/Fax Frz Only")->SetBool(saved_fax);
			OPT_SET("Tool/Visual/Perspective/Decimal Places")->SetInt(saved_decimals);
			OPT_SET("Tool/Visual/Perspective/Shape Tolerance")->SetDouble(saved_tolerance);
			OPT_SET("Tool/Visual/Nudge/Perspective Step")->SetDouble(saved_step);
			OPT_SET("Tool/Visual/Nudge/Perspective Step Large")->SetDouble(saved_large_step);
			OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(saved_font);
		});
		OPT_SET("Tool/Visual/Perspective/Fit Text")->SetBool(true);
		OPT_SET("Tool/Visual/Perspective/Best Fit")->SetBool(false);
		OPT_SET("Tool/Visual/Perspective/Fax Frz Only")->SetBool(false);
		OPT_SET("Tool/Visual/Perspective/Decimal Places")->SetInt(4);
		OPT_SET("Tool/Visual/Perspective/Shape Tolerance")->SetDouble(0.1);
		OPT_SET("Tool/Visual/Nudge/Perspective Step")->SetDouble(2);
		OPT_SET("Tool/Visual/Nudge/Perspective Step Large")->SetDouble(10);
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(12);
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto const family = GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily;
		OpenGLVideoOverlayText renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
										*provider->GetWICImagingFactory(), agi::charset::ConvertW(std::wstring(family.Buffer(), family.Length())));
		std::ofstream evidence("visual-tools-measure.tsv");
		evidence << std::setprecision(17) << "case\tkind\tidentity\tx1\ty1\tx2\ty2\ttext\n";
		std::ofstream command_evidence("visual-tools-measure-commands.tsv");
		command_evidence << "phase\trequested\tallowed\tmain_tool\tmeasure_mode\tpending\tinteracting\tcaptured"
							"\tdocument_revision\tsource_generation\trequested_frame\tdisplayed_frame\tdrawn_frame"
							"\tupload_revision\tdrawn_revision\thas_drawn_snapshot\tcurrent_frame_drawn\n";
		auto record_command = [&](char const *phase, int requested, bool allowed) {
			auto const surface = video->DebugSurfaceSnapshot();
			auto const& session = video->Snapshot();
			auto const state = video->MeasureSnapshot();
			command_evidence << phase << '\t' << requested << '\t' << allowed << '\t' << static_cast<int>(video->GetVisualTool())
							 << '\t' << static_cast<int>(state.mode) << '\t' << video->DebugVisualInteractionPending()
							 << '\t' << state.interacting << '\t' << native->IsCapturing() << '\t' << document.Revision()
							 << '\t' << session.source_generation << '\t' << session.requested_frame << '\t' << session.displayed_frame
							 << '\t' << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t' << surface.drawn_revision
							 << '\t' << static_cast<bool>(surface.drawn_visual_tool_snapshot) << '\t' << video->IsCurrentFrameDrawn() << '\n'
							 << std::flush;
			Require(static_cast<bool>(command_evidence), "Cannot retain Measure command admission operands");
		};
		auto record = [&](char const *name) {
			auto const state = video->MeasureSnapshot();
			evidence << name << "\tstate\t" << static_cast<int>(state.mode) << '\t' << document.Revision() << '\t' << document.CommittedRevision()
					 << '\t' << state.interacting << '\t' << state.apply_enabled << '\t' << state.diagnostic << '\n';
			for (auto const& guide : state.guides.guides)
				evidence << name << "\tguide\t" << guide.id << '\t' << guide.first.x << '\t' << guide.first.y << '\t' << guide.second.x << '\t' << guide.second.y << '\n';
			auto quad = [&](char const *kind, std::optional<perspective::Quad> const& value) {
				if (!value) {
					evidence << name << '\t' << kind << "\tnone\n";
					return;
				}
				for (size_t i = 0; i < value->size(); ++i)
					evidence << name << '\t' << kind << '\t' << i << '\t' << (*value)[i].x << '\t' << (*value)[i].y << '\n';
			};
			quad("current", state.current_quad);
			quad("target", state.target_quad);
			quad("reachable", state.reachable_quad);
			for (auto const& line : document.ReadOnlyFile()->Events) {
				evidence << name << "\traw_text\t" << line.Id << '\t' << line.Row << "\t\t\t\t" << line.Text.get() << '\n';
				evidence << name << "\tevent\t" << line.Id << '\t' << line.Row << "\t\t\t\t" << line.GetEntryData() << '\n';
			}
			evidence << std::flush;
			Require(static_cast<bool>(evidence), "Cannot retain Measure state and exact event evidence");
		};
		auto record_expected = [&](char const *name, SubtitleDocument const& actual, std::vector<std::string> const& expected) {
			record(name);
			evidence << name << "\tactual_selection\t" << actual.ActiveRow();
			for (int row : actual.SelectedRows()) evidence << '\t' << row;
			evidence << '\n';
			size_t row = 0;
			for (auto const& text : Texts(actual))
				evidence << name << "\tactual_text\t" << row++ << "\t\t\t\t\t" << text << '\n';
			for (row = 0; row < expected.size(); ++row)
				evidence << name << "\texpected_text\t" << row << "\t\t\t\t\t" << expected[row] << '\n';
			evidence << std::flush;
			Require(static_cast<bool>(evidence), "Cannot retain complete Measure actual and expected ASS operands");
		};
		auto ready = [&] {
			Until([&] {
				auto const surface = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() &&
					   surface.drawn_revision == surface.upload_revision && surface.drawn_frame_number == video->Snapshot().displayed_frame &&
					   surface.drawn_visual_tool_snapshot;
			},
				  "Measure did not publish its matching actually drawn snapshot");
		};
		auto read = [&] {
			ready();
			auto const surface = video->DebugSurfaceSnapshot();
			MeasureDrawWitness witness(renderer);
			surface.drawn_visual_tool_snapshot->Draw(witness);
			for (auto const& label : witness.labels)
				evidence << "drawn\tlabel\t" << surface.drawn_revision << '\t' << label.x << '\t' << label.y << '\t'
						 << label.extent.width << '\t' << label.extent.height << '\t' << label.text << '\n';
			evidence << std::flush;
			return witness;
		};
		auto action = [&](MeasureAction value) {
			bool const allowed = video->CanMeasureAction(value);
			record_command("action", static_cast<int>(value), allowed);
			Require(allowed, "The expected idle Measure action was disabled");
			video->ExecuteMeasureAction(value);
			ready();
		};
		auto set_mode = [&](MeasureMode value) {
			record_command("mode_before_ready", static_cast<int>(value), video->CanSetMeasureMode(value));
			ready();
			Until([&] {
				return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() && video->CanSetMeasureMode(value);
			}, "The expected Measure submode did not become available on the current drawn viewport");
			record_command("mode", static_cast<int>(value), video->CanSetMeasureMode(value));
			video->SetMeasureMode(value);
			ready();
			Require(video->GetMeasureMode() == value, "Measure published the wrong submode");
		};
		auto begin = [&](Point point, wchar_t const *modifiers = L"") {
			Mouse(L"!MouseMove:", point, modifiers);
			ready();
			Mouse(L"!LeftDown:", point, modifiers);
			Require(video->MeasureSnapshot().interacting && native->IsCapturing(), "Measure native press did not acquire its session gesture and capture");
		};
		auto finish = [&](Point point, wchar_t const *modifiers = L"") {
			Mouse(L"!LeftUp:", point, modifiers);
			ready();
			Require(!video->MeasureSnapshot().interacting && !native->IsCapturing(), "Measure release retained its session gesture or native capture");
		};
		auto drag = [&](double x1, double y1, double x2, double y2, wchar_t const *modifiers = L"") {
			begin(PointAt(x1, y1), modifiers);
			Mouse(L"!MouseMove:", PointAt(x2, y2), modifiers);
			finish(PointAt(x2, y2), modifiers);
		};
		auto equal_quad = [&](std::optional<perspective::Quad> const& actual, perspective::Quad const& expected, char const *context) {
			record(context);
			Require(actual.has_value(), std::string(context) + ": missing target");
			for (size_t i = 0; i < expected.size(); ++i)
				Require((*actual)[i].x == expected[i].x && (*actual)[i].y == expected[i].y,
						std::string(context) + ": target corner " + std::to_string(i) + " differs from its independent literal geometry");
		};
		auto translated = [](perspective::Quad value, double x, double y) {
			for (auto& point : value) {
				point.x += x;
				point.y += y;
			}
			return value;
		};
		std::string const drawing = R"({\an7\pos(80,80)\bord2\p1}m 0 0 l 100 0 100 50 0 50)";
		auto load = [&](std::string const& text) {
			video->SetVisualTool(VideoVisualTool::None);
			WriteScenarioFixture("visual-tools-measure.ass",
								 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,1,2,3,active," + text + "\n"
																										   "Dialogue: 1,0:00:00.00,0:00:02.00,Default,Hidden,4,5,6,hidden,{\\pos(20,160)\\i1}hidden café\n"
																										   "Comment: 2,0:00:03.00,0:00:04.00,Default,Off frame,7,8,9,comment,{\\move(70,100,90,110)}comment Ω\n"
																										   "Dialogue: 3,0:00:00.00,0:00:02.00,Default,Sentinel,10,11,12,sentinel,{\\pos(220,150)\\fax0.2}unchanged\n");
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-measure.ass");
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Measure fixture could not fold its hidden selected sources");
			document.SaveAs("visual-tools-measure.ass");
			document.Load("visual-tools-measure.ass");
			document.ApplyAutomationSelection({1, 2}, 0);
			video->Seek(0);
			Settled(accepted);
			video->ExecuteContextCommand("video/pan_reset");
			Require(video->SetZoom(OPT_GET("Video/Scale with DPI")->GetBool() ? 2 : 2.5), "Measure rejected the declared exact native viewport");
			video->SetVisualTool(VideoVisualTool::Measure);
			set_mode(MeasureMode::Segment);
			auto const surface = video->DebugSurfaceSnapshot();
			auto const bounds = display->GetGlobalBounds();
			double const x = surface.viewport.x * surface.logical_width / surface.width;
			double const y = (surface.height - surface.viewport.y - surface.viewport.height) * surface.logical_height / surface.height;
			Require(surface.viewport.width * surface.logical_width / surface.width == 640 &&
						surface.viewport.height * surface.logical_height / surface.height == 360 &&
						x == std::floor(x) && y == std::floor(y) &&
						(bounds.x1 + static_cast<vl::vint>(x)) % 4 == 0 && (bounds.y1 + static_cast<vl::vint>(y)) % 4 == 0,
					"Measure literal gestures require a two-unit logical scale and a native-representable absolute viewport origin");
			Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({1, 2}) &&
						document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
					"Measure lost its independent active source or hidden selected bystanders");
		};
		AlignNativeGestureViewport();
		load(drawing);
		auto const baseline = Texts(document);
		record("raw_drawing_baseline");
		Require(baseline.at(0) == drawing && !document.ActiveLine()->ExtradataIds.get().empty(),
				"The folded fixture did not keep its raw drawing text separate from serialized extradata markers");
		auto const revision = document.Revision(), committed = document.CommittedRevision();
		auto const modified = document.IsModified();
		auto const baseline_frame = video->CaptureFrameRgba().rgba;
		auto unchanged = [&] {
			record_expected("unchanged", document, baseline);
			Require(Texts(document) == baseline && document.Revision() == revision && document.CommittedRevision() == committed &&
						document.IsModified() == modified && !document.CanUndo() && !document.CanRedo() &&
						document.SelectedRows() == std::vector<int>({1, 2}) && document.ActiveRow() == 0,
					"A temporary Measure edit changed ASS, history, selection, or its committed revision");
		};
		Require(video->GuideSnapshot().guides.empty(), "A previous tool session leaked guides into the first Measure scenario");
		auto const plain = video->CaptureRgba();
		begin(PointAt(20, 24));
		Mouse(L"!MouseMove:", PointAt(80, 60));
		Require(video->MeasureSnapshot().guide_preview.has_value(), "A captured Segment create omitted its transient preview");
		unchanged();
		finish(PointAt(100, 64));
		auto guides = video->GuideSnapshot();
		Require(guides.guides.size() == 1 && guides.guides[0].first == VisualGuidePoint{.x = 20, .y = 24} &&
					guides.guides[0].second == VisualGuidePoint{.x = 100, .y = 64} && guides.selected_id == guides.guides[0].id,
				"Segment did not use the final release coordinates or select its committed session guide");
		auto drawn = read();
		std::array<std::string, 7> const expected_labels{"dX +80", "dY +40", "L 89.44", "sx 2", "sy 0.5", "angH 26.57 deg", "angV 63.43 deg"};
		Require(drawn.labels.size() == expected_labels.size() && drawn.primitives > 0, "Measure omitted its seven numeric label rows or guide primitives");
		for (size_t i = 0; i < expected_labels.size(); ++i)
			Require(drawn.labels[i].text == expected_labels[i] && drawn.labels[i].extent.width > 0 && drawn.labels[i].extent.height > 0,
					"Measure drew a different independent label value or omitted real font measurement");
		auto const guide_surface = video->DebugSurfaceSnapshot();
		auto const guide_pixels = video->CaptureRgba();
		Require(guide_pixels != plain && video->CaptureFrameRgba().rgba == baseline_frame, "Session guides did not change actual overlay pixels independently of subtitle pixels");
		for (auto const& label : drawn.labels) {
			int white_pixels = 0;
			auto const left = static_cast<int>(std::floor(label.x * guide_surface.width / guide_surface.logical_width));
			auto const top = static_cast<int>(std::floor(label.y * guide_surface.height / guide_surface.logical_height));
			auto const right = static_cast<int>(std::ceil((label.x + label.extent.width) * guide_surface.width / guide_surface.logical_width));
			auto const bottom = static_cast<int>(std::ceil((label.y + label.extent.height) * guide_surface.height / guide_surface.logical_height));
			Require(left >= 0 && top >= 0 && right <= guide_surface.width && bottom <= guide_surface.height,
					"A measured guide label was clipped outside its actual native framebuffer");
			for (int y = top; y < bottom; ++y)
				for (int x = left; x < right; ++x) {
					auto const offset = (static_cast<size_t>(y) * guide_surface.width + x) * 4;
					if (guide_pixels[offset] >= 240 && guide_pixels[offset + 1] >= 240 && guide_pixels[offset + 2] >= 240 &&
						(plain[offset] < 200 || plain[offset + 1] < 200 || plain[offset + 2] < 200))
						++white_pixels;
				}
			evidence << "label_pixels\t" << label.text << '\t' << white_pixels << '\n';
			Require(white_pixels > 4, "A measurement label had no independently visible white text pixels in its measured bounds");
		}
		auto const retained_guide_snapshot = guide_surface.drawn_visual_tool_snapshot;
		CaptureWindow(*window, "visual-tools-measure-labels.bmp");
		unchanged();
		Pass("VisualToolsNativeMeasureCreatesSessionGuidesAndDrawsLabels");

		auto const first_id = guides.guides[0].id;
		drag(20, 24, 24, 28);
		drag(62, 46, 70, 50);
		guides = video->GuideSnapshot();
		Require(guides.guides[0].first == VisualGuidePoint{.x = 32, .y = 32} && guides.guides[0].second == VisualGuidePoint{.x = 108, .y = 68},
				"Segment endpoint and body drags did not preserve their separate literal displacement rules");
		auto const moved_guide_draw = read();
		auto const label = moved_guide_draw.labels.front();
		auto const display_bounds = display->GetGlobalBounds();
		auto align_four = [](vl::vint value) { return (value + 3) / 4 * 4; };
		Point const label_point(align_four(display_bounds.x1 + label.x + 4), align_four(display_bounds.y1 + label.y + 4));
		Require(label_point.x < display_bounds.x1 + label.x + label.extent.width && label_point.y < display_bounds.y1 + label.y + label.extent.height,
				"Measure label input does not lie inside its actual measured text row");
		begin(label_point);
		Mouse(L"!MouseMove:", Point(label_point.x + 16, label_point.y + 8));
		finish(Point(label_point.x + 16, label_point.y + 8));
		guides = video->GuideSnapshot();
		Require(guides.guides[0].id == first_id && guides.guides[0].first == VisualGuidePoint{.x = 40, .y = 36} && guides.guides[0].second == VisualGuidePoint{.x = 116, .y = 72},
				"Dragging the measured floating label failed to translate the same guide exactly");
		MeasureDrawWitness retained_draw(renderer);
		retained_guide_snapshot->Draw(retained_draw);
		Require(retained_draw.labels.size() == expected_labels.size(), "A retained drawn guide snapshot borrowed a mutated live guide collection");
		for (size_t i = 0; i < expected_labels.size(); ++i)
			Require(retained_draw.labels[i].text == expected_labels[i], "A retained immutable guide snapshot changed when its session guide was edited");
		for (bool capture_loss : {false, true}) {
			auto const before = video->GuideSnapshot().guides;
			begin(PointAt(40, 36));
			Mouse(L"!MouseMove:", PointAt(50, 46));
			Require(video->GuideSnapshot().guides != before, "Measure cancellation fixture did not hold a changed guide");
			if (capture_loss) {
				native->ReleaseCapture();
				Tick();
			}
			else
				Require(video->CancelMeasureInteraction(), "Escape cancellation did not accept the active Measure gesture");
			Require(!native->IsCapturing(), "Measure cancellation retained native capture");
			Mouse(L"!MouseMove:", PointAt(54, 50));
			Mouse(L"!LeftUp:", PointAt(54, 50));
			ready();
			Require(video->GuideSnapshot().guides == before && !video->MeasureSnapshot().interacting,
					"Measure cancellation or late pointer input changed the exact original guide");
			unchanged();
		}
		drag(180, 24, 240, 42, L",shift");
		guides = video->GuideSnapshot();
		Require(guides.guides.size() == 2 && guides.guides[1].first == VisualGuidePoint{.x = 180, .y = 24} &&
					guides.guides[1].second == VisualGuidePoint{.x = 240, .y = 24},
				"Shift Segment creation did not snap to the independent horizontal sector");
		unchanged();
		Pass("VisualToolsNativeMeasureEditsLabelsAndCancelsCapturedGuides");

		auto const persistent = guides.guides;
		for (auto mode : {VideoVisualTool::None, VideoVisualTool::Drag, VideoVisualTool::Measure}) {
			video->SetVisualTool(mode);
			ready();
			Require(video->GuideSnapshot().guides == persistent && read().labels.size() == 14,
					"Persistent measurement guides or labels disappeared when changing the main visual tool");
		}
		set_mode(MeasureMode::PerspectiveQuad);
		Require(video->GuideSnapshot().guides == persistent, "Changing Measure submode discarded session guides");
		set_mode(MeasureMode::Segment);
		action(MeasureAction::DeleteGuide);
		Require(video->GuideSnapshot().guides.size() == 1 && video->GuideSnapshot().guides[0].id == first_id,
				"Delete Guide removed an unselected guide or modified subtitle selection");
		action(MeasureAction::ClearGuides);
		Require(video->GuideSnapshot().guides.empty(), "Clear Guides retained session geometry");
		unchanged();
		drag(20, 24, 100, 64);
		auto const source_generation = video->Snapshot().source_generation;
		video->Open("visual-tools.y4m", "YUV4MPEG");
		Until([&] { return video->Snapshot().source_generation != source_generation && video->IsCurrentFrameDrawn(); },
			  "Measure source replacement did not reach its actual new video generation");
		ready();
		Require(video->GuideSnapshot().guides.empty(), "An actual video replacement retained the prior video's session guides");
		unchanged();
		Pass("VisualToolsNativeMeasurePreservesGuidesUntilVideoReplacement");

		drag(20, 140, 60, 160);
		set_mode(MeasureMode::PerspectiveQuad);
		perspective::Quad const current{{{.x = 80, .y = 80}, {.x = 180, .y = 80}, {.x = 180, .y = 130}, {.x = 80, .y = 130}}};
		equal_quad(video->MeasureSnapshot().current_quad, current, "drawing_current");
		Require(!video->MeasureSnapshot().target_quad && !video->CanMeasureAction(MeasureAction::Apply), "Entering Perspective silently created an applied target");
		action(MeasureAction::UseCurrent);
		equal_quad(video->MeasureSnapshot().target_quad, current, "use_current");
		Require(!video->CanMeasureAction(MeasureAction::Apply), "Unchanged Use Current offered a subtitle commit");
		drag(80, 80, 76, 76, L",ctrl");
		auto corner = current;
		corner[0] = {.x = 76, .y = 76};
		corner[2] = {.x = 184, .y = 134};
		equal_quad(video->MeasureSnapshot().target_quad, corner, "symmetric_corner");
		action(MeasureAction::UseCurrent);
		drag(130, 80, 138, 84, L",shift,ctrl");
		auto edge = current;
		edge[0].x += 8;
		edge[1].x += 8;
		edge[2].x -= 8;
		edge[3].x -= 8;
		equal_quad(video->MeasureSnapshot().target_quad, edge, "symmetric_axis_edge");
		action(MeasureAction::ClearTarget);
		drag(40, 40, 140, 100);
		perspective::Quad const created{{{.x = 40, .y = 40}, {.x = 140, .y = 40}, {.x = 140, .y = 100}, {.x = 40, .y = 100}}};
		equal_quad(video->MeasureSnapshot().target_quad, created, "created_rectangle");
		drag(90, 70, 98, 74);
		auto target = translated(created, 8, 4);
		equal_quad(video->MeasureSnapshot().target_quad, target, "center_translation");
		Require(video->CanNudgeVisualTool(), "Perspective target did not enable its native nudge contract");
		video->NudgeVisualTool({1, 0}, false);
		ready();
		video->NudgeVisualTool({0, -1}, true);
		ready();
		target = translated(target, 2, -10);
		equal_quad(video->MeasureSnapshot().target_quad, target, "ordinary_and_large_nudge");
		unchanged();
		CaptureWindow(*window, "visual-tools-perspective-target.bmp");
		Pass("VisualToolsNativePerspectiveEditsTargetsWithoutSubtitleHistory");

		action(MeasureAction::UseCurrent);
		begin(PointAt(80, 80));
		Mouse(L"!MouseMove:", PointAt(190, 140));
		Require(!video->CanMeasureAction(MeasureAction::Apply) && !video->MeasureSnapshot().diagnostic.empty(),
				"An invalid Perspective preview offered Apply or omitted its diagnostic");
		finish(PointAt(190, 140));
		auto invalid = read();
		Require(std::ranges::any_of(invalid.labels, [&](auto const& label) { return label.text == video->MeasureSnapshot().diagnostic; }) &&
					!video->CanMeasureAction(MeasureAction::Apply),
				"Invalid target was not visibly diagnosed after release");
		video->ExecuteMeasureAction(MeasureAction::Apply);
		unchanged();
		action(MeasureAction::UseCurrent);
		Mouse(L"!MouseMove:", PointAt(130, 80));
		ready();
		Mouse(L"!LeftDown:", PointAt(130, 80), L",alt");
		Mouse(L"!LeftUp:", PointAt(130, 80), L",alt");
		ready();
		Require(video->MeasureSnapshot().edge_anchor == perspective::PerspectiveEdgeAnchor::Top && !native->IsCapturing(),
				"Alt edge click failed to hold the semantic top edge without starting a gesture");
		action(MeasureAction::FaxFrzOnly);
		action(MeasureAction::BestFit);
		Require(video->MeasureSnapshot().best_fit && video->MeasureSnapshot().fax_frz_only &&
					video->MeasureSnapshot().edge_anchor == perspective::PerspectiveEdgeAnchor::Top &&
					!video->CanMeasureAction(MeasureAction::FaxFrzOnly) && OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool(),
				"Best Fit discarded saved Fax Frz or held-edge state instead of only ignoring them");
		action(MeasureAction::BestFit);
		Require(video->CanMeasureAction(MeasureAction::FaxFrzOnly) && video->MeasureActionChecked(MeasureAction::FaxFrzOnly) &&
					video->MeasureSnapshot().edge_anchor == perspective::PerspectiveEdgeAnchor::Top,
				"Leaving Best Fit failed to restore the ignored saved solver settings");
		action(MeasureAction::FaxFrzOnly);
		action(MeasureAction::FitText);
		Require(!video->MeasureSnapshot().fit_text && !OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool(),
				"Perspective Fit Text did not synchronize its live and saved state");
		action(MeasureAction::FitText);
		Mouse(L"!LeftDown:", PointAt(130, 80), L",alt");
		Mouse(L"!LeftUp:", PointAt(130, 80), L",alt");
		ready();
		Require(video->MeasureSnapshot().edge_anchor == perspective::PerspectiveEdgeAnchor::None, "Repeated Alt edge click did not clear the held edge");
		unchanged();
		Pass("VisualToolsNativePerspectiveRejectsInvalidTargetsAndPreservesOptions");

		equal_quad(video->MeasureSnapshot().target_quad, current, "unchanged_current_before_apply");
		record_command("noop_use_current", static_cast<int>(MeasureAction::UseCurrent), video->CanMeasureAction(MeasureAction::UseCurrent));
		Require(!video->CanMeasureAction(MeasureAction::UseCurrent), "An unchanged Perspective target offered redundant Use Current");
		drag(130, 104, 142, 96);
		auto const applied_quad = translated(current, 12, -8);
		equal_quad(video->MeasureSnapshot().target_quad, applied_quad, "active_only_apply_target");
		Require(video->CanMeasureAction(MeasureAction::Apply) && video->MeasureSnapshot().reachable_quad,
				"A feasible translated Perspective target lacked an Apply-ready reachable preview");
		std::vector<AssDialogueBase> original_events;
		for (auto const& line : document.ReadOnlyFile()->Events) original_events.push_back(line);
		auto const prior_guides = video->GuideSnapshot().guides;
		Require(prior_guides.size() == 1, "Perspective history fixture requires its independent persistent guide");
		action(MeasureAction::Apply);
		auto expected = baseline;
		expected[0] = R"({\pos(92,72)\bord2\p1}m 0 0 l 100 0 100 50 0 50)";
		record_expected("applied", document, expected);
		Require(Texts(document) == expected && document.Revision() == revision + 1 && document.CommittedRevision() == committed + 1 &&
					document.SelectedRows() == std::vector<int>({1, 2}) && document.ActiveRow() == 0 && video->GuideSnapshot().guides == prior_guides,
				"Perspective Apply did not change exactly the independent active-line rewrite in one revision");
		size_t row = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			AssDialogue wanted(original_events.at(row));
			wanted.Text = expected.at(row++);
			evidence << "applied\tactual_entry\t" << line.Row << "\t\t\t\t\t" << line.GetEntryData()
					 << "\napplied\texpected_entry\t" << line.Row << "\t\t\t\t\t" << wanted.GetEntryData() << '\n'
					 << std::flush;
			Require(line.GetEntryData() == wanted.GetEntryData(), "Perspective Apply changed event metadata or a selected hidden bystander");
		}
		Require(!video->CanMeasureAction(MeasureAction::Apply), "Accepted Perspective Apply remained enabled for an immediate duplicate commit");
		video->ExecuteMeasureAction(MeasureAction::Apply);
		record_expected("repeat_apply", document, expected);
		Require(Texts(document) == expected && document.Revision() == revision + 1, "Repeated Perspective Apply created a duplicate history entry");
		auto accepted = video->DebugAcceptedFrameCount();
		bool const undone = document.Undo();
		record_expected("undo", document, baseline);
		Require(undone && Texts(document) == baseline && !document.CanUndo(), "Perspective Undo did not restore all exact original event text in one step");
		Settled(accepted);
		Require(video->GuideSnapshot().guides == prior_guides, "Subtitle Undo changed session measurement guides");
		accepted = video->DebugAcceptedFrameCount();
		bool const redone = document.Redo();
		record_expected("redo", document, expected);
		Require(redone && Texts(document) == expected && !document.CanRedo(), "Perspective Redo did not restore its exact active-only result");
		Settled(accepted);
		Require(video->GuideSnapshot().guides == prior_guides, "Subtitle Redo changed session measurement guides");
		document.SaveAs("visual-tools-perspective-applied.ass");
		SubtitleDocument reopened;
		reopened.Load("visual-tools-perspective-applied.ass");
		record_expected("reopened", reopened, expected);
		Require(Texts(reopened) == expected, "Perspective saved output did not reopen with its exact active-only edit");
		CaptureWindow(*window, "visual-tools-perspective-applied.bmp");
		Pass("VisualToolsNativePerspectiveAppliesActiveLineWithExactHistory");

		load(drawing);
		set_mode(MeasureMode::PerspectiveQuad);
		action(MeasureAction::UseCurrent);
		drag(130, 104, 142, 96);
		auto const retained = *video->MeasureSnapshot().target_quad;
		video->Seek(55);
		Until([&] { return video->Snapshot().displayed_frame == 55 && video->IsCurrentFrameDrawn(); }, "Perspective did not draw the declared off-frame source");
		ready();
		equal_quad(video->MeasureSnapshot().target_quad, retained, "off_frame_target");
		Require(!video->MeasureSnapshot().editable && !video->CanMeasureAction(MeasureAction::Apply), "Off-frame Perspective target remained editable");
		video->Seek(0);
		Until([&] { return video->Snapshot().displayed_frame == 0 && video->IsCurrentFrameDrawn(); }, "Perspective did not draw its returning source frame");
		ready();
		equal_quad(video->MeasureSnapshot().target_quad, retained, "returned_target");
		Require(video->MeasureSnapshot().editable, "Returning to the same active source did not restore target editing");
		for (int boundary = 0; boundary < 6; ++boundary) {
			if (boundary == 0 || boundary == 5)
				action(MeasureAction::UseCurrent);
			else {
				equal_quad(video->MeasureSnapshot().target_quad, current, "cancelled_current_before_next_boundary");
				record_command("cancelled_noop_use_current", static_cast<int>(MeasureAction::UseCurrent), video->CanMeasureAction(MeasureAction::UseCurrent));
				Require(!video->CanMeasureAction(MeasureAction::UseCurrent), "A cancelled current target offered redundant Use Current");
			}
			auto const before = Texts(document);
			auto const before_revision = document.Revision();
			begin(PointAt(80, 80));
			Mouse(L"!MouseMove:", PointAt(76, 76));
			if (boundary == 0) {
				native->ReleaseCapture();
				Tick();
			}
			else if (boundary == 1)
				Require(video->CancelMeasureInteraction(), "Perspective Escape did not cancel its actual gesture");
			else if (boundary == 2)
				Require(video->SetZoom(1.5), "Perspective viewport retirement fixture could not change zoom");
			else if (boundary == 3)
				video->Seek(10);
			else if (boundary == 4) {
				ready();
				record_command("captured_submode", static_cast<int>(MeasureMode::Segment), video->CanSetMeasureMode(MeasureMode::Segment));
				Require(video->MeasureSnapshot().interacting && native->IsCapturing() && video->CanSetMeasureMode(MeasureMode::Segment),
						"The submode retirement fixture did not have an actually drawn captured gesture and admitted command");
				video->SetMeasureMode(MeasureMode::Segment);
				Require(video->GetMeasureMode() == MeasureMode::Segment && !video->MeasureSnapshot().interacting && !native->IsCapturing(),
						"Changing Measure submode did not cancel its captured Perspective gesture");
			}
			else
				video->SetVisualTool(VideoVisualTool::Drag);
			Mouse(L"!LeftUp:", PointAt(76, 76));
			Until([&] { return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); }, "Perspective retirement did not release its pending presentation");
			record_expected("retired", document, before);
			Require(Texts(document) == before && document.Revision() == before_revision && !native->IsCapturing(),
					"Perspective cancellation or late release changed committed subtitle data");
			if (boundary < 4)
				equal_quad(video->MeasureSnapshot().target_quad, current, "cancelled_target");
			if (boundary == 2) {
				Require(video->SetZoom(OPT_GET("Video/Scale with DPI")->GetBool() ? 2 : 2.5), "Perspective could not restore its precise native viewport");
				ready();
			}
			else if (boundary == 3) {
				Require(video->Snapshot().displayed_frame == 10, "Perspective frame retirement did not actually present the requested new frame");
				video->Seek(0);
				Until([&] { return video->Snapshot().displayed_frame == 0 && video->IsCurrentFrameDrawn(); }, "Perspective frame cancellation did not return to its baseline");
				ready();
			}
			else if (boundary == 4)
				set_mode(MeasureMode::PerspectiveQuad);
		}
		video->SetVisualTool(VideoVisualTool::Measure);
		set_mode(MeasureMode::PerspectiveQuad);
		action(MeasureAction::UseCurrent);
		video->NudgeVisualTool({1, 0}, false);
		ready();
		auto const edit_target = *video->MeasureSnapshot().target_quad;
		accepted = video->DebugAcceptedFrameCount();
		Require(document.ApplyText(R"({\an7\pos(82,80)\bord3\p1}m 0 0 l 100 0 100 50 0 50)"), "Perspective content-refresh fixture could not edit the active source");
		Settled(accepted);
		ready();
		equal_quad(video->MeasureSnapshot().target_quad, edit_target, "same_line_content_target");
		equal_quad(video->MeasureSnapshot().current_quad, translated(current, 2, 0), "same_line_current_refresh");
		auto const replacement = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-measure.ass");
		Settled(replacement);
		ready();
		Require(!video->MeasureSnapshot().target_quad && !video->CanMeasureAction(MeasureAction::Apply),
				"A replacement file or line identity inherited the old Perspective target");
		Pass("VisualToolsNativePerspectiveRetiresCapturedAndStaleTargets");

		load(R"({\an7\pos(80,80)\fs20\b1\i1}é漢 Ω)");
		set_mode(MeasureMode::PerspectiveQuad);
		auto const text_quad = video->MeasureSnapshot().current_quad;
		Require(text_quad && (*text_quad)[1].x > (*text_quad)[0].x && (*text_quad)[2].y > (*text_quad)[1].y,
				"Styled Unicode Perspective source did not produce real nonempty ASS bounds");
		AssStyle measured_style(*document.ReadOnlyFile()->Styles.begin());
		measured_style.fontsize = 20;
		measured_style.bold = true;
		measured_style.italic = true;
		double width = 0, height = 0, descent = 0, leading = 0;
		Require(Automation4::CalculateAutomationTextExtents(measured_style, "é漢 Ω", width, height, descent, leading),
				"The real ASS font service could not measure the independent styled Unicode source");
		Near({(*text_quad)[1].x - (*text_quad)[0].x, (*text_quad)[2].y - (*text_quad)[1].y}, {width, height}, 1e-8,
			 "Styled Unicode Perspective uses the real ASS text measurement service");
		auto const source_text = document.ActiveText();
		auto const text_revision = document.Revision();
		action(MeasureAction::UseCurrent);
		video->NudgeVisualTool({1, 0}, false);
		ready();
		equal_quad(video->MeasureSnapshot().target_quad, translated(*text_quad, 2, 0), "styled_unicode_translation");
		Require(document.ActiveText() == source_text && document.Revision() == text_revision, "Unicode target-only editing mutated its ASS source");
		auto expected_text = Texts(document);
		expected_text.at(0) = R"({\pos(82,80)\fs20\b1\i1}é漢 Ω)";
		action(MeasureAction::Apply);
		record_expected("styled_unicode_apply", document, expected_text);
		Near(Tag(document.ActiveText(), "pos"), {82, 80}, 0.0001, "Styled Unicode Perspective translation");
		WholeText(document.ActiveText(), "pos", R"({<edited>\fs20\b1\i1}é漢 Ω)");
		load(R"({\an7\move(80,80,180,100)\p1}m 0 0 l 100 0 100 50 0 50)");
		set_mode(MeasureMode::PerspectiveQuad);
		auto const blocked = Texts(document);
		auto const blocked_revision = document.Revision();
		Require(!video->MeasureSnapshot().editable && !video->CanMeasureAction(MeasureAction::Apply) &&
					!video->MeasureSnapshot().diagnostic.empty(),
				"Animated Perspective source did not expose its read-only diagnostic");
		Mouse(L"!LeftDown:", PointAt(40, 40));
		Mouse(L"!MouseMove:", PointAt(140, 100));
		Mouse(L"!LeftUp:", PointAt(140, 100));
		video->ExecuteMeasureAction(MeasureAction::Apply);
		ready();
		record_expected("animated_rejection", document, blocked);
		Require(Texts(document) == blocked && document.Revision() == blocked_revision && !document.CanUndo() && !native->IsCapturing(),
				"Animated Perspective source accepted a partial target edit or subtitle commit");
		record("animated_rejection");
		Pass("VisualToolsNativePerspectiveMeasuresStyledTextAndRejectsAnimatedSource");
		set_mode(MeasureMode::Segment);
		action(MeasureAction::ClearGuides);
		command_evidence.close();
		Require(static_cast<bool>(command_evidence), "Cannot finish the Measure command admission evidence");
		evidence.close();
		Require(static_cast<bool>(evidence), "Cannot finish the Measure native evidence");
		Reset();
	}
	void VisualAppearanceWorkflow() {
		auto *native = window->GetNativeWindow();
		auto *display = video->GetDisplayComposition();
		auto const original_client = native->GetClientSize();
		auto *host_bounds = video_host->GetBoundsComposition();
		auto const original_alignment = host_bounds->GetAlignmentToParent();
		bool const old_autohide = OPT_GET("Tool/Visual/Autohide")->GetBool();
		double const old_alpha = OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble();
		std::array<char const *, 6> const color_keys{
			"Colour/Visual Tools/Lines Primary", "Colour/Visual Tools/Lines Secondary",
			"Colour/Visual Tools/Highlight Primary", "Colour/Visual Tools/Highlight Secondary",
			"Colour/Visual Tools/Perspective Invalid Line", "Colour/Visual Tools/Perspective Invalid Handle"};
		std::array<agi::Color, 6> old_colors;
		for (size_t i = 0; i < color_keys.size(); ++i) old_colors[i] = OPT_GET(color_keys[i])->GetColor();
		auto restore = agi::make_scope_exit([&] {
			video->SetVisualTool(VideoVisualTool::None);
			OPT_SET("Tool/Visual/Autohide")->SetBool(old_autohide);
			OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->SetDouble(old_alpha);
			for (size_t i = 0; i < color_keys.size(); ++i) OPT_SET(color_keys[i])->SetColor(old_colors[i]);
			host_bounds->SetAlignmentToParent(original_alignment);
			native->SetClientSize(original_client);
		});
		OPT_SET("Tool/Visual/Autohide")->SetBool(false);
		AlignNativeGestureViewport();
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto const family = GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily;
		OpenGLVideoOverlayText renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
										*provider->GetWICImagingFactory(), agi::charset::ConvertW(std::wstring(family.Buffer(), family.Length())));
		std::ofstream evidence("visual-tools-appearance.tsv");
		evidence << "stage\tmode\tpending\tcapture\tupload\tdrawn\tprimitives\trevision\tperspective_batches\tperspective_vertices\n";
		std::ofstream perspective_evidence("visual-tools-appearance-perspective.tsv");
		perspective_evidence << "stage\tgroup\tindex\tx\ty\tz\topacity\torigin_x\torigin_y\trx\try\trz\tfax\tfay\tz_scale\tprimary_rgb\tsecondary_rgb\twidth\n";
		auto ready = [&] {
			Until([&] {
				auto const surface = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && surface.upload_revision == surface.drawn_revision && !video->DebugVisualInteractionPending();
			},
				  "Appearance change did not complete its actual draw and presentation boundary");
		};
		auto observe = [&](char const *stage) {
			ready();
			auto const surface = video->DebugSurfaceSnapshot();
			VisualAppearanceWitness witness(renderer);
			if (surface.drawn_visual_tool_snapshot) surface.drawn_visual_tool_snapshot->Draw(witness);
			std::size_t perspective_vertices = 0;
			for (auto const& batch : witness.batches) {
				std::array const groups{std::span(batch.grid), std::span(batch.axes), std::span(batch.arrows)};
				for (std::size_t group = 0; group < groups.size(); ++group)
					for (std::size_t i = 0; i < groups[group].size(); ++i) {
						auto const& vertex = groups[group][i];
						++perspective_vertices;
						perspective_evidence << stage << '\t' << group << '\t' << i << '\t' << vertex.x << '\t' << vertex.y << '\t'
											 << vertex.z << '\t' << vertex.opacity << '\t' << batch.transform.origin.X() << '\t'
											 << batch.transform.origin.Y() << '\t' << batch.transform.angle_x << '\t' << batch.transform.angle_y << '\t'
											 << batch.transform.angle_z << '\t' << batch.transform.fax << '\t' << batch.transform.fay << '\t'
											 << batch.transform.perspective_z_scale << '\t' << batch.primary.GetRgbFormatted() << '\t'
											 << batch.secondary.GetRgbFormatted() << '\t' << batch.width << '\n';
					}
			}
			perspective_evidence.flush();
			evidence << stage << '\t' << static_cast<int>(video->GetVisualTool()) << '\t' << video->DebugVisualInteractionPending()
					 << '\t' << native->IsCapturing() << '\t' << surface.upload_revision << '\t' << surface.drawn_revision
					 << '\t' << witness.shapes.size() << '\t' << document.Revision() << '\t' << witness.batches.size() << '\t' << perspective_vertices << '\n'
					 << std::flush;
			return witness;
		};
		auto leave = [&] {
			auto const bounds = video->GetSeekBar()->GetBoundsComposition()->GetGlobalBounds();
			Mouse(L"!MouseMove:", Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2));
			ready();
		};
		auto enter = [&] { Mouse(L"!MouseMove:", PointAt(270, 150)); ready(); };
		auto load = [&](std::string const& text, VideoVisualTool tool) {
			video->SetVisualTool(VideoVisualTool::None);
			WriteScenarioFixture("visual-tools-appearance.ass",
								 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,1,2,3,active," + text + "\n"
																										   "Dialogue: 1,0:00:00.00,0:00:02.00,Default,Other,4,5,6,other,{\\pos(200,150)}sentinel Ω\n");
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-appearance.ass");
			document.ApplyAutomationSelection({0}, 0);
			video->Seek(0);
			Settled(accepted);
			video->ExecuteContextCommand("video/pan_reset");
			Require(video->SetZoom(OPT_GET("Video/Scale with DPI")->GetBool() ? 2 : 2.5), "Appearance fixture could not select its precise native viewport");
			video->SetVisualTool(tool);
			ready();
		};
		std::string const clip = R"({\pos(80,60)\org(70,50)\clip(40,40,240,120)}appearance Ω)";
		for (auto mode : {VideoVisualTool::Drag, VideoVisualTool::RectClip, VideoVisualTool::RotateZ, VideoVisualTool::RotateXY,
						  VideoVisualTool::Scale, VideoVisualTool::Shear, VideoVisualTool::VectorClip, VideoVisualTool::Cross}) {
			OPT_SET("Tool/Visual/Autohide")->SetBool(false);
			load(clip, mode);
			auto const before = Texts(document);
			auto const revision = document.Revision();
			enter();
			auto const entered = observe("entered");
			Require(!entered.Empty(), "The active appearance tool had no drawn geometry after native enter");
			if (mode == VideoVisualTool::RotateXY) {
				Require(entered.batches.size() == 1, "RotateXY appearance did not submit its actual prepared perspective batch");
				auto const& batch = entered.batches.front();
				Require(batch.grid.size() == 248 && batch.axes.size() == 6 && batch.arrows.size() == 18 &&
							batch.primary == OPT_GET(color_keys[0])->GetColor() && batch.secondary == OPT_GET(color_keys[1])->GetColor() &&
							batch.width == 2 && batch.transform.angle_x == 0 && batch.transform.angle_y == 0 && batch.transform.angle_z == 0 &&
							batch.transform.fax == 0 && batch.transform.fay == 0,
						"RotateXY appearance lost its independent grid/axes/arrows, palette, width or source transform contract");
			}
			leave();
			auto const outside = observe("autohide_off_leave");
			Require(mode == VideoVisualTool::Cross || !outside.Empty(), "Autohide disabled still hid an ordinary active tool");
			auto const retained = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			OPT_SET("Tool/Visual/Autohide")->SetBool(true);
			Require(observe("autohide_on_outside").Empty(), "Autohide enabled did not hide the active tool while outside");
			auto const hidden = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			Require(!hidden || !hidden->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y))),
					"A hidden active overlay retained pointer hit geometry");
			auto const hidden_pixels = video->CaptureRgba();
			if (retained) {
				VisualAppearanceWitness original_draw(renderer);
				retained->Draw(original_draw);
				Require(original_draw.SameGeometry(outside), "Autohide mutated a previously published immutable snapshot");
			}
			enter();
			Require(!observe("autohide_reenter").Empty() && video->CaptureRgba() != hidden_pixels,
					"Native reentry did not restore the hidden tool's real overlay pixels");
			leave();
			Require(observe("autohide_second_leave").Empty(), "A second native leave failed to hide the active overlay");
			Require(Texts(document) == before && document.Revision() == revision && !document.CanUndo(),
					"Autohide pointer and option changes mutated subtitle data or history");
		}
		load(clip, VideoVisualTool::Drag);
		enter();
		Mouse(L"!MouseMove:", PointAt(80, 60));
		ready();
		Mouse(L"!LeftDown:", PointAt(80, 60));
		Require(native->IsCapturing() && video->DebugVisualInteractionSnapshot().captured &&
					video->DebugVisualInteractionSnapshot().controller_interacting,
				"Autohide capture fixture did not acquire native and visual-tool capture");
		auto const bounds = display->GetGlobalBounds();
		Point const outside(bounds.x1 + 164, bounds.y2 + 12);
		auto const accepted_before_outside = video->DebugAcceptedFrameCount();
		auto const source_before_outside = Texts(document);
		Mouse(L"!MouseMove:", outside);
		Until([&] { return video->DebugAcceptedFrameCount() > accepted_before_outside && video->IsCurrentFrameDrawn(); },
			  "Captured outside preview did not reach its actual drawn frame");
		Require(native->IsCapturing() && video->DebugVisualInteractionSnapshot().controller_interacting,
				"Leaving the display cancelled a captured visual gesture");
		Require(Texts(document) == source_before_outside && !document.CanUndo(), "Captured outside preview committed before release");
		auto const captured = video->DebugSurfaceSnapshot();
		VisualAppearanceWitness captured_draw(renderer);
		Require(captured.drawn_visual_tool_snapshot != nullptr, "Captured outside gesture lost its presented overlay snapshot");
		captured.drawn_visual_tool_snapshot->Draw(captured_draw);
		Require(!captured_draw.Empty(), "Autohide suppressed a captured outside gesture");
		Mouse(L"!LeftUp:", outside);
		ready();
		Require(!native->IsCapturing() && document.CanUndo(), "Captured outside release stranded Final or lost its committed gesture");
		Pass("VisualToolsNativeAutohideTracksPointerAndCapturedPresentation");

		load(R"({\an7\pos(80,80)\p1}m 0 0 l 100 0 100 50 0 50)", VideoVisualTool::Measure);
		enter();
		Mouse(L"!LeftDown:", PointAt(20, 140));
		Mouse(L"!MouseMove:", PointAt(60, 160));
		Mouse(L"!LeftUp:", PointAt(60, 160));
		ready();
		auto const guides = video->GuideSnapshot().guides;
		Require(guides.size() == 1, "Autohide Measure fixture did not create its session guide");
		auto const no_history = Texts(document);
		auto const no_history_revision = document.Revision();
		leave();
		auto const guide_pixels = video->CaptureRgba();
		Require(!observe("hidden_measure_guides").Empty(), "Autohide suppressed persistent session guides");
		video->SetVisualTool(VideoVisualTool::None);
		ready();
		Require(video->CaptureRgba() == guide_pixels, "Hidden Measure active handles leaked beyond the persistent-guide overlay");
		video->SetVisualTool(VideoVisualTool::Measure);
		ready();
		for (bool tool_change : {false, true}) {
			enter();
			Mouse(L"!LeftDown:", PointAt(20, 140));
			Mouse(L"!MouseMove:", PointAt(30, 130));
			Require(native->IsCapturing() && video->MeasureSnapshot().interacting, "Autohide Measure fixture did not hold its real guide edit");
			Mouse(L"!MouseMove:", outside);
			Require(native->IsCapturing(), "Measure lost capture when moving outside its canvas");
			if (tool_change)
				video->SetVisualTool(VideoVisualTool::None);
			else
				Require(video->CancelMeasureInteraction(), "Autohide Measure cancel did not own its active gesture");
			Mouse(L"!LeftUp:", outside);
			ready();
			Require(video->GuideSnapshot().guides == guides && Texts(document) == no_history &&
						document.Revision() == no_history_revision && !document.CanUndo() && !native->IsCapturing(),
					"Autohide Measure cancellation or main-tool change altered a guide or subtitle history");
		}
		video->SetVisualTool(VideoVisualTool::Measure);
		ready();
		enter();
		video->SetMeasureMode(MeasureMode::PerspectiveQuad);
		ready();
		video->ExecuteMeasureAction(MeasureAction::UseCurrent);
		ready();
		leave();
		Require(video->CaptureRgba() == guide_pixels, "Hidden Perspective geometry remained over the persistent guide pixels");
		enter();
		Require(video->CaptureRgba() != guide_pixels, "Perspective reentry failed to restore its target geometry");
		video->SetMeasureMode(MeasureMode::Segment);
		ready();
		video->ExecuteMeasureAction(MeasureAction::ClearGuides);
		ready();
		Pass("VisualToolsNativeAutohideKeepsSessionGuidesAndCancelsMeasureCapture");

		OPT_SET("Tool/Visual/Autohide")->SetBool(false);
		load(clip, VideoVisualTool::RectClip);
		leave();
		auto pixel = [&](std::vector<unsigned char> const& pixels, double x, double y) {
			auto const surface = video->DebugSurfaceSnapshot();
			int const px = static_cast<int>(surface.viewport.x + x * surface.viewport.width / 320.0);
			int const py = static_cast<int>(surface.height - surface.viewport.y - surface.viewport.height + y * surface.viewport.height / 180.0);
			auto const offset = (static_cast<size_t>(py) * surface.width + px) * 4;
			return agi::Color(pixels.at(offset), pixels.at(offset + 1), pixels.at(offset + 2));
		};
		OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->SetDouble(0);
		observe("alpha_zero");
		auto const transparent = video->CaptureRgba();
		auto const zero_snapshot = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
		OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->SetDouble(1);
		observe("alpha_one");
		auto const opaque = video->CaptureRgba();
		Require(pixel(opaque, 10, 20) == agi::Color(0, 0, 0) && pixel(transparent, 10, 20) != agi::Color(0, 0, 0) &&
					pixel(opaque, 150, 90) == pixel(transparent, 150, 90),
				"Idle shaded alpha changes failed their independent outside-black/inside-unchanged pixel contract");
		VisualAppearanceWitness zero_witness(renderer);
		zero_snapshot->Draw(zero_witness);
		Require(std::ranges::none_of(zero_witness.shapes, [](auto const& shape) { return shape.fill == agi::Color(0, 0, 0) && shape.alpha == 1; }),
				"Changing shade alpha mutated the previously drawn zero-alpha snapshot");
		OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->SetDouble(0);
		observe("alpha_zero_again");
		Require(video->CaptureRgba() == transparent, "Restoring idle shade alpha did not restore exact native pixels");
		CaptureWindow(*window, "visual-tools-appearance-alpha.bmp");
		Pass("VisualToolsNativeVisualShadeRefreshesWithoutPointerMotion");

		auto changed_region = [&](std::vector<unsigned char> const& before, std::vector<unsigned char> const& after, double x, double y, int radius) {
			auto const surface = video->DebugSurfaceSnapshot();
			int const px = static_cast<int>(surface.viewport.x + x * surface.viewport.width / 320.0);
			int const py = static_cast<int>(surface.height - surface.viewport.y - surface.viewport.height + y * surface.viewport.height / 180.0);
			int changed = 0;
			for (int iy = py - radius; iy <= py + radius; ++iy)
				for (int ix = px - radius; ix <= px + radius; ++ix) {
					auto const offset = (static_cast<size_t>(iy) * surface.width + ix) * 4;
					if (before.at(offset) != after.at(offset) || before.at(offset + 1) != after.at(offset + 1) || before.at(offset + 2) != after.at(offset + 2)) ++changed;
				}
			return changed;
		};
		std::array<agi::Color, 6> const colors{agi::Color(241, 31, 73), agi::Color(29, 233, 67), agi::Color(41, 79, 239),
											   agi::Color(239, 211, 37), agi::Color(217, 31, 203), agi::Color(23, 223, 211)};
		for (size_t i = 0; i < 4; ++i) {
			if (i == 3) {
				Mouse(L"!MouseMove:", PointAt(40, 40));
				ready();
			}
			auto const before_pixels = video->CaptureRgba();
			auto const before_snapshot = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			OPT_SET(color_keys[i])->SetColor(colors[i]);
			auto const witness = observe("generic_color");
			bool const fill_role = i >= 2;
			Require(std::ranges::any_of(witness.shapes, [&](auto const& shape) { return (fill_role ? shape.fill : shape.line) == colors[i]; }),
					"A generic visual color option did not reach its independently named drawing role");
			double const sample_x = i == 0 ? 140 : i == 2 ? 240
														  : 40;
			Require(changed_region(before_pixels, video->CaptureRgba(), sample_x, 40, i == 0 ? 3 : 12) > 2,
					"A generic visual color role changed snapshot metadata but not its actual native pixel region");
			VisualAppearanceWitness retained(renderer);
			before_snapshot->Draw(retained);
			Require(std::ranges::none_of(retained.shapes, [&](auto const& shape) { return (fill_role ? shape.fill : shape.line) == colors[i]; }),
					"A color option mutated the prior published snapshot");
		}
		load(R"({\an7\pos(80,80)\p1}m 0 0 l 100 0 100 50 0 50)", VideoVisualTool::Measure);
		enter();
		video->SetMeasureMode(MeasureMode::PerspectiveQuad);
		ready();
		video->ExecuteMeasureAction(MeasureAction::UseCurrent);
		ready();
		Mouse(L"!MouseMove:", PointAt(80, 80));
		Mouse(L"!LeftDown:", PointAt(80, 80));
		Mouse(L"!MouseMove:", PointAt(190, 140));
		Mouse(L"!LeftUp:", PointAt(190, 140));
		ready();
		Require(!video->CanMeasureAction(MeasureAction::Apply) && !video->MeasureSnapshot().diagnostic.empty(), "Invalid-color fixture did not produce an invalid Perspective target");
		for (size_t i = 4; i < colors.size(); ++i) {
			auto const before_pixels = video->CaptureRgba();
			auto const before_snapshot = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			OPT_SET(color_keys[i])->SetColor(colors[i]);
			auto const witness = observe("invalid_color");
			Require(std::ranges::any_of(witness.shapes, [&](auto const& shape) { return (i == 4 ? shape.line : shape.fill) == colors[i]; }),
					"A Perspective invalid color option did not reach its distinct line/handle role");
			Require(changed_region(before_pixels, video->CaptureRgba(), i == 4 ? 180 : 190, i == 4 ? 92 : 140, i == 4 ? 3 : 10) > 2,
					"Perspective invalid color changed metadata without changing its actual line/handle pixels");
			VisualAppearanceWitness retained(renderer);
			before_snapshot->Draw(retained);
			Require(std::ranges::none_of(retained.shapes, [&](auto const& shape) { return (i == 4 ? shape.line : shape.fill) == colors[i]; }),
					"An invalid-color refresh mutated its prior immutable snapshot");
		}
		Require(!document.CanUndo(), "Appearance-only invalid target or color changes created subtitle history");
		CaptureWindow(*window, "visual-tools-appearance-palette.bmp");
		Pass("VisualToolsNativeVisualPaletteRefreshesDistinctConsumerRoles");
		Require(static_cast<bool>(evidence), "Cannot retain appearance consumer evidence");
		perspective_evidence.close();
		Require(static_cast<bool>(perspective_evidence), "Cannot retain appearance perspective batch evidence");
		Reset();
	}
	void GeometryLinkingWorkflow() {
		using Axis = visual_tool_scale_policy::Axis;
		auto *native = window->GetNativeWindow();
		auto const original_client = native->GetClientSize();
		auto *host_bounds = video_host->GetBoundsComposition();
		auto const original_alignment = host_bounds->GetAlignmentToParent();
		bool const old_autohide = OPT_GET("Tool/Visual/Autohide")->GetBool();
		std::array<char const *, 3> const step_keys{
			"Tool/Visual/Nudge/Scale Step", "Tool/Visual/Nudge/Rotate Step", "Tool/Visual/Nudge/Origin Step"};
		std::array<double, 3> old_steps;
		for (std::size_t i = 0; i < step_keys.size(); ++i) old_steps[i] = OPT_GET(step_keys[i])->GetDouble();
		auto restore = agi::make_scope_exit([&] {
			video->FinishVisualInteraction();
			video->SetVisualTool(VideoVisualTool::None);
			if (video->GeometryLinkingEnabled()) video->ToggleGeometryLinking();
			OPT_SET("Tool/Visual/Autohide")->SetBool(old_autohide);
			for (std::size_t i = 0; i < step_keys.size(); ++i) OPT_SET(step_keys[i])->SetDouble(old_steps[i]);
			host_bounds->SetAlignmentToParent(original_alignment);
			native->SetClientSize(original_client);
		});
		OPT_SET("Tool/Visual/Autohide")->SetBool(false);
		AlignNativeGestureViewport();
		std::ofstream evidence("visual-tools-geometry-linking.tsv");
		evidence << "stage\trow\tid\tselected\tlinking\terror\trevision\tcommitted_revision\tinteraction\tcapture\tactual\texpected\n";
		auto ready = [&] {
			Until([&] {
				auto const state = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && state.upload_revision == state.drawn_revision &&
					   !video->DebugVisualInteractionPending();
			},
				  "Geometry Linking did not reach its actual-drawn idle boundary");
		};
		auto load = [&](std::vector<std::string> const& lines, VideoVisualTool tool, bool anisotropic = false) {
			video->SetVisualTool(VideoVisualTool::None);
			std::string events;
			for (std::size_t row = 0; row < lines.size(); ++row)
				events += "Dialogue: " + std::to_string(row) + "," +
						  (row == 2 ? "0:00:03.00,0:00:04.00" : "0:00:00.00,0:00:02.00") +
						  ",Default,Row" + std::to_string(row) + ",1,2,3,," + lines[row] + "\n";
			events += "Dialogue: 4,0:00:03.00,0:00:04.00,Default,Sentinel,4,5,6,,{\\pos(260,150)\\clip(250,140,300,170)}sentinel Ω\n";
			WriteScenarioFixture("visual-tools-geometry-linking.ass", events,
								 anisotropic ? "LayoutResX: 640\nLayoutResY: 180\n" : "LayoutResX: 320\nLayoutResY: 180\n");
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-geometry-linking.ass");
			std::vector<int> selected;
			selected.reserve(lines.size());
			for (std::size_t row = 0; row < lines.size(); ++row) selected.push_back(static_cast<int>(row));
			document.ApplyAutomationSelection(selected, 0);
			if (lines.size() > 1) {
				Require(document.ApplyFold(SubtitleFoldAction::Create), "Geometry Linking could not create the selected collapsed source fold");
				Require(document.SourceToDisplayRow(1) < 0, "Geometry Linking did not retain a hidden selected source row");
			}
			video->Seek(0);
			Settled(accepted);
			AlignNativeGestureViewport();
			video->ExecuteContextCommand("video/pan_reset");
			Require(video->SetZoom(OPT_GET("Video/Scale with DPI")->GetBool() ? 2 : 2.5), "Geometry Linking rejected the exact native viewport");
			video->SetVisualTool(tool);
			ready();
			Require(video->CanToggleGeometryLinking(), "The owned Geometry Linking toggle was unavailable at a ready video baseline");
			if (!video->GeometryLinkingEnabled()) video->ToggleGeometryLinking();
			Require(video->GeometryLinkingEnabled(), "Geometry Linking did not enable");
			return Texts(document);
		};
		auto write = [&](char const *stage, std::vector<std::string> const& expected) {
			int row = 0;
			auto const interaction = video->DebugVisualInteractionSnapshot();
			for (auto const& line : document.ReadOnlyFile()->Events) {
				evidence << stage << '\t' << row << '\t' << line.Id << '\t'
						 << (std::ranges::find(document.SelectedRows(), row) != document.SelectedRows().end()) << '\t'
						 << video->GeometryLinkingEnabled() << '\t' << video->GeometryLinkingError() << '\t'
						 << document.Revision() << '\t' << document.CommittedRevision() << '\t' << interaction.interaction_id << '\t'
						 << native->IsCapturing() << '\t' << line.Text.get() << '\t' << expected.at(row) << '\n'
						 << std::flush;
				++row;
			}
		};
		auto replace = [](std::string& text, std::string const& source, std::string const& target) {
			auto const offset = text.find(source);
			Require(offset != std::string::npos && text.find(source, offset + source.size()) == std::string::npos,
					"The literal linked geometry oracle did not identify exactly one source");
			text.replace(offset, source.size(), target);
		};
		auto set = [](std::string& text, std::string const& tag, std::string const& value) {
			std::regex const expression("\\\\" + tag + R"((?:\([^)]*\)|[-+]?[0-9]+(?:\.[0-9]+)?))");
			Require(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1,
					"The independent geometry oracle must replace exactly one main tag");
			text = std::regex_replace(text, expression, "");
			text.insert(text.find('}'), "\\" + tag + value);
		};
		auto verify_history = [&](char const *stage, std::vector<std::string> const& before,
								  std::vector<std::string> const& expected, std::uint64_t revision) {
			ready();
			write(stage, expected);
			Require(Texts(document) == expected && document.CommittedRevision() == revision + 1 && !native->IsCapturing(),
					"Geometry Linking did not commit exactly the independently expected whole selection once");
			auto const selected = document.SelectedRows();
			auto const active = document.ActiveRow();
			auto accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == before, "Linked Undo did not restore exact source bytes");
			Settled(accepted);
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Redo() && Texts(document) == expected && !document.CanRedo(), "Linked Redo did not restore the complete atomic result");
			Settled(accepted);
			Require(document.SelectedRows() == selected && document.ActiveRow() == active, "Linked history changed subtitle selection or active row");
			document.SaveAs(std::string("visual-tools-geometry-") + stage + ".ass");
		};
		auto before = load({R"({\pos(80,60)\org(70,50)\clip(30,20,280,160)\bord2}active café)",
							R"({\move(120,70,220,100,300,1600)\org(110,60)\iclip(20,15,300,170)}moving hidden)",
							R"({\pos(180,100)\clip(40,25,270,155)}future selected)"},
						   VideoVisualTool::Drag);
		auto expected = before;
		replace(expected[0], "\\clip(30,20,280,160)", "\\clip(50,32,300,172)");
		set(expected[0], "pos", "(100,72)");
		set(expected[0], "org", "(90,62)");
		replace(expected[1], "\\iclip(20,15,300,170)", "\\iclip(40,27,320,182)");
		set(expected[1], "move", "(140,82,240,112,300,1600)");
		set(expected[1], "org", "(130,72)");
		replace(expected[2], "\\clip(40,25,270,155)", "\\clip(60,37,290,167)");
		set(expected[2], "pos", "(200,112)");
		auto revision = document.CommittedRevision();
		Mouse(L"!MouseMove:", PointAt(100, 72));
		Mouse(L"!LeftDbClick:", PointAt(100, 72));
		verify_history("translation", before, expected, revision);
		Require(document.SelectedRows() == std::vector<int>({0, 1, 2}) && document.ActiveRow() == 0,
				"Linked native double-click did not preserve the complete original selection");
		Pass("VisualToolsNativeGeometryLinkingTranslatesHiddenClipOriginAndMoveTimes");

		before = load({R"({\pos(80,60)\org(70,50)\clip(30,20,280,160)}return exact)",
					   R"({\pos(180,100)\iclip(40,25,270,155)}hidden)"},
					  VideoVisualTool::Drag);
		revision = document.CommittedRevision();
		auto const history_before = document.CanUndo();
		auto accepted = video->DebugAcceptedFrameCount();
		Drag(80, 60, 100, 72, false);
		Settled(accepted);
		auto const held = video->DebugVisualInteractionSnapshot();
		Require(video->CanToggleGeometryLinking(), "Capture incorrectly disabled the checked Geometry Linking command");
		video->ToggleGeometryLinking();
		auto const ignored = video->DebugVisualInteractionSnapshot();
		Require(video->GeometryLinkingEnabled() && ignored.captured && ignored.controller_interacting &&
					ignored.interaction_id == held.interaction_id && document.CommittedRevision() == revision && Texts(document) == before,
				"Captured Geometry Linking toggle changed the mode, ended the gesture, or committed its draft");
		accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!MouseMove:", PointAt(80, 60));
		Settled(accepted);
		Mouse(L"!LeftUp:", PointAt(80, 60));
		ready();
		write("return-original", before);
		Require(Texts(document) == before && document.CommittedRevision() == revision && document.CanUndo() == history_before && !native->IsCapturing(),
				"Returning linked geometry to its origin did not preserve exact bytes and history");
		for (auto mode : {VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale, VideoVisualTool::Drag}) {
			video->SetVisualTool(mode);
			ready();
			Require(video->GeometryLinkingEnabled(), "Changing the visual tool reset the session Geometry Linking toggle");
		}
		Pass("VisualToolsNativeGeometryLinkingIgnoresCapturedToggleAndRestoresExactOrigin");

		before = load({R"({\pos(150,110)\org(130,90)\frz90\fscx100\fscy100\clip(130,50,170,90)}anisotropic)",
					   R"({\pos(220,100)\org(200,100)\frz0\fscx50\fscy100\iclip(180,80,240,120)}independent)"},
					  VideoVisualTool::Scale, true);
		OPT_SET(step_keys[0])->SetDouble(50);
		expected = before;
		replace(expected[0], "\\clip(130,50,170,90)", "\\clip(135,50,155,130)");
		replace(expected[1], "\\iclip(180,80,240,120)", "\\iclip(60,90,300,110)");
		for (std::size_t row = 0; row < 2; ++row) {
			set(expected[row], "fscx", "200");
			set(expected[row], "fscy", "50");
		}
		revision = document.CommittedRevision();
		video->NudgeVisualTool({1, 0}, false);
		video->NudgeVisualTool({1, 0}, false);
		video->NudgeVisualTool({0, 1}, false);
		Require(Texts(document) == before && document.CommittedRevision() == revision && video->DebugVisualInteractionPending(),
				"Linked repeated Nudge committed before its explicit burst boundary");
		auto const preview_frame = video->Snapshot().frame_revision;
		bool stale_checked = false;
		auto clear_callback = agi::make_scope_exit([&] { video->SetStateChangedCallback({}); });
		video->SetStateChangedCallback([&] {
			if (stale_checked || document.CommittedRevision() != revision + 1 || video->Snapshot().frame_revision <= preview_frame)
				return;
			stale_checked = true;
			auto const final_state = video->DebugSurfaceSnapshot();
			auto const final_id = video->DebugVisualInteractionSnapshot().interaction_id;
			Require(final_state.upload_revision != final_state.drawn_revision && video->DebugVisualInteractionPending(),
					"Linked Final admission fixture did not expose a real undrawn Final");
			video->ToggleGeometryLinking();
			Mouse(L"!LeftDown:", PointAt(250, 150));
			auto const ignored_press = video->DebugVisualInteractionSnapshot();
			Require(video->GeometryLinkingEnabled() && !ignored_press.controller_interacting && !ignored_press.captured &&
						ignored_press.interaction_id == final_id && Texts(document) == expected && document.CommittedRevision() == revision + 1,
					"Undrawn linked Final admitted a toggle or stale new pointer transaction");
			Mouse(L"!LeftUp:", PointAt(250, 150));
		});
		video->FinishVisualInteraction();
		verify_history("anisotropic-scale", before, expected, revision);
		video->SetStateChangedCallback({});
		clear_callback.release();
		Require(stale_checked, "Linked Final input admission was never observed");
		Pass("VisualToolsNativeGeometryLinkingScalesPerSourceInAnisotropicLayout");

		before = load({R"({\pos(80,60)\org(80,60)\frz0\fscx200\fscy100\clip(40,40,120,80)}normalize active)",
					   R"({\pos(200,100)\org(200,100)\frz0\fscx50\fscy150\iclip(180,80,220,120)}normalize hidden)"},
					  VideoVisualTool::Scale);
		expected = before;
		replace(expected[0], "\\clip(40,40,120,80)", "\\clip(60,50,100,70)");
		replace(expected[1], "\\iclip(180,80,220,120)", "\\iclip(160,60,240,140)");
		set(expected[0], "fscx", "100");
		set(expected[0], "fscy", "50");
		set(expected[1], "fscx", "100");
		set(expected[1], "fscy", "300");
		revision = document.CommittedRevision();
		video->NormalizeVisualScale(Axis::X);
		verify_history("normalize", before, expected, revision);
		revision = document.CommittedRevision();
		video->NormalizeVisualScale(Axis::X);
		ready();
		Require(document.CommittedRevision() == revision && Texts(document) == expected, "Linked normalization exact no-op created history or rewrote clip");
		Pass("VisualToolsNativeGeometryLinkingNormalizesEachSourceAndKeepsNoOpHistory");

		before = load({R"({\pos(80,60)\fscx100\fscy100\clip(40,40,120,80)}queued normalization)"}, VideoVisualTool::Scale);
		OPT_SET(step_keys[0])->SetDouble(100);
		revision = document.CommittedRevision();
		auto nudged = before;
		replace(nudged[0], "\\clip(40,40,120,80)", "\\clip(0,40,160,80)");
		set(nudged[0], "fscx", "200");
		set(nudged[0], "fscy", "100");
		expected = before;
		replace(expected[0], "\\clip(40,40,120,80)", "\\clip(40,50,120,70)");
		set(expected[0], "fscx", "100");
		set(expected[0], "fscy", "50");
		video->NudgeVisualTool({1, 0}, false);
		auto const burst_id = video->DebugVisualInteractionSnapshot().interaction_id;
		video->NormalizeVisualScale(Axis::X);
		Require(document.CommittedRevision() == revision + 1 && Texts(document) == nudged &&
					video->DebugVisualInteractionPending() && video->DebugVisualInteractionSnapshot().interaction_id == burst_id,
				"Linked Normalize did not queue behind the Nudge transaction's actual Final boundary");
		ready();
		write("queued-normalize", expected);
		Require(document.CommittedRevision() == revision + 2 && Texts(document) == expected, "Linked queued Normalize reused a stale nudge source");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == nudged && document.Undo() && Texts(document) == before,
				"Linked queued commands did not preserve two independent exact history transactions");
		Settled(accepted);
		Pass("VisualToolsNativeGeometryLinkingQueuesNormalizeAfterActualNudgeFinal");

		before = load({R"({\pos(40,40)\org(40,40)\frz0\clip(20,20,60,40)}rotation)"}, VideoVisualTool::RotateZ);
		OPT_SET(step_keys[1])->SetDouble(90);
		expected = before;
		replace(expected[0], "\\clip(20,20,60,40)", "\\clip(6,m 640 1920 l 640 640 1280 640 1280 1920)");
		set(expected[0], "frz", "90");
		revision = document.CommittedRevision();
		video->NudgeVisualTool({1, 0}, false);
		video->FinishVisualInteraction();
		verify_history("z-rotation", before, expected, revision);
		Pass("VisualToolsNativeGeometryLinkingRotatesClipWithIndependentCornerOracle");

		before = load({R"({\pos(40,40)\org(40,40)\frz90\clip(20,20,60,40)}origin active)",
					   R"({\pos(120,80)\org(120,80)\frz0\iclip(100,60,140,100)}origin hidden)"},
					  VideoVisualTool::RotateZ);
		OPT_SET(step_keys[2])->SetDouble(20);
		expected = before;
		replace(expected[0], "\\clip(20,20,60,40)", "\\clip(0,40,40,60)");
		set(expected[0], "org", "(40,60)");
		set(expected[1], "org", "(120,100)");
		revision = document.CommittedRevision();
		video->NudgeVisualTool({0, 1}, false);
		video->FinishVisualInteraction();
		verify_history("rotated-origin", before, expected, revision);
		Pass("VisualToolsNativeGeometryLinkingUsesPoseForOriginInsteadOfTranslation");

		before = load({R"({\pos(80,60)\org(70,50)\frx0\fry0}unclipped first)",
					   R"({\pos(180,100)\frx0\fry0\clip(140,60,220,140)}clipped second)"},
					  VideoVisualTool::RotateXY);
		OPT_SET(step_keys[1])->SetDouble(10);
		revision = document.CommittedRevision();
		video->NudgeVisualTool({1, 0}, false);
		write("perspective-rejected", before);
		Require(Texts(document) == before && document.CommittedRevision() == revision && !video->DebugVisualInteractionPending() &&
					!video->GeometryLinkingError().empty() && !native->IsCapturing(),
				"The second selected clipped perspective line did not reject the complete edit atomically");
		video->ToggleGeometryLinking();
		Require(!video->GeometryLinkingEnabled(), "The idle linking toggle failed to disable after a rejected edit");
		expected = before;
		for (std::size_t row = 0; row < 2; ++row) {
			set(expected[row], "fry", "10");
		}
		video->NudgeVisualTool({1, 0}, false);
		video->FinishVisualInteraction();
		verify_history("perspective-off", before, expected, revision);
		Pass("VisualToolsNativeGeometryLinkingRejectsBadSecondRowAndOffAllowsPerspective");

		before = load({R"({\pos(80,60)\fscx100\fscy100\clip(40,40,120,80)}last valid)",
					   R"({\pos(200,100)\fscx100\fscy100\iclip(180,80,220,120)}hidden last valid)"},
					  VideoVisualTool::Scale);
		OPT_SET(step_keys[0])->SetDouble(100);
		revision = document.CommittedRevision();
		accepted = video->DebugAcceptedFrameCount();
		video->NudgeVisualTool({1, 0}, false);
		Settled(accepted);
		auto const valid_pixels = video->CaptureFrameRgba().rgba;
		auto const valid_snapshot = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
		auto const identity = video->DebugVisualInteractionSnapshot().interaction_id;
		OPT_SET(step_keys[0])->SetDouble(200);
		video->NudgeVisualTool({-1, 0}, false);
		Tick();
		Require(!video->GeometryLinkingError().empty() &&
					video->DebugVisualInteractionSnapshot().interaction_id == identity &&
					video->CaptureFrameRgba().rgba == valid_pixels &&
					video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot == valid_snapshot,
				"The non-positive linked scale did not preserve the last valid actually drawn draft and diagnostic");
		video->FinishVisualInteraction();
		expected = before;
		replace(expected[0], "\\clip(40,40,120,80)", "\\clip(0,40,160,80)");
		replace(expected[1], "\\iclip(180,80,220,120)", "\\iclip(160,80,240,120)");
		for (std::size_t row = 0; row < 2; ++row) {
			set(expected[row], "fscx", "200");
			set(expected[row], "fscy", "100");
		}
		verify_history("last-valid", before, expected, revision);
		Pass("VisualToolsNativeGeometryLinkingRetainsLastValidDraftAfterRejectedScale");

		before = load({R"({\move(80,60,140,80,300,1600)\org(70,50)\clip(30,20,160,100)}endpoint)",
					   R"({\pos(200,100)\clip(180,80,240,120)}selected other)"},
					  VideoVisualTool::Drag);
		revision = document.CommittedRevision();
		Drag(80, 60, 100, 72);
		ready();
		write("endpoint-rejected", before);
		Require(Texts(document) == before && document.CommittedRevision() == revision && !video->GeometryLinkingError().empty() && !native->IsCapturing(),
				"Linked move endpoint editing changed attached geometry, normalized times, or retained capture");
		before = load({R"({\pos(80,60)\org(70,50)\clip(30,20,160,100)}fresh source)",
					   R"({\pos(200,100)\clip(180,80,240,120)}fresh selected)"},
					  VideoVisualTool::Drag);
		Require(video->GeometryLinkingError().empty(), "Document replacement retained a stale Geometry Linking rejection");
		revision = document.CommittedRevision();
		accepted = video->DebugAcceptedFrameCount();
		Drag(80, 60, 100, 72, false);
		Settled(accepted);
		expected = before;
		replace(expected[0], "\\org(70,50)", "\\org(90,62)");
		replace(expected[0], "\\clip(30,20,160,100)", "\\clip(50,32,180,112)");
		set(expected[0], "pos", "(100,72)");
		replace(expected[1], "\\clip(180,80,240,120)", "\\clip(200,92,260,132)");
		set(expected[1], "pos", "(220,112)");
		video->Seek(1);
		Mouse(L"!LeftUp:", PointAt(100, 72));
		ready();
		write("frame-retirement", expected);
		Require(Texts(document) == expected && document.CommittedRevision() == revision + 1 && !native->IsCapturing() &&
					video->Snapshot().displayed_frame == 1 && video->GeometryLinkingEnabled(),
				"Frame retirement lost the linked draft, reused an old source, or committed the late release again");
		auto const previous_source = video->Snapshot().source_generation;
		video->Close();
		video->Open("visual-tools.y4m", "YUV4MPEG");
		Until([&] { return video->Snapshot().loaded && video->IsCurrentFrameDrawn() && video->Snapshot().source_generation != previous_source; },
			  "Geometry Linking source replacement did not present its new source identity");
		before = load({R"({\pos(80,60)\org(20,30)\clip(10,10,100,80)}new generation)",
					   R"({\pos(200,100)\clip(160,70,240,140)}new generation selected)"},
					  VideoVisualTool::Drag);
		revision = document.CommittedRevision();
		expected = before;
		replace(expected[0], "\\org(20,30)", "\\org(40,42)");
		replace(expected[0], "\\clip(10,10,100,80)", "\\clip(30,22,120,92)");
		set(expected[0], "pos", "(100,72)");
		replace(expected[1], "\\clip(160,70,240,140)", "\\clip(180,82,260,152)");
		set(expected[1], "pos", "(220,112)");
		Drag(80, 60, 100, 72);
		verify_history("new-generation", before, expected, revision);
		Pass("VisualToolsNativeGeometryLinkingRetiresFrameAndRebindsSourceAfterRejection");
		CaptureWindow(*window, "visual-tools-geometry-linking.bmp");
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not retain Geometry Linking independent expected text and lifecycle evidence");
		video->SetVisualTool(VideoVisualTool::None);
		ready();
		if (video->GeometryLinkingEnabled()) video->ToggleGeometryLinking();
		Reset();
	}
	void ShearWorkflow() {
		using Axis = visual_shear::Axis;
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto const family = GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily;
		OpenGLVideoOverlayText renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
										*provider->GetWICImagingFactory(), agi::charset::ConvertW(std::wstring(family.Buffer(), family.Length())));
		auto const font = OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt();
		auto const normal_step = OPT_GET("Tool/Visual/Nudge/Shear Step")->GetDouble();
		auto const large = OPT_GET("Tool/Visual/Nudge/Shear Step Large")->GetDouble();
		auto restore = agi::make_scope_exit([&] {
			video->SetStateChangedCallback({});
			video->SetVisualTool(VideoVisualTool::None);
			OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(font);
			OPT_SET("Tool/Visual/Nudge/Shear Step")->SetDouble(normal_step);
			OPT_SET("Tool/Visual/Nudge/Shear Step Large")->SetDouble(large);
		});
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(12);
		OPT_SET("Tool/Visual/Nudge/Shear Step")->SetDouble(0.025);
		OPT_SET("Tool/Visual/Nudge/Shear Step Large")->SetDouble(0.2);
		WriteScenarioFixture("visual-tools-shear.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,1,2,3,active,{\\pos(150,90)\\org(140,80)\\frx15\\fry25\\frz30\\fscx135\\fscy75\\clip(20,15,290,165)\\fax0.2\\fay-0.1}active Ω\n"
							 "Dialogue: 1,0:00:00.00,0:00:02.00,Default,Hidden text,4,5,6,text,{\\move(80,70,180,100,100,900)\\org(70,60)\\bord2\\fax-0.3\\fay0.15}hidden café{\\i1}tail\n"
							 "Comment: 2,0:00:03.00,0:00:04.00,Default,Hidden drawing,7,8,9,drawing,{\\pos(180,100)\\iclip(10,15,290,165)\\p1\\fax0.45\\fay-0.25}m 0 0 l 20 0 20 10{\\p0}draw\n"
							 "Dialogue: 3,0:00:00.00,0:00:02.00,Default,Sentinel,10,11,12,sentinel,{\\pos(200,140)\\fax0.7\\fay0.9}unselected\n");
		std::ofstream evidence("visual-tools-shear.tsv");
		evidence << "case\trow\trevision\tcommitted\ttext\n";
		auto done = [&] {
			Until([&] { return video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
				  "Shear did not complete its actual Final presentation");
		};
		auto ready = [&] {
			Until([&] {
				auto const state = video->DebugSurfaceSnapshot();
				return video->CanNudgeVisualTool() && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending() &&
					   state.drawn_revision == state.upload_revision && state.drawn_visual_tool_snapshot;
			},
				  "Shear did not expose a matching actually drawn editable baseline");
		};
		auto load = [&](bool active_selected) {
			video->SetVisualTool(VideoVisualTool::None);
			auto const accepted = video->DebugAcceptedFrameCount();
			document.Load("visual-tools-shear.ass");
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Shear fixture could not fold its selected source rows");
			if (!active_selected)
				document.ApplyAutomationSelection({1, 2}, 0);
			video->Seek(0);
			Settled(accepted);
			video->ExecuteContextCommand("video/pan_reset");
			Require(video->SetZoom(2.0), "Shear fixture could not select its actual viewport");
			video->SetVisualTool(VideoVisualTool::Shear);
			ready();
			Require(document.ActiveRow() == 0 && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
					"Shear fixture lost its active anchor or hidden selected source rows");
		};
		auto read = [&] {
			auto const surface = video->DebugSurfaceSnapshot();
			Require(video->IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision &&
						surface.drawn_frame_number == video->Snapshot().displayed_frame && surface.drawn_visual_tool_snapshot,
					"Shear witness does not refer to the current completed native draw");
			ShearDrawWitness witness(renderer);
			surface.drawn_visual_tool_snapshot->Draw(witness);
			return witness;
		};
		auto local_point = [&](Vector2D local) {
			auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
			return Point(bounds.x1 + static_cast<vl::vint>(std::lround(local.X())),
						 bounds.y1 + static_cast<vl::vint>(std::lround(local.Y())));
		};
		auto format = [](double value) {
			std::ostringstream stream;
			stream.imbue(std::locale::classic());
			stream << std::fixed << std::setprecision(3) << value;
			auto result = stream.str();
			while (result.back() == '0') result.pop_back();
			if (result.back() == '.') result.pop_back();
			return result;
		};
		auto set_axis = [&](std::string text, Axis axis, double value) {
			std::string const tag = axis == Axis::X ? "fax" : "fay";
			std::regex const expression("\\\\" + tag + R"([-+]?[0-9]+(?:\.[0-9]+)?)");
			Require(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()) == 1,
					"Shear independent oracle requires exactly one original axis tag");
			text = std::regex_replace(text, expression, "");
			text.insert(text.find('}'), "\\" + tag + format(value));
			return text;
		};
		std::array<double, 3> const xs{0.2, -0.3, 0.45}, ys{-0.1, 0.15, -0.25};
		auto expected_change = [&](std::vector<std::string> source, Axis axis, double delta, std::vector<int> const& selected) {
			for (int row : selected)
				source.at(row) = set_axis(source.at(row), axis, (axis == Axis::X ? xs : ys).at(row) + delta);
			return source;
		};
		auto record = [&](char const *name) {
			int row = 0;
			for (auto const& text : Texts(document))
				evidence << name << '\t' << row++ << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t' << text << '\n';
			evidence.flush();
			Require(static_cast<bool>(evidence), "Could not retain Shear source/history evidence");
		};
		load(false);
		auto const before = Texts(document);
		auto const revision = document.Revision();
		auto const selection = document.SelectedRows();
		auto const plain_source_uploads = video->DebugSurfaceSnapshot().source_upload_count;
		auto drawn = read();
		Require(drawn.labels.size() == 3 && drawn.segments.size() == 8 && drawn.squares.size() == 1 && drawn.circles.size() == 1,
				"Shear omitted its four rails/ticks, two crossed handles or three labels");
		auto const surface = video->DebugSurfaceSnapshot();
		float const sx = static_cast<float>(surface.logical_width) / surface.width;
		float const sy = static_cast<float>(surface.logical_height) / surface.height;
		Vector2D const origin(surface.viewport.x * sx, (surface.height - surface.viewport.y - surface.viewport.height) * sy);
		Vector2D const size(surface.viewport.width * sx, surface.viewport.height * sy);
		Vector2D const margin(std::min(160.f, size.X() / 2), std::min(160.f, size.Y() / 2));
		Vector2D const center = (origin + Vector2D(150, 90) * size / Vector2D(320, 180)).Max(origin + margin).Min(origin + size - margin);
		std::array<Vector2D, 2> const handles{
			(center + Vector2D(16, -100)).Max(origin + 10).Min(origin + size - 10),
			(center + Vector2D(100, -8)).Max(origin + 10).Min(origin + size - 10)};
		Require(drawn.squares.front() == handles[0] && drawn.circles.front() == handles[1] &&
					drawn.segments[0].first == center + Vector2D(-120, -100) && drawn.segments[0].second == center + Vector2D(120, -100) &&
					drawn.segments[1].first == center + Vector2D(100, -120) && drawn.segments[1].second == center + Vector2D(100, 120) &&
					drawn.labels[0].text == "fax 0.2" && drawn.labels[1].text == "fay -0.1" &&
					drawn.labels[2].text == "Arrows: shear   Alt: large step   Ctrl+Home: fax=0   Ctrl+End: fay=0" &&
					drawn.labels[0].x == static_cast<int>(center.X()) - 120 && drawn.labels[0].y == static_cast<int>(center.Y()) - 126 &&
					drawn.labels[1].x == static_cast<int>(center.X()) + 110 && drawn.labels[1].y == static_cast<int>(center.Y()) + 24,
				"Shear actual snapshot differs from independent active-position lever/rail/label geometry");
		auto const primary = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor();
		for (auto const& label : drawn.labels)
			Require(label.style.face.empty() && label.style.size == 12 && !label.style.bold && !label.style.italic &&
						label.style.outline && label.style.colour == primary && label.extent.width > 0 && label.extent.height > 0,
					"Shear label inherited Cross font/style or lost measured glyph content");
		auto const overlay_pixels = video->CaptureRgba();
		video->SetVisualTool(VideoVisualTool::None);
		Tick();
		auto const plain_pixels = video->CaptureRgba();
		Require(overlay_pixels.size() == plain_pixels.size() && overlay_pixels != plain_pixels, "Shear produced no actual native overlay pixels");
		for (auto const& label : drawn.labels) {
			std::size_t changed = 0;
			for (int y = std::max(0, static_cast<int>(label.y / sy)); y < std::min(surface.height, static_cast<int>((label.y + label.extent.height) / sy)); ++y)
				for (int x = std::max(0, static_cast<int>(label.x / sx)); x < std::min(surface.width, static_cast<int>((label.x + label.extent.width) / sx)); ++x) {
					auto const offset = (static_cast<std::size_t>(y) * surface.width + x) * 4;
					if (overlay_pixels[offset] != plain_pixels[offset] || overlay_pixels[offset + 1] != plain_pixels[offset + 1] || overlay_pixels[offset + 2] != plain_pixels[offset + 2])
						++changed;
				}
			Require(changed > 12, "A Shear coordinate/hint label has no independently observed native glyph pixels");
		}
		video->SetVisualTool(VideoVisualTool::Shear);
		ready();
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(24);
		Until([&] { auto const current = read(); return current.labels.size() == 3 && current.labels[0].style.size == 24; },
			  "Shear font option did not replace its actually drawn label snapshot");
		Require(read().labels[0].extent.height > drawn.labels[0].extent.height && video->DebugSurfaceSnapshot().source_upload_count == plain_source_uploads,
				"Shear font change failed to remeasure labels or uploaded the video again");
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(12);
		ready();
		auto const background = local_point(center + Vector2D(-60, 50));
		Mouse(L"!LeftDown:", background);
		Mouse(L"!LeftUp:", background);
		Mouse(L"!LeftDbClick:", background);
		done();
		Require(Texts(document) == before && document.Revision() == revision && document.SelectedRows() == selection &&
					!window->GetNativeWindow()->IsCapturing() && !video->GetDisplayComposition()->GetAssociatedCursor(),
				"Shear background/double-click changed Gac selection, edited position or hid/captured the cursor");
		CaptureWindow(*window, "visual-tools-shear-labels.bmp");
		Pass("VisualToolsNativeShearDrawsOwnedGeometryLabelsAndPixels");

		for (auto axis : {Axis::X, Axis::Y}) {
			bool const active_selected = axis == Axis::X;
			load(active_selected);
			auto const source = Texts(document);
			auto const selected = document.SelectedRows();
			auto const committed = document.CommittedRevision();
			auto const revision_before = document.Revision();
			std::vector<std::string> entries;
			for (auto const& line : document.ReadOnlyFile()->Events) entries.push_back(line.GetEntryData());
			auto current = read();
			auto const handle = axis == Axis::X ? current.squares.front() : current.circles.front();
			auto const start = local_point(handle);
			auto const end = Point(start.x + 32, start.y + 24);
			Mouse(L"!MouseMove:", start);
			Tick();
			Mouse(L"!LeftDown:", start, L",shift,ctrl,alt");
			auto const delivered_start = delivered_pointer;
			Require(window->GetNativeWindow()->IsCapturing() && video->DebugVisualInteractionPending(), "Shear handle did not capture its actual native owner");
			auto accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!MouseMove:", end, L",shift,ctrl,alt");
			auto const delivered_end = delivered_pointer;
			Settled(accepted);
			Require(Texts(document) == source && document.Revision() == revision_before, "Shear live preview mutated committed text/history");
			if (!active_selected) {
				auto const preview = read();
				Require(preview.labels[0].text == "fax 0.2" && preview.labels[1].text == "fay -0.1" &&
							preview.squares == current.squares && preview.circles == current.circles,
						"Shear changed the unselected active line's coefficients or overlay anchor");
			}
			Mouse(L"!LeftUp:", end, L",shift,ctrl,alt");
			done();
			double const delta = static_cast<double>(axis == Axis::X ? delivered_end.x - delivered_start.x : delivered_end.y - delivered_start.y) / 80;
			auto const expected = expected_change(source, axis, delta, selected);
			Require(Texts(document) == expected && document.Revision() == revision_before + 1 && document.CommittedRevision() == committed + 1 &&
						document.SelectedRows() == selected && document.ActiveRow() == 0 && !window->GetNativeWindow()->IsCapturing(),
					"Diagonal modified Shear drag missed per-source axis delta or one discrete history boundary");
			std::size_t row = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				auto const expected_entry = entries[row].substr(0, entries[row].size() - source[row].size()) + expected[row];
				Require(line.GetEntryData() == expected_entry, "Shear changed unrelated metadata, comment, timing or complete ASS text");
				++row;
			}
			record(axis == Axis::X ? "drag_x" : "drag_y_unselected_active");
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == source, "Shear drag Undo did not restore every selected source exactly");
			Settled(accepted);
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Redo() && Texts(document) == expected, "Shear drag Redo did not restore the complete independent result");
			Settled(accepted);
		}
		load(true);
		auto const noop_source = Texts(document);
		auto const noop_revision = document.Revision();
		auto const noop_handle = local_point(read().squares.front());
		Mouse(L"!MouseMove:", noop_handle);
		Tick();
		Mouse(L"!LeftDown:", noop_handle);
		auto accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!MouseMove:", Point(noop_handle.x + 32, noop_handle.y + 20));
		Settled(accepted);
		Mouse(L"!MouseMove:", noop_handle);
		Mouse(L"!LeftUp:", noop_handle);
		done();
		Require(Texts(document) == noop_source && document.Revision() == noop_revision, "Shear return-to-origin normalized source text or created history");
		Pass("VisualToolsNativeShearDragsDistinctHiddenSourcesAndRestoresExactNoop");

		load(true);
		auto const command_source = Texts(document);
		auto const command_revision = document.CommittedRevision();
		video->NudgeVisualTool({1, 0}, false);
		video->NudgeVisualTool({1, 0}, false);
		Require(document.CommittedRevision() == command_revision && Texts(document) == command_source && video->DebugVisualInteractionPending(),
				"Repeated Shear Nudge did not remain a single uncommitted preview");
		Require(video->CanResetVisualShear(Axis::X), "Shear Reset was unavailable during its own Nudge burst");
		video->ResetVisualShear(Axis::X);
		auto const nudged = expected_change(command_source, Axis::X, 0.05, {0, 1, 2});
		Require(Texts(document) == nudged && document.CommittedRevision() == command_revision + 1 && video->DebugVisualInteractionPending(),
				"Shear Reset did not first commit Nudge and wait for its Final draw");
		done();
		auto reset_expected = nudged;
		for (int row = 0; row < 3; ++row) reset_expected[row] = set_axis(reset_expected[row], Axis::X, 0);
		Require(Texts(document) == reset_expected && document.CommittedRevision() == command_revision + 2,
				"Queued Shear Reset did not produce one separate exact history transaction");
		video->ResetVisualShear(Axis::X);
		done();
		Require(Texts(document) == reset_expected && document.CommittedRevision() == command_revision + 2,
				"An exact repeated Shear Reset created another history transaction");
		record("nudge_then_reset_x");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == nudged, "First Shear Undo did not undo only Reset");
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == command_source, "Second Shear Undo did not restore the complete Nudge baseline");
		Settled(accepted);
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == nudged && document.Redo() && Texts(document) == reset_expected,
				"Shear Redo changed Nudge/Reset ordering or values");
		Settled(accepted);
		document.SaveAs("visual-tools-shear-commands.ass");
		SubtitleDocument reopened;
		reopened.Load("visual-tools-shear-commands.ass");
		Require(Texts(reopened) == reset_expected, "Shear saved commands did not reopen with exact complete ASS");
		Pass("VisualToolsNativeShearNudgeResetUseSeparateFinalHistory");

		for (int boundary = 0; boundary < 4; ++boundary) {
			load(true);
			auto const source = Texts(document);
			auto const committed = document.CommittedRevision();
			video->NudgeVisualTool({0, -1}, true);
			video->ResetVisualShear(Axis::Y);
			auto const nudged_y = expected_change(source, Axis::Y, -0.2, {0, 1, 2});
			Require(Texts(document) == nudged_y && video->DebugVisualInteractionPending(), "Shear cancellation fixture did not own an undrawn queued Reset");
			if (boundary == 0)
				video->SetVisualTool(VideoVisualTool::Cross);
			else if (boundary == 1)
				video->Seek(10);
			else if (boundary == 2)
				document.ApplyAutomationSelection({0}, 0);
			else
				document.Load("visual-tools-fixture.ass");
			done();
			if (boundary == 3)
				Require(Texts(document) == original && !document.CanUndo(),
						"Retired Shear Reset wrote stale coefficients into a replacement document");
			else
				Require(Texts(document) == nudged_y && document.CommittedRevision() == committed + 1,
						"Retired Shear Reset crossed a mode, frame or selection owner boundary");
		}
		load(true);
		auto const capture_source = Texts(document);
		auto const capture_handle = local_point(read().squares.front());
		Mouse(L"!MouseMove:", capture_handle);
		Tick();
		Mouse(L"!LeftDown:", capture_handle);
		auto const capture_start = delivered_pointer;
		Mouse(L"!MouseMove:", Point(capture_handle.x + 24, capture_handle.y + 13));
		auto const capture_end = delivered_pointer;
		window->GetNativeWindow()->ReleaseCapture();
		Tick();
		Mouse(L"!LeftUp:", Point(capture_handle.x + 24, capture_handle.y + 13));
		done();
		Require(Texts(document) == expected_change(capture_source, Axis::X, static_cast<double>(capture_end.x - capture_start.x) / 80, {0, 1, 2}) &&
					!window->GetNativeWindow()->IsCapturing(),
				"Shear capture loss lost its final delta or retained native capture");
		load(true);
		auto const stale_handle = local_point(read().circles.front());
		Mouse(L"!MouseMove:", stale_handle);
		Tick();
		Mouse(L"!LeftDown:", stale_handle);
		Mouse(L"!MouseMove:", Point(stale_handle.x + 13, stale_handle.y + 24));
		Require(document.ApplyText(R"({\pos(150,90)\fax0.2\fay-0.1\t(0,500,\fax0.7)}external animated)"),
				"Shear stale-document fixture could not publish its external source");
		auto const external = Texts(document);
		Mouse(L"!LeftUp:", Point(stale_handle.x + 13, stale_handle.y + 24));
		done();
		auto diagnostic = read();
		Require(Texts(document) == external && diagnostic.labels.size() == 1 && diagnostic.squares.empty() && diagnostic.circles.empty() &&
					diagnostic.labels[0].text == "Shear editing requires static shear in the initial override block." &&
					diagnostic.segments.empty() && !video->CanNudgeVisualTool() && !video->CanResetVisualShear(Axis::X) &&
					!window->GetNativeWindow()->IsCapturing(),
				"Animated selected source failed to retire stale Shear draft or replace handles with a diagnostic");
		auto const rejected_revision = document.Revision();
		video->NudgeVisualTool({1, 0}, false);
		video->ResetVisualShear(Axis::Y);
		Mouse(L"!LeftDbClick:", background);
		done();
		Require(Texts(document) == external && document.Revision() == rejected_revision && !video->DebugVisualInteractionPending(),
				"Unsupported animated Shear accepted a partial edit or Cross double-click positioning");
		record("animated_diagnostic");
		CaptureWindow(*window, "visual-tools-shear-diagnostic.bmp");
		Pass("VisualToolsNativeShearRejectsAnimatedSelectionAndRetiresPendingCommands");
		Reset();
	}
	void CrossCoordinatesAndHover() {
		Reset({0, 1, 2, 48});
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		OpenGLVideoOverlayText text_renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
											 *provider->GetWICImagingFactory(), "Verdana");
		auto const old_font_size = OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt();
		auto restore = agi::make_scope_exit([&] {
			video->SetVisualTool(VideoVisualTool::None);
			OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(old_font_size);
		});
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(12);
		std::ofstream geometry("visual-tools-cross-geometry.tsv");
		geometry << "case\tpointer_x\tpointer_y\tcanvas_width\tcanvas_height\tvideo_x\tvideo_y\tvideo_width\tvideo_height\tlabel\tx\ty\twidth\theight\tfont_size\tsource_uploads\toverlay_uploads\n";
		std::ofstream label_diagnostics("visual-tools-cross-label-diagnostics.tsv");
		label_diagnostics << "case\tactual_label\texpected_label\tpointer_x\tpointer_y\tlogical_width\tlogical_height\tphysical_width\tphysical_height\tnative_scale_x\tnative_scale_y\tvideo_x\tvideo_y\tvideo_width\tvideo_height\tscript_width\tscript_height\tscript_x\tscript_y\tshift\tactual_face\tactual_size\texpected_size\tbold\titalic\toutline\tinverted\tr\tg\tb\ta\n"
						  << std::setprecision(10);
		auto number = [](float value, bool fractional) {
			if (!fractional)
				return std::to_string(static_cast<int>(value));
			std::ostringstream stream;
			stream.imbue(std::locale::classic());
			stream << std::fixed << std::setprecision(3) << value;
			auto result = stream.str();
			while (result.back() == '0')
				result.pop_back();
			if (result.back() == '.')
				result.pop_back();
			return result;
		};
		auto read = [&] {
			auto const surface = video->DebugSurfaceSnapshot();
			Require(video->IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision &&
						surface.drawn_frame_number == video->Snapshot().displayed_frame && surface.drawn_visual_tool_snapshot,
					"The Cross witness does not refer to the current completed native draw");
			CrossDrawWitness witness(text_renderer);
			surface.drawn_visual_tool_snapshot->Draw(witness);
			Require(!surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered_pointer.x), static_cast<float>(delivered_pointer.y))),
					"The Cross snapshot exposed a draggable handle");
			return witness;
		};
		auto hover = [&](Point point, bool shift, char const *name, int font_size) {
			auto const previous = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			Mouse(L"!MouseMove:", point, shift ? L",shift" : L"");
			Until([&] {
				auto const state = video->DebugSurfaceSnapshot();
				return state.drawn_revision == state.upload_revision && state.drawn_visual_tool_snapshot &&
					   state.drawn_visual_tool_snapshot != previous;
			},
				  "Cross hover did not reach its new actually drawn snapshot");
			auto const surface = video->DebugSurfaceSnapshot();
			auto witness = read();
			Require(witness.segments.size() == 2 && witness.line_batches == 1 && witness.labels.size() == 1,
					"The actual Cross snapshot omitted its single batched rays or coordinate label");
			auto const px = static_cast<float>(delivered_pointer.x);
			auto const py = static_cast<float>(delivered_pointer.y);
			Require(witness.segments[0].first == Vector2D(0.0f, py) && witness.segments[0].second == Vector2D(static_cast<float>(surface.logical_width), py) &&
						witness.segments[1].first == Vector2D(px, 0.0f) && witness.segments[1].second == Vector2D(px, static_cast<float>(surface.logical_height)),
					"Cross rays did not span the whole logical canvas independently of the video rectangle");
			for (auto const& segment : witness.segments)
				Require(segment.inverted && segment.colour == agi::Color(255, 255, 255) && segment.width == 1,
						"The Cross rays lost their white one-unit invert style");
			float const logical_per_pixel_x = static_cast<float>(surface.logical_width) / surface.width;
			float const logical_per_pixel_y = static_cast<float>(surface.logical_height) / surface.height;
			float const vx = surface.viewport.x * logical_per_pixel_x;
			float const vy = (surface.height - surface.viewport.y - surface.viewport.height) * logical_per_pixel_y;
			float const vw = surface.viewport.width * logical_per_pixel_x;
			float const vh = surface.viewport.height * logical_per_pixel_y;
			float const sx = ((shift ? 2 * vx + vw - px : px) - vx) * 320 / vw;
			float const sy = ((shift ? 2 * vy + vh - py : py) - vy) * 180 / vh;
			auto const& label = witness.labels.front();
			auto const expected = number(sx, vw > 320) + "," + number(sy, vw > 320);
			int script_width = 0, script_height = 0;
			document.ReadOnlyFile()->GetResolution(ScriptResolutionType::PlayRes, script_width, script_height);
			label_diagnostics << name << '\t' << label.text << '\t' << expected << '\t' << px << '\t' << py << '\t'
							  << surface.logical_width << '\t' << surface.logical_height << '\t' << surface.width << '\t' << surface.height << '\t'
							  << surface.scale_x << '\t' << surface.scale_y << '\t' << vx << '\t' << vy << '\t' << vw << '\t' << vh << '\t'
							  << script_width << '\t' << script_height << '\t' << sx << '\t' << sy << '\t' << shift << '\t'
							  << label.style.face << '\t' << label.style.size << '\t' << font_size << '\t' << label.style.bold << '\t'
							  << label.style.italic << '\t' << label.style.outline << '\t' << label.inverted << '\t'
							  << static_cast<int>(label.style.colour.r) << '\t' << static_cast<int>(label.style.colour.g) << '\t'
							  << static_cast<int>(label.style.colour.b) << '\t' << static_cast<int>(label.style.colour.a) << '\n'
							  << std::flush;
			Require(static_cast<bool>(label_diagnostics), "Cannot retain actual and expected Cross label operands");
			Require(script_width == 320 && script_height == 180, "The Cross scene changed its independent script-resolution fixture");
			Require(label.text == expected && !label.inverted && label.style.face == "Verdana" && label.style.size == font_size &&
						label.style.bold && !label.style.italic && label.style.outline && label.style.colour == agi::Color(255, 255, 255),
					"The drawn Cross label disagrees with independent viewport coordinates, Shift mirroring or configured style");
			Require(label.x == (px > surface.logical_width / 2 ? static_cast<int>(px) - label.extent.width - 4 : static_cast<int>(px) + 4) &&
						label.y == (py < surface.logical_height / 2 ? static_cast<int>(py) + 3 : static_cast<int>(py) - label.extent.height - 3),
					"The measured Cross label is not anchored to the intended canvas quadrant");
			geometry << name << '\t' << px << '\t' << py << '\t' << surface.logical_width << '\t' << surface.logical_height << '\t'
					 << vx << '\t' << vy << '\t' << vw << '\t' << vh << '\t' << label.text << '\t' << label.x << '\t' << label.y << '\t'
					 << label.extent.width << '\t' << label.extent.height << '\t' << label.style.size << '\t' << surface.source_upload_count << '\t' << surface.overlay_upload_count << '\n'
					 << std::flush;
			Require(static_cast<bool>(geometry), "Cannot retain Cross input, measurement and viewport evidence");
			return witness;
		};
		Tick();
		auto const plain = video->CaptureRgba();
		auto const baseline = video->DebugSurfaceSnapshot();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const source = video->Snapshot().source_generation;
		auto const accepted = video->DebugAcceptedFrameCount();
		video->SetVisualTool(VideoVisualTool::Cross);
		auto const display_bounds = video->GetDisplayComposition()->GetGlobalBounds();
		auto const point = Point(display_bounds.x1 + 97, display_bounds.y1 + 71);
		auto initial = hover(point, false, "plain", 12);
		auto *hidden_cursor = video->GetDisplayComposition()->GetAssociatedCursor();
		Require(hidden_cursor && !hidden_cursor->IsSystemCursor() && window->GetNativeWindow()->GetWindowCursor() == hidden_cursor,
				"Cross hover did not assign its owned hidden cursor to the actual native host");
		auto const pixels = video->CaptureRgba();
		auto const drawn = video->DebugSurfaceSnapshot();
		Require(pixels.size() == plain.size() && pixels.size() == static_cast<std::size_t>(drawn.width) * drawn.height * 4,
				"Cross pixel evidence does not match the actual surface allocation");
		auto invert_at = [&](double logical_x, double logical_y) {
			int const px = static_cast<int>(std::lround(logical_x * drawn.width / drawn.logical_width));
			int const py = static_cast<int>(std::lround(logical_y * drawn.height / drawn.logical_height));
			bool inverted_pixel = false;
			for (int y = std::max(0, py - 2); y <= std::min(drawn.height - 1, py + 2); ++y)
				for (int x = std::max(0, px - 2); x <= std::min(drawn.width - 1, px + 2); ++x) {
					auto const offset = (static_cast<std::size_t>(y) * drawn.width + x) * 4;
					if (std::abs(static_cast<int>(pixels[offset]) + plain[offset] - 255) <= 1 &&
						std::abs(static_cast<int>(pixels[offset + 1]) + plain[offset + 1] - 255) <= 1 &&
						std::abs(static_cast<int>(pixels[offset + 2]) + plain[offset + 2] - 255) <= 1 &&
						pixels[offset + 3] == plain[offset + 3])
						inverted_pixel = true;
				}
			Require(inverted_pixel, "The actual Cross pixels did not invert the independent full-canvas ray sample");
		};
		invert_at(4, delivered_pointer.y);
		invert_at(drawn.logical_width - 5, delivered_pointer.y);
		invert_at(delivered_pointer.x, 4);
		invert_at(delivered_pointer.x, drawn.logical_height - 5);
		auto const label = initial.labels.front();
		int white_pixels = 0;
		for (int y = std::max(0, static_cast<int>(label.y * drawn.height / drawn.logical_height)); y < std::min(drawn.height, static_cast<int>((label.y + label.extent.height) * drawn.height / drawn.logical_height)); ++y)
			for (int x = std::max(0, static_cast<int>(label.x * drawn.width / drawn.logical_width)); x < std::min(drawn.width, static_cast<int>((label.x + label.extent.width) * drawn.width / drawn.logical_width)); ++x) {
				auto const offset = (static_cast<std::size_t>(y) * drawn.width + x) * 4;
				if (pixels[offset] >= 250 && pixels[offset + 1] >= 250 && pixels[offset + 2] >= 250 &&
					plain[offset] < 200 && plain[offset + 1] < 200 && plain[offset + 2] < 200)
					++white_pixels;
			}
		Require(white_pixels > 12, "The actual Cross coordinate label produced no independent white glyph pixels");
		CaptureWindow(*window, "visual-tools-cross-native-label.bmp");
		std::ofstream rgba("visual-tools-cross-native-label.rgba", std::ios::binary);
		rgba.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		Require(static_cast<bool>(rgba), "Cannot retain actual Cross RGBA pixels");
		auto mirrored = hover(Point(point.x + 11, point.y + 13), true, "shift", 12);
		Require(mirrored.labels.front().text != initial.labels.front().text, "Shift and pointer movement left the coordinate label stale");
		for (auto const& corner : std::array<Point, 3>{Point(display_bounds.x2 - 13, display_bounds.y1 + 17),
													   Point(display_bounds.x1 + 17, display_bounds.y2 - 13), Point(display_bounds.x2 - 13, display_bounds.y2 - 13)})
			hover(corner, false, "corner", 12);
		Mouse(L"!LeftDown:", point);
		Require(!video->DebugVisualInteractionSnapshot().captured && !video->DebugVisualInteractionSnapshot().controller_interacting,
				"Cross mouse-down acquired visual capture or started a drag controller");
		Mouse(L"!MouseMove:", Point(point.x + 28, point.y + 19));
		Mouse(L"!LeftUp:", Point(point.x + 28, point.y + 19));
		Require(Texts(document) == original && document.Revision() == revision && document.SelectedRows() == selected &&
					!document.CanUndo() && !video->DebugVisualInteractionPending() && !window->GetNativeWindow()->IsCapturing(),
				"Cross click or held move changed selection, history, subtitle geometry or retained capture");
		auto const before_resize = hover(point, false, "font_before", 12).labels.front().extent;
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(24);
		Until([&] {
			auto const state = video->DebugSurfaceSnapshot();
			if (state.drawn_revision != state.upload_revision || !state.drawn_visual_tool_snapshot)
				return false;
			auto const witness = read();
			return witness.labels.size() == 1 && witness.labels.front().style.size == 24;
		},
			  "Coordinate font setting did not invalidate the completed Cross snapshot");
		auto const enlarged = read().labels.front();
		Require(enlarged.extent.width > before_resize.width && enlarged.extent.height > before_resize.height,
				"The current coordinate font setting did not remeasure the native label");
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(12);
		hover(Point(point.x + 1, point.y), false, "font_restored", 12);
		std::ofstream timing("visual-tools-cross-hover-timing.tsv");
		timing << "sample\telapsed_ms\tsource_uploads\toverlay_uploads\taccepted_frames\n";
		for (int i = 0; i < 24; ++i) {
			auto const start = Clock::now();
			hover(Point(point.x + 5 + (i % 12) * 3, point.y + 5 + (i % 12) * 2), false, i < 12 ? "cold_hover" : "warm_hover", 12);
			auto const state = video->DebugSurfaceSnapshot();
			timing << i << '\t' << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << '\t'
				   << state.source_upload_count << '\t' << state.overlay_upload_count << '\t' << video->DebugAcceptedFrameCount() << '\n';
		}
		Require(static_cast<bool>(timing) && video->DebugSurfaceSnapshot().source_upload_count == baseline.source_upload_count &&
					video->DebugSurfaceSnapshot().overlay_upload_count == baseline.overlay_upload_count && video->DebugAcceptedFrameCount() == accepted &&
					video->Snapshot().source_generation == source,
				"Cross-only hover uploaded video/subtitles or refreshed the ASS frame");
		video->SetPlaybackStatus({}, true, false);
		auto stop_playback = agi::make_scope_exit([&] { video->SetPlaybackStatus({}, false, false); });
		hover(Point(point.x + 41, point.y + 29), false, "playback_hover", 12);
		Require(document.Revision() == revision && document.SelectedRows() == selected && Texts(document) == original &&
					!document.CanUndo() && !video->DebugVisualInteractionPending() && !window->GetNativeWindow()->IsCapturing() &&
					video->GetDisplayComposition()->GetAssociatedCursor() == hidden_cursor && window->GetNativeWindow()->GetWindowCursor() == hidden_cursor,
				"Playback Cross hover changed document/history/capture or lost its matching native cursor");
		video->SetPlaybackStatus({}, false, false);
		stop_playback.release();
		auto const seek_bounds = video->GetSeekBar()->GetBoundsComposition()->GetGlobalBounds();
		Mouse(L"!MouseMove:", Point((seek_bounds.x1 + seek_bounds.x2) / 2, (seek_bounds.y1 + seek_bounds.y2) / 2));
		Until([&] {
			auto const state = video->DebugSurfaceSnapshot();
			return state.drawn_revision == state.upload_revision && video->IsCurrentFrameDrawn() && !state.drawn_visual_tool_snapshot;
		},
			  "Cross mouse leave retained the coordinate rays or label");
		Require(video->CaptureRgba() == plain, "Cross mouse leave did not restore the exact plain native pixels");
		Require(!video->GetDisplayComposition()->GetAssociatedCursor() && window->GetNativeWindow()->GetWindowCursor() != hidden_cursor,
				"Cross mouse leave retained the hidden cursor on its native owner");
		document.ApplyAutomationSelection({}, -1);
		Tick();
		hover(point, false, "no_active", 12);
		Require(document.ActiveLine() == nullptr && document.SelectedRows().empty(), "Cross hover manufactured a selection without an active subtitle");
		video->ExecuteContextCommand("video/pan_reset");
		OPT_SET("Video/Scroll Action")->SetInt(ZOOM_VIDEO);
		Mouse(L"!MouseMove:", point);
		input->Run(L"!MouseWheelUp:2");
		Tick();
		Mouse(L"!MiddleDown:", point);
		Require(!video->GetDisplayComposition()->GetAssociatedCursor() && window->GetNativeWindow()->GetWindowCursor() != hidden_cursor,
				"Cross hid the cursor while the middle-button pan owner was active");
		Mouse(L"!MouseMove:", Point(point.x + 18, point.y + 9));
		Mouse(L"!MiddleUp:", Point(point.x + 18, point.y + 9));
		Tick();
		auto const transformed = video->DebugSurfaceSnapshot();
		Require(transformed.content_transform.zoom > 1 && transformed.content_transform.pan_x != 0 && transformed.content_transform.pan_y != 0,
				"Cross viewport fixture did not acquire real zoom and pan");
		hover(Point(point.x + 21, point.y + 11), true, "pan_zoom", 12);
		auto const hwnd = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		RECT native_bounds{};
		Require(GetWindowRect(hwnd, &native_bounds) != 0, "Cannot read the native Cross DPI owner");
		auto const old_dpi = GetDpiForWindow(hwnd);
		auto restore_dpi = agi::make_scope_exit([&] { SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(old_dpi, old_dpi), reinterpret_cast<LPARAM>(&native_bounds)); });
		SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(120, 120), reinterpret_cast<LPARAM>(&native_bounds));
		Tick();
		Require(window->GetNativeWindow()->Convert(Point(100, 100)).x.value == 125, "The Cross simulated DPI input conversion did not change");
		hover(PointAt(120, 80), false, "simulated_dpi_120", 12);
		CaptureWindow(*window, "visual-tools-cross-simulated-dpi-120.bmp");
		SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(old_dpi, old_dpi), reinterpret_cast<LPARAM>(&native_bounds));
		restore_dpi.release();
		video->ExecuteContextCommand("video/pan_reset");
		Tick();
		Pass("VisualToolsNativeCrossHoverUsesFullCanvasLabelsAndNativePixels");
		Reset();
	}
	void CrossDoubleClickHistory() {
		WriteScenarioFixture("visual-tools-cross-translation.ass",
							 "Dialogue: 0,0:00:00.00,0:00:02.00,Default,Active,0,0,0,,{\\move(80,60,160,90,100,900)\\org(70,50)\\clip(20,15,290,170)}active moving\n"
							 "Dialogue: 1,0:00:03.00,0:00:04.00,Default,Hidden move,0,0,0,,{\\move(25,35,65,75,0,0)\\org(15,25)\\iclip(25,30,275,165)}hidden moving\n"
							 "Dialogue: 2,0:00:03.00,0:00:04.00,Default,Hidden pos,0,0,0,,{\\pos(130,110)\\org(120,100)\\bord2}hidden static\n"
							 "Dialogue: 3,0:00:00.00,0:00:02.00,Default,Sentinel,0,0,0,,{\\pos(210,130)\\org(200,120)}unselected\n");
		video->SetVisualTool(VideoVisualTool::None);
		auto accepted = video->DebugAcceptedFrameCount();
		document.Load("visual-tools-cross-translation.ass");
		document.ApplyAutomationSelection({0, 1, 2}, 0);
		video->Seek(12);
		Settled(accepted);
		auto const previous_zoom = video->GetZoom();
		auto restore_zoom = agi::make_scope_exit([&] { video->SetZoom(previous_zoom); });
		video->ExecuteContextCommand("video/pan_reset");
		Require(video->SetZoom(2.0), "Cross translation fixture could not select its explicit wide viewport");
		Until([&] {
			auto const drawn = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && drawn.drawn_revision == drawn.upload_revision &&
				   drawn.viewport.width * drawn.logical_width / drawn.width > 320;
		},
			  "Cross translation fixture did not draw its explicit fractional-coordinate viewport");
		auto const before = Texts(document);
		auto const revision = document.Revision();
		auto const committed = document.CommittedRevision();
		auto const selection = document.SelectedRows();
		auto const surface = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		auto const target = PointAt(150, 100);
		video->SetVisualTool(VideoVisualTool::Cross);
		Tick();
		{
			Mouse(L"!MouseMove:", target);
			Until([&] {
				auto const drawn = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && drawn.drawn_revision == drawn.upload_revision && drawn.drawn_visual_tool_snapshot;
			},
				  "Playback rejection fixture did not draw its active Cross baseline");
			auto const *active = document.ActiveLine();
			Require(active && !active->Comment && active->Start.GetMillisecond() <= 480 && active->End.GetMillisecond() > 480 &&
						video->Snapshot().displayed_frame == 12 && document.SelectedRows() == selection && !selection.empty(),
					"Playback rejection fixture does not have a visible active row and selected edit targets");
			auto const interaction = video->DebugVisualInteractionSnapshot();
			auto const can_undo = document.CanUndo(), can_redo = document.CanRedo();
			bool const captured = window->GetNativeWindow()->IsCapturing();
			Require(!captured && !interaction.captured && !interaction.controller_interacting && !video->DebugVisualInteractionPending(),
					"Playback rejection fixture retained an earlier interaction");
			video->SetPlaybackStatus({}, true, false);
			auto stop_playback = agi::make_scope_exit([&] { video->SetPlaybackStatus({}, false, false); });
			auto const denied_target = PointAt(215, 128);
			auto const previous_snapshot = video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
			Mouse(L"!MouseMove:", denied_target);
			Until([&] {
				auto const drawn = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && drawn.drawn_revision == drawn.upload_revision &&
					   drawn.drawn_visual_tool_snapshot && drawn.drawn_visual_tool_snapshot != previous_snapshot;
			},
				  "Playback rejection fixture did not draw the distinct native pointer before edit input");
			auto unchanged = [&] {
				auto const current = video->DebugVisualInteractionSnapshot();
				Require(Texts(document) == before && document.Revision() == revision && document.CommittedRevision() == committed &&
							document.SelectedRows() == selection && document.ActiveRow() == 0 && document.CanUndo() == can_undo &&
							document.CanRedo() == can_redo && current.interaction_id == interaction.interaction_id &&
							current.captured == interaction.captured && current.controller_interacting == interaction.controller_interacting &&
							!video->DebugVisualInteractionPending(),
						"Playback edit input changed text, revisions, selection, history or visual interaction ownership");
			};
			Mouse(L"!LeftDown:", denied_target);
			unchanged();
			Mouse(L"!LeftUp:", denied_target);
			unchanged();
			Mouse(L"!LeftDbClick:", denied_target);
			unchanged();
			Require(window->GetNativeWindow()->IsCapturing() == captured, "Playback rejected edit retained SDK pointer capture after release");
			Until([&] {
				auto const drawn = video->DebugSurfaceSnapshot();
				return video->IsCurrentFrameDrawn() && drawn.drawn_revision == drawn.upload_revision && drawn.drawn_visual_tool_snapshot;
			},
				  "Playback rejected edit did not retain its actual drawn coordinate feedback");
			auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
			OpenGLVideoOverlayText text_renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
												 *provider->GetWICImagingFactory(), "Verdana");
			CrossDrawWitness observed(text_renderer);
			video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot->Draw(observed);
			Require(observed.labels.size() == 1 && observed.segments.size() == 2 &&
						observed.segments[0].first.Y() == static_cast<float>(delivered_pointer.y) &&
						observed.segments[1].first.X() == static_cast<float>(delivered_pointer.x),
					"Playback rejected edit lost the current native pointer label or ray position");
			std::ofstream playback_admission("visual-tools-cross-playback-admission.tsv");
			playback_admission << "revision\tcommitted_revision\tinteraction_id\tpointer_x\tpointer_y\tlabel\tcan_undo\tcan_redo\tcaptured\n"
							   << document.Revision() << '\t' << document.CommittedRevision() << '\t' << interaction.interaction_id << '\t'
							   << delivered_pointer.x << '\t' << delivered_pointer.y << '\t' << observed.labels.front().text << '\t'
							   << document.CanUndo() << '\t' << document.CanRedo() << '\t' << window->GetNativeWindow()->IsCapturing() << '\n';
			Require(static_cast<bool>(playback_admission), "Cannot retain playback edit rejection evidence");
			video->SetPlaybackStatus({}, false, false);
			stop_playback.release();
		}
		bool final_checked = false;
		auto clear_callback = agi::make_scope_exit([&] { video->SetStateChangedCallback({}); });
		auto const frame_revision = video->Snapshot().frame_revision;
		video->SetStateChangedCallback([&] {
			if (final_checked || document.CommittedRevision() != committed + 1 || video->Snapshot().frame_revision <= frame_revision)
				return;
			final_checked = true;
			auto const pending = video->DebugVisualInteractionSnapshot();
			auto const upload = video->DebugSurfaceSnapshot();
			auto const text = Texts(document);
			Require(video->DebugVisualInteractionPending() && !pending.controller_interacting && !pending.captured &&
						pending.interaction_id != 0 && upload.drawn_revision != upload.upload_revision,
					"Cross Final callback did not observe an actually undrawn discrete edit");
			Mouse(L"!LeftDbClick:", PointAt(250, 140));
			auto const after = video->DebugVisualInteractionSnapshot();
			Require(Texts(document) == text && document.CommittedRevision() == committed + 1 &&
						after.interaction_id == pending.interaction_id && !after.controller_interacting && !after.captured,
					"A late Cross double-click edited the subtitle or replaced the pending Final owner");
			std::ofstream admission("visual-tools-cross-final-admission.tsv");
			admission << "interaction_id\tcommitted_revision\tupload_revision\tdrawn_revision\n"
					  << pending.interaction_id << '\t'
					  << document.CommittedRevision() << '\t' << upload.upload_revision << '\t' << upload.drawn_revision << '\n';
			Require(static_cast<bool>(admission), "Cannot retain the Cross Final admission evidence");
		});
		Mouse(L"!MouseMove:", target);
		Until([&] {
			auto const state = video->DebugSurfaceSnapshot();
			return state.drawn_revision == state.upload_revision && state.drawn_visual_tool_snapshot;
		},
			  "The Cross double-click fixture did not first draw its native hover snapshot");
		auto const pointer = delivered_pointer;
		Mouse(L"!LeftDbClick:", target, L",shift");
		Until([&] { return final_checked && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
			  "Cross double-click did not commit, reject the pending-Final event and present its final frame");
		video->SetStateChangedCallback({});
		clear_callback.release();
		double const x = (pointer.x * static_cast<double>(surface.width) / area.Width() - surface.viewport.x) * 320 / surface.viewport.width;
		double const y = (pointer.y * static_cast<double>(surface.height) / area.Height() - (surface.height - surface.viewport.y - surface.viewport.height)) * 180 / surface.viewport.height;
		double const dx = x - 80, dy = y - 60;
		auto const result = Texts(document);
		std::ofstream translation_geometry("visual-tools-cross-translation-geometry.tsv");
		translation_geometry << "logical_width\tphysical_width\tviewport_width\tlogical_video_width\tpointer_x\tpointer_y\tscript_x\tscript_y\tdelta_x\tdelta_y\n"
							 << std::setprecision(10) << surface.logical_width << '\t' << surface.width << '\t' << surface.viewport.width << '\t'
							 << surface.viewport.width * surface.logical_width / surface.width << '\t' << pointer.x << '\t' << pointer.y << '\t'
							 << x << '\t' << y << '\t' << dx << '\t' << dy << '\n';
		for (auto const& text : result)
			translation_geometry << text << '\n';
		translation_geometry.flush();
		Require(static_cast<bool>(translation_geometry), "Cannot retain Cross translation precision and serialized-row evidence");
		Near(Tag(result[0], "move"), {x, y, 160 + dx, 90 + dy, 100, 900}, 0.002, "Cross active move-start translation");
		Near(Tag(result[0], "org"), {70 + dx, 50 + dy}, 0.002, "Cross active origin");
		Near(Tag(result[1], "move"), {25 + dx, 35 + dy, 65 + dx, 75 + dy}, 0.002, "Cross hidden zero-time motion");
		Near(Tag(result[1], "org"), {15 + dx, 25 + dy}, 0.002, "Cross hidden moving origin");
		Near(Tag(result[2], "pos"), {130 + dx, 110 + dy}, 0.002, "Cross hidden static position");
		Near(Tag(result[2], "org"), {120 + dx, 100 + dy}, 0.002, "Cross hidden static origin");
		Near(Tag(result[0], "clip"), {20, 15, 290, 170}, 0, "Cross unchanged clip");
		Near(Tag(result[1], "iclip"), {25, 30, 275, 165}, 0, "Cross unchanged inverse clip");
		auto without_geometry = [](std::string const& text) {
			return std::regex_replace(std::regex_replace(std::regex_replace(text, std::regex(R"(\\move\([^)]*\))"), "<move>"),
														 std::regex(R"(\\pos\([^)]*\))"), "<pos>"),
									  std::regex(R"(\\org\([^)]*\))"), "<org>");
		};
		Require(without_geometry(result[0]) == R"({\clip(20,15,290,170)<move><org>}active moving)" &&
					without_geometry(result[1]) == R"({\iclip(25,30,275,165)<move><org>}hidden moving)" &&
					without_geometry(result[2]) == R"({\bord2<pos><org>}hidden static)" && result[3] == before[3],
				"Cross translation changed unrelated ASS tags, unselected text or exact override normalization");
		Require(document.Revision() == revision + 1 && document.CommittedRevision() == committed + 1 &&
					document.SelectedRows() == selection && document.ActiveRow() == 0 && !window->GetNativeWindow()->IsCapturing(),
				"Cross double-click changed selection, captured pointer or produced more than one transaction");
		int row = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			Require(line.Layer == row && line.Start.GetMillisecond() == (row == 1 || row == 2 ? 3000 : 0) &&
						line.End.GetMillisecond() == (row == 1 || row == 2 ? 4000 : 2000),
					"Cross translation modified row identity, layer or hidden timing");
			++row;
		}
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		OpenGLVideoOverlayText text_renderer(*provider->GetDirectWriteFactory(), *provider->GetDirect2DFactory(),
											 *provider->GetWICImagingFactory(), "Verdana");
		Mouse(L"!MouseMove:", target);
		Until([&] {
			auto const drawn = video->DebugSurfaceSnapshot();
			return drawn.drawn_revision == drawn.upload_revision && drawn.drawn_visual_tool_snapshot;
		},
			  "Cross history fixture did not first draw its parked native pointer");
		auto const parked = delivered_pointer;
		auto witness = [&] {
			auto const drawn = video->DebugSurfaceSnapshot();
			Require(drawn.drawn_revision == drawn.upload_revision && drawn.drawn_visual_tool_snapshot && video->IsCurrentFrameDrawn(),
					"History reset lost Cross feedback while the native pointer remained parked");
			CrossDrawWitness observed(text_renderer);
			drawn.drawn_visual_tool_snapshot->Draw(observed);
			Require(observed.labels.size() == 1 && observed.segments.size() == 2 &&
						observed.segments[0].first.Y() == static_cast<float>(parked.y) && observed.segments[1].first.X() == static_cast<float>(parked.x),
					"Cross history feedback no longer represents the last native pointer");
			auto *cursor = video->GetDisplayComposition()->GetAssociatedCursor();
			Require(cursor && !cursor->IsSystemCursor() && window->GetNativeWindow()->GetWindowCursor() == cursor,
					"Cross history feedback and native hidden cursor have different owners");
			return observed.labels.front();
		};
		auto const parked_label = witness();
		auto const parked_events = pointer_event_count;
		auto require_parked = [&] {
			auto const label = witness();
			Require(pointer_event_count == parked_events && label.text == parked_label.text && label.x == parked_label.x &&
						label.y == parked_label.y && label.extent == parked_label.extent,
					"Undo/Redo changed the Cross coordinate label without a new native pointer event");
		};
		document.SaveAs("visual-tools-cross-translation-output.ass");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Undo() && Texts(document) == before && !document.CanUndo() && document.SelectedRows() == selection && document.ActiveRow() == 0,
				"Cross Undo did not restore exact active, hidden and unselected rows in one boundary");
		Settled(accepted);
		require_parked();
		accepted = video->DebugAcceptedFrameCount();
		Require(document.Redo() && Texts(document) == result && !document.CanRedo() && !document.IsModified() && document.SelectedRows() == selection,
				"Cross Redo did not restore the complete saved discrete edit and selection");
		Settled(accepted);
		require_parked();
		CaptureWindow(*window, "visual-tools-cross-translation.bmp");
		Pass("VisualToolsNativeCrossDoubleClickTranslatesHiddenRowsAndExactHistory");
		Pass("VisualToolsNativeCrossRejectsLateDoubleClickBeforeFinalDraw");
		Reset();
	}
	void TextMeasurementAndDrawing() {
		std::ofstream geometry("visual-tools-text-geometry.tsv");
		geometry << "owner\tstep\tsimulated_dpi\tactual_os_dpi\twidth\theight\tlogical_width\tlogical_height\tscale_x\tscale_y\tlabel\tmeasured_width\tmeasured_height\tchanged_pixels\tfill_pixels\toutline_pixels\n";
		std::ofstream layout_evidence("visual-tools-text-layout.tsv");
		layout_evidence << "owner\tstep\tnative_window\trequested_dpi\tactual_os_dpi\tnative_client_width\tnative_client_height\tconverted_100_x\tconverted_100_y\tarea_x1\tarea_y1\tarea_x2\tarea_y2\tcached_x1\tcached_y1\tcached_x2\tcached_y2\tcontainer_x1\tcontainer_y1\tcontainer_x2\tcontainer_y2\tphysical_width\tphysical_height\tlogical_width\tlogical_height\tscale_x\tscale_y\tvisible\topening\tframe\tupload_revision\tdrawn_revision\n";
		std::ofstream dpi_evidence("visual-tools-text-dpi-injection.tsv");
		dpi_evidence << "owner\tstep\tnative_window\trender_target\tinjected_dpi\tactual_os_dpi\ttarget_dpi_x\ttarget_dpi_y\ttarget_pixel_width\ttarget_pixel_height\ttarget_logical_width\ttarget_logical_height\tnative_client_width\tnative_client_height\tconverted_100_x\tconverted_100_y\n";
		std::optional<std::array<VideoOverlayTextExtent, 5>> baseline_extents;
		std::optional<std::vector<unsigned char>> baseline_pixels;
		int baseline_width = 0, baseline_height = 0;
		for (int owner = 0; owner < 2; ++owner) {
			auto text_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			text_window->SetClientSize(Size(600, 420));
			auto *area = new GuiBoundsComposition;
			area->SetAlignmentToParent(Margin(0, 0, 0, 0));
			text_window->GetContainerComposition()->AddChild(area);
			std::exception_ptr text_failure;
			auto surface = std::make_unique<CompositedVideoSurface>(*text_window, *area, [&](std::exception_ptr const& error) { if (!text_failure) text_failure = error; }, requested_backend);
			VideoFrame frame{.data = std::vector<unsigned char>(640 * 480 * 4, 64), .width = 640, .height = 480, .pitch = 640 * 4, .flipped = false};
			for (std::size_t alpha = 3; alpha < frame.data.size(); alpha += 4)
				frame.data[alpha] = 255;
			surface->Present(MakeSourceFrameView(frame), owner);
			surface->SetFitViewport(true);
			text_window->ShowDeactivated();
			text_window->ForceCalculateSizeImmediately();
			auto const hwnd = windows::GetWindowsForm(text_window->GetNativeWindow())->GetWindowHandle();
			RECT bounds{};
			Require(GetWindowRect(hwnd, &bounds) != 0, "Cannot read the owned text test window");
			auto *d2d_provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
			Microsoft::WRL::ComPtr<ID2D1RenderTarget> injected_target;
			int injected_dpi = 0;
			auto check_text = [&] {
				FlushOwnedWindowTasks(*text_window);
				text_window->ForceCalculateSizeImmediately();
				if (text_failure)
					std::rethrow_exception(text_failure);
				Require(!surface->DebugSnapshot().failed, "The text test composited surface failed");
				if (injected_target) {
					auto *current_target = d2d_provider->GetNativeWindowDirect2DRenderTarget(text_window->GetNativeWindow());
					Require(current_target == injected_target.Get(), "The simulated text DPI target was recreated after its single injection");
					float target_dpi_x = 0, target_dpi_y = 0;
					current_target->GetDpi(&target_dpi_x, &target_dpi_y);
					Require(target_dpi_x == injected_dpi && target_dpi_y == injected_dpi,
							"The simulated text DPI target changed after its single injection");
				}
			};
			auto drawn = [&](std::shared_ptr<IsolatedTextOverlay> const& expected, std::uint64_t previous) {
				check_text();
				auto const state = surface->DebugSnapshot();
				return surface->DebugInteropRenderCount() > previous && state.visible &&
					   state.drawn_revision == state.upload_revision && state.drawn_frame_number == owner &&
					   state.drawn_visual_tool_snapshot == expected;
			};
			std::array<int, 5> const dpi_steps{96, 120, 96, 120, 96};
			for (std::size_t step = 0; step < dpi_steps.size(); ++step) {
				int const dpi = dpi_steps[step];
				auto previous = surface->DebugInteropRenderCount();
				injected_target.Reset();
				SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&bounds));
				check_text();
				injected_target = d2d_provider->GetNativeWindowDirect2DRenderTarget(text_window->GetNativeWindow());
				Require(static_cast<bool>(injected_target), "The owned text window has no D2D target for its simulated DPI");
				injected_dpi = dpi;
				injected_target->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
				float target_dpi_x = 0, target_dpi_y = 0;
				injected_target->GetDpi(&target_dpi_x, &target_dpi_y);
				auto const target_pixels = injected_target->GetPixelSize();
				auto const target_logical = injected_target->GetSize();
				auto const injected_native_client = text_window->GetNativeWindow()->GetClientSize();
				auto const injected_conversion = text_window->GetNativeWindow()->Convert(Point(100, 100));
				dpi_evidence << owner << '\t' << step << '\t' << reinterpret_cast<std::uintptr_t>(hwnd) << '\t'
							 << reinterpret_cast<std::uintptr_t>(injected_target.Get()) << '\t' << dpi << '\t' << GetDpiForWindow(hwnd) << '\t'
							 << target_dpi_x << '\t' << target_dpi_y << '\t' << target_pixels.width << '\t' << target_pixels.height << '\t'
							 << target_logical.width << '\t' << target_logical.height << '\t'
							 << injected_native_client.x.value << '\t' << injected_native_client.y.value << '\t'
							 << injected_conversion.x.value << '\t' << injected_conversion.y.value << '\n'
							 << std::flush;
				Require(static_cast<bool>(dpi_evidence), "Cannot retain the simulated text DPI injection evidence");
				Require(target_dpi_x == dpi && target_dpi_y == dpi &&
							injected_conversion.x.value * 96 == 100 * dpi && injected_conversion.y.value * 96 == 100 * dpi,
						"The simulated native notification and explicit D2D target DPI do not agree");
				surface->Present(MakeSourceFrameView(frame), owner);
				Until([&] { return drawn({}, previous); }, "The text fixture did not draw its plain frame after the DPI transition");
				auto const state = surface->DebugSnapshot();
				double const scale = dpi / 96.0;
				auto const native_client = text_window->GetNativeWindow()->GetClientSize();
				auto const conversion = text_window->GetNativeWindow()->Convert(Point(100, 100));
				auto const area_bounds = area->GetGlobalBounds();
				auto const cached_area = area->GetCachedClientArea();
				auto const container_bounds = text_window->GetContainerComposition()->GetGlobalBounds();
				layout_evidence << owner << '\t' << step << '\t' << reinterpret_cast<std::uintptr_t>(hwnd) << '\t'
								<< dpi << '\t' << GetDpiForWindow(hwnd) << '\t' << native_client.x.value << '\t' << native_client.y.value << '\t'
								<< conversion.x.value << '\t' << conversion.y.value << '\t'
								<< area_bounds.x1 << '\t' << area_bounds.y1 << '\t' << area_bounds.x2 << '\t' << area_bounds.y2 << '\t'
								<< cached_area.x1 << '\t' << cached_area.y1 << '\t' << cached_area.x2 << '\t' << cached_area.y2 << '\t'
								<< container_bounds.x1 << '\t' << container_bounds.y1 << '\t' << container_bounds.x2 << '\t' << container_bounds.y2 << '\t'
								<< state.width << '\t' << state.height << '\t' << state.logical_width << '\t' << state.logical_height << '\t'
								<< state.scale_x << '\t' << state.scale_y << '\t' << state.visible << '\t' << text_window->GetOpening() << '\t'
								<< state.drawn_frame_number << '\t' << state.upload_revision << '\t' << state.drawn_revision << '\n'
								<< std::flush;
				Require(static_cast<bool>(layout_evidence), "Cannot retain the native text fixture layout evidence");
				std::ostringstream layout_failure;
				layout_failure << "The text fixture did not acquire its intended logical allocation and native DPI: owner=" << owner << " step=" << step
							   << " requested_dpi=" << dpi << " actual_os_dpi=" << GetDpiForWindow(hwnd)
							   << " native_client=" << native_client.x.value << ',' << native_client.y.value
							   << " converted_100=" << conversion.x.value << ',' << conversion.y.value
							   << " area=" << area_bounds.x1 << ',' << area_bounds.y1 << ',' << area_bounds.x2 << ',' << area_bounds.y2
							   << " cached=" << cached_area.x1 << ',' << cached_area.y1 << ',' << cached_area.x2 << ',' << cached_area.y2
							   << " container=" << container_bounds.x1 << ',' << container_bounds.y1 << ',' << container_bounds.x2 << ',' << container_bounds.y2
							   << " physical=" << state.width << ',' << state.height << " logical=" << state.logical_width << ',' << state.logical_height
							   << " scale=" << state.scale_x << ',' << state.scale_y;
				Require(state.scale_x == scale && state.scale_y == scale &&
							state.logical_width >= 420 && state.logical_height >= 300,
						layout_failure.str());
				auto const plain = surface->CaptureRgba();
				Require(plain.size() == static_cast<std::size_t>(state.width) * state.height * 4, "Text baseline readback has the wrong dimensions");
				auto outlined = std::make_shared<IsolatedTextOverlay>(true);
				previous = surface->DebugInteropRenderCount();
				surface->SetVisualToolSnapshot(outlined);
				Until([&] { return drawn(outlined, previous); }, "The text overlay did not reach its matching actually drawn snapshot");
				auto const pixels = surface->CaptureRgba();
				Require(outlined->draw_count > 0 && pixels.size() == plain.size(), "The text overlay did not complete drawing");
				auto const stem = "visual-tools-text-owner-" + std::to_string(owner) + "-step-" + std::to_string(step);
				CaptureWindow(*text_window, stem + ".bmp");
				Require(drawn(outlined, previous), "Text capture changed the actual video frame or overlay snapshot identity");
				auto save_pixels = [&](char const *suffix, std::vector<unsigned char> const& data) {
					std::ofstream rgba(stem + suffix, std::ios::binary);
					rgba.write(reinterpret_cast<char const *>(data.data()), static_cast<std::streamsize>(data.size()));
					Require(static_cast<bool>(rgba), "Cannot retain native text pixel evidence");
				};
				save_pixels("-plain.rgba", plain);
				save_pixels("-outlined.rgba", pixels);
				auto unoutlined = std::make_shared<IsolatedTextOverlay>(false);
				previous = surface->DebugInteropRenderCount();
				surface->SetVisualToolSnapshot(unoutlined);
				Until([&] { return drawn(unoutlined, previous); }, "The outline-free text snapshot did not finish drawing");
				auto const no_outline = surface->CaptureRgba();
				save_pixels("-no-outline.rgba", no_outline);
				Require(no_outline.size() == plain.size() && outlined->measured == unoutlined->measured,
						"Text outline changed logical measurement or target dimensions");
				Require(outlined->empty == VideoOverlayTextExtent(0, 0) &&
							outlined->trailing.width > outlined->measured[1].width &&
							outlined->trailing.height == outlined->measured[1].height &&
							outlined->measured[0].height > outlined->single_line.height,
						"The Gac text adapter lost empty, trailing-space or multiline measurement semantics");
				if (baseline_extents)
					Require(outlined->measured == *baseline_extents, "Text logical extents drifted across native DPI or surface recreation");
				else
					baseline_extents = outlined->measured;
				auto pixel_offset = [&](int x, int y) { return (static_cast<std::size_t>(y) * state.width + x) * 4; };
				for (std::size_t label_index = 0; label_index < outlined->labels.size(); ++label_index) {
					auto const& label = outlined->labels[label_index];
					auto const extent = outlined->measured[label_index];
					Require(extent.width > 0 && extent.width < 280 && extent.height > 0 && extent.height < 65,
							"The native text measurement escaped its independently allocated logical label region");
					int const left = static_cast<int>(std::floor((label.x - 4) * state.width / state.logical_width));
					int const top = static_cast<int>(std::floor((label.y - 4) * state.height / state.logical_height));
					int const right = static_cast<int>(std::ceil((label.x + extent.width + 4) * state.width / state.logical_width));
					int const bottom = static_cast<int>(std::ceil((label.y + extent.height + 4) * state.height / state.logical_height));
					Require(left >= 0 && top >= 0 && right <= state.width && bottom <= state.height,
							"The measured text region is clipped by the native surface");
					int const second_line = static_cast<int>(std::floor((label.y + outlined->single_line.height) * state.height / state.logical_height));
					std::size_t changed = 0, fill = 0, outline = 0, lower_line_pixels = 0;
					for (int y = top; y < bottom; ++y)
						for (int x = left; x < right; ++x) {
							auto const offset = pixel_offset(x, y);
							Require(pixels[offset + 3] == plain[offset + 3], "Text drawing changed the composited pass alpha channel");
							if (!std::equal(pixels.begin() + offset, pixels.begin() + offset + 3, plain.begin() + offset)) {
								++changed;
								if (y >= second_line)
									++lower_line_pixels;
							}
							if (label_index == 4) {
								if (pixels[offset] > plain[offset] + 30 && pixels[offset + 1] < plain[offset + 1]) {
									Require(pixels[offset] <= (plain[offset] + label.style.colour.r) / 2 + 2, "The default-face text ignored ASS half opacity");
									++fill;
								}
							}
							else if (std::abs(static_cast<int>(pixels[offset]) - label.style.colour.r) <= 3 &&
									 std::abs(static_cast<int>(pixels[offset + 1]) - label.style.colour.g) <= 3 &&
									 std::abs(static_cast<int>(pixels[offset + 2]) - label.style.colour.b) <= 3)
								++fill;
							if (label_index == 2 && pixels[offset] + 8 < no_outline[offset] &&
								pixels[offset + 1] + 8 < no_outline[offset + 1] && pixels[offset + 2] + 8 < no_outline[offset + 2])
								++outline;
						}
					geometry << owner << '\t' << step << '\t' << dpi << '\t' << GetDpiForWindow(hwnd) << '\t'
							 << state.width << '\t' << state.height << '\t' << state.logical_width << '\t' << state.logical_height << '\t'
							 << state.scale_x << '\t' << state.scale_y << '\t' << label.name << '\t' << extent.width << '\t' << extent.height << '\t'
							 << changed << '\t' << fill << '\t' << outline << '\n'
							 << std::flush;
					if (label_index == 3)
						Require(changed == 0, "Fully transparent text or its outline changed native video pixels");
					else
						Require(changed > 30 && fill > 20, "A measured text label did not produce its expected native colour pixels");
					if (label_index == 2)
						Require(outline > 20, "The optional black text outline did not contribute native pixels");
					if (label_index == 0)
						Require(lower_line_pixels > 20, "The localized multiline label did not render its second shaped line");
				}
				for (int rectangle = 0; rectangle < 2; ++rectangle) {
					auto const offset = pixel_offset(static_cast<int>(375 * state.width / state.logical_width),
													 static_cast<int>((43 + rectangle * 70) * state.height / state.logical_height));
					std::array<unsigned char, 3> const expected = rectangle == 0
																	  ? std::array<unsigned char, 3>{30, 240, 30}
																	  : std::array<unsigned char, 3>{240, 240, 30};
					Require(std::equal(expected.begin(), expected.end(), pixels.begin() + offset) &&
								std::equal(expected.begin(), expected.end(), no_outline.begin() + offset),
							"Text rendering disturbed a shape drawn before or after the labels");
				}
				if (dpi == 96) {
					if (baseline_pixels)
						Require(state.width == baseline_width && state.height == baseline_height && pixels == *baseline_pixels,
								"Repeated DPI resets or context recreation changed the same text and video pixels");
					else {
						baseline_width = state.width;
						baseline_height = state.height;
						baseline_pixels = pixels;
					}
				}
				Require(drawn(unoutlined, previous), "Text pixel validation changed the actual video frame or overlay snapshot identity");
			}
			injected_target.Reset();
			surface.reset();
			text_window->Close();
			text_window.reset();
			Tick();
		}
		geometry.close();
		layout_evidence.close();
		dpi_evidence.close();
		Require(static_cast<bool>(geometry), "Cannot retain native text measurement and pixel geometry");
		Require(static_cast<bool>(layout_evidence), "Cannot retain native text layout history");
		Require(static_cast<bool>(dpi_evidence), "Cannot retain simulated native and D2D text DPI history");
		Pass("VisualToolsNativeTextMeasuresAndDrawsStylesAtSimulatedFractionalDpi");
		Pass("VisualToolsNativeTextRecreatesSurfaceWithoutMetricOrPixelDrift");
	}
	void TransformAndDpi() {
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		OPT_SET("Video/Scroll Action")->SetInt(ZOOM_VIDEO);
		auto const center = PointAt(160, 90);
		Mouse(L"!MouseMove:", center);
		input->Run(L"!MouseWheelUp:2");
		Tick();
		Require(video->DebugSurfaceSnapshot().content_transform.zoom > 1, "Video wheel did not zoom actual content");
		Mouse(L"!MiddleDown:", center);
		Mouse(L"!MouseMove:", Point(center.x + 16, center.y + 8));
		Mouse(L"!MiddleUp:", Point(center.x + 16, center.y + 8));
		Tick();
		auto transformed = video->DebugSurfaceSnapshot();
		Require(transformed.content_transform.pan_x != 0 && transformed.content_transform.pan_y != 0, "Native middle drag did not pan the actual viewport");
		auto hwnd = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		RECT bounds{};
		Require(GetWindowRect(hwnd, &bounds) != 0, "Cannot read the owned DPI test window");
		auto const old_dpi = GetDpiForWindow(hwnd);
		auto restore = agi::make_scope_exit([&] { SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(old_dpi, old_dpi), reinterpret_cast<LPARAM>(&bounds)); });
		TraceState("before-dpi", delivered_pointer);
		SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(120, 120), reinterpret_cast<LPARAM>(&bounds));
		Tick();
		auto const conversion = window->GetNativeWindow()->Convert(Point(100, 100));
		Require(conversion.x.value == 125 && conversion.y.value == 125, "Simulated fractional-DPI notification did not affect native coordinate conversion");
		TraceState("after-dpi", delivered_pointer);
		auto const accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(80, 60, 96, 68);
		Settled(accepted);
		Near(Tag(document.ActiveText(), "pos"), {80 + delta[0], 60 + delta[1]}, 0.002, "Pan/zoom/fractional-DPI drag");
		CaptureWindow(*window, "visual-tools-simulated-dpi-120.bmp");
		auto const state = video->DebugSurfaceSnapshot();
		std::ofstream geometry("visual-tools-simulated-dpi-120.json");
		geometry << R"({"simulated_native_dpi":120,"actual_os_dpi":)" << GetDpiForWindow(hwnd)
				 << ",\"surface\":[" << state.width << ',' << state.height << "],\"scale\":[" << state.scale_x << ',' << state.scale_y
				 << "],\"pan\":[" << state.content_transform.pan_x << ',' << state.content_transform.pan_y << "],\"zoom\":" << state.content_transform.zoom << "}\n";
		Require(static_cast<bool>(geometry), "Cannot write simulated-DPI evidence");
		SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(old_dpi, old_dpi), reinterpret_cast<LPARAM>(&bounds));
		restore.release();
		video->ExecuteContextCommand("video/pan_reset");
		Tick();
		Pass("VisualToolsPanZoomAndSimulatedFractionalDpiKeepHitTestingAligned");
	}
	void ReturnToOrigin() {
		auto const normalized = std::string(R"({\org(70,50)\clip(30,20,280,160)\pos(80,60)}mixed position)");
		for (int scenario = 0; scenario < 3; ++scenario) {
			auto const mode = scenario < 2 ? VideoVisualTool::Drag : VideoVisualTool::RectClip;
			Reset({0});
			bool const prepared = scenario == 1;
			if (prepared) {
				auto const accepted = video->DebugAcceptedFrameCount();
				Require(document.ApplyText(normalized), "Could not prepare the canonical position-last empty-draft scenario");
				Settled(accepted);
			}
			auto const baseline_text = Texts(document);
			video->SetVisualTool(mode);
			Tick();
			auto const baseline = video->CaptureFrameRgba().rgba;
			auto const revision = document.Revision();
			auto accepted = video->DebugAcceptedFrameCount();
			auto const start = mode == VideoVisualTool::Drag ? PointAt(80, 60) : PointAt(30, 20);
			auto const moved = mode == VideoVisualTool::Drag ? PointAt(104, 72) : PointAt(120, 100);
			auto const *name = scenario == 0 ? "drag-normalization" : scenario == 1 ? "drag-canonical"
																					: "clip";
			Mouse(L"!MouseMove:", start);
			Mouse(L"!LeftDown:", start);
			Mouse(L"!MouseMove:", moved);
			Settled(accepted);
			Require(window->GetNativeWindow()->IsCapturing() && document.Revision() == revision && document.CanUndo() == prepared && Texts(document) == baseline_text,
					"Moving away from the origin committed or prematurely ended the preview");
			Require(video->CaptureFrameRgba().rgba != baseline, "Moving away did not change real subtitle pixels before the return-to-origin test");
			CaptureWindow(*window, std::string("visual-tools-return-") + name + "-away.bmp");
			accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!MouseMove:", start);
			Settled(accepted);
			Require(video->CaptureFrameRgba().rgba == baseline, "Returning an active pointer to its origin left stale subtitle preview pixels");
			Require(window->GetNativeWindow()->IsCapturing() && document.Revision() == revision && document.CanUndo() == prepared && Texts(document) == baseline_text,
					"Restoring the origin mutated the document/history or lost the active pointer");
			CaptureWindow(*window, std::string("visual-tools-return-") + name + "-restored.bmp");
			accepted = video->DebugAcceptedFrameCount();
			Mouse(L"!LeftUp:", start);
			Settled(accepted);
			Require(!window->GetNativeWindow()->IsCapturing(), "Releasing a restored gesture retained native capture");
			if (scenario == 0) {
				Require(document.Revision() == revision + 1 && document.ActiveText() == normalized,
						"Mixed-tag return did not preserve the existing override-normalization behavior");
				Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "One Undo did not restore the exact pre-normalization mixed-tag text");
				Pass("VisualToolsMixedTagReturnPreservesNormalizationAndExactUndo");
			}
			else {
				Require(document.Revision() == revision && document.CanUndo() == prepared && Texts(document) == baseline_text,
						"Releasing a genuinely empty visual draft introduced a history entry");
				if (prepared)
					Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "The canonical no-op gesture added history above its one preparation transaction");
			}
		}
		Pass("VisualToolsReturnToOriginRestoresLivePreviewWithoutHistory");
	}
	void Retirement() {
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		auto accepted = video->DebugAcceptedFrameCount();
		auto const capture_delta = Drag(80, 60, 92, 66, false);
		Require(Texts(document) == original && !document.CanUndo(), "A live preview mutated committed subtitle text/history");
		window->GetNativeWindow()->ReleaseCapture();
		Tick();
		Mouse(L"!LeftUp:", PointAt(92, 66));
		Settled(accepted);
		Near(Tag(document.ActiveText(), "pos"), {80 + capture_delta[0], 60 + capture_delta[1]}, 0.002, "Capture-loss final commit");
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "Capture loss did not commit exactly one undo transaction");
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		accepted = video->DebugAcceptedFrameCount();
		auto const switch_delta = Drag(80, 60, 94, 67, false);
		video->SetVisualTool(VideoVisualTool::RectClip);
		Mouse(L"!LeftUp:", PointAt(94, 67));
		Settled(accepted);
		Near(Tag(document.ActiveText(), "pos"), {80 + switch_delta[0], 60 + switch_delta[1]}, 0.002, "Tool-switch final commit");
		Require(video->GetVisualTool() == VideoVisualTool::RectClip && !window->GetNativeWindow()->IsCapturing(), "Tool switch retained stale native capture");
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		Drag(80, 60, 100, 70, false);
		auto const external = std::string(R"({\pos(45,35)}external edit wins)");
		accepted = video->DebugAcceptedFrameCount();
		Require(document.ApplyText(external), "Could not publish the external document mutation");
		Mouse(L"!MouseMove:", PointAt(110, 80));
		Mouse(L"!LeftUp:", PointAt(110, 80));
		Settled(accepted);
		Require(document.ActiveText() == external && !window->GetNativeWindow()->IsCapturing(), "A stale visual draft overwrote a newer document edit or retained capture");
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "Stale visual draft introduced a hidden extra history transaction");
		CaptureWindow(*window, "visual-tools-retired-drafts.bmp");
		Pass("VisualToolsCaptureLossSwitchAndStaleDocumentRetireDrafts");
	}
	void SubtitleRebind() {
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(80, 60, 100, 70, false);
		Settled(accepted);
		Require(window->GetNativeWindow()->IsCapturing() && video->DebugVisualInteractionPending() &&
					document.Revision() == revision && Texts(document) == original && !document.CanUndo(),
				"The subtitle-rebind scenario did not establish a captured uncommitted visual preview");
		accepted = video->DebugAcceptedFrameCount();
		video->SetSubtitles(document.ReadOnlyFile());
		Require(!window->GetNativeWindow()->IsCapturing() && document.Revision() == revision + 1 && document.SelectedRows() == selected,
				"Rebinding subtitles did not synchronously finish the owning visual gesture before resetting its session");
		Near(Tag(document.ActiveText(), "pos"), {80 + delta[0], 60 + delta[1]}, 0.002, "Subtitle-rebind final position");
		WholeText(document.ActiveText(), "pos", R"({\org(70,50)\clip(30,20,280,160)<edited>}mixed position)");
		CheckOtherRows(1);
		Until([&] { return video->DebugAcceptedFrameCount() > accepted && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
			  "Rebinding subtitles left an unacknowledged visual transaction after the committed frame was drawn");
		auto const result = Texts(document);
		Mouse(L"!LeftUp:", PointAt(100, 70));
		Require(Texts(document) == result && document.Revision() == revision + 1 && !window->GetNativeWindow()->IsCapturing(),
				"The late release after subtitle rebind changed the completed gesture or reacquired capture");
		History(result, "visual-tools-subtitle-rebind");
		Pass("VisualToolsSubtitleRebindFinishesCapturedGestureBeforeSessionReset");
	}
	void FinalAcknowledgementAfterInvalidation() {
		Reset({0});
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		auto accepted = video->DebugAcceptedFrameCount();
		auto const delta = Drag(80, 60, 104, 72, false);
		Settled(accepted);
		Require(video->DebugVisualInteractionPending(), "The active visual gesture has no presentation transaction");
		auto const frame_revision = video->Snapshot().frame_revision;
		auto const old_overscan = OPT_GET("Video/Overscan Mask")->GetBool();
		bool final_uploaded = false;
		bool invalidated_before_draw = false;
		auto restore = agi::make_scope_exit([&] {
			video->SetStateChangedCallback({});
			OPT_SET("Video/Overscan Mask")->SetBool(old_overscan);
		});
		video->SetStateChangedCallback([&] {
			if (final_uploaded || video->Snapshot().frame_revision <= frame_revision)
				return;
			final_uploaded = true;
			auto const uploaded = video->DebugSurfaceSnapshot();
			bool const was_pending = video->DebugVisualInteractionPending();
			OPT_SET("Video/Overscan Mask")->SetBool(!old_overscan);
			auto const invalidated = video->DebugSurfaceSnapshot();
			invalidated_before_draw = was_pending && uploaded.drawn_revision != uploaded.upload_revision &&
									  invalidated.upload_revision > uploaded.upload_revision;
		});
		Mouse(L"!LeftUp:", PointAt(104, 72));
		Until([&] { return final_uploaded && video->IsCurrentFrameDrawn() && !video->DebugVisualInteractionPending(); },
			  "Final acknowledgement remained active after an unrelated pre-draw surface invalidation");
		Require(invalidated_before_draw, "The deterministic Final callback did not invalidate a genuinely undrawn upload");
		Require(video->DebugSurfaceSnapshot().drawn_visual_tool_snapshot != nullptr, "Final acknowledgement did not preserve the snapshot identity of the actual completed draw");
		auto const first_result = Texts(document);
		Near(Tag(first_result[0], "pos"), {80 + delta[0], 60 + delta[1]}, 0.002, "First acknowledged gesture");
		video->SetStateChangedCallback({});
		accepted = video->DebugAcceptedFrameCount();
		auto const first_position = Tag(first_result[0], "pos");
		auto const next_delta = Drag(first_position[0], first_position[1], first_position[0] + 8, first_position[1] + 4);
		Settled(accepted);
		Until([&] { return !video->DebugVisualInteractionPending(); }, "The gesture following invalidated Final did not finish");
		Near(Tag(document.ActiveText(), "pos"), {first_position[0] + next_delta[0], first_position[1] + next_delta[1]}, 0.002, "Gesture following invalidated Final");
		CaptureWindow(*window, "visual-tools-final-invalidated.bmp");
		Require(document.Undo() && Texts(document) == first_result, "The second gesture did not retain its independent undo boundary");
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "Final invalidation introduced an extra transaction");
		Pass("VisualToolsFinalAcknowledgementSurvivesSurfaceInvalidation");
	}
	void FailedAndCancelledOpen() {
		for (bool cancel : {false, true}) {
			Reset({0});
			video->SetVisualTool(VideoVisualTool::Drag);
			Tick();
			auto const source = video->Snapshot().source_generation;
			auto const old_pixels = video->CaptureRgba();
			if (cancel) {
				video->Open("visual-tools.y4m", "YUV4MPEG");
				Require(video->Snapshot().opening, "The cancellation scenario did not begin an asynchronous open");
				video->CancelOpen();
			}
			else {
				Require(!std::filesystem::exists("missing-visual-tools.y4m"), "The absent-source fixture unexpectedly exists");
				video->Open("missing-visual-tools.y4m", "YUV4MPEG");
			}
			Until([&] { return !video->Snapshot().opening; }, "Failed/cancelled replacement did not retire the pending open");
			Require(video->Snapshot().last_open.status == (cancel ? media_open::OpenStatus::Cancelled : media_open::OpenStatus::FileNotFound),
					"The replacement did not reach its intended failed/cancelled result");
			Require(video->Snapshot().loaded && video->Snapshot().source_generation == source && video->Snapshot().displayed_frame == 0 &&
						video->GetVisualTool() == VideoVisualTool::Drag && video->CaptureRgba() == old_pixels,
					"Failed/cancelled replacement discarded the old video or its visible tool handles");
			auto accepted = video->DebugAcceptedFrameCount();
			auto const delta = Drag(80, 60, 96, 68);
			Settled(accepted);
			Near(Tag(document.ActiveText(), "pos"), {80 + delta[0], 60 + delta[1]}, 0.002, "Retained source remains interactively editable");
			CaptureWindow(*window, cancel ? "visual-tools-cancelled-open.bmp" : "visual-tools-failed-open.bmp");
			accepted = video->DebugAcceptedFrameCount();
			Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "Retained source drag lost its single undo transaction");
			Settled(accepted);
		}
		Pass("VisualToolsFailedAndCancelledOpenPreserveOldHandles");
	}
	void ContinuousPreview() {
		std::vector<int> selected(48);
		std::iota(selected.begin(), selected.end(), 0);
		Reset(std::move(selected));
		video->SetVisualTool(VideoVisualTool::Drag);
		Tick();
		auto const previous_request = OPT_GET("Subtitle/Provider")->GetString();
		auto const previous_session = video->Snapshot();
		auto const previous_surface = video->DebugSurfaceSnapshot();
		auto const previous_accepted = video->DebugAcceptedFrameCount();
		auto const previous_activation = subtitle_activation->Latest();
		std::string const libass_activation = "Activated subtitles provider: libass (mode=PremultipliedOverlay)";
		Require(previous_activation.sequence > 0, "The visual-tools provider activation observer did not observe the current renderer");
		Require(previous_session.subtitles_ready && !previous_session.subtitles_pending && previous_activation.message.starts_with("Activated subtitles provider: " + previous_session.subtitles_provider + " (mode="),
				"The latest subtitle activation does not identify the currently installed renderer");
		bool const already_libass = previous_request == "libass" && previous_session.subtitles_ready && !previous_session.subtitles_pending && previous_session.subtitles_provider == "libass";
		Require(!already_libass || previous_activation.message == libass_activation, "The current libass renderer has no matching latest PremultipliedOverlay activation");
		std::ofstream provider_evidence("visual-tools-continuous-provider.tsv");
		provider_evidence << "stage\trequested\tactual\tcapability\tactivation_sequence\tactivation_time\tactivation_message\tsource_generation\trenderer_revision\taccepted\tframe_revision\trequested_frame\tdisplayed_frame\tupload_revision\tdrawn_revision\tdrawn_frame\tframe_pending\tsubtitles_pending\tsource_uploads\toverlay_uploads\n";
		auto record_provider = [&](char const *stage) {
			auto const& session = video->Snapshot();
			auto const surface = video->DebugSurfaceSnapshot();
			auto const activation = subtitle_activation->Latest();
			auto const mode = activation.message.rfind(" (mode=");
			Require(mode != std::string::npos && activation.message.ends_with(')'), "The latest provider activation did not expose its rendering capability");
			provider_evidence << stage << '\t' << OPT_GET("Subtitle/Provider")->GetString() << '\t' << session.subtitles_provider << '\t'
							  << activation.message.substr(mode + 7, activation.message.size() - mode - 8) << '\t' << activation.sequence << '\t' << activation.time << '\t' << activation.message << '\t'
							  << session.source_generation << '\t' << session.subtitle_renderer_revision << '\t' << video->DebugAcceptedFrameCount() << '\t' << session.frame_revision << '\t'
							  << session.requested_frame << '\t' << session.displayed_frame << '\t' << surface.upload_revision << '\t' << surface.drawn_revision << '\t' << surface.drawn_frame_number << '\t'
							  << session.frame_pending << '\t' << session.subtitles_pending << '\t' << surface.source_upload_count << '\t' << surface.overlay_upload_count << '\n'
							  << std::flush;
			Require(static_cast<bool>(provider_evidence), "Cannot retain the continuous-preview provider and drawn identity evidence");
		};
		record_provider("before-libass-request");
		OPT_SET("Subtitle/Provider")->SetString("libass");
		Until([&] {
			auto const& session = video->Snapshot();
			auto const surface = video->DebugSurfaceSnapshot();
			auto const activation = subtitle_activation->Latest();
			Require(session.source_generation == previous_session.source_generation && session.requested_frame == previous_session.requested_frame && surface.renderer_backend == previous_surface.renderer_backend,
					"Selecting the overlay-capable subtitle renderer changed the video source, current frame, or video backend");
			bool const renderer_identity = already_libass
											   ? session.subtitle_renderer_revision == previous_session.subtitle_renderer_revision && activation.sequence == previous_activation.sequence
											   : session.subtitle_renderer_revision > previous_session.subtitle_renderer_revision && activation.sequence > previous_activation.sequence &&
													 video->DebugAcceptedFrameCount() > previous_accepted && session.frame_revision > previous_session.frame_revision && surface.upload_revision > previous_surface.upload_revision;
			return renderer_identity && activation.message == libass_activation && session.subtitles_ready && !session.subtitles_pending && session.subtitles_provider == "libass" &&
				   !session.frame_pending && session.displayed_frame == session.requested_frame && video->IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision &&
				   surface.drawn_frame_number == session.displayed_frame;
		},
			  "The requested libass PremultipliedOverlay renderer did not actually draw the current frame before the continuous-preview baseline");
		record_provider("libass-drawn-baseline");
		auto const baseline_activation = subtitle_activation->Latest();
		auto const baseline = video->DebugSurfaceSnapshot();
		auto const session_baseline = video->Snapshot();
		auto const revision = document.Revision();
		std::ofstream timings("visual-tools-drag-latency.csv");
		timings << "sample,native_dispatch_and_tick_ms\n";
		std::vector<double> milliseconds;
		Mouse(L"!LeftDown:", PointAt(80, 60));
		auto const actual_start = delivered_pointer;
		for (int sample = 1; sample <= 120; ++sample) {
			auto const start = Clock::now();
			Mouse(L"!MouseMove:", PointAt(80 + sample / 5.0, 60 + sample / 10.0));
			Tick();
			auto const elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
			milliseconds.push_back(elapsed);
			timings << sample << ',' << elapsed << '\n';
			Require(document.Revision() == revision && !document.CanUndo() && Texts(document) == original, "Continuous visual preview committed before pointer release");
		}
		auto const accepted = video->DebugAcceptedFrameCount();
		Mouse(L"!LeftUp:", PointAt(104, 72));
		auto const delta = ScriptDelta(actual_start, delivered_pointer);
		Settled(accepted);
		auto const result = Texts(document);
		for (int row = 0; row < 48; ++row) {
			auto const tag = row == 1 ? "move" : "pos";
			auto expected = Tag(original[row], tag);
			expected[0] += delta[0];
			expected[1] += delta[1];
			Near(Tag(result[row], tag), expected, 0.002, "Continuous drag row " + std::to_string(row));
			if (row >= 3)
				WholeText(result[row], tag, "{<edited>}selected " + std::to_string(row));
		}
		WholeText(result[0], "pos", R"({\org(70,50)\clip(30,20,280,160)<edited>}mixed position)");
		WholeText(result[1], "move", R"({\org(110,60)\clip(20,15,300,170)<edited>}moving line)");
		WholeText(result[2], "pos", R"({\iclip(40,25,270,155)<edited>}inverse crop)");
		CheckOtherRows(48);
		auto const final = video->DebugSurfaceSnapshot();
		auto const session_final = video->Snapshot();
		Require(OPT_GET("Subtitle/Provider")->GetString() == "libass" && session_final.subtitles_provider == "libass" && session_final.subtitle_renderer_revision == session_baseline.subtitle_renderer_revision &&
					subtitle_activation->Latest().sequence == baseline_activation.sequence,
				"Continuous drag changed its actual overlay-capable subtitle renderer");
		Require(final.source_upload_count == baseline.source_upload_count, "Subtitle-only continuous drag reuploaded unchanged decoded source pixels");
		Require(final.overlay_upload_count > baseline.overlay_upload_count, "Continuous drag did not upload any real subtitle preview");
		Require(session_final.subtitle_full_sync_count == session_baseline.subtitle_full_sync_count, "Continuous drag performed a full subtitle synchronization");
		Require(session_final.subtitle_incremental_sync_count > session_baseline.subtitle_incremental_sync_count &&
					session_final.subtitle_incremental_row_count >= session_baseline.subtitle_incremental_row_count + 48,
				"Continuous drag did not exercise exact incremental row synchronization");
		std::ranges::sort(milliseconds);
		std::ofstream metrics("visual-tools-performance.json");
		metrics << R"({"samples":120,"selected_rows":48,"document_rows":144,"dispatch_tick_ms":{"median":)" << milliseconds[60]
				<< ",\"p95\":" << milliseconds[113] << ",\"maximum\":" << milliseconds.back() << "},\"source_uploads\":" << final.source_upload_count - baseline.source_upload_count
				<< ",\"overlay_uploads\":" << final.overlay_upload_count - baseline.overlay_upload_count << ",\"full_syncs\":" << session_final.subtitle_full_sync_count - session_baseline.subtitle_full_sync_count
				<< ",\"incremental_syncs\":" << session_final.subtitle_incremental_sync_count - session_baseline.subtitle_incremental_sync_count
				<< ",\"incremental_rows\":" << session_final.subtitle_incremental_row_count - session_baseline.subtitle_incremental_row_count << "}\n";
		timings.close();
		metrics.close();
		Require(static_cast<bool>(timings) && static_cast<bool>(metrics), "Cannot write complete performance evidence");
		History(result, "visual-tools-continuous");
		record_provider("continuous-history-complete");
		Pass("VisualToolsContinuousMultilinePreviewUsesIncrementalUpdatesAndCachedSource");
	}

	public:
	~Smoke() {
		for (auto& disconnect : pointer_disconnect)
			disconnect();
	}
	void Run() {
		RequireIsolatedKeyDesktop();
		Require(static_cast<bool>(report), "Cannot create visual-tools report");
		state_trace << "stage\taccepted\tframe_revision\tcontent_revision\tupload_revision\tdrawn_revision\tframe_pending\trequested_frame\tdisplayed_frame\tdocument_revision\tvisual_pending\tactive_row\tactive_id\tlocal_x\tlocal_y\tdrawn_snapshot\thit\thit_line\tselected_rows\tactive_features\ttext\n";
		auto const *near_camera = std::getenv("AEGISUB_GACUI_VISUAL_NEAR_CAMERA");
		near_camera_only = near_camera && std::string_view(near_camera) == "1";
		if (auto const *value = std::getenv("AEGISUB_GACUI_VISUAL_MOTION_APPLY")) {
			motion_apply_case = value;
			Require(motion_apply_case == "drag" || motion_apply_case == "rect-clip" || motion_apply_case == "both", "Unknown Motion visual recovery case selector");
			Require(!near_camera_only, "Native Motion recovery and near-camera selectors cannot be combined");
		}
		original = near_camera_only ? NearCameraFixture() : Fixture();
		auto const profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& error) { if (!failure) failure = error; });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Cannot initialize visual-tools runtime: " + error);
		Require(agi::log::log, "The visual-tools runtime did not initialize its provider activation log");
		auto observer = std::make_unique<SubtitleActivationEmitter>(subtitle_activation);
		auto *observer_pointer = observer.get();
		auto *log = agi::log::log;
		log->Subscribe(std::move(observer));
		auto stop_observing = agi::make_scope_exit([log, observer_pointer] { log->Unsubscribe(observer_pointer); });
		auto const *backend = std::getenv("AEGISUB_GACUI_VIDEO_RENDERER");
		requested_backend = backend ? backend : "opengl";
		Require(requested_backend == "opengl" || requested_backend == "libplacebo", "The visual-tools smoke requested an unsupported video renderer");
		OPT_SET("Video/Renderer/Backend")->SetString(requested_backend);
		if (near_camera_only) {
			OPT_SET("Subtitle/Provider")->SetString("libass");
			OPT_SET("Video/Scale with DPI")->SetBool(true);
			OPT_SET("Colour/Visual Tools/Lines Primary")->SetColor(agi::Color(255, 0, 255));
			OPT_SET("Colour/Visual Tools/Lines Secondary")->SetColor(agi::Color(0, 255, 0));
			OPT_SET("Colour/Visual Tools/Highlight Primary")->SetColor(agi::Color(0, 0, 255));
		}
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetText(L"Visual tools smoke");
		window->SetClientSize(Size(900, 720));
		// The fixture owns the slack used to align exact gesture operands to device pixels.
		video_host = new GuiCustomControl(theme::ThemeName::CustomControl);
		video_host->GetBoundsComposition()->SetAlignmentToParent(Margin(4, 4, 4, 4));
		Require(window->AddChild(video_host), "Could not mount the video gesture fixture host");
		video = std::make_unique<VideoWindow>(*window, nullptr, [this](std::exception_ptr const& error) { if (!failure) failure = error; }, video_host);
		input = std::make_unique<OwnedKeyIo>(*window);
		auto observe = [this](auto& event) {
			auto handler = event.AttachLambda([this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
				delivered_pointer = Point(args.x, args.y);
				delivered_shift = args.shift;
				delivered_control = args.ctrl;
				delivered_alt = args.alt;
				++pointer_event_count;
			});
			pointer_disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
		};
		auto *receiver = video->GetDisplayComposition()->GetEventReceiver();
		observe(receiver->mouseDown);
		observe(receiver->mouseMove);
		observe(receiver->mouseUp);
		pointer_trace << "action\trequested_x\trequested_y\tlocal_x\tlocal_y\tevents\tlogical_width\tlogical_height\tfbo_width\tfbo_height\tviewport_width\tviewport_height\tshift\tcontrol\talt\n";
		document.Load(near_camera_only ? "visual-tools-near-camera.ass" : "visual-tools-fixture.ass");
		video->BindVisualTools(document);
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				video->Open(near_camera_only ? "visual-tools-near-camera.y4m" : "visual-tools.y4m", "YUV4MPEG");
				Until([&] { return video->Snapshot().loaded && video->Snapshot().displayed_frame == 0 && video->IsCurrentFrameDrawn() && video->DebugSurfaceSnapshot().overlay_upload_count > 0; }, "Real video provider did not open and draw the fixture");
				Require(video->DebugSurfaceSnapshot().renderer_backend == requested_backend, "The visual-tools surface silently substituted the requested main video renderer");
				std::ofstream backend_report("visual-tools-backend.txt");
				backend_report << "requested=" << requested_backend << "\nactual=" << video->DebugSurfaceSnapshot().renderer_backend << '\n';
				backend_report.close();
				Require(static_cast<bool>(backend_report), "Cannot retain the actual visual-tools video backend evidence");
				if (!motion_apply_case.empty()) {
					if (motion_apply_case != "rect-clip") MotionApplyPublicationRecovery(false);
					if (motion_apply_case != "drag") MotionApplyPublicationRecovery(true);
				}
				else if (near_camera_only)
					RotateXYNearCamera();
				else {
					MixedDrag();
					StyledFallbackDrag();
					MixedMotionDoubleClick();
					RectClip();
					RotateAndScale(VideoVisualTool::RotateZ);
					RotateAndScale(VideoVisualTool::RotateXY);
					RotateAndScale(VideoVisualTool::Scale);
					TransformOriginsModifiersAndFoldedSources();
					DiscreteCommands();
					VectorClipWorkflow();
					MeasureWorkflow();
					VisualAppearanceWorkflow();
					GeometryLinkingWorkflow();
					ShearWorkflow();
					CrossCoordinatesAndHover();
					CrossDoubleClickHistory();
					TextMeasurementAndDrawing();
					TransformAndDpi();
					ReturnToOrigin();
					Retirement();
					SubtitleRebind();
					FinalAcknowledgementAfterInvalidation();
					FailedAndCancelledOpen();
					ContinuousPreview();
				}
				completed = true;
			}
			catch (...) {
				if (!failure)
					failure = std::current_exception();
				try {
					CaptureWindow(*window, "visual-tools-failure.bmp");
				}
				catch (...) {
					std::ofstream("visual-tools-failure-capture.txt") << Describe(std::current_exception()) << '\n';
				}
			}
			window->Close();
		},
												   0);
		GetApplication()->Run(window.get());
		Check();
		Require(completed, "Visual-tools smoke closed before all scenarios completed");
		for (auto& disconnect : pointer_disconnect)
			disconnect();
		pointer_disconnect.clear();
		input.reset();
		video.reset();
		window.reset();
		queue.Flush();
		log->Unsubscribe(observer_pointer);
		stop_observing.release();
		runtime.Shutdown();
		report << "STATUS passed\n"
			   << std::flush;
	}
};
}

void GuiMain() {
	using namespace aegisub::gacui::visual_tools_smoke;
	try {
		Smoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("visual-tools-result.txt", std::ios::app) << "STATUS failed\n"
																<< Describe(std::current_exception()) << '\n';
	}
}
