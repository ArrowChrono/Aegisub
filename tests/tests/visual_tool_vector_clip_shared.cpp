#include <main.h>

#include "../../src/video_overlay_draw_context.h"
#include "../../src/visual_tool_vector_clip_shared.h"
#include "../../src/visual_ass_edit.h"
#include "../../src/ass_dialogue.h"

#include <array>
#include <cmath>
#include <limits>

namespace {
using namespace aegisub::visual_vector_clip;

using agi::ass::drawing::PathData;
using agi::ass::drawing::PathVerb;
using agi::ass::drawing::SamePoint;
PathData Path(std::string const& drawing) {
	ClipDecoder decoder;
	decoder.DecodeFromAss(drawing);
	return std::move(decoder.path);
}
std::string Encoded(PathData const& path) { return ClipCoordinates{}.Encode(path, 1); }

class VectorOverlayRecorder final : public VideoOverlayDrawContext {
	public:
	struct Paint {
		agi::Color colour;
		float alpha = 0;
		int width = 0;
	};
	struct Polygon {
		std::vector<float> points;
		std::vector<int> starts;
		std::vector<int> counts;
		Vector2D origin;
		Vector2D size;
		bool inverted;
		Paint line;
		Paint fill;
	};
	struct Shape {
		Vector2D first;
		Vector2D second;
		float radius;
		Paint line;
		Paint fill;
	};
	Paint line;
	Paint fill;
	std::vector<Polygon> polygons;
	std::vector<Shape> circles;
	std::vector<Shape> rectangles;
	std::vector<std::vector<Vector2D>> strips;
	std::vector<Paint> strip_paints;
	std::vector<std::pair<Vector2D, Vector2D>> dashes;
	void SetLineColour(agi::Color const& colour, float alpha, int width) override { line = {.colour = colour, .alpha = alpha, .width = width}; }
	void SetFillColour(agi::Color const& colour, float alpha) override { fill = {.colour = colour, .alpha = alpha, .width = 0}; }
	void SetInvert() override { ADD_FAILURE() << "Unexpected invert state"; }
	void ClearInvert() override { ADD_FAILURE() << "Unexpected invert state"; }
	void DrawLine(Vector2D first, Vector2D second) override { dashes.emplace_back(first, second); }
	void DrawLines(size_t dimension, float const *points, size_t count) override {
		ASSERT_EQ(2u, dimension);
		ASSERT_EQ(0u, count % 2);
		for (size_t index = 0; index < count; index += 2)
			dashes.emplace_back(Vector2D(points[index * 2], points[index * 2 + 1]),
								Vector2D(points[index * 2 + 2], points[index * 2 + 3]));
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		strips.emplace_back(points, points + count);
		strip_paints.push_back(line);
	}
	void DrawRectangle(Vector2D first, Vector2D second) override { rectangles.push_back({.first = first, .second = second, .radius = 0, .line = line, .fill = fill}); }
	void DrawPolygon(Vector2D const *, size_t) override { ADD_FAILURE() << "Expected one multi-polygon batch"; }
	void DrawMultiPolygon(std::vector<float> const& points, std::vector<int> const& starts,
						  std::vector<int> const& counts, Vector2D origin, Vector2D size, bool inverted) override {
		polygons.push_back({.points = points, .starts = starts, .counts = counts, .origin = origin, .size = size, .inverted = inverted, .line = line, .fill = fill});
	}
	void DrawCircle(Vector2D center, float radius) override { circles.push_back({.first = center, .second = {}, .radius = radius, .line = line, .fill = fill}); }
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override { ADD_FAILURE() << "Unexpected triangle"; }
	VideoOverlayTextExtent MeasureText(std::string const&, VideoOverlayTextStyle const&) override {
		ADD_FAILURE() << "Vector Clip has no text";
		return {};
	}
	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override { ADD_FAILURE() << "Vector Clip has no text"; }
};
}

