#include "../../src/ass/path_layout.h"
#include "../../src/ass/workspace.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"

#include <gtest/gtest.h>

#include <array>
#include <limits>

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
