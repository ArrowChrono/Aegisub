#include "../../src/ass_font_state.h"

#include "../../src/ass_dialogue.h"
#include "../../src/ass_style.h"
#include "../../src/font_matching_common.h"

#include <gtest/gtest.h>

#include <optional>
#include <string_view>

namespace {

using aegisub::ass::AssFontRequest;
using aegisub::ass::AssFontStateEvaluator;
using aegisub::ass::AssFontStyleBaseline;

AssFontStyleBaseline baseline(
	std::string family = "Event",
	int weight = 400,
	bool italic = false,
	int charset = 128,
	double height = 42.0) {
	return {std::move(family), weight, italic, charset, height};
}

AssDialogueBlockOverride block(std::string text) {
	if (text.size() >= 2 && text.front() == '{' && text.back() == '}')
		text = text.substr(1, text.size() - 2);
	AssDialogueBlockOverride result(std::move(text));
	result.ParseTags();
	return result;
}

AssFontRequest evaluate(std::string text, AssFontStyleBaseline event_style = baseline()) {
	auto tags = block(std::move(text));
	AssFontStateEvaluator evaluator(std::move(event_style));
	evaluator.ApplyBlock(tags);
	return evaluator.Request();
}

} // namespace

TEST(ass_font_state, vsfilter_weight_normalization_uses_event_baseline) {
	using aegisub::ass::NormalizeVsfilterAssWeight;

	EXPECT_EQ(400, NormalizeVsfilterAssWeight(0, 700));
	EXPECT_EQ(700, NormalizeVsfilterAssWeight(1, 400));
	EXPECT_EQ(700, NormalizeVsfilterAssWeight(-1, 700));
	EXPECT_EQ(700, NormalizeVsfilterAssWeight(2, 700));
	EXPECT_EQ(700, NormalizeVsfilterAssWeight(99, 700));
	EXPECT_EQ(100, NormalizeVsfilterAssWeight(100, 700));
	EXPECT_EQ(600, NormalizeVsfilterAssWeight(600, 700));
}

TEST(ass_font_state, style_baseline_expands_boolean_bold_to_gdi_weight) {
	AssStyle style;
	style.font = "Example";
	style.bold = true;
	style.italic = true;
	style.encoding = 204;
	style.fontsize = 33.5;

	auto converted = aegisub::ass::MakeAssFontStyleBaseline(style);
	EXPECT_EQ("Example", converted.family);
	EXPECT_EQ(700, converted.weight);
	EXPECT_TRUE(converted.italic);
	EXPECT_EQ(204, converted.charset);
	EXPECT_DOUBLE_EQ(33.5, converted.height);
}

TEST(ass_font_state, rich_request_preserves_the_legacy_ass_bold_argument) {
	EXPECT_EQ(0, aegisub::ass::LegacyAssBoldFromEffectiveWeight(400));
	EXPECT_EQ(1, aegisub::ass::LegacyAssBoldFromEffectiveWeight(700));
	EXPECT_EQ(600, aegisub::ass::LegacyAssBoldFromEffectiveWeight(600));

	AssFontRequest request;
	request.effective_weight = 400;
	EXPECT_EQ(0, aegisub::ass::LegacyAssBoldArgument(request));

	request.effective_weight = 700;
	EXPECT_EQ(1, aegisub::ass::LegacyAssBoldArgument(request));

	request.effective_weight = 600;
	EXPECT_EQ(600, aegisub::ass::LegacyAssBoldArgument(request));

	request.has_explicit_bold = true;
	request.raw_bold_tag = "-1";
	request.effective_weight = 400;
	EXPECT_EQ(-1, aegisub::ass::LegacyAssBoldArgument(request));

	request.raw_bold_tag = "2";
	request.effective_weight = 700;
	EXPECT_EQ(2, aegisub::ass::LegacyAssBoldArgument(request));

	request.raw_bold_tag = "invalid";
	EXPECT_EQ(1, aegisub::ass::LegacyAssBoldArgument(request));

	request.raw_bold_tag.clear();
	EXPECT_EQ(1, aegisub::ass::LegacyAssBoldArgument(request));
}

