#include "../../src/video_analysis/auto_blur.h"
#include "../../src/plane_edit/translation_backend.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/align_video/apply.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <limits>
using namespace aegisub::video_analysis;
namespace ass = aegisub::ass;

namespace {
Sample Point(int frame, int ms, double width, Failure failure = Failure::None) {
	return {.frame = frame, .ms = ms, .fit = {.width = width, .failure = failure}};
}
Patch Texture(double sigma, double dx = 0, double gain = 1, double quant = 0, double zoom = 1) {
	Patch patch{};
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			double value = 0;
			for (auto [u, v] : std::vector<std::pair<double, double>>{{.18, .12}, {.42, -.35}, {.75, .28}, {1.25, -.72}, {-.24, 1.88}})
				value += 21 * std::cos(((x - dx - 31.5) / zoom + 31.5) * u + ((y - 31.5) / zoom + 31.5) * v) * std::exp(-.5 * sigma * sigma * (u * u + v * v));
			value = 118 + gain * value;
			patch[y * 64 + x] = static_cast<float>(quant ? std::round(value / quant) * quant : value);
		}
	return patch;
}
}
TEST(auto_blur, tracking_measures_moving_texture_without_refreshing_from_defocus) {
	using namespace aegisub::motion_track;
	GrayPatch image{.width = 96, .height = 96, .stride = 96};
	image.gray.resize(96 * 96);
	auto draw = [&](int x, double width) {
		auto patch = Texture(width);
		std::ranges::fill(image.gray, 118);
		for (int y = 0; y < 64; ++y)
			for (int i = 0; i < 64; ++i)
				image.gray[(16 + y) * 96 + x + i] = static_cast<uint8_t>(std::round(patch[y * 64 + i]));
	};
	draw(16, 0);
	aegisub::plane_edit::TranslationTrackerBackend backend({.template_refresh = true, .track_defocus = true});
	ASSERT_EQ(TrackStatus::Ok, backend.Reset({.roi = {.x = 16, .y = 16, .w = 64, .h = 64},
		.template_gray = {.data = image.gray.data() + 16 * 96 + 16, .stride = 96, .width = 64, .height = 64}}));
	auto const original = backend.TemplateHash();
	for (int frame = 1; frame <= 3; ++frame) {
		double const width = frame == 2 ? 1.0 : 0.0;
		draw(16 + frame * 2, width);
		auto step = backend.Step({.frame = frame, .image = image.View(), .search_center_x = 47.5 + (frame - 1) * 2, .search_center_y = 47.5});
		ASSERT_EQ(TrackStatus::Ok, step.status) << frame;
		EXPECT_NEAR(47.5 + frame * 2, step.candidate_center_x, .5);
		EXPECT_NEAR(width, step.defocus, .21);
		EXPECT_EQ(original, backend.TemplateHash());
	}
}

TEST(auto_blur, similarity_separates_subpixel_zoom_from_optical_width) {
	using namespace aegisub::motion_track;
	std::vector<uint8_t> pixels(96 * 96, 118);
	auto draw = [&](Patch const& patch) {
		for (int y = 0; y < 64; ++y)
			for (int x = 0; x < 64; ++x)
				pixels[(16 + y) * 96 + x + 16] = static_cast<uint8_t>(std::round(patch[y * 64 + x]));
	};
	draw(Texture(0));
	aegisub::plane_edit::PlanarTrackerBackend backend(TrackModel::Similarity, true);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset({.model = TrackModel::Similarity, .roi = {16, 16, 64, 64},
		.template_gray = {.data = pixels.data() + 16 * 96 + 16, .stride = 96, .width = 64, .height = 64}}));
	for (double width : {0., 1.4, 0.}) {
		constexpr double zoom = 1.04;
		draw(Texture(width / zoom, .5, 1, 0, zoom));
		auto step = backend.Step({.image = {.data = pixels.data(), .stride = 96, .width = 96, .height = 96},
			.search_center_x = 48, .search_center_y = 47.5, .init_transform = {.matrix = {zoom, 0, 0, 0, zoom, 0, 0, 0, 1}}});
		ASSERT_EQ(TrackStatus::Ok, step.status);
		EXPECT_NEAR(width, step.defocus, .21);
	}
}

