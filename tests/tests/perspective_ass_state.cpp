#include <main.h>

#include "../../src/ass/workspace.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/perspective_ass_state.h"

#include <initializer_list>
#include <string>
#include <tuple>
#include <utility>

namespace {
using namespace perspective;

std::string StyleLine(
	std::string const& name,
	double scale_x = 100.0,
	double scale_y = 100.0,
	double angle = 0.0,
	int alignment = 2) {
	return "Style: " + name
		+ ",Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,"
		+ "-1,0,0,0," + FormatAssNumber(scale_x, 4)
		+ "," + FormatAssNumber(scale_y, 4)
		+ ",0," + FormatAssNumber(angle, 4)
		+ ",1,2,2," + std::to_string(alignment) + ",10,20,30,1";
}

AssStyle* AddStyle(
	AssFile& file,
	std::string const& name,
	double scale_x = 100.0,
	double scale_y = 100.0,
	double angle = 0.0,
	int alignment = 2) {
	auto* style = new AssStyle(StyleLine(name, scale_x, scale_y, angle, alignment));
	file.Styles.push_back(*style);
	return style;
}

AssDialogue MakeLine(std::string const& text, std::string const& style = "Default") {
	AssDialogue line;
	line.Start = 1000;
	line.End = 5000;
	line.Style = style;
	line.Text = text;
	return line;
}

AssStateResult Evaluate(AssFile const& file, AssDialogue const& line, std::int64_t time = 2000) {
	return PerspectiveEvent(file, line, {.width = 1920.0, .height = 1080.0}).At(time);
}

SolverCandidate Candidate(EvaluatedTransformState state) {
	SolverCandidate candidate;
	candidate.state = state;
	candidate.serialized.position = FormatAssPoint(state.position, 4);
	if (state.origin)
		candidate.serialized.origin = FormatAssPoint(*state.origin, 4);
	candidate.serialized.scale_x = FormatAssNumber(state.scale_x, 4);
	candidate.serialized.scale_y = FormatAssNumber(state.scale_y, 4);
	candidate.serialized.shear_x = FormatAssNumber(state.shear_x, 6);
	candidate.serialized.shear_y = FormatAssNumber(state.shear_y, 6);
	candidate.serialized.rotation_x = FormatAssNumber(state.rotation_x, 5);
	candidate.serialized.rotation_y = FormatAssNumber(state.rotation_y, 5);
	candidate.serialized.rotation_z = FormatAssNumber(state.rotation_z, 5);
	return candidate;
}
}

TEST(perspective_ass_state, language_transform_matches_explicit_geometry_without_granting_apply) {
	using namespace aegisub::ass;
	AssFile file;
	AddStyle(file, "Default", 112, 85, 15, 7);
	auto line = MakeLine(R"({\move(10,20,110,220,0,2000)\org(-5,40)\clip(1,2,300,400)\fax0.1\frx15\t(0,2000,\fscx150)}A)");
	auto legacy = Evaluate(file, line);
	ASSERT_TRUE(legacy);
	EXPECT_FALSE(legacy.CanApply());
	for (auto target : LanguageTargets{}.Models()) {
		auto inspect = [&](std::string const& text) { return InspectEvent(file, line, ParseDialogueText(text), target); };
		auto event = inspect(line.Text.get());
		EXPECT_FALSE(ReadLanguageTransform(event, 999));
		EXPECT_FALSE(ReadLanguageTransform(event, 5000));
		EXPECT_TRUE(event.At(2000).rectangle_clip.source);
		auto pose = ReadLanguageTransform(event, 2000);
		ASSERT_TRUE(pose);
		EXPECT_EQ(1000, pose->event_time_ms);
		EXPECT_EQ(7, pose->alignment);
		EXPECT_DOUBLE_EQ(60, pose->position.x);
		EXPECT_DOUBLE_EQ(120, pose->position.y);
		ASSERT_TRUE(pose->origin);
		EXPECT_DOUBLE_EQ(-5, pose->origin->x);
		EXPECT_DOUBLE_EQ(40, pose->origin->y);
		EXPECT_DOUBLE_EQ(131, pose->scale_x);
		EXPECT_DOUBLE_EQ(85, pose->scale_y);
		EXPECT_DOUBLE_EQ(15, pose->rotation_z);
		EXPECT_DOUBLE_EQ(legacy.value.transform.rotation_x, pose->rotation_x);
		EXPECT_DOUBLE_EQ(legacy.value.transform.shear_x, pose->shear_x);
		auto const colored = ReadLanguageTransform(inspect(R"({\pos(10,20)\fscx150}A{\c&H00FF00&}B)"), 2000);
		ASSERT_TRUE(colored);
		EXPECT_DOUBLE_EQ(150, colored->scale_x);
		for (auto text : {R"({\pos(10,20)\org(bad,0)}A)", R"({\pos(10,20)\vendor1}A)", R"({\pos(10,20)}A{\fscx150}B)", "A"})
			EXPECT_FALSE(ReadLanguageTransform(inspect(text), 2000)) << text;
	}
}

TEST(perspective_ass_state, zero_family_restores_event_font_and_preserves_visible_runs) {
	AssFile file;
	AddStyle(file, "Default")->font = "Courier New";
	AddStyle(file, "Alt")->font = "Times New Roman";
	for (auto const *text : {R"({\fnArial\fn0}A)", R"({\fnArial\fn0 }A)", "{\\fnArial\\fn0\t}A", R"(A{\fnArial\fn0}B)"}) {
		SCOPED_TRACE(text);
		auto const state = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(state) << DescribeAssStateError(state.error);
		EXPECT_TRUE(state.CanApply());
		EXPECT_EQ("Courier New", state.value.text_style.font_name);
	}
	auto const reset = Evaluate(file, MakeLine(R"({\rAlt\fnArial\fn0}A)"));
	ASSERT_TRUE(reset);
	EXPECT_FALSE(reset.CanApply());
	EXPECT_EQ("Courier New", reset.value.text_style.font_name);
	auto const explicit_family = Evaluate(file, MakeLine(R"({\fn0Font}A)"));
	ASSERT_TRUE(explicit_family);
	EXPECT_EQ("0Font", explicit_family.value.text_style.font_name);
}

TEST(perspective_ass_state, recovered_axis_suffix_is_preview_only) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\fscx150junk}A)", R"({\frz30junk}A)", R"({\fax0.1junk}A)", R"({\fsc150}A)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose);
		EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, pose.apply_blocker);
		EXPECT_FALSE(pose.CanApply());
		auto target = pose.value.transform;
		target.position.x += 10;
		auto const rewrite = RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
		EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
		EXPECT_TRUE(rewrite.text.empty());
	}
	for (auto const *text : {R"({\fscx+150}A)", R"({\fscx180\fsc}A)", R"({\fax1e-1}A)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose.CanApply());
		auto target = pose.value.transform;
		target.position.x += 10;
		EXPECT_TRUE(RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target)));
	}
}

TEST(perspective_ass_state, recovered_scalar_values_are_readable_but_not_writable) {
	AssFile file;
	AddStyle(file, "Default");
	struct Case {
		char const *text;
		double rotation, scale;
	};
	for (auto const& item : {Case{.text = R"({\frz12junk}A)", .rotation = 12, .scale = 100},
			Case{.text = R"({\fscx80(,150,2)}A)", .rotation = 0, .scale = 150}}) {
		SCOPED_TRACE(item.text);
		auto const pose = Evaluate(file, MakeLine(item.text));
		ASSERT_TRUE(pose);
		EXPECT_DOUBLE_EQ(item.rotation, pose.value.transform.rotation_z);
		EXPECT_DOUBLE_EQ(item.scale, pose.value.transform.scale_x);
		EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, pose.apply_blocker);
		EXPECT_FALSE(pose.CanApply());
		auto target = pose.value.transform;
		target.position.x += 10;
		auto const rewrite = RewritePerspectiveTags(item.text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
		EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
		EXPECT_TRUE(rewrite.text.empty());
	}
}

TEST(perspective_ass_state, recovered_position_and_origin_are_preview_only) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\pos(50junk,80)}ABC)", R"({\pos(50,,80)}ABC)", R"({\pos(50,80}ABC)",
			R"({\pos(50,80)\org(20junk,30)}ABC)", R"({\pos(50,80)\org(20,,30)}ABC)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose);
		EXPECT_DOUBLE_EQ(50, pose.value.transform.position.x);
		EXPECT_DOUBLE_EQ(80, pose.value.transform.position.y);
		if (std::string_view(text).find("\\org") != std::string_view::npos) {
			ASSERT_TRUE(pose.value.transform.origin);
			EXPECT_DOUBLE_EQ(20, pose.value.transform.origin->x);
			EXPECT_DOUBLE_EQ(30, pose.value.transform.origin->y);
		}
		EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, pose.apply_blocker);
		EXPECT_FALSE(pose.CanApply());
		auto target = pose.value.transform;
		target.position.x += 10;
		auto const rewrite = RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
		EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
		EXPECT_TRUE(rewrite.text.empty());
	}
	auto const exact = Evaluate(file, MakeLine(R"({\pos(+50,80)\org(20,30)}ABC)"));
	EXPECT_TRUE(exact.CanApply());
}

