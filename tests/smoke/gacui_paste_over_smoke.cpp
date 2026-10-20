#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "gacui_owned_io.h"
#include "gacui_grid_content_observation.h"
#include "gacui_video_property_prompt.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "subtitle_grid_folding.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "subtitle_clipboard.h"
#include "paste_over_policy.h"
#include "ui/gacui/paste_over_dialog.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_layout.h"
#include "ui_services.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>
#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

void Require(bool value, std::string_view reason) {
	if (!value)
		throw std::runtime_error(std::string(reason));
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unexpected paste-over exception";
	}
}
std::string ReadBytes(agi::fs::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	Require(static_cast<bool>(stream), "Could not read paste-over artifact");
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
std::string FromGac(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
struct LineState {
	int id, start, end, layer;
	bool comment;
	std::array<int, 3> margins;
	std::string style, actor, effect, text;
	std::vector<uint32_t> extradata;
	bool operator==(LineState const&) const = default;
};
std::vector<LineState> Lines(SubtitleDocument const& document) {
	std::vector<LineState> result;
	if (auto *file = document.ReadOnlyFile()) {
		for (auto const& line : file->Events) {
			Require(std::cmp_equal(line.Row, result.size()), "Structural edit left stale dialogue row indices");
			result.push_back({.id = line.Id, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .layer = line.Layer, .comment = line.Comment, .margins = line.Margin, .style = line.Style.get(), .actor = line.Actor.get(), .effect = line.Effect.get(), .text = line.Text.get(), .extradata = line.ExtradataIds});
		}
	}
	Require(result.size() == static_cast<std::size_t>(document.RowCount()), "Indexed row count disagrees with actual ASS events");
	return result;
}
void RenderedLabels(GuiGraphicsComposition *composition, std::vector<std::string>& labels) {
	if (!aegisub::gacui::smoke::IsSubtitleGridContentComposition(composition))
		return;
	if (auto *label = dynamic_cast<elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj()))
		labels.push_back(FromGac(label->GetText()));
	for (auto *child : composition->Children())
		RenderedLabels(child, labels);
}
void Bookmark(SubtitleDocument const& document, int active, std::vector<int> const& selection, SubtitleTextSelection caret = {}) {
	auto actual = document.TextSelection();
	Require(document.ActiveRow() == active && document.AnchorRow() == active && document.SelectedRows() == selection &&
				actual.insertion_point == caret.insertion_point && actual.selection_start == caret.selection_start && actual.selection_end == caret.selection_end,
			"Structural history restored the wrong active row, selection or text bookmark");
}

class SilentSource final : public agi::AudioProvider {
	void FillBuffer(void *target, int64_t, int64_t count) const override { std::memset(target, 0, static_cast<std::size_t>(count) * 2); }

	public:
	SilentSource() {
		channels = 1;
		sample_rate = 48000;
		bytes_per_sample = 2;
		num_samples = 384000;
		decoded_samples = num_samples;
	}
};
class SilentPlayer final : public AudioPlayer {
	public:
	explicit SilentPlayer(agi::AudioProvider *source) : AudioPlayer(source) {}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Unexpected audible playback request in paste-over smoke"); }
	void PlayWithCancellation(int64_t, int64_t, std::stop_token const&) override { throw std::runtime_error("Paste Over unexpectedly started playback"); }
	void Stop() override {}
	bool IsPlaying() override { return false; }
	void SetVolume(double) override {}
	int64_t GetEndPosition() override { return 0; }
	int64_t GetCurrentPosition() override { return 0; }
	void SetEndPosition(int64_t) override {}
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	std::deque<agi::InteractionResult> decisions;
	std::vector<agi::InteractionRequest> requests;
	std::function<void()> on_request;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return open_path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save prompt"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(!decisions.empty(), "Unexpected unscripted interaction");
		requests.push_back(request);
		auto answer = decisions.front();
		decisions.pop_front();
		if (auto callback = std::exchange(on_request, {}))
			callback();
		return answer;
	}
};
void DrainPopupCloses(GuiToolstripButton *button) {
	auto *menu = button->GetToolstripSubMenu();
	if (!menu)
		return;
	if (auto *native = menu->GetNativeWindow()) {
		auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
		MSG message{};
		// GacUI Hide(true) posts WM_CLOSE. This smoke intentionally holds the
		// main callback, so dispatch only that owned popup's queued close work;
		// never pump unrelated mouse/keyboard input or activate another window.
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Popup close messages exceeded their finite dispatch bound");
	}
	for (auto *item : menu->GetToolstripItems()) {
		if (auto *child = dynamic_cast<GuiToolstripButton *>(item))
			DrainPopupCloses(child);
	}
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
				"The audio worker did not post before the deadline");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Timed out waiting for an audio state transition");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() < deadline, "Audio callbacks exceeded their total wait deadline");
		}
	}
};

