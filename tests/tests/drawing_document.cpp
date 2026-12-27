#include <main.h>
#include "drawing/document.h"
#include "editing/draft_history.h"
#include "geometry/layout_path.h"
#include <algorithm>
#include <cmath>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <sstream>
#include <numbers>
using namespace aegisub::drawing;
using namespace agi::ass::drawing;

TEST(drawing_document, draft_history_bounds_branch_and_handoff) {
	aegisub::editing::DraftHistory<int> history;
	EXPECT_FALSE(history.Undo(0));
	EXPECT_FALSE(history.Redo(0));
	for (int i = 0; i < 101; ++i) history.Record(i);
	int current = 101;
	for (int i = 100; i >= 1; --i) {
		auto previous = history.Undo(current);
		ASSERT_EQ(i, previous);
		current = *previous;
	}
	EXPECT_FALSE(history.CanUndo());
	auto resumed = std::move(history);
	resumed.RecordIfChanged(current, current);
	EXPECT_EQ(2, resumed.Redo(current));
	resumed.Record(2);
	EXPECT_FALSE(resumed.CanRedo());
	EXPECT_EQ(2, resumed.Undo(42));
	resumed.Clear();
	EXPECT_FALSE(resumed.CanRedo());
	EXPECT_FALSE(resumed.CanUndo());
}

TEST(drawing_document, live_group_matches_fresh_evaluation_across_edits) {
	LiveGroup live;
	auto path = ParseAssOpen("m 0 0 l 80 0 80 80 0 80 m 10 10 l 50 10 50 50 10 50 m 30 20 b 60 20 60 60 30 60");
	std::vector ops{Operation::Difference, Operation::Union};
	auto check = [&] {
		auto expected = Layer::Group(path, ops).Evaluate();
		EXPECT_EQ(WriteSvgPath(expected), WriteSvgPath(live.Evaluate(path, ops)));
	};
	check();
	check();
	path.commands.at(9).p2.x += 7;
	check();
	path.commands.front().p1.x += 0.25;
	check();
	ops.back() = Operation::Intersection;
	check();
	path.commands.at(5).p1.x = 10000000.125;
	EXPECT_THROW(live.Evaluate(path, ops), std::invalid_argument);
	path.commands.at(5).p1.x = 50;
	check();
	ops.pop_back();
	EXPECT_THROW(live.Evaluate(path, ops), std::invalid_argument);
	path.commands.resize(8);
	check();
}

TEST(drawing_document, snap_extrema_and_crossings_in_display_pixels) {
	auto arc = ParseAssOpen("m 0 0 b 0 100 100 100 100 0");
	auto hit = SnapGeometry(arc, {.x = 52, .y = 78}, {.x = 2, .y = 1}, {});
	ASSERT_TRUE(hit);
	EXPECT_EQ(SnapKind::Extremum, hit->kind);
	EXPECT_TRUE(SamePoint(hit->point, {.x = 50, .y = 75}));
	EXPECT_FALSE(SnapGeometry(arc, {.x = 52, .y = 78.1}, {.x = 2, .y = 1}, {}));
	EXPECT_FALSE(SnapGeometry(arc, {.x = 50, .y = 75}, {.x = 1, .y = 1}, {.extrema = false}));
	EXPECT_FALSE(SnapGeometry(arc, {.x = 50, .y = 75}, {.x = 1, .y = 1}, {}, 1));
	for (auto text : {"m 0 0 l 100 100 m 0 100 l 100 0", "m 0 0 b 0 100 100 0 100 100 m 50 0 l 50 100", "m 0 0 b 0 30 100 70 100 100 m 0 100 b 0 80 100 20 100 0"}) {
		auto crossing = ParseAssOpen(text);
		auto point = SnapGeometry(crossing, {.x = 53, .y = 51}, {.x = 1, .y = 1}, {.extrema = false});
		ASSERT_TRUE(point) << text;
		EXPECT_EQ(SnapKind::Intersection, point->kind);
		EXPECT_TRUE(SamePoint(point->point, {.x = 50, .y = 50}, 1e-5));
		EXPECT_FALSE(SnapGeometry(crossing, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {.extrema = false, .intersections = false}));
		EXPECT_FALSE(SnapGeometry(crossing, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {.extrema = false}, 0));
	}
}

