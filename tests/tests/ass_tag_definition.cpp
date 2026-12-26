#include <gtest/gtest.h>
#include "../../src/ass/semantics.h"
#include "../../src/ass/structured_edit.h"
#include <algorithm>
#include <set>
#include "ass_language_cases.h"
#include <limits>
#include <tuple>

using namespace aegisub::ass;

TEST(ass_tag_definition, caret_units_and_dialect_signatures) {
	EXPECT_EQ("cs", Lookup("kt")->unit);
	EXPECT_FALSE(Lookup("movevc")->editor);
	auto tree = ParseDialogueText(R"({\movevc(1,2)\pos(1,2,3)}A)");
	for (auto target : LanguageTargets{.mod = true}.Models()) {
		auto ops = Bind(*tree, target);
		ASSERT_EQ(2U, ops.size());
		EXPECT_EQ(target == Target::VSFilterMod ? "movevc" : "move", ops[0].definition->name);
		EXPECT_EQ(target == Target::VSFilterMod, ValidArity(*ops[1].definition, 3, target));
	}
}

TEST(ass_tag_definition, alignment_prefixes_take_one_slot_after_alpha_dispatch) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.alignment = 7}};
		for (auto const& [tag, expected] : std::initializer_list<std::pair<std::string, int>>{
			{"anbad", 7}, {"abad", 7}, {"anbad(5)", 5}, {"abad(6)", 8}, {"an(,5)", 5},
			{"an(5)junk", 5}, {"an5(2)", 2}, {"alpha&H00&", 3}}) {
			SCOPED_TRACE(tag);
			auto tree = ParseDialogueText("{\\" + tag + "\\an3}ABC");
			auto line = Evaluate(tree, context);
			EXPECT_EQ(expected, line.alignment.number);
			bool const alpha = tag == "alpha&H00&";
			EXPECT_EQ(alpha ? 1u : 0u, line.alignment.source);
			ASSERT_EQ(2u, line.operations.size());
			if (tag == "an5(2)") EXPECT_EQ("2", tree->Slice(line.operations.front().argument));
			if (!alpha) {
				EXPECT_NE(Binding::Exact, line.operations.front().binding);
				EXPECT_TRUE(line.Affected(1).NoEffect());
			}
		}
	}
}

TEST(ass_tag_definition, legacy_alignment_recovers_the_first_slot_without_emitting_an10) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.alignment = 2}};
		for (std::string tag : {"a4", "a8", "a12", "an10", "a", "an"}) {
			SCOPED_TRACE(tag);
			auto line = Evaluate(ParseDialogueText("{\\" + tag + "\\an3}ABC"), context);
			EXPECT_EQ(tag == "a4" || tag == "a8" ? 7 : 2, line.alignment.number);
			EXPECT_EQ(0u, line.alignment.source);
			ASSERT_GE(line.issues.size(), 2u);
			EXPECT_EQ("invalid_alignment", line.issues.front().code);
			EXPECT_EQ("occupied_alignment", line.issues.back().code);
			EXPECT_TRUE(line.Affected(1).NoEffect());
		}
	}
}

TEST(ass_tag_definition, renderer_hex_prefixes_do_not_change_the_lexical_value) {
	auto tree = ParseDialogueText(R"({\c&HFF0000&\c&H&\1a&HCC&\1a&H&}A{\1c&h00FF00&\alpha&h78&}B)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.alpha = {64, 65, 66, 67}, .attributes = {.colors = {0xffffff}}}});
		ASSERT_EQ(2u, line.runs.size());
		auto const& first = line.runs[0];
		EXPECT_EQ(target == Target::Libass ? 0 : 0xffffff, first.At(field::Color1).number);
		EXPECT_EQ(target == Target::Libass ? 0 : 64, first.At(field::Alpha1).number);
		EXPECT_EQ(1u, first.At(field::Color1).source);
		EXPECT_EQ(3u, first.At(field::Alpha1).source);
		EXPECT_EQ(0, line.runs[1].At(field::Color1).number);
		for (auto key : {field::Alpha1, field::Alpha2, field::Alpha3, field::Alpha4})
			EXPECT_EQ(0, line.runs[1].At(key).number);
		EXPECT_EQ("&h78&", tree->Slice(line.operations.at(5).argument));
		EXPECT_EQ(120, tree->Tags().at(5).value.number);
		EXPECT_FALSE(line.issues.empty());
		auto timed = ParseDialogueText(R"({\1a&HCC&\t(0,1000,\1a&H&)}A)");
		auto sample = Evaluate(timed, {.target = target, .event = {.alpha = {64}}, .relative_ms = 500, .duration_ms = 2000});
		EXPECT_EQ(target == Target::Libass ? 102 : 64, sample.runs.at(0).At(field::Alpha1).number);
		EXPECT_EQ(target != Target::Libass, sample.Affected(0).NoEffect());
	}
}

TEST(ass_tag_definition, rectangular_clip_grid_rounds_endpoints_before_animation) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		bool xy = target == Target::VSFilter;
		auto negative = Evaluate(ParseDialogueText(R"({\clip(-1.8,-2,50,60)}X)"), {.target = target});
		EXPECT_EQ(-1, negative.RectangleClipGrid().value().coordinates[0]);
		EXPECT_EQ(xy ? -1 : -2, negative.RectangleClipGrid().value().coordinates[1]);
		auto huge = Evaluate(ParseDialogueText(R"({\clip(2147483648,0,50,60)}X)"), {.target = target});
		EXPECT_FALSE(huge.RectangleClipGrid());
		for (auto name : {"clip", "iclip"}) {
			std::string tag = std::string("\\") + name + "(100.8,90.8,160.8,120.8)";
			auto fixed = Evaluate(ParseDialogueText("{" + tag + "}X"), {.target = target});
			EXPECT_EQ(100.8, fixed.RectangleClip().value().coordinates[0]);
			auto rect = fixed.RectangleClipGrid().value();
			EXPECT_EQ(xy ? 101 : 100, rect.coordinates[0]);
			EXPECT_EQ(xy ? 91 : 90, rect.coordinates[1]);
			EXPECT_EQ(60, rect.coordinates[2] - rect.coordinates[0]);
			EXPECT_EQ(30, rect.coordinates[3] - rect.coordinates[1]);
			EXPECT_EQ(name[0] == 'i', rect.inverse);
			for (bool odd : {false, true}) {
				std::string start = odd ? "81,81,141,111" : "80,80,140,110";
				std::string text = "{\\clip(";
				text.append(start).append(")\\t(0,1000,").append(tag).append(")}X");
				auto tree = ParseDialogueText(text);
				EXPECT_FALSE(Evaluate(tree, {.target = target}).RectangleClipGrid());
				auto sample = Evaluate(tree, {.target = target, .relative_ms = 500, .duration_ms = 2000}).RectangleClipGrid().value();
				EXPECT_EQ(odd ? 81 : 80, Evaluate(tree, {.target = target, .relative_ms = 0, .duration_ms = 2000}).RectangleClipGrid().value().coordinates[0]);
				EXPECT_EQ(xy ? 101 : 100, Evaluate(tree, {.target = target, .relative_ms = 1000, .duration_ms = 2000}).RectangleClipGrid().value().coordinates[0]);
				EXPECT_EQ(xy && odd ? 91 : 90, sample.coordinates[0]);
				EXPECT_EQ(xy && odd ? 86 : 85, sample.coordinates[1]);
				EXPECT_EQ(2u, sample.source);
			}
		}
	}
}

TEST(ass_tag_definition, size_recovery_keeps_empty_resets_distinct_from_zero_endpoints) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.size = 40}, .relative_ms = 500, .duration_ms = 2000};
		for (auto const& [suffix, fixed, middle, malformed] : {
			std::tuple{"-10", 40, 30, false}, {"0", 40, 30, false}, {"", 40, 40, false},
			{"bad", 40, 30, true}, {"20px", 20, 40, true}, {"+bad", 60, 60, true}, {"+2px", 72, 66, true}}) {
			SCOPED_TRACE(suffix);
			for (bool animated : {false, true}) {
				std::string text = animated ? R"({\fs60\t(0,1000,\fs)" : R"({\fs60\fs)";
				text.append(suffix).append(animated ? ")}A" : "}A");
				auto line = Evaluate(ParseDialogueText(text), context);
				auto const& op = line.operations.back();
				ASSERT_NE(nullptr, op.definition);
				EXPECT_EQ("fs", op.definition->name);
				EXPECT_EQ(suffix, line.tree->Slice(op.argument));
				auto value = line.Sample(text.size() - 1, field::Size).value();
				EXPECT_EQ(animated ? middle : fixed, value.value.number);
				EXPECT_EQ(op.node, value.value.source);
				EXPECT_EQ(malformed, !line.issues.empty());
				if (malformed) EXPECT_EQ(line.tree->Tags()[op.node].span, line.issues.at(0).span);
				if (animated) EXPECT_EQ(*suffix != 0, !line.Affected(0).NoEffect());
			}
		}
	}
}

TEST(ass_tag_definition, switch_prefixes_distinguish_bad_input_from_empty_reset) {
	auto tree = ParseDialogueText(R"({\qbad\ibad\sbad\ubad\bbad}A\nB{\q2px\i1px\s1px\u1px\b1px}C\nD{\q\i\s\u\b}E\nF)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.attributes = {.weight = 1, .italic = 1, .underline = 1, .strike = 1}}, .wrap = 2});
		ASSERT_EQ(3u, line.runs.size());
		EXPECT_EQ("A B", line.Sample(line.runs[0].text.start, field::Wrap)->decoded_text);
		EXPECT_EQ("C\nD", line.Sample(line.runs[1].text.start, field::Wrap)->decoded_text);
		EXPECT_EQ("E\nF", line.Sample(line.runs[2].text.start, field::Wrap)->decoded_text);
		for (auto field : {field::Italic, field::Weight, field::Strike, field::Underline}) {
			EXPECT_EQ(0, line.runs[0].At(field).number);
			EXPECT_EQ(1, line.runs[1].At(field).number);
			EXPECT_EQ(1, line.runs[2].At(field).number);
		}
		EXPECT_EQ(1u, line.runs[0].attributes.italic.source);
		EXPECT_EQ("ibad", tree->Slice(tree->Tags().at(1).name));
		EXPECT_EQ("bad", tree->Slice(line.operations.at(1).argument));
		EXPECT_EQ(Binding::Compatible, line.operations.at(1).binding);
		EXPECT_FALSE(line.issues.empty());
	}
}

