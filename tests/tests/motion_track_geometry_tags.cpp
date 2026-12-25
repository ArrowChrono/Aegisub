#include <main.h>

#include "../../src/ass/geometry_edit.h"
#include "../../src/geometry/path_transform.h"
#include "../../src/motion_track/geometry_tags.h"

#include <libaegisub/ass/drawing.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

TEST(visual_geometry_tags, affine_preserves_drawing_commands_and_polarity) {
	using aegisub::ass::PreparedAffineGeometry;
	std::string const source = R"({\org(10,20)\iclip(2,m 0 0 l 20 0 20 20 n 4 4 b 6 8 12 8 16 4 s 10 10 12 14 14 10 p 18 8 c)\bord3}Text)";
	PreparedAffineGeometry geometry(source);
	auto result = geometry.Transform({.dx = 3, .dy = -2}, false);
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_NE(std::string::npos, result.text.find(R"(\org(10,20))"));
	EXPECT_NE(std::string::npos, result.text.find(R"(\iclip(2,m 6 -4 l 26 -4 26 16 n 10 0 b 12 4 18 4 22 0 s 16 6 18 10 20 6 p 24 4 c))"));
	EXPECT_NE(std::string::npos, result.text.find(R"(\bord3}Text)"));
	auto again = geometry.Transform({.dx = 3, .dy = -2}, false);
	EXPECT_EQ(result.text, again.text);
}

TEST(visual_geometry_tags, rejects_animation_and_rectangle_precedence_changes) {
	using aegisub::ass::PreparedAffineGeometry;
	PreparedAffineGeometry animated(R"({\clip(1,2,30,40)\t(0,500,\clip(2,m 0 0 l 4 4))}Text)");
	EXPECT_FALSE(animated.Transform({.dx = 2, .dy = 3}, false).success);
	PreparedAffineGeometry multiple(R"({\clip(1,2,30,40)\iclip(m 0 0 l 4 4)}Text)");
	EXPECT_FALSE(multiple.Transform({.m11 = 0, .m12 = 1, .m21 = -1, .m22 = 0}, false).success);
	PreparedAffineGeometry malformed(R"({\clip(m 0 0 l bad)}Text)");
	EXPECT_FALSE(malformed.Transform({.dx = 2, .dy = 3}, false).success);
}

namespace {
using aegisub::motion_track::TransformGeometryTags;
using aegisub::ass::PreparedAffineGeometry;
using perspective::Matrix3;
namespace drawing = agi::ass::drawing;
using drawing::PathVerb;
using drawing::Point;

Matrix3 Translation(double x, double y) {
	return Matrix3({1, 0, x, 0, 1, y, 0, 0, 1});
}

drawing::PathData OutputClip(std::string const& text, drawing::AssDrawingCompatMode target = drawing::AssDrawingCompatMode::Libass) {
	auto const clip = text.find("clip(");
	if (clip == std::string::npos)
		return {};
	auto const comma = text.find(',', clip);
	auto const close = text.find(')', clip);
	if (comma == std::string::npos || close == std::string::npos)
		return {};
	int const scale = std::stoi(text.substr(clip + 5, comma - clip - 5));
	auto path = drawing::ParseAss(text.substr(comma + 1, close - comma - 1), target);
	double const factor = std::ldexp(1.0, 1 - scale);
	return drawing::TransformPath(std::move(path), {.m11 = factor, .m12 = 0, .m21 = 0, .m22 = factor, .dx = 0, .dy = 0});
}

void ExpectPoint(Point point, double x, double y, double tolerance = 0.0005) {
	EXPECT_NEAR(x, point.x, tolerance);
	EXPECT_NEAR(y, point.y, tolerance);
}

double Distance(Point p, Point a, Point b) {
	double const dx = b.x - a.x, dy = b.y - a.y;
	double const squared = dx * dx + dy * dy;
	double const t = squared > 0
						 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / squared, 0.0, 1.0)
						 : 0;
	return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

} // namespace