TEST(drawing_document, snap_includes_the_closing_chord_of_a_single_cubic_clip) {
	auto path = ParseAssOpen("m 0 0 b 0 100 100 100 100 0 m 50 -20 l 50 20");
	Point pointer{.x = 51, .y = 2}, scale{.x = 1, .y = 1};
	EXPECT_FALSE(SnapGeometry(path, pointer, scale, {}));
	auto hit = SnapGeometry(path, pointer, scale, {.implicit_close = true});
	ASSERT_TRUE(hit);
	EXPECT_EQ(SnapKind::Intersection, hit->kind);
	EXPECT_TRUE(SamePoint(hit->point, {.x = 50, .y = 0}));
}

TEST(drawing_document, snap_respects_open_contours_and_optional_inflections_and_tangents) {
	auto open = ParseAssOpen("m 0 0 l 100 0 100 100 m 0 50 l 75 50");
	EXPECT_FALSE(SnapGeometry(open, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {}));
	ASSERT_TRUE(SnapGeometry(open, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {.implicit_close = true}));
	open.commands.insert(open.commands.begin() + 3, PathCommand{.verb = PathVerb::Close});
	ASSERT_TRUE(SnapGeometry(open, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {}));
	auto s = ParseAssOpen("m 0 0 b 0 100 100 0 100 100");
	EXPECT_FALSE(SnapGeometry(s, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {.extrema = false}));
	auto inflection = SnapGeometry(s, {.x = 50, .y = 50}, {.x = 1, .y = 1}, {.extrema = false, .inflections = true});
	ASSERT_TRUE(inflection);
	EXPECT_EQ(SnapKind::Inflection, inflection->kind);
	auto arch = ParseAssOpen("m 0 0 b 0 100 100 100 100 0");
	SnapOptions options{.extrema = false, .tangents = true};
	EXPECT_FALSE(SnapGeometry(arch, {.x = 49, .y = 75}, {.x = 1, .y = 1}, options));
	auto tangent = SnapGeometry(arch, {.x = 49, .y = 75}, {.x = 1, .y = 1}, options, {}, Point{.x = -20, .y = 75});
	ASSERT_TRUE(tangent);
	EXPECT_EQ(SnapKind::Tangent, tangent->kind);
	EXPECT_TRUE(SamePoint(tangent->point, {50, 75}, 1e-5));
}

