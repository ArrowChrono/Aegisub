#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_style.h"
#include "../../src/visual_ass_edit.h"
#include "../../src/visual_geometry_link.h"

#include <array>
#include <initializer_list>

using namespace aegisub::visual_geometry;

namespace {
AssDialogue Dialogue(std::string text, int id = 1, int row = 0) {
	AssDialogue line;
	line.Id = id;
	line.Row = row;
	line.Text = std::move(text);
	return line;
}

PlanResult Apply(Snapshot const& source, std::initializer_list<Edit> edits, Vector2D layout = {640, 480}, bool restore = false) {
	Request const request{.source = &source, .edits = {edits.begin(), edits.size()}};
	return Plan(std::span(&request, 1), layout, restore);
}

Edit ScaleX(std::string value) {
	return {.tag = "\\fscx", .value = std::move(value)};
}
}

TEST(visual_ass_edit, handle_queries_match_full_line_across_placement_and_pose_recovery) {
	using namespace aegisub::visual_edit;
	AssStyle style;
	style.alignment = 9;
	style.Margin = {11, 22, 33};
	style.angle = 17;
	style.scalex = 140;
	AssDialogue dialogue{AssDialogueBase{}};
	dialogue.Margin = {0, 40, 0};
	for (auto const *text : {"Plain", R"({\a5\an2\frx3\fax-.2}A{\org(0,0)\frz55}B)",
			R"({\clip(m 0 0 l 3)\pos(1)\move(10,20,30,40,900,100)\fscy80}A)",
			R"({\t(\pos(2,3)\frz60)\move(1,2,3,4)\org(5,6)}A)", R"({\anbad\iclip(1,2,3,4)}A)"}) {
		SCOPED_TRACE(text);
		dialogue.Text = text;
		auto const full = ReadLine(dialogue, &style, {640, 480});
		auto const transform = ReadTransform(dialogue, &style, {640, 480});
		for (auto const& p : {ReadPlacement(dialogue, &style, {640, 480}), transform.placement}) {
			EXPECT_EQ(full.position, p.position);
			EXPECT_EQ(full.origin, p.origin);
			ASSERT_EQ(full.move.has_value(), p.move.has_value());
			if (p.move) {
				EXPECT_EQ(full.move->start, p.move->start);
				EXPECT_EQ(full.move->end, p.move->end);
				EXPECT_EQ(full.move->start_ms, p.move->start_ms);
				EXPECT_EQ(full.move->end_ms, p.move->end_ms);
			}
		}
		EXPECT_EQ(full.scale, transform.scale);
		EXPECT_EQ(full.rotation_x, transform.rotation_x);
		EXPECT_EQ(full.rotation_y, transform.rotation_y);
		EXPECT_EQ(full.rotation_z, transform.rotation_z);
		EXPECT_EQ(full.fax, transform.fax);
		EXPECT_EQ(full.fay, transform.fay);
	}
}

TEST(visual_geometry_link, scrolling_effects_protect_geometry_even_when_the_arguments_fail) {
	AssStyle style;
	auto line = Dialogue(R"({\pos(100,100)\clip(0,0,20,20)}Text)");
	for (auto const *effect : {"Banner,10", "Scroll up,10,40,20", " banner;10", "\tScroll Down;10;40;20", "Banner;bad", "scroll up;10;40"}) {
		line.Effect = effect;
		EXPECT_FALSE(Apply(Snapshot(line, &style, {640, 480}), {ScaleX("200")})) << effect;
	}
	line.Effect = "BannerFoo";
	EXPECT_TRUE(Apply(Snapshot(line, &style, {640, 480}), {ScaleX("200")}));
}

