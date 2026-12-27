#include "../../src/typesetting/path_metrics.h"
#include "../../src/ass/path_layout.h"
#include "../../src/ass/measure.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/transient_font_set.h"
#include "../../src/kasane_runtime.h"

#include <cmath>
#include <numeric>
#include <gtest/gtest.h>

namespace {
using aegisub::path_layout::Measure;

TEST(PathMetrics, RejectsNonIndependentEventsAndTransientFonts) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	for (auto text : {"AB", R"(a\Nb)", R"({\p1}m 0 0 l 1 1)", R"({\t(\fs40)}x)", R"({\fn@Arial}x)"}) {
		row.Text = text;
		EXPECT_FALSE(Measure(file, row)) << text;
	}
	auto fonts = std::make_shared<TransientFontSet>();
	fonts->fonts.emplace_back();
	file.SetTransientFonts(fonts);
	row.Text = "A";
	EXPECT_FALSE(Measure(file, row));
}

#ifdef WITH_KASANE
TEST(PathMetrics, IsolatedLogicalWidthMatchesSingleGlyphAdvance) {
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) GTEST_SKIP();
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	auto& row = file.Events.front();
	row.Text = R"({\pos(300,200)}A)";
	auto metric = Measure(file, row);
	ASSERT_TRUE(metric);
	aegisub::measure::Options options{.isolated = true, .play_canvas = true, .logical = true, .coverage = false, .runs = true};
	std::vector<aegisub::measure::Sample> samples{{.index = row.Id, .video_ms = 0}};
	aegisub::measure::AssMeasurementService(aegisub::measure::Backend::Kasane).MeasureBatch(file, options, samples, [] {});
	auto box = samples.front().logical.rect;
	ASSERT_TRUE(box);
	EXPECT_DOUBLE_EQ(metric->advance, box->right - box->left);
	ASSERT_TRUE(samples.front().layout);
	auto const& layout = *samples.front().layout;
	ASSERT_STREQ("ok", layout.status.state) << layout.status.reason;
	ASSERT_EQ(1u, layout.lines.size());
	ASSERT_EQ(1u, layout.runs.size());
	for (auto node : {&layout.lines.front(), &layout.runs.front().node}) {
		ASSERT_TRUE(node->metrics);
		EXPECT_DOUBLE_EQ(metric->advance, node->metrics->advance);
		EXPECT_DOUBLE_EQ(metric->baseline, node->metrics->baseline);
		EXPECT_DOUBLE_EQ(metric->ascent, node->metrics->ascent);
		EXPECT_DOUBLE_EQ(metric->descent, node->metrics->descent);
	}
}

TEST(PathMetrics, DistinctEventsMatchIsolatedLayoutAcrossStylesAndPositions) {
	using namespace aegisub::path_layout;
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) GTEST_SKIP() << "Requires Kasane layout";
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	auto& row = file.Events.front();
	row.Start = 1220;
	row.End = 2000;
	std::vector<std::string> texts{R"({\pos(10,20)\an7}A)", R"({\pos(10,20)\an7\fscx125}A)", R"({\pos(10,20)}中)",
								   R"({\pos(10,20)\fsp3}\h)", R"({\pos(10,20)}中)", R"({\pos(40,80)\rDefault}B)", "", "x", "y"};
	auto run = MeasureRun(file, row, texts);
	ASSERT_TRUE(run.error.empty()) << run.error;
	ASSERT_EQ(texts, run.texts);
	ASSERT_EQ(texts.size(), run.metrics.size());
	for (size_t i = 0; i < texts.size(); ++i) {
		AssDialogue unit(row);
		unit.Text = texts[i];
		auto expected = Measure(file, unit);
		ASSERT_TRUE(expected) << i;
		EXPECT_DOUBLE_EQ(expected->advance, run.metrics[i].advance) << i;
		EXPECT_DOUBLE_EQ(expected->ascent, run.metrics[i].ascent) << i;
		EXPECT_DOUBLE_EQ(expected->descent, run.metrics[i].descent) << i;
		EXPECT_DOUBLE_EQ(expected->baseline, run.metrics[i].baseline) << i;
	}
	// Distinct positions force multiple frames. Include a duplicate spanning frames.
	texts.clear();
	for (int y = 0; y < 300; ++y)
		texts.push_back("{\\an7\\pos(20," + std::to_string(y) + ")}A");
	texts.push_back(texts.front());
	run = MeasureRun(file, row, texts);
	ASSERT_TRUE(run.error.empty()) << run.error;
	ASSERT_EQ(texts, run.texts);
	ASSERT_EQ(texts.size(), run.metrics.size());
	for (size_t i = 0; i < run.metrics.size(); ++i)
		EXPECT_DOUBLE_EQ(run.metrics[i].ascent + static_cast<double>(i % 300), run.metrics[i].baseline) << i;
	texts[2] = "AB";
	EXPECT_FALSE(MeasureRun(file, row, texts).error.empty());
}

