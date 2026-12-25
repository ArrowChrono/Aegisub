#include <main.h>

#include "../../src/ass/workspace.h"
#include "../../src/motion_track/apply_plan.h"
#include "../../src/perspective_ass_bounds.h"
#include "../../src/perspective_ass_state.h"

#include <ass_dialogue.h>
#include <ass_file.h>
#include <ass_style.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
using namespace aegisub::motion_track;
using namespace perspective;

struct Fixture {
	AssFile file;
	ApplyPlanInput input;
	AssDialogue *line;

	explicit Fixture(int frames = 10) {
		auto *style = new AssStyle;
		style->name = "Default";
		style->outline_w = 0;
		style->shadow_w = 0;
		file.Styles.push_back(*style);
		line = new AssDialogue;
		line->Start = 0;
		line->End = frames * 100;
		line->Text = R"({\an7\pos(300,200)\p1}m 0 0 l 120 0 120 40 0 40)";
		file.Events.push_back(*line);
		input.model = TrackModel::Affine;
		input.origin_center_x = 320;
		input.origin_center_y = 240;
		input.decode_interval = input.direction_domain = {.first = 0, .last = frames - 1};
		input.storage_width = input.script_width = 1920;
		input.storage_height = input.script_height = 1080;
		input.timecodes = agi::vfr::Framerate(10.0);
		input.video_frame_count = frames;
		input.options.mode = ApplyMode::Exact;
		input.options.compact_epsilon = 0.075;
		for (int frame = 0; frame < frames; ++frame) {
			TrackSample sample;
			sample.frame = frame;
			sample.model = input.model;
			sample.status = TrackStatus::Ok;
			sample.center_x = input.origin_center_x;
			sample.center_y = input.origin_center_y;
			input.samples.push_back(sample);
		}
	}

	void Matrix(int frame, std::array<double, 9> values) {
		auto& sample = input.samples.at(frame);
		sample.model = input.model;
		sample.transform.matrix = values;
		sample.center_x = input.origin_center_x + values[2] / values[8];
		sample.center_y = input.origin_center_y + values[5] / values[8];
	}

	[[nodiscard]] ForwardResult Render(AssDialogue const& event, int time) const {
		auto const evaluated = PerspectiveEvent(file, event, {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)}).At(time);
		EXPECT_TRUE(evaluated) << DescribeAssStateError(evaluated.error);
		if (!evaluated)
			return {.error = ForwardError::NonFiniteState};
		ForwardInput forward;
		forward.play_resolution = {.width = static_cast<double>(input.script_width), .height = static_cast<double>(input.script_height)};
		forward.video_storage_resolution = Resolution{.width = static_cast<double>(input.storage_width), .height = static_cast<double>(input.storage_height)};
		int const layout_x = file.GetScriptInfoAsInt("LayoutResX");
		int const layout_y = file.GetScriptInfoAsInt("LayoutResY");
		if (layout_x > 0 && layout_y > 0)
			forward.layout_resolution = Resolution{.width = static_cast<double>(layout_x), .height = static_cast<double>(layout_y)};
		auto const layout_aspect = ResolvePerspectiveLayoutAspect(forward);
		EXPECT_TRUE(layout_aspect.has_value());
		if (!layout_aspect)
			return {.error = ForwardError::InvalidResolution};
		auto const bounds = EvaluateAssBaseBounds({.line = &event, .state = &evaluated.value, .text_extents = input.text_extents, .layout_aspect = *layout_aspect});
		EXPECT_TRUE(bounds) << DescribeAssBoundsError(bounds.error);
		if (!bounds)
			return {.error = ForwardError::InvalidBounds};
		forward.bounds = bounds.value;
		forward.state = evaluated.value.transform;
		return ForwardQuad(forward);
	}

	[[nodiscard]] PlannedLinePart const *Part(MotionTrackApplyPlan const& plan, int frame) const {
		int const time = input.timecodes.TimeAtFrame(frame);
		for (auto const& planned : plan.lines) {
			if (planned.source != line)
				continue;
			for (auto const& part : planned.parts)
				if (part.covered && static_cast<int>(agi::Time(part.start_ms)) <= time && time < static_cast<int>(agi::Time(part.end_ms)))
					return &part;
		}
		return nullptr;
	}

	void ExpectSeedPosition(MotionTrackApplyPlan const& plan, double expected) {
		using namespace aegisub::ass;
		auto const *part = Part(plan, input.timecodes.FrameAtTime(input.seed_time_ms));
		ASSERT_NE(nullptr, part);
		AssDialogue written(*line);
		written.Text = part->text;
		written.Start = static_cast<int>(agi::Time(part->start_ms));
		written.End = static_cast<int>(agi::Time(part->end_ms));
		for (auto const *event : {line, &written}) {
			auto snapshot = InspectEvent(file, *event, ParseDialogueText(event->Text.get()), Target::VSFilter);
			snapshot.context.play_width = input.script_width;
			snapshot.context.play_height = input.script_height;
			snapshot.context.project_position = true;
			snapshot.context.storage_width = input.storage_width;
			snapshot.context.storage_height = input.storage_height;
			auto const pose = ReadLanguageTransform(snapshot, input.seed_time_ms);
			ASSERT_TRUE(pose);
			EXPECT_NEAR(expected, pose->position.x, 0.05) << event->Text.get();
		}
	}

	void ExpectFrames(MotionTrackApplyPlan const& plan, double tolerance) const {
		ASSERT_EQ(ApplyPlanStatus::Ok, plan.status) << plan.message;
		ASSERT_TRUE(std::ranges::any_of(plan.lines, [&](auto const& planned) { return planned.source == line; }));
		auto const source = Render(*line, std::clamp(input.seed_time_ms,
													 line->Start.GetMillisecond(), line->End.GetMillisecond() - 1));
		ASSERT_TRUE(source) << DescribeForwardError(source.error);
		auto const projected = ProjectPlan(file, plan, input);
		auto const line_index = static_cast<size_t>(std::ranges::find(plan.lines, line, &PlannedLine::source) - plan.lines.begin());
		TrackSample const *previous = nullptr;
		for (auto const& sample : input.samples) {
			SCOPED_TRACE(sample.frame);
			if (sample.status == TrackStatus::Ok)
				previous = &sample;
			ASSERT_NE(nullptr, previous);
			int const time = input.timecodes.TimeAtFrame(sample.frame);
			if (time < static_cast<int>(line->Start) || time >= static_cast<int>(line->End))
				continue;
			auto const *part = Part(plan, sample.frame);
			ASSERT_NE(nullptr, part);
			AssDialogue event(*line);
			// The saved ASS event carries centiseconds. The evaluator accepts
			// raw milliseconds, so round here to verify actual serialized timing.
			event.Start = static_cast<int>(agi::Time(part->start_ms));
			event.End = static_cast<int>(agi::Time(part->end_ms));
			event.Text = part->text;
			auto const actual = Render(event, input.timecodes.TimeAtFrame(sample.frame));
			ASSERT_TRUE(actual) << DescribeForwardError(actual.error);
			double const x_ratio = static_cast<double>(input.storage_width) / input.script_width;
			double const y_ratio = static_cast<double>(input.storage_height) / input.script_height;
			auto const preview = std::ranges::find_if(projected, [&](auto const& outline) {
				return outline.line == line_index && outline.frame == sample.frame;
			});
			ASSERT_NE(projected.end(), preview);
			for (size_t corner = 0; corner < source.quad.size(); ++corner) {
				EXPECT_NEAR(actual.quad[corner].x * x_ratio, preview->quad[corner].x, 1e-8);
				EXPECT_NEAR(actual.quad[corner].y * y_ratio, preview->quad[corner].y, 1e-8);
				double const x = source.quad[corner].x * x_ratio - input.origin_center_x;
				double const y = source.quad[corner].y * y_ratio - input.origin_center_y;
				auto const& h = previous->transform.matrix;
				double const w = h[6] * x + h[7] * y + h[8];
				double const expected_x = (h[0] * x + h[1] * y + h[2]) / w + input.origin_center_x;
				double const expected_y = (h[3] * x + h[4] * y + h[5]) / w + input.origin_center_y;
				double const error = std::hypot(actual.quad[corner].x * x_ratio - expected_x,
												actual.quad[corner].y * y_ratio - expected_y);
				EXPECT_LE(error, tolerance) << "corner " << corner << ": " << part->text;
			}
		}
	}
};

} // namespace

