#include "visual_tool_motion_track_shared.h"

#include "motion_track/apply_plan.h"
#include "geometry/perspective_quad_geometry.h"
#include "video_overlay_draw_context.h"
#include "visual_guide_overlay.h"

#include <array>
#include "visual_tool_roi_press_policy.h"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace aegisub::visual_motion_track {
using namespace motion_track;

namespace {
constexpr float HandleTolerance = 5.f;
constexpr float HandleHalfSize = 3.f;

bool Finite(Vector2D point) {
	return std::isfinite(point.X()) && std::isfinite(point.Y());
}

bool IsResize(RoiGrab grab) {
	return grab >= RoiGrab::Nw && grab <= RoiGrab::W;
}

Vector2D ClampToFrame(Vector2D point, int width, int height) {
	return {std::clamp(point.X(), 0.f, static_cast<float>(width)),
			std::clamp(point.Y(), 0.f, static_cast<float>(height))};
}
}

std::optional<Vector2D> PoseToStorage(EditPose const& pose,
									  Vector2D seed_pt) {
	if (!pose.valid || !Finite(seed_pt))
		return std::nullopt;
	if (pose.identity)
		return seed_pt;
	auto const mapped = perspective::Homography(perspective::Matrix3(pose.forward.matrix))
							.Map({.x = seed_pt.X(), .y = seed_pt.Y()});
	if (!mapped)
		return std::nullopt;
	return Vector2D(static_cast<float>(mapped->x), static_cast<float>(mapped->y));
}

std::optional<Vector2D> PoseToAnchor(EditPose const& pose,
									 Vector2D storage_pt) {
	if (!pose.valid || !Finite(storage_pt))
		return std::nullopt;
	if (pose.identity)
		return storage_pt;
	auto const mapped = perspective::Homography(perspective::Matrix3(pose.inverse.matrix))
							.Map({.x = storage_pt.X(), .y = storage_pt.Y()});
	if (!mapped)
		return std::nullopt;
	return Vector2D(static_cast<float>(mapped->x), static_cast<float>(mapped->y));
}

bool PoseSupportsRoi(EditPose const& pose, RoiRect roi) {
	if (!pose.valid)
		return false;
	if (pose.identity)
		return true;
	perspective::Homography const homography(perspective::Matrix3(pose.forward.matrix));
	perspective::Rect const domain{.left = static_cast<double>(roi.x), .top = static_cast<double>(roi.y), .right = static_cast<double>(roi.x) + roi.w, .bottom = static_cast<double>(roi.y) + roi.h};
	if (perspective::ValidateProjectionDomain(homography, domain) != perspective::GeometryError::None)
		return false;
	for (auto const corner : perspective::MakeQuad(domain))
		if (!homography.Map(corner))
			return false;
	return true;
}

EditPose PoseFromAnchorRide(
	TrackSample const& ride, aegisub::motion_track::RoiRideAnchor const& anchor,
	TrackModel model) {
	EditPose pose;
	auto const projection = RelativeStorageTransform(ride, anchor, model);
	if (!projection) {
		pose.valid = false;
		return pose;
	}
	perspective::Matrix3 const forward(projection->matrix);
	auto const inverse = forward.Inverse();
	if (!inverse) {
		pose.valid = false;
		return pose;
	}
	pose.forward.matrix = forward.Values();
	pose.inverse.matrix = inverse->Values();
	pose.identity = false;
	return pose;
}

std::optional<EditPose> LockedView(MotionTrackSnapshot const& track, int frame) {
	auto const *sample = FindSample(track.samples, frame);
	if (!sample) return std::nullopt;
	auto pose = PoseFromAnchorRide(*sample, RideAnchorAtFrame(track, track.origin_seed_frame), track.model);
	if (!PoseSupportsRoi(pose, {.x = 0, .y = 0, .w = track.storage_width, .h = track.storage_height})) return std::nullopt;
	if (perspective::ValidateProjectionDomain(perspective::Homography(perspective::Matrix3(pose.inverse.matrix)),
		{.left = 0, .top = 0, .right = static_cast<double>(track.storage_width), .bottom = static_cast<double>(track.storage_height)}) != perspective::GeometryError::None)
		return std::nullopt;
	return pose;
}

std::optional<perspective::Matrix3> CanvasWarp(perspective::Matrix3 const& transform,
	perspective::Matrix3 const& canvas, int width, int height) {
	auto const inverse = canvas.Inverse();
	if (!inverse) return {};
	perspective::Homography const warp(canvas * transform * *inverse);
	// GL clips negative w, even when all four corners have the same sign.
	// The scene texture also includes the bars outside the video viewport.
	if (warp.Denominator({.x = 0, .y = 0}) <= 0 || perspective::ValidateProjectionDomain(warp,
		{.left = 0, .top = 0, .right = static_cast<double>(width), .bottom = static_cast<double>(height)}) != perspective::GeometryError::None)
		return {};
	return warp.Matrix();
}

std::optional<RoiRect> ClampSeedRoi(RoiRect roi, int width, int height) {
	if (width < RoiMinSide || height < RoiMinSide) return {};
	roi.w = std::clamp(roi.w, RoiMinSide, std::min(RoiMaxSide, width));
	roi.h = std::clamp(roi.h, RoiMinSide, std::min(RoiMaxSide, height));
	roi.x = std::clamp(roi.x, 0, width - roi.w);
	roi.y = std::clamp(roi.y, 0, height - roi.h);
	return roi;
}