TEST(ass_tag_definition, unmatched_open_brace_keeps_literal_tail_and_prior_slots) {
	auto tree = ParseDialogueText(R"({\pos(80,80)\fs60}A{\fs20\pos(320,100))");
	ASSERT_EQ(BlockKind::Error, tree->Blocks().back().kind);
	ASSERT_EQ("missing_close_brace", tree->Diagnostics().back().code);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .wrap = 0});
		ASSERT_TRUE(line.position);
		EXPECT_EQ(80, line.position->x);
		ASSERT_EQ(2u, line.runs.size());
		auto const& tail = line.runs.back();
		EXPECT_EQ(60, tail.font_size.number);
		EXPECT_EQ(1u, tail.font_size.source);
		EXPECT_EQ(R"({\fs20\pos(320,100))", line.Sample(tail.text.start, field::Wrap)->decoded_text);
		EXPECT_EQ((std::vector<TextSpan>{line.runs[0].text, tail.text}), line.Affected(1).Spans());
		EXPECT_EQ(2u, line.operations.size());
		EXPECT_TRUE(line.damage);
	}
}

TEST(ass_tag_definition, bound_parameters_skip_empty_slots_and_keep_target_modifier_boundaries) {
	auto const tree = ParseDialogueText(R"({\move( , 10 , ,20,30, 40, )\t(0,100,\clip(1,2,3,4)\blur3)}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		auto const ops = Bind(*tree, target);
		ASSERT_GE(ops.size(), 2u);
		auto const& move = ops[0];
		EXPECT_EQ(Binding::Compatible, move.binding);
		ASSERT_EQ(4u, move.parameters.size());
		EXPECT_EQ("10", tree->Slice(move.parameters.front()));
		EXPECT_EQ("40", tree->Slice(move.parameters.back()));
		auto const& transform = ops[1];
		ASSERT_EQ(3u, transform.parameters.size());
		EXPECT_EQ(target == Target::VSFilterMod ? R"(\clip(1,2,3,4)\blur3)" : R"(\clip(1,2,3,4)",
				  tree->Slice(transform.parameters.back()));
	}
}

TEST(ass_tag_definition, common_overloads_have_model_and_frame_controls) {
	std::set<std::string_view> required{
		"t/1", "t/2", "t/3", "t/4", "move/4", "move/6", "fad/2", "fad/7", "fade/2", "fade/7",
		"clip/1", "clip/2", "clip/4", "iclip/1", "iclip/2", "iclip/4"};
	for (auto const& sample : ass_cases::OverloadFrames) {
		std::string_view id = sample.id;
		SCOPED_TRACE(id);
		ASSERT_EQ(1u, required.erase(id));
		ASSERT_NE(nullptr, sample.input);
		ASSERT_NE(nullptr, sample.reference);
		ASSERT_NE(nullptr, sample.negative);
		ASSERT_STRNE("", sample.reference);
		ASSERT_STRNE("", sample.negative);
		ASSERT_STRNE(sample.input, sample.reference);
		ASSERT_STRNE(sample.reference, sample.negative);
		auto tree = ParseDialogueText(sample.input);
		for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
			auto line = Evaluate(tree, {.target = target, .relative_ms = sample.ms, .duration_ms = 2000});
			auto const& op = line.operations.at(id.starts_with("t/") ? 1 : 0);
			ASSERT_NE(nullptr, op.definition);
			EXPECT_EQ(id.substr(0, id.find('/')), op.definition->name);
			EXPECT_EQ(static_cast<size_t>(id.back() - '0'), op.parameters.size());
			EXPECT_EQ(Binding::Exact, op.binding);
			EXPECT_FALSE(op.definition->Writable());
			EXPECT_FALSE(line.Affected(op.node).NoEffect());
			ASSERT_EQ(1u, line.runs.size());
			auto byte = line.runs.front().text.start;
			if (id.starts_with("t/")) {
				auto size = line.Sample(byte, field::Size).value();
				EXPECT_EQ(id == "t/3" ? 60 : 50, size.value.number);
				EXPECT_NE(size.inputs.end(), std::ranges::find(size.inputs, op.node));
			}
			else if (id.starts_with("move/")) {
				ASSERT_TRUE(line.position);
				EXPECT_EQ(id == "move/4" ? 160 : 240, line.position->x);
				EXPECT_EQ(80, line.position->y);
			}
			else if (id.starts_with("fad")) {
				auto fade = line.Sample(byte, field::Fade).value();
				EXPECT_EQ(id.ends_with("/2") ? 127 : 100, fade.value.number);
				EXPECT_EQ(op.node, fade.value.source);
			}
			else if (id.ends_with("/4")) {
				auto rect = line.RectangleClip().value();
				EXPECT_EQ(205, rect.coordinates[2]);
				EXPECT_EQ(id.starts_with('i'), rect.inverse);
			}
			else {
				auto path = line.VectorClip().value();
				EXPECT_EQ(id.ends_with("/2") ? 2 : 1, path.scale);
				EXPECT_EQ(id.starts_with('i'), path.inverse);
			}
		}
	}
	EXPECT_TRUE(required.empty());
}

TEST(ass_tag_definition, decoded_text_preserves_source_offsets_and_wrap_scope) {
	auto tree = ParseDialogueText("{\\q2}A\\nB\\hC\\N甲\tD\\}E{\\q0}F\\nG{\\p1}m 0 0 l 1 1");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_EQ(3u, line.runs.size());
		auto text = line.Sample(line.runs[0].text.start, field::Wrap).value();
		EXPECT_EQ("A\\nB\\hC\\N甲\tD\\}E", tree->Slice(text.text));
		EXPECT_EQ(target == Target::Libass ? "A\nB\xc2\xa0" "C\n甲 D}E" : "A\nB\xc2\xa0" "C\n甲\tD\\}E", text.decoded_text);
		EXPECT_EQ("F G", line.Sample(line.runs[1].text.start, field::Wrap)->decoded_text);
		EXPECT_FALSE(line.Sample(line.runs[2].text.start, field::Wrap)->decoded_text);
	}
	auto missing = Evaluate(ParseDialogueText(R"(A\nB)"), {.target = Target::Libass});
	EXPECT_FALSE(missing.Sample(0, field::Wrap)->decoded_text);
	auto braces = Evaluate(ParseDialogueText(R"(A\\{x\}B)"), {.target = Target::Libass, .wrap = 0});
	EXPECT_EQ(R"(A\{x}B)", braces.Sample(0, field::Wrap)->decoded_text);
}

TEST(ass_tag_definition, text_scanning_obeys_target_delimiters) {
	auto comment = ParseDialogueText(R"(<!--{\pos(80,80)}-->{\pos(500,300)}ABC)");
	auto escaped = ParseDialogueText(R"(A\{\bord6}BC)");
	auto twice = ParseDialogueText(R"(A\\{\bord6}BC)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2}};
		auto line = Evaluate(comment, context);
		ASSERT_TRUE(line.position);
		bool literal = target == Target::Libass;
		EXPECT_EQ(literal ? 80 : 500, line.position->x);
		EXPECT_EQ(literal ? 80 : 300, line.position->y);
		for (auto const& tree : {escaped, twice}) {
			auto parsed = Evaluate(tree, context);
			ASSERT_FALSE(parsed.runs.empty());
			EXPECT_EQ(literal ? 2 : 6, parsed.runs.back().x.number);
			EXPECT_EQ(literal ? 1u : 2u, parsed.runs.size());
			if (!literal) EXPECT_EQ("BC", parsed.tree->Slice(parsed.runs.back().text));
		}
	}
}

TEST(ass_tag_definition, inline_markup_keeps_target_specific_text_and_sources) {
	auto tree = ParseDialogueText(R"(<b>A<strong>B</strong>C</b><!--hide--><text>D</text><unknown>E)");
	auto literal = Evaluate(tree, {.target = Target::Libass});
	ASSERT_EQ(1u, literal.runs.size());
	EXPECT_EQ(tree->Source(), tree->Slice(literal.runs.front().text));
	EXPECT_FALSE(FindTag(tree, {}));
	for (auto target : {Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target, .event = {.attributes = {.weight = 0}}});
		std::string shown;
		for (auto const& run : line.runs) shown += tree->Slice(run.text);
		EXPECT_EQ("ABCD<unknown>E", shown);
		ASSERT_GE(line.runs.size(), 4u);
		EXPECT_EQ(1, line.runs[0].attributes.weight.number);
		EXPECT_EQ(1, line.runs[1].attributes.weight.number);
		auto close = line.Explain(line.runs[2].text.start, field::Weight).value();
		EXPECT_EQ(0, close.value.number);
		ASSERT_EQ(1u, close.inputs.size());
		EXPECT_EQ("</strong>", line.tree->Slice(line.tree->Tags().at(close.inputs.front()).span));
		EXPECT_EQ((std::vector<TextSpan>{line.runs[2].text}), line.Affected(close.inputs.front()).Spans());
		auto mixed = Evaluate(ParseDialogueText(R"(<EM><u><del>A</del></u></em>{\i1}B)"), {.target = target});
		EXPECT_EQ(1, mixed.runs.front().attributes.italic.number);
		EXPECT_EQ(1, mixed.runs.front().attributes.underline.number);
		EXPECT_EQ(1, mixed.runs.front().attributes.strike.number);
		EXPECT_EQ(1, mixed.runs.back().attributes.italic.number);
	}
}