TEST(visual_tool_vector_clip_shared, dense_hit_does_not_require_arc_length_subdivision) {
	using namespace agi::ass::drawing;
	PathData screen;
	for (int i = 0; i < 1000; ++i) {
		double x = 10. * i;
		screen.commands.push_back({.verb = PathVerb::MoveTo, .p1 = {.x = x, .y = 0}});
		screen.commands.push_back({.verb = PathVerb::CubicTo, .p1 = {.x = x, .y = 100}, .p2 = {.x = x + 10, .y = 100}, .p3 = {.x = x + 10, .y = 0}});
	}
	auto hit = HitSegment(screen, {5, 75}, .01);
	ASSERT_TRUE(hit);
	EXPECT_EQ(1u, hit->command);
	EXPECT_NEAR(.5, hit->parameter, 1e-6);
	screen.commands[2].p1.x = 5000000;
	EXPECT_THROW(static_cast<void>(HitSegment(screen, {5, 75}, .01)), std::invalid_argument);
}
TEST(visual_tool_vector_clip_shared, cubic_hit_agrees_with_workbench_between_sample_points) {
	auto spline = Path("m 0 0 b 0 1000 1000 1000 1000 0");
	Vector2D pointer(316.40625f, 703.125f);
	auto workbench = HitSegment(spline, pointer, .001);
	auto clip = FindClosest(spline, pointer);
	ASSERT_TRUE(workbench);
	ASSERT_TRUE(clip);
	EXPECT_NEAR(.375, clip->parameter, 1e-6);
	EXPECT_EQ(workbench->command, clip->curve_index);
	EXPECT_NEAR(workbench->parameter, clip->parameter, 1e-6);
	EXPECT_LT((clip->position - pointer).SquareLen(), 1e-5f);
}
TEST(visual_tool_vector_clip_shared, path_data_retains_legacy_codec_and_screen_hits) {
	ClipCoordinates coords{.video_position = {40, 30}, .video_size = {1280, 240}, .script_size = {640, 480}};
	ClipDecoder decoder{.coordinates = coords, .scale = 3};
	decoder.DecodeFromAss("m -8 16 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16");
	auto const& screen = decoder.path;
	ASSERT_EQ(5u, screen.commands.size());
	EXPECT_EQ("m -8 16 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16 ", coords.Encode(screen, 3));
	EXPECT_EQ(7u, MakeFeatures(screen).size());
	auto hit = HitSegment(screen, {46, 34}, 3);
	ASSERT_TRUE(hit);
	EXPECT_EQ(1u, hit->command);
	EXPECT_NEAR(.5, hit->parameter, 1e-6);
	EXPECT_FALSE(HitSegment(screen, {500, 500}, 12));
	EXPECT_FALSE(HitSegment({}, {0, 0}, 12));
}
TEST(visual_tool_vector_clip_shared, clip_codec_keeps_implicit_closes_and_rejects_explicit_close) {
	auto path = Path("m 10 20 l 30 40 50 60");
	ClipCoordinates coords;
	EXPECT_EQ("m 10 20 l 30 40 50 60 ", coords.Encode(path, 1));
	path.commands.push_back({.verb = agi::ass::drawing::PathVerb::Close});
	EXPECT_FALSE(IsEncodable(path, coords, 1));
	EXPECT_THROW(coords.Encode(path, 1), std::invalid_argument);
}
TEST(visual_tool_vector_clip_shared, codec_preserves_scale_subpaths_and_truncates_towards_zero) {
	ClipDecoder decoder{.coordinates = {.video_position = {40, 30}, .video_size = {1280, 240}, .script_size = {640, 480}}, .scale = 3};
	decoder.DecodeFromAss("m -8 16 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16");
	auto& cmds = decoder.path.commands;
	ASSERT_EQ(5u, cmds.size());
	EXPECT_TRUE(SamePoint(cmds[0].p1, {36, 32}));
	EXPECT_TRUE(SamePoint(cmds[1].p1, {56, 36}));
	EXPECT_TRUE(SamePoint(cmds[3].p1, {80, 29}));
	EXPECT_TRUE(SamePoint(cmds[4].p1, {88, 28}));
	EXPECT_TRUE(SamePoint(cmds[4].p2, {96, 30}));
	EXPECT_TRUE(SamePoint(cmds[4].p3, {104, 32}));
	auto encode = [](ClipDecoder const& d) { return BuildClipValue(d.coordinates.Encode(d.path, d.scale), d.scale); };
	EXPECT_EQ("(3,m -8 16 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16 )", encode(decoder));
	cmds[0].p1 = {.x = 39.25, .y = 29.8125};
	EXPECT_EQ("(3,m -1 -1 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16 )", encode(decoder));
	auto const original = decoder;
	decoder.coordinates = {};
	decoder.DecodeFromAss("m 4 8 l 12 16");
	EXPECT_EQ("(3,m 4 8 l 12 16 )", encode(decoder));
	EXPECT_EQ("(3,m -1 -1 l 32 48 64 16 m 80 -8 b 96 -16 112 0 128 16 )", encode(original));
	EXPECT_EQ(1, ClipDecoder{}.scale);
	EXPECT_EQ("()", encode({}));
}

TEST(visual_ass_edit, clip_writes_inherit_only_the_corresponding_mask_direction) {
	using namespace aegisub::visual_edit;
	for (auto const *source : {"No clip", R"({\iclip(m 0 0 l 3 4)}A)", R"({\iclip(1,2,3,4)}A)",
			R"({\iclip(m 1 2 l 3 4)\clip(1,2,3,4)}A)", R"({\clip(m 1 2 l 3 4)\iclip(1,2,3,4)}A)",
			R"(B{\iclip(m 0 0 l 1 2)}C)", R"({\iclip(m 1 2 l 3)}A)", R"({\clip(2junk,m 0 0 l 3 4)}A)"}) {
		SCOPED_TRACE(source);
		for (bool rectangle : {false, true}) {
			AssDialogue line{AssDialogueBase{}};
			line.Text = source;
			auto const original = ReadLine(line, nullptr, {640, 480});
			bool const inverse = rectangle ? original.clip.inverse : original.vector_clip.inverse;
			auto const value = rectangle ? "(20,30,40,50)" : "(m 10 20 l 30 40 )";
			auto const expected = SetOverride(std::string(source), inverse ? "\\iclip" : "\\clip", value);
			SetOverride(line, "\\clip", value, ClipDirection::Preserve);
			EXPECT_EQ(expected, line.Text.get());
		}
	}
}

TEST(visual_ass_edit, vector_admission_checks_the_selected_mask_after_float_rounding) {
	using namespace aegisub::visual_edit;
	EXPECT_TRUE(CanEditClip(R"({\clip(-2147483648,0,2147483520,1)})", true));
	EXPECT_FALSE(CanEditClip(R"({\clip(0,0,2147483647,1)})", true));
	EXPECT_TRUE(CanEditClip(R"({\clip(0,0,2147483647,1)\iclip(1,2,3,4)})", true));
	EXPECT_FALSE(CanEditClip(R"({\clip(0,0,1.5,1)\iclip(1,2,3,4)})", true));
	auto const *mixed = R"({\clip(0,0,2147483647,1)\iclip(3,m 0 0 l 8 8)\clip(2,m 0 0 l 4 4)})";
	EXPECT_TRUE(CanEditClip(mixed, true));
	EXPECT_EQ(3, ReadVectorClip(mixed).scale);
}

