#include <gtest/gtest.h>

#include "style_render_cases.h"

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/ass_style_resolution.h"

#include <string>
#include <vector>

namespace style_resolution = aegisub::ass_style_resolution;

namespace {

std::string style_line(std::string const& name, std::string const& font) {
	return "Style: " + name + "," + font + ",48,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,-1,0,0,0,100,100,0,0,1,2,2,2,10,20,30,1";
}

AssStyle *add_style(AssFile& file, std::string const& name, std::string const& font = "Arial") {
	auto *style = new AssStyle(style_line(name, font));
	file.Styles.push_back(*style);
	return style;
}

AssDialogue *add_line(AssFile& file, std::string const& style, std::string const& text = "text") {
	auto *line = new AssDialogue;
	line->Style = style;
	line->Text = text;
	file.Events.push_back(*line);
	return line;
}

std::vector<style_resolution::StyleUsage> reset_usages(style_resolution::StyleResolutionGraph const& graph) {
	std::vector<style_resolution::StyleUsage> usages;
	for (auto const& usage : graph.usages) {
		if (usage.kind == style_resolution::StyleUsageKind::ResetTag)
			usages.push_back(usage);
	}
	return usages;
}

}

TEST(ass_style_resolution, simulated_targets_match_independent_renderer_colors) {
	for (auto const& sample : style_render::Cases) {
		SCOPED_TRACE(style_render::Script(sample));
		AssFile file;
		for (auto const& style : sample.styles) {
			auto *row = add_style(file, style.name);
			row->primary = agi::Color(style.color & 255, (style.color >> 8) & 255, style.color >> 16);
		}
		add_line(file, sample.event, std::string("{") + sample.overrides + "}text");
		auto graph = style_resolution::BuildStyleResolutionGraph(file);
		auto color = [&](style_resolution::Target target) {
			return target.row < 0 ? style_render::White : std::next(sample.styles.begin(), target.row)->color;
		};
		auto targets = graph.usages.back().targets;
		EXPECT_EQ(sample.libass, color(targets.libass));
		EXPECT_EQ(sample.vsfilter, color(targets.xy));
	}
}

TEST(ass_style_resolution, empty_definition_participates_in_default_lookup) {
	AssFile file;
	add_style(file, "Default");
	auto *winner = add_style(file, "", "Second");
	EXPECT_EQ(winner, file.GetStyle("Default"));
	EXPECT_EQ(winner, file.GetStyle(""));
	EXPECT_EQ(winner, style_resolution::ResolveResetStyle(file, "Default"));
}

TEST(ass_style_resolution, event_lookup_uses_last_renderer_match) {
	AssFile file;
	add_style(file, "Foo", "Arial");
	auto *winner = add_style(file, "*Foo", "Times New Roman");

	EXPECT_EQ(winner, style_resolution::ResolveEventStyle(file, "Foo"));
	EXPECT_EQ(winner, file.GetStyle("**Foo"));
}

TEST(ass_style_resolution, reset_lookup_is_strict_and_distinct_from_event_style_lookup) {
	AssFile file;
	add_style(file, "Default", "Arial");
	add_style(file, "default", "Times New Roman");
	add_line(file, "default", "{\\rdefault}x{\\rDefault}y{\\r*Default}z");

	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	ASSERT_EQ(2u, graph.styles.size());
	ASSERT_GE(graph.usages.size(), 1u);

	EXPECT_EQ(style_resolution::StyleUsageKind::EventStyle, graph.usages[0].kind);
	EXPECT_TRUE(graph.usages[0].resolved);
	EXPECT_EQ(0, graph.usages[0].resolved_style);

	auto resets = reset_usages(graph);
	ASSERT_EQ(3u, resets.size());
	EXPECT_EQ("default", resets[0].raw_name);
	EXPECT_EQ(1, resets[0].resolved_style);
	EXPECT_EQ("Default", resets[1].raw_name);
	EXPECT_EQ(0, resets[1].resolved_style);
	EXPECT_EQ("*Default", resets[2].raw_name);
	EXPECT_FALSE(resets[2].resolved);
}