TEST(ass_tag_definition, inline_colors_and_literal_edits) {
	auto tree = ParseDialogueText("X<font color=black outline-color=Red shadow-color=#123456>A</font>");
	EXPECT_TRUE(tree->Tags().empty());
	StructuredEdit edit(tree);
	edit.Prepend("blur", 2);
	EXPECT_EQ(R"({\blur2})" + tree->Source(), edit.Apply());
	for (auto target : {Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		ASSERT_EQ(2u, line.runs.size());
		auto const& colors = line.runs[1].attributes.colors;
		EXPECT_EQ(0, colors[0].number);
		EXPECT_EQ(0xff, colors[2].number);
		EXPECT_EQ(0x563412, colors[3].number);
		EXPECT_FALSE(FindTag(line.tree, {}));
	}
}

TEST(ass_tag_definition, inline_font_and_karaoke_use_renderer_units) {
	for (auto target : {Target::VSFilter, Target::VSFilterMod}) {
		auto tree = ParseDialogueText(R"({\fs40}<font size=-5 color=#000000 outline-level=6 face="Arial">A</font>B<k t=1000>C{\kf100}D)");
		auto line = Evaluate(tree, {.target = target, .event = {.border = 2, .size = 32, .family = "Tahoma"}, .relative_ms = 500});
		ASSERT_EQ(4u, line.runs.size());
		EXPECT_EQ(45, line.runs[0].font_size.number);
		EXPECT_EQ(0xffffff, line.runs[0].attributes.colors[0].number);
		EXPECT_EQ("arial", line.runs[0].font.family.get());
		EXPECT_EQ(32, line.runs[1].font_size.number);
		EXPECT_EQ("Tahoma", line.runs[1].font.family.get());
		EXPECT_EQ(6, line.runs[1].x.number);
		EXPECT_EQ(6, line.runs[1].y.number);
		EXPECT_EQ(0.5, line.Sample(line.runs[2].text.start, field::Karaoke)->value.number);
		EXPECT_EQ(100, line.runs[3].cursor.karaoke_start);
		EXPECT_EQ(200, line.runs[3].cursor.karaoke_end);
	}
}

TEST(ass_tag_definition, renderer_script_has_no_proven_time_coverage) {
	auto const opaque = [](ImpactRange const& range) {
		return range.state == ValueState::Unsupported && range.reason == "unsupported_renderer_script" &&
			range.coverage == Coverage::Unresolved;
	};
	struct Case { bool header; std::optional<int> time; };
	constexpr Case cases[] = {
		{.header = false, .time = {}}, {.header = false, .time = 500},
		{.header = true, .time = {}}, {.header = true, .time = 500},
	};
	for (auto [header, time] : cases) {
		auto const tree = ParseDialogueText(header ? R"({\fs20}A)" : R"({\lua(ass_core_size)}A)");
		auto const line = Evaluate(tree, {.target = Target::VSFilterMod, .renderer_script = header, .relative_ms = time});
		auto const impact = line.Affected(0);
		ASSERT_FALSE(impact.ranges.empty());
		EXPECT_TRUE(impact.time_dependent);
		EXPECT_TRUE(std::ranges::all_of(impact.ranges, opaque)) << header << ' ' << time.value_or(-1);
	}
}

TEST(ass_tag_definition, absolute_karaoke_restores_the_clock_after_an_opaque_call) {
	auto const tree = ParseDialogueText(R"({\lua(ass_core_size)}A{\kf20}B{\kt25\kf50}C)");
	auto const line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	auto const inherited = line.Sample(line.runs.at(1).text.start, field::Karaoke).value();
	EXPECT_EQ(ValueState::Unsupported, inherited.value.state);
	EXPECT_EQ("unsupported_renderer_script", inherited.value.reason);
	auto const restored = line.Sample(line.runs.at(2).text.start, field::Karaoke).value();
	EXPECT_EQ(ValueState::Known, restored.value.state);
	EXPECT_EQ(0.5, restored.value.number);
	EXPECT_EQ((std::vector<size_t>{3, 2}), restored.inputs);
}

TEST(ass_tag_definition, renderer_script_texture_dependency_survives_missing_context) {
	auto tree = ParseDialogueText(R"({\lua(f)}A{\1img(tile.png,1,1)}B)");
	auto check = [&](Evaluation const& line, size_t node, Coverage coverage) {
		auto const impact = line.Affected(node);
		auto const it = std::ranges::find_if(impact.ranges, [&](ImpactRange const& range) {
			return range.text == line.runs.at(1).text && range.field == field::Image1;
		});
		ASSERT_NE(it, impact.ranges.end());
		EXPECT_EQ(coverage, it->coverage);
	};
	auto const missing = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	auto const sample = missing.Sample(missing.runs.at(1).text.start, field::Image1).value();
	EXPECT_EQ("missing_image_context", sample.value.reason);
	EXPECT_EQ((std::vector<size_t>{1, 0}), sample.inputs);
	check(missing, 0, Coverage::Unresolved);
	check(missing, 1, Coverage::Unresolved);
	Context context{.target = Target::VSFilterMod, .relative_ms = 500};
	context.images.emplace_back("tile.png", true);
	auto const loaded = Evaluate(tree, context);
	EXPECT_EQ((std::vector<size_t>{1}), loaded.Sample(loaded.runs.at(1).text.start, field::Image1)->inputs);
	check(loaded, 1, Coverage::Static);
}

TEST(ass_tag_definition, renderer_script_clock_survives_overflow_until_absolute_start) {
	auto tree = ParseDialogueText(R"({\lua(f)}A{\kf214748365}B{\kf20}C{\kt25\kf50}D)");
	auto const line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	auto const script = line.Affected(0);
	std::vector<TextSpan> spans;
	for (auto const& range : script.ranges) {
		if (range.field != field::Karaoke) {
			continue;
		}
		spans.push_back(range.text);
		EXPECT_EQ(Coverage::Unresolved, range.coverage);
	}
	EXPECT_EQ((std::vector<TextSpan>{line.runs.at(0).text, line.runs.at(1).text, line.runs.at(2).text}), spans);
	auto const restored = line.Affected(4);
	ASSERT_EQ(1U, restored.ranges.size());
	EXPECT_EQ(Coverage::Point, restored.ranges.front().coverage);
}

TEST(ass_tag_definition, renderer_script_is_opaque_only_on_mod) {
	auto tree = ParseDialogueText(R"({\fs60}A{\lua(ass_core_absent_91265,1,2)}B{\fs20}C)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(tree, {.target = target});
		auto const& call = line.operations.at(1);
		EXPECT_EQ(60, line.runs.at(0).font_size.number);
		EXPECT_EQ(20, line.runs.at(2).font_size.number);
		if (target != Target::VSFilterMod) {
			EXPECT_EQ(Binding::Ignored, call.binding);
			EXPECT_TRUE(line.Affected(1).NoEffect());
			EXPECT_EQ(60, line.runs.at(1).font_size.number);
			continue;
		}
		EXPECT_EQ(Binding::Unsupported, call.binding);
		ASSERT_EQ(3u, call.parameters.size());
		EXPECT_EQ("ass_core_absent_91265", tree->Slice(call.parameters.front()));
		auto size = line.Sample(line.runs.at(1).text.start, field::Size).value();
		EXPECT_EQ(ValueState::Unsupported, size.value.state);
		EXPECT_EQ("unsupported_renderer_script", size.value.reason);
		EXPECT_EQ((std::vector<size_t>{1, 0}), size.inputs);
		EXPECT_FALSE(line.Affected(1).NoEffect());
		EXPECT_TRUE(line.uncertain_line & field::Position);
	}
}

TEST(ass_tag_definition, weighted_animation_precedes_integer_conversion) {
	auto edge = ParseDialogueText(R"({\be1\t(0,1000,\be6)}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = Evaluate(edge, {.target = target, .relative_ms = 700});
		EXPECT_DOUBLE_EQ(target == Target::VSFilter ? 4.5 : 4, line.runs.front().attributes.edge.number.value());
	}
	Context context{.target = Target::VSFilterMod, .relative_ms = 700, .video_ms = 700, .images = {{"tile.png", true}}};
	auto motion = Evaluate(ParseDialogueText(R"({\jitter(1,0,0,0,1000,12)\t(0,1000,\jitter(6,0,0,0,1000,12))}A)"), context);
	auto point = motion.Sample(motion.runs.front().text.start, field::Jitter).value();
	ASSERT_TRUE(point.jitter);
	EXPECT_EQ(35, point.jitter->limits[0]);
	EXPECT_EQ((std::array<double, 2>{-4.125, 0}), point.jitter_offset);
	auto image = Evaluate(ParseDialogueText(R"({\1img(tile.png,1,1)\t(0,1000,\1img(tile.png,11,11))}A)"), context);
	auto tile = image.Sample(image.runs.front().text.start, field::Image1).value();
	ASSERT_TRUE(tile.texture);
	EXPECT_EQ(7, tile.texture->x);
	EXPECT_EQ(7, tile.texture->y);
	auto unchanged = Evaluate(ParseDialogueText(R"({\1img(tile.png,3,6)\t(0,1000,\1img(tile.png,3,6))}A)"),
		{.target = Target::VSFilterMod, .relative_ms = 2, .images = {{"tile.png", true}}});
	auto fixed = unchanged.Sample(unchanged.runs.front().text.start, field::Image1).value();
	ASSERT_TRUE(fixed.texture);
	EXPECT_EQ(3, fixed.texture->x);
	EXPECT_EQ(6, fixed.texture->y);
	auto path = Evaluate(ParseDialogueText(R"({\rndx1\rnds1\t(0,1000,\rndx6\rndsB)}A)"), context);
	EXPECT_EQ(4.375, path.runs.front().At(field::RandomX).number);
	EXPECT_EQ(7, path.runs.front().At(field::RandomSeed).number);
}

TEST(ass_tag_definition, texture_forms_resolve_each_layer_only_in_mod) {
	for (unsigned i = 0; i < 4; ++i) {
		auto key = field::Image1 << i;
		for (bool offset : {false, true}) {
			std::string source = "{\\";
			source.append(std::to_string(i + 1)).append("img(tile.png").append(offset ? ",1,0)}A" : ")}A");
			auto tree = ParseDialogueText(source);
			for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
				auto line = Evaluate(tree, {.target = target, .images = {{"tile.png", true}}});
				auto const& op = line.operations.at(0);
				if (target != Target::VSFilterMod) {
					EXPECT_EQ(Binding::Ignored, op.binding);
					EXPECT_TRUE(line.Affected(0).NoEffect());
					continue;
				}
				ASSERT_EQ(Binding::Exact, op.binding);
				EXPECT_EQ(offset ? 3u : 1u, op.parameters.size());
				EXPECT_FALSE(op.definition->Writable());
				auto sample = line.Sample(line.runs.at(0).text.start, key).value();
				ASSERT_TRUE(sample.texture);
				EXPECT_EQ("tile.png", tree->Slice(sample.texture->filename));
				EXPECT_EQ(offset ? 1 : 0, sample.texture->x);
				EXPECT_EQ(0, sample.texture->y);
				EXPECT_EQ(0u, sample.value.source);
				EXPECT_FALSE(line.Affected(0).NoEffect());
			}
		}
	}
}

TEST(ass_tag_definition, texture_loading_respects_explicit_resource_context) {
	auto tree = ParseDialogueText(R"({\1img(tile.png,1,2)\t(0,1000,\1img(other.png,5,-2))}A{\1img(missing.png)}B{\1c&H00FF00&}C)");
	auto def = Lookup("1img");
	ASSERT_NE(nullptr, def);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(tree, {.target = target});
		EXPECT_TRUE(line.Affected(0).NoEffect());
	}
	auto line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	auto first = line.Sample(line.runs.front().text.start, def->writes).value();
	EXPECT_EQ(ValueState::MissingContext, first.value.state);
	EXPECT_EQ("missing_image_context", first.value.reason);
	auto known = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500, .images = {{"tile.png", true}, {"missing.png", false}}});
	for (auto i : {0u, 1u}) {
		auto image = known.Sample(known.runs.at(i).text.start, def->writes).value();
		ASSERT_TRUE(image.texture);
		EXPECT_EQ("tile.png", tree->Slice(image.texture->filename));
		EXPECT_EQ(3, image.texture->x);
		EXPECT_EQ(0, image.texture->y);
		EXPECT_EQ((std::vector<size_t>{2, 1, 0}), image.inputs);
	}
	EXPECT_EQ(0, known.runs.at(2).At(def->writes).number);
	auto layers = Evaluate(ParseDialogueText(R"({\4img(tile.png,2,4,90)\4img(missing.png,9,-1)}X{\4vc(&H000000&,&H000000&,&H000000&,&H000000&)}Y)"),
		{.target = Target::VSFilterMod, .images = {{"tile.png", true}, {"missing.png", false}}});
	auto fourth = layers.Sample(layers.runs.front().text.start, field::Image1 << 3).value();
	ASSERT_TRUE(fourth.texture);
	EXPECT_EQ(9, fourth.texture->x);
	EXPECT_EQ(-1, fourth.texture->y);
	EXPECT_EQ(0, layers.runs.at(1).At(field::Image1 << 3).number);
	EXPECT_EQ(0, line.runs.at(2).At(def->writes).number);
}

