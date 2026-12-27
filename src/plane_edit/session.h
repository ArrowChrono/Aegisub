#pragma once

#include "../editing/draft_history.h"
#include "../geometry/perspective_quad_edit_state.h"
#include "../motion_track/session.h"
#include "../video_analysis/frame.h"

#include <cstdint>
#include <optional>
#include <span>

namespace aegisub::plane_edit {
enum class EditResult : std::uint8_t { Ready,
									   Unavailable,
									   InvalidOutline,
									   SceneBoundary,
									   OutsideAnchors,
									   Gap };

struct TrackingSettings {
	bool translation;
	bool can_stabilize;
	bool can_defocus;
	bool can_scale_effects;
	bool template_refresh;
	motion_track::ApplyPlanOptions apply;
};

// Filter a copy so changing model or output mode never erases the user's preferences.
[[nodiscard]] TrackingSettings ResolveTrackingSettings(motion_track::TrackModel model,
	motion_track::ApplyPlanOptions preferences, bool template_refresh);

class PlaneEditSession {
	public:
	struct GestureContext {
		int line_id;
		int frame;
		std::optional<std::uint64_t> generation;
		bool operator==(GestureContext const&) const = default;
	};
	// The caller owns the presented pixels for one synchronous drag update.
	struct SnapFrame {
		int frame = -1;
		video_analysis::BgraView image;
		double width = 0, height = 0; // coordinate space of the edited quad
	};
	struct Measurement {
		perspective::Quad outline;
		motion_track::FrameInterval frames;
	};
	struct Draft {
		int frame;
		perspective::Quad target;
	};
	struct Line {
		int id;
		std::optional<Measurement> reference;
		std::optional<motion_track::TrackTransform> layout;
		std::optional<int> binding_frame;
		motion_track::RepairKeys repairs;
		std::optional<Draft> rejected;
	};

	private:
	enum class Action : std::uint8_t { Layout, Repair, UndoRepair };
	struct Edit {
		int id;
		Action action;
		std::optional<motion_track::TrackTransform> layout;
		std::optional<int> binding_frame;
		std::map<int, std::optional<perspective::Quad>> keys;
	};
	std::vector<Line> lines;
	editing::DraftHistory<Edit> history;
	void Exchange(Edit& edit);
	[[nodiscard]] Edit const *LastRepair() const;
	// The accepted layout and repairs stay on the line throughout a temporary edit.
	std::optional<int> temporary_line;
	perspective::PerspectiveQuadEditState quad_editor;
	GestureContext drag_context{};
	bool snapped = false;
	bool TrySnap(SnapFrame const& frame);

	public:
	// Ordinals correspond to the original targets, never to the split output events.
	void Bind(std::vector<int> const& ids);
	[[nodiscard]] Line const& At(size_t index) const { return lines.at(index); }
	[[nodiscard]] std::vector<Line> const& Lines() const { return lines; }
	[[nodiscard]] bool HasOutline() const;
	[[nodiscard]] bool HasRejected() const;
	void Reject(size_t index, Draft draft) { lines.at(index).rejected = draft; }
	bool DiscardDraft(size_t index);
	void ResetLayout(size_t index);
	[[nodiscard]] bool CanWriteStatic(int id) const;
	[[nodiscard]] bool BeginTemporary(size_t index);
	void EndTemporary();
	[[nodiscard]] std::optional<int> TemporaryLine() const { return temporary_line; }
	[[nodiscard]] perspective::PerspectiveQuadEditState& QuadEditor() { return quad_editor; }
	[[nodiscard]] perspective::PerspectiveQuadEditState const& QuadEditor() const { return quad_editor; }
	[[nodiscard]] perspective::PerspectiveQuadEditError BeginDrag(GestureContext context, perspective::PerspectiveQuadHandle handle,
		perspective::Vec2 point, std::optional<perspective::Quad> const& projected = {});
	[[nodiscard]] bool DragMatches(GestureContext context) const { return quad_editor.IsGestureActive() && drag_context == context; }
	[[nodiscard]] std::optional<perspective::Vec2> SnapPoint() const;
	[[nodiscard]] perspective::PerspectiveQuadEditError UpdateDrag(GestureContext context, perspective::Vec2 point,
		perspective::PerspectiveQuadGestureModifiers modifiers, SnapFrame const& frame);
	[[nodiscard]] std::optional<perspective::Quad> FinishTrackedDrag(GestureContext context, perspective::Vec2 point,
		perspective::PerspectiveQuadGestureModifiers modifiers, SnapFrame const& frame);
	void InvalidateMeasurement(size_t index) { lines.at(index).reference.reset(); }
	void Measure(size_t index, perspective::Quad const& outline, motion_track::FrameInterval frames, bool fit);
	bool BindFrame(size_t index, motion_track::MotionTrackSnapshot const& track, int frame, motion_track::SimilarityChannels channels = {});
	void SetLayout(size_t index, motion_track::TrackTransform layout, std::optional<int> binding_frame);
	void SetRepair(size_t index, motion_track::RepairKeys keys);
	[[nodiscard]] bool CanUndoRepair() const { return LastRepair() != nullptr; }
	[[nodiscard]] bool CanStepHistory(bool forward) const { return history.CanStep(forward); }
	bool StepHistory(bool forward);
	void ClearHistory() { history.Clear(); }
	void ForgetLineHistory(int id);
	bool UndoRepair();
	[[nodiscard]] std::optional<perspective::Quad> TargetAt(size_t index, motion_track::MotionTrackSnapshot const& track, int frame, agi::vfr::Framerate const& fps, bool include_repair = true, motion_track::SimilarityChannels channels = {}) const;
	// Stage only the candidate. The host accepts it after checking the output plan.
	// No interval edits the whole line. A singleton edits only that frame.
	// Longer intervals interpolate between fixed endpoints and existing keys.
	[[nodiscard]] EditResult StageEdit(motion_track::ApplyPlanInput& input, size_t index,
									   motion_track::MotionTrackSnapshot const& track, int frame, perspective::Quad const& target,
									   std::optional<motion_track::FrameInterval> interval, std::span<int const> cuts) const;
	void FillEdits(motion_track::ApplyPlanInput& input, std::vector<int> const& ids) const;
};
}