TEST(drawing_document, history_and_constraints) {
	auto p = ParseAssOpen("m 0 0 b 1 1 3 4 5 4 7 4 9 0 10 0");
	aegisub::editing::DraftHistory<Layer> history;
	Layer current(p);
	EXPECT_EQ(Handle::Symmetric, current.handles.at(1));
	history.Record(current);
	current.MoveHandle(1, false, {.x = 8, .y = 5}, false);
	EXPECT_TRUE(SamePoint(current.path.commands[1].p2, {2, 3}));
	current = history.Undo(current).value();
	EXPECT_TRUE(SamePoint(current.path.commands[1].p2, {3, 4}));
	current = history.Redo(current).value();
	current = history.Undo(current).value();
	history.Record(current);
	EXPECT_FALSE(history.CanRedo());
}
TEST(drawing_document, local_geometry_and_empty_difference) {
	auto box = MakeShape({.kind = ShapeKind::Rectangle});
	EXPECT_EQ("m 0 0 l 100 0 100 100 0 100", SerializeAssFilled(box));
	auto far = TransformPath(box, {.dx = 20000000});
	auto other = TransformPath(far, {.dx = .25});
	Rect r;
	ASSERT_TRUE(TryGetBounds(Combine({far, other}, Operation::Difference), r));
	EXPECT_DOUBLE_EQ(.25, r.width);
	EXPECT_TRUE(Combine({box, box}, Operation::Difference).empty());
	EXPECT_TRUE(Offset(box, -60).empty());
	EXPECT_EQ(SerializeAssFilled(box), SerializeAssFilled(Offset(box, 0)));
	EXPECT_THROW(Stroke(box, -1), std::invalid_argument);
}
TEST(drawing_document, nested_fill_survives_boolean_offset_and_ass_projection) {
	auto nested = ParseAss("m 0 0 l 100 0 100 100 0 100 m 20 20 l 80 20 80 80 20 80 m 40 40 l 60 40 60 60 40 60");
	auto resolved = SimplifyFill(nested, true);
	auto probe = MakeShape({.width = 1, .height = 1});
	auto covers = [&](PathData const& path, double x) {
		return !Combine({path, TransformPath(probe, {.dx = x, .dy = 50})}, Operation::Intersection).empty();
	};
	for (auto const& path : {resolved, ParseAss(SerializeAssFilled(resolved))}) {
		EXPECT_TRUE(covers(path, 10));
		EXPECT_FALSE(covers(path, 30));
		EXPECT_TRUE(covers(path, 50));
	}
	EXPECT_TRUE(covers(Offset(resolved, 5), 22));
	EXPECT_FALSE(covers(Offset(resolved, -5), 18));
	EXPECT_TRUE(Combine({probe, TransformPath(probe, {.dx = 1})}, Operation::Intersection).empty());
	EXPECT_TRUE(Combine({probe, probe}, Operation::Xor).empty());
}
TEST(drawing_document, open_offset_expands_centerline_without_filling_the_inside) {
	auto line = ParseAssOpen("m 0 0 l 10 0");
	Rect b;
	ASSERT_TRUE(TryGetBounds(Offset(line, 2), b));
	EXPECT_DOUBLE_EQ(4, b.height);
	EXPECT_TRUE(Offset(line, -2).empty());
	auto corner = Offset(ParseAssOpen("m 0 0 l 100 0 100 100"), 2);
	auto interior = TransformPath(MakeShape({.width = 1, .height = 1}), {.dx = 60, .dy = 20});
	EXPECT_TRUE(Combine({corner, interior}, Operation::Intersection).empty());
}
TEST(drawing_document, stroke_open_caps_and_self_intersection) {
	auto line = ParseAssOpen("m 0 0 l 10 0");
	for (int cap : {0, 1, 2}) {
		Rect b;
		ASSERT_TRUE(TryGetBounds(Stroke(line, 4, cap), b));
		EXPECT_DOUBLE_EQ(cap == 0 ? 10 : 14, b.width);
		EXPECT_DOUBLE_EQ(4, b.height);
	}
	auto cross = SimplifyFill(ParseAss("m 0 0 l 10 10 0 10 10 0"), true);
	EXPECT_FALSE(Combine({cross, TransformPath(MakeShape({.width = 1, .height = 1}), {.dx = 4, .dy = 1})}, Operation::Intersection).empty());
}
TEST(drawing_document, live_difference_with_disjoint_cutters_keeps_all_holes) {
	PathData star;
	for (int i = 0; i < 400; ++i) {
		double angle = std::numbers::pi * i / 200;
		double r = i % 2 != 0 ? 120 : 175;
		star.commands.push_back({.verb = i != 0 ? PathVerb::LineTo : PathVerb::MoveTo, .p1 = {.x = std::round(255 + r * std::cos(angle)), .y = std::round(240 + r * std::sin(angle))}});
	}
	auto disk = ParseAssOpen("m 420 240 b 420 290 380 330 330 330 280 330 240 290 240 240 240 190 280 150 330 150 380 150 420 190 420 240");
	std::vector<PathData> paths{star, TransformPath(disk, {.dx = 8, .dy = 1})};
	for (int x : {172, 192, 212}) {
		for (int y : {210, 240, 270}) {
			paths.push_back(TransformPath(ParseAssOpen("m 0 0 l 10 0 10 10 0 10"), {.dx = static_cast<double>(x), .dy = static_cast<double>(y)}));
		}
	}
	auto result = Combine(paths, Operation::Difference);
	auto probe = MakeShape({.width = 1, .height = 1});
	auto covered = [&](double x, double y) { return !Combine({result, TransformPath(probe, {.dx = x, .dy = y})}, Operation::Intersection).empty(); };
	EXPECT_FALSE(covered(330, 240));
	for (int x : {172, 192, 212}) {
		for (int y : {210, 240, 270}) {
			EXPECT_FALSE(covered(x + 5, y + 5));
			EXPECT_TRUE(covered(x + 12, y + 5));
		}
	}
}