TEST(motion_track_geometry_apply, geometry_rejection_identifies_authored_bytes_before_seed_placement) {
	Fixture fixture;
	std::string const original = R"({\pos(0300,0200)\frz12junk\p1}m 0 0 l 120 0 120 40 0 40)";
	fixture.line->Text = original;
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, plan.status);
	EXPECT_FALSE(plan.has_mutations());
	EXPECT_EQ(original, fixture.line->Text.get());
	ASSERT_TRUE(plan.geometry_issue) << plan.message;
	auto const& issue = *plan.geometry_issue;
	EXPECT_EQ(aegisub::ass::Target::Libass, issue.target);
	EXPECT_EQ(aegisub::ass::field::RotateZ, issue.fields);
	EXPECT_EQ(R"(\frz12junk)", original.substr(issue.span.start, issue.span.length));
	EXPECT_FALSE(issue.reason.empty());
	EXPECT_EQ(issue.Describe(), plan.message);
}

TEST(motion_track_geometry_apply, animation_rejected_before_geometry_preserves_source) {
	Fixture fixture;
	fixture.line->Text = R"({\pos(300,200)\t(0,500,\frz30)\p1}m 0 0 l 120 0 120 40 0 40)";
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, plan.status);
	EXPECT_FALSE(plan.geometry_issue);
	EXPECT_FALSE(plan.message.empty());
	EXPECT_EQ(R"({\pos(300,200)\t(0,500,\frz30)\p1}m 0 0 l 120 0 120 40 0 40)", fixture.line->Text.get());
}

TEST(motion_track_geometry_apply, named_reset_keeps_the_blocker_message) {
	Fixture fixture;
	fixture.line->Text = R"({\pos(300,200)\rDefault\p1}m 0 0 l 120 0 120 40 0 40)";
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, plan.status);
	EXPECT_FALSE(plan.geometry_issue);
	EXPECT_EQ(DescribeAssApplyBlocker(AssApplyBlocker::UnsupportedNamedReset), plan.message);
}

TEST(motion_track_geometry_apply, exact_affine_composes_existing_3d_shear_origin_and_nonuniform_resolutions) {
	Fixture fixture;
	fixture.input.script_width = 1280;
	fixture.input.script_height = 540;
	fixture.file.SetScriptInfo("PlayResX", "1280");
	fixture.file.SetScriptInfo("PlayResY", "540");
	fixture.file.SetScriptInfo("LayoutResX", "1024");
	fixture.file.SetScriptInfo("LayoutResY", "768");
	fixture.line->Text = R"({\an7\pos(300,200)\org(250,170)\frx12\fry-8\frz10\fax0.15\fay0.05\fscx110\fscy85\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1 + 0.02 * frame, 0.015 * frame, 2.0 * frame,
							   -0.005 * frame, 1 - 0.01 * frame, -1.0 * frame, 0, 0, 1});
	auto const original = fixture.line->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	EXPECT_EQ(original, fixture.line->Text.get());
	EXPECT_EQ(0, fixture.line->Start);
	EXPECT_EQ(1000, fixture.line->End);
}

TEST(motion_track_geometry_apply, exact_homography_matches_independent_four_corner_projection) {
	Fixture fixture;
	fixture.input.model = TrackModel::Homography;
	fixture.input.script_width = 960;
	fixture.file.SetScriptInfo("PlayResX", "960");
	fixture.file.SetScriptInfo("PlayResY", "1080");
	fixture.file.SetScriptInfo("LayoutResX", "1280");
	fixture.file.SetScriptInfo("LayoutResY", "720");
	fixture.line->Text = R"({\an7\pos(200,150)\frz13\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1 + 0.004 * frame, 0.003 * frame, 1.5 * frame,
							   0.002 * frame, 1 - 0.003 * frame, -0.5 * frame,
							   0.00008 * frame, -0.00004 * frame, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	EXPECT_EQ(10u, plan.event_count);
}