RoiGrab HitTest(
	Vector2D p, RoiRect roi, float tol_x, float tol_y) {
	auto const l = static_cast<float>(roi.x), t = static_cast<float>(roi.y);
	auto const r = static_cast<float>(roi.x + roi.w), b = static_cast<float>(roi.y + roi.h);

	bool const near_l = std::abs(p.X() - l) <= tol_x;
	bool const near_r = std::abs(p.X() - r) <= tol_x;
	bool const near_t = std::abs(p.Y() - t) <= tol_y;
	bool const near_b = std::abs(p.Y() - b) <= tol_y;
	bool const span_x = p.X() >= l && p.X() <= r;
	bool const span_y = p.Y() >= t && p.Y() <= b;

	if (near_t && near_l)
		return RoiGrab::Nw;
	if (near_t && near_r)
		return RoiGrab::Ne;
	if (near_b && near_l)
		return RoiGrab::Sw;
	if (near_b && near_r)
		return RoiGrab::Se;
	if (near_t && span_x)
		return RoiGrab::N;
	if (near_b && span_x)
		return RoiGrab::S;
	if (near_l && span_y)
		return RoiGrab::W;
	if (near_r && span_y)
		return RoiGrab::E;
	if (span_x && span_y)
		return RoiGrab::Move;
	return RoiGrab::None;
}

EditPose CurrentPose(OverlaySnapshot const& snapshot) {
	if (snapshot.editing_pose)
		return *snapshot.editing_pose;
	if (snapshot.track && snapshot.roi && snapshot.anchor.valid) {
		auto const *sample = FindSample(snapshot.track->samples, snapshot.identity.frame);
		if (sample && sample->status == TrackStatus::Ok)
			return PoseFromAnchorRide(*sample, snapshot.anchor, snapshot.track->model);
	}
	return {};
}

std::optional<Vector2D> CanvasToStorage(Viewport const& viewport, Vector2D point) {
	if (!Finite(point) || !Finite(viewport.origin) || !Finite(viewport.extent) || viewport.extent.X() <= 0 || viewport.extent.Y() <= 0 || viewport.storage_width <= 0 || viewport.storage_height <= 0)
		return std::nullopt;
	double const sx = static_cast<double>(viewport.storage_width) / viewport.extent.X();
	double const sy = static_cast<double>(viewport.storage_height) / viewport.extent.Y();
	Vector2D const storage((point.X() - viewport.origin.X()) * static_cast<float>(sx),
						   (point.Y() - viewport.origin.Y()) * static_cast<float>(sy));
	return Finite(storage) ? std::optional(storage) : std::nullopt;
}

bool RoiController::Matches(OverlaySnapshot const& snapshot) const {
	return identity.source_id == snapshot.identity.source_id && identity.generation == snapshot.identity.generation && storage_width == snapshot.viewport.storage_width && storage_height == snapshot.viewport.storage_height;
}

InteractionResult RoiController::Normalize(RoiRect roi) const {
	if (storage_width < RoiMinSide || storage_height < RoiMinSide)
		return {.handled = true, .limit = RoiLimit::TooSmall};
	if (!pose.identity) {
		roi.w = std::clamp(roi.w, RoiMinSide, RoiMaxSide);
		roi.h = std::clamp(roi.h, RoiMinSide, RoiMaxSide);
		if (!PoseSupportsRoi(pose, roi))
			return {.handled = true, .geometry_error = perspective::GeometryError::ProjectionDomain};
	}
	else
		roi = *ClampSeedRoi(roi, storage_width, storage_height);
	return {.handled = true, .edit = RoiEdit{.roi = roi, .reanchor = pose.identity}};
}

namespace {
perspective::Quad RectCorners(RoiRect roi) {
	return perspective::MakeQuad({.left = static_cast<double>(roi.x), .top = static_cast<double>(roi.y),
		.right = static_cast<double>(roi.x) + roi.w, .bottom = static_cast<double>(roi.y) + roi.h});
}

std::array<Vector2D, 8> RegionHandles(perspective::Quad const& corners) {
	std::array<Vector2D, 8> handles;
	for (size_t i = 0; i < corners.size(); ++i) {
		auto const p = corners[i];
		auto const mid = (p + corners[(i + 1) % corners.size()]) * 0.5;
		handles[2 * i] = {static_cast<float>(p.x), static_cast<float>(p.y)};
		handles[(2 * i) + 1] = {static_cast<float>(mid.x), static_cast<float>(mid.y)};
	}
	return handles;
}

RoiGrab HitQuad(perspective::Quad corners, Vector2D p, float tx, float ty) {
	// Use one canvas tolerance even when storage pixels are non-square.
	for (auto& corner : corners) {
		corner.x /= tx;
		corner.y /= ty;
	}
	auto const handle = perspective::HitTestPerspectiveQuad(corners, {.x = p.X() / tx, .y = p.Y() / ty}, 1);
	constexpr std::array grabs{RoiGrab::None, RoiGrab::Nw, RoiGrab::Ne, RoiGrab::Se, RoiGrab::Sw,
		RoiGrab::Move, RoiGrab::N, RoiGrab::E, RoiGrab::S, RoiGrab::W};
	return grabs.at(static_cast<size_t>(handle));
}
} // namespace

