#include "../../src/ass/style_match.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/libass_runtime.h"
#include "../../src/subtitle_history.h"
#include "../../src/subtitle_format.h"
#include "../../src/transient_font_set.h"
#include "../../src/subtitle_overlay_blend.h"
#include "../../src/typesetting/ink.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <vector>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>
#include <gtest/gtest.h>

namespace {
using namespace aegisub::ass;
class StyleMatch : public testing::Test {
	protected:
	AssFile file;
	AssDialogue& Add(std::string const& text) {
		auto& row = *new AssDialogue;
		row.End = 2000;
		row.Text = text;
		row.Style = "Default";
		file.Events.push_back(row);
		return row;
	}
	AssDialogue &ref, &dst;
	StyleMatch()
		: ref((file.LoadDefault(false), Add(R"({\bord4\blur2\be1\xshad-3\1c&H112233&\1a&H42&}A)"))),
		  dst(Add(R"({\pos(80,90)\an7\bord1\fscy130}B)")) {}
	MatchRequest request{.reference = ref.Id,
						 .targets = {dst.Id},
						 .ratio = .5,
						 .fields =
							 field::Border | field::Blur | field::Edge | field::Shadow | field::Color1 | field::Alpha1};
};
TEST_F(StyleMatch, SamplesUseVisibleGraphemesFromTheReferenceAndSelectedTarget) {
	ref.Text = R"({\bord4}山\N田\h中！)";
	dst.Text = "{\\pos(80,90)}O|n{\\i1}e\xCC\x81";
	auto& other = Add("Ignored");
	other.Style = "Missing";
	auto& comment = Add("Comment");
	comment.Comment = true;
	auto& drawing = Add(R"({\p1}m 0 0 l 1 1)");
	auto& more = Add("ABCdefghijklmn");
	std::set<AssDialogue *> selected{&ref, &dst, &comment, &drawing, &other, &more};
	auto [from, to] = MatchSamples(file, ref.Id, 0, selected);
	EXPECT_EQ("山|田|中", from);
	EXPECT_EQ("O|n|e\xCC\x81|A|B|C|d|e|f|g|h|i", to);
	selected.erase(&dst);
	selected.erase(&more);
	EXPECT_EQ(from, MatchSamples(file, ref.Id, 0, selected).second);
	EXPECT_EQ("I|g|n|o|r|e|d", MatchSamples(file, ref.Id, std::nullopt, selected).second);
	EXPECT_EQ("x|y|z", MatchSamples(file, ref.Id, 0, selected, "x|y|z").second);
	ref.Text = "字";
	dst.Text = "你好";
	auto short_samples = MatchSamples(file, ref.Id, 0, {&dst});
	EXPECT_EQ("字|字|字", short_samples.first);
	EXPECT_EQ("你|好|你|好", short_samples.second);
}
TEST_F(StyleMatch, SamplesKeepPunctuationReferencesMeasurable) {
	for (auto text : {"……", "♪", "  ", ""}) {
		ref.Text = text;
		auto defaults = MatchSamples(file, ref.Id, 0, {&ref});
		EXPECT_EQ("H|M|E", defaults.first);
		EXPECT_EQ(defaults.first, defaults.second);
		auto selected = MatchSamples(file, ref.Id, 0, {&ref, &dst});
		EXPECT_EQ("B|B|B", selected.first);
		EXPECT_EQ(selected.first, selected.second);
	}
}
TEST_F(StyleMatch, SharedStyleUsesRealReferencesAndOneUndo) {
	auto& target = *new AssStyle;
	target.name = "Secondary";
	target.outline_w = 1;
	target.UpdateData();
	file.Styles.push_back(target);
	dst.Style = target.name;
	dst.Start = 1000;
	auto& reset = Add(R"(A{\rSecondary}B{\rSecondary}C)");
	reset.Start = 1500;
	reset.End = 3000;
	auto& comment = Add("ignored");
	comment.Style = target.name;
	comment.Comment = true;
	SubtitleHistory history;
	agi::signal::Connection connection = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 20);
	});
	file.Commit("", AssFile::COMMIT_NEW);
	request.targets.clear();
	auto original = dst.GetEntryData();
	SharedStyleMatch match(file, request, 1);
	EXPECT_EQ(2u, match.Total());
	EXPECT_EQ(0u, match.Visible(999));
	EXPECT_EQ(1u, match.Visible(1000));
	EXPECT_EQ(2u, match.Visible(1500));
	EXPECT_EQ(1u, match.Visible(2000));
	EXPECT_EQ(0u, match.Visible(3000));
	auto copy = match.Preview(file, request);
	EXPECT_EQ(2., copy->Styles.back().outline_w);
	EXPECT_EQ(1., target.outline_w);
	EXPECT_NE(std::string::npos, match.Report().find("\\blur2"));
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_EQ(2., file.Styles.back().outline_w);
	EXPECT_EQ(original, dst.GetEntryData());
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ(1., file.Styles.back().outline_w);
	EXPECT_FALSE(history.CanUndo());
}
TEST_F(StyleMatch, SharedStyleAppliesUnscaledBlurOnlyToAuthorizedDialogue) {
	ref.Text = R"({\blur5\bord8}Reference)";
	dst.Text = R"({\pos(80,90)\blur1\be2}B)";
	auto& other = Add("Unselected");
	auto& comment = Add("Comment");
	comment.Comment = true;
	auto& unrelated = Add("Other style");
	auto& style = *new AssStyle;
	style.name = "Other";
	style.UpdateData();
	file.Styles.push_back(style);
	unrelated.Style = style.name;
	request.apply_inline = true;
	request.targets = {ref.Id, dst.Id, comment.Id, unrelated.Id};
	request.fields = field::Border | field::Blur;
	SubtitleHistory history;
	agi::signal::Connection connection = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 20);
	});
	file.Commit("", AssFile::COMMIT_NEW);
	auto original = dst.Text.get();
	auto outline = file.Styles.front().outline_w;
	SharedStyleMatch match(file, request, 0);
	auto preview = match.Preview(file, request);
	auto expected = R"({\pos(80,90)\be2\blur5}B)";
	EXPECT_EQ(expected, std::next(preview->Events.begin())->Text.get());
	EXPECT_EQ(4., preview->Styles.front().outline_w);
	EXPECT_EQ(original, dst.Text.get());
	auto stale = request;
	stale.targets = {other.Id};
	EXPECT_THROW(match.Publish(file, stale, "match"), std::invalid_argument);
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_EQ(expected, dst.Text.get());
	EXPECT_EQ("Unselected", other.Text.get());
	EXPECT_EQ("Comment", comment.Text.get());
	EXPECT_EQ("Other style", unrelated.Text.get());
	EXPECT_EQ(R"({\blur5\bord8}Reference)", ref.Text.get());
	EXPECT_EQ(4., file.Styles.front().outline_w);
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ(original, std::next(file.Events.begin())->Text.get());
	EXPECT_EQ(outline, file.Styles.front().outline_w);
	EXPECT_FALSE(history.CanUndo());
}
TEST_F(StyleMatch, SharedStyleBlurAloneIsIdempotentAndRejectsUnsafeSelections) {
	request.apply_inline = true;
	request.fields = field::Blur;
	SharedStyleMatch match(file, request, 0);
	ASSERT_TRUE(match.Changed());
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_FALSE(SharedStyleMatch(file, request, 0).Publish(file, request, "match"));
	ref.Text = "Plain";
	ASSERT_TRUE(SharedStyleMatch(file, request, 0).Publish(file, request, "match"));
	EXPECT_NE(std::string::npos, dst.Text.get().find("\\blur0"));
	for (auto text : {R"({\r}A)", R"(A{\rDefault}B)", R"({\t(\blur4)}A)"}) {
		dst.Text = text;
		EXPECT_THROW(SharedStyleMatch(file, request, 0), std::invalid_argument);
	}
	request.targets = {ref.Id};
	EXPECT_THROW(SharedStyleMatch(file, request, 0), std::invalid_argument);
}
TEST_F(StyleMatch, UncheckingBlurRestoresOriginalTextAndKeepsStyleChanges) {
	request.apply_inline = true;
	request.fields = field::Blur | field::Border;
	ref.Text = R"({\blur5\bord8}Reference)";
	dst.Text = R"({\blur1\be2}Target)";
	SharedStyleMatch enabled(file, request, 0);
	EXPECT_EQ(R"({\be2\blur5}Target)", enabled.Preview(file, request)->Events.back().Text.get());
	request.fields = field::Border;
	EXPECT_THROW(enabled.Publish(file, request, "match"), std::invalid_argument);
	SharedStyleMatch disabled(file, request, 0);
	auto preview = disabled.Preview(file, request);
	EXPECT_EQ(dst.Text.get(), preview->Events.back().Text.get());
	EXPECT_TRUE(disabled.InlineTags().empty());
	ASSERT_TRUE(disabled.Publish(file, request, "match"));
	EXPECT_EQ(4., file.Styles.front().outline_w);
	EXPECT_EQ(R"({\blur1\be2}Target)", dst.Text.get());
	request.fields = 0;
	EXPECT_FALSE(SharedStyleMatch(file, request, 0).Changed());
}
TEST_F(StyleMatch, SharedInlineEffectsRespectSelectionScaleAndCombinedTags) {
	ref.Text = R"({\xbord2\ybord8\xshad-6\yshad4\be3\blur5}A)";
	dst.Text = R"({\pos(80,90)\bord1\shad2\be1}B)";
	auto& other = Add("Other");
	request.fields = field::Border | field::Shadow | field::Edge | field::Blur;
	request.apply_inline = true;
	SharedStyleMatch match(file, request, 0);
	auto preview = match.Preview(file, request);
	auto const& text = std::next(preview->Events.begin())->Text.get();
	for (auto tag : {"\\pos(80,90)", "\\xbord1", "\\ybord4", "\\xshad-3", "\\yshad2", "\\be3", "\\blur5"})
		EXPECT_NE(std::string::npos, text.find(tag)) << text;
	EXPECT_EQ(file.Styles.front(), preview->Styles.front());
	EXPECT_EQ(R"({\pos(80,90)\bord1\shad2\be1}B)", dst.Text.get());
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_EQ(text, dst.Text.get());
	EXPECT_EQ("Other", other.Text.get());
	EXPECT_FALSE(SharedStyleMatch(file, request, 0).Changed());
}
TEST_F(StyleMatch, SharedInlineEffectsKeepUncheckedTagsAndStoreSymmetricFields) {
	request.apply_inline = true;
	ref.Text = R"({\bord8\shad6}A)";
	dst.Text = R"({\blur3\be2\bord1\shad1}B)";
	request.fields = field::Border | field::Shadow | field::Edge;
	SharedStyleMatch match(file, request, 0);
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_EQ(4., file.Styles.front().outline_w);
	EXPECT_EQ(3., file.Styles.front().shadow_w);
	EXPECT_EQ(R"({\blur3\bord1\shad1\be0}B)", dst.Text.get());
	ref.Text = R"({\xshad-4\yshad-4\be3}A)";
	request.fields = field::Shadow;
	ASSERT_TRUE(SharedStyleMatch(file, request, 0).Publish(file, request, "match"));
	EXPECT_EQ(R"({\blur3\bord1\be0\xshad-2\yshad-2}B)", dst.Text.get());
	EXPECT_EQ(3., file.Styles.front().shadow_w);
}
TEST_F(StyleMatch, SharedStyleOffersBlurAsPasteableLineTag) {
	ref.Text = R"({\blur5}Reference)";
	request.targets.clear();
	request.fields = field::Blur;
	SharedStyleMatch match(file, request, 0);
	EXPECT_EQ(R"({\blur5})", match.InlineTags());
	EXPECT_FALSE(match.Changed());
	auto preview = match.Preview(file, request);
	EXPECT_EQ(dst.Text.get(), preview->Events.back().Text.get());
	ref.Text = "Reference";
	EXPECT_TRUE(SharedStyleMatch(file, request, 0).InlineTags().empty());
}
TEST_F(StyleMatch, SharedStylePreservesUnselectedPrecision) {
	auto& target = file.Styles.front();
	target.spacing = -2;
	target.scaley = 133.333333;
	target.outline_w = 1.333333;
	target.UpdateData();
	request.targets.clear();
	request.fields = field::Blur;
	EXPECT_FALSE(SharedStyleMatch(file, request, 0).Changed());
	request.fields = field::Color1;
	SharedStyleMatch match(file, request, 0);
	ASSERT_TRUE(match.Publish(file, request, "match"));
	EXPECT_EQ(-2., target.spacing);
	EXPECT_EQ(133.333333, target.scaley);
	EXPECT_EQ(1.333333, target.outline_w);
	EXPECT_EQ(target.RenderedDefinition(), AssStyle(target.GetEntryData()));
}
#ifdef _WIN32
TEST_F(StyleMatch, SharedStyleKeepsValidWidthNearCanvasEdge) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	file.SetScriptInfo("PlayResX", "40");
	file.SetScriptInfo("PlayResY", "100");
	file.SetScriptInfo("LayoutResX", "40");
	file.SetScriptInfo("LayoutResY", "100");
	auto& target = file.Styles.front();
	target.fontsize = 40;
	target.UpdateData();
	request.targets.clear();
	request.ratio = 1.01;
	request.from = request.to = "W|W|W";
	request.fields = field::Size;
	request.fit_width = true;
	SharedStyleMatch match(file, request, 0);
	SharedStyleMatch::MeasurementSession session;
	match.Measure(session);
	ASSERT_TRUE(match.Masks()) << match.Report();
	auto const& [a, b] = *match.Masks();
	EXPECT_NEAR(a.width * request.ratio, b.width, 1.);
}
#endif
TEST_F(StyleMatch, SharedStyleRejectsStaleDraft) {
	request.targets.clear();
	SharedStyleMatch match(file, request, 0);
	dst.Text = "changed";
	EXPECT_THROW(match.Preview(file, request), std::invalid_argument);
	EXPECT_THROW(match.Publish(file, request, "match"), std::invalid_argument);
}
TEST_F(StyleMatch, SharedStyleRejectsDuplicateDefinitions) {
	auto& duplicate = *new AssStyle(file.Styles.front());
	duplicate.outline_w = 1;
	duplicate.UpdateData();
	file.Styles.push_back(duplicate);
	request.targets.clear();
	EXPECT_THROW(SharedStyleMatch(file, request, 1), std::invalid_argument);
}
TEST_F(StyleMatch, SharedStyleKeepsOverridesAndCompensatesForScale) {
	ref.Text = R"({\an8\fscx150\fsp4}A)";
	ref.Margin[2] = 37;
	request.targets.clear();
	request.fields = field::Spacing;
	request.vertical_margin = true;
	auto& style = file.Styles.front();
	style.scalex = 75;
	style.UpdateData();
	auto before = dst.Text.get();
	SharedStyleMatch match(file, request, 0);
	auto copy = match.Preview(file, request);
	EXPECT_EQ(4., copy->Styles.front().spacing);
	EXPECT_EQ(37, copy->Styles.front().Margin[2]);
	EXPECT_EQ(before, copy->Events.back().Text.get());
	EXPECT_EQ(0., style.spacing);
	EXPECT_NE(std::string::npos, match.Report().find("\\fsp0"));
	ref.Text = R"({\pos(100,200)}A)";
	EXPECT_THROW(SharedStyleMatch(file, request, 0), std::invalid_argument);
}
TEST_F(StyleMatch, SharedStyleMeasuresHeightAndWidthOnSampleOnly) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	ref.Text = R"({\fs64\fscx125}Reference)";
	request.targets.clear();
	request.ratio = 1;
	request.fields = field::Size;
	request.fit_width = true;
	SharedStyleMatch match(file, request, 0);
	SharedStyleMatch::MeasurementSession session;
	match.Measure(session);
