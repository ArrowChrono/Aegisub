#include <gtest/gtest.h>
#include <array>
#include <libaegisub/vfr.h>
#include <libaegisub/calltip_provider.h>
#include "../support/ass_language_cases.h"
#include "../../src/subtitle_edit_ops.h"
#include "../../src/ass/document_edit.h"
#include "../../src/ass/workspace.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/video_frame.h"

using namespace aegisub::ass;
TEST(ass_workspace, position_edits_require_strict_bindings_and_fresh_sources) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.End = 2000;
	auto request = [&](std::string const& source, std::vector<Target> targets) {
		row.Text = source;
		return EditBatch::Positions(file, row, ParseDialogueText(source), source.rfind("\\pos"), {.line = row.Id}, std::move(targets), PositionRefusal::Explain);
	};
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto original = request(std::string("甲😀") + ass_cases::S03, {target});
		ASSERT_TRUE(original);
		EXPECT_EQ(7u + std::string_view(ass_cases::S03).find("\\pos"), original->effective.start);
		EXPECT_EQ(7u + std::string_view(ass_cases::S03).rfind("\\pos"), original->ignored.start);
		EXPECT_EQ(R"(甲😀A{\an7\pos(80,80)}B{\an3}C)", original->keep.Text(0));
		EXPECT_EQ(R"(甲😀A{\an7\pos(500,300)}B{\an3}C)", original->adopt.Text(0));
		for (auto text : {R"({\movevc(80,80,400,80)\pos(320,100)}ABC)", R"({\moves3(80,80,240,240,400,80)\pos(320,100)}A)",
						  R"({\pos(1,2)\pos(3,4)\pos(5,6)}A)", R"({\pos(1,2)\t(\fs12)\pos(3,4)}A)", R"({\p1\pos(1,2)\pos(3,4)}A)",
						  R"({\pos(1,2)\pos(3x,4)}A)", R"({note\pos(1,2)\pos(3,4)}A)", R"({\an7\an8}A)"}) {
			SCOPED_TRACE(text);
			EXPECT_THROW(request(text, {target}), TargetFailure);
		}
		EXPECT_THROW(request(ass_cases::S03, {target, target}), TargetFailure);
	}
	EXPECT_THROW(request(ass_cases::S03, {}), std::invalid_argument);
	EXPECT_THROW(request(ass_cases::S03, {Target::Libass, Target::VSFilterMod}), TargetFailure);
}

class ass_workspace_binding : public testing::TestWithParam<Target> {
protected:
	EventSnapshot const event = Capture();
	BoundDialogue const bound{event.tree, GetParam()};

	static EventSnapshot Capture() {
		AssFile file;
		file.LoadDefault();
		auto& row = file.Events.front();
		row.Start = 700;
		row.End = 1700;
		row.Text = R"({\move(10,20,110,20,0,1000)\fscx100\t(0,1000,2,\fscx180)}A<!--{\frz30}-->B{\r}C)";
		return InspectEvent(file, row, ParseDialogueText(row.Text.get()), GetParam());
	}
};

TEST_P(ass_workspace_binding, bound_clip_admission_matches_each_unbound_sample) {
	for (auto const *source : {R"({\clip(m 0 0 l 1 2)}A)", R"({\clip(m 0 0 l)\iclip(m 3 4 l 5 6)}B)",
			R"({\clip(0,m 0 0 l 1 2)\clip(1,2,3,4)}C)", R"({\t(\clip(m 0 0 l 2 3))}D)", R"({\clip(m +-1 0 l 3 4)}E)"}) {
		SCOPED_TRACE(source);
		auto const tree = ParseDialogueText(source);
		BoundDialogue const binding(tree, GetParam());
		auto context = event.context;
		for (int time : {0, 500, 1000}) {
			context.relative_ms = time;
			auto const expected = Evaluate(tree, context);
			auto const actual = Evaluate(tree, context, EvaluateMode::Full, &binding);
			EXPECT_EQ(expected.vector_clip, actual.vector_clip);
			EXPECT_EQ(expected.rectangle_clip, actual.rectangle_clip);
			EXPECT_EQ(expected.issues, actual.issues);
		}
	}
}

TEST_P(ass_workspace_binding, samples_each_event_time_independently) {
	for (int time : {1699, 700, 1200, 800, 1200}) {
		SCOPED_TRACE(time);
		auto const expected = event.At(time, EvaluateMode::ValuesOnly);
		auto const actual = event.At(time, EvaluateMode::ValuesOnly, &bound);
		EXPECT_EQ(expected.position, actual.position);
		EXPECT_EQ(expected.runs, actual.runs);
	}
}

TEST_P(ass_workspace_binding, samples_linear_motion_and_accelerated_scale_on_the_event_clock) {
	auto const midpoint = event.At(1200, EvaluateMode::ValuesOnly, &bound);
	ASSERT_TRUE(midpoint.position);
	ASSERT_FALSE(midpoint.runs.empty());
	EXPECT_DOUBLE_EQ(60., midpoint.position->x);
	EXPECT_EQ(120., midpoint.runs.front().scale_x.number);
}

TEST_P(ass_workspace_binding, rejects_a_different_target) {
	auto other = event;
	other.context.target = GetParam() == Target::Libass ? Target::VSFilter : Target::Libass;
	EXPECT_THROW((void)other.At(700, EvaluateMode::ValuesOnly, &bound), std::invalid_argument);
}

TEST_P(ass_workspace_binding, rejects_a_different_source) {
	auto other = event;
	other.tree = ParseDialogueText("different");
	EXPECT_THROW((void)other.At(700, EvaluateMode::ValuesOnly, &bound), std::invalid_argument);
}

INSTANTIATE_TEST_SUITE_P(renderer, ass_workspace_binding, testing::Values(Target::Libass, Target::VSFilter));

TEST(ass_workspace, picture_rank_uses_projected_time_and_visible_clip_side) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Start = 5;
	row.End = 2005;
	auto rank = [&](char const *text, double x, double y) {
		row.Text = text;
		auto event = InspectEvent(file, row, ParseDialogueText(text), Target::Libass);
		auto line = PictureAt(event, {10, 2010}, 510);
		EXPECT_EQ(5, event.start);
		return RankPicture(line, {.x = x, .y = y, .scale_x = 2, .scale_y = 2});
	};
	auto move = R"({\move(80,80,400,80,0,1000)}A)";
	auto near = rank(move, 243, 80);
	EXPECT_EQ(PictureRank::Anchor, near.rank);
	EXPECT_DOUBLE_EQ(6, near.distance);
	EXPECT_EQ(1u, near.source.start);
	EXPECT_EQ(PictureRank::Time, rank(move, 243.001, 80).rank);
	auto clip = R"({\clip(10,20,100,200)}A)";
	EXPECT_EQ(PictureRank::Edge, rank(clip, 10, 20).rank);
	EXPECT_EQ(PictureRank::Inside, rank(clip, 50, 40).rank);
	EXPECT_EQ(PictureRank::Time, rank(clip, 100, 40).rank);
	EXPECT_EQ(PictureRank::Time, rank(clip, 50, 200).rank);
	EXPECT_EQ(PictureRank::Edge, rank(R"({\iclip(10,20,100,200)}A)", 100, 40).rank);
	EXPECT_EQ(PictureRank::Inside, rank(R"({\iclip(10,20,100,200)}A)", 110, 40).rank);
	auto cut = rank(R"({\pos(80,80)\iclip(10,20,100,200)}A)", 80, 80);
	EXPECT_EQ(PictureRank::Time, cut.rank);
	EXPECT_TRUE(cut.anchor && cut.clip);
	EXPECT_EQ(PictureRank::Time, rank(R"({\pos(80,80)\alpha&HFF&}A)", 80, 80).rank);
	EXPECT_EQ(PictureRank::Time, rank(R"({\pos(80,80)\clip(m 0 0 l 40 40)}A)", 80, 80).rank);
}

