#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/resample_dialog_policy.h"
#include "../../src/resolution_resampler.h"
#include "../../src/subtitle_history.h"
#include "../../src/video_property_update.h"
#include "../../src/video_property_update_requests.h"

#include <libaegisub/exception.h>

#include <climits>
#include <limits>

TEST(video_property_update, unset_script_resolution_is_forced_to_video_resolution_even_for_dummy_provider) {
	VideoPropertyUpdateInput input;
	input.set_properties = false;
	input.resolution_type = ScriptResolutionType::None;
	input.video_width = 1920;
	input.video_height = 1080;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.set_resolution);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_TRUE(plan.ShouldCommit());
}

TEST(video_property_update, matrix_only_change_keeps_commit_without_prompt) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.current_matrix = "TV.601";
	input.provider_matrix = "TV.709";
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 1280;
	input.script_height = 720;
	input.video_width = 640;
	input.video_height = 360;
	input.mismatch_mode = VideoResolutionMismatchMode::Ignore;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.update_matrix);
	EXPECT_FALSE(plan.set_resolution);
	EXPECT_FALSE(plan.resample_mode.has_value());
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_TRUE(plan.ShouldCommit());
}

TEST(video_property_update, missing_layout_res_prompts_even_when_script_resolution_matches_video) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 1920;
	input.script_height = 1080;
	input.video_width = 1920;
	input.video_height = 1080;
	input.mismatch_mode = VideoResolutionMismatchMode::Ignore;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.prompt_for_layout_res);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_FALSE(plan.set_resolution);
}

TEST(video_property_update, incomplete_layout_res_prompts_even_when_script_resolution_matches_video) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 1920;
	input.script_height = 1080;
	input.video_width = 1920;
	input.video_height = 1080;
	input.layout_res_x = 1920;
	input.layout_res_y = 0;
	input.mismatch_mode = VideoResolutionMismatchMode::Ignore;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.prompt_for_layout_res);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_FALSE(plan.set_resolution);
}

TEST(video_property_update, set_mode_updates_resolution_without_prompt) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 640;
	input.script_height = 360;
	input.video_width = 1280;
	input.video_height = 720;
	input.mismatch_mode = VideoResolutionMismatchMode::Set;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.set_resolution);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_TRUE(plan.ShouldCommit());
}

TEST(video_property_update, resample_mode_auto_stretches_when_aspect_ratio_matches) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 640;
	input.script_height = 360;
	input.video_width = 1280;
	input.video_height = 720;
	input.mismatch_mode = VideoResolutionMismatchMode::Resample;

	auto plan = PlanVideoPropertyUpdate(input);

	ASSERT_TRUE(plan.resample_mode.has_value());
	EXPECT_EQ(ResampleARMode::Stretch, *plan.resample_mode);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
}

TEST(video_property_update, resample_mode_prompts_when_aspect_ratio_changes) {
	VideoPropertyUpdateInput input;
	input.set_properties = true;
	input.resolution_type = ScriptResolutionType::PlayRes;
	input.script_width = 640;
	input.script_height = 480;
	input.video_width = 1280;
	input.video_height = 720;
	input.mismatch_mode = VideoResolutionMismatchMode::Resample;

	auto plan = PlanVideoPropertyUpdate(input);

	EXPECT_TRUE(plan.prompt_for_resolution_mismatch);
	EXPECT_TRUE(plan.aspect_ratio_changed);
	EXPECT_FALSE(plan.resample_mode.has_value());
}

TEST(video_property_update, prompt_choice_mapping_rejects_border_actions_when_aspect_ratio_matches) {
	EXPECT_EQ(VideoResolutionMismatchChoice::SetScriptResolution, *ParseVideoResolutionMismatchChoice(0, false));
	EXPECT_EQ(VideoResolutionMismatchChoice::ResampleStretch, *ParseVideoResolutionMismatchChoice(1, false));
	EXPECT_EQ(std::nullopt, ParseVideoResolutionMismatchChoice(2, false));
	EXPECT_EQ(std::nullopt, ParseVideoResolutionMismatchChoice(3, false));
}