#ifdef _WIN32
	ASSERT_TRUE(match.Masks()) << match.Report();
	auto const& [a, b] = *match.Masks();
	EXPECT_NEAR(a.height, b.height, 2);
	EXPECT_NEAR(a.width, b.width, 2);
	EXPECT_EQ(a.coverage.size(), static_cast<size_t>(a.height * a.width));
	auto copy = match.Preview(file, request);
	EXPECT_GT(copy->Styles.front().scalex, 100.);
	EXPECT_GT(copy->Styles.front().fontsize, 48.);
	EXPECT_EQ(ref.Text.get(), copy->Events.front().Text.get());
#endif
}
TEST_F(StyleMatch, IntegerSizeEvenForFractionalStartingPoint) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	using namespace aegisub::ink;
	Canvas canvas{.width = 640, .height = 360};
	Meter meter({.play = canvas, .layout = canvas, .storage = canvas, .output = canvas});
	AssStyle target;
#ifdef __linux__
	// The measurement rejects fallback faces. Use the font supplied by the Linux builder.
	target.font = "DejaVu Sans";
#endif
	target.fontsize = 39.9;
	auto result = meter.Solve(target, target, "H|M|E", "H|M|E", 1);
	ASSERT_TRUE(result.accepted);
	EXPECT_EQ(40., result.size);
}
TEST_F(StyleMatch, StaticFieldsAndProtectedBytes) {
	file.SetScriptInfo("ScaledBorderAndShadow", "no");
	StyleMatchPreview p(file, request);
	EXPECT_TRUE(p.Publish(file, request, "match"));
	auto text = dst.Text.get();
	for (auto s :
		 {"\\pos(80,90)", "\\an7", "\\fscy130", "\\blur1", "\\be1", "\\xshad-1.5", "\\1c&H112233&", "\\1a&H42&"})
		EXPECT_NE(text.npos, text.find(s)) << text;
	EXPECT_FALSE(StyleMatchPreview(file, request).Publish(file, request, "match"));
}
TEST_F(StyleMatch, AtomicAndStale) {
	auto before = dst.Text.get();
	StyleMatchPreview preview(file, request);
	ref.Text = "other";
	EXPECT_THROW(preview.Publish(file, request, "match"), std::invalid_argument);
	for (auto text : {R"({\r}B)", R"({\t(\bord3)}B)", R"(B{\bord9}C)", R"({\move(0,0,2,2)}B)"}) {
		request.targets.push_back(Add(text).Id);
		EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
		request.targets.pop_back();
	}
	EXPECT_EQ(before, dst.Text.get());
}
TEST_F(StyleMatch, NewStylesProtectReferences) {
	request.new_styles = true;
	auto& comment = Add(R"({\rMatched}X{\r}Y)");
	comment.Comment = true;
	EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
	comment.Text = R"({\rDefault}X{\r}Y)";
	auto& second = Add("C");
	auto& alt = *new AssStyle;
	alt.name = "Other";
	alt.font = "Verdana";
	alt.UpdateData();
	file.Styles.push_back(alt);
	second.Style = "Other";
	request.targets.push_back(second.Id);
	EXPECT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	EXPECT_EQ(4u, file.Styles.size());
	EXPECT_NE(dst.Style.get(), second.Style.get());
	EXPECT_EQ(2., file.Styles.back().outline_w);
	EXPECT_EQ("Verdana", file.Styles.back().font);
	EXPECT_FALSE(StyleMatchPreview(file, request).Publish(file, request, "match"));
}
TEST_F(StyleMatch, LaterBatchesSkipDefinitionsButProtectUnresolvedResets) {
	request.new_styles = true;
	ASSERT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	ASSERT_EQ("Matched", dst.Style.get());
	auto& comment = Add(R"({\rMatched 2}X)");
	comment.Comment = true;
	request.ratio = 1;
	EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
	EXPECT_EQ(2u, file.Styles.size());
	comment.Text = R"({\rMatched}X)";
	ASSERT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	EXPECT_EQ("Matched 2", dst.Style.get());
	EXPECT_EQ(2., file.GetStyle("Matched")->outline_w);
	EXPECT_EQ(4., file.Styles.back().outline_w);
	EXPECT_FALSE(StyleMatchPreview(file, request).Changed());
	EXPECT_EQ(3u, file.Styles.size());
}
TEST_F(StyleMatch, SaveReopenAndOneUndo) {
	SubtitleHistory history;
	int flags = 0;
	agi::signal::Connection connection = file.AddUndoManager([&](AssFileCommit commit) {
		flags = commit.type;
		history.Record(
			file, commit,
			[] {
				return SubtitleHistoryBookmark{};
			},
			20);
	});
	request.new_styles = true;
	request.targets.push_back(Add("Second").Id);
	file.Commit("", AssFile::COMMIT_NEW);
	auto original = dst.Text.get();
	ASSERT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	EXPECT_TRUE(flags & AssFile::COMMIT_STYLES);
	EXPECT_TRUE(flags & AssFile::COMMIT_DIAG_META);
	EXPECT_TRUE(flags & AssFile::COMMIT_DIAG_TEXT);
	EXPECT_EQ(2u, file.Styles.size());
	auto path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "style-match-%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove(path, ec);
		EXPECT_FALSE(ec);
	});
	SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8");
	AssFile loaded;
	SubtitleFormat::GetReader(path, "UTF-8")->ReadFile(&loaded, path, {}, "UTF-8", {});
	EXPECT_EQ(file.GetStyles(), loaded.GetStyles());
	EXPECT_EQ(file.Styles.back(), loaded.Styles.back());
	ASSERT_EQ(file.Events.size(), loaded.Events.size());
	auto next = loaded.Events.begin();
	for (auto const& line : file.Events) EXPECT_EQ(line.GetEntryData(), (next++)->GetEntryData());
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_FALSE(history.CanUndo());
	EXPECT_EQ(1u, file.Styles.size());
	EXPECT_EQ(original, std::next(file.Events.begin())->Text.get());
	EXPECT_EQ("Default", file.Events.back().Style.get());
}
TEST_F(StyleMatch, RejectFirstSizeOverrideAndRetainUnknownFontSize) {
	request.fields = field::Size | field::Border;
	ref.Text = R"({\fs64\bord5}A)";
	dst.Text = "B";
	request.ratio = 1;
#ifdef _WIN32
	if (libass::runtime::IsAvailable()) EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
#endif
	dst.Text = R"({\fnMissingFace1234}B)";
	EXPECT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	EXPECT_EQ(dst.Text.get().npos, dst.Text.get().find("\\fs"));
	auto preview = StyleMatchPreview(file, request);
	auto fonts = std::make_shared<TransientFontSet>();
	fonts->generation = 17;
	fonts->fonts.push_back({.original_name = "private.ttf", .mime_type = {}, .bytes = {}});
	file.SetTransientFonts(fonts);
	EXPECT_THROW(preview.Publish(file, request, "match"), std::invalid_argument);
	EXPECT_FALSE(StyleMatchPreview(file, request).Changed());
}
TEST_F(StyleMatch, WritesOnlyChangedInlineProperties) {
	ref.Text = R"({\bord5}A)";
	dst.Text = R"({\pos(40,60)\1c&HFFFFFF&}B)";
	request.ratio = 1;
	ASSERT_TRUE(StyleMatchPreview(file, request).Publish(file, request, "match"));
	EXPECT_EQ(R"({\pos(40,60)\1c&HFFFFFF&\xbord5\ybord5}B)", dst.Text.get());
}
TEST_F(StyleMatch, RefusesBoxesAndUncertainScaling) {
	file.SetScriptInfo("ScaledBorderAndShadow", "");
	EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
	request.fields = field::Color1;
	EXPECT_TRUE(StyleMatchPreview(file, request).Changed());
	for (int box : {3, 4}) {
		file.Styles.front().borderstyle = box;
		file.Styles.front().UpdateData();
		EXPECT_THROW((StyleMatchPreview(file, request)), std::invalid_argument);
	}
}
TEST_F(StyleMatch, DisplayGeometryDoesNotScaleAssDistances) {
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
	file.SetResolution(ScriptResolutionType::LayoutRes, 960, 540);
	request.storage = {.width = 720, .height = 480};
	request.output = {.width = 1440, .height = 1080};
	request.pixel_aspect = 4. / 3;
	request.fields = field::Border;
	for (auto scaled : {true, false}) {
		file.SetScriptInfo("ScaledBorderAndShadow", scaled ? "yes" : "no");
		dst.Text = R"({\pos(80,90)\bord1\fscy130}B)";
		StyleMatchPreview preview(file, request);
		EXPECT_NE(preview.Report().npos, preview.Report().find(scaled ? "4 × 4 px" : "5.33333 × 4.5 px")) << preview.Report();
		auto changed = request;
		changed.pixel_aspect = 1.;
		EXPECT_THROW(preview.Publish(file, changed, "match"), std::invalid_argument);
		ASSERT_TRUE(preview.Publish(file, request, "match"));
		for (auto const *tag : {"\\xbord2", "\\ybord2", "\\fscy130", "\\pos(80,90)"}) {
			EXPECT_NE(dst.Text.get().npos, dst.Text.get().find(tag)) << dst.Text.get();
		}
	}
}
TEST_F(StyleMatch, AttributeMatchWithoutRuntime) {
	if (libass::runtime::IsAvailable()) {
		GTEST_SKIP() << "Run without the app-local libass runtime";
	}
	ref.Text = R"({\fs64\bord5}A)";
	dst.Text = R"({\pos(80,90)\fs24}B)";
	request.fields = field::Size | field::Border;
	request.ratio = 1;
	StyleMatchPreview preview(file, request);
	EXPECT_NE(preview.Report().npos, preview.Report().find("libass unavailable"));
	ASSERT_TRUE(preview.Publish(file, request, "match"));
	EXPECT_NE(dst.Text.get().npos, dst.Text.get().find("\\fs24\\"));
	EXPECT_NE(dst.Text.get().npos, dst.Text.get().find("\\xbord5"));
}
#if AEGISUB_MATROSKA_PARSING
TEST(StyleMatchImport, AttachedFontLocksOnlySize) {
	auto const *path = std::getenv("AEGISUB_STYLE_MATCH_MKV");
	if (path == nullptr) {
		GTEST_SKIP() << "See docs/style-match.md for the attached-font fixture";
	}
	ASSERT_TRUE(libass::runtime::IsAvailable());
	AssFile file;
	auto mkv = agi::fs::PathFromString(path);
	SubtitleFormat::GetReader(mkv, "UTF-8")->ReadFile(&file, mkv, {}, "UTF-8", {});
	auto fonts = file.GetTransientFonts();
	ASSERT_TRUE(fonts);
	ASSERT_EQ(1U, fonts->fonts.size());
	ASSERT_FALSE(fonts->fonts.front().bytes.empty());
	auto row = file.Events.begin();
	ASSERT_NE(row, file.Events.end());
	int reference = row->Id;
	++row;
	ASSERT_NE(row, file.Events.end());
	MatchRequest request{.reference = reference, .targets = {row->Id}, .fields = field::Size | field::Border};
	StyleMatchPreview preview(file, request);
	EXPECT_NE(preview.Report().npos, preview.Report().find("Transient and system font ownership")) << preview.Report();
	ASSERT_TRUE(preview.Publish(file, request, "match"));
	EXPECT_NE(row->Text.get().npos, row->Text.get().find("\\fs24\\"));
	EXPECT_NE(row->Text.get().npos, row->Text.get().find("\\xbord5"));
	StyleMatchPreview stale(file, request);
	file.SetTransientFonts({});
	EXPECT_THROW(stale.Publish(file, request, "match"), std::invalid_argument);
#ifdef _WIN32
	EXPECT_TRUE(StyleMatchPreview(file, request).Changed());
#endif
}
#endif
#ifdef _WIN32
TEST_F(StyleMatch, MissingGlyphInInstalledFamilyLocksOnlySize) {
	if (!libass::runtime::IsAvailable()) {
		GTEST_SKIP();
	}
	ref.Text = R"({\fnArial\fs64\bord5}A)";
	dst.Text = R"({\pos(80,90)\fnArial\fs24}B)";
	request.fields = field::Size | field::Border;
	request.ratio = 1;
	request.to = "山|田|中";
	StyleMatchPreview preview(file, request);
	auto const& report = preview.Report();
	RecordProperty("locked_preview", report);
	EXPECT_TRUE(report.find("fallback font") != report.npos || report.find("Missing sample glyphs") != report.npos) << report;
	ASSERT_TRUE(preview.Publish(file, request, "match"));
	EXPECT_NE(dst.Text.get().npos, dst.Text.get().find("\\fs24\\"));
	EXPECT_NE(dst.Text.get().npos, dst.Text.get().find("\\xbord5"));
	request.to = request.from;
	EXPECT_TRUE(StyleMatchPreview(file, request).Changed());
}
TEST_F(StyleMatch, CrossScriptAndSharedIdeographs) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	auto root = std::getenv("WINDIR");
	ASSERT_NE(root, nullptr);
	auto fonts = std::filesystem::path(root) / "Fonts";
	if (!std::filesystem::exists(fonts / "msyh.ttc") || !std::filesystem::exists(fonts / "meiryo.ttc"))
		GTEST_SKIP() << "Missing CJK font fixtures";
	ref.Text = R"({\fnMicrosoft YaHei\fs68}中文)";
	request.fields = field::Size;
	request.ratio = 1;
	request.from = "山|田|中";
	for (bool shared : {true, false}) {
		request.to = shared ? request.from : "H|M|E";
		dst.Text = shared ? R"({\pos(80,90)\fnMeiryo\fs28}日本語)" : R"({\pos(80,90)\fnArial\fs28}English)";
		StyleMatchPreview preview(file, request);
		EXPECT_TRUE(preview.Publish(file, request, "match")) << preview.Report();
		EXPECT_NE(std::string::npos, dst.Text.get().find(shared ? "\\fnMeiryo" : "\\fnArial"));
	}
}

