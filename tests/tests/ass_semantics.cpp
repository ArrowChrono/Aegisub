#include <gtest/gtest.h>
#include <algorithm>
#include <set>
#include <tuple>
#include "../../src/ass/semantics.h"
#include "../../src/ass/structured_edit.h"
#include "../../src/ass/output_optimization.h"
#include "ass_language_cases.h"

using namespace aegisub::ass;

TEST(ass_semantics, blur_windows_inherit_and_hold) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		for (auto start : {300, 1200}) {
			auto tree = ParseDialogueText(R"({\pos(960,540)\blur4\t(0,300,\blur1)\t()" + std::to_string(start) + "," + std::to_string(start + 300) + R"(,\blur4)}字)");
			auto ops = Bind(*tree, target);
			ASSERT_EQ(6u, ops.size());
			EXPECT_EQ(2, ops[3].transform);
			EXPECT_EQ(4, ops[5].transform);
			for (auto [ms, expected] : std::vector<std::pair<int, double>>{{0, 4}, {150, 2.5}, {300, 1}, {start, 1}, {start + 150, 2.5}, {start + 300, 4}, {1800, 4}, {start == 300 ? 300 : 900, 1}}) {
				auto result = Evaluate(tree, {.target = target, .relative_ms = ms, .duration_ms = 2000});
				EXPECT_EQ(expected, result.runs.at(0).blur.number) << ms;
			}
		}
	}
}
TEST(ass_semantics, drawing_level_follows_numeric_prefix_and_first_nonempty_slot) {
	auto tree = ParseDialogueText(R"({\p0(1)}a{\p1(2)}b{\p(,2,1)}c{\ p2}d{\p-1}e{\p2(0)}f{\p1()}g{\p+1}h{\p1.5}i{\p2junk}j)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_EQ(10U, line.runs.size());
		size_t index = 0;
		for (int level : {1, 2, 2, 2, 0, 0, 1, 1, 1, 2}) {
			auto const& drawing = line.runs[index].cursor.drawing;
			EXPECT_EQ(level, drawing.number) << index;
			EXPECT_EQ(index, drawing.source);
			++index;
		}
	}
}

TEST(ass_semantics, drawing_baseline_preserves_source_and_reads_the_effective_slot) {
	auto tree = ParseDialogueText(R"({\p1\pbo3(12)}a{\pbo(,12)}b{\pbo(12)note}c)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, {.target = target});
		std::vector<std::optional<double>> offsets;
		offsets.reserve(line.runs.size());
		for (auto const& run : line.runs) {
			offsets.push_back(run.cursor.baseline.number);
		}
		EXPECT_EQ((std::vector<std::optional<double>>{12, 12, 12}), offsets);
		EXPECT_EQ("12", tree->Slice(line.operations.at(1).argument));
		EXPECT_EQ(Binding::Compatible, line.operations.at(1).binding);
	}
}

TEST(ass_semantics, charset_binding_uses_the_first_nonempty_slot) {
	auto tree = ParseDialogueText(R"({\fe1(128)}A{\fe(,255)note}B)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, {.target = target});
		std::vector<std::optional<double>> encodings;
		encodings.reserve(line.runs.size());
		for (auto const& run : line.runs) {
			encodings.push_back(run.attributes.encoding.number);
		}
		EXPECT_EQ((std::vector<std::optional<double>>{128, 255}), encodings);
		EXPECT_EQ("128", tree->Slice(line.operations.at(0).argument));
		EXPECT_EQ(Binding::Compatible, line.operations.at(0).binding);
	}
}

TEST(ass_semantics, values_only_keeps_effective_values_and_diagnostics_without_partial_traces) {
	auto tree = ParseDialogueText(R"({\fnMono\bord4}A{\rAlt\fs+2\fn}B{\an5\an7}C)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.size = 20, .family = "Arial"}, .styles = {{"Alt", {.size = 30, .family = "Tahoma"}}}};
		auto full = Evaluate(tree, context);
		auto lean = Evaluate(tree, context, EvaluateMode::ValuesOnly);
		ASSERT_FALSE(full.writes.empty());
		EXPECT_TRUE(lean.writes.empty());
		ASSERT_FALSE(full.issues.empty());
		EXPECT_EQ(full.issues, lean.issues);
		auto diagnostics = Evaluate(tree, context, EvaluateMode::DiagnosticsOnly);
		EXPECT_EQ(full.issues, diagnostics.issues);
		EXPECT_TRUE(diagnostics.runs.empty());
		EXPECT_TRUE(diagnostics.writes.empty());
		ASSERT_EQ(full.operations.size(), diagnostics.operations.size());
		for (size_t i = 0; i < full.operations.size(); ++i)
			EXPECT_EQ(full.operations[i].consumed, diagnostics.operations[i].consumed);
		ASSERT_EQ(3u, lean.runs.size());
		EXPECT_EQ("Mono", lean.runs.front().font.family);
		EXPECT_EQ(target == Target::Libass ? "Tahoma" : "Arial", lean.runs.back().font.family);
		EXPECT_EQ(full.runs.back().font_size.number, lean.runs.back().font_size.number);
		EXPECT_EQ(full.runs.back().font.source, lean.runs.back().font.source);
		EXPECT_FALSE(lean.runs.back().font.history);
		EXPECT_THROW((void)lean.Explain(lean.runs.back().text.start, field::Font), std::logic_error);
		EXPECT_THROW((void)lean.Affected(0), std::logic_error);
	}
}

TEST(ass_semantics, transparency_matches_channel_samples_across_fade_scope_and_rounding) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		for (auto source : {R"({\alpha&HFF&}A{}B)", R"({\alpha&HFF&}A{\4a&HFE&}B)",
			R"({\alpha&HFE&\fade(128,128,128,0,1,2,3)}A{}B)", R"({\alpha&HFF&}A{\fad(1000,0)}B)",
			R"({\alpha&HFF&}A{\fad(1000,0)})", R"({\fad(1000,0)}A{}B)"}) {
			auto tree = ParseDialogueText(source);
			auto full = Evaluate(tree, context);
			bool transparent = true;
			for (auto const& run : full.runs) {
				for (auto key : {field::Alpha1, field::Alpha2, field::Alpha3, field::Alpha4}) {
					auto const value = full.Sample(run.text.start, key).value().value;
					transparent &= value.state == ValueState::Known && value.number == 255;
				}
			}
			EXPECT_EQ(transparent, Evaluate(tree, context, EvaluateMode::ValuesOnly).FullyTransparent()) << source;
		}
	}
}

TEST(ass_semantics, explain_excludes_override_gaps_and_preserves_detached_font_values) {
	auto tree = ParseDialogueText(R"({\fnFirst}AB{\fnSecond}CD)");
	auto trace = [&] {
		auto line = Evaluate(tree, {.target = Target::Libass});
		EXPECT_FALSE(line.Explain(0, field::Font));
		EXPECT_FALSE(line.Explain(line.runs.front().text.End(), field::Font));
		EXPECT_FALSE(line.Explain(tree->Source().size(), field::Font));
		return line.Explain(tree->Source().size() - 1, field::Font).value();
	}();
	EXPECT_EQ("Second", trace.value.family);
}

TEST(ass_semantics, review_long_family_storage_is_shared_across_runs) {
	for (size_t count : {512u, 1024u, 2048u}) {
		std::string source = "{\\fn" + std::string(count * 4, 'x') + "}";
		for (size_t i = 0; i < count; ++i) source += "A{}";
		auto tree = ParseDialogueText(source);
		for (auto target : {Target::Libass, Target::VSFilter}) {
			auto line = Evaluate(tree, {.target = target});
			ASSERT_EQ(count, line.runs.size());
			std::string const& first = line.runs.front().font.family;
			ASSERT_EQ(count * 4, first.size());
			for (auto const& run : line.runs) {
				std::string const& family = run.font.family;
				ASSERT_EQ(first.data(), family.data());
			}
		}
	}
}

TEST(ass_semantics, review_empty_transforms_restore_without_reading_previous_values) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto channels = ParseDialogueText(R"({\1c&H0000FF&\alpha&HFF&\t(0,1000,\1c\alpha)}ABC)");
		auto reset = Evaluate(channels, {.target = target, .event = {.alpha = {0, 32, 64, 128}, .attributes = {.colors = {0xFFFFFF}}}});
		EXPECT_EQ(0xFFFFFF, reset.runs.front().attributes.colors[0].number);
		EXPECT_EQ(0, reset.runs.front().alpha[0].number);
		EXPECT_EQ(128, reset.runs.front().alpha[3].number);
		EXPECT_FALSE(reset.Affected(2).time_dependent);
		for (int ms : {0, 500, 1000}) {
			Context context{.target = target, .event = {.border = 2, .size = 40},
				.styles = {{"Alt", {.border = 5, .size = 60}}}, .relative_ms = ms, .duration_ms = 1000};
			auto line = Evaluate(ParseDialogueText(R"({\rAlt\bord1\blur1\fs90\t(0,1000,\bord\blur\fs)}A)"), context);
			auto const& run = line.runs.at(0);
			EXPECT_EQ(target == Target::Libass ? 5 : 2, run.x.number);
			EXPECT_EQ(0, run.blur.number);
			EXPECT_EQ(target == Target::Libass ? 60 : 40, run.font_size.number);
			for (size_t node : {1u, 2u, 3u}) EXPECT_TRUE(line.Affected(node).Spans().empty());
		}
	}
}

TEST(ass_semantics, padded_commands_retain_byte_ranges_and_occupy_the_first_position) {
	for (auto const *pad : {" ", "\t"}) {
		auto tree = ParseDialogueText(std::string("中{\\") + pad + R"(pos(100,80)\pos(301,81)\ bord8\ i1\ fs60\ blur3}A)");
		ASSERT_EQ(6U, tree->Tags().size());
		auto const& first = tree->Tags().front();
		EXPECT_EQ("pos", tree->Slice(first.name));
		EXPECT_EQ("(100,80)", tree->Slice(first.argument));
		EXPECT_EQ(6U, first.name.start);
		EXPECT_FALSE(tree->Tags().back().editable);
		auto duplicate = ParseDialogueText(R"({\ pos(100,80)\pos(301,81)}A)");
		EXPECT_FALSE(PreviewPosition(duplicate, {.target = Target::Libass}, duplicate->Source().rfind("pos")));
		for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
			auto line = Evaluate(tree, {.target = target});
			ASSERT_TRUE(line.position);
			EXPECT_EQ(100, line.position->x);
			EXPECT_EQ(80, line.position->y);
			EXPECT_EQ(0U, line.position->source);
			EXPECT_EQ(Binding::Compatible, line.operations.front().binding);
			auto const& run = line.runs.back();
			EXPECT_EQ(8, run.x.number);
			EXPECT_EQ(1, run.attributes.italic.number);
			EXPECT_EQ(60, run.font_size.number);
			EXPECT_EQ(3, run.blur.number);
		}
	}
}

TEST(ass_semantics, reset_dispatch_skips_command_padding_but_keeps_leading_style_space) {
	auto tree = ParseDialogueText("{\\ rAlt }A{\\r Alt}B{\\\trAlt}C{\\rAlt\t}D");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2}, .styles = {{"Alt", {.border = 5}}}, .styles_complete = true};
		auto line = Evaluate(tree, context);
		ASSERT_EQ(4U, line.runs.size());
		for (auto index : {0U, 1U, 2U, 3U}) {
			EXPECT_EQ(index == 1 ? 2 : 5, line.runs[index].x.number);
			EXPECT_EQ(index, line.runs[index].x.source);
		}
	}
}

TEST(ass_semantics, family_slot_and_zero_are_resolved_before_trimming) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.family = "@MS Gothic"}};
		for (auto const *text : {R"({\fnArial(@MS Gothic)}A)", R"({\fn @MS Gothic}A)", R"({\fn(0)}A)",
				R"({\fnArial(@MS Gothic}A)", R"({\fnArial(@MS Gothic)tail}A)"}) {
			SCOPED_TRACE(text);
			auto const result = Evaluate(ParseDialogueText(text), context);
			EXPECT_EQ("@MS Gothic", result.runs.at(0).font.family);
			EXPECT_EQ(text, result.tree->Source());
			if (std::string_view(text).find('(') != std::string_view::npos) {
				EXPECT_EQ(Binding::Compatible, result.operations.at(0).binding);
			}
		}
		EXPECT_EQ("Arial", Evaluate(ParseDialogueText(R"({\fn@MS Gothic(Arial)}A)"), context).runs.at(0).font.family);
		EXPECT_EQ("0", Evaluate(ParseDialogueText(R"({\fn 0}A)"), context).runs.at(0).font.family);
	}
}

TEST(ass_semantics, transform_family_is_static_even_before_its_window) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.family = "@MS Gothic"}, .relative_ms = 0, .duration_ms = 2000};
		for (auto const *text : {R"({\fnArial\t(1000,1500,\fn0)}A)", R"({\fnArial\t(1000,1500,\fn@MS Gothic)}A)"}) {
			SCOPED_TRACE(text);
			auto const result = Evaluate(ParseDialogueText(text), context);
			EXPECT_EQ("@MS Gothic", result.runs.at(0).font.family);
			EXPECT_FALSE(result.Affected(1).time_dependent);
			EXPECT_FALSE(result.Affected(2).time_dependent);
			EXPECT_EQ(Coverage::Static, result.Affected(2).ranges.at(0).coverage);
			EXPECT_EQ(Binding::Compatible, result.operations.at(2).binding);
		}
		auto const mixed = Evaluate(ParseDialogueText(R"({\t(1000,1500,\fnArial\blur3)}A)"), context);
		EXPECT_TRUE(mixed.Affected(0).time_dependent);
		EXPECT_FALSE(mixed.Affected(1).time_dependent);
		auto const later = Evaluate(ParseDialogueText(R"({\t(1000,1500,\fn0)\fnArial}A)"), context);
		EXPECT_EQ("Arial", later.runs.at(0).font.family);
	}
}

TEST(ass_semantics, vertical_text_depends_on_the_target_and_visible_runs) {
	auto tree = ParseDialogueText(R"(<font face="@Arial">A</font>)");
	Context context{.target = Target::Libass, .event = {.family = "Arial"}};
	EXPECT_EQ(false, HasVerticalText(tree, context));
	context.target = Target::VSFilter;
	EXPECT_EQ(true, HasVerticalText(tree, context));
	context.event.family.clear();
	EXPECT_EQ(std::nullopt, HasVerticalText(ParseDialogueText("A"), context));
	EXPECT_EQ(false, HasVerticalText(ParseDialogueText(R"({\p1}m 0 0 l 10 10)"), context));
	EXPECT_EQ(true, HasVerticalText(ParseDialogueText(R"(A{\fn@Arial}B)"), context));
}

TEST(ass_semantics, review_zero_font_is_a_reset) {
	EXPECT_THROW(ParseAbsolute("fn", "0"), std::invalid_argument);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(ParseDialogueText(R"({\rAlt\fnArial\fn0}ABC)"),
			{.target = target, .event = {.family = "Courier New"}, .styles = {{"Alt", {.family = "Mono"}}}});
		EXPECT_EQ(target == Target::Libass ? "Mono" : "Courier New", line.runs.at(0).font.family);
	}
}

TEST(ass_semantics, review_reset_coverage_and_special_arguments) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .event = {.border = 2, .attributes = {.weight = 0}, .family = "Courier New"}};
		auto reset = Evaluate(ParseDialogueText(R"({\bord1\t(0,1000,\bord)}ABC)"), context);
		for (size_t node : {1u, 2u}) {
			auto impact = reset.Affected(node);
			EXPECT_FALSE(impact.time_dependent);
			EXPECT_EQ(Coverage::Static, impact.ranges.at(0).coverage);
		}
		auto mixed = Evaluate(ParseDialogueText(R"({\t(0,1000,\bord\blur3)}ABC)"), context);
		EXPECT_TRUE(mixed.Affected(0).time_dependent);
		EXPECT_FALSE(mixed.Affected(1).time_dependent);
		for (auto text : {"{\\fnArial\\fn0 }ABC", "{\\fnArial\\fn0\t}ABC"})
			EXPECT_EQ("Courier New", Evaluate(ParseDialogueText(text), context).runs.at(0).font.family);
		for (auto text : {R"({\b901}A)", R"({\b901.5}A)", R"({\b999.99999999999999999}A)"}) {
			auto line = Evaluate(ParseDialogueText(text), context);
			EXPECT_EQ(ValueState::Unsupported, line.runs.at(0).attributes.weight.state);
			EXPECT_FALSE(line.runs.at(0).attributes.weight.number);
		}
	}
}

TEST(ass_semantics, review_integer_fields_do_not_round_across_boundaries) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto tree = ParseDialogueText(R"({\b0.99999999999999999\an1.99999999999999999\move(80,80,400,80,999.99999999999999999,1000)\fs40\t(999.99999999999999999,1001.00000000000000001,\fs80)}A)");
		auto line = Evaluate(tree, {.target = target, .relative_ms = 1000, .duration_ms = 2000});
		EXPECT_EQ(0, line.runs.at(0).attributes.weight.number);
		EXPECT_EQ(1, line.alignment.number);
		EXPECT_EQ(400, line.position.value().x);
		auto wrap = Evaluate(ParseDialogueText(R"({\q1.99999999999999999}A)"), {.target = target});
		EXPECT_EQ(ValueState::Invalid, wrap.runs.at(0).cursor.wrap.state);
		// Both renderers round transform times before truncation, unlike move.
		EXPECT_EQ(40, line.runs.at(0).font_size.number);
	}
}

TEST(ass_semantics, edge_blur_uses_target_specific_input_and_rounding_stages) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		auto edge = [target](std::string text) {
			auto line = Evaluate(ParseDialogueText(std::move(text)), {.target = target, .relative_ms = 500, .duration_ms = 2000});
			return line.runs.at(0).attributes.edge.number;
		};
		EXPECT_EQ(target == Target::Libass ? 2 : target == Target::VSFilter ? 1.8 : 1, edge(R"({\be1.8}A)"));
		EXPECT_EQ(target == Target::VSFilter ? 1.5 : 2, edge(R"({\be0\t(0,1000,\be3)}A)"));
		EXPECT_EQ(target == Target::VSFilter ? 1.45 : 1, edge(R"({\be0\t(0,1000,\be2.9)}A)"));
		EXPECT_EQ(target == Target::Libass ? 127 : 128, edge(R"({\be128}A)"));
		EXPECT_EQ(target == Target::VSFilterMod ? 1 : 2, edge(R"({\be1.99999999999999999}A)"));
	}
}

TEST(ass_semantics, time_fade_composes_channels_without_mutating_style_values) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.alpha = {0, 64, 128, 255}}, .relative_ms = 500, .duration_ms = 2000};
		auto tree = ParseDialogueText(R"({\fad(1000,500)\1c&H123456&}A{\alpha&H00&\t(0,1000,\alpha&HFF&)}B{\r}C)");
		auto line = Evaluate(tree, context);
		auto byte = line.runs.front().text.start;
		EXPECT_EQ(127, line.Sample(byte, field::Fade)->value.number);
		EXPECT_EQ(127, line.Sample(byte, field::Alpha1)->value.number);
		EXPECT_EQ(159, line.Sample(byte, field::Alpha2)->value.number);
		EXPECT_EQ(191, line.Sample(byte, field::Alpha3)->value.number);
		EXPECT_EQ(255, line.Sample(byte, field::Alpha4)->value.number);
		EXPECT_EQ(0x123456, line.Sample(byte, field::Color1)->value.number);
		EXPECT_EQ(128, line.Explain(byte, field::Alpha3)->value.number);
		auto second = line.Sample(line.runs.at(1).text.start, field::Alpha2).value();
		EXPECT_EQ(191, second.value.number);
		EXPECT_EQ((std::vector<size_t>{4, 3, 2, 0}), second.inputs);
		EXPECT_EQ(159, line.Sample(line.runs.back().text.start, field::Alpha2)->value.number);
		auto late = Evaluate(ParseDialogueText(R"(A{\fad(1000,0)}B)"), context);
		EXPECT_EQ(target == Target::Libass ? 0 : 127, late.Sample(0, field::Alpha1)->value.number);
		EXPECT_EQ(target == Target::Libass ? ValueState::Unsupported : ValueState::Known, late.Sample(late.runs.back().text.start, field::Alpha1)->value.state);
		for (auto [ms, alpha] : {std::pair{2000, 255}, {1750, 127}, {1500, 0}, {999, 0}, {0, 255}}) {
			context.relative_ms = ms;
			EXPECT_EQ(alpha, Evaluate(tree, context).Sample(byte, field::Fade)->value.number);
		}
		context.relative_ms.reset();
		EXPECT_EQ(ValueState::MissingContext, Evaluate(tree, context).Sample(byte, field::Alpha1)->value.state);
	}
}