TEST(video_property_update, resolve_choice_sets_expected_resample_mode) {
	VideoPropertyUpdatePlan plan;
	plan.prompt_for_resolution_mismatch = true;

	auto resolved = ResolveVideoResolutionMismatchChoice(plan, VideoResolutionMismatchChoice::ResampleRemoveBorder);

	EXPECT_FALSE(resolved.prompt_for_resolution_mismatch);
	ASSERT_TRUE(resolved.resample_mode.has_value());
	EXPECT_EQ(ResampleARMode::RemoveBorder, *resolved.resample_mode);
	EXPECT_FALSE(resolved.set_resolution);
}

TEST(video_property_update, resolution_mismatch_request_clamps_default_and_lists_border_choices_for_aspect_change) {
	VideoPropertyUpdateInput input;
	input.script_width = 640;
	input.script_height = 480;
	input.video_width = 1280;
	input.video_height = 720;

	auto request = BuildVideoResolutionMismatchRequest(input, true, 99);

	EXPECT_EQ("Resolution mismatch", request.title);
	EXPECT_NE(std::string::npos, request.message.find("1280 x 720"));
	EXPECT_NE(std::string::npos, request.message.find("640 x 480"));
	ASSERT_EQ(4u, request.choices.size());
	EXPECT_EQ("Set to video resolution", request.choices[0]);
	EXPECT_EQ("Resample script (stretch to new aspect ratio)", request.choices[1]);
	EXPECT_EQ("Resample script (add borders)", request.choices[2]);
	EXPECT_EQ("Resample script (remove borders)", request.choices[3]);
	EXPECT_EQ(3, request.default_choice);
	EXPECT_EQ("Resolution mismatch", request.help_page);
}

TEST(video_property_update, layout_res_request_defaults_to_set_video_resolution) {
	VideoPropertyUpdateInput input;
	input.video_width = 1920;
	input.video_height = 1080;

	auto request = BuildLayoutResRequest(input);

	EXPECT_EQ("LayoutRes not set", request.title);
	EXPECT_NE(std::string::npos, request.message.find("1920 x 1080"));
	ASSERT_EQ(2u, request.choices.size());
	EXPECT_EQ("Set to video resolution", request.choices[0]);
	EXPECT_EQ("Not now", request.choices[1]);
	EXPECT_EQ(0, request.default_choice);
	EXPECT_EQ("Properties", request.help_page);
}

TEST(resample_dialog_policy, initializes_settings_from_script_when_video_is_missing) {
	AssFile file;
	file.LoadDefault(false);
	file.SetResolution(ScriptResolutionType::None, 1280, 720);
	file.SetScriptInfo("YCbCr Matrix", "TV.601");

	auto reference = BuildResampleDialogReference(file, nullptr);
	ResampleSettings settings = {};
	InitializeResampleSettings(settings, reference);

	EXPECT_FALSE(reference.has_video);
	EXPECT_EQ(1280, settings.source_x);
	EXPECT_EQ(720, settings.source_y);
	EXPECT_EQ(1280, settings.dest_x);
	EXPECT_EQ(720, settings.dest_y);
	EXPECT_EQ(YCbCrMatrix::tv_601, settings.source_matrix);
	EXPECT_EQ(YCbCrMatrix::tv_601, settings.dest_matrix);
}