RoiGrab HitRegion(OverlaySnapshot const& snapshot, Vector2D point, bool reshape) {
	auto storage = CanvasToStorage(snapshot.viewport, point);
	if (!storage) return RoiGrab::None;
	auto const pose = CurrentPose(snapshot);
	auto const anchor_point = PoseToAnchor(pose, *storage);
	float const tolerance_x = HandleTolerance * static_cast<float>(snapshot.viewport.storage_width) / snapshot.viewport.extent.X();
	float const tolerance_y = HandleTolerance * static_cast<float>(snapshot.viewport.storage_height) / snapshot.viewport.extent.Y();
	if (!snapshot.roi || !anchor_point || !PoseSupportsRoi(pose, *snapshot.roi)) {
		return RoiGrab::None;
	}
	return snapshot.region || reshape ? HitQuad(snapshot.region.value_or(RectCorners(*snapshot.roi)), *anchor_point, tolerance_x, tolerance_y)
		: HitTest(*anchor_point, *snapshot.roi, tolerance_x, tolerance_y);
}

InteractionResult RoiController::Press(OverlaySnapshot const& snapshot, Vector2D point, bool reshape) {
	CaptureLost();
	auto const storage = CanvasToStorage(snapshot.viewport, point);
	if (!storage)
		return {};
	identity = snapshot.identity;
	storage_width = snapshot.viewport.storage_width;
	storage_height = snapshot.viewport.storage_height;
	last_point = point;
	pose = CurrentPose(snapshot);
	auto const anchor_point = PoseToAnchor(pose, *storage);
	auto const hit = HitRegion(snapshot, point, reshape);
	if (hit != RoiGrab::None && (snapshot.region || (reshape && IsResize(hit)))) {
		grab = hit;
		original_quad = snapshot.region.value_or(RectCorners(*snapshot.roi));
		press_point = *anchor_point;
	}
	else if (IsResize(hit)) {
		grab = hit;
		fixed_left = static_cast<float>(snapshot.roi->x);
		fixed_top = static_cast<float>(snapshot.roi->y);
		fixed_right = static_cast<float>(snapshot.roi->x + snapshot.roi->w);
		fixed_bottom = static_cast<float>(snapshot.roi->y + snapshot.roi->h);
	}
	else if (hit == RoiGrab::Move) {
		grab = hit;
		drag_offset = {anchor_point->X() - snapshot.roi->x, anchor_point->Y() - snapshot.roi->y};
	}
	else if (visual_tool_roi_press_policy::PressMayStartBand(
				 visual_tool_roi_press_policy::PressIsOnFrame(storage->X(), storage->Y(), storage_width, storage_height))) {
		grab = RoiGrab::Band;
		pose = {};
		band_start = *storage;
		return Normalize({.x = static_cast<int>(std::lround(storage->X())), .y = static_cast<int>(std::lround(storage->Y())), .w = 0, .h = 0});
	}
	return {.handled = Active(), .edit = std::nullopt};
}

InteractionResult RoiController::MoveQuad(Vector2D point) const {
	auto corners = *original_quad;
	perspective::Vec2 const delta{.x = point.X() - press_point.X(), .y = point.Y() - press_point.Y()};
	if (grab == RoiGrab::Move) {
		for (auto& corner : corners) {
			corner = corner + delta;
		}
	}
	else {
		auto const handle = static_cast<size_t>(grab) - static_cast<size_t>(RoiGrab::Nw);
		auto const first = handle / 2;
		auto const last = ((handle + 1) / 2) % corners.size();
		corners[first] = (*original_quad)[first] + delta;
		corners[last] = (*original_quad)[last] + delta;
	}
	perspective::GeometryError error;
	auto const region = QuadRegion(corners, &error);
	if (!region) return {.handled = true, .geometry_error = error};
	auto const box = region->bounds;
	if (!PoseSupportsRoi(pose, box))
		return {.handled = true, .geometry_error = perspective::GeometryError::ProjectionDomain};
	if (std::min(box.w, box.h) < RoiMinSide) return {.handled = true, .limit = RoiLimit::TooSmall};
	if (std::max(box.w, box.h) > RoiMaxSide) return {.handled = true, .limit = RoiLimit::TooLarge};
	if (pose.identity && (box.x < 0 || box.y < 0 || box.x + box.w > storage_width || box.y + box.h > storage_height))
		return {.handled = true, .limit = RoiLimit::OutsideFrame};
	return {.handled = true, .edit = RoiEdit{.roi = box, .reanchor = pose.identity, .region = corners}};
}