TEST(ass_semantics, fractional_karaoke_truncates_each_duration_before_accumulating) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		int start = target == Target::VSFilterMod ? 500 : 505;
		for (auto text : {R"({\kt50.59\k20}ABC)", R"({\k50.59\k20}ABC)", R"({\k25.09\k25.09\k20}ABC)"}) {
			auto tree = ParseDialogueText(text);
			int boundary = tree->Tags().size() == 3 ? 500 : start;
			for (int ms : {boundary - 1, boundary}) {
				auto line = Evaluate(tree, {.target = target, .relative_ms = ms});
				auto sample = line.Sample(line.runs.front().text.start, field::Karaoke);
				ASSERT_TRUE(sample);
				EXPECT_EQ(boundary / 10., sample->start_cs);
				EXPECT_EQ(ms == boundary ? 1 : 0, sample->value.number);
			}
		}
	}
}

TEST(ass_semantics, time_samples_distinguish_equal_endpoints_and_karaoke_modes) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto tree = ParseDialogueText(R"({\fade(0,200,0,0,500,500,1000)\kt50\k50}A{\kt50\K50}B{\kt50\kf50}C{\kt50\ko50}D)");
		for (int ms : {1000, 750, 500, 499, 0}) {
			auto line = Evaluate(tree, {.target = target, .relative_ms = ms});
			auto phase = [&](size_t i) { return line.Sample(line.runs.at(i).text.start, field::Karaoke).value(); };
			EXPECT_EQ(ms >= 500 ? 1 : 0, phase(0).value.number);
			EXPECT_EQ(ms == 1000 ? 1. : ms == 750 ? .5 : 0., phase(1).value.number);
			EXPECT_EQ(phase(1).value.number, phase(2).value.number);
			EXPECT_EQ(phase(0).value.number, phase(3).value.number);
			EXPECT_EQ("ko", phase(3).value.reason);
			EXPECT_EQ((std::vector<size_t>{6, 5}), phase(2).inputs);
			EXPECT_EQ(ms == 499 ? 199 : ms == 500 ? 200 : ms == 750 ? 100 : 0, line.Sample(line.runs.front().text.start, field::Fade)->value.number);
		}
	}
}

TEST(ass_semantics, time_sampling_preserves_unknowns_and_unrelated_values) {
	auto tree = ParseDialogueText(R"({\fade(0,0,0,0,1,2,bad)\alpha&H80&\bord5}A)");
	auto byte = tree->Source().size() - 1;
	auto line = Evaluate(tree, {.target = Target::Libass, .relative_ms = 0});
	EXPECT_EQ(ValueState::Invalid, line.Sample(byte, field::Alpha1)->value.state);
	EXPECT_EQ(5, line.Sample(byte, field::BorderX)->value.number);
	EXPECT_FALSE(line.Sample(0, field::Fade));
	auto short_form = ParseDialogueText(R"({\fad(20,40)\kt50}B)");
	byte = short_form->Source().size() - 1;
	auto missing = Evaluate(short_form, {.target = Target::Libass, .relative_ms = 5});
	EXPECT_EQ("missing_time", missing.Sample(byte, field::Fade)->value.reason);
	EXPECT_EQ(Coverage::Unresolved, missing.Affected(0).ranges.at(0).coverage);
	for (auto source : {R"({\fad(+-20,40)}B)", R"({\fade(1,2,3,0,10,20,2147483648)}B)"}) {
		auto invalid = Evaluate(ParseDialogueText(source), {.target = Target::VSFilter, .relative_ms = 5, .duration_ms = 100});
		EXPECT_EQ(ValueState::Invalid, invalid.Sample(invalid.runs.front().text.start, field::Fade)->value.state);
	}
	EXPECT_EQ("no_syllable", missing.Sample(byte, field::Karaoke)->value.reason);
	auto mod = Evaluate(short_form, {.target = Target::VSFilterMod, .relative_ms = 5, .duration_ms = 100});
	EXPECT_EQ(191, mod.Sample(byte, field::Fade)->value.number);
	EXPECT_EQ(50, mod.Explain(byte, field::Karaoke)->value.number);
}

TEST(ass_semantics, translating_animation_preserves_horizontal_spacing) {
	SourceAnimation source(ParseDialogueText("{\\fad(100,100) \t\\move(0,0,100,0)\t }X"), 1000);
	EXPECT_EQ("{\\fade(255,0,255,-50,50,850,950) \t\\move(0,0,100,0,-50,950)\t }X", source.Rebase(50, true));
}

TEST(ass_semantics, translating_knots_checks_ranges_after_resolving_duration) {
	SourceAnimation source(ParseDialogueText(R"({\fade(255,0,255,-1,400,400,-1)}X)"), 2000);
	EXPECT_EQ(R"({\fade(255,0,255,-200,200,1400,1800)}X)", source.Rebase(200, true));
	SourceAnimation extreme(ParseDialogueText(R"({\fade(255,0,255,-2147483648,0,400,500)}X)"), 2000);
	EXPECT_THROW(static_cast<void>(extreme.Rebase(1, true)), std::invalid_argument);
}

TEST(ass_semantics, fade_grant_protects_source_version_and_channel_animation) {
	auto tree = ParseDialogueText(R"({\fad(10,20)\alpha&H20&\t(0,30,\alpha&H80&\1a&H40&)}X)");
	LineVersion version{.document = 1, .revision = 2, .line = 3, .context = 4};
	FadeGrant grant{.source = tree, .version = version, .duration = 1000};
	auto result = PreviewRemoveFade(grant, version, tree);
	EXPECT_EQ(R"({\alpha&H20&\t(0,30,\alpha&H80&\1a&H40&)}X)", result->Source());
	EXPECT_THROW(PreviewRemoveFade(grant, {}, tree), std::invalid_argument);
	EXPECT_THROW(PreviewRemoveFade(grant, version, ParseDialogueText(tree->Source())), std::invalid_argument);
	FadeEnvelope ambiguous{.values = {255, 0, 255, -1, 20, 30, -1}, .status = FadeStatus::Resolved};
	EXPECT_THROW(PreviewFade(grant, version, tree, ambiguous), std::invalid_argument);
	EXPECT_EQ(127, SampleFade({.values = {255, 0, 255, 0, 400, 1600, 2000}, .status = FadeStatus::Resolved}, 200).number);
}

TEST(ass_semantics, fade_quantization_and_clipped_origins) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto check = [target](char const *source, int start, int time, int expected) {
			auto tree = ParseDialogueText(source);
			auto line = Evaluate(tree, {.target = target, .relative_ms = time - start, .duration_ms = 2000 - 2 * start});
			EXPECT_EQ(expected, line.Sample(tree->Source().size() - 1, field::Fade).value().value.number) << source << time;
		};
		for (auto source : {R"({\fad(400,400)}A)", R"({\fade(255,0,255,0,400,1600,2000)}A)"}) {
			check(source, 0, 199, 128);
			check(source, 0, 200, 127);
			check(source, 0, 201, 126);
			check(source, 0, 1800, 127);
		}
		check(R"({\fade(255,0,255,-200,200,1400,1800)}A)", 200, 200, 127);
		check(R"({\fade(128,0,128,0,200,1400,1600)}A)", 200, 200, 128);
		check(R"({\fade(255,0,255,-1,1,10,20)}A)", 0, 0, 127);
		check(R"({\fade(255,0,255,0,0,10,10)}A)", 0, 10, 255);
		check(R"({\fad(1600,1600)}A)", 0, 800, 127);
	}
}

TEST(ass_semantics, paired_fade_sentinels_resolve_against_the_event_duration) {
	auto tree = ParseDialogueText(R"({\fade(255,0,255,-1,200,400,-1)}A)");
	auto const byte = tree->Source().size() - 1;
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 100};
		EXPECT_EQ("missing_time", Evaluate(tree, context).Sample(byte, field::Fade).value().value.reason);
		context.duration_ms = 2000;
		for (auto [ms, value] : {std::pair{100, 127}, {800, 0}, {1800, 127}}) {
			context.relative_ms = ms;
			EXPECT_EQ(value, Evaluate(tree, context).Sample(byte, field::Fade).value().value.number);
		}
	}
}

TEST(ass_semantics, time_unclosed_fade_cannot_prove_absence) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.alpha = {0, 0, 0, 0}}, .relative_ms = 500, .duration_ms = 2000};
		auto line = Evaluate(ParseDialogueText(R"({\fad(1000,0}A)"), context);
		for (auto key : {field::Fade, field::Alpha1}) {
			auto sample = line.Sample(line.runs.front().text.start, key).value();
			EXPECT_EQ(ValueState::Invalid, sample.value.state);
			EXPECT_FALSE(sample.value.number);
			EXPECT_EQ((std::vector<size_t>{0}), sample.inputs);
		}
		EXPECT_EQ(0, line.Explain(line.runs.front().text.start, field::Alpha1)->value.number);
		auto prior = Evaluate(ParseDialogueText(R"({\fad(1000,0)}A{\fad(100,0}B)"), context);
		EXPECT_EQ(0U, prior.fade);
		EXPECT_EQ(127, prior.Sample(prior.runs.back().text.start, field::Alpha1)->value.number);
	}
}

TEST(ass_semantics, time_sample_lists_each_transform_dependency_once) {
	Context context{.target = Target::Libass, .event = {.alpha = {0, 0, 0, 0}}, .relative_ms = 500, .duration_ms = 2000};
	auto shared = Evaluate(ParseDialogueText(R"({\t(0,1000,\alpha&H80&\fad(100,0))}A)"), context);
	EXPECT_EQ((std::vector<size_t>{2, 1, 0}), shared.Sample(shared.runs.front().text.start, field::Alpha1)->inputs);
	auto invalid = Evaluate(ParseDialogueText(R"({\t(bad)}A)"), context);
	EXPECT_EQ((std::vector<size_t>{0}), invalid.Sample(invalid.runs.front().text.start, field::Alpha1)->inputs);
}

TEST(ass_semantics, time_dependencies_are_not_static) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto tree = ParseDialogueText(R"({\fad(1000,0)\kt50\kf100}A{\r\p1\pbo3}m 0 0 l 10 10{\p0\ko20}B\NC)");
		Context context{.target = target, .duration_ms = 2000};
		auto unknown = Evaluate(tree, context);
		context.relative_ms = 750;
		auto point = Evaluate(tree, context);
		for (size_t node : {0U, 1U, 2U, 7U}) {
			EXPECT_TRUE(unknown.Affected(node).time_dependent);
			EXPECT_EQ(Coverage::Unresolved, unknown.Affected(node).ranges.at(0).coverage);
			EXPECT_EQ(Coverage::Point, point.Affected(node).ranges.at(0).coverage);
		}
		EXPECT_EQ(3, point.runs.at(1).cursor.baseline.number);
		EXPECT_EQ(150, point.runs.back().cursor.karaoke_start);
		EXPECT_EQ(170, point.runs.back().cursor.karaoke_end);
		EXPECT_EQ((std::vector<size_t>{7, 2, 1}), point.Explain(point.runs.back().text.start, field::Karaoke)->inputs);
	}
}

TEST(ass_semantics, target_color_animation_and_acceleration) {
	Context context{.target = Target::Libass, .relative_ms = 500, .duration_ms = 2000};
	auto line = Evaluate(ParseDialogueText(ass_cases::ColorTween), context);
	auto const& run = line.runs.at(0);
	EXPECT_EQ(0x7F7F7F, run.attributes.colors[0].number);
	EXPECT_EQ(127, run.alpha[0].number);
	EXPECT_EQ((std::vector<size_t>{3, 2, 0}), line.Explain(run.text.start, field::Color1)->inputs);
	EXPECT_EQ((std::vector<size_t>{4, 2, 1}), line.Explain(run.text.start, field::Alpha1)->inputs);
	auto accelerated = Evaluate(ParseDialogueText(ass_cases::Accelerated), context);
	EXPECT_EQ(0x3F00BF, accelerated.runs.at(0).attributes.colors[0].number);
	for (auto const& a : accelerated.runs.at(0).alpha) EXPECT_EQ(63, a.number);
	context.target = Target::VSFilter;
	auto xy = Evaluate(line.tree, context);
	EXPECT_EQ(0x7F7F7F, xy.runs.at(0).attributes.colors[0].number);
	EXPECT_EQ(127, xy.runs.at(0).alpha[0].number);
	context.target = Target::VSFilterMod;
	auto mod = Evaluate(line.tree, context);
	EXPECT_EQ(0x7F7F7F, mod.runs.at(0).attributes.colors[0].number);
	EXPECT_EQ(127, mod.runs.at(0).alpha[0].number);
	auto accelerated_mod = Evaluate(accelerated.tree, context);
	EXPECT_EQ(0x3F00BF, accelerated_mod.runs.at(0).attributes.colors[0].number);
	for (auto const& alpha : accelerated_mod.runs.at(0).alpha) EXPECT_EQ(63, alpha.number);
	context.relative_ms = 3;
	auto constant = Evaluate(ParseDialogueText(ass_cases::ConstantRed), context);
	EXPECT_EQ(255, constant.runs.at(0).attributes.colors[0].number);
}

TEST(ass_semantics, transform_forms_select_the_window_and_acceleration_independently) {
	auto tree = ParseDialogueText(R"({\bord2\t(\bord18)}A{\bord2\t(2,\bord18)}B{\bord2\t(0,1000,\bord18)}C{\bord2\t(0,1000,2,\bord18)}D)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const result = Evaluate(tree, {.target = target, .relative_ms = 500, .duration_ms = 2000});
		std::vector<std::optional<double>> borders;
		borders.reserve(result.runs.size());
		for (auto const& run : result.runs) {
			borders.push_back(run.x.number);
		}
		EXPECT_EQ((std::vector<std::optional<double>>{6, 3, 10, 6}), borders);
	}
}

TEST(ass_semantics, transform_time_reader_depends_on_argument_count) {
	auto three = ParseDialogueText(R"({\fs40\t(999.99999999999999999,1000.99999999999999999,\fs80)}ABC)");
	auto four = ParseDialogueText(R"({\fs40\t(999.99999999999999999,1000.99999999999999999,1,\fs80)}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 1000, .duration_ms = 2000};
		EXPECT_EQ(40, Evaluate(three, context).runs.front().font_size.number);
		EXPECT_EQ(80, Evaluate(four, context).runs.front().font_size.number);
	}
}

TEST(ass_semantics, target_integer_windows_and_channel_boundaries) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 1000, .duration_ms = 2000};
		auto fractional = Evaluate(ParseDialogueText(R"({\fs40\t(999.9,1000.9,\fs80)\move(80,80,400,80,999.9,1000.9)}A)"), context);
		EXPECT_EQ(80, fractional.runs.at(0).font_size.number);
		EXPECT_EQ(400, fractional.position.value().x);
		auto channels = ParseDialogueText(R"({\3c&H1020F0&\3a&H12&\t(0,1000,\3c&H302010&\3a&H32&)}A)");
		for (int ms : {1000, 0, 500}) {
			context.relative_ms = ms;
			auto line = Evaluate(channels, context);
			auto const& run = line.runs.at(0);
			EXPECT_EQ(ms == 0 ? 0x1020F0 : ms == 500 ? 0x202080 : 0x302010, run.attributes.colors[2].number);
			EXPECT_EQ(ms == 0 ? 0x12 : ms == 500 ? 0x22 : 0x32, run.alpha[2].number);
			EXPECT_FALSE(run.attributes.colors[0].number);
		}
		context.event.alpha[0] = 256;
		auto bad = Evaluate(ParseDialogueText(R"({\t(0,1000,\1a&H11&)}A)"), context);
		EXPECT_EQ(ValueState::Invalid, bad.runs.at(0).alpha[0].state);
	}
}

TEST(ass_semantics, reset_parentheses_restore_the_named_style_without_edit_rights) {
	auto tree = ParseDialogueText(R"({\rMissing(Alt)}A{\rAlt(Missing)}B{\rAlt()}C{\r Alt()}D)");
	EXPECT_FALSE(HasOnlyExactResets(*tree));
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.border = 2}, .styles = {{"Alt", {.border = 5}}}, .styles_complete = true});
		ASSERT_EQ(4U, line.runs.size());
		EXPECT_EQ(5, line.runs[0].x.number);
		EXPECT_EQ(2, line.runs[1].x.number);
		EXPECT_EQ(5, line.runs[2].x.number);
		EXPECT_EQ(2, line.runs[3].x.number);
		EXPECT_EQ("Alt", tree->Slice(line.operations.front().argument));
		EXPECT_EQ(Binding::Compatible, line.operations.front().binding);
	}
}

TEST(ass_semantics, first_argument_applies_to_static_pose_shadow_and_emphasis) {
	auto tree = ParseDialogueText(R"({\frx0(45)\fry0(45)\frz0(45)\fax0(0.5)\fay0(0.5)\shad0(6)\be0(5)\b0(1)\s0(1)\u0(1)}A{\fr0(30)\xshad0(4)\yshad0(5)\xbord2(8)\ybord2(9)}B)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_EQ(2U, line.runs.size());
		auto const& pose = line.runs.front().attributes;
		EXPECT_EQ(45, pose.angle_x.number);
		EXPECT_EQ(45, pose.angle_y.number);
		EXPECT_EQ(45, pose.angle_z.number);
		EXPECT_EQ(0.5, pose.shear_x.number);
		EXPECT_EQ(0.5, pose.shear_y.number);
		EXPECT_EQ(6, pose.shadow_x.number);
		EXPECT_EQ(6, pose.shadow_y.number);
		EXPECT_EQ(5, pose.edge.number);
		EXPECT_EQ(1, pose.weight.number);
		EXPECT_EQ(1, pose.strike.number);
		EXPECT_EQ(1, pose.underline.number);
		auto const& second = line.runs.back();
		EXPECT_EQ(30, second.attributes.angle_z.number);
		EXPECT_EQ(4, second.attributes.shadow_x.number);
		EXPECT_EQ(5, second.attributes.shadow_y.number);
		EXPECT_EQ(8, second.x.number);
		EXPECT_EQ(9, second.y.number);
	}
}

class size_dependency : public testing::TestWithParam<Target> {};

TEST_P(size_dependency, size_dependencies_follow_the_effective_sign) {
	auto tree = ParseDialogueText(R"({\fs50\fs25(+2)}A{\fs+2(25)}B)");
	auto const operations = Bind(*tree, GetParam());
	ASSERT_EQ(3U, operations.size());
	EXPECT_EQ(field::Size, operations[1].reads);
	EXPECT_EQ(0U, operations[2].reads);
	auto line = Evaluate(tree, {.target = GetParam()});
	ASSERT_EQ(2U, line.runs.size());
	EXPECT_EQ(60, line.runs.front().font_size.number);
	EXPECT_EQ(25, line.runs.back().font_size.number);
}