TEST(visual_geometry_link, affine_uses_source_pose_and_never_accumulates_preview) {
	AssStyle style;
	auto line = Dialogue(R"({\pos(300,200)\org(260,180)\frz90\fscx100\fscy100\clip(260,100,340,180)\bord3}Text)");
	Snapshot source(line, &style, {640, 480});
	auto result = Apply(source, {ScaleX("200"), {.tag = "\\fscy", .value = "50"}});
	ASSERT_TRUE(result) << result.error;
	ASSERT_EQ(1u, result.edits.size());
	EXPECT_EQ(line.Text.get(), result.edits[0].original_text);
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\clip(270,60,310,220))"));
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\pos(300,200)\org(260,180)\frz90)"));
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\bord3)"));
	auto repeated = Apply(source, {ScaleX("200"), {.tag = "\\fscy", .value = "50"}});
	ASSERT_TRUE(repeated) << repeated.error;
	ASSERT_EQ(1u, repeated.edits.size());
	EXPECT_EQ(result.edits[0].text, repeated.edits[0].text);
	auto original = Apply(source, {ScaleX("100"), {.tag = "\\fscy", .value = "100"}}, {640, 480}, true);
	ASSERT_TRUE(original);
	ASSERT_EQ(1u, original.edits.size());
	EXPECT_EQ(line.Text.get(), original.edits[0].text);
}

TEST(visual_geometry_link, layout_aspect_and_origin_change_follow_the_text_transform) {
	AssStyle style;
	auto line = Dialogue(R"({\pos(100,100)\org(100,100)\frz90\clip(0,0,20,20)}Text)");
	Snapshot source(line, &style, {640, 480});
	auto result = Apply(source, {{.tag = "\\org", .value = "(110,100)"}}, {1280, 480});
	ASSERT_TRUE(result) << result.error;
	ASSERT_EQ(1u, result.edits.size());
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\clip(10,20,30,40))"));
	auto plain = Dialogue(R"({\pos(100,100)\org(100,100)\clip(0,0,20,20)}Text)");
	Snapshot unrotated(plain, &style, {640, 480});
	auto no_clip_move = Apply(unrotated, {{.tag = "\\org", .value = "(110,100)"}});
	ASSERT_TRUE(no_clip_move) << no_clip_move.error;
	ASSERT_EQ(1u, no_clip_move.edits.size());
	EXPECT_NE(std::string::npos, no_clip_move.edits[0].text.find(R"(\clip(0,0,20,20))"));
}

TEST(visual_geometry_link, affine_updates_reject_a_moving_clip_from_the_captured_source) {
	AssStyle style;
	for (auto const *motion : {R"(\move(20,30,60,70))", R"(\move(20,30,60,70,10,100))"}) {
		auto line = Dialogue(std::string("{") + motion + R"(\clip(0,0,20,20)}Text)");
		Snapshot source(line, &style, {640, 480});
		for (auto const *scale : {"150", "75"}) {
			auto result = Apply(source, {ScaleX(scale)});
			EXPECT_FALSE(result);
			EXPECT_TRUE(result.edits.empty());
		}
	}
}

TEST(visual_geometry_link, complete_move_translation_preserves_times_and_translates_origin_and_clip) {
	AssStyle style;
	auto line = Dialogue(R"({\move(20,30,60,70,10,100)\org(5,6)\clip(0,0,20,20)\frx30\b1}Text)");
	Snapshot source(line, &style, {640, 480});
	auto result = Apply(source, {{.tag = "\\move", .value = "(30,50,70,90,10,100)", .kind = EditKind::Translation, .translation = {10, 20}}});
	ASSERT_TRUE(result) << result.error;
	ASSERT_EQ(1u, result.edits.size());
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\move(30,50,70,90,10,100))"));
	EXPECT_NE(std::string::npos, result.edits[0].text.find(R"(\org(15,26)\clip(10,20,30,40)\frx30\b1)"));
}