InteractionResult RoiController::Move(OverlaySnapshot const& snapshot, Vector2D point) {
	if (!Active())
		return {};
	auto const storage = CanvasToStorage(snapshot.viewport, point);
	if (!Matches(snapshot) || !storage) {
		CaptureLost();
		return {.handled = true, .edit = std::nullopt, .cancelled = true};
	}
	last_point = point;
	if (grab == RoiGrab::Band) {
		auto const a = ClampToFrame(band_start, storage_width, storage_height);
		auto const b = ClampToFrame(*storage, storage_width, storage_height);
		auto const x0 = static_cast<int>(std::lround(std::min(a.X(), b.X())));
		auto const y0 = static_cast<int>(std::lround(std::min(a.Y(), b.Y())));
		auto const x1 = static_cast<int>(std::lround(std::max(a.X(), b.X())));
		auto const y1 = static_cast<int>(std::lround(std::max(a.Y(), b.Y())));
		return Normalize({.x = x0, .y = y0, .w = x1 - x0, .h = y1 - y0});
	}
	auto const anchor_point = PoseToAnchor(pose, *storage);
	if (!anchor_point)
		return {.handled = true, .geometry_error = perspective::GeometryError::ProjectionDomain};
	if (original_quad) {
		return MoveQuad(*anchor_point);
	}
	if (grab == RoiGrab::Move) {
		if (!snapshot.roi)
			return {.handled = true, .edit = std::nullopt};
		return Normalize({.x = static_cast<int>(std::lround(anchor_point->X() - drag_offset.X())), .y = static_cast<int>(std::lround(anchor_point->Y() - drag_offset.Y())), .w = snapshot.roi->w, .h = snapshot.roi->h});
	}
	bool const follow_left = grab == RoiGrab::Nw || grab == RoiGrab::W || grab == RoiGrab::Sw;
	bool const follow_right = grab == RoiGrab::Ne || grab == RoiGrab::E || grab == RoiGrab::Se;
	bool const follow_top = grab == RoiGrab::Nw || grab == RoiGrab::N || grab == RoiGrab::Ne;
	bool const follow_bottom = grab == RoiGrab::Sw || grab == RoiGrab::S || grab == RoiGrab::Se;
	float const left = follow_left ? anchor_point->X() : fixed_left;
	float const right = follow_right ? anchor_point->X() : fixed_right;
	float const top = follow_top ? anchor_point->Y() : fixed_top;
	float const bottom = follow_bottom ? anchor_point->Y() : fixed_bottom;
	auto const x0 = static_cast<int>(std::lround(std::min(left, right)));
	auto const y0 = static_cast<int>(std::lround(std::min(top, bottom)));
	auto const x1 = static_cast<int>(std::lround(std::max(left, right)));
	auto const y1 = static_cast<int>(std::lround(std::max(top, bottom)));
	return Normalize({.x = x0, .y = y0, .w = x1 - x0, .h = y1 - y0});
}

InteractionResult RoiController::Release(OverlaySnapshot const& snapshot, Vector2D point) {
	if (!Active())
		return {};
	InteractionResult result{.handled = true, .edit = std::nullopt};
	if (point != last_point || !Matches(snapshot) || !CanvasToStorage(snapshot.viewport, point))
		result = Move(snapshot, point);
	CaptureLost();
	return result;
}

void RoiController::CaptureLost() {
	original_quad.reset();
	grab = RoiGrab::None;
}

std::shared_ptr<PlanPreviewData> BuildPlanPreview(
	MotionTrackApplyPlan const& plan, int storage_width, int storage_height,
	int script_width, int script_height) {
	if (!plan.has_mutations() || storage_width <= 0 || storage_height <= 0 || script_width <= 0 || script_height <= 0)
		return {};
	auto data = std::make_shared<PlanPreviewData>();
	double const scale_x = static_cast<double>(storage_width) / script_width;
	double const scale_y = static_cast<double>(storage_height) / script_height;
	for (auto const& line : plan.lines) {
		std::vector<PlanPreviewPoint> path;
		for (auto const& part : line.parts) {
			if (!part.covered)
				continue;
			path.push_back({.x = static_cast<float>(part.x0 * scale_x), .y = static_cast<float>(part.y0 * scale_y)});
		}
		for (auto const& part : line.parts | std::views::reverse) {
			if (!part.covered)
				continue;
			path.push_back({.x = static_cast<float>(part.x1 * scale_x), .y = static_cast<float>(part.y1 * scale_y)});
			break;
		}
		if (path.size() >= 2)
			data->paths.push_back(std::move(path));
	}
	return data;
}

perspective::Quad const& OverlaySnapshot::DisplayedTextBox() const {
	if (!show_draft && !rejected && plan && active_line) {
		auto frame = plan->outlines.find(identity.frame);
		if (frame != plan->outlines.end()) {
			auto line = frame->second.find(*active_line);
			if (line != frame->second.end()) return line->second;
		}
	}
	return draft.value();
}