TEST(motion_track_geometry_apply, full_pose_freezes_move_at_seed_and_keeps_sliced_fade) {
	Fixture fixture(5);
	fixture.line->Text = R"({\an7\move(300,200,320,210,0,400)\org(250.25,170.5)\frz12\p1}m 0 0 l 120 0 120 40 0 40)";
	fixture.input.seed_time_ms = 200;
	fixture.input.options.apply_fad = true;
	auto& fade = fixture.input.fade_interval.emplace();
	fade.fade_in.detected = true;
	fade.fade_in.full_visibility_frame = 2;
	for (int frame = 0; frame < 5; ++frame)
		fixture.Matrix(frame, {1, 0, 2.0 * (frame - 2), 0, 1, 0, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	auto const *first = fixture.Part(plan, 0);
	auto const *seed = fixture.Part(plan, 2);
	ASSERT_NE(nullptr, first);
	ASSERT_NE(nullptr, seed);
	EXPECT_NE(std::string::npos, first->text.find("\\fad"));
	EXPECT_EQ(std::string::npos, seed->text.find("\\fad"));
	EXPECT_EQ(std::string::npos, seed->text.find("\\move("));
}

TEST(motion_track_geometry_apply, exact_position_precision_applies_even_to_unchanged_geometry) {
	for (auto model : {TrackModel::Translation, TrackModel::Similarity,
					   TrackModel::Affine, TrackModel::Homography}) {
		SCOPED_TRACE(static_cast<int>(model));
		Fixture fixture(3);
		fixture.input.model = model;
		fixture.line->Text = R"({\an7\pos(300.031,200.019)\org(250,170)\p1}m 0 0 l 120 0 120 40 0 40)";
		auto const original = fixture.line->Text.get();
		fixture.input.options.position_decimals = 0;
		auto const coarse = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
		fixture.ExpectFrames(coarse, 0.05);
		ASSERT_TRUE(coarse.has_mutations()) << coarse.message;
		EXPECT_NE(std::string::npos, coarse.lines.front().parts.front().text.find(R"(\pos(300,200))"));
		EXPECT_DOUBLE_EQ(300.0, coarse.lines.front().parts.front().x0);
		EXPECT_DOUBLE_EQ(200.0, coarse.lines.front().parts.front().y0);

		fixture.input.options.position_decimals = 2;
		auto const precise = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
		fixture.ExpectFrames(precise, 0.05);
		ASSERT_TRUE(precise.has_mutations()) << precise.message;
		EXPECT_NE(std::string::npos, precise.lines.front().parts.front().text.find(R"(\pos(300.03,200.02))"));
		EXPECT_NE(coarse.lines.front().parts.front().text, precise.lines.front().parts.front().text);
		EXPECT_DOUBLE_EQ(300.03, precise.lines.front().parts.front().x0);
		EXPECT_DOUBLE_EQ(200.02, precise.lines.front().parts.front().y0);
		EXPECT_EQ(original, fixture.line->Text.get());
	}
}

TEST(motion_track_geometry_apply, compact_position_quantization_uses_output_pixel_budget_and_move_precision) {
	Fixture fixture(4);
	fixture.input.options.mode = ApplyMode::Compact;
	fixture.input.options.compact_epsilon = 0.2;
	fixture.input.options.position_decimals = 1;
	fixture.input.script_width = 960;
	fixture.input.script_height = 360;
	fixture.line->Text = R"({\an7\pos(300.04,200.04)\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int frame = 0; frame < 4; ++frame)
		fixture.Matrix(frame, {1, 0, 20.0 * frame, 0, 1, 0, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	// The 0.04 script-pixel rounding adds sqrt(0.08^2 + 0.12^2) video
	// pixels: above the solver's internal 0.05 threshold, below the user's 0.2.
	fixture.ExpectFrames(plan, 0.2);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	ASSERT_EQ(1u, plan.event_count);
	auto const& part = plan.lines.front().parts.front();
	EXPECT_NE(std::string::npos, part.text.find(R"(\move(300,200,330,200,0,300))"));
	EXPECT_DOUBLE_EQ(300.0, part.x0);
	EXPECT_DOUBLE_EQ(330.0, part.x1);
}

TEST(motion_track_geometry_apply, insufficient_position_precision_rejects_all_targets_and_recovers) {
	Fixture fixture(3);
	fixture.input.options.position_decimals = 0;
	auto *second = new AssDialogue(*fixture.line);
	second->Text = R"({\an7\pos(300.4,200)\org(250,170)\frx12\fry-8\p1}m 0 0 l 120 0 120 40 0 40)";
	fixture.file.Events.push_back(*second);
	auto const first_original = fixture.line->Text.get();
	auto const second_original = second->Text.get();
	auto const first_only = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	ASSERT_TRUE(first_only.has_mutations()) << first_only.message;
	auto const rejected = BuildApplyPlan(fixture.file, {fixture.line, second}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, rejected.status);
	EXPECT_FALSE(rejected.has_mutations());
	EXPECT_TRUE(rejected.lines.empty());
	EXPECT_EQ(0u, rejected.event_count);
	EXPECT_NE(std::string::npos, rejected.message.find("Position decimals"));
	EXPECT_EQ(ApplyFailure::Budget, rejected.diagnostic.reason);
	EXPECT_EQ(1u, rejected.diagnostic.line);
	EXPECT_GE(rejected.diagnostic.frame, 0);
	ASSERT_TRUE(rejected.diagnostic.error);
	ASSERT_TRUE(rejected.diagnostic.budget);
	EXPECT_GT(*rejected.diagnostic.error, *rejected.diagnostic.budget);
	EXPECT_EQ(first_original, fixture.line->Text.get());
	EXPECT_EQ(second_original, second->Text.get());

	fixture.input.options.position_decimals = 3;
	auto const accepted = BuildApplyPlan(fixture.file, {fixture.line, second}, fixture.input);
	ASSERT_TRUE(accepted.has_mutations()) << accepted.message;
	ASSERT_EQ(2u, accepted.lines.size());
	fixture.ExpectFrames(accepted, 0.05);
	fixture.line = second;
	fixture.ExpectFrames(accepted, 0.05);
}

TEST(motion_track_geometry_apply, text_homography_calibrates_layout_glyph_width_and_spacing_before_projection) {
	Fixture fixture;
	fixture.input.model = TrackModel::Homography;
	fixture.input.script_width = 960;
	fixture.input.script_height = 540;
	fixture.file.SetScriptInfo("PlayResX", "960");
	fixture.file.SetScriptInfo("PlayResY", "540");
	fixture.file.SetScriptInfo("LayoutResX", "1920");
	fixture.file.SetScriptInfo("LayoutResY", "540");
	fixture.line->Text = R"({\an6\pos(400,240)\org(360,220)\frz-17\frx8\fry-6\fscx115\fscy90\fs40\fsp3}TRACK)";
	fixture.input.text_extents = [](AssStyle *style, std::string const& text,
									double& width, double& height, double& descent, double& leading) {
		EXPECT_EQ("TRACK", text);
		EXPECT_DOUBLE_EQ(40.0, style->fontsize);
		EXPECT_DOUBLE_EQ(100.0, style->scalex);
		EXPECT_DOUBLE_EQ(100.0, style->scaley);
		// Layout has twice as many horizontal pixels per script unit:
		// spacing follows that ratio, while the glyph measurement follows Y.
		EXPECT_DOUBLE_EQ(6.0, style->spacing);
		width = 60.0 + 4.0 * style->spacing;
		height = 24.0;
		descent = 4.0;
		leading = 0.0;
		return true;
	};
	auto const evaluated = PerspectiveEvent(fixture.file, *fixture.line, {.width = 960, .height = 540}).At(0);
	ASSERT_TRUE(evaluated) << DescribeAssStateError(evaluated.error);
	ASSERT_FALSE(evaluated.value.drawing_mode);
	EXPECT_EQ(6, evaluated.value.transform.alignment);
	EXPECT_DOUBLE_EQ(3.0, evaluated.value.text_style.spacing);
	ForwardInput metric;
	metric.play_resolution = {.width = 960, .height = 540};
	metric.layout_resolution = Resolution{.width = 1920, .height = 540};
	metric.video_storage_resolution = Resolution{.width = 1920, .height = 1080};
	auto const aspect = ResolvePerspectiveLayoutAspect(metric);
	ASSERT_TRUE(aspect.has_value());
	EXPECT_DOUBLE_EQ(2.0, *aspect);
	auto const bounds = EvaluateAssBaseBounds({.line = fixture.line, .state = &evaluated.value, .text_extents = fixture.input.text_extents, .layout_aspect = *aspect});
	ASSERT_TRUE(bounds) << DescribeAssBoundsError(bounds.error);
	EXPECT_EQ(BoundsKind::Text, bounds.value.kind);
	EXPECT_DOUBLE_EQ(0.0, bounds.value.rectangle.left);
	EXPECT_DOUBLE_EQ(0.0, bounds.value.rectangle.top);
	EXPECT_DOUBLE_EQ(42.0, bounds.value.rectangle.right); // 60 / 2 glyph width + 4 * 3 spacing
	EXPECT_DOUBLE_EQ(24.0, bounds.value.rectangle.bottom);
	auto const shift = ResolveBoundsAlignmentShift(bounds.value, 6);
	EXPECT_DOUBLE_EQ(-42.0, shift.x);
	EXPECT_DOUBLE_EQ(-12.0, shift.y);

	// A second ratio checks the callback's input as well as the returned box;
	// otherwise production and verification could both accidentally use 1.
	auto const half_aspect_measurer = [](AssStyle *style, std::string const& text,
										 double& width, double& height, double& descent, double& leading) {
		EXPECT_EQ("TRACK", text);
		EXPECT_DOUBLE_EQ(1.5, style->spacing);
		width = 60.0 + 4.0 * style->spacing;
		height = 24.0;
		descent = 4.0;
		leading = 0.0;
		return true;
	};
	auto const narrower_layout = EvaluateAssBaseBounds({.line = fixture.line, .state = &evaluated.value, .text_extents = half_aspect_measurer, .layout_aspect = 0.5});
	ASSERT_TRUE(narrower_layout) << DescribeAssBoundsError(narrower_layout.error);
	EXPECT_DOUBLE_EQ(132.0, narrower_layout.value.rectangle.right); // 60 / 0.5 + 4 * 3
	EXPECT_DOUBLE_EQ(24.0, narrower_layout.value.rectangle.bottom);
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1 + 0.01 * frame, 0.005 * frame, 2.0 * frame,
							   -0.003 * frame, 1 - 0.005 * frame, -1.0 * frame,
							   0.00008 * frame, -0.00004 * frame, 1});
	auto const original = fixture.line->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	EXPECT_EQ(original, fixture.line->Text.get());
}

TEST(motion_track_geometry_apply, vertical_font_affine_tracking_preserves_semantic_z_rotation) {
	Fixture fixture(6);
	fixture.line->Text = R"({\fn@Vertical Motion\an5\pos(300,200)\frz90\fs32}VERT)";
	fixture.input.text_extents = [](AssStyle *style, std::string const& text,
									double& width, double& height, double& descent, double& leading) {
		EXPECT_EQ("@Vertical Motion", style->font);
		EXPECT_EQ("VERT", text);
		EXPECT_DOUBLE_EQ(32.0, style->fontsize);
		EXPECT_DOUBLE_EQ(100.0, style->scalex);
		EXPECT_DOUBLE_EQ(100.0, style->scaley);
		width = 48.0;
		height = 18.0;
		descent = 3.0;
		leading = 0.0;
		return true;
	};
	for (int frame = 0; frame < 6; ++frame)
		fixture.Matrix(frame, {1 + 0.01 * frame, 0.02 * frame, 2.0 * frame,
							   -0.005 * frame, 1 - 0.005 * frame, -1.0 * frame, 0, 0, 1});
	auto const original = fixture.line->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	ASSERT_EQ(ApplyPlanStatus::Ok, plan.status) << plan.message;
	for (int frame = 0; frame < 6; ++frame) {
		SCOPED_TRACE(frame);
		auto const *part = fixture.Part(plan, frame);
		ASSERT_NE(nullptr, part);
		EXPECT_NE(std::string::npos, part->text.find(R"(\fn@Vertical Motion\)"));
		EXPECT_TRUE(part->text.ends_with("VERT"));
		AssDialogue emitted(*fixture.line);
		emitted.Start = static_cast<int>(agi::Time(part->start_ms));
		emitted.End = static_cast<int>(agi::Time(part->end_ms));
		emitted.Text = part->text;
		auto const evaluated = PerspectiveEvent(fixture.file, emitted, {.width = 1920, .height = 1080}).At(fixture.input.timecodes.TimeAtFrame(frame));
		ASSERT_TRUE(evaluated) << DescribeAssStateError(evaluated.error);
		EXPECT_DOUBLE_EQ(90.0, evaluated.value.transform.rotation_z);
		EXPECT_EQ("@Vertical Motion", evaluated.value.text_style.font_name);
	}
	EXPECT_EQ(original, fixture.line->Text.get());
}

TEST(motion_track_geometry_apply, translation_moves_clip_and_original_rotation_origin_with_glyphs) {
	Fixture fixture;
	fixture.input.model = TrackModel::Translation;
	fixture.input.options.mode = ApplyMode::Compact;
	fixture.line->Text = R"({\an7\pos(300,200)\org(260,170)\frz20\clip(200,100,500,350)\bord0\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1, 0, 2.0 * frame, 0, 1, -1.0 * frame, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, 0.05);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	EXPECT_TRUE(plan.needs_manual_review.empty());
	for (int frame = 0; frame < 10; ++frame) {
		auto const *part = fixture.Part(plan, frame);
		ASSERT_NE(nullptr, part);
		std::string const expected = "\\clip(" + std::to_string(200 + 2 * frame) + "," + std::to_string(100 - frame) + "," + std::to_string(500 + 2 * frame) + "," + std::to_string(350 - frame) + ")";
		EXPECT_NE(std::string::npos, part->text.find(expected));
	}
}

TEST(motion_track_geometry_apply, multiline_shear_near_zero_survives_pose_rewriting) {
	for (auto tag : {R"(\fax0.0000000001)", R"(\fay-0.000000001)"}) {
		SCOPED_TRACE(tag);
		Fixture fixture(3);
		fixture.input.model = TrackModel::Translation;
		fixture.line->Text = std::string(R"({\an7\pos(300,200))") + tag + R"(}a\Nb)";
		for (int f = 0; f < 3; ++f)
			fixture.Matrix(f, {1, 0, 2.0 * f, 0, 1, 0, 0, 0, 1});
		for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
			fixture.input.options.mode = mode;
			auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
			fixture.ExpectFrames(plan, 0.05);
		}
	}
}

TEST(motion_track_geometry_apply, multiline_bounds_reject_changed_shear_on_either_axis) {
	BaseBounds bounds;
	bounds.multiline_text = true;
	EffectiveAssState source;
	source.text_style.wrap_style = 2;
	for (auto axis : {&EvaluatedTransformState::shear_x, &EvaluatedTransformState::shear_y}) {
		auto candidate = source;
		candidate.transform.*axis = 1e-9;
		EXPECT_EQ(AssBoundsError::None, CheckAssPoseBounds(bounds, source, candidate));
		candidate.transform.*axis = 2e-9;
		EXPECT_EQ(AssBoundsError::InvalidInput, CheckAssPoseBounds(bounds, source, candidate));
	}
}

TEST(motion_track_geometry_apply, measures_stable_text_once_and_rechecks_wrap_after_zoom) {
	for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
		Fixture fixture(10);
		fixture.line->Text = R"({\an7\pos(300,200)}slide)";
		fixture.input.options.mode = mode;
		static int measurements;
		measurements = 0;
		fixture.input.text_extents = [](AssStyle *, std::string const& text, double& width, double& height,
										double& descent, double& leading) {
			++measurements;
			EXPECT_EQ("slide", text);
			width = 120;
			height = 40;
			descent = leading = 0;
			return true;
		};
		for (int f = 0; f < 10; ++f)
			fixture.Matrix(f, {1 + 0.01 * f, 0, 0, 0, 1, 0, 0, 0, 1});
		auto plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
		ASSERT_TRUE(plan.has_mutations()) << plan.message;
		EXPECT_EQ(1, measurements);
		auto const outlines = ProjectPlan(fixture.file, plan, fixture.input);
		ASSERT_EQ(10u, outlines.size());
		EXPECT_EQ(1, measurements);
		for (int f = 0; f < 10; ++f) {
			EXPECT_EQ(f, outlines[f].frame);
			EXPECT_NEAR(120 * (1 + 0.01 * f), outlines[f].quad[1].x - outlines[f].quad[0].x, 0.075);
		}
		// The source fits in 125 script pixels, but later zoomed frames wrap.
		fixture.line->Margin[0] = 900;
		fixture.line->Margin[1] = 895;
		measurements = 0;
		plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
		EXPECT_FALSE(plan.has_mutations());
		EXPECT_EQ(DescribeAssBoundsError(AssBoundsError::UnsupportedAutomaticWrap), plan.message);
		EXPECT_EQ(1, measurements);
	}
}