TEST(perspective_ass_state, recovered_pose_and_reset_are_preview_only) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt", 125, 110, 17);
	auto const line = MakeLine(R"({\frx10(50)\fscx80(150)\fax0.1(0.5)}ABC)");
	auto const pose = Evaluate(file, line);
	ASSERT_TRUE(pose);
	EXPECT_DOUBLE_EQ(50, pose.value.transform.rotation_x);
	EXPECT_DOUBLE_EQ(150, pose.value.transform.scale_x);
	EXPECT_DOUBLE_EQ(0.5, pose.value.transform.shear_x);
	EXPECT_FALSE(pose.CanApply());
	auto target = pose.value.transform;
	target.position.x += 10;
	auto const rewrite = RewritePerspectiveTags(line.Text.get(), pose.value.transform, pose.value.event_style_transform, Candidate(target));
	EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
	EXPECT_TRUE(rewrite.text.empty());
	auto const reset = Evaluate(file, MakeLine(R"({\rMissing(Alt)}ABC)"));
	ASSERT_TRUE(reset);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, reset.apply_blocker);
	EXPECT_DOUBLE_EQ(125, reset.value.transform.scale_x);
	EXPECT_DOUBLE_EQ(17, reset.value.transform.rotation_z);
}

TEST(perspective_ass_state, transform_forms_sample_geometry_without_authorizing_writes) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const& [prefix, expected] : {std::pair{"", 4.}, {"2,", 1.}, {"0,2000,", 8.}, {"0,2000,2,", 4.}, {"0,", 16.}}) {
		SCOPED_TRACE(prefix);
		auto const pose = Evaluate(file, MakeLine(std::string("{\\t(") + prefix + "\\frx16)}A"));
		ASSERT_TRUE(pose);
		EXPECT_DOUBLE_EQ(expected, pose.value.transform.rotation_x);
		EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, pose.apply_blocker);
	}
}

TEST(perspective_ass_state, animated_pose_reads_the_inner_scalar_argument) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\t(0,2000,\frx10(50))}ABC)", R"({\t(0,2000,\frx50)}ABC)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose);
		EXPECT_DOUBLE_EQ(25, pose.value.transform.rotation_x);
		EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, pose.apply_blocker);
	}
}

TEST(perspective_ass_state, inherits_geometry_across_blocks_and_applies_axis_overrides_in_order) {
	AssFile file;
	AddStyle(file, "Default");
	auto line = MakeLine(
		"{\\fscx120\\bord3\\xbord5\\shad4\\yshad-2}a"
		"{\\c&H112233&}b");

	auto const result = Evaluate(file, line);
	ASSERT_TRUE(result) << DescribeAssStateError(result.error);
	EXPECT_EQ(2u, result.value.geometry_run_count);
	EXPECT_DOUBLE_EQ(120.0, result.value.transform.scale_x);
	EXPECT_DOUBLE_EQ(5.0, result.value.transform.outline_x);
	EXPECT_DOUBLE_EQ(3.0, result.value.transform.outline_y);
	EXPECT_DOUBLE_EQ(4.0, result.value.transform.shadow_x);
	EXPECT_DOUBLE_EQ(-2.0, result.value.transform.shadow_y);
}

TEST(perspective_ass_state, ignored_transform_motion_still_blocks_rewriting) {
	AssFile file;
	AddStyle(file, "Default");
	auto const *const text = R"({\t(0,1,2,3,\move(10,20,40,50))\pos(300,100)}A)";
	auto const pose = Evaluate(file, MakeLine(text));
	ASSERT_TRUE(pose);
	EXPECT_DOUBLE_EQ(300, pose.value.transform.position.x);
	EXPECT_EQ(AssApplyBlocker::UnsupportedMove, pose.apply_blocker);
	auto target = pose.value.transform;
	target.position.x += 10;
	auto const rewrite = RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedMove, rewrite.error);
}

TEST(perspective_ass_state, ignores_bad_arity_before_valid_placement_without_granting_move_edits) {
	AssFile file;
	AddStyle(file, "Default");
	auto const fixed = Evaluate(file, MakeLine(R"({\move(50,80,150,80,100)\pos(250,80)}ABC)"), 1500);
	ASSERT_TRUE(fixed) << DescribeAssStateError(fixed.error);
	EXPECT_DOUBLE_EQ(250, fixed.value.transform.position.x);
	EXPECT_DOUBLE_EQ(80, fixed.value.transform.position.y);
	EXPECT_EQ(AssApplyBlocker::UnsupportedMove, fixed.apply_blocker);
	EXPECT_FALSE(fixed.CanApply());
	auto const moving = Evaluate(file, MakeLine(R"({\pos(1)\move(50,80,150,80,900,100)}ABC)"), 1500);
	ASSERT_TRUE(moving) << DescribeAssStateError(moving.error);
	EXPECT_DOUBLE_EQ(100, moving.value.transform.position.x);
	EXPECT_DOUBLE_EQ(80, moving.value.transform.position.y);
	EXPECT_FALSE(moving.CanApply());
}

TEST(perspective_ass_state, rejects_failed_coordinate_and_time_conversions_before_apply) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\move(50,80,150,80,bad,900)}ABC)", R"({\move(50,80,150,80,100,4294967297)}ABC)",
					  R"({\pos(bad,80)\pos(250,80)}ABC)", R"({\org(1e400,80)}ABC)"}) {
		SCOPED_TRACE(text);
		auto const result = Evaluate(file, MakeLine(text), 1500);
		EXPECT_EQ(AssStateError::InvalidGeometryParameter, result.error);
		EXPECT_FALSE(result.CanApply());
	}
}

TEST(perspective_ass_state, follows_first_alignment_and_renderer_clamps) {
	AssFile file;
	AddStyle(file, "Default");

	auto const ssa_first = Evaluate(file, MakeLine("{\\a1\\an7}text"));
	ASSERT_TRUE(ssa_first);
	EXPECT_EQ(1, ssa_first.value.transform.alignment);
	EXPECT_DOUBLE_EQ(10.0, ssa_first.value.transform.position.x);

	auto const ass_first = Evaluate(file, MakeLine("{\\an7\\a1}text"));
	ASSERT_TRUE(ass_first);
	EXPECT_EQ(7, ass_first.value.transform.alignment);

	auto const a4 = Evaluate(file, MakeLine("{\\a4}text"));
	ASSERT_TRUE(a4) << DescribeAssStateError(a4.error);
	EXPECT_EQ(7, a4.value.transform.alignment);
	auto const a8 = Evaluate(file, MakeLine("{\\a8}text"));
	ASSERT_TRUE(a8) << DescribeAssStateError(a8.error);
	EXPECT_EQ(7, a8.value.transform.alignment);

	auto const clamped = Evaluate(
		file, MakeLine("{\\bord-2\\xbord-3\\ybord-4"
			"\\xshad-6\\shad-5\\yshad-7}text"));
	ASSERT_TRUE(clamped);
	EXPECT_DOUBLE_EQ(0.0, clamped.value.transform.outline_x);
	EXPECT_DOUBLE_EQ(0.0, clamped.value.transform.outline_y);
	EXPECT_DOUBLE_EQ(0.0, clamped.value.transform.shadow_x);
	EXPECT_DOUBLE_EQ(-7.0, clamped.value.transform.shadow_y);
}

TEST(perspective_ass_state, evaluates_named_resets_read_only_and_supports_bare_resets) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt", 125.0, 100.0);

	auto equivalent = MakeLine("{\\fscx125}a{\\rAlt}b");
	auto equivalent_result = Evaluate(file, equivalent);
	ASSERT_TRUE(equivalent_result) << DescribeAssStateError(equivalent_result.error);
	EXPECT_DOUBLE_EQ(125.0, equivalent_result.value.transform.scale_x);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, equivalent_result.apply_blocker);
	EXPECT_FALSE(equivalent_result.CanApply());

	auto line_wide = MakeLine("{\\pos(100,200)\\an7\\fscx125}a{\\rAlt}b");
	auto line_wide_result = Evaluate(file, line_wide);
	ASSERT_TRUE(line_wide_result) << DescribeAssStateError(line_wide_result.error);
	EXPECT_DOUBLE_EQ(100.0, line_wide_result.value.transform.position.x);
	EXPECT_EQ(7, line_wide_result.value.transform.alignment);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, line_wide_result.apply_blocker);

	auto mixed = MakeLine("{\\fscx125}a{\\r}b");
	auto mixed_result = Evaluate(file, mixed);
	EXPECT_EQ(AssStateError::MixedGeometryRuns, mixed_result.error);

	auto missing = MakeLine("{\\rMissing}text");
	auto missing_result = Evaluate(file, missing);
	EXPECT_EQ(AssStateError::MissingResetStyle, missing_result.error);
	auto recovered = MakeLine("{\\rMissing}{\\r}text");
	auto recovered_result = Evaluate(file, recovered);
	ASSERT_TRUE(recovered_result);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, recovered_result.apply_blocker);
	auto trailing = MakeLine("text{\\rMissing}");
	auto trailing_result = Evaluate(file, trailing);
	ASSERT_TRUE(trailing_result);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, trailing_result.apply_blocker);

	auto bare = MakeLine("{\\fscx125}{\\r}text");
	auto bare_result = Evaluate(file, bare);
	ASSERT_TRUE(bare_result);
	EXPECT_EQ(AssApplyBlocker::None, bare_result.apply_blocker);
	EXPECT_TRUE(bare_result.CanApply());
	EXPECT_DOUBLE_EQ(100.0, bare_result.value.transform.scale_x);

	auto mixed_font = MakeLine("a{\\fs100}b");
	EXPECT_EQ(AssStateError::MixedGeometryRuns, Evaluate(file, mixed_font).error);

	auto relative_equivalent = MakeLine("{\\fs+10}a{\\fs96}b");
	ASSERT_TRUE(Evaluate(file, relative_equivalent));
	auto relative_mixed = MakeLine("{\\fs10}a{\\fs+10}b");
	EXPECT_EQ(AssStateError::MixedGeometryRuns, Evaluate(file, relative_mixed).error);
}