TEST(ass_workspace, effect_consumption_controls_wrap_and_position_per_target) {
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("WrapStyle", "0");
	auto& row = file.Events.front();
	row.Text = R"({\pos(80,120)}A\nB{\q1}C{\q}D)";
	auto const tree = ParseDialogueText(row.Text.get());
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		SCOPED_TRACE(static_cast<int>(target));
		bool const libass = target == Target::Libass;
		auto check = [&](char const *effect, bool banner, bool scrolling) {
			SCOPED_TRACE(effect);
			row.Effect = effect;
			auto const line = InspectEvent(file, row, tree, target).At(500);
			ASSERT_EQ(3U, line.runs.size());
			EXPECT_EQ(banner ? 2 : 0, line.runs[0].cursor.wrap.number);
			EXPECT_EQ(banner ? "A\nB" : "A B", line.Explain(line.runs.front().text.start, field::Wrap).value().decoded_text);
			EXPECT_EQ(1, line.runs[1].cursor.wrap.number);
			EXPECT_EQ(0, line.runs[2].cursor.wrap.number);
			auto const point = line.Explain(line.runs.front().text.start, field::Position).value();
			EXPECT_EQ(!scrolling, point.value.state == ValueState::Known);
			EXPECT_EQ(!scrolling, HoverAt(line, 2).value().position.has_value());
			if (scrolling) {
				EXPECT_EQ("scrolling_effect", point.value.reason);
				auto const impact = line.Affected(0);
				ASSERT_FALSE(impact.ranges.empty());
				EXPECT_EQ(Coverage::Unresolved, impact.ranges.front().coverage);
				EXPECT_TRUE(impact.time_dependent);
			}
		};
		check("Banner;10", true, true);
		check("banner;10", !libass, !libass);
		check("Banner;bad", libass, libass);
		check("Banner;", libass, libass);
		check("Scroll down;40;300;10", false, true);
		check("scroll up;10;40;300", false, !libass);
		check("Scroll up;40;300;", false, libass);
		check("Scroll up;40 ;300;10", false, libass);
		for (auto const *effect : {"", "Banner", "Banner ;10", "BannerFoo", "Scroll up;40;300", "Karaoke", "template syl", "code once", "custom"}) {
			check(effect, false, false);
		}
	}
}

TEST(ass_workspace, effect_file_prefix_is_rechecked_against_candidate_text) {
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("WrapStyle", "0");
	auto& row = file.Events.front();
	row.Effect = "Banner;10";
	row.Text = "Banner";
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const event = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target);
		EXPECT_EQ(target == Target::Libass ? 2 : 0, event.At(500).runs.at(0).cursor.wrap.number);
		auto const candidate = Evaluate(ParseDialogueText(R"({\blur0}Banner)"), event.context);
		EXPECT_EQ(2, candidate.runs.at(0).cursor.wrap.number);
		EXPECT_EQ("Banner;10", event.context.effect);
	}
}

TEST(ass_workspace, effect_uses_serialized_columns_without_changing_source_offsets) {
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("WrapStyle", "0");
	auto& row = file.Events.front();
	row.Effect = "Banner,10,1";
	row.Text = R"({\pos(80,120)}A\nB)";
	ASSERT_TRUE(row.GetEntryData().ends_with(R"(,Banner;10;1,{\pos(80,120)}A\nB)"));
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const event = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target);
		auto const line = event.At(500);
		EXPECT_EQ("Banner,10,1", event.context.effect);
		EXPECT_TRUE(line.effect.left_to_right);
		EXPECT_FALSE(line.position);
		EXPECT_EQ(2, line.runs.at(0).cursor.wrap.number);
		EXPECT_FALSE(BindEffect(target, EventInput::Direct, row.Effect.get(), row.Text.get()).Recognized());
	}
}

TEST(ass_workspace, effect_rebinds_when_only_the_serialized_text_prefix_changes) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Effect = "Banner;10";
	row.Text = "Banner";
	for (auto target : {Target::VSFilter, Target::VSFilterMod}) {
		Workspace workspace;
		auto snapshot = [&](int revision) { return workspace.Update(file, 1, revision, target)->Find(row.Id); };
		auto const plain = snapshot(1);
		EXPECT_FALSE(plain->At(500).effect.Active());
		row.ExtradataIds = std::vector<uint32_t>{1};
		ASSERT_TRUE(row.GetEntryData().ends_with(",Banner;10,{=1}Banner"));
		auto const prefixed = snapshot(2);
		EXPECT_EQ(plain->tree, prefixed->tree);
		EXPECT_TRUE(prefixed->At(500).effect.Active());
		EXPECT_EQ(0U, prefixed->At(500).runs.at(0).text.start);
		EXPECT_TRUE(Evaluate(ParseDialogueText("Ban"), prefixed->Event().context).effect.Active());
		row.ExtradataIds = std::vector<uint32_t>{};
		EXPECT_FALSE(snapshot(3)->At(500).effect.Active());
		EXPECT_FALSE(Evaluate(ParseDialogueText("Ban\r\nner"), plain->Event().context).effect.Active());
	}
}

TEST(ass_workspace, effect_input_and_direction_follow_target_consumption) {
	for (auto target : {Target::VSFilter, Target::VSFilterMod}) {
		auto const direct = BindEffect(target, EventInput::Direct, "Banner;10;1", "Banner");
		EXPECT_TRUE(direct.OverridesX());
		EXPECT_TRUE(direct.left_to_right);
		EXPECT_EQ(EventEffect::Status::Cleared, BindEffect(target, EventInput::AssFile, "Banner;10", "Banner;10 more").status);
		EXPECT_EQ(EventEffect::Status::Cleared, BindEffect(target, EventInput::AssFile, " Banner;10", "Banner").status);
		EXPECT_EQ(EventEffect::Status::Cleared, BindEffect(target, EventInput::AssFile, "Banner;10", "Banner ").status);
		EXPECT_EQ(target == Target::VSFilter, BindEffect(target, EventInput::AssFile, "\tBanner;10", "Banner").Active());
		EXPECT_EQ(target == Target::VSFilterMod, BindEffect(target, EventInput::AssFile, "\tBanner;10", "\tBanner").Active());
		EXPECT_FALSE(BindEffect(target, EventInput::Direct, "Banner;10 ;1", "A").left_to_right);
		EXPECT_TRUE(BindEffect(target, EventInput::Direct, "Scroll down;1;2;3", "A").OverridesY());
	}
	EXPECT_TRUE(BindEffect(Target::Libass, EventInput::Direct, "Banner;10 ;1", "A").left_to_right);
	EXPECT_EQ(EventEffect::Status::Recovered, BindEffect(Target::Libass, EventInput::Direct, "Banner;bad", "A").status);
}

