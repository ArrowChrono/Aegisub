#include <main.h>
#include "geometry/layout_path.h"
#include <cmath>
#include <limits>
using namespace aegisub::path_layout;
using namespace agi::ass::drawing;

TEST(layout_path, import_preserves_contours_and_scale) {
	auto open = Import("m 0 0 l 20 0 m 40 0 l 60 0", 2, false);
	Path path(open.data);
	ASSERT_EQ(2u, path.Count());
	EXPECT_DOUBLE_EQ(10, path.Length(0));
	EXPECT_FALSE(path.Closed(1));
	EXPECT_FALSE(path.Project({15, 0}, Axis::X));
	EXPECT_EQ(10, path.Project({15, 0}, Axis::Nearest)->point.x);
	EXPECT_EQ(20, path.Project({15, 0}, Axis::Nearest, true)->point.x);
	Path ring(Import("m 0 0 l 30 0 30 40", 1, true).data);
	EXPECT_TRUE(ring.Closed(0));
	EXPECT_NEAR(120, ring.Length(0), 1e-8);
	EXPECT_NEAR(6, ring.At(0, 10, true).point.x, 1e-8);
	EXPECT_NEAR(8, ring.At(0, 130, true).point.y, 1e-8);
	EXPECT_NEAR(.8, ring.At(0, 0, true).direction.y, 1e-8);
	EXPECT_GT(ring.At(0, 0, true).direction.x, 0);
}
TEST(layout_path, invalid_inputs) {
	for (auto s :
		 {"m 0 0 l 2", "m 0 0 s 1 1 2 2 3 3", "l 0 1", "m 0 0 b 2 3", "m 0 0 l 999999999999 1", "m 0 0 l 2 2 m 1 1"})
		EXPECT_THROW(Import(s, 1, false), std::invalid_argument) << s;
	EXPECT_THROW(Import("m 0 0 l 1 1", 0, false), std::invalid_argument);
	PathData bad{{{.verb = PathVerb::MoveTo, .p1 = {.x = std::numeric_limits<double>::infinity(), .y = 0}}}};
	EXPECT_THROW((void)Path(bad), std::invalid_argument);
}
TEST(layout_path, nonuniform_fold_tangent_and_loop) {
	Path slow(Import("m 0 0 b 0 0 0 0 800 0", 1, false).data);
	EXPECT_NEAR(400, slow.At(0, 400).point.x, .05);
	EXPECT_GT(slow.At(0, 0).direction.x, 0);
	Path fold(Import("m 0 0 b 0 100 0 -100 0 0", 1, false).data);
	EXPECT_NEAR(200 / std::sqrt(3.), fold.Length(0), .05);
	EXPECT_NEAR(12, fold.Project({0, 12}, Axis::X)->point.y, .05);
	Path arch(Import("m 0 0 b 0 100 100 100 100 0", 1, false).data);
	EXPECT_NEAR(200, arch.Length(0), .05);
	EXPECT_NEAR(50, arch.Project({20, 75}, Axis::Y)->point.x, .05);
	EXPECT_NEAR(75, arch.Project({50, 110}, Axis::Nearest)->point.y, .05);
	EXPECT_FALSE(arch.Project({20, 76}, Axis::Y));
	Path loop(Import("m 0 0 b 90 120 -90 120 0 0", 1, false).data);
	EXPECT_FALSE(loop.Closed(0));
	EXPECT_NEAR(90, loop.Project({0, 110}, Axis::Nearest)->point.y, .05);
}
TEST(layout_path, parabola_projection_is_invariant_under_similarity) {
	// For (3t, 3t²) and (1.5, 1.5), squared distance has derivative 36t³ - 9.
	double const t = std::cbrt(.25);
	for (double scale : {.0001, 1., 128.}) {
		for (double shift : {0., 1048576.03125}) {
			Path path(PathData{{{.verb = PathVerb::MoveTo, .p1 = {.x = shift, .y = 0}},
								{.verb = PathVerb::CubicTo,
								 .p1 = {.x = shift + scale, .y = 0},
								 .p2 = {.x = shift + 2 * scale, .y = scale},
								 .p3 = {.x = shift + 3 * scale, .y = 3 * scale}}}});
			for (bool reverse : {false, true}) {
				auto hit = path.Project({.x = shift + 1.5 * scale, .y = 1.5 * scale}, Axis::Nearest, reverse);
				ASSERT_TRUE(hit);
				EXPECT_NEAR(hit->point.x, shift + scale * 3 * t, 1e-7);
				EXPECT_NEAR(hit->point.y, scale * 3 * t * t, 1e-7);
			}
		}
	}
}
TEST(layout_path, exact_axis_and_directional_ties) {
	for (double x : {-100., 0., 1048576.03125}) {
		PathData data{{{.verb = PathVerb::MoveTo, .p1 = {.x = x, .y = 0}},
					   {.verb = PathVerb::LineTo, .p1 = {.x = x + 2, .y = 0}},
					   {.verb = PathVerb::LineTo, .p1 = {.x = x + 2, .y = 2}},
					   {.verb = PathVerb::LineTo, .p1 = {.x = x, .y = 2}}}};
		Path p(data);
		EXPECT_DOUBLE_EQ(x + .03125, p.Project({x + .03125, 1}, Axis::X)->point.x);
		EXPECT_DOUBLE_EQ(0, p.Project({x + 1, 1.0000001}, Axis::Nearest)->point.y);
		EXPECT_DOUBLE_EQ(2, p.Project({x + 1, 1}, Axis::Nearest, true)->point.y);
		EXPECT_DOUBLE_EQ(2, p.Project({x + 1, 1.001}, Axis::X)->point.y);
		EXPECT_GT(p.At(0, 2).direction.y, 0);
	}
}