TEST(motion_track_geometry_tags, ambiguous_blocks_and_recovered_parameters_reject_the_whole_edit) {
	for (std::string const text : {R"({\ org(1,2)}A)", R"({note\ orgsuffix(+10,20)\clip(1,2,30,40)\iclip(-10,-20,0,0)\bord2}Text)",
								   R"({\clip(1,2,3,4)\ iclip(2,3,4,5)}A)",
								   R"(A\{\clip(10,10,500,250)}B)", R"(A\\{\clip(10,10,500,250)}B)",
								   R"({\org(10,20)\clip(2.0000000000000000001,m 20 40 l 220 40 220 200 20 200)}X)",
								   R"({\clip(2junk,m 20 40 l 220 40 220 200 20 200)}X)", R"({\clip(10,,10,500,250)}A)",
								   R"({\iclip(2.5,m 0 0 l 20 0 20 20)}A)", R"({\org(1,,2)}A)", R"({\org}X)", R"({\clip}X)", R"({\org(bad,20)}X)",
								   R"({\clip(m 0 0 l 80 0 +-30 20 l 80 40 0 40)}X)",
								   R"({\t(0,500,\clip(1,2,30,40)}X)", R"({\clip(10,10,500,250}X)"}) {
		SCOPED_TRACE(text);
		auto const motion = TransformGeometryTags(text, Translation(10, 10));
		EXPECT_FALSE(motion.success);
		EXPECT_EQ(text, motion.text);
		auto const linked = PreparedAffineGeometry(text).Transform({.dx = 10, .dy = 10}, true);
		EXPECT_FALSE(linked.success);
		EXPECT_EQ(text, linked.text);
	}
}

TEST(motion_track_geometry_tags, fractional_rectangle_with_different_target_grids_is_read_only) {
	std::string const text = R"({\clip(1.99999999999999999,2,30,40)}A)";
	auto const motion = TransformGeometryTags(text, Translation(10, 10));
	auto const linked = PreparedAffineGeometry(text).Transform({.dx = 10, .dy = 10}, true);
	EXPECT_FALSE(motion.success);
	EXPECT_FALSE(linked.success);
	EXPECT_EQ(text, motion.text);
	EXPECT_EQ(text, linked.text);
}

TEST(motion_track_geometry_tags, exact_dual_mask_translation_retains_the_source_vector_level) {
	std::string const source = R"({\iclip(130,85,140,170)\clip(+2,m 220 180 l 310 180 310 320 220 320)}A)";
	std::string const expected = R"({\iclip(140,95,150,180)\clip(2,m 240 200 l 330 200 330 340 240 340)}A)";
	auto const motion = TransformGeometryTags(source, Translation(10, 10));
	auto const linked = PreparedAffineGeometry(source).Transform({.dx = 10, .dy = 10}, true);
	ASSERT_TRUE(motion.success) << motion.error;
	ASSERT_TRUE(linked.success) << linked.error;
	EXPECT_EQ(expected, motion.text);
	EXPECT_EQ(expected, linked.text);
}

TEST(motion_track_geometry_tags, output_scale_preserves_required_subpixel_precision) {
	std::string const source = R"({\clip(m 0 0 l 10 0 10 10)}A)";
	for (double delta : {0.5, 0.25, 0.125, 0.0625, 0.03125}) {
		SCOPED_TRACE(delta);
		auto transform = Translation(delta, -delta);
		for (auto const& result : {TransformGeometryTags(source, transform), PreparedAffineGeometry(source).Transform({.dx = delta, .dy = -delta}, true)}) {
			ASSERT_TRUE(result.success) << result.error;
			auto const path = OutputClip(result.text);
			ASSERT_EQ(4u, path.commands.size());
			ExpectPoint(path.commands[0].p1, delta, -delta);
			ExpectPoint(path.commands[2].p1, 10 + delta, 10 - delta);
		}
	}
}

TEST(motion_track_geometry_tags, precision_budget_applies_on_the_original_grid) {
	std::string const text = R"({\clip(m 0 0 l 10 0 10 10)}A)";
	auto const result = TransformGeometryTags(text, Translation(1.0 / 128, 0), 0.001);
	EXPECT_FALSE(result.success);
	EXPECT_EQ(text, result.text);
	EXPECT_TRUE(TransformGeometryTags(text, Translation(1.0 / 64, 0), 0.001).success);
}

TEST(visual_geometry_tags, translated_adjacent_coordinates_retain_their_separator) {
	for (auto const *text : {R"({\clip(m0+0l30+0 30+30 0+30)}A)", R"({\clip(m0-5l30-5 30+30 0+30)}A)"}) {
		SCOPED_TRACE(text);
		auto const result = PreparedAffineGeometry(text).Transform({.dx = 10, .dy = 10}, true);
		ASSERT_TRUE(result.success) << result.error;
		auto const path = OutputClip(result.text);
		ASSERT_EQ(5u, path.commands.size()) << result.text;
		double const y = std::string_view(text).find("-5") == std::string_view::npos ? 10 : 5;
		ExpectPoint(path.commands[0].p1, 10, y);
		ExpectPoint(path.commands[1].p1, 40, y);
		ExpectPoint(path.commands[2].p1, 40, 40);
		ExpectPoint(path.commands[3].p1, 10, 40);
	}
}