TEST(ass_style_resolution, portable_choices_and_renderer_targets_are_distinct) {
	AssFile file;
	add_style(file, "Default");
	add_style(file, "Foo", "First");
	add_style(file, "foo");
	auto *winner = add_style(file, "*Foo", "Last");
	add_style(file, "default");
	add_style(file, "*Title");
	add_line(file, "**Foo", R"({\rFoo2}a{\r}b{\rMissing}c)");
	add_line(file, "FOO");
	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	EXPECT_EQ((std::vector<std::string>{"Default", "foo", "Foo", "Title"}), graph.Choices());
	EXPECT_EQ(winner, graph.Editable("**Foo"));
	EXPECT_EQ(nullptr, graph.Editable("Foo2"));
	EXPECT_TRUE(graph.Matches("**Foo", "Foo"));
	EXPECT_FALSE(graph.Matches("FOO", "Default"));
	ASSERT_EQ(5u, graph.usages.size());
	using Reason = style_resolution::Reason;
	EXPECT_EQ(Reason::EventFallback, graph.usages[1].targets.libass.reason);
	EXPECT_EQ(3, graph.usages[1].targets.libass.row);
	EXPECT_EQ(Reason::Alias, graph.usages[1].targets.xy.reason);
	EXPECT_EQ(1, graph.usages[1].targets.xy.row);
	EXPECT_EQ(Reason::BareReset, graph.usages[2].targets.xy.reason);
	EXPECT_EQ(Reason::EventFallback, graph.usages[3].targets.xy.reason);
	EXPECT_EQ(Reason::DefaultFallback, graph.usages[4].targets.xy.reason);
	EXPECT_FALSE(graph.usages[4].resolved);
}

TEST(ass_style_resolution, aliases_respect_occupied_suffix_and_identical_copies) {
	AssFile file;
	add_style(file, "Foo2");
	add_style(file, "Foo", "First");
	add_style(file, "Foo", "Last");
	add_style(file, "Title");
	add_style(file, "Title");
	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	EXPECT_EQ(1, graph.Event("Foo3").xy.row);
	EXPECT_EQ(0, graph.Event("Foo2").xy.row);
	EXPECT_EQ(style_resolution::Reason::Builtin, graph.Event("Title2").xy.reason);
	EXPECT_EQ(nullptr, graph.Editable("Title"));
	EXPECT_EQ((std::vector<std::string>{"Foo2", "Foo", "Title"}), graph.Choices());
}

TEST(ass_style_resolution, rename_targets_the_definition_used_by_each_reference) {
	AssFile file;
	auto *shadowed = add_style(file, "Foo", "First");
	auto *winner = add_style(file, "*Foo", "Last");
	auto *line = add_line(file, "Foo", R"({\pos( 1, 2 )}{\rFoo}x{\r*Foo}y{\r}z)");
	EXPECT_FALSE(style_resolution::UpdateStyleReferences(file, *shadowed, nullptr));
	ASSERT_TRUE(style_resolution::UpdateStyleReferences(file, *winner, nullptr));
	EXPECT_EQ("Foo", line->Style.get());
	EXPECT_EQ(R"({\pos( 1, 2 )}{\rFoo}x{\r*Foo}y{\r}z)", line->Text.get());

	std::string const name = "*New";
	EXPECT_TRUE(style_resolution::UpdateStyleReferences(file, *winner, &name));
	EXPECT_EQ(name, line->Style.get());
	EXPECT_EQ(R"({\pos( 1, 2 )}{\rNew}x{\r*Foo}y{\r}z)", line->Text.get());
}

TEST(ass_style_resolution, rename_writes_the_serializable_name_to_events_and_strict_resets) {
	AssFile file;
	auto *style = add_style(file, "Original");
	auto *line = add_line(file, "Original", R"({\rOriginal}text)");
	std::string const name = "*Other,Family";
	ASSERT_TRUE(style_resolution::UpdateStyleReferences(file, *style, &name));
	style->name = name;
	style->UpdateData();
	EXPECT_EQ("*Other;Family", style->name);
	EXPECT_EQ(style->name, line->Style.get());
	EXPECT_EQ(R"({\rOther;Family}text)", line->Text.get());
}