TEST(drawing_document, overlapping_opposite_cutters_do_not_cancel_each_other) {
	auto outer = ParseAssOpen("m 0 0 l 100 0 100 100 0 100");
	auto a = ParseAssOpen("m 10 10 l 60 10 60 60 10 60");
	auto b = ParseAssOpen("m 40 40 l 40 90 90 90 90 40");
	auto result = Combine({outer, a, b}, Operation::Difference);
	auto overlap = ParseAssOpen("m 45 45 l 55 45 55 55 45 55");
	EXPECT_TRUE(Combine({result, overlap}, Operation::Intersection).empty());
	EXPECT_FALSE(Combine({result, TransformPath(overlap, {.dx = 30, .dy = -30})}, Operation::Intersection).empty());
}

TEST(drawing_document, live_difference_keeps_operands_and_history) {
	auto box = MakeShape({});
	auto second = TransformPath(box, {.dx = 40});
	box.commands.insert(box.commands.end(), second.commands.begin(), second.commands.end());
	aegisub::editing::DraftHistory<Layer> history;
	auto current = Layer::Group(box, Operation::Difference);
	history.Record(current);
	ASSERT_EQ(2u, current.children.size());
	current.children.back().path = TransformPath(second, {.dx = 20});
	Rect bounds;
	ASSERT_TRUE(TryGetBounds(current.Evaluate(), bounds));
	EXPECT_DOUBLE_EQ(60, bounds.width);
	current = history.Undo(current).value();
	ASSERT_TRUE(TryGetBounds(current.Evaluate(), bounds));
	EXPECT_DOUBLE_EQ(40, bounds.width);
	EXPECT_THROW(Layer::Group(second, Operation::Union), std::invalid_argument);
}
TEST(drawing_document, boolean_rejects_loss_of_distant_subpixel_detail) {
	auto near = MakeShape({});
	auto far = TransformPath(MakeShape({.width = .25, .height = 5}), {.dx = 20000000});
	EXPECT_THROW(Combine({near, far}, Operation::Union), std::invalid_argument);
	Rect b;
	ASSERT_TRUE(TryGetBounds(far, b));
	EXPECT_DOUBLE_EQ(.25, b.width);
}
TEST(drawing_document, ordered_boolean_keeps_each_operand_editable) {
	auto a = MakeShape({.width = 20, .height = 10});
	auto b = TransformPath(a, {.dx = 30});
	auto hole = TransformPath(MakeShape({.width = 4, .height = 4}), {.dx = 34, .dy = 3});
	auto operands = a;
	for (auto const *part : {&b, &hole})
		operands.commands.insert(operands.commands.end(), part->commands.begin(), part->commands.end());
	aegisub::editing::DraftHistory<Layer> history;
	auto current = Layer::Group(operands, std::vector{Operation::Union, Operation::Difference});
	auto covers = [](PathData const& p, double x) {
		auto probe = TransformPath(MakeShape({.width = 1, .height = 1}), {.dx = x, .dy = 5});
		return !Combine({p, probe}, Operation::Intersection).empty();
	};
	auto output = current.Evaluate();
	for (auto const& p : {output, ParseAss(SerializeAssFilled(output))}) {
		EXPECT_TRUE(covers(p, 5));
		EXPECT_FALSE(covers(p, 25));
		EXPECT_TRUE(covers(p, 31));
		EXPECT_FALSE(covers(p, 35));
		EXPECT_TRUE(covers(p, 42));
	}
	history.Record(current);
	ASSERT_EQ(3u, current.children.size());
	current.children.back().path = TransformPath(hole, {.dx = 7});
	EXPECT_TRUE(covers(current.Evaluate(), 35));
	EXPECT_FALSE(covers(current.Evaluate(), 42));
	current = history.Undo(current).value();
	EXPECT_FALSE(covers(current.Evaluate(), 35));
	current = history.Redo(current).value();
	EXPECT_FALSE(covers(current.Evaluate(), 42));
	EXPECT_THROW(Layer::Group(operands, std::vector{Operation::Union}), std::invalid_argument);
}
TEST(drawing_document, symmetric_tangent_and_crossing_regions_survive_projection) {
	auto circle = MakeShape({.kind = ShapeKind::Ellipse, .width = 40, .height = 40});
	auto pair = Combine({circle, TransformPath(circle, {.dx = 40})}, Operation::Union);
	auto cross = SimplifyFill(ParseAss("m 0 0 l 40 40 0 40 40 0"), true);
	auto covers = [](PathData const& p, double x, double y) {
		auto probe = MakeShape({.width = 1, .height = 1});
		return !Combine({p, TransformPath(probe, {.dx = x, .dy = y})}, Operation::Intersection).empty();
	};
	for (auto const& p : {pair, ParseAss(SerializeAssFilled(pair))}) {
		EXPECT_TRUE(covers(p, 20, 20));
		EXPECT_TRUE(covers(p, 60, 20));
		EXPECT_FALSE(covers(p, 39, 3));
	}
	for (auto const& p : {cross, ParseAss(SerializeAssFilled(cross))}) {
		EXPECT_TRUE(covers(p, 20, 5));
		EXPECT_TRUE(covers(p, 20, 35));
		EXPECT_FALSE(covers(p, 5, 20));
		EXPECT_FALSE(covers(p, 35, 20));
	}
}
TEST(drawing_document, separate_islands_and_degenerate_edges_survive_ass_round_trip) {
	auto nested = SimplifyFill(ParseAss("m 0 0 l 100 0 100 100 0 100 m 10 10 l 90 10 90 90 10 90 m 20 20 l 80 20 80 80 20 80"), true);
	auto islands = Combine({nested, TransformPath(nested, {.dx = 120})}, Operation::Union);
	for (auto const& p : {islands, ParseAss(SerializeAssFilled(islands))}) {
		for (double origin : {0., 120.}) {
			auto covers = [&](double x) {
				auto probe = TransformPath(MakeShape({.width = 1, .height = 1}), {.dx = origin + x, .dy = 50});
				return !Combine({p, probe}, Operation::Intersection).empty();
			};
			EXPECT_TRUE(covers(5));
			EXPECT_FALSE(covers(15));
			EXPECT_TRUE(covers(50));
			EXPECT_FALSE(covers(110));
		}
	}
	auto edge = ParseAssOpen("m 0 0 l 20 0 20 0 40 0");
	for (auto const& outline : {Stroke(edge, 4, 1), Offset(edge, 2)}) {
		for (auto const& p : {outline, ParseAss(SerializeAssFilled(outline))}) {
			Rect bounds;
			ASSERT_TRUE(TryGetBounds(p, bounds));
			EXPECT_NEAR(-2, bounds.x, 1. / 64);
			EXPECT_NEAR(-2, bounds.y, 1. / 64);
			EXPECT_NEAR(44, bounds.width, 1. / 64);
			EXPECT_NEAR(4, bounds.height, 1. / 64);
		}
	}
}
TEST(drawing_document, round_corners_and_extract_open_segment) {
	auto square = MakeShape({.width = 10, .height = 10});
	auto rounded = RoundCorners(square, 20);
	Rect b;
	ASSERT_TRUE(TryGetBounds(rounded, b));
	EXPECT_NEAR(10, b.width, 1e-5);
	EXPECT_NEAR(10, b.height, 1e-5);
	EXPECT_EQ(4, std::ranges::count(rounded.commands, PathVerb::ConicTo, &PathCommand::verb));
	auto arc = ExtractSegment(rounded, 0, 1, 5);
	ASSERT_GE(arc.commands.size(), 2u);
	EXPECT_EQ(PathVerb::MoveTo, arc.commands.front().verb);
	EXPECT_EQ(PathVerb::ConicTo, arc.commands.back().verb);
	EXPECT_THROW(ExtractSegment(square, 1, 0, 5), std::invalid_argument);
}
TEST(drawing_document, reverse_selected_contour_preserves_handles_and_siblings) {
	auto path = ParseAssOpen("m 1 2 l 3 4 m 10 20 b 11 22 16 26 18 30");
	auto reversed = ReverseContour(path, 1);
	EXPECT_EQ("m 1 2 l 3 4 m 18 30 b 16 26 11 22 10 20", SerializeAss(reversed));
	EXPECT_EQ(SerializeAss(path), SerializeAss(ReverseContour(reversed, 1)));
	auto closed = ReverseContour(MakeShape({}), 0);
	EXPECT_EQ("m 0 0 l 0 100 100 100 100 0", SerializeAssFilled(closed));
}
TEST(drawing_document, editable_curves_keep_open_ends_and_subpixel_coordinates) {
	auto source = ParseSvgPath("M0 0 Q3 6 9 0 M10 0 A10 10 0 0 1 0 10");
	double rejected_error = 0;
	EXPECT_THROW(EditablePath(TransformPath(source, {.dx = 20000000.001}), rejected_error), std::invalid_argument);
	// Stay within the layout editor's 2^22 limit while keeping an offset smaller than a float ULP.
	source = TransformPath(source, {.dx = 4000000.001});
	double error = 0;
	auto result = EditablePath(source, error);
	ASSERT_GE(result.commands.size(), 4u);
	EXPECT_EQ(PathVerb::CubicTo, result.commands[1].verb);
	EXPECT_DOUBLE_EQ(4000002.001, result.commands[1].p1.x);
	EXPECT_DOUBLE_EQ(4, result.commands[1].p2.y);
	EXPECT_EQ(PathVerb::MoveTo, result.commands[2].verb);
	EXPECT_EQ(PathVerb::CubicTo, result.commands.back().verb);
	EXPECT_EQ(PathVerb::ConicTo, source.commands.back().verb);
	EXPECT_GT(error, 0);
	EXPECT_LE(error, 1. / 128);
	Point start = result.commands[2].p1;
	for (size_t i = 3; i < result.commands.size(); ++i) {
		auto const& cmd = result.commands[i];
		auto x = (start.x + 3 * cmd.p1.x + 3 * cmd.p2.x + cmd.p3.x) / 8;
		auto y = (start.y + 3 * cmd.p1.y + 3 * cmd.p2.y + cmd.p3.y) / 8;
		EXPECT_NEAR(10, std::hypot(x - 4000000.001, y), error + 1e-7);
		start = cmd.p3;
	}
	source.commands.back().weight = 0;
	EXPECT_THROW(EditablePath(source, error), std::invalid_argument);
}
TEST(drawing_document, reference_copy_keeps_contour_closure_and_rejects_empty_paths) {
	auto original = ParseSvgPath("M1 2 Q4 8 10 2 M20 20 L24 23 L26 28 Z");
	auto copy = CopyReference(original);
	EXPECT_DOUBLE_EQ(0, copy.error);
	aegisub::path_layout::Path layout(copy.path);
	ASSERT_EQ(2u, layout.Count());
	EXPECT_FALSE(layout.Closed(0));
	EXPECT_TRUE(layout.Closed(1));
	EXPECT_EQ(PathVerb::CubicTo, copy.path.commands.at(1).verb);
	copy.path.commands.front().p1.x = 42;
	EXPECT_DOUBLE_EQ(1, original.commands.front().p1.x);
	EXPECT_EQ(PathVerb::QuadTo, original.commands[1].verb);
	auto with_empty = ParseAssOpen("m 1 2 l 1 2 m 3 4 l 5 6");
	EXPECT_EQ(1u, CopyReference(with_empty).contour);
	EXPECT_EQ(1u, CopyReference(original, 1).contour);
	EXPECT_EQ(0u, CopyReference(original, 3).contour);
	EXPECT_THROW(CopyReference({}), std::invalid_argument);
	EXPECT_THROW(CopyReference(ParseAssOpen("m 1 2 l 1 2")), std::invalid_argument);
}

