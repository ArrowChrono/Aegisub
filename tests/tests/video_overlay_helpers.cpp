#include <main.h>

#include "../../src/video_overlay_helpers.h"
#include "../../src/visual_tool_motion_track_shared.h"

#include <utility>
#include <vector>

namespace {
class CaptureOverlayContext final : public VideoOverlayDrawContext {
public:
	std::vector<std::pair<Vector2D, Vector2D>> lines;
	size_t draw_line_calls = 0;
	size_t draw_lines_calls = 0;

	void SetLineColour(agi::Color const&, float = 1.0f, int = 1) override {}
	void SetFillColour(agi::Color const&, float = 1.0f) override {}
	void SetInvert() override { }
	void ClearInvert() override { }

	void DrawLine(Vector2D p1, Vector2D p2) override {
		++draw_line_calls;
		lines.emplace_back(p1, p2);
	}

	void DrawLines(size_t dim, float const *points, size_t n) override {
		++draw_lines_calls;
		if (dim != 2 || !points)
			return;
		for (size_t i = 0; i + 1 < n; i += 2) {
			size_t const offset = i * dim;
			lines.emplace_back(
				Vector2D(points[offset], points[offset + 1]),
				Vector2D(points[offset + 2], points[offset + 3]));
		}
	}
	void DrawLineStrip(Vector2D const *points, size_t count) override {
		for (size_t i = 1; i < count; ++i) lines.emplace_back(points[i - 1], points[i]);
	}
	void DrawRectangle(Vector2D, Vector2D) override { }
	void DrawPolygon(Vector2D const *, size_t) override { }
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override { }
	void DrawCircle(Vector2D, float) override { }
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override { }

	VideoOverlayTextExtent MeasureText(std::string const&, VideoOverlayTextStyle const&) override {
		return VideoOverlayTextExtent();
	}

	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override { }
};

void ExpectVectorNear(Vector2D actual, Vector2D expected) {
	EXPECT_NEAR(expected.X(), actual.X(), 1e-4f);
	EXPECT_NEAR(expected.Y(), actual.Y(), 1e-4f);
}
}

TEST(video_overlay_helpers, layout_res_adjusted_z_scale_matches_libass_y_ratio) {
	EXPECT_FLOAT_EQ(
		4.0f,
		video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
			Vector2D(1920, 1080),
			Vector2D(1920, 540)));
	EXPECT_FLOAT_EQ(
		12.0f,
		video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
			Vector2D(1920, 720),
			Vector2D(1920, 1080)));
}

TEST(video_overlay_helpers, layout_res_adjusted_z_scale_falls_back_for_invalid_resolutions) {
	EXPECT_FLOAT_EQ(
		video_overlay_helpers::kPerspectiveZScale,
		video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
			Vector2D(1920, 0),
			Vector2D(1920, 540)));
	EXPECT_FLOAT_EQ(
		video_overlay_helpers::kPerspectiveZScale,
		video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
			Vector2D(1920, 1080),
			Vector2D(1920, 0)));
}

TEST(video_overlay_helpers, scaled_projection_uses_layout_res_adjusted_z_scale) {
	Vector2D const origin(10.0f, 20.0f);
	Vector2D const scale(100.0f, 100.0f);
	Vector2D const point(100.0f, 0.0f);
	float const adjusted_z_scale = video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
		Vector2D(1920, 1080),
		Vector2D(1920, 540));

	auto const default_projected = video_overlay_helpers::ProjectScaledRotatedPoint(
		point, origin, scale, 0.0f, 45.0f, 0.0f);
	auto const adjusted_projected = video_overlay_helpers::ProjectScaledRotatedPoint(
		point, origin, scale, 0.0f, 45.0f, 0.0f, adjusted_z_scale);

	EXPECT_GT(adjusted_projected.X(), default_projected.X());
	EXPECT_FLOAT_EQ(origin.Y(), adjusted_projected.Y());
}