TEST(visual_geometry_link, later_rejection_returns_no_partial_selected_edits) {
	AssStyle style;
	auto first = Dialogue(R"({\pos(20,30)\clip(0,0,20,20)}First)", 10, 2);
	auto second = Dialogue(R"({\pos(120,130)\clip(0,0,20,20)\frx20}Second)", 20, 9);
	Snapshot a(first, &style, {640, 480}), b(second, &style, {640, 480});
	std::array edits{ScaleX("200")};
	std::array requests{Request{.source = &a, .edits = edits}, Request{.source = &b, .edits = edits}};
	auto result = Plan(requests, {640, 480});
	EXPECT_FALSE(result);
	EXPECT_FALSE(result.error.empty());
	EXPECT_TRUE(result.edits.empty());
	EXPECT_EQ(first.Text.get(), a.Source().Text.get());
	EXPECT_EQ(second.Text.get(), b.Source().Text.get());
}

TEST(visual_geometry_link, origin_only_endpoint_reports_pose_conflict_first) {
	AssStyle style;
	Snapshot source(Dialogue(R"({\move(20,30,60,70)\org(5,6)}A{\fs20}B)"), &style, {640, 480});
	auto result = Apply(source, {{.tag = "\\move", .value = "(30,40,60,70)", .kind = EditKind::Endpoint}});
	EXPECT_TRUE(result.edits.empty());
	EXPECT_EQ("Visible runs do not have one static geometry transform.", result.error);
}

TEST(visual_geometry_link, endpoint_and_perspective_restrictions_require_the_relevant_attachment) {
	AssStyle style;
	for (auto const& attachment : {R"(\org(5,6))", R"(\clip(0,0,20,20))"}) {
		Snapshot source(Dialogue(std::string(R"({\move(20,30,60,70,10,100))") + attachment + "}Text"), &style, {640, 480});
		auto result = Apply(source, {{.tag = "\\move", .value = "(30,40,60,70,20,100)", .kind = EditKind::Endpoint}});
		EXPECT_FALSE(result);
		EXPECT_TRUE(result.edits.empty());
	}
	Snapshot bare_move(Dialogue(R"({\move(20,30,60,70,10,100)}Text)"), &style, {640, 480});
	auto endpoint = Apply(bare_move, {{.tag = "\\move", .value = "(30,40,60,70,20,100)", .kind = EditKind::Endpoint}});
	ASSERT_TRUE(endpoint);
	ASSERT_EQ(1u, endpoint.edits.size());
	EXPECT_EQ(R"({\move(30,40,60,70,20,100)}Text)", endpoint.edits[0].text);
	Snapshot clipped(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)}Text)"), &style, {640, 480});
	EXPECT_FALSE(Apply(clipped, {{.tag = "\\frx", .value = "20", .kind = EditKind::Perspective}}));
	Snapshot origin_only(Dialogue(R"({\pos(20,30)\org(5,6)}Text)"), &style, {640, 480});
	auto perspective = Apply(origin_only, {{.tag = "\\frx", .value = "20", .kind = EditKind::Perspective}});
	ASSERT_TRUE(perspective);
	ASSERT_EQ(1u, perspective.edits.size());
	EXPECT_NE(std::string::npos, perspective.edits[0].text.find(R"(\frx20)"));
}

TEST(visual_geometry_link, family_reset_restores_vertical_font_restrictions) {
	AssStyle style;
	style.font = "@Arial";
	for (auto const *text : {R"({\pos(20,30)\clip(0,0,20,20)\fnArial\fn0}Text)",
			R"({\pos(20,30)\clip(0,0,20,20)\fn0 }Text)", R"({\pos(20,30)\clip(0,0,20,20)\fn @Arial}Text)",
			R"({\pos(20,30)\clip(0,0,20,20)\fnArial(@Arial)}Text)", R"({\pos(20,30)\clip(0,0,20,20)\fnArial}A{\fn0}B)"}) {
		SCOPED_TRACE(text);
		Snapshot vertical(Dialogue(text), &style, {640, 480});
		EXPECT_FALSE(Apply(vertical, {ScaleX("200")}));
		auto const move = Apply(vertical, {{.tag = "\\pos", .value = "(30,40)", .kind = EditKind::Translation, .translation = {10, 10}}});
		ASSERT_TRUE(move) << move.error;
		ASSERT_EQ(1U, move.edits.size());
		EXPECT_NE(std::string::npos, move.edits.front().text.find(R"(\clip(10,10,30,30))"));
	}
	Snapshot horizontal(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\fn0\fnArial}Text)"), &style, {640, 480});
	EXPECT_TRUE(Apply(horizontal, {ScaleX("200")}));
}

