#pragma once

#include "color_pick_result.h"
#include "native_bitmaps.h"
#include "video_color_zoom.h"
#include "video_measure.h"
#include "video_session.h"
#include "video_visual_tools.h"

#include <GacUI.h>
#include <libaegisub/signal.h>

#include <array>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <string_view>

namespace aegisub::gacui {

class SubtitleDocument;
class SingleChoiceDialog;
class SceneChangeProgressDialog;
class VideoJumpDialog;
class VideoBlankCursor;
class CompositedVideoSurface;
struct CompositedVideoSurfaceSnapshot;
struct CompositedVideoDeliveryEvent;
class ResizeRepaint;
class VideoContextMenu;
class VideoSliderKeyframes;
struct VideoSliderKeyframesSnapshot;
class VideoDetailsDialog;
class DummyVideoDialog;
class MotionTrackDialog;
class VideoAspectDialog;
enum class VideoAspectMode { Default, Fullscreen, Widescreen, Cinematic, Custom };
struct CompositedVideoFrameImage;

class VideoScrollContainer final : public vl::presentation::controls::GuiScrollContainer {
	vl::presentation::Size canvas_minimum;
	vl::presentation::controls::GuiCustomControl *canvas = nullptr;

	vl::presentation::Size QueryFullSize() override;
	void UpdateView(vl::presentation::Rect view_bounds) override;

