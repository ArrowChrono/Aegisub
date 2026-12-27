#pragma once

#include "motion_track/session.h"
#include "vector2d.h"
#include "geometry/perspective_quad_edit_state.h"
#include "perspective_tag_solver.h"
#include <map>

#include <libaegisub/color.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

class VideoOverlayDrawContext;
struct VisualGuideViewport;

namespace aegisub::motion_track {
struct MotionTrackApplyPlan;
}

namespace aegisub::visual_motion_track {

inline constexpr int RoiMinSide = 8;
inline constexpr int RoiMaxSide = 512;

struct EditPose {
	motion_track::TrackTransform forward;
	motion_track::TrackTransform inverse;
	bool identity = true;
	bool valid = true;
};

[[nodiscard]] std::optional<EditPose> LockedView(motion_track::MotionTrackSnapshot const& track, int frame);

[[nodiscard]] std::optional<perspective::Matrix3> CanvasWarp(perspective::Matrix3 const& transform,
	perspective::Matrix3 const& canvas, int width, int height);
[[nodiscard]] std::optional<motion_track::RoiRect> ClampSeedRoi(motion_track::RoiRect roi, int width, int height);

struct Viewport {
	Vector2D origin{0, 0};
	Vector2D extent{0, 0};
	int storage_width = 0;
	int storage_height = 0;
};

struct FrameIdentity {
	std::uint64_t source_id = 0;
	std::uint64_t generation = 0;
	int frame = -1;
};

struct PlanPreviewPoint {
	float x = 0.f;
	float y = 0.f;
};

struct PlanPreviewData {
	std::map<int, std::map<size_t, perspective::Quad>> outlines;
	std::vector<std::vector<PlanPreviewPoint>> paths;
};

[[nodiscard]] std::shared_ptr<PlanPreviewData> BuildPlanPreview(
	motion_track::MotionTrackApplyPlan const& plan, int storage_width, int storage_height,
	int script_width, int script_height);

struct OverlaySnapshot {
	FrameIdentity identity;
	Viewport viewport;
	std::optional<motion_track::RoiRect> roi;
	std::optional<perspective::Quad> region;
	motion_track::RoiRideAnchor anchor;
	std::shared_ptr<const motion_track::MotionTrackSnapshot> track;
	std::shared_ptr<const PlanPreviewData> plan;
	std::optional<EditPose> editing_pose;
	std::optional<size_t> active_line;
	bool editing_text = false;
	float ui_scale = 1.f;
	bool rejected = false;
	std::optional<motion_track::FrameInterval> repair;
	EditPose view;
	std::optional<perspective::Quad> draft;
	bool show_draft = false;
	[[nodiscard]] perspective::Quad const& DisplayedTextBox() const;
};

[[nodiscard]] bool HitTextMarker(OverlaySnapshot const& snapshot, Vector2D point);
[[nodiscard]] perspective::PerspectiveQuadHandle HitTextBox(OverlaySnapshot const& snapshot, Vector2D point);

enum class RoiGrab : std::uint8_t { None,
									Move,
									Band,
									Nw,
									N,
									Ne,
									E,
									Se,
									S,
									Sw,
									W };

struct RoiEdit {
	motion_track::RoiRect roi;
	bool reanchor = true;
	std::optional<perspective::Quad> region;
};

enum class RoiLimit : std::uint8_t { None,
									 TooSmall,
									 TooLarge,
									 OutsideFrame };

struct InteractionResult {
	bool handled = false;
	std::optional<RoiEdit> edit;
	bool cancelled = false;
	perspective::GeometryError geometry_error = perspective::GeometryError::None;
	RoiLimit limit = RoiLimit::None;
};

[[nodiscard]] EditPose PoseFromAnchorRide(motion_track::TrackSample const& ride,
										  motion_track::RoiRideAnchor const& anchor, motion_track::TrackModel model);
[[nodiscard]] std::optional<Vector2D> PoseToStorage(EditPose const& pose, Vector2D point);
[[nodiscard]] std::optional<Vector2D> PoseToAnchor(EditPose const& pose, Vector2D point);
[[nodiscard]] bool PoseSupportsRoi(EditPose const& pose, motion_track::RoiRect roi);
[[nodiscard]] EditPose CurrentPose(OverlaySnapshot const& snapshot);
[[nodiscard]] std::optional<Vector2D> CanvasToStorage(Viewport const& viewport, Vector2D point);
[[nodiscard]] RoiGrab HitTest(Vector2D point, motion_track::RoiRect roi, float tolerance_x, float tolerance_y);

[[nodiscard]] RoiGrab HitRegion(OverlaySnapshot const& snapshot, Vector2D point, bool reshape = false);

class RoiController {
	RoiGrab grab = RoiGrab::None;
	EditPose pose;
	FrameIdentity identity;
	int storage_width = 0;
	int storage_height = 0;
	Vector2D last_point{0, 0};
	Vector2D drag_offset{0, 0};
	std::optional<perspective::Quad> original_quad;
	Vector2D press_point{0, 0};
	Vector2D band_start{0, 0};
	float fixed_left = 0.f, fixed_top = 0.f, fixed_right = 0.f, fixed_bottom = 0.f;

	[[nodiscard]] InteractionResult Normalize(motion_track::RoiRect roi) const;
	[[nodiscard]] InteractionResult MoveQuad(Vector2D point) const;
	[[nodiscard]] bool Matches(OverlaySnapshot const& snapshot) const;

	public:
	[[nodiscard]] InteractionResult Press(OverlaySnapshot const& snapshot, Vector2D point, bool reshape = false);
	[[nodiscard]] InteractionResult Move(OverlaySnapshot const& snapshot, Vector2D point);
	[[nodiscard]] InteractionResult Release(OverlaySnapshot const& snapshot, Vector2D point);
	void CaptureLost();
	[[nodiscard]] bool Active() const { return grab != RoiGrab::None; }
	[[nodiscard]] RoiGrab Grab() const { return grab; }
	[[nodiscard]] std::optional<EditPose> CapturedPose() const {
		return Active() ? std::optional(pose) : std::nullopt;
	}
};

struct OverlayStyle {
	agi::Color primary;
	agi::Color secondary;
};

struct PerspectiveOverlay {
	perspective::PerspectiveQuadEditState const& editor;
	perspective::Quad const *creation;
	std::optional<perspective::Quad> const& reachable;
	bool verified;
	bool active_line;
	bool protected_line = false;
	bool best_fit = false;
	perspective::PerspectiveEdgeAnchor edge_anchor = perspective::PerspectiveEdgeAnchor::None;
};

struct PerspectiveOverlayStyle {
	agi::Color line_primary;
	agi::Color line_secondary;
	agi::Color highlight_primary;
	agi::Color highlight_secondary;
	agi::Color invalid_line;
	agi::Color invalid_handle;
	double ui_scale = 1.0;
};

void DrawOutline(VideoOverlayDrawContext& context,
					 VisualGuideViewport const& viewport, Vector2D canvas_size,
					 PerspectiveOverlay const& overlay, PerspectiveOverlayStyle const& style);

void DrawOverlay(VideoOverlayDrawContext& draw, OverlaySnapshot const& snapshot, OverlayStyle const& style);

}