TEST(drawing_document, rational_arc_round_trip) {
	auto arc = ParseSvgPath("M0 0 A10 10 0 0 1 10 10");
	ASSERT_EQ(PathVerb::ConicTo, arc.commands.at(1).verb);
	auto split = SplitSegment(arc, 1, .5);
	EXPECT_EQ(arc.commands.size() + 1, split.commands.size());
	EXPECT_NEAR(std::sqrt(.5) * 10, split.commands[1].p2.x, 1e-5);
	EXPECT_NEAR(std::cos(3.141592653589793 / 8), split.commands[1].weight, 1e-5);
	EXPECT_FALSE(ParseSvgPath(WriteSvgPath(split)).empty());
	EXPECT_THROW(SplitSegment(arc, 1, 0), std::invalid_argument);
}

TEST(drawing_document, simplify_preserves_corners_contours_and_open_ends) {
	auto path = ParseAssOpen("m 0 0 l 1 0.1 2 0 3 0 3 2 3 5 m 10 10 l 20 10 30 10");
	auto reduced = SimplifyPolyline(path, .2);
	EXPECT_EQ("m 0 0 l 3 0 3 5 m 10 10 l 30 10", SerializeAss(reduced));
	auto square = MakeShape({});
	EXPECT_EQ(SerializeAssFilled(square), SerializeAssFilled(SimplifyPolyline(square, .5)));
	EXPECT_THROW(SimplifyPolyline(square, 500), std::invalid_argument);
	EXPECT_THROW(SimplifyPolyline(ParseAssOpen("m 0 0 b 0 1 1 1 1 0"), 1), std::invalid_argument);
	auto smooth = SmoothPolyline(reduced, 6);
	ASSERT_EQ(5u, smooth.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, smooth.commands[3].verb);
	EXPECT_TRUE(SamePoint({3, 5}, smooth.commands[2].p3));
	EXPECT_DOUBLE_EQ(10, smooth.commands[4].p1.y);
	EXPECT_TRUE(SamePoint({30, 10}, smooth.commands[4].p3));
}
TEST(drawing_document, joins_and_degenerate_edges_preserve_the_intended_area) {
	auto bend = ParseAssOpen("m 0 0 l 10 0 10 10");
	auto covered = [](PathData const& p, double x, double y) {
		auto probe = TransformPath(MakeShape({.width = .05, .height = .05}), {.dx = x, .dy = y});
		return !Combine({p, probe}, Operation::Intersection).empty();
	};
	for (int join : {0, 1, 2}) {
		auto band = Stroke(bend, 4, 0, join);
		EXPECT_EQ(join == 0, covered(band, 11.8, -1.8));
		EXPECT_EQ(join != 2, covered(band, 11.2, -1.2));
	}
	auto degenerate = ParseSvgPath("M0 0 L10 0 10 0 10 10 0 10 Z");
	EXPECT_TRUE(covered(SimplifyFill(degenerate, false), 5, 5));
	EXPECT_THROW(RoundCorners(degenerate, 2), std::invalid_argument);
	auto tiny = TransformPath(ParseSvgPath("M0 0 Q1 2 2 0"), {.m11 = .001, .m22 = .001, .dx = 4000000});
	auto split = SplitSegment(tiny, 1, .5);
	EXPECT_NEAR(4000000.001, split.commands[1].p2.x, 1e-9);
	EXPECT_NEAR(.001, split.commands[1].p2.y, 1e-12);
	EXPECT_THROW(SplitSegment(tiny, 1, 1), std::invalid_argument);
}
TEST(drawing_document, removing_split_node_recovers_original_cubic) {
	auto path = ParseAssOpen("m 1 2 b 5 50 70 -10 100 2");
	for (double t : {.05, .4, .9}) {
		auto part = SplitSegment(path, 1, t);
		ReconnectCubics(part, 1);
		ASSERT_EQ(2u, part.commands.size());
		EXPECT_TRUE(SamePoint(path.commands[1].p1, part.commands[1].p1, 1e-8));
		EXPECT_TRUE(SamePoint(path.commands[1].p2, part.commands[1].p2, 1e-8));
		EXPECT_TRUE(SamePoint(path.commands[1].p3, part.commands[1].p3));
	}
}
TEST(drawing_document, curved_difference_keeps_bounds_and_hole_after_projection) {
	auto hole = TransformPath(MakeShape({.width = 4, .height = 4}), {.dx = 8, .dy = 3});
	for (auto d : {"M0 0 Q10 20 20 0 Z", "M0 0 A10 10 0 0 0 20 0 Z", "M0 0 C0 16 20 16 20 0 Z"}) {
		auto source = ParseSvgPath(d);
		auto result = Combine({source, hole}, Operation::Difference);
		for (auto const& p : {result, ParseAss(SerializeAssFilled(result))}) {
			SCOPED_TRACE(std::string(d) + " -> " + WriteSvgPath(p));
			Rect b;
			ASSERT_TRUE(TryGetBounds(p, b));
			EXPECT_NEAR(20, b.width, .02);
			EXPECT_NEAR(d[5] == 'C' ? 12 : 10, b.height, .02);
			double error = 0;
			auto editable = EditablePath(p, error);
			for (int i = 0; i <= 32; ++i) {
				double t = i / 32., u = 1 - t;
				Point exact{.x = 20 * t, .y = 40 * t * u};
				if (d[5] == 'C') exact = {.x = 20 * t * t * (3 - 2 * t), .y = 48 * t * u};
				if (d[5] == 'A') exact = {.x = 10 - 10 * std::cos(std::numbers::pi * t), .y = 10 * std::sin(std::numbers::pi * t)};
				auto hit = aegisub::path_layout::Path::Nearest(editable, exact);
				ASSERT_TRUE(hit);
				EXPECT_LE(std::hypot(hit->point.x - exact.x, hit->point.y - exact.y), .05);
			}
			EXPECT_EQ(2, std::ranges::count(p.commands, PathVerb::MoveTo, &PathCommand::verb));
			auto probe = MakeShape({.width = 1, .height = 1});
			EXPECT_TRUE(Combine({p, TransformPath(probe, {.dx = 9, .dy = 4})}, Operation::Intersection).empty());
			EXPECT_FALSE(Combine({p, TransformPath(probe, {.dx = 9, .dy = 1})}, Operation::Intersection).empty());
		}
	}
}
TEST(drawing_document, rotated_cap_keeps_hole_in_both_directions) {
	auto hole = TransformPath(MakeShape({.width = 4, .height = 4}), {.dx = 3, .dy = 8});
	for (auto d : {"M0 0 C16 0 16 20 0 20 Z", "M0 20 C16 20 16 0 0 0 Z"}) {
		auto result = Combine({ParseSvgPath(d), hole}, Operation::Difference);
		auto probe = TransformPath(MakeShape({.width = 1, .height = 1}), {.dx = 4, .dy = 9});
		EXPECT_TRUE(Combine({result, probe}, Operation::Intersection).empty()) << WriteSvgPath(result);
	}
}
TEST(drawing_document, diagonal_caps_keep_holes_before_and_after_ass_projection) {
	for (auto d : {"M0 0 Q0 20 20 20 Z", "M0 0 C0 20 0 20 20 20 Z", "M0 0 A20 20 0 0 0 20 20 Z"}) {
		for (bool transpose : {false, true}) {
			auto source = ParseSvgPath(d);
			auto hole = TransformPath(MakeShape({.width = 2, .height = 2}), {.dx = 5, .dy = 10});
			if (transpose) {
				source = TransformPath(source, {.m11 = 0, .m12 = 1, .m21 = 1, .m22 = 0});
				hole = TransformPath(hole, {.m11 = 0, .m12 = 1, .m21 = 1, .m22 = 0});
			}
			for (auto const& cap : {source, ReverseContour(source, 0)}) {
				SCOPED_TRACE(WriteSvgPath(cap));
				ASSERT_FALSE(Combine({cap, hole}, Operation::Intersection).empty());
				auto result = Combine({cap, hole}, Operation::Difference);
				for (auto const& p : {result, ParseAss(SerializeAssFilled(result))}) {
					EXPECT_EQ(2, std::ranges::count(p.commands, PathVerb::MoveTo, &PathCommand::verb));
					EXPECT_TRUE(Combine({p, hole}, Operation::Intersection).empty());
				}
			}
		}
	}
}
TEST(drawing_document, preset_roundtrip_preserves_local_parameters_and_holes) {
	Shape star{.kind = ShapeKind::Star, .width = 140, .height = 90, .sides = 7};
	auto data = SavePreset(TransformPath(MakeShape(star), {.dx = 180, .dy = 50}), star);
	std::stringstream saved;
	agi::JsonWriter::Write(data, saved);
	json::UnknownElement root;
	json::Reader::Read(root, saved);
	auto restored = ReadPreset(static_cast<json::Object const&>(root));
	ASSERT_TRUE(restored.shape);
	EXPECT_EQ(7, restored.shape->sides);
	EXPECT_EQ(ShapeKind::Star, restored.shape->kind);
	EXPECT_DOUBLE_EQ(140, restored.shape->width);
	Rect b;
	ASSERT_TRUE(TryGetBounds(restored.path, b));
	EXPECT_NEAR(0, b.x, .02);
	EXPECT_NEAR(0, b.y, .02);
	auto ring = ParseAss("m 10 20 l 80 20 80 70 10 70 m 20 30 l 20 40 30 40 30 30");
	auto complex = ReadPreset(SavePreset(ring, {}));
	EXPECT_FALSE(complex.shape);
	EXPECT_EQ("m 0 0 l 70 0 70 50 0 50 m 10 10 l 10 20 20 20 20 10", SerializeAssFilled(complex.path));
	data["kind"] = 99;
	EXPECT_THROW(ReadPreset(data), std::invalid_argument);
}