TEST(ass_tag_definition, ordinary_writes_update_active_gradient_channels) {
	auto tree = ParseDialogueText(R"({\1a&H40&\1vc(&H0000FF&,&H0000FF&,&H0000FF&,&H0000FF&)}A{\t(0,1000,\1c&H0000FF&)\1a&H80&}B{\1c&H00FF00&}C{\2c&H00FF00&}D)");
	auto line = Evaluate(tree, {.target = Target::VSFilterMod, .event = {.alpha = {0, 0, 0, 0}, .attributes = {.colors = {0, 0, 0, 0}}}, .relative_ms = 500});
	auto first = line.Sample(line.runs.at(0).text.start, field::GradientAlpha1).value();
	ASSERT_TRUE(first.gradient);
	EXPECT_EQ(64u, first.gradient->corners[0]);
	EXPECT_EQ((std::vector<size_t>{1, 0}), first.inputs);
	auto ms = line.runs.at(1).text.start;
	auto mixed = line.Sample(ms, field::GradientColor1).value();
	ASSERT_TRUE(mixed.gradient);
	EXPECT_EQ(0x7f007fu, mixed.gradient->corners[0]);
	EXPECT_EQ((std::vector<size_t>{3, 2, 1}), mixed.inputs);
	auto opacity = line.Sample(ms, field::GradientAlpha1).value();
	ASSERT_TRUE(opacity.gradient);
	EXPECT_EQ(128u, opacity.gradient->corners[0]);
	EXPECT_EQ(0, line.runs.at(2).At(field::GradientColor1).number);
	EXPECT_EQ(1, line.runs.at(2).At(field::GradientColor1 << 1).number);
	EXPECT_EQ(0, line.runs.at(3).At(field::GradientColor1 << 1).number);
}

TEST(ass_tag_definition, gradient_layers_keep_color_and_alpha_corners_separate) {
	for (unsigned i = 1; i <= 4; ++i) {
		auto channel = "\\" + std::to_string(i);
		auto color = Lookup(std::to_string(i) + "vc");
		auto alpha = Lookup(std::to_string(i) + "va");
		ASSERT_NE(nullptr, color);
		ASSERT_NE(nullptr, alpha);
		std::string source = "{";
		source += channel;
		source += "vc(&H0000FF&,&H00FF00&,&HFF0000&,&HFFFFFF&,9)";
		source += channel;
		source += "va(&H00&,&H40&,&H80&,&HFF&)}A{\\r}B";
		auto tree = ParseDialogueText(source);
		for (auto target : {Target::Libass, Target::VSFilter}) {
			auto plain = Evaluate(tree, {.target = target});
			EXPECT_EQ(Binding::Ignored, plain.operations.at(0).binding);
			EXPECT_EQ(Binding::Ignored, plain.operations.at(1).binding);
			EXPECT_TRUE(plain.Affected(0).NoEffect());
			EXPECT_TRUE(plain.Affected(1).NoEffect());
		}
		auto line = Evaluate(tree, {.target = Target::VSFilterMod});
		auto start = line.runs.front().text.start;
		auto colors = line.Sample(start, color->writes).value();
		auto alphas = line.Sample(start, alpha->writes).value();
		ASSERT_TRUE(colors.gradient);
		ASSERT_TRUE(alphas.gradient);
		EXPECT_EQ(0x0000ffu, colors.gradient->At(0, 1));
		EXPECT_EQ(0xff0000u, colors.gradient->At(0, 0));
		EXPECT_EQ(0x7f7f7fu, colors.gradient->At(0.5, 0.5));
		EXPECT_EQ(111u, alphas.gradient->At(0.5, 0.5));
		EXPECT_EQ(0u, colors.value.source);
		EXPECT_EQ(1u, alphas.value.source);
		EXPECT_EQ(0, line.runs.at(1).At(color->writes).number);
	}
}

TEST(ass_tag_definition, jitter_overloads_have_distinct_clock_and_seed_controls) {
	std::set<std::string_view> required{"jitter/4", "jitter/5", "jitter/6"};
	for (auto const& sample : ass_cases::JitterFrames) {
		std::string_view id = sample.id;
		ASSERT_EQ(1u, required.erase(id));
		ASSERT_NE(nullptr, sample.input);
		ASSERT_NE(nullptr, sample.reference);
		ASSERT_NE(nullptr, sample.negative);
		ASSERT_STRNE("", sample.reference);
		ASSERT_STRNE("", sample.negative);
		ASSERT_STRNE(sample.reference, sample.negative);
		ASSERT_STRNE(sample.input, sample.reference);
		ASSERT_STRNE(sample.input, sample.negative);
		auto tree = ParseDialogueText(sample.input);
		for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
			auto line = Evaluate(tree, {.target = target, .relative_ms = sample.ms, .video_ms = sample.ms});
			auto const& op = line.operations.back();
			if (target != Target::VSFilterMod) {
				EXPECT_EQ(Binding::Ignored, op.binding);
				EXPECT_TRUE(line.Affected(op.node).NoEffect());
				continue;
			}
			ASSERT_EQ(Binding::Exact, op.binding);
			ASSERT_NE(nullptr, op.definition);
			EXPECT_EQ("jitter", op.definition->name);
			EXPECT_TRUE(line.Affected(op.node).time_dependent);
			ASSERT_EQ(static_cast<size_t>(id.back() - '0'), op.parameters.size());
			EXPECT_FALSE(op.definition->Writable());
			auto point = line.Sample(line.runs.at(0).text.start, field::Jitter).value();
			ASSERT_TRUE(point.jitter);
			EXPECT_EQ(op.node, point.value.source);
			EXPECT_EQ(id == "jitter/4" ? 1 : 5000000, point.jitter->period);
			EXPECT_EQ(id == "jitter/6" ? 12 : 0, point.jitter->seed);
			EXPECT_EQ((id == "jitter/4" ? std::array{-1.75, -3.} : id == "jitter/5" ? std::array{5.625, -18.} : std::array{15.375, -5.125}), point.jitter_offset);
		}
	}
	EXPECT_TRUE(required.empty());
}

TEST(ass_tag_definition, jitter_uses_absolute_time_and_output_pixels) {
	auto def = Lookup("jitter");
	ASSERT_NE(nullptr, def);
	auto tree = ParseDialogueText(R"({\jitter(-10,20,-30,40,500,12)}A{\jitter(5,6,7,8)}B{\r}C)");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(tree, {.target = target});
		EXPECT_TRUE(line.Affected(0).NoEffect());
	}
	auto line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	auto point = line.Sample(line.runs.front().text.start, def->writes).value();
	EXPECT_EQ(ValueState::MissingContext, point.value.state);
	EXPECT_EQ("missing_video_time", point.value.reason);
	EXPECT_EQ(ValueState::MissingContext, line.Affected(0).state);
	for (auto const& [time, x, y] : {std::tuple{499, 4.625, 37.875}, {500, 15.375, -5.125}, {1000, -3.75, 22.}, {1500, 7., -20.875}}) {
		auto at = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500, .video_ms = time});
		auto sample = at.Sample(at.runs.front().text.start, def->writes).value();
		EXPECT_EQ((std::array<double, 2>{x, y}), sample.jitter_offset);
	}
	auto moving = Evaluate(ParseDialogueText(R"({\jitter(10,20,30,40,500,12)\t(0,1000,\jitter(30,40,50,60,1000,14))}A)"),
		{.target = Target::VSFilterMod, .relative_ms = 500, .video_ms = 1500});
	auto mid = moving.Sample(moving.runs.front().text.start, def->writes).value();
	ASSERT_TRUE(mid.jitter);
	EXPECT_EQ((std::array<int, 4>{160, 240, 320, 400}), mid.jitter->limits);
	EXPECT_EQ(7500000, mid.jitter->period);
	EXPECT_EQ(14, mid.jitter->seed);
	EXPECT_TRUE(line.Affected(0).time_dependent);
	EXPECT_EQ((std::vector<size_t>{1, 0}), line.Explain(line.runs.at(1).text.start, def->writes)->inputs);
	EXPECT_EQ(0, line.runs.at(2).At(def->writes).number);
}

TEST(ass_tag_definition, distortion_keeps_three_corner_pairs_and_reset_scope) {
	auto def = Lookup("distort");
	ASSERT_NE(nullptr, def);
	auto tree = ParseDialogueText(R"({\distort(2,0,2,1,0,1,9)\t(0,1000,\distort(1,0,1,1,0,1))}A{\distort()}B{\r}C)");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(tree, {.target = target});
		EXPECT_TRUE(line.Affected(0).NoEffect());
		EXPECT_EQ(ValueState::Unsupported, line.Sample(line.runs.front().text.start, def->writes)->value.state);
	}
	auto line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500});
	for (size_t index : {0u, 1u}) {
		auto point = line.Sample(line.runs.at(index).text.start, def->writes).value();
		EXPECT_EQ(1, point.value.number);
		ASSERT_TRUE(point.distortion);
		EXPECT_EQ((std::array<double, 6>{1.5, 0, 1.5, 1, 0, 1}), point.distortion->corners);
		EXPECT_EQ((std::vector<size_t>{2, 1, 0}), point.inputs);
	}
	EXPECT_TRUE(line.Affected(0).time_dependent);
	EXPECT_TRUE(line.Affected(3).NoEffect());
	EXPECT_EQ(0, line.runs.at(2).At(def->writes).number);
	auto trap = Evaluate(ParseDialogueText(R"({\distort(1,0,2,1,0,1)}A)"), {.target = Target::VSFilterMod});
	auto sample = trap.Sample(trap.runs.front().text.start, def->writes).value();
	ASSERT_TRUE(sample.distortion);
	EXPECT_EQ((std::array<double, 2>{0.75, 0.5}), sample.distortion->Map(0.5, 0.5));
	auto missing = Evaluate(tree, {.target = Target::VSFilterMod});
	EXPECT_EQ(ValueState::MissingContext, missing.runs.front().At(def->writes).state);
}

