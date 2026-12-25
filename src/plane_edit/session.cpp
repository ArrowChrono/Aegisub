#include "session.h"
#include "../geometry/perspective_quad_geometry.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace aegisub::plane_edit {
using namespace motion_track;
using namespace perspective;

TrackingSettings ResolveTrackingSettings(TrackModel model, ApplyPlanOptions preferences, bool template_refresh) {
	bool const translation = model == TrackModel::Translation;
	bool const similarity = model == TrackModel::Similarity;
	bool const stabilize = translation || similarity;
	bool const scale = similarity && preferences.mode == ApplyMode::Exact;
	if (!translation) {
		preferences.smooth_frames = 0;
		preferences.apply_fad = false;
	}
	if (!stabilize) preferences.stabilization.enable = false;
	bool const growth = scale && preferences.scale_border;
	preferences.scale_border = preferences.scale_shadow = preferences.scale_blur = growth;
	return {.translation = translation, .can_stabilize = stabilize, .can_scale_effects = scale,
		.template_refresh = translation && template_refresh, .apply = preferences};
}

void PlaneEditSession::Bind(std::vector<int> const& ids) {
	std::map<int, size_t> order;
	std::vector<Line> next;
	next.reserve(ids.size());
	for (int id : ids) {
		if (!order.emplace(id, next.size()).second) throw std::invalid_argument("Duplicate plane binding");
		next.push_back(Line{.id = id});
	}
	for (auto& line : lines) {
		if (auto it = order.find(line.id); it != order.end()) next[it->second] = std::move(line);
	}
	std::erase_if(history, [&](auto const& edit) { return !order.contains(edit.id); });
	if (temporary_line && !order.contains(*temporary_line)) EndTemporary();
	lines = std::move(next);
}

bool PlaneEditSession::HasOutline() const {
	return std::ranges::any_of(lines, [](auto const& line) { return line.reference.has_value(); });
}

bool PlaneEditSession::HasRejected() const {
	return std::ranges::any_of(lines, [](auto const& line) { return line.rejected.has_value(); });
}

bool PlaneEditSession::DiscardDraft(size_t index) {
	return std::exchange(lines.at(index).rejected, std::nullopt).has_value();
}

void PlaneEditSession::ResetLayout(size_t index) {
	auto& line = lines.at(index);
	line.layout.reset();
	line.binding_frame.reset();
	line.rejected.reset();
}

bool PlaneEditSession::CanWriteStatic(int id) const {
	return !temporary_line && std::ranges::find(lines, id, &Line::id) == lines.end();
}

bool PlaneEditSession::BeginTemporary(size_t index) {
	auto const& line = lines.at(index);
	if (temporary_line || !line.reference || line.rejected) return false;
	temporary_line = line.id;
	quad_editor.Clear();
	return true;
}

void PlaneEditSession::EndTemporary() {
	temporary_line.reset();
	quad_editor.Clear();
}

PerspectiveQuadEditError PlaneEditSession::BeginDrag(GestureContext context, PerspectiveQuadHandle handle,
	Vec2 point, std::optional<Quad> const& projected) {
	auto error = projected ? quad_editor.BeginProjectedGesture(handle, point, *projected) : quad_editor.BeginGesture(handle, point);
	if (error == PerspectiveQuadEditError::None) drag_context = context;
	return error;
}

std::optional<Quad> PlaneEditSession::FinishTrackedDrag(GestureContext context, Vec2 point, PerspectiveQuadGestureModifiers modifiers) {
	if (!quad_editor.IsProjectedGesture()) return {};
	std::optional<Quad> candidate;
	if (DragMatches(context) && quad_editor.UpdateGesture(point, modifiers) == PerspectiveQuadEditError::None && quad_editor.GestureChanged())
		candidate = quad_editor.Target();
	// The tracking plan accepts or rejects this projection. Keep the static edit parked.
	(void)quad_editor.FinishGesture();
	return candidate;
}

void PlaneEditSession::Measure(size_t index, Quad const& outline, FrameInterval frames, bool fit) {
	auto& line = lines.at(index);
	auto previous = std::exchange(line.reference, Measurement{.outline = outline, .frames = frames});
	if (!fit || !previous) return;
	Rect const unit{.left = 0, .top = 0, .right = 1, .bottom = 1};
	auto before = MakeHomography(unit, previous->outline);
	auto after = MakeHomography(unit, outline);
	if (!before || !after || before.value.Matrix().Values() == after.value.Matrix().Values()) return;
	auto inverse = after.value.Matrix().Inverse();
	if (!inverse) return;
	auto layout = line.layout.value_or(TrackTransform{});
	layout.matrix = (Matrix3(layout.matrix) * before.value.Matrix() * *inverse).Values();
	line.layout = layout;
}

