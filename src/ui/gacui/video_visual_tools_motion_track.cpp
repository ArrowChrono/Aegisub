#include "video_visual_tools.h"

#include "composited_video_surface.h"
#include "localization.h"
#include "motion_track_dialog.h"
#include "options.h"
#include "video_window.h"

#include <libaegisub/scope_exit.h>

#include <stdexcept>

namespace aegisub::gacui {

std::shared_ptr<const VisualToolRenderSnapshot> VideoVisualTools::CaptureMotionTrackSnapshot() const {
	auto const *dialog = video.GetMotionTrackDialog();
	if (!dialog || !dialog->IsOpen())
		return {};
	auto const& state = video.Snapshot();
	return motion_track.Capture(
		presentation.Context(),
		{.identity = {.source_id = state.source_generation, .generation = state.timing_revision, .frame = frame_number},
		 .viewport = {.origin = viewport.video_position, .extent = viewport.video_size, .storage_width = state.width, .storage_height = state.height},
		 .roi = dialog->OverlayRoi(),
		 .anchor = dialog->OverlayRoiAnchor(),
		 .track = dialog->CaptureForOverlay(),
		 .plan = dialog->CapturePlanPreview()},
		{.primary = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor(),
		 .secondary = OPT_GET("Colour/Visual Tools/Lines Secondary")->GetColor()});
}

void VideoVisualTools::RefreshMotionTrackOverlay() {
	if (mode == VideoVisualTool::MotionTrack && !presentation_failed)
		Publish(CaptureSnapshot());
	RefreshToolbar();
}

void VideoVisualTools::PointerMotionTrack(visual_edit::PointerPhase phase,
										  vl::presentation::compositions::GuiMouseEventArgs& args) {
	auto *dialog = video.GetMotionTrackDialog();
	auto const& state = video.Snapshot();
	if (presentation_failed || !dialog || !dialog->IsOpen() || dialog->IsBusy() ||
		!state.loaded || state.opening || video.playback_active || video.IsDialogOpen() || !CanEdit())
		return;
	Tick(false, phase != visual_edit::PointerPhase::Release);
	auto const drawn = video.surface->DebugSnapshot();
	if (phase == visual_edit::PointerPhase::Press &&
		(awaiting_draw || captured || !video.IsCurrentFrameDrawn() ||
		 drawn.drawn_visual_tool_snapshot != displayed || !VideoMeasure::ActiveOverlayVisible(displayed.get())))
		return;
	if (phase == visual_edit::PointerPhase::DoubleClick)
		return;
	bool const was_interacting = motion_track.IsInteracting();
	auto const result = motion_track.Pointer(phase, {static_cast<float>(args.x), static_cast<float>(args.y)},
											 VideoMeasure::Unwrap(displayed.get()));
	if (!result.handled)
		return;
	if (!was_interacting && motion_track.IsInteracting()) {
		auto rollback = agi::make_scope_exit([this] { motion_track.Finish(); });
		auto *native = video.window->GetNativeWindow();
		if (!native || !native->RequireCapture())
			throw std::runtime_error(_("Could not capture visual tool pointer input"));
		captured = true;
		rollback.release();
	}
	if (!motion_track.IsInteracting())
		ReleaseCapture();
	if (result.edit)
		dialog->SetOverlayRoi(result.edit->roi, result.edit->reanchor);
	else
		Publish(CaptureSnapshot());
	RefreshToolbar();
	args.handled = true;
}

}