TEST(resample_dialog_policy, button_state_matches_aspect_ratio_and_manual_margin_rules) {
	ResampleDialogReference reference;
	reference.has_video = true;
	reference.script_w = 640;
	reference.script_h = 480;
	reference.video_w = 1280;
	reference.video_h = 720;

	ResampleSettings settings = {};
	settings.source_x = 640;
	settings.source_y = 480;
	settings.dest_x = 1280;
	settings.dest_y = 720;
	settings.ar_mode = ResampleARMode::Manual;

	auto symmetrical = BuildResampleDialogButtonState(reference, settings, true);
	EXPECT_FALSE(symmetrical.from_video_enabled);
	EXPECT_FALSE(symmetrical.from_script_enabled);
	EXPECT_TRUE(symmetrical.ar_mode_enabled);
	EXPECT_TRUE(symmetrical.symmetrical_enabled);
	EXPECT_TRUE(symmetrical.margin_left_enabled);
	EXPECT_TRUE(symmetrical.margin_top_enabled);
	EXPECT_FALSE(symmetrical.margin_right_enabled);
	EXPECT_FALSE(symmetrical.margin_bottom_enabled);

	auto asymmetric = BuildResampleDialogButtonState(reference, settings, false);
	EXPECT_TRUE(asymmetric.margin_right_enabled);
	EXPECT_TRUE(asymmetric.margin_bottom_enabled);
}

TEST(resample_dialog_policy, layout_warning_is_scoped_to_potential_override_blocks) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	for (auto const *text : {R"(please type \be1)", R"(\frx1{\bord2}text\fry3)", R"({comment}\be1)"}) {
		row.Text = text;
		EXPECT_FALSE(HasLayoutResSensitiveTags(file)) << text;
	}
	for (auto const *text : {R"({\bord2}A{\t(\frx10)}B)", R"(\{\fry20}A)", R"({\be1)", R"({\ frx10}A)"}) {
		row.Text = text;
		EXPECT_TRUE(HasLayoutResSensitiveTags(file)) << text;
	}
}

TEST(resample_dialog_policy, detects_layout_res_sensitive_tags_on_dialogue_lines_only) {
	AssFile file;
	file.LoadDefault(false);
	file.Events.push_back(*new AssDialogue("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,plain"));
	EXPECT_FALSE(HasLayoutResSensitiveTags(file));

	file.Events.push_back(*new AssDialogue("Comment: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\frx10}ignored"));
	EXPECT_FALSE(HasLayoutResSensitiveTags(file));

	file.Events.push_back(*new AssDialogue("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\be1}sensitive"));
	EXPECT_TRUE(HasLayoutResSensitiveTags(file));
}

TEST(resolution_resampler, clamps_negative_renderer_clamped_override_values_when_rewriting) {
	AssFile file;
	file.LoadDefault(false);
	file.Events.push_back(*new AssDialogue("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\bord-2\\xbord-3\\ybord-4\\shad-5\\xshad-6\\yshad-7\\be-8\\blur-9\\fsp-10}x"));

	ResampleSettings settings = {};
	settings.source_x = 640;
	settings.source_y = 480;
	settings.dest_x = 1280;
	settings.dest_y = 960;
	settings.ar_mode = ResampleARMode::Stretch;
	settings.source_matrix = YCbCrMatrix::rgb;
	settings.dest_matrix = YCbCrMatrix::rgb;

	ResampleResolution(&file, settings);

	auto const& text = file.Events.front().Text.get();
	EXPECT_EQ("{\\bord0\\xbord0\\ybord0\\shad0\\xshad-12\\yshad-14\\be0\\blur0\\fsp-20}x", text);
}

TEST(resolution_resampler, stretch_uses_independent_border_and_shadow_axes_inside_transforms) {
	AssFile file;
	file.LoadDefault(true);
	file.Events.front().Text = R"({\xbord3\ybord4\fscx-10\fscy-20\t(0,500,\xshad-6\yshad7)}x)";
	ResampleSettings settings = {};
	settings.source_x = 640;
	settings.source_y = 480;
	settings.dest_x = 1280;
	settings.dest_y = 1440;
	settings.ar_mode = ResampleARMode::Stretch;
	settings.source_matrix = YCbCrMatrix::rgb;
	settings.dest_matrix = YCbCrMatrix::rgb;

	ResampleResolution(&file, settings);

	EXPECT_EQ(R"({\xbord6\ybord12\fscx0\fscy-20\t(0,500,\xshad-12\yshad21)}x)", file.Events.front().Text.get());
}

