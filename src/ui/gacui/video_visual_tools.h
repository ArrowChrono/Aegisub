#pragma once

#include "visual_edit_controller.h"
#include "visual_tool_presentation.h"
#include "visual_tool_shear_shared.h"

#include <libaegisub/signal.h>

#include <cstdint>
#include <array>
#include <chrono>
#include <memory>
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
							 VectorClip };
inline constexpr std::array VideoVisualToolbarModes{
	VideoVisualTool::Cross, VideoVisualTool::Drag, VideoVisualTool::RectClip,
	VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale,
	VideoVisualTool::Shear, VideoVisualTool::VectorClip};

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

	public:
	VideoVisualTools(VideoWindow& video, SubtitleDocument& document);
	~VideoVisualTools();
	void SetMode(VideoVisualTool value);
	void RefreshToolbar();
	[[nodiscard]] VideoVisualTool GetMode() const { return mode; }
	[[nodiscard]] bool IsSelectionUpdate() const { return own_selection; }
	[[nodiscard]] bool IsPresentationPending() const { return presentation.IsActive() || pending_discrete.has_value() || (mode == VideoVisualTool::VectorClip && awaiting_draw); }
	[[nodiscard]] VideoVisualInteractionSnapshot DebugInteractionSnapshot() const noexcept;
	void Pointer(visual_edit::PointerPhase phase, vl::presentation::compositions::GuiMouseEventArgs& args);
	void Leave();
	void ToggleMove();
	[[nodiscard]] bool CanNudge() const;
	void Nudge(Vector2D direction, bool large);
	[[nodiscard]] bool CanNormalizeScale(visual_tool_scale_policy::Axis axis) const;
	void NormalizeScale(visual_tool_scale_policy::Axis axis);
	[[nodiscard]] bool CanResetShear(visual_shear::Axis axis) const;
	void ResetShear(visual_shear::Axis axis);
	[[nodiscard]] bool CanSetVectorClipMode(visual_vector_clip::Mode value) const;
	void SetVectorClipMode(visual_vector_clip::Mode value);
	[[nodiscard]] visual_vector_clip::Mode GetVectorClipMode() const;
	void Finish();
	void InvalidateViewport();
	void SourceChanged();
	void HostDestroying();
	void PresentationFailed();
	void Present(VideoRenderPacket const& packet);
};
}
