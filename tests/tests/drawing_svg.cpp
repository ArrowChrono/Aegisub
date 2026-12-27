#include <main.h>
#include "geometry/drawing_svg.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace aegisub::drawing;
using namespace agi::ass::drawing;

TEST(drawing_svg, reference_copy_uses_original_curves_without_merging_layers) {
	SvgDocument doc;
	doc.layers.push_back({.path = ParseSvgPath("M0 0 A10 10 0 0 1 10 10"), .color = {}});
	doc.layers.push_back({.path = ParseSvgPath("M1 1 L3 2 L5 8 Z"), .color = {}});
	auto copy = CopyReference(doc.CombinedPath());
	EXPECT_GT(copy.error, 0);
	EXPECT_LE(copy.error, 1. / 128);
	EXPECT_EQ(2, std::ranges::count(copy.path.commands, PathVerb::MoveTo, &PathCommand::verb));
	EXPECT_EQ(1, std::ranges::count(copy.path.commands, PathVerb::Close, &PathCommand::verb));
	EXPECT_EQ(PathVerb::ConicTo, doc.layers.front().path.commands.back().verb);
	doc.layers.front().path.commands.back().weight = 0;
	EXPECT_THROW(CopyReference(doc.CombinedPath()), std::invalid_argument);
	EXPECT_EQ(2u, doc.layers.size());
}

TEST(drawing_svg, local_stroke_before_transform) {
	auto doc = ImportSvg(R"svg(<svg><g transform="translate(5 7) scale(2,1)"><line x1="10" x2="10" y2="20" stroke="red" stroke-width="4"/></g></svg>)svg");
	ASSERT_EQ(1u, doc.layers.size());
	Rect box;
	ASSERT_TRUE(TryGetBounds(doc.layers.front().path, box));
	EXPECT_DOUBLE_EQ(21, box.x);
	EXPECT_DOUBLE_EQ(7, box.y);
	EXPECT_DOUBLE_EQ(8, box.width);
	EXPECT_DOUBLE_EQ(20, box.height);
}

TEST(drawing_svg, viewport_use_and_paint_order) {
	auto doc = ImportSvg(R"svg(<svg viewBox="10 20 20 20" width="80px" height="40">
 <defs><rect id="r" width="4" height="8" rx="1"/></defs>
 <use href="#r" x="10" y="20" style="fill:#123456;stroke:blue;fill-opacity:.5"/>
 <use xlink:href="#r" x="16" y="20" fill="red"/></svg>)svg");
	ASSERT_EQ(3u, doc.layers.size());
	EXPECT_EQ(agi::Color(18, 52, 86, 127), doc.layers[0].color);
	EXPECT_EQ(agi::Color(0, 0, 255), doc.layers[1].color);
	EXPECT_EQ(agi::Color(255, 0, 0), doc.layers[2].color);
	Rect box;
	ASSERT_TRUE(TryGetBounds(doc.layers[0].path, box));
	EXPECT_DOUBLE_EQ(20, box.x);
	EXPECT_DOUBLE_EQ(0, box.y);
	EXPECT_DOUBLE_EQ(8, box.width);
	EXPECT_DOUBLE_EQ(16, box.height);
}

TEST(drawing_svg, transform_list_and_nonuniform_viewport) {
	auto doc = ImportSvg(R"svg(<svg width="40" height="30" viewBox="0 0 20 10" preserveAspectRatio="none">
 <polygon transform="matrix(1 0 0 1 4 5) rotate(90 1 1) skewX(45) skewY(45)" points="1,0 2,1 1,2"/>
 <polyline fill="none" stroke="blue" points="0,0 4,5 6,7"/>
 <ellipse cx="10" cy="10" rx="3" ry="4"/></svg>)svg");
	ASSERT_EQ(3u, doc.layers.size());
	auto start = doc.layers[0].path.commands.at(0).p1;
	EXPECT_NEAR(10, start.x, 1e-8);
	EXPECT_NEAR(21, start.y, 1e-8);
	EXPECT_EQ(PathVerb::Close, doc.layers[0].path.commands.back().verb);
	auto copy = ImportSvg(ExportSvg(doc.layers));
	ASSERT_EQ(3u, copy.layers.size());
	EXPECT_NEAR(10, copy.layers[0].path.commands.at(0).p1.x, 1e-5);
}

TEST(drawing_svg, evenodd_cancels_duplicate_contours) {
	auto doc = ImportSvg(R"(<svg><path fill-rule="evenodd" d="M0 0H10V10H0Z M0 0H10V10H0Z"/><circle r="2" fill="red"/></svg>)");
	ASSERT_EQ(1u, doc.layers.size());
	EXPECT_EQ(255, doc.layers[0].color.r);
}