TEST(resolution_resampler, rewrites_compatible_override_colors_with_shared_formatter) {
	AssFile file;
	file.LoadDefault(false);
	file.Events.push_back(*new AssDialogue("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\c&HFFFFFF&tail}x"));

	ResampleSettings settings = {};
	settings.source_x = 640;
	settings.source_y = 480;
	settings.dest_x = 640;
	settings.dest_y = 480;
	settings.ar_mode = ResampleARMode::Stretch;
	settings.source_matrix = YCbCrMatrix::tv_601;
	settings.dest_matrix = YCbCrMatrix::tv_709;

	ResampleResolution(&file, settings);

	auto const& text = file.Events.front().Text.get();
	EXPECT_EQ("{\\c&HFFFFFF&}x", text);
}

namespace {
class Resampling : public testing::Test {
protected:
	AssFile file;
	SubtitleHistory history;
	agi::signal::Connection undo;
	agi::signal::Connection listener;
	std::vector<int> changes;
	ResampleSettings settings{.source_x = 640, .source_y = 480, .dest_x = 640, .dest_y = 480,
		.source_matrix = YCbCrMatrix::tv_601, .dest_matrix = YCbCrMatrix::tv_601};
	VideoPropertyUpdateInput input{.set_properties = true, .current_matrix = "TV.601", .provider_matrix = "TV.709",
		.resolution_type = ScriptResolutionType::PlayRes, .script_width = 640, .script_height = 480,
		.video_width = 1280, .video_height = 960, .mismatch_mode = VideoResolutionMismatchMode::Resample};

	Resampling() {
		file.LoadDefault(true);
		file.SetResolution(ScriptResolutionType::None, 640, 480);
		file.SetScriptInfo("LayoutResX", "");
		file.SetScriptInfo("LayoutResY", "");
		file.SetScriptInfo("YCbCr Matrix", "TV.601");
		auto& style = file.Styles.front();
		style.fontsize = 24.25;
		style.Margin = {-10, -11, -12};
		style.UpdateData();
		file.Events.front().Margin = style.Margin;
		file.Events.front().Text = R"({\b1 \i1\pbo-11}x)";
		undo = file.AddUndoManager([this](AssFileCommit commit) {
			history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 20);
		});
		file.Commit("", AssFile::COMMIT_NEW);
		listener = file.AddCommitListener([this](int type, AssDialogue const*) { changes.push_back(type); });
	}

	void CheckTransaction(int flags) {
		EXPECT_EQ(std::vector<int>{flags}, changes);
		auto snapshot = [&] {
			return std::vector<std::string>{file.GetScriptInfo("PlayResX"), file.GetScriptInfo("PlayResY"),
				file.GetScriptInfo("LayoutResX"), file.GetScriptInfo("LayoutResY"), file.GetScriptInfo("YCbCr Matrix"),
				file.Styles.front().GetEntryData(), file.Events.front().GetEntryData()};
		};
		auto after = snapshot();
		auto restore = [](SubtitleHistoryBookmark const&) {};
		ASSERT_TRUE(history.Undo(file, restore));
		EXPECT_FALSE(history.CanUndo());
		EXPECT_EQ("640", file.GetScriptInfo("PlayResX"));
		EXPECT_EQ("", file.GetScriptInfo("LayoutResX"));
		EXPECT_EQ("TV.601", file.GetScriptInfo("YCbCr Matrix"));
		EXPECT_EQ(24.25, file.Styles.front().fontsize);
		EXPECT_EQ(-11, file.Events.front().Margin[1]);
		EXPECT_EQ(R"({\b1 \i1\pbo-11}x)", file.Events.front().Text.get());
		ASSERT_TRUE(history.Redo(file, restore));
		EXPECT_EQ(after, snapshot());
		EXPECT_FALSE(history.CanRedo());
	}

	static constexpr int all_changes = AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_STYLES
		| AssFile::COMMIT_DIAG_META | AssFile::COMMIT_DIAG_TEXT;
};
}