TEST(ass_tag_definition, blend_modes_override_immediately_only_on_mod) {
	auto tree = ParseDialogueText(R"({\b1\blendadd}A{\t(1000,1500,\blendmult)}B{\blend}C{\blend02}D{\blend002}E{\blendADD}F)");
	auto def = Lookup("blend");
	ASSERT_NE(nullptr, def);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto line = Evaluate(tree, {.target = target, .relative_ms = 500});
		EXPECT_EQ(0, line.runs.front().At(field::Weight).number);
		EXPECT_EQ(1u, line.runs.front().At(field::Weight).source);
		EXPECT_EQ(ValueState::Unsupported, line.Explain(line.runs.front().text.start, def->writes)->value.state);
	}
	auto line = Evaluate(tree, {.target = Target::VSFilterMod});
	EXPECT_EQ(1, line.runs.front().At(field::Weight).number);
	EXPECT_FALSE(line.Affected(3).time_dependent);
	size_t run = 0;
	for (int expected : {2, 4, 0, 2, 0, 0}) {
		auto sample = line.Sample(line.runs.at(run++).text.start, def->writes).value();
		EXPECT_EQ(expected, sample.value.number);
		EXPECT_TRUE(sample.value.source);
	}
}

TEST(ass_tag_definition, random_path_axes_and_seed_preserve_the_reset_prefix) {
	auto tree = ParseDialogueText(R"({\fs60\rnds10\rnd4\rndx1\t(0,1000,\rndx1.375\rnds13)}A{\rndy-1\rndz}B{\r}C)");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto reset = Evaluate(ParseDialogueText(R"({\fs60\rnds10}A)"),
			{.target = target, .event = {.size = 40}, .styles = {{"nds10", {.size = 24}}}});
		EXPECT_EQ(24, reset.runs.front().font_size.number);
	}
	auto line = Evaluate(tree, {.target = Target::VSFilterMod, .event = {.size = 40}, .relative_ms = 500});
	EXPECT_EQ(60, line.runs.front().font_size.number);
	for (auto const& [name, first, second, source] : {std::tuple{"rndx", 1.125, 1.125, 5u}, {"rndy", 4., -1., 2u}, {"rndz", 4., 0., 2u}, {"rnds", 17., 17., 6u}}) {
		SCOPED_TRACE(name);
		auto def = Lookup(name);
		ASSERT_NE(nullptr, def);
		auto value = line.Sample(line.runs.at(0).text.start, def->writes).value();
		EXPECT_EQ(first, value.value.number);
		EXPECT_EQ(source, value.value.source);
		EXPECT_TRUE(line.Affected(source).time_dependent);
		EXPECT_EQ(second, line.runs.at(1).At(def->writes).number);
		EXPECT_EQ(0, line.runs.at(2).At(def->writes).number);
	}
	auto hex = Evaluate(ParseDialogueText(R"({\rndsA\rndx1.24}A)"), {.target = Target::VSFilterMod});
	EXPECT_EQ(10, hex.runs.front().At(Lookup("rnds")->writes).number);
	EXPECT_EQ(1.125, hex.runs.front().At(Lookup("rndx")->writes).number);
}

TEST(ass_tag_definition, names_and_capabilities) {
	// Independent examples, never used to recognize or generate a tag.
	struct Sample {
		std::string_view name, argument;
		Fields field;
		std::optional<double> value;
		Shape shape = Shape::Scalar;
	};
	constexpr Sample samples[] = {
		{.name = "blur", .argument = "2", .field = field::Blur, .value = 2, .shape = Shape::Decimal},
		{.name = "bord", .argument = "5", .field = field::BorderX, .value = 5, .shape = Shape::Decimal},
		{.name = "alpha", .argument = "&H80&", .field = field::Alpha1, .value = 128, .shape = Shape::Alpha},
		{.name = "xbord", .argument = "6", .field = field::BorderX, .value = 6},
		{.name = "ybord", .argument = "4", .field = field::BorderY, .value = 4},
		{.name = "1a", .argument = "&H21&", .field = field::Alpha1, .value = 33},
		{.name = "2a", .argument = "&H22&", .field = field::Alpha2, .value = 34},
		{.name = "3a", .argument = "&H23&", .field = field::Alpha3, .value = 35},
		{.name = "4a", .argument = "&H24&", .field = field::Alpha4, .value = 36},
		{.name = "c", .argument = "&H112233&", .field = field::Color1, .value = 0x112233},
		{.name = "1c", .argument = "&H112233&", .field = field::Color1, .value = 0x112233},
		{.name = "2c", .argument = "&H112233&", .field = field::Color2, .value = 0x112233},
		{.name = "3c", .argument = "&H112233&", .field = field::Color3, .value = 0x112233},
		{.name = "4c", .argument = "&H112233&", .field = field::Color4, .value = 0x112233},
		{.name = "r", .argument = "Alt", .field = field::BorderY, .value = 5, .shape = Shape::String},
		{.name = "fn", .argument = "Arial", .field = field::Font, .value = {}, .shape = Shape::String},
		{.name = "fs", .argument = "40", .field = field::Size, .value = 40},
		{.name = "fe", .argument = "1", .field = field::Encoding, .value = 1},
		{.name = "b", .argument = "700", .field = field::Weight, .value = 700},
		{.name = "i", .argument = "1", .field = field::Italic, .value = 1},
		{.name = "u", .argument = "1", .field = field::Underline, .value = 1},
		{.name = "s", .argument = "1", .field = field::Strike, .value = 1},
		{.name = "be", .argument = "2", .field = field::Edge, .value = 2},
		{.name = "fsp", .argument = "3", .field = field::Spacing, .value = 3},
		{.name = "fscx", .argument = "150", .field = field::ScaleX, .value = 150},
		{.name = "fscy", .argument = "125", .field = field::ScaleY, .value = 125},
		{.name = "fsc", .argument = "", .field = field::ScaleX, .value = 100},
		{.name = "frx", .argument = "10", .field = field::RotateX, .value = 10},
		{.name = "fry", .argument = "20", .field = field::RotateY, .value = 20},
		{.name = "frz", .argument = "30", .field = field::RotateZ, .value = 30},
		{.name = "fr", .argument = "45", .field = field::RotateZ, .value = 45},
		{.name = "fax", .argument = ".5", .field = field::ShearX, .value = .5},
		{.name = "fay", .argument = "-.5", .field = field::ShearY, .value = -.5},
		{.name = "shad", .argument = "2", .field = field::ShadowX, .value = 2},
		{.name = "xshad", .argument = "-2", .field = field::ShadowX, .value = -2},
		{.name = "yshad", .argument = "3", .field = field::ShadowY, .value = 3},
		{.name = "k", .argument = "20", .field = field::Karaoke, .value = 20},
		{.name = "K", .argument = "30", .field = field::Karaoke, .value = 30},
		{.name = "ko", .argument = "40", .field = field::Karaoke, .value = 40},
		{.name = "kf", .argument = "50", .field = field::Karaoke, .value = 50},
		{.name = "kt", .argument = "80", .field = field::Karaoke, .value = 80},
		{.name = "p", .argument = "1", .field = field::Drawing, .value = 1},
		{.name = "pbo", .argument = "3", .field = field::Baseline, .value = 3},
		{.name = "q", .argument = "2", .field = field::Wrap, .value = 2},
		{.name = "an", .argument = "7", .field = field::Alignment, .value = 7},
		{.name = "a", .argument = "5", .field = field::Alignment, .value = 7},
		{.name = "t", .argument = R"((0,1000,\bord6))", .field = field::BorderX, .value = 4, .shape = Shape::Transform},
		{.name = "clip", .argument = "(0,0,16,80)", .field = field::Clip, .value = {}, .shape = Shape::Function},
		{.name = "iclip", .argument = "(0,0,16,80)", .field = field::Clip, .value = {}, .shape = Shape::Function},
		{.name = "pos", .argument = "(80,80)", .field = field::Position, .value = {}, .shape = Shape::Function},
		{.name = "move", .argument = "(0,80,160,80,0,1000)", .field = field::Position, .value = {}, .shape = Shape::Function},
		{.name = "org", .argument = "(80,80)", .field = field::Origin, .value = {}, .shape = Shape::Function},
		{.name = "fad", .argument = "(500,500)", .field = field::Fade, .value = {}, .shape = Shape::Function},
		{.name = "fade", .argument = "(255,0,255,0,500,1500,2000)", .field = field::Fade, .value = {}, .shape = Shape::Function},
	};
	std::set<std::string_view> classified;
	ASSERT_EQ(86U, Definitions().size());
	EXPECT_EQ(54, std::ranges::count_if(Definitions(), [](auto const& def) { return def.editor.has_value(); }));
	ASSERT_TRUE(classified.insert("lua").second);
	ASSERT_NE(nullptr, Lookup("lua"));
	EXPECT_FALSE(Lookup("lua")->Writable());
	EXPECT_FALSE(Lookup("lua")->automatic_fix);
	for (std::string_view name : {"1img", "2img", "3img", "4img"}) {
		ASSERT_TRUE(classified.insert(name).second);
		ASSERT_NE(nullptr, Lookup(name));
		EXPECT_EQ(name, Recognize(std::string(name) + "(file.png)").name);
		EXPECT_EQ(Shape::Function, Lookup(name)->shape);
		EXPECT_FALSE(Lookup(name)->Writable());
	}
	for (std::string_view name : {"1vc", "2vc", "3vc", "4vc", "1va", "2va", "3va", "4va"}) {
		ASSERT_TRUE(classified.insert(name).second);
		ASSERT_NE(nullptr, Lookup(name));
		EXPECT_EQ(name, Recognize(std::string(name) + "(1,2,3,4)").name);
		EXPECT_EQ(Shape::Function, Lookup(name)->shape);
		EXPECT_FALSE(Lookup(name)->Writable());
		EXPECT_THROW(ParseAbsolute(name, "1"), std::invalid_argument);
	}
	ASSERT_TRUE(classified.insert("jitter").second);
	ASSERT_NE(nullptr, Lookup("jitter"));
	EXPECT_EQ(Shape::Function, Lookup("jitter")->shape);
	EXPECT_FALSE(Lookup("jitter")->Writable());
	ASSERT_TRUE(classified.insert("distort").second);
	ASSERT_NE(nullptr, Lookup("distort"));
	EXPECT_EQ(Shape::Function, Lookup("distort")->shape);
	EXPECT_EQ("distort", Recognize("distort(1,0,1,1,0,1)").name);
	EXPECT_FALSE(Lookup("distort")->Writable());
	ASSERT_TRUE(classified.insert("blend").second);
	ASSERT_NE(nullptr, Lookup("blend"));
	EXPECT_EQ("blend", Recognize("blendadd").name);
	EXPECT_FALSE(Lookup("blend")->Writable());
	EXPECT_THROW(ParseAbsolute("blend", "add"), std::invalid_argument);
	for (std::string_view name : {"rnd", "rndx", "rndy", "rndz", "rnds"}) {
		SCOPED_TRACE(name);
		ASSERT_TRUE(classified.insert(name).second);
		auto def = Lookup(name);
		ASSERT_NE(nullptr, def);
		EXPECT_FALSE(def->Writable());
		EXPECT_FALSE(def->automatic_fix);
		EXPECT_THROW(ParseAbsolute(name, "1"), std::invalid_argument);
		auto tree = ParseDialogueText("{\\" + std::string(name) + "12}A");
		EXPECT_EQ(std::string(name) + "12", tree->Slice(tree->Tags().at(0).name));
		auto op = Bind(*tree, Target::VSFilterMod).at(0);
		EXPECT_EQ(def, op.definition);
		EXPECT_EQ("12", tree->Slice(op.argument));
	}
	for (std::string_view name : {"fshp", "fsvp", "frs", "z", "ortho", "xblur", "yblur"}) {
		SCOPED_TRACE(name);
		ASSERT_TRUE(classified.insert(name).second);
		auto def = Lookup(name);
		ASSERT_NE(nullptr, def);
		EXPECT_EQ(Shape::Scalar, def->shape);
		EXPECT_EQ(name, Recognize(std::string(name) + "12").name);
		EXPECT_FALSE(def->Writable());
		EXPECT_FALSE(def->automatic_fix);
		EXPECT_THROW(ParseAbsolute(name, "1"), std::invalid_argument);
	}
	for (std::string_view name : {"moves3", "moves4", "mover", "movevc"}) {
		SCOPED_TRACE(name);
		ASSERT_TRUE(classified.insert(name).second);
		auto def = Lookup(name);
		ASSERT_NE(nullptr, def);
		EXPECT_EQ(Shape::Function, def->shape);
		EXPECT_EQ(name == "movevc" ? field::Clip : field::Position, def->writes);
		EXPECT_FALSE(def->Writable());
		EXPECT_FALSE(def->automatic_fix);
		EXPECT_TRUE(Recognize(name).ambiguous);
		EXPECT_THROW(ParseAbsolute(name, "1"), std::invalid_argument);
	}
	for (auto const& sample : samples) {
		SCOPED_TRACE(sample.name);
		ASSERT_TRUE(classified.insert(sample.name).second);
		auto def = Lookup(sample.name);
		ASSERT_NE(nullptr, def);
		EXPECT_EQ(sample.shape, def->shape);
		EXPECT_FALSE(def->automatic_fix);
		auto command = std::string(sample.name) + std::string(sample.argument);
		EXPECT_EQ(sample.name, Recognize(command).name);
		EXPECT_EQ(def, RecognizeEditorPrefix(command));
		auto tree = ParseDialogueText("{\\" + command + "}A");
		ASSERT_FALSE(tree->Tags().empty());
		bool generate = ass_cases::WritableScalar(sample.name);
		EXPECT_EQ(generate, def->Writable());
		EXPECT_EQ(generate, tree->Tags()[0].editable);
		auto editable = std::ranges::find_if(ass_cases::Properties, [&](auto const& item) { return item.name == sample.name; });
		if (editable != std::end(ass_cases::Properties)) {
			EXPECT_EQ(editable->value, ParseAbsolute(sample.name, editable->value).argument);
			EXPECT_THROW(ParseAbsolute(sample.name, ""), std::invalid_argument);
		}
		else EXPECT_THROW(ParseAbsolute(sample.name, sample.argument), std::invalid_argument);
		auto formatted = FormatValue(sample.name, 9);
		ASSERT_EQ(generate, formatted.has_value());
		if (generate) {
			EXPECT_EQ(9, ParseValue(sample.name, *formatted).number);
			StructuredEdit edit(tree);
			edit.SetValue({.tree = tree, .index = 0}, 9);
			EXPECT_EQ("{\\" + std::string(sample.name) + (sample.argument.starts_with("&H") ? "&H09&" : "9") + "}A", edit.Apply());
		}
		for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
			SCOPED_TRACE(static_cast<int>(target));
			auto line = Evaluate(tree, {.target = target, .event = {.border = 2, .scale_x = 100, .scale_y = 100},
				.styles = {{"Alt", {.border = 5}}}, .relative_ms = 500, .duration_ms = 2000});
			auto const& op = line.operations.at(0);
			EXPECT_EQ(def, op.definition);
			EXPECT_EQ(Binding::Exact, op.binding);
			EXPECT_EQ(tree->Tags()[0].span, op.consumed);
			auto trace = line.Explain(line.runs.at(0).text.start, sample.field).value();
			EXPECT_EQ(ValueState::Known, trace.value.state);
			EXPECT_EQ(sample.value, trace.value.number);
			EXPECT_EQ(sample.shape == Shape::Transform ? 1U : 0U, trace.value.source);
			if (sample.field == field::Font) EXPECT_EQ("Arial", trace.value.family);
			if (sample.field == field::Position) EXPECT_EQ(80, trace.position.value().x);
			EXPECT_NE(trace.inputs.end(), std::ranges::find(trace.inputs, 0U));
			EXPECT_TRUE(std::ranges::any_of(line.Affected(0).ranges, [&](auto const& r) { return r.field == sample.field && r.state == ValueState::Known; }));
		}
		EXPECT_EQ(ValueState::MissingContext, Evaluate(tree, {}).Affected(0).state);
	}
	for (auto const& def : Definitions()) EXPECT_TRUE(classified.contains(def.name)) << def.name;
	EXPECT_EQ(nullptr, Lookup("Bord"));
	EXPECT_EQ("fn", Recognize("fnArial Black").name);
	EXPECT_EQ("r", Recognize("rAlt").name);
	EXPECT_EQ("vendor42", Recognize("vendor42").name);
	EXPECT_EQ("xbord", Recognize("xbord5").name);
	EXPECT_EQ("pbo", Recognize("pbo2").name);
	for (std::string_view sample : {ass_cases::E14, ass_cases::E15, ass_cases::E16}) {
		auto tag = Recognize(sample.substr(2));
		EXPECT_TRUE(tag.ambiguous);
		if (sample == ass_cases::E16) EXPECT_EQ(Lookup("moves3"), Lookup(tag.name));
		else EXPECT_EQ(nullptr, Lookup(tag.name));
	}
	EXPECT_EQ(ValueStatus::Opaque, ParseValue("fs", "5").status);
	EXPECT_FALSE(FormatValue("fs", 5));
}