INSTANTIATE_TEST_SUITE_P(ass_semantics, size_dependency,
	testing::Values(Target::Libass, Target::VSFilter, Target::VSFilterMod));

TEST(ass_semantics, scalar_arguments_prefer_the_first_nonempty_parenthesized_value) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto tree = ParseDialogueText(R"({\fscx80(,150,2)\fscy90(130)\fsp1(7)\fs25(50)\i0(1)\blur1(3)}A{\fscx80()\fsp1()}B)");
		auto line = Evaluate(tree, {.target = target});
		ASSERT_EQ(2U, line.runs.size());
		auto const& first = line.runs.front();
		EXPECT_EQ(150, first.scale_x.number);
		EXPECT_EQ(130, first.scale_y.number);
		EXPECT_EQ(7, first.attributes.spacing.number);
		EXPECT_EQ(50, first.font_size.number);
		EXPECT_EQ(1, first.attributes.italic.number);
		EXPECT_EQ(3, first.blur.number);
		EXPECT_EQ(80, line.runs.back().scale_x.number);
		EXPECT_EQ(1, line.runs.back().attributes.spacing.number);
		EXPECT_EQ("150", tree->Slice(line.operations.front().argument));
		for (auto const& op : line.operations) {
			EXPECT_NE(Binding::Exact, op.binding);
			EXPECT_FALSE(tree->Tags()[op.node].editable);
		}
	}
}

TEST(ass_semantics, parenthesized_border_uses_first_nonempty_argument_without_edit_rights) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2}, .relative_ms = 500, .duration_ms = 2000};
		for (auto const& [text, expected] : {std::pair{R"({\bord(8)}A)", 8}, {R"({\bord()}A)", 2},
			{R"({\bord8(4)}A)", 4}, {R"({\bord8()}A)", 8}, {R"({\bord(,4)}A)", 4}, {R"({\bord(4,8)}A)", 4},
			{R"({\bord8(4)\t(0,1000,\bord10)}A)", 7}, {R"({\bord6\t(0,1000,\bord(8))}A)", 7}, {R"({\bord6\t(0,1000,\bord())}A)", 2}}) {
			SCOPED_TRACE(text);
			auto line = Evaluate(ParseDialogueText(text), context);
			auto const& run = line.runs.at(0);
			auto border = std::ranges::find_if(line.operations, [&](auto const& op) {
				return op.definition == Lookup("bord") && line.tree->Slice(line.tree->Tags().at(op.node).argument).find('(') != std::string_view::npos;
			});
			ASSERT_NE(line.operations.end(), border);
			EXPECT_EQ(Binding::Invalid, border->binding);
			EXPECT_FALSE(line.tree->Tags().at(border->node).editable);
			auto sample = line.Sample(run.text.start, field::BorderX).value();
			EXPECT_NE(sample.inputs.end(), std::ranges::find(sample.inputs, border->node));
			EXPECT_EQ(expected, run.x.number);
			EXPECT_EQ(expected, run.y.number);
			EXPECT_EQ(ValueState::Known, run.y.state);
			EXPECT_EQ(text, line.tree->Source());
			ASSERT_FALSE(line.tree->Diagnostics().empty());
		}
	}
}

TEST(ass_semantics, target_equal_components) {
	auto tree = ParseDialogueText(R"({\1c&H0000FF&\1a&HFF&\t(0,1000,\1c&HFF00FF&\1a&HFF&)}A)");
	auto visible = ParseDialogueText(R"({\bord0\1a&H60&\t(0,1000,\1a&H60&)}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto sample = Evaluate(visible, {.target = target, .relative_ms = 2});
		EXPECT_EQ(target == Target::Libass ? 95 : 96, sample.runs.at(0).alpha[0].number);
		Context context{.target = target, .event = {.border = 2}, .relative_ms = 3};
		auto line = Evaluate(tree, context);
		auto expected = target == Target::Libass ? 254 : 255;
		EXPECT_EQ(expected, line.runs.at(0).attributes.colors[0].number);
		EXPECT_EQ(expected, line.runs.at(0).alpha[0].number);
	}
}

TEST(ass_semantics, border_recovery_preserves_diagnostics_and_animation_inputs) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2}, .relative_ms = 500, .duration_ms = 2000};
		auto line = Evaluate(ParseDialogueText(ass_cases::E07), context);
		EXPECT_EQ(8, line.runs.at(0).x.number);
		EXPECT_EQ(0, line.runs.at(1).x.number);
		EXPECT_EQ(2, line.runs.at(2).x.number);
		for (size_t i = 0; i < 3; ++i) {
			EXPECT_EQ(i, line.runs.at(i).x.source);
			EXPECT_EQ(line.runs.at(i).x.number, line.runs.at(i).y.number);
			EXPECT_FALSE(line.tree->Tags()[i].editable);
			EXPECT_THROW(StructuredEdit(line.tree).SetValue((TagHandle{.tree = line.tree, .index = i}), 4), std::invalid_argument);
		}
		EXPECT_EQ("invalid_number", line.tree->Tags().at(1).value.issue.value().code);
		auto timed = Evaluate(ParseDialogueText(R"({\bord6\t(0,1000,\bordabc)}ABC)"), context);
		auto sample = timed.Sample(timed.runs.at(0).text.start, field::BorderX).value();
		EXPECT_EQ(3, sample.value.number);
		EXPECT_EQ((std::vector<size_t>{2, 1, 0}), sample.inputs);
	}
}

TEST(ass_semantics, target_consumption_does_not_grant_edits) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .event = {.border = 2}, .styles_complete = true, .relative_ms = 500};
		auto broken = Evaluate(ParseDialogueText(ass_cases::E13), context);
		EXPECT_EQ(ass_cases::E13, broken.tree->Source());
		EXPECT_EQ(BlockKind::Error, broken.tree->Blocks().back().kind);
		EXPECT_EQ(8, broken.runs.back().x.number);
		for (auto sample : {ass_cases::E14, ass_cases::E15, ass_cases::E16}) {
			auto alias = Evaluate(ParseDialogueText(sample), context);
			EXPECT_EQ(Binding::Compatible, alias.operations.at(0).binding);
			EXPECT_EQ((TextSpan{1, std::string_view(sample).size() - 3}), alias.operations[0].consumed);
			EXPECT_FALSE(alias.tree->Tags().at(0).editable);
		}
		auto slots = Evaluate(ParseDialogueText(ass_cases::EmptySlots), context);
		EXPECT_EQ(3U, slots.tree->Tags().at(0).slots.size());
		EXPECT_EQ(2U, slots.operations.at(0).parameters.size());
		EXPECT_EQ(80, slots.position.value().x);
		EXPECT_EQ(100, slots.position.value().y);
		auto fade = Evaluate(ParseDialogueText(R"(A{\fad(1000,0)}B)"), context);
		EXPECT_EQ(target == Target::Libass ? 1U : 2U, fade.Affected(0).Spans().size());
		EXPECT_EQ(target == Target::Libass ? ValueState::Unsupported : ValueState::Known, fade.Affected(0).state);
	}
}

TEST(ass_semantics, impact_indirect_inputs) {
	Context context{.target = Target::Libass, .event = {.border = 2}, .styles = {{"Alt", {.border = 5}}}};
	auto song = Evaluate(ParseDialogueText(ass_cases::Cumulative), context);
	EXPECT_EQ((std::vector<TextSpan>{song.runs.at(0).text, song.runs.at(1).text}), song.Affected(0).Spans());
	auto reset = Evaluate(ParseDialogueText(ass_cases::ResetBorder), context);
	EXPECT_EQ((std::vector<TextSpan>{reset.runs.at(0).text}), reset.Affected(0).Spans());
	auto timed = Evaluate(ParseDialogueText(ass_cases::TimedBorder), context);
	EXPECT_FALSE(timed.Affected(0).Spans().empty());
}

TEST(ass_semantics, impact_cursor_and_style_sources) {
	Context context{.target = Target::Libass, .event = {.border = 2}, .styles = {{"Alt", {.border = 5}}}};
	auto song = Evaluate(ParseDialogueText(ass_cases::Cumulative), context);
	auto b = song.Explain(song.runs.at(1).text.start, field::Karaoke).value();
	EXPECT_EQ("cs", b.unit);
	EXPECT_EQ(20, b.start_cs);
	EXPECT_EQ(50, b.end_cs);
	EXPECT_EQ((std::vector<size_t>{1, 0}), b.inputs);
	auto c = song.Explain(song.runs.at(2).text.start, field::Karaoke).value();
	EXPECT_EQ(80, c.start_cs);
	EXPECT_EQ(90, c.end_cs);
	EXPECT_EQ((std::vector<size_t>{3, 2}), c.inputs);
	auto first = song.Affected(0);
	EXPECT_EQ(20, first.ranges.at(1).start_cs);
	EXPECT_EQ(50, first.ranges.at(1).end_cs);
	auto changed = Evaluate(ParseDialogueText(R"({\k40}A{\kf30}B{\kt80\ko10}C)"), context);
	for (size_t i = 0; i < 3; ++i) {
		EXPECT_EQ(i < 2, song.runs.at(i).cursor.karaoke_end != changed.runs.at(i).cursor.karaoke_end);
		EXPECT_EQ(song.runs.at(i).text, changed.runs.at(i).text);
	}
	EXPECT_EQ(field::Karaoke, song.Affected(1).reads);
	EXPECT_EQ(0u, song.Affected(2).reads);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		context.target = target;
		auto line = Evaluate(ParseDialogueText(ass_cases::ResetBorder), context);
		auto x = line.Explain(line.runs.at(0).text.start, field::BorderX).value();
		bool libass = target == Target::Libass;
		EXPECT_EQ(libass ? 5 : 2, x.value.number);
		EXPECT_EQ(2u, x.value.source);
		EXPECT_EQ(9, line.writes.at(x.value.history.value()).before.number);
		EXPECT_EQ((libass ? std::vector<size_t>{2, 0} : std::vector<size_t>{2}), x.inputs);
		EXPECT_TRUE(line.Affected(1).NoEffect());
		auto reset = line.Affected(0);
		EXPECT_EQ(libass, std::ranges::any_of(reset.ranges, [](auto const& r) { return r.field == field::BorderX; }));
	}
}

TEST(ass_semantics, impact_point_dependencies_and_differences) {
	auto tree = ParseDialogueText(ass_cases::SplitBorder);
	auto changed = ParseDialogueText(R"({\bord4\xbord6\t(0,1000,\bord10)}A)");
	auto check = [&](Target target, int time) {
		Context context{.target = target, .relative_ms = time};
		auto line = Evaluate(tree, context);
		auto other = Evaluate(changed, context);
		auto byte = line.runs.at(0).text.start;
		auto x = line.Explain(byte, field::BorderX).value();
		auto y = line.Explain(byte, field::BorderY).value();
		EXPECT_FALSE(line.Explain(0, field::BorderX));
		EXPECT_EQ("px", x.unit);
		EXPECT_EQ(6 + time / 250, x.value.number);
		EXPECT_EQ(2 + time / 125, y.value.number);
		EXPECT_EQ(x.value.number, other.runs.at(0).x.number);
		EXPECT_EQ(time < 1000, y.value.number != other.runs.at(0).y.number);
		auto impact = line.Affected(0);
		EXPECT_FALSE(impact.NoEffect());
		EXPECT_EQ(time, impact.relative_ms);
		ASSERT_EQ(time < 1000 ? 1u : 0u, impact.ranges.size());
		if (time < 1000) {
			EXPECT_EQ(field::BorderY, impact.ranges.front().field);
			EXPECT_EQ(Coverage::Point, impact.ranges.front().coverage);
		}
		if (time == 500) {
			EXPECT_EQ((std::vector<size_t>{3, 2, 1}), x.inputs);
			EXPECT_EQ((std::vector<size_t>{3, 2, 0}), y.inputs);
			EXPECT_EQ(field::Border, line.Affected(2).reads);
			EXPECT_EQ(2u, line.Affected(2).ranges.size());
			EXPECT_EQ(2u, line.Affected(3).ranges.size());
		}
	};
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod})
		for (int time : {1000, 500, 0, 500}) check(target, time);
}

TEST(ass_semantics, impact_gaps_are_local) {
	Context context{.target = Target::Libass};
	auto timed = ParseDialogueText(ass_cases::TimedBorder);
	EXPECT_EQ(ValueState::MissingContext, Evaluate(timed, {}).Affected(0).state);
	auto unknown = Evaluate(timed, context).Affected(0);
	EXPECT_EQ(ValueState::MissingContext, unknown.state);
	EXPECT_EQ(Coverage::Unresolved, unknown.ranges.at(0).coverage);
	EXPECT_TRUE(Evaluate(ParseDialogueText(R"({\bord2\bord4}A)"), context).Affected(0).NoEffect());
	context.relative_ms = 500;
	EXPECT_EQ(Coverage::Unresolved, Evaluate(timed, context).Affected(0).ranges.at(0).coverage);
	context.duration_ms = 1000;
	auto mod = context;
	mod.target = Target::VSFilterMod;
	auto alpha = Evaluate(ParseDialogueText(R"({\alpha&H80&\t(\1a&H20&)}A)"), mod);
	EXPECT_EQ(80, alpha.runs.front().alpha[0].number);
	EXPECT_EQ(ValueState::Known, alpha.Affected(1).state);
	mod.duration_ms.reset();
	auto unresolved = Evaluate(alpha.tree, mod);
	auto all = unresolved.Affected(0);
	ASSERT_EQ(4u, all.ranges.size());
	EXPECT_EQ(ValueState::MissingContext, all.ranges[0].state);
	for (size_t i = 1; i < 4; ++i) EXPECT_EQ(ValueState::Known, all.ranges[i].state);
	EXPECT_EQ(ValueState::MissingContext, unresolved.Affected(1).state);
	auto nested = Evaluate(ParseDialogueText(R"({\t(\t(\fs90))}A)"), context);
	EXPECT_EQ(ValueState::MissingContext, nested.Affected(0).state);
	auto missing = Evaluate(ParseDialogueText(R"({\rAlt\bord\fs40}A)"), context);
	EXPECT_EQ(ValueState::MissingContext, missing.Affected(1).state);
	EXPECT_EQ(ValueState::Known, missing.Affected(2).state);
	EXPECT_EQ(ValueState::Invalid, Evaluate(ParseDialogueText(R"({\t(0,1000,-1,\bord8)}A)"), context).Affected(0).state);
	context.duration_ms = 0;
	context.relative_ms = 0;
	EXPECT_EQ(4, Evaluate(timed, context).runs.at(0).x.number);
}

TEST_P(size_dependency, size_exponents_follow_the_target_number_reader) {
	auto const tree = ParseDialogueText(R"({\fs2e1}A{\fs(2e1)}B{\fs(,2E+1)note}C)");
	auto const line = Evaluate(tree, Context{.target = GetParam()});
	ASSERT_EQ(3U, line.runs.size());
	auto const expected = GetParam() == Target::VSFilterMod ? 2 : 20;
	for (auto const& run : line.runs) {
		EXPECT_EQ(expected, run.font_size.number);
	}
}

TEST(ass_semantics, pose_exponents_follow_target_axis_readers) {
	auto const tree = ParseDialogueText(R"({\frz2e1\frx5e1\fry6.5e1\fscx1.5e2\fscy1.6e2\fax5e-1\fay5e-1}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, Context{.target = target});
		auto const& run = line.runs.at(0);
		EXPECT_EQ(20, run.attributes.angle_z.number);
		EXPECT_EQ(50, run.attributes.angle_x.number);
		EXPECT_EQ(65, run.attributes.angle_y.number);
		EXPECT_EQ(target == Target::VSFilterMod ? 1 : 150, run.scale_x.number);
		EXPECT_EQ(target == Target::VSFilterMod ? 1 : 160, run.scale_y.number);
		EXPECT_EQ(0.5, run.attributes.shear_x.number);
		EXPECT_EQ(0.5, run.attributes.shear_y.number);
	}
}

TEST(ass_semantics, impact_bound_scope_and_line_slots) {
	Context context{.target = Target::Libass, .relative_ms = 500, .duration_ms = 1000};
	auto sizes = Evaluate(ParseDialogueText(R"({\fs40\fs+2}A{\fs20}B)"), context);
	EXPECT_EQ((std::vector<size_t>{1, 0}), sizes.Explain(sizes.runs.at(0).text.start, field::Size)->inputs);
	EXPECT_EQ((std::vector<TextSpan>{sizes.runs.at(0).text}), sizes.Affected(0).Spans());
	auto position = Evaluate(ParseDialogueText(ass_cases::S03), context);
	EXPECT_EQ(3u, position.Affected(1).ranges.size());
	EXPECT_EQ(80, position.Explain(0, field::Position)->position.value().x);
	EXPECT_TRUE(position.Affected(3).NoEffect());
	auto ambiguous = Evaluate(ParseDialogueText(R"({\movesx}A)"), context);
	EXPECT_EQ(ValueState::Ambiguous, ambiguous.Affected(0).state);
	EXPECT_EQ(ValueState::Ambiguous, ambiguous.Explain(ambiguous.runs.at(0).text.start, field::Position)->value.state);
	auto drawing = Evaluate(ParseDialogueText(ass_cases::R09), context);
	EXPECT_EQ((std::vector<TextSpan>{drawing.runs.at(0).text}), drawing.Affected(0).Spans());
	for (auto target : {Target::Libass, Target::VSFilterMod}) {
		context.target = target;
		auto line = Evaluate(ParseDialogueText(ass_cases::O12), context);
		EXPECT_EQ(target == Target::VSFilterMod, (line.Affected(0).writes & field::ScaleX) != 0);
	}
}

TEST(ass_semantics, wrap_uses_the_first_nonempty_slot_and_keeps_the_source) {
	auto tree = ParseDialogueText(R"({\ q2}A{\q2(0)}B{\q(,2)}C{\q}D)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const result = Evaluate(tree, {.target = target, .wrap = 1});
		std::vector<std::optional<double>> modes;
		modes.reserve(result.runs.size());
		for (auto const& run : result.runs) {
			modes.push_back(run.cursor.wrap.number);
		}
		EXPECT_EQ((std::vector<std::optional<double>>{2, 0, 2, 1}), modes);
		EXPECT_EQ("0", tree->Slice(result.operations.at(1).argument));
		EXPECT_EQ(Binding::Compatible, result.operations.at(1).binding);
	}
}

TEST(ass_semantics, immediate_cursor_writes_replace_the_previous_input) {
	Context context{.target = Target::Libass, .wrap = 1};
	for (auto const *text : {R"({\q1\t(\q2)}A)", R"({\pbo1\t(\pbo2)}A)"}) {
		SCOPED_TRACE(text);
		auto const line = Evaluate(ParseDialogueText(text), context);
		auto const trace = line.Explain(line.runs.at(0).text.start, line.operations.at(0).writes).value();
		EXPECT_EQ(2, trace.value.number);
		EXPECT_EQ((std::vector<size_t>{2, 1}), trace.inputs);
		EXPECT_TRUE(line.Affected(0).NoEffect());
	}
}

TEST(ass_semantics, review_cursor_uncertainty) {
	Context context{.target = Target::Libass, .wrap = 1};
	auto recovered = Evaluate(ParseDialogueText(R"({\q1\qx}A)"), context);
	auto trace = recovered.Explain(recovered.runs.at(0).text.start, field::Wrap).value();
	EXPECT_EQ(0, trace.value.number);
	EXPECT_EQ(1u, trace.value.source);
	EXPECT_TRUE(recovered.Affected(0).NoEffect());
	EXPECT_FALSE(recovered.issues.empty());
	auto invalid = Evaluate(ParseDialogueText(R"({\q1\q1.5}A)"), context);
	auto wrap = invalid.Explain(invalid.runs.at(0).text.start, field::Wrap).value();
	EXPECT_EQ(ValueState::Invalid, wrap.value.state);
	EXPECT_EQ("invalid_number", wrap.value.reason);
	EXPECT_FALSE(invalid.Affected(0).NoEffect());
	EXPECT_NE(wrap.inputs.end(), std::ranges::find(wrap.inputs, 0U));
	EXPECT_EQ(ValueState::Invalid, invalid.Affected(1).state);
}