TEST_F(Resampling, resamples_spacing_even_when_serialized_style_is_unchanged) {
	auto& style = file.Styles.front();
	style.fontsize = style.outline_w = style.shadow_w = 0;
	style.Margin = {};
	style.spacing = -3;
	style.UpdateData();
	auto original = style.GetEntryData();
	file.Commit("fixture", AssFile::COMMIT_STYLES);
	changes.clear();
	settings.dest_x = 1280;
	settings.dest_y = 960;
	ResampleResolution(&file, settings);
	ASSERT_EQ(1u, changes.size());
	EXPECT_NE(0, changes.front() & AssFile::COMMIT_STYLES);
	EXPECT_EQ(original, style.GetEntryData());
	EXPECT_EQ(-6, style.spacing);
	auto restore = [](SubtitleHistoryBookmark const&) {};
	ASSERT_TRUE(history.Undo(file, restore));
	EXPECT_EQ(-3, file.Styles.front().spacing);
	ASSERT_TRUE(history.Redo(file, restore));
	EXPECT_EQ(-6, file.Styles.front().spacing);
}

TEST_F(Resampling, identity_only_repairs_headers_once) {
	settings.ar_mode = ResampleARMode::Manual;
	settings.margin[0] = 30;
	ResampleResolution(&file, settings);
	ResampleResolution(&file, settings);
	EXPECT_EQ("640", file.GetScriptInfo("LayoutResX"));
	EXPECT_EQ(24.25, file.Styles.front().fontsize);
	EXPECT_EQ(-10, file.Styles.front().Margin[0]);
	EXPECT_EQ(-12, file.Events.front().Margin[2]);
	EXPECT_EQ(R"({\b1 \i1\pbo-11}x)", file.Events.front().Text.get());
	CheckTransaction(AssFile::COMMIT_SCRIPTINFO);
}

TEST_F(Resampling, scales_absolute_size_slots_and_preserves_signed_deltas) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	file.Events.front().Text = R"({\fs50\fs+2\fs-5\fs25(+2)\fs(, 12)\fs25(25)\t(0,500,\fs-2)}A)";
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\fs100\fs+2\fs-5\fs25(+2)\fs(, 24)\fs25(50)\t(0,500,\fs-2)}A)", file.Events.front().Text.get());
}

TEST_F(Resampling, absolute_size_exponents_scale_like_decimal_sizes) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	file.Events.front().Text = R"({\fs20\fs2e1\fs(2e1)\fs(,2E+1)note\fs+2e1\fs2e1junk}A)";
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\fs40\fs40\fs(40)\fs(,40)note\fs+2e1\fs2e1junk}A)", file.Events.front().Text.get());
}

TEST_F(Resampling, scales_the_effective_drawing_baseline_and_keeps_unrelated_bytes) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	file.Events.front().Text = R"({\pbo3(12)\pbo(, -4)note\pbo12(12)\pbo12 ()\pbo -12 (,)\p(1)note}m 1 2 l 3 4{\p1(0)note}m 5 6 l 7 8)";
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\pbo3(24)\pbo(, -8)note\pbo12(24)\pbo24 ()\pbo -24 (,)\p(1)note}m 2 4 l 6 8{\p1(0)note}m 5 6 l 7 8)", file.Events.front().Text.get());
}

TEST_F(Resampling, drawing_projection_scales_only_the_effective_drawing_payload) {
	file.Events.front().Text = R"(A{\p0(1)}m 1 2 l 3 4{\p2(0)}m 5 6 l 7 8)";
	settings.dest_x = 1280;
	settings.dest_y = 960;
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"(A{\p0(1)}m 2 4 l 6 8{\p2(0)}m 5 6 l 7 8)", file.Events.front().Text.get());
}

TEST_F(Resampling, drawing_coordinates_keep_compact_commands_separators_and_incomplete_tails) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	file.Events.front().Text = "{\\p1}m0 0l50\t0  50+40 0 40 7{\\p0}X";
	file.Events.push_back(*new AssDialogue);
	file.Events.back().Text = "{\\p1}m 0 0 b 1 2 3 4 5\t 6 7 8";
	ResampleResolution(&file, settings);
	EXPECT_EQ("{\\p1}m0 0l100\t0  100+80 0 80 7{\\p0}X", file.Events.front().Text.get());
	EXPECT_EQ("{\\p1}m 0 0 b 2 4 6 8 10\t 12 7 8", file.Events.back().Text.get());
}