TEST(video_overlay_helpers, projected_scaled_line_passes_adjusted_z_scale_to_overlay_context) {
	CaptureOverlayContext context;
	Vector2D const origin(10.0f, 20.0f);
	Vector2D const scale(100.0f, 100.0f);
	Vector2D const end(100.0f, 0.0f);
	float const adjusted_z_scale = video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
		Vector2D(1920, 1080),
		Vector2D(1920, 540));

	video_overlay_helpers::DrawProjectedLine(
		context,
		Vector2D(0.0f, 0.0f),
		end,
		origin,
		scale,
		0.0f,
		45.0f,
		0.0f,
		adjusted_z_scale);

	ASSERT_EQ(1u, context.lines.size());
	ExpectVectorNear(context.lines[0].first, origin);
	ExpectVectorNear(
		context.lines[0].second,
		video_overlay_helpers::ProjectScaledRotatedPoint(
			end, origin, scale, 0.0f, 45.0f, 0.0f, adjusted_z_scale));
}

TEST(video_overlay_helpers, projected_sheared_line_passes_adjusted_z_scale_to_overlay_context) {
	CaptureOverlayContext context;
	Vector2D const origin(10.0f, 20.0f);
	video_overlay_helpers::Vec3 const end { 100.0f, 0.0f, 0.0f };
	float const adjusted_z_scale = video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(
		Vector2D(1920, 1080),
		Vector2D(1920, 540));

	video_overlay_helpers::DrawProjectedLine(
		context,
		{ 0.0f, 0.0f, 0.0f },
		end,
		origin,
		0.0f,
		45.0f,
		0.0f,
		0.0f,
		0.0f,
		adjusted_z_scale);

	ASSERT_EQ(1u, context.lines.size());
	ExpectVectorNear(context.lines[0].first, origin);
	ExpectVectorNear(
		context.lines[0].second,
		video_overlay_helpers::ProjectRotatedShearedPoint(
			end, origin, 0.0f, 45.0f, 0.0f, 0.0f, 0.0f, adjusted_z_scale));
}

TEST(video_overlay_helpers, dashed_line_batches_exact_segments_into_one_draw_lines_call) {
	CaptureOverlayContext context;

	video_overlay_helpers::DrawDashedLine(
		context,
		Vector2D(0.0f, 3.0f),
		Vector2D(13.0f, 3.0f),
		3.0f);

	EXPECT_EQ(0u, context.draw_line_calls);
	EXPECT_EQ(1u, context.draw_lines_calls);
	ASSERT_EQ(3u, context.lines.size());
	ExpectVectorNear(context.lines[0].first, Vector2D(0.0f, 3.0f));
	ExpectVectorNear(context.lines[0].second, Vector2D(3.0f, 3.0f));
	ExpectVectorNear(context.lines[1].first, Vector2D(6.0f, 3.0f));
	ExpectVectorNear(context.lines[1].second, Vector2D(9.0f, 3.0f));
	ExpectVectorNear(context.lines[2].first, Vector2D(12.0f, 3.0f));
	ExpectVectorNear(context.lines[2].second, Vector2D(13.0f, 3.0f));
}

TEST(video_overlay_helpers, dashed_line_preserves_diagonal_segment_endpoints) {
	CaptureOverlayContext context;

	video_overlay_helpers::DrawDashedLine(
		context,
		Vector2D(0.0f, 0.0f),
		Vector2D(6.0f, 8.0f),
		2.0f);

	ASSERT_EQ(3u, context.lines.size());
	ExpectVectorNear(context.lines[0].first, Vector2D(0.0f, 0.0f));
	ExpectVectorNear(context.lines[0].second, Vector2D(1.2f, 1.6f));
	ExpectVectorNear(context.lines[1].first, Vector2D(2.4f, 3.2f));
	ExpectVectorNear(context.lines[1].second, Vector2D(3.6f, 4.8f));
	ExpectVectorNear(context.lines[2].first, Vector2D(4.8f, 6.4f));
	ExpectVectorNear(context.lines[2].second, Vector2D(6.0f, 8.0f));
}

TEST(video_overlay_helpers, dashed_line_skips_empty_or_invalid_ranges) {
	CaptureOverlayContext context;

	video_overlay_helpers::DrawDashedLine(
		context,
		Vector2D(4.0f, 5.0f),
		Vector2D(4.0f, 5.0f),
		2.0f);
	video_overlay_helpers::DrawDashedLine(
		context,
		Vector2D(0.0f, 0.0f),
		Vector2D(10.0f, 0.0f),
		0.0f);

	EXPECT_EQ(0u, context.draw_line_calls);
	EXPECT_EQ(0u, context.draw_lines_calls);
	EXPECT_TRUE(context.lines.empty());
}