TEST(perspective_ass_state, evaluates_dynamic_geometry_read_only_and_allows_visual_animation) {
	AssFile file;
	AddStyle(file, "Default");

	auto move = MakeLine("{\\move(0,0,100,100)}text");
	auto move_result = Evaluate(file, move, 2000);
	ASSERT_TRUE(move_result) << DescribeAssStateError(move_result.error);
	EXPECT_EQ(AssApplyBlocker::UnsupportedMove, move_result.apply_blocker);
	EXPECT_FALSE(move_result.CanApply());
	EXPECT_DOUBLE_EQ(25.0, move_result.value.transform.position.x);
	EXPECT_DOUBLE_EQ(25.0, move_result.value.transform.position.y);

	auto animated_geometry = MakeLine("{\\t(0,1000,\\frx20)}text");
	auto animated_result = Evaluate(file, animated_geometry, 1500);
	ASSERT_TRUE(animated_result) << DescribeAssStateError(animated_result.error);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		animated_result.apply_blocker);
	EXPECT_FALSE(animated_result.CanApply());
	EXPECT_DOUBLE_EQ(10.0, animated_result.value.transform.rotation_x);
	auto accelerated = MakeLine("{\\t(0,1000,2,\\fscx200)}text");
	auto accelerated_result = Evaluate(file, accelerated, 1500);
	ASSERT_TRUE(accelerated_result);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		accelerated_result.apply_blocker);
	EXPECT_DOUBLE_EQ(125.0, accelerated_result.value.transform.scale_x);

	auto animated_colour = MakeLine("{\\t(0,1000,\\alpha&H80&)\\fscx120}text");
	auto colour_result = Evaluate(file, animated_colour);
	ASSERT_TRUE(colour_result) << DescribeAssStateError(colour_result.error);
	EXPECT_TRUE(colour_result.CanApply());
	EXPECT_DOUBLE_EQ(120.0, colour_result.value.transform.scale_x);
}

class perspective_font_switch : public testing::TestWithParam<char const *> {};

TEST_P(perspective_font_switch, font_switches_follow_the_effective_slot_in_the_preview) {
	AssFile file;
	AddStyle(file, "Default");
	auto const result = Evaluate(file, MakeLine(GetParam()));
	ASSERT_TRUE(result);
	auto const& font = result.value.text_style;
	EXPECT_EQ(700, font.font_weight);
	EXPECT_TRUE(font.italic);
	EXPECT_TRUE(font.underline);
	EXPECT_TRUE(font.strikeout);
	EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, result.apply_blocker);
}

INSTANTIATE_TEST_SUITE_P(perspective_ass_state, perspective_font_switch,
	testing::Values(R"({\b0(1)\i0(1)\u0(1)\s0(1)}A)", R"({\b(,1)\i(,1)\u(,1)\s(,1)}A)",
		R"({\b0(,1)note\i0(,1)note\u0(,1)note\s0(,1)note}A)"));

TEST(perspective_ass_state, recovered_modifier_tail_stays_inside_the_transform) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto text : {R"({\t(0,2000,\r(\frz45))}A)", R"({\t(0,2000,\fsc(\frz45))}A)", R"({\t(0,2000,\fs(\frz45))}A)",
		 R"({\t(0,2000,\q(,\frz45))}A)"}) {
		SCOPED_TRACE(text);
		auto const preview = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(preview);
		EXPECT_DOUBLE_EQ(22.5, preview.value.transform.rotation_z);
		EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, preview.apply_blocker);
	}
	auto const padded = Evaluate(file, MakeLine(R"({\t(0,2000,\r(\ frz45))}A)"));
	ASSERT_TRUE(padded);
	EXPECT_DOUBLE_EQ(0, padded.value.transform.rotation_z);
	EXPECT_FALSE(padded.CanApply());
	auto const outside = Evaluate(file, MakeLine(R"({\fs(\frz45)}A)"));
	ASSERT_TRUE(outside);
	EXPECT_DOUBLE_EQ(0, outside.value.transform.rotation_z);
	EXPECT_FALSE(outside.CanApply());
}

TEST(perspective_ass_state, recovered_tail_uses_editor_slots_once_and_keeps_strict_names) {
	AssFile file;
	AddStyle(file, "Default");
	auto const missing = Evaluate(file, MakeLine(R"({\t(0,2000,\r(\r(\frz45)))}A)"));
	EXPECT_EQ(AssStateError::MissingResetStyle, missing.error);
	for (auto const& [tail, expected] : {std::pair{R"(\fs(\frz45))", 0.}, {R"(\frz10(50))", 5.},
		 {R"(\frz(,45))", 0.}, {R"(\frz45\t(0,2000,\ frx30))", 22.5}}) {
		SCOPED_TRACE(tail);
		auto const preview = Evaluate(file, MakeLine(std::string(R"({\t(0,2000,\r()") + tail + "))}A"));
		ASSERT_TRUE(preview);
		EXPECT_DOUBLE_EQ(0, preview.value.transform.rotation_x);
		EXPECT_DOUBLE_EQ(expected, preview.value.transform.rotation_z);
		EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, preview.apply_blocker);
	}
}

TEST(perspective_ass_state, recovered_tail_does_not_consume_transform_depth) {
	AssFile file;
	AddStyle(file, "Default");
	auto nested = [&](size_t depth, char const *body) {
		std::string text = "{";
		for (size_t i = 0; i < depth; ++i) text += "\\t(0,2000,";
		text.append(body).append(depth, ')').append("}A");
		return Evaluate(file, MakeLine(text));
	};
	auto const last = nested(31, R"(\r(\t(\frz45)))");
	ASSERT_TRUE(last);
	EXPECT_DOUBLE_EQ(11.25, last.value.transform.rotation_z);
	EXPECT_FALSE(last.CanApply());
	EXPECT_TRUE(nested(32, R"(\r(\t(\alpha&H80&)))"));
	EXPECT_EQ(AssStateError::InvalidGeometryParameter, nested(32, R"(\r(\t(\frz45)))").error);
}

TEST(perspective_ass_state, nested_font_arguments_are_not_reparsed) {
	AssFile file;
	AddStyle(file, "Default")->bold = false;
	auto const result = Evaluate(file, MakeLine(R"({\b((1))\i(0(1))\fs(48(25))}A)"));
	ASSERT_TRUE(result);
	EXPECT_EQ(400, result.value.text_style.font_weight);
	EXPECT_FALSE(result.value.text_style.italic);
	EXPECT_DOUBLE_EQ(48, result.value.text_style.font_size);
	EXPECT_FALSE(result.CanApply());
}

TEST(perspective_ass_state, font_arguments_cannot_become_geometry_commands) {
	AssFile file;
	AddStyle(file, "Default");
	auto const line = MakeLine(R"({\fs(cx150)\b(ord10)}A)");
	auto const result = Evaluate(file, line);
	ASSERT_TRUE(result);
	EXPECT_DOUBLE_EQ(100, result.value.transform.scale_x);
	EXPECT_DOUBLE_EQ(2, result.value.transform.outline_x);
	EXPECT_FALSE(result.CanApply());
	auto target = result.value.transform;
	target.position.x += 5;
	auto const rewrite = RewritePerspectiveTags(line.Text.get(), result.value.transform, result.value.event_style_transform, Candidate(target));
	EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
	EXPECT_TRUE(rewrite.text.empty());
}