TEST_F(Resampling, scaled_vector_clip_margins_use_drawing_units_without_changing_the_level) {
	file.Events.front().Text = R"({\clip(2,m 0 0 l 200 0 200 160 0 160)\p1}m 0 0 l 100 0 100 80 0 80)";
	ResampleResolution(&file, {.margin = {10, 0, 20, 0}, .source_x = 640, .source_y = 480,
		.dest_x = 650, .dest_y = 500, .ar_mode = ResampleARMode::Manual});
	EXPECT_EQ(R"({\clip(2,m 20 40 l 220 40 220 200 20 200)\p1}m 0 0 l 100 0 100 80 0 80)", file.Events.front().Text.get());
}

TEST_F(Resampling, invalid_vector_clip_level_cannot_publish_partial_margin_changes) {
	file.Events.push_back(*new AssDialogue);
	file.Events.back().Text = R"({\iclip(4294967297,m 1 2 l 3 4)}A)";
	auto before = file.Events.front().GetEntryData();
	ResampleSettings crop{.margin = {10, 0, 20, 0}, .source_x = 640, .source_y = 480,
		.dest_x = 650, .dest_y = 500, .ar_mode = ResampleARMode::Manual};
	EXPECT_THROW(ResampleResolution(&file, crop), agi::InvalidInputException);
	EXPECT_EQ(before, file.Events.front().GetEntryData());
	EXPECT_EQ("640", file.GetScriptInfo("PlayResX"));
	EXPECT_EQ(-10, file.Styles.front().Margin[0]);
	EXPECT_TRUE(changes.empty());
	EXPECT_FALSE(history.CanUndo());
}

TEST_F(Resampling, vector_clips_resample_coordinate_pairs_inside_transforms) {
	settings.dest_x = 1280;
	settings.dest_y = 1440;
	settings.ar_mode = ResampleARMode::Stretch;
	file.Events.front().Text = R"({\clip(2,m0 0l50 0 50 40 0 40)\t(0,500,\iclip(m 1  2 l 3 4))}X)";
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\clip(2,m0 0l100 0 100 120 0 120)\t(0,500,\iclip(m 2  6 l 6 12))}X)", file.Events.front().Text.get());
}

TEST_F(Resampling, color_only_preserves_geometry_and_unrelated_tag_bytes) {
	file.Events.front().Text = R"({\b1 \i1\fs24.250\c&H0000FF&\p1}m  1 2 l 3 4)";
	settings.dest_matrix = YCbCrMatrix::tv_709;
	ResampleResolution(&file, settings);
	EXPECT_EQ("TV.709", file.GetScriptInfo("YCbCr Matrix"));
	EXPECT_EQ(24.25, file.Styles.front().fontsize);
	EXPECT_EQ(-10, file.Events.front().Margin[0]);
	auto const& text = file.Events.front().Text.get();
	EXPECT_TRUE(text.starts_with(R"({\b1 \i1\fs24.250\c&H)"));
	EXPECT_TRUE(text.ends_with(R"(\p1}m  1 2 l 3 4)"));
	EXPECT_EQ(std::string::npos, text.find("&H0000FF&"));
}

TEST_F(Resampling, downscale_rounds_signed_halves_and_keeps_other_tags) {
	settings.dest_x = 320;
	settings.dest_y = 240;
	ResampleResolution(&file, settings);
	EXPECT_EQ((std::array<int, 3>{-5, -6, -6}), file.Styles.front().Margin);
	EXPECT_EQ(file.Styles.front().Margin, file.Events.front().Margin);
	EXPECT_EQ(R"({\b1 \i1\pbo-6}x)", file.Events.front().Text.get());
	CheckTransaction(all_changes);
}

