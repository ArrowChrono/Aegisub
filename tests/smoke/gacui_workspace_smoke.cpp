#include "app_runtime.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <GacUI.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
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
using aegisub::gacui::VideoAction;
using aegisub::gacui::WorkspaceWindow;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using Clock = std::chrono::steady_clock;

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
		return "Unexpected workspace smoke exception";
	}
}

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string FromGac(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id ui_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == ui_thread; },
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
				"The workspace worker did not queue its completion before the deadline");
	}

	void RunOne() {
		WaitForPost();
		agi::dispatch::Thunk task;
		{
			std::scoped_lock lock(mutex);
			task = std::move(pending.front());
			pending.pop_front();
		}
		task();
	}

	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(20);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }),
						"The workspace did not reach the expected state before the deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Workspace callbacks exceeded their total deadline");
		}
	}
};

class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	std::deque<agi::InteractionResult> decisions;
	int open_requests = 0;
	int discard_requests = 0;

	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.must_exist, "The workspace allowed nonexistent inputs in its open dialog");
		++open_requests;
		return open_path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
		throw std::runtime_error("Unexpected workspace multi-open dialog");
	}
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override {
		throw std::runtime_error("Unexpected workspace save dialog");
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
		throw std::runtime_error("Unexpected workspace directory dialog");
	}
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel && !decisions.empty(),
				"The workspace displayed an unexpected discard prompt");
		++discard_requests;
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};

constexpr auto InitialText = R"({\an7\pos(30,35)\fs40}MMMM)";

void WriteFixtures() {
	std::ofstream subtitles("workspace.ass", std::ios::binary);
	subtitles << R"([Script Info]
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
ScaledBorderAndShadow: yes

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:00.99,Default,,0,0,0,,)"
			  << InitialText << R"(
Dialogue: 0,0:00:01.00,0:00:02.80,Default,,0,0,0,,{\an7\pos(30,110)\fs36\c&H00FF00&}WWW
)";
	Require(static_cast<bool>(subtitles), "Could not write the live-subtitle fixture");
	subtitles.close();
	std::filesystem::copy_file("workspace.ass", "replacement.ass", std::filesystem::copy_options::overwrite_existing);
	std::ofstream video("workspace.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string luma(320 * 180, 16);
	std::string chroma(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 75; ++frame) {
		video << "FRAME\n"
			  << luma << chroma;
	}
	Require(static_cast<bool>(video), "Could not write the workspace video fixture");
}

std::size_t LitPixels(std::vector<unsigned char> const& pixels) {
	std::size_t count = 0;
	for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
		if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8) {
			++count;
		}
	}
	return count;
}

void RequireBlack(std::vector<unsigned char> const& pixels, std::string_view description) {
	Require(!pixels.empty() && pixels.size() % 4 == 0, "Black-frame assertion requires a nonempty RGBA image");
	for (std::size_t offset = 0; offset < pixels.size(); offset += 4) {
		if (pixels[offset] != 0 || pixels[offset + 1] != 0 || pixels[offset + 2] != 0) {
			throw std::runtime_error(std::string(description) + ": pixel " + std::to_string(offset / 4) + " has RGB " + std::to_string(pixels[offset]) + ',' + std::to_string(pixels[offset + 1]) + ',' + std::to_string(pixels[offset + 2]) + " instead of 0,0,0");
		}
	}
}