namespace {
std::optional<Vector2D> ToCanvas(OverlaySnapshot const& snapshot, perspective::Vec2 point) {
	auto const& viewport = snapshot.viewport;
	auto mapped = PoseToAnchor(snapshot.view, {static_cast<float>(point.x), static_cast<float>(point.y)});
	if (!mapped || viewport.storage_width <= 0 || viewport.storage_height <= 0) return {};
	return viewport.origin + Vector2D(mapped->X() * viewport.extent.X() / viewport.storage_width,
		mapped->Y() * viewport.extent.Y() / viewport.storage_height);
}

// Pick one side for the whole trail. Switching sides per sample would draw
// spurious vertical jumps when the text approaches the bottom of the video.
bool MarkerAbove(OverlaySnapshot const& snapshot) {
	auto const& box = snapshot.DisplayedTextBox();
	auto mid = ToCanvas(snapshot, (box[2] + box[3]) * 0.5);
	return mid && mid->Y() + 18 * snapshot.ui_scale > snapshot.viewport.origin.Y() + snapshot.viewport.extent.Y();
}

std::optional<Vector2D> TextMarker(OverlaySnapshot const& snapshot, perspective::Quad const& quad, bool above) {
	auto mid = ToCanvas(snapshot, above ? (quad[0] + quad[1]) * 0.5 : (quad[2] + quad[3]) * 0.5);
	if (!mid) return {};
	return *mid + Vector2D(0.F, (above ? -12.F : 12.F) * snapshot.ui_scale);
}

// Carry the dash phase over frame boundaries, including subpixel motion.
// Restart at gaps so missing samples never turn into invented movement.
void DrawTrail(VideoOverlayDrawContext& draw, OverlaySnapshot const& snapshot,
	std::vector<Vector2D> const& points, agi::Color const& colour) {
	if (points.size() < 2) return;
	auto const& viewport = snapshot.viewport;
	auto const end = viewport.origin + viewport.extent;
	perspective::Rect const visible{.left = viewport.origin.X(), .top = viewport.origin.Y(), .right = end.X(), .bottom = end.Y()};
	double const dash = 6 * snapshot.ui_scale;
	double const period = 10 * snapshot.ui_scale;
	double phase = 0;
	std::vector<float> segments;
	for (size_t i = 1; i < points.size(); ++i) {
		auto const a = points[i - 1], b = points[i];
		auto const delta = b - a;
		double const length = std::hypot(delta.X(), delta.Y());
		if (!std::isfinite(length) || length <= 0) continue;
		auto const range = perspective::ClipSegmentRange({.x = a.X(), .y = a.Y()}, {.x = b.X(), .y = b.Y()}, visible);
		if (range) {
			double const start = (*range)[0] * length;
			double const span = ((*range)[1] - (*range)[0]) * length;
			for (double at = -std::fmod(phase + start, period); at < span; at += period) {
				if (at + dash <= 0) continue;
				auto const from = a + delta * static_cast<float>((start + std::max(at, 0.0)) / length);
				auto const to = a + delta * static_cast<float>((start + std::min(at + dash, span)) / length);
				segments.insert(segments.end(), {from.X(), from.Y(), to.X(), to.Y()});
			}
		}
		phase = std::fmod(phase + length, period);
	}
	if (segments.empty()) return;
	draw.SetLineColour(colour, 1.F, 2);
	draw.DrawLines(2, segments.data(), segments.size() / 2);
}

void DrawTextPath(VideoOverlayDrawContext& draw, OverlaySnapshot const& snapshot) {
	bool const above = MarkerAbove(snapshot);
	agi::Color const colour(76, 216, 255);
	std::vector<Vector2D> points;
	int previous = -1;
	for (auto const& [frame, lines] : snapshot.plan->outlines) {
		auto const it = lines.find(*snapshot.active_line);
		if (it == lines.end()) continue;
		auto point = TextMarker(snapshot, it->second, above);
		if (!point) continue;
		if (frame != previous + 1) {
			DrawTrail(draw, snapshot, points, colour);
			points.clear();
		}
		points.push_back(*point);
		previous = frame;
	}
	DrawTrail(draw, snapshot, points, colour);
	if (auto point = TextMarker(snapshot, snapshot.DisplayedTextBox(), above)) {
		draw.SetLineColour(agi::Color(12, 24, 38), 1.F, 2);
		draw.SetFillColour(agi::Color(255, 255, 255), 1.F);
		draw.DrawCircle(*point, 4 * snapshot.ui_scale);
	}
}
}

bool HitTextMarker(OverlaySnapshot const& snapshot, Vector2D point) {
	if (!snapshot.draft || !snapshot.plan || !snapshot.active_line || snapshot.plan->outlines.empty()) return false;
	auto marker = TextMarker(snapshot, snapshot.DisplayedTextBox(), MarkerAbove(snapshot));
	return marker && (*marker - point).Len() <= 6 * snapshot.ui_scale;
}

perspective::PerspectiveQuadHandle HitTextBox(OverlaySnapshot const& snapshot, Vector2D point) {
	using namespace perspective;
	if (!snapshot.draft) return PerspectiveQuadHandle::None;
	if (HitTextMarker(snapshot, point)) return PerspectiveQuadHandle::Center;
	auto canvas = snapshot.DisplayedTextBox();
	for (auto& corner : canvas) {
		auto mapped = ToCanvas(snapshot, corner);
		if (!mapped) return PerspectiveQuadHandle::None;
		corner = {.x = mapped->X(), .y = mapped->Y()};
	}
	// The normal eight-pixel edge tolerance can consume an entire small subtitle.
	// Keep the larger grab area outside the box, where it cannot steal a move.
	Vec2 const cursor{.x = point.X(), .y = point.Y()};
	auto hit = HitTestPerspectiveQuad(canvas, cursor, 2 * snapshot.ui_scale);
	return hit == PerspectiveQuadHandle::None ? HitTestPerspectiveQuad(canvas, cursor, 8 * snapshot.ui_scale) : hit;
}