TEST(motion_track_geometry_apply, compact_prefers_motion_alone_when_the_whole_span_fits) {
	Fixture fixture(5);
	auto& input = fixture.input;
	input.options.mode = ApplyMode::Compact;
	input.options.compact_epsilon = 0.5;
	input.origin_center_x = 300;
	input.origin_center_y = 200;
	for (int i = 0; i < 5; ++i)
		fixture.Matrix(i, {1 + 0.0008 * i, 0, 2.0 * i, 0, 1, 0, 0, 0, 1});
	auto const motion = BuildApplyPlan(fixture.file, {fixture.line}, input);
	fixture.ExpectFrames(motion, input.options.compact_epsilon);
	ASSERT_EQ(1u, motion.event_count);
	auto const& text = motion.lines.front().parts.front().text;
	EXPECT_NE(std::string::npos, text.find(R"(\move()"));
	EXPECT_EQ(std::string::npos, text.find(R"(\t()"));

	// The same endpoints also admit a translation here, but the interior
	// needs the changing scale to stay within the pixel budget.
	fixture.Matrix(2, {1.005, 0, 4, 0, 1, 0, 0, 0, 1});
	auto const scaled = BuildApplyPlan(fixture.file, {fixture.line}, input);
	fixture.ExpectFrames(scaled, input.options.compact_epsilon);
	ASSERT_EQ(1u, scaled.event_count);
	EXPECT_NE(std::string::npos, scaled.lines.front().parts.front().text.find(R"(\fscx)"));
}