TEST(video_overlay_helpers, text_layout_draws_both_sides_of_the_tracking_path_in_locked_view) {
	using namespace aegisub::visual_motion_track;
	using namespace aegisub::motion_track;
	auto track = std::make_shared<MotionTrackSnapshot>();
	for (int frame = 0; frame < 3; ++frame)
		track->samples.push_back({.frame = frame, .status = TrackStatus::Ok, .center_x = 100.0 + frame * 10, .center_y = 80});
	OverlaySnapshot overlay;
	overlay.viewport = {.origin = {10, 20}, .extent = {640, 480}, .storage_width = 640, .storage_height = 480};
	overlay.identity.frame = 1;
	overlay.track = track;
	overlay.editing_text = true;
	overlay.view.identity = false;
	overlay.view.inverse.matrix = {1, 0, -10, 0, 1, 0, 0, 0, 1};
	CaptureOverlayContext draw;
	DrawOverlay(draw, overlay, {});
	ASSERT_EQ(2u, draw.lines.size());
	ExpectVectorNear(draw.lines[0].first, {100, 100});
	ExpectVectorNear(draw.lines[0].second, {106, 100});
	ExpectVectorNear(draw.lines[1].first, {110, 100});
	ExpectVectorNear(draw.lines[1].second, {116, 100});
}

TEST(video_overlay_helpers, measured_text_shows_its_own_motion_below_the_box_without_bridging_gaps) {
	using namespace aegisub::visual_motion_track;
	using namespace aegisub::motion_track;
	auto track = std::make_shared<MotionTrackSnapshot>();
	auto plan = std::make_shared<PlanPreviewData>();
	for (int frame = 0; frame < 5; ++frame) {
		track->samples.push_back({.frame = frame, .status = TrackStatus::Ok, .center_x = 80, .center_y = 40});
		if (frame == 3) continue;
		double const x = 200 + frame * 10;
		plan->outlines[frame][1] = perspective::MakeQuad({.left = x, .top = 200, .right = x + 100, .bottom = 220});
	}
	OverlaySnapshot overlay;
	overlay.viewport = {.origin = {0, 0}, .extent = {640, 480}, .storage_width = 640, .storage_height = 480};
	overlay.identity.frame = 1;
	overlay.track = track;
	overlay.plan = plan;
	overlay.active_line = 1;
	overlay.editing_text = true;
	overlay.draft = plan->outlines.at(1).at(1);
	CaptureOverlayContext draw;
	DrawOverlay(draw, overlay, {});
	bool past = false, future = false;
	for (auto const& [a, b] : draw.lines) {
		if (a.Y() <= 220) continue;
		past |= a.X() == 250 && b.X() == 256;
		future |= a.X() == 260 && b.X() == 266;
		EXPECT_LE(std::abs(b.X() - a.X()), 6);
	}
	EXPECT_TRUE(past);
	EXPECT_TRUE(future);
}

TEST(video_overlay_helpers, tracking_dashes_keep_phase_across_short_steps_and_restart_after_loss) {
	using namespace aegisub::visual_motion_track;
	using namespace aegisub::motion_track;
	auto track = std::make_shared<MotionTrackSnapshot>();
	for (int frame = 0; frame < 9; ++frame)
		track->samples.push_back({.frame = frame, .status = frame == 6 ? TrackStatus::Failed : TrackStatus::Ok,
			.center_x = 100.0 + frame * 2, .center_y = 80});
	OverlaySnapshot overlay;
	overlay.viewport = {.origin = {0, 0}, .extent = {640, 480}, .storage_width = 640, .storage_height = 480};
	overlay.track = track;
	for (int current : {0, 4, 8}) {
		overlay.identity.frame = current;
		CaptureOverlayContext draw;
		DrawOverlay(draw, overlay, {});
		float ink = 0;
		for (auto const& [a, b] : draw.lines) {
			if (a.Y() != 80 || b.Y() != 80) continue;
			EXPECT_TRUE(b.X() <= 106 || a.X() >= 114);
			ink += b.X() - a.X();
		}
		EXPECT_FLOAT_EQ(8, ink);
	}
}
