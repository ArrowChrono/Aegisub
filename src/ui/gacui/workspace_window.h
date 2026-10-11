#pragma once

#include "editor_window.h"
#include "audio_window.h"
#include "playback_controller.h"
#include "video_window.h"

#include <libaegisub/signal.h>

#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace aegisub::gacui {

class WorkspaceMediaCommands;
class WorkspaceLayout;
class KeyboardShortcuts;
class ResizeRepaint;
class AlignToVideoDialog;
struct AlignToVideoParameters;

// A workspace for the existing document/history and media adapters.
// Video can move to an owned secondary host without replacing its session.
// The document, loader, GuiWindow and AppRuntime outlive this controller.
class WorkspaceWindow {
	vl::presentation::controls::GuiWindow& window;
	WorkspaceLayout *layout;
	SubtitleDocument& document;
	std::shared_ptr<agi::InteractionSink> timeline_interactions;
	agi::ui::UiActivationScope timeline_activation;
	AssFile const *timeline_document = nullptr;
	std::uint64_t timeline_document_generation = 0;
	std::uint64_t document_video_generation = 0;
	std::uint64_t document_audio_generation = 0;
	std::uint64_t document_video_open_revision = 0;
	std::uint64_t document_audio_open_revision = 0;
	bool timeline_pending = false;
	bool timeline_queued = false;
	bool timeline_loading = false;
	struct AssociatedFiles {
		enum class Phase { VideoOpening,
						   Automatic,
						   AudioOpening };
		MediaFileReferences media;
		TimelineFileReferences timeline;
		Phase phase = Phase::Automatic;
		std::uint64_t video_revision = 0;
		std::uint64_t audio_revision = 0;
		bool loaded_video = false;
		bool ordinary_audio = false;
		int video_position = 0;
		int aspect_mode = 0;
		double aspect_ratio = 0;
		double zoom = 0;
	};
	std::optional<AssociatedFiles> associated_files;
	struct PostOpenAudio {
		std::uint64_t video_revision;
		std::uint64_t audio_revision;
	};
	std::optional<PostOpenAudio> post_open_audio;
	bool automatic_scenechange_enabled = true;
	bool automatic_scenechange_pending = false;
	bool automatic_scenechange_queued = false;
	bool automatic_scenechange_starting = false;
	bool automatic_scenechange_running = false;
	std::uint64_t automatic_scenechange_generation = 0;
	std::uint64_t automatic_scenechange_keyframe_revision = 0;
	std::function<void(std::exception_ptr)> report_error;
	vl::presentation::controls::GuiCustomControl *video_content;
	std::unique_ptr<vl::presentation::controls::GuiWindow> detached_video;
	std::unique_ptr<KeyboardShortcuts> detached_keyboard;
	std::unique_ptr<ResizeRepaint> docked_repaint;
	std::vector<std::function<void()>> window_disconnect;
	bool video_detached = false;
	bool changing_video_host = false;
	bool restoring_detached_video = false;
	bool sizing_video = false;
	bool video_size_pending = false;
	vl::presentation::Size requested_video_size;
	std::unique_ptr<VideoWindow> video;
	std::unique_ptr<AudioWindow> audio;
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<PlaybackController> playback;
	std::unique_ptr<WorkspaceMediaCommands> media_commands;
	std::unique_ptr<AlignToVideoDialog> align_dialog;
	std::uint64_t align_intent = 0;
	void ShowAlignToVideo();
	bool CanAlignToVideo() const;
	std::vector<agi::signal::Connection> connections;
	bool video_available = false;
	bool audio_available = false;
	bool video_opening = false;
	bool audio_opening = false;
	std::vector<int> audio_marker_rows;
	std::uint64_t marker_video_generation = 0;
	std::uint64_t marker_timing_revision = 0;
	bool timecodes_changing = false;
	std::optional<std::pair<std::int64_t, std::int64_t>> preserved_timing_range;

	void UpdateSubtitles();
	void ScheduleAutomaticSceneChange();
	void QueueAutomaticSceneChange();
	void RefreshAutomaticSceneChange();
	bool CanLoadAssociatedTimelineFiles() const;
	void ScheduleAssociatedTimelineFiles();
	void QueueAssociatedTimelineFiles();
	void LoadAssociatedTimelineFiles();
	void ContinueAssociatedFiles();
	void CancelAssociatedFiles();
	void SeekActiveLine();
	void RefreshMediaVisibility();
	void RefreshAudioMarkers();
	void CreateDetachedVideo();
	void ChangeVideoHost(bool detached);
	void RestoreDetachedVideoPosition();
	void SaveDetachedVideoPosition();
	void RefreshVideoSize();
	bool DetachedKey(vl::presentation::NativeWindowKeyInfo const& info);

	public:
	WorkspaceWindow(vl::presentation::controls::GuiWindow& window,
					SubtitleDocument& document, SubtitleLoader& loader,
					std::shared_ptr<agi::FileDialogService> files,
					std::shared_ptr<agi::InteractionSink> interactions,
					std::function<void(std::exception_ptr)> report_error,
					AudioSessionSourceFactory audio_source = {}, AudioSessionPlayerFactory audio_player = {},
					VideoSessionSourceFactory video_source = {}, PlaybackClock now = {}, std::shared_ptr<UiTimerHost> timers = {},
					std::shared_ptr<RowClipboard> clipboard = {}, std::shared_ptr<agi::hotkey::Hotkey> hotkeys = {},
					std::shared_ptr<agi::BackgroundRunnerFactory> background_runners = {},
					AudioDisplayBackend audio_backend = AudioDisplayBackend::Configured);
	~WorkspaceWindow();
	WorkspaceWindow(WorkspaceWindow const&) = delete;
	WorkspaceWindow& operator=(WorkspaceWindow const&) = delete;
	void SetAutomaticSceneChangeEnabled(bool enabled);
	[[nodiscard]] bool IsAssociatedMediaComplete() const { return !timeline_pending && !timeline_loading && !associated_files && !post_open_audio; }
	[[nodiscard]] std::uint64_t GetAutomaticSceneChangeGeneration() const { return automatic_scenechange_generation; }
	[[nodiscard]] bool IsAutomaticSceneChangeComplete() const { return !automatic_scenechange_pending && !automatic_scenechange_starting && !automatic_scenechange_running; }
	// Display modes change only the visual layout, never media ownership.
	void SetDisplayMode(bool video, bool audio);
	[[nodiscard]] bool IsVideoVisible() const;
	[[nodiscard]] bool IsAudioVisible() const;
	void SetVideoDetached(bool detached);
	[[nodiscard]] bool IsVideoDetached() const { return video_detached; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetDetachedVideoWindow() const { return detached_video.get(); }

	[[nodiscard]] EditorWindow& Editor() const { return *editor; }
	[[nodiscard]] VideoWindow& Video() const { return *video; }
	[[nodiscard]] AudioWindow& Audio() const { return *audio; }
	[[nodiscard]] PlaybackController& Playback() const { return *playback; }
	[[nodiscard]] WorkspaceMediaCommands& MediaCommands() const { return *media_commands; }
	[[nodiscard]] AlignToVideoDialog *GetAlignToVideoDialog() const { return align_dialog.get(); }
};

}