TEST(motion_track_geometry_apply, compact_rechecks_simpler_motion_on_the_vsfilter_position_grid) {
	Fixture fixture(5);
	auto& input = fixture.input;
	input.options.mode = ApplyMode::Compact;
	input.options.compact_epsilon = 0.5;
	input.origin_center_x = 300;
	input.origin_center_y = 200;
	for (int i = 0; i < 5; ++i)
		fixture.Matrix(i, {1 + 0.0009 * i, 0, 2.025 * i, 0, 1, 0, 0, 0, 1});
	// Motion alone misses the last right edge by 0.432 px. VSFilter also
	// truncates 308.1 to 308, taking the combined error beyond 0.5 px.
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	fixture.ExpectFrames(plan, input.options.compact_epsilon);
	ASSERT_EQ(1u, plan.event_count);
	EXPECT_NE(std::string::npos, plan.lines.front().parts.front().text.find(R"(\fscx)"));
}

TEST(motion_track_geometry_apply, compact_linear_nonuniform_affine_scale_fits_one_event) {
	Fixture fixture(20);
	fixture.input.options.mode = ApplyMode::Compact;
	for (int frame = 0; frame < 20; ++frame)
		fixture.Matrix(frame, {1 + 0.01 * frame, 0, 0, 0, 1 + 0.005 * frame, 0, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, fixture.input.options.compact_epsilon);
	// Scaling around (320,240) moves the top left by -0.2 on each axis
	// per frame. A single move cannot reproduce that on the VSFilter grid.
	EXPECT_GT(plan.event_count, 1U);
	fixture.line->Text = R"({\an7\pos(320,240)\p1}m 0 0 l 120 0 120 40 0 40)";
	auto const anchored = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(anchored, fixture.input.options.compact_epsilon);
	ASSERT_EQ(1U, anchored.event_count) << anchored.message;
	auto const *part = fixture.Part(anchored, 10);
	ASSERT_NE(nullptr, part);
	EXPECT_NE(std::string::npos, part->text.find("\\t("));
}

class motion_track_vfr_ramp : public testing::TestWithParam<bool> {};

TEST_P(motion_track_vfr_ramp, compact_uses_one_power_curve_despite_rounded_intermediate_poses) {
	Fixture fixture(41);
	auto& input = fixture.input;
	std::vector<int> times;
	for (int i = 0; i <= 40; ++i) {
		times.push_back((i * 40) + ((i % 3) * 2));
	}
	input.timecodes = agi::vfr::Framerate(times);
	input.options.mode = ApplyMode::Compact;
	input.options.position_decimals = 4;
	fixture.line->End = input.timecodes.TimeAtFrame(40, agi::vfr::END);
	fixture.line->Text = R"({\an7\pos(320,240)\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int i = 0; i <= 40; ++i) {
		double const u = static_cast<double>(times[i]) / times.back();
		double const zoom = GetParam() ? 1 + (0.2 * u * u) : 1;
		double const shear = GetParam() ? 0 : 0.3 * u * u;
		fixture.Matrix(i, {zoom, shear, 0, 0, 1, 0, 0, 0, 1});
	}
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	fixture.ExpectFrames(plan, input.options.compact_epsilon);
	ASSERT_TRUE(plan.can_publish()) << plan.publication_error;
	ASSERT_EQ(1U, plan.event_count);
	auto const& text = plan.lines.front().parts.front().text;
	auto const transform = text.find(R"(\t()");
	ASSERT_NE(std::string::npos, transform);
	EXPECT_EQ(transform, text.rfind(R"(\t()")) << text;
}