TEST(ass_workspace, versioned_queries_reject_replaced_documents_and_cancelled_work) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = R"({\blur2\t(0,1000,\blur6)}甲)";
	row.Start = 1000;
	row.End = 3000;
	Workspace workspace;
	auto const first = workspace.Update(file, 5, 11, Target::Libass);
	auto const query = workspace.Query(first, row.Id, 1500);
	ASSERT_TRUE(query);
	EXPECT_EQ(first, query->source);
	EXPECT_EQ(row.Id, query->id);
	EXPECT_FALSE(workspace.Query(first, -1, 1500));
	EXPECT_EQ(4, query->line.runs.at(0).blur.number);
	EXPECT_EQ(500, query->line.relative_ms);
	std::stop_source stop;
	stop.request_stop();
	EXPECT_FALSE(workspace.Query(first, row.Id, 1500, stop.get_token()));
	auto const second = workspace.Update(file, 5, 11, Target::VSFilter);
	EXPECT_FALSE(workspace.Query(first, row.Id, 1500));
	EXPECT_TRUE(workspace.Query(second, row.Id, 1500));
	workspace.Cancel();
	EXPECT_FALSE(workspace.Query(second, row.Id, 1500));
	EXPECT_EQ(Target::Libass, query->line.target);
	EXPECT_EQ(row.Text.get(), query->line.tree->Source());
}

TEST(ass_workspace, style_definition_uses_the_target_view) {
	AssFile file;
	file.LoadDefault();
	for (int width : {3, 7}) {
		auto *style = new AssStyle;
		style->name = "Foo";
		style->outline_w = width;
		file.Styles.push_back(*style);
	}
	auto& row = file.Events.front();
	row.Text = R"({\rFoo2}甲{\r}B{\t(\rFoo)}C)";
	Workspace workspace;
	auto const first = workspace.Update(file, 1, 1, Target::VSFilter);
	auto event = first->Find(row.Id)->Event();
	auto const line = event.At(500);
	EXPECT_EQ(1, event.StyleDefinitionAt(line, 2));
	EXPECT_EQ(0, event.StyleDefinitionAt(line, 8));
	EXPECT_EQ(0, event.StyleDefinitionAt(line, line.tree->Source().find(R"(\r})")));
	EXPECT_FALSE(event.StyleDefinitionAt(line, line.tree->Source().rfind('r')));
	auto const second = workspace.Update(file, 1, 1, Target::Libass);
	auto other = second->Find(row.Id)->Event();
	EXPECT_FALSE(other.StyleDefinitionAt(other.At(500), 2));
}

TEST(ass_workspace, definition_includes_the_closing_delimiter_consumed_by_a_reset) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = R"({\t(\clip(1,2,3,4)\rAlt)}A)";
	auto const close = row.Text.get().rfind(')');
	auto check = [&](Target target, std::optional<int> expected) {
		auto const event = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target);
		auto const line = event.At(500);
		EXPECT_EQ(expected, event.StyleDefinitionAt(line, close - 1));
		EXPECT_EQ(expected, event.StyleDefinitionAt(line, close));
		EXPECT_EQ(0, event.StyleDefinitionAt(line, close + 1));
	};
	check(Target::Libass, std::nullopt);
	check(Target::VSFilter, std::nullopt);
	auto *style = new AssStyle;
	style->name = "Alt)";
	file.Styles.push_back(*style);
	check(Target::Libass, 1);
	check(Target::VSFilter, 1);
}

TEST(ass_workspace, style_definition_rejects_foreign_targets_sources_and_invalid_positions) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	Workspace workspace;
	auto const first = workspace.Update(file, 1, 1, Target::VSFilter);
	auto event = first->Find(row.Id)->Event();
	EXPECT_FALSE(event.StyleDefinitionAt(event.At(500), std::string::npos));
	auto const second = workspace.Update(file, 1, 1, Target::Libass);
	EXPECT_FALSE(event.StyleDefinitionAt(second->Find(row.Id)->At(500), 0));
	row.Text = "changed";
	auto const third = workspace.Update(file, 1, 2, Target::VSFilter);
	EXPECT_FALSE(event.StyleDefinitionAt(third->Find(row.Id)->At(500), 0));
}

TEST(ass_workspace, one_snapshot_drives_diagnostics_hover_highlighting_and_signature) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = ass_cases::S03;
	Workspace workspace;
	auto const doc = workspace.Update(file, 5, 11, Target::Libass);
	auto const query = workspace.Query(doc, row.Id, 500).value();
	auto const& source = query.line.tree->Source();
	auto const caret = source.rfind("pos");
	auto const issues = DiagnosticsAt(query.line, caret);
	ASSERT_EQ(1U, issues.size());
	EXPECT_EQ("occupied_position", issues.front().code);
	ASSERT_TRUE(issues.front().related);
	EXPECT_EQ(R"(\pos(80,80))", query.line.tree->Slice(*issues.front().related));
	auto const hover = HoverAt(query.line, caret).value();
	EXPECT_EQ("pos", hover.definition->name);
	EXPECT_EQ(issues.front().span, hover.tree->Tags().at(hover.node).span);
	auto analysis = aegisub::subtitle_edit_ops::AnalyzeDialogue(source);
	analysis.PrepareStyles({});
	EXPECT_EQ(static_cast<char>(agi::ass::SyntaxStyle::TAG), analysis.styles.bytes.at(caret));
	auto const signature = agi::GetCalltip(analysis.tokens, source, source.rfind(',') + 1);
	ASSERT_NE(nullptr, signature.text);
	EXPECT_EQ("Y", std::string_view(signature.text).substr(signature.highlight_start, signature.highlight_end - signature.highlight_start));
}

TEST(ass_workspace, hover_distinguishes_equal_writes_with_different_source_bytes) {
	auto hover = [](std::string const& text) {
		auto line = Evaluate(ParseDialogueText(text), {.target = Target::Libass});
		return HoverAt(line, text.rfind("bord")).value();
	};
	auto first = hover(R"({\bord02\bord3}A)");
	EXPECT_TRUE(first.SameResult(hover(R"({\bord02\bord3}A)")));
	EXPECT_FALSE(first.SameResult(hover(R"({\bord+2\bord3}A)")));
}

TEST(ass_workspace, signature_keeps_source_slots_separate_from_target_parameters) {
	auto const fade = ParseDialogueText(R"({\fade(, 1000 , ,0)}A)");
	auto const nested = ParseDialogueText(R"({\t(0,1000,\clip(0,0,80,80))}ABC)");
	for (auto target : LanguageTargets{.mod = true}.Models()) {
		SCOPED_TRACE(static_cast<int>(target));
		auto const model = Evaluate(fade, {.target = target});
		auto check = [&](size_t pos, TextSpan span, std::optional<size_t> index) {
			auto const tip = HoverAt(model, pos, HoverPosition::Caret).value();
			EXPECT_EQ(span, tip.source_slot);
			auto parameter = ParameterAt(model, pos).value();
			if (index) {
				EXPECT_EQ(*index == 0 ? (TextSpan{9, 4}) : (TextSpan{17, 1}), parameter.value_span);
				EXPECT_EQ("ms", parameter.unit);
			}
			else EXPECT_FALSE(parameter.value_span);
			EXPECT_EQ(index, tip.active_parameter);
			EXPECT_EQ(2U, tip.parameter_count);
		};
		check(7, {.start = 7, .length = 0}, {});
		check(14, {.start = 8, .length = 6}, 0);
		check(15, {.start = 15, .length = 1}, {});
		check(17, {.start = 17, .length = 1}, 1);

		auto const line = Evaluate(nested, {.target = target});
		auto const source = HoverAt(line, 11).value();
		auto const caret = HoverAt(line, 11, HoverPosition::Caret).value();
		EXPECT_EQ("clip", source.definition->name);
		EXPECT_EQ("t", caret.definition->name);
		EXPECT_EQ(2U, caret.active_parameter);
		for (auto span : {TextSpan{.start = 4, .length = 1}, TextSpan{.start = 6, .length = 4},
			TextSpan{.start = 17, .length = 1}, TextSpan{.start = 19, .length = 1},
			TextSpan{.start = 21, .length = 2}, TextSpan{.start = 24, .length = 2}}) {
			for (auto pos = span.start; pos <= span.End(); ++pos) {
				SCOPED_TRACE(pos);
				EXPECT_EQ(span, ParameterAt(line, pos).value().value_span);
			}
		}
		EXPECT_FALSE(ParameterAt(line, 11)->value_span);
		EXPECT_FALSE(ParameterAt(line, 28));
		EXPECT_EQ(R"(\clip(0,0,80,80))", nested->Slice(caret.source_slot.value()));
	}
}