TEST(perspective_ass_state, signed_font_size_uses_the_effective_slot_and_current_height) {
	AssFile file;
	AddStyle(file, "Default");
	auto const result = Evaluate(file, MakeLine(R"({\fs50\fs25(+2)}A)"));
	ASSERT_TRUE(result);
	EXPECT_DOUBLE_EQ(60, result.value.text_style.font_size);
	EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, result.apply_blocker);
	auto const skipped = Evaluate(file, MakeLine(R"({\fs( , 50)}A)"));
	ASSERT_TRUE(skipped);
	EXPECT_DOUBLE_EQ(50, skipped.value.text_style.font_size);
	EXPECT_FALSE(skipped.CanApply());
	auto const mixed = MakeLine(R"({\fs1(0)}A{\r}B)");
	auto const reset = Evaluate(file, mixed);
	ASSERT_TRUE(reset);
	EXPECT_FALSE(reset.CanApply());
	auto target = reset.value.transform;
	target.position.x += 5;
	auto const rewrite = RewritePerspectiveTags(mixed.Text.get(), reset.value.transform, reset.value.event_style_transform, Candidate(target));
	EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
	EXPECT_TRUE(rewrite.text.empty());
}

TEST(perspective_ass_state, animated_font_size_interpolates_before_testing_for_fallback) {
	AssFile file;
	AddStyle(file, "Default");
	auto const timed = Evaluate(file, MakeLine(R"({\fs50\t(0,2000,\fs+2)}A)"));
	ASSERT_TRUE(timed);
	EXPECT_DOUBLE_EQ(55, timed.value.text_style.font_size);
	auto const zero = Evaluate(file, MakeLine(R"({\fs50\t(0,2000,\fs1(0))}A)"));
	ASSERT_TRUE(zero);
	EXPECT_DOUBLE_EQ(25, zero.value.text_style.font_size);
	EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, timed.apply_blocker);
}

TEST(perspective_ass_state, samples_independent_axes_after_style_and_alias_resets) {
	AssFile file;
	AddStyle(file, "Default");
	auto *alt = AddStyle(file, "Alt", 125, 130, 17);
	alt->outline_w = 5;
	alt->spacing = 3;
	auto line = MakeLine(R"({\rAlt\frz10\fr\fscx60\fsc\xbord9\fsp1\xshad-4\t(0,2000,\fr37\ybord1\fscy150\fsp5\xshad-2)}A)");
	auto result = Evaluate(file, line, 2000);
	ASSERT_TRUE(result);
	EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation, result.apply_blocker);
	auto const& pose = result.value.transform;
	EXPECT_DOUBLE_EQ(27, pose.rotation_z);
	EXPECT_DOUBLE_EQ(125, pose.scale_x);
	EXPECT_DOUBLE_EQ(140, pose.scale_y);
	EXPECT_DOUBLE_EQ(9, pose.outline_x);
	EXPECT_DOUBLE_EQ(3, pose.outline_y);
	EXPECT_DOUBLE_EQ(-3, pose.shadow_x);
	EXPECT_DOUBLE_EQ(2, pose.shadow_y);
	EXPECT_DOUBLE_EQ(3, result.value.text_style.spacing);
}

TEST(perspective_ass_state, prepared_event_owns_inputs_and_samples_each_time_independently) {
	auto capture = [] {
		AssFile file;
		AddStyle(file, "Default");
		AddStyle(file, "Alt", 125, 90, 10);
		auto line = MakeLine(R"({\rAlt\move(10,20,110,220,0,2000)\t(0,2000,\frz50)}A)");
		return PerspectiveEvent(file, line, {.width = 1920, .height = 1080});
	};
	auto const event = capture();
	for (auto time : {3000, 1000, 2000, 1000}) {
		SCOPED_TRACE(time);
		auto const sample = event.At(time);
		ASSERT_TRUE(sample);
		auto const& state = sample.value.transform;
		EXPECT_EQ(time - 1000, state.event_time_ms);
		EXPECT_DOUBLE_EQ(10 + (time - 1000) / 20., state.position.x);
		EXPECT_DOUBLE_EQ(10 + (time - 1000) / 50., state.rotation_z);
		EXPECT_DOUBLE_EQ(125, state.scale_x);
		EXPECT_EQ(AssApplyBlocker::UnsupportedMove, sample.apply_blocker);
	}
	EXPECT_EQ(AssStateError::InvalidCaptureTime, event.At(5000).error);
}

TEST(perspective_ass_state, carries_capture_time_and_rejects_out_of_event_evaluation) {
	AssFile file;
	AddStyle(file, "Default");
	auto line = MakeLine("text");

	auto const result = Evaluate(file, line, 3456);
	ASSERT_TRUE(result);
	EXPECT_EQ(2456, result.value.transform.event_time_ms);
	EXPECT_EQ(AssStateError::InvalidCaptureTime, Evaluate(file, line, 5000).error);
}

TEST(perspective_ass_state, recovered_cursor_values_do_not_authorize_geometry_edits) {
	AssFile file;
	AddStyle(file, "Default");
	file.SetScriptInfo("WrapStyle", "0");
	for (auto const *text : {R"({\p0(1)\pbo3(12)\q0(2)}m 0 0 l 100 0 100 20 0 20)",
	                         R"({\p(,1)\pbo(,12)\q(,2)}m 0 0 l 100 0 100 20 0 20)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose);
		auto const& state = pose.value;
		EXPECT_EQ(std::make_tuple(1, 12, 2),
		          std::tie(state.drawing_scale, state.drawing_baseline_offset, state.text_style.wrap_style));
		EXPECT_FALSE(pose.CanApply());
	}
}

TEST(perspective_ass_state, negative_drawing_level_previews_text_without_allowing_writes) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt");
	auto const pose = Evaluate(file, MakeLine(R"({\p1(-1)}ABC)"));
	ASSERT_TRUE(pose);
	EXPECT_FALSE(pose.value.drawing_mode);
	EXPECT_EQ(0, pose.value.drawing_scale);
	EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, pose.apply_blocker);
	auto const reset = Evaluate(file, MakeLine(R"({\p1(-1)\rAlt}ABC)"));
	ASSERT_TRUE(reset);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, reset.apply_blocker);
}

TEST(perspective_ass_state, recovered_wrap_keeps_named_reset_diagnostics_in_either_order) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt");
	for (auto const *text : {R"({\rAlt\q(,1)}ABC)", R"({\q0(2)}{\rAlt}ABC)"}) {
		SCOPED_TRACE(text);
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose);
		EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, pose.apply_blocker);
		auto target = pose.value.transform;
		target.position.x += 10;
		auto const rewrite = RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
		EXPECT_EQ(RewriteError::UnsupportedNamedReset, rewrite.error);
		EXPECT_TRUE(rewrite.text.empty());
	}
}

TEST(perspective_ass_state, recovered_charset_is_preview_only) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\fe1(128)}ABC)", R"({\fe(,128)note}ABC)"}) {
		auto const pose = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(pose) << text;
		EXPECT_EQ(128, pose.value.text_style.encoding);
		EXPECT_FALSE(pose.CanApply());
	}
}

void ExpectPreviewOnlyLayout(AssFile& file, char const *text) {
	SCOPED_TRACE(text);
	auto const pose = Evaluate(file, MakeLine(text));
	ASSERT_TRUE(pose);
	EXPECT_TRUE(pose.recovered_layout);
	EXPECT_FALSE(pose.CanApply());
	auto target = pose.value.transform;
	target.position.x += 10;
	auto const rewrite = RewritePerspectiveTags(text, pose.value.transform, pose.value.event_style_transform, Candidate(target));
	EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
	EXPECT_TRUE(rewrite.text.empty());
}

TEST(perspective_ass_state, malformed_charset_cannot_authorize_a_rewrite) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\fe(128}A)", R"({\fe(1e2)}A)", R"({\fe1e2}A)", R"({\fe(1.5)}A)", R"({\fe(128,255)}A)"}) {
		ExpectPreviewOnlyLayout(file, text);
	}
	EXPECT_TRUE(Evaluate(file, MakeLine(R"({\fe128}A)")).CanApply());
}

TEST(perspective_ass_state, exact_syntax_does_not_authorize_an_unresolved_font_switch) {
	using namespace aegisub::ass;
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\fe-1}A)", R"({\b901}A)", R"({\u2}A)", R"({\i1.2}A)"}) {
		ExpectPreviewOnlyLayout(file, text);
	}
	auto const encoding = Evaluate(file, MakeLine(R"({\fe-1}A)"));
	ASSERT_TRUE(encoding.geometry_issue);
	EXPECT_EQ(Target::VSFilter, encoding.geometry_issue->target);
	EXPECT_EQ(field::Encoding, encoding.geometry_issue->fields);
	EXPECT_TRUE(Evaluate(file, MakeLine(R"({\fe128\b900\i1\u0}A)")).CanApply());
}

TEST(perspective_ass_state, disputed_brace_blocks_are_preview_only) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"(A\{comment}NB)", R"(A\\{comment}NB)"}) {
		ExpectPreviewOnlyLayout(file, text);
	}
}