INSTANTIATE_TEST_SUITE_P(channel, motion_track_vfr_ramp, testing::Bool());

class motion_track_zoom : public testing::TestWithParam<bool> {};

TEST_P(motion_track_zoom, compact_keeps_accelerated_and_reversing_zoom_in_one_moving_event) {
	bool const reverse = GetParam();
	Fixture fixture(21);
	auto& input = fixture.input;
	input.options.mode = ApplyMode::Compact;
	input.options.position_decimals = 4;
	fixture.line->End = input.timecodes.TimeAtFrame(20, agi::vfr::END);
	fixture.line->Text = R"({\an7\pos(320,240)\p1}m 0 0 l 120 0 120 40 0 40)";
	for (int i = 0; i <= 20; ++i) {
		double const t = reverse ? std::min(i, 20 - i) / 10.0 : i / 20.0;
		fixture.Matrix(i, {1 + (0.2 * t * t), 0, static_cast<double>(i), 0, 1, 0, 0, 0, 1});
	}
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	fixture.ExpectFrames(plan, input.options.compact_epsilon);
	ASSERT_TRUE(plan.can_publish()) << plan.publication_error;
	ASSERT_EQ(1U, plan.event_count) << reverse;
	auto const& text = plan.lines.front().parts.front().text;
	EXPECT_NE(std::string::npos, text.find(R"(\move()"));
	EXPECT_EQ(reverse, text.find(R"(\t()") != text.rfind(R"(\t()"));
}

INSTANTIATE_TEST_SUITE_P(direction, motion_track_zoom, testing::Bool());

TEST(motion_track_geometry_apply, compact_nonlinear_projective_motion_respects_every_frame_error_budget) {
	Fixture fixture(20);
	fixture.input.model = TrackModel::Homography;
	fixture.input.options.mode = ApplyMode::Compact;
	fixture.input.options.compact_epsilon = 0.05;
	for (int frame = 0; frame < 20; ++frame) {
		double const wave = std::sin(frame * 0.4);
		fixture.Matrix(frame, {1 + 0.1 * wave, 0.03 * wave, 3 * wave,
							   0.01 * wave, 1 - 0.07 * wave, -2 * wave, 0.0008 * wave, -0.0004 * wave, 1});
	}
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, fixture.input.options.compact_epsilon);
	EXPECT_GT(plan.event_count, 1u);
	EXPECT_LE(plan.event_count, 20u);
}

TEST(motion_track_geometry_apply, similarity_stabilizes_shape_layout_and_attached_clip) {
	for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
		Fixture fixture(10);
		auto& input = fixture.input;
		input.model = TrackModel::Similarity;
		input.options.mode = mode;
		input.options.stabilization.enable = true;
		input.layouts[0].matrix[0] = 1.25;
		input.options.scale_border = mode == ApplyMode::Exact;
		fixture.line->Text = R"({\an7\pos(300,200)\bord10\clip(200,100,400,300)\p1}m 0 0 l 120 0 120 40 0 40)";
		for (int f = 0; f < 10; ++f) {
			double const jitter = f == 0 ? 0 : (f % 2 ? 0.002 : -0.002);
			fixture.Matrix(f, {1 + jitter, -jitter, 0, jitter, 1 + jitter, 0, 0, 0, 1});
		}
		auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
		ASSERT_TRUE(plan.has_mutations()) << plan.message;
		EXPECT_EQ(1u, plan.event_count);
		auto const projected = ProjectPlan(fixture.file, plan, input);
		ASSERT_EQ(10u, projected.size());
		for (auto const& outline : projected) {
			EXPECT_NEAR(375, outline.quad[0].x, 0.05);
			EXPECT_NEAR(200, outline.quad[0].y, 0.05);
			EXPECT_NEAR(525, outline.quad[1].x, 0.05);
		}
		for (auto const& part : plan.lines.front().parts) {
			if (!part.covered) {
				EXPECT_EQ(fixture.line->Text.get(), part.text);
				continue;
			}
			EXPECT_NE(std::string::npos, part.text.find(R"(\clip(250,100,500,300))")) << part.text;
			if (input.options.scale_border)
				EXPECT_NE(std::string::npos, part.text.find(R"(\bord10.00)")) << part.text;
		}
	}
}

TEST(motion_track_geometry_apply, vsfilter_seed_truncates_move_endpoints_before_interpolation) {
	Fixture fixture;
	fixture.input.seed_time_ms = 500;
	fixture.input.options.position_decimals = 4;
	fixture.line->Text = R"({\an7\move(100.1,100,200.2,100,0,1000)\p1}m 0 0 l 120 0 120 40 0 40)";
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	// VSFilter's midpoint is 150.0. Freezing libass's 150.15 gives 150.125.
	if (!plan.can_publish()) {
		EXPECT_NE(std::string::npos, plan.publication_error.find("VSFilter"));
		return;
	}
	fixture.ExpectSeedPosition(plan, 150.0);
}

TEST(motion_track_geometry_apply, vsfilter_seed_preserves_authored_precision_before_truncation) {
	Fixture fixture;
	fixture.input.seed_time_ms = 500;
	fixture.input.options.position_decimals = 4;
	fixture.line->Text = R"({\an7\pos(100.1249999,100)\p1}m 0 0 l 120 0 120 40 0 40)";
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	ASSERT_TRUE(plan.can_publish()) << plan.message << plan.publication_error;
	fixture.ExpectSeedPosition(plan, 100.0);
}