TEST_F(StyleMatch, MeasuresUndecoratedInkCoverage) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	using namespace aegisub::ink;
	constexpr Canvas canvas{.width = 160, .height = 64};
	Meter meter({.play = canvas, .layout = canvas, .storage = canvas, .output = canvas});
	AssStyle style;
	style.font = "Arial";
	style.fontsize = 32;
	style.outline_w = 5;
	style.shadow_w = 3;
	style.primary.a = 180;
	style.underline = true;
	style.strikeout = true;
	// Compare with an independently authored plain ASS event and the overlay compositor.
	auto const& api = libass::runtime::GetApi();
	std::unique_ptr<ASS_Library, decltype(api.ass_library_done)> library(api.ass_library_init(), api.ass_library_done);
	ASSERT_TRUE(library);
	api.ass_set_extract_fonts(library.get(), 0);
	std::unique_ptr<ASS_Renderer, decltype(api.ass_renderer_done)> renderer(api.ass_renderer_init(library.get()), api.ass_renderer_done);
	ASSERT_TRUE(renderer);
	api.ass_set_frame_size(renderer.get(), canvas.width, canvas.height);
	api.ass_set_storage_size(renderer.get(), canvas.width, canvas.height);
	api.ass_set_font_scale(renderer.get(), 1.0);
	api.ass_set_fonts(renderer.get(), nullptr, "Arial", 1, nullptr, 1);
	constexpr auto script = R"([Script Info]