class WorkspaceSmoke {
	std::ofstream report{"workspace-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	aegisub::gacui::SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	std::vector<unsigned char> initial_pixels;
	std::string failure;
	bool completed = false;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void Click(GuiButton *button) {
		Require(button->GetEnabled(), "A required workspace control was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}
	void Click(EditorAction action) { Click(workspace->Editor().GetButton(action)); }
	void Click(VideoAction action) { Click(workspace->Video().GetButton(action)); }

	void SetDraft(std::string const& text) {
		auto *editor = workspace->Editor().GetTextEditor();
		Require(editor->GetEnabled(), "The workspace text editor is disabled");
		editor->SelectAll();
		editor->SetSelectionText(ToGac(text));
		Require(workspace->Editor().HasDraft() && FromGac(editor->GetText()) == text,
				"The actual workspace text editor lost the draft");
	}

	std::vector<unsigned char> Capture() {
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto snapshot = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		Require(snapshot.width > 0 && snapshot.height > 0 && snapshot.visible && pixels.size() == static_cast<std::size_t>(snapshot.width) * snapshot.height * 4,
				"The combined window did not complete an actual composited video render");
		return pixels;
	}

	void WaitFrame(std::uint64_t previous_count, int frame) {
		queue.Until([&] {
			auto const& snapshot = workspace->Video().Snapshot();
			return workspace->Video().DebugAcceptedFrameCount() > previous_count && snapshot.displayed_frame == frame;
		});
	}

	void CompiledWorkspaceLayout() {
		aegisub::gacui::WorkspaceLayout *layout = nullptr;
		std::vector<GuiControl *> pending{window.get()};
		while (!pending.empty()) {
			auto *control = pending.back();
			pending.pop_back();
			Require(control != nullptr, "The workspace control tree contains a null node");
			if (auto *generated = dynamic_cast<aegisub::gacui::WorkspaceLayout *>(control); generated != nullptr) {
				Require(layout == nullptr, "The workspace created duplicate compiled XML layout instances");
				layout = generated;
			}
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index) {
				pending.push_back(control->GetChild(index));
			}
		}
		Require(layout != nullptr, "The actual workspace did not instantiate its compiled XML layout");
		auto *table = layout->GetLayoutTable();
		Require(table != nullptr && table->GetRows() == 4 && table->GetColumns() == 1,
				"The compiled workspace lost its four-row single-column layout");
		Require(table->GetRowOption(0).composeType == GuiCellOption::MinSize &&
					table->GetRowOption(1).composeType == GuiCellOption::Percentage && table->GetRowOption(1).percentage == 0.4 &&
					table->GetRowOption(2).composeType == GuiCellOption::Absolute && table->GetRowOption(2).absolute == 210 &&
					table->GetRowOption(3).composeType == GuiCellOption::Percentage && table->GetRowOption(3).percentage == 0.6 &&
					table->GetColumnOption(0).composeType == GuiCellOption::Percentage && table->GetColumnOption(0).percentage == 1.0,
				"XML compilation changed the existing menu/video/audio/editor sizing policy");
		std::array<GuiControl *, 4> mounts{layout->GetMenuMount(), layout->GetVideoMount(), layout->GetAudioMount(), layout->GetEditorMount()};
		std::array<GuiControl *, 4> controls{workspace->MediaCommands().GetMenuButton(false), workspace->Video().GetButton(VideoAction::Open),
											 workspace->Audio().GetButton(aegisub::gacui::AudioAction::Open), workspace->Editor().GetTextEditor()};
		for (std::size_t row = 0; row < mounts.size(); ++row) {
			Require(mounts[row] != nullptr, "A named compiled workspace mount is missing");
			for (std::size_t previous = 0; previous < row; ++previous) {
				Require(mounts[row] != mounts[previous], "Compiled workspace names alias the same mount");
			}
			auto *cell = dynamic_cast<GuiCellComposition *>(mounts[row]->GetBoundsComposition()->GetParent());
			Require(cell != nullptr && cell->GetParent() == table && cell->GetRow() == static_cast<vl::vint>(row) &&
						cell->GetColumn() == 0 && cell->GetRowSpan() == 1 && cell->GetColumnSpan() == 1,
					"A compiled workspace mount is attached to the wrong table cell");
			auto *owner = controls[row];
			while (owner != nullptr && owner != mounts[row]) {
				owner = owner->GetParent();
			}
			Require(owner == mounts[row], "An existing workspace controller bypassed its named XML mount");
		}
		auto geometry = [&] {
			window->ForceCalculateSizeImmediately();
			std::array<Rect, 4> result;
			auto extent = table->GetGlobalBounds();
			for (std::size_t row = 0; row < mounts.size(); ++row) {
				auto bounds = mounts[row]->GetBoundsComposition()->GetGlobalBounds();
				Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 == extent.x1 && bounds.x2 == extent.x2 &&
							bounds.y1 >= extent.y1 && bounds.y2 <= extent.y2 && (row == 0 || bounds.y1 >= result[row - 1].y2),
						"Compiled workspace mounts became empty, overlapping or detached from their layout bounds");
				result[row] = bounds;
			}
			Require(result[2].Height() == 210, "XML compilation changed the fixed audio panel height");
			return result;
		};
		auto const initial = geometry();
		window->SetClientSize(Size(1200, 1160));
		auto const enlarged = geometry();
		Require(enlarged[1].Width() > initial[1].Width() && enlarged[1].Height() > initial[1].Height() &&
					enlarged[3].Height() > initial[3].Height() && enlarged[0].Height() == initial[0].Height(),
				"Compiled percentage rows did not grow independently of the intrinsic menu and fixed audio row");
		window->SetClientSize(Size(1100, 1040));
		Require(geometry() == initial && layout->GetMenuMount() == mounts[0] && layout->GetVideoMount() == mounts[1] &&
					layout->GetAudioMount() == mounts[2] && layout->GetEditorMount() == mounts[3] &&
					workspace->Editor().GetTextEditor() == controls[3],
				"Resizing the compiled layout recreated controls or failed to restore the original geometry");
		Pass("WorkspaceCompiledXmlPreservesNamedMountsAndGeometry");
	}

	void OpenCombinedDocuments() {
		dialogs->open_path = "workspace.ass";
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.RowCount() == 2 && document.ActiveRow() == 0 && document.ActiveText() == InitialText && FromGac(workspace->Editor().GetTextEditor()->GetText()) == InitialText,
				"The combined editor did not load the complete subtitle document");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return state.loaded && state.subtitles_ready && !state.subtitles_pending;
		});
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		initial_pixels = Capture();
		Require(LitPixels(initial_pixels) > 100, "The real libass renderer did not draw the initial white glyphs over black video");
		Require(workspace->Video().Snapshot().selected_provider == "YUV4MPEG" && dialogs->open_requests == 2 && errors.empty(), "The combined controls lost video factory selection or reported an error");
		Pass("WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels");
	}

	void AudioMountEvent() {
		auto requests = dialogs->open_requests;
		auto revision = document.Revision();
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		dialogs->open_path.clear();
		Click(workspace->Audio().GetButton(aegisub::gacui::AudioAction::Open));
		Require(dialogs->open_requests == requests + 1 && !workspace->Audio().Snapshot().opening &&
					!workspace->Audio().Snapshot().loaded && document.Revision() == revision && document.ActiveText() == InitialText &&
					workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == initial_pixels && errors.empty(),
				"The audio control in its XML mount lost its chooser event or changed the accepted workspace on cancellation");
		Pass("WorkspaceCompiledAudioMountKeepsExistingControlEvents");
	}

	void RejectQueuedOldOverlay() {
		queue.Flush();
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(1);
		queue.WaitForPost();
		Require(workspace->Video().DebugAcceptedFrameCount() == before && workspace->Video().Snapshot().displayed_frame == 0,
				"The old subtitle packet was not held at the UI dispatch boundary");
		SetDraft("");
		Click(EditorAction::Apply);
		queue.RunOne();
		Require(workspace->Video().DebugAcceptedFrameCount() == before && workspace->Video().Snapshot().displayed_frame == 0,
				"An already queued packet with obsolete glyphs was accepted after a newer subtitle edit");
		WaitFrame(before, 1);
		Require(document.ActiveText().empty(), "The newer subtitle edit did not replace the committed text");
		RequireBlack(Capture(), "The newer edit retained obsolete subtitle pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 1);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Undo after rejecting an obsolete packet did not restore the actual glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Pass("WorkspaceRejectsAlreadyQueuedSubtitlePacketAfterNewEdit");
	}

	void ClearRestoreAndReopenOverlay() {
		constexpr auto replacement = R"({\an7\pos(220,35)\fs40}II)";
		SetDraft(replacement);
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Apply);
		WaitFrame(before, 0);
		auto latest_pixels = Capture();
		Require(LitPixels(latest_pixels) > 25 && latest_pixels != initial_pixels,
				"The distinct subtitle edit did not change actual rendered glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().SetSubtitles(nullptr);
		WaitFrame(before, 0);
		Require(document.ActiveText() == replacement, "Explicitly clearing the subtitle snapshot changed the document");
		RequireBlack(Capture(), "Explicitly clearing the subtitle snapshot retained stale pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().SetSubtitles(document.ReadOnlyFile());
		WaitFrame(before, 0);
		Require(Capture() == latest_pixels, "Restoring the subtitle snapshot did not restore the latest glyph pixels");
		Click(VideoAction::Close);
		Require(!workspace->Video().Snapshot().loaded && document.ActiveText() == replacement,
				"Closing the video lost the current subtitle document");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return state.loaded && state.subtitles_ready && !state.subtitles_pending;
		});
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Require(document.ActiveText() == replacement && Capture() == latest_pixels,
				"Reopening video restored an obsolete subtitle snapshot instead of the latest edited glyphs");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 0);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Shared history no longer updated rendered subtitles after video reopen");
		Pass("WorkspaceClearsRestoresAndPreservesLatestSubtitlePixelsAcrossVideoReopen");
	}

	void LiveEditHistory() {
		SetDraft("");
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Unapplied text changed the committed document or video overlay");
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Apply);
		WaitFrame(before, 0);
		Require(document.ActiveText().empty() && document.CanUndo() && !workspace->Editor().HasDraft(),
				"Applying empty text did not commit the edit through shared history");
		RequireBlack(Capture(), "Applying empty text retained pixels of the previous subtitle overlay");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 0);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Shared Undo did not restore the original text and actual rendered glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Redo);
		WaitFrame(before, 0);
		Require(document.ActiveText().empty(), "Shared Redo did not restore empty subtitle text");
		RequireBlack(Capture(), "Shared Redo retained stale libass glyphs instead of restoring the empty overlay");
		Pass("WorkspaceApplyUndoRedoUpdatesRealOverlayAndClearsOldGlyphs");
	}

	void ActiveLineSeeking() {
		auto *grid = workspace->Editor().GetGrid();
		auto click_row = [&](int row) {
			GuiItemMouseEventArgs event(grid->GetBoundsComposition());
			event.itemIndex = row;
			event.left = true;
			grid->ItemLeftButtonDown.Execute(event);
		};
		auto before = workspace->Video().DebugAcceptedFrameCount();
		click_row(1);
		WaitFrame(before, 25);
		auto pixels = Capture();
		std::size_t green = 0;
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
			if (pixels[i + 1] > 32 && pixels[i] < 4 && pixels[i + 2] < 4) {
				++green;
			}
		}
		Require(document.ActiveRow() == 1 && workspace->Video().Snapshot().requested_frame == 25 && workspace->Video().GetSeekBar()->GetPosition() == 25 && green > 100,
				"Selecting a subtitle did not seek to its 1000 ms start and render that line's green glyphs");
		before = workspace->Video().DebugAcceptedFrameCount();
		click_row(0);
		WaitFrame(before, 0);
		Require(document.ActiveRow() == 0, "Selecting the first line did not change the active row");
		RequireBlack(Capture(), "Returning to the empty first line retained the other line's subtitle pixels");
		Pass("WorkspaceActiveLineSelectionSeeksSharedTimelineAndReplacesOverlay");
	}

	void FailedAndCancelledLoad() {
		SetDraft("Keep this unapplied workspace draft");
		auto draft = FromGac(workspace->Editor().GetTextEditor()->GetText());
		auto revision = document.Revision();
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		auto pixels = Capture();
		auto assert_retained = [&] {
			Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.ActiveText().empty() && workspace->Editor().HasDraft() && FromGac(workspace->Editor().GetTextEditor()->GetText()) == draft,
					"An unsuccessful subtitle replacement lost the document or unapplied draft");
			Require(workspace->Video().Snapshot().path == "workspace.y4m" && workspace->Video().Snapshot().displayed_frame == 0 && workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels,
					"An unsuccessful subtitle replacement changed the accepted media or rendered pixels");
		};
		dialogs->open_path = "missing-workspace.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		auto error_count = errors.size();
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(errors.size() == error_count + 1, "A failed subtitle load did not report its error exactly once");
		assert_retained();
		queue.Flush();
		dialogs->open_path = "replacement.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		queue.WaitForPost();
		Click(EditorAction::CancelLoad);
		loader.CancelAndWait();
		queue.Until([&] { return !loader.IsLoading(); });
		Require(errors.size() == error_count + 1, "Cancelled subtitle loading reported a spurious error");
		assert_retained();
		Pass("WorkspaceFailedAndCancelledSubtitleLoadPreservesMediaDocumentAndDraft");
	}

	void PendingShutdown() {
		queue.Flush();
		workspace->Video().Seek(50);
		queue.WaitForPost();
		dialogs->open_path = "replacement.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		loader.CancelAndWait();
		auto revision = document.Revision();
		auto error_count = errors.size();
		workspace.reset();
		queue.Flush();
		Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.ActiveText().empty() && errors.size() == error_count,
				"Destroying the workspace delivered queued video or subtitle work into the former host");
		Require(document.ApplyText("Edit after workspace destruction"), "The borrowed document did not survive workspace destruction");
		queue.Flush();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(errors.size() == error_count, "A detached document listener accessed the destroyed workspace");
		Pass("WorkspaceShutdownRejectsQueuedMediaLoadsAndDisconnectsDocumentSignals");
	}

	public:
	~WorkspaceSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the workspace smoke report");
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
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Could not initialize the workspace runtime: " + error);
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		// Match main's startup viewport for raster assertions. The document-ops
		// smoke independently checks the existing 820x840 minimum control layout.
		window->SetClientSize(Size(1100, 1040));
		workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs,
													  [this](std::exception_ptr const& exception) { errors.push_back(Describe(exception)); });
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				window->ForceCalculateSizeImmediately();
				CompiledWorkspaceLayout();
				OpenCombinedDocuments();
				AudioMountEvent();
				RejectQueuedOldOverlay();
				ClearRestoreAndReopenOverlay();
				LiveEditHistory();
				ActiveLineSeeking();
				FailedAndCancelledLoad();
				PendingShutdown();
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
		Require(completed, "The workspace window closed before its checks completed");
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		WorkspaceSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("workspace-result.txt", std::ios::app) << "STATUS failed\n"
															 << Describe(std::current_exception()) << '\n';
	}
}