TEST(visual_ass_edit, active_vector_projection_preserves_preview_and_strict_admission) {
	ClipDecoder active{.coordinates = {.video_position = {8, 10}, .video_size = {960, 240}, .script_size = {640, 480}}};
	for (auto const *source : {R"({\clip(3,m 0 0 l 40 10 20 30)}A)", R"({\iclip(m 1 2 b 3 4 5 6 7 8)}B)",
			R"({\clip(31,m 0 0 l 1073741824 0)}C)", R"({\clip(1,2,3,4)}D)", R"({\clip(m 1 2 l 3)}E)",
			R"({\clip(m 0 0 s 1 2 3 4 5 6 l 9 10)}F)", R"({\clip(2junk,m 1 2 l 3 4)}G)", "No clip"}) {
		SCOPED_TRACE(source);
		auto const original = aegisub::visual_edit::ReadVectorClip(source);
		auto preview = active;
		preview.scale = original.scale;
		preview.DecodeFromAss(original.drawing);
		auto const clip = aegisub::visual_edit::ReadVectorClip(source, &active);
		EXPECT_EQ(original.editable, clip.editable);
		EXPECT_EQ(original.inverse, clip.inverse);
		EXPECT_EQ(preview.scale, active.scale);
		EXPECT_EQ(preview.coordinates.Encode(preview.path, preview.scale), active.coordinates.Encode(active.path, active.scale));
		EXPECT_TRUE(SamePath(preview.path, active.path));
	}
}

TEST(visual_tool_vector_clip_shared, decode_resets_partial_and_unsupported_groups) {
	auto path = Path("m -.5 +1.25 b 1 2 3 s 1 2 3 4 5 6 7 8 l 3e1 4.5 5 6");
	ASSERT_EQ(3u, path.commands.size());
	EXPECT_TRUE(SamePoint(path.commands[0].p1, {-.5, 1.25}));
	EXPECT_TRUE(SamePoint(path.commands[1].p1, {30, 4.5}));
	EXPECT_TRUE(SamePoint(path.commands[2].p1, {5, 6}));
}

TEST(visual_tool_vector_clip_shared, codec_admission_requires_complete_supported_finite_groups) {
	std::array<char const *, 7> const accepted{
		"m -2147483648.75 2147483520",
		"", "m 0 0", "m -1.5 2.25 l 30 40 50 60",
		"m 1 2 3 4 l 5 6",
		"m 0 0 b 10 0 20 10 30 10 40 10 50 0 60 0", "m 0 0 l 10 10 m 50 60 l 70 80"};
	for (size_t index = 0; index < accepted.size(); ++index) {
		SCOPED_TRACE(index);
		EXPECT_TRUE(IsEditableDrawing(accepted[index], 1));
	}
	std::array<char const *, 21> const rejected{
		"m -2147483649 0", "m 2147483647 0",
		"m", "m 0", "m 0 0 l", "m 0 0 l 2", "m 0 0 b 1 2 3 4 5",
		"m 0 0 b 1 2 3 4 5 6 7", "m 0 0 n 10 10", "m 0 0 s 10 10 20 20 30 30",
		"m 0 0 p 10 10", "m 0 0 c", "m 0 0 q 1 2", "m 0 0 garbage",
		"m NaN 0", "m 0 inf", "m 1e100 0", "m 0 0 l 2147483648 0", "m 0 0 b 1 2 m 3 4",
		"l 20 30", "b 0 0 10 10 20 20"};
	for (size_t index = 0; index < rejected.size(); ++index) {
		SCOPED_TRACE(index);
		EXPECT_FALSE(IsEditableDrawing(rejected[index], 1));
	}
}

TEST(visual_tool_vector_clip_shared, encodability_checks_only_used_points_and_scaled_signed_integer_bounds) {
	PathData path;
	int scale = 1;
	path.commands.push_back({.verb = PathVerb::MoveTo, .p1 = {.x = -2147483648.f, .y = 2147483520.f}});
	ASSERT_TRUE(IsEncodable(path, {}, scale));
	path.commands[0].p2 = {.x = std::numeric_limits<float>::quiet_NaN(), .y = 0.f};
	EXPECT_TRUE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = 2147483648.f, .y = 0.f};
	EXPECT_FALSE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = std::nextafter(-2147483648.f, -std::numeric_limits<float>::infinity()), .y = 0.f};
	EXPECT_FALSE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = 0.f, .y = std::numeric_limits<float>::infinity()};
	EXPECT_FALSE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = std::numeric_limits<float>::quiet_NaN(), .y = 0.f};
	EXPECT_FALSE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = 536870912.f, .y = 0.f};
	scale = 3;
	EXPECT_FALSE(IsEncodable(path, {}, scale));
	path.commands[0].p1 = {.x = 536870880.f, .y = 0.f};
	EXPECT_TRUE(IsEncodable(path, {}, scale));
	path.commands.push_back({.verb = PathVerb::CubicTo, .p1 = {.x = 1, .y = 1}, .p2 = {.x = 2, .y = 2}, .p3 = {.x = 3, .y = 3}});
	path.commands.back().p2 = {.x = std::numeric_limits<float>::infinity(), .y = 0.f};
	EXPECT_FALSE(IsEncodable(path, {}, scale));
}

TEST(visual_tool_vector_clip_shared, features_identify_move_line_and_bicubic_handles_with_strict_hit_boundaries) {
	auto path = Path("m 10 20 l 30 40 b 50 60 70 80 90 100");
	auto features = MakeFeatures(path);
	ASSERT_EQ(5u, features.size());
	std::array<Vector2D, 5> const points{Vector2D(10, 20), Vector2D(30, 40), Vector2D(50, 60), Vector2D(70, 80), Vector2D(90, 100)};
	std::array<size_t, 5> const curves{0, 1, 2, 2, 2};
	std::array<int, 5> const parts{0, 1, 1, 2, 3};
	for (size_t index = 0; index < features.size(); ++index) {
		EXPECT_EQ(points[index], features[index].position);
		EXPECT_EQ(curves[index], features[index].curve_index);
		EXPECT_EQ(parts[index], features[index].point);
		EXPECT_EQ(index == 2 || index == 3, features[index].square);
		EXPECT_FALSE(features[index].selected);
		EXPECT_FALSE(features[index].active);
	}
	EXPECT_EQ(std::optional<size_t>(2), HitTest(features, {52.9f, 62.9f}));
	EXPECT_FALSE(HitTest(features, {53, 60}));
	EXPECT_EQ(std::optional<size_t>(0), HitTest(features, {12, 22}));
	EXPECT_FALSE(HitTest(features, {13, 20}));
	EXPECT_FALSE(HitTest(features, {12.5f, 22.5f}));
	EXPECT_FALSE(HitTest(features, {std::numeric_limits<float>::quiet_NaN(), 20.f}));
	features[4].position = features[0].position;
	EXPECT_EQ(std::optional<size_t>(4), HitTest(features, {10, 20}));
	std::vector<Feature> appended;
	AppendFeatures(path, 2, appended);
	ASSERT_EQ(3u, appended.size());
	EXPECT_EQ(Vector2D(50, 60), appended[0].position);
	EXPECT_EQ(Vector2D(90, 100), appended[2].position);
}