TEST(ass_tag_definition, static_run_forms_restore_their_own_channels) {
	struct Row {
		std::string_view name, value;
		Fields field;
		double written, baseline;
	};
	constexpr Row rows[] = {
		{.name = "c", .value = "&H0000FF&", .field = field::Color1, .written = 255, .baseline = 1},
		{.name = "1c", .value = "&H0000FF&", .field = field::Color1, .written = 255, .baseline = 1},
		{.name = "2c", .value = "&H00FF00&", .field = field::Color2, .written = 65280, .baseline = 2},
		{.name = "3c", .value = "&HFF0000&", .field = field::Color3, .written = 16711680, .baseline = 3},
		{.name = "4c", .value = "&HFFFFFF&", .field = field::Color4, .written = 16777215, .baseline = 4},
		{.name = "alpha", .value = "&HFF&", .field = field::Alpha4, .written = 255, .baseline = 40},
		{.name = "1a", .value = "&H00&", .field = field::Alpha1, .written = 0, .baseline = 10},
		{.name = "2a", .value = "&HFF&", .field = field::Alpha2, .written = 255, .baseline = 20},
		{.name = "3a", .value = "&H0A&", .field = field::Alpha3, .written = 10, .baseline = 30},
		{.name = "4a", .value = "&H0F&", .field = field::Alpha4, .written = 15, .baseline = 40},
		{.name = "bord", .value = "0", .field = field::BorderY, .written = 0, .baseline = 2},
		{.name = "xbord", .value = "3", .field = field::BorderX, .written = 3, .baseline = 2},
		{.name = "ybord", .value = "4", .field = field::BorderY, .written = 4, .baseline = 2},
		{.name = "shad", .value = "3", .field = field::ShadowX, .written = 3, .baseline = 1},
		{.name = "xshad", .value = "-3", .field = field::ShadowX, .written = -3, .baseline = 1},
		{.name = "yshad", .value = "-4", .field = field::ShadowY, .written = -4, .baseline = 2},
		{.name = "blur", .value = "3.5", .field = field::Blur, .written = 3.5, .baseline = 0},
		{.name = "be", .value = "2", .field = field::Edge, .written = 2, .baseline = 0},
		{.name = "fs", .value = "50", .field = field::Size, .written = 50, .baseline = 40},
		{.name = "fe", .value = "128", .field = field::Encoding, .written = 128, .baseline = 1},
		{.name = "b", .value = "900", .field = field::Weight, .written = 900, .baseline = 0},
		{.name = "i", .value = "1", .field = field::Italic, .written = 1, .baseline = 0},
		{.name = "u", .value = "1", .field = field::Underline, .written = 1, .baseline = 0},
		{.name = "s", .value = "1", .field = field::Strike, .written = 1, .baseline = 0},
		{.name = "fsp", .value = "-2", .field = field::Spacing, .written = -2, .baseline = 1},
		{.name = "fscx", .value = "0", .field = field::ScaleX, .written = 0, .baseline = 90},
		{.name = "fscy", .value = "80", .field = field::ScaleY, .written = 80, .baseline = 110},
		{.name = "fr", .value = "-90", .field = field::RotateZ, .written = -90, .baseline = 12},
		{.name = "frz", .value = "360", .field = field::RotateZ, .written = 360, .baseline = 12},
		{.name = "frx", .value = "-25", .field = field::RotateX, .written = -25, .baseline = 0},
		{.name = "fry", .value = "30", .field = field::RotateY, .written = 30, .baseline = 0},
		{.name = "fax", .value = "-.5", .field = field::ShearX, .written = -.5, .baseline = 0},
		{.name = "fay", .value = ".25", .field = field::ShearY, .written = .25, .baseline = 0},
	};
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.border = 2, .size = 40, .scale_x = 90, .scale_y = 110,
			.alpha = {10, 20, 30, 40}, .attributes = {.encoding = 1, .weight = 0, .italic = 0, .underline = 0, .strike = 0,
				.spacing = 1, .angle_z = 12, .shadow_x = 1, .shadow_y = 2, .colors = {1, 2, 3, 4}}, .family = "Arial"}};
		for (auto const& row : rows) {
			SCOPED_TRACE(testing::Message() << row.name << " target=" << static_cast<int>(target));
			auto tag = "\\" + std::string(row.name);
			auto write = tag + std::string(row.value);
			std::string text = "{";
			text.append(write).append("}A{").append(tag).append("}B{").append(write).append(write).append("}C{\\r}D");
			auto line = Evaluate(ParseDialogueText(std::move(text)), context);
			ASSERT_EQ(4U, line.runs.size());
			EXPECT_EQ(row.written, line.runs[0].At(row.field).number);
			EXPECT_EQ(row.baseline, line.runs[1].At(row.field).number);
			EXPECT_TRUE(line.Affected(2).NoEffect());
			EXPECT_EQ(row.written, line.runs[2].At(row.field).number);
			EXPECT_EQ(3U, line.runs[2].At(row.field).source);
			EXPECT_EQ(row.baseline, line.runs[3].At(row.field).number);
			EXPECT_EQ(4U, line.runs[3].At(row.field).source);
		}
	}
}