TEST_F(Resampling, stretch_ignores_disabled_offsets) {
	settings.dest_x = 1280;
	settings.margin[0] = settings.margin[1] = 30;
	ResampleResolution(&file, settings);
	EXPECT_EQ((std::array<int, 3>{-20, -22, -12}), file.Events.front().Margin);
	EXPECT_EQ(24.25, file.Styles.front().fontsize);
	CheckTransaction(AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META);
}

TEST_F(Resampling, asymmetric_crop_and_padding_use_each_edge) {
	ResampleResolution(&file, {.margin = {-2, 12, -3, 23}, .source_x = 640, .source_y = 480,
		.dest_x = 1300, .dest_y = 1000, .ar_mode = ResampleARMode::Manual});
	EXPECT_EQ((std::array<int, 3>{-24, 2, -30}), file.Styles.front().Margin);
	EXPECT_EQ(file.Styles.front().Margin, file.Events.front().Margin);
	CheckTransaction(all_changes);
}

TEST_F(Resampling, invalid_dimensions_and_border_overflow_leave_document_untouched) {
	for (ResampleSettings bad : std::initializer_list<ResampleSettings>{
		{.margin = {-320, -320}, .source_x = 640, .source_y = 480, .dest_x = 1280, .dest_y = 720, .ar_mode = ResampleARMode::Manual},
		{.margin = {0, 0, -481}, .source_x = 640, .source_y = 480, .dest_x = 1280, .dest_y = 720, .ar_mode = ResampleARMode::Manual},
		{.margin = {1}, .source_x = INT_MAX, .source_y = 480, .dest_x = 640, .dest_y = 480, .ar_mode = ResampleARMode::Manual},
		{.source_x = 640, .source_y = INT_MAX, .dest_x = INT_MAX, .dest_y = 1, .ar_mode = ResampleARMode::AddBorder},
		{.source_x = 640, .source_y = 0, .dest_x = 640, .dest_y = 480},
		{.source_x = 640, .source_y = 480, .dest_x = -1, .dest_y = 480}}) {
		EXPECT_THROW(ResampleResolution(&file, bad), agi::InvalidInputException);
	}
	EXPECT_TRUE(changes.empty());
	EXPECT_FALSE(history.CanUndo());
	EXPECT_EQ("", file.GetScriptInfo("LayoutResX"));
	EXPECT_EQ(24.25, file.Styles.front().fontsize);
	EXPECT_EQ(-11, file.Events.front().Margin[1]);
}

TEST_F(Resampling, late_overflow_rejects_video_headers_styles_and_earlier_events_together) {
	file.Events.push_back(*new AssDialogue);
	file.Events.back().Text = R"({\clip(1,2,2147483647,4)}x)";
	auto plan = PlanVideoPropertyUpdate(input);
	EXPECT_THROW(ApplyVideoPropertyUpdatePlan(&file, input, plan), agi::InvalidInputException);
	EXPECT_EQ("TV.601", file.GetScriptInfo("YCbCr Matrix"));
	EXPECT_EQ("", file.GetScriptInfo("LayoutResX"));
	EXPECT_EQ(24.25, file.Styles.front().fontsize);
	EXPECT_EQ(-11, file.Events.front().Margin[1]);
	EXPECT_TRUE(changes.empty());
	EXPECT_FALSE(history.CanUndo());
}

TEST_F(Resampling, nonfinite_style_and_out_of_range_margin_do_not_publish) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	auto& style = file.Styles.front();
	style.spacing = std::numeric_limits<double>::max();
	EXPECT_THROW(ResampleResolution(&file, settings), agi::InvalidInputException);
	style.spacing = 0;
	file.Events.front().Margin[1] = INT_MIN;
	EXPECT_THROW(ResampleResolution(&file, settings), agi::InvalidInputException);
	EXPECT_EQ(INT_MIN, file.Events.front().Margin[1]);
	EXPECT_EQ(24.25, style.fontsize);
	EXPECT_EQ("640", file.GetScriptInfo("PlayResX"));
	EXPECT_TRUE(changes.empty());
	EXPECT_FALSE(history.CanUndo());
}