TEST(perspective_ass_state, drawing_mode_is_part_of_mixed_run_detection) {
	AssFile file;
	AddStyle(file, "Default");
	file.SetScriptInfo("WrapStyle", "2");
	auto drawing = MakeLine("{\\p1}m 0 0 l 10 10");
	auto drawing_result = Evaluate(file, drawing);
	ASSERT_TRUE(drawing_result);
	EXPECT_TRUE(drawing_result.value.drawing_mode);
	EXPECT_EQ(1, drawing_result.value.drawing_scale);
	auto offset = MakeLine("{\\p1\\pbo12}m 0 0 l 10 10");
	auto offset_result = Evaluate(file, offset);
	ASSERT_TRUE(offset_result);
	EXPECT_DOUBLE_EQ(12.0, offset_result.value.drawing_baseline_offset);
	auto reset = MakeLine("{\\p1\\pbo12\\q3\\r}m 0 0 l 10 10");
	auto reset_result = Evaluate(file, reset);
	ASSERT_TRUE(reset_result) << DescribeAssStateError(reset_result.error);
	EXPECT_TRUE(reset_result.value.drawing_mode);
	EXPECT_EQ(1, reset_result.value.drawing_scale);
	EXPECT_DOUBLE_EQ(12.0, reset_result.value.drawing_baseline_offset);

	auto mixed = MakeLine("text{\\p1}m 0 0 l 10 10");
	EXPECT_EQ(AssStateError::MixedGeometryRuns, Evaluate(file, mixed).error);
	auto mixed_wrap = MakeLine("a{\\q0}b");
	EXPECT_EQ(AssStateError::MixedGeometryRuns, Evaluate(file, mixed_wrap).error);
	auto empty_wrap_reset = MakeLine("{\\q0}a{\\q}b");
	EXPECT_EQ(AssStateError::MixedGeometryRuns, Evaluate(file, empty_wrap_reset).error);
}

TEST(perspective_ass_state, rewrite_keeps_authored_boundaries_and_refusal_order) {
	EvaluatedTransformState source;
	source.position = {.x = 100, .y = 200};
	auto target = source;
	target.position.x += 10;
	auto const candidate = Candidate(target);
	for (auto const& [text, expected] : std::initializer_list<std::pair<char const *, char const *>>{
			 {R"({\pos(100,200)\frz0\fr0\c&H112233&}A)", R"({\pos(110,200)\c&H112233&}A)"},
			 {R"({\t(0,100,\alpha&H80&)\pos(100,200)}A)", R"({\pos(110,200)\t(0,100,\alpha&H80&)}A)"}}) {
		SCOPED_TRACE(text);
		auto const result = RewritePerspectiveTags(text, source, source, candidate);
		ASSERT_TRUE(result) << DescribeRewriteError(result.error);
		EXPECT_EQ(expected, result.text);
	}
	for (auto const& [text, error] : std::initializer_list<std::pair<char const *, RewriteError>>{
			 {R"({\pos(100,,200)\move(0,0,1,1)}A)", RewriteError::InvalidGeometryParameter},
			 {R"({\pos(100,200)tail\frz0}A)", RewriteError::InvalidGeometryParameter},
			 {R"({\frz12junk}A)", RewriteError::InvalidGeometryParameter},
			 {R"({\r()}A)", RewriteError::InvalidGeometryParameter},
			 {R"({\rAlt\t(\frz25)}A)", RewriteError::UnsupportedGeometryAnimation},
			 {R"({\t(\t(\frz25))}A)", RewriteError::UnsupportedGeometryAnimation},
			 {R"({\rAlt\t(0,1,2,3,\move(1,2,3,4))}A)", RewriteError::UnsupportedMove}}) {
		SCOPED_TRACE(text);
		auto const result = RewritePerspectiveTags(text, source, source, candidate);
		EXPECT_EQ(error, result.error);
		EXPECT_TRUE(result.text.empty());
	}
}

TEST(perspective_ass_state, invalid_geometry_takes_priority_over_move_and_reset) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt");
	EvaluatedTransformState source;
	source.position = {.x = 10, .y = 20};
	auto target = source;
	target.position.x += 5;
	for (auto const& [text, command] : std::initializer_list<std::pair<char const *, char const *>>{
			 {R"({\r()tail\pos(10,20)}A)", "r"}, {R"({\r() \pos(10,20)}A)", "r"},
			 {R"({\r(\pos(10,20)}A)", "r"}, {R"({\r(,)\pos(10,20)}A)", "r"},
			 {R"({\ move(0,0,100,0)\frz12junk}A)", "frz"}, {R"({\ move(0,0,100,0)\pos(10,,20)}A)", "pos"},
			 {R"({\move(0,,100,0)\frz12junk}A)", "frz"}, {R"({\frz12junk\ move(0,0,100,0)}A)", "frz"},
			 {R"({\moves3(0,0,100,0,200,0)\rAlt}A)", "moves3"}, {R"({\moves4(0,0,100,0,200,0,300,0)\t(0,100,\frz20)}A)", "moves4"},
			 {R"({\mover(0,0,100,0,0,0,0,0)\rAlt}A)", "mover"}, {R"({\movevc(0,0,100,0)\rAlt}A)", "movevc"}}) {
		SCOPED_TRACE(text);
		auto const rewrite = RewritePerspectiveTags(text, source, source, Candidate(target));
		EXPECT_EQ(RewriteError::InvalidGeometryParameter, rewrite.error);
		EXPECT_TRUE(rewrite.text.empty());
		auto const pose = Evaluate(file, MakeLine(text));
		EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, pose.apply_blocker);
		ASSERT_TRUE(pose.geometry_issue);
		EXPECT_EQ(std::string_view(command), pose.geometry_issue->command);
		EXPECT_EQ(std::string_view(text).find(command) - 1, pose.geometry_issue->span.start);
	}
	EXPECT_TRUE(RewritePerspectiveTags(R"({\frz30\r ()}A)", source, source, Candidate(target)));
}

TEST(perspective_ass_state, rewrite_checks_the_serialized_candidate_on_both_targets) {
	EvaluatedTransformState source;
	source.position = {.x = 10, .y = 20};
	auto target = source;
	target.position.x = 15;
	auto candidate = Candidate(target);
	for (auto const *position : {"(15,20junk)", "(15,20)\\alpha&H00&", "(15,20)\\pos(30,40)"}) {
		SCOPED_TRACE(position);
		candidate.serialized.position = position;
		auto const result = RewritePerspectiveTags(R"({\pos(10,20)}A)", source, source, candidate);
		EXPECT_EQ(RewriteError::InvalidTarget, result.error);
		EXPECT_TRUE(result.text.empty());
	}
}

TEST(perspective_ass_state, rewrite_preserves_unrelated_tags_and_reapplies_after_resets) {
	EvaluatedTransformState source;
	source.event_time_ms = 2000;
	source.position = {960.0, 540.0};
	source.rotation_z = 12.0;
	auto target = source;
	target.scale_x = 125.0;
	target.scale_y = 90.0;
	target.rotation_z = 20.0;
	auto const candidate = Candidate(target);

	std::string const text =
		"{\\c&H112233&\\fscx100.000\\fr12}A"
		"{\\r\\t(0,100,\\alpha&H80&)\\fscx100}B";
	auto const result = RewritePerspectiveTags(text, source, source, candidate);
	ASSERT_TRUE(result) << DescribeRewriteError(result.error);
	EXPECT_TRUE(result.changed);
	EXPECT_EQ(
		"{\\fscx125\\fscy90\\frz20\\c&H112233&}A"
		"{\\r\\fscx125\\fscy90\\frz20"
		"\\t(0,100,\\alpha&H80&)}B",
		result.text);
}

TEST(perspective_ass_state, rewrite_no_op_is_byte_exact_and_plain_text_gets_one_bundle) {
	EvaluatedTransformState source;
	source.event_time_ms = 2000;
	source.position = {100.0, 200.0};
	std::string const tagged = "{\\c &H112233&\\t(0, 100, \\alpha&H80&)}text";
	auto no_op = RewritePerspectiveTags(tagged, source, source, Candidate(source));
	ASSERT_TRUE(no_op);
	EXPECT_FALSE(no_op.changed);
	EXPECT_EQ(tagged, no_op.text);

	auto target = source;
	target.position = {110.0, 215.0};
	auto rewritten = RewritePerspectiveTags("plain", source, source, Candidate(target));
	ASSERT_TRUE(rewritten);
	EXPECT_EQ("{\\pos(110,215)}plain", rewritten.text);

	target = source;
	target.scale_x = 120.0;
	auto one_axis = RewritePerspectiveTags(
		"{\\c&HFFFFFF&}plain", source, source, Candidate(target));
	ASSERT_TRUE(one_axis);
	EXPECT_EQ("{\\fscx120\\c&HFFFFFF&}plain", one_axis.text);
	auto reset_pair = RewritePerspectiveTags(
		"{\\fsc\\c&HFFFFFF&}plain", source, source, Candidate(target));
	ASSERT_TRUE(reset_pair);
	EXPECT_EQ("{\\fscx120\\c&HFFFFFF&}plain", reset_pair.text);
}

