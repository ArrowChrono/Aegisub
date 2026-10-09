#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>

#include <GacUI.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::EditorAction;
using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleTextSelection;
using aegisub::gacui::VideoAction;
using aegisub::gacui::WorkspaceWindow;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unexpected timing smoke exception";
	}
}

template <class Action>
void RequireInvalid(Action&& action) {
	bool rejected = false;
	try {
		action();
	}
	catch (agi::InvalidInputException const&) {
		rejected = true;
	}
	Require(rejected, "An invalid timing request was not rejected as invalid input");
}

AssDialogue const& Row(SubtitleDocument const& document, int index) {
	Require(document.ReadOnlyFile() && index >= 0 && index < document.RowCount(), "Timing row assertion is outside the document");
	auto line = document.ReadOnlyFile()->Events.begin();
	std::advance(line, index);
	return *line;
}

void Times(SubtitleDocument const& document, int row, int start, int end) {
	auto const& line = Row(document, row);
	Require(line.Start.GetMillisecond() == start && line.End.GetMillisecond() == end,
			"Row " + std::to_string(row) + " has timing " + std::to_string(line.Start.GetMillisecond()) + "," + std::to_string(line.End.GetMillisecond()) + " instead of " + std::to_string(start) + "," + std::to_string(end));
}

void Bookmark(SubtitleDocument const& document, SubtitleTextSelection expected) {
	auto actual = document.TextSelection();
	Require(actual.insertion_point == expected.insertion_point && actual.selection_start == expected.selection_start && actual.selection_end == expected.selection_end, "A timing operation lost the text bookmark");
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id main_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == main_thread; },
			.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready) {
			task();
		}
		return ready.size();
	}
	void WaitForPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return !pending.empty(); }),
				"The timing fixture worker did not reach the UI dispatch boundary");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Timed out waiting for a timing preview callback");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() < deadline, "Timing callbacks exceeded their total deadline");
		}
	}
};

class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	std::deque<agi::InteractionResult> decisions;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open dialog"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected SaveAs dialog"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory dialog"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel && !decisions.empty(), "Unexpected timing discard prompt");
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};