TEST(motion_track_geometry_apply, exact_checks_outline_after_vsfilter_position_truncation) {
	using namespace aegisub::ass;
	Fixture fixture(1);
	auto& input = fixture.input;
	input.origin_center_x = 300;
	input.origin_center_y = 200;
	input.options.position_decimals = 4;
	fixture.file.SetScriptInfo("PlayResX", "1920");
	fixture.file.SetScriptInfo("PlayResY", "1080");
	fixture.line->Text = R"({\an7\bord40\pos(300,200)\p1}m 0 0 l 120 0 120 40 0 40)";
	fixture.Matrix(0, {1, 0, 0, 0, 0.99917, 0.027, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	auto const *part = fixture.Part(plan, 0);
	ASSERT_NE(nullptr, part) << plan.message;
	AssDialogue event(*fixture.line);
	event.Text = part->text;
	auto snapshot = InspectEvent(fixture.file, event, ParseDialogueText(part->text), Target::VSFilter);
	snapshot.context.project_position = true;
	snapshot.context.storage_width = input.storage_width;
	snapshot.context.storage_height = input.storage_height;
	auto const pose = ReadLanguageTransform(snapshot, 0);
	ASSERT_TRUE(pose);
	ForwardInput forward;
	forward.play_resolution = {.width = 1920, .height = 1080};
	forward.bounds.kind = BoundsKind::Drawing;
	forward.bounds.rectangle = {.left = 0, .top = 0, .right = 120, .bottom = 40};
	auto const projected = ForwardQuad(forward, *pose);
	ASSERT_TRUE(projected);
	// With no scale tag the base rectangle fits, but its top border misses by 0.0602 px.
	auto const top = projected.transform.Map({.x = 0, .y = -40});
	ASSERT_TRUE(top);
	EXPECT_NEAR(200.027 - (40 * 0.99917), top->y, 0.05) << part->text;
}

TEST(motion_track_geometry_apply, similarity_quantization_accounts_for_scaled_effects) {
	for (bool border : {true, false}) {
		auto const tag = border ? R"(\bord10)" : R"(\xshad10)";
		SCOPED_TRACE(tag);
		Fixture fixture(2);
		auto& input = fixture.input;
		input.model = TrackModel::Similarity;
		input.origin_center_x = 300;
		input.origin_center_y = 200;
		input.options.scale_border = input.options.scale_shadow = true;
		fixture.line->Text = std::string(R"({\an7\pos(300,200)\org(300,200))") + tag + R"(\p1}m 0 0 l 120 0 120 40 0 40)";
		double const angle = 0.002 * std::acos(-1.0) / 180;
		double const a = 10 * std::cos(angle), b = 10 * std::sin(angle);
		fixture.Matrix(0, {1, 0, 0, 0, 1, 0, 0, 0, 1});
		fixture.Matrix(1, {a, -b, 0, b, a, 0, 0, 0, 1});
		auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
		fixture.ExpectFrames(plan, 0.05);
		auto const *part = fixture.Part(plan, 1);
		ASSERT_NE(nullptr, part);
		AssDialogue emitted(*fixture.line);
		emitted.Start = static_cast<int>(agi::Time(part->start_ms));
		emitted.End = static_cast<int>(agi::Time(part->end_ms));
		emitted.Text = part->text;
		auto const actual = fixture.Render(emitted, input.timecodes.TimeAtFrame(1));
		ASSERT_TRUE(actual);
		// Sample the outer corner of the scaled effect, beyond the glyph rectangle.
		EXPECT_NE(std::string::npos, part->text.find(border ? R"(\bord100.00)" : R"(\xshad100.00)"));
		Vec2 const corner{.x = 220, .y = border ? 140.0 : 40.0};
		auto const mapped = actual.transform.Map(corner);
		ASSERT_TRUE(mapped);
		EXPECT_LE(std::hypot(mapped->x - (300 + a * corner.x - b * corner.y),
			mapped->y - (200 + b * corner.x + a * corner.y)), 0.05);
	}
}

TEST(motion_track_geometry_apply, similarity_reports_out_of_range_scaled_effects) {
	for (auto tag : {R"(\bord6000000)", R"(\xshad-6000000)"}) {
		SCOPED_TRACE(tag);
		Fixture fixture(2);
		auto& input = fixture.input;
		input.model = TrackModel::Similarity;
		input.options.scale_border = input.options.scale_shadow = true;
		fixture.line->Text = std::string(R"({\an7\pos(300,200)\org(300,200))") + tag + R"(\p1}m 0 0 l 120 0 120 40 0 40)";
		fixture.Matrix(1, {2, 0, 0, 0, 2, 0, 0, 0, 1});
		auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
		EXPECT_FALSE(plan.has_mutations());
		EXPECT_TRUE(plan.lines.empty());
		EXPECT_NE(std::string::npos, plan.message.find(DescribeForwardError(ForwardError::TransformParameterOutOfRange))) << plan.message;
	}
}

TEST(motion_track_geometry_apply, similarity_scales_effects_with_a_corner_repair) {
	Fixture fixture(5);
	auto& input = fixture.input;
	input.model = TrackModel::Similarity;
	input.options.scale_border = input.options.scale_shadow = input.options.scale_blur = true;
	fixture.line->Text = R"({\an7\pos(300,200)\bord3\xshad-2\yshad1\blur2\p1}m 0 0 l 120 0 120 40 0 40)";
	auto& keys = input.repairs[0];
	keys[0] = {};
	keys[2][0].x = 1;
	keys[4] = {};
	for (int f = 0; f < 5; ++f)
		fixture.Matrix(f, {2, 0, 0, 0, 2, 0, 0, 0, 1});
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	for (auto const& part : plan.lines.front().parts) {
		if (!part.covered) {
			EXPECT_EQ(fixture.line->Text.get(), part.text);
			continue;
		}
		for (auto tag : {R"(\bord6.00)", R"(\xshad-4.00)", R"(\yshad2.00)", R"(\blur4.00)"})
			EXPECT_NE(std::string::npos, part.text.find(tag)) << part.text;
	}
	auto const projected = ProjectPlan(fixture.file, plan, input);
	ASSERT_EQ(5u, projected.size());
	EXPECT_NEAR(282, projected[2].quad[0].x, 0.05);
	EXPECT_NEAR(280, projected[0].quad[0].x, 0.05);
}

TEST(motion_track_geometry_apply, translation_filters_motion_before_applying_corner_repairs) {
	Fixture fixture;
	auto& input = fixture.input;
	input.model = TrackModel::Translation;
	input.options.smooth_frames = 1;
	for (auto& sample : input.samples) sample.model = input.model;
	input.samples[5].center_x += 6;
	auto& keys = input.repairs[0];
	keys[2] = {};
	keys[5][0].y = -3;
	keys[8] = {};
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	auto const projected = ProjectPlan(fixture.file, plan, input);
	ASSERT_EQ(10u, projected.size());
	for (int f = 0; f < 10; ++f) {
		double const shift = f >= 4 && f <= 6 ? 2 : 0;
		EXPECT_NEAR(300 + shift, projected[f].quad[0].x, 0.05) << f;
		EXPECT_NEAR(200 - std::max(0, 3 - std::abs(f - 5)), projected[f].quad[0].y, 0.05) << f;
		EXPECT_NEAR(200, projected[f].quad[1].y, 0.05) << f;
	}
}

TEST(motion_track_geometry_apply, held_projective_frames_keep_the_last_written_pose) {
	for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
		Fixture fixture(6);
		auto& input = fixture.input;
		input.model = TrackModel::Homography;
		input.options.mode = mode;
		input.options.position_decimals = 4;
		input.origin_center_x = 300;
		input.origin_center_y = 200;
		for (int i = 0; i < 6; ++i) {
			double const wave = std::sin((i + 2) * 0.04);
			double const dx = (i + 2) * 0.5, dy = (i + 2) * 0.125;
			double const p = 0.00035 * wave, q = -0.00015 * wave;
			fixture.Matrix(i, {1 + 0.08 * wave + dx * p, 0.03 * wave + dx * q, dx,
				0.01 * wave + dy * p, 1 - 0.06 * wave + dy * q, dy, p, q, 1});
			if (i >= 2 && i <= 4) input.samples[i].status = TrackStatus::Failed;
		}
		auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, input);
		fixture.ExpectFrames(plan, mode == ApplyMode::Exact ? 0.05 : input.options.compact_epsilon);
		auto const* held = fixture.Part(plan, 2);
		ASSERT_NE(nullptr, held);
		EXPECT_EQ(std::string::npos, held->text.find("\\t("));
		EXPECT_EQ(std::string::npos, held->text.find("\\move("));
		for (int i = mode == ApplyMode::Exact ? 1 : 2; i <= 4; ++i) {
			auto const* part = fixture.Part(plan, i);
			ASSERT_NE(nullptr, part);
			EXPECT_EQ(held->text, part->text);
		}
	}
}