TEST(ass_workspace, completions_preserve_source_boundaries_and_require_target_agreement) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	for (auto const& name : {"中文 样式", "中文 😀", "Alt\\bord10", "Alt}", "nd(Alt)", " Alt", "Alt ", "Foo", "Foo"}) {
		auto style = new AssStyle;
		style->name = name;
		file.Styles.push_back(*style);
	}
	auto query = [&](std::string const& text, size_t pos, std::vector<Target> targets = LanguageTargets{}.Models()) {
		row.Text = text;
		auto tree = ParseDialogueText(text);
		std::vector<Evaluation> models;
		for (auto const& event : InspectTargets(file, row, tree, targets)) models.push_back(event.At({}));
		return Completions(file, row, models, pos);
	};
	for (int mask = 0; mask < 8; ++mask) {
		auto targets = LanguageTargets{.libass = (mask & 1) != 0, .vsfilter = (mask & 2) != 0, .mod = (mask & 4) != 0}.Models();
		auto choices = query(R"(甲😀{\an}乙)", 11, targets);
		ASSERT_EQ(9U, choices.size());
		EXPECT_EQ("7", choices[6].text);
		EXPECT_EQ((TextSpan{11, 0}), choices[6].replace);
		EXPECT_EQ(12U, choices[6].caret);
	}
	for (std::string name : {"fs", "fsc", "fr", "c", "k", "p"}) {
		SCOPED_TRACE(name);
		auto choices = query("{\\" + name + "}", name.size() + 2);
		ASSERT_GT(choices.size(), 1U);
		EXPECT_EQ(name, choices.front().text);
		EXPECT_EQ(Completion::Kind::Tag, choices.front().kind);
		EXPECT_EQ(name.size() + 2, choices.front().caret);
	}
	for (std::string name : {"bord", "blur", "shad"})
		EXPECT_TRUE(query("{\\" + name + "}", name.size() + 2).empty()) << name;
	auto styles = query(R"(甲😀{\r中\bord2}乙)", 13);
	ASSERT_EQ(2U, styles.size());
	EXPECT_EQ("中文 样式", styles[0].text);
	EXPECT_EQ((TextSpan{10, 3}), styles[0].replace);
	EXPECT_EQ(23U, styles[0].caret);
	EXPECT_EQ("中文 😀", styles[1].text);
	EXPECT_TRUE(query(R"(甲😀{\r中\bord2}乙)", 12).empty());
	EXPECT_TRUE(query(R"({\rA})", 4).empty());
	EXPECT_TRUE(query(R"({\rn})", 4).empty());
	EXPECT_TRUE(query(R"({\rF})", 4).empty()); // Equal properties, distinct winning definitions.
	EXPECT_TRUE(query(R"({\rFoo})", 6, {Target::VSFilter}).empty());
	file.Styles.back().outline_w = 17;
	file.Styles.back().UpdateData();
	auto alias = query(R"({\rFoo})", 6, {Target::VSFilter});
	ASSERT_EQ(1U, alias.size());
	EXPECT_EQ("Foo2", alias[0].text);
	EXPECT_TRUE(query(R"({\rFoo})", 6).empty());
	file.SetScriptInfo("Lua", "unresolved.lua");
	EXPECT_TRUE(query(R"({\r中})", 6, {Target::VSFilterMod}).empty());
	EXPECT_TRUE(query(R"(\{\bo})", 5, {Target::VSFilter}).empty());
	EXPECT_TRUE(query(R"({\p1}m 0 0 \bo)", 14).empty());
	EXPECT_TRUE(query(R"({\bo)", 4).empty());
	EXPECT_TRUE(query(R"({\an7})", 4).empty());
	EXPECT_EQ(2U, query(R"({\1})", 3).size());
	EXPECT_TRUE(query(R"({\K})", 3).empty());
	auto existing = query(R"({\po(1,2)})", 4);
	ASSERT_EQ(1U, existing.size());
	EXPECT_EQ("pos", existing[0].text);
}

TEST(ass_workspace, completion_respects_transform_and_dialect_bindings) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	auto query = [&](std::string const& text, size_t pos, Target target) {
		SCOPED_TRACE(text);
		row.Text = text;
		std::array models{InspectEvent(file, row, ParseDialogueText(text), target).At({})};
		std::vector<std::string> names;
		for (auto const& choice : Completions(file, row, models, pos)) {
			EXPECT_TRUE(CheckCompletion(file, row, models, pos, choice)) << choice.text;
			names.push_back(choice.text);
		}
		return names;
	};
	for (auto target : LanguageTargets{.mod = true}.Models()) {
		EXPECT_EQ((std::vector<std::string>{"fax", "fay"}), query(R"({\t(0,1000,\fa)})", 14, target));
		EXPECT_TRUE(query(R"({\t(0,1000,\k)})", 13, target).empty());
	}
	EXPECT_TRUE(query(R"({\1i()})", 4, Target::VSFilterMod).empty());
	EXPECT_EQ((std::vector<std::string>{"1img"}), query(R"({\1i(pic)})", 4, Target::VSFilterMod));
	file.SetScriptInfo("Lua", "unresolved.lua");
	EXPECT_EQ((std::vector<std::string>{"rnd", "rnds", "rndx", "rndy", "rndz"}), query(R"({\r})", 3, Target::VSFilterMod));
}

TEST(ass_workspace, caret_respects_authored_command_boundaries) {
	for (std::string prefix : {"", " ", "\t", "\\bord2"}) {
		auto text = "{\\t(0,1000," + prefix + "\\clip(0,0,80,80))}ABC";
		auto slash = text.find("\\clip");
		auto tree = ParseDialogueText(text);
		for (auto target : LanguageTargets{.mod = true}.Models()) {
			SCOPED_TRACE(text);
			auto line = Evaluate(tree, {.target = target});
			auto caret = [&](size_t byte) { return HoverAt(line, byte, HoverPosition::Caret); };
			EXPECT_EQ("clip", HoverAt(line, slash).value().definition->name);
			EXPECT_EQ("t", caret(slash).value().definition->name);
			EXPECT_EQ(2U, caret(slash).value().active_parameter);
			EXPECT_EQ("clip", caret(slash + 1).value().definition->name);
			EXPECT_EQ("t", caret(text.find(')') + 1).value().definition->name);
			EXPECT_FALSE(caret(text.find('}')));
		}
	}
	auto line = Evaluate(ParseDialogueText(R"({\bord2})"), {.target = Target::Libass});
	EXPECT_FALSE(HoverAt(line, 1, HoverPosition::Caret));
	EXPECT_EQ("bord", HoverAt(line, 1).value().definition->name);
}

