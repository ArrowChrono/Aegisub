#include "session.h"
#include "../geometry/perspective_quad_geometry.h"
#include "../video_analysis/local_features.h"

#include <algorithm>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace aegisub::plane_edit {
using namespace motion_track;
using namespace perspective;

TrackingSettings ResolveTrackingSettings(TrackModel model, ApplyPlanOptions preferences, bool template_refresh) {
	preferences.hold_missing = true;
	bool const translation = model == TrackModel::Translation;
	bool const similarity = model == TrackModel::Similarity;
	bool const position_or_similarity = similarity || translation;
	bool const scale = similarity && preferences.channels.scale && preferences.mode == ApplyMode::Exact;
	if (!translation) {
		preferences.smooth_frames = 0;
		preferences.apply_fad = false;
	}
	if (!position_or_similarity) {
		preferences.stabilization.enable = false;
		preferences.apply_defocus = false;
		preferences.split_defocus = false;
	}
	bool const growth = scale && preferences.scale_border;
	preferences.scale_border = preferences.scale_shadow = preferences.scale_blur = growth;
	return {.translation = translation, .can_stabilize = position_or_similarity, .can_defocus = position_or_similarity, .can_scale_effects = scale,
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
	history.EraseIf([&](Edit const& edit) { return !order.contains(edit.id); });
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
	if (line.layout || line.binding_frame)
		history.Record({.id = line.id, .action = Action::Layout, .layout = line.layout, .binding_frame = line.binding_frame});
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
	if (error == PerspectiveQuadEditError::None) {
		drag_context = context;
		snapped = false;
	}
	return error;
}

std::optional<Vec2> PlaneEditSession::SnapPoint() const {
	return snapped && quad_editor.IsGestureActive() ? quad_editor.SelectedPoint() : std::nullopt;
}

bool PlaneEditSession::TrySnap(SnapFrame const& frame) {
	auto const& image = frame.image;
	if (frame.frame != drag_context.frame || image.data == nullptr || frame.width <= 0 || frame.height <= 0 || image.width <= 0 || image.height <= 0) {
		return false;
	}
	double const sx = image.width / frame.width;
	double const sy = image.height / frame.height;
	auto candidate = *quad_editor.Target();
	auto pixel = [&](size_t i) {
		return video_analysis::ImagePoint{.x = candidate[i].x * sx, .y = candidate[i].y * sy};
	};
	auto convert = [&](video_analysis::ImagePoint p) { return Vec2{.x = p.x / sx, .y = p.y / sy}; };
	if (auto corner = quad_editor.ActiveCorner()) {
		auto const i = *corner;
		auto hit = FindLocalCorner(image, pixel(i), pixel((i + 3) % 4), pixel((i + 1) % 4));
		if (!hit || hit->confidence < .75) {
			return false;
		}
		candidate[i] = convert(hit->point);
	}
	else if (auto edge = quad_editor.ActiveEdge()) {
		auto const [first, second] = *edge;
		auto hit = FindLocalEdge(image, pixel(first), pixel(second));
		if (!hit || hit->confidence < .75) {
			return false;
		}
		candidate[first] = convert(hit->first);
		candidate[second] = convert(hit->second);
	}
	else {
		return false;
	}
	return quad_editor.RefineGesture(candidate);
}

PerspectiveQuadEditError PlaneEditSession::UpdateDrag(GestureContext context, Vec2 point,
	PerspectiveQuadGestureModifiers modifiers, SnapFrame const& frame) {
	if (!DragMatches(context)) {
		return PerspectiveQuadEditError::NoGesture;
	}
	auto const error = quad_editor.UpdateGesture(point, modifiers);
	// A stationary Ctrl-click requests one snap. Ctrl-drag still mirrors the opposite handle.
	snapped = error == PerspectiveQuadEditError::None && !modifiers.axis_locked
		&& (modifiers.symmetric ? !quad_editor.GestureChanged() : quad_editor.GestureChanged()) && TrySnap(frame);
	return error;
}

std::optional<Quad> PlaneEditSession::FinishTrackedDrag(GestureContext context, Vec2 point,
	PerspectiveQuadGestureModifiers modifiers, SnapFrame const& frame) {
	if (!quad_editor.IsProjectedGesture()) return {};
	std::optional<Quad> candidate;
	if (UpdateDrag(context, point, modifiers, frame) == PerspectiveQuadEditError::None && quad_editor.GestureChanged()) {
		candidate = quad_editor.Target();
	}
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
std::optional<TrackTransform> PoseAt(PlaneEditSession::Line const& line, MotionTrackSnapshot const& track, int frame, SimilarityChannels channels) {
	if (!line.reference || frame < line.reference->frames.first || frame > line.reference->frames.last) return {};
	auto const *sample = FindSample(track.samples, frame);
	if ((sample == nullptr || sample->status != TrackStatus::Ok) && frame >= track.direction_domain.first && frame <= track.direction_domain.last) {
		sample = ResolveCoverage(track.samples, track.direction_domain, {.first = frame, .last = frame}, true).front();
	}
	if (!sample) return {};
	return RelativeStorageTransform(*sample, {.valid = true, .center_x = track.origin_center_x, .center_y = track.origin_center_y}, track.model, channels);
}
}

bool PlaneEditSession::BindFrame(size_t index, MotionTrackSnapshot const& track, int frame, SimilarityChannels channels) {
	auto pose = PoseAt(lines.at(index), track, frame, channels);
	if (!pose) return false;
	auto inverse = Matrix3(pose->matrix).Inverse();
	if (!inverse) return false;
	SetLayout(index, {.matrix = inverse->Values()}, frame);
	return true;
}

void PlaneEditSession::SetLayout(size_t index, TrackTransform layout, std::optional<int> binding_frame) {
	auto& line = lines.at(index);
	if (line.layout && line.layout->matrix == layout.matrix && line.binding_frame == binding_frame) return;
	history.Record({.id = line.id, .action = Action::Layout, .layout = line.layout, .binding_frame = line.binding_frame});
	line.layout = layout;
	line.binding_frame = binding_frame;
}

void PlaneEditSession::SetRepair(size_t index, RepairKeys keys) {
	auto& line = lines.at(index);
	Edit edit{.id = line.id, .action = Action::Repair};
	for (auto const& [frame, prior] : line.repairs) {
		auto it = keys.find(frame);
		if (it == keys.end() || !std::ranges::equal(prior, it->second, [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; }))
			edit.keys.emplace(frame, prior);
	}
	for (auto const& [frame, value] : keys)
		if (!line.repairs.contains(frame)) edit.keys.emplace(frame, std::nullopt);
	if (edit.keys.empty()) return;
	history.Record(std::move(edit));
	line.repairs = std::move(keys);
}

void PlaneEditSession::Exchange(Edit& edit) {
	auto line = std::ranges::find(lines, edit.id, &Line::id);
	if (line == lines.end()) throw std::logic_error("Edit lost its plane binding");
	if (edit.action == Action::Layout) {
		line->layout.swap(edit.layout);
		line->binding_frame.swap(edit.binding_frame);
		return;
	}
	for (auto& [frame, value] : edit.keys) {
		auto old = line->repairs.extract(frame);
		if (value) line->repairs.emplace(frame, *value);
		value = old.empty() ? std::nullopt : std::optional{old.mapped()};
	}
}

PlaneEditSession::Edit const *PlaneEditSession::LastRepair() const {
	// Each selective undo cancels the nearest preceding unmatched repair.
	int skipped = 0;
	for (auto const& edit : history.Applied() | std::views::reverse) {
		if (edit.action == Action::UndoRepair) ++skipped;
		if (edit.action != Action::Repair) continue;
		if (!skipped) return &edit;
		--skipped;
	}
	return nullptr;
}

bool PlaneEditSession::UndoRepair() {
	auto const *last = LastRepair();
	if (!last) return false;
	auto inverse = *last;
	inverse.action = Action::UndoRepair;
	Exchange(inverse);
	history.Record(std::move(inverse));
	return true;
}

bool PlaneEditSession::StepHistory(bool forward) {
	return history.StepWith(forward, [this](Edit& edit) {
		Exchange(edit);
		return std::move(edit);
	});
}

void PlaneEditSession::ForgetLineHistory(int id) {
	history.EraseIf([id](Edit const& edit) { return edit.id == id; });
}

std::optional<Quad> PlaneEditSession::TargetAt(size_t index, MotionTrackSnapshot const& track, int frame, agi::vfr::Framerate const& fps, bool include_repair, SimilarityChannels channels) const {
	auto const& line = lines.at(index);
	auto pose = PoseAt(line, track, frame, channels);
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
	auto const current = TargetAt(index, track, frame, input.timecodes, true, input.options.channels);
	auto const pose = PoseAt(lines.at(index), track, frame, input.options.channels);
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
	bool const single = interval->first == frame && interval->last == frame;
	if (!single) {
		for (int cut : cuts)
			if (cut > interval->first && cut <= interval->last) return EditResult::SceneBoundary;
		if (frame <= interval->first || frame >= interval->last) return EditResult::OutsideAnchors;
		for (int i = interval->first; i <= interval->last; ++i) {
			auto const *sample = FindSample(track.samples, i);
			if (sample == nullptr || sample->status != TrackStatus::Ok || !TargetAt(index, track, i, input.timecodes, true, input.options.channels)) {
				return EditResult::Gap;
			}
		}
	}
	// Freeze the existing curve at both boundaries before changing any key.
	// For a single frame even an adjacent, previously edited frame must stay put.
	auto const& previous = lines.at(index).repairs;
	auto keys = previous;
	int const first = single ? std::max(0, frame - 1) : interval->first;
	int const last = single ? std::min(input.video_frame_count - 1, frame + 1) : interval->last;
	for (int anchor : {first, last})
		keys[anchor] = RepairOffset(previous, anchor, input.timecodes);
	auto delta = RepairOffset(previous, frame, input.timecodes);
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

void PlaneEditSession::FillEdits(ApplyPlanInput& input, std::vector<int> const& ids) const {
	if (!std::ranges::equal(lines, ids, {}, &Line::id))
		throw std::logic_error("Plane edits do not match the captured target order");
	input.layouts.clear();
	input.repairs.clear();
	for (size_t i = 0; i < lines.size(); ++i) {
		auto const& line = lines[i];
		if (line.layout) input.layouts.emplace(i, *line.layout);
		if (!line.repairs.empty()) input.repairs.emplace(i, line.repairs);
	}
}
}
