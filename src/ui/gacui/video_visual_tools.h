#pragma once

#include "visual_edit_controller.h"
#include "visual_geometry_link.h"
#include "visual_tool_presentation.h"
#include "visual_tool_shear_shared.h"
#include "video_measure.h"
#include "video_motion_track.h"

#include <libaegisub/signal.h>

#include <cstdint>
#include <array>
#include <chrono>
#include <memory>
#include <map>
#include <string_view>
#include <variant>
#include <vector>

class UiTimer;
struct AssFileCommitDetails;
struct VideoRenderPacket;

namespace vl::presentation::compositions {
struct GuiMouseEventArgs;
}

namespace aegisub::gacui {

class VideoWindow;
class SubtitleDocument;
enum class VideoVisualTool { None,
							 Drag,
							 RectClip,
							 RotateZ,
							 RotateXY,
							 Scale,
							 Cross,
							 Shear,
							 VectorClip,
							 Measure,
							 MotionTrack };
inline constexpr std::array VideoVisualToolbarModes{
	VideoVisualTool::Cross, VideoVisualTool::Drag, VideoVisualTool::RectClip,
	VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale,
	VideoVisualTool::Shear, VideoVisualTool::VectorClip, VideoVisualTool::Measure};

struct VideoVisualInteractionSnapshot {
	bool controller_interacting = false;
	bool captured = false;
	std::uint64_t interaction_id = 0;
};

class VideoVisualTools final {
	using DiscreteCommand = std::variant<visual_tool_scale_policy::Axis, visual_shear::Axis, visual_vector_clip::Mode>;

	VideoWindow& video;
	SubtitleDocument& document;
	VideoVisualTool mode = VideoVisualTool::None;
	std::unique_ptr<visual_edit::Controller> controller;
	VideoMeasure measure;
	VideoMotionTrack motion_track;
	std::unique_ptr<UiTimer> timer;
	std::vector<agi::signal::Connection> connections;
	std::vector<int> line_ids;
	VisualToolPresentation presentation;
	visual_edit::Viewport viewport;
	std::optional<visual_edit::PointerInput> cross_hover;
	std::optional<visual_vector_clip::Mode> vector_mode;
	int frame_number = -1;
	std::shared_ptr<const VisualToolRenderSnapshot> displayed;
	std::shared_ptr<const VisualToolRenderSnapshot> pending;
	bool awaiting_draw = false;
	std::uint64_t pending_final = 0;
	std::uint64_t next_interaction = 0;
	std::uint64_t revision = 0;
	std::uint64_t generation = 0;
	std::uint64_t guide_generation = 0;
	bool own_change = false;
	bool own_selection = false;
	bool preview = false;
	bool dirty = false;
	bool captured = false;
	bool synchronizing = false;
	bool presentation_failed = false;
	bool nudging = false;
	bool nudge_final_pending = false;
	std::chrono::steady_clock::time_point nudge_deadline;
	std::string command_description;
	std::optional<DiscreteCommand> pending_discrete;
	bool geometry_linking = false;
	std::map<int, visual_geometry::Snapshot> geometry_sources;
	std::optional<Vector2D> geometry_pointer_start;
	bool geometry_restore_source = false;
	std::string geometry_error;

