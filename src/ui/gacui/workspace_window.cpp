#include "workspace_window.h"

#include "workspace_layout.h"
#include "workspace_media_commands.h"

#include "ass_dialogue.h"

#include <utility>

namespace aegisub::gacui {

WorkspaceWindow::WorkspaceWindow(vl::presentation::controls::GuiWindow& window,
								 SubtitleDocument& document, SubtitleLoader& loader,
								 std::shared_ptr<agi::FileDialogService> files,
								 std::shared_ptr<agi::InteractionSink> interactions,
								 std::function<void(std::exception_ptr)> report_error,
								 AudioSessionSourceFactory audio_source, AudioSessionPlayerFactory audio_player,
								 VideoSessionSourceFactory video_source, PlaybackClock now, std::shared_ptr<UiTimerHost> timers,
								 std::shared_ptr<RowClipboard> clipboard, std::shared_ptr<agi::hotkey::Hotkey> hotkeys,
								 std::shared_ptr<agi::BackgroundRunnerFactory> background_runners, AudioDisplayBackend audio_backend)
	: window(window), layout(new WorkspaceLayout), document(document), report_error(std::move(report_error)) {
	window.GetContainerComposition()->AddChild(layout->GetBoundsComposition());
	auto *menu_panel = layout->GetMenuMount();
	video = std::make_unique<VideoWindow>(window, files, this->report_error, layout->GetVideoMount(), std::move(video_source), true);
	audio = std::make_unique<AudioWindow>(window, files, this->report_error, layout->GetAudioMount(), std::move(audio_source), std::move(audio_player), audio_backend, true);
	editor = std::make_unique<EditorWindow>(window, document, loader, std::move(files), std::move(interactions), this->report_error, layout->GetEditorMount(), std::move(clipboard), std::move(hotkeys), std::move(background_runners), EditorMounts{.grid = layout->GetGridMount(), .toolbar = layout->GetToolbarMount()});
	audio->SetTimingCallbacks([this] { return editor->GetTimingRange(); },
							  [this](auto start, auto end) { return editor->SetTimingDraft(start, end); });
	editor->SetTimingStateChangedCallback([this] { audio->RefreshTimingRange(); });
	playback = std::make_unique<PlaybackController>(*video, *audio, std::move(now), std::move(timers));
	playback->SetRangeCallback([this]() -> std::optional<std::pair<int, int>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	video->SetTransportCallbacks([this] { SetDisplayMode(true, IsAudioVisible()); playback->Play(); },
								 [this] { SetDisplayMode(true, IsAudioVisible()); playback->PlayLine(); }, [this] { playback->Stop(); });
	video->SetSeekCallback([this](int frame) { playback->Seek(frame); });
	video->SetBeforeSourceChangeCallback([this] { playback->Stop(); });
	audio->SetBeforeCommandCallback([this] { playback->Stop(); });
	audio->SetRangeCallback([this]() -> std::optional<std::pair<std::int64_t, std::int64_t>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	connections.emplace_back(document.AddContentChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); }));
	editor->SetDisplayedVideoCallback([this]() -> std::optional<DisplayedVideoFrame> {
		auto const& state = video->Snapshot();
		if (!state.loaded || state.displayed_frame < 0)
			return std::nullopt;
		return DisplayedVideoFrame{.frame = state.displayed_frame, .timecodes = &state.summary.timecodes};
	});
	video->SetStateChangedCallback([this] { editor->RefreshVideoState(); playback->RefreshRangeState(); RefreshMediaVisibility(); });
	audio->SetStateChangedCallback([this] { RefreshMediaVisibility(); });
	connections.emplace_back(document.AddContentChangedListener([this] { UpdateSubtitles(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { SeekActiveLine(); }));
	video->SetOpenedCallback([this] { SeekActiveLine(); });
	UpdateSubtitles();
	media_commands = std::make_unique<WorkspaceMediaCommands>(window, *menu_panel, *editor, *audio, *video, *playback, this->report_error, [this](bool video, bool audio) { SetDisplayMode(video, audio); }, [this] { return std::pair{IsVideoVisible(), IsAudioVisible()}; });
	editor->SetWorkspaceCommands([this] { return media_commands->KeyboardContext(); },
								 [this](std::string const& name, bool repeat) { return media_commands->Execute(name, repeat); });
	SetDisplayMode(false, false);
}

WorkspaceWindow::~WorkspaceWindow() {
	editor->SetWorkspaceCommands({}, {});
	media_commands.reset();
	connections.clear();
	editor->SetTimingStateChangedCallback({});
	audio->SetTimingCallbacks({}, {});
	audio->SetStateChangedCallback({});
	video->SetOpenedCallback({});
	video->SetStateChangedCallback({});
	video->SetSeekCallback({});
	video->SetBeforeSourceChangeCallback({});
	video->SetTransportCallbacks({}, {}, {});
	audio->SetBeforeCommandCallback({});
	playback.reset();
	// Stop media producers before destroying editor callbacks; AppRuntime remains
	// installed until the owner has joined the subtitle loader and drained jobs.
	audio.reset();
	video.reset();
	editor.reset();
}

void WorkspaceWindow::SetDisplayMode(bool video, bool audio) {
	if (IsVideoVisible() == video && IsAudioVisible() == audio)
		return;
	// Leave no focus on a control whose ancestors are about to become hidden.
	for (auto *focused = window.GetGraphicsHost()->GetFocusedComposition(); focused; focused = focused->GetParent()) {
		if ((!video && focused == layout->GetVideoMount()->GetBoundsComposition()) ||
			(!audio && focused == layout->GetAudioMount()->GetBoundsComposition())) {
			window.GetGraphicsHost()->SetFocus(editor->GetTextEditor()->GetFocusableComposition());
			break;
		}
	}
	layout->SetMediaVisible(video, audio);
	window.ForceCalculateSizeImmediately();
	// Match wx's explicit display-mode change, not ordinary resize/sash events.
	// Hidden video cannot satisfy the transport's first/final-frame draw gate.
	auto const phase = playback->Snapshot().phase;
	if (phase != PlaybackPhase::Stopped && phase != PlaybackPhase::Error)
		playback->Stop();
}

bool WorkspaceWindow::IsVideoVisible() const { return layout->IsVideoVisible(); }
bool WorkspaceWindow::IsAudioVisible() const { return layout->IsAudioVisible(); }

void WorkspaceWindow::RefreshMediaVisibility() {
	auto needs_view = [](auto const& state) {
		auto const result = state.last_open.status;
		return state.loaded || state.opening ||
			   (result != media_open::OpenStatus::NotStarted && result != media_open::OpenStatus::Opened && result != media_open::OpenStatus::Cancelled);
	};
	bool const video_ready = needs_view(video->Snapshot());
	bool const audio_ready = needs_view(audio->Snapshot());
	// Opening a replacement must reveal progress/track choice even if an old
	// provider is still loaded. Keep an unsuccessful first open's error visible.
	bool const show_video = (video->Snapshot().opening && !video_opening) ||
							(video_ready == video_available ? IsVideoVisible() : video_ready);
	bool const show_audio = (audio->Snapshot().opening && !audio_opening) ||
							(audio_ready == audio_available ? IsAudioVisible() : audio_ready);
	video_available = video_ready;
	audio_available = audio_ready;
	video_opening = video->Snapshot().opening;
	audio_opening = audio->Snapshot().opening;
	SetDisplayMode(show_video, show_audio);
}

void WorkspaceWindow::UpdateSubtitles() {
	try {
		video->SetSubtitles(document.ReadOnlyFile());
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

void WorkspaceWindow::SeekActiveLine() {
	try {
		playback->Stop();
		if (auto const *line = document.ActiveLine())
			video->SeekTime(line->Start);
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

}