TEST(ass_tag_definition, charset_in_transform_applies_before_the_window) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.attributes = {.encoding = 1}}, .relative_ms = 0, .duration_ms = 2000};
		auto const line = Evaluate(ParseDialogueText(R"({\t(1000,1500,\fe128)}A{\fe1}B)"), context);
		EXPECT_EQ(128, line.runs.at(0).attributes.encoding.number);
		EXPECT_EQ(1, line.runs.at(1).attributes.encoding.number);
		EXPECT_FALSE(line.Affected(0).time_dependent);
		EXPECT_FALSE(line.Affected(1).time_dependent);
	}
}

TEST(ass_tag_definition, excess_transform_arguments_do_not_apply_children) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.family = "@Arial"}, .relative_ms = 0, .duration_ms = 2000};
		auto const tree = ParseDialogueText(R"({\fe1\i0\p0\t(0,1,2,3,\fe128\i1\p1)}A)");
		auto const line = Evaluate(tree, context);
		auto const& run = line.runs.at(0);
		EXPECT_EQ(1, run.attributes.encoding.number);
		EXPECT_EQ(0, run.attributes.italic.number);
		EXPECT_EQ(0, run.cursor.drawing.number);
		EXPECT_EQ(true, HasVerticalText(tree, context));
	}
}

TEST(ass_tag_definition, transformed_position_and_alignment_take_the_first_slots) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		auto const line = Evaluate(ParseDialogueText(R"({\t(1000,1500,\an7\pos(100,100))\an3\pos(300,100)}A)"), context);
		ASSERT_TRUE(line.position);
		EXPECT_EQ(100, line.position->x);
		EXPECT_EQ(7, line.alignment.number);
		EXPECT_FALSE(line.Affected(0).time_dependent);
		auto const legacy = Evaluate(ParseDialogueText(R"({\t(1000,1500,\a5)\an3}A)"), context);
		EXPECT_EQ(7, legacy.alignment.number);
	}
}

TEST(ass_tag_definition, rejected_transform_resumes_standard_text_controls) {
	auto const *const body = R"(\p1\t(0,1,2,3,\pos(100,100)\p0))";
	TextControls controls;
	controls.Consume(body, true);
	EXPECT_EQ(0, controls.drawing);
	TextControls top_level;
	top_level.Consume(body, false);
	EXPECT_EQ(1, top_level.drawing);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(ParseDialogueText(std::string("{") + body + "}A"), {.target = target});
		EXPECT_EQ(target == Target::VSFilterMod ? 1 : 0, line.runs.at(0).cursor.drawing.number);
	}
}

TEST(ass_tag_definition, rejected_nested_transform_cannot_claim_siblings) {
	auto const tree = ParseDialogueText(R"({\t(1000,1500,\t(0,1,2,3,\i1)\pos(70,80))\pos(5,6)}A)");
	auto const line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = 500, .duration_ms = 2000});
	ASSERT_TRUE(line.position);
	EXPECT_EQ(70, line.position->x);
	EXPECT_EQ(80, line.position->y);
	EXPECT_EQ(Binding::Invalid, line.operations.at(1).binding);
	EXPECT_TRUE(line.Affected(1).ranges.empty());
}

TEST(ass_tag_definition, origin_after_transformed_move_is_readable) {
	auto const tree = ParseDialogueText(R"({\t(1000,1500,\move(100,100,120,120,0,1000)\org(70,80))}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, {.target = target, .relative_ms = 500, .duration_ms = 2000});
		ASSERT_TRUE(line.OriginPoint());
		EXPECT_EQ(70, line.OriginPoint()->x);
		EXPECT_EQ(80, line.OriginPoint()->y);
		EXPECT_FALSE(tree->Tags().at(2).editable);
	}
}

TEST(ass_tag_definition, ignored_motion_does_not_time_a_static_slot) {
	for (auto const *text : {R"({\t(1000,1500,\pos(90,80)\move(100,100,120,120,0,1000))}A)",
	                         R"({\t(1000,1500,\org(90,80)\org(100,100,120,120))}A)"}) {
		SCOPED_TRACE(text);
		auto const tree = ParseDialogueText(text);
		for (auto time : {std::optional<int>{}, std::optional{500}}) {
			auto const line = Evaluate(tree, {.target = Target::VSFilterMod, .relative_ms = time, .duration_ms = 2000});
			auto const parent = line.Affected(0);
			EXPECT_FALSE(parent.time_dependent);
			ASSERT_EQ(1U, parent.ranges.size());
			EXPECT_EQ(Coverage::Static, parent.ranges.front().coverage);
			EXPECT_TRUE(line.Affected(2).ranges.empty());
		}
	}
}

TEST(ass_tag_definition, transformed_motion_uses_its_own_clock) {
	auto const tree = ParseDialogueText(R"({\t(1000,1500,\move(100,100,120,120))\pos(300,100)}A)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, {.target = target, .relative_ms = 500, .duration_ms = 2000});
		ASSERT_TRUE(line.position);
		EXPECT_EQ(105, line.position->x);
		EXPECT_TRUE(line.Affected(0).time_dependent);
		EXPECT_TRUE(line.Affected(1).time_dependent);
	}
}

TEST(ass_tag_definition, transformed_origin_uses_the_target_arity) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		auto const fixed = Evaluate(ParseDialogueText(R"({\t(1000,1500,\org(100,100))\org(300,100)}A)"), context);
		ASSERT_TRUE(fixed.OriginPoint());
		EXPECT_EQ(100, fixed.OriginPoint()->x);
		EXPECT_FALSE(fixed.Affected(0).time_dependent);
	}
}

TEST(ass_tag_definition, transformed_moving_origin_keeps_its_own_clock) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .relative_ms = 500, .duration_ms = 2000};
		auto const moving = Evaluate(ParseDialogueText(R"({\t(1000,1500,\org(100,100,200,100))\org(300,100)}A)"), context);
		ASSERT_TRUE(moving.OriginPoint());
		EXPECT_EQ(target == Target::VSFilterMod ? 125 : 300, moving.OriginPoint()->x);
		EXPECT_EQ(target == Target::VSFilterMod, moving.Affected(0).time_dependent);
	}
}

TEST(ass_tag_definition, excess_transform_arguments_leave_placement_slots_free) {
	auto const *const text = R"({\t(0,1,2,3,\pos(100,100))\pos(300,100)}A)";
	auto const placement = ReadSourcePlacement(text);
	ASSERT_TRUE(placement.start);
	EXPECT_EQ(300, placement.start->x);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(ParseDialogueText(text), {.target = target});
		ASSERT_TRUE(line.position);
		EXPECT_EQ(300, line.position->x);
		EXPECT_EQ(Binding::Invalid, line.operations.front().binding);
	}
}

TEST(ass_tag_definition, excess_transform_keeps_target_specific_tail) {
	auto const tree = ParseDialogueText(R"({\t(0,1,2,3,\pos(100,100)\an7)\an3\pos(300,100)}A)");
	ASSERT_FALSE(tree->Diagnostics().empty());
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const line = Evaluate(tree, {.target = target});
		ASSERT_TRUE(line.position);
		EXPECT_EQ(300, line.position->x);
		EXPECT_EQ(target == Target::VSFilterMod ? 3 : 7, line.alignment.number);
		EXPECT_EQ(Binding::Invalid, line.operations.front().binding);
	}
}

TEST(ass_tag_definition, transform_controls_apply_without_waiting_for_the_clock) {
	auto const tree = ParseDialogueText(R"({\t(1000,1500,\i1\u1\s1\q2\pbo12\p1)}m 0 0 l 10 10)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		Context context{.target = target, .event = {.family = "@Arial"}, .wrap = 0, .relative_ms = 0, .duration_ms = 2000};
		auto const line = Evaluate(tree, context);
		auto const& run = line.runs.at(0);
		EXPECT_EQ(std::make_tuple(1, 1, 1),
		          std::tie(run.attributes.italic.number, run.attributes.underline.number, run.attributes.strike.number));
		EXPECT_EQ(std::make_tuple(2, 12, 1),
		          std::tie(run.cursor.wrap.number, run.cursor.baseline.number, run.cursor.drawing.number));
		EXPECT_FALSE(line.Affected(0).time_dependent);
		EXPECT_EQ(false, HasVerticalText(tree, context));
	}
}

TEST(ass_tag_definition, transformed_drawing_controls_inline_text) {
	auto const restored = ParseDialogueText(R"({\p1\t(1000,1500,\p0)}<font face="@Arial">A</font>)");
	auto const direct = ParseDialogueText(R"({\p1\p0}<font face="@Arial">A</font>)");
	auto const hidden = ParseDialogueText(R"({\t(1000,1500,\p1)}<font face="@Arial">m 0 0 l 10 10)");
	auto const carried = ParseDialogueText(R"({\p1}<font face="@Arial">{\p0}B)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.family = "Arial"}, .duration_ms = 2000};
		for (auto time : {std::optional<int>{}, std::optional{0}, std::optional{1250}}) {
			context.relative_ms = time;
			EXPECT_EQ(target != Target::Libass, HasVerticalText(direct, context));
			EXPECT_EQ(target != Target::Libass, HasVerticalText(restored, context));
			EXPECT_EQ(false, HasVerticalText(hidden, context));
			EXPECT_EQ(target != Target::Libass, HasVerticalText(carried, context));
		}
	}
	EXPECT_EQ(BlockKind::Drawing, restored->Blocks().back().kind);
}