TEST(ass_workspace, repair_preview_does_not_publish_or_survive_revision_changes) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = ass_cases::S03;
	Workspace workspace;
	auto const doc = workspace.Update(file, 5, 11, Target::Libass);
	auto const query = workspace.Query(doc, row.Id, 500).value();
	auto const& source = query.line.tree->Source();
	auto const caret = source.rfind("pos");
	auto const preview = PreviewPosition(query.line, caret).value();
	EXPECT_EQ(R"(A{\an7\pos(80,80)}B{\an3}C)", preview.keep);
	EXPECT_EQ(R"(A{\an7\pos(500,300)}B{\an3}C)", preview.adopt);
	EXPECT_EQ(ass_cases::S03, row.Text.get());
	row.Text = preview.keep;
	auto const updated = workspace.Update(file, 5, 12, Target::Libass);
	EXPECT_FALSE(workspace.Current(query.source));
	EXPECT_FALSE(workspace.Query(doc, row.Id, 500));
	EXPECT_EQ(ass_cases::S03, source);
	EXPECT_FALSE(PreviewPosition(workspace.Query(updated, row.Id, 500)->line, caret));
}

TEST(ass_workspace, scripted_mod_resets_keep_source_references_without_claiming_a_definition) {
	AssFile file;
	file.LoadDefault();
	auto *alt = new AssStyle;
	alt->name = "Alt";
	file.Styles.push_back(*alt);
	auto& row = file.Events.front();
	row.Text = R"({\rAlt}A{\r}B)";
	Workspace workspace;
	auto check = [&](Target target, std::optional<int> named, std::optional<int> bare) {
		auto doc = workspace.Update(file, 1, 1, target);
		auto event = doc->Find(row.Id)->Event();
		EXPECT_EQ(std::vector<int>{row.Id}, doc->references.at(1));
		auto destinations = [&](Evaluation const& line) {
			return std::array{event.StyleDefinitionAt(line, 2), event.StyleDefinitionAt(line, 10), event.StyleDefinitionAt(line, 7)};
		};
		std::array const expected{named, bare, std::optional{0}};
		EXPECT_EQ(expected, destinations(event.At(0)));
		EXPECT_EQ(expected, destinations(Evaluate(event.tree, {.target = target})));
	};
	check(Target::VSFilterMod, 1, 0);
	file.SetScriptInfo("Lua", "unresolved.lua");
	check(Target::VSFilterMod, {}, {});
	check(Target::Libass, 1, 0);
	check(Target::VSFilter, 1, 0);
	file.SetScriptInfo("Lua", "");
	check(Target::VSFilterMod, 1, 0);
}

TEST(ass_workspace, mod_script_header_invalidates_builtin_dispatch_without_opening_files) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = R"({\fs20\pos(160,120)}ABC)";
	Workspace workspace;
	auto capture = [&](int revision) { return workspace.Update(file, 1, revision, Target::VSFilterMod)->Find(row.Id); };
	auto plain = capture(1);
	EXPECT_EQ(20, plain->At(0).runs.at(0).font_size.number);
	file.SetScriptInfo("LuA", "unresolved.lua");
	auto scripted = capture(2);
	EXPECT_NE(plain, scripted);
	EXPECT_EQ(plain->tree, scripted->tree);
	auto line = scripted->At(0);
	auto size = line.Sample(line.runs.at(0).text.start, field::Size).value();
	EXPECT_EQ(ValueState::Unsupported, size.value.state);
	EXPECT_EQ("unsupported_renderer_script", size.value.reason);
	EXPECT_EQ((std::vector<size_t>{1, 0}), size.inputs);
	EXPECT_FALSE(line.position);
	EXPECT_EQ(ValueState::Unsupported, line.Affected(0).state);
	EXPECT_EQ(ValueState::Unsupported, line.Affected(1).state);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto standard = InspectEvent(file, row, plain->tree, target).At(0);
		EXPECT_EQ(20, standard.runs.at(0).font_size.number);
		EXPECT_EQ(160, standard.position.value().x);
	}
	AssDialogue markup;
	markup.Text = "<font size=20>ABC";
	auto html = InspectEvent(file, markup, ParseDialogueText(markup.Text.get()), Target::VSFilterMod).At(0);
	EXPECT_EQ(20, html.runs.at(0).font_size.number);
	EXPECT_EQ(0u, html.runs.at(0).font_size.source);
	file.SetScriptInfo("Lua", "");
	auto restored = capture(3)->At(0);
	EXPECT_EQ(20, restored.runs.at(0).font_size.number);
	EXPECT_EQ(160, restored.position.value().x);
}

TEST(ass_workspace, composite_observation_tracks_visible_pixels_and_snapshot_identity) {
	AssFile file;
	file.LoadDefault();
	Workspace workspace;
	auto source = workspace.Update(file, 7, 42, Target::VSFilterMod);
	VideoFrame before{.data = std::vector<unsigned char>(24), .width = 2, .height = 3, .pitch = 8, .flipped = false};
	VideoFrame after{.data = std::vector<unsigned char>(36), .width = 2, .height = 3, .pitch = 12, .flipped = true};
	before.data[0] = after.data[24] = 100;
	after.data[3] = after.data[8] = 255; // X byte and padding
	auto empty = workspace.ObserveFrame(source, "test", 500, before, after);
	EXPECT_FALSE(empty.bounds);
	EXPECT_EQ(0u, empty.changed_pixels);
	after.data[28] = 1;
	after.data[29] = 2;
	after.data[18] = 3;
	auto observation = workspace.ObserveFrame(source, "test", 500, before, after);
	EXPECT_EQ(source, observation.source);
	EXPECT_EQ("test", observation.renderer);
	EXPECT_EQ(500, observation.video_ms);
	EXPECT_EQ(2u, observation.changed_pixels);
	ASSERT_TRUE(observation.bounds);
	EXPECT_EQ(1, observation.bounds->left);
	EXPECT_EQ(0, observation.bounds->top);
	EXPECT_EQ(2, observation.bounds->right);
	EXPECT_EQ(2, observation.bounds->bottom);
	EXPECT_THROW((void)workspace.ObserveFrame(source, "", 500, before, after), std::invalid_argument);
	after.width = 1;
	EXPECT_THROW((void)workspace.ObserveFrame(source, "test", 500, before, after), std::invalid_argument);
	after.width = 2;
	after.data.resize(20);
	EXPECT_THROW((void)workspace.ObserveFrame(source, "test", 500, before, after), std::invalid_argument);
	workspace.Update(file, 7, 43, Target::VSFilterMod);
	EXPECT_FALSE(workspace.Current(observation.source));
	EXPECT_THROW((void)workspace.ObserveFrame(source, "test", 500, before, before), std::invalid_argument);
}