	public:
	VideoScrollContainer();
	[[nodiscard]] vl::presentation::controls::GuiCustomControl *GetCanvas() const { return canvas; }
	void SetCanvasMinimum(vl::presentation::Size size);
};

enum class VideoAction { Open,
						 Previous,
						 Next,
						 Close,
						 CancelOpen,
						 ChooseTrack,
						 Play,
						 PlayLine,
						 Stop };

struct VideoPanelView {
	vl::presentation::controls::GuiCustomControl *content = nullptr;
	vl::presentation::controls::GuiButton *play = nullptr, *play_line = nullptr, *stop = nullptr;
	vl::presentation::controls::GuiSelectableButton *autoscroll = nullptr, *secondary_subtitles = nullptr;
	vl::presentation::controls::GuiScroll *seek = nullptr;
	vl::presentation::controls::GuiButton *frame_up = nullptr, *frame_down = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *frame_number = nullptr, *frame_time = nullptr, *relative_time = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *zoom = nullptr;
	vl::presentation::controls::GuiTextList *zoom_items = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *zoom_editor = nullptr;
	vl::presentation::controls::GuiCustomControl *display = nullptr;
	VideoScrollContainer *image_scroll = nullptr;
	std::array<vl::presentation::controls::GuiSelectableButton *, 9> visual_tools{};
	vl::presentation::controls::GuiSelectableButton *visual_move = nullptr;
	std::array<vl::presentation::controls::GuiSelectableButton *, 2> visual_normalize{};
	std::array<vl::presentation::elements::GuiImageFrameElement *, 12> visual_images{};
	std::array<vl::presentation::controls::GuiLabel *, 12> visual_labels{};
	vl::presentation::controls::GuiSelectableButton *motion_track = nullptr;
	vl::presentation::elements::GuiImageFrameElement *motion_track_image = nullptr;
	vl::presentation::controls::GuiLabel *motion_track_label = nullptr;
	vl::presentation::controls::GuiSelectableButton *geometry_linking = nullptr;
	vl::presentation::elements::GuiImageFrameElement *geometry_linking_image = nullptr;
	vl::presentation::controls::GuiLabel *geometry_linking_label = nullptr;
	vl::presentation::controls::GuiCustomControl *visual_vector_toolbar = nullptr;
	std::array<vl::presentation::controls::GuiSelectableButton *, 9> visual_vector_modes{};
	std::array<vl::presentation::elements::GuiImageFrameElement *, 9> visual_vector_images{};
	std::array<vl::presentation::controls::GuiLabel *, 9> visual_vector_labels{};
	vl::presentation::controls::GuiCustomControl *visual_measure_toolbar = nullptr;
	std::array<vl::presentation::controls::GuiSelectableButton *, 2> visual_measure_modes{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 7> visual_measure_actions{};
	std::array<vl::presentation::elements::GuiImageFrameElement *, 9> visual_measure_images{};
	std::array<vl::presentation::controls::GuiLabel *, 9> visual_measure_labels{};
	std::array<vl::presentation::controls::GuiButton *, 9> buttons{};
	std::array<vl::presentation::elements::GuiImageFrameElement *, 5> images{};
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr, *activity = nullptr, *transport_status = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiTextList *provider_items = nullptr;
};

// The window owns controls; this adapter owns the session and graphics resources.
// Destroy it while AppRuntime dispatch and the GuiWindow are still alive.
class VideoWindow {
	friend class VideoVisualTools;
	std::unique_ptr<VideoVisualTools> visual_tools;
	class DpiListener;
	std::unique_ptr<DpiListener> dpi_listener;
	vl::presentation::controls::GuiWindow *window;
	vl::presentation::controls::GuiControl& container;
	bool manages_title;
	bool compact_layout;
	VideoPanelView panel;
	struct ToolbarBitmap {
		vl::presentation::controls::GuiControl *button;
		vl::presentation::elements::GuiImageFrameElement *image;
		NativeBitmapFrames frames;
	};
	std::vector<ToolbarBitmap> toolbar_bitmaps;
	agi::signal::Connection toolbar_icon_size_connection;
	agi::signal::Connection scale_connection;
	agi::signal::Connection autoscroll_connection;
	std::function<std::optional<std::pair<int, int>>()> active_line_range;
	int last_displayed_frame = -1;
	double zoom_value = 1.0;
	bool updating_zoom = false;
	bool detached_viewport = false;
	double docked_zoom = 1.0;
	std::function<void()> on_viewport_size_changed;
	std::shared_ptr<agi::FileDialogService> files;
	std::function<agi::fs::path()> script_path;
	std::function<void(std::exception_ptr)> report_error;
	std::function<bool()> visual_edit_allowed;
	std::function<void(bool)> visual_edit_applied;
	std::unique_ptr<CompositedVideoSurface> surface;
	std::unique_ptr<VideoSliderKeyframes> slider_keyframes;
	agi::signal::Connection overscan_connection;
	std::unique_ptr<VideoSession> session;
	agi::ui::UiActivationScope motion_track_activation;
	std::unique_ptr<MotionTrackDialog> motion_track_dialog;
	void InitializeMotionTrack(SubtitleDocument& document);
	void RefreshMotionTrack();
	void InvalidateMotionTrack();
	std::unique_ptr<ResizeRepaint> repaint;
	std::unique_ptr<VideoContextMenu> context_menu;
	agi::ui::UiActivationScope scenechange_activation;
	std::unique_ptr<SceneChangeProgressDialog> scenechange_dialog;
	std::uint64_t scenechange_generation = 0;
	bool scenechange_confirmation = false;
	bool scenechange_cancelling = false;
	bool scenechange_error_reported = false;
	std::unique_ptr<VideoDetailsDialog> details_dialog;
	std::unique_ptr<DummyVideoDialog> dummy_dialog;
	std::unique_ptr<VideoAspectDialog> aspect_dialog;
	VideoAspectMode aspect_mode = VideoAspectMode::Default;
	std::uint64_t aspect_generation = 0;
	std::optional<vl::presentation::Point> mouse_position;
	std::unique_ptr<VideoBlankCursor> blank_cursor;
	bool visual_pointer_inside = false;
	void UpdateVisualPointer(vl::presentation::Point point);
	void RefreshVisualCursor();
	std::optional<vl::presentation::Point> pan_drag_position;
	std::function<bool(std::string const&)> execute_context_command;
	std::function<bool(std::string_view)> query_context_command;
	int script_width = 384, script_height = 288;
	std::vector<std::function<void()>> disconnect;
	std::array<vl::presentation::controls::GuiButton *, 9> buttons{};
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiScroll *seek = nullptr;
	vl::presentation::compositions::GuiBoundsComposition *display = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *activity = nullptr;
	vl::presentation::controls::GuiLabel *transport_status = nullptr;
	vl::presentation::controls::GuiControl *previous_seek_focus = nullptr;
	vl::Ptr<vl::presentation::controls::GuiDisposedFlag> previous_seek_focus_lifetime;
	vl::presentation::controls::GuiControlHost *previous_seek_focus_host = nullptr;
	std::vector<std::string> provider_names;
	std::function<void(std::optional<int>)> choice_reply;
	std::unique_ptr<SingleChoiceDialog> choice_dialog;
	std::unique_ptr<VideoJumpDialog> jump_dialog;
	std::uint64_t jump_generation = 0;
	std::string video_error;
	// The armed pick's callback, cleared once it ends. The generation it was armed
	// against belongs to one video only: replacing the source ends the wait.
	VideoColorPickCallback color_pick;
	std::uint64_t color_pick_generation = 0;
	// The magnifier that follows the pointer while the pick waits. Its cache
	// belongs to the pick rather than to the pointer: a presented frame while
	// playback is stopped steps the grid, a playing video leaves it frozen.
	std::unique_ptr<VideoColorZoom> color_zoom;
	std::optional<VideoColorZoomTarget> color_zoom_target;
	std::shared_ptr<VideoFrame> color_zoom_frame;
	int color_zoom_frame_number = -1;
	// Frame number of the last cache read, successful or not: a frame whose decode
	// keeps failing must not be retried on every mouse move.
	int color_zoom_read_attempt = -1;
	bool updating_seek = false;
	bool opening = false;
	agi::fs::path opening_path;
	std::function<void()> on_opened;
	std::function<void()> on_state_changed;
	std::function<void(int)> on_seek;
	std::function<void()> before_source_change;
	std::function<void()> before_timecodes_change;
	std::function<void()> on_play;
	std::function<void()> on_play_line;
	std::function<void()> on_stop;
	bool playback_active = false;
	bool playback_has_range = false;
	std::uint64_t accepted_frames = 0;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void RunAction(std::function<void()> const& action);
	void LoadTimecodesFile(agi::fs::path const& path);
	void LoadKeyframesFile(agi::fs::path const& path);
	void ShowContextMenu(vl::vint x, vl::vint y);
	void ResetPan();
	void EndPanDrag();
	void HandleWheel(vl::presentation::compositions::GuiMouseEventArgs& args, bool horizontal);
	void CopyFrame(bool raw);
	void SaveFrame(bool raw);
	void CopyCoordinates();
	void Refresh(VideoSessionSnapshot const& snapshot);
	// Point the magnifier at a point in the display's own coordinates, hiding it
	// when that point is not on the image.
	void ShowColorZoom(vl::vint x, vl::vint y);
	// Re-read the magnifier's cached frame for the frame on screen.
	void RefreshColorZoomFrame();
	void RefreshTransport();
	void RefreshZoom();
	void RefreshZoomText();
	void RefreshViewportSize();
	void RefreshCanvasSize();
	void RefreshDetachedZoom();
	[[nodiscard]] double GetHostScale() const;
	void RefreshPresetZoom();
	void CommitZoomInput();
	void JumpToInputFrame(int step);
	void RegisterToolbarBitmap(vl::presentation::controls::GuiControl& button, vl::presentation::elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames);
	void UpdateToolbarBitmap(vl::presentation::elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames);
	void RefreshToolbarOptions();
	void RefreshAutoscroll();
	void RefreshOverscanMask();
	void DismissChoice();
	void CancelJump();
	void RequestSceneChangeConfirmation(bool cache_exists, std::function<void(bool)> const& reply);
	void RequestChoice(agi::SingleChoiceInteractionRequest const& request,
					   std::function<void(std::optional<int>)> reply);
	// A pick ends exactly once, whether the sample landed, the user backed out or
	// the video went away. Clearing the callback first keeps a re-entrant
	// FinishColorPick from reporting the same pick twice.
	void FinishColorPick(VideoColorPickResult const& result);
	// Sample the frame that is on screen under a point in the display's own
	// coordinates. A click outside the image leaves the pick armed.
	void SampleColorPick(vl::vint x, vl::vint y);