TEST(PathMetrics, FitsMeasuredTextInsideThePath) {
	using namespace aegisub::path_layout;
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) GTEST_SKIP() << "Requires Kasane layout";
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	auto& style = file.Styles.front();
	style.font = "Arial";
	style.fontsize = 32;
	style.bold = false;
	auto& row = file.Events.front();
	row.Text = R"({\pos(300,200)\bord2.5\shad1.25}AVfiTest09)";
	auto info = Inspect(file, row, true);
	ASSERT_EQ(10u, info.units.size());
	auto original = MeasureRun(file, row, info.measurement_units);
	ASSERT_TRUE(original.error.empty()) << original.error;
	for (int dy : {0, 12, 15, 30}) {
		double target = std::hypot(450., dy);
		auto fitted = FitWidth(file, row, original, target);
		ASSERT_TRUE(fitted.error.empty()) << fitted.error;
		ASSERT_EQ(info.units.size(), fitted.texts.size());
		std::vector<double> widths;
		for (auto const& text : fitted.texts) {
			AssDialogue unit(row);
			unit.Text = text;
			auto m = Measure(file, unit);
			ASSERT_TRUE(m);
			widths.push_back(m->advance);
		}
		double sum = std::accumulate(widths.begin(), widths.end(), 0.);
		EXPECT_DOUBLE_EQ(sum, fitted.advance);
		EXPECT_LE(sum, target);
		EXPECT_NO_THROW(Centers(widths, target, 0, 0, false));
		// One rounding step per glyph can prevent an exact fit. A larger
		// scale just beyond the search interval must overshoot in that case.
		if (target - sum > .05) {
			double wider = 0;
			for (auto const& text : fitted.texts) {
				AssDialogue unit(row);
				unit.Text = text;
				auto scaled = ScaleWidth(file, unit, 1.0001);
				ASSERT_TRUE(scaled.error.empty());
				unit.Text = scaled.text;
				auto m = Measure(file, unit);
				ASSERT_TRUE(m);
				wider += m->advance;
			}
			EXPECT_GT(wider, target);
		}
	}
	EXPECT_FALSE(FitWidth(file, row, original, 0).error.empty());
	EXPECT_FALSE(FitWidth(file, row, original, -1).error.empty());
}

TEST(PathMetrics, FitHandlesCoarseStepsAcrossManyEqualAdvances) {
	using namespace aegisub::path_layout;
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) GTEST_SKIP() << "Requires Kasane layout";
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 480);
	file.Styles.front().font = "Arial";
	file.Styles.front().fontsize = 32;
	auto& row = file.Events.front();
	auto original = MeasureRun(file, row, std::vector<std::string>(200, R"({\pos(300,200)}中)"));
	ASSERT_TRUE(original.error.empty()) << original.error;
	for (int dy : {0, 12, 30, 60}) {
		double target = std::hypot(450., dy);
		auto fitted = FitWidth(file, row, original, target);
		ASSERT_TRUE(fitted.error.empty()) << dy << " " << fitted.error;
		EXPECT_LE(fitted.advance, target);
		EXPECT_GT(fitted.advance, 0);
	}
}

TEST(PathMetrics, RepeatedUnitsKeepTheirStyleAndReservedSpace) {
	using namespace aegisub::path_layout;
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) GTEST_SKIP() << "Requires Kasane layout";
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = R"({\pos(20,50)}AA A{\fscx150}AA)";
	auto info = Inspect(file, row, true);
	ASSERT_EQ(6u, info.units.size());
	ASSERT_TRUE(info.units[2].empty());
	auto original = MeasureRun(file, row, info.measurement_units);
	ASSERT_TRUE(original.error.empty()) << original.error;
	auto fitted = FitWidth(file, row, original, original.advance * .75);
	ASSERT_TRUE(fitted.error.empty()) << fitted.error;
	for (auto const *run : {&original, &fitted}) {
		ASSERT_EQ(6u, run->metrics.size());
		EXPECT_GT(run->metrics[4].advance, run->metrics[0].advance);
		for (size_t i = 0; i < run->metrics.size(); ++i) {
			AssDialogue unit(row);
			unit.Text = run->texts.at(i);
			auto individual = Measure(file, unit);
			ASSERT_TRUE(individual);
			EXPECT_DOUBLE_EQ(individual->advance, run->metrics[i].advance);
		}
	}
}