TEST(ass_semantics, vector_motion_leaves_the_rectangle_and_unrelated_fields_intact) {
	auto tree = ParseDialogueText(R"({\clip(1,2,3,4)\movevc(0,0,80,0)\pos(320,100)}ABC)");
	auto line = Evaluate(tree, {.target = Target::VSFilterMod});
	ASSERT_TRUE(line.RectangleClip());
	EXPECT_EQ(0u, line.RectangleClip()->source);
	EXPECT_TRUE(line.Affected(1).NoEffect());
	ASSERT_TRUE(line.position);
	EXPECT_EQ(320, line.position->x);
	auto vector = Evaluate(ParseDialogueText(R"({\clip(m 100 100 l 140 100 140 140 100 140)\movevc(0,0,80,0)}A)"), {.target = Target::VSFilterMod});
	EXPECT_EQ(ValueState::MissingContext, vector.Affected(1).state);
	EXPECT_FALSE(vector.VectorClip());
}

TEST(ass_semantics, moving_origin_uses_scaled_times_and_its_own_slot) {
	auto tree = ParseDialogueText(R"({\org(160,160,240,160,100,200)\org(200,160)\frz90}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		bool mod = target == Target::VSFilterMod;
		Context context{.target = target, .relative_ms = 800, .duration_ms = 2000, .play_width = 640, .play_height = 360};
		auto offline = Evaluate(tree, context);
		EXPECT_EQ(mod ? 0u : 1u, offline.origin);
		EXPECT_EQ(!mod, offline.OriginPoint().has_value());
		if (mod) {
			auto impact = offline.Affected(0);
			EXPECT_EQ(ValueState::MissingContext, impact.state);
			EXPECT_EQ(Coverage::Unresolved, impact.ranges.at(0).coverage);
			EXPECT_EQ("missing_resolution", impact.ranges.at(0).reason);
		}
		context.storage_width = 640;
		context.storage_height = 360;
		for (auto [ms, x] : {std::pair{800, 160}, {1200, 200}, {1600, 240}}) {
			context.relative_ms = ms;
			auto line = Evaluate(tree, context);
			ASSERT_TRUE(line.OriginPoint());
			EXPECT_EQ(mod ? x : 200, line.OriginPoint()->x);
			EXPECT_EQ(mod ? 0u : 1u, line.OriginPoint()->source);
			EXPECT_EQ(mod, line.Affected(0).time_dependent);
		}
	}
	Context context{.target = Target::VSFilterMod, .relative_ms = 1200, .duration_ms = 2000,
		.play_width = 320, .play_height = 360, .storage_width = 640, .storage_height = 360};
	auto point = [&](std::string const& times) {
		auto line = Evaluate(ParseDialogueText(R"({\org(160,100,240,100)" + times + R"()}A)"), context);
		return line.OriginPoint().value().x;
	};
	EXPECT_EQ(208, point(""));
	EXPECT_EQ(160, point(",100,200"));
	EXPECT_EQ(173.3125, point(",200,100"));
	context.play_width = 640;
	context.play_height = 180;
	EXPECT_EQ(173.25, point(",100,200"));
}

TEST(ass_semantics, vector_motion_tracks_the_mask_separately_from_placement) {
	auto tree = ParseDialogueText(R"({\movevc(0,0,80,0,500,1000)\iclip(2,m 200 200 l 280 200 280 280 200 280)\movevc(60,0)}A)");
	Context context{.target = Target::VSFilterMod, .relative_ms = 750, .duration_ms = 2000, .play_width = 640, .play_height = 360};
	auto offline = Evaluate(tree, context);
	EXPECT_EQ(ValueState::MissingContext, offline.Affected(0).state);
	EXPECT_FALSE(offline.VectorClip());
	EXPECT_EQ(Coverage::Unresolved, offline.Affected(0).ranges.at(0).coverage);
	EXPECT_EQ("missing_resolution", offline.Affected(0).ranges.at(0).reason);
	context.storage_width = 640;
	context.storage_height = 360;
	for (auto [width, height, ms, dx] : {std::array{640, 360, 750, 40}, {320, 360, 1500, 0}, {640, 180, 750, 13}, {640, 180, 1000, 26}, {640, 180, 1500, 53}}) {
		context.play_width = width;
		context.play_height = height;
		context.relative_ms = ms;
		auto line = Evaluate(tree, context);
		auto mask = line.VectorClip();
		ASSERT_TRUE(mask);
		EXPECT_TRUE(mask->inverse);
		EXPECT_EQ(2, mask->scale);
		EXPECT_EQ(1u, mask->source);
		ASSERT_TRUE(mask->offset);
		EXPECT_EQ(dx, mask->offset->x);
		EXPECT_EQ(0, mask->offset->y);
		EXPECT_EQ(0u, mask->offset->source);
		EXPECT_FALSE(line.placement);
		EXPECT_TRUE(line.Affected(2).NoEffect());
		EXPECT_EQ((std::vector<size_t>{1, 0}), line.Explain(line.runs.at(0).text.start, field::Clip)->inputs);
	}
	context.play_height = 360;
	context.relative_ms.reset();
	auto fixed = Evaluate(ParseDialogueText(R"({\clip(m 100 100 l 140 100 140 140 100 140)\movevc(20,-5)}A)"), context);
	ASSERT_TRUE(fixed.VectorClip());
	ASSERT_TRUE(fixed.VectorClip()->offset);
	EXPECT_EQ(-5, fixed.VectorClip()->offset->y);
	EXPECT_FALSE(fixed.Affected(1).time_dependent);
}

TEST(ass_semantics, rectangle_animation_switches_polarity_before_interpolating_coordinates) {
	auto tree = ParseDialogueText(R"({\clip(80,80,120,160)\t(100,900,\iclip(80,80,200,160))}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		for (auto [ms, right] : {std::pair{0, 120.}, {100, 120.}, {500, 160.}, {900, 200.}, {1000, 200.}}) {
			SCOPED_TRACE(ms);
			auto line = Evaluate(tree, {.target = target, .relative_ms = ms, .duration_ms = 2000});
			auto rect = line.RectangleClip();
			ASSERT_TRUE(rect);
			EXPECT_TRUE(rect->inverse);
			EXPECT_EQ(2u, rect->source);
			EXPECT_EQ((std::array<double, 4>{80, 80, right, 160}), rect->coordinates);
			auto clip = line.Explain(line.runs.at(0).text.start, field::Clip);
			ASSERT_TRUE(clip);
			EXPECT_EQ(ms < 900 ? (std::vector<size_t>{2, 1, 0}) : (std::vector<size_t>{2, 1}), clip->inputs);
		}
		EXPECT_FALSE(Evaluate(tree, {.target = target}).RectangleClip());
		auto initial = ParseDialogueText(R"({\t(0,1000,\clip(0,0,200,160))}A)");
		auto missing = Evaluate(initial, {.target = target, .relative_ms = 500});
		EXPECT_FALSE(missing.RectangleClip());
		EXPECT_EQ(ValueState::MissingContext, missing.rectangle_clip.state);
		auto from_canvas = Evaluate(initial, {.target = target, .relative_ms = 500, .play_width = 640, .play_height = 360});
		ASSERT_TRUE(from_canvas.RectangleClip());
		EXPECT_EQ((std::array<double, 4>{0, 0, 420, 260}), from_canvas.RectangleClip()->coordinates);
	}
}

TEST(ass_semantics, vector_mask_does_not_hide_unresolved_rectangle) {
	auto tree = ParseDialogueText(R"({\clip(80,80,120,160)\t(100,900,\clip(80,80,220,160))\iclip(2,m 160 160 l 240 160 240 320 160 320)}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_TRUE(line.VectorClip());
		EXPECT_TRUE(line.VectorClip()->inverse);
		EXPECT_FALSE(line.RectangleClip());
		auto clip = line.Explain(line.runs.at(0).text.start, field::Clip);
		ASSERT_TRUE(clip);
		EXPECT_EQ(ValueState::MissingContext, clip->value.state);
		EXPECT_EQ((std::vector<size_t>{3, 2, 1, 0}), clip->inputs);
	}
}

TEST(ass_semantics, static_geometry_distinguishes_authored_forms_and_effective_sources) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		auto line = Evaluate(ParseDialogueText(R"(A{\org(-10.5,20)\clip(0,0,10,20)\r\iclip(-1,2,30,40)\org(3,4)}B)"), context);
		ASSERT_TRUE(line.OriginPoint());
		EXPECT_EQ(-10.5, line.OriginPoint()->x);
		EXPECT_EQ(0U, line.OriginPoint()->source);
		ASSERT_TRUE(line.RectangleClip());
		auto rect = *line.RectangleClip();
		EXPECT_TRUE(rect.inverse);
		EXPECT_EQ(3U, rect.source);
		EXPECT_EQ((std::array<double, 4>{-1, 2, 30, 40}), rect.coordinates);
		EXPECT_EQ(2u, line.Affected(3).Spans().size());
		EXPECT_TRUE(line.Affected(1).NoEffect());
		EXPECT_FALSE(line.VectorClip());
		for (auto tag : {R"(\clip(m 0 0 l 16 0 16 80 0 80))", R"(\iclip(2,m 0 0 l 16 0 16 80 0 80))"}) {
			auto vector = Evaluate(ParseDialogueText(std::string("{\\org(1,2)") + tag + "}A"), context);
			ASSERT_TRUE(vector.VectorClip());
			auto clip = *vector.VectorClip();
			EXPECT_EQ(1u, clip.source);
			EXPECT_EQ(tag[1] == 'i', clip.inverse);
			EXPECT_EQ(tag[1] == 'i' ? 2 : 1, clip.scale);
			EXPECT_EQ("m 0 0 l 16 0 16 80 0 80", vector.tree->Slice(clip.path));
			EXPECT_FALSE(vector.RectangleClip());
		}
		auto tween = Evaluate(ParseDialogueText(ass_cases::ClipTween), context).RectangleClip();
		ASSERT_TRUE(tween);
		EXPECT_EQ((std::array<double, 4>{0, 0, 16, 80}), tween->coordinates);
	}
}

TEST(ass_semantics, invalid_static_geometry_never_reports_known_coordinates) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		for (auto [tag, field] : {std::pair{R"(\org(1,no))", field::Origin}, {R"(\clip(1,2,3,bad))", field::Clip},
			{R"(\iclip(1.5,m 0 0 l 1 1))", field::Clip}, {R"(\clip(0,m 0 0 l 1 1))", field::Clip}}) {
			SCOPED_TRACE(tag);
			auto source = std::string("A{") + tag + R"(\bord3}B)";
			auto line = Evaluate(ParseDialogueText(source), {.target = target});
			EXPECT_EQ(source, line.tree->Source());
			EXPECT_EQ(ValueState::Invalid, line.Affected(0).state);
			for (auto const& run : line.runs) {
				auto trace = line.Explain(run.text.start, field).value();
				EXPECT_EQ(ValueState::Invalid, trace.value.state);
				EXPECT_EQ((std::vector<size_t>{0}), trace.inputs);
			}
			EXPECT_EQ(3, line.runs.back().x.number);
			EXPECT_TRUE(std::ranges::any_of(line.issues, [&](Issue const& issue) {
				return issue.span == line.tree->Tags().front().span && issue.code == "invalid_coordinate";
			}));
		}
	}
}

static void ExpectDamagedRun(Run const& before, Run const& damaged) {
	EXPECT_EQ(60, before.font_size.number);
	EXPECT_EQ(ValueState::Invalid, damaged.font_size.state);
	EXPECT_EQ(before.font_size.history, damaged.font_size.history);
	EXPECT_EQ(10, before.cursor.karaoke_end);
	EXPECT_EQ(ValueState::Invalid, damaged.cursor.karaoke_state);
	EXPECT_FALSE(damaged.cursor.karaoke_end);
}

TEST(ass_semantics, damaged_block_preserves_prior_runs_and_tracks_later_replacement) {
	auto tree = ParseDialogueText(R"({\pos(1,2)\pos(3,4)\fs60\k10}A{bad{\fs10}B{\fs20}C)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .wrap = 0});
		ASSERT_EQ(3U, line.runs.size());
		ExpectDamagedRun(line.runs[0], line.runs[1]);
		EXPECT_EQ(20, line.runs[2].font_size.number);
		EXPECT_FALSE(line.position);
		EXPECT_EQ(line.issues.end(), std::ranges::find(line.issues, "occupied_position", &Issue::code));
	}
}

TEST(ass_semantics, malformed_geometry_retains_earlier_occupied_slots_and_other_fields) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target};
		for (auto source : {R"({\clip()}A)", R"({\iclip(1,2,3)}A)", R"({\clip(m 0 0 l 1)}A)", R"({\clip(32,m 0 0 l 4 4)}A)"}) {
			auto line = Evaluate(ParseDialogueText(source), context);
			EXPECT_EQ(ValueState::Invalid, line.Explain(line.runs.front().text.start, field::Clip)->value.state) << source;
			EXPECT_FALSE(line.VectorClip());
			EXPECT_FALSE(line.RectangleClip());
		}
		auto line = Evaluate(ParseDialogueText(R"({\org(4,-5)\org(x,3)\clip(31,m 0 0 l 16 0 16 80 0 80)}A)"), context);
		ASSERT_TRUE(line.OriginPoint());
		EXPECT_EQ(4, line.OriginPoint()->x);
		ASSERT_TRUE(line.VectorClip());
		EXPECT_EQ(31, line.VectorClip()->scale);
		EXPECT_TRUE(line.Affected(1).NoEffect());
	}
}

TEST(ass_semantics, clip_commands_need_coordinates_and_exact_scale_tokens) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		for (auto source : {R"({\clip(m)}A)", R"({\clip(m 0 0 l)}A)", R"({\clip(m 0 0 b)}A)",
			R"({\clip(m 0 0 l b 1 1 2 2 3 3)}A)", R"({\iclip(1.99999999999999999,m 0 0 l 32 0 32 160 0 160)}A)"}) {
			auto line = Evaluate(ParseDialogueText(source), {.target = target});
			EXPECT_FALSE(line.VectorClip()) << source;
			EXPECT_EQ(ValueState::Invalid, line.Affected(0).state) << source;
			EXPECT_FALSE(line.issues.empty()) << source;
		}
	}
}

TEST(ass_semantics, rejected_line_tags_do_not_erase_effective_geometry) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 50, .duration_ms = 2000};
		auto inspect = [&](std::string text) { return Evaluate(ParseDialogueText(std::move(text)), context); };
		auto origin = inspect(R"({\org()\org(180,110)}ABC)");
		EXPECT_EQ(1u, origin.origin);
		EXPECT_FALSE(origin.issues.empty());
		auto rect = inspect(R"({\clip(1,2,3)\clip(0,0,10,20)}ABC)");
		EXPECT_EQ(1u, rect.rectangle_clip.source);
		EXPECT_FALSE(rect.issues.empty());
		auto vector = inspect(R"({\clip(m 0 0 l 16 0 16 80 0 80)\clip(m 0 0 l 1)}ABC)");
		EXPECT_EQ(0u, vector.vector_clip);
		EXPECT_TRUE(vector.VectorClip());
		EXPECT_TRUE(vector.Affected(1).NoEffect());
		auto before = inspect(R"({\clip(0,0,10,20)\t(100,500,\clip(1,2,bad,4))}ABC)");
		EXPECT_EQ(0u, before.rectangle_clip.source);
		EXPECT_TRUE(before.RectangleClip());
		EXPECT_EQ(ValueState::Known, before.Affected(0).state);
		context.relative_ms = 300;
		EXPECT_FALSE(Evaluate(before.tree, context).RectangleClip());
	}
}

TEST(ass_semantics, review_clip_and_style_inputs) {
	auto clip = ParseDialogueText(R"({\clip(1,2,3,4)\t(0,1000,\clip(5,6,7,8))}A)");
	Context context{.target = Target::Libass, .styles = {{"Alt", {.size = 50}}}};
	auto missing = Evaluate(clip, context);
	EXPECT_EQ(ValueState::MissingContext, missing.Affected(0).state);
	EXPECT_FALSE(missing.Affected(0).NoEffect());
	auto size = ParseDialogueText(R"({\rAlt\fs20\t(0,1000,\fs0)}A)");
	auto line = Evaluate(size, context);
	auto trace = line.Explain(line.runs.at(0).text.start, field::Size).value();
	EXPECT_EQ((std::vector<size_t>{3, 2, 1, 0}), trace.inputs);
	EXPECT_TRUE(std::ranges::any_of(line.Affected(0).ranges, [](auto const& r) { return r.field == field::Size; }));
	context.relative_ms = 0;
	auto start = Evaluate(clip, context);
	EXPECT_EQ(0U, start.rectangle_clip.source);
	EXPECT_FALSE(start.Affected(0).NoEffect());
	context.relative_ms = 500;
	auto middle = Evaluate(clip, context);
	EXPECT_EQ(ValueState::Known, middle.Affected(0).state);
	EXPECT_EQ(Coverage::Point, middle.Affected(0).ranges.at(0).coverage);
	EXPECT_EQ((std::vector<size_t>{2, 1, 0}), middle.Explain(middle.runs.at(0).text.start, field::Clip)->inputs);
	context.relative_ms = 1000;
	EXPECT_EQ(50, Evaluate(size, context).runs.at(0).font_size.number);
	EXPECT_FALSE(Evaluate(clip, context).Affected(0).NoEffect());
	auto parent = Evaluate(ParseDialogueText(R"({\t(\i1)}A)"), context);
	EXPECT_EQ(1, parent.runs.at(0).attributes.italic.number);
	EXPECT_EQ(0U, parent.Affected(1).reads);
	EXPECT_EQ(0U, parent.Affected(0).reads);
	EXPECT_EQ(field::Italic, parent.Affected(0).writes);
}

TEST(ass_semantics, review_scope_of_gaps) {
	Context context{.target = Target::Libass};
	auto broken = Evaluate(ParseDialogueText(R"({\bord2}A{\bord4}B{\blur2)"), context);
	ASSERT_EQ(3u, broken.runs.size());
	EXPECT_EQ(R"({\blur2)", broken.tree->Slice(broken.runs[2].text));
	EXPECT_EQ(4, broken.runs[2].x.number);
	EXPECT_EQ(1u, broken.runs[2].x.source);
	EXPECT_EQ((std::vector<TextSpan>{{.start = 8, .length = 1}}), broken.Affected(0).Spans());
	EXPECT_EQ((std::vector<TextSpan>{{.start = 17, .length = 1}, {.start = 18, .length = 7}}), broken.Affected(1).Spans());
	for (size_t i = 0; i < 2; ++i) {
		auto range = broken.runs.at(i).text;
		EXPECT_EQ(i, broken.Explain(range.start, field::BorderX)->value.source);
		EXPECT_EQ(ValueState::Known, broken.Explain(range.start, field::BorderX)->value.state);
	}
	auto position = Evaluate(ParseDialogueText(R"({\pos(1,2)\movesx}A)"), context);
	EXPECT_EQ((std::vector<size_t>{1, 0}), position.Explain(position.runs.at(0).text.start, field::Position)->inputs);
	auto fade = Evaluate(ParseDialogueText(R"(A{\t(\fad(100,0))}B)"), context);
	EXPECT_EQ((std::vector<TextSpan>{fade.runs.at(1).text}), fade.Affected(0).Spans());
	EXPECT_TRUE(fade.Explain(0, field::Fade)->inputs.empty());
	auto prior = Evaluate(ParseDialogueText(R"({\fad(10,0)}A{\t(\fad(100,0))}B)"), context);
	EXPECT_EQ(ValueState::Known, prior.Affected(0).ranges.at(0).state);
	EXPECT_EQ((std::vector<size_t>{0}), prior.Explain(prior.runs.at(0).text.start, field::Fade)->inputs);
}