TEST(layout_path, natural_distances_and_limits) {
	std::vector<double> widths{10, 20, 12};
	EXPECT_EQ((std::vector<double>{8, 25, 43}), Centers(widths, 50, 3, 2, false));
	EXPECT_EQ((std::vector<double>{5, 24, 44}), Centers(widths, 50, 0, 0, true));
	EXPECT_THROW(Centers(widths, 41, 0, 0, false), std::invalid_argument);
	EXPECT_THROW(Centers(widths, 50, 0, -16, false), std::invalid_argument);
	EXPECT_THROW(Centers(widths, 50, 9, 0, true), std::invalid_argument);
}
TEST(layout_path, nine_alignments_and_layout_aspect) {
	for (int alignment = 1; alignment <= 9; ++alignment) {
		auto p = Anchor({.x = 100, .y = 200}, alignment, 20, 14, 6, false, 0, 1);
		EXPECT_NEAR(90 + 10 * ((alignment - 1) % 3), p.x, 1e-9);
		EXPECT_NEAR(210 - 10 * ((alignment - 1) / 3), p.y, 1e-9);
	}
	auto q = Anchor({.x = 100, .y = 200}, 7, 20, 14, 6, true, 90, 2);
	EXPECT_NEAR(93, q.x, 1e-9);
	EXPECT_NEAR(220, q.y, 1e-9);
	auto r = Anchor({.x = 100, .y = 200}, 7, 20, 14, 6, true, -90, 2);
	EXPECT_NEAR(107, r.x, 1e-9);
	EXPECT_NEAR(180, r.y, 1e-9);
}

TEST(layout_path, cumulative_error_against_independent_integration) {
 // Fixed analytic derivative, Simpson quadrature independent of the control polygon table.
	for (double shift : {0., 1048576.03125}) {
		PathData data{{{.verb = PathVerb::MoveTo, .p1 = {.x = shift, .y = 0}},
					   {.verb = PathVerb::CubicTo,
						.p1 = {.x = shift + 130, .y = 280},
						.p2 = {.x = shift - 210, .y = -90},
						.p3 = {.x = shift + 25, .y = 144}}}};
		Path path(data);
		auto speed = [](double t) {
			double u = 1 - t;
			return 3 * std::hypot(130 * u * u - 680 * u * t + 235 * t * t, 280 * u * u - 740 * u * t + 234 * t * t);
		};
		auto length = [&](double end) {
			double h = end / 4096, sum = speed(0) + speed(end);
			for (int j = 1; j < 4096; ++j) sum += (j % 2 ? 4 : 2) * speed(j * h);
			return sum * h / 3;
		};
		EXPECT_NEAR(path.Length(0), length(1), .05);
		for (bool backwards : {false, true}) {
			size_t cursor = 0;
			double last = backwards ? 1 : 0;
			for (int i = 0; i <= 32; ++i) {
				double d = path.Length(0) * i / 32;
				auto sample = path.At(0, d, backwards, &cursor);
				EXPECT_GE((backwards ? -1 : 1) * (sample.parameter - last), 0);
				last = sample.parameter;
				EXPECT_NEAR(length(sample.parameter), backwards ? length(1) - d : d, .05);
				EXPECT_DOUBLE_EQ(sample.parameter, path.At(0, d, backwards).parameter);
			}
		}
	}
}
TEST(layout_path, disconnected_overlapping_paths_and_limits) {
	PathData data;
	for (int i = 0; i < 1024; ++i) {
		data.commands.push_back({.verb = PathVerb::MoveTo, .p1 = {.x = -1., .y = static_cast<double>(i % 2)}});
		data.commands.push_back({.verb = PathVerb::LineTo, .p1 = {.x = 1., .y = static_cast<double>(i % 2)}});
	}
	Path path(data);
	EXPECT_EQ(1u, path.Project({0, .5}, Axis::Nearest)->command);
	EXPECT_EQ(2047u, path.Project({0, .5}, Axis::Nearest, true)->command);
	EXPECT_FALSE(path.Project({0, .5}, Axis::Y, false, 1));
	EXPECT_EQ(3u, path.Project({0, 1}, Axis::Y, false, 1)->command);
	EXPECT_THROW(path.At(0, 3), std::invalid_argument);
	data.commands.resize(8193);
	EXPECT_THROW((void)Path(data), std::invalid_argument);
	Path zero(
		PathData{{{.verb = PathVerb::MoveTo, .p1 = {}}, {.verb = PathVerb::LineTo, .p1 = {}}, {.verb = PathVerb::Close}}});
	EXPECT_THROW(zero.At(0, 0), std::invalid_argument);
	EXPECT_FALSE(zero.Project({0, 0}, Axis::Nearest));
}
