#include "workspace_window.h"

#include "workspace_layout.h"
#include "options.h"
#include "workspace_media_commands.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "audio_waveform.h"

#include <algorithm>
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
	editor->SetTimingStateChangedCallback([this] { audio->RefreshTimingRange(); RefreshAudioMarkers(); });
	audio->SetTimingEditCallback([this](AudioTimingEdit const& edit) { return editor->SetAudioTimingDraft(edit, audio_marker_rows); });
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
	audio->SetSeekCallback([this](std::int64_t milliseconds) {
		auto const& state = video->Snapshot();
		if (state.loaded && !state.opening) {
			SetDisplayMode(true, IsAudioVisible());
			playback->Seek(state.summary.timecodes.FrameAtTime(static_cast<int>(milliseconds), agi::vfr::START));
		}
	});
	audio->SetRangeCallback([this]() -> std::optional<std::pair<std::int64_t, std::int64_t>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	connections.emplace_back(document.AddContentChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); RefreshAudioMarkers(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); RefreshAudioMarkers(); }));
	editor->SetDisplayedVideoCallback([this]() -> std::optional<DisplayedVideoFrame> {
		auto const& state = video->Snapshot();
		if (!state.loaded || state.displayed_frame < 0)
			return std::nullopt;
		return DisplayedVideoFrame{.frame = state.displayed_frame, .timecodes = &state.summary.timecodes};
	});
	video->SetStateChangedCallback([this] {
		auto const& state = video->Snapshot();
		audio->SetVideoPosition(state.loaded && state.displayed_frame >= 0 ? std::optional<std::int64_t>(state.summary.timecodes.TimeAtFrame(state.displayed_frame)) : std::nullopt);
		editor->RefreshVideoState();
		playback->RefreshRangeState();
		RefreshMediaVisibility();
	});
	audio->SetStateChangedCallback([this] { RefreshMediaVisibility(); });
	connections.emplace_back(document.AddContentChangedListener([this] { UpdateSubtitles(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { SeekActiveLine(); }));
	video->SetOpenedCallback([this] { RefreshAudioMarkers(); SeekActiveLine(); });
	RefreshAudioMarkers();
	for (auto const *option : {"Audio/Inactive Lines Display Mode", "Audio/Display/Draw/Inactive Comments", "Audio/Display/Draw/Keyframes in Dialogue Mode"})
		connections.emplace_back(OPT_SUB(option, &WorkspaceWindow::RefreshAudioMarkers, this));
	UpdateSubtitles();
	media_commands = std::make_unique<WorkspaceMediaCommands>(window, *menu_panel, *editor, *audio, *video, *playback, this->report_error, [this](bool video, bool audio) { SetDisplayMode(video, audio); }, [this] { return std::pair{IsVideoVisible(), IsAudioVisible()}; });
	editor->SetWorkspaceCommands([this] { return media_commands->KeyboardContext(); },
								 [this](std::string const& name, bool repeat) { return media_commands->Execute(name, repeat); });
	audio->SetCommandCallback([this](std::string_view name) { media_commands->Execute(std::string(name)); });
	SetDisplayMode(false, false);
}

WorkspaceWindow::~WorkspaceWindow() {
	editor->SetWorkspaceCommands({}, {});
	audio->SetCommandCallback({});
	media_commands.reset();
	connections.clear();
	editor->SetTimingStateChangedCallback({});
	audio->SetTimingCallbacks({}, {});
	audio->SetTimingEditCallback({});
	audio->SetStateChangedCallback({});
	video->SetOpenedCallback({});
	video->SetStateChangedCallback({});
	video->SetSeekCallback({});
	video->SetBeforeSourceChangeCallback({});
	video->SetTransportCallbacks({}, {}, {});
	audio->SetBeforeCommandCallback({});
	audio->SetSeekCallback({});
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
	if (marker_video_generation != video->Snapshot().source_generation)
		RefreshAudioMarkers();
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

void WorkspaceWindow::RefreshAudioMarkers() {
	std::vector<AudioWaveformContextRange> ranges;
	std::vector<std::int64_t> points;
	audio_marker_rows.clear();
	auto const active = document.ActiveRow();
	auto const mode = OPT_GET("Audio/Inactive Lines Display Mode")->GetInt();
	bool const comments = OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool();
	std::vector<AssDialogue const *> rows;
	if (auto const *file = document.ReadOnlyFile())
		for (auto const& row : file->Events)
			rows.push_back(&row);
	int previous = -1, next = -1;
	for (int index = 0; std::cmp_less(index, rows.size()); ++index) {
		if (!comments && rows[index]->Comment)
			continue;
		if (index < active)
			previous = index;
		else if (index > active && next < 0)
			next = index;
	}
	for (int index = 0; std::cmp_less(index, rows.size()); ++index) {
		if (index == active)
			continue;
		bool const selected = std::ranges::find(document.SelectedRows(), index) != document.SelectedRows().end();
		bool const inactive = (comments || !rows[index]->Comment) &&
							  (mode == 3 || (mode >= 1 && index == previous) || (mode == 2 && index == next));
		if (!selected && !inactive)
			continue;
		if (auto range = editor->GetTimingRange(index)) {
			ranges.push_back({.range = *range, .selected = selected});
			audio_marker_rows.push_back(index);
		}
	}
	auto const& state = video->Snapshot();
	marker_video_generation = state.source_generation;
	std::vector<std::int64_t> keyframes;
	if (state.loaded && OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool())
		for (auto frame : state.summary.keyframes) {
			auto time = state.summary.timecodes.TimeAtFrame(frame);
			points.push_back(time);
			keyframes.push_back(time);
		}
	audio->SetKeyframes(std::move(keyframes));
	audio->SetContextRanges(std::move(ranges));
	audio->SetSnapPoints(std::move(points));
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