TEST(motion_track_geometry_tags, preserves_identity_and_unrelated_bytes) {
	std::string const text = R"(literal \org(1,2){comment\bord2\ clip(1,2,30,40)\t(0,500,\org(10,20))}Text{\alpha&H80&})";
	auto const identity = TransformGeometryTags(text, {});
	ASSERT_TRUE(identity.success) << identity.error;
	EXPECT_TRUE(identity.has_geometry);
	EXPECT_EQ(text, identity.text);
	std::string const plain = R"(literal \clip(1,2,3,4){\bord2\t(100,200,\blur3)}Text)";
	auto const translated = TransformGeometryTags(plain, Translation(5, -3));
	ASSERT_TRUE(translated.success) << translated.error;
	EXPECT_FALSE(translated.has_geometry);
	EXPECT_EQ(plain, translated.text);
}

TEST(motion_track_geometry_tags, translates_origins_rectangles_and_inverse_clips) {
	auto const result = TransformGeometryTags(
		R"({note\org(+10,20)\clip(1,2,30,40)\iclip(-10,-20,0,0)\bord2}Text)",
		Translation(5, -3));
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_EQ(R"({note\org(15,17)\clip(6,-1,35,37)\iclip(-5,-23,5,-3)\bord2}Text)", result.text);
}

TEST(motion_track_geometry_tags, converts_rotated_rectangle_to_four_corner_clip) {
	Matrix3 transform({0, -1, 50, 1, 0, 3, 0, 0, 1});
	auto const result = TransformGeometryTags(R"({\clip(10,20,30,40)}Text)", transform);
	ASSERT_TRUE(result.success) << result.error;
	auto const path = OutputClip(result.text);
	ASSERT_EQ(5u, path.commands.size());
	ExpectPoint(path.commands[0].p1, 30, 13);
	ExpectPoint(path.commands[1].p1, 30, 33);
	ExpectPoint(path.commands[2].p1, 10, 33);
	ExpectPoint(path.commands[3].p1, 10, 13);
	EXPECT_EQ(PathVerb::Close, path.commands.back().verb);
}

TEST(motion_track_geometry_tags, preserves_subpixel_clip_translation) {
	auto const result = TransformGeometryTags(R"({\iclip(0,0,10,20)})", Translation(0.25, 0.5));
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_NE(std::string::npos, result.text.find("\\iclip("));
	auto const path = OutputClip(result.text);
	ASSERT_EQ(5u, path.commands.size());
	ExpectPoint(path.commands[0].p1, 0.25, 0.5);
	ExpectPoint(path.commands[2].p1, 10.25, 20.5);
}

TEST(motion_track_geometry_tags, composes_vector_scale_with_affine_shear_and_nonuniform_scale) {
	Matrix3 transform({2, 0.5, 5, 0, 3, -3, 0, 0, 1});
	auto const result = TransformGeometryTags(R"({\clip(2,m 0 0 l 20 0 20 20)})", transform);
	ASSERT_TRUE(result.success) << result.error;
	auto const path = OutputClip(result.text);
	ASSERT_EQ(4u, path.commands.size());
	ExpectPoint(path.commands[0].p1, 5, -3);
	ExpectPoint(path.commands[1].p1, 25, -3);
	ExpectPoint(path.commands[2].p1, 30, 27);
}

TEST(motion_track_geometry_tags, keeps_affine_beziers_and_multiple_contours) {
	Matrix3 transform({2, 0.5, 5, 0, 3, -3, 0, 0, 1});
	auto const result = TransformGeometryTags(
		R"({\clip(m 0 0 b 0 10 10 10 10 0 m 20 0 l 30 0 30 10)})", transform);
	ASSERT_TRUE(result.success) << result.error;
	auto const path = OutputClip(result.text);
	ASSERT_EQ(7u, path.commands.size());
	EXPECT_EQ(PathVerb::CubicTo, path.commands[1].verb);
	ExpectPoint(path.commands[1].p1, 10, 27);
	ExpectPoint(path.commands[1].p2, 30, 27);
	ExpectPoint(path.commands[1].p3, 25, -3);
	EXPECT_EQ(PathVerb::Close, path.commands[2].verb);
	EXPECT_EQ(PathVerb::MoveTo, path.commands[3].verb);
	ExpectPoint(path.commands[3].p1, 45, -3);
}

