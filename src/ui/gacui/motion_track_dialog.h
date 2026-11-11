#pragma once

#include "motion_track_workflow.h"
#include "visual_tool_motion_track_shared.h"

#include <GacUI.h>

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace agi {
class FileDialogService;
class InteractionSink;
}

namespace aegisub::gacui {
class SceneChangeProgressDialog;
class SubtitleDocument;
class VideoSession;

struct MotionTrackDialogCallbacks {
	std::function<std::optional<int>()> presented_frame;
	std::function<void()> stop_playback;
	std::function<void()> overlay_changed;
	std::function<void()> ensure_overlay;
	std::function<void()> reset_overlay;
	std::function<void(std::exception_ptr)> report_error;
};

struct MotionTrackDialogSnapshot {
	std::uint64_t job_id = 0;
	std::uint64_t source_generation = 0;
	std::uint64_t timing_revision = 0;
	std::uint64_t target_identity = 0;
	std::uint64_t completion_count = 0;
	int done = 0;
	int total = 0;
	bool terminal = true;
	bool continued = false;
	bool cancelling = false;
	bool busy = false;
	bool closing = false;
};

class MotionTrackDialog final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	MotionTrackDialog(SubtitleDocument& document, VideoSession& session,
					  std::shared_ptr<agi::FileDialogService> files,
					  std::shared_ptr<agi::InteractionSink> interactions,
					  MotionTrackDialogCallbacks callbacks);
	~MotionTrackDialog();
	MotionTrackDialog(MotionTrackDialog const&) = delete;
	MotionTrackDialog& operator=(MotionTrackDialog const&) = delete;

	void Show(vl::presentation::controls::GuiWindow& owner);
	void RebindOwner(vl::presentation::controls::GuiWindow& owner);
	void Close();
	void InvalidateSource();
	void SynchronizePresentedFrame();
	[[nodiscard]] bool IsOpen() const;
	[[nodiscard]] bool IsBusy() const;
	[[nodiscard]] bool IsModal() const;
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const;
	[[nodiscard]] SceneChangeProgressDialog *GetProgressDialog() const;
	[[nodiscard]] MotionTrackDialogSnapshot DebugSnapshot() const;
	[[nodiscard]] motion_track::RoiRect OverlayRoi() const;
	[[nodiscard]] motion_track::RoiRideAnchor OverlayRoiAnchor() const;
	void SetOverlayRoi(motion_track::RoiRect roi, bool reanchor = true);
	[[nodiscard]] std::shared_ptr<const motion_track::MotionTrackSnapshot> CaptureForOverlay() const;
	[[nodiscard]] std::shared_ptr<const visual_motion_track::PlanPreviewData> CapturePlanPreview() const;
};
}