TEST(ass_font_state, libass_weight_normalization_remains_distinct) {
	EXPECT_EQ(700, NormalizeLibassAssWeight(-1));
	EXPECT_EQ(400, NormalizeLibassAssWeight(0));
	EXPECT_EQ(700, NormalizeLibassAssWeight(1));
	EXPECT_EQ(2, NormalizeLibassAssWeight(2));
	EXPECT_EQ(99, NormalizeLibassAssWeight(99));
	EXPECT_EQ(600, NormalizeLibassAssWeight(600));

	auto request = NormalizeLibassFontRequest("@Example", -1, true);
	EXPECT_EQ("Example", request.facename);
	EXPECT_EQ(700, request.requested_weight);
	EXPECT_TRUE(request.requested_italic);
}

TEST(ass_font_state, evaluates_raw_bold_values_without_collapsing_numeric_weights) {
	auto request = evaluate("{\\b600}");
	EXPECT_EQ(600, request.effective_weight);
	EXPECT_TRUE(request.has_explicit_bold);
	EXPECT_EQ("600", request.raw_bold_tag);

	request = evaluate("{\\b2}", baseline("Event", 700));
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.has_explicit_bold);
	EXPECT_EQ("2", request.raw_bold_tag);

	request = evaluate("{\\bnope}", baseline("Event", 700));
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.has_explicit_bold);
	EXPECT_EQ("nope", request.raw_bold_tag);
}

TEST(ass_font_state, signed_sizes_use_the_current_height_and_keep_the_authored_argument) {
	auto request = evaluate(R"({\fs50\fs+2\fs-5})");
	EXPECT_DOUBLE_EQ(30, request.height);
	EXPECT_EQ("-5", request.raw_height_tag);
	EXPECT_TRUE(request.has_explicit_height);
	EXPECT_DOUBLE_EQ(60, evaluate(R"({\fs50\fs+2})").height);
	EXPECT_DOUBLE_EQ(42, evaluate(R"({\fs50\fs-10})").height);
}

TEST(ass_font_state, nested_font_arguments_are_not_reparsed) {
	auto const request = evaluate(R"({\b((1))\i(0(1))\fs(42(25))})");
	EXPECT_EQ(400, request.effective_weight);
	EXPECT_FALSE(request.italic);
	EXPECT_DOUBLE_EQ(42, request.height);
	EXPECT_EQ("((1))", request.raw_bold_tag);
	EXPECT_EQ("(42(25))", request.raw_height_tag);
}

TEST(ass_font_state, effective_switch_slots_preserve_the_original_request) {
	auto const request = evaluate(R"({\b(,1)\i0(,1)note})");
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_EQ(1, LegacyAssBoldArgument(request));
	EXPECT_TRUE(request.italic);
	EXPECT_EQ("(,1)", request.raw_bold_tag);
	EXPECT_EQ("0(,1)note", request.raw_italic_tag);
}

TEST(ass_font_state, empty_first_slot_does_not_hide_a_size_delta) {
	auto request = evaluate(R"({\fs50\fs( , +2)})");
	EXPECT_DOUBLE_EQ(60, request.height);
	EXPECT_TRUE(request.has_explicit_height);
	EXPECT_DOUBLE_EQ(60, evaluate(R"({\fs50\fs25(+2)note})").height);
}

TEST(ass_font_state, signed_size_after_named_reset_uses_the_referenced_height) {
	AssFontStateEvaluator evaluator(baseline());
	evaluator.ApplyBlock(block(R"({\rAlt\fs+2})"), [](std::string_view name) {
		EXPECT_EQ("Alt", name);
		return baseline("Alt", 400, false, 128, 30);
	});
	EXPECT_DOUBLE_EQ(36, evaluator.Request().height);
	evaluator.ApplyBlock(block(R"({\fs-10})"));
	EXPECT_DOUBLE_EQ(42, evaluator.Request().height);
}