void DrawOverlay(VideoOverlayDrawContext& draw, OverlaySnapshot const& snapshot, OverlayStyle const& style) {
	int const sw = snapshot.viewport.storage_width;
	int const sh = snapshot.viewport.storage_height;
	if (!CanvasToStorage(snapshot.viewport, snapshot.viewport.origin))
		return;
	auto const video_pos = snapshot.viewport.origin;
	auto const video_res = snapshot.viewport.extent;
	double const scale_x = static_cast<double>(video_res.X()) / sw;
	double const scale_y = static_cast<double>(video_res.Y()) / sh;

	agi::Color const& line = style.primary;
	draw.SetLineColour(line, 1.0f, 2);
	draw.SetFillColour(agi::Color(0, 0, 0), 0.0f);

	auto const& snap = snapshot.track;
	int current_frame = -1;
	bool in_range = false;
	if (snap && !snap->samples.empty()) {
		current_frame = snapshot.identity.frame;
		in_range = current_frame >= snap->samples.front().frame && current_frame <= snap->samples.back().frame;
	}

	auto const& plan = snapshot.plan;
	if (snapshot.draft || (plan && plan->outlines.contains(current_frame))) {
		auto draw_outline = [&](perspective::Quad const& target, bool active) {
			Vector2D points[4];
			for (size_t i = 0; i < 4; ++i) {
				auto const point = ToCanvas(snapshot, target[i]);
				if (!point) return;
				points[i] = *point;
			}
			agi::Color const colour = active && snapshot.rejected ? agi::Color(238, 50, 50)
				: active && snapshot.repair ? agi::Color(255, 145, 32) : agi::Color(42, 152, 255);
			draw.SetLineColour(colour, active && snapshot.editing_text ? 1.f : 0.4f, 2);
			draw.SetFillColour(colour, 0.f);
			draw.DrawPolygon(points, 4);
			if (active && snapshot.editing_text) {
				draw.SetFillColour(colour, 1.f);
				for (auto const& point : points) {
					if (snapshot.repair) {
						Vector2D const diamond[]{point + Vector2D(0, -5), point + Vector2D(5, 0), point + Vector2D(0, 5), point + Vector2D(-5, 0)};
						draw.DrawPolygon(diamond, 4);
					}
					else draw.DrawRectangle(point - Vector2D(3, 3), point + Vector2D(3, 3));
				}
				if (snapshot.rejected)
					draw.DrawText("!", static_cast<int>(points[0].X()) + 6, static_cast<int>(points[0].Y()) + 6, {.colour = colour});
			}
		};
		if (plan && plan->outlines.contains(current_frame)) {
			for (auto const& [index, quad] : plan->outlines.at(current_frame)) {
				if (index != snapshot.active_line || !snapshot.draft) draw_outline(quad, false);
			}
		}
		if (snapshot.draft) draw_outline(snapshot.DisplayedTextBox(), true);
		draw.SetLineColour(line, 1.f, 2);
	}

	if (snapshot.roi && snapshot.view.identity) {
		auto const roi = *snapshot.roi;
		EditPose const pose = CurrentPose(snapshot);

		auto const seed_pts = RegionHandles(snapshot.region.value_or(RectCorners(roi)));
		bool valid_roi = PoseSupportsRoi(pose, roi);
		Vector2D storage_pts[8];
		if (valid_roi) {
			for (int i = 0; i < 8; ++i) {
				auto const point = PoseToStorage(pose, seed_pts[i]);
				if (!point) {
					valid_roi = false;
					break;
				}
				storage_pts[i] = *point;
			}
		}

		if (valid_roi) {
			Vector2D pts[8];
			for (int i = 0; i < 8; ++i)
				pts[i] = Vector2D(static_cast<float>(video_pos.X() + storage_pts[i].X() * scale_x),
					static_cast<float>(video_pos.Y() + storage_pts[i].Y() * scale_y));
			agi::Color const green(42, 210, 105);
			draw.SetLineColour(green, snapshot.editing_text ? 0.35f : 1.f, 2);
			draw.SetFillColour(green, 1.f);
			for (int i = 0; i < 8; i += 2) {
				auto const a = pts[i], b = pts[(i + 2) % 8];
				float const dx = b.X() - a.X(), dy = b.Y() - a.Y();
				float const length = std::hypot(dx, dy);
				if (!std::isfinite(length) || length <= 0) continue;
				auto at = [&](float t) { return Vector2D(a.X() + dx * t, a.Y() + dy * t); };
				float const spacing = std::max(8.f, length / 1024.f);
				for (float d = 0; d < length; d += spacing)
					draw.DrawLine(at(d / length), at(std::min(1.f, (d + spacing * 0.6f) / length)));
			}
			if (!snapshot.editing_text) for (auto const& point : pts)
				draw.DrawCircle(point, HandleHalfSize);
			draw.SetLineColour(line, 1.f, 2);
		}
	}

	// Show one trajectory for the object being edited.
	if (snapshot.editing_text && plan && snapshot.active_line && snapshot.draft && !plan->outlines.empty()) {
		DrawTextPath(draw, snapshot);
	}
	else if (snapshot.editing_text && plan && plan->outlines.empty() && !plan->paths.empty()) {
		for (auto const& path : plan->paths) {
			std::vector<Vector2D> points;
			for (auto const& p : path) {
				if (auto point = ToCanvas(snapshot, {.x = p.x, .y = p.y})) points.push_back(*point);
				else {
					DrawTrail(draw, snapshot, points, style.secondary);
					points.clear();
				}
			}
			DrawTrail(draw, snapshot, points, style.secondary);
		}
	}
	else if (snap && in_range) {
		std::vector<Vector2D> points;
		int previous = -1;
		for (auto const& sample : snap->samples) {
			if (sample.status != TrackStatus::Ok) continue;
			auto point = ToCanvas(snapshot, {.x = sample.center_x, .y = sample.center_y});
			if (!point) continue;
			if (sample.frame != previous + 1) {
				DrawTrail(draw, snapshot, points, line);
				points.clear();
			}
			points.push_back(*point);
			previous = sample.frame;
			if (sample.frame == current_frame) {
				draw.SetFillColour(line, 1.F);
				draw.DrawCircle(*point, 4 * snapshot.ui_scale);
			}
		}
		DrawTrail(draw, snapshot, points, line);
	}
	if (!snap || !in_range) return;
	draw.SetLineColour(line, 1.F, 2);
	for (auto const& s : snap->samples) {
		if (s.status != TrackStatus::Failed)
			continue;
		auto point = PoseToAnchor(snapshot.view, {static_cast<float>(s.center_x), static_cast<float>(s.center_y)});
		if (!point) continue;
		auto const cx = static_cast<float>(video_pos.X() + point->X() * scale_x);
		auto const cy = static_cast<float>(video_pos.Y() + point->Y() * scale_y);
		constexpr float r = 5.f;
		draw.DrawLine(Vector2D(cx - r, cy - r), Vector2D(cx + r, cy + r));
		draw.DrawLine(Vector2D(cx - r, cy + r), Vector2D(cx + r, cy - r));
	}
}