TEST(perspective_ass_state, rewrite_elides_event_style_geometry_only_after_a_change) {
	EvaluatedTransformState event_style;
	event_style.event_time_ms = 2000;
	event_style.alignment = 7;
	event_style.position = {100.0, 200.0};
	event_style.scale_x = 120.0;
	event_style.rotation_z = 15.0;

	auto source = event_style;
	source.scale_x = 100.0;
	source.shear_x = 1.0;
	source.rotation_x = 20.0;
	auto target = event_style;
	auto const rewritten = RewritePerspectiveTags(
		"{\\fscx100\\fax1\\frx20\\c&HFFFFFF&}text",
		source, event_style, Candidate(target));
	ASSERT_TRUE(rewritten) << DescribeRewriteError(rewritten.error);
	EXPECT_TRUE(rewritten.changed);
	EXPECT_EQ("{\\c&HFFFFFF&}text", rewritten.text);

	std::string const redundant = "{\\fscx120\\fax0\\frz15}text";
	auto const no_op = RewritePerspectiveTags(
		redundant, event_style, event_style, Candidate(event_style));
	ASSERT_TRUE(no_op);
	EXPECT_FALSE(no_op.changed);
	EXPECT_EQ(redundant, no_op.text);

	target = event_style;
	target.position.x += 10.0;
	auto const canonicalized = RewritePerspectiveTags(
		redundant, event_style, event_style, Candidate(target));
	ASSERT_TRUE(canonicalized);
	EXPECT_EQ("{\\pos(110,200)}text", canonicalized.text);

	auto const named_reset = RewritePerspectiveTags(
		"{\\fscx100\\fax1\\frx20\\c&HFFFFFF&}a{\\rAlt\\fscx100}b",
		source, event_style, Candidate(event_style));
	EXPECT_EQ(RewriteError::UnsupportedNamedReset, named_reset.error);
}

TEST(perspective_ass_state, prepared_rewrite_counts_style_elision_resets_and_retained_tags) {
	EvaluatedTransformState style;
	style.alignment = 7;
	style.position = {.x = 100.0, .y = 200.0};
	style.scale_x = 120.0;
	style.rotation_z = 15.0;
	auto source = style;
	source.scale_x = 100.0;
	std::string const text =
		"{\\an7\\pos(100,200)\\fscx100.00000\\frz15\\c&H112233&}A"
		"{\\r\\fscx100.00000}B{\\r}";
	PerspectiveTagRewriter rewriter(text, source, style);
	auto target = style;
	target.position = {.x = 110.0, .y = 215.0};
	target.scale_x = 130.0;
	auto candidate = Candidate(target);
	auto changed = rewriter.Rewrite(candidate.state, candidate.serialized,
									PerspectiveScalePolicy::Fit, PerspectiveRepresentationPolicy::Automatic);
	ASSERT_TRUE(changed);
	std::string const expected =
		R"({\pos(110,215)\fscx130\c&H112233&}A{\r\fscx130}B{\r})";
	EXPECT_EQ(expected, changed.text);
	EXPECT_EQ(3u, changed.cost.tag_count);
	EXPECT_EQ(expected.size(), changed.cost.byte_count);

	target.scale_x = style.scale_x;
	candidate = Candidate(target);
	auto inherited = rewriter.Rewrite(candidate.state, candidate.serialized,
									  PerspectiveScalePolicy::Fit, PerspectiveRepresentationPolicy::Automatic);
	ASSERT_TRUE(inherited);
	EXPECT_EQ("{\\pos(110,215)\\c&H112233&}A{\\r}B{\\r}", inherited.text);
	EXPECT_EQ(1u, inherited.cost.tag_count);
	EXPECT_LT(inherited.cost.byte_count, changed.cost.byte_count);

	target.scale_x = source.scale_x;
	candidate = Candidate(target);
	auto kept = rewriter.Rewrite(candidate.state, candidate.serialized,
								 PerspectiveScalePolicy::Preserve, PerspectiveRepresentationPolicy::Automatic);
	ASSERT_TRUE(kept);
	EXPECT_EQ("{\\pos(110,215)\\fscx100.00000\\c&H112233&}A"
			  "{\\r\\fscx100.00000}B{\\r}",
			  kept.text);
	EXPECT_EQ(3u, kept.cost.tag_count);
	EXPECT_EQ(kept.text.size(), kept.cost.byte_count);

	candidate = Candidate(source);
	auto unchanged = rewriter.Rewrite(candidate.state, candidate.serialized,
									  PerspectiveScalePolicy::Fit, PerspectiveRepresentationPolicy::Automatic);
	ASSERT_TRUE(unchanged);
	EXPECT_FALSE(unchanged.changed);
	EXPECT_EQ(text, unchanged.text);
	EXPECT_EQ(5u, unchanged.cost.tag_count);
	EXPECT_EQ(text.size(), unchanged.cost.byte_count);
}

TEST(perspective_ass_state, rewrite_removes_origin_and_rejects_dynamic_geometry) {
	EvaluatedTransformState source;
	source.event_time_ms = 2000;
	source.position = {100.0, 200.0};
	source.origin = Vec2 {120.0, 220.0};
	auto target = source;
	target.origin.reset();

	auto removed = RewritePerspectiveTags(
		"{\\org(120,220)\\c&HFFFFFF&}text",
		source, source, Candidate(target));
	ASSERT_TRUE(removed);
	EXPECT_EQ("{\\c&HFFFFFF&}text", removed.text);

	target.position.x += 10.0;
	auto move = RewritePerspectiveTags(
		"{\\move(0,0,10,10)}text", source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedMove, move.error);
	auto transform = RewritePerspectiveTags(
		"{\\t(0,100,\\fscx120)}text", source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedGeometryAnimation, transform.error);
	auto combined = RewritePerspectiveTags(
		"{\\rAlt\\t(0,100,\\fscx120)}text",
		source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedGeometryAnimation, combined.error);
	auto later_move = RewritePerspectiveTags(
		"{\\rAlt}text{\\move(0,0,10,10)}",
		source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedMove, later_move.error);
	auto nested_move = RewritePerspectiveTags(
		"{\\t(0,100,\\move(0,0,10,10))}text",
		source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedMove, nested_move.error);

	AssFile file;
	AddStyle(file, "Default");
	auto malformed_origin = MakeLine("{\\org(120,bad)}text");
	EXPECT_EQ(
		AssStateError::InvalidGeometryParameter,
		Evaluate(file, malformed_origin).error);

	auto mismatched_time = target;
	mismatched_time.event_time_ms += 1;
	auto mismatch = RewritePerspectiveTags(
		"{\\c&HFFFFFF&}text", source, source, Candidate(mismatched_time));
	EXPECT_EQ(RewriteError::InvalidTarget, mismatch.error);
}

TEST(perspective_ass_state, preserve_scale_keeps_original_scale_tags_byte_exact) {
	EvaluatedTransformState event_style;
	event_style.event_time_ms = 2000;
	event_style.position = {100.0, 200.0};
	auto source = event_style;
	source.scale_x = 123.456789;
	source.scale_y = 87.654321;
	auto target = source;
	target.position = {110.0, 215.0};

	auto const result = RewritePerspectiveTags(
		"{\\pos(100,200)\\fscx123.456789\\fscy87.654321}text",
		source, event_style, Candidate(target),
		PerspectiveScalePolicy::Preserve);
	ASSERT_TRUE(result) << DescribeRewriteError(result.error);
	EXPECT_EQ(
		"{\\pos(110,215)\\fscx123.456789\\fscy87.654321}text",
		result.text);

	target = source;
	target.shear_x = 0.25;
	auto const reset_runs = RewritePerspectiveTags(
		"{\\fscx123.456789\\fscy87.654321}a"
		"{\\r\\fscx123.456789\\fscy87.654321}b",
		source, event_style, Candidate(target),
		PerspectiveScalePolicy::Preserve);
	ASSERT_TRUE(reset_runs) << DescribeRewriteError(reset_runs.error);
	EXPECT_EQ(
		"{\\fax0.25\\fscx123.456789\\fscy87.654321}a"
		"{\\r\\fax0.25\\fscx123.456789\\fscy87.654321}b",
		reset_runs.text);

	target.scale_x += 1.0;
	auto const changed_scale = RewritePerspectiveTags(
		"{\\fscx123.456789\\fscy87.654321}text",
		source, event_style, Candidate(target),
		PerspectiveScalePolicy::Preserve);
	EXPECT_EQ(RewriteError::InvalidTarget, changed_scale.error);
}

