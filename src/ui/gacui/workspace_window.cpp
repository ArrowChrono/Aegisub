#include "workspace_window.h"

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
	: document(document), report_error(std::move(report_error)) {
	using namespace vl::presentation;
	using namespace vl::presentation::controls;
	using namespace vl::presentation::compositions;
	auto *layout = new GuiTableComposition;
	layout->SetAlignmentToParent(Margin(0, 0, 0, 0));
	layout->SetRowsAndColumns(4, 1);
	// Let the skin measure the menu without consuming the minimum-size grid.
	layout->SetRowOption(0, GuiCellOption::MinSizeOption());
	layout->SetRowOption(1, GuiCellOption::PercentageOption(0.4));
	layout->SetRowOption(2, GuiCellOption::AbsoluteOption(210));
	layout->SetRowOption(3, GuiCellOption::PercentageOption(0.6));
	layout->SetColumnOption(0, GuiCellOption::PercentageOption(1.0));
	layout->SetBorderVisible(false);
	window.GetContainerComposition()->AddChild(layout);
	auto make_panel = [&](int row) {
		auto *cell = new GuiCellComposition;
		layout->AddChild(cell);
		cell->SetSite(row, 0, 1, 1);
		auto *panel = new GuiControl(theme::ThemeName::CustomControl);
		panel->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		cell->AddChild(panel->GetBoundsComposition());
		return panel;
	};
	auto *menu_panel = make_panel(0);
	video = std::make_unique<VideoWindow>(window, files, this->report_error, make_panel(1), std::move(video_source));
	audio = std::make_unique<AudioWindow>(window, files, this->report_error, make_panel(2), std::move(audio_source), std::move(audio_player), audio_backend);
	editor = std::make_unique<EditorWindow>(window, document, loader, std::move(files), std::move(interactions), this->report_error, make_panel(3), std::move(clipboard), std::move(hotkeys), std::move(background_runners));
	audio->SetTimingCallbacks([this] { return editor->GetTimingRange(); },
							  [this](auto start, auto end) { return editor->SetTimingDraft(start, end); });
	editor->SetTimingStateChangedCallback([this] { audio->RefreshTimingRange(); });
	playback = std::make_unique<PlaybackController>(*video, *audio, std::move(now), std::move(timers));
	playback->SetRangeCallback([this]() -> std::optional<std::pair<int, int>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	video->SetTransportCallbacks([this] { playback->Play(); }, [this] { playback->PlayLine(); }, [this] { playback->Stop(); });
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
	video->SetStateChangedCallback([this] { editor->RefreshVideoState(); playback->RefreshRangeState(); });
	connections.emplace_back(document.AddContentChangedListener([this] { UpdateSubtitles(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { SeekActiveLine(); }));
	video->SetOpenedCallback([this] { SeekActiveLine(); });
	UpdateSubtitles();
	media_commands = std::make_unique<WorkspaceMediaCommands>(window, *menu_panel, *editor, *audio, *video, *playback, this->report_error);
	editor->SetWorkspaceCommands([this] { return media_commands->KeyboardContext(); },
								 [this](std::string const& name, bool repeat) { return media_commands->Execute(name, repeat); });
}

WorkspaceWindow::~WorkspaceWindow() {
	editor->SetWorkspaceCommands({}, {});
	media_commands.reset();
	connections.clear();
	editor->SetTimingStateChangedCallback({});
	audio->SetTimingCallbacks({}, {});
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