TEST(PathMetrics, ApiPrefixesAndFeaturesAreIndependent) {
	using namespace aegisub::kasane;
	auto runtime = Load();
	if (!runtime) GTEST_SKIP() << "Kasane is not installed";
	auto api = *runtime;
	api.size = 192;
	EXPECT_FALSE(HasLayout(api));
	EXPECT_FALSE(HasBitmap(api));
	if (!HasLayout(*runtime) || !HasBitmap(*runtime)) GTEST_SKIP() << "Requires the full bitmap and layout SDK";
	api.size = 232;
	EXPECT_TRUE(HasLayout(api));
	EXPECT_FALSE(HasBitmap(api));
	api.size = 288;
	EXPECT_TRUE(HasBitmap(api));
	api.size = 304;
	EXPECT_TRUE(HasLayout(api));
	api.span_at = nullptr; // Path metrics only need line and run nodes.
	EXPECT_TRUE(HasLayout(api));
	api.command_at = nullptr;
	EXPECT_FALSE(HasPaths(api));
	EXPECT_TRUE(HasLayout(api));
#ifdef KASANE_CAP_EFFECTIVE
	EXPECT_FALSE(HasCoverage(api));
	EXPECT_FALSE(HasEffective(api));
	EXPECT_FALSE(HasEventSource(api));
	api.size = 344;
	api.capabilities &= ~(KASANE_CAP_EVENT_COVERAGE | KASANE_CAP_EVENT_SOURCE | KASANE_CAP_EFFECTIVE);
	EXPECT_FALSE(HasCoverage(api));
	EXPECT_FALSE(HasEffective(api));
	EXPECT_FALSE(HasEventSource(api));
#endif
	api.node_at = nullptr;
	EXPECT_FALSE(HasLayout(api));
	EXPECT_TRUE(HasBitmap(api));
	api = *runtime;
	api.stream_begin = nullptr;
	EXPECT_FALSE(HasBitmap(api));
	EXPECT_TRUE(HasLayout(api));
	api.capabilities &= ~KASANE_CAP_LAYOUT;
	EXPECT_FALSE(HasLayout(api));
}
#endif

TEST(PathMetrics, MeasuresFinalIndependentEventsOnceInPlayRes) {
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
	auto& style = file.Styles.front();
	style.font = "Arial";
	style.fontsize = 32;
	auto& row = file.Events.front();
	auto measure = [&](std::string const& text) {
		row.Text = text;
		auto result = Measure(file, row);
		EXPECT_EQ(text, row.Text.get());
		return result;
	};
	auto a = measure("A");
#ifdef WITH_KASANE
	auto runtime = aegisub::kasane::Load();
	if (!runtime || !aegisub::kasane::HasLayout(*runtime)) {
		EXPECT_FALSE(a);
		return;
	}
#else
	EXPECT_FALSE(a);
	return;
#endif
	ASSERT_TRUE(a);
	EXPECT_GT(a->advance, 0);
	EXPECT_GT(a->ascent, 0);
	EXPECT_GE(a->descent, 0);
	auto positioned = measure(R"({\an7\pos(20,40)}A)");
	ASSERT_TRUE(positioned);
	EXPECT_DOUBLE_EQ(40 + positioned->ascent, positioned->baseline);
	EXPECT_DOUBLE_EQ(a->advance, positioned->advance);
	auto spaced = measure(R"({\fsp3}A)");
	auto negative = measure(R"({\fsp-3}A)");
	auto scaled = measure(R"({\fscx150\fsp3}A)");
	ASSERT_TRUE(spaced && negative && scaled);
	EXPECT_NEAR(a->advance + 3, spaced->advance, 0.125);
	EXPECT_NEAR(a->advance - 3, negative->advance, 0.125);
	EXPECT_NEAR(1.5 * spaced->advance, scaled->advance, 0.125);
	auto space = measure(" ");
	auto hard = measure(R"(\h)");
	auto accented = measure(R"(\h)" "\xcc\x81");
	auto literal = measure("\xc2\xa0\xcc\x81");
	ASSERT_TRUE(accented && literal);
	EXPECT_DOUBLE_EQ(literal->advance, accented->advance);
	auto placeholder = measure("");
	auto styled = measure(R"({\fsp3} )");
	ASSERT_TRUE(space && hard && placeholder && styled);
	EXPECT_GT(space->advance, 0);
	EXPECT_DOUBLE_EQ(space->advance, hard->advance);
	EXPECT_DOUBLE_EQ(space->advance, placeholder->advance);
	EXPECT_NEAR(space->advance + 3, styled->advance, 0.125);
	EXPECT_TRUE(measure("👩🏽"));
	EXPECT_FALSE(measure("  "));
	EXPECT_TRUE(measure(R"(e{\c&H0000FF&}́)"));
	EXPECT_TRUE(measure("中"));
	row.Start = 1220;
	row.End = 2000;
	file.SetScriptInfo("LayoutResX", "1280");
	file.SetScriptInfo("LayoutResY", "720");
	auto doubled = measure("A");
	ASSERT_TRUE(doubled);
	EXPECT_NEAR(a->advance, doubled->advance, 0.125);
	EXPECT_NEAR(a->ascent, doubled->ascent, 0.125);
}
}