static VisualGuidePoint ToGuidePoint(perspective::Vec2 point) { return {.x = point.x, .y = point.y}; }

static void DrawPerspectivePreview(VideoOverlayDrawContext& context, VisualGuideViewport const& viewport,
								   Vector2D canvas_size, PerspectiveOverlay const& overlay, PerspectiveOverlayStyle const& style) {
	auto const& quad = *overlay.reachable;
	if (!IsVisualGuideViewportMappable(viewport))
		return;

	std::array<Vector2D, 4> corners;
	for (std::size_t index = 0; index < quad.size(); ++index)
		corners[index] = VisualGuideToCanvas(ToGuidePoint(quad[index]), viewport);

	if (auto const& preview_target = overlay.editor.Target()) {
		double const hide_threshold = style.ui_scale;
		bool const coincident = std::ranges::all_of(
			corners, [&, index = 0](Vector2D const& corner) mutable {
				auto const drawn = VisualGuideToCanvas(
					ToGuidePoint((*preview_target)[index++]), viewport);
				return (corner - drawn).Len() <= hide_threshold;
			});
		if (coincident)
			return;
	}

	double const dash = 6.0 * style.ui_scale;
	perspective::Rect const visible{
		.left = -dash, .top = -dash, .right = canvas_size.X() + dash, .bottom = canvas_size.Y() + dash};
	auto const stroke = [&](Vector2D from, Vector2D to) {
		auto const range = perspective::ClipSegmentRange(
			{.x = from.X(), .y = from.Y()}, {.x = to.X(), .y = to.Y()}, visible);
		if (!range)
			return;
		Vector2D const delta = to - from;
		double const length = std::hypot(delta.X(), delta.Y());
		if (!(length > 0.0))
			return;
		if (overlay.verified) {
			context.DrawLine(from + delta * (*range)[0], from + delta * (*range)[1]);
			return;
		}
		double const begin = std::floor((*range)[0] * length / (dash * 2.0)) * dash * 2.0;
		double const limit = (*range)[1] * length;
		for (double at = begin; at < limit; at += dash * 2.0) {
			double const end = std::min(at + dash, length);
			context.DrawLine(
				from + delta * (at / length), from + delta * (end / length));
		}
	};

	context.SetLineColour(
		style.highlight_secondary, 0.9f, 2);
	for (std::size_t index = 0; index < corners.size(); ++index)
		stroke(corners[index], corners[(index + 1) % corners.size()]);

	if (auto const& target = overlay.editor.Target()) {
		context.SetLineColour(
			style.highlight_secondary, 0.45f, 1);
		for (std::size_t index = 0; index < corners.size(); ++index) {
			context.DrawLine(
				VisualGuideToCanvas(ToGuidePoint((*target)[index]), viewport),
				corners[index]);
		}
	}
}