TEST(auto_blur, registered_width_and_rejections) {
	Reference reference(Texture(0));
	double error = 0;
	int valid = 0;
	for (double width : {0., .8, 1.5, 2.5, 3.5}) {
		auto fit = reference.Measure(Texture(width, 1.5, .65, 2));
		ASSERT_EQ(Failure::None, fit.failure) << width;
		EXPECT_NEAR(width, fit.width, .21);
		error += std::abs(fit.width - width);
		valid++;
	}
	std::printf("Quantized texture: %d/5 matched, MAE %.3f storage px\n", valid, error / valid);
	std::vector<Sample> stable;
	for (int i = 0; i < 9; i++) {
		auto result = reference.Measure(Texture(0, (i - 4) * .5, 1. - i * .06));
		EXPECT_EQ(Failure::None, result.failure);
		stable.push_back({.frame = i, .ms = i * 40, .fit = result});
	}
	EXPECT_FALSE(BuildCurve(stable, 0, 400, {}).changed);
	EXPECT_EQ(0, reference.Measure(Texture(0, 2)).width);
	EXPECT_EQ(0, reference.Measure(Texture(0, 0, .4)).width);
	EXPECT_NE(Failure::None, reference.Measure({}).failure);
	EXPECT_THROW((Reference{Patch{}}), std::invalid_argument);
	EXPECT_THROW((Reference{Texture(4)}), std::invalid_argument);
	Patch wave{};
	for (int i = 0; i < 4096; i++) wave[i] = static_cast<float>(120 + 80 * std::sin(i % 64));
	EXPECT_THROW((Reference{wave}), std::invalid_argument);
}
TEST(auto_blur, smoothing_keeps_the_reference_base_and_long_holes) {
	std::vector<Sample> samples{Point(10, 1010, 2), Point(11, 1050, 0), Point(12, 1095, 2), Point(13, 1130, 0, Failure::Weak), Point(14, 1160, 0, Failure::Weak), Point(15, 1200, 1)};
	auto result = BuildCurve(samples, 1000, 1250, {.base = 1.5, .smoothing_ms = 100});
	EXPECT_EQ(1.5, result.values[1]);
	EXPECT_EQ(1.5, result.values[3]);
	EXPECT_EQ(1.5, result.values[4]);
	EXPECT_LT(result.values[2], 2.5);
	EXPECT_EQ(Coverage::Missing, result.coverage[3]);
	auto text = ass::PreviewBlurCurve(ass::ParseDialogueText("abc"), 250, result.initial, result.windows, false);
	EXPECT_EQ(1.5, ass::Evaluate(text, {.target = ass::Target::Libass, .relative_ms = 50, .duration_ms = 250}).runs.at(0).blur.number);
}
TEST(auto_blur, vfr_holes_and_variance) {
	std::vector<Sample> samples{Point(0, 1000, 0), Point(1, 1040, 2), Point(2, 1090, 0, Failure::Weak), Point(3, 1120, 2), Point(4, 1180, 0, Failure::Mismatch), Point(5, 1220, 2)};
	auto curve = BuildCurve(samples, 1000, 1300, {.base = 3, .scale = 2});
	ASSERT_TRUE(curve.changed);
	EXPECT_EQ(Coverage::Interpolated, curve.coverage[2]);
	EXPECT_EQ(Coverage::Missing, curve.coverage[4]);
	auto result = ass::PreviewBlurCurve(ass::ParseDialogueText(R"({\pos(3,4)\blur3}a)"), 300, curve.initial, curve.windows, false);
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter})
		for (auto [time, value] : std::vector<std::pair<int, int>>{{0, 3}, {40, 5}, {90, 5}, {120, 5}, {180, 3}, {220, 5}})
			EXPECT_EQ(value, ass::Evaluate(result, {.target = target, .relative_ms = time, .duration_ms = 300}).runs.at(0).blur.number);
	EXPECT_THROW(ass::PreviewBlurCurve(result, 300, 3, curve.windows, false), std::invalid_argument);
	EXPECT_EQ(result->Source(), ass::PreviewBlurCurve(result, 300, 3, curve.windows, true)->Source());
	samples[1].ms = 1000;
	EXPECT_THROW(BuildCurve(samples, 1000, 1300, {}), std::invalid_argument);
}
TEST(auto_blur, checks_both_layer_numbers_in_document_order) {
	AssFile file;
	for (int i = 0; i < 3; ++i) file.Events.push_back(*new AssDialogue);
	auto& first = file.Events.front();
	auto& source = *std::next(file.Events.begin());
	auto& last = file.Events.back();
	first.Layer = 1;
	last.Layer = 2;
	source.Layer = 1;
	EXPECT_EQ(2, PlanLayers(file, source, true).fill);
	first.Layer = 2;
	EXPECT_EQ(1, PlanLayers(file, source, true).fill);
	first.Start = source.End;
	EXPECT_EQ(2, PlanLayers(file, source, true).fill);
	last.Layer = 1;
	EXPECT_EQ(1, PlanLayers(file, source, true).fill);
	EXPECT_FALSE(PlanLayers(file, source, false).fill);
	source.Layer = INT_MAX;
	EXPECT_EQ(INT_MAX, PlanLayers(file, source, true).fill);
}
TEST(auto_blur, alignment_keeps_single_ramp_and_removes_plateau_fade) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\fad(1,2)\i1}X)";
	auto clipped = [&](int start, int end) {
		line.Start = start;
		line.End = end;
		return aegisub::align_video::Plan(file, line, {.end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, {}, {.fade = true}).text;
	};
	EXPECT_EQ(R"({\fade(191,64,64,0,200,200,200)\i1}X)", clipped(100, 300));
	EXPECT_EQ(R"({\i1}X)", clipped(400, 1600));
	EXPECT_EQ(R"({\fade(64,64,191,0,0,0,200)\i1}X)", clipped(1700, 1900));
	line.Text = R"({\t(\alpha&H00&)}X)";
	EXPECT_THROW(clipped(100, 300), std::invalid_argument);
}

