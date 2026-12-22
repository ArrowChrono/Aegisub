#include "../../src/video_analysis/auto_blur.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include <gtest/gtest.h>
#include <cmath>
#include <limits>
using namespace aegisub::video_analysis;
namespace ass = aegisub::ass;

namespace {
Sample Point(int frame, int ms, double width, Failure failure = Failure::None) {
	return {.frame = frame, .ms = ms, .fit = {.width = width, .failure = failure}};
}
Patch Texture(double sigma, double dx = 0, double gain = 1, double quant = 0) {
	Patch patch{};
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			double value = 0;
			for (auto [u, v] : std::vector<std::pair<double, double>>{{.18, .12}, {.42, -.35}, {.75, .28}, {1.25, -.72}, {-.24, 1.88}})
				value += 21 * std::cos((x - dx) * u + y * v) * std::exp(-.5 * sigma * sigma * (u * u + v * v));
			value = 118 + gain * value;
			patch[y * 64 + x] = static_cast<float>(quant ? std::round(value / quant) * quant : value);
		}
	return patch;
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