TEST(motion_track_geometry_tags, lowers_closed_and_extended_bspline_to_equivalent_beziers) {
	auto const result = TransformGeometryTags(
		R"({\clip(m 0 0 s 60 0 60 60 0 60 p -60 60 c)})", Translation(5, -3));
	ASSERT_TRUE(result.success) << result.error;
	auto const path = OutputClip(result.text);
	ASSERT_EQ(7u, path.commands.size());
	ExpectPoint(path.commands[0].p1, 55, 7);
	EXPECT_EQ(PathVerb::CubicTo, path.commands[1].verb);
	ExpectPoint(path.commands[1].p1, 65, 17);
	ExpectPoint(path.commands[1].p2, 65, 37);
	ExpectPoint(path.commands[1].p3, 55, 47);
	EXPECT_EQ(PathVerb::CubicTo, path.commands[5].verb);
	ExpectPoint(path.commands[5].p3, 55, 7);
	EXPECT_EQ(PathVerb::Close, path.commands[6].verb);
}

TEST(motion_track_geometry_tags, bounds_projective_bezier_error_after_serialization) {
	Matrix3 transform({1, 0.1, 5, 0.05, 1, -3, 0.006, 0.002, 1});
	constexpr double tolerance = 0.05;
	auto const result = TransformGeometryTags(
		R"({\clip(m 0 0 b 0 100 100 100 100 0)})", transform, tolerance);
	ASSERT_TRUE(result.success) << result.error;
	for (auto target : {drawing::AssDrawingCompatMode::Libass, drawing::AssDrawingCompatMode::VsFilter}) {
		SCOPED_TRACE(static_cast<int>(target));
		auto const path = OutputClip(result.text, target);
		ASSERT_GE(path.commands.size(), 3u);
		ASSERT_EQ(PathVerb::MoveTo, path.commands.front().verb);
		ASSERT_EQ(PathVerb::Close, path.commands.back().verb);
		std::vector<Point> outline{path.commands.front().p1};
		size_t points = 1;
		for (size_t i = 1; i + 1 < path.commands.size(); ++i) {
			auto const& cmd = path.commands[i];
			if (cmd.verb == PathVerb::LineTo) {
				outline.push_back(cmd.p1);
				++points;
				continue;
			}
			ASSERT_EQ(PathVerb::CubicTo, cmd.verb);
			points += 3;
			auto const start = outline.back();
			for (int j = 1; j <= 128; ++j) {
				double const t = j / 128.0, u = 1 - t;
				auto eval = [&](double Point::*axis) {
					return u * u * u * (start.*axis) + 3 * u * u * t * (cmd.p1.*axis)
						+ 3 * u * t * t * (cmd.p2.*axis) + t * t * t * (cmd.p3.*axis);
				};
				outline.push_back({.x = eval(&Point::x), .y = eval(&Point::y)});
			}
		}
		// Flattening this same source at 0.05 px required 57 serialized points.
		EXPECT_LT(points, 57u);
		std::vector<Point> reference;
		for (int sample = 0; sample <= 1000; ++sample) {
			double const t = sample / 1000.0;
			double const x = 300 * (1 - t) * t * t + 100 * t * t * t;
			double const y = 300 * (1 - t) * (1 - t) * t + 300 * (1 - t) * t * t;
			double const w = 1 + 0.006 * x + 0.002 * y;
			reference.push_back({.x = (x + 0.1 * y + 5) / w, .y = (0.05 * x + y - 3) / w});
		}
		auto check = [&](std::vector<Point> const& from, std::vector<Point> const& to) {
			for (auto const& p : from) {
				double distance = std::numeric_limits<double>::infinity();
				for (size_t i = 1; i < to.size(); ++i)
					distance = std::min(distance, Distance(p, to[i - 1], to[i]));
				ASSERT_LE(distance, tolerance) << p.x << ", " << p.y;
			}
		};
		check(reference, outline);
		check(outline, reference);
	}
}

TEST(motion_track_geometry_tags, projective_curves_reject_horizon_crossing_and_an_unusable_grid) {
	std::string const source = R"({\org(4,8)\clip(m 0 0 b 0 100 100 100 100 0)})";
	Matrix3 crossing({1, 0, 0, 0, 1, 0, 0, -0.02, 1});
	Matrix3 finite({1, 0, 0, 0, 1, 0, 0.006, 0.002, 1});
	for (auto const& result : {TransformGeometryTags(source, crossing), TransformGeometryTags(source, finite, 0.001)}) {
		EXPECT_FALSE(result.success);
		EXPECT_FALSE(result.error.empty());
		EXPECT_EQ(source, result.text);
	}
}