TEST(auto_blur, alignment_refuses_uncertain_fade_scope_without_editing_source) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Start = 0;
	line.End = 2000;
	for (auto source : {R"(A{\fad(100,200)}B)", R"({\fad(abc,20)}A)", R"({\fad(20,30}A)"}) {
		line.Text = source;
		EXPECT_THROW(aegisub::align_video::Plan(file, line, {.end_ms = 2000, .fade_in_ms = 400}, {}, {.fade = true}), std::invalid_argument) << source;
		EXPECT_EQ(source, line.Text.get());
	}
}
TEST(auto_blur, shared_window_interpolates_between_outside_samples_and_reports_first_error) {
	std::vector<Sample> samples{Point(10, 0, 4), Point(11, 400, 0)};
	auto curve = BuildCurve(samples, 0, 500, {});
	auto tree = ass::ParseDialogueText("X");
	auto clipped = PreviewCurve(tree, curve, samples, 100, 300, false);
	EXPECT_EQ(R"({\blur3\t(0,200,\blur1)}X)", clipped->Source());
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Start = 100;
	line.End = 300;
	line.Text = "X";
	EXPECT_EQ(clipped->Source(), aegisub::align_video::Plan(file, line, {.end_ms = 500}, samples, {.blur = true}).text);
	curve.values[1] = .027;
	try {
		PreviewCurve(tree, curve, samples, 0, 500, false);
		FAIL() << "Expected a readback error";
	}
	catch (BlurReadbackError const& error) {
		EXPECT_EQ(ass::Target::Libass, error.target);
		EXPECT_EQ(11, error.frame);
		EXPECT_EQ(.027, error.expected);
		EXPECT_EQ(0, error.actual);
	}
}