TEST(visual_tool_vector_clip_shared, path_handles_allow_near_misses_without_stealing_closer_points) {
	auto features = MakeFeatures(Path("m 10 20 l 19 20"));
	EXPECT_FALSE(HitTest(features, {14, 20}));
	EXPECT_EQ(0u, HitTest(features, {14, 20}, 6));
	EXPECT_EQ(1u, HitTest(features, {15, 20}, 6));
	EXPECT_FALSE(HitTest(features, {26, 20}, 6));
}

TEST(visual_tool_vector_clip_shared, legacy_mode_ids_and_path_handles_survive_migration) {
	std::array modes{Mode::Drag, Mode::Line, Mode::Bicubic, Mode::Convert, Mode::Insert, Mode::Remove, Mode::Freehand, Mode::FreehandSmooth, Mode::Move};
	for (size_t i = 0; i < modes.size(); ++i) EXPECT_EQ(i, static_cast<size_t>(modes[i]));
	auto legacy = Path("m 10 20 l 30 40 b 50 60 70 80 90 100");
	auto handles = MakeFeatures(legacy);
	std::array<Feature, 5> old{{{.curve_index = 0, .point = 0, .position = {10, 20}}, {.curve_index = 1, .point = 1, .position = {30, 40}}, {.curve_index = 2, .point = 1, .position = {50, 60}, .square = true}, {.curve_index = 2, .point = 2, .position = {70, 80}, .square = true}, {.curve_index = 2, .point = 3, .position = {90, 100}}}};
	ASSERT_EQ(old.size(), handles.size());
	for (size_t i = 0; i < old.size(); ++i) {
		EXPECT_EQ(old[i].position, handles[i].position);
		EXPECT_EQ(old[i].curve_index, handles[i].curve_index);
		EXPECT_EQ(old[i].point, handles[i].point);
		EXPECT_EQ(old[i].square, handles[i].square);
	}
}

TEST(visual_tool_vector_clip_shared, box_shrink_and_toggle_preserve_prior_selection) {
	auto handles = MakeFeatures(Path("m 0 0 l 10 10 20 20"));
	NodeSelection initial{{2, 1}};
	auto expanded = BoxSelection(handles, {0, 0}, {20, 20}, initial);
	EXPECT_EQ(3u, expanded.size());
	auto shrunk = BoxSelection(handles, {0, 0}, {5, 5}, initial);
	EXPECT_EQ((NodeSelection{{0, 0}, {2, 1}}), shrunk);
	EXPECT_EQ(shrunk, ClickSelection(shrunk, {0, 0}, true, true));
	EXPECT_EQ(initial, ClickSelection(shrunk, {0, 0}, true, false));
	EXPECT_EQ((NodeSelection{{0, 0}}), ClickSelection(shrunk, {0, 0}, false, false));
}

TEST(visual_tool_vector_clip_shared, constraints_are_opt_in_for_existing_clip_handles) {
	auto path = Path("m 0 0 b 5 0 10 0 20 0 30 0 35 0 40 0");
	std::vector<aegisub::drawing::Handle> handles;
	EXPECT_FALSE(MoveNode(path, handles, {1, 2}, {.x = 10, .y = 10}, false));
	EXPECT_DOUBLE_EQ(0, path.commands[2].p1.y);
	ASSERT_TRUE(CycleConstraint(path, handles, {1, 3}));
	ASSERT_TRUE(CycleConstraint(path, handles, {1, 3}));
	EXPECT_TRUE(MoveNode(path, handles, {1, 2}, {.x = 15, .y = 10}, false));
	EXPECT_DOUBLE_EQ(-10, path.commands[2].p1.y);
	EXPECT_TRUE(MoveNode(path, handles, {1, 2}, {.x = 15, .y = 15}, true));
	EXPECT_DOUBLE_EQ(-10, path.commands[2].p1.y);
	EXPECT_FALSE(CycleConstraint(path, handles, {2, 3}));
}

TEST(visual_tool_vector_clip_shared, path_edits_preserve_contours_and_legacy_controls) {
	using namespace agi::ass::drawing;
	auto data = Path("m 0 0 l 80 0 m 90 90 l 100 100");
	ASSERT_TRUE(EditSegment(data, 1, .5, Mode::Convert));
	EXPECT_EQ("m 0 0 b 20 0 60 0 80 0 m 90 90 l 100 100 ", Encoded(data));
	EXPECT_FALSE(EditSegment(data, 1, 0, Mode::Insert));
	ASSERT_TRUE(EditSegment(data, 1, .5, Mode::Insert));
	EXPECT_DOUBLE_EQ(40, data.commands[1].p3.x);
	ASSERT_TRUE(RemovePoint(data, 1, 3));
	EXPECT_EQ("m 0 0 b 20 0 60 0 80 0 m 90 90 l 100 100 ", Encoded(data));
	ASSERT_TRUE(RemovePoint(data, 0, 0));
	EXPECT_EQ(PathVerb::MoveTo, data.commands[0].verb);
	EXPECT_DOUBLE_EQ(80, data.commands.front().p1.x);
	EXPECT_DOUBLE_EQ(90, data.commands[1].p1.x);
}