TEST(ass_font_state, explicit_empty_tags_are_distinct_from_absent_tags) {
	auto request = evaluate("{\\b\\i\\fe\\fn\\fs}", baseline("Event", 700, true, 134, 36.0));
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.italic);
	EXPECT_EQ(134, request.charset);
	EXPECT_EQ("Event", request.family);
	EXPECT_DOUBLE_EQ(36.0, request.height);
	EXPECT_TRUE(request.has_explicit_bold);
	EXPECT_TRUE(request.has_explicit_italic);
	EXPECT_TRUE(request.has_explicit_charset);
	EXPECT_TRUE(request.has_explicit_family);
	EXPECT_TRUE(request.has_explicit_height);
	EXPECT_TRUE(request.raw_bold_tag.empty());
	EXPECT_TRUE(request.raw_italic_tag.empty());

	request = evaluate("{}");
	EXPECT_FALSE(request.has_explicit_bold);
	EXPECT_FALSE(request.has_explicit_italic);
	EXPECT_FALSE(request.has_explicit_charset);
	EXPECT_FALSE(request.has_explicit_family);
	EXPECT_FALSE(request.has_explicit_height);
}

TEST(ass_font_state, family_slot_and_zero_are_resolved_before_trimming) {
	for (auto const *text : {R"({\fnArial(@MS Gothic)})", R"({\fn @MS Gothic})", R"({\fn(,@MS Gothic)})"}) {
		SCOPED_TRACE(text);
		EXPECT_EQ("@MS Gothic", evaluate(text).family);
	}
	EXPECT_EQ("Arial", evaluate(R"({\fn@MS Gothic(Arial)})").family);
	EXPECT_EQ("Event", evaluate(R"({\fnArial(0)})").family);
	EXPECT_EQ("0", evaluate(R"({\fn 0})").family);
}

TEST(ass_font_state, family_round_trip_preserves_effective_slots_and_padding) {
	for (auto const *text : {R"({\fn(,@MS Gothic) })", "{\\fn(,@MS Gothic)\t}"}) {
		SCOPED_TRACE(text);
		EXPECT_EQ("@MS Gothic", evaluate(text).family);
		EXPECT_EQ(text, block(text).GetText());
	}
	for (auto const *text : {R"({\fn 0})", R"({\fn(,@MS Gothic)})", R"({\fnArial(0)})"}) {
		EXPECT_EQ(text, block(text).GetText());
	}
}

TEST(ass_font_state, zero_family_restores_event_font_without_losing_provenance) {
	for (auto text : {R"({\fnOther\fn0})", "{\\fnOther\\fn0 \t}"}) {
		auto request = evaluate(text);
		EXPECT_EQ("Event", request.family);
		EXPECT_TRUE(request.has_explicit_family);
	}
	EXPECT_EQ("0 Mono", evaluate(R"({\fn0 Mono})").family);
}

TEST(ass_font_state, italic_accepts_only_zero_and_one) {
	EXPECT_FALSE(evaluate("{\\i0}", baseline("Event", 400, true)).italic);
	EXPECT_TRUE(evaluate("{\\i1}").italic);
	EXPECT_TRUE(evaluate("{\\i2}", baseline("Event", 400, true)).italic);
	EXPECT_FALSE(evaluate("{\\i-1}").italic);
	EXPECT_TRUE(evaluate("{\\ix}", baseline("Event", 400, true)).italic);
}

TEST(ass_font_state, charset_uses_the_effective_slot_without_losing_source) {
	auto const first = evaluate(R"({\fe1(128)})", baseline("Event", 400, false, 134));
	EXPECT_TRUE(first.has_explicit_charset);
	EXPECT_EQ(128, first.charset);
	EXPECT_EQ("1(128)", first.raw_charset_tag);
	auto const next = evaluate(R"({\fe(,255)note})");
	EXPECT_EQ(255, next.charset);
	EXPECT_EQ("(,255)note", next.raw_charset_tag);
	EXPECT_EQ(1, evaluate(R"({\fe128(-1)})").charset);
}

TEST(ass_font_state, charset_argument_survives_serialization) {
	for (auto const *raw : {"128", "1(128)", "(,128)note", "(128)note", "(128,255)", "(128)", " 128 "}) {
		SCOPED_TRACE(raw);
		auto const command = std::string("\\fe") + raw;
		auto const request = evaluate(command, baseline("Event", 400, false, 1));
		EXPECT_EQ(128, request.charset);
		EXPECT_EQ(raw, request.raw_charset_tag);
		EXPECT_EQ("{" + command + "}", block(command).GetText());
	}
}