TEST(auto_blur, alignment_clips_selected_effects_without_moving_the_row) {
	AssFile file;
	file.Events.push_back(*new AssDialogue);
	auto& line = file.Events.front();
	line.Start = 200;
	line.End = 1800;
	line.Text = R"({\blur3\fad(20,30)\t(10,100,\fs30)}x)";
	std::vector<Sample> samples{Point(0, 0, 4), Point(1, 400, 0), Point(2, 1600, 0), Point(3, 1990, 4)};
	using aegisub::align_video::Plan;
	auto fade = Plan(file, line, {.start_ms = 0, .end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, samples, {.fade = true});
	EXPECT_FALSE(fade.timing);
	EXPECT_NE(std::string::npos, fade.text.find(R"(\fade(128,0,128,0,200,1400,1600))"));
	EXPECT_NE(std::string::npos, fade.text.find(R"(\blur3)"));
	auto blur = Plan(file, line, {.start_ms = 0, .end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, samples, {.blur = true});
	EXPECT_NE(std::string::npos, blur.text.find(R"(\fad(20,30))"));
	EXPECT_NE(std::string::npos, blur.text.find(R"(\blur4)"));
	auto time = Plan(file, line, {.start_ms = 0, .end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, samples, {.timing = true});
	EXPECT_EQ(line.Text.get(), time.text);
	ASSERT_TRUE(time.timing);
	EXPECT_EQ(0, time.timing->first);
	EXPECT_EQ(2000, time.timing->second);
}

TEST(auto_blur, clipped_fade_keeps_moving_outline_and_blur_in_initial_block) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Start = 200;
	line.End = 1800;
	line.Text = R"({\move(10,20,30,40)\bord3\shad2\blur3\fad(20,30)}x)";
	std::vector<Sample> samples{Point(0, 0, 4), Point(1, 400, 0), Point(2, 1600, 0), Point(3, 1990, 4)};
	for (bool outline : {false, true}) {
		auto output = aegisub::align_video::Plan(file, line, {.end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, samples, {.fade = true, .blur = true, .outline = outline});
		EXPECT_FALSE(output.timing);
		EXPECT_NE(std::string::npos, output.text.find(R"(\fade(128,0,128,0,200,1400,1600))"));
		EXPECT_NE(std::string::npos, output.text.find(R"(\blur4)"));
		EXPECT_EQ(outline, output.new_layer.has_value());
		if (outline) EXPECT_EQ(1, output.new_layer);
	}
}

TEST(auto_blur, moving_outline_uses_rounded_times_for_adjacent_layer) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\move(10,20,30,40)\bord3}x)";
	auto& other = *new AssDialogue;
	file.Events.push_back(other);
	other.Start = 600;
	using aegisub::align_video::OutlineLayers;
	auto layers = OutlineLayers(file, line, {.start_ms = 103, .end_ms = 604}, true);
	EXPECT_EQ(1, layers.fill);
	EXPECT_TRUE(layers.overlapping_rows.empty());
	line.Text = R"({\bord3}x)";
	EXPECT_FALSE(OutlineLayers(file, line, {.start_ms = 103, .end_ms = 604}, true).fill);
}

TEST(auto_blur, alignment_commits_both_rows_once_or_neither) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\pos(10,20)\bord3\t(0,200,\alpha&HFF&)}x)";
	int commits = 0;
	agi::signal::Connection listener = file.AddCommitListener([&](int, AssDialogue const *) { ++commits; });
	using aegisub::align_video::Plan;
	std::vector<Sample> samples{Point(0, 100, 1), Point(1, 200, 0)};
	aegisub::align_video::Options options{.timing = true, .fade = true, .blur = true, .outline = true};
	EXPECT_THROW(Plan(file, line, {.start_ms = 100, .end_ms = 600, .fade_in_ms = 100}, samples, options), std::invalid_argument);
	EXPECT_EQ(0, commits);
	EXPECT_EQ(1, std::distance(file.Events.begin(), file.Events.end()));
	EXPECT_EQ(0, int(line.Start));
	line.Text = R"({\pos(10,20)\bord3}x)";
	auto output = Plan(file, line, {.start_ms = 100, .end_ms = 600, .fade_in_ms = 100}, samples, options);
	output.Commit(file, line, nullptr, "alignment");
	EXPECT_EQ(1, commits);
	EXPECT_EQ(2, std::distance(file.Events.begin(), file.Events.end()));
	for (auto const& row : file.Events) {
		EXPECT_EQ(100, int(row.Start));
		EXPECT_EQ(600, int(row.End));
		EXPECT_NE(std::string::npos, row.Text.get().find(R"(\fad(100,0))"));
	}
}

TEST(auto_blur, layer_order_and_conflicts) {
	auto pair = Split(ass::ParseDialogueText(R"({\pos(1,2)\bord3\shad2\1a&H40&}a)"));
	auto lower = ass::Evaluate(pair.first, {.target = ass::Target::Libass}).runs.at(0);
	auto upper = ass::Evaluate(pair.second, {.target = ass::Target::Libass}).runs.at(0);
	EXPECT_EQ(255, lower.alpha[0].number);
	EXPECT_EQ(3, lower.x.number);
	EXPECT_EQ(2, lower.attributes.shadow_x.number);
	EXPECT_EQ(64, upper.alpha[0].number);
	EXPECT_EQ(0, upper.x.number);
	EXPECT_EQ(0, upper.attributes.shadow_y.number);
	EXPECT_THROW(Split(ass::ParseDialogueText(R"({\pos(1,2)}a{\alpha&H00&}b)")), std::invalid_argument);
	for (auto line : {R"({\t(0,200,\blur3\bord2)}a)", R"(a{\blur2}b)", R"({\r}a)"})
		EXPECT_THROW(ass::PreviewBlurCurve(ass::ParseDialogueText(line), 300, 1, {}, true), std::invalid_argument);
}