	[[nodiscard]] bool UsesGeometryLinking() const;
	void CaptureGeometrySources();
	void ClearGeometrySources(bool clear_error = true);
	[[nodiscard]] visual_edit::OverridePlanner GeometryPlanner();
	std::optional<std::vector<VisualTextEdit>> PlanGeometry(std::span<visual_edit::OverrideEdit const> edits);
	void ReportGeometryError();
	void Synchronize();
	void SelectionChanged();
	void DocumentChanged(AssFileCommitDetails const& details);
	void ApplyResult(visual_edit::Result const& result);
	void Begin();
	void SubmitPreview();
	void Publish(std::shared_ptr<const VisualToolRenderSnapshot> snapshot);
	void Tick(bool submit = true, bool check_capture = true);
	void Schedule();
	void ReleaseCapture();
	[[nodiscard]] bool CanEdit() const;
	[[nodiscard]] bool CanCommand() const;
	[[nodiscard]] bool CanDiscreteCommand(DiscreteCommand const& command) const;
	void ExecuteDiscreteCommand(DiscreteCommand const& command);
	[[nodiscard]] visual_edit::Viewport CurrentViewport() const;
	[[nodiscard]] visual_edit::Frame CurrentFrame(int frame) const;
	[[nodiscard]] std::shared_ptr<const VisualToolRenderSnapshot> CaptureSnapshot() const;
	[[nodiscard]] std::shared_ptr<const VisualToolRenderSnapshot> CaptureMotionTrackSnapshot() const;
	void PointerMotionTrack(visual_edit::PointerPhase phase, vl::presentation::compositions::GuiMouseEventArgs& args);
	void RebindMeasure(bool preserve_target, bool accept_current = false);
	[[nodiscard]] bool CanMeasureCommand(bool allow_interaction = false) const;

	public:
	VideoVisualTools(VideoWindow& video, SubtitleDocument& document);
	~VideoVisualTools();
	void SetMode(VideoVisualTool value);
	void RefreshToolbar();
	void RefreshMotionTrackOverlay();
	[[nodiscard]] VideoVisualTool GetMode() const { return mode; }
	[[nodiscard]] bool IsSelectionUpdate() const { return own_selection; }
	[[nodiscard]] bool IsPresentationPending() const { return presentation.IsActive() || pending_discrete.has_value() || ((mode == VideoVisualTool::VectorClip || mode == VideoVisualTool::Measure || mode == VideoVisualTool::MotionTrack) && awaiting_draw); }
	[[nodiscard]] VideoVisualInteractionSnapshot DebugInteractionSnapshot() const noexcept;
	void Pointer(visual_edit::PointerPhase phase, vl::presentation::compositions::GuiMouseEventArgs& args);
	void Enter();
	void Leave();
	void ToggleMove();
	[[nodiscard]] bool CanToggleGeometryLinking() const;
	void ToggleGeometryLinking();
	[[nodiscard]] bool GeometryLinkingEnabled() const { return geometry_linking; }
	[[nodiscard]] std::string_view GeometryLinkingError() const { return geometry_error; }
	[[nodiscard]] bool CanNudge() const;
	void Nudge(Vector2D direction, bool large);
	[[nodiscard]] bool CanNormalizeScale(visual_tool_scale_policy::Axis axis) const;
	void NormalizeScale(visual_tool_scale_policy::Axis axis);
	[[nodiscard]] bool CanResetShear(visual_shear::Axis axis) const;
	void ResetShear(visual_shear::Axis axis);
	[[nodiscard]] bool CanSetVectorClipMode(visual_vector_clip::Mode value) const;
	void SetVectorClipMode(visual_vector_clip::Mode value);
	[[nodiscard]] visual_vector_clip::Mode GetVectorClipMode() const;
	[[nodiscard]] bool CanSetMeasureMode(MeasureMode value) const;
	void SetMeasureMode(MeasureMode value);
	[[nodiscard]] MeasureMode GetMeasureMode() const { return measure.Mode(); }
	[[nodiscard]] bool CanMeasureAction(MeasureAction action) const;
	void ExecuteMeasureAction(MeasureAction action);
	[[nodiscard]] bool MeasureActionChecked(MeasureAction action) const { return measure.ActionChecked(action); }
	[[nodiscard]] VideoMeasureSnapshot MeasureSnapshot() const { return measure.Snapshot(); }
	[[nodiscard]] VisualGuideSnapshot GuideSnapshot() const { return measure.GuideSnapshot(); }
	bool CancelMeasureInteraction();
	void Finish();
	void InvalidateViewport();
	void SourceChanged(bool reset_guides = false);
	void HostDestroying();
	void PresentationFailed();
	void Present(VideoRenderPacket const& packet);
};
}
