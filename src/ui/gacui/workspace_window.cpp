#include "workspace_window.h"

#include "ass_dialogue.h"

#include <utility>

namespace aegisub::gacui {

WorkspaceWindow::WorkspaceWindow(vl::presentation::controls::GuiWindow& window,
								 SubtitleDocument& document, SubtitleLoader& loader,
								 std::shared_ptr<agi::FileDialogService> files,
								 std::shared_ptr<agi::InteractionSink> interactions,
								 std::function<void(std::exception_ptr)> report_error,
								 AudioSessionSourceFactory audio_source, AudioSessionPlayerFactory audio_player)
	: document(document), report_error(std::move(report_error)) {
	using namespace vl::presentation;
	using namespace vl::presentation::controls;
	using namespace vl::presentation::compositions;
	auto *layout = new GuiTableComposition;
	layout->SetAlignmentToParent(Margin(0, 0, 0, 0));
	layout->SetRowsAndColumns(3, 1);
	layout->SetRowOption(0, GuiCellOption::PercentageOption(0.4));
	layout->SetRowOption(1, GuiCellOption::AbsoluteOption(110));
	layout->SetRowOption(2, GuiCellOption::PercentageOption(0.6));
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
	video = std::make_unique<VideoWindow>(window, files, this->report_error, make_panel(0));
	audio = std::make_unique<AudioWindow>(window, files, this->report_error, make_panel(1), std::move(audio_source), std::move(audio_player));
	editor = std::make_unique<EditorWindow>(window, document, loader, std::move(files), std::move(interactions), this->report_error, make_panel(2));
	audio->SetRangeCallback([this]() -> std::optional<std::pair<std::int64_t, std::int64_t>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	connections.emplace_back(document.AddContentChangedListener([this] { audio->RefreshRangeState(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { audio->RefreshRangeState(); }));
	editor->SetDisplayedVideoCallback([this]() -> std::optional<DisplayedVideoFrame> {
		auto const& state = video->Snapshot();
		if (!state.loaded || state.displayed_frame < 0)
			return std::nullopt;
		return DisplayedVideoFrame{.frame = state.displayed_frame, .timecodes = &state.summary.timecodes};
	});
	video->SetStateChangedCallback([this] { editor->RefreshVideoState(); });
	connections.emplace_back(document.AddContentChangedListener([this] { UpdateSubtitles(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { SeekActiveLine(); }));
	video->SetOpenedCallback([this] { SeekActiveLine(); });
	UpdateSubtitles();
}

WorkspaceWindow::~WorkspaceWindow() {
	connections.clear();
	video->SetOpenedCallback({});
	video->SetStateChangedCallback({});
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
		if (auto const *line = document.ActiveLine())
			video->SeekTime(line->Start);
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

}