TEST(visual_geometry_link, transform_family_obeys_static_write_order) {
	AssStyle style;
	style.font = "@MS Gothic";
	for (auto const *text : {R"({\pos(20,30)\clip(0,0,20,20)\fnArial\t(1000,1500,\fn0)}A)",
			R"({\pos(20,30)\clip(0,0,20,20)\fnArial\t(1000,1500,\fn@MS Gothic)}A)"}) {
		SCOPED_TRACE(text);
		Snapshot vertical(Dialogue(text), &style, {640, 480});
		EXPECT_FALSE(Apply(vertical, {ScaleX("200")}));
		EXPECT_TRUE(Apply(vertical, {{.tag = "\\pos", .value = "(30,40)", .kind = EditKind::Translation, .translation = {10, 10}}}));
	}
	Snapshot horizontal(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\t(1000,1500,\fn0)\fnArial}A)"), &style, {640, 480});
	EXPECT_TRUE(Apply(horizontal, {ScaleX("200")}));
}

TEST(visual_geometry_link, rejected_transform_does_not_authorize_clip_scaling) {
	AssStyle style;
	style.font = "Arial";
	Snapshot source(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\t(0,1,2,3,\i1)}A)"), &style, {640, 480});
	EXPECT_FALSE(Apply(source, {ScaleX("200")}));
	EXPECT_TRUE(Apply(source, {{.tag = "\\pos", .value = "(30,50)", .kind = EditKind::Translation, .translation = {10, 20}}}));
}

TEST(visual_geometry_link, either_target_can_require_vertical_text_protection) {
	AssStyle style;
	Snapshot source(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)}<font face="@Arial">A</font>)"), &style, {640, 480});
	EXPECT_FALSE(Apply(source, {ScaleX("200")}));
	EXPECT_TRUE(Apply(source, {{.tag = "\\pos", .value = "(30,40)", .kind = EditKind::Translation, .translation = {10, 10}}}));
}

TEST(visual_geometry_link, static_pose_validation_has_only_the_translation_exemption) {
	AssStyle style;
	style.font = "@Arial";
	Snapshot vertical(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)}Text)"), &style, {640, 480});
	EXPECT_FALSE(Apply(vertical, {ScaleX("200")}));
	auto translated = Apply(vertical, {{.tag = "\\pos", .value = "(30,50)", .kind = EditKind::Translation, .translation = {10, 20}}});
	ASSERT_TRUE(translated) << translated.error;
	ASSERT_EQ(1u, translated.edits.size());
	EXPECT_NE(std::string::npos, translated.edits[0].text.find(R"(\clip(10,20,30,40))"));
	Snapshot drawing(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\p1}m 0 0 l 20 0 20 20{\p0})"), &style, {640, 480});
	EXPECT_TRUE(Apply(drawing, {ScaleX("200")}));
	for (auto const& text : {
			 R"({\pos(20,30)\clip(0,0,20,20)\t(0,500,\frz30)}Text)",
			 R"({\pos(20,30)\move(20,30,40,50)\clip(0,0,20,20)}Text)",
			 R"({\pos(20)\clip(0,0,20,20)}Text)",
			 R"({\pos(20,30)\t(0,500, \clip(0,0,20,20))}Text)"}) {
		Snapshot invalid(Dialogue(text), &style, {640, 480});
		auto result = Apply(invalid, {{.tag = "\\pos", .value = "(30,50)", .kind = EditKind::Translation, .translation = {10, 20}}});
		EXPECT_FALSE(result);
		EXPECT_TRUE(result.edits.empty());
	}
}