TEST(ass_workspace, samples_use_actual_frame_times_before_ass_rounding) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Start = 37;
	row.End = 137;
	auto tree = ParseDialogueText(R"({\fad(100,0)}A)");
	auto snapshot = InspectEvent(file, row, tree, Target::Libass);
	auto byte = tree->Source().size() - 1;
	EXPECT_EQ(100, snapshot.context.duration_ms);
	EXPECT_EQ(ValueState::MissingContext, snapshot.At({}).Sample(byte, field::Fade)->value.state);
	agi::vfr::Framerate vfr{0, 41, 87, 137};
	agi::vfr::Framerate cfr(25.0);
	EXPECT_EQ(127, snapshot.At(vfr.TimeAtFrame(2)).Sample(byte, field::Fade)->value.number);
	EXPECT_EQ(244, snapshot.At(vfr.TimeAtFrame(1)).Sample(byte, field::Fade)->value.number);
	EXPECT_EQ(247, snapshot.At(cfr.TimeAtFrame(1)).Sample(byte, field::Fade)->value.number);
	EXPECT_EQ(-37, snapshot.At(0).relative_ms);
	row.Start = agi::Time(row.Start.GetAssFormatted());
	row.End = agi::Time(row.End.GetAssFormatted());
	auto saved = InspectEvent(file, row, tree, Target::Libass);
	EXPECT_EQ(40, saved.start);
	EXPECT_EQ(255, saved.At(cfr.TimeAtFrame(1)).Sample(byte, field::Fade)->value.number);
	row.End = row.Start;
	auto zero = InspectEvent(file, row, ParseDialogueText(R"({\fad(0,0)}A)"), Target::Libass);
	EXPECT_EQ(0, zero.context.duration_ms);
	EXPECT_EQ(255, zero.At(40).Sample(zero.tree->Source().size() - 1, field::Fade)->value.number);
}

TEST(ass_workspace, language_targets_are_independent_of_playback) {
	using List = std::vector<Target>;
	LanguageTargets selected;
	EXPECT_EQ((List{Target::Libass, Target::VSFilter}), selected.Models());
	selected.mod = true;
	EXPECT_EQ((List{Target::Libass, Target::VSFilter, Target::VSFilterMod}), selected.Models());
	selected.libass = false;
	EXPECT_EQ((List{Target::VSFilter, Target::VSFilterMod}), selected.Models());
	selected.vsfilter = false;
	EXPECT_EQ(List{Target::VSFilterMod}, selected.Models());
	selected.mod = false;
	EXPECT_EQ(List{Target::Unspecified}, selected.Models());
	AssFile file;
	file.LoadDefault();
	auto tree = ParseDialogueText(R"({\rDefault\bord8px}X)");
	auto generic = InspectEvent(file, file.Events.front(), tree, Target::Unspecified);
	EXPECT_EQ(-1, generic.event_style);
	EXPECT_EQ(-1, generic.resets.at("Default"));
	EXPECT_FALSE(generic.tree->Diagnostics().empty());
}

TEST(ass_workspace, incremental_matches_fresh_after_edits_and_context_changes) {
	AssFile file;
	file.Styles.push_back(*new AssStyle);
	auto alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 6;
	file.Styles.push_back(*alt);
	auto a = new AssDialogue;
	file.Events.push_back(*a);
	a->Start = 500;
	a->End = 2500;
	auto b = new AssDialogue;
	b->Style = "Alt";
	b->Text = "B";
	file.Events.push_back(*b);
	Workspace workspace;
	int revision = 0;
	auto compare = [&](int document, Target target) {
		SCOPED_TRACE(a->Text.get());
		auto actual = workspace.Update(file, document, revision, target);
		auto fresh = Workspace{}.Update(file, document, revision, target);
		EXPECT_EQ(fresh->order, actual->order);
		EXPECT_EQ(fresh->styles, actual->styles);
		EXPECT_EQ(fresh->references, actual->references);
		EXPECT_EQ(fresh->rows.size(), actual->rows.size());
		for (int id : fresh->order) {
			auto row = actual->Find(id)->Event();
			auto expected = fresh->Find(id)->Event();
			EXPECT_EQ(expected.tree->Source(), row.tree->Source());
			EXPECT_EQ(expected.tree->Blocks(), row.tree->Blocks());
			EXPECT_EQ(expected.tree->Leaves(), row.tree->Leaves());
			EXPECT_EQ(expected.tree->Tags(), row.tree->Tags());
			EXPECT_EQ(expected.tree->Diagnostics(), row.tree->Diagnostics());
			expected.tree = row.tree;
			EXPECT_EQ(expected, row);
			for (int ms : {500, 1000, 1500}) {
				auto lhs = row.At(ms);
				auto rhs = fresh->Find(id)->At(ms);
				EXPECT_EQ(rhs.issues, lhs.issues);
				EXPECT_EQ(rhs.runs.size(), lhs.runs.size());
				for (size_t i = 0; i < rhs.runs.size(); ++i) {
					EXPECT_EQ(rhs.runs[i].text, lhs.runs.at(i).text);
					EXPECT_EQ(rhs.runs[i].x, lhs.runs.at(i).x);
					EXPECT_EQ(rhs.runs[i].y, lhs.runs.at(i).y);
					EXPECT_EQ(rhs.runs[i].alpha, lhs.runs.at(i).alpha);
					EXPECT_EQ(rhs.runs[i].cursor.wrap, lhs.runs.at(i).cursor.wrap);
				}
			}
		}
		return actual;
	};
	auto update = [&] { return compare(1, Target::Libass); };
	auto stable = update()->Find(b->Id);
	std::string text = R"({\rAlt\bord\t(0,1000,\bord10)}A)";
	for (size_t n = 1; n <= text.size(); ++n) {
		a->Text = text.substr(0, n);
		++revision;
		EXPECT_EQ(stable, update()->Find(b->Id));
	}
	auto full = update();
	EXPECT_EQ((std::vector<int>{a->Id, b->Id}), full->references.at(1));
	EXPECT_EQ(8, full->Find(a->Id)->At(1000).runs.at(0).x.number);
	a->Text = R"({\bord8px)";
	++revision;
	EXPECT_FALSE(update()->Find(a->Id)->tree->Diagnostics().empty());
	a->Text = text;
	--revision;
	EXPECT_TRUE(update()->Find(a->Id)->tree->Diagnostics().empty());
	EXPECT_FALSE(workspace.Current(full));
	a->Text = R"({\bord8px)";
	++revision;
	update();
	a->Text = text;
	alt->outline_w = 4;
	file.SetScriptInfo("WrapStyle", "2");
	file.SetScriptInfo("PlayResX", "640");
	file.SetScriptInfo("PlayResY", "360");
	auto changed = update()->Find(a->Id);
	EXPECT_EQ(7, changed->At(1000).runs.at(0).x.number);
	EXPECT_EQ(640, changed->Event().context.width);
	auto c = new AssDialogue;
	c->Style = "Alt";
	file.Events.push_front(*c);
	update();
	file.Events.splice(file.Events.begin(), file.Events, file.Events.iterator_to(*b));
	EXPECT_EQ((std::vector<int>{b->Id, c->Id, a->Id}), update()->references.at(1));
	delete c;
	update();
	a->Start = 1000;
	a->Effect = "Banner;20;1";
	EXPECT_EQ(4, update()->Find(a->Id)->At(1000).runs.at(0).x.number);
	compare(1, Target::VSFilter);
	EXPECT_NE(changed->tree, compare(2, Target::Libass)->Find(a->Id)->tree);
}