void DrawOutline(VideoOverlayDrawContext& context, VisualGuideViewport const& viewport,
					 Vector2D canvas_size, PerspectiveOverlay const& overlay, PerspectiveOverlayStyle const& style) {
	auto const& editor = overlay.editor;
	auto const *target = overlay.creation ? overlay.creation : editor.Target() ? &*editor.Target() : nullptr;
	if (!IsVisualGuideViewportMappable(viewport))
		return;
	auto const ui_scale = static_cast<float>(style.ui_scale);

	if (auto const& current = editor.Current();
		current && (editor.IsEditable() || !target)) {
		bool const differs = !target || editor.IsModified();
		if (differs) {
			std::array<Vector2D, 5> current_outline;
			for (std::size_t index = 0; index < current->size(); ++index)
				current_outline[index] = VisualGuideToCanvas(
					ToGuidePoint((*current)[index]), viewport);
			current_outline.back() = current_outline.front();
			context.SetLineColour(
				style.line_secondary, 0.4f, 1);
			context.DrawLineStrip(current_outline.data(), current_outline.size());
		}
	}
	if (!target)
		return;

	std::array<Vector2D, 5> outline;
	for (std::size_t index = 0; index < target->size(); ++index)
		outline[index] = VisualGuideToCanvas(ToGuidePoint((*target)[index]), viewport);
	outline.back() = outline.front();

	bool const valid = overlay.creation ? static_cast<bool>(perspective::ValidateQuad(*target))
		: editor.Validation() && static_cast<bool>(*editor.Validation());
	bool const draw_editable = editor.IsEditable() && (!editor.IsBound() || overlay.active_line);
	bool const blocked = !valid || overlay.protected_line || !editor.IsEditable();
	auto const line_colour = blocked ? style.invalid_line : draw_editable ? style.line_primary
																		 : style.line_secondary;
	auto const handle_colour = blocked ? style.invalid_handle : draw_editable ? style.highlight_primary
																			 : style.highlight_secondary;
	agi::Color const handle_outline{20, 20, 20};

	context.SetLineColour(handle_outline, 0.95f, 3);
	context.DrawLineStrip(outline.data(), outline.size());
	context.SetLineColour(line_colour, 1.0f, 1);
	context.DrawLineStrip(outline.data(), outline.size());

	if (!overlay.creation && !overlay.best_fit && overlay.edge_anchor != perspective::PerspectiveEdgeAnchor::None) {
		std::size_t from = 0;
		std::size_t to = 1;
		switch (overlay.edge_anchor) {
			case perspective::PerspectiveEdgeAnchor::Top: break;
			case perspective::PerspectiveEdgeAnchor::Right:
				from = 1;
				to = 2;
				break;
			case perspective::PerspectiveEdgeAnchor::Bottom:
				from = 3;
				to = 2;
				break;
			case perspective::PerspectiveEdgeAnchor::Left:
				from = 0;
				to = 3;
				break;
			case perspective::PerspectiveEdgeAnchor::None: break;
		}
		agi::Color const anchored_colour = valid ? handle_colour : line_colour;
		context.SetLineColour(handle_outline, 0.95f, 5);
		context.DrawLine(outline[from], outline[to]);
		context.SetLineColour(anchored_colour, 1.0f, 3);
		context.DrawLine(outline[from], outline[to]);
	}

	if (!overlay.creation && overlay.reachable)
		DrawPerspectivePreview(context, viewport, canvas_size, overlay, style);

	if (blocked) context.DrawText("!", static_cast<int>(outline[0].X()) + 7, static_cast<int>(outline[0].Y()) + 7, {.colour = line_colour});
	if (!draw_editable)
		return;

	constexpr std::array<perspective::PerspectiveQuadHandle, 4> corner_handles{
		perspective::PerspectiveQuadHandle::TopLeft,
		perspective::PerspectiveQuadHandle::TopRight,
		perspective::PerspectiveQuadHandle::BottomRight,
		perspective::PerspectiveQuadHandle::BottomLeft,
	};
	auto const active_handle = editor.IsGestureActive() ? editor.ActiveHandle() : editor.SelectedHandle();
	float const handle_radius = 3.0f * ui_scale;
	for (std::size_t index = 0; index < target->size(); ++index) {
		float const radius = corner_handles[index] == active_handle
								 ? handle_radius + 1.0f
								 : handle_radius;
		context.SetLineColour(handle_outline, 0.95f, 2);
		context.SetFillColour(handle_outline, 0.85f);
		context.DrawRectangle(outline[index] - Vector2D(radius + 1.0f, radius + 1.0f), outline[index] + Vector2D(radius + 1.0f, radius + 1.0f));
		context.SetLineColour(handle_colour, 1.0f, 1);
		context.SetFillColour(handle_colour, 0.9f);
		context.DrawRectangle(outline[index] - Vector2D(radius, radius), outline[index] + Vector2D(radius, radius));
	}

	for (std::size_t index = 0; index < target->size(); ++index) {
		auto const edge_handle = static_cast<perspective::PerspectiveQuadHandle>(
			static_cast<int>(perspective::PerspectiveQuadHandle::EdgeTop) + index);
		Vector2D const midpoint = (outline[index] + outline[(index + 1) % target->size()]) / 2.0;
		float const radius = edge_handle == active_handle
								 ? handle_radius
								 : handle_radius - 1.0f;
		context.SetLineColour(handle_outline, 0.95f, 2);
		context.SetFillColour(handle_outline, 0.85f);
		context.DrawRectangle(midpoint - Vector2D(radius + 1.0f, radius + 1.0f), midpoint + Vector2D(radius + 1.0f, radius + 1.0f));
		context.SetLineColour(handle_colour, 1.0f, 1);
		context.SetFillColour(handle_colour, 0.75f);
		context.DrawRectangle(midpoint - Vector2D(radius, radius), midpoint + Vector2D(radius, radius));
	}

	if (auto const center = perspective::PerspectiveQuadArithmeticCenter(*target)) {
		auto const canvas_center = VisualGuideToCanvas(ToGuidePoint(*center), viewport);
		float const center_radius = active_handle == perspective::PerspectiveQuadHandle::Center
										? handle_radius + 2.0f
										: handle_radius + 1.0f;
		context.SetLineColour(handle_outline, 0.95f, 2);
		context.SetFillColour(handle_outline, 0.85f);
		context.DrawCircle(canvas_center, center_radius + 1.0f);
		context.SetLineColour(handle_colour, 1.0f, 1);
		context.SetFillColour(handle_colour, 0.9f);
		context.DrawCircle(canvas_center, center_radius);
	}
}

}