TEST(motion_track_geometry_tags, projects_rectangle_and_origin_with_homogeneous_division) {
	Matrix3 transform({1, 0, 0, 0, 1, 0, 0.01, 0, 1});
	auto const result = TransformGeometryTags(R"({\org(100,20)\clip(0,0,100,100)})", transform);
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_NE(std::string::npos, result.text.find("\\org(50,10)"));
	auto const path = OutputClip(result.text);
	ASSERT_EQ(5u, path.commands.size());
	ExpectPoint(path.commands[0].p1, 0, 0);
	ExpectPoint(path.commands[1].p1, 50, 0);
	ExpectPoint(path.commands[2].p1, 50, 50);
	ExpectPoint(path.commands[3].p1, 0, 100);
}

TEST(motion_track_geometry_tags, preserves_transform_timing_and_nested_origin) {
	auto const result = TransformGeometryTags(
		R"({\clip(0,0,20,20)\t(10,800,2,\clip(10,20,30,40)\blur3)\t(\org(10,20))}Text)",
		Translation(5, -3));
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_TRUE(result.has_animated_clip);
	EXPECT_EQ(R"({\clip(5,-3,25,17)\t(10,800,2,\clip(15,17,35,37)\blur3)\t(\org(15,17))}Text)", result.text);
}

TEST(motion_track_geometry_tags, rejects_unrepresentable_animated_clip_atomically) {
	std::string const text = R"({\org(10,20)\clip(0,0,20,20)\t(0,800,\clip(10,20,30,40))}Text)";
	Matrix3 transform({1, 0.5, 5, 0, 1, 3, 0, 0, 1});
	auto const result = TransformGeometryTags(text, transform);
	EXPECT_FALSE(result.success);
	EXPECT_TRUE(result.has_animated_clip);
	EXPECT_NE(std::string::npos, result.error.find("Animated rectangular clip"));
	EXPECT_EQ(text, result.text);
}

TEST(motion_track_geometry_tags, rejects_horizon_crossing_and_malformed_drawing_atomically) {
	std::string const text = R"({\org(0,20)\clip(0,0,100,100)}Text)";
	Matrix3 transform({1, 0, 3, 0, 1, 5, -0.02, 0, 1});
	auto const horizon = TransformGeometryTags(text, transform);
	EXPECT_FALSE(horizon.success);
	EXPECT_NE(std::string::npos, horizon.error.find("horizon"));
	EXPECT_EQ(text, horizon.text);
	std::string const malformed = R"({\org(10,20)\clip(m 0 0 l 20)}Text)";
	auto const invalid = TransformGeometryTags(malformed, Translation(5, -3));
	EXPECT_FALSE(invalid.success);
	EXPECT_NE(std::string::npos, invalid.error.find("Malformed vector clip"));
	EXPECT_EQ(malformed, invalid.text);
}

TEST(motion_track_geometry_tags, preserves_empty_rectangular_clip_under_rotation) {
	Matrix3 transform({0, -1, 50, 1, 0, 3, 0, 0, 1});
	auto const result = TransformGeometryTags(R"({\clip(20,20,10,10)\iclip(0,0,0,0)})", transform);
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_EQ(R"({\clip(0,0,0,0)\iclip(0,0,0,0)})", result.text);
}

TEST(visual_geometry_tags, rejects_nonfinite_affine_even_without_projected_points) {
	using drawing::Matrix3x2;
	for (auto const *text : {"plain", R"({\org(10,20)})", R"({\clip(20,20,10,10)})"}) {
		SCOPED_TRACE(text);
		PreparedAffineGeometry const geometry(text);
		for (auto member : {&Matrix3x2::m11, &Matrix3x2::m12, &Matrix3x2::m21, &Matrix3x2::m22, &Matrix3x2::dx, &Matrix3x2::dy}) {
			Matrix3x2 matrix;
			matrix.*member = std::numeric_limits<double>::quiet_NaN();
			auto const result = geometry.Transform(matrix, false);
			EXPECT_FALSE(result.success);
			EXPECT_FALSE(result.error.empty());
			EXPECT_EQ(text, result.text);
		}
	}
}