TEST(ass_workspace, target_inspection_keeps_alias_resolution_local_to_each_model) {
	AssFile file;
	file.LoadDefault();
	for (int width : {3, 7}) {
		auto *style = new AssStyle;
		style->name = "Foo";
		style->outline_w = width;
		file.Styles.push_back(*style);
	}
	auto& line = file.Events.front();
	line.Style = "Foo";
	auto tree = ParseDialogueText(R"({\rFoo2}X)");
	std::vector<Target> targets{Target::VSFilter, Target::Libass, Target::VSFilterMod};
	auto events = InspectTargets(file, line, tree, targets);
	ASSERT_EQ(targets.size(), events.size());
	for (size_t i = 0; i < targets.size(); ++i) {
		EXPECT_EQ(InspectEvent(file, line, tree, targets[i]), events[i]);
		EXPECT_EQ(targets[i] == Target::Libass ? -1 : 1, events[i].resets.at("Foo2"));
	}
	EXPECT_TRUE(InspectTargets(file, line, tree, {}).empty());
}

TEST(ass_workspace, buffer_queries_own_offsets_and_do_not_publish_edits) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\bord9}old)";
	line.Start = 500;
	Workspace workspace;
	auto document = workspace.Update(file, 4, 7, Target::Libass);
	auto tree = ParseDialogueText(R"(甲{\bord2\xbord6\t(0,1000,\bord10)}A)");
	auto buffer = InspectEvent(file, line, tree, Target::Libass);
	auto pos = tree->Source().rfind("bord");
	auto hover = HoverAt(buffer.At(1000), pos).value();
	EXPECT_EQ(tree, hover.tree);
	EXPECT_EQ(500, hover.impact.relative_ms);
	EXPECT_EQ(Target::Libass, hover.target);
	ASSERT_EQ(2U, hover.writes.size());
	for (auto const& write : hover.writes) {
		bool x = write.field == field::BorderX;
		EXPECT_EQ(x ? 8 : 6, write.value);
		EXPECT_EQ(x ? 6 : 2, write.before.number);
		EXPECT_EQ(x ? R"(\xbord6)" : R"(\bord2)", tree->Slice(tree->Tags().at(write.before.source.value()).span));
	}
	EXPECT_EQ(ValueState::MissingContext, HoverAt(buffer.At({}), pos)->writes.at(0).state);
	EXPECT_EQ(9, document->Find(line.Id)->At(1000).runs.at(0).x.number);
	EXPECT_TRUE(workspace.Current(document));
	auto bad = Evaluate(ParseDialogueText(R"({\bord8px}A)"), {.target = Target::Libass});
	EXPECT_TRUE(DiagnosticsAt(bad, 6).empty());
	EXPECT_EQ((TextSpan{7, 2}), DiagnosticsAt(bad, 7).at(0).span);
	EXPECT_TRUE(DiagnosticsAt(bad, 9).empty());
	EXPECT_EQ(9U, ParameterChoices(*ParseDialogueText(R"({\an})"), 4).size());
	EXPECT_TRUE(ParameterChoices(*ParseDialogueText(R"({\an7})"), 4).empty());
}

TEST(ass_workspace, reset_dependencies_follow_target_braces_and_comments) {
	AssFile file;
	file.LoadDefault();
	auto *alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	file.Styles.push_back(*alt);
	auto& row = file.Events.front();
	row.Text = R"(A\{\rAlt}ABC)";
	auto *comment = new AssDialogue;
	comment->Text = R"(<!--{\rAlt}-->ABC)";
	file.Events.push_back(*comment);
	Workspace workspace;
	struct Case { Target target; int active, hidden; };
	for (auto const& [target, active, hidden] : {
			 Case{.target = Target::Libass, .active = comment->Id, .hidden = row.Id},
			 Case{.target = Target::VSFilter, .active = row.Id, .hidden = comment->Id},
			 Case{.target = Target::VSFilterMod, .active = row.Id, .hidden = comment->Id}}) {
		auto first = workspace.Update(file, 1, 1, target);
		alt->outline_w = 9;
		auto changed = workspace.Update(file, 1, 2, target);
		EXPECT_EQ((std::vector<int>{active}), changed->references.at(1));
		EXPECT_EQ(first->Find(hidden), changed->Find(hidden));
		EXPECT_EQ(5, first->Find(active)->At(0).runs.back().x.number);
		EXPECT_EQ(9, changed->Find(active)->At(0).runs.back().x.number);
		alt->outline_w = 5;
	}
}

TEST(ass_workspace, standard_reset_prefix_uses_the_effective_argument_without_claiming_mod_dependencies) {
	AssFile file;
	file.LoadDefault();
	auto *alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	file.Styles.push_back(*alt);
	auto& row = file.Events.front();
	row.Text = R"({\rnd(Alt)}ABC)";
	Workspace workspace;
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto event = workspace.Update(file, 1, 1, target)->Find(row.Id);
		EXPECT_TRUE(event->resets.contains("Alt"));
		EXPECT_FALSE(event->resets.contains("nd(Alt)"));
		EXPECT_EQ(5, event->At(0).runs.front().x.number);
	}
	auto mod = workspace.Update(file, 1, 1, Target::VSFilterMod)->Find(row.Id);
	EXPECT_TRUE(mod->resets.empty());
}

TEST(ass_workspace, reset_after_a_closed_transform_keeps_only_the_effective_name) {
	auto tree = ParseDialogueText(R"({\t(\clip(1,2,3,4)\rnd(Alt))}A)");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		std::vector<std::string> names;
		VisitBoundResets(tree, target, [&](std::string_view name) { names.emplace_back(name); });
		EXPECT_EQ(std::vector<std::string>{"Alt"}, names);
	}
}

TEST(ass_workspace, recovered_reset_names_follow_target_argument_boundaries) {
	auto check = [](Target target, char const *source, std::string_view expected) {
		SCOPED_TRACE(source);
		auto tree = ParseDialogueText(source);
		auto ops = Bind(*tree, target);
		ASSERT_EQ(1U, ops.size());
		EXPECT_EQ(expected, tree->Slice(ops.front().argument));
		EXPECT_NE(Binding::Exact, ops.front().binding);
	};
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		check(target, R"({\r((Alt))}ABC)", target == Target::VSFilterMod ? "(Alt)" : "(Alt");
		check(target, R"({\r(Alt}ABC)", "Alt");
		check(target, R"({\rMissing(Alt)tail}ABC)", "Alt");
	}
}

TEST(ass_workspace, spaced_reset_tracks_the_named_style_without_enabling_shared_font_edits) {
	AssFile file;
	file.LoadDefault();
	auto *alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	file.Styles.push_back(*alt);
	auto& row = file.Events.front();
	row.Text = R"({\ rAlt }ABC)";
	for (auto target : LanguageTargets{}.Models()) {
		Workspace workspace;
		auto first = workspace.Update(file, 1, 1, target);
		auto event = first->Find(row.Id)->Event();
		ASSERT_EQ(1u, event.resets.count("Alt"));
		EXPECT_EQ(5, event.At(0).runs.at(0).x.number);
		alt->outline_w = 7;
		auto changed = workspace.Update(file, 1, 2, target);
		EXPECT_EQ(7, changed->Find(row.Id)->At(0).runs.at(0).x.number);
		EXPECT_EQ(5, event.At(0).runs.at(0).x.number);
		EXPECT_THROW(FontEdit(file, {.line = row.Id}, {target}, {row.Id}, "Courier New"), TargetFailure);
		alt->outline_w = 5;
	}
}

