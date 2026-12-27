#include "../../src/ass/path_layout.h"
#include "../../src/ass/workspace.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/geometry/drawing_ops.h"

#include <gtest/gtest.h>
#include <libaegisub/color.h>

#include <array>
#include <limits>
#include <numbers>
#include <cmath>

namespace {
using namespace aegisub::path_layout;

class PathLayout : public testing::Test {
	protected:
	AssFile file;
	AssDialogue& row;
	PathLayout() : row((file.LoadDefault(), file.Events.front())) { row.End = 2000; }
};

TEST_F(PathLayout, ImportCopiesFirstVectorOrLastRectangle) {
	row.Text = R"({\clip(1,2,30,40)\iclip(2,m 12 40 l 30 40 30 20)}A{\clip(m 0 0 l 1 2)}B)";
	auto ref = Reference(file, row, false);
	ASSERT_EQ(4u, ref.data.commands.size());
	EXPECT_EQ(6, ref.data.commands.front().p1.x);
	EXPECT_EQ(agi::ass::drawing::PathVerb::Close, ref.data.commands.back().verb);
	row.Text = R"({\clip(1,2,30,40)}A{\iclip(4,6,40,60)}B)";
	auto rect = Reference(file, row, false);
	ASSERT_EQ(5u, rect.data.commands.size());
	EXPECT_EQ(4, rect.data.commands.front().p1.x);
	EXPECT_EQ(6, ref.data.commands.front().p1.x);
	row.Text = R"({\iclip(1.5,2,30,40)}A)";
	EXPECT_THROW(Reference(file, row, false), std::invalid_argument);
}
TEST_F(PathLayout, StaticClipExtractionRejectsAnimatedRectangles) {
	row.Text = R"({\clip(1,2,50,60)\t(\clip(10,20,80,90))}A)";
	EXPECT_THROW(Reference(file, row, false, ClipSlot::Rectangle), std::invalid_argument);
	EXPECT_THROW(BypassClip(row, ClipSlot::Rectangle), std::invalid_argument);
	row.Text = R"({\clip(1,2,50,60)\t(\bord2)}A)";
	EXPECT_NO_THROW(Reference(file, row, false, ClipSlot::Rectangle));
}
TEST_F(PathLayout, SameRectangleMovesOnlyItsPositionAndRoundTripsThroughInverseClip) {
	auto rectangle = Import("m 0 0 l 100 0 100 100 0 100", 1, true).data;
	auto first = NewDrawing(file, row, rectangle);
	auto second = NewDrawing(file, row, TransformPath(rectangle, {.dx = 23, .dy = 51}));
	auto pos = first.find(R"(\pos(0,0))");
	ASSERT_NE(pos, first.npos);
	first.replace(pos, 9, R"(\pos(23,51))");
	EXPECT_EQ(first, second);
	row.Text = second;
	auto located = Reference(file, row, true);
	row.Text = R"({\clip(1,2,3,4)\iclip(3,m 0 0 l 4 0 4 4)}sample)";
	row.Text = SetVectorClip(row, located.data, false);
	EXPECT_EQ(R"({\clip(1,2,3,4)\iclip(3,m 92 204 l 492 204 492 604 92 604)}sample)", row.Text.get());
	bool inverse = false;
	auto clip = Reference(file, row, false, ClipSlot::Vector, &inverse);
	EXPECT_TRUE(inverse);
	EXPECT_EQ(second, NewDrawing(file, row, clip.data));
}
TEST_F(PathLayout, DrawingUsesScriptAlignmentAndLevel) {
	row.Text = R"({\an5\pos(100,200)\p2}m 0 0 l 40 0 40 80{\p0})";
	auto ref = Reference(file, row, true);
	ASSERT_EQ(3u, ref.data.commands.size());
	EXPECT_EQ(90, ref.data.commands.front().p1.x);
	EXPECT_EQ(180, ref.data.commands.front().p1.y);
	EXPECT_EQ(220, ref.data.commands.back().p1.y);
	row.Text = R"({\an7\pos(0,0)\frx30\p1}m 0 0 l 10 10)";
	EXPECT_THROW(Reference(file, row, true), std::invalid_argument);
}

TEST_F(PathLayout, RotationUsesLayoutAspectForProjectionAndPinning) {
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	file.SetScriptInfo("LayoutResX", "1280");
	row.Text = R"({\an5\pos(100,200)\frz90\p1}m 0 0 l 20 0 20 40 0 40{\p0})";
	auto path = Reference(file, row, true).data;
	EXPECT_NEAR(90, path.commands[0].p1.x, 1e-8);
	EXPECT_NEAR(220, path.commands[0].p1.y, 1e-8);
	path.commands[1].p1.y = 160;
	row.Text = ReplaceDrawing(file, row, path, true);
	EXPECT_NE(row.Text.get().npos, row.Text.get().find(R"(\pos(100,190))"));
	auto edited = Reference(file, row, true).data;
	EXPECT_NEAR(220, edited.commands[0].p1.y, 1e-8);
	EXPECT_NEAR(160, edited.commands[1].p1.y, 1e-8);
}
TEST_F(PathLayout, StaticDrawingUsesDefaultMarginsWhenUnpositioned) {
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	row.Margin = {20, 30, 40};
	row.Text = R"({\an7\p1}m 0 0 l 30 0 30 30{\p0})";
	auto p = Reference(file, row, true).data;
	EXPECT_DOUBLE_EQ(20, p.commands.front().p1.x);
	EXPECT_DOUBLE_EQ(40, p.commands.front().p1.y);
	EXPECT_EQ(std::string::npos, ReplaceDrawing(file, row, p, false).find("\\pos"));
	EXPECT_EQ(row.Text.get(), ReplaceDrawing(file, row, p, true));
}
TEST_F(PathLayout, DrawingOverridesOnlyDifferencesFromTheEventStyle) {
	auto path = Import("m 20 30 l 120 30 120 130 20 130", 1, true).data;
	row.Text = R"({\pbo20\fscx200\frz90}source)";
	EXPECT_EQ(R"({\an7\pos(20,30)\p1}m 0 0 l 100 0 100 100 0 100{\p0})", NewDrawing(file, row, path));
	auto& style = file.Styles.front();
	style.alignment = 7;
	style.scaley = 80;
	style.angle = 25;
	style.UpdateData();
	auto paint = style.primary;
	paint.a = 64;
	EXPECT_EQ(R"({\pos(20,30)\1a&H40&\fscy100\frz0\p1}m 0 0 l 100 0 100 100 0 100{\p0})", NewDrawing(file, row, path, {}, &paint));
	style.scalex = 150;
	style.scaley = 100;
	style.angle = 0;
	style.UpdateData();
	paint = agi::Color(18, 52, 86);
	EXPECT_EQ(R"({\pos(20,30)\1c&H563412&\fscx100\p1}m 0 0 l 100 0 100 100 0 100{\p0})", NewDrawing(file, row, path, {}, &paint));
}
TEST_F(PathLayout, DrawingProjectionKeepsLocalBytesAndPinsScreen) {
	auto p = Import("m 20 30 l 120 30 120 130 20 130", 1, false).data;
	auto text = NewDrawing(file, row, p);
	EXPECT_NE(std::string::npos, text.find(R"(\pos(20,30))"));
	EXPECT_NE(std::string::npos, text.find("m 0 0 l 100 0 100 100 0 100"));
	row.Text = R"({\an5\pos( 070 , 80 )\p2}m 0 0 l 200 0 200 200 0 200{\p0})";
	p.commands[1].p1.x = 140;
	auto pinned = ReplaceDrawing(file, row, p, true);
	EXPECT_NE(std::string::npos, pinned.find(R"(\pos( 80 , 80 ))"));
	EXPECT_NE(std::string::npos, ReplaceDrawing(file, row, p, false).find(R"(\pos( 070 , 80 ))"));
	row.Text = R"({\move(0,0,10,10)\p1}m 0 0 l 10 10 20 0)";
	EXPECT_THROW(ReplaceDrawing(file, row, p, true), std::invalid_argument);
}

TEST_F(PathLayout, LiveDifferenceKeepsPreviewAcrossSubpixelIntersections) {
	using namespace aegisub::drawing;
	std::string star = "m 430 240 l";
	for (int i = 1; i < 100; ++i) {
		double angle = std::numbers::pi * i / 50;
		int r = i % 2 != 0 ? 120 : 175;
		star += " " + std::to_string(std::lround(255 + r * std::cos(angle))) + " " + std::to_string(std::lround(240 + r * std::sin(angle)));
	}
	auto base = Import(star, 1, true).data;
	auto disk = Import("m 420 240 b 420 290 380 330 330 330 280 330 240 290 240 240 240 190 280 150 330 150 380 150 420 190 420 240", 1, true).data;
	for (int i : {20, 21, 22, 96, 97, 98}) {
		SCOPED_TRACE(i);
		auto result = Combine({base, TransformPath(disk, {.dx = static_cast<double>(i / 2), .dy = static_cast<double>(i % 2)})}, Operation::Difference);
		ASSERT_FALSE(result.empty());
		auto preview = PreviewLiveDrawing(file, row, result);
		EXPECT_NE(preview.npos, preview.find(R"(\p1}m )"));
		if (i == 21 || i == 97) {
			EXPECT_THROW(NewDrawing(file, row, result), std::invalid_argument);
		}
		else {
			EXPECT_EQ(NewDrawing(file, row, result), preview);
		}
	}
}
TEST_F(PathLayout, LevelReductionRejectsCollapsedEdges) {
	auto tiny = Import("m 0 0 l 0.02 0 80 80 0 80", 4, true);
	ASSERT_FALSE(tiny.different);
	EXPECT_DOUBLE_EQ(1. / 512, tiny.data.commands[1].p1.x);
	EXPECT_THROW(NewDrawing(file, row, tiny.data), std::invalid_argument);
}
TEST_F(PathLayout, LevelReductionRejectsHoleTouchingOuterContour) {
	// No edge collapses, but rounding the inner left edge onto the outer one opens the hole.
	auto narrow = Import("m 0 0 l 80 0 80 80 0 80 m 0.02 16 l 0.02 64 64 64 64 16", 4, true);
	ASSERT_FALSE(narrow.different);
	EXPECT_THROW(NewDrawing(file, row, narrow.data), std::invalid_argument);
}
TEST_F(PathLayout, LayerPaintAndSharedAnchor) {
	auto path = Import("m 30 20 l 50 20 50 40 30 40", 1, true).data;
	agi::Color paint(18, 52, 86, 127);
	auto text = NewDrawing(file, row, path, Point{.x = 10, .y = 10}, &paint);
	EXPECT_NE(text.npos, text.find(R"(\pos(10,10)\1c&H563412&\1a&H7F&)"));
	EXPECT_NE(text.npos, text.find("m 20 10 l 40 10 40 30 20 30"));
	row.Text = text;
	auto imported = Reference(file, row, true);
	EXPECT_DOUBLE_EQ(30, imported.data.commands.front().p1.x);
	EXPECT_DOUBLE_EQ(20, imported.data.commands.front().p1.y);
}
TEST_F(PathLayout, LocalDrawingAndClipPreserveOtherSegments) {
	row.Text = R"(a{\p4}m 0 0 l 10 0 10 10{\c&H0000FF&}m 2 2 l 5 5 6 6{\p0}b)";
	auto local = LocalDrawing(file, row, 8);
	EXPECT_EQ(1.25, local.commands.at(1).p1.x);
	local.commands.at(1).p1.x = 2;
	EXPECT_EQ(R"(a{\p4}m 0 0 l 16 0 10 10{\c&H0000FF&}m 2 2 l 5 5 6 6{\p0}b)", ReplaceLocalDrawing(file, row, 8, local));
	row.Text = R"({\clip(1,2,30,40)\iclip(2,m 12 40 l 30 40 30 20)}A)";
	EXPECT_EQ(R"({\clip(1,2,30,40)\iclip(2,m 0 0 l 4 0 2.5 2.5)}A)", SetVectorClip(row, local, false));
}

TEST_F(PathLayout, ShadingOnlyChangesPreviewAndFollowsStyleResets) {
	std::string original = R"({\clip(1,2,3,4)\alpha&H00&}A{\r\p1}m 0 0 l 20 0 20 20{\p0}B)";
	auto shaded = ShadedPreview(original);
	EXPECT_EQ(R"({\clip(1,2,3,4)\alpha&H00&}{\alpha&H80&}A{\r\p1}{\alpha&H80&}m 0 0 l 20 0 20 20{\p0}{\alpha&H80&}B)", shaded);
	EXPECT_EQ(R"({\alpha&H80&}plain)", ShadedPreview("plain"));
}
TEST_F(PathLayout, RectangleWriteAndTracingOnlyChangeOneSlot) {
	row.Text = R"({\clip(1,2,3,4)\iclip(5,6,7,8)\clip(2,m 0 0 l 40 0 40 40)}A)";
	auto box = Import("m 10 20 l 40 20 40 50 10 50", 1, true).data;
	EXPECT_EQ(R"({\clip(1,2,3,4)\iclip(10,20,40,50)\clip(2,m 0 0 l 40 0 40 40)}A)", SetRectangleClip(row, box));
	EXPECT_EQ(R"({\clip(2,m 0 0 l 40 0 40 40)}A)", BypassClip(row, ClipSlot::Rectangle));
	EXPECT_EQ(R"({\clip(1,2,3,4)\iclip(5,6,7,8)}A)", BypassClip(row, ClipSlot::Vector));
	box.commands[1].p1.x += .25;
	EXPECT_THROW(SetRectangleClip(row, box), std::invalid_argument);
	box.commands[1].p1.x += 1.75;
	EXPECT_THROW(SetRectangleClip(row, box), std::invalid_argument);
}
TEST_F(PathLayout, FixedAxisPreservesAuthoredBytes) {
	row.Text = R"({\an9\pos( 00100.250 , 205.00 )\frz30}A\NB)";
	auto inspection = Inspect(file, row, false);
	ASSERT_TRUE(inspection.position) << inspection.error;
	EXPECT_DOUBLE_EQ(100.25, inspection.position->x);
	EXPECT_EQ(std::vector<std::string>{row.Text.get()}, inspection.units);
	auto y = Place(file, row, {.x = 0, .y = 200}, true, false, {}, false);
	EXPECT_EQ(R"({\an9\pos( 00100.250 , 200 )\frz30}A\NB)", y.text) << y.error;
	auto x = Place(file, row, {.x = 1048576.0625, .y = 0}, false, true, {}, false);
	EXPECT_EQ(R"({\an9\pos( 1048576.0625 , 205.00 )\frz30}A\NB)", x.text) << x.error;
}

TEST_F(PathLayout, AutomaticPositionRequiresBothAxes) {
	row.Text = R"({\p1}m 0 0 l 10 20 30 10{\p0})";
	auto inspection = Inspect(file, row, false);
	ASSERT_TRUE(inspection.error.empty()) << inspection.error;
	EXPECT_FALSE(inspection.position);
	EXPECT_FALSE(Place(file, row, {10, 20}, true, false, {}, false).error.empty());
	auto placed = Place(file, row, {.x = 10, .y = 20}, false, false, {}, false);
	EXPECT_NE(std::string::npos, placed.text.find(R"(\pos(10,20))")) << placed.error;
	EXPECT_NE(std::string::npos, placed.text.find("m 0 0 l 10 20 30 10"));
}

TEST_F(PathLayout, RefusesUncertainOrTimedSources) {
	for (auto text : {R"({\move(1,2,3,4)}x)", R"({\fad(0,100)}x)", R"({\t(\fs18)}x)", R"({\pos(1,2)\pos(3,4)}x)",
					  R"({\pos(3x,4)}x)", R"({\fax0.2}x)", R"({\frx30}x)", R"({\an11}x)", R"({\org(1,2)\org(4,5)}x)"}) {
		SCOPED_TRACE(text);
		row.Text = text;
		EXPECT_FALSE(Inspect(file, row, false).error.empty());
		EXPECT_TRUE(Place(file, row, {10, 20}, false, false, {}, false).text.empty());
	}
	row.Text = "x";
	row.Effect = "metadata";
	EXPECT_FALSE(Inspect(file, row, false).error.empty());
	row.Effect = "";
	row.End = row.Start;
	EXPECT_FALSE(Inspect(file, row, false).error.empty());
}

TEST_F(PathLayout, RevalidatesPositionAndRotationAfterStyleReset) {
	row.Text = R"({\an2\pos(30,40)\frz15}A{\r\fs30}B)";
	auto placed = Place(file, row, {.x = 30, .y = 90}, true, false, -45, false);
	ASSERT_TRUE(placed.error.empty()) << placed.error;
	for (auto target : {aegisub::ass::Target::Libass, aegisub::ass::Target::VSFilter}) {
		auto event = aegisub::ass::InspectEvent(file, row, aegisub::ass::ParseDialogueText(placed.text), target);
		auto result = event.At(std::nullopt);
		ASSERT_EQ(2u, result.runs.size());
		EXPECT_EQ(-45, result.runs.front().attributes.angle_z.number);
		EXPECT_EQ(-45, result.runs.back().attributes.angle_z.number);
		EXPECT_EQ(30, result.runs.back().font_size.number);
	}
	EXPECT_FALSE(Place(file, row, {0, std::numeric_limits<double>::infinity()}, true, false, {}, false).error.empty());
}

TEST_F(PathLayout, LinkingMovesOnlyAuthorizedAttachments) {
	row.Text = R"({\pos(100,200)\org(90,210)\clip(50,150,150,250)}x)";
	auto off = Place(file, row, {.x = 300, .y = 400}, false, false, {}, false);
	EXPECT_EQ(R"({\pos(300,400)\org(90,210)\clip(50,150,150,250)}x)", off.text) << off.error;
	auto on = Place(file, row, {.x = 300, .y = 400}, false, false, {}, true);
	EXPECT_EQ(R"({\pos(300,400)\org(290,410)\clip(250,350,350,450)}x)", on.text) << on.error;
	EXPECT_FALSE(Place(file, row, {300, 400}, false, false, 20, false).error.empty());
	EXPECT_EQ(R"({\pos(100,200)\org(90,210)\clip(50,150,150,250)}x)", row.Text.get());
}

TEST_F(PathLayout, RotatesAroundMovingAnchorInLayoutSpace) {
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	file.SetScriptInfo("LayoutResX", "1280");
	row.Text = R"({\pos(10,20)\frz30\iclip(2,m 22 40 l 20 44 18 40)}A)";
	auto result = Place(file, row, {.x = 100, .y = 200}, false, false, 120, true);
	ASSERT_TRUE(result.error.empty()) << result.error;
	EXPECT_NE(result.text.npos, result.text.find(R"(\iclip(2,m 200 396 l 202 400 200 404))")) << result.text;
	EXPECT_NE(result.text.npos, result.text.find(R"(\frz120)"));
	row.Text = R"({\pos(10,20)\clip(10,20,11,22)}X)";
	result = Place(file, row, {.x = 100, .y = 200}, false, false, 90, true);
	EXPECT_NE(result.text.npos, result.text.find(R"(\clip(1,m 100 200 l 100 198 101 198 101 200))"))
		<< result.error << result.text;
}

TEST_F(PathLayout, ClustersAcrossStyleChangesAndResets) {
	row.Text = R"({\clip(0,0,20,20)\fs28}e{\c&H0000FF&}́{\r}か{note}゙👩🏽🇯🇵👨‍👩‍👧‍👦)";
	auto result = Inspect(file, row, true);
	ASSERT_TRUE(result.error.empty()) << result.error;
	EXPECT_TRUE(result.clip);
	ASSERT_EQ(5u, result.units.size());
	std::array<std::string, 5> expected{"é", "が", "👩🏽", "🇯🇵", "👨‍👩‍👧‍👦"};
	for (size_t i = 0; i < expected.size(); ++i) {
		auto tree = aegisub::ass::ParseDialogueText(result.units[i]);
		std::string visible;
		for (auto const& block : tree->Blocks())
			if (block.kind == aegisub::ass::BlockKind::Text) visible += tree->Slice(block.span);
		EXPECT_EQ(expected[i], visible);
		EXPECT_NE(result.units[i].npos, result.units[i].find(R"(\clip(0,0,20,20))"));
	}
	EXPECT_NE(result.units[0].npos, result.units[0].find(R"(e{\c&H0000FF&}́)"));
}

TEST_F(PathLayout, SpacesReserveSlotsAndComplexTextStaysWhole) {
	row.Text = R"( A\h  B )";
	auto result = Inspect(file, row, true);
	EXPECT_EQ((std::vector<std::string>{"", "A", "", "", "", "B", ""}), result.units) << result.error;
	for (auto text :
		 {R"(A\NB)", R"({\k10}A)", R"({\p1}m 0 0 l 1 1)", "مرحبا", "नमस्ते", "Aאב", "A\u202eB", R"({\fn@Arial}A)"}) {
		SCOPED_TRACE(text);
		row.Text = text;
		EXPECT_FALSE(Inspect(file, row, true).error.empty());
	}
}
}
TEST_F(PathLayout, FitPlainTextBeforePlacement) {
	row.Text = "A";
	auto scaled = ScaleWidth(file, row, 1.5);
	ASSERT_TRUE(scaled.error.empty()) << scaled.error;
	row.Text = scaled.text;
	auto info = Inspect(file, row, true);
	ASSERT_TRUE(info.error.empty()) << info.error;
	EXPECT_FALSE(info.position);
	auto placed = Place(file, row, {.x = 40, .y = 60}, false, false, {}, false);
	ASSERT_TRUE(placed.error.empty()) << placed.error;
	EXPECT_NE(placed.text.find(R"(\fscx150)"), std::string::npos);
}

TEST_F(PathLayout, FitOnlyChangesAuthorizedScale) {
	row.Text = R"({\pos(30,60)\fscx80\fscy60\fsp1}A)";
	auto scaled = ScaleWidth(file, row, 1.5);
	ASSERT_TRUE(scaled.error.empty()) << scaled.error;
	EXPECT_NE(scaled.text.find(R"(\fscx120)"), std::string::npos);
	EXPECT_NE(scaled.text.find(R"(\fscy60)"), std::string::npos);
	EXPECT_NE(scaled.text.find(R"(\fsp1)"), std::string::npos);
	EXPECT_FALSE(ScaleWidth(file, row, 0).error.empty());
	row.Text = R"({\fscx80}A{\fscx60}B)";
	EXPECT_FALSE(ScaleWidth(file, row, 1.5).error.empty());
}