TEST(ass_semantics, host_grant_limits_source_requests) {
	auto tree = ParseDialogueText(R"({\t(\blur6)\bord1\blur2}甲)");
	auto handle = FindTag(tree, {.name = "blur", .block = 0});
	ASSERT_TRUE(handle);
	auto const& tag = tree->Tags().at(handle->index);
	EXPECT_EQ(R"(\blur2)", tree->Slice(tag.span));
	LineVersion version{.document = 1, .revision = 10, .line = 5, .context = 3};
	ScalarGrant grant{.version = version, .allowed = tag.value.digits, .name = "blur"};
	EXPECT_EQ(R"({\t(\blur6)\bord1\blur1.2}甲)", PreviewScalar(grant, version, tree, *handle, 1.2));
	for (auto field : {&LineVersion::document, &LineVersion::context}) {
		auto stale = version;
		++(stale.*field);
		EXPECT_THROW(PreviewScalar(grant, stale, tree, *handle, 1.2), std::invalid_argument);
	}
	auto stale = version;
	++stale.revision;
	EXPECT_THROW(PreviewScalar(grant, stale, tree, *handle, 1.2), std::invalid_argument);
	stale = version;
	++stale.line;
	EXPECT_THROW(PreviewScalar(grant, stale, tree, *handle, 1.2), std::invalid_argument);
	EXPECT_THROW(PreviewScalar(grant, version, ParseDialogueText(tree->Source()), *handle, 1.2), std::invalid_argument);
	grant.allowed.length = 0;
	EXPECT_THROW(PreviewScalar(grant, version, tree, *handle, 1.2), std::invalid_argument);
	grant.allowed = tag.span;
	grant.name = "bord";
	EXPECT_THROW(PreviewScalar(grant, version, tree, *handle, 1.2), std::invalid_argument);
}

TEST(ass_semantics, dependencies_limit_uncertainty) {
	Context context{.target = Target::Libass, .relative_ms = 500};
	auto line = Evaluate(ParseDialogueText(R"({\bord2\fs40\alpha&H80&\t(0,1000,\blur6)}ABC)"), context);
	auto const& run = line.runs.at(0);
	EXPECT_EQ(2, run.x.number);
	EXPECT_EQ(2, run.y.number);
	EXPECT_EQ(40, run.font_size.number);
	for (auto const& channel : run.alpha) EXPECT_EQ(128, channel.number);
	auto reset = Evaluate(ParseDialogueText(R"({\bord8\rnd0}ABC)"), context);
	EXPECT_FALSE(reset.runs.at(0).x.number);
	auto nested = Evaluate(ParseDialogueText(R"({\t(\pos(10,20))\pos(30,40)\pos(50,60)}ABC)"), context);
	ASSERT_TRUE(nested.position);
	EXPECT_EQ(10, nested.position->x);
	EXPECT_EQ(20, nested.position->y);
	ASSERT_EQ(2U, nested.issues.size());
	for (auto const& issue : nested.issues) {
		EXPECT_EQ("occupied_position", issue.code);
		EXPECT_EQ(nested.tree->Tags()[1].span, issue.related);
	}
	EXPECT_FALSE(PreviewPosition(nested, nested.tree->Source().rfind("pos")));
	auto formatted = Evaluate(ParseDialogueText(R"({\b1\i1\pos(80,80)\pos(120,120)}ABC)"), context);
	ASSERT_TRUE(formatted.position);
	EXPECT_EQ(80, formatted.position->x);
	ASSERT_FALSE(formatted.issues.empty());
	EXPECT_EQ("occupied_position", formatted.issues.back().code);
}

TEST(ass_semantics, nested_transform_uses_inner_clock_without_multiplying_weights) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		auto line = Evaluate(ParseDialogueText(R"({\fs40\t(1000,2000,\t(0,1000,\fs80))}ABC)"), context);
		EXPECT_EQ(60, line.runs.at(0).font_size.number);
		EXPECT_EQ((std::vector<size_t>{3, 2, 1, 0}), line.Explain(line.runs.front().text.start, field::Size)->inputs);
		EXPECT_FALSE(line.tree->Tags().at(3).editable);
		auto tail = Evaluate(ParseDialogueText(R"({\fs40\t(0,2000,\t(0,1000,\fs80)\fs120)}ABC)"), context);
		EXPECT_EQ(target == Target::VSFilterMod ? 90 : 120, tail.runs.at(0).font_size.number);
		EXPECT_EQ(1u, tail.tree->Tags().at(4).parent);
		EXPECT_FALSE(tail.tree->Tags().at(4).editable);
		auto mask = Evaluate(ParseDialogueText(R"({\clip(80,80,120,160)\t(0,2000,\t(0,1000,\clip(80,80,200,160)))}A)"), context);
		ASSERT_TRUE(mask.RectangleClip());
		EXPECT_EQ((std::array<double, 4>{80, 80, 160, 160}), mask.RectangleClip()->coordinates);
		auto clip = Evaluate(ParseDialogueText(R"({\t(\t(\clip(1,2,3,4)))\clip(4,5,6,7)}A)"), context);
		ASSERT_TRUE(clip.RectangleClip());
		EXPECT_EQ(3u, clip.rectangle_clip.source);
		EXPECT_EQ((std::array<double, 4>{4, 5, 6, 7}), clip.RectangleClip()->coordinates);
		EXPECT_EQ((std::vector<size_t>{3}), clip.Explain(clip.runs.at(0).text.start, field::Clip)->inputs);
	}
}

TEST(ass_semantics, transform_windows) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto size = [&](std::string const& params, int time) {
			return Evaluate(ParseDialogueText(R"({\fs40\t()" + params + R"(\fs80)}A)"), {.target = target, .relative_ms = time, .duration_ms = 2000}).runs.at(0).font_size.number;
		};
		for (int time : {1500, 0, 1000, 500}) {
			EXPECT_EQ(40 + time / 50, size("0,0,", time));
			EXPECT_EQ(40 + time / 50, size("", time));
		}
		EXPECT_EQ(40, size("1000,1000,", 999));
		EXPECT_EQ(80, size("1000,1000,", 1000));
		EXPECT_EQ(40, size("1500,500,", 1499));
		EXPECT_EQ(80, size("1500,500,", 1500));
	}
}

namespace {
BorderGrant BorderAccess(Snapshot const& source, BorderIntent intent) {
	return {.version = {.document = 2, .revision = 4, .line = 7, .context = 9}, .source = source,
		.allowed = {.start = 0, .length = source->Source().size()}, .text = source->Blocks().back().span,
		.intent = intent, .protected_fields = field::All & ~(intent == BorderIntent::Horizontal ? field::BorderX : field::Border),
		.targets = {{.target = Target::Libass, .event = {.border = 1}, .styles_complete = true, .relative_ms = 500, .duration_ms = 2000, .scaled_border_and_shadow = "yes"}}};
}
}

TEST(ass_semantics, static_border_intents_preserve_untouched_bytes_and_sources) {
	auto tree = ParseDialogueText(ass_cases::StaticBorder);
	auto check = [&](BorderIntent intent, std::string_view expected, double x, double y) {
		auto grant = BorderAccess(tree, intent);
		auto result = PreviewBorder(grant, grant.version, tree, intent, 3);
		EXPECT_EQ(expected, result.candidate->Source());
		EXPECT_EQ(5, result.before.x.number);
		EXPECT_EQ(2, result.before.y.number);
		EXPECT_EQ(x, result.after.x.number);
		EXPECT_EQ(y, result.after.y.number);
		EXPECT_EQ(1U, result.after.x.source);
		EXPECT_EQ(0U, result.after.y.source);
		EXPECT_EQ("ABC", result.candidate->Slice(result.after.text));
		EXPECT_EQ(ass_cases::StaticBorder, tree->Source());
	};
	check(BorderIntent::Source, R"({\bord3\xbord5}ABC)", 5, 3);
	check(BorderIntent::Both, R"({\bord3\xbord3}ABC)", 3, 3);
	check(BorderIntent::Horizontal, R"({\bord2\xbord3}ABC)", 3, 2);
	auto spaced = ParseDialogueText(R"({note}{\bord2.00\xbord  5.0 }甲)");
	auto grant = BorderAccess(spaced, BorderIntent::Horizontal);
	grant.allowed = {.start = spaced->Source().find("5.0"), .length = 3};
	EXPECT_EQ(R"({note}{\bord2.00\xbord  12.25 }甲)", PreviewBorder(grant, grant.version, spaced, grant.intent, 12.25).candidate->Source());
	EXPECT_EQ(spaced->Source(), PreviewBorder(grant, grant.version, spaced, grant.intent, 5).candidate->Source());
}

TEST(ass_semantics, static_border_rejects_ambiguous_scope_stale_and_excess_authority) {
	for (auto input : {R"({\bord2\bord4\xbord5}A)", R"({\bord2\xbord}A)", R"({\bord\xbord5}A)", R"({\bord2\xbord5px}A)",
		R"({\bord2\xbord5\vendor42}A)", R"({\bord2\xbord5\r}A)", R"({\bord2\t(\xbord5)}A)", R"({\bord2}A{\xbord5}B)",
		R"({\xbord5\bord2}A)", R"({\bord2\xbord5}A{broken)", R"({\bord2\xbord5}A{note}B)", R"({\bord2\xbord(5)}A)"}) {
		SCOPED_TRACE(input);
		auto tree = ParseDialogueText(input);
		auto grant = BorderAccess(tree, BorderIntent::Both);
		EXPECT_THROW(PreviewBorder(grant, grant.version, tree, grant.intent, 3), std::invalid_argument);
	}
	auto tree = ParseDialogueText(ass_cases::StaticBorder);
	auto grant = BorderAccess(tree, BorderIntent::Both);
	auto stale = grant.version;
	++stale.document;
	EXPECT_THROW(PreviewBorder(grant, stale, tree, grant.intent, 3), std::invalid_argument);
	EXPECT_THROW(PreviewBorder(grant, grant.version, ParseDialogueText(tree->Source()), grant.intent, 3), std::invalid_argument);
	EXPECT_THROW(PreviewBorder(grant, grant.version, tree, BorderIntent::Horizontal, 3), std::invalid_argument);
	auto reject = [&](BorderGrant const& restricted) {
		EXPECT_THROW(PreviewBorder(restricted, grant.version, tree, grant.intent, 3), std::invalid_argument);
	};
	auto limited = grant;
	limited.allowed = tree->Tags().front().span;
	reject(limited);
	limited.allowed = {.start = 2, .length = std::string::npos};
	reject(limited);
	limited = grant;
	--limited.text.length;
	reject(limited);
	limited = grant;
	limited.protected_fields |= field::BorderX;
	reject(limited);
	limited = grant;
	limited.targets.push_back({.target = Target::VSFilter});
	reject(limited);
	limited.targets.clear();
	reject(limited);
	limited = grant;
	limited.targets.front().scaled_border_and_shadow = "no";
	reject(limited);
	limited.targets.front().scaled_border_and_shadow.clear();
	reject(limited);
	limited = grant;
	limited.targets.front().effect = "Banner;20;1";
	reject(limited);
	EXPECT_THROW(PreviewBorder(grant, grant.version, tree, grant.intent, -1), std::invalid_argument);
}

namespace {
OutputGrant OutputAccess(Snapshot const& tree) {
	return {.version = {.document = 1, .revision = 2, .line = 3, .context = 4}, .source = tree,
		.allowed = tree->Blocks().front().span,
		.targets = {{.target = Target::Libass, .event = {.border = 2}, .styles_complete = true, .duration_ms = 2000}}};
}
}

namespace {
PropertyGrant Access(Snapshot const& tree, std::string_view name, TextSpan range) {
	auto base = BorderAccess(tree, BorderIntent::Both);
	auto& style = base.targets.front().event;
	style.alpha = {0, 16, 32, 48};
	style.attributes.colors = {0xffffff, 0, 0xff00, 0};
	style.family = "Arial";
	style.size = 40;
	auto xy = base.targets.front();
	xy.target = Target::VSFilter;
	return {.version = base.version, .source = tree, .allowed = base.allowed, .text = range,
		.name = std::string(name), .protected_fields = field::All & ~Lookup(name)->writes, .targets = {base.targets.front(), xy}};
}
}

TEST(ass_semantics, local_property_reports_new_position_class_without_widening_the_grant) {
	auto const tree = ParseDialogueText(R"(A{\b1}B)");
	auto const grant = Access(tree, "fs", {.start = 0, .length = 1});
	auto const changed = PreviewProperty(grant, grant.version, tree, "50");
	EXPECT_EQ((std::vector<Target>{Target::VSFilter}), changed.position_class_changes);
	EXPECT_EQ(R"({\fs50}A{\fs40}{\b1}B)", changed.candidate->Source());
	EXPECT_TRUE(PreviewProperty(grant, grant.version, tree, "40").position_class_changes.empty());
	auto const explicit_size = ParseDialogueText(R"({\fs40}AB)");
	auto const existing = Access(explicit_size, "fs", explicit_size->Blocks().back().span);
	EXPECT_TRUE(PreviewProperty(existing, existing.version, explicit_size, "50").position_class_changes.empty());
}

TEST(ass_semantics, local_property_restores_secondary_and_shadow_without_touching_alpha) {
	auto tree = ParseDialogueText("ABC");
	for (auto name : {"2c", "4c"}) {
		auto grant = Access(tree, name, {.start = 1, .length = 1});
		auto preview = [&] { return PreviewProperty(grant, grant.version, tree, "&H112233&"); };
		auto secondary = grant.name == "2c";
		EXPECT_EQ(secondary ? R"(A{\2c&H112233&}B{\2c&H000000&}C)" : R"(A{\4c&H112233&}B{\4c&H000000&}C)", preview().candidate->Source());
		grant.targets.back().event.attributes.colors[secondary ? 1 : 3] = 0xff;
		EXPECT_THROW(preview(), TargetFailure);
		EXPECT_FALSE(Lookup(name)->Writable());
	}
}

TEST(ass_semantics, local_property_restores_each_channel_and_preserves_text) {
	auto tree = ParseDialogueText(R"({\1c&H123456&}甲B{note}{\c&H654321&}C\ND)");
	auto at = tree->Source().find('B');
	auto grant = Access(tree, "alpha", {.start = at, .length = 1});
	auto preview = [&] { return PreviewProperty(grant, grant.version, tree, "&H80&"); };
	EXPECT_EQ(R"({\1c&H123456&}甲{\alpha&H80&}B{\1a&H00&\2a&H10&\3a&H20&\4a&H30&}{note}{\c&H654321&}C\ND)", preview().candidate->Source());
	grant.targets.back().event.alpha[2] = 64;
	EXPECT_THROW(preview(), TargetFailure);
	grant.targets.back().event.alpha[2] = 32;
	grant.text = {.start = at - 1, .length = 1};
	EXPECT_THROW(preview(), std::invalid_argument);
	grant.text = {.start = tree->Source().find('N'), .length = 1};
	EXPECT_THROW(preview(), std::invalid_argument);
	grant.text = {.start = at, .length = 1};
	grant.allowed = {.start = 0, .length = at};
	EXPECT_THROW(preview(), std::invalid_argument);
}

TEST(ass_semantics, property_edits_respect_authority_and_run_boundaries) {
	auto tree = ParseDialogueText(R"({\bord2\xbord5}A{\xbord5}B)");
	auto grant = Access(tree, "xbord", tree->Blocks().back().span);
	auto preview = [&] { return PreviewProperty(grant, grant.version, tree, "4"); };
	EXPECT_EQ(R"({\bord2\xbord5}A{\xbord4}B)", preview().candidate->Source());
	EXPECT_EQ(tree, PreviewProperty(grant, grant.version, tree, "5").candidate);
	EXPECT_THROW(PreviewProperty(grant, {}, tree, "4"), std::invalid_argument);
	grant.protected_fields |= field::BorderX;
	EXPECT_THROW(preview(), std::invalid_argument);
	grant.protected_fields &= ~field::BorderX;
	grant.budget = 0;
	EXPECT_THROW(preview(), std::invalid_argument);
	grant.budget = 8;
	grant.targets.back().target = Target::VSFilterMod;
	EXPECT_THROW(preview(), TargetFailure);
	for (auto input : {R"({\rnd0}A)", R"({\p1}A)", R"({\rMissing}A)", R"({\blur1\t(\blur2)}A)", "<i>A</i>"}) {
		tree = ParseDialogueText(input);
		grant = Access(tree, "blur", tree->Blocks().back().span);
		EXPECT_THROW(preview(), std::invalid_argument) << input;
	}
}

TEST(ass_semantics, property_spans_colors_and_known_resets_without_leaking) {
	auto tree = ParseDialogueText(R"({\alpha&H20&\1c&H0000FF&}AB{\3c&H00FF00&}C{\rAlt}DE)");
	auto start = tree->Source().find("AB") + 1;
	auto grant = Access(tree, "1a", {.start = start, .length = tree->Source().size() - start - 1});
	for (auto& context : grant.targets) context.styles["Alt"].alpha[0] = 64;
	auto candidate = PreviewProperty(grant, grant.version, tree, "&H80&").candidate;
	for (auto const& context : grant.targets) {
		auto runs = Evaluate(candidate, context).runs;
		ASSERT_EQ(5u, runs.size());
		EXPECT_EQ(32, runs.front().alpha[0].number);
		for (size_t i : {1, 2, 3}) EXPECT_EQ(128, runs[i].alpha[0].number);
		EXPECT_EQ(64, runs.back().alpha[0].number);
		EXPECT_EQ(255, runs[1].attributes.colors[0].number);
		EXPECT_EQ(0xff00, runs[2].attributes.colors[2].number);
		EXPECT_EQ(32, runs[2].alpha[2].number);
	}
}

TEST(ass_semantics, property_rejects_unmodeled_overrides_and_rounded_switches) {
	auto tree = ParseDialogueText(R"(A\{\bord6}BC)");
	auto grant = Access(tree, "bord", {.start = tree->Source().find('B'), .length = 1});
	EXPECT_THROW(PreviewProperty(grant, grant.version, tree, "3"), TargetFailure);
	tree = ParseDialogueText(R"({\blur0\t(0,900,1,\blur4)}A\{\blur6}BC)");
	grant = Access(tree, "blur", tree->Blocks().back().span);
	grant.action = StaticAction::BlurTransform;
	EXPECT_THROW(PreviewBlurTransform(grant, grant.version, tree, "200,1000,2,8"), TargetFailure);
	tree = ParseDialogueText(R"({\r(Alt)}ABC)");
	grant = Access(tree, "bord", {.start = tree->Source().find('B'), .length = 1});
	for (auto& context : grant.targets) {
		context.styles["Alt"].border = 5;
		context.styles["(Alt)"].border = 8;
	}
	EXPECT_THROW(PreviewProperty(grant, grant.version, tree, "3"), TargetFailure);
	for (auto name : {"b", "i", "u", "s"}) {
		EXPECT_THROW(ParseAbsolute(name, "0.99999999999999999"), std::invalid_argument);
		tree = ParseDialogueText(std::string("{\\") + name + "0.99999999999999999}ABC");
		grant = Access(tree, name, {.start = tree->Source().find('B'), .length = 1});
		EXPECT_THROW(PreviewProperty(grant, grant.version, tree, "0"), std::invalid_argument);
	}
}