TEST(ass_font_state, charset_empty_invalid_and_negative_follow_vsfilter_rules) {
	EXPECT_EQ(134, evaluate("{\\fe}", baseline("Event", 400, false, 134)).charset);
	EXPECT_EQ(134, evaluate("{\\fenope}", baseline("Event", 400, false, 134)).charset);
	EXPECT_EQ(1, evaluate("{\\fe-1}", baseline("Event", 400, false, 134)).charset);
	EXPECT_EQ(0, evaluate("{\\fe0}", baseline("Event", 400, false, 134)).charset);
	EXPECT_EQ(204, evaluate("{\\fe204}", baseline("Event", 400, false, 134)).charset);
}

TEST(ass_font_state, reset_style_changes_current_style_but_invalid_tags_use_event_baseline) {
	auto tags = block("{\\rReset\\b\\i2\\fn\\fe}");
	AssFontStateEvaluator evaluator(baseline("Event", 700, true, 128, 42.0));
	evaluator.ApplyBlock(tags, [](std::string_view name) -> std::optional<AssFontStyleBaseline> {
		if (name == "Reset")
			return baseline("Reset Family", 400, false, 204, 24.0);
		return std::nullopt;
	});

	auto const& request = evaluator.Request();
	EXPECT_TRUE(request.valid);
	EXPECT_EQ("Event", request.family);
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.italic);
	EXPECT_EQ(128, request.charset);
	EXPECT_DOUBLE_EQ(24.0, request.height);
}

TEST(ass_font_state, reset_clears_override_provenance) {
	auto tags = block("{\\b1\\i1\\fnOther\\fe204\\fs24\\rReset}");
	AssFontStateEvaluator evaluator(baseline());
	evaluator.ApplyBlock(tags, [](std::string_view) -> std::optional<AssFontStyleBaseline> {
		return baseline("Reset Family", 700, true, 204, 24.0);
	});

	auto const& request = evaluator.Request();
	EXPECT_EQ("Reset Family", request.family);
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.italic);
	EXPECT_FALSE(request.has_explicit_family);
	EXPECT_FALSE(request.has_explicit_bold);
	EXPECT_FALSE(request.has_explicit_italic);
	EXPECT_FALSE(request.has_explicit_charset);
	EXPECT_FALSE(request.has_explicit_height);
}

TEST(ass_font_state, unknown_reset_invalidates_until_an_event_reset) {
	auto tags = block("{\\rMissing\\fnIgnored\\b1}");
	AssFontStateEvaluator evaluator(baseline());
	evaluator.ApplyBlock(tags, [](std::string_view) -> std::optional<AssFontStyleBaseline> {
		return std::nullopt;
	});
	EXPECT_FALSE(evaluator.IsValid());

	auto recovery = block("{\\r\\b1}");
	evaluator.ApplyBlock(recovery);
	EXPECT_TRUE(evaluator.IsValid());
	EXPECT_EQ("Event", evaluator.Request().family);
	EXPECT_EQ(700, evaluator.Request().effective_weight);
}

TEST(ass_font_state, transform_font_tags_use_the_event_baseline) {
	auto tags = block("{\\rReset\\t(0,100,\\b\\i2\\fn\\fe-1)}");
	AssFontStateEvaluator evaluator(baseline("Event", 700, true, 128, 42.0));
	evaluator.ApplyBlock(tags, [](std::string_view) -> std::optional<AssFontStyleBaseline> {
		return baseline("Reset Family", 400, false, 204, 24.0);
	});

	auto const& request = evaluator.Request();
	EXPECT_EQ("Event", request.family);
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_TRUE(request.italic);
	EXPECT_EQ(1, request.charset);
}

TEST(ass_font_state, blocks_can_be_applied_in_dialogue_order) {
	AssFontStateEvaluator evaluator(baseline());
	auto first = block("{\\fnFirst\\b600}");
	auto second = block("{\\i1}");
	evaluator.ApplyBlock(first);
	evaluator.ApplyBlock(second);

	EXPECT_EQ("First", evaluator.Request().family);
	EXPECT_EQ(600, evaluator.Request().effective_weight);
	EXPECT_TRUE(evaluator.Request().italic);
}
