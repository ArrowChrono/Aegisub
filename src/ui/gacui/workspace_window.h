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

// A single native host for the existing document/history and media adapters.
// The document, loader, GuiWindow and AppRuntime outlive this controller.
class WorkspaceWindow {
	vl::presentation::controls::GuiWindow& window;
	WorkspaceLayout *layout;
	SubtitleDocument& document;
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<VideoWindow> video;
	std::unique_ptr<AudioWindow> audio;
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<PlaybackController> playback;
	std::unique_ptr<WorkspaceMediaCommands> media_commands;
	std::vector<agi::signal::Connection> connections;
	bool video_available = false;
	bool audio_available = false;
	bool video_opening = false;
	bool audio_opening = false;
	std::vector<int> audio_marker_rows;
	std::uint64_t marker_video_generation = 0;

	void UpdateSubtitles();
	void SeekActiveLine();
	void RefreshMediaVisibility();
	void RefreshAudioMarkers();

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
	// Display modes change only the visual layout, never media ownership.
	void SetDisplayMode(bool video, bool audio);
	[[nodiscard]] bool IsVideoVisible() const;
	[[nodiscard]] bool IsAudioVisible() const;

	[[nodiscard]] EditorWindow& Editor() const { return *editor; }
	[[nodiscard]] VideoWindow& Video() const { return *video; }
	[[nodiscard]] AudioWindow& Audio() const { return *audio; }
	[[nodiscard]] PlaybackController& Playback() const { return *playback; }
	[[nodiscard]] WorkspaceMediaCommands& MediaCommands() const { return *media_commands; }
};

}