TEST_F(Resampling, nested_transform_preserves_spacing_and_skips_templates) {
	settings.dest_x = 1280;
	settings.dest_y = 960;
	file.Events.front().Text = R"({\t(0, 500,\b1 \fs12)\pos(2, 4)}x)";
	file.Events.push_back(*new AssDialogue(R"(Comment: 0,0:00:00.00,0:00:01.00,Default,,1,2,3,template line,{\fs10}x)"));
	auto original = file.Events.back().GetEntryData();
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\t(0, 500,\b1 \fs24)\pos(4, 8)}x)", file.Events.front().Text.get());
	EXPECT_EQ(original, file.Events.back().GetEntryData());
}

TEST_F(Resampling, adjacent_tags_cannot_rewrite_parameters_inside_previous_tag) {
	settings.dest_x = 1920;
	settings.dest_y = 1440;
	file.Events.front().Text = R"({\t(0, 500, 1, \fs15) \fs1}{\fn(a, \fs15)\fs1}{\clip(1,2,3,4) \fs1}x)";
	ResampleResolution(&file, settings);
	EXPECT_EQ(R"({\t(0, 500, 1, \fs45) \fs3}{\fn(a, \fs15)\fs3}{\clip(3,6,9,12) \fs3}x)", file.Events.front().Text.get());
}

TEST_F(Resampling, automatic_video_resample) {
	ApplyVideoPropertyUpdatePlan(&file, input, PlanVideoPropertyUpdate(input));
	EXPECT_EQ("TV.709", file.GetScriptInfo("YCbCr Matrix"));
	EXPECT_EQ(-22, file.Events.front().Margin[1]);
	CheckTransaction(all_changes);
}

TEST_F(Resampling, prompted_video_resample) {
	input.video_height = 720;
	auto plan = ResolveVideoResolutionMismatchChoice(PlanVideoPropertyUpdate(input), VideoResolutionMismatchChoice::ResampleAddBorder);
	ApplyVideoPropertyUpdatePlan(&file, input, plan);
	EXPECT_EQ("720", file.GetScriptInfo("LayoutResY"));
	CheckTransaction(all_changes);
}

TEST_F(Resampling, matrix_only) {
	input.mismatch_mode = VideoResolutionMismatchMode::Ignore;
	ApplyVideoPropertyUpdatePlan(&file, input, PlanVideoPropertyUpdate(input));
	EXPECT_EQ("TV.709", file.GetScriptInfo("YCbCr Matrix"));
	CheckTransaction(AssFile::COMMIT_SCRIPTINFO);
}

TEST_F(Resampling, layout_only) {
	input.provider_matrix = input.current_matrix;
	input.mismatch_mode = VideoResolutionMismatchMode::Ignore;
	auto plan = PlanVideoPropertyUpdate(input);
	plan.set_layout_res = true;
	ApplyVideoPropertyUpdatePlan(&file, input, plan);
	EXPECT_EQ("640", file.GetScriptInfo("PlayResX"));
	EXPECT_EQ("1280", file.GetScriptInfo("LayoutResX"));
	CheckTransaction(AssFile::COMMIT_SCRIPTINFO);
}

TEST_F(Resampling, ratio_threshold_and_independent_video_multiples) {
	EXPECT_FALSE(ResampleAspectRatioChanged(0, 1, 1, 1));
	EXPECT_FALSE(ResampleAspectRatioChanged(1009, 1000, 1, 1));
	EXPECT_FALSE(ResampleAspectRatioChanged(1010, 1000, 1, 1));
	EXPECT_TRUE(ResampleAspectRatioChanged(1011, 1000, 1, 1));
	input.video_width = 320;
	input.video_height = 480;
	auto plan = PlanVideoPropertyUpdate(input);
	EXPECT_FALSE(plan.prompt_for_resolution_mismatch);
	EXPECT_FALSE(plan.resample_mode);
}