using ClipboardData = aegisub::subtitle_clipboard::Data;
namespace fields = aegisub::paste_over_policy;
class MemoryClipboard final : public RowClipboard {
	public:
	ClipboardData data;
	int reads = 0, writes = 0;
	bool fail_read = false;
	std::function<void()> on_read;
	ClipboardData Read() override {
		++reads;
		if (fail_read)
			throw std::runtime_error("controlled paste-over read failure");
		auto result = data;
		if (auto callback = std::exchange(on_read, {}))
			callback();
		return result;
	}
	void Write(ClipboardData const&) override {
		++writes;
		throw std::runtime_error("Paste Over wrote clipboard contents");
	}
};
constexpr auto RedBody = R"({\an7\pos(40,40)\bord0\shad0\1c&H0000FF&\p1}m 0 0 l 80 0 80 60 0 60)";
constexpr auto BlueBody = R"({\an7\pos(40,40)\bord0\shad0\1c&HFF0000&\p1}m 0 0 l 80 0 80 60 0 60)";
constexpr auto UnicodeBody = R"({\i1}字幕 🌏, café\N二行目)";
ClipboardData SourceData() {
	return {.text = "plain fallback must not win", .exact = std::string("Comment: 9,0:00:01.234,0:00:02.789,Default,Source A,91,92,93,source-a,") + BlueBody + "\nDialogue: 8,0:00:03.007,0:00:04.591,Fancy,Source B,81,82,83,source-b," + UnicodeBody + "\n", .folds = "0 1 1\n"};
}
void Fixtures() {
	std::ofstream out("paste-over.ass", std::ios::binary);
	out << R"([Script Info]
Title: Paste Over fixture
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
ScaledBorderAndShadow: yes
YCbCr Matrix: TV.601
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,32,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
Style: Fancy,Arial,32,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 2,0:00:01.00,0:00:02.00,Fancy,Target A,11,12,13,target-a,)"
		<< RedBody << '\n'
		<< "Comment: 4,0:00:03.00,0:00:04.50,Default,Target B,21,22,23,target-b,original comment\n"
		<< "Dialogue: 6,0:00:05.00,0:00:06.50,Default,Target C,31,32,33,target-c,original third\n"
		<< "Dialogue: 7,0:00:07.00,0:00:08.50,Default,Target D,41,42,43,target-d,original fourth\n"
		<< "Dialogue: 3,0:00:09.00,0:00:10.50,Default,Target E,51,52,53,target-e,original fifth\n";
	Require(static_cast<bool>(out), "Cannot write Paste Over fixture");
	out.close();
	auto folded = ReadAssFileForCore("paste-over.ass", "UTF-8");
	auto extra = folded.AddExtradata("paste-over.test", "keep destination payload");
	folded.Events.front().ExtradataIds = std::vector<uint32_t>{extra};
	Require(folded.Folding().Create(folded, 0, 1, true), "Cannot prepare destination fold");
	AssWriteOptions options;
	options.write_extradata = true;
	WriteAssFileForCore(&folded, "paste-over-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	std::ofstream("paste-over-empty.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	std::ofstream video("paste-over.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string y(320 * 180, 16), uv(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 300; ++frame)
		video << "FRAME\n"
			  << y << uv;
	Require(static_cast<bool>(video), "Cannot write Paste Over video");
}
void SelectRows(SubtitleDocument& document, std::vector<int> const& selected, int active) {
	document.SelectMouse(selected.front());
	for (std::size_t i = 1; i < selected.size(); ++i)
		document.SelectMouse(selected[i], {.ctrl = true});
	document.SelectMouse(active, {.alt = true});
}
void ExpectedSource(LineState& line, int index) {
	if (index == 0) {
		line.start = 1234;
		line.end = 2789;
		line.layer = 9;
		line.comment = true;
		line.margins = {91, 92, 93};
		line.style = "Default";
		line.actor = "Source A";
		line.effect = "source-a";
		line.text = BlueBody;
	}
	else {
		line.start = 3007;
		line.end = 4591;
		line.layer = 8;
		line.comment = false;
		line.margins = {81, 82, 83};
		line.style = "Fancy";
		line.actor = "Source B";
		line.effect = "source-b";
		line.text = UnicodeBody;
	}
}
HWND Handle(GuiWindow *window) {
	Require(window && window->GetNativeWindow(), "Expected native Paste Over window");
	return windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
}
void DrainClose(HWND handle) {
	MSG message{};
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Owned dialog close exceeded finite dispatch bound");
}
class PasteOverSmoke {
	std::ofstream report{"paste-over-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<MemoryClipboard> clipboard = std::make_shared<MemoryClipboard>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	std::string failure;
	bool completed = false;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	static void Click(GuiButton *button) {
		Require(button && button->GetEnabled(), "Expected Paste Over control is disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		// Match GuiButton::CheckAndClick: selectable controls toggle in AfterClicked.
		button->BeforeClicked.Execute(event);
		button->Clicked.Execute(event);
		button->AfterClicked.Execute(event);
	}
	GuiToolstripButton *TopMenu(char const *name) {
		for (vl::vint index = 0; index < window->GetChildrenCount(); ++index)
			if (auto *layout = dynamic_cast<WorkspaceLayout *>(window->GetChild(index)))
				return layout->GetMenuView().top_level.at(name);
		throw std::runtime_error("Workspace has no generated menu layout");
	}
	void Click(EditorAction action) { Click(workspace->Editor().GetButton(action)); }
	void WaitFrame(uint64_t before, int frame) {
		queue.Until([&] {auto const& state=workspace->Video().Snapshot();return workspace->Video().DebugAcceptedFrameCount()>before && state.displayed_frame==frame && !state.frame_pending && state.subtitles_ready && !state.subtitles_pending; });
	}
	std::vector<unsigned char> Capture() {
		for (int phase = 0; phase < 2; ++phase) {
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		}
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto state = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		Require(state.width > 0 && state.height > 0 && state.visible && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4, "No completed native video surface");
		return pixels;
	}
	static void Color(std::vector<unsigned char> const& pixels, bool blue) {
		std::size_t lit = 0;
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
			if (pixels[i + (blue ? 2 : 0)] > 100 && pixels[i + (blue ? 0 : 2)] < 20)
				++lit;
		Require(lit > 1000, blue ? "Blue vector subtitle not rendered" : "Red vector subtitle not rendered");
	}
	void Grid() {
		window->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto *grid = workspace->Editor().GetGrid();
		auto state = grid->DebugSnapshot();
		auto lines = Lines(document);
		Require(state.total_rows == document.RowCount() && state.active_row == document.ActiveRow() && state.selected_rows == document.SelectedRows() && !state.visible_row_indices.empty(), "Paste Over left stale native grid selection");
		std::vector<int> painted;
		for (int row : state.visible_row_indices) {
			auto const& line = lines.at(static_cast<std::size_t>(row));
			auto *style = grid->GetArranger()->GetVisibleStyle(row);
			Require(style && style->GetFont().bold == (row == document.ActiveRow()), "Paste Over lost native active-row style");
			std::vector<std::string> labels;
			RenderedLabels(style, labels);
			Require(labels.size() == 8, "Paste Over native row does not expose exactly eight cells");
			Require(std::vector<std::string>{labels[0], labels[1], labels[2], labels[3], labels[5], labels[6], labels[7]} == std::vector<std::string>{std::to_string(row + 1), std::to_string(line.layer), agi::Time(line.start).GetAssFormatted(), agi::Time(line.end).GetAssFormatted(), line.style, line.actor, line.text}, "Paste Over retained stale native grid cell labels");
			if (std::ranges::find(document.SelectedRows(), row) != document.SelectedRows().end())
				painted.push_back(row);
		}
		Require(state.visible_selected_rows == painted, "Paste Over painted the wrong selected rows");
	}
	void Open() {
		if (document.IsModified() || workspace->Editor().HasDraft())
			dialogs->decisions.push_back(agi::InteractionResult::No);
		dialogs->open_path = "paste-over.ass";
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.Path() == "paste-over.ass", "Paste Over fixture did not load");
		if (workspace->Video().Snapshot().loaded)
			WaitFrame(before, 25);
	}
	PasteOverDialog *Dialog() {
		auto *dialog = workspace->Editor().GetPasteOverDialog();
		Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "Paste Over did not open an actual native modal dialog");
		Require(!window->GetEnabled() && IsWindow(Handle(dialog->GetWindow())), "Paste Over dialog did not disable its native owner");
		return dialog;
	}
	void Menu() {
		auto native_click = [](aegisub::gacui::smoke::OwnedKeyIo& io, GuiButton *button) {
			auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
			Require(button->GetEnabled() && button->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
					"Native Paste Over menu input addressed a disabled, hidden or empty control");
			io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto& editor = workspace->Editor();
		auto *root = TopMenu("Edit");
		Require(root->GetEnabled() && root->GetText() == L"Edit", "Edit popup disabled or misidentified");
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::OwnedKeyIo main_io(*window);
		native_click(main_io, root);
		auto *popup = root->GetToolstripSubMenu();
		Require(root->GetSubMenuOpening() && popup && popup->GetOpening(), "Native Edit input did not open its popup");
		popup->ForceCalculateSizeImmediately();
		auto *action = editor.GetButton(EditorAction::PasteOver);
		auto *fonts = editor.GetButton(EditorAction::CheckFonts);
		auto *subtitle_popup = TopMenu("Subtitle")->GetToolstripSubMenu();
		int paste_items = 0, font_items = 0;
		for (auto *item : popup->GetToolstripItems()) {
			paste_items += item == action;
		}
		for (auto *item : subtitle_popup->GetToolstripItems())
			font_items += item == fonts;
		auto state = editor.QueryCommand("edit/line/paste/over");
		Require(paste_items == 1 && action->GetRelatedControlHost() == popup && action->GetText() == L"Paste Lines Over..." &&
					font_items == 1 && fonts->GetRelatedControlHost() == subtitle_popup && fonts->GetText() == L"Check fonts for missing glyphs...",
				"Paste Over and Check fonts are not owned by their actual Edit and Subtitle popups: paste_items=" + std::to_string(paste_items) +
					" paste_host=" + std::to_string(action->GetRelatedControlHost() == popup) + " paste_caption=" + FromGac(action->GetText()) +
					" font_items=" + std::to_string(font_items) + " font_host=" + std::to_string(fonts->GetRelatedControlHost() == subtitle_popup) + " font_caption=" + FromGac(fonts->GetText()));
		Require(action->GetEnabled() && state.exists && state.enabled,
				"Paste Over command is disabled before native selection: button=" + std::to_string(action->GetEnabled()) +
					" exists=" + std::to_string(state.exists) + " queried_enabled=" + std::to_string(state.enabled) +
					" owner=" + std::to_string(window->GetEnabled()) + " commands_blocked=" + std::to_string(editor.CommandsBlocked()));
		aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
		native_click(popup_io, action);
		DrainPopupCloses(root);
		Require(!root->GetSubMenuOpening() && !popup->GetOpening(), "Native Paste Over selection did not close Edit");
	}

	void Close(PasteOverAction action) {
		auto *dialog = Dialog();
		auto handle = Handle(dialog->GetWindow());
		Click(dialog->GetButton(action));
		DrainClose(handle);
		queue.Flush();
		Require(!workspace->Editor().GetPasteOverDialog()->IsOpen() && window->GetEnabled(), "Closing Paste Over did not restore its owner");
	}
	void Mask(std::vector<bool> const& expected) {
		auto *dialog = Dialog();
		Require(expected.size() == 11, "Invalid smoke mask");
		std::string actual_bits, expected_bits;
		actual_bits.reserve(expected.size());
		expected_bits.reserve(expected.size());
		for (std::size_t i = 0; i < expected.size(); ++i) {
			actual_bits.push_back(dialog->GetField(i)->GetSelected() ? '1' : '0');
			expected_bits.push_back(expected[i] ? '1' : '0');
		}
		for (std::size_t i = 0; i < expected.size(); ++i)
			Require(dialog->GetField(i)->GetSelected() == expected[i], std::string("Native Paste Over preset selected the wrong field index=").append(std::to_string(i)).append(" expected=").append(expected_bits).append(" actual=").append(actual_bits));
	}
	void ModelMapping();
	void ModelFallback();
	void OpenWorkspace();
	void DialogPresets();
	void ApplyAndHistory();
	void Mismatch();
	void Guards();
	void Lifetime();

	public:
	~PasteOverSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};
void PasteOverSmoke::ModelMapping() {
	SubtitleDocument model;
	model.Load("paste-over-fold.ass");
	auto original = Lines(model);
	auto source = SourceData();
	SelectRows(model, {0}, 2);
	SubtitleTextSelection caret{.insertion_point = 5, .selection_start = 1, .selection_end = 5};
	model.SetTextSelection(caret);
	auto preview = model.PreviewPasteOver(2);
	Require(preview.targets == std::vector<int>{2, 3} && preview.available_count == 3 && !preview.requires_confirmation, "Single selection did not map downward from active outside selection");
	auto revision = model.Revision();
	Require(model.PasteOverLines(source, std::vector<bool>(11, true)), "All-fields Paste Over was not applied");
	auto expected = original;
	ExpectedSource(expected[2], 0);
	ExpectedSource(expected[3], 1);
	Require(Lines(model) == expected && model.Revision() == revision + 1 && model.IsModified(), "Paste Over changed wrong fields, identities, extradata, or rows");
	Bookmark(model, 2, {0});
	Require(model.Undo() && Lines(model) == original && !model.CanUndo() && !model.IsModified(), "Paste Over Undo was not one exact transaction");
	Bookmark(model, 2, {0}, caret);
	Require(model.Redo() && Lines(model) == expected, "Paste Over Redo changed destination identities");
	Require(model.Undo(), "Cannot reset model Paste Over");
	SelectRows(model, {0, 3}, 4);
	model.SetTextSelection(caret);
	preview = model.PreviewPasteOver(2);
	Require(preview.targets == std::vector<int>{0, 3} && preview.available_count == 2 && !preview.requires_confirmation, "Multiple sparse targets were expanded into consecutive rows");
	Require(model.PasteOverLines(source, std::vector<bool>(11, true)), "Sparse Paste Over failed");
	expected = original;
	ExpectedSource(expected[0], 0);
	ExpectedSource(expected[3], 1);
	Require(Lines(model) == expected, "Sparse Paste Over changed a gap row or destination extradata");
	Bookmark(model, 4, {0, 3}, caret);
	AssFile copy(*model.ReadOnlyFile());
	auto groups = copy.Folding().Groups();
	Require(groups.size() == 1 && groups[0].start == 0 && groups[0].end == 1, "Paste Over imported source folds or changed destination folding");
	model.SaveAs("paste-over-model-saved.ass");
	auto saved = ReadAssFileForCore("paste-over-model-saved.ass", "UTF-8");
	Require(saved.GetScriptInfo("Title") == "Paste Over fixture" && saved.GetStyles() == std::vector<std::string>{"Default", "Fancy"} && ReadBytes("paste-over-model-saved.ass").find("keep destination payload") != std::string::npos, "Paste Over lost document metadata, style definitions or extradata payload");
	Require(model.Undo() && Lines(model) == original && model.IsModified(), "Undo across saved Paste Over lost original rows");
	Require(model.Redo() && Lines(model) == expected && !model.IsModified(), "Redo did not return to saved Paste Over checkpoint");
	Pass("PasteOverModelMapsExactFieldsAndPreservesDestinationIdentity");
}
void PasteOverSmoke::ModelFallback() {
	SubtitleDocument model;
	model.Load("paste-over.ass");
	auto original = Lines(model);
	auto revision = model.Revision();
	auto source = SourceData();
	Require(!model.PasteOverLines(source, std::vector<bool>(11, false)), "None fields performed a mutation");
	auto same = model.CopySelectedLines(agi::vfr::Framerate());
	Require(!model.PasteOverLines(same, std::vector<bool>(11, true)), "Unchanged fields created history");
	Require(!model.PasteOverLines({}, std::vector<bool>(11, true)) && Lines(model) == original && model.Revision() == revision && !model.CanUndo() && !model.IsModified(), "Empty/None/equal Paste Over changed revision/history");
	ClipboardData fallback{.text = std::string("  ") + UnicodeBody + "  \nplain second\n", .exact = "invalid exact payload", .folds = "0 1 1\n"};
	std::vector<bool> text(11, false);
	text[10] = true;
	Require(model.PasteOverLines(fallback, text), "Malformed exact did not fall back to plain rows");
	auto expected = original;
	expected[0].text = UnicodeBody;
	expected[1].text = "plain second";
	Require(Lines(model) == expected, "Text-only fallback replaced timing/metadata or ignored plain trimming");
	Require(model.Undo() && Lines(model) == original, "Plain fallback undo failed");
	std::vector<bool> times(11, false);
	times[2] = times[3] = true;
	Require(model.PasteOverLines(fallback, times), "Plain fallback times failed");
	expected = original;
	expected[0].start = expected[0].end = expected[1].start = expected[1].end = 0;
	Require(Lines(model) == expected, "Plain fallback did not use zero timing exclusively for selected fields");
	SubtitleDocument empty;
	empty.Load("paste-over-empty.ass");
	Require(!empty.PasteOverLines(source, std::vector<bool>(11, true)) && empty.RowCount() == 0 && !empty.CanUndo(), "Paste Over inserted into an empty document");
	SubtitleDocument absent;
	Require(!absent.PasteOverLines(source, std::vector<bool>(11, true)) && !absent.HasDocument() && absent.Revision() == 0, "Paste Over implicitly created a document");
	Pass("PasteOverModelFallbackAndNoOpsDoNotCreateHistory");
}
void PasteOverSmoke::OpenWorkspace() {
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(820, 840));
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, [](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(); }, [](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source); }, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	Open();
	dialogs->open_path = "paste-over.y4m";
	Click(workspace->Video().GetButton(VideoAction::Open));
	queue.Until([&] {auto const& state=workspace->Video().Snapshot();return state.loaded&&state.subtitles_ready&&!state.subtitles_pending&&!state.frame_pending&&state.displayed_frame==25; });
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "TV.601", [&] { return queue.Flush(); });
	if (!workspace->IsVideoDetached())
		smoke::SettleInitialDockedVideoLayout(*workspace, *window, [&] { return queue.Flush(); });
	Require(errors.empty() && clipboard->reads == 0 && clipboard->writes == 0, "Idle workspace accessed clipboard or reported errors");
}
void PasteOverSmoke::DialogPresets() {
	OpenWorkspace();
	clipboard->data = SourceData();
	auto original = Lines(document);
	auto revision = document.Revision();
	auto pixels = Capture();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	smoke::RecordVideoScrollGeometry("paste-over-scroll-geometry.txt", "presets-baseline", workspace->Video().GetDisplayComposition(), *window);
	std::vector<bool> initial(11, false);
	initial[1] = initial[5] = true;
	OPT_SET("Tool/Paste Lines Over/Fields")->SetListBool(initial);
	workspace->Editor().GetTextEditor()->SetCaret(TextPos(0, 2), TextPos(0, 7));
	Menu();
	auto *dialog = Dialog();
	Mask(initial);
	std::array labels{L"Comment", L"Layer", L"Start time", L"End time", L"Style", L"Actor", L"Margin left", L"Margin right", L"Margin vertical", L"Effect", L"Text"};
	for (std::size_t i = 0; i < labels.size(); ++i)
		Require(dialog->GetField(i)->GetText() == labels[i] && dialog->GetField(i)->GetBoundsComposition()->GetParent() != nullptr, "Native field order/label differs from shared field mask");
	// Inspect actual laid-out compositions at the declared client size, not
	// only accessor existence or a physical window-resize request.
	dialog->GetWindow()->SetClientSize(Size(400, 500));
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto actual_client_size = dialog->GetWindow()->GetClientSize();
	Require(actual_client_size.x >= 400 && actual_client_size.y >= 500, "Native Paste Over window is smaller than its declared minimum client size");
	auto client = dialog->GetWindow()->GetContainerComposition()->GetGlobalBounds();
	std::vector<GuiControl *> controls;
	controls.reserve(18);
	for (std::size_t i = 0; i < labels.size(); ++i)
		controls.push_back(dialog->GetField(i));
	for (auto action : {PasteOverAction::All, PasteOverAction::None, PasteOverAction::Times, PasteOverAction::Text, PasteOverAction::Apply, PasteOverAction::Cancel})
		controls.push_back(dialog->GetButton(action));
	int instructions = 0;
	for (vl::vint i = 0; i < dialog->GetWindow()->GetChildrenCount(); ++i) {
		if (auto *label = dynamic_cast<GuiLabel *>(dialog->GetWindow()->GetChild(i))) {
			Require(label->GetText() == L"Choose fields to replace in the target rows:", "Field chooser has an unexpected instruction label");
			controls.push_back(label);
			++instructions;
		}
	}
	Require(instructions == 1, "Field chooser omitted its actual instruction label");
	auto describe_bounds = [](Rect const& bounds) {
		return "[" + std::to_string(bounds.x1) + "," + std::to_string(bounds.y1) + "," + std::to_string(bounds.x2) + "," + std::to_string(bounds.y2) + "]";
	};
	std::ofstream layout("paste-over-layout.txt");
	layout << "Client " << describe_bounds(client) << '\n';
	for (auto *control : controls)
		layout << FromGac(control->GetText()) << ' ' << describe_bounds(control->GetBoundsComposition()->GetGlobalBounds()) << '\n';
	layout.close();
	aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "paste-over-fields.bmp");
	Require(static_cast<bool>(layout), "Cannot write actual native dialog layout evidence");
	std::vector<std::pair<std::string, Rect>> seen;
	seen.reserve(controls.size());
	for (auto *control : controls) {
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto name = FromGac(control->GetText());
		Require(control->GetEnabled() && control->GetBoundsComposition()->GetEventuallyVisible() && control->GetRelatedControlHost() == dialog->GetWindow(),
				std::string("Native Paste Over control is not reachable in its dialog: ").append(name));
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= client.x1 && bounds.y1 >= client.y1 && bounds.x2 <= client.x2 && bounds.y2 <= client.y2,
				std::string("Native Paste Over control clips outside its declared client layout: ").append(name).append(describe_bounds(bounds)).append(" client=").append(describe_bounds(client)));
		for (auto const& [previous_name, previous] : seen)
			Require(std::max(bounds.x1, previous.x1) >= std::min(bounds.x2, previous.x2) || std::max(bounds.y1, previous.y1) >= std::min(bounds.y2, previous.y2),
					std::string("Native Paste Over controls overlap at the declared client size: ").append(name).append(describe_bounds(bounds)).append(" and ").append(previous_name).append(describe_bounds(previous)));
		seen.emplace_back(std::move(name), bounds);
	}
	Click(dialog->GetButton(PasteOverAction::All));
	Mask(std::vector<bool>(11, true));
	Click(dialog->GetButton(PasteOverAction::None));
	Mask(std::vector<bool>(11, false));
	Click(dialog->GetButton(PasteOverAction::Times));
	std::vector<bool> times(11, false);
	times[2] = times[3] = true;
	Mask(times);
	Click(dialog->GetButton(PasteOverAction::Text));
	std::vector<bool> text(11, false);
	text[10] = true;
	Mask(text);
	Click(dialog->GetField(0));
	text[0] = true;
	Mask(text);
	Close(PasteOverAction::Cancel);
	Require(OPT_GET("Tool/Paste Lines Over/Fields")->GetListBool() == initial, "Cancel persisted unaccepted field choices");
	Menu();
	dialog = Dialog();
	Mask(initial);
	auto handle = Handle(dialog->GetWindow());
	dialog->GetWindow()->Close();
	DrainClose(handle);
	queue.Flush();
	Require(!dialog->IsOpen() && window->GetEnabled(), "Window-close failed to cancel native modality");
	Menu();
	dialog = Dialog();
	GuiKeyEventArgs escape(dialog->GetWindow()->GetBoundsComposition());
	escape.code = VKEY::KEY_ESCAPE;
	dialog->GetWindow()->GetBoundsComposition()->GetEventReceiver()->previewKey.Execute(escape);
	Require(escape.handled, "Escape did not cancel the field chooser");
	DrainClose(Handle(dialog->GetWindow()));
	queue.Flush();
	Require(!dialog->IsOpen() && window->GetEnabled(), "Escape left the owner modal-disabled");
	auto const actual_lines = Lines(document);
	auto const actual_pixels = Capture();
	smoke::RecordVideoScrollGeometry("paste-over-scroll-geometry.txt", "presets-final", workspace->Video().GetDisplayComposition(), *window);
	auto const actual_accepted = workspace->Video().DebugAcceptedFrameCount();
	if (actual_lines != original || document.Revision() != revision || document.IsModified() || document.CanUndo() || actual_pixels != pixels || actual_accepted != accepted) {
		std::ofstream diagnostic("paste-over-presets-failure.txt");
		diagnostic << "lines_equal=" << (actual_lines == original) << " original_rows=" << original.size() << " actual_rows=" << actual_lines.size()
				   << "\nexpected_revision=" << revision << " actual_revision=" << document.Revision()
				   << "\nmodified=" << document.IsModified() << " can_undo=" << document.CanUndo()
				   << "\npixels_equal=" << (actual_pixels == pixels) << " expected_pixel_bytes=" << pixels.size() << " actual_pixel_bytes=" << actual_pixels.size()
				   << "\nexpected_accepted=" << accepted << " actual_accepted=" << actual_accepted << '\n';
	}
	Require(actual_lines == original && document.Revision() == revision && !document.IsModified() && !document.CanUndo() && actual_pixels == pixels && actual_accepted == accepted, "Preset/cancel/close edited rows, history or media");
	Require(workspace->Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && workspace->Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 7) && clipboard->reads == 3 && clipboard->writes == 0, "Cancelled chooser altered caret or clipboard transport");
	Pass("PasteOverNativeDialogPresetsCancelAndClosePreserveState");
}
void PasteOverSmoke::ApplyAndHistory() {
	Open();
	clipboard->data = SourceData();
	auto original = Lines(document);
	auto red = Capture();
	Color(red, false);
	auto& editor = workspace->Editor();
	editor.GetTextEditor()->SetCaret(TextPos(0, 2), TextPos(0, 7));
	auto reads = clipboard->reads;
	Menu();
	auto *dialog = Dialog();
	// The chooser must retain its one captured read, even if the external
	// transport contents change while the user is choosing fields.
	clipboard->data = {.text = "late clipboard replacement", .exact = {}, .folds = {}};
	Click(dialog->GetButton(PasteOverAction::Text));
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Close(PasteOverAction::Apply);
	WaitFrame(before, 25);
	auto expected = original;
	expected[0].text = BlueBody;
	expected[1].text = UnicodeBody;
	Require(Lines(document) == expected && clipboard->reads == reads + 1, "Text preset copied unchecked fields or reread clipboard");
	Grid();
	auto blue = Capture();
	Color(blue, true);
	Require(blue != red, "Paste Over did not refresh rendered subtitle colors");
	Bookmark(document, 0, {0});
	Require(FromGac(editor.GetTextEditor()->GetText()) == BlueBody && editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 0) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 0), "Accepted text did not reset the changed active-body caret");
	std::vector<bool> text(11, false);
	text[10] = true;
	Require(OPT_GET("Tool/Paste Lines Over/Fields")->GetListBool() == text, "Accepted native preset was not persisted");
	document.SaveAs("paste-over-gui-saved.ass");
	Require(!document.IsModified(), "Saved Paste Over did not establish clean checkpoint");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Grid();
	Require(Lines(document) == original && Capture() == red && document.IsModified() && !document.CanUndo(), "Undo did not restore exact native cells/media in one step");
	Require(editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7), "Paste Over Undo lost original caret");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 25);
	Grid();
	Require(Lines(document) == expected && Capture() == blue && !document.IsModified() && clipboard->reads == reads + 1, "Redo did not restore accepted rows/pixels/checkpoint without clipboard reread");
	auto revision = document.Revision();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	clipboard->data = SourceData();
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::None));
	Close(PasteOverAction::Apply);
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::Text));
	Close(PasteOverAction::Apply);
	Require(document.Revision() == revision && !document.IsModified() && Lines(document) == expected && workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == blue, "None or unchanged native application created history/media work");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Require(Lines(document) == original && !document.CanUndo(), "No-op native applies inserted hidden history steps");
	Open();
	clipboard->data = SourceData();
	original = Lines(document);
	reads = clipboard->reads;
	Menu();
	dialog = Dialog();
	Click(dialog->GetButton(PasteOverAction::None));
	std::vector<bool> mixed(11, false);
	for (std::size_t index : {1u, 3u, 5u, 7u, 9u}) {
		Click(dialog->GetField(index));
		mixed[index] = true;
	}
	Mask(mixed);
	before = workspace->Video().DebugAcceptedFrameCount();
	Close(PasteOverAction::Apply);
	WaitFrame(before, 25);
	expected = original;
	expected[0].layer = 9;
	expected[0].end = 2789;
	expected[0].actor = "Source A";
	expected[0].margins[1] = 92;
	expected[0].effect = "source-a";
	expected[1].layer = 8;
	expected[1].end = 4591;
	expected[1].actor = "Source B";
	expected[1].margins[1] = 82;
	expected[1].effect = "source-b";
	Require(Lines(document) == expected && clipboard->reads == reads + 1 && OPT_GET("Tool/Paste Lines Over/Fields")->GetListBool() == mixed,
			"Mixed native fields changed unchecked content, unrelated rows or transport/persistence");
	Grid();
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Require(Lines(document) == original && !document.CanUndo(), "Mixed native fields did not undo as one exact transaction");
	Pass("PasteOverNativeMixedFieldsPreserveUncheckedContent");
	Open();
	clipboard->data = SourceData();
	original = Lines(document);
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::All));
	before = workspace->Video().DebugAcceptedFrameCount();
	Close(PasteOverAction::Apply);
	WaitFrame(before, 25);
	Grid();
	expected = original;
	ExpectedSource(expected[0], 0);
	ExpectedSource(expected[1], 1);
	Require(Lines(document) == expected, "All preset failed to apply each checkbox field with exact milliseconds");
	auto black = Capture();
	for (std::size_t i = 0; i + 3 < black.size(); i += 4)
		Require(black[i] == 0 && black[i + 1] == 0 && black[i + 2] == 0, "Comment field did not remove active subtitle pixels");
	Pass("PasteOverNativeApplyUpdatesCellsMediaAndSharedHistory");
}
void PasteOverSmoke::Mismatch() {
	Open();
	clipboard->data = SourceData();
	SelectRows(document, {4}, 4);
	auto original = Lines(document);
	auto revision = document.Revision();
	auto prompts = dialogs->requests.size();
	auto reads = clipboard->reads;
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Menu();
	Require(dialogs->requests.size() == prompts + 1 && (!workspace->Editor().GetPasteOverDialog() || !workspace->Editor().GetPasteOverDialog()->IsOpen()) && Lines(document) == original && document.Revision() == revision && !document.CanUndo(), "Mismatch cancellation opened a field dialog or changed rows/history");
	auto const& request = dialogs->requests.back();
	Require(request.buttons == agi::InteractionButtons::YesNo && request.icon == agi::InteractionIcon::Warning && request.message.find("Clipboard line count: 2") != std::string::npos && request.message.find("Available target line count: 1") != std::string::npos, "Mismatch warning has wrong buttons, severity or actual counts");
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::Text));
	Close(PasteOverAction::Apply);
	auto expected = original;
	expected[4].text = BlueBody;
	Require(Lines(document) == expected && document.RowCount() == 5 && clipboard->reads == reads + 2, "Confirmed excess paste inserted rows, wrapped targets or reread clipboard");
	Bookmark(document, 4, {4});
	Open();
	SelectRows(document, {0, 2, 4}, 0);
	clipboard->data = SourceData();
	original = Lines(document);
	revision = document.Revision();
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Menu();
	Require(Lines(document) == original && document.Revision() == revision && !document.CanUndo(), "Sparse short-source cancellation changed state");
	Require(dialogs->requests.back().message.find("Available target line count: 3") != std::string::npos, "Sparse mismatch used document remaining count instead of selected count");
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::Text));
	Close(PasteOverAction::Apply);
	expected = original;
	expected[0].text = BlueBody;
	expected[2].text = UnicodeBody;
	Require(Lines(document) == expected && document.SelectedRows() == std::vector<int>{0, 2, 4} && document.ActiveRow() == 0, "Confirmed sparse partial paste changed gaps, trailing target or selected identities");
	Grid();
	Pass("PasteOverMismatchConfirmationUsesActualTargetCounts");
}
void PasteOverSmoke::Guards() {
	Open();
	clipboard->data = SourceData();
	auto& editor = workspace->Editor();
	auto *body = editor.GetTextEditor();
	auto live_before = workspace->Video().DebugAcceptedFrameCount();
	body->SetText(L"paste-over live body");
	WaitFrame(live_before, 25);
	Require(!editor.HasDraft() && document.ActiveText() == "paste-over live body" && editor.GetButton(EditorAction::PasteOver)->GetEnabled(), "Live body required Apply before Paste Over");
	editor.GetStartEditor()->SetText(L"invalid paste-over time");
	body->SetCaret(TextPos(0, 2), TextPos(0, 7));
	auto original = Lines(document);
	auto revision = document.Revision();
	auto reads = clipboard->reads;
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto pixels = Capture();
	auto guarded = [&] {Require(!editor.GetButton(EditorAction::PasteOver)->GetEnabled()&&!editor.PasteOverLines()&&clipboard->reads==reads,"Draft/load Paste Over accessed clipboard or opened dialog");Require(Lines(document)==original&&document.Revision()==revision&&body->GetText()==L"paste-over live body"&&body->GetCaretBegin()==TextPos(0,2)&&body->GetCaretEnd()==TextPos(0,7)&&workspace->Video().DebugAcceptedFrameCount()==accepted&&Capture()==pixels,"Blocked Paste Over changed draft/history/media"); };
	guarded();
	dialogs->open_path = "paste-over-empty.ass";
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Click(EditorAction::Open);
	Require(loader.IsLoading(), "Loading guard has no pending document");
	guarded();
	Click(EditorAction::CancelLoad);
	loader.CancelAndWait();
	queue.Until([&] { return !loader.IsLoading(); });
	guarded();
	editor.DiscardTiming();
	Require(!editor.HasDraft() && FromGac(body->GetText()) == original[0].text, "Timing-only guard did not start from committed body text");
	auto clean_body = body->GetText();
	auto clean_begin = body->GetCaretBegin(), clean_end = body->GetCaretEnd();
	editor.GetStartEditor()->SetText(L"invalid timing-only draft");
	Require(editor.HasDraft() && !editor.GetButton(EditorAction::PasteOver)->GetEnabled() && !editor.PasteOverLines() && clipboard->reads == reads, "Timing-only draft did not block Paste Over before reading transport");
	Require(Lines(document) == original && document.Revision() == revision && document.CanUndo() && body->GetText() == clean_body && body->GetCaretBegin() == clean_begin && body->GetCaretEnd() == clean_end && workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels, "Timing-only guard changed committed state, body caret or accepted media");
	editor.DiscardTiming();
	Open();
	original = Lines(document);
	revision = document.Revision();
	auto error_count = errors.size();
	clipboard->fail_read = true;
	Menu();
	Require(errors.size() == error_count + 1 && Lines(document) == original && document.Revision() == revision && !document.CanUndo(), "Failed clipboard read mutated Paste Over targets");
	clipboard->fail_read = false;
	clipboard->on_read = [&] { document.SelectMouse(2); };
	Menu();
	Require(errors.size() == error_count + 2 && Lines(document) == original && document.ActiveRow() == 2 && !document.CanUndo(), "Reentrant clipboard read applied stale targets");
	SelectRows(document, {4}, 4);
	clipboard->on_read = {};
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	dialogs->on_request = [&] { document.SelectMouse(0); };
	Menu();
	Require(errors.size() == error_count + 3 && Lines(document) == original && document.ActiveRow() == 0 && !document.CanUndo(), "Reentrant mismatch confirmation applied stale targets");
	Menu();
	auto *dialog = Dialog();
	reads = clipboard->reads;
	Require(!editor.PasteOverLines() && !editor.RequestClose() && clipboard->reads == reads, "Open chooser allowed duplicate dialog/read or owner close");
	Click(dialog->GetButton(PasteOverAction::Text));
	document.SelectMouse(2);
	Close(PasteOverAction::Apply);
	Require(errors.size() == error_count + 4 && Lines(document) == original && document.ActiveRow() == 2 && !document.CanUndo(), "Asynchronous chooser applied after selection revision changed");
	Menu();
	Click(Dialog()->GetButton(PasteOverAction::Text));
	body->SetText(L"new live body while chooser open");
	auto live = original;
	live[2].text = "new live body while chooser open";
	auto const live_revision = document.Revision();
	Close(PasteOverAction::Apply);
	Require(errors.size() == error_count + 5 && Lines(document) == live && document.Revision() == live_revision && !editor.HasDraft() && body->GetText() == L"new live body while chooser open" && document.CanUndo(), "Asynchronous chooser overwrote a new live body or its history");
	dialogs->decisions.push_back(agi::InteractionResult::No);
	dialogs->open_path = "paste-over-empty.ass";
	Click(EditorAction::Open);
	queue.Until([&] { return !loader.IsLoading(); });
	reads = clipboard->reads;
	Require(document.RowCount() == 0 && !editor.GetButton(EditorAction::PasteOver)->GetEnabled() && !editor.PasteOverLines() && clipboard->reads == reads, "Empty document Paste Over accessed clipboard or inserted rows");
	Pass("PasteOverGuardsDraftsLoadsAndReentrantIntent");
}
void PasteOverSmoke::Lifetime() {
	Open();
	clipboard->data = SourceData();
	auto original = Lines(document);
	auto revision = document.Revision();
	auto errors_before = errors.size();
	Menu();
	auto *dialog = Dialog();
	Click(dialog->GetButton(PasteOverAction::Text));
	auto handle = Handle(dialog->GetWindow());
	Click(dialog->GetButton(PasteOverAction::Apply));
	Click(dialog->GetButton(PasteOverAction::Cancel));
	DrainClose(handle);
	Require(dialog->IsOpen() && window->GetEnabled() && Lines(document) == original && document.Revision() == revision, "Native close applied before deferred callback or left owner disabled");
	workspace.reset();
	queue.Flush();
	Require(Lines(document) == original && document.Revision() == revision && !document.CanUndo() && errors.size() == errors_before && !IsWindow(handle), "Destroyed editor applied queued Paste Over or leaked dialog HWND");
	SubtitleDocument local;
	local.Load("paste-over.ass");
	SubtitleLoader local_loader;
	GuiWindow owner(theme::ThemeName::Window);
	owner.SetClientSize(Size(800, 600));
	auto editor = std::make_unique<EditorWindow>(owner, local, local_loader, dialogs, dialogs, [&](auto const& error) { errors.push_back(Describe(error)); }, nullptr, clipboard);
	owner.ShowDeactivated();
	auto local_original = Lines(local);
	auto local_revision = local.Revision();
	Require(editor->PasteOverLines(), "Cannot open lifetime field chooser");
	auto *active = editor->GetPasteOverDialog();
	auto active_handle = Handle(active->GetWindow());
	Require(active->IsOpen() && !owner.GetEnabled(), "Lifetime fixture is not modal");
	editor.reset();
	queue.Flush();
	Require(owner.GetEnabled() && !IsWindow(active_handle) && Lines(local) == local_original && local.Revision() == local_revision && !local.CanUndo() && errors.size() == errors_before, "Destroying active chooser failed to restore owner or changed document");
	Pass("PasteOverDialogLifetimeRejectsQueuedAcceptance");
}
void PasteOverSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create Paste Over report");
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
	Require(runtime.Initialize(std::move(options), error), "Paste Over runtime failed: " + error);
	OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
	OPT_SET("App/Auto/Load Linked Files")->SetInt(0);
	Fixtures();
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {try{ModelMapping();ModelFallback();DialogPresets();ApplyAndHistory();Mismatch();Guards();Lifetime();Require(errors.size()==5&&dialogs->decisions.empty()&&clipboard->writes==0,"Paste Over left unexpected errors, unused decisions or clipboard writes");completed=true;}catch(...){failure=Describe(std::current_exception());loader.CancelAndWait();workspace.reset();}driver.Close(); }, 0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Paste Over smoke did not complete");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		PasteOverSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("paste-over-result.txt", std::ios::app) << "STATUS failed\n"
															  << Describe(std::current_exception()) << '\n';
	}
}