TEST(perspective_ass_state, rewrite_writes_line_wide_bundle_once_and_replays_only_run_state) {
	EvaluatedTransformState source;
	source.event_time_ms = 2000;
	source.position = {100.0, 200.0};
	auto target = source;
	target.position = {110.0, 215.0};
	target.alignment = 7;
	target.scale_x = 120.0;

	auto const result = RewritePerspectiveTags(
		"{\\pos(100,200)\\an2\\fscx100}a{\\rAlt}b",
		source,
		source,
		Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedNamedReset, result.error);

	auto run_target = source;
	run_target.scale_x = 120.0;
	auto consecutive = RewritePerspectiveTags(
		"{\\rFirst\\rSecond}text", source, source, Candidate(run_target));
	EXPECT_EQ(RewriteError::UnsupportedNamedReset, consecutive.error);
	auto across_blocks = RewritePerspectiveTags(
		"{\\rFirst}{\\rSecond}text", source, source, Candidate(run_target));
	EXPECT_EQ(RewriteError::UnsupportedNamedReset, across_blocks.error);

	auto bare_reset = RewritePerspectiveTags(
		"{\\r}text", source, source, Candidate(run_target));
	ASSERT_TRUE(bare_reset);
	EXPECT_EQ("{\\r\\fscx120}text", bare_reset.text);
}

TEST(perspective_ass_state, recovered_reset_names_keep_the_preview_and_write_boundary) {
	AssFile file;
	AddStyle(file, "Default");
	AddStyle(file, "Alt", 125, 130, 17);
	struct Case {
		char const *text;
		double angle;
		AssApplyBlocker blocker;
	};
	for (auto const& item : {
			Case{.text = R"({\rAlt ()}A)", .angle = 17, .blocker = AssApplyBlocker::UnsupportedNamedReset},
			Case{.text = R"({\ rMissing(,Alt)}A)", .angle = 17, .blocker = AssApplyBlocker::UnsupportedNamedReset},
			Case{.text = R"({\rMissing((Alt))}A)", .angle = 17, .blocker = AssApplyBlocker::UnsupportedNamedReset},
			Case{.text = R"({\frz30\r ()}A)", .angle = 0, .blocker = AssApplyBlocker::None}}) {
		SCOPED_TRACE(item.text);
		auto const result = Evaluate(file, MakeLine(item.text));
		ASSERT_TRUE(result);
		EXPECT_DOUBLE_EQ(item.angle, result.value.transform.rotation_z);
		EXPECT_EQ(item.blocker, result.apply_blocker);
		if (item.blocker == AssApplyBlocker::UnsupportedNamedReset) {
			auto target = result.value.transform;
			target.position.x += 10;
			auto const rewrite = RewritePerspectiveTags(item.text, result.value.transform, result.value.event_style_transform, Candidate(target));
			EXPECT_EQ(RewriteError::UnsupportedNamedReset, rewrite.error);
			EXPECT_TRUE(rewrite.text.empty());
		}
	}
}

TEST(perspective_ass_state, spaced_override_spellings_capture_like_libass) {
	// libass skips spaces after the tag backslash (ass_parse.c), so these
	// spellings are real tags; the prototype-table classifier alone called
	// them junk and the capture silently missed every one of them.
	AssFile file;
	AddStyle(file, "Default");

	auto spaced_frz = Evaluate(file, MakeLine(R"({\ frz30})"));
	ASSERT_TRUE(spaced_frz) << DescribeAssStateError(spaced_frz.error);
	EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, spaced_frz.apply_blocker);
	EXPECT_DOUBLE_EQ(30.0, spaced_frz.value.transform.rotation_z);

	auto spaced_move = Evaluate(file, MakeLine(R"({\ move(0,0,100,0)})"));
	ASSERT_TRUE(spaced_move) << DescribeAssStateError(spaced_move.error);
	EXPECT_EQ(AssApplyBlocker::UnsupportedMove, spaced_move.apply_blocker);

	auto spaced_reset = Evaluate(file, MakeLine(R"({\r Alt\frz30})"));
	ASSERT_TRUE(spaced_reset) << DescribeAssStateError(spaced_reset.error);
	EXPECT_EQ(AssApplyBlocker::UnsupportedNamedReset, spaced_reset.apply_blocker);

	auto spaced_animation = Evaluate(file, MakeLine(R"({\ t(0,100,\frz30)})"));
	ASSERT_TRUE(spaced_animation) << DescribeAssStateError(spaced_animation.error);
	EXPECT_EQ(AssApplyBlocker::UnsupportedGeometryAnimation,
			  spaced_animation.apply_blocker);
}

TEST(perspective_ass_state, rewrite_requires_exact_geometry_and_preserves_unrelated_spelling) {
	AssFile file;
	AddStyle(file, "Default");
	for (auto const *text : {R"({\ frz30\c&H112233&}A)", R"({\ fscx110}A)", R"({\ pos(20,30)}A)",
			R"({\pos(10,20)\ org(30,40)}A)", R"({\pos(10,20)\ pos(90,90)}A)", R"({\an 7}A)"}) {
		SCOPED_TRACE(text);
		auto const state = Evaluate(file, MakeLine(text));
		ASSERT_TRUE(state);
		EXPECT_EQ(AssApplyBlocker::RecoveredGeometry, state.apply_blocker);
		auto target = state.value.transform;
		target.position.x += 10;
		auto const rejected = RewritePerspectiveTags(text, state.value.transform, state.value.event_style_transform, Candidate(target));
		EXPECT_EQ(RewriteError::InvalidGeometryParameter, rejected.error);
		EXPECT_TRUE(rejected.text.empty());
	}
	EvaluatedTransformState source;
	source.position = {.x = 10, .y = 20};
	auto target = source;
	target.position.x += 10;
	auto const move = RewritePerspectiveTags(R"({\ move(0,0,100,0)\pos(5,5)})", source, source, Candidate(target));
	EXPECT_EQ(RewriteError::UnsupportedMove, move.error);
	auto const color = RewritePerspectiveTags(R"({\pos(10,20)\ c&H112233&}A)", source, source, Candidate(target));
	ASSERT_TRUE(color);
	EXPECT_EQ(R"({\pos(20,20)\ c&H112233&}A)", color.text);
}

// A space after the backslash inside a \t argument region is a nested tag to
// libass (ass_parse.c skips it), so "\t(0,4000,\ frz30)" really animates the
// line. The nested body used to be parsed by the prototype table alone, which
// is space-blind: the evaluator read frz = 0 and no Apply blocker fired, and
// the planner happily judged the animated line statically reachable.
TEST(perspective_ass_state, spaced_nested_animation_tags_evaluate_and_block_apply) {
	AssFile file;
	AddStyle(file, "Default");

	auto const animated = Evaluate(file, MakeLine(R"({\t(0,1000,\ frz30)})"), 1500);
	ASSERT_TRUE(animated) << DescribeAssStateError(animated.error);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		animated.apply_blocker);
	EXPECT_FALSE(animated.CanApply());
	EXPECT_DOUBLE_EQ(15.0, animated.value.transform.rotation_z);

	// The scanner only ends a tag name at '(' or '\', so the bytes between
	// the name and its argument region ride along with it; libass matches
	// the tag by prefix and renders every one of these like "\t(...)".
	auto const spaced_paren = Evaluate(
		file, MakeLine(R"({\t (0,1000,\ frz30)})"), 1500);
	ASSERT_TRUE(spaced_paren) << DescribeAssStateError(spaced_paren.error);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		spaced_paren.apply_blocker);
	EXPECT_FALSE(spaced_paren.CanApply());
	EXPECT_DOUBLE_EQ(15.0, spaced_paren.value.transform.rotation_z);

	auto const prefixed = Evaluate(
		file, MakeLine(R"({\t1(0,1000,\frz30)})"), 1500);
	ASSERT_TRUE(prefixed) << DescribeAssStateError(prefixed.error);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		prefixed.apply_blocker);
	EXPECT_DOUBLE_EQ(15.0, prefixed.value.transform.rotation_z);

	auto const accelerated = Evaluate(
		file, MakeLine(R"({\t(0,1000,2,\ frz30)})"), 1500);
	ASSERT_TRUE(accelerated) << DescribeAssStateError(accelerated.error);
	EXPECT_EQ(
		AssApplyBlocker::UnsupportedGeometryAnimation,
		accelerated.apply_blocker);
	EXPECT_DOUBLE_EQ(7.5, accelerated.value.transform.rotation_z);
}

TEST(perspective_ass_state, rewrite_rejects_spaced_nested_animation) {
	EvaluatedTransformState source;
	source.event_time_ms = 2000;
	source.position = {960.0, 540.0};
	auto const result = RewritePerspectiveTags(
		R"({\t(0,100,\ frz30)}text)", source, source, Candidate(source));
	EXPECT_EQ(RewriteError::UnsupportedGeometryAnimation, result.error);

	auto const spaced_paren = RewritePerspectiveTags(
		R"({\t (0,100,\ frz30)}text)", source, source, Candidate(source));
	EXPECT_EQ(RewriteError::UnsupportedGeometryAnimation, spaced_paren.error);
}