TEST(visual_geometry_link, leading_reset_writes_rotation_before_combined_scale) {
	AssStyle style;
	Snapshot source(Dialogue(R"({\pos(20,30)\r\fsc\frz30\clip(0,0,20,20)}A)"), &style, {640, 480});
	auto result = Apply(source, {ScaleX("150")});
	EXPECT_TRUE(result.edits.empty());
	EXPECT_EQ("Duplicate pose tags or style resets cannot be linked safely.", result.error);
}

TEST(visual_geometry_link, pose_changes_require_content_on_both_sides_to_split_runs) {
	AssStyle style;
	auto const text = std::string(R"({\pos(20,30)\clip(0,0,20,20)\p1}m 0 0 l 20 0 20 20{\p0})");
	Snapshot trailing(Dialogue(text + "{comment}{}"), &style, {640, 480});
	EXPECT_TRUE(Apply(trailing, {ScaleX("150")}));
	for (auto const *suffix : {"A", "{comment}A", "{unfinished"}) {
		Snapshot mixed(Dialogue(text + suffix), &style, {640, 480});
		EXPECT_FALSE(Apply(mixed, {ScaleX("150")}));
		EXPECT_TRUE(Apply(mixed, {{.tag = "\\pos", .value = "(30,40)", .kind = EditKind::Translation, .translation = {10, 10}}}));
	}
}

TEST(visual_geometry_link, implicit_anchor_requires_integer_unambiguous_style_position) {
	AssStyle style;
	auto line = Dialogue(R"({\clip(0,0,20,20)\bord3}Text)");
	Snapshot integral(line, &style, {640, 480});
	auto result = Apply(integral, {ScaleX("200")});
	ASSERT_TRUE(result) << result.error;
	ASSERT_EQ(1u, result.edits.size());
	EXPECT_EQ(std::string::npos, result.edits[0].text.find("\\pos"));
	Snapshot fractional(line, &style, {641, 480});
	EXPECT_FALSE(Apply(fractional, {ScaleX("200")}, {641, 480}));
	Snapshot missing_style(line, nullptr, {640, 480});
	EXPECT_FALSE(Apply(missing_style, {ScaleX("200")}));
	Snapshot reset(Dialogue(R"({\rDefault\clip(0,0,20,20)}Text)"), &style, {640, 480});
	EXPECT_FALSE(Apply(reset, {ScaleX("200")}));
}

TEST(visual_geometry_link, repeated_signs_recover_zero_but_do_not_authorize_linked_edits) {
	AssStyle style;
	for (auto const *tag : {R"(\pos(+-50,80))", R"(\move(+-50,80,200,80,0,1000))", R"(\move(0,80,200,80,+-200,1000))"}) {
		SCOPED_TRACE(tag);
		auto line = Dialogue(std::string("{") + tag + R"(\clip(0,0,20,20)}Text)");
		auto state = aegisub::visual_edit::ReadLine(line, &style, {640, 480});
		EXPECT_EQ(Vector2D(0, 80), state.position);
		Snapshot snapshot(line, &style, {640, 480});
		auto result = state.move
			? Apply(snapshot, {{.tag = "\\move", .value = "(10,80,210,80,0,1000)", .kind = EditKind::Translation, .translation = {10, 0}}})
			: Apply(snapshot, {{.tag = "\\pos", .value = "(10,80)", .kind = EditKind::Translation, .translation = {10, 0}}});
		EXPECT_FALSE(result);
		EXPECT_TRUE(result.edits.empty());
	}
	auto line = Dialogue(R"({\pos(+50,80)\org(+-50,80)}Text)");
	auto state = aegisub::visual_edit::ReadLine(line, &style, {640, 480});
	EXPECT_EQ(Vector2D(50, 80), state.position);
	EXPECT_EQ(Vector2D(0, 80), state.origin);
}