TEST(ass_style_resolution, rename_keeps_strict_reset_separate_from_event_default) {
	AssFile file;
	auto *event = add_style(file, "Default");
	auto *reset = add_style(file, "default");
	auto *line = add_line(file, "default", R"({\rdefault}x{\rDefault}y)");
	std::string const name = "Other";
	EXPECT_TRUE(style_resolution::UpdateStyleReferences(file, *reset, &name));
	EXPECT_EQ("default", line->Style.get());
	EXPECT_EQ(R"({\rOther}x{\rDefault}y)", line->Text.get());
	EXPECT_TRUE(style_resolution::UpdateStyleReferences(file, *event, &name));
	EXPECT_EQ(name, line->Style.get());
	EXPECT_EQ(R"({\rOther}x{\rOther}y)", line->Text.get());
}

TEST(ass_style_resolution, rename_does_not_insert_override_syntax_into_resets) {
	AssFile file;
	auto *style = add_style(file, "Foo");
	auto *line = add_line(file, "Foo", R"({\rFoo\b1}text)");
	std::string name = R"(Title\rOther)";
	ASSERT_TRUE(style_resolution::UpdateStyleReferences(file, *style, &name));
	EXPECT_EQ(name, line->Style.get());
	EXPECT_EQ(R"({\rFoo\b1}text)", line->Text.get());
}

TEST(ass_style_resolution, spaced_resets_keep_exact_name_ranges_during_rename) {
	AssFile file;
	add_style(file, "Default");
	auto *style = add_style(file, "Alt");
	auto *line = add_line(file, "Default", "中{\\ rAlt \\i1}A{\\\trAlt}B{\\r Alt}C{\\rAlt\t}D");
	auto resets = reset_usages(style_resolution::BuildStyleResolutionGraph(file));
	ASSERT_EQ(4U, resets.size());
	for (auto index : {0U, 1U, 3U}) {
		auto const& use = resets[index];
		EXPECT_EQ("Alt", use.raw_name);
		EXPECT_EQ("Alt", line->Text.get().substr(use.offset, use.raw_name.size()));
		EXPECT_EQ(1, use.resolved_style);
		EXPECT_EQ(use.targets.libass, use.targets.xy);
	}
	EXPECT_FALSE(resets[2].resolved);
	std::string name = "Longer";
	ASSERT_TRUE(style_resolution::UpdateStyleReferences(file, *style, &name));
	EXPECT_EQ("中{\\ rLonger \\i1}A{\\\trLonger}B{\\r Alt}C{\\rLonger\t}D", line->Text.get());
}

TEST(ass_style_resolution, targeted_rewrites_preserve_other_bytes_and_unparsed_resets) {
	AssFile file;
	add_style(file, "Default");
	add_style(file, "Foo");
	add_style(file, "*Foo", "Blue");
	auto *line = add_line(file, "Default", R"({\pos( 1, 2 )\rFoo2\i1}A{\rFoo2}B{\r}C{\t(0,100,\rFoo)}D)");
	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	ASSERT_EQ(5u, graph.usages.size());
	ASSERT_EQ(style_resolution::Reason::Unknown, graph.usages.back().targets.xy.reason);
	style_resolution::RewriteReferences(graph, {{1, "Default"}, {2, "Foo"}});
	EXPECT_EQ(R"({\pos( 1, 2 )\rDefault\i1}A{\rFoo}B{\r}C{\t(0,100,\rFoo)}D)", line->Text.get());
}