TEST(drawing_svg, fractional_viewbox_preserves_small_origins) {
	auto doc = ImportSvg(R"(<svg><rect x="0.000000125" y="1.5" width="3" height="4"/></svg>)");
	auto text = ExportSvg(doc.layers);
	EXPECT_NE(text.npos, text.find("1.5\" viewBox="));
	EXPECT_EQ(text.npos, text.find(" x=\"0.000000\""));
	auto copy = ImportSvg(text);
	EXPECT_NEAR(1.25e-7, copy.layers.front().path.commands.front().p1.x, 1e-12);
}
TEST(drawing_svg, round_trip_arc_and_color) {
	auto doc = ImportSvg(R"(<svg><path fill="#abcdef" fill-opacity=".3" d="M10 0A10 10 0 0 1 0 10L0 0Z"/></svg>)");
	ASSERT_EQ(1u, doc.layers.size());
	auto copy = ImportSvg(ExportSvg(doc.layers));
	ASSERT_EQ(1u, copy.layers.size());
	EXPECT_EQ(doc.layers[0].color, copy.layers[0].color);
	EXPECT_TRUE(std::ranges::any_of(doc.layers[0].path.commands, [](auto const& cmd) { return cmd.verb == PathVerb::ConicTo; }));
	Rect box;
	ASSERT_TRUE(TryGetBounds(copy.layers[0].path, box));
	EXPECT_NEAR(10, box.width, .01);
	EXPECT_NEAR(10, box.height, .01);
	Point start{};
	size_t curves = 0;
	for (auto const& command : copy.layers[0].path.commands) {
		if (command.verb == PathVerb::MoveTo) start = command.p1;
		if (command.verb != PathVerb::QuadTo) continue;
		auto x = (start.x + 2 * command.p1.x + command.p2.x) / 4;
		auto y = (start.y + 2 * command.p1.y + command.p2.y) / 4;
		EXPECT_NEAR(10, std::hypot(x, y), .25);
		start = command.p2;
		++curves;
	}
	EXPECT_GT(curves, 0u);
}

namespace {
void ExpectFailure(auto action, std::string_view reason) {
	try {
		action();
		FAIL() << "Expected rejection for " << reason;
	}
	catch (std::runtime_error const& error) {
		EXPECT_NE(std::string_view::npos, std::string_view(error.what()).find(reason)) << error.what();
	}
}
}

TEST(drawing_svg, rejects_unsupported_and_recursive_resources) {
	ExpectFailure([] { ImportSvg(R"(<svg><g opacity=".5"/></svg>)"); }, "group opacity");
	ExpectFailure([] { ImportSvg(R"(<svg><use href="file.svg#id"/></svg>)"); }, "external");
	ExpectFailure([] { ImportSvg(R"(<svg><defs><linearGradient id="p"/></defs></svg>)"); }, "linearGradient");
	ExpectFailure([] { ImportSvg(R"(<svg><defs><g id="a"><use href="#b"/></g><use id="b" href="#a"/></defs><use href="#a"/></svg>)"); }, "cyclic");
	ExpectFailure([] { ImportSvg(R"(<svg width="-10"><circle r="1"/></svg>)"); }, "viewport");
}

TEST(drawing_svg, limits_apply_to_expansion_and_export) {
	constexpr auto svg = R"(<svg><defs><circle id="c" r="4"/></defs><use href="#c"/><use href="#c"/></svg>)";
	auto doc = ImportSvg(svg);
	ASSERT_EQ(2u, doc.layers.size());
	ExpectFailure([&] { ImportSvg(svg, {.max_bytes = 12}); }, "input byte");
	ExpectFailure([&] { ExportSvg(doc.layers, {.max_bytes = 12}); }, "output byte");
	ExpectFailure([&] { ImportSvg(svg, {.max_use_depth = 0}); }, "use depth");
	ExpectFailure([&] { ImportSvg(svg, {.max_primitives = 1}); }, "primitives");
	ExpectFailure([&] { ImportSvg(svg, {.max_segments = 6}); }, "segments");
	ExpectFailure([&] { ImportSvg(svg, {.max_conics = 4}); }, "conics");
	ExpectFailure([&] { ImportSvg(svg, {.max_layers = 1}); }, "layers");
	ExpectFailure([&] { ExportSvg(doc.layers, {.max_layers = 1}); }, "layers");
	ExpectFailure([] { ImportSvg(R"svg(<svg><circle r="1" transform="translate(33554432)"/></svg>)svg"); }, "D6");
}
