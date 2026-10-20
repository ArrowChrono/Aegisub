#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "gacui_owned_io.h"
#include "gacui_grid_content_observation.h"
#include "gacui_video_property_prompt.h"

#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "subtitle_grid_folding.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "subtitle_clipboard.h"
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
		return "Unexpected document-operations exception";
	}
}
std::string ReadBytes(agi::fs::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	Require(static_cast<bool>(stream), "Could not read document-operations artifact");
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
	bool operator==(LineState const&) const = default;
};
std::vector<LineState> Lines(SubtitleDocument const& document) {
	std::vector<LineState> result;
	if (auto *file = document.ReadOnlyFile()) {
		for (auto const& line : file->Events) {
			Require(std::cmp_equal(line.Row, result.size()), "Structural edit left stale dialogue row indices");
			result.push_back({.id = line.Id, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .layer = line.Layer, .comment = line.Comment, .margins = line.Margin, .style = line.Style.get(), .actor = line.Actor.get(), .effect = line.Effect.get(), .text = line.Text.get()});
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
	void Play(int64_t, int64_t) override { throw std::runtime_error("Unexpected audible playback request in document smoke"); }
	void PlayWithCancellation(int64_t, int64_t, std::stop_token const&) override { throw std::runtime_error("Document operations unexpectedly started playback"); }
	void Stop() override {}
	bool IsPlaying() override { return false; }
	void SetVolume(double) override {}
	int64_t GetEndPosition() override { return 0; }
	int64_t GetCurrentPosition() override { return 0; }
	void SetEndPosition(int64_t) override {}
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path, save_path;
	std::deque<agi::InteractionResult> decisions;
	int prompts = 0, saves = 0;
	std::string suggested;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return open_path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(request.prompt_overwrite, "ASS save disabled overwrite prompt");
		++saves;
		suggested = request.default_filename;
		return save_path;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected folder dialog"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel && !decisions.empty(), "Unexpected New/Open discard prompt");
		++prompts;
		auto answer = decisions.front();
		decisions.pop_front();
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
bool SameData(ClipboardData const& left, ClipboardData const& right) {
	return left.text == right.text && left.exact == right.exact && left.folds == right.folds;
}
class MemoryClipboard final : public RowClipboard {
	public:
	ClipboardData data;
	bool fail_read = false, fail_write = false;
	int reads = 0, writes = 0;
	std::function<void()> on_read, on_write;
	ClipboardData Read() override {
		++reads;
		if (fail_read)
			throw std::runtime_error("controlled clipboard read failure");
		auto result = data;
		if (auto callback = std::exchange(on_read, {}))
			callback();
		return result;
	}
	void Write(ClipboardData const& value) override {
		++writes;
		if (fail_write)
			throw std::runtime_error("controlled clipboard write failure");
		data = value;
		if (auto callback = std::exchange(on_write, {}))
			callback();
	}
};
constexpr auto Body = R"({\an7\pos(30,35)\fs36}MMMM 字幕 🌏, café\N二行目)";
void Fixtures() {
	std::ofstream out("clipboard.ass", std::ios::binary);
	out << R"([Script Info]
Title: Clipboard fixture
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
Dialogue: 2,0:00:01.00,0:00:02.00,Fancy,語り手,11,12,13,review,)"
		<< Body << '\n'
		<< "Comment: 4,0:00:03.00,0:00:04.50,Default,Reviewer,21,22,23,note,Comment 日本語\n"
		<< "Dialogue: 6,0:00:05.00,0:00:06.50,Default,,0,0,0,,{\\an7\\pos(30,110)\\fs36\\c&H00FF00&}WWW\n";
	Require(static_cast<bool>(out), "Cannot create clipboard fixture");
	out.close();
	auto folded = ReadAssFileForCore("clipboard.ass", "UTF-8");
	Require(folded.Folding().Create(folded, 0, 1, true), "Cannot prepare clipboard fold fixture");
	AssWriteOptions options;
	options.write_extradata = true;
	WriteAssFileForCore(&folded, "clipboard-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	std::ofstream("clipboard-empty.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	std::ofstream video("clipboard.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string y(320 * 180, 16), uv(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 180; ++frame)
		video << "FRAME\n"
			  << y << uv;
	Require(static_cast<bool>(video), "Cannot create clipboard video fixture");
}
void PrepareExact(SubtitleDocument& document) {
	document.Load("clipboard-fold.ass");
	document.ApplyTiming(1234, 2789);
	document.SelectMouse(1);
	document.ApplyTiming(3007, 4591);
	document.SelectMouse(0);
	document.SelectMouse(1, {.ctrl = true});
	document.SelectMouse(2, {.alt = true});
	document.SetTextSelection({.insertion_point = 5, .selection_start = 1, .selection_end = 5});
}
void ExpectSameFields(LineState copy, LineState const& source) {
	Require(copy.id != source.id, "Pasted line reused the source ID");
	copy.id = source.id;
	Require(copy == source, "Pasted row did not preserve all source text/timing/style/metadata fields");
}
std::vector<SubtitleGridFolding::Group> Groups(SubtitleDocument const& document) {
	AssFile copy(*document.ReadOnlyFile());
	return copy.Folding().Groups();
}
std::vector<unsigned char> SourceViewportPixels(std::vector<unsigned char> const& pixels, aegisub::gacui::CompositedVideoSurfaceSnapshot const& surface) {
	auto const& viewport = surface.viewport;
	Require(surface.width > 0 && surface.height > 0 && pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 &&
				viewport.x >= 0 && viewport.y >= 0 && viewport.width > 0 && viewport.height > 0 && viewport.x + viewport.width <= surface.width &&
				viewport.y + viewport.height <= surface.height,
			"Complete source viewport does not lie inside its actual composited RGBA frame");
	std::vector<unsigned char> result;
	result.reserve(static_cast<std::size_t>(viewport.width) * viewport.height * 4);
	auto const first_row = surface.height - viewport.y - viewport.height;
	for (int row = 0; row < viewport.height; ++row) {
		auto const offset = (static_cast<std::size_t>(first_row + row) * surface.width + viewport.x) * 4;
		result.insert(result.end(), pixels.begin() + offset, pixels.begin() + offset + static_cast<std::size_t>(viewport.width) * 4);
	}
	return result;
}

class ClipboardSmoke {
	std::ofstream report{"clipboard-result.txt"};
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
	void Click(GuiButton *button) {
		Require(button->GetEnabled(), "Expected clipboard action was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}
	GuiToolstripButton *TopMenu(char const *name) {
		for (vl::vint index = 0; index < window->GetChildrenCount(); ++index)
			if (auto *layout = dynamic_cast<WorkspaceLayout *>(window->GetChild(index)))
				return layout->GetMenuView().top_level.at(name);
		throw std::runtime_error("Workspace has no generated menu layout");
	}
	void Click(EditorAction action) { Click(workspace->Editor().GetButton(action)); }
	void Menu(EditorAction action) {
		auto *root = TopMenu("Edit");
		Require(root->GetEnabled(), "Clipboard Edit popup is disabled");
		root->SetSubMenuOpening(true);
		root->GetToolstripSubMenu()->ForceCalculateSizeImmediately();
		Require(root->GetSubMenuOpening() && root->GetToolstripSubMenu()->GetOpening(), "Clipboard command has no actual native popup");
		bool found = false;
		for (auto *item : root->GetToolstripSubMenu()->GetToolstripItems())
			if (item == workspace->Editor().GetButton(action))
				found = true;
		Require(found, "Clipboard command accessor is not an actual Edit menu item");
		Click(action);
		root->SetSubMenuOpening(false);
		DrainPopupCloses(root);
	}
	void Select(int row, bool ctrl = false) {
		auto *grid = workspace->Editor().GetGrid();
		GuiItemMouseEventArgs event(grid->GetBoundsComposition());
		event.itemIndex = row;
		event.left = true;
		event.ctrl = ctrl;
		grid->ItemLeftButtonDown.Execute(event);
	}
	void WaitFrame(uint64_t before, int frame) {
		queue.Until([&] {auto const& state=workspace->Video().Snapshot();return workspace->Video().DebugAcceptedFrameCount()>before && state.displayed_frame==frame && !state.frame_pending && state.subtitles_ready && !state.subtitles_pending; });
	}
	std::vector<unsigned char> Capture() {
		for (int phase = 0; phase < 3; ++phase) {
			window->ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(*window);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		auto state = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		std::ofstream geometry("clipboard-video-frame-geometry.tsv", std::ios::app);
		auto const& video = workspace->Video().Snapshot();
		geometry << video.source_generation << '\t' << video.requested_frame << '\t' << video.displayed_frame << '\t' << video.frame_revision
				 << '\t' << workspace->Video().DebugAcceptedFrameCount() << '\t' << state.width << ',' << state.height << '\t'
				 << state.viewport.x << ',' << state.viewport.y << ',' << state.viewport.width << ',' << state.viewport.height
				 << '\t' << state.upload_revision << '\t' << state.drawn_revision;
		aegisub::gacui::WorkspaceLayout *owner = nullptr;
		for (GuiControl *control = workspace->Video().GetButton(VideoAction::Open); control && !owner; control = control->GetParent())
			owner = dynamic_cast<aegisub::gacui::WorkspaceLayout *>(control);
		if (owner) {
			auto const panel = owner->GetVideoPanelView();
			for (auto *control : std::array<GuiControl *, 3>{panel.content, panel.image_scroll, panel.display}) {
				auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
				geometry << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
			}
			auto const view = panel.image_scroll->GetViewSize();
			geometry << '\t' << view.x << ',' << view.y << '\t' << panel.activity->GetVisible();
		}
		geometry << '\n';
		Require(state.width > 0 && state.height > 0 && state.visible && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4, "Clipboard smoke has no actual completed video surface");
		return pixels;
	}
	static void Black(std::vector<unsigned char> const& pixels) {
		Require(!pixels.empty(), "Empty image is not proof of cleared subtitles");
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
			Require(pixels[i] == 0 && pixels[i + 1] == 0 && pixels[i + 2] == 0, "Clipboard edit retained obsolete subtitle glyphs");
	}
	void Grid(int count, int active, std::vector<int> const& selected, std::vector<std::string> const& expected_cps = {}) {
		window->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto *grid = workspace->Editor().GetGrid();
		auto state = grid->DebugSnapshot();
		auto lines = Lines(document);
		Require(OPT_GET("Subtitle/Character Counter/Ignore Whitespace")->GetBool() && OPT_GET("Subtitle/Character Counter/Ignore Punctuation")->GetBool() && !OPT_GET("Subtitle/Character Counter/Show Decimal CPS")->GetBool(), "Clipboard CPS oracle requires exact default character-counter options");
		Require(expected_cps.empty() || expected_cps.size() == lines.size(), "Clipboard CPS oracle does not cover the document rows");
		Require(state.total_rows == count && state.active_row == active && state.selected_rows == selected && !state.visible_row_indices.empty(), "Clipboard edit left wrong grid count/selection");
		std::vector<int> painted;
		for (int row : state.visible_row_indices) {
			auto const& line = lines.at(static_cast<std::size_t>(row));
			auto *style = grid->GetArranger()->GetVisibleStyle(row);
			Require(style && style->GetFont().bold == (row == active), "Clipboard native row lost active style");
			std::vector<std::string> labels;
			RenderedLabels(style, labels);
			Require(labels.size() == 8, "Clipboard native row does not expose exactly eight cells");
			Require(std::vector<std::string>{labels[0], labels[1], labels[2], labels[3], labels[5], labels[6], labels[7]} == std::vector<std::string>{std::to_string(row + 1), std::to_string(line.layer), agi::Time(line.start).GetAssFormatted(), agi::Time(line.end).GetAssFormatted(), line.style, line.actor, line.text}, "Clipboard native cells retained stale text/timing/style");
			if (!expected_cps.empty())
				Require(labels[4] == expected_cps.at(static_cast<std::size_t>(row)), "Clipboard native CPS disagrees with independent literal row expectations");
			if (std::ranges::find(selected, row) != selected.end())
				painted.push_back(row);
		}
		Require(state.visible_selected_rows == painted, "Clipboard native selection differs from shared model");
	}
	void Open() {
		if (document.IsModified() || workspace->Editor().HasDraft())
			dialogs->decisions.push_back(agi::InteractionResult::No);
		dialogs->open_path = "clipboard.ass";
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.Path() == "clipboard.ass", "Clipboard fixture failed to load");
		if (workspace->Video().Snapshot().loaded)
			WaitFrame(before, 25);
	}
	void ModelCopy();
	void ModelPaste();
	void ModelFallbackAndEmpty();
	void OpenWorkspace();
	void CutFailuresAndHistory();
	void PasteAndReentrancy();
	void GuardsAndTextKeys();

	public:
	~ClipboardSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};
void ClipboardSmoke::ModelCopy() {
	SubtitleDocument source;
	PrepareExact(source);
	auto disk = ReadBytes("clipboard-fold.ass");
	auto original = Lines(source);
	auto revision = source.Revision();
	auto groups = Groups(source);
	auto data = source.CopySelectedLines(agi::vfr::Framerate(25));
	Require(data.exact.find("0:00:01.234,0:00:02.789") != std::string::npos && data.exact.find("0:00:03.007,0:00:04.591") != std::string::npos && data.exact.find(Body) != std::string::npos && data.exact.find("Comment:") != std::string::npos && data.folds == "0 1 1\n", "Copy lost exact milliseconds, Unicode/ASS text, comment kind or fold descriptor");
	Require(data.text.find("0:00:01.23,0:00:02.79") != std::string::npos && data.text.find("0:00:03.01,0:00:04.59") != std::string::npos && data.text.find(Body) != std::string::npos, "Copy did not publish wx-compatible rounded plain ASS text");
	Require(Lines(source) == original && source.Revision() == revision && source.CanUndo() && !source.CanRedo() && source.IsModified(), "Copy changed source content/revision/history");
	Require(ReadBytes("clipboard-fold.ass") == disk, "Copy wrote the source ASS file");
	Bookmark(source, 2, {0, 1}, {.insertion_point = 5, .selection_start = 1, .selection_end = 5});
	auto retained = Groups(source);
	Require(retained.size() == 1 && retained[0].id == groups[0].id && retained[0].start == 0 && retained[0].end == 1 && retained[0].collapsed, "Copy mutated source fold metadata");
	Require(source.Undo() && Lines(source)[1].start == 3000 && source.Redo() && Lines(source) == original, "Copy inserted a spurious history step");
	source.SelectMouse(0);
	source.SelectMouse(2, {.ctrl = true});
	data = source.CopySelectedLines(agi::vfr::Framerate());
	Require(data.folds.empty() && data.exact.find(Body) < data.exact.find("WWW") && data.exact.find("Comment:") == std::string::npos, "Discontiguous copy reordered rows or copied a partial fold");
	SubtitleDocument absent;
	Require(SameData(absent.CopySelectedLines(agi::vfr::Framerate()), {}), "Copy without a document fabricated clipboard data");
	Pass("ClipboardCopyPreservesExactUnicodeFoldStateAndHistory");
}
void ClipboardSmoke::ModelPaste() {
	SubtitleDocument model;
	PrepareExact(model);
	auto original = Lines(model);
	auto data = model.CopySelectedLines(agi::vfr::Framerate());
	auto revision = model.Revision();
	Require(model.PasteLines(data) && model.RowCount() == 5 && model.Revision() == revision + 1, "Paste did not insert one complete transaction before active");
	auto after = Lines(model);
	Require(after[0] == original[0] && after[1] == original[1] && after[4] == original[2], "Paste changed original rows/order");
	ExpectSameFields(after[2], original[0]);
	ExpectSameFields(after[3], original[1]);
	Require(after[2].id != after[3].id && after[2].id != original[2].id && after[3].id != original[2].id, "Pasted rows do not have separate fresh IDs");
	Bookmark(model, 2, {2, 3});
	auto groups = Groups(model);
	Require(groups.size() == 2 && groups[0].start == 0 && groups[0].end == 1 && groups[1].start == 2 && groups[1].end == 3 && groups[0].id != groups[1].id && groups[1].collapsed, "Paste did not restore a fresh complete fold at insertion position");
	model.SaveAs("clipboard-pasted.ass");
	Require(!model.IsModified(), "Pasted SaveAs failed to mark its history checkpoint");
	Require(model.Undo() && Lines(model) == original && model.IsModified() && Groups(model).size() == 1, "Paste Undo failed to restore original rows/fold metadata");
	Bookmark(model, 2, {0, 1}, {.insertion_point = 5, .selection_start = 1, .selection_end = 5});
	Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Paste Redo lost exact inserted IDs/timing or saved checkpoint");
	auto restored = Groups(model);
	Require(restored.size() == 2 && restored[1].id == groups[1].id && restored[1].collapsed, "Paste Redo regenerated or lost copied fold identity");
	SubtitleDocument saved;
	saved.Load("clipboard-pasted.ass");
	Require(saved.RowCount() == 5 && Lines(saved)[2].text == Body && Groups(saved).size() == 2, "Saving pasted rows lost Unicode or fold metadata");
	Pass("ClipboardPasteUsesFreshIdsExactTimesAndSharedHistory");
}
void ClipboardSmoke::ModelFallbackAndEmpty() {
	ClipboardData text{.text = "  plain 字幕  \r\nDialogue: 3,0:00:02.34,0:00:03.45,Fancy,Actor,1,2,3,,ASS body\nDialogue: broken\n   ", .exact = "Dialogue: malformed", .folds = "0 1 1\n"};
	SubtitleDocument model;
	model.Load("clipboard.ass");
	auto original = Lines(model);
	auto revision = model.Revision();
	Require(!model.PasteLines({}) && model.Revision() == revision && !model.CanUndo(), "Empty clipboard changed document/history");
	Require(model.PasteLines(text) && model.RowCount() == 7, "Malformed exact did not fall back to all plain/ASS text rows");
	auto values = Lines(model);
	Require(values[0].text == "plain 字幕" && values[0].start == 0 && values[0].end == 0 && values[0].style == "Default" && values[1].text == "ASS body" && values[1].start == 2340 && values[1].end == 3450 && values[1].style == "Fancy" && values[2].text == "Dialogue: broken" && values[2].start == 0 && values[2].end == 0 && values[3].text.empty() && values[3].end == 0 && Groups(model).empty(), "Plain/ASS fallback lost default fields or incorrectly applied exact fold data");
	Bookmark(model, 0, {0, 1, 2, 3});
	Require(model.Undo() && Lines(model) == original && !model.IsModified(), "Fallback paste Undo lost original document");
	SubtitleDocument empty;
	empty.Load("clipboard-empty.ass");
	revision = empty.Revision();
	Require(empty.PasteLines({.text = "first\nsecond", .exact = {}, .folds = {}}) && empty.RowCount() == 2 && empty.Revision() == revision + 1, "Loaded empty document failed to accept plain rows");
	auto inserted = Lines(empty);
	Bookmark(empty, 0, {0, 1});
	Require(empty.Undo() && empty.RowCount() == 0 && empty.ActiveRow() == -1 && empty.SelectedRows().empty() && !empty.IsModified(), "Paste Undo into empty document synthesized a default line");
	Require(empty.Redo() && Lines(empty) == inserted, "Paste Redo into empty document lost fresh IDs");
	SubtitleDocument absent;
	Require(!absent.PasteLines(text) && !absent.HasDocument() && absent.Revision() == 0, "Paste implicitly created a missing document");
	Pass("ClipboardPasteFallsBackToPlainRowsAndRestoresEmptyDocuments");
}
void ClipboardSmoke::OpenWorkspace() {
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(820, 840));
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, [](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(); }, [](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source); }, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	Require(clipboard->reads == 0 && clipboard->writes == 0, "Construction or idle refresh accessed clipboard transport");
	Open();
	dialogs->open_path = "clipboard.y4m";
	Click(workspace->Video().GetButton(VideoAction::Open));
	queue.Until([&] {auto const& state=workspace->Video().Snapshot();return state.loaded && state.subtitles_ready && !state.subtitles_pending && !state.frame_pending && state.displayed_frame==25; });
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "TV.601", [&] { return queue.Flush(); });
	dialogs->open_path = "silent.audio";
	Click(workspace->Audio().GetButton(AudioAction::Open));
	queue.Until([&] { return workspace->Audio().Snapshot().loaded; });
	Require(clipboard->reads == 0 && clipboard->writes == 0 && errors.empty(), "Opening documents/media read or changed clipboard contents");
}
void ClipboardSmoke::CutFailuresAndHistory() {
	OpenWorkspace();
	auto& editor = workspace->Editor();
	editor.GetTextEditor()->SetCaret(TextPos(0, 2), TextPos(0, 7));
	auto original = Lines(document);
	auto revision = document.Revision();
	auto pixels = Capture();
	auto const before_surface = workspace->Video().DebugSurfaceSnapshot();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	std::size_t lit = 0;
	for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
		if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8)
			++lit;
	Require(lit > 100, "Clipboard live-media fixture rendered no subtitle glyphs");
	Menu(EditorAction::CopyLines);
	auto copied = clipboard->data;
	Require(clipboard->writes == 1 && clipboard->reads == 0 && copied.exact.find(Body) != std::string::npos && Lines(document) == original && document.Revision() == revision && !document.CanUndo(), "Actual Copy menu changed rows/history or published the wrong selection");
	clipboard->fail_write = true;
	auto error_count = errors.size();
	Menu(EditorAction::CutLines);
	Require(errors.size() == error_count + 1 && clipboard->writes == 2 && SameData(clipboard->data, copied) && Lines(document) == original && document.Revision() == revision && !document.IsModified() && !document.CanUndo() && editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7), "Failed clipboard Write deleted rows, changed history/caret or replaced old data");
	auto const retained_pixels = Capture();
	auto const after_surface = workspace->Video().DebugSurfaceSnapshot();
	std::ofstream comparison("clipboard-failed-cut-pixels.tsv", std::ios::app);
	comparison << before_surface.width << ',' << before_surface.height << '\t' << after_surface.width << ',' << after_surface.height << '\t'
			   << before_surface.viewport.width << ',' << before_surface.viewport.height << '\t' << after_surface.viewport.width << ',' << after_surface.viewport.height
			   << '\t' << (retained_pixels == pixels) << '\t' << (SourceViewportPixels(retained_pixels, after_surface) == SourceViewportPixels(pixels, before_surface)) << '\n';
	Require(workspace->Video().DebugAcceptedFrameCount() == accepted && retained_pixels == pixels, "Failed Cut changed accepted media");
	clipboard->fail_write = false;
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::CutLines);
	WaitFrame(before, 75);
	Grid(2, 0, {0}, {"6", "2"});
	Black(Capture());
	Require(Lines(document) == std::vector<LineState>{original[1], original[2]} && document.IsModified() && document.CanUndo() && clipboard->writes == 3, "Successful Cut did not delete exactly the copied row through shared history");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Grid(3, 0, {0}, {"14", "6", "2"});
	Require(Lines(document) == original && Capture() == pixels && !document.IsModified() && !document.CanUndo() && clipboard->writes == 3 && SameData(clipboard->data, copied), "Cut Undo failed to restore rows/media once or rewrote clipboard history");
	Require(editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7), "Cut Undo lost the prior text bookmark");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 75);
	Grid(2, 0, {0});
	Black(Capture());
	Pass("ClipboardCutRequiresSuccessfulWriteAndUsesSharedHistory");
}
void ClipboardSmoke::PasteAndReentrancy() {
	Open();
	auto original = Lines(document);
	auto pixels = Capture();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto revision = document.Revision();
	clipboard->fail_read = true;
	auto errors_before = errors.size();
	Menu(EditorAction::PasteLines);
	Require(errors.size() == errors_before + 1 && Lines(document) == original && document.Revision() == revision && !document.CanUndo() && workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels, "Failed clipboard Read changed rows/history/media");
	clipboard->fail_read = false;
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::CutLines);
	WaitFrame(before, 75);
	before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::PasteLines);
	WaitFrame(before, 25);
	Grid(3, 0, {0});
	auto pasted = Lines(document);
	ExpectSameFields(pasted[0], original[0]);
	Require(pasted[1] == original[1] && pasted[2] == original[2] && Capture() == pixels, "Actual Paste did not restore Unicode glyphs before the active row");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 75);
	Grid(2, 0, {0});
	Black(Capture());
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 25);
	Grid(3, 0, {0});
	Require(Lines(document) == pasted && Capture() == pixels, "Paste Redo lost copied identity or real glyph pixels");
	Open();
	original = Lines(document);
	revision = document.Revision();
	clipboard->on_write = [&] { Select(2); };
	errors_before = errors.size();
	before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::CutLines);
	WaitFrame(before, 125);
	Require(errors.size() == errors_before + 1, "Reentrant Cut did not report its rejected stale intent once");
	Require(Lines(document) == original && document.ActiveRow() == 2 && document.SelectedRows() == std::vector<int>{2} && document.Revision() == revision + 1 && !document.IsModified() && !document.CanUndo() && clipboard->data.exact.find(Body) != std::string::npos, "Reentrant clipboard Write cut the new selection or lost the originally copied data");
	revision = document.Revision();
	clipboard->on_read = [&] { Select(1); };
	errors_before = errors.size();
	before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::PasteLines);
	WaitFrame(before, 75);
	Require(errors.size() == errors_before + 1, "Reentrant Paste did not report its rejected stale intent once");
	Require(Lines(document) == original && document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.Revision() == revision + 1 && !document.CanUndo(), "Reentrant clipboard Read pasted at a changed selection");
	clipboard->on_write = [&] { workspace->Editor().GetTextEditor()->SetText(L"live edit while clipboard write pumps messages"); };
	errors_before = errors.size();
	revision = document.Revision();
	before = workspace->Video().DebugAcceptedFrameCount();
	Menu(EditorAction::CutLines);
	WaitFrame(before, 75);
	auto live = original;
	live[1].text = "live edit while clipboard write pumps messages";
	Require(errors.size() == errors_before + 1, "Reentrant live Cut did not report its rejected stale intent once");
	Require(Lines(document) == live && document.Revision() == revision + 1 && !workspace->Editor().HasDraft() && workspace->Editor().GetTextEditor()->GetText() == L"live edit while clipboard write pumps messages" && document.CanUndo(), "Reentrant live edit was lost or destructive Cut acted on stale intent");
	Pass("ClipboardPasteRefreshesNativeMediaAndRejectsReentrantSelections");
}
void ClipboardSmoke::GuardsAndTextKeys() {
	Open();
	auto& editor = workspace->Editor();
	auto *body = editor.GetTextEditor();
	auto check_keys = [&] {
		auto reads = clipboard->reads, writes = clipboard->writes;
		auto revision = document.Revision();
		auto text = body->GetText();
		auto begin = body->GetCaretBegin(), end = body->GetCaretEnd();
		for (auto key : {VKEY::KEY_C, VKEY::KEY_X, VKEY::KEY_V}) {
			GuiKeyEventArgs args(body->GetFocusableComposition());
			args.ctrl = true;
			args.code = key;
			// Exercise the host preview only. Dispatching the textbox's actual
			// native Copy/Paste here would touch WinSta0's user's clipboard.
			window->GetBoundsComposition()->GetEventReceiver()->previewKey.Execute(args);
			Require(!args.handled, "Row commands intercepted the text control's Ctrl+C/X/V shortcut");
		}
		Require(clipboard->reads == reads && clipboard->writes == writes && document.Revision() == revision && body->GetText() == text && body->GetCaretBegin() == begin && body->GetCaretEnd() == end, "Text clipboard preview routed into row transport or changed editor content");
	};
	body->SetCaret(TextPos(0, 2), TextPos(0, 7));
	check_keys();
	auto before = workspace->Video().DebugAcceptedFrameCount();
	body->SetText(L"clipboard guard live body");
	WaitFrame(before, 25);
	Require(!editor.HasDraft() && document.ActiveText() == "clipboard guard live body" && editor.GetButton(EditorAction::CopyLines)->GetEnabled() && editor.CopyLines(), "Live body still required Apply before copying rows");
	editor.GetStartEditor()->SetText(L"invalid clipboard timing");
	body->SetCaret(TextPos(0, 2), TextPos(0, 7));
	auto original = Lines(document);
	auto revision = document.Revision();
	auto reads = clipboard->reads, writes = clipboard->writes;
	auto pixels = Capture();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto guard = [&] {
		for (auto action : {EditorAction::CopyLines, EditorAction::CutLines, EditorAction::PasteLines})
			Require(!editor.GetButton(action)->GetEnabled(), "Draft/loading left clipboard menu command enabled");
		Require(!editor.CopyLines() && !editor.CutLines() && !editor.PasteLines() && clipboard->reads == reads && clipboard->writes == writes, "Draft/loading clipboard methods accessed transport");
		Require(Lines(document) == original && document.Revision() == revision && editor.HasDraft() && body->GetText() == L"clipboard guard live body" && body->GetCaretBegin() == TextPos(0, 2) && body->GetCaretEnd() == TextPos(0, 7), "Blocked clipboard command changed draft/caret/history");
		Require(workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels, "Blocked clipboard command changed media");
		check_keys();
	};
	guard();
	dialogs->open_path = "clipboard-empty.ass";
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Click(EditorAction::Open);
	Require(loader.IsLoading(), "Clipboard load guard has no pending completion");
	guard();
	Click(EditorAction::CancelLoad);
	loader.CancelAndWait();
	queue.Until([&] { return !loader.IsLoading(); });
	guard();
	Require(editor.GetStartEditor()->GetText() == L"invalid clipboard timing", "Cancelled clipboard load lost invalid timing draft");
	editor.DiscardTiming();
	dialogs->decisions.push_back(agi::InteractionResult::No);
	dialogs->open_path = "clipboard-empty.ass";
	Click(EditorAction::Open);
	queue.Until([&] { return !loader.IsLoading(); });
	Require(document.RowCount() == 0 && !editor.GetButton(EditorAction::CopyLines)->GetEnabled() && !editor.GetButton(EditorAction::CutLines)->GetEnabled() && editor.GetButton(EditorAction::PasteLines)->GetEnabled(), "Loaded-empty document has wrong row clipboard capabilities");
	clipboard->data = {.text = "empty-document paste", .exact = {}, .folds = {}};
	Menu(EditorAction::PasteLines);
	Grid(1, 0, {0});
	Require(document.ActiveText() == "empty-document paste", "Actual empty-document Paste did not use injected transport");
	Click(EditorAction::Undo);
	Require(document.RowCount() == 0 && document.ActiveRow() == -1, "Actual empty-document Paste Undo created a default row");
	Pass("ClipboardGuardsDraftsLoadsAndLeavesTextShortcutsUntouched");
}
void ClipboardSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create clipboard report");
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
	Require(runtime.Initialize(std::move(options), error), "Clipboard runtime failed: " + error);
	OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
	OPT_SET("App/Auto/Load Linked Files")->SetInt(0);
	Fixtures();
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			ModelCopy();
			ModelPaste();
			ModelFallbackAndEmpty();
			CutFailuresAndHistory();
			PasteAndReentrancy();
			GuardsAndTextKeys();
			Require(errors.size() == 5 && dialogs->decisions.empty(), "Clipboard smoke reported unexpected errors or left scripted prompts unused");
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			loader.CancelAndWait();
			workspace.reset();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Clipboard smoke did not finish");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		ClipboardSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("clipboard-result.txt", std::ios::app) << "STATUS failed\n"
															 << Describe(std::current_exception()) << '\n';
	}
}