TEST(perspective_path_geometry, rejects_nonfinite_transform_even_for_empty_paths) {
	perspective::PathPrecision const precision{.max_coordinate = 100, .grid = 64, .tolerance = 0.05};
	drawing::PathData path;
	EXPECT_EQ(perspective::PathError::None, perspective::ProjectPath(Matrix3{}, path, precision));
	Matrix3 const invalid({1, 0, 0, 0, 1, 0, 0, std::numeric_limits<double>::infinity(), 1});
	EXPECT_EQ(perspective::PathError::InvalidTransform, perspective::ProjectPath(invalid, path, precision));
	EXPECT_TRUE(path.empty());
}

TEST(motion_track_geometry_tags, rejects_invalid_tolerance_and_unrepresentable_output) {
	std::string const text = R"({\org(10,20)})";
	EXPECT_FALSE(TransformGeometryTags(text, Translation(5, 3), 0).success);
	EXPECT_FALSE(TransformGeometryTags(text, Translation(5, 3), std::numeric_limits<double>::quiet_NaN()).success);
	auto const result = TransformGeometryTags(text, Translation(1e10, 0));
	EXPECT_FALSE(result.success);
	EXPECT_EQ(text, result.text);
	EXPECT_FALSE(TransformGeometryTags(R"({\clip(m 0 0 s 1e100 0 10 10 20 20)})", Translation(5, 3)).success);
}

TEST(motion_track_geometry_tags, equivalent_homographies_preserve_rectangles) {
	for (double k : {1., -1., 2., -2.}) {
		SCOPED_TRACE(k);
		Matrix3 const translate({k, 0, 5 * k, 0, k, -3 * k, 0, 0, k});
		for (auto const& [input, expected] : {
				 std::pair{R"({\clip(0,0,50,50)})", R"({\clip(5,-3,55,47)})"},
				 std::pair{R"({\iclip(0,0,50,50)})", R"({\iclip(5,-3,55,47)})"},
				 std::pair{R"({\clip(0,0,50,50)\clip(10,10,20,20)})", R"({\clip(5,-3,55,47)\clip(15,7,25,17)})"},
				 std::pair{R"({\clip(0,0,50,50)\t(0,500,\clip(30,20,10,5))})", R"({\clip(5,-3,55,47)\t(0,500,\clip(35,17,15,2))})"}}) {
			auto const result = TransformGeometryTags(input, translate);
			EXPECT_TRUE(result.success) << result.error;
			EXPECT_EQ(expected, result.text);
		}
		Matrix3 const scale({2 * k, 0, 0, 0, 3 * k, 0, 0, 0, k});
		EXPECT_EQ(R"({\clip(2,6,6,12)})", TransformGeometryTags(R"({\clip(1,2,3,4)})", scale).text);
	}
}

TEST(motion_track_geometry_tags, reflected_rectangles_require_safe_vector_conversion) {
	for (double k : {1., -1.}) {
		for (auto const& [x, y] : {std::pair{-k, k}, std::pair{k, -k}, std::pair{-k, -k}}) {
			Matrix3 const reflect({x, 0, 0, 0, y, 0, 0, 0, k});
			auto const result = TransformGeometryTags(R"({\clip(0,0,50,50)})", reflect);
			EXPECT_TRUE(result.success) << result.error;
			EXPECT_NE(std::string::npos, result.text.find("m "));
			for (auto text : {R"({\clip(0,0,50,50)\clip(10,10,20,20)})", R"({\clip(0,0,50,50)\t(0,500,\clip(30,20,10,5))})"}) {
				auto const rejected = TransformGeometryTags(text, reflect);
				EXPECT_FALSE(rejected.success);
				EXPECT_EQ(text, rejected.text);
			}
		}
	}
}

TEST(motion_track_geometry_tags, rejects_rectangle_conversion_that_changes_clip_precedence) {
	std::string const text = R"({\clip(0,0,50,50)\clip(10,10,20,20)})";
	Matrix3 transform({0, -1, 50, 1, 0, 3, 0, 0, 1});
	auto const result = TransformGeometryTags(text, transform);
	EXPECT_FALSE(result.success);
	EXPECT_NE(std::string::npos, result.error.find("precedence"));
	EXPECT_EQ(text, result.text);
}

TEST(motion_track_geometry_tags, retains_reversed_animated_rectangle_endpoints) {
	auto const result = TransformGeometryTags(
		R"({\clip(0,0,50,50)\t(0,500,\clip(30,20,10,5))})", Translation(5, -3));
	ASSERT_TRUE(result.success) << result.error;
	EXPECT_EQ(R"({\clip(5,-3,55,47)\t(0,500,\clip(35,17,15,2))})", result.text);
}