	public:
	inline static constexpr std::array<char const *, 6> ContextCommandNames{
		"video/frame/save", "video/frame/copy", "video/frame/save/raw", "video/frame/copy/raw", "video/copy_coordinates", "video/pan_reset"};
	void SetContextCommandCallbacks(std::function<bool(std::string const&)> execute, std::function<bool(std::string_view)> query);
	void RefreshContextCommands();
	void ShowJumpTo(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsJumpDialogOpen() const;
	[[nodiscard]] VideoJumpDialog *GetJumpDialog() const { return jump_dialog.get(); }
	[[nodiscard]] bool ContextCommandEnabled(std::string_view name) const;
	bool ExecuteContextCommand(std::string_view name);
	VideoWindow(vl::presentation::controls::GuiWindow& window,
				std::shared_ptr<agi::FileDialogService> files,
				std::function<void(std::exception_ptr)> report_error,
				vl::presentation::controls::GuiControl *container = nullptr,
				VideoSessionSourceFactory source_factory = {}, bool compact_layout = false, VideoPanelView panel = {});
	~VideoWindow();
	VideoWindow(VideoWindow const&) = delete;
	VideoWindow& operator=(VideoWindow const&) = delete;

	// Reparent the existing controls first; no provider or frame is recreated.
	void RebindWindow(vl::presentation::controls::GuiWindow& window);
	[[nodiscard]] vl::presentation::controls::GuiWindow& GetWindow() const { return *window; }
	void Open();
	void Open(agi::fs::path path, std::string preferred_provider = {});
	void ShowDummyVideo(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool CanSetAspectRatio() const;
	bool SetAspectRatio(VideoAspectMode mode, double ratio = 0.0);
	void ShowAspectRatio(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] double GetAspectRatio() const;
	[[nodiscard]] VideoAspectMode GetAspectMode() const { return aspect_mode; }
	[[nodiscard]] VideoAspectDialog *GetAspectDialog() const { return aspect_dialog.get(); }
	[[nodiscard]] bool IsDialogOpen() const;
	[[nodiscard]] DummyVideoDialog *GetDummyDialog() const { return dummy_dialog.get(); }
	void OpenTimecodes();
	void LoadTimecodes(agi::fs::path const& path);
	void SetBeforeTimecodesChangeCallback(std::function<void()> callback) { before_timecodes_change = std::move(callback); }
	void SaveTimecodes();
	void CloseTimecodes();
	void OpenKeyframes();
	void LoadKeyframes(agi::fs::path const& path);
	void SaveKeyframes();
	void CloseKeyframes();
	void GenerateSceneChangeKeyframes(bool reuse_cache = false);
	void CancelSceneChangeKeyframes();
	[[nodiscard]] SceneChangeProgressDialog *GetSceneChangeProgressDialog() const { return scenechange_dialog.get(); }
	void ShowDetails(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] std::optional<VideoSessionDetails> Details() const;
	[[nodiscard]] std::optional<VideoPropertyUpdateInput> PropertyUpdateInput(AssFile const *file, VideoResolutionMismatchMode mode) const;
	[[nodiscard]] VideoDetailsDialog *GetDetailsDialog() const { return details_dialog.get(); }
	void Close();
	void CancelOpen();
	void Seek(int frame);
	void SeekForPlayback(int frame);
	void RequestPlaybackFrame(int frame);
	void CancelPlaybackFrames();
	void SeekTime(int milliseconds);
	void JumpToLineBoundary(agi::vfr::Time mode);
	void SetSubtitles(AssFile const *file);
	void BindVisualTools(SubtitleDocument& document);
	[[nodiscard]] bool CanShowMotionTrack() const;
	void ShowMotionTrack();
	[[nodiscard]] MotionTrackDialog *GetMotionTrackDialog() const { return motion_track_dialog.get(); }
	void SetVisualEditCallbacks(std::function<bool()> allowed, std::function<void(bool)> applied);
	void RefreshVisualToolState();
	[[nodiscard]] bool CanSetVisualTool() const;
	void SetVisualTool(VideoVisualTool tool);
	[[nodiscard]] VideoVisualTool GetVisualTool() const;
	void ToggleVisualMove();
	[[nodiscard]] bool CanToggleGeometryLinking() const;
	void ToggleGeometryLinking();
	[[nodiscard]] bool GeometryLinkingEnabled() const;
	[[nodiscard]] std::string_view GeometryLinkingError() const;
	[[nodiscard]] char const *VisualToolKeyboardContext() const;
	[[nodiscard]] bool CanNudgeVisualTool() const;
	void NudgeVisualTool(Vector2D direction, bool large);
	[[nodiscard]] bool CanNormalizeVisualScale(visual_tool_scale_policy::Axis axis) const;
	void NormalizeVisualScale(visual_tool_scale_policy::Axis axis);
	[[nodiscard]] bool CanResetVisualShear(visual_shear::Axis axis) const;
	void ResetVisualShear(visual_shear::Axis axis);
	[[nodiscard]] bool CanSetVisualVectorClipMode(visual_vector_clip::Mode mode) const;
	void SetVisualVectorClipMode(visual_vector_clip::Mode mode);
	[[nodiscard]] visual_vector_clip::Mode GetVisualVectorClipMode() const;
	[[nodiscard]] bool CanSetMeasureMode(MeasureMode mode) const;
	void SetMeasureMode(MeasureMode mode);
	[[nodiscard]] MeasureMode GetMeasureMode() const;
	[[nodiscard]] bool CanMeasureAction(MeasureAction action) const;
	void ExecuteMeasureAction(MeasureAction action);
	[[nodiscard]] bool MeasureActionChecked(MeasureAction action) const;
	[[nodiscard]] VideoMeasureSnapshot MeasureSnapshot() const;
	[[nodiscard]] VisualGuideSnapshot GuideSnapshot() const;
	bool CancelMeasureInteraction();
	bool HandleMeasureKey(vl::presentation::NativeWindowKeyInfo const& info);
	void FinishVisualInteraction();
	[[nodiscard]] bool IsVisualSelectionUpdate() const;
	[[nodiscard]] bool DebugVisualInteractionPending() const;
	[[nodiscard]] VideoVisualInteractionSnapshot DebugVisualInteractionSnapshot() const noexcept;
	void SetScriptPathCallback(std::function<agi::fs::path()> callback) { script_path = std::move(callback); }
	// Arms a one-shot colour sample on the display. The pane owns the pointer
	// while the pick waits: it takes the focus that answers Escape, shows a
	// cross, and samples the frame on screen under the next left click. A click
	// outside the image leaves the pick armed; Escape or a right click cancels.
	// Returns false when there is no frame to sample. A second request ends a
	// pending pick as cancelled, as does closing the video.
	bool BeginColorPick(VideoColorPickCallback on_result);
	void CancelColorPick();
	[[nodiscard]] bool IsColorPickArmed() const { return static_cast<bool>(color_pick); }
	void SetActiveLineRangeCallback(std::function<std::optional<std::pair<int, int>>()> callback);
	void RefreshTimeFields();
	[[nodiscard]] bool CanToggleSeekFocus() const;
	void ToggleSeekFocus(vl::presentation::controls::GuiWindow& workspace);
	void ClearSeekFocus();
	bool SetZoom(double zoom);
	void SetDetachedViewport(bool detached);
	[[nodiscard]] vl::presentation::Size GetRequestedViewportSize() const;
	void SetViewportSizeChangedCallback(std::function<void()> callback);
	[[nodiscard]] double GetZoom() const { return zoom_value; }
	void SetOpenedCallback(std::function<void()> callback);
	void SetStateChangedCallback(std::function<void()> callback);
	void SetSeekCallback(std::function<void(int)> callback);
	void SetBeforeSourceChangeCallback(std::function<void()> callback);
	void SetTransportCallbacks(std::function<void()> play, std::function<void()> play_line,
							   std::function<void()> stop);
	void SetPlaybackStatus(std::string const& text, bool active, bool has_range);
	// A DrawBitmap submission for the current upload, not OS scan-out evidence.
	[[nodiscard]] bool IsCurrentFrameDrawn() const;
	[[nodiscard]] bool HasPresentationFailed() const;
	// Diagnostics read the retained surface, without submitting another frame.
	[[nodiscard]] std::uint64_t DebugAcceptedFrameCount() const { return accepted_frames; }
	void SetSessionDeliveryObserver(std::function<void(VideoSessionDeliveryEvent const&)> observer);
	void SetSurfaceDeliveryObserver(std::function<void(CompositedVideoDeliveryEvent const&)> observer);
	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSurfaceSnapshot() const;
	[[nodiscard]] VideoPanelView const& DebugPanelView() const { return panel; }
	[[nodiscard]] VideoSliderKeyframesSnapshot const& DebugSliderKeyframesSnapshot() const;
	std::vector<unsigned char> CaptureRgba();
	CompositedVideoFrameImage CaptureFrameRgba(bool raw = false);
	std::shared_ptr<VideoFrame> AlignmentPreviewFrame(int frame);
	bool FindKeyPointRange(KeyPointRangeScanRequest request, VideoKeyPointScanCallback callback);
	void CancelKeyPointRange();
	[[nodiscard]] vl::presentation::controls::GuiToolstripMenu *GetContextMenu() const;
	[[nodiscard]] vl::presentation::controls::GuiMenuButton *GetContextButton(std::size_t index) const;
	[[nodiscard]] SingleChoiceDialog *GetChoiceDialog() const { return choice_dialog.get(); }
	[[nodiscard]] VideoSessionSnapshot const& Snapshot() const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(VideoAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetSeekBar() const { return seek; }
	[[nodiscard]] vl::presentation::compositions::GuiBoundsComposition *GetDisplayComposition() const { return display; }
	// Diagnostics for the pick's magnifier: the floating window, or null while it
	// has never been shown, what its badge reports, and the pixels it draws.
	[[nodiscard]] vl::presentation::controls::GuiWindow *DebugColorZoomWindow() const;
	[[nodiscard]] std::string DebugColorZoomBadge() const;
	[[nodiscard]] std::vector<agi::Color> DebugColorZoomGrid() const;
	// Only the standalone diagnostic preview exposes a provider override.
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetProviderChoice() const { return providers; }
};

}