TEST(visual_geometry_link, recovered_pose_does_not_authorize_mask_transforms) {
	AssStyle style;
	for (auto const *pose : {R"(\frx10(50))", R"(\fscx80(150))", R"(\fax0.1(0.5))", R"(\frz20junk)",
							 R"(\fscx80\fscjunk)", R"(\fscxbad)", R"(\frzbad)", R"(\fr15\frz45)"}) {
		SCOPED_TRACE(pose);
		Snapshot snapshot(Dialogue(std::string(R"({\pos(20,30)\clip(0,0,20,20))") + pose + "}Text"), &style, {640, 480});
		auto const result = Apply(snapshot, {ScaleX("200")});
		EXPECT_FALSE(result);
		EXPECT_TRUE(result.edits.empty());
	}
}

TEST(visual_geometry_link, recovered_alignment_does_not_authorize_implicit_anchor_edits) {
	AssStyle style;
	style.alignment = 7;
	for (auto const *text : {R"({\anbad\an7\clip(0,0,20,20)}Text)", R"({\an7junk\clip(0,0,20,20)}Text)",
					  R"({\an7(7)\clip(0,0,20,20)}Text)"}) {
		SCOPED_TRACE(text);
		Snapshot snapshot(Dialogue(text), &style, {640, 480});
		auto const result = Apply(snapshot, {ScaleX("200")});
		EXPECT_FALSE(result);
		EXPECT_TRUE(result.edits.empty());
	}
	Snapshot canonical(Dialogue(R"({\alpha&H00&\an7\clip(0,0,20,20)}Text)"), &style, {640, 480});
	EXPECT_TRUE(Apply(canonical, {ScaleX("200")}));
}
TEST(visual_geometry_link, nonpositive_scales_singular_shear_and_conflicting_edits_are_atomic_failures) {
	AssStyle style;
	for (auto const& scale : {"0", "-1"}) {
		Snapshot source(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)}Text)"), &style, {640, 480});
		EXPECT_FALSE(Apply(source, {ScaleX(scale)}));
		Snapshot invalid(Dialogue(std::string(R"({\pos(20,30)\clip(0,0,20,20)\fscx)") + scale + "}Text"), &style, {640, 480});
		EXPECT_FALSE(Apply(invalid, {ScaleX("200")}));
	}
	Snapshot singular(Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\fax1\fay1}Text)"), &style, {640, 480});
	EXPECT_FALSE(Apply(singular, {ScaleX("200")}));
	Snapshot source(Dialogue(R"({\pos(20,30)\org(5,6)\clip(0,0,20,20)}Text)"), &style, {640, 480});
	auto mixed = Apply(source, {{.tag = "\\pos", .value = "(30,50)", .kind = EditKind::Translation, .translation = {10, 20}},
								{.tag = "\\org", .value = "(16,26)"}});
	EXPECT_FALSE(mixed);
	EXPECT_TRUE(mixed.edits.empty());
}

TEST(visual_geometry_link, return_to_start_restores_unsupported_source_bytes_and_snapshot_owns_source) {
	AssStyle style;
	auto line = Dialogue(R"({\pos(20,30)\clip(0,0,20,20)\t(0,500,\frz30)}Text)", 7, 4);
	auto const original = line.Text.get();
	Snapshot source(line, &style, {640, 480});
	line.Text = "rebound";
	auto result = Apply(source, {}, {640, 480}, true);
	ASSERT_TRUE(result);
	ASSERT_EQ(1u, result.edits.size());
	EXPECT_EQ(7, result.edits[0].id);
	EXPECT_EQ(4, result.edits[0].row);
	EXPECT_EQ(original, result.edits[0].original_text);
	EXPECT_EQ(original, result.edits[0].text);
}