// Under the restricted policy a candidate that keeps the source's \org, \fay,
// \frx and \fry must leave their original spelling byte for byte: the only
// text that reproduces the value bit for bit. Re-serializing through the
// decimal caps used to round \frx12.123456 down to 12.12346 and the staged
// re-verification then refused the very plan the policy allowed.
TEST(perspective_ass_state, fax_frz_only_rewrite_keeps_restricted_tags_byte_exact) {
	// The style baseline carries none of the restricted tags; the line's own
	// overrides do.
	EvaluatedTransformState event_style;
	event_style.event_time_ms = 2000;
	event_style.position = {100.0, 200.0};
	EvaluatedTransformState source = event_style;
	source.rotation_x = 12.123456;
	source.shear_y = 0.123457;
	source.origin = Vec2 {130.0, 230.0};
	auto target = source;
	target.position = {120.0, 220.0};

	auto const kept = RewritePerspectiveTags(
		R"({\org(130,230)\frx12.123456\fay0.123457\c&H112233&}text)",
		source, event_style, Candidate(target),
		PerspectiveScalePolicy::Fit,
		PerspectiveRepresentationPolicy::FaxFrzOnly);
	ASSERT_TRUE(kept) << DescribeRewriteError(kept.error);
	EXPECT_TRUE(kept.changed);
	EXPECT_EQ(
		R"({\pos(120,220)\org(130,230)\frx12.123456\fay0.123457\c&H112233&}text)",
		kept.text);

	// The clean form is still the clean form: a candidate that drops the
	// restricted tags has them removed, with nothing re-emitted for them.
	target.origin.reset();
	target.rotation_x = 0.0;
	target.shear_y = 0.0;
	auto const cleaned = RewritePerspectiveTags(
		R"({\org(130,230)\frx12.123456\fay0.123457\c&H112233&}text)",
		source, event_style, Candidate(target),
		PerspectiveScalePolicy::Fit,
		PerspectiveRepresentationPolicy::FaxFrzOnly);
	ASSERT_TRUE(cleaned) << DescribeRewriteError(cleaned.error);
	EXPECT_EQ(R"({\pos(120,220)\c&H112233&}text)", cleaned.text);
}

// A candidate that carries the source's own shear values keeps the original
// \fax/\fay spelling: re-serializing through the decimal caps rounds
// \fax0.123456 down to 0.123 and invalidates a translation that retained the
// source tags. A candidate that does change the fax stays on the ordinary
// remove-and-reemit path, so the elision rule is not over-broad.
TEST(perspective_ass_state, rewrite_keeps_unchanged_source_shear_spelling) {
	EvaluatedTransformState event_style;
	event_style.event_time_ms = 2000;
	event_style.position = {100.0, 200.0};
	EvaluatedTransformState source = event_style;
	source.shear_x = 0.123456;
	source.shear_y = 0.234567;
	auto target = source;
	target.position = {120.0, 200.0};

	auto const kept = RewritePerspectiveTags(
		R"({\fax0.123456\fay0.234567\c&H112233&}text)",
		source, event_style, Candidate(target));
	ASSERT_TRUE(kept) << DescribeRewriteError(kept.error);
	EXPECT_TRUE(kept.changed);
	EXPECT_EQ(
		R"({\pos(120,200)\fax0.123456\fay0.234567\c&H112233&}text)",
		kept.text);

	target.shear_x = 0.25;
	auto const changed = RewritePerspectiveTags(
		R"({\fax0.123456\fay0.234567\c&H112233&}text)",
		source, event_style, Candidate(target));
	ASSERT_TRUE(changed) << DescribeRewriteError(changed.error);
	EXPECT_EQ(
		R"({\pos(120,200)\fax0.25\fay0.234567\c&H112233&}text)",
		changed.text);
}

TEST(perspective_ass_state, trial_cost_matches_independent_rewrites_across_resets_and_invalid_arguments) {
	EvaluatedTransformState source;
	source.alignment = 7;
	source.position = {.x = 100, .y = 200};
	constexpr std::string_view text = R"({\pos(100,200)}A{\r}B{\r}C)";
	PerspectiveTagRewriter writer(text, source, source);
	auto check = [&](SolverCandidate const& candidate) {
		auto const score = writer.MeasureCost(candidate.state, candidate.serialized,
			PerspectiveScalePolicy::Fit, PerspectiveRepresentationPolicy::Automatic);
		auto const written = RewritePerspectiveTags(text, source, source, candidate);
		ASSERT_EQ(bool(written), score.has_value());
		if (score) {
			EXPECT_EQ(written.text.size(), score->byte_count);
			EXPECT_EQ(written.cost.tag_count, score->tag_count);
		}
	};
	auto target = source;
	for (double const angle : {12.345, -1., 0., 2., 100.}) {
		target.rotation_z = angle;
		target.position.x += angle;
		check(Candidate(target));
	}
	auto malformed = Candidate(target);
	malformed.serialized.rotation_z = "1.2.3";
	check(malformed);
	malformed = Candidate(target);
	malformed.serialized.position = "(1,2,3)";
	check(malformed);
	check(Candidate(target));
	check(Candidate(source));
}

TEST(perspective_ass_state, rewrite_inherits_equivalent_style_rotations_after_each_reset) {
	EvaluatedTransformState style;
	style.alignment = 7;
	style.position = {.x = 100.0, .y = 200.0};
	style.rotation_z = 350.0;
	auto source = style;
	source.rotation_x = 20.0;
	source.rotation_y = 15.0;
	source.rotation_z = 0.0;
	std::string const text = R"({\frx20\fry15\frz0}A{\r\frx20\fry15\frz0}B)";
	auto target = source;
	target.position.x = 120.0;
	target.rotation_x = 360.0;
	target.rotation_y = -360.0;
	target.rotation_z = -10.0;
	auto const inherited = RewritePerspectiveTags(text, source, style, Candidate(target));
	ASSERT_TRUE(inherited);
	EXPECT_EQ(R"({\pos(120,200)}A{\r}B)", inherited.text);
	EXPECT_EQ(1U, inherited.cost.tag_count);
	EXPECT_EQ(inherited.text.size(), inherited.cost.byte_count);

	target.rotation_z = -10.001;
	auto const different = RewritePerspectiveTags(text, source, style, Candidate(target));
	ASSERT_TRUE(different);
	EXPECT_EQ(R"({\pos(120,200)\frz-10.001}A{\r\frz-10.001}B)", different.text);
	EXPECT_EQ(3U, different.cost.tag_count);

	auto const unchanged = RewritePerspectiveTags(text, source, style, Candidate(source));
	ASSERT_TRUE(unchanged);
	EXPECT_FALSE(unchanged.changed);
	EXPECT_EQ(text, unchanged.text);
}

TEST(perspective_ass_state, rewrite_preserves_each_nondefault_shear_axis_independently) {
	EvaluatedTransformState style;
	style.position = {.x = 100.0, .y = 200.0};
	auto source = style;
	source.shear_x = 0.1234567;
	auto target = source;
	target.position.x = 120.0;
	auto const keep_x = RewritePerspectiveTags(
		R"({\fax0.1234567\fay0}A{\r\fax0.1234567\fay0}B)",
		source, style, Candidate(target));
	ASSERT_TRUE(keep_x);
	EXPECT_EQ(R"({\pos(120,200)\fax0.1234567}A{\r\fax0.1234567}B)", keep_x.text);
	EXPECT_EQ(3U, keep_x.cost.tag_count);

	source.shear_x = 0.0;
	source.shear_y = 0.2345678;
	target = source;
	target.position.x = 120.0;
	auto const keep_y = RewritePerspectiveTags(
		R"({\fax0\fay0.2345678}A{\r\fax0\fay0.2345678}B)",
		source, style, Candidate(target));
	ASSERT_TRUE(keep_y);
	EXPECT_EQ(R"({\pos(120,200)\fay0.2345678}A{\r\fay0.2345678}B)", keep_y.text);
	EXPECT_EQ(3U, keep_y.cost.tag_count);

	source.shear_x = 0.1234567;
	target = source;
	target.position.x = 120.0;
	target.shear_y = 0.25;
	auto const change_y = RewritePerspectiveTags(
		R"({\fax0.1234567\fay0.2345678}Text)", source, style, Candidate(target));
	ASSERT_TRUE(change_y);
	EXPECT_EQ(R"({\pos(120,200)\fay0.25\fax0.1234567}Text)", change_y.text);
	EXPECT_EQ(3U, change_y.cost.tag_count);
}

TEST(perspective_ass_state, rewrite_keeps_restricted_zero_shear_spelling) {
	EvaluatedTransformState style;
	style.position = {.x = 100.0, .y = 200.0};
	auto source = style;
	source.origin = Vec2{.x = 130.0, .y = 230.0};
	source.shear_x = 0.1234567;
	auto target = source;
	target.position.x = 120.0;
	auto const kept = RewritePerspectiveTags(
		R"({\org(130,230)\fax0.1234567\fay0.0000000}Text)",
		source, style, Candidate(target), PerspectiveScalePolicy::Fit,
		PerspectiveRepresentationPolicy::FaxFrzOnly);
	ASSERT_TRUE(kept);
	EXPECT_EQ(R"({\pos(120,200)\org(130,230)\fax0.1234567\fay0.0000000}Text)", kept.text);
	EXPECT_EQ(4U, kept.cost.tag_count);
}