ScriptType: v4.00+
PlayResX: 160
PlayResY: 64
LayoutResX: 160
LayoutResY: 64
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,32,&H00FFFFFF,&H00FFFFFF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,5,0,0,0,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\pos(80,32)})";
	for (auto text : {"I", "Hg8", "W W"}) {
		SCOPED_TRACE(text);
		std::vector<unsigned char> pixels(canvas.width * canvas.height * 4);
		BgraSubtitleTargetView target{.data = pixels.data(), .stride = canvas.width * 4, .width = canvas.width, .height = canvas.height};
		auto bytes = std::string(script) + text + "\n";
		std::unique_ptr<ASS_Track, decltype(api.ass_free_track)> track(
			api.ass_read_memory(library.get(), bytes.data(), bytes.size(), nullptr), api.ass_free_track);
		ASSERT_TRUE(track);
		for (auto p = api.ass_render_frame(renderer.get(), track.get(), 500, nullptr); p; p = p->next)
			BlendLibassMaskIntoBgraTarget(target, SubtitleOverlayBlendMode::PremultipliedOverlay,
				p->dst_x, p->dst_y, p->w, p->h, p->bitmap, p->stride, p->color);
		int left = canvas.width, right = -1, top = canvas.height, bottom = -1;
		auto alpha = [&](int x, int y) { return pixels[4 * (y * canvas.width + x) + 3]; };
		for (int y = 0; y < canvas.height; ++y)
			for (int x = 0; x < canvas.width; ++x)
				if (alpha(x, y) >= 32) {
					left = std::min(left, x);
					right = std::max(right, x);
					top = std::min(top, y);
					bottom = std::max(bottom, y);
				}
		ASSERT_GE(right, left);
		uint64_t sum = 0;
		for (int y = top; y <= bottom; ++y)
			for (int x = left; x <= right; ++x) sum += alpha(x, y);
		auto ink = meter.MeasureInk(style, text);
		EXPECT_EQ(ink.left, left);
		EXPECT_EQ(ink.top, top);
		ASSERT_EQ(ink.width, right - left + 1);
		ASSERT_EQ(ink.height, bottom - top + 1);
		for (int y = top; y <= bottom; ++y)
			for (int x = left; x <= right; ++x)
				EXPECT_EQ(ink.coverage[(y - top) * ink.width + x - left], alpha(x, y));
		EXPECT_EQ(ink.height, meter.Observe(style, text));
		EXPECT_DOUBLE_EQ(ink.area, sum / 255.);
		EXPECT_DOUBLE_EQ(ink.density, sum / (255. * (right - left + 1) * (bottom - top + 1)));
	}
	EXPECT_THROW(meter.MeasureInk(style, ""), std::invalid_argument);
	EXPECT_THROW(meter.MeasureInk(style, "{bad}"), std::invalid_argument);
	EXPECT_THROW(meter.MeasureInk(style, "WWWWWWWWWWWW"), std::invalid_argument);
}
#endif

TEST_F(StyleMatch, IndependentMeasurement) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP();
	request.fields = field::Size;
	request.ratio = 1;
	dst.Text = R"({\pos(80,90)\fs24}B)";
	ref.Text = R"({\fs64}A)";
	StyleMatchPreview p(file, request);
#ifdef _WIN32
	EXPECT_TRUE(p.Publish(file, request, "match")) << p.Report();
	EXPECT_FALSE(StyleMatchPreview(file, request).Publish(file, request, "match"));
#endif
}
}