TEST(ass_semantics, static_property_grant_cannot_authorize_a_time_window) {
	auto tree = ParseDialogueText(R"({\blur0\t(100,900,1,\blur4)}ABC)");
	auto grant = Access(tree, "blur", tree->Blocks().back().span);
	EXPECT_THROW(PreviewBlurTransform(grant, grant.version, tree, "200,1000,2,8"), std::invalid_argument);
}

TEST(ass_semantics, property_blur_window_is_closed_over_one_transform) {
	auto tree = ParseDialogueText(R"({\blur0\t(100,900,1,\blur4)}ABC)");
	auto grant = Access(tree, "blur", tree->Blocks().back().span);
	grant.action = StaticAction::BlurTransform;
	auto edit = [&](std::string_view values) { return PreviewBlurTransform(grant, grant.version, tree, values); };
	auto candidate = edit("200,1000,2,8");
	EXPECT_EQ(R"({\blur0\t(200,1000,2,\blur8)}ABC)", candidate->Source());
	for (auto context : grant.targets) {
		for (auto [ms, expected] : std::initializer_list<std::pair<int, double>>{
			{199, 0}, {200, 0}, {201, 0.0000125}, {600, 2}, {999, 7.9800125}, {1000, 8}, {1001, 8}}) {
			context.relative_ms = ms;
			EXPECT_DOUBLE_EQ(expected, Evaluate(candidate, context).runs.at(0).blur.number.value());
		}
	}
	for (auto invalid : {"200,200,1,2", "0,3000,2,4", "1.9,900,2,4", "0,900,0,4", "0,900,2,4\\b1"})
		EXPECT_THROW(edit(invalid), std::invalid_argument) << invalid;
	grant.targets.back().duration_ms.reset();
	EXPECT_THROW(edit("200,1000,2,8"), TargetFailure);
	for (auto input : {R"({\blur0\t(0,900,1,\t(\blur4))}ABC)", R"({\blur0\t(0,900,1,\blur4)\t(\blur5)}ABC)"}) {
		tree = ParseDialogueText(input);
		grant = Access(tree, "blur", tree->Blocks().back().span);
		grant.action = StaticAction::BlurTransform;
		EXPECT_THROW(edit("200,1000,2,8"), std::invalid_argument);
	}
}

TEST(ass_semantics, property_values_are_strict_and_do_not_grant_scalar_writes) {
	auto tree = ParseDialogueText("A");
	for (auto [name, value] : std::initializer_list<std::pair<char const *, char const *>>{
		{"fn", "Arial\\i1"}, {"fn", "}"}, {"fs", "+2"}, {"fs", "0"}, {"b", "2"}, {"1c", "&HFF&"}, {"1a", "&H123&"}, {"blur", "101"}, {"ybord", "1px"}, {"fscx", "nan"}}) {
		auto grant = Access(tree, name, {.start = 0, .length = 1});
		EXPECT_THROW(PreviewProperty(grant, grant.version, tree, value), std::invalid_argument) << name;
		EXPECT_EQ(grant.name == "blur" || grant.name == "1a" || grant.name == "ybord", Lookup(name)->Writable());
	}
}

TEST(ass_semantics, family_candidates_check_every_context_against_its_own_original) {
	auto source = ParseDialogueText(ass_cases::StaticBorder);
	auto border = BorderAccess(source, BorderIntent::Both);
	auto xy = border.targets.front();
	xy.target = Target::VSFilter;
	xy.event.size = 70;
	border.targets.push_back(xy);
	auto output = OutputAccess(ParseDialogueText(R"({\blur120.00\bord3\xbord3}ABC)"));
	output.targets.push_back(xy);
	for (int order : {0, 1}) {
		SCOPED_TRACE(order);
		EXPECT_EQ(R"({\bord3\xbord3}ABC)", PreviewBorder(border, border.version, source, border.intent, 3).candidate->Source());
		auto copies = PreviewOutput(output, output.version, output.source, {.order = {OutputRank::Bytes}});
		ASSERT_FALSE(copies.empty());
		EXPECT_EQ(R"({\blur120\bord3}ABC)", copies.front().tree->Source());
		for (auto const& context : output.targets)
			EXPECT_EQ(context.target == Target::Libass ? 100 : 120, Evaluate(copies.front().tree, context).runs.front().blur.number);
		std::swap(border.targets.front(), border.targets.back());
		std::swap(output.targets.front(), output.targets.back());
	}
	for (auto target : {Target::VSFilterMod, Target::Unspecified, Target::Libass}) {
		border.targets.back().target = output.targets.back().target = target;
		EXPECT_THROW(PreviewBorder(border, border.version, source, border.intent, 3), std::invalid_argument);
		EXPECT_THROW(PreviewOutput(output, output.version, output.source, {}), std::invalid_argument);
	}
	border.targets = {xy};
	border.protected_fields |= field::BorderX;
	try {
		PreviewBorder(border, border.version, source, border.intent, 3);
		FAIL() << "protected axis was changed";
	}
	catch (TargetFailure const& failure) {
		EXPECT_EQ(Target::VSFilter, failure.target);
		EXPECT_EQ(field::BorderX, failure.field);
		EXPECT_EQ(5, failure.original);
		EXPECT_EQ(3, failure.candidate);
	}
	output.targets.back() = xy;
	output.targets.back().duration_ms = 0;
	EXPECT_THROW(PreviewOutput(output, output.version, output.source, {}), std::invalid_argument);
}

TEST(ass_semantics, vsfilter_markup_excludes_static_candidates_without_disabling_inspection) {
	auto position = ParseDialogueText(R"(<!--{\pos(80,80)}-->{\pos(500,300)}ABC)");
	auto border = ParseDialogueText(R"({\bord2\xbord5}<font outline-level="8">ABC</font>)");
	auto grant = BorderAccess(border, BorderIntent::Both);
	grant.targets.front().event.alignment = 7;
	auto xy = grant.targets.front();
	xy.target = Target::VSFilter;
	auto caret = position->Source().rfind("pos");
	EXPECT_TRUE(PreviewPosition(position, grant.targets.front(), caret));
	EXPECT_NO_THROW(PreviewBorder(grant, grant.version, border, grant.intent, 3));
	auto model = Evaluate(position, xy);
	EXPECT_TRUE(model.position);
	EXPECT_FALSE(PreviewPosition(model, caret));
	EXPECT_FALSE(PreviewPosition(position, xy, caret));
	grant.targets.push_back(xy);
	for (int count : {2, 1}) {
		SCOPED_TRACE(count);
		EXPECT_FALSE(PreviewPositions(position, grant.targets, caret));
		EXPECT_THROW(PreviewBorder(grant, grant.version, border, grant.intent, 3), TargetFailure);
		auto output = OutputAccess(border);
		output.targets = grant.targets;
		EXPECT_THROW(PreviewOutput(output, output.version, border, {}), TargetFailure);
		grant.targets.erase(grant.targets.begin());
	}
}

TEST(ass_semantics, position_refusal_identifies_context_and_model) {
	auto tree = ParseDialogueText(ass_cases::S03);
	Context context{.target = Target::VSFilter, .event = {.alignment = 7}, .styles_complete = true, .duration_ms = 2000};
	auto check = [&](char const *reason) {
		try {
			(void)PreviewPositions(tree, std::span{&context, 1}, tree->Source().rfind("pos"));
			FAIL() << reason;
		}
		catch (TargetFailure const& e) {
			EXPECT_EQ(context.target, e.target);
			EXPECT_STREQ(reason, e.what());
		}
	};
	context.effect = "Banner;10";
	check("nonempty_effect");
	context.effect.clear();
	context.duration_ms = 0;
	check("invalid_duration");
	context.duration_ms = 2000;
	context.styles_complete = false;
	check("incomplete_styles");
	context.styles_complete = true;
	context.event.alignment.reset();
	check("missing_style");
}

TEST(ass_semantics, position_candidates_require_every_selected_context) {
	auto tree = ParseDialogueText(ass_cases::S03);
	std::vector<Context> targets;
	for (auto target : LanguageTargets{}.Models())
		targets.push_back({.target = target, .event = {.alignment = 7}, .styles_complete = true, .duration_ms = 2000});
	auto preview = [&] { return PreviewPositions(tree, targets, tree->Source().rfind("pos")); };
	auto both = preview();
	ASSERT_TRUE(both);
	EXPECT_EQ(R"(A{\an7\pos(80,80)}B{\an3}C)", both->keep);
	EXPECT_EQ(R"(A{\an7\pos(500,300)}B{\an3}C)", both->adopt);
	std::swap(targets.front(), targets.back());
	EXPECT_EQ(both, preview());
	targets.back().event.alignment.reset();
	EXPECT_THROW(preview(), TargetFailure);
	targets.back().event.alignment = 7;
	targets.back().target = Target::VSFilterMod;
	EXPECT_THROW(preview(), TargetFailure);
	targets.clear();
	EXPECT_THROW(preview(), std::invalid_argument);
}

TEST(ass_semantics, output_multiple_runs_keep_inherited_channels_and_discard_only_dead_writes) {
	auto tree = ParseDialogueText(R"({\bord3.0\blur1\alpha&H40&\1a&H20&}甲{\xbord3\3c&H00ff00&\blur2\blur3.00}B{\rAlt\2c&Hff00aa&\4a&Hba&}C)");
	auto grant = OutputAccess(tree);
	grant.allowed = {.start = 0, .length = tree->Source().size()};
	grant.multiple_runs = true;
	grant.targets.front().styles["Alt"].border = 5;
	auto xy = grant.targets.front();
	xy.target = Target::VSFilter;
	grant.targets.push_back(xy);
	OutputOptions compact{.order = {OutputRank::Bytes, OutputRank::Editability}};
	auto preview = [&] { return PreviewOutput(grant, grant.version, grant.source, compact); };
	auto copies = preview();
	ASSERT_FALSE(copies.empty());
	EXPECT_EQ(R"({\bord3\blur1\alpha&H40&\1a&H20&}甲{\3c&H00FF00&\blur3}B{\rAlt\2c&HFF00AA&\4a&HBA&}C)", copies.front().tree->Source());
	EXPECT_TRUE(std::ranges::any_of(copies, [&](auto const& c) { return c.tree == tree; }));
	grant.source = copies.front().tree;
	grant.allowed.length = grant.source->Source().size();
	EXPECT_EQ(grant.source->Source(), preview().front().tree->Source());
	grant.targets.back().styles.clear();
	EXPECT_THROW(preview(), std::invalid_argument);
}

TEST(ass_semantics, output_shared_values_need_explicit_authority_and_stop_at_resets) {
	auto tree = ParseDialogueText(R"({\blur1.00}A{\blur1}B)");
	auto grant = OutputAccess(tree);
	grant.multiple_runs = true;
	grant.allowed.length = tree->Source().size();
	auto xy = grant.targets.front();
	xy.target = Target::VSFilter;
	grant.targets.push_back(xy);
	auto compact = [&] { return PreviewOutput(grant, grant.version, grant.source, {.order = {OutputRank::Bytes}}); };
	EXPECT_EQ(2U, compact().size());
	grant.reuse_static = true;
	auto copies = compact();
	ASSERT_EQ(4U, copies.size());
	for (auto expected : {R"({\blur1.00}A{\blur1}B)", R"({\blur1}A{\blur1}B)", R"({\blur1.00}A{}B)", R"({\blur1}A{}B)"})
		EXPECT_TRUE(std::ranges::any_of(copies, [&](auto const& copy) { return copy.tree->Source() == expected; }));
	EXPECT_EQ(R"({\blur1}A{}B)", copies.front().tree->Source());
	grant.protected_sources = field::Blur;
	EXPECT_EQ(tree, compact().front().tree);
	grant.protected_sources = 0;
	grant.source = ParseDialogueText(R"({\1c&H0000FF&\blur1\alpha&H40&}A{\c&H0000FF&\blur1\1a&H40&}B{\r\blur1\1a&H40&}C)");
	grant.allowed.length = grant.source->Source().size();
	auto best = compact().front().tree;
	EXPECT_EQ(R"({\1c&H0000FF&\blur1\alpha&H40&}A{}B{\r\blur1\1a&H40&}C)", best->Source());
	grant.source = best;
	grant.allowed.length = best->Source().size();
	EXPECT_EQ(best->Source(), compact().front().tree->Source());
}

TEST(ass_semantics, output_small_search_matches_independent_combinations) {
	auto tree = ParseDialogueText(R"({\bord3.0\3c&Hff0000&}A{\xbord3\blur1\blur2}B)");
	auto grant = OutputAccess(tree);
	grant.multiple_runs = true;
	grant.allowed.length = tree->Source().size();
	auto copies = PreviewOutput(grant, grant.version, tree, {});
	ASSERT_EQ(16u, copies.size());
	for (auto number : {"3", "3.0"})
		for (auto color : {"ff0000", "FF0000"})
			for (auto axis : {"", "\\xbord3"})
				for (auto blur : {"", "\\blur1"}) {
					auto expected = std::string("{\\bord") + number + "\\3c&H" + color + "&}A{" + axis + blur + "\\blur2}B";
					EXPECT_TRUE(std::ranges::any_of(copies, [&](auto const& c) { return c.tree->Source() == expected; })) << expected;
				}
}

TEST(ass_semantics, output_budget_checks_the_total_against_the_original) {
	auto tree = ParseDialogueText(R"({\blur0.25}A{\blur1.25}B)");
	auto grant = OutputAccess(tree);
	grant.multiple_runs = true;
	grant.allowed = {.start = 0, .length = tree->Source().size()};
	OutputOptions options{.order = {OutputRank::Bytes}};
	auto preview = [&] { return PreviewOutput(grant, grant.version, tree, options); };
	EXPECT_EQ(tree, preview().front().tree);
	grant.budget.limit = 0.3;
	EXPECT_THROW(preview(), std::invalid_argument);
	grant.budget.metric = OutputMetric::TotalBlurPixels;
	EXPECT_EQ(tree, preview().front().tree);
	grant.budget.limit = 0.5;
	auto copies = preview();
	EXPECT_EQ(R"({\blur0}A{\blur1}B)", copies.front().tree->Source());
	EXPECT_EQ(0.5, copies.front().error);
	grant.protected_sources = field::Blur;
	EXPECT_THROW(preview(), std::invalid_argument);
}

TEST(ass_semantics, output_composes_exact_rewrites_and_ranks_verified_copies) {
	auto source = ParseDialogueText(ass_cases::Optimize);
	auto grant = OutputAccess(source);
	auto preview = [&](OutputOptions const& options) { return PreviewOutput(grant, grant.version, source, options); };
	auto editable = preview({});
	ASSERT_FALSE(editable.empty());
	EXPECT_EQ(R"({\bord3\xbord3\blur0.5\c&H12ABEF&}ABC)", editable.front().tree->Source());
	OutputOptions compact{.order = {OutputRank::Bytes, OutputRank::Editability}};
	auto copies = preview(compact);
	ASSERT_GE(copies.size(), 3U);
	EXPECT_EQ(R"({\bord3\blur0.5\c&H12ABEF&}ABC)", copies.front().tree->Source());
	EXPECT_TRUE(std::ranges::any_of(copies, [&](auto const& c) { return c.tree == source; }));
	auto again = OutputAccess(copies.front().tree);
	EXPECT_EQ(1U, PreviewOutput(again, again.version, again.source, compact).size());
	grant.protected_sources = field::BorderX;
	EXPECT_EQ(R"({\bord8\bord3.00\xbord3.0\blur0.5\c&H12ABEF&}ABC)", preview(compact).front().tree->Source());
	grant.protected_sources = 0;
	grant.allowed = source->Tags().back().argument;
	EXPECT_EQ(R"({\bord8\bord3.00\xbord3.0\blur0.50\c&H12ABEF&}ABC)", preview(compact).front().tree->Source());
	grant = OutputAccess(source);
	grant.remove_unused = grant.simplify_axes = grant.normalize_colors = false;
	EXPECT_EQ(R"({\bord8\bord3\xbord3\blur0.5\c&H12abef&}ABC)", preview(compact).front().tree->Source());
	EXPECT_EQ(ass_cases::Optimize, source->Source());
}

TEST(ass_semantics, output_axis_simplification_uses_the_surviving_prefix) {
	OutputOptions compact{.order = {OutputRank::Bytes, OutputRank::Editability}};
	for (auto [input, expected] : {
		std::pair{R"({\bord3\xbord3\ybord3}ABC)", R"({\bord3}ABC)"},
		std::pair{R"({\blur1\blur2\bord3\xbord3\ybord3}ABC)", R"({\blur2\bord3}ABC)"},
		std::pair{R"({\bord1\bord3\xbord5\xbord3\ybord3}ABC)", R"({\bord3}ABC)"},
		std::pair{R"({\bord3\xbord5\ybord3}ABC)", R"({\bord3\xbord5}ABC)"},
		std::pair{R"({\bord3\xbord5\xbord3}ABC)", R"({\bord3}ABC)"},
		std::pair{R"({\bord9007199254740992\xbord9007199254740993}X)", R"({\bord9007199254740992\xbord9007199254740993}X)"}}) {
		SCOPED_TRACE(input);
		auto tree = ParseDialogueText(input);
		auto grant = OutputAccess(tree);
		auto copies = PreviewOutput(grant, grant.version, tree, compact);
		EXPECT_EQ(expected, copies.front().tree->Source());
		auto again = OutputAccess(copies.front().tree);
		EXPECT_EQ(copies.front().tree->Source(), PreviewOutput(again, again.version, again.source, compact).front().tree->Source());
	}
	auto tree = ParseDialogueText(R"({\bord3\xbord5\xbord3}ABC)");
	auto grant = OutputAccess(tree);
	grant.remove_unused = false;
	EXPECT_EQ(1U, PreviewOutput(grant, grant.version, tree, compact).size());
	EXPECT_THROW(PreviewOutput(grant, grant.version, tree, {.order = {OutputRank::Bytes, OutputRank::Bytes}}), std::invalid_argument);
}

TEST(ass_semantics, output_cost_requires_complete_comparable_measurements) {
	auto source = ParseDialogueText(ass_cases::Optimize);
	auto grant = OutputAccess(source);
	OutputOptions costs{.order = {OutputRank::MeasuredCost, OutputRank::Bytes}};
	auto preview = [&] { return PreviewOutput(grant, grant.version, source, costs); };
	EXPECT_THROW(preview(), std::invalid_argument);
	costs.measure = [&](Snapshot const& tree) -> std::optional<uint64_t> {
		if (tree == source) return {};
		return 1;
	};
	EXPECT_THROW(preview(), std::invalid_argument);
	int calls = 0;
	costs.measure = [&](Snapshot const& tree) { ++calls; return tree == source ? 1U : 9U; };
	auto ranked = preview();
	EXPECT_EQ(source, ranked.front().tree);
	EXPECT_EQ(ranked.size(), calls);
	grant.targets.push_back({.target = Target::VSFilterMod});
	EXPECT_THROW(preview(), std::invalid_argument);
	EXPECT_EQ(ranked.size(), calls);
}