TEST(ass_workspace, shared_font_checks_only_visible_exact_resets_in_each_target_view) {
	AssFile file;
	file.LoadDefault();
	auto *alt = new AssStyle;
	alt->name = "Alt";
	alt->UpdateData();
	file.Styles.push_back(*alt);
	auto& active = file.Events.front();
	active.Style = "Alt";
	auto *other = new AssDialogue;
	file.Events.push_back(*other);
	LineVersion version{.document = 1, .revision = 1, .line = active.Id};
	for (auto target : {Target::Libass, Target::VSFilter}) {
		SCOPED_TRACE(static_cast<int>(target));
		std::string hidden = target == Target::Libass ? R"(A\\{\rAlt}ABC)" : R"(<!--{\rAlt}-->ABC)";
		other->Text = hidden;
		FontEdit edit(file, version, {target}, {active.Id, other->Id}, "Courier New");
		EXPECT_EQ(1U, edit.References(0).size());
		other->Text = hidden + R"({\rAlt}D)";
		FontEdit mixed(file, version, {target}, {active.Id}, "Courier New");
		auto const& refs = mixed.References(0);
		ASSERT_EQ(2U, refs.size());
		EXPECT_EQ((std::vector<size_t>{hidden.size() + 3}), refs.back().resets);
		EXPECT_FALSE(mixed.Includes(refs.back()));
	}
}

TEST(ass_workspace, shared_font_declines_hidden_reset_in_another_style) {
	AssFile file;
	file.LoadDefault();
	auto alt = new AssStyle;
	alt->name = "Alt";
	file.Styles.push_back(*alt);
	file.Events.front().Style = "Alt";
	auto other = new AssDialogue;
	other->Text = R"({\ rAlt}ABC)";
	file.Events.push_back(*other);
	auto id = file.Events.front().Id;
	EXPECT_THROW(FontEdit(file, {.line = id}, {Target::Libass}, {id}, "Courier New"), TargetFailure);
}

TEST(ass_workspace, shared_font_requires_all_event_and_reset_references) {
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	auto alt = new AssStyle;
	alt->name = "Alt";
	file.Styles.push_back(*alt);
	auto second = new AssDialogue;
	second->Style = "Alt";
	second->Text = R"(X{\rDefault}Y{\rDefault}Z)";
	file.Events.push_back(*second);
	for (auto target : LanguageTargets{}.Models()) {
		Workspace workspace;
		auto snapshot = workspace.Update(file, 1, 1, target);
		LineVersion version{.line = first.Id};
		std::vector<int> ids{first.Id, second->Id};
		std::vector<Target> targets{target};
		FontEdit edit(file, version, targets, ids, "Courier New");
		auto const& plan = edit.References(0);
		EXPECT_TRUE(std::ranges::equal(plan, snapshot->references.at(0), {}, &StyleReference::id));
		ASSERT_EQ(2u, plan.size());
		EXPECT_EQ(first.Id, plan.front().id);
		EXPECT_EQ(second->Id, plan.back().id);
		EXPECT_EQ(2u, plan.back().resets.size());
		second->Text = "unchanged style";
		EXPECT_FALSE(edit.Publish(file, version, targets, ids, "font"));
		auto fresh = workspace.Update(file, 1, 2, target);
		FontEdit updated(file, version, targets, ids, "Courier New");
		EXPECT_EQ(1u, updated.References(0).size());
		EXPECT_TRUE(std::ranges::equal(updated.References(0), fresh->references.at(0), {}, &StyleReference::id));
		second->Text = R"(X{\rDefault}Y{\rDefault}Z)";
	}
}

TEST(ass_workspace, identities_dependencies_and_history) {
	AssFile file;
	auto style = new AssStyle;
	file.Styles.push_back(*style);
	auto alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 6;
	file.Styles.push_back(*alt);
	auto a = new AssDialogue;
	auto b = new AssDialogue;
	file.Events.push_back(*a);
	file.Events.push_back(*b);
	a->Text = R"({\rAlt\bord\t(0,0,\fs80)}A)";
	a->Start = 500;
	a->End = 2500;
	alt->fontsize = 40;
	b->Text = "B";
	Workspace workspace;
	auto update = [&](int rev) { return workspace.Update(file, 1, rev, Target::Libass); };
	auto initial = update(1);
	EXPECT_EQ((std::vector<int>{a->Id}), initial->references.at(1));
	auto row = initial->Find(a->Id);
	auto run = row->At(1500).runs.at(0);
	EXPECT_EQ(60, run.font_size.number);
	EXPECT_EQ(6, run.x.number);
	alt->outline_w = 8;
	auto changed = update(2);
	EXPECT_EQ(initial->Find(b->Id), changed->Find(b->Id));
	EXPECT_EQ(row->tree, changed->Find(a->Id)->tree);
	EXPECT_EQ(8, changed->Find(a->Id)->At({}).runs.at(0).x.number);
	EXPECT_EQ(6, row->At({}).runs.at(0).x.number);
	file.Events.splice(file.Events.begin(), file.Events, file.Events.iterator_to(*b));
	auto sorted = update(3);
	EXPECT_EQ(b->Id, sorted->order.front());
	EXPECT_EQ(changed->rows, sorted->rows);
	b->Text = "edit";
	auto edited = update(4);
	b->Text = "B";
	auto undo = update(3);
	b->Text = "edit";
	auto redo = update(4);
	EXPECT_EQ("B", undo->Find(b->Id)->tree->Source());
	EXPECT_FALSE(workspace.Current(edited));
	EXPECT_TRUE(workspace.Current(redo));
	auto xy = workspace.Update(file, 1, 4, Target::VSFilter);
	EXPECT_EQ(style->outline_w, xy->Find(a->Id)->At({}).runs.at(0).x.number);
	EXPECT_EQ(row->tree, xy->Find(a->Id)->tree);
	auto other = workspace.Update(file, 2, 4, Target::Libass);
	EXPECT_NE(row->tree, other->Find(a->Id)->tree);
	std::stop_source stopped;
	stopped.request_stop();
	EXPECT_FALSE(workspace.Update(file, 2, 5, Target::Libass, stopped.get_token()));
	EXPECT_TRUE(workspace.Current(other));
	workspace.Cancel();
	EXPECT_FALSE(workspace.Current(other));
	a->Text = R"({\t(0,1000,\clip(0,0,640,360)\rAlt)}A)";
	b->Text = R"({\rAlt }B)";
	auto bound = workspace.Update(file, 2, 5, Target::Libass);
	EXPECT_EQ((std::vector<int>{b->Id}), bound->references.at(1));
	EXPECT_EQ(style->outline_w, bound->Find(a->Id)->At(500).runs.at(0).x.number);
	EXPECT_EQ(8, bound->Find(b->Id)->At(500).runs.at(0).x.number);
	b->Text = "B";
	delete a;
	auto next = workspace.Update(file, 2, 5, Target::Libass);
	EXPECT_FALSE(next->references.contains(1));
	EXPECT_EQ(1u, next->rows.size());
	file.SetScriptInfo("WrapStyle", "2");
	EXPECT_EQ(2, workspace.Update(file, 2, 6, Target::Libass)->Find(b->Id)->At({}).runs.at(0).cursor.wrap.number);
}