TEST(visual_tool_vector_clip_shared, box_bounds_are_inclusive_on_all_edges) {
	EXPECT_TRUE(InBox({10, 20}, {30, 40}, {10, 20}));
	EXPECT_TRUE(InBox({10, 20}, {30, 40}, {30, 40}));
	EXPECT_TRUE(InBox({10, 20}, {30, 40}, {20, 30}));
	EXPECT_FALSE(InBox({10, 20}, {30, 40}, {9.99f, 30.f}));
	EXPECT_FALSE(InBox({10, 20}, {30, 40}, {30.01f, 30.f}));
	EXPECT_FALSE(InBox({10, 20}, {30, 40}, {20.f, 19.99f}));
	EXPECT_FALSE(InBox({10, 20}, {30, 40}, {20.f, 40.01f}));
}

TEST(visual_tool_vector_clip_shared, moving_endpoints_reconnects_adjacent_segments_without_bridging_subpaths) {
	auto path = Path("m 10 20 l 30 40 b 40 50 50 60 60 70 m 100 110 l 120 130");
	std::vector<aegisub::drawing::Handle> handles;
	MoveNode(path, handles, {0, 0}, {.x = 11, .y = 22}, false);
	MoveNode(path, handles, {1, 1}, {.x = 33, .y = 44}, false);
	MoveNode(path, handles, {2, 1}, {.x = 45, .y = 55}, false);
	MoveNode(path, handles, {2, 2}, {.x = 65, .y = 75}, false);
	MoveNode(path, handles, {2, 3}, {.x = 80, .y = 90}, false);
	EXPECT_EQ("m 11 22 l 33 44 b 45 55 65 75 80 90 m 100 110 l 120 130 ", Encoded(path));
	MoveNode(path, handles, {3, 0}, {.x = 101, .y = 112}, false);
	EXPECT_TRUE(SamePoint(path.commands[2].p3, {80, 90}));
	EXPECT_TRUE(SamePoint(path.commands[3].p1, {101, 112}));
	EXPECT_EQ("m 11 22 l 33 44 b 45 55 65 75 80 90 m 101 112 l 120 130 ", Encoded(path));
}

TEST(visual_tool_vector_clip_shared, append_line_move_and_bicubic_use_previous_segment_tangent) {
	agi::ass::drawing::PathData path;
	Append(path, Mode::Line, {10, 20});
	UpdateAppend(path, Mode::Line, {20, 30});
	ASSERT_EQ(1u, path.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, path.commands[0].verb);
	EXPECT_TRUE(SamePoint(path.commands[0].p1, {20, 30}));
	Append(path, Mode::Line, {100, 30});
	UpdateAppend(path, Mode::Line, {100, 30});
	Append(path, Mode::Bicubic, {100, 110});
	UpdateAppend(path, Mode::Bicubic, {100, 110});
	ASSERT_EQ(3u, path.commands.size());
	EXPECT_TRUE(SamePoint(path.commands[1].p1, {100, 30}));
	EXPECT_TRUE(SamePoint(path.commands[2].p1, {120, 30}));
	EXPECT_TRUE(SamePoint(path.commands[2].p2, {100, 90}));
	EXPECT_TRUE(SamePoint(path.commands[2].p3, {100, 110}));
	UpdateAppend(path, Mode::Bicubic, {100, 70});
	EXPECT_TRUE(SamePoint(path.commands[2].p1, {110, 30}));
	EXPECT_TRUE(SamePoint(path.commands[2].p2, {100, 60}));
	Append(path, Mode::Move, {200, 150});
	EXPECT_EQ(PathVerb::MoveTo, path.commands.back().verb);
	EXPECT_TRUE(SamePoint(path.commands.back().p1, {200, 150}));
	EXPECT_EQ("m 20 30 l 100 30 b 110 30 100 60 100 70 m 200 150 ", Encoded(path));
}

TEST(visual_tool_vector_clip_shared, convert_and_split_use_literal_bezier_geometry_and_preserve_point_split) {
	auto path = Path("m 0 0 l 80 0");
	EXPECT_FALSE(Convert(path, {.curve_index = 0, .parameter = 0, .position = {0, 0}}));
	auto point_split = path;
	EXPECT_TRUE(Insert(point_split, {.curve_index = 0, .parameter = 0, .position = {0, 0}}));
	EXPECT_EQ("m 0 0 0 0 l 80 0 ", Encoded(point_split));
	ASSERT_TRUE(Convert(path, {.curve_index = 1, .parameter = .5f, .position = {40, 0}}));
	EXPECT_EQ("m 0 0 b 20 0 60 0 80 0 ", Encoded(path));
	ASSERT_TRUE(Convert(path, {.curve_index = 1, .parameter = .5f, .position = {40, 0}}));
	EXPECT_EQ("m 0 0 l 80 0 ", Encoded(path));
	ASSERT_TRUE(Insert(path, {.curve_index = 1, .parameter = .25f, .position = {20, 0}}));
	EXPECT_EQ("m 0 0 l 20 0 80 0 ", Encoded(path));

	path = Path("m 0 0 b 0 80 80 80 80 0");
	ASSERT_TRUE(Insert(path, {.curve_index = 1, .parameter = .5f, .position = {40, 60}}));
	ASSERT_EQ(3u, path.commands.size());
	EXPECT_EQ("m 0 0 b 0 40 20 60 40 60 60 60 80 40 80 0 ", Encoded(path));
	EXPECT_TRUE(SamePoint(path.commands[1].p3, {40, 60}));
}