TEST(ass_semantics, output_rejects_unknown_scope_and_preserves_partial_writes) {
	auto embedded = OutputAccess(ParseDialogueText(std::string(R"({\blur1.00}A)") + '\0' + "B"));
	EXPECT_THROW(PreviewOutput(embedded, embedded.version, embedded.source, {}), std::invalid_argument);
	for (auto raw : {R"({\bord2\vendor1}X)", R"({\bord2\rDefault}X)", R"({\bord2}X{\bord3}Y)", R"({\bord2\t(\bord3)}X)",
		R"({\bord2px}X)", R"({note}{\bord2}X)", R"({note\bord2}X)", R"({\c&H123&}X)", R"({\bord2}X{)", R"({\bord}X)"}) {
		SCOPED_TRACE(raw);
		auto tree = ParseDialogueText(raw);
		auto grant = OutputAccess(tree);
		EXPECT_THROW(PreviewOutput(grant, grant.version, tree, {}), std::invalid_argument);
	}
	auto source = ParseDialogueText(R"({\bord2\xbord5\1c&H010203&\c&H123456&}甲)");
	auto grant = OutputAccess(source);
	auto version = grant.version;
	++version.revision;
	EXPECT_THROW(PreviewOutput(grant, version, source, {}), std::invalid_argument);
	EXPECT_THROW(PreviewOutput(grant, grant.version, ParseDialogueText(source->Source()), {}), std::invalid_argument);
	EXPECT_EQ(R"({\bord2\xbord5\c&H123456&}甲)", PreviewOutput(grant, grant.version, source, {}).front().tree->Source());
	grant.allowed.length = std::string::npos;
	EXPECT_THROW(PreviewOutput(grant, grant.version, source, {}), std::invalid_argument);
}

TEST(ass_semantics, run_state_and_edits) {
	Context context{.target = Target::Libass};
	auto source = ParseDialogueText(R"({\bord2}A{\xbord5}BC)");
	auto original = Evaluate(source, context);
	ASSERT_EQ(2u, original.runs.size());
	EXPECT_EQ(2, original.runs[0].x.number);
	EXPECT_EQ(5, original.runs[1].x.number);
	EXPECT_EQ(1u, original.runs[1].x.source);
	EXPECT_EQ(0u, original.runs[1].y.source);
	StructuredEdit edit(source);
	edit.SetValue({.tree = source, .index = 0}, 3);
	auto changed = Evaluate(ParseDialogueText(edit.Apply()), context);
	ASSERT_EQ(2u, changed.runs.size());
	EXPECT_EQ(5, changed.runs[1].x.number);
	EXPECT_EQ(3, changed.runs[1].y.number);
	auto alpha = Evaluate(ParseDialogueText(ass_cases::O02), context);
	ASSERT_EQ(1u, alpha.runs.size());
	EXPECT_EQ(32, alpha.runs[0].alpha[0].number);
	EXPECT_EQ(1u, alpha.runs[0].alpha[0].source);
	for (int i = 1; i < 4; ++i) {
		EXPECT_EQ(128, alpha.runs[0].alpha[i].number);
		EXPECT_EQ(0u, alpha.runs[0].alpha[i].source);
	}
}
TEST(ass_semantics, line_wide_occupancy_and_repair) {
	auto source = ParseDialogueText(ass_cases::S03);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(source, {.target = target});
		ASSERT_EQ(3u, line.runs.size());
		EXPECT_EQ("A", source->Slice(line.runs.front().text));
		ASSERT_TRUE(line.position);
		EXPECT_EQ(80, line.position->x);
		EXPECT_EQ(80, line.position->y);
		EXPECT_EQ(1u, line.position->source);
		EXPECT_EQ(7, line.alignment.number);
		ASSERT_EQ(2u, line.issues.size());
		EXPECT_EQ("occupied_position", line.issues[1].code);
		EXPECT_EQ(source->Tags()[1].span, line.issues[1].related);
		auto preview = PreviewPosition(line, source->Tags()[3].span.start + 2);
		ASSERT_TRUE(preview);
		EXPECT_EQ(R"(A{\an7\pos(80,80)}B{\an3}C)", preview->keep);
		EXPECT_EQ(R"(A{\an7\pos(500,300)}B{\an3}C)", preview->adopt);
		EXPECT_EQ(ass_cases::S03, source->Source());
	}
	EXPECT_FALSE(Evaluate(source, {}).position);
	auto commented = ParseDialogueText(R"(A{\pos(80,80)}B{note}{\pos(500,300)}C)");
	auto styled = Evaluate(commented, {.target = Target::Libass, .event = {.alignment = 2}});
	auto preview = PreviewPosition(styled, commented->Source().rfind("pos"));
	ASSERT_TRUE(preview);
	EXPECT_EQ(R"(A{\pos(80,80)}B{note}{}C)", preview->keep);
	for (auto raw : {R"({\an7\an3junk\pos(1,2)\pos(3,4)}A)", R"({\pos(1)(2)\pos(3,4)}A)", R"({\vendor42\pos(1,2)\pos(3,4)}A)", R"({\move(1,2,3,4)\pos(1,2)\pos(3,4)}A)", R"({\pos(,2)\pos(3,4)}A)", R"({\pos(1,2)\pos(3,4)}A{\blur2)"}) {
		auto line = Evaluate(ParseDialogueText(raw), {.target = Target::Libass});
		EXPECT_FALSE(PreviewPosition(line, std::string_view(raw).rfind("pos")));
	}
}
TEST(ass_semantics, recovered_alignment_prefix_does_not_authorize_position_cleanup) {
	auto tree = ParseDialogueText(R"({\an5junk\pos(10,20)\pos(30,40)}ABC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.alignment = 7}});
		ASSERT_EQ(3u, line.operations.size());
		EXPECT_EQ(5, line.alignment.number);
		EXPECT_EQ(Binding::Compatible, line.operations.front().binding);
		EXPECT_FALSE(PreviewPosition(line, tree->Source().rfind("pos")));
	}
}

TEST(ass_semantics, invalid_arguments_and_occupancy_are_distinct) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto alignment = Evaluate(ParseDialogueText(ass_cases::E01), {.target = target});
		EXPECT_FALSE(alignment.alignment.number);
		EXPECT_EQ(0u, alignment.alignment.source);
		EXPECT_EQ("missing_style", alignment.alignment.reason);
		auto styled = Evaluate(alignment.tree, {.target = target, .event = {.alignment = 2}});
		EXPECT_EQ(2, styled.alignment.number);
		ASSERT_EQ(2u, styled.issues.size());
		EXPECT_EQ("occupied_alignment", styled.issues.back().code);
		for (auto raw : {ass_cases::E02, ass_cases::E04}) {
			auto line = Evaluate(ParseDialogueText(raw), {.target = target});
			ASSERT_TRUE(line.position) << raw;
			EXPECT_EQ(raw == ass_cases::E02 ? 320 : 0, line.position->x);
			EXPECT_EQ(raw == ass_cases::E02 ? 100 : 60, line.position->y);
			EXPECT_EQ(1u, line.position->source);
			EXPECT_FALSE(line.issues.empty());
			EXPECT_FALSE(PreviewPosition(line, line.tree->Source().rfind("pos")));
		}
	}
}

TEST(ass_semantics, ordered_writes_across_runs) {
	Context context{.target = Target::Libass, .relative_ms = 1000};
	auto border = Evaluate(ParseDialogueText(ass_cases::O04), context);
	ASSERT_EQ(2u, border.runs.size());
	EXPECT_EQ(7, border.runs[0].x.number);
	EXPECT_EQ(6, border.runs[1].x.number);
	auto font = Evaluate(ParseDialogueText(ass_cases::O05), context);
	EXPECT_TRUE(font.issues.empty());
	ASSERT_EQ(2u, font.runs.size());
	EXPECT_EQ(20, font.runs[0].font_size.number);
	EXPECT_EQ(50, font.runs[1].font_size.number);
	EXPECT_EQ(2u, font.runs[0].font_size.source);
	EXPECT_EQ(5u, font.runs[1].font_size.source);
}

TEST(ass_semantics, unresolved_reset_keeps_fixed_libass_channels_and_animation_inputs) {
	auto const tree = ParseDialogueText(R"({\frx30\fry45\fax1\fay1\be3\rOther}A{\t(0,1000,\frx60)}B)");
	Context context{.target = Target::Libass, .relative_ms = 500, .duration_ms = 1000};
	auto const line = Evaluate(tree, context);
	for (auto key : {field::RotateX, field::RotateY, field::ShearX, field::ShearY, field::Edge}) {
		auto const& property = line.runs.at(0).At(key);
		EXPECT_EQ(0, property.number);
		EXPECT_EQ(ValueState::Known, property.state);
		EXPECT_EQ(5U, property.source);
	}
	EXPECT_EQ("incomplete_style_table", line.runs.at(0).x.reason);
	EXPECT_EQ("incomplete_style_table", line.runs.at(0).attributes.angle_z.reason);
	EXPECT_EQ("incomplete_style_table", line.runs.at(0).blur.reason);
	EXPECT_EQ(30, line.runs.at(1).attributes.angle_x.number);
	context.unknown_styles.insert("Other");
	auto const ambiguous = Evaluate(tree, context);
	EXPECT_EQ(ValueState::Ambiguous, ambiguous.runs.at(0).x.state);
	EXPECT_EQ(30, ambiguous.runs.at(1).attributes.angle_x.number);
}

TEST(ass_semantics, reset_reasons_distinguish_missing_incomplete_and_ambiguous_styles) {
	auto const tree = ParseDialogueText(R"({\rOther}A{\bord7}B{\bord}C{\r}D)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2}};
		auto check_unknown = [&](ValueState state, std::string_view reason) {
			auto const result = Evaluate(tree, context);
			ASSERT_EQ(4U, result.runs.size());
			auto const& first = result.runs[0].x;
			EXPECT_EQ(state, first.state);
			EXPECT_FALSE(first.number);
			EXPECT_EQ(reason, first.reason);
			EXPECT_EQ(0U, first.source);
			ASSERT_EQ(1U, result.issues.size());
			EXPECT_EQ(reason, result.issues[0].code);
			EXPECT_EQ("context", result.issues[0].Category());
			EXPECT_EQ(7, result.runs[1].x.number);
			auto const& restored = result.runs[2].x;
			if (target == Target::Libass) {
				EXPECT_EQ(state, restored.state);
				EXPECT_EQ(reason, restored.reason);
				EXPECT_FALSE(restored.number);
			}
			else {
				EXPECT_EQ(2, restored.number);
			}
			EXPECT_EQ(2, result.runs[3].x.number);
		};
		check_unknown(ValueState::MissingContext, "incomplete_style_table");
		context.styles_complete = true;
		auto const missing = Evaluate(tree, context);
		EXPECT_EQ(2, missing.runs.front().x.number);
		EXPECT_EQ("missing_reset_fallback", missing.runs.front().x.reason);
		context.unknown_styles.insert("Other");
		check_unknown(ValueState::Ambiguous, "unknown_reset");
	}
}

TEST(ass_semantics, layout_classification_tracks_presence_separately_from_current_values) {
	Context xy{.target = Target::VSFilter, .event = {.size = 40}};
	auto const soft = Evaluate(ParseDialogueText(R"({\b1\fs40\r}A)"), xy);
	EXPECT_EQ(40, soft.runs.at(0).font_size.number);
	EXPECT_EQ(PositionLevel::Soft, soft.Layout().level);
	EXPECT_EQ(4U, soft.Layout().byte);
	auto const hard = Evaluate(ParseDialogueText(R"({\fs40\pos()\r}A)"), xy);
	EXPECT_FALSE(hard.position);
	EXPECT_EQ(PositionLevel::Hard, hard.Layout().level);
	EXPECT_EQ(6U, hard.Layout().byte);
	EXPECT_EQ(PositionLevel::None, Evaluate(ParseDialogueText(R"({\bord1\b1\r}A)"), xy).Layout().level);
	EXPECT_EQ(PositionLevel::Soft, Evaluate(ParseDialogueText(R"({\t(100,500,\fscx80)}A)"), xy).Layout().level);
	EXPECT_EQ(PositionLevel::Hard, Evaluate(ParseDialogueText(R"({\pfoo}A)"), xy).Layout().level);
	EXPECT_EQ(PositionLevel::None, Evaluate(ParseDialogueText("<k t=20>A"), xy).Layout().level);
	xy.effect = "scroll down;0;100;20";
	auto const scroll = Evaluate(ParseDialogueText("Text"), xy).Layout();
	EXPECT_EQ(PositionLevel::Hard, scroll.level);
	EXPECT_FALSE(scroll.byte);
	EXPECT_FALSE(Evaluate(ParseDialogueText("A"), {.target = Target::VSFilterMod}).Layout().level);
}

TEST(ass_semantics, layout_follows_vsfilter_modifier_consumption_despite_invalid_timing) {
	auto layout = [](std::string text) { return Evaluate(ParseDialogueText(std::move(text)), {.target = Target::VSFilter}).Layout(); };
	auto const tree = ParseDialogueText(R"({\t(bad,\fs50)}A)");
	ASSERT_FALSE(tree->Diagnostics().empty());
	EXPECT_EQ("invalid_transform", tree->Diagnostics().front().code);
	auto const facts = Evaluate(tree, {.target = Target::VSFilter}).Layout();
	EXPECT_EQ(PositionLevel::Soft, facts.level);
	EXPECT_EQ(8U, facts.byte);
	EXPECT_EQ(PositionLevel::Soft, layout(R"({\t(,bad,,2,3,\t(x,\fs50))}A)").level);
	EXPECT_EQ(PositionLevel::None, layout(R"({\unknown(bad,\fs50)}A)").level);
	EXPECT_EQ(PositionLevel::Hard, layout(R"({\t(bad,\pos(10,20))}A)").level);
	EXPECT_EQ(PositionLevel::None, layout(R"({\t(1,2,3,4,\fs50)}A)").level);
	EXPECT_EQ(PositionLevel::Soft, layout(R"({\t(1,2,3,4,\clip(0,0,5,5)\fs50)}A)").level);
}

TEST(ass_semantics, layout_preserves_hard_position_before_transform_depth_limit) {
	std::string nested;
	for (int i = 0; i < 32; ++i) {
		nested += R"(\t()";
	}
	nested += R"(\clip(0,0,5,5))";
	nested.append(32, ')');
	auto layout = [&](std::string const& prefix) {
		return Evaluate(ParseDialogueText("{" + prefix + nested + "}A"), {.target = Target::VSFilter}).Layout();
	};
	auto const hard = layout(R"(\pos(10,20))");
	EXPECT_EQ(PositionLevel::Hard, hard.level);
	EXPECT_EQ(1U, hard.byte);
	EXPECT_FALSE(layout(R"(\fs50)").level);
}

TEST(ass_semantics, selective_overrides_and_late_fade_follow_libass_source_boundaries) {
	auto layout = [](std::string text) { return Evaluate(ParseDialogueText(std::move(text)), {.target = Target::Libass}).Layout(); };
	EXPECT_EQ(PositionLevel::None, layout(R"({\fs40}A)").level);
	EXPECT_EQ(PositionLevel::Hard, layout(R"({\pos()}A)").level);
	EXPECT_EQ(PositionLevel::None, layout(R"(\{\pos(1,2)}A)").level);
	EXPECT_EQ(PositionLevel::Hard, layout(R"(\\{\pos(1,2)}A)").level);
	EXPECT_EQ(PositionLevel::None, layout(R"({\ pos(1,2)}A)").level);
	EXPECT_EQ(PositionLevel::Hard, layout(R"({\pfoo)").level);
	EXPECT_FALSE(layout(R"({\fad(100,0)}AB)").late_fade);
	EXPECT_TRUE(layout(R"(A{\fad(100,0)}B)").late_fade);
}

TEST(ass_semantics, reset_and_missing_context) {
	auto source = ParseDialogueText(ass_cases::R02);
	Context context{.target = Target::Libass, .event = {.border = 2}, .styles = {{"Alt", {.border = 5}}}};
	auto line = Evaluate(source, context);
	ASSERT_EQ(1u, line.runs.size());
	EXPECT_EQ(5, line.runs.front().x.number);
	context.target = Target::VSFilter;
	EXPECT_EQ(2, Evaluate(source, context).runs.at(0).x.number);
	context.target = Target::Libass;
	context.styles.clear();
	EXPECT_FALSE(Evaluate(source, context).runs.at(0).x.number);
	EXPECT_FALSE(Evaluate(source, {}).runs.at(0).x.number);
}
TEST(ass_semantics, target_scope_and_style_inheritance) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .event = {.border = 2, .size = 40}, .relative_ms = 500};
		auto line = Evaluate(ParseDialogueText(R"({\bord2\t(0,1000,\clip(0,0,1,1)\bord8)}X)"), context);
		EXPECT_EQ(8, line.runs.at(0).x.number);
		auto sizes = Evaluate(ParseDialogueText(R"({\fs+2}A{\fs-2}B{\r\t(0,1000,\fs80)}C{\fs}D)"), context);
		EXPECT_EQ(48, sizes.runs.at(0).font_size.number);
		ASSERT_TRUE(sizes.runs.at(1).font_size.number);
		EXPECT_NEAR(38.4, *sizes.runs.at(1).font_size.number, 1e-8);
		EXPECT_EQ(60, sizes.runs.at(2).font_size.number);
		EXPECT_EQ(40, sizes.runs.at(3).font_size.number);
	}
}
TEST(ass_semantics, source_chains_cursors_and_target_binding) {
	auto tree = ParseDialogueText(ass_cases::O12);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto result = Evaluate(tree, {.target = target, .event = {.scale_x = 100}, .relative_ms = 1000});
		auto mod = target == Target::VSFilterMod;
		EXPECT_EQ(mod, result.operations.at(2).transform.has_value());
		EXPECT_EQ(mod ? 150 : 200, result.runs.at(0).scale_x.number);
		EXPECT_EQ(0u, tree->Tags()[2].parent);
	}
	auto line = Evaluate(ParseDialogueText(R"({\k20\bord2\q2}A{\xbord4\kf30}B{\p1\pbo3\r}m 1 2{\p0\kt80\ko10\q}C)"), {.target = Target::Libass, .wrap = 1});
	ASSERT_EQ(4u, line.runs.size());
	EXPECT_EQ(2, line.runs[0].cursor.wrap.number);
	EXPECT_EQ(20, line.runs[1].cursor.karaoke_start);
	EXPECT_EQ(50, line.runs[1].cursor.karaoke_end);
	EXPECT_EQ(1, line.runs[2].cursor.drawing.number);
	EXPECT_EQ(3, line.runs[2].cursor.baseline.number);
	EXPECT_EQ(1, line.runs[3].cursor.wrap.number);
	EXPECT_EQ(90, line.runs[3].cursor.karaoke_end);
	EXPECT_EQ((std::vector<TextSpan>{line.runs[0].text, line.runs[1].text}), line.Affected(1).Spans());
	EXPECT_EQ(1u, line.writes.at(*line.runs[1].x.history).before.source);
}
TEST(ass_semantics, mod_blur_axes_interpolate_from_their_own_values) {
	auto tree = ParseDialogueText(R"({\blur4\xblur8\t(0,1000,\blur2)}A{\yblur-1}B{\xblur}C{\yblur8\r}D)");
	auto x = Lookup("xblur"), y = Lookup("yblur");
	ASSERT_NE(nullptr, x);
	ASSERT_NE(nullptr, y);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .relative_ms = 500});
		auto first = line.runs.at(0).text.start;
		if (target != Target::VSFilterMod) {
			EXPECT_EQ(3, line.runs.front().blur.number);
			EXPECT_TRUE(line.Affected(1).NoEffect());
			EXPECT_EQ(ValueState::Unsupported, line.Explain(first, y->writes)->value.state);
			continue;
		}
		auto scalar = line.Sample(first, field::Blur).value();
		EXPECT_EQ(ValueState::Ambiguous, scalar.value.state);
		EXPECT_EQ((std::vector<size_t>{3, 2, 1, 0}), scalar.inputs);
		auto horizontal = line.Sample(first, x->writes).value();
		auto vertical = line.Sample(first, y->writes).value();
		EXPECT_EQ(5, horizontal.value.number);
		EXPECT_EQ(3, vertical.value.number);
		EXPECT_EQ((std::vector<size_t>{3, 2, 1}), horizontal.inputs);
		EXPECT_EQ((std::vector<size_t>{3, 2, 0}), vertical.inputs);
		EXPECT_TRUE(line.Affected(1).time_dependent);
		EXPECT_EQ(5, line.runs.at(1).At(x->writes).number);
		EXPECT_EQ(0, line.runs.at(1).At(y->writes).number);
		EXPECT_EQ(0, line.runs.at(2).At(x->writes).number);
		EXPECT_EQ(0, line.runs.at(3).At(y->writes).number);
	}
}

