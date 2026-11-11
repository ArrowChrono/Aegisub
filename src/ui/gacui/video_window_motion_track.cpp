#include "video_window.h"

#include "composited_video_surface.h"
#include "motion_track_dialog.h"
#include "subtitle_document.h"

namespace aegisub::gacui {

void VideoWindow::InitializeMotionTrack(SubtitleDocument& document) {
	if (motion_track_dialog)
		return;
	motion_track_activation.Activate();
	auto const lifetime = motion_track_activation.GetLifetime();
	motion_track_dialog = std::make_unique<MotionTrackDialog>(
		document, *session, files, nullptr,
		MotionTrackDialogCallbacks{
			.presented_frame = [this, lifetime]() -> std::optional<int> {
				if (lifetime.expired())
					return {};
				auto const& state = Snapshot();
				auto const drawn = surface->DebugSnapshot();
				if (!state.loaded || state.opening || !state.source_generation ||
					!IsCurrentFrameDrawn() || !state.accepted_frame_version ||
					drawn.drawn_frame_version != state.accepted_frame_version)
					return {};
				return drawn.drawn_frame_number;
			},
			.stop_playback = [this, lifetime] {
				if (!lifetime.expired() && on_stop)
					on_stop(); },
			.overlay_changed = [this, lifetime] {
				if (lifetime.expired())
					return;
				if (visual_tools) {
					visual_tools->RefreshMotionTrackOverlay();
					visual_tools->RefreshToolbar();
				}
				if (on_state_changed)
					on_state_changed(); },
			.ensure_overlay = [this, lifetime] {
				if (!lifetime.expired())
					SetVisualTool(VideoVisualTool::MotionTrack); },
			.reset_overlay = [this, lifetime] {
				if (!lifetime.expired() && GetVisualTool() == VideoVisualTool::MotionTrack)
					SetVisualTool(VideoVisualTool::Cross); },
			.report_error = [this, lifetime](std::exception_ptr const& error) {
				if (!lifetime.expired() && report_error)
					report_error(error); }});
}

bool VideoWindow::CanShowMotionTrack() const {
	auto const& state = Snapshot();
	return motion_track_dialog && CanSetVisualTool() && state.subtitles_ready &&
		   !state.motion_track_pending && !IsDialogOpen() && !color_pick && !pan_drag_position;
}

void VideoWindow::ShowMotionTrack() {
	if (!CanShowMotionTrack())
		return;
	FinishVisualInteraction();
	if (on_stop)
		on_stop();
	motion_track_dialog->Show(*window);
	if (on_state_changed)
		on_state_changed();
}

void VideoWindow::RefreshMotionTrack() {
	if (!motion_track_dialog)
		return;
	motion_track_dialog->SynchronizePresentedFrame();
}

void VideoWindow::InvalidateMotionTrack() {
	if (!motion_track_dialog)
		return;
	if (GetVisualTool() == VideoVisualTool::MotionTrack)
		FinishVisualInteraction();
	motion_track_dialog->InvalidateSource();
}

}