TEST(ass_tag_definition, mixed_transform_coverage_is_per_field) {
	auto const tree = ParseDialogueText(R"({\t(1000,1500,\p1\blur4)}m 0 0 l 10 10)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .duration_ms = 2000};
		for (auto time : {std::optional<int>{}, std::optional{0}, std::optional{1250}}) {
			context.relative_ms = time;
			auto const line = Evaluate(tree, context);
			auto const parent = line.Affected(0);
			EXPECT_TRUE(parent.time_dependent);
			auto check = [](Impact const& impact, Fields key, Coverage expected) {
				auto const range = std::ranges::find(impact.ranges, key, &ImpactRange::field);
				ASSERT_NE(impact.ranges.end(), range);
				EXPECT_EQ(expected, range->coverage);
			};
			check(parent, field::Drawing, Coverage::Static);
			check(line.Affected(1), field::Drawing, Coverage::Static);
			auto const child = line.Affected(2);
			EXPECT_TRUE(child.time_dependent);
			if (time == 0) {
				// At zero progress the old blur is still the sole input.
				EXPECT_TRUE(child.ranges.empty());
				EXPECT_EQ(1U, parent.ranges.size());
				continue;
			}
			auto const blur = time ? Coverage::Point : Coverage::Unresolved;
			check(parent, field::Blur, blur);
			check(child, field::Blur, blur);
		}
		auto const nested = Evaluate(ParseDialogueText(R"({\t(\t(\p1\blur4))}m 0 0 l 10 10)"), context);
		for (auto node : {0U, 1U}) {
			auto const impact = nested.Affected(node);
			EXPECT_TRUE(impact.time_dependent);
			EXPECT_TRUE(std::ranges::any_of(impact.ranges, [](auto const& range) {
				return range.field == field::Drawing && range.coverage == Coverage::Static;
			}));
		}
	}
}

TEST(ass_tag_definition, timed_blur_does_not_animate_drawing_mode) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		Context context{.target = target, .event = {.family = "@Arial"}, .relative_ms = 0, .duration_ms = 2000};
		auto const text = ParseDialogueText(R"({\t(1000,1500,\p1\blur4)\p0}A)");
		EXPECT_EQ(true, HasVerticalText(text, context));
		auto const mixed = Evaluate(text, context);
		EXPECT_TRUE(mixed.Affected(0).time_dependent);
		EXPECT_FALSE(mixed.Affected(1).time_dependent);
	}
}

TEST(ass_tag_definition, string_relative_cursor_and_function_forms) {
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		Context context{.target = target, .event = {.border = 2, .size = 40, .family = "Arial"},
			.styles = {{"Alt", {.size = 60, .family = "Courier"}}}, .wrap = 1, .relative_ms = 500, .duration_ms = 1000};
		auto inspect = [&](std::string text) { return Evaluate(ParseDialogueText(std::move(text)), context); };
		auto fonts = inspect(R"({\fnMono\fs+5}A{\rAlt\fn\fs-5}B{\r}C)");
		ASSERT_EQ(3u, fonts.runs.size());
		EXPECT_EQ("Mono", fonts.runs[0].font.family);
		EXPECT_EQ(60, fonts.runs[0].font_size.number);
		EXPECT_EQ(target == Target::Libass ? "Courier" : "Arial", fonts.runs[1].font.family);
		EXPECT_EQ(30, fonts.runs[1].font_size.number);
		EXPECT_EQ("Arial", fonts.runs[2].font.family);
		EXPECT_EQ(40, fonts.runs[2].font_size.number);
		auto cursor = inspect(R"({\q3\p1\pbo-1.5\r}m 0 0 l 5 5{\p0\q\pbo}X)");
		ASSERT_EQ(2u, cursor.runs.size());
		EXPECT_EQ(3, cursor.runs[0].cursor.wrap.number);
		EXPECT_EQ(target == Target::Libass ? -1.5 : -1, cursor.runs[0].cursor.baseline.number);
		EXPECT_EQ(1, cursor.runs[1].cursor.wrap.number);
		EXPECT_EQ(0, cursor.runs[1].cursor.baseline.number);
		EXPECT_EQ(0, cursor.runs[1].cursor.drawing.number);
		for (auto [source, expected] : {std::pair{R"({\t(\bord10)}X)", 6}, {R"({\t(2,\bord10)}X)", 4},
			{R"({\t(0,1000,\bord10)}X)", 6}, {R"({\t(0,1000,2,\bord10)}X)", 4}}) {
			auto animation = inspect(source);
			ASSERT_EQ(2u, animation.operations.size());
			EXPECT_EQ(0u, animation.operations[1].transform);
			EXPECT_EQ(expected, animation.runs.at(0).x.number) << source;
		}
		for (auto source : {R"({\move(0,0,100,40)}X)", R"({\move(0,0,100,40,250,750)}X)"}) {
			auto line = inspect(source);
			ASSERT_TRUE(line.position);
			EXPECT_EQ(50, line.position->x);
			EXPECT_EQ(20, line.position->y);
		}
		auto fractional = inspect(R"({\k1.5}X)");
		EXPECT_EQ(ValueState::Known, fractional.Affected(0).state);
		EXPECT_EQ(target == Target::VSFilterMod ? 1. : 1.5, fractional.runs.at(0).cursor.karaoke_end);
		for (auto source : {R"({\t()}X)", R"({\move(1,2,3)}X)", R"({\fade(0,1,2)}X)", R"({\fad()}X)"})
			EXPECT_EQ(Binding::Invalid, inspect(source).operations.at(0).binding) << source;
		for (auto source : {R"({\2c&HXX&}X)", R"({\4a&H00Z&}X)", R"({\frz-}X)", R"({\fay.}X)", R"({\xshad+}X)", R"({\fs.}X)", R"({\q1.5}X)", R"({\k1..5}X)"})
			EXPECT_EQ(ValueState::Invalid, inspect(source).Affected(0).state) << source;
	}
}

TEST(ass_tag_definition, font_reset_and_digit_prefixed_names_are_distinct) {
	for (auto raw : {"", "0", "0 ", "0\t"}) {
		EXPECT_TRUE(IsFontReset(raw));
		EXPECT_THROW(ParseAbsolute("fn", raw), std::invalid_argument);
	}
	for (auto raw : {"00", "0 Mono", "0123"}) {
		EXPECT_FALSE(IsFontReset(raw));
		EXPECT_EQ(raw, ParseAbsolute("fn", raw).argument);
	}
}

TEST(ass_tag_definition, scalar_ranges_and_spelling) {
	for (auto name : {"xbord", "ybord", "shad"}) {
		auto parsed = ParseValue(name, "  +4.50\t");
		EXPECT_EQ(4.5, parsed.number);
		EXPECT_EQ((TextSpan{2, 5}), parsed.digits);
		for (auto raw : {"", "-3", "3px", "(5)", "1e2", "inf"}) EXPECT_FALSE(ParseValue(name, raw).number);
		EXPECT_FALSE(FormatValue(name, -1));
	}
	for (auto name : {"fsp", "fr", "frx", "fry", "frz", "fax", "fay", "xshad", "yshad"}) {
		EXPECT_EQ(-0.5, ParseValue(name, "-.5").number);
		EXPECT_EQ("-0.5", FormatValue(name, -0.5));
		for (auto raw : {"--2", "+-1", "-+2", "-1e2", "-inf", "-1px"}) EXPECT_FALSE(ParseValue(name, raw).number);
	}
	for (auto raw : {"0", "10", "1.0", "-1", "1px"}) EXPECT_FALSE(ParseValue("an", raw).number);
	for (auto value : {0., 10., 1.5}) EXPECT_FALSE(FormatValue("an", value));
}

TEST(ass_tag_definition, complete_consumption_and_precise_ranges) {
	auto px = ParseValue("bord", " \t8px ");
	EXPECT_EQ(ValueStatus::Invalid, px.status);
	ASSERT_TRUE(px.issue);
	EXPECT_EQ("trailing_characters", px.issue->code);
	EXPECT_EQ((TextSpan{3, 2}), px.issue->span);
	auto abc = ParseValue("bord", "abc");
	ASSERT_TRUE(abc.issue);
	EXPECT_EQ("invalid_number", abc.issue->code);
	EXPECT_EQ((TextSpan{0, 3}), abc.issue->span);
	EXPECT_EQ(ValueStatus::Empty, ParseValue("bord", " \t").status);
	for (auto raw : {"-0", "-1", "nan", "inf", "1e2", "1,2", "++1", "+", ".", "+ 1", "1\n", "2.3.4"}) {
		auto v = ParseValue("blur", raw);
		EXPECT_EQ(ValueStatus::Invalid, v.status) << raw;
		EXPECT_FALSE(v.number);
	}
	EXPECT_FALSE(ParseValue("bord", std::string(400, '9')).number);
	EXPECT_FALSE(ParseValue("bord", "0." + std::string(400, '0') + "1").number);
	EXPECT_EQ((TextSpan{1, 3}), ParseValue("blur", " +.5\t").digits);
	for (auto raw : {"1", "1.0", "1.", " +1\t"}) EXPECT_EQ(1, ParseValue("bord", raw).number);
	EXPECT_EQ(0, ParseValue("bord", "0").number);
	EXPECT_EQ(0.5, ParseValue("blur", ".5").number);
	EXPECT_EQ(101, ParseValue("blur", "101").number);
}

TEST(ass_tag_definition, round_trip_without_exponents) {
	for (double n : {0.0, 0.0004, 1.234567891234567, 1e22, std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::max()}) {
		auto result = FormatValue("bord", n);
		ASSERT_TRUE(result);
		EXPECT_EQ(std::string::npos, result->find_first_of("eE,"));
		EXPECT_EQ(n, ParseValue("bord", *result).number);
	}
	EXPECT_EQ("0", FormatValue("blur", -0.0));
	EXPECT_EQ("0.0004", FormatValue("blur", 0.0004));
	for (double n : {-1., std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) EXPECT_FALSE(FormatValue("blur", n));
}

TEST(ass_tag_definition, alpha_is_exactly_one_byte) {
	auto alpha = ParseValue("alpha", "\t&h7f& ");
	EXPECT_EQ(127, alpha.number);
	EXPECT_EQ((TextSpan{3, 2}), alpha.digits);
	for (auto raw : {"&H1&", "80", "&H01", "&HGG&", "&H+1&", "&H011&", "#fff"}) EXPECT_EQ(ValueStatus::Invalid, ParseValue("alpha", raw).status);
	for (double n : {-1., 0.5, 256.}) EXPECT_FALSE(FormatValue("alpha", n));
	EXPECT_EQ("&H00&", FormatValue("alpha", 0));
	EXPECT_EQ("&HA0&", FormatValue("alpha", 160));
	EXPECT_EQ("&HFF&", FormatValue("alpha", 255));
}