std::string ReadBytes(agi::fs::path const& path) {
	std::ifstream file(path, std::ios::binary);
	Require(static_cast<bool>(file), "Could not read the timing artifact");
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

constexpr auto GlyphText = R"({\an7\pos(30,35)\fs40}MMMM)";
constexpr auto EditedGlyphText = R"({\an7\pos(30,35)\fs40}NNNN)";

void WriteFixtures() {
	std::ofstream model("timing-model.ass", std::ios::binary);
	model << "[Script Info]\nScriptType: v4.00+\n[Events]\n"
			 "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,first\n"
			 "Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,second\n"
			 "Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,third\n";
	Require(static_cast<bool>(model), "Could not write the model timing fixture");
	std::ofstream("timing-empty.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	std::ofstream ui("timing-ui.ass", std::ios::binary);
	ui << R"([Script Info]
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,40,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.40,0:00:00.80,Default,,0,0,0,,)"
	   << GlyphText << '\n';
	Require(static_cast<bool>(ui), "Could not write the pixel timing fixture");
	ui.close();
	std::filesystem::copy_file("timing-ui.ass", "timing-replacement.ass", std::filesystem::copy_options::overwrite_existing);
	std::ofstream video("timing.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string luma(320 * 180, 16);
	std::string chroma(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 50; ++frame) {
		video << "FRAME\n"
			  << luma << chroma;
	}
	Require(static_cast<bool>(video), "Could not write the timing video fixture");
}

class TimingSmoke {
	std::ofstream report{"timing-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	aegisub::gacui::SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	std::size_t expected_errors = 0;
	std::string failure;
	bool completed = false;

	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }

	void ModelSelectionAndHistory() {
		SubtitleDocument model;
		model.Load("timing-model.ass");
		model.SelectMouse(2);
		model.SelectMouse(0, {.ctrl = true});
		model.SelectMouse(1, {.alt = true});
		SubtitleTextSelection before{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
		model.SetTextSelection(before);
		int changes = 0;
		agi::signal::Connection connection(model.AddContentChangedListener([&] { ++changes; }));
		Require(model.ApplyTiming(1234, 2345), "Selected timing changes were ignored");
		Times(model, 0, 1234, 2345);
		Times(model, 1, 3000, 4000);
		Times(model, 2, 1234, 2345);
		Require(model.ActiveRow() == 1 && model.SelectedRows() == std::vector<int>({0, 2}) && model.IsModified() && changes == 1,
				"Timing changed the active unselected row or failed to emit one committed edit");
		Bookmark(model, before);
		auto projected = model.QueryRows(0, 3);
		Require(projected.rows[0].start_ms == 1230 && projected.rows[0].end_ms == 2350,
				"Exact model milliseconds were not projected through shared ASS display rounding");
		Require(model.Undo(), "Shared history could not undo timing");
		Times(model, 0, 1000, 2000);
		Times(model, 1, 3000, 4000);
		Times(model, 2, 5000, 6000);
		Require(!model.IsModified() && model.ActiveRow() == 1 && model.SelectedRows() == std::vector<int>({0, 2}),
				"Timing undo lost selection, active row or saved checkpoint");
		Bookmark(model, before);
		Require(model.Redo(), "Shared history could not redo timing");
		Times(model, 0, 1234, 2345);
		Times(model, 2, 1234, 2345);
		Bookmark(model, before);
		model.SaveAs("timing-model-saved.ass");
		SubtitleDocument saved;
		saved.Load("timing-model-saved.ass");
		Times(saved, 0, 1230, 2350);
		Times(saved, 1, 3000, 4000);
		Times(saved, 2, 1230, 2350);
		Require(Row(saved, 0).Text.get() == "first" && Row(saved, 1).Text.get() == "second" && Row(saved, 2).Text.get() == "third",
				"Timing or save/reload modified unrelated subtitle text");
		Pass("TimingModelAppliesSelectedRowsWithBookmarksHistoryAndSaveProjection");
	}

	void ModelInvalidAndNoop() {
		SubtitleDocument model;
		model.Load("timing-model.ass");
		auto revision = model.Revision();
		int changes = 0;
		agi::signal::Connection connection(model.AddContentChangedListener([&] { ++changes; }));
		Require(!model.ApplyTiming(1000, 2000), "Unchanged timing created an edit");
		for (auto [start, end] : std::array<std::pair<std::int64_t, std::int64_t>, 4>{{{-1, 100}, {100, 99}, {0, -1}, {0, static_cast<std::int64_t>(std::numeric_limits<int>::max()) + 1}}}) {
			RequireInvalid([&] { model.ApplyTiming(start, end); });
		}
		agi::vfr::Framerate fps(25.0);
		RequireInvalid([&] { model.SnapTimingToVideo(-1, fps, true); });
		RequireInvalid([&] { model.SnapTimingToVideo(std::numeric_limits<int>::max(), fps, false); });
		RequireInvalid([&] { model.SnapTimingToVideo(1, agi::vfr::Framerate(), true); });
		Times(model, 0, 1000, 2000);
		Require(model.Revision() == revision && !model.IsModified() && !model.CanUndo() && changes == 0,
				"Invalid/no-op timing changed content, revision, signals or history");
		Require(model.ApplyTiming(0, 0), "A valid zero-duration range was rejected");
		Times(model, 0, 0, 0);
		Require(model.ApplyTiming(std::numeric_limits<int>::max(), std::numeric_limits<int>::max()),
				"The largest supported 32-bit millisecond range was rejected");
		Times(model, 0, std::numeric_limits<int>::max(), std::numeric_limits<int>::max());
		SubtitleDocument empty;
		empty.Load("timing-empty.ass");
		auto empty_revision = empty.Revision();
		Require(!empty.ApplyTiming(0, 100) && !empty.SnapTimingToVideo(0, fps, false) && empty.Revision() == empty_revision && empty.RowCount() == 0 && !empty.CanUndo(), "Timing an empty selection synthesized rows or history");
		Pass("TimingModelRejectsInvalidAndNoopWithoutMutatingHistory");
	}

	void ModelCfrAndVfr() {
		SubtitleDocument cfr;
		cfr.Load("timing-model.ass");
		cfr.SelectMouse(2, {.ctrl = true});
		agi::vfr::Framerate fps(25.0);
		Require(cfr.SnapTimingToVideo(10, fps, true), "CFR start snap was ignored");
		Times(cfr, 0, 380, 2000);
		Times(cfr, 1, 3000, 4000);
		Times(cfr, 2, 380, 6000);
		Require(cfr.SnapTimingToVideo(5, fps, false), "CFR end snap was ignored");
		Times(cfr, 0, 180, 220);
		Times(cfr, 2, 180, 220);
		auto revision = cfr.Revision();
		Require(!cfr.SnapTimingToVideo(5, fps, false) && cfr.Revision() == revision, "An unchanged frame snap added history");
		Require(cfr.Undo(), "CFR snap could not be undone");
		Times(cfr, 0, 380, 2000);
		Require(cfr.Redo(), "CFR snap could not be redone");
		Times(cfr, 0, 180, 220);
		SubtitleDocument vfr;
		vfr.Load("timing-model.ass");
		agi::vfr::Framerate variable({0, 33, 100, 166, 250});
		Require(vfr.SnapTimingToVideo(2, variable, true) && vfr.SnapTimingToVideo(2, variable, false), "VFR frame snapping was ignored");
		Times(vfr, 0, 70, 130);
		Require(variable.FrameAtTime(Row(vfr, 0).Start, agi::vfr::START) == 2 && variable.FrameAtTime(Row(vfr, 0).End, agi::vfr::END) == 2,
				"Centisecond projection lost the VFR frame identity");
		vfr.SaveAs("timing-vfr-saved.ass");
		SubtitleDocument saved;
		saved.Load("timing-vfr-saved.ass");
		Times(saved, 0, 70, 130);
		Pass("TimingModelSnapsCfrVfrBoundariesAndPreservesFrameIdentity");
	}

	void Click(EditorAction action) {
		auto *button = workspace->Editor().GetButton(action);
		Require(button->GetEnabled(), "A required timing control was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}
	void OpenVideo() {
		dialogs->path = "timing.y4m";
		auto *button = workspace->Video().GetButton(VideoAction::Open);
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
		queue.Until([&] { return workspace->Video().Snapshot().subtitles_ready; });
		Seek(10);
	}
	void WaitFrame(std::uint64_t before, int frame) {
		queue.Until([&] { return workspace->Video().DebugAcceptedFrameCount() > before && workspace->Video().Snapshot().displayed_frame == frame; });
	}
	void Seek(int frame) {
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(frame);
		WaitFrame(before, frame);
	}
	void Pixels(bool visible) {
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto state = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		Require(state.width > 0 && state.height > 0 && state.visible && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4, "Timing preview did not produce a complete composited FBO");
		std::size_t lit = 0;
		for (std::size_t i = 0; i < pixels.size(); i += 4) {
			if (visible) {
				if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8) {
					++lit;
				}
			}
			else {
				Require(pixels[i] == 0 && pixels[i + 1] == 0 && pixels[i + 2] == 0, "Subtitle pixels remained outside the edited timing range");
			}
		}
		Require(!visible || lit > 100, "The actual libass subtitle was not visible inside the edited timing range");
	}
	void SetText(vl::WString const& text) {
		auto *edit = workspace->Editor().GetTextEditor();
		edit->SelectAll();
		edit->SetSelectionText(text);
	}

	void ControlsDraftAndAtomicHistory() {
		dialogs->path = "timing-ui.ass";
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(!workspace->Editor().GetButton(EditorAction::SnapStart)->GetEnabled(), "Frame snapping was enabled without a displayed video");
		OpenVideo();
		Pixels(true);
		auto& editor = workspace->Editor();
		Require(editor.GetStartEditor()->GetText() == L"0:00:00.40" && editor.GetEndEditor()->GetText() == L"0:00:00.80",
				"Timing controls did not display the stored centisecond timestamps");
		SetText(L"Invalid mixed draft");
		auto revision = document.Revision();
		auto original_bytes = ReadBytes("timing-ui.ass");
		// The exact-millisecond spelling is not the storage format, so it is refused
		// here rather than silently accepted and rounded.
		for (auto const *invalid : {L"not a time", L"596:31:23.648", L"0:60:00.00", L"0:00:60.00", L"0:00:00.4", L"-0:00:00.00", L"0:00:00.0000", L"0:00:00.400"}) {
			editor.GetStartEditor()->SetText(invalid);
			Click(EditorAction::Apply);
			++expected_errors;
			Require(errors.size() == expected_errors && document.Revision() == revision && document.ActiveText() == "Invalid mixed draft" && editor.HasDraft() && editor.GetStartEditor()->GetText() == invalid,
					"An invalid canonical timestamp partially committed or erased the mixed draft");
			Times(document, 0, 400, 800);
		}
		editor.GetStartEditor()->SetText(L"0:00:00.90");
		Click(EditorAction::Save);
		++expected_errors;
		Require(errors.size() == expected_errors && document.Revision() == revision && document.ActiveText() == "Invalid mixed draft" && editor.HasDraft() && ReadBytes("timing-ui.ass") == original_bytes,
				"Save of a reversed canonical range committed text or modified the original subtitle bytes");
		Times(document, 0, 400, 800);
		editor.GetStartEditor()->SetText(L"0:00:00.70");
		editor.GetEndEditor()->SetText(L"0:00:00.90");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(!editor.RequestClose() && editor.HasDraft() && editor.GetStartEditor()->GetText() == L"0:00:00.70",
				"Cancelling close discarded the timing draft");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Require(editor.RequestClose() && document.Revision() == revision && ReadBytes("timing-ui.ass") == original_bytes,
				"Discard-close did not permit closing without committing the timing draft");
		dialogs->path = "missing-timing.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		++expected_errors;
		Require(errors.size() == expected_errors && document.Path() == "timing-ui.ass" && document.Revision() == revision && editor.HasDraft() && editor.GetStartEditor()->GetText() == L"0:00:00.70" && editor.GetEndEditor()->GetText() == L"0:00:00.90", "Failed replacement lost the timing draft or document");
		queue.Flush();
		dialogs->path = "timing-replacement.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		queue.WaitForPost();
		Click(EditorAction::CancelLoad);
		loader.CancelAndWait();
		queue.Until([&] { return !loader.IsLoading(); });
		Require(errors.size() == expected_errors && document.Path() == "timing-ui.ass" && document.Revision() == revision && editor.HasDraft() && editor.GetStartEditor()->GetText() == L"0:00:00.70" && editor.GetEndEditor()->GetText() == L"0:00:00.90", "Cancelling queued replacement lost the timing draft or document");
		Times(document, 0, 400, 800);
		Click(EditorAction::Discard);
		Require(!editor.HasDraft() && editor.GetStartEditor()->GetText() == L"0:00:00.40", "Discard did not restore the committed timing fields");
		auto reset_frame = workspace->Video().DebugAcceptedFrameCount();
		editor.Undo();
		WaitFrame(reset_frame, 10);
		Require(document.ActiveText() == GlyphText && !document.IsModified(), "Undo did not restore live body independently of discarded timing");
		{
			SubtitleDocument precise;
			precise.Load("timing-model.ass");
			precise.ApplyTiming(1, 14);
			GuiWindow owner(theme::ThemeName::Window);
			aegisub::gacui::SubtitleLoader unused_loader;
			aegisub::gacui::EditorWindow exact_editor(owner, precise, unused_loader, dialogs, dialogs,
													  [this](std::exception_ptr const& exception) { errors.push_back(Describe(exception)); });
			// The same stored milliseconds are two different views: the storage mode
			// shows what an ASS file can hold, exact mode shows what it cannot.
			Require(exact_editor.GetTimeModeButton(SubtitleTimeDisplayMode::Frame)->GetEnabled() == false,
					"Frame timing was selectable without any timecodes");
			Require(exact_editor.GetStartEditor()->GetText() == L"0:00:00.00" && exact_editor.GetEndEditor()->GetText() == L"0:00:00.01",
					"The storage mode did not show centisecond timestamps for millisecond endpoints");
			auto *exact_mode = exact_editor.GetTimeModeButton(SubtitleTimeDisplayMode::Exact);
			GuiEventArgs select_exact(exact_mode->GetBoundsComposition());
			exact_mode->Clicked.Execute(select_exact);
			Require(exact_editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Exact &&
						exact_editor.GetStartEditor()->GetText() == L"0:00:00.001" && exact_editor.GetEndEditor()->GetText() == L"0:00:00.014",
					"Exact timing rounded untouched milliseconds in the timing fields");
			exact_editor.GetStartEditor()->SelectAll();
			exact_editor.GetStartEditor()->SetSelectionText(L"0:00:00.002");
			Require(!exact_editor.GetStartEditor()->CanUndo() && !exact_editor.GetStartEditor()->CanRedo() && !exact_editor.GetEndEditor()->CanUndo() && !exact_editor.GetEndEditor()->CanRedo(),
					"Timing fields retained a second native undo authority after an input edit");
			Require(exact_editor.ApplyText(), "The precise start-field edit was not applied");
			Times(precise, 0, 2, 14);
			exact_editor.Undo();
			Times(precise, 0, 1, 14);
			exact_editor.Redo();
			Times(precise, 0, 2, 14);
		}
		SetText(LR"({\an7\pos(30,35)\fs40}NNNN)");
		editor.GetStartEditor()->SetText(L"0:00:00.60");
		editor.GetEndEditor()->SetText(L"0:00:00.88");
		Require(editor.HasDraft() && editor.GetGrid()->GetEnabled(),
				"A valid audio timing draft unexpectedly blocked row navigation");
		Times(document, 0, 400, 800);
		Pixels(true);
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Apply);
		WaitFrame(before, 10);
		Times(document, 0, 600, 880);
		Require(document.ActiveText() == EditedGlyphText && !editor.HasDraft(), "Apply did not commit both text and timing");
		Pixels(false);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 10);
		Times(document, 0, 400, 800);
		Require(document.ActiveText() == EditedGlyphText && document.IsModified(), "Undo of audio timing unexpectedly reverted the live body edit");
		Pixels(true);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Redo);
		WaitFrame(before, 10);
		Times(document, 0, 600, 880);
		Require(document.ActiveText() == EditedGlyphText, "A single Redo did not restore both draft components");
		Pixels(false);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 10);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 10);
		Require(document.ActiveText() == GlyphText && !document.IsModified(), "Independent body undo did not return to the saved checkpoint");
		Pass("TimingControlsSeparateLiveBodyFromValidatedTimingTransactions");
	}

	void ControlsUseDisplayedFrame() {
		queue.Flush();
		workspace->Video().Seek(20);
		queue.WaitForPost();
		Require(workspace->Video().Snapshot().requested_frame == 20 && workspace->Video().Snapshot().displayed_frame == 10,
				"The displayed/requested frame race was not established with the real decoder");
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::SnapStart);
		Times(document, 0, 380, 800);
		Require(workspace->Video().Snapshot().displayed_frame == 10, "Snapping pumped and accepted a pending frame unexpectedly");
		WaitFrame(before, 20);
		Pixels(false);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 20);
		Times(document, 0, 400, 800);
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::SnapEnd);
		WaitFrame(before, 20);
		Times(document, 0, 400, 820);
		Pixels(true);
		Pass("TimingControlsSnapDisplayedFrameInsteadOfQueuedSeekTarget");
	}

	void FrameBoundaryPixelsAndSave() {
		for (auto [frame, visible] : std::array<std::pair<int, bool>, 4>{{{9, false}, {10, true}, {20, true}, {21, false}}}) {
			Seek(frame);
			Pixels(visible);
		}
		Click(EditorAction::Save);
		Require(!document.IsModified(), "Saving a timing edit did not mark its shared-history checkpoint clean");
		SubtitleDocument saved;
		saved.Load("timing-ui.ass");
		Times(saved, 0, 400, 820);
		Require(saved.ActiveText() == GlyphText, "Saving the frame-snapped timing changed subtitle text");
		Require(errors.size() == expected_errors, "The real timing workflow emitted an unexpected error");
		Pass("TimingControlsRenderFrameBoundariesAndPersistSnappedTiming");
	}

	// The three modes are three views of the same stored milliseconds. Frame mode
	// names the boundaries of the opened video's real timecodes, and when the media
	// goes away the mode goes with it and the fields fall back to the view it
	// replaced rather than to a fixed default.
	void ControlsTimeByFrameAndFallBackWithoutMedia() {
		auto& editor = workspace->Editor();
		auto select_mode = [&](SubtitleTimeDisplayMode value) {
			auto *button = editor.GetTimeModeButton(value);
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
			queue.Flush();
		};
		auto press_return = [&](GuiSinglelineTextBox *control) {
			GuiKeyEventArgs event(control->GetFocusableComposition());
			event.code = VKEY::KEY_RETURN;
			control->GetFocusableComposition()->GetEventReceiver()->keyDown.Execute(event);
			Require(event.handled, "A timing field ignored its Return key");
			queue.Flush();
		};
		auto const& fps = workspace->Video().Snapshot().summary.timecodes;
		Require(fps.IsLoaded(), "The timing video did not supply frame rate information");
		Require(editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass, "An ASS document did not open in its storage time display");
		// Put the endpoints exactly on frame boundaries of the fixture's CFR 25, so
		// the frame view can be checked against the numbers that produced them.
		document.ApplyTiming(380, 820);
		auto *frame_button = editor.GetTimeModeButton(SubtitleTimeDisplayMode::Frame);
		Require(frame_button->GetEnabled(), "Frame timing stayed disabled while the video supplied timecodes");
		select_mode(SubtitleTimeDisplayMode::Frame);
		Require(editor.GetStartEditor()->GetText() == L"10" && editor.GetEndEditor()->GetText() == L"20" &&
					editor.GetDurationEditor()->GetText() == L"11",
				"Frame timing did not name the boundaries the stored milliseconds sit on");
		editor.GetStartEditor()->SetText(L"12");
		Click(EditorAction::Apply);
		Times(document, 0, 460, 820);
		Require(editor.GetStartEditor()->GetText() == L"12", "A committed frame number did not stay in its field");
		editor.GetDurationEditor()->SetText(L"5");
		press_return(editor.GetDurationEditor());
		// Five frames counted from frame 12 end on frame 16.
		Times(document, 0, 460, 660);
		Click(EditorAction::Undo);
		Click(EditorAction::Undo);
		Times(document, 0, 380, 820);
		Click(EditorAction::Undo);
		queue.Flush();
		Times(document, 0, 400, 820);
		Require(!document.IsModified(), "Frame timing edits did not undo back to the saved checkpoint");
		auto *close = workspace->Video().GetButton(VideoAction::Close);
		GuiEventArgs close_event(close->GetBoundsComposition());
		close->Clicked.Execute(close_event);
		queue.Until([&] { return !workspace->Video().Snapshot().loaded; });
		Require(workspace->Video().Snapshot().summary.timecodes.IsLoaded() && frame_button->GetEnabled() && frame_button->GetSelected() &&
					editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Frame,
				"Closing video discarded the retained timeline or left frame timing unavailable");
		workspace->Video().CloseTimecodes();
		queue.Until([&] { return !workspace->Video().Snapshot().summary.timecodes.IsLoaded(); });
		Require(!frame_button->GetEnabled() && !frame_button->GetSelected() && editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
					editor.GetStartEditor()->GetText() == L"0:00:00.40" && editor.GetEndEditor()->GetText() == L"0:00:00.82",
				"Losing the timecodes did not return the timing fields to the mode frame timing replaced");
		Pass("TimingControlsTimeByFrameAndFallBackWithoutMedia");
	}

	public:
	~TimingSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run() {
		Require(static_cast<bool>(report), "Could not create the timing smoke report");
		WriteFixtures();
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Could not initialize the timing runtime: " + error);
		ModelSelectionAndHistory();
		ModelInvalidAndNoop();
		ModelCfrAndVfr();
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetClientSize(Size(1100, 960));
		workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs,
													  [this](std::exception_ptr const& exception) { errors.push_back(Describe(exception)); });
		workspace->SetAutomaticSceneChangeEnabled(false);
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				window->ForceCalculateSizeImmediately();
				ControlsDraftAndAtomicHistory();
				ControlsUseDisplayedFrame();
				FrameBoundaryPixelsAndSave();
				ControlsTimeByFrameAndFallBackWithoutMedia();
				completed = true;
			}
			catch (...) {
				failure = Describe(std::current_exception());
				loader.CancelAndWait();
				workspace.reset();
			}
			window->Close();
		},
												   0);
		GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "The timing window closed before all checks completed");
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		TimingSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("timing-result.txt", std::ios::app) << "STATUS failed\n"
														  << Describe(std::current_exception()) << '\n';
	}
}