TEST(ass_style_resolution, identical_duplicates_are_one_choice_but_have_no_unique_editor) {
	AssFile file;
	add_style(file, "TitleLong");
	add_style(file, "Title");
	add_style(file, "Title");
	add_style(file, "中文");
	auto *comment = add_line(file, "Title", R"({\rTitle2}x)");
	comment->Comment = true;
	auto before = style_resolution::BuildStyleResolutionGraph(file);
	EXPECT_EQ((std::vector<std::string>{"TitleLong", "Title", "中文"}), before.Choices());
	EXPECT_EQ(nullptr, before.Editable("Title"));
	EXPECT_TRUE(before.usages.back().comment);
	EXPECT_EQ(style_resolution::Reason::EventFallback, before.usages.back().targets.xy.reason);
	std::next(file.Styles.begin())->italic = true;
	auto after = style_resolution::BuildStyleResolutionGraph(file);
	EXPECT_EQ(style_resolution::Reason::Alias, after.usages.back().targets.xy.reason);
	EXPECT_EQ(1, after.usages.back().targets.xy.row);
}

TEST(ass_style_resolution, preview_keeps_original_identity_across_moves_and_deletes) {
	AssFile file;
	add_style(file, "Other");
	add_style(file, "Default");
	add_style(file, "Foo", "Arial");
	add_style(file, "*Foo", "Times New Roman");
	add_line(file, "Foo", R"({\rFoo2}x)");
	auto before = style_resolution::BuildStyleResolutionGraph(file);
	AssFile copy(file);
	copy.Styles.splice(copy.Styles.end(), copy.Styles, std::next(copy.Styles.begin(), 2));
	auto moved = style_resolution::CompareReferences(before, style_resolution::BuildStyleResolutionGraph(copy), {0, 1, 3, 2});
	ASSERT_EQ(2u, moved.size());
	for (auto const& group : moved) {
		EXPECT_NE(group.before, group.after);
		EXPECT_EQ(group.raw == "Foo" ? 2 : 3, group.after.xy.row);
	}
	delete &copy.Styles.front();
	delete &copy.Styles.back();
	delete &copy.Styles.back();
	auto removed = style_resolution::CompareReferences(before, style_resolution::BuildStyleResolutionGraph(copy), {1});
	ASSERT_EQ(2u, removed.size());
	for (auto const& group : removed) EXPECT_EQ(1, group.after.libass.row);
}

TEST(ass_style_resolution, explicit_alias_equivalent_is_selectable_without_a_unique_editor) {
	AssFile file;
	add_style(file, "Foo", "Arial");
	add_style(file, "Foo", "Times New Roman");
	add_style(file, "Foo2", "Arial");
	auto graph = style_resolution::BuildStyleDefinitions(file);
	EXPECT_EQ((std::vector<std::string>{"Foo", "Foo2"}), graph.Choices());
	EXPECT_EQ(style_resolution::Reason::Direct, graph.Event("Foo2").xy.reason);
	EXPECT_EQ(nullptr, graph.Editable("Foo2"));
}

TEST(ass_style_resolution, overflowing_alias_suffix_does_not_wrap_to_zero) {
	AssFile file;
	add_style(file, "Foo4294967295", "Arial");
	add_style(file, "Foo4294967295", "Times New Roman");
	auto graph = style_resolution::BuildStyleDefinitions(file);
	EXPECT_EQ(style_resolution::Reason::Unknown, graph.Event("Foo4294967295").xy.reason);
	EXPECT_FALSE(graph.xy.contains("Foo0"));
}

TEST(ass_style_resolution, preview_tracks_displaced_alias_and_all_occurrences) {
	AssFile file;
	add_style(file, "Default");
	add_style(file, "Foo", "Green");
	add_style(file, "*Foo", "Blue");
	for (int i = 0; i < 1200; ++i) add_line(file, "Default", R"({\rFoo2\rFoo2}x{\r}y)");
	auto before = style_resolution::BuildStyleResolutionGraph(file);
	AssFile copy(file);
	delete &*std::next(copy.Styles.begin());
	auto after = style_resolution::BuildStyleResolutionGraph(copy);
	auto groups = style_resolution::CompareReferences(before, after, {0, 2});
	ASSERT_EQ(1u, groups.size());
	EXPECT_EQ(2400u, groups.front().uses.size());
	EXPECT_EQ(1200u, groups.front().lines.size());
	EXPECT_EQ(1, groups.front().before.xy.row);
	EXPECT_EQ(0, groups.front().after.xy.row);
	EXPECT_EQ(1200, groups.front().lines.back());
	EXPECT_EQ(3u, file.Styles.size());
}