TEST(visual_tool_vector_clip_shared, appending_a_cubic_excludes_its_generated_controls_and_extrema) {
	auto path = Path("m 0 0 l 100 0");
	Append(path, Mode::Bicubic, {88, 0});
	UpdateAppend(path, Mode::Bicubic, {88, 0});
	SnapSettings settings{.canvas = false, .grid = false};
	auto pending = PendingAppendNodes(path);
	auto snap = [&](Vector2D pointer) { return SnapTarget(path, pointer, {1, 1}, {640, 480}, settings, pending); };
	EXPECT_FALSE(snap({88, 0}));
	// Isolate the overshoot at x = 100.477 from the previous node and handles.
	settings.nodes = false;
	EXPECT_FALSE(snap({105.25f, 0.f}));
	settings.nodes = true;
	auto prior = snap({101, 0});
	ASSERT_TRUE(prior);
	EXPECT_EQ(Vector2D(100, 0), prior->position);
}

TEST(visual_tool_vector_clip_shared, snap_priority_exclusion_grid_and_feedback) {
	auto data = Path("m 0 0 l 100 100 m 0 100 l 100 0 m 52 51");
	SnapSettings settings;
	auto snap = [&](Vector2D p, NodeSelection const& selected = {}) { return SnapTarget(data, p, {1, 1}, {640, 480}, settings, selected); };
	auto node = snap({50, 50});
	ASSERT_TRUE(node);
	EXPECT_EQ(aegisub::drawing::SnapKind::Node, node->kind);
	EXPECT_EQ(Vector2D(52, 51), node->position);
	auto cross = snap({51, 52}, {{4, 0}});
	ASSERT_TRUE(cross);
	EXPECT_EQ(aegisub::drawing::SnapKind::Intersection, cross->kind);
	EXPECT_EQ(Vector2D(50, 50), cross->position);
	VectorOverlayRecorder draw;
	DrawSnap(draw, *cross, {640, 480}, agi::Color(20, 40, 60));
	EXPECT_GE(draw.dashes.size(), 2u);
	auto grid = snap({113, 135});
	ASSERT_TRUE(grid);
	EXPECT_EQ(Vector2D(110, 135), grid->position);
	settings.grid = false;
	EXPECT_FALSE(snap({113, 135}));
	auto center = snap({317, 241});
	ASSERT_TRUE(center);
	EXPECT_EQ(Vector2D(320, 240), center->position);
	settings.canvas = false;
	EXPECT_FALSE(snap({317, 241}));
	settings.nodes = false;
	settings.geometry.intersections = false;
	EXPECT_FALSE(snap({50, 50}));
}

TEST(visual_tool_vector_clip_shared, clip_edits_keep_scale_truncation_ties_and_endpoint_splits) {
	auto data = Path("m -9 -4 l 5 6 m 5 6 l 9 6");
	auto hit = FindClosest(data, {5, 6});
	ASSERT_TRUE(hit);
	EXPECT_EQ(1u, hit->curve_index);
	EXPECT_FALSE(hit->closing);
	ASSERT_TRUE(Insert(data, *hit));
	EXPECT_EQ("m -9 -4 l 5 6 5 6 m 5 6 l 9 6 ", Encoded(data));
	Append(data, Mode::Line, {-1.375f, 1.375f});
	EXPECT_EQ("(2,m -18 -8 l 10 12 10 12 m 10 12 l 18 12 -2 2 )", BuildClipValue(ClipCoordinates{}.Encode(data, 2), 2));
}

TEST(visual_tool_vector_clip_shared, admission_scale_accepts_only_positive_signed_power_of_two_range) {
	for (int scale : {1, 2, 3, 30, 31}) {
		SCOPED_TRACE(scale);
		EXPECT_TRUE(IsEditableDrawing("m 0 0 l 16 32", scale));
		EXPECT_TRUE(IsEditableDrawing("", scale));
	}
	for (int scale : {0, -1, 32, 33, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()}) {
		SCOPED_TRACE(scale);
		EXPECT_FALSE(IsEditableDrawing("m 0 0 l 16 32", scale));
		EXPECT_FALSE(IsEditableDrawing("", scale));
	}
}

TEST(visual_tool_vector_clip_shared, each_subpath_closing_hit_inserts_before_its_next_move_and_never_global_diagonal) {
	auto path = Path("m 10 10 l 90 10 90 90 m 210 210 l 290 210 290 290");
	auto first = FindClosest(path, {50, 50});
	ASSERT_TRUE(first);
	ASSERT_TRUE(first->closing);
	EXPECT_EQ(0u, first->closing->first);
	EXPECT_EQ(2u, first->closing->last);
	EXPECT_EQ(Vector2D(50, 50), first->position);
	EXPECT_FLOAT_EQ(.5f, first->parameter);
	ASSERT_TRUE(Insert(path, *first));
	EXPECT_EQ("m 10 10 l 90 10 90 90 50 50 m 210 210 l 290 210 290 290 ", Encoded(path));
	auto second = FindClosest(path, {250, 250});
	ASSERT_TRUE(second);
	ASSERT_TRUE(second->closing);
	EXPECT_EQ(4u, second->closing->first);
	EXPECT_EQ(6u, second->closing->last);
	EXPECT_EQ(Vector2D(250, 250), second->position);
	EXPECT_FLOAT_EQ(.5f, second->parameter);
	ASSERT_TRUE(Insert(path, *second));
	EXPECT_EQ("m 10 10 l 90 10 90 90 50 50 m 210 210 l 290 210 290 290 250 250 ", Encoded(path));
	auto gap = FindClosest(path, {150, 150});
	ASSERT_TRUE(gap);
	EXPECT_NE(Vector2D(150, 150), gap->position);
	EXPECT_EQ(Vector2D(90, 90), gap->position);
	EXPECT_FALSE(gap->closing);
}