namespace {
std::optional<TrackTransform> PoseAt(PlaneEditSession::Line const& line, MotionTrackSnapshot const& track, int frame) {
	if (!line.reference || frame < line.reference->frames.first || frame > line.reference->frames.last) return {};
	auto const *sample = FindSample(track.samples, frame);
	if (!sample) return {};
	return RelativeStorageTransform(*sample, {.valid = true, .center_x = track.origin_center_x, .center_y = track.origin_center_y}, track.model);
}
}

bool PlaneEditSession::BindFrame(size_t index, MotionTrackSnapshot const& track, int frame) {
	auto pose = PoseAt(lines.at(index), track, frame);
	if (!pose) return false;
	auto inverse = Matrix3(pose->matrix).Inverse();
	if (!inverse) return false;
	SetLayout(index, {.matrix = inverse->Values()}, frame);
	return true;
}

void PlaneEditSession::SetLayout(size_t index, TrackTransform layout, std::optional<int> binding_frame) {
	auto& line = lines.at(index);
	line.layout = layout;
	line.binding_frame = binding_frame;
}

void PlaneEditSession::SetRepair(size_t index, RepairKeys keys) {
	auto& line = lines.at(index);
	history.push_back({.id = line.id, .previous = std::move(line.repairs)});
	line.repairs = std::move(keys);
}

bool PlaneEditSession::UndoRepair() {
	if (history.empty()) return false;
	auto& last = history.back();
	auto line = std::ranges::find(lines, last.id, &Line::id);
	if (line == lines.end()) throw std::logic_error("Repair lost its plane binding");
	line->repairs = std::move(last.previous);
	history.pop_back();
	return true;
}

std::optional<Quad> PlaneEditSession::TargetAt(size_t index, MotionTrackSnapshot const& track, int frame, agi::vfr::Framerate const& fps, bool include_repair) const {
	auto const& line = lines.at(index);
	auto pose = PoseAt(line, track, frame);
	if (!pose) return {};
	Homography const motion(Matrix3(pose->matrix));
	auto quad = line.reference->outline;
	Quad delta{};
	if (include_repair && !line.repairs.empty()) delta = RepairOffset(line.repairs, frame, fps);
	for (size_t i = 0; i < quad.size(); ++i) {
		if (line.layout) {
			auto p = Homography(Matrix3(line.layout->matrix)).Map(quad[i]);
			if (!p) return {};
			quad[i] = *p;
		}
		auto p = motion.Map(quad[i] + delta[i]);
		if (!p) return {};
		quad[i] = *p;
	}
	return quad;
}

EditResult PlaneEditSession::StageEdit(ApplyPlanInput& input, size_t index, MotionTrackSnapshot const& track,
									   int frame, Quad const& target, std::optional<FrameInterval> interval, std::span<int const> cuts) const {
	auto const current = TargetAt(index, track, frame, input.timecodes);
	auto const pose = PoseAt(lines.at(index), track, frame);
	if (!current || !pose) return EditResult::Unavailable;
	Matrix3 const h(pose->matrix);
	auto const inverse = h.Inverse();
	Rect const unit{.left = 0, .top = 0, .right = 1, .bottom = 1};
	auto const before = MakeHomography(unit, *current);
	auto const after = MakeHomography(unit, target);
	if (!inverse || !before || !after) return EditResult::InvalidOutline;
	if (!interval) {
		auto const from_before = before.value.Matrix().Inverse();
		if (!from_before) return EditResult::InvalidOutline;
		auto const base = lines.at(index).layout.value_or(TrackTransform{});
		input.layouts[index].matrix = (*inverse * after.value.Matrix() * *from_before * h * Matrix3(base.matrix)).Values();
		return EditResult::Ready;
	}
	for (int cut : cuts)
		if (cut > interval->first && cut <= interval->last) return EditResult::SceneBoundary;
	if (frame <= interval->first || frame >= interval->last) return EditResult::OutsideAnchors;
	for (int i = interval->first; i <= interval->last; ++i)
		if (!TargetAt(index, track, i, input.timecodes)) return EditResult::Gap;
	auto keys = lines.at(index).repairs;
	if (!keys.empty() && (keys.begin()->first != interval->first || keys.rbegin()->first != interval->last)) return EditResult::DifferentAnchors;
	keys[interval->first] = {};
	keys[interval->last] = {};
	auto delta = RepairOffset(keys, frame, input.timecodes);
	Homography const reference(*inverse);
	for (size_t i = 0; i < target.size(); ++i) {
		auto const p = reference.Map((*current)[i]);
		auto const q = reference.Map(target[i]);
		if (!p || !q) return EditResult::InvalidOutline;
		delta[i] = delta[i] + (*q - *p);
	}
	keys[frame] = delta;
	input.repairs[index] = std::move(keys);
	return EditResult::Ready;
}

void PlaneEditSession::FillEdits(ApplyPlanInput& input) const {
	input.layouts.clear();
	input.repairs.clear();
	for (size_t i = 0; i < lines.size(); ++i) {
		auto const& line = lines[i];
		if (line.layout) input.layouts.emplace(i, *line.layout);
		if (!line.repairs.empty()) input.repairs.emplace(i, line.repairs);
	}
}
}