TEST(ass_style_resolution, clean_plan_renames_starred_winner_and_updates_events) {
	AssFile file;
	auto *style = add_style(file, "*Foo");
	auto *line = add_line(file, "*Foo");
	add_line(file, "*Foo");
	add_line(file, "Foo");
	add_line(file, "*Foo");
	add_line(file, "*Foo");

	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	auto plan = style_resolution::BuildStyleCleanPlan(graph);
	ASSERT_EQ(1u, plan.renames.size());
	ASSERT_EQ(4u, plan.event_updates.size());
	EXPECT_EQ(style, plan.renames[0].style);
	EXPECT_EQ("Foo", plan.renames[0].new_name);
	EXPECT_EQ(line, plan.event_updates[0].line);
	EXPECT_EQ("*Foo", plan.event_updates[0].old_name);
	EXPECT_EQ("Foo", plan.event_updates[0].new_name);
	EXPECT_EQ("*Foo", plan.event_updates[0].resolved_style_name);
	EXPECT_EQ(1, plan.event_updates[0].line_number);

	style_resolution::ApplyStyleCleanPlan(plan);
	auto preview = style_resolution::CompareReferences(graph, style_resolution::BuildStyleResolutionGraph(file), {0});
	ASSERT_EQ(1u, preview.size());
	EXPECT_EQ((std::vector<int>{1, 2, 4, 5}), preview.front().lines);
	EXPECT_EQ("*Foo", preview.front().raw);
	EXPECT_EQ("Foo", preview.front().proposed);
	EXPECT_EQ(preview.front().before, preview.front().after);
	EXPECT_EQ("Foo", style->name);
	EXPECT_EQ("Foo", line->Style.get());
}

TEST(ass_style_resolution, clean_plan_preserves_distinct_shadowed_content) {
	AssFile file;
	add_style(file, "Foo", "Arial");
	add_style(file, "*Foo", "Times New Roman");
	add_line(file, "Foo");

	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	auto plan = style_resolution::BuildStyleCleanPlan(graph);
	ASSERT_EQ(2u, plan.renames.size());
	EXPECT_TRUE(plan.deletions.empty());

	style_resolution::ApplyStyleCleanPlan(plan);
	ASSERT_EQ(2u, file.Styles.size());
	EXPECT_EQ("Foo_old", file.Styles.front().name);
	EXPECT_EQ("Arial", file.Styles.front().font);
	EXPECT_EQ("Foo", file.Styles.back().name);
	EXPECT_EQ("Times New Roman", file.Styles.back().font);
	EXPECT_EQ("Foo", file.Events.front().Style.get());
}

TEST(ass_style_resolution, clean_plan_keeps_case_confusing_default_when_reset_tag_uses_it) {
	AssFile file;
	add_style(file, "Default", "Arial");
	add_style(file, "default", "Times New Roman");
	auto *line = add_line(file, "default", "{\\rdefault}x");

	auto graph = style_resolution::BuildStyleResolutionGraph(file);
	auto plan = style_resolution::BuildStyleCleanPlan(graph);
	ASSERT_EQ(1u, plan.event_updates.size());
	EXPECT_TRUE(plan.renames.empty());
	EXPECT_TRUE(plan.deletions.empty());

	style_resolution::ApplyStyleCleanPlan(plan);
	EXPECT_EQ("Default", line->Style.get());
	ASSERT_EQ(2u, file.Styles.size());
	auto *reset_style = style_resolution::ResolveResetStyle(file, "default");
	ASSERT_NE(nullptr, reset_style);
	EXPECT_EQ("Times New Roman", reset_style->font);
}