TEST(motion_track_geometry_apply, failed_gap_holds_full_affine_pose_and_resumes_at_next_good_frame) {
	Fixture fixture;
	fixture.input.options.mode = ApplyMode::Compact;
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1 + 0.025 * frame, 0.02 * frame, 2.0 * frame,
							   0, 1 - 0.01 * frame, 0, 0, 0, 1});
	for (int frame = 3; frame <= 5; ++frame) {
		fixture.input.samples[frame].status = TrackStatus::Failed;
		fixture.input.samples[frame].transform.matrix.fill(1000);
	}
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, fixture.input.options.compact_epsilon);
	auto const *first_held = fixture.Part(plan, 3);
	auto const *last_held = fixture.Part(plan, 5);
	ASSERT_NE(nullptr, first_held);
	ASSERT_NE(nullptr, last_held);
	EXPECT_EQ(first_held->text, last_held->text);
	EXPECT_EQ(std::string::npos, first_held->text.find("\\t("));
	EXPECT_EQ(std::string::npos, first_held->text.find("\\move("));
}

TEST(motion_track_geometry_apply, invalid_projective_frame_rejects_the_whole_plan_without_mutation) {
	Fixture fixture;
	fixture.input.model = TrackModel::Homography;
	fixture.Matrix(9, {1, 0, 0, 0, 1, 0, 0, 0, 0});
	fixture.input.samples[9].center_x = fixture.input.origin_center_x;
	fixture.input.samples[9].center_y = fixture.input.origin_center_y;
	auto const original = fixture.line->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, plan.status);
	EXPECT_FALSE(plan.has_mutations());
	EXPECT_TRUE(plan.lines.empty());
	EXPECT_EQ(0u, plan.event_count);
	EXPECT_FALSE(plan.message.empty());
	EXPECT_EQ(original, fixture.line->Text.get());
	EXPECT_EQ(0, fixture.line->Start);
	EXPECT_EQ(1000, fixture.line->End);
}

TEST(motion_track_geometry_apply, animated_clip_rejection_is_atomic_across_selected_lines) {
	Fixture fixture;
	fixture.line->Text = R"({\an7\pos(300,200)\clip(0,0,600,400)\t(0,800,\clip(20,10,500,300))\p1}m 0 0 l 120 0 120 40 0 40)";
	auto *other = new AssDialogue(*fixture.line);
	other->Text = R"({\an7\pos(100,100)\p1}m 0 0 l 30 0 30 20 0 20)";
	fixture.file.Events.push_back(*other);
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1, 0.02 * frame, 1.0 * frame, 0, 1, 0, 0, 0, 1});
	auto const original = fixture.line->Text.get(), other_original = other->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {other, fixture.line}, fixture.input);
	EXPECT_EQ(ApplyPlanStatus::InvalidInput, plan.status);
	EXPECT_FALSE(plan.has_mutations());
	EXPECT_TRUE(plan.lines.empty());
	EXPECT_EQ(0u, plan.event_count);
	EXPECT_FALSE(plan.message.empty());
	EXPECT_EQ(original, fixture.line->Text.get());
	EXPECT_EQ(other_original, other->Text.get());
}

TEST(motion_track_geometry_apply, selected_lines_outside_seed_time_retain_independent_geometry) {
	Fixture fixture;
	auto *later = new AssDialogue(*fixture.line);
	later->Start = 403;
	later->Text = R"({\an7\pos(100,120)\org(90,110)\frz15\p1}m 0 0 l 40 0 40 20 0 20)";
	fixture.file.Events.push_back(*later);
	for (int frame = 0; frame < 10; ++frame)
		fixture.Matrix(frame, {1 + 0.02 * frame, 0.01 * frame, 2.0 * frame,
							   0, 1 - 0.01 * frame, 0, 0, 0, 1});
	auto const original = fixture.line->Text.get();
	auto const later_original = later->Text.get();
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line, later}, fixture.input);
	ASSERT_EQ(ApplyPlanStatus::Ok, plan.status) << plan.message;
	ASSERT_EQ(2u, plan.lines.size());
	fixture.ExpectFrames(plan, 0.05);
	EXPECT_EQ(original, fixture.line->Text.get());
	fixture.line = later;
	fixture.ExpectFrames(plan, 0.05);
	EXPECT_EQ(later_original, later->Text.get());
	EXPECT_EQ(400, later->Start);
	EXPECT_EQ(403, later->Start.GetMillisecond());
	EXPECT_EQ(1000, later->End);
}

TEST(motion_track_geometry_apply, vfr_compact_uses_serialized_event_start_after_held_gap) {
	Fixture fixture(20);
	std::vector<int> const times{0, 41, 88, 127, 173, 217, 263, 310, 349, 394,
								 441, 489, 535, 578, 619, 667, 712, 759, 805, 853};
	fixture.input.timecodes = agi::vfr::Framerate(times);
	fixture.line->End = 900;
	fixture.input.options.mode = ApplyMode::Compact;
	fixture.input.options.compact_epsilon = 0.025;
	for (int frame = 0; frame < 20; ++frame) {
		double const time = times[frame];
		fixture.Matrix(frame, {1 + 0.0008 * time, 0, 0.1 * time,
							   0, 1 + 0.0004 * time, -0.05 * time, 0, 0, 1});
	}
	fixture.input.samples[4].status = TrackStatus::Failed;
	auto const plan = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(plan, fixture.input.options.compact_epsilon);
	EXPECT_GT(plan.event_count, 3U);
	// Keep the same VFR scale changes and held gap with a fixed, grid-aligned
	// anchor to isolate rounding of the resumed transform's time window.
	fixture.input.origin_center_x = 300;
	fixture.input.origin_center_y = 200;
	for (int frame = 0; frame < 20; ++frame) {
		double const time = times[frame];
		fixture.Matrix(frame, {1 + (0.0008 * time), 0, 0, 0, 1 + (0.0004 * time), 0, 0, 0, 1});
	}
	auto const anchored = BuildApplyPlan(fixture.file, {fixture.line}, fixture.input);
	fixture.ExpectFrames(anchored, fixture.input.options.compact_epsilon);
	ASSERT_EQ(3U, anchored.event_count) << anchored.message;
	auto const *resumed = fixture.Part(anchored, 5);
	ASSERT_NE(nullptr, resumed);
	EXPECT_EQ(195, resumed->start_ms);
	EXPECT_EQ(200, static_cast<int>(agi::Time(resumed->start_ms)));
	EXPECT_NE(std::string::npos, resumed->text.find("\\t("));
}
