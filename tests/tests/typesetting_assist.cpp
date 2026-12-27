#include "../../src/typesetting/assist.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include <gtest/gtest.h>

namespace {
using namespace aegisub::typesetting;
class TypesettingAssist : public testing::Test {
	protected:
	AssFile file;
	AssDialogue line;
	TypesettingAssist() {
		file.LoadDefault(false);
		line.End = 2000;
		line.Text = R"({\an5\pos(100,80)\bord2}A缺B)";
	}
};
TEST_F(TypesettingAssist, InlineRestoresStyleAndSplitKeepsCommentAndPlaceholder) {
	Source source(file, line);
	auto start = line.Text.get().find("缺");
	auto extent = [](AssStyle *, std::string const& text, double& w, double& h, double& d, double&) {
		w = text == "A　B" ? 60 : 20;
		h = 40;
		d = 8;
		return true;
	};
	Glyph glyph{.start = start, .end = start + 3, .font = "Other", .size = 38, .sx = 105, .sy = 100};
	auto first = source.Replace(glyph, extent);
	EXPECT_EQ(R"({\an5\pos(100,80)\bord2}A{\fnOther\fs38\fscx105}缺{\fnArial\fs48\fscx100}B)", first.text);
	EXPECT_TRUE(first.extra.empty());
	glyph.split = true;
	glyph.dy = -3;
	auto split = source.Replace(glyph, extent);
	EXPECT_EQ(R"({\an5\pos(100,80)\bord2}A{缺}　B)", split.text);
	EXPECT_EQ(R"({\bord2\an5\pos(100,77)\fnOther\fs38\fscx105}缺)", split.extra);
	EXPECT_EQ(R"({\an5\pos(100,80)\bord2}A缺B)", line.Text.get());
}
TEST_F(TypesettingAssist, SplitRespectsRightAndTopAlignmentAndDifferentDescents) {
	line.Text = R"({\an9\pos(300,40)}A中B)";
	Source source(file, line);
	auto start = line.Text.get().find("中");
	auto extent = [](AssStyle *style, std::string const& text, double& w, double& h, double& d, double&) {
		w = text == "A　B" ? 80 : text == "A" ? 10
											  : 40;
		h = style->font == "Other" ? 30 : 50;
		d = style->font == "Other" ? 4 : 10;
		return true;
	};
	Glyph glyph{.start = start, .end = start + 3, .font = "Other", .size = 30, .sx = 100, .sy = 100, .split = true, .dx = 2};
	// Slot centre 252 including the offset, baseline 80, top-right anchor (272, 54).
	EXPECT_EQ(R"({\an9\pos(272,54)\fnOther\fs30}中)", source.Replace(glyph, extent).extra);
}
TEST_F(TypesettingAssist, InlineOnlyChangesAndRestoresDifferentFields) {
	line.Text = R"({\fnLocal\fs32\fscx85}A缺B)";
	Source source(file, line);
	auto start = line.Text.get().find("缺");
	Glyph glyph{.start = start, .end = start + 3, .font = "Local", .size = 32, .sx = 85, .sy = 100};
	EXPECT_EQ(line.Text.get(), source.Replace(glyph, nullptr).text);
	glyph.font = "Other";
	EXPECT_EQ(R"({\fnLocal\fs32\fscx85}A{\fnOther}缺{\fnLocal}B)", source.Replace(glyph, nullptr).text);
	glyph.end++;
	EXPECT_EQ(R"({\fnLocal\fs32\fscx85}A{\fnOther}缺B)", source.Replace(glyph, nullptr).text);
	glyph.start--;
	EXPECT_EQ(R"({\fnOther\fs32\fscx85}A缺B)", source.Replace(glyph, nullptr).text);
}
TEST_F(TypesettingAssist, CompareGlyphFieldsAtPanelPrecision) {
	line.Text = R"({\fs31.12346\fscx98.12346\fscy101.23454}A缺B)";
	Source source(file, line);
	auto start = line.Text.get().find("缺");
	Glyph glyph{.start = start, .end = start + 3, .font = "Arial", .size = 31.1235, .sx = 98.1235, .sy = 101.2345};
	EXPECT_EQ(line.Text.get(), source.Replace(glyph, nullptr).text);
	glyph.font = "Other";
	EXPECT_EQ(R"({\fs31.12346\fscx98.12346\fscy101.23454}A{\fnOther}缺{\fnArial}B)", source.Replace(glyph, nullptr).text);
	glyph.sx = 98.1236;
	EXPECT_EQ(R"({\fs31.12346\fscx98.12346\fscy101.23454}A{\fnOther\fscx98.1236}缺{\fnArial\fscx98.1235}B)", source.Replace(glyph, nullptr).text);
}
TEST_F(TypesettingAssist, SplitInheritsStyleAndPreservesRequiredOverrides) {
	file.GetStyle("Default")->scaley = 100.00004;
	line.Text = R"({\an2\pos(100,80)\fs32\fscx85}A缺B)";
	Source source(file, line);
	auto start = line.Text.get().find("缺");
	auto extent = [](AssStyle *, std::string const& text, double& w, double& h, double& d, double&) {
		w = text == "A　B" ? 60 : 20;
		h = 40;
		d = 8;
		return true;
	};
	Glyph glyph{.start = start, .end = start + 3, .font = "Other", .size = 48, .sx = 85, .sy = 100, .split = true};
	EXPECT_EQ(R"({\pos(100,80)\fnOther\fscx85}缺)", source.Replace(glyph, extent).extra);
	glyph.font = "Arial";
	glyph.sx = 100;
	EXPECT_EQ(R"({\pos(100,80)}缺)", source.Replace(glyph, extent).extra);
}
TEST_F(TypesettingAssist, RejectsPartialGraphemesAndOverrideInjection) {
	line.Text = "Ae\xCC\x81"
				"B";
	Source source(file, line);
	Glyph glyph{.start = 1, .end = 2, .font = "Other", .size = 30, .sx = 100, .sy = 100};
	EXPECT_THROW((void)source.Replace(glyph, nullptr), std::invalid_argument);
	glyph.end = 4;
	EXPECT_NE(std::string::npos, source.Replace(glyph, nullptr).text.find("e\xCC\x81"));
	glyph.font = R"(Other\pos(1,2))";
	EXPECT_THROW((void)source.Replace(glyph, nullptr), std::invalid_argument);
}
TEST_F(TypesettingAssist, SelectionMustCoverWholeVisibleGraphemes) {
	line.Text = "{\\fs30}缺e\xCC\x81";
	Source source(file, line);
	EXPECT_THROW((void)source.CountSelection(2, 10), std::invalid_argument);
	EXPECT_THROW((void)source.CountSelection(7, 9), std::invalid_argument);
	EXPECT_THROW((void)source.CountSelection(10, 11), std::invalid_argument);
	EXPECT_EQ(2u, source.CountSelection(7, 13));
}
TEST_F(TypesettingAssist, VideoSuppliesAbsentLayoutWithoutChangingScriptCoordinates) {
	file.SetResolution(ScriptResolutionType::PlayRes, 384, 288);
	file.SetScriptInfo("LayoutResX", "");
	file.SetScriptInfo("LayoutResY", "");
	using aegisub::ink::Canvas;
	Canvas video{.width = 1920, .height = 1080};
	auto env = MeasurementEnvironment(file, video);
	EXPECT_EQ(video, env.storage);
	EXPECT_EQ(video, env.layout);
	EXPECT_EQ((Canvas{.width = 384, .height = 288}), env.output);
	file.SetScriptInfo("LayoutResX", "640");
	file.SetScriptInfo("LayoutResY", "480");
	env = MeasurementEnvironment(file, video);
	EXPECT_EQ((Canvas{.width = 640, .height = 480}), env.layout);
	EXPECT_EQ(video, env.storage);
}
TEST_F(TypesettingAssist, UpdatesOnlyAuthorizedTags) {
	Source source(file, line);
	EXPECT_EQ(R"({\an5\bord2\pos(1,2)\frz-15}A缺B)", source.Edit(R"(\pos(1,2)\frz-15)").text);
	EXPECT_EQ(R"({\an5\pos(100,80)\bord2\fs60}A缺B)", source.Edit(R"(\fs60)").text);
	for (auto text : {R"({\t(\fs50)}A)", R"(A{\r}B)", R"(A\NB)", R"({\p1}m 0 0 l 1 1)", R"({\move(1,2,3,4)}A)"}) {
		line.Text = text;
		EXPECT_THROW((void)Source(file, line), std::invalid_argument);
	}
}
}