TEST(visual_tool_vector_clip_shared, closest_and_insert_use_implicit_closing_edge_without_converting_it) {
	auto path = Path("m 10 10 l 90 10 90 90");
	auto nearest = FindClosest(path, {50, 50});
	ASSERT_TRUE(nearest);
	EXPECT_EQ(Vector2D(50, 50), nearest->position);
	EXPECT_FLOAT_EQ(.5f, nearest->parameter);
	auto const original = Encoded(path);
	EXPECT_FALSE(Convert(path, *nearest));
	EXPECT_EQ(original, Encoded(path));
	ASSERT_TRUE(Insert(path, *nearest));
	EXPECT_EQ("m 10 10 l 90 10 90 90 50 50 ", Encoded(path));
	EXPECT_FALSE(FindClosest({}, {10, 10}));
}

TEST(visual_tool_vector_clip_shared, remove_controls_endpoints_and_moves_reconnects_only_owned_segments) {
	auto controls = Path("m 0 0 b 20 30 40 30 60 0 l 90 0");
	for (int point : {1, 2}) {
		SCOPED_TRACE(point);
		auto path = controls;
		ASSERT_TRUE(RemovePoint(path, 1, point));
		EXPECT_EQ("m 0 0 l 60 0 90 0 ", Encoded(path));
	}
	ASSERT_TRUE(RemovePoint(controls, 1, 3));
	EXPECT_EQ("m 0 0 l 90 0 ", Encoded(controls));
	EXPECT_TRUE(SamePoint(controls.commands[0].p1, {0, 0}));
	auto path = Path("m 10 10 l 30 30 50 50 m 100 100 l 120 120");
	ASSERT_TRUE(RemovePoint(path, 0, 0));
	EXPECT_EQ("m 30 30 l 50 50 m 100 100 l 120 120 ", Encoded(path));
	ASSERT_TRUE(RemovePoint(path, 1, 1));
	EXPECT_EQ("m 30 30 100 100 l 120 120 ", Encoded(path));
	EXPECT_TRUE(SamePoint(path.commands[1].p1, {100, 100}));
	auto const unchanged = Encoded(path);
	EXPECT_FALSE(RemovePoint(path, 20, 0));
	EXPECT_FALSE(RemovePoint(path, 0, 3));
	EXPECT_EQ(unchanged, Encoded(path));
	auto singleton = Path("m 8 9");
	ASSERT_TRUE(RemovePoint(singleton, 0, 0));
	EXPECT_TRUE(singleton.empty());
	EXPECT_EQ("()", BuildClipValue(Encoded(singleton), 1));
	EXPECT_FALSE(RemovePoint(singleton, 0, 0));
}

TEST(visual_tool_vector_clip_shared, workbench_freehand_keeps_strict_spacing_and_final_residual) {
	auto path = Path("m 0 0");
	EXPECT_FALSE(SampleFreehand(path, {15, 0}, 225, FreehandSampling::Workbench, false));
	EXPECT_TRUE(SampleFreehand(path, {16, 0}, 256, FreehandSampling::Workbench, false));
	EXPECT_TRUE(SampleFreehand(path, {16, 1}, 1, FreehandSampling::Workbench, true));
	EXPECT_EQ("m 0 0 l 16 0 16 1 ", Encoded(path));
}
TEST(visual_tool_vector_clip_shared, freehand_uses_screen_distance_boundary_and_keeps_final_residual) {
	auto path = Path("m 100 100 l 200 100");
	BeginFreehand(path, {0, 0});
	EXPECT_EQ("m 0 0 ", Encoded(path));
	EXPECT_FALSE(UpdateFreehand(path, Mode::Freehand, {29.99f, 0.f}, false));
	EXPECT_EQ(1u, path.commands.size());
	EXPECT_TRUE(UpdateFreehand(path, Mode::Freehand, {18, 24}, false));
	EXPECT_EQ("m 0 0 l 18 24 ", Encoded(path));
	EXPECT_FALSE(UpdateFreehand(path, Mode::Freehand, {18, 24}, true));
	EXPECT_EQ(2u, path.commands.size());
	EXPECT_TRUE(UpdateFreehand(path, Mode::Freehand, {20, 25}, true));
	EXPECT_EQ("m 0 0 l 18 24 20 25 ", Encoded(path));
}

TEST(visual_tool_vector_clip_shared, smooth_freehand_uses_sixty_pixel_spacing_and_literal_curve_controls) {
	agi::ass::drawing::PathData path;
	BeginFreehand(path, {0, 0});
	EXPECT_FALSE(UpdateFreehand(path, Mode::FreehandSmooth, {59.99f, 0.f}, false));
	EXPECT_TRUE(UpdateFreehand(path, Mode::FreehandSmooth, {60, 0}, false));
	EXPECT_EQ("m 0 0 l 60 0 ", Encoded(path));
	BeginFreehand(path, {0, 0});
	ASSERT_TRUE(UpdateFreehand(path, Mode::FreehandSmooth, {120, 0}, false));
	ASSERT_TRUE(UpdateFreehand(path, Mode::FreehandSmooth, {120, 120}, false));
	ASSERT_TRUE(UpdateFreehand(path, Mode::FreehandSmooth, {0, 120}, false));
	ASSERT_TRUE(UpdateFreehand(path, Mode::FreehandSmooth, {0, 0}, true));
	ASSERT_EQ(5u, path.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, path.commands[0].verb);
	EXPECT_EQ(PathVerb::CubicTo, path.commands[1].verb);
	EXPECT_TRUE(SamePoint(path.commands[1].p1, {60, 0}));
	EXPECT_TRUE(SamePoint(path.commands[1].p2, {90, -30}));
	EXPECT_TRUE(SamePoint(path.commands[1].p3, {120, 0}));
	EXPECT_TRUE(SamePoint(path.commands[4].p1, {-30, 90}));
	EXPECT_TRUE(SamePoint(path.commands[4].p2, {0, 60}));
	EXPECT_TRUE(SamePoint(path.commands[4].p3, {0, 0}));
}