TEST(ass_semantics, mod_run_properties_do_not_shadow_standard_prefixes) {
	auto tree = ParseDialogueText(R"({\fs60\frz60\t(0,1000,\fshp10\fsvp-20\frs60\z20)\ortho1}A{\r}B)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		bool mod = target == Target::VSFilterMod;
		auto line = Evaluate(tree, {.target = target, .event = {.size = 40, .attributes = {.angle_z = 0}}, .relative_ms = 500});
		auto const& run = line.runs.at(0);
		EXPECT_EQ(mod ? 60 : 15, run.font_size.number);
		EXPECT_EQ(mod ? 60 : 30, run.attributes.angle_z.number);
		for (auto const& [name, expected, node] : {std::tuple{"fshp", 5, 3u}, {"fsvp", -10, 4u}, {"frs", 30, 5u}, {"z", 10, 6u}, {"ortho", 1, 7u}}) {
			SCOPED_TRACE(name);
			auto def = Lookup(name);
			ASSERT_NE(nullptr, def);
			auto value = line.Sample(run.text.start, def->writes).value();
			if (!mod) {
				EXPECT_EQ(ValueState::Unsupported, value.value.state);
				if (node > 5) EXPECT_TRUE(line.Affected(node).NoEffect());
				continue;
			}
			EXPECT_EQ(expected, value.value.number);
			EXPECT_EQ(node, value.value.source);
			EXPECT_EQ(node != 7u, line.Affected(node).time_dependent);
			auto reset = line.Explain(line.runs.at(1).text.start, def->writes).value();
			EXPECT_EQ(0, reset.value.number);
			EXPECT_EQ((std::vector<size_t>{8}), reset.inputs);
		}
	}
}

TEST(ass_semantics, scale_and_size_readers_are_target_specific) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		bool mod = target == Target::VSFilterMod;
		Context context{.target = target, .event = {.size = 40, .scale_x = 100, .scale_y = 100}, .relative_ms = 500};
		auto line = Evaluate(ParseDialogueText(R"({\fs32.5\fscx99.5\fscy101.5}A{\fs40\fs+2.5}B{\fs40\t(0,1000,\fs+2.5)}C{\fsc150.5}D)"), context);
		EXPECT_EQ(mod ? 32 : 32.5, line.runs.at(0).font_size.number);
		EXPECT_EQ(mod ? 99 : 99.5, line.runs.at(0).scale_x.number);
		EXPECT_EQ(mod ? 101 : 101.5, line.runs.at(0).scale_y.number);
		EXPECT_EQ(mod ? 48 : 50, line.runs.at(1).font_size.number);
		EXPECT_EQ(mod ? 44 : 45, line.runs.at(2).font_size.number);
		EXPECT_EQ(mod ? 150.5 : 100, line.runs.at(3).scale_x.number);
		EXPECT_EQ(mod ? 150.5 : 100, line.runs.at(3).scale_y.number);
		auto fractions = Evaluate(ParseDialogueText(R"({\fs40\fs-2.5}A{\fs40\fs+.5\fscx.5\fscy99.999999999999999999}B)"), context);
		EXPECT_EQ(mod ? 32 : 30, fractions.runs.at(0).font_size.number);
		EXPECT_EQ(mod ? 40 : 42, fractions.runs.at(1).font_size.number);
		EXPECT_EQ(mod ? 0 : .5, fractions.runs.at(1).scale_x.number);
		EXPECT_EQ(mod ? 99 : 100, fractions.runs.at(1).scale_y.number);
		auto tree = ParseDialogueText(R"({\fscx80\fscy120\t(0,1000,\fsc160)}ABC)");
		auto scaled = Evaluate(tree, context);
		auto byte = scaled.runs.at(0).text.start;
		EXPECT_EQ(mod ? 120 : 100, scaled.runs.at(0).scale_x.number);
		EXPECT_EQ(mod ? 140 : 100, scaled.runs.at(0).scale_y.number);
		EXPECT_EQ(mod, scaled.Affected(2).time_dependent);
		EXPECT_EQ((mod ? std::vector<size_t>{3, 2, 0} : std::vector<size_t>{3, 2}), scaled.Explain(byte, field::ScaleX)->inputs);
		EXPECT_FALSE(tree->Tags().at(3).editable);
		context.relative_ms.reset();
		EXPECT_EQ(mod ? ValueState::MissingContext : ValueState::Known, Evaluate(tree, context).runs.at(0).scale_y.state);
		for (auto text : {R"({\fscx80\fscy120\t(0,1000,\fsc)}A)", R"({\fscx80\fscy120\t(0,1000,\fscx\fscy)}A)"}) {
			auto reset = Evaluate(ParseDialogueText(text), context);
			EXPECT_EQ(100, reset.runs.at(0).scale_x.number);
			EXPECT_EQ(100, reset.runs.at(0).scale_y.number);
			EXPECT_FALSE(reset.Affected(2).time_dependent);
		}
	}
}

TEST(ass_semantics, combined_scale_prefix_is_immediate_on_standard_targets) {
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .event = {.scale_x = 120, .scale_y = 95}};
		auto line = Evaluate(ParseDialogueText(R"({\fscx80\fscy70\t(1000,1500,\fscjunk)}A)"), context);
		EXPECT_EQ(120, line.runs.at(0).scale_x.number);
		EXPECT_EQ(95, line.runs.at(0).scale_y.number);
		EXPECT_FALSE(line.Affected(2).time_dependent);
		EXPECT_EQ(Binding::Compatible, line.operations.at(3).binding);
	}
}

TEST(ass_semantics, dialect_consumption_and_empty_slots) {
	auto tree = ParseDialogueText(R"({\fs60\rnd0\fsc150\pos(80,,100)\pos(1,2)}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.size = 40, .scale_x = 100, .scale_y = 100}, .styles_complete = true});
		auto mod = target == Target::VSFilterMod;
		EXPECT_EQ(mod ? 60 : 40, line.runs.at(0).font_size.number);
		EXPECT_EQ(mod ? 150 : 100, line.runs.at(0).scale_y.number);
		if (!mod) EXPECT_EQ("nd0", tree->Slice(line.operations.at(1).argument));
		ASSERT_TRUE(line.position);
		EXPECT_EQ(80, line.position->x);
		EXPECT_EQ(3u, tree->Tags().at(3).slots.size());
		EXPECT_EQ(2u, line.operations.at(3).parameters.size());
		EXPECT_FALSE(PreviewPosition(line, tree->Source().rfind("pos")));
	}
	auto nested = Evaluate(ParseDialogueText(R"({\bord4\t(\t(\fs90)\blur6)}A)"), {.target = Target::Libass, .relative_ms = 500, .duration_ms = 1000});
	EXPECT_EQ(4, nested.runs.at(0).x.number);
	EXPECT_FALSE(nested.runs.at(0).font_size.number);
	auto toggles = Evaluate(ParseDialogueText(R"({\i1\shad3\t(1000,1800,\b1\fs80)}A)"), {.target = Target::Libass, .event = {.size = 40}, .relative_ms = 0});
	EXPECT_TRUE(toggles.issues.empty());
	EXPECT_EQ(40, toggles.runs.at(0).font_size.number);
	EXPECT_EQ(1u, toggles.Affected(0).Spans().size());
	EXPECT_EQ(1u, toggles.Affected(3).Spans().size());
}
TEST(ass_semantics, mod_position_projection_has_unresolved_coverage_but_depth_is_static) {
	auto tree = ParseDialogueText(R"({\pos(0,120,0)}A)");
	Context context{.target = Target::VSFilterMod, .duration_ms = 2000,
		.play_width = 640, .play_height = 360, .storage_width = 640, .storage_height = 360};
	for (auto ms : {std::optional<int>{}, std::optional<int>{500}}) {
		context.relative_ms = ms;
		auto impact = Evaluate(tree, context).Affected(0);
		EXPECT_TRUE(impact.time_dependent);
		ASSERT_EQ(2u, impact.ranges.size());
		auto position = std::ranges::find(impact.ranges, field::Position, &ImpactRange::field);
		auto depth = std::ranges::find(impact.ranges, field::Depth, &ImpactRange::field);
		ASSERT_NE(impact.ranges.end(), position);
		ASSERT_NE(impact.ranges.end(), depth);
		EXPECT_EQ(ValueState::Unsupported, position->state);
		EXPECT_EQ(Coverage::Unresolved, position->coverage);
		EXPECT_EQ(ValueState::Known, depth->state);
		EXPECT_EQ(Coverage::Static, depth->coverage);
	}
}

TEST(ass_semantics, three_coordinate_position_reserves_mod_placement_and_sets_run_depth) {
	auto tree = ParseDialogueText(R"(A{\pos(160,120,10)\pos(320,100)}B{\r}C)");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_TRUE(line.position);
		EXPECT_EQ(320, line.position->x);
		EXPECT_EQ(1u, line.placement);
	}
	Context mod{.target = Target::VSFilterMod};
	auto line = Evaluate(tree, mod);
	EXPECT_EQ(0u, line.placement);
	EXPECT_FALSE(line.position);
	auto position = line.Explain(0, field::Position).value();
	EXPECT_EQ(ValueState::Unsupported, position.value.state);
	EXPECT_EQ("mod_position_projection", position.value.reason);
	EXPECT_EQ((std::array<double, 3>{160, 120, 10}), line.AuthoredPosition3D().value());
	EXPECT_FALSE(Evaluate(ParseDialogueText(R"({\pos(bad,120,10)}B)"), mod).AuthoredPosition3D());
	EXPECT_FALSE(Evaluate(ParseDialogueText(R"({\pos(160,120,10)\lua(opaque)}B)"), mod).AuthoredPosition3D());
	EXPECT_EQ((std::vector<size_t>{0}), position.inputs);
	EXPECT_TRUE(line.Affected(1).NoEffect());
	EXPECT_EQ(0, line.runs.at(0).At(field::Depth).number);
	EXPECT_EQ(10, line.runs.at(1).At(field::Depth).number);
	EXPECT_EQ(0u, line.runs.at(1).At(field::Depth).source);
	EXPECT_EQ(0, line.runs.at(2).At(field::Depth).number);
	auto occupied = Evaluate(ParseDialogueText(R"({\pos(160,120)\pos(320,100,10)}A)"), mod);
	ASSERT_TRUE(occupied.position);
	EXPECT_EQ(160, occupied.position->x);
	EXPECT_FALSE(occupied.AuthoredPosition3D());
	EXPECT_EQ(0, occupied.runs.front().At(field::Depth).number);
	EXPECT_TRUE(occupied.Affected(1).NoEffect());
}

TEST(ass_semantics, dialect_motion_uses_the_first_accepted_placement) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		bool mod = target == Target::VSFilterMod;
		auto mask = Evaluate(ParseDialogueText(R"({\movevc(80,80,400,80)\pos(320,100)}ABC)"), {.target = target, .relative_ms = 500, .duration_ms = 2000});
		ASSERT_TRUE(mask.position);
		EXPECT_EQ(mod ? 320 : 160, mask.position->x);
		EXPECT_EQ(mod ? 1u : 0u, mask.position->source);
		auto check = [&](std::string const& motion, int ms, double x, double y, bool linear = false, std::string_view id = {}) {
			SCOPED_TRACE(motion);
			auto tree = ParseDialogueText("{" + motion + R"(\pos(320,100)}A)");
			auto line = Evaluate(tree, {.target = target, .relative_ms = ms, .duration_ms = 2000});
			ASSERT_TRUE(line.position);
			if (mod && !id.empty()) {
				auto const& op = line.operations.at(0);
				ASSERT_EQ(Binding::Exact, op.binding);
				ASSERT_NE(nullptr, op.definition);
				EXPECT_EQ(id, std::string(op.definition->name) + "/" + std::to_string(op.parameters.size()));
			}
			EXPECT_NEAR(mod ? x : linear ? 240 : 320, line.position->x, 1e-9);
			EXPECT_NEAR(mod ? y : linear ? 240 : 100, line.position->y, 1e-9);
			EXPECT_EQ(mod || linear ? 0u : 1u, line.position->source);
			EXPECT_EQ(mod || linear, line.Affected(0).time_dependent && !line.Affected(0).ranges.empty());
			EXPECT_FALSE(tree->Tags().at(0).editable);
		};
		std::set<std::string_view> required{"moves3/6", "moves3/8", "moves4/8", "moves4/10", "mover/8", "mover/10"};
		for (auto const& sample : ass_cases::CurveFrames) {
			std::string_view id = sample.id;
			SCOPED_TRACE(id);
			ASSERT_EQ(1u, required.erase(id));
			ASSERT_NE(nullptr, sample.input);
			ASSERT_NE(nullptr, sample.mod);
			ASSERT_NE(nullptr, sample.standard);
			ASSERT_STRNE("", sample.mod);
			ASSERT_STRNE("", sample.standard);
			ASSERT_STRNE(sample.mod, sample.standard);
			ASSERT_STRNE(sample.input, sample.mod);
			ASSERT_STRNE(sample.input, sample.standard);
			auto y = id.starts_with("moves3") ? 160 : id.starts_with("moves4") ? 200 : 100;
			check(sample.input, sample.ms, 240, y, id == "moves3/6", id);
		}
		EXPECT_TRUE(required.empty());
		check(R"(\moves3(80,80,80,80,400,80,0,1000))", 1500, 80, 80);
		check(R"(\moves4(80,80,80,80,400,240,400,80,0,1000))", 1500, 80, 80);
	}
	auto tree = ParseDialogueText(R"({\moves3(80,80,240,240,400,80)\pos(320,100)}A)");
	auto missing = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	EXPECT_FALSE(missing.position);
	EXPECT_EQ(0u, missing.placement);
	EXPECT_EQ(ValueState::MissingContext, missing.Affected(0).state);
}

TEST(ass_semantics, radial_motion_scales_each_radius_before_interpolation) {
	Context context{.target = Target::VSFilterMod, .relative_ms = 500, .duration_ms = 2000,
		.play_width = 320, .play_height = 360, .storage_width = 640, .storage_height = 360};
	auto horizontal = ParseDialogueText(R"({\mover(80,80,80,80,0,0,40,40,0,1000)}A)");
	auto vertical = ParseDialogueText(R"({\mover(80,80,80,80,90,90,40,40)}A)");
	EXPECT_EQ(110, Evaluate(horizontal, context).position.value().x);
	EXPECT_NEAR(10, Evaluate(vertical, context).position.value().y, 1e-9);
	context.play_width = 640;
	context.play_height = 180;
	EXPECT_EQ(140, Evaluate(horizontal, context).position.value().x);
	EXPECT_NEAR(55, Evaluate(vertical, context).position.value().y, 1e-9);
	context.relative_ms = 1000;
	EXPECT_EQ(160, Evaluate(horizontal, context).position.value().x);
}

TEST(ass_semantics, motion_and_occupancy_are_not_transform_windows) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto anchor = [&](std::string const& times, int ms) {
			auto line = Evaluate(ParseDialogueText(R"({\move(80,20,400,40,)" + times + R"()\pos(1,2)}X)"), {.target = target, .relative_ms = ms, .duration_ms = 2000});
			return line.position ? line.position->x : -1.;
		};
		EXPECT_EQ(240, anchor("1500,500", 1000));
		EXPECT_EQ(80, anchor("1000,1000", 1000));
		EXPECT_EQ(400, anchor("1000,1000", 1001));
		auto invalid = Evaluate(ParseDialogueText(R"({\move(1,2,3)\pos(320,100)\fad(800)\fad(1000,0)}X)"), {.target = target});
		ASSERT_TRUE(invalid.position);
		EXPECT_EQ(320, invalid.position->x);
		EXPECT_EQ(3u, invalid.fade);
	}
}
TEST(ass_semantics, uncertain_scope_and_repair_guards) {
	Context context{.target = Target::Libass, .event = {.attributes = {.weight = 0, .italic = 0}}, .relative_ms = 500, .duration_ms = 2000};
	for (auto raw : {R"({\pos(1,2)\pos(bad,60)}A)", R"({\pos(1,2)\pos(8px,60)}A)"}) {
		auto line = Evaluate(ParseDialogueText(raw), context);
		EXPECT_FALSE(PreviewPosition(line, line.tree->Source().rfind("pos")));
	}
	auto empty = Evaluate(ParseDialogueText(R"({\bord4\fs40\t(0,,1000,\blur6)}A)"), context);
	EXPECT_EQ(4, empty.runs.at(0).x.number);
	EXPECT_EQ(40, empty.runs.at(0).font_size.number);
	EXPECT_EQ(3, empty.runs.at(0).blur.number);
	auto accelerated = Evaluate(ParseDialogueText(R"({\bord4\t(0,,1000,2,\blur8)}A)"), context);
	EXPECT_EQ(4, accelerated.runs.at(0).x.number);
	EXPECT_EQ(2, accelerated.runs.at(0).blur.number);
	auto origin = Evaluate(ParseDialogueText(R"({\fr20\t(\org(80,100))\org(160,100)}A)"), context);
	ASSERT_TRUE(origin.OriginPoint());
	EXPECT_EQ(80, origin.OriginPoint()->x);
	EXPECT_EQ(100, origin.OriginPoint()->y);
	EXPECT_EQ(2U, origin.origin);
	auto fade = Evaluate(ParseDialogueText(R"({\t(\fad(100,0))\fad(500,0)}A)"), context);
	EXPECT_FALSE(fade.fade);
	auto unresolved = Evaluate(ParseDialogueText(R"({\t(\t(\clip(1,2,3,4)))}A)"), context);
	EXPECT_FALSE(unresolved.RectangleClip());
	EXPECT_EQ(ValueState::MissingContext, unresolved.rectangle_clip.state);
	auto scoped = Evaluate(ParseDialogueText(R"(A{\fad(1000,0)\fs60}B{\r}C)"), context);
	EXPECT_EQ((std::vector<TextSpan>{scoped.runs.at(1).text, scoped.runs.at(2).text}), scoped.Affected(0).Spans());
	auto values = Evaluate(ParseDialogueText(R"({\i2\b5\shad-2}A{\xshad-2}B)"), context);
	auto const& first = values.runs.at(0).attributes;
	EXPECT_EQ(0, first.italic.number);
	EXPECT_EQ(0, first.weight.number);
	EXPECT_EQ(0, first.shadow_x.number);
	EXPECT_EQ(-2, values.runs.at(1).attributes.shadow_x.number);
}
TEST(ass_semantics, ordered_transforms_are_stateless) {
	auto first = ParseDialogueText(R"({\bord2\t(0,2000,\bord6)\t(0,2000,\bord10)}A)");
	auto reverse = ParseDialogueText(R"({\bord2\t(0,2000,\bord10)\t(0,2000,\bord6)}A)");
	Context context{.target = Target::Libass};
	auto at = [&](Snapshot const& tree, int time) {
		context.relative_ms = time;
		return Evaluate(tree, context).runs.at(0).x.number;
	};
	EXPECT_FALSE(Evaluate(first, context).runs.at(0).x.number);
	EXPECT_EQ(7, at(first, 1000));
	EXPECT_EQ(6, at(reverse, 1000));
	EXPECT_EQ(10, at(first, 2000));
	EXPECT_EQ(2, at(first, 0));
	EXPECT_EQ(7, at(first, 1000));
	auto accelerated = ParseDialogueText(R"({\bord2\t(2,\bord6)}A)");
	EXPECT_FALSE(at(accelerated, 1000));
	context.duration_ms = 2000;
	EXPECT_EQ(3, at(accelerated, 1000));
}