TEST(visual_tool_vector_clip_shared, overlay_batches_subpaths_inverse_shading_and_literal_feature_colours) {
	auto path = Path("m 10 20 l 30 20 30 40 m 100 120 l 130 120");
	auto features = MakeFeatures(path);
	features[0].selected = true;
	features[1].selected = true;
	features[1].active = true;
	for (bool inverse : {false, true}) {
		VectorOverlayRecorder draw;
		DrawOverlay(draw, {.path = path, .features = features, .inverse = inverse, .video_position = {8, 9}, .video_size = {640, 360}, .line_colour = agi::Color(10, 20, 30), .highlight_primary = agi::Color(40, 50, 60), .highlight_secondary = agi::Color(70, 80, 90), .shaded_alpha = .375f});
		ASSERT_EQ(1u, draw.polygons.size());
		auto const& polygon = draw.polygons[0];
		EXPECT_EQ((std::vector<float>{10, 20, 30, 20, 30, 40, 100, 120, 130, 120}), polygon.points);
		EXPECT_EQ((std::vector<int>{0, 3}), polygon.starts);
		EXPECT_EQ((std::vector<int>{3, 2}), polygon.counts);
		EXPECT_EQ(Vector2D(8, 9), polygon.origin);
		EXPECT_EQ(Vector2D(640, 360), polygon.size);
		EXPECT_EQ(!inverse, polygon.inverted);
		EXPECT_EQ(agi::Color(10, 20, 30), polygon.line.colour);
		EXPECT_FLOAT_EQ(.5f, polygon.line.alpha);
		EXPECT_EQ(2, polygon.line.width);
		EXPECT_EQ(agi::Color(0, 0, 0), polygon.fill.colour);
		EXPECT_FLOAT_EQ(.375f, polygon.fill.alpha);
		ASSERT_EQ(5u, draw.circles.size());
		EXPECT_EQ(agi::Color(70, 80, 90), draw.circles[0].fill.colour);
		EXPECT_EQ(agi::Color(40, 50, 60), draw.circles[1].fill.colour);
		EXPECT_EQ(agi::Color(10, 20, 30), draw.circles[2].fill.colour);
		EXPECT_EQ(Vector2D(10, 20), draw.circles[0].first);
		EXPECT_FLOAT_EQ(3, draw.circles[0].radius);
		EXPECT_FLOAT_EQ(.6f, draw.circles[0].fill.alpha);
		EXPECT_TRUE(draw.rectangles.empty());
		EXPECT_TRUE(draw.dashes.empty());
	}
}

TEST(visual_tool_vector_clip_shared, overlay_highlights_selected_segment_and_draws_insert_marker) {
	auto path = Path("m 10 10 l 90 10 90 90");
	auto features = MakeFeatures(path);
	VectorOverlayRecorder draw;
	DrawOverlay(draw, {.path = path, .features = features, .mode = Mode::Insert, .video_size = {640, 480}, .pointer = {50, 12}, .pointer_valid = true, .line_colour = agi::Color(10, 20, 30), .highlight_primary = agi::Color(40, 50, 60), .highlight_secondary = agi::Color(70, 80, 90)});
	ASSERT_EQ(1u, draw.strips.size());
	EXPECT_EQ((std::vector<Vector2D>{{10, 10}, {90, 10}}), draw.strips[0]);
	EXPECT_EQ(agi::Color(70, 80, 90), draw.strip_paints[0].colour);
	EXPECT_EQ(2, draw.strip_paints[0].width);
	ASSERT_EQ(4u, draw.circles.size());
	EXPECT_EQ(Vector2D(50, 10), draw.circles.back().first);
	EXPECT_FLOAT_EQ(4, draw.circles.back().radius);
	EXPECT_FLOAT_EQ(0, draw.circles.back().fill.alpha);
}

TEST(visual_tool_vector_clip_shared, overlay_bicubic_controls_box_and_append_preview_keep_literal_dash_endpoints) {
	auto path = Path("m 10 10 b 22 10 34 22 34 34");
	auto features = MakeFeatures(path);
	VectorOverlayRecorder draw;
	DrawOverlay(draw, {.path = path, .features = features, .video_size = {640, 480}, .line_colour = agi::Color(10, 20, 30)});
	ASSERT_EQ(2u, draw.rectangles.size());
	EXPECT_EQ(Vector2D(19, 7), draw.rectangles[0].first);
	EXPECT_EQ(Vector2D(25, 13), draw.rectangles[0].second);
	EXPECT_EQ(Vector2D(31, 19), draw.rectangles[1].first);
	EXPECT_EQ(Vector2D(37, 25), draw.rectangles[1].second);
	EXPECT_EQ((std::vector<std::pair<Vector2D, Vector2D>>{
				  {{10, 10}, {16, 10}}, {{34, 22}, {34, 28}}}),
			  draw.dashes);

	auto line_path = Path("m 10 10 l 22 10");
	auto line_features = MakeFeatures(line_path);
	VectorOverlayRecorder box;
	DrawOverlay(box, {.path = line_path, .features = line_features, .mode = Mode::Drag, .video_size = {640, 480}, .pointer = {42, 42}, .pointer_valid = true, .holding = true, .drag_start = {30, 30}});
	EXPECT_EQ((std::vector<std::pair<Vector2D, Vector2D>>{
				  {{30, 30}, {30, 36}}, {{30, 42}, {36, 42}}, {{42, 42}, {42, 36}}, {{42, 30}, {36, 30}}}),
			  box.dashes);
	VectorOverlayRecorder append;
	DrawOverlay(append, {.path = line_path, .features = line_features, .mode = Mode::Line, .video_size = {640, 480}, .pointer = {34, 10}, .pointer_valid = true});
	EXPECT_EQ((std::vector<std::pair<Vector2D, Vector2D>>{
				  {{34, 10}, {28, 10}}, {{22, 10}, {16, 10}}, {{34, 10}, {28, 10}}}),
			  append.dashes);
}
