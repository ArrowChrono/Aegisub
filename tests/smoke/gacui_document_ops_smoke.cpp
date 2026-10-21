#include "gacui_recombine_checks.h"
#include "gacui_direct_timing_checks.h"
#include "gacui_selection_navigation_checks.h"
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
#include "subtitle_edit_ops.h"
#include "subtitle_timing_ops.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui_services.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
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
#include <limits>
#include <memory>
#include <map>
#include <mutex>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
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
vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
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
void DefaultLine(SubtitleDocument const& document) {
	auto line = Lines(document).at(0);
	Require(document.RowCount() == 1 && line.start == 0 && line.end == 5000 && line.style == "Default" && line.text.empty() && line.actor.empty() && line.effect.empty() && !line.comment && line.layer == 0,
			"New/default replacement line did not retain normal ASS defaults");
	Bookmark(document, 0, {0});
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

constexpr auto FirstText = R"({\an7\pos(30,35)\fs40}MMMM)";
constexpr auto MiddleText = R"({\an7\pos(30,85)\fs36\c&H00FF00&}WWW)";
constexpr auto LastText = R"({\an7\pos(180,35)\fs32\c&HFF0000&}III)";
void Fixtures() {
	std::ofstream out("document.ass", std::ios::binary);
	out << R"([Script Info]
Title: Structural fixture
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
ScaledBorderAndShadow: yes
YCbCr Matrix: TV.601
UnknownField: retained
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
Style: StyleA,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
Style: StyleB,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 2,0:00:01.00,0:00:02.00,StyleA,First,11,12,13,,)"
		<< FirstText << '\n'
		<< "Dialogue: 4,0:00:03.00,0:00:04.50,StyleB,Middle,21,22,23,," << MiddleText << '\n'
		<< "Dialogue: 6,0:00:05.00,0:00:06.50,StyleA,Last,31,32,33,," << LastText << '\n';
	Require(static_cast<bool>(out), "Cannot create structural ASS fixture");
	out.close();
	std::filesystem::copy_file("document.ass", "replacement.ass", std::filesystem::copy_options::overwrite_existing);
	std::ofstream("empty-document.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	std::ofstream("single-line.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\nDialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,sole-visible\n";
	std::ofstream many("many-lines.ass");
	many << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	for (int i = 0; i < 120; ++i)
		many << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,row-" << i << '\n';
	Require(static_cast<bool>(many), "Cannot create virtual-grid fixture");
	std::ofstream video("document.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string luma(320 * 180, 16), chroma(320 * 180 / 2, static_cast<char>(128));
	for (int i = 0; i < 200; ++i)
		video << "FRAME\n"
			  << luma << chroma;
	Require(static_cast<bool>(video), "Cannot create document-operations video");
}

constexpr std::array SortKeys{SubtitleSortKey::Start, SubtitleSortKey::End, SubtitleSortKey::Style, SubtitleSortKey::Actor, SubtitleSortKey::Effect, SubtitleSortKey::Layer, SubtitleSortKey::Text, SubtitleSortKey::TextStripped, SubtitleSortKey::TextLength, SubtitleSortKey::TextStrippedLength};
constexpr std::array<std::array<int, 6>, 10> SortedAll{{{1, 4, 3, 0, 2, 5}, {2, 5, 1, 4, 0, 3}, {2, 4, 0, 3, 1, 5}, {1, 5, 2, 3, 0, 4}, {2, 5, 0, 3, 1, 4}, {3, 5, 1, 4, 0, 2}, {4, 2, 0, 3, 5, 1}, {4, 5, 2, 0, 3, 1}, {1, 4, 2, 0, 3, 5}, {0, 1, 3, 5, 2, 4}}};
constexpr std::array<std::array<int, 6>, 10> SortedRuns{{{1, 0, 2, 4, 3, 5}, {1, 0, 2, 5, 4, 3}, {0, 1, 2, 4, 3, 5}, {1, 0, 2, 5, 3, 4}, {0, 1, 2, 5, 3, 4}, {1, 0, 2, 3, 5, 4}, {0, 1, 2, 4, 3, 5}, {0, 1, 2, 4, 5, 3}, {1, 0, 2, 4, 3, 5}, {0, 1, 2, 3, 5, 4}}};

char const *SortFixture(SubtitleSortKey key) {
	return key < SubtitleSortKey::Text ? "row-order.ass" : "row-text-sort.ass";
}

void RowOrderFixtures() {
	auto fixture = ReadBytes("document.ass");
	auto header = fixture.substr(0, fixture.find("[Events]"));
	header += "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
	std::ofstream order("row-order.ass", std::ios::binary);
	order << header;
	constexpr std::array starts{3000, 1000, 3000, 2000, 1000, 4000};
	constexpr std::array ends{8000, 6000, 5000, 8000, 7000, 5000};
	constexpr std::array layers{2, 1, 2, 0, 1, 0};
	constexpr std::array styles{"StyleA", "StyleB", "Default", "StyleA", "Default", "StyleB"};
	constexpr std::array actors{"C", "A", "B", "B", "C", "A"};
	constexpr std::array effects{"Y", "Z", "X", "Y", "Z", "X"};
	for (std::size_t row = 0; row < starts.size(); ++row)
		order << "Dialogue: " << layers[row] << ',' << agi::Time(starts[row]).GetAssFormatted() << ',' << agi::Time(ends[row]).GetAssFormatted() << ',' << styles[row] << ',' << actors[row] << ",0,0,0," << effects[row] << ",order-" << row << '\n';
	Require(static_cast<bool>(order), "Cannot write row-order comparator fixture");
	order.close();
	auto folded = ReadAssFileForCore("row-order.ass", "UTF-8");
	auto data = folded.AddExtradata("row-order.test", "keep payload");
	folded.Events.front().ExtradataIds = std::vector<uint32_t>{data};
	Require(folded.Folding().Create(folded, 0, 1, true), "Cannot prepare complete fold for duplication");
	AssWriteOptions options;
	options.write_extradata = true;
	WriteAssFileForCore(&folded, "row-order-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	auto joining = ReadAssFileForCore("row-order.ass", "UTF-8");
	joining.Events.front().End = 4000;
	WriteAssFileForCore(&joining, "row-join.ass", agi::vfr::Framerate(), "UTF-8", options);
	auto text_order = ReadAssFileForCore("row-order.ass", "UTF-8");
	constexpr std::array texts{"{\\b1}\xE7\x8C\xAB", "\xF0\x9F\x99\x82", R"(a\Nb)", "{\\b1}\xE7\x8C\xAB", "AA", R"({\p1}m 0 0 l 1 1{\p0}Z)"};
	std::size_t text_row = 0;
	for (auto& line : text_order.Events) {
		line.Text = texts[text_row];
		line.Comment = text_row == 3;
		++text_row;
	}
	WriteAssFileForCore(&text_order, "row-text-sort.ass", agi::vfr::Framerate(), "UTF-8", options);
	Require(text_order.Folding().Create(text_order, 0, 1, true), "Cannot prepare text-sort hidden-source fold");
	WriteAssFileForCore(&text_order, "row-text-sort-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	std::ofstream overlay("row-order-overlay.ass", std::ios::binary);
	overlay << header
			<< "Dialogue: 0,0:00:01.00,0:00:06.00,Default,Zulu,0,0,0,,{\\an7\\pos(40,40)\\bord0\\shad0\\1c&H0000FF&\\p1}m 0 0 l 80 0 80 60 0 60\n"
			<< "Dialogue: 0,0:00:01.00,0:00:06.00,Default,Alpha,0,0,0,,{\\an7\\pos(40,40)\\bord0\\shad0\\1c&HFF0000&\\p1}m 0 0 l 80 0 80 60 0 60\n";
	Require(static_cast<bool>(overlay), "Cannot write order-sensitive vector subtitle fixture");
	std::ofstream whitespace("row-whitespace.ass", std::ios::binary);
	whitespace << header
			   << "Comment: 3,0:00:03.00,0:00:08.00,StyleA,Words,11,12,13,kept, \tAlpha\xC2\xA0"
				  "Beta\xE3\x80\x80{\\i1}G\\Ntail \t\n"
			   << "Dialogue: 4,0:00:01.00,0:00:06.00,StyleB,Blank,21,22,23,blank, \t \n"
			   << "Dialogue: 5,0:00:02.00,0:00:07.00,Default,Other,31,32,33,other,{\\b1}X\xE2\x80\xAFY\n"
			   << "Dialogue: 6,0:00:04.00,0:00:09.00,StyleA,Active,41,42,43,active,solo\n"
			   << "Dialogue: 7,0:00:05.00,0:00:10.00,StyleB,Escape,51,52,53,escape, \\N \n";
	Require(static_cast<bool>(whitespace), "Cannot write Unicode-whitespace fixture");
	whitespace.close();
	auto split_fold = ReadAssFileForCore("row-whitespace.ass", "UTF-8");
	auto split_data = split_fold.AddExtradata("document-ops-test", "keep payload");
	split_fold.Events.front().ExtradataIds = std::vector<uint32_t>{split_data};
	Require(split_fold.Folding().Create(split_fold, 0, 1, true), "Cannot prepare split fold boundaries");
	WriteAssFileForCore(&split_fold, "row-whitespace-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	auto cursor_split = ReadAssFileForCore("row-order.ass", "UTF-8");
	auto& cursor_source = *std::next(cursor_split.Events.begin(), 2);
	cursor_source.Start = 2000;
	cursor_source.End = 8800;
	cursor_source.Text = "{\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82"
						 "e\xCC\x81 \t\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE4\xB8\x96\xE7\x95\x8C";
	cursor_source.Comment = true;
	cursor_source.Margin = {21, 22, 23};
	cursor_source.ExtradataIds = std::vector<uint32_t>{cursor_split.AddExtradata("cursor-payload", "keep payload")};
	Require(cursor_split.Folding().Create(cursor_split, 0, 2, true), "Cannot prepare cursor-split end-boundary source");
	WriteAssFileForCore(&cursor_split, "row-cursor-split-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	auto frame_split = ReadAssFileForCore("row-order-fold.ass", "UTF-8");
	auto frame_extra = frame_split.AddExtradata("frame-extra", "retained frame payload");
	int frame_row = 0;
	for (auto& line : frame_split.Events) {
		int const row = frame_row++;
		if (row != 0 && row != 1 && row != 4)
			continue;
		line.Text = "{\\i1}\xE7\x8C\xAB\xF0\x9F\x99\x82"
					"e\xCC\x81 \\N\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82";
		line.Comment = row == 1;
		line.Margin = {21 + row, 31 + row, 41 + row};
		auto ids = line.ExtradataIds.get();
		ids.push_back(frame_extra);
		line.ExtradataIds = std::move(ids);
	}
	WriteAssFileForCore(&frame_split, "row-frame-split-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	auto karaoke = ReadAssFileForCore("row-order.ass", "UTF-8");
	auto const karaoke_payload = karaoke.AddExtradata("karaoke-payload", "retained syllable payload");
	std::array<std::string, 6> const karaoke_texts{
		"plain boundary", "{\\k20\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82{\\K30\\i1}e\xCC\x81", "{\\k20}single", "{\\k0}{\\k0}", "{\\kt10\\ko20} A{\\kt50\\kf10}\xD0\x91", "active nonmember"};
	std::size_t karaoke_row = 0;
	for (auto& line : karaoke.Events) {
		line.Text = karaoke_texts[karaoke_row];
		line.Comment = karaoke_row == 1;
		line.Margin = {11 + static_cast<int>(karaoke_row), 21 + static_cast<int>(karaoke_row), 31 + static_cast<int>(karaoke_row)};
		line.ExtradataIds = std::vector<uint32_t>{karaoke_payload};
		++karaoke_row;
	}
	Require(karaoke.Folding().Create(karaoke, 0, 2, true), "Cannot prepare karaoke split hidden-source fold");
	WriteAssFileForCore(&karaoke, "row-karaoke-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
	karaoke.Events.front().Text = "{\\k10}left{\\k10}right";
	std::next(karaoke.Events.begin(), 2)->Text = "{\\k10}a{\\k10}b";
	WriteAssFileForCore(&karaoke, "row-karaoke-boundary-fold.ass", agi::vfr::Framerate(), "UTF-8", options);
}

std::vector<LineState> Reordered(std::vector<LineState> const& original, std::array<int, 6> const& order) {
	std::vector<LineState> result;
	result.reserve(order.size());
	for (int row : order)
		result.push_back(original.at(static_cast<std::size_t>(row)));
	return result;
}

void SelectRows(SubtitleDocument& document, std::vector<int> const& selected, int active) {
	document.SelectMouse(selected.front());
	for (std::size_t row = 1; row < selected.size(); ++row)
		document.SelectMouse(selected[row], {.ctrl = true});
	document.SelectMouse(active, {.alt = true});
}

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

class DocumentOpsSmoke {
	std::ofstream report{"document-ops-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	std::string failure;
	bool completed = false;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Click(GuiButton *button) {
		Require(button->GetEnabled(), "Required document action was disabled");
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
	void Select(int row, bool ctrl = false, bool shift = false, bool alt = false) {
		auto *grid = workspace->Editor().GetGrid();
		GuiItemMouseEventArgs event(grid->GetBoundsComposition());
		event.itemIndex = row;
		event.left = true;
		event.ctrl = ctrl;
		event.shift = shift;
		event.alt = alt;
		grid->ItemLeftButtonDown.Execute(event);
	}
	void OpenRowsMenu() {
		auto *button = TopMenu("Subtitle");
		Require(button->GetEnabled(), "Subtitle popup is disabled unexpectedly");
		button->SetSubMenuOpening(true);
		button->GetToolstripSubMenu()->ForceCalculateSizeImmediately();
		Require(button->GetSubMenuOpening() && button->GetToolstripSubMenu()->GetOpening() && button->GetToolstripSubMenu()->GetNativeWindow(), "Subtitle action did not create/open its actual native popup");
	}
	void RowMenu(EditorAction action) {
		OpenRowsMenu();
		auto *root = TopMenu("Subtitle");
		Require(workspace->Editor().GetButton(action)->GetRelatedControlHost() == root->GetToolstripSubMenu(), "Row action is not owned by the actual Subtitle popup");
		Click(action);
		root->SetSubMenuOpening(false);
		DrainPopupCloses(root);
	}
	void SortMenu(SubtitleSortKey key, bool selected_only) {
		for (auto const& [menu_name, action, label] : std::array{
				 std::tuple{"File", EditorAction::SaveAs, L"Save Subtitles as..."},
				 std::tuple{"Edit", EditorAction::Undo, L"Undo"},
				 std::tuple{"Edit", EditorAction::Redo, L"Redo"},
				 std::tuple{"Subtitle", EditorAction::InsertBefore, L"Insert (before)"},
				 std::tuple{"Subtitle", EditorAction::InsertAfter, L"Insert (after)"},
				 std::tuple{"Subtitle", EditorAction::Delete, L"Delete Lines"},
				 std::tuple{"Subtitle", EditorAction::Duplicate, L"Duplicate Lines"},
				 std::tuple{"Subtitle", EditorAction::MoveUp, L"Move line up"},
				 std::tuple{"Subtitle", EditorAction::MoveDown, L"Move line down"},
				 std::tuple{"Edit", EditorAction::CopyLines, L"Copy Lines"},
				 std::tuple{"Edit", EditorAction::CutLines, L"Cut Lines"},
				 std::tuple{"Edit", EditorAction::PasteLines, L"Paste Lines"},
				 std::tuple{"Edit", EditorAction::PasteOver, L"Paste Lines Over..."},
				 std::tuple{"Subtitle", EditorAction::CheckFonts, L"Check fonts for missing glyphs..."}}) {
			auto *item = workspace->Editor().GetButton(action);
			auto *popup = TopMenu(menu_name)->GetToolstripSubMenu();
			int count = 0;
			for (auto *child : popup->GetToolstripItems())
				count += child == item;
			Require(count == 1 && item->GetRelatedControlHost() == popup && item->GetText() == label, "Workspace popup has the wrong command identity, owner or label");
		}
		OpenRowsMenu();
		auto *root = TopMenu("Subtitle");
		auto *command = workspace->Editor().GetSortButton(key, selected_only);
		GuiToolstripButton *parent = nullptr;
		for (auto *control : root->GetToolstripSubMenu()->GetToolstripItems())
			if (auto *item = dynamic_cast<GuiToolstripButton *>(control); item && item->GetToolstripSubMenu() == command->GetRelatedControlHost())
				parent = item;
		Require(parent && parent->GetEnabled() && parent->GetText() == (selected_only ? L"Sort selected lines" : L"Sort all lines"), "Sort scope is wired to the wrong actual Subtitle submenu");
		parent->SetSubMenuOpening(true);
		parent->GetToolstripSubMenu()->ForceCalculateSizeImmediately();
		Require(parent->GetSubMenuOpening() && parent->GetToolstripSubMenu()->GetOpening() && parent->GetToolstripSubMenu()->GetToolstripItems().Count() == static_cast<vl::vint>(SortKeys.size()) && parent->GetToolstripSubMenu()->GetToolstripItems()[static_cast<vl::vint>(key)] == command, "Sort command accessor does not identify its visible native menu item");
		Click(command);
		root->SetSubMenuOpening(false);
		DrainPopupCloses(root);
	}
	void WaitFrame(std::uint64_t before, int frame) {
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return workspace->Video().DebugAcceptedFrameCount() > before && state.displayed_frame == frame && !state.frame_pending && state.subtitles_ready && !state.subtitles_pending;
		});
	}
	std::vector<unsigned char> Capture() {
		for (int phase = 0; phase < 3; ++phase) {
			window->ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(*window);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		auto state = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		std::ofstream geometry("document_ops-video-frame-geometry.tsv", std::ios::app);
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
		Require(state.width > 0 && state.height > 0 && state.visible && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4, "Document smoke has no completed composited frame");
		return pixels;
	}
	static std::size_t Lit(std::vector<unsigned char> const& pixels) {
		std::size_t result = 0;
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
			if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8)
				++result;
		return result;
	}
	static void Black(std::vector<unsigned char> const& pixels) {
		Require(!pixels.empty(), "Black-frame oracle requires actual pixels");
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
			Require(pixels[i] == 0 && pixels[i + 1] == 0 && pixels[i + 2] == 0, "Accepted structural operation retained obsolete subtitle glyphs");
	}
	void Grid(int rows, int active, std::vector<int> const& selected, bool scrolled = false, std::vector<std::string> const& expected_cps = {}) {
		window->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto state = workspace->Editor().GetGrid()->DebugSnapshot();
		Require(state.total_rows == rows && state.active_row == active && state.selected_rows == selected && state.revision == document.Revision(), "Native grid retained stale structural row count/selection/revision");
		Require(state.visible_line_ids.size() == state.visible_row_indices.size() && !state.visible_line_ids.empty(), "Native grid exposes no realized row identity");
		auto lines = Lines(document);
		Require(OPT_GET("Subtitle/Character Counter/Ignore Whitespace")->GetBool() && OPT_GET("Subtitle/Character Counter/Ignore Punctuation")->GetBool() && !OPT_GET("Subtitle/Character Counter/Show Decimal CPS")->GetBool(), "Document operations CPS oracle requires exact default character-counter options");
		Require(expected_cps.empty() || expected_cps.size() == lines.size(), "Document operations CPS oracle does not cover the document rows");
		std::vector<int> visible_selected;
		for (std::size_t i = 0; i < state.visible_line_ids.size(); ++i) {
			auto row = state.visible_row_indices[i];
			Require(row >= 0 && row < rows && state.visible_line_ids[i] == lines.at(static_cast<std::size_t>(row)).id, "Native visible row index refers to a removed identity");
			auto const& line = lines.at(static_cast<std::size_t>(row));
			auto *style = workspace->Editor().GetGrid()->GetArranger()->GetVisibleStyle(row);
			Require(style && style->GetFont().bold == (row == active), "Realized native row lost its active style");
			std::vector<std::string> actual;
			RenderedLabels(style, actual);
			std::vector<std::string> expected{std::to_string(row + 1), std::to_string(line.layer), agi::Time(line.start).GetAssFormatted(), agi::Time(line.end).GetAssFormatted(), line.style, line.actor, line.text};
			Require(actual.size() == 8, "Actual native structural row does not expose exactly eight cells");
			Require(std::vector<std::string>{actual[0], actual[1], actual[2], actual[3], actual[5], actual[6], actual[7]} == expected, "Actual native row cells retained stale text/timing/style after a structural edit");
			if (!expected_cps.empty())
				Require(actual[4] == expected_cps.at(static_cast<std::size_t>(row)), "Actual native CPS disagrees with independent literal structural row expectations");
			if (std::ranges::find(selected, row) != selected.end())
				visible_selected.push_back(row);
		}
		Require(state.visible_selected_rows == visible_selected, "Actual native selected-row highlights disagree with structural history");
		Require(std::ranges::find(state.visible_row_indices, active) != state.visible_row_indices.end(), "Structural active row was not made visible");
		if (scrolled)
			Require(state.first_visible_row > 0, "Virtual-grid structural check unexpectedly returned to the beginning");
	}
	void OpenDocument(agi::fs::path const& path, int first_frame = 25) {
		if (document.IsModified() || workspace->Editor().HasDraft())
			dialogs->decisions.push_back(agi::InteractionResult::No);
		dialogs->open_path = path;
		auto before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.Path() == path && !workspace->Editor().HasDraft(), "Actual editor did not replace the requested document");
		if (workspace->Video().Snapshot().loaded)
			WaitFrame(before, first_frame);
	}
	void SetBody(std::string const& body) {
		auto *control = workspace->Editor().GetTextEditor();
		auto const accepted = workspace->Video().DebugAcceptedFrameCount();
		auto const frame = workspace->Video().Snapshot().displayed_frame;
		control->SetText(ToGac(body));
		control->SetCaret(TextPos(0, 2), TextPos(0, 7));
		Require(!workspace->Editor().HasDraft() && document.ActiveText() == body && FromGac(control->GetText()) == body, "Actual editor failed to publish live body text");
		if (workspace->Video().Snapshot().loaded)
			WaitFrame(accepted, frame);
	}
	void ModelNew();
	void ModelInsert();
	void ModelVideoInsert();
	void ModelDelete();
	void OpenWorkspace();
	void LiveStructural();
	void VirtualRows();
	void DraftAndLoadingGuards();
	void NewGuards();
	void NewSaveFailure();
	void NewSaveAndDiscard();
	void ModelFoldedProjection();
	void ModelDuplicate();
	void ModelMove();
	void ModelSort();
	void ModelJoin();
	void ModelSwap();
	void ModelSelectAll();
	void ModelWhitespaceSplit();
	void ModelKaraokeSplit();
	void ModelCursorSplit();
	void ModelFrameSplit();
	void RowMenuAndGuards();
	void ReorderMedia();

	public:
	~DocumentOpsSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};

void DocumentOpsSmoke::ModelNew() {
	SubtitleDocument model;
	Require(!model.InsertLine(true) && !model.InsertLine(false) && !model.DeleteSelectedLines() && model.Revision() == 0 && !model.HasDocument(), "Absent-document structural action created content/history");
	model.Load("empty-document.ass");
	auto revision = model.Revision();
	Require(model.RowCount() == 0 && !model.InsertLine(true) && !model.InsertLine(false) && !model.DeleteSelectedLines() && model.Revision() == revision && !model.CanUndo(), "Empty-event document accepted a no-active structural command");
	model.New();
	DefaultLine(model);
	Require(model.HasDocument() && model.Path().empty() && !model.CanSave() && !model.IsModified() && !model.CanUndo() && !model.CanRedo() && model.Revision() == revision + 1 &&
				model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default"} && model.ReadOnlyFile()->GetScriptInfo("ScriptType") == "v4.00+",
			"New did not establish a pristine untitled ASS baseline");
	auto first_id = model.ActiveLine()->Id;
	Require(model.ApplyText("Unsaved old content") && model.IsModified(), "New document could not enter shared editing history");
	Require(model.InsertLine(false), "Could not insert in the new document");
	model.New();
	DefaultLine(model);
	Require(model.ActiveLine()->Id != first_id && !model.CanUndo() && !model.CanRedo() && !model.IsModified() && model.Path().empty(), "New retained old row identity or history");
	model.SaveAs("new-document.ass");
	SubtitleDocument loaded;
	loaded.Load("new-document.ass");
	DefaultLine(loaded);
	Require(model.CanSave() && !model.IsModified() && loaded.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default"}, "Untitled defaults did not round-trip through explicit SaveAs");
	Pass("DocumentNewCreatesUntitledDefaultsAndResetsHistory");
}
void DocumentOpsSmoke::ModelInsert() {
	for (bool before : {true, false}) {
		SubtitleDocument model;
		model.Load("document.ass");
		auto original = Lines(model);
		model.SelectMouse(0);
		model.SelectMouse(2, {.ctrl = true});
		model.SelectMouse(1, {.alt = true});
		SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
		model.SetTextSelection(caret);
		auto revision = model.Revision();
		Require(model.InsertLine(before) && model.Revision() == revision + 1 && model.IsModified() && model.CanUndo(), "Insert did not create one structural history transaction");
		int row = before ? 1 : 2;
		auto lines = Lines(model);
		auto const& added = lines.at(static_cast<std::size_t>(row));
		Require(lines.size() == 4 && added.start == (before ? 2000 : 4500) && added.end == (before ? 3000 : 5000) && added.style == "StyleB" && added.text.empty() && added.actor.empty() && added.effect.empty() && !added.comment && added.layer == 0 && added.margins == std::array<int, 3>{0, 0, 0}, "Insert cloned non-style fields or ignored shared neighbor timing");
		for (auto const& old : original)
			Require(added.id != old.id, "Inserted line reused an existing dialogue identity");
		auto retained = lines;
		retained.erase(retained.begin() + row);
		Require(retained == original && model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained" && model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"}, "Insert altered retained lines/styles/metadata");
		Bookmark(model, row, {row});
		auto save = before ? "insert-before.ass" : "insert-after.ass";
		model.SaveAs(save);
		Require(!model.IsModified() && model.Path() == save, "Structural SaveAs failed to set its history checkpoint");
		SubtitleDocument disk;
		disk.Load(save);
		auto persisted = Lines(disk).at(static_cast<std::size_t>(row));
		Require(disk.RowCount() == 4 && persisted.start == added.start && persisted.end == added.end && persisted.style == "StyleB" && persisted.text.empty(), "Saved inserted row lost its exact timing/style");
		Require(model.Undo() && Lines(model) == original && model.IsModified(), "One Undo did not restore original IDs/content or leave saved structural revision dirty");
		Bookmark(model, 1, {0, 2}, caret);
		Require(!model.CanUndo() && model.Redo() && Lines(model) == lines && !model.IsModified(), "Redo did not restore the inserted identity and saved checkpoint");
		Bookmark(model, row, {row});
	}
	SubtitleDocument bounds;
	bounds.Load("document.ass");
	Require(bounds.InsertLine(true) && bounds.ActiveLine()->Start.GetMillisecond() == 0 && bounds.ActiveLine()->End.GetMillisecond() == 1000, "First-row insert ignored configured default duration");
	bounds.Undo();
	bounds.SelectMouse(2);
	Require(bounds.InsertLine(false) && bounds.ActiveLine()->Start.GetMillisecond() == 6500 && bounds.ActiveLine()->End.GetMillisecond() == 7500, "Last-row insert ignored configured default duration");
	Pass("DocumentInsertPreservesFieldsIdsBookmarksAndSaveCheckpoint");
}
void DocumentOpsSmoke::ModelVideoInsert() {
	for (bool before : {true, false}) {
		SubtitleDocument model;
		model.Load("row-frame-split-fold.ass");
		auto const original = Lines(model);
		int const active = before ? 4 : 5;
		Require(model.ApplyVisualSelection({0, 1}, active) && model.SourceToDisplayRow(1) == -1 && model.SourceToDisplayRow(active) == active - 1, "Video insertion fixture did not retain its folded source/display boundary and active nonmember");
		SubtitleTextSelection const caret{.insertion_point = 5, .selection_start = 1, .selection_end = 5};
		model.SetTextSelection(caret);
		auto const revision = model.Revision();
		int commits = 0, commit_type = 0;
		agi::signal::Connection connection = model.AddCommitDetailsListener([&](AssFileCommitDetails details) { ++commits; commit_type = details.type; });
		Require(model.InsertLineAtVideoTime(before, 3070) && model.Revision() == revision + 1 && model.IsModified() && model.CanUndo() && commits == 1 && commit_type == AssFile::COMMIT_DIAG_ADDREM, "Video insertion did not publish exactly one structural transaction");
		int const row = before ? 4 : 6;
		auto const after = Lines(model);
		auto const& added = after.at(static_cast<std::size_t>(row));
		Require(added.start == 3070 && added.end == 4070 && added.style == (before ? "Default" : "StyleB") && added.text.empty() && added.actor.empty() && added.effect.empty() && !added.comment && added.layer == 0 && added.margins == std::array<int, 3>{0, 0, 0}, "Video insertion copied source metadata or used neighboring subtitle times instead of frame-start time/default duration");
		Require(std::ranges::none_of(original, [&](auto const& line) { return line.id == added.id; }), "Video insertion reused a source dialogue identity");
		auto retained = after;
		retained.erase(retained.begin() + row);
		Require(retained == original && model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained" && model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"}, "Video insertion altered another source row, script metadata or styles");
		Require(std::next(model.ReadOnlyFile()->Events.begin(), row)->ExtradataIds.get().empty(), "Fresh video insertion inherited source extradata or a fold marker");
		auto const groups = model.FoldGroups();
		Require(groups.size() == 1 && groups[0].start == 0 && groups[0].end == 1 && groups[0].collapsed, "Video insertion placed its active source through the display-row projection or changed the earlier fold");
		Bookmark(model, row, {row});
		auto const path = before ? "video-insert-before.ass" : "video-insert-after.ass";
		model.SaveAs(path);
		SubtitleDocument disk;
		disk.Load(path);
		auto persisted = Lines(disk);
		Require(persisted.size() == after.size(), "Saved video insertion changed its event count");
		for (std::size_t index = 0; index < persisted.size(); ++index)
			persisted[index].id = after[index].id;
		Require(persisted == after && disk.FoldGroups().size() == 1 && disk.FoldGroups()[0].start == 0 && disk.FoldGroups()[0].end == groups[0].end && disk.FoldGroups()[0].collapsed && !model.IsModified(), "Video insertion did not persist exact fields, source fold and history checkpoint");
		Require(model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "One video insertion Undo failed to restore source fields/IDs or crossed its saved checkpoint");
		Bookmark(model, active, {0, 1}, caret);
		Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Video insertion Redo lost fresh identity or saved checkpoint");
		Bookmark(model, row, {row});
	}
	Pass("DocumentVideoInsertUsesFrameTimeFreshFieldsAndFoldedSourceWithHistory");

	for (bool before : {true, false}) {
		SubtitleDocument model;
		Require(!model.InsertLineAtVideoTime(before, 0) && !model.HasDocument() && model.Revision() == 0 && !model.CanUndo(), "No-document video insertion created content/history");
		model.Load("empty-document.ass");
		auto const revision = model.Revision();
		Require(!model.InsertLineAtVideoTime(before, 0) && model.RowCount() == 0 && model.Revision() == revision && !model.IsModified() && !model.CanUndo(), "No-active video insertion created content/history");
		for (int video_ms : {0, -20}) {
			model.Load("document.ass");
			model.SelectMouse(before ? 0 : 2);
			auto const original = Lines(model);
			Require(model.InsertLineAtVideoTime(before, video_ms), "Frame-zero video insertion rejected a valid active source");
			int const row = before ? 0 : 3;
			auto const after = Lines(model);
			Require(after[row].start == 0 && after[row].end == 1000 + video_ms && after[row].style == original[before ? 0 : 2].style && after[row].text.empty(), "Video insertion at a document edge substituted neighbor timing or recomputed duration after ASS start clamping");
			auto retained = after;
			retained.erase(retained.begin() + row);
			Require(retained == original, "Edge video insertion changed retained source rows");
			Bookmark(model, row, {row});
		}
	}
	Pass("DocumentVideoInsertHandlesFrameZeroAndRejectsMissingActiveWithoutHistory");
}
void DocumentOpsSmoke::ModelDelete() {
	for (auto const& selected : std::vector<std::vector<int>>{{0}, {1}, {2}, {0, 2}, {0, 1, 2}}) {
		SubtitleDocument model;
		model.Load("document.ass");
		auto original = Lines(model);
		model.SelectMouse(selected.front());
		for (std::size_t i = 1; i < selected.size(); ++i)
			model.SelectMouse(selected[i], {.ctrl = true});
		int old_active = selected.size() == 2 ? 1 : selected.back();
		model.SelectMouse(old_active, {.alt = true});
		SubtitleTextSelection caret{.insertion_point = 3, .selection_start = 0, .selection_end = 3};
		model.SetTextSelection(caret);
		auto revision = model.Revision();
		Require(model.DeleteSelectedLines() && model.Revision() == revision + 1 && model.IsModified(), "Delete failed to record exactly one transaction");
		auto after = Lines(model);
		if (selected.size() == 3) {
			DefaultLine(model);
			for (auto const& old : original)
				Require(after[0].id != old.id, "Delete-all fallback reused a deleted identity");
		}
		else {
			auto expected = original;
			for (int row : std::views::reverse(selected))
				expected.erase(expected.begin() + row);
			Require(after == expected, "Noncontiguous deletion changed survivor order/fields/IDs");
			int active = selected == std::vector<int>{1} || selected == std::vector<int>{2} ? 1 : 0;
			Bookmark(model, active, {active});
		}
		Require(model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained" && model.ReadOnlyFile()->GetStyles().size() == 3, "Delete discarded script metadata/styles");
		Require(model.Undo() && Lines(model) == original && !model.IsModified() && !model.CanUndo(), "Delete Undo did not restore all original lines in one clean checkpoint");
		Bookmark(model, old_active, selected, caret);
		Require(model.Redo() && Lines(model) == after && model.IsModified(), "Delete Redo failed to reuse the recorded survivor/replacement identities");
	}
	SubtitleDocument sole;
	sole.New();
	auto old = sole.ActiveLine()->Id;
	Require(sole.DeleteSelectedLines() && sole.ActiveLine()->Id != old && sole.IsModified(), "Deleting the sole line did not create a fresh undoable fallback");
	DefaultLine(sole);
	auto replacement = sole.ActiveLine()->Id;
	Require(sole.Undo() && sole.ActiveLine()->Id == old && !sole.IsModified() && sole.Redo() && sole.ActiveLine()->Id == replacement, "Sole-line deletion lost replacement history identity");
	Pass("DocumentDeletePreservesSurvivorsAndRestoresNoncontiguousHistory");
}
void DocumentOpsSmoke::OpenWorkspace() {
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(820, 840));
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, [](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(); }, [](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source); });
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	Require(workspace->Editor().GetButton(EditorAction::New)->GetEnabled() && !workspace->Editor().GetButton(EditorAction::InsertBefore)->GetEnabled() && !workspace->Editor().GetButton(EditorAction::InsertAfter)->GetEnabled() && !workspace->Editor().GetButton(EditorAction::Delete)->GetEnabled(), "Absent-document structural button states are wrong");
	Require(workspace->Editor().GetRowsMenuButton() == nullptr && TopMenu("Subtitle")->GetEnabled(), "Workspace retained Tools or disabled the shared Subtitle menu");
	OpenDocument("document.ass");
	dialogs->open_path = "document.y4m";
	Click(workspace->Video().GetButton(VideoAction::Open));
	queue.Until([&] {auto const& state=workspace->Video().Snapshot();return state.loaded && state.subtitles_ready && !state.subtitles_pending && !state.frame_pending && state.displayed_frame==25; });
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "TV.601", [&] { return queue.Flush(); });
	Require(Lit(Capture()) > 100, "Real subtitle renderer did not draw the structural fixture");
	dialogs->open_path = "silent.audio";
	Click(workspace->Audio().GetButton(AudioAction::Open));
	queue.Until([&] { return workspace->Audio().Snapshot().loaded; });
	Require(workspace->Video().Snapshot().selected_provider == "YUV4MPEG" && errors.empty(), "Structural workspace media failed to open");
}
void DocumentOpsSmoke::LiveStructural() {
	OpenWorkspace();
	auto video_generation = workspace->Video().Snapshot().source_generation;
	auto audio_generation = workspace->Audio().Snapshot().source_generation;
	auto original = Lines(document);
	auto pixels = Capture();
	auto const before_surface = workspace->Video().DebugSurfaceSnapshot();
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::InsertAfter);
	WaitFrame(before, 50);
	Grid(4, 1, {1}, false, {"4", "0", "2", "2"});
	Black(Capture());
	auto after = Lines(document);
	Require(after[0] == original[0] && after[2] == original[1] && after[3] == original[2] && after[1].start == 2000 && after[1].end == 3000 && after[1].style == "StyleA", "Insert-after button did not route shared structural semantics");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Grid(3, 0, {0}, false, {"4", "2", "2"});
	auto const restored_pixels = Capture();
	auto const after_surface = workspace->Video().DebugSurfaceSnapshot();
	std::ofstream comparison("document-ops-undo-pixels.tsv", std::ios::app);
	comparison << before_surface.width << ',' << before_surface.height << '\t' << after_surface.width << ',' << after_surface.height << '\t'
			   << before_surface.viewport.width << ',' << before_surface.viewport.height << '\t' << after_surface.viewport.width << ',' << after_surface.viewport.height
			   << '\t' << (restored_pixels == pixels) << '\t' << (SourceViewportPixels(restored_pixels, after_surface) == SourceViewportPixels(pixels, before_surface)) << '\n';
	Require(Lines(document) == original && restored_pixels == pixels, "Structural Undo failed to restore actual subtitle pixels and row identities");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 50);
	Grid(4, 1, {1});
	Black(Capture());
	Require(Lines(document) == after, "Structural Redo regenerated a different row identity");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::InsertBefore);
	WaitFrame(before, 0);
	Grid(4, 0, {0});
	Black(Capture());
	Require(document.ActiveLine()->Start.GetMillisecond() == 0 && document.ActiveLine()->End.GetMillisecond() == 1000 && Lines(document)[1] == original[0], "Insert-before button put the new row on the wrong side/time");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Grid(3, 0, {0});
	before = workspace->Video().DebugAcceptedFrameCount();
	Select(2, false, true);
	WaitFrame(before, 125);
	Require(document.SelectedRows() == std::vector<int>{0, 1, 2}, "Actual grid failed to select all rows for deletion");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Delete);
	WaitFrame(before, 0);
	Grid(1, 0, {0});
	DefaultLine(document);
	Black(Capture());
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 125);
	Grid(3, 2, {0, 1, 2});
	Require(Lines(document) == original && Lit(Capture()) > 25, "Delete-all Undo did not restore old rows and visible last-line glyphs");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 0);
	Grid(1, 0, {0});
	Black(Capture());
	Require(workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().source_generation == video_generation && workspace->Audio().Snapshot().loaded && workspace->Audio().Snapshot().source_generation == audio_generation,
			"Structural subtitle edits replaced already accepted media providers");
	// All four new controls must remain usable at the real host's minimum.
	window->SetBounds(window->GetLocation(), Size(820, 840));
	window->ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	std::vector<std::pair<std::string, GuiControl *>> controls{
		{"start", workspace->Editor().GetStartEditor()},
		{"end", workspace->Editor().GetEndEditor()},
		{"body", workspace->Editor().GetTextEditor()},
		{"grid", workspace->Editor().GetGrid()},
		{"file-menu", TopMenu("File")},
		{"edit-menu", TopMenu("Edit")},
		{"subtitle-menu", TopMenu("Subtitle")},
		{"timing-menu", TopMenu("Timing")}};
	for (auto const& [name, action] : std::array{
			 std::pair{"open", EditorAction::Open}, std::pair{"save", EditorAction::Save},
			 std::pair{"save-as", EditorAction::SaveAs}, std::pair{"undo", EditorAction::Undo},
			 std::pair{"redo", EditorAction::Redo}, std::pair{"apply", EditorAction::Apply},
			 std::pair{"discard", EditorAction::Discard}, std::pair{"cancel-load", EditorAction::CancelLoad},
			 std::pair{"snap-start", EditorAction::SnapStart}, std::pair{"snap-end", EditorAction::SnapEnd},
			 std::pair{"new", EditorAction::New}, std::pair{"insert-before", EditorAction::InsertBefore},
			 std::pair{"insert-after", EditorAction::InsertAfter}, std::pair{"delete", EditorAction::Delete}})
		controls.emplace_back(name, workspace->Editor().GetButton(action));
	auto const minimum_lines = Lines(document);
	auto const minimum_revision = document.Revision();
	auto const minimum_active = document.ActiveRow();
	auto const minimum_selected = document.SelectedRows();
	auto const minimum_modified = document.IsModified();
	auto const minimum_undo = document.CanUndo();
	auto const minimum_redo = document.CanRedo();
	auto *body = workspace->Editor().GetTextEditor();
	auto const minimum_caret_begin = body->GetCaretBegin();
	auto const minimum_caret_end = body->GetCaretEnd();
	auto *minimum_focus = window->GetGraphicsHost()->GetFocusedComposition();
	auto describe_bounds = [](auto const& bounds) {
		return "(" + std::to_string(bounds.x1) + "," + std::to_string(bounds.y1) + ")-(" +
			   std::to_string(bounds.x2) + "," + std::to_string(bounds.y2) + ")";
	};
	std::ofstream geometry("minimum-layout.tsv");
	geometry << "index\tname\tx1\ty1\tx2\ty2\twidth\theight\tpreferred_min_width\tpreferred_min_height\tvisible\tvisible_actual\thost_name\thost_opening\n";
	auto write_composition = [&](int index, std::string_view name, GuiGraphicsComposition *composition, std::string_view host_name) {
		auto const bounds = composition->GetGlobalBounds();
		auto const minimum = composition->GetPreferredMinSize();
		auto *host = composition->GetRelatedControlHost();
		geometry << index << '\t' << name << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2
				 << '\t' << bounds.Width() << '\t' << bounds.Height() << '\t' << minimum.x << '\t' << minimum.y
				 << '\t' << composition->GetVisible() << '\t' << composition->GetEventuallyVisible() << '\t' << host_name
				 << '\t' << (host && host->GetOpening()) << '\n';
	};
	write_composition(-1, "window-client", window->GetContainerComposition(), "main");
	for (vl::vint index = 0; index < window->GetChildrenCount(); ++index)
		if (auto *layout = dynamic_cast<WorkspaceLayout *>(window->GetChild(index))) {
			write_composition(-1, "workspace-root", layout->GetBoundsComposition(), "main");
			write_composition(-1, "workspace-table", layout->GetLayoutTable(), "main");
			write_composition(-1, "work-table", layout->GetWorkTable(), "main");
			write_composition(-1, "media-table", layout->GetMediaTable(), "main");
			write_composition(-1, "audio-table", layout->GetAudioTable(), "main");
			write_composition(-1, "status-mount", layout->GetStatusMount()->GetContainerComposition(), "main");
		}
	std::map<GuiControlHost *, std::vector<Rect>> seen;
	for (std::size_t index = 0; index < controls.size(); ++index) {
		auto const& [name, control] = controls[index];
		auto *host = control->GetRelatedControlHost();
		GuiToolstripButton *owner = nullptr;
		std::string host_name = "main";
		if (host != window.get()) {
			for (auto menu_name : {"File", "Edit", "Subtitle", "Timing"})
				if (auto *menu = TopMenu(menu_name); menu->GetToolstripSubMenu() == host) {
					owner = menu;
					host_name = menu_name;
				}
			Require(owner, "Document minimum-layout control belongs to an unexpected host: " + name);
			owner->SetSubMenuOpening(true);
			owner->GetToolstripSubMenu()->ForceCalculateSizeImmediately();
			Require(control->GetVisible(), "Native popup hid a required minimum-layout action: " + name);
			write_composition(-1, host_name + "-popup-client", host->GetContainerComposition(), host_name);
		}
		write_composition(static_cast<int>(index), name, control->GetBoundsComposition(), host_name);
		if (control->GetVisible()) {
			Require(host->GetOpening() && control->GetBoundsComposition()->GetEventuallyVisible(), "Document minimum-layout control is not open/visible: " + name);
			auto const host_client = host->GetContainerComposition()->GetGlobalBounds();
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			std::ostringstream clipped_message;
			clipped_message << "Document control clipped outside minimum-size layout: index=" << index << " name=" << name
							<< " bounds=" << describe_bounds(bounds) << " host=" << host_name << " client=" << describe_bounds(host_client) << "; inspect minimum-layout.tsv";
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= host_client.x1 && bounds.y1 >= host_client.y1 && bounds.x2 <= host_client.x2 && bounds.y2 <= host_client.y2,
					clipped_message.str());
			for (auto const& previous : seen[host])
				Require(std::max(bounds.x1, previous.x1) >= std::min(bounds.x2, previous.x2) || std::max(bounds.y1, previous.y1) >= std::min(bounds.y2, previous.y2),
						"New structural control overlaps an existing editor control: index=" + std::to_string(index) + " name=" + name +
							" bounds=" + describe_bounds(bounds) + " previous=" + describe_bounds(previous) + "; inspect minimum-layout.tsv");
			seen[host].push_back(bounds);
		}
		if (owner) {
			owner->SetSubMenuOpening(false);
			DrainPopupCloses(owner);
			Require(!owner->GetSubMenuOpening() && !host->GetOpening(), "Minimum-layout popup did not close: " + host_name);
		}
	}
	geometry.close();
	Require(static_cast<bool>(geometry), "Cannot write minimum-layout geometry evidence");
	Require(window->GetGraphicsHost()->GetFocusedComposition() == minimum_focus &&
				Lines(document) == minimum_lines && document.Revision() == minimum_revision && document.ActiveRow() == minimum_active &&
				document.SelectedRows() == minimum_selected && document.IsModified() == minimum_modified &&
				document.CanUndo() == minimum_undo && document.CanRedo() == minimum_redo &&
				body->GetCaretBegin() == minimum_caret_begin && body->GetCaretEnd() == minimum_caret_end,
			"Opening and closing minimum-layout native popups changed owner focus, document, history or caret");
	window->SetClientSize(Size(1100, 1040));
	window->ForceCalculateSizeImmediately();
	Pass("DocumentWorkspaceStructuralEditsRefreshGridAndLiveMedia");
}
void DocumentOpsSmoke::VirtualRows() {
	OpenDocument("many-lines.ass");
	Select(119);
	workspace->Editor().GetGrid()->EnsureItemVisible(119);
	Grid(120, 119, {119}, true);
	auto original = Lines(document);
	Click(EditorAction::InsertAfter);
	Grid(121, 120, {120}, true);
	auto added = Lines(document).back();
	Require(added.id != original.back().id && added.text.empty(), "End insertion reused the virtual row's previous identity/text");
	Click(EditorAction::Undo);
	Grid(120, 119, {119}, true);
	Require(Lines(document) == original, "Scrolled Undo changed old event identities");
	Click(EditorAction::Redo);
	Grid(121, 120, {120}, true);
	Require(Lines(document).back() == added, "Scrolled Redo did not realize the inserted row");
	Click(EditorAction::Delete);
	Grid(120, 119, {119}, true);
	Require(Lines(document) == original, "Deleting the last visible row retained stale native/model rows");
	Click(EditorAction::Undo);
	Grid(121, 120, {120}, true);
	Require(Lines(document).back() == added, "Delete Undo lost the end-row identity");
	Click(EditorAction::Redo);
	Grid(120, 119, {119}, true);
	OpenDocument("single-line.ass");
	auto sole = Lines(document);
	Click(EditorAction::Delete);
	Grid(1, 0, {0});
	Require(document.ActiveText().empty() && document.ActiveLine()->Id != sole[0].id, "Same-count deletion retained the former sole row");
	Click(EditorAction::Undo);
	Grid(1, 0, {0});
	Require(Lines(document) == sole, "Same-count Undo did not restore the sole native text row");
	Click(EditorAction::Redo);
	Grid(1, 0, {0});
	Pass("DocumentWorkspaceVirtualRowsFollowStructuralUndoRedo");
}
void DocumentOpsSmoke::DraftAndLoadingGuards() {
	OpenDocument("document.ass");
	auto& editor = workspace->Editor();
	auto *body = editor.GetTextEditor();
	SetBody("Live body with invalid pending timing");
	for (auto action : {EditorAction::InsertBefore, EditorAction::InsertAfter, EditorAction::Delete})
		Require(editor.GetButton(action)->GetEnabled(), "Live body editing still blocks structural commands");
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	auto revision = document.Revision();
	auto original = Lines(document);
	auto selected = document.SelectedRows();
	auto pixels = Capture();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto check_preserved = [&] {
		Require(Lines(document) == original && document.Revision() == revision && document.SelectedRows() == selected && document.Path() == "document.ass" && editor.HasDraft() && body->GetText() == L"Live body with invalid pending timing" && body->GetCaretBegin() == TextPos(0, 2) && body->GetCaretEnd() == TextPos(0, 7), "Blocked structural action changed document, draft or exact caret");
		Require(workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels && workspace->Audio().Snapshot().loaded, "Blocked structural action changed accepted media");
	};
	for (auto action : {EditorAction::InsertBefore, EditorAction::InsertAfter, EditorAction::Delete})
		Require(!editor.GetButton(action)->GetEnabled(), "Invalid timing left structural button enabled");
	Require(!editor.InsertLine(true) && !editor.InsertLine(false) && !editor.DeleteSelectedLines(), "Direct structural method bypassed the invalid-timing guard");
	check_preserved();
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	for (auto action : {EditorAction::InsertBefore, EditorAction::InsertAfter, EditorAction::Delete})
		Require(!editor.GetButton(action)->GetEnabled(), "Invalid timing left structural button enabled");
	Require(!editor.InsertLine(true) && !editor.InsertLine(false) && !editor.DeleteSelectedLines(), "Direct structural method applied an invalid draft");
	check_preserved();
	dialogs->open_path = "replacement.ass";
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Click(EditorAction::Open);
	Require(loader.IsLoading(), "Subtitle load was not held at its UI completion boundary");
	for (auto action : {EditorAction::New, EditorAction::InsertBefore, EditorAction::InsertAfter, EditorAction::Delete})
		Require(!editor.GetButton(action)->GetEnabled(), "Pending load left structural/New button enabled");
	auto prompts = dialogs->prompts;
	Require(!editor.New() && !editor.InsertLine(true) && !editor.InsertLine(false) && !editor.DeleteSelectedLines() && dialogs->prompts == prompts, "Pending-load methods opened a prompt or changed document");
	Click(EditorAction::CancelLoad);
	loader.CancelAndWait();
	queue.Until([&] { return !loader.IsLoading(); });
	check_preserved();
	Require(editor.GetStartEditor()->GetText() == L"invalid timing draft", "Cancelled pending load rewrote invalid timing text");
	Click(EditorAction::Discard);
	Pass("DocumentWorkspaceGuardsDraftsAndPendingLoads");
}
void DocumentOpsSmoke::NewGuards() {
	OpenDocument("document.ass");
	auto& editor = workspace->Editor();
	auto *body = editor.GetTextEditor();
	SetBody("Keep this draft when New is cancelled");
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	auto old = Lines(document);
	auto revision = document.Revision();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto pixels = Capture();
	auto preserved = [&] {
		Require(Lines(document) == old && document.Revision() == revision && document.Path() == "document.ass" && editor.HasDraft() && body->GetText() == L"Keep this draft when New is cancelled" && body->GetCaretBegin() == TextPos(0, 2) && body->GetCaretEnd() == TextPos(0, 7) && editor.GetStartEditor()->GetText() == L"invalid timing draft", "New cancellation/invalid Save discarded exact draft/bookmark/document");
		Require(workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels, "Unsuccessful New changed rendered subtitles");
	};
	dialogs->decisions.push_back(agi::InteractionResult::Cancel);
	Click(EditorAction::New);
	preserved();
	auto error_count = errors.size();
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	Click(EditorAction::New);
	Require(errors.size() == error_count + 1, "New with invalid Save did not report exactly one validation error");
	preserved();
	auto video_generation = workspace->Video().Snapshot().source_generation;
	auto audio_generation = workspace->Audio().Snapshot().source_generation;
	dialogs->decisions.push_back(agi::InteractionResult::No);
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::New);
	WaitFrame(before, 0);
	DefaultLine(document);
	Black(Capture());
	Grid(1, 0, {0});
	Require(document.Path().empty() && !document.CanUndo() && !document.IsModified() && !editor.HasDraft() && workspace->Video().Snapshot().source_generation == video_generation && workspace->Audio().Snapshot().source_generation == audio_generation, "Discard/New did not reset only subtitles while retaining accepted media");
	SetBody("Untitled draft with a cancelled SaveAs");
	revision = document.Revision();
	auto id = document.ActiveLine()->Id;
	accepted = workspace->Video().DebugAcceptedFrameCount();
	pixels = Capture();
	dialogs->save_path.clear();
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	auto saves = dialogs->saves;
	Click(EditorAction::New);
	Require(dialogs->saves == saves + 1 && dialogs->suggested == "Untitled.ass" && document.ActiveLine()->Id == id && document.Revision() == revision && document.Path().empty() && document.ActiveText() == "Untitled draft with a cancelled SaveAs" && document.IsModified() && !editor.HasDraft() && body->GetText() == L"Untitled draft with a cancelled SaveAs" && body->GetCaretBegin() == TextPos(0, 2) && body->GetCaretEnd() == TextPos(0, 7), "Cancelled untitled SaveAs applied/lost draft or suggested an invalid filename");
	Require(workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels && errors.size() == error_count + 1, "Cancelled SaveAs changed media or reported a spurious error");
	Pass("DocumentNewGuardsCancelInvalidSaveAndRetainsMedia");
}
void DocumentOpsSmoke::NewSaveFailure() {
	OpenDocument("document.ass");
	auto& editor = workspace->Editor();
	auto old = Lines(document);
	auto pixels = Capture();
	SetBody("Live body retained after failed Save");
	Require(editor.SetTimingDraft(1100, 1700), "Could not stage valid timing for failed-save case");
	std::ofstream("document.ass", std::ios::app) << "; external modification\n";
	auto external = ReadBytes("document.ass");
	auto revision = document.Revision();
	auto error_count = errors.size();
	auto before = workspace->Video().DebugAcceptedFrameCount();
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	Click(EditorAction::New);
	WaitFrame(before, 25);
	// Save deliberately applies a valid draft before I/O, just as Open/Close
	// already do. Failure must retain that undoable content, not perform New.
	Require(errors.size() == error_count + 1 && document.Path() == "document.ass" && document.RowCount() == 3 && document.ActiveLine()->Id == old[0].id && document.Revision() == revision + 1 && document.ActiveText() == "Live body retained after failed Save" && document.ActiveLine()->Start.GetMillisecond() == 1100 && document.ActiveLine()->End.GetMillisecond() == 1700 && document.IsModified() && document.CanUndo() && !editor.HasDraft(), "Failed Save/New lost applied content/history or replaced the old document");
	Require(editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7), "Failed Save lost the applied text bookmark");
	Require(ReadBytes("document.ass") == external, "Failed Save overwrote the externally changed file");
	Black(Capture());
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Require(document.ActiveText() == "Live body retained after failed Save" && document.ActiveLine()->Start.GetMillisecond() == old[0].start && document.ActiveLine()->End.GetMillisecond() == old[0].end && ReadBytes("document.ass") == external, "Timing Undo crossed the independent live-body history transaction");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Require(Lines(document) == old && Capture() == pixels, "Body Undo did not restore prior text and media after failed Save");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 25);
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 25);
	Require(document.ActiveText() == "Live body retained after failed Save" && document.IsModified(), "Failed-save draft was not retained by normal shared Redo");
	Require(editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7), "Redo of the failed-save edit lost its applied text bookmark");
	Pass("DocumentNewFailedSaveRetainsAppliedHistoryAndExternalFile");
}
void DocumentOpsSmoke::NewSaveAndDiscard() {
	// Work from a fresh untitled baseline so Yes must use explicit SaveAs.
	dialogs->decisions.push_back(agi::InteractionResult::No);
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::New);
	WaitFrame(before, 0);
	SetBody("Persist this before starting another document");
	Require(workspace->Editor().SetTimingDraft(250, 1250), "Could not stage timing before successful New/Save");
	auto old_id = document.ActiveLine()->Id;
	dialogs->save_path = "saved-before-new.ass";
	dialogs->decisions.push_back(agi::InteractionResult::Yes);
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::New);
	WaitFrame(before, 0);
	SubtitleDocument saved;
	saved.Load("saved-before-new.ass");
	Require(saved.ActiveText() == "Persist this before starting another document" && saved.ActiveLine()->Start.GetMillisecond() == 250 && saved.ActiveLine()->End.GetMillisecond() == 1250, "Successful New/Save failed to persist body and timing before replacement");
	DefaultLine(document);
	Grid(1, 0, {0});
	Black(Capture());
	Require(document.ActiveLine()->Id != old_id && document.Path().empty() && !document.CanUndo() && !document.CanRedo() && !document.IsModified() && !workspace->Editor().HasDraft(), "Successful New/Save retained prior path/history/draft");
	auto id = document.ActiveLine()->Id;
	int propagated = 0;
	auto *receiver = window->GetBoundsComposition()->GetEventReceiver();
	auto observer = receiver->keyDown.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& key) {if(key.code==VKEY::KEY_N) ++propagated; });
	before = workspace->Video().DebugAcceptedFrameCount();
	try {
		aegisub::gacui::smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Ctrl+N");
	}
	catch (...) {
		receiver->keyDown.Detach(observer);
		throw;
	}
	receiver->keyDown.Detach(observer);
	WaitFrame(before, 0);
	Require(propagated == 0 && document.ActiveLine()->Id != id && document.Path().empty() && workspace->Video().Snapshot().loaded && workspace->Audio().Snapshot().loaded, "Routed Ctrl+N failed to invoke New without replacing media");
	Pass("DocumentNewSuccessfulSaveAndDiscardStartFreshHistory");
}
void DocumentOpsSmoke::ModelFoldedProjection() {
	SubtitleDocument model;
	model.Load("row-order-fold.ass");
	auto const original = Lines(model);
	AssFile inspected(*model.ReadOnlyFile());
	Require(original.size() == 6 && inspected.Folding().Groups().size() == 1, "Persisted folded projection fixture did not load its source rows and fold");
	auto const all = model.QueryRows(0, 20);
	constexpr std::array visible{0, 2, 3, 4, 5};
	Require(all.first_row == 0 && all.total_rows == 5 && all.rows.size() == visible.size(), "Folded QueryRows did not report the display-row extent");
	for (std::size_t display = 0; display < visible.size(); ++display) {
		auto const source = visible[display];
		auto const& row = all.rows[display];
		Require(row.row_index == source && row.line_id == original[source].id && row.text == original[source].text, "Folded QueryRows lost source-row identity or displayed a hidden member");
	}
	auto const page = model.QueryRows(1, 3);
	Require(page.first_row == 1 && page.total_rows == 5 && page.rows.size() == 3, "Folded QueryRows did not page in display-row space");
	for (std::size_t offset = 0; offset < page.rows.size(); ++offset) {
		auto const source = visible[offset + 1];
		Require(page.rows[offset].row_index == source && page.rows[offset].line_id == original[source].id, "Folded QueryRows page used a source offset as its display offset");
	}
	Require(model.RowCount() == 6 && Lines(model) == original && !model.IsModified() && !model.CanUndo() && !model.CanRedo(), "Folded projection changed complete document content or clean history");
	Pass("DocumentPersistedFoldQueryRowsUsesDisplayExtentAndSourceIdentity");
}
void DocumentOpsSmoke::ModelDuplicate() {
	SubtitleDocument model;
	Require(!model.DuplicateSelectedLines() && model.Revision() == 0, "No-document duplication created history");
	model.Load("row-order-fold.ass");
	auto original = Lines(model);
	SelectRows(model, {0, 1, 4}, 5);
	SubtitleTextSelection caret{.insertion_point = 5, .selection_start = 1, .selection_end = 5};
	model.SetTextSelection(caret);
	auto revision = model.Revision();
	Require(model.DuplicateSelectedLines() && model.Revision() == revision + 1 && model.RowCount() == 9, "Discontiguous duplication did not create one transaction");
	auto after = Lines(model);
	constexpr std::array originals{0, 1, 4, 5, 6, 8};
	for (std::size_t i = 0; i < original.size(); ++i)
		Require(after[originals[i]] == original[i], "Duplicate changed an original row or placed copies before the selected run");
	constexpr std::array copy_rows{2, 3, 7};
	constexpr std::array source_rows{0, 1, 4};
	for (std::size_t i = 0; i < copy_rows.size(); ++i) {
		auto copy = after[copy_rows[i]];
		for (auto const& line : original)
			Require(copy.id != line.id, "Duplicate reused an original dialogue ID");
		for (std::size_t j = 0; j < i; ++j)
			Require(copy.id != after[copy_rows[j]].id, "Separate copies share the same dialogue ID");
		copy.id = original[source_rows[i]].id;
		Require(copy == original[source_rows[i]], "Duplicate did not preserve source timing/style/body/metadata fields");
	}
	Bookmark(model, 2, {2, 3, 7});
	AssFile inspected(*model.ReadOnlyFile());
	auto const& groups = inspected.Folding().Groups();
	Require(groups.size() == 2 && groups[0].start == 0 && groups[0].end == 1 && groups[1].start == 2 && groups[1].end == 3 && groups[0].id != groups[1].id && groups[0].collapsed && groups[1].collapsed, "Complete duplicated fold did not retain distinct boundaries/collapsed state");
	for (int index : {0, 2}) {
		auto row = model.ReadOnlyFile()->Events.begin();
		std::advance(row, index);
		auto extra = model.ReadOnlyFile()->GetExtradata(row->ExtradataIds.get());
		Require(std::ranges::any_of(extra, [](auto const& entry) { return entry.key == "row-order.test" && entry.value == "keep payload"; }), "Duplicate stripped unrelated per-line extradata");
	}
	model.SaveAs("duplicated-order.ass");
	Require(model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "Duplicate Undo did not restore all originals in one step");
	Bookmark(model, 5, {0, 1, 4}, caret);
	Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Duplicate Redo lost fresh IDs or the saved checkpoint");
	Bookmark(model, 2, {2, 3, 7});
	Pass("DocumentDuplicateUsesFreshRunCopiesAndSharedHistory");
}
void DocumentOpsSmoke::ModelMove() {
	for (bool up : {true, false}) {
		SubtitleDocument model;
		model.Load("row-order.ass");
		auto original = Lines(model);
		SelectRows(model, {0, 2, 3, 5}, 4);
		SubtitleTextSelection caret{.insertion_point = 5, .selection_start = 1, .selection_end = 5};
		model.SetTextSelection(caret);
		auto revision = model.Revision();
		int content = 0, active = 0;
		agi::signal::Connection content_connection = model.AddContentChangedListener([&] { ++content; });
		agi::signal::Connection active_connection = model.AddActiveLineChangedListener([&] { ++active; });
		std::array<int, 6> order = up ? std::array{0, 2, 3, 1, 5, 4} : std::array{1, 0, 4, 2, 3, 5};
		auto expected = Reordered(original, order);
		Require(model.MoveSelectedLines(up) && Lines(model) == expected && model.Revision() == revision + 1 && content == 1 && active == 0, "Move did not preserve shared one-row/boundary-run semantics and active identity");
		Bookmark(model, up ? 5 : 2, up ? std::vector<int>{0, 1, 2, 4} : std::vector<int>{1, 3, 4, 5}, caret);
		Require(model.Undo() && Lines(model) == original && !model.IsModified() && !model.CanUndo(), "Move Undo did not restore original identity order once");
		Bookmark(model, 4, {0, 2, 3, 5}, caret);
		Require(model.Redo() && Lines(model) == expected, "Move Redo changed row IDs or fields");
	}
	SubtitleDocument boundary;
	boundary.Load("row-order.ass");
	for (bool up : {true, false}) {
		SelectRows(boundary, up ? std::vector<int>{0, 1} : std::vector<int>{4, 5}, up ? 0 : 5);
		auto original = Lines(boundary);
		auto revision = boundary.Revision();
		Require(!boundary.MoveSelectedLines(up) && Lines(boundary) == original && boundary.Revision() == revision && !boundary.CanUndo() && !boundary.IsModified(), "Boundary-only move created history or wrapped selection");
	}
	SelectRows(boundary, {0, 1, 2, 3, 4, 5}, 3);
	auto revision = boundary.Revision();
	Require(!boundary.MoveSelectedLines(true) && !boundary.MoveSelectedLines(false) && boundary.Revision() == revision, "All-selected move changed order");
	SubtitleDocument empty;
	Require(!empty.MoveSelectedLines(true) && !empty.MoveSelectedLines(false), "Absent document accepted row movement");
	for (bool sort : {false, true}) {
		SubtitleDocument anchored;
		anchored.Load("row-order.ass");
		anchored.SelectMouse(1);
		anchored.SelectMouse(3, {.shift = true});
		auto id = anchored.ActiveLine()->Id;
		SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
		anchored.SetTextSelection(caret);
		Require(anchored.AnchorRow() == 1 && anchored.ActiveRow() == 3, "Live-anchor fixture did not retain a distinct Shift anchor");
		Require(sort ? anchored.SortLines(SubtitleSortKey::End, false) : anchored.MoveSelectedLines(false), "Distinct-anchor reorder was unexpectedly a no-op");
		Require(anchored.ActiveLine()->Id == id && anchored.AnchorRow() == 2 && anchored.ActiveRow() == (sort ? 5 : 4) && anchored.TextSelection().insertion_point == 4, "Reorder changed live anchor identity or active caret");
		anchored.SelectMouse(0, {.shift = true});
		Require(anchored.AnchorRow() == 2 && anchored.ActiveRow() == 0 && anchored.SelectedRows() == std::vector<int>{0, 1, 2}, "Shift selection after reorder followed active row instead of the preserved anchor identity");
	}
	Pass("DocumentMovePreservesIdentityBookmarksAndBoundaryNoOps");
}
void DocumentOpsSmoke::ModelSort() {
	for (std::size_t key = 0; key < SortKeys.size(); ++key)
		for (bool selected_only : {false, true}) {
			SubtitleDocument model;
			model.Load(SortFixture(SortKeys[key]));
			auto original = Lines(model);
			SelectRows(model, {0, 1, 3, 4, 5}, selected_only ? 2 : 1);
			int const caret_end = key >= 6 && !selected_only ? 2 : 4;
			SubtitleTextSelection caret{.insertion_point = caret_end, .selection_start = 1, .selection_end = caret_end};
			model.SetTextSelection(caret);
			auto order = selected_only ? SortedRuns[key] : SortedAll[key];
			auto expected = Reordered(original, order);
			auto revision = model.Revision();
			Require(model.SortLines(SortKeys[key], selected_only) && model.Revision() == revision + 1 && Lines(model) == expected, "Sort key/scope/tie order differs from the independent expected permutation");
			std::vector<int> selected;
			int active = -1;
			for (std::size_t row = 0; row < order.size(); ++row) {
				if (order[row] != 2)
					selected.push_back(static_cast<int>(row));
				if (order[row] == (selected_only ? 2 : 1))
					active = static_cast<int>(row);
			}
			Bookmark(model, active, selected, caret);
			revision = model.Revision();
			Require(!model.SortLines(SortKeys[key], selected_only) && Lines(model) == expected && model.Revision() == revision && model.CanUndo() && model.IsModified(), "Already-sorted input changed revision/history/dirty state");
			Require(model.Undo() && Lines(model) == original && !model.CanUndo() && !model.IsModified(), "One sort Undo did not restore tied-row order and clean checkpoint");
			Bookmark(model, selected_only ? 2 : 1, {0, 1, 3, 4, 5}, caret);
			Require(model.Redo() && Lines(model) == expected, "Sort Redo changed stable tied identities");
		}
	for (std::size_t key = 6; key < SortKeys.size(); ++key)
		for (bool selected_only : {false, true}) {
			SubtitleDocument folded;
			folded.Load("row-text-sort-fold.ass");
			auto const original = Lines(folded);
			if (selected_only)
				Require(folded.ApplyVisualSelection({0, 1, 3, 4, 5}, 2), "Cannot select hidden text-sort source rows");
			else {
				folded.SelectMouse(0);
				folded.SelectMouse(3, {.shift = true});
			}
			auto const selected = folded.SelectedRows();
			int const active = folded.ActiveRow();
			int const anchor = folded.AnchorRow();
			Require(folded.DisplayRowCount() == 5 && std::ranges::none_of(folded.QueryRows(0, 6).rows, [](auto const& row) { return row.row_index == 1; }), "Text-sort source member was not hidden before sorting");
			SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
			folded.SetTextSelection(caret);
			auto const& order = selected_only ? SortedRuns[key] : SortedAll[key];
			auto const expected = Reordered(original, order);
			auto position = [&](int source) { return static_cast<int>(std::ranges::find(order, source) - order.begin()); };
			std::vector<int> expected_selected;
			for (std::size_t row = 0; row < order.size(); ++row)
				if (std::ranges::find(selected, order[row]) != selected.end())
					expected_selected.push_back(static_cast<int>(row));
			Require(folded.SortLines(SortKeys[key], selected_only) && Lines(folded) == expected, "Collapsed projection omitted a hidden source from text sorting");
			Require(folded.ActiveRow() == position(active) && folded.AnchorRow() == position(anchor) && folded.SelectedRows() == expected_selected && folded.TextSelection().insertion_point == 4 && folded.TextSelection().selection_start == 1 && folded.TextSelection().selection_end == 4, "Text sort replaced source selection, live Shift anchor or active caret identity");
			bool const keeps_fold = key == 9 || (selected_only && key != 8);
			auto const groups = folded.FoldGroups();
			Require(groups.size() == (keeps_fold ? 1u : 0u) && folded.DisplayRowCount() == (keeps_fold ? 5 : 6), "Text sort retained broken fold membership or removed an unchanged collapsed fold");
			if (keeps_fold)
				Require(groups[0].start == 0 && groups[0].end == 1 && groups[0].collapsed, "Text sort changed surviving fold boundaries or collapsed state");
			auto const projection = folded.QueryRows(0, 6);
			for (auto const& row : projection.rows)
				Require(row.line_id == expected[static_cast<std::size_t>(row.row_index)].id && (!keeps_fold || row.row_index != 1), "Text-sort display projection retained a stale source identity or hidden member");
			Require(folded.Undo() && Lines(folded) == original && folded.FoldGroups().size() == 1 && folded.DisplayRowCount() == 5 && !folded.IsModified() && !folded.CanUndo(), "Text-sort Undo did not restore complete hidden-source content and fold history once");
			Bookmark(folded, active, selected, caret);
			Require(folded.Redo() && Lines(folded) == expected && folded.FoldGroups().size() == groups.size() && folded.DisplayRowCount() == (keeps_fold ? 5 : 6), "Text-sort Redo changed source IDs, order or fold repair");
		}
	Pass("DocumentTextSortIncludesHiddenSourcesAndPreservesLiveAnchors");
	SubtitleDocument model;
	model.Load("row-order.ass");
	SelectRows(model, {0, 2, 4}, 2);
	auto original = Lines(model);
	auto revision = model.Revision();
	for (auto key : SortKeys)
		Require(!model.SortLines(key, true) && Lines(model) == original && model.Revision() == revision && !model.CanUndo(), "Selected-only singleton runs sorted across gaps or fell back to sort-all");
	model.Load("empty-document.ass");
	revision = model.Revision();
	Require(model.SelectedRows().empty(), "Empty-selection sort fixture has selected rows");
	for (auto key : SortKeys)
		Require(!model.SortLines(key, true) && !model.SortLines(key, false) && model.Revision() == revision && !model.CanUndo(), "Empty document/selection sort created history");
	model.New();
	revision = model.Revision();
	for (auto key : SortKeys)
		Require(!model.SortLines(key, true) && !model.SortLines(key, false) && model.Revision() == revision, "Single-row sort created history");
	Pass("DocumentSortUsesStableKeysAndSelectedRunScope");
}

void DocumentOpsSmoke::ModelJoin() {
	using aegisub::subtitle_edit_ops::JoinMode;
	constexpr std::array modes{JoinMode::Concatenate, JoinMode::KeepFirst, JoinMode::Karaoke, JoinMode::WithLineBreaks};
	constexpr std::array texts{"order-0 order-1 order-5", "order-0", R"({\k100}order-0{\k500}order-1{\k100}order-5)", R"(order-0\Norder-1\Norder-5)"};
	SubtitleDocument absent;
	Require(!absent.JoinSelectedLines(JoinMode::Concatenate) && absent.Revision() == 0, "Absent-document Join created history");
	for (std::size_t mode = 0; mode < modes.size(); ++mode) {
		SubtitleDocument model;
		model.Load("row-join.ass");
		auto original = Lines(model);
		auto revision = model.Revision();
		Require(!model.JoinSelectedLines(modes[mode]) && model.Revision() == revision && !model.CanUndo(), "Singleton Join changed content or history");
		SelectRows(model, {0, 1, 5}, 4);
		SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
		model.SetTextSelection(caret);
		revision = model.Revision();
		auto merged = original[0];
		merged.text = texts[mode];
		merged.end = 6000;
		auto expected = std::vector<LineState>{merged, original[2], original[3], original[4]};
		Require(model.JoinSelectedLines(modes[mode]) && Lines(model) == expected && model.Revision() == revision + 1 && model.IsModified(), "Join changed first-row start/metadata/identity, retained removed rows or used the wrong text mode");
		Bookmark(model, 0, {0});
		auto path = "joined-" + std::to_string(mode) + ".ass";
		model.SaveAs(path);
		SubtitleDocument disk;
		disk.Load(path);
		auto persisted = Lines(disk);
		Require(persisted.size() == expected.size(), "Join save/reopen lost rows");
		for (std::size_t row = 0; row < persisted.size(); ++row)
			persisted[row].id = expected[row].id;
		Require(persisted == expected && model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "Join persistence or one-step Undo changed content");
		Bookmark(model, 4, {0, 1, 5}, caret);
		Require(model.Redo() && Lines(model) == expected && !model.IsModified(), "Join Redo lost the first ID or saved checkpoint");
		Bookmark(model, 0, {0});
	}
	Pass("DocumentJoinModesRetainFirstIdentityFieldsAndSharedHistory");
}

void DocumentOpsSmoke::ModelSwap() {
	SubtitleDocument model;
	Require(!model.SwapSelectedLines() && model.Revision() == 0, "Absent-document Swap created history");
	model.Load("row-order-fold.ass");
	auto original = Lines(model);
	auto revision = model.Revision();
	Require(!model.SwapSelectedLines() && model.Revision() == revision && !model.CanUndo(), "Singleton Swap changed content or history");
	SelectRows(model, {0, 4}, 4);
	SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
	model.SetTextSelection(caret);
	auto expected = original;
	std::swap(expected[0], expected[4]);
	revision = model.Revision();
	Require(model.SwapSelectedLines() && Lines(model) == expected && model.Revision() == revision + 1 && model.FoldGroups().empty(), "Swap did not move exact source identities or repair broken fold boundaries");
	Bookmark(model, 0, {0, 4}, caret);
	Require(model.Undo() && Lines(model) == original && model.FoldGroups().size() == 1 && model.FoldGroups()[0].collapsed && !model.IsModified(), "Swap Undo did not restore IDs and collapsed fold markers");
	Bookmark(model, 4, {0, 4}, caret);
	Require(model.Redo() && Lines(model) == expected && model.FoldGroups().empty(), "Swap Redo changed row identity or fold repair");
	Bookmark(model, 0, {0, 4}, caret);
	SelectRows(model, {0, 2, 4}, 2);
	revision = model.Revision();
	Require(!model.SwapSelectedLines() && Lines(model) == expected && model.Revision() == revision, "Swap accepted more than exactly two source rows");
	Pass("DocumentSwapMovesTwoSourceIdsAndRestoresFoldedHistory");
}

void DocumentOpsSmoke::ModelSelectAll() {
	SubtitleDocument model;
	model.SelectAllLines();
	Require(model.Revision() == 0 && model.SelectedRows().empty(), "Absent-document Select All changed state");
	model.Load("row-order-fold.ass");
	model.SelectMouse(2);
	model.SelectMouse(4, {.shift = true});
	auto const original = Lines(model);
	auto const revision = model.Revision();
	auto const committed = model.CommittedRevision();
	SubtitleTextSelection caret{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
	model.SetTextSelection(caret);
	int selected = 0;
	agi::signal::Connection connection = model.AddSelectedSetChangedListener([&] { ++selected; });
	model.SelectAllLines();
	Require(model.SelectedRows() == std::vector<int>{0, 1, 2, 3, 4, 5} && model.ActiveRow() == 4 && model.AnchorRow() == 2 && model.TextSelection().selection_start == 1 && model.TextSelection().selection_end == 4 && model.DisplayRowCount() == 5 && model.FoldGroups()[0].collapsed, "Select All omitted a hidden source row or changed live active/anchor/caret/folds");
	Require(Lines(model) == original && model.Revision() == revision + 1 && model.CommittedRevision() == committed && !model.IsModified() && !model.CanUndo() && selected == 1, "Select All edited content/history or failed to publish selection once");
	model.SelectAllLines();
	Require(model.Revision() == revision + 1 && selected == 1, "Repeated Select All published a spurious edit");
	Pass("DocumentSelectAllIncludesHiddenSourcesWithoutContentHistory");
}

void DocumentOpsSmoke::ModelWhitespaceSplit() {
	SubtitleDocument model;
	Require(!model.SplitSelectedLinesByWhitespace() && model.Revision() == 0, "Absent-document whitespace split created history");
	model.Load("row-whitespace.ass");
	auto original = Lines(model);
	SelectRows(model, {1, 3, 4}, 3);
	auto revision = model.Revision();
	Require(!model.SplitSelectedLinesByWhitespace() && Lines(model) == original && model.Revision() == revision && !model.CanUndo(), "Whitespace-only/single-token/ASS escape rows were trimmed or split");
	model.Load("row-whitespace-fold.ass");
	original = Lines(model);
	Require(model.ApplyVisualSelection({0, 1, 2, 4}, 3), "Could not prepare hidden-source split selection");
	SubtitleTextSelection caret{.insertion_point = 3, .selection_start = 1, .selection_end = 3};
	model.SetTextSelection(caret);
	revision = model.Revision();
	Require(model.SplitSelectedLinesByWhitespace() && model.RowCount() == 8 && model.Revision() == revision + 1, "Unicode whitespace split did not insert exactly the nonempty fragments in one transaction");
	auto after = Lines(model);
	constexpr std::array sources{0, 0, 0, 1, 2, 2, 3, 4};
	constexpr std::array texts{"Alpha", "Beta", R"({\i1}G\Ntail)", "", R"({\b1}X)", "Y", "", ""};
	for (std::size_t row = 0; row < after.size(); ++row) {
		auto expected = original[sources[row]];
		expected.id = after[row].id;
		if (sources[row] == 0 || sources[row] == 2)
			expected.text = texts[row];
		Require(after[row] == expected, "Whitespace split changed fragment timing/metadata or UTF-8/ASS text bytes");
		for (std::size_t previous = 0; previous < row; ++previous)
			Require(after[row].id != after[previous].id, "Whitespace fragments share a dialogue identity");
	}
	for (auto const [row, source] : std::array<std::pair<int, int>, 5>{{{0, 0}, {3, 1}, {4, 2}, {6, 3}, {7, 4}}})
		Require(after[row].id == original[source].id, "Whitespace split replaced an original dialogue identity");
	for (int row : {1, 2, 5})
		Require(std::ranges::none_of(original, [&](auto const& line) { return line.id == after[row].id; }), "Whitespace fragment reused an original ID");
	Bookmark(model, 6, {0, 1, 2, 3, 4, 5, 7}, caret);
	auto const groups = model.FoldGroups();
	Require(groups.size() == 1 && groups[0].start == 0 && groups[0].end == 3 && groups[0].collapsed, "Whitespace fragments cloned fold markers or failed to remain inside original boundaries");
	auto line = model.ReadOnlyFile()->Events.begin();
	for (int row = 0; row <= 2; ++row, ++line) {
		auto const extra = model.ReadOnlyFile()->GetExtradata(line->ExtradataIds);
		Require(std::ranges::any_of(extra, [](auto const& entry) { return entry.key == "document-ops-test" && entry.value == "keep payload"; }), "Whitespace fragment discarded unrelated extradata");
		if (row != 0)
			Require(extra.size() == 1, "Fresh whitespace fragment retained copied fold markers");
	}
	Require(model.Undo() && Lines(model) == original && !model.IsModified() && !model.CanUndo(), "Whitespace split Undo failed to restore all source fields once");
	Bookmark(model, 3, {0, 1, 2, 4}, caret);
	Require(model.Redo() && Lines(model) == after && model.FoldGroups()[0].end == 3, "Whitespace split Redo lost fragment IDs or fold membership");
	Bookmark(model, 6, {0, 1, 2, 3, 4, 5, 7}, caret);
	Pass("DocumentWhitespaceSplitPreservesUnicodeMetadataIdsAndFolding");
}

void DocumentOpsSmoke::ModelKaraokeSplit() {
	SubtitleDocument model;
	Require(!model.SplitSelectedLinesByKaraoke() && model.Revision() == 0 && !model.HasDocument(), "No-document karaoke split created content/history");
	model.Load("empty-document.ass");
	auto revision = model.Revision();
	Require(!model.SplitSelectedLinesByKaraoke() && model.RowCount() == 0 && model.Revision() == revision && !model.CanUndo(), "Empty-document karaoke split created content/history");
	model.Load("row-karaoke-fold.ass");
	auto const original = Lines(model);
	Require(model.ApplyVisualSelection({0, 2, 3}, 5), "Could not prepare karaoke no-op partitions");
	SubtitleTextSelection const caret{.insertion_point = 6, .selection_start = 1, .selection_end = 6};
	model.SetTextSelection(caret);
	revision = model.Revision();
	int commits = 0, commit_type = 0;
	agi::signal::Connection connection = model.AddCommitDetailsListener([&](AssFileCommitDetails details) { ++commits; commit_type = details.type; });
	Require(model.BeginFontPreview(), "Could not establish font-preview ownership before karaoke no-op");
	Require(!model.SplitSelectedLinesByKaraoke() && Lines(model) == original && model.Revision() == revision && !model.IsModified() && !model.CanUndo() && !model.CanRedo() && commits == 0, "Plain/single-syllable/empty-zero karaoke rows were changed or recorded as history");
	Require(!model.BeginFontPreview(), "Karaoke no-op retired the existing font-preview transaction");
	model.CancelFontPreview();
	Bookmark(model, 5, {0, 2, 3}, caret);
	Require(model.ApplyVisualSelection({}, 5), "Could not prepare karaoke empty selection");
	revision = model.Revision();
	Require(!model.SplitSelectedLinesByKaraoke() && Lines(model) == original && model.Revision() == revision && !model.CanUndo() && commits == 0, "Empty-selection karaoke split copied its active nonmember");
	Bookmark(model, 5, {}, caret);
	Pass("DocumentKaraokeSplitRejectsMissingAndUnsplittableSourcesWithoutHistory");

	Require(model.ApplyVisualSelection({0, 1, 2, 4}, 5) && model.SourceToDisplayRow(1) == -1, "Could not prepare karaoke mixed hidden-source selection");
	model.SetTextSelection(caret);
	revision = model.Revision();
	Require(model.SplitSelectedLinesByKaraoke() && model.Revision() == revision + 1 && commits == 1 && commit_type == (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL), "Karaoke replacement did not publish exactly one ADDREM/FULL transaction");
	auto const after = Lines(model);
	constexpr std::array sources{0, 1, 1, 2, 3, 4, 4, 5};
	std::array<std::string, 8> const texts{
		"plain boundary", "{\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82", "{\\i1}e\xCC\x81", "{\\k20}single", "{\\k0}{\\k0}", " A", "\xD0\x91", "active nonmember"};
	constexpr std::array starts{3000, 1000, 1200, 3000, 2000, 1100, 1500, 4000};
	constexpr std::array ends{8000, 1200, 6000, 5000, 8000, 1300, 7000, 5000};
	Require(after.size() == sources.size(), "Karaoke split omitted a syllable or replaced a no-op source");
	for (std::size_t row = 0; row < after.size(); ++row) {
		auto expected = original[sources[row]];
		expected.id = after[row].id;
		expected.start = starts[row];
		expected.end = ends[row];
		expected.text = texts[row];
		Require(after[row] == expected, "Karaoke split lost normalized time, Unicode/ASS bytes, source metadata or document ordering");
		for (std::size_t previous = 0; previous < row; ++previous)
			Require(after[row].id != after[previous].id, "Karaoke replacement syllables share a dialogue identity");
	}
	for (auto const [row, source] : std::array<std::pair<int, int>, 4>{{{0, 0}, {3, 2}, {4, 3}, {7, 5}}})
		Require(after[row].id == original[source].id, "Karaoke split replaced a skipped or unselected source identity");
	for (int row : {1, 2, 5, 6}) {
		Require(std::ranges::none_of(original, [&](auto const& line) { return line.id == after[row].id; }), "Karaoke split retained a replaced source identity");
		auto const extras = model.ReadOnlyFile()->GetExtradata(std::next(model.ReadOnlyFile()->Events.begin(), row)->ExtradataIds);
		Require(extras.size() == 1 && extras.front().key == "karaoke-payload" && extras.front().value == "retained syllable payload", "Karaoke syllable lost unrelated extradata or inherited a fold marker");
	}
	Require(std::ranges::none_of(after, [&](auto const& line) { return line.id == original[1].id || line.id == original[4].id; }), "Karaoke split left a replaced source in the document");
	Bookmark(model, 1, {1, 2, 5, 6});
	auto const groups = model.FoldGroups();
	Require(groups.size() == 1 && groups[0].start == 0 && groups[0].end == 3 && groups[0].collapsed && model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained" && model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"}, "Karaoke replacement changed retained fold boundaries, script metadata or styles");
	model.SaveAs("karaoke-split.ass");
	SubtitleDocument disk;
	disk.Load("karaoke-split.ass");
	auto persisted = Lines(disk);
	Require(persisted.size() == after.size(), "Saved karaoke replacement changed event count");
	for (std::size_t row = 0; row < persisted.size(); ++row)
		persisted[row].id = after[row].id;
	Require(persisted == after && disk.FoldGroups().size() == 1 && disk.FoldGroups()[0].start == 0 && disk.FoldGroups()[0].end == 3 && disk.FoldGroups()[0].collapsed && !model.IsModified(), "Karaoke replacement did not persist exact fields, fold state or save checkpoint");
	Require(model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "Karaoke Undo did not restore all original identities/content in one step");
	Bookmark(model, 5, {0, 1, 2, 4}, caret);
	Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Karaoke Redo did not restore generated identities or save checkpoint");
	Bookmark(model, 1, {1, 2, 5, 6});
	Pass("DocumentKaraokeSplitReplacesMixedHiddenSourcesPreservingFieldsFoldsAndHistory");

	SubtitleDocument boundaries;
	boundaries.Load("row-karaoke-boundary-fold.ass");
	auto const boundary_original = Lines(boundaries);
	Require(boundaries.ApplyVisualSelection({0, 1, 2}, 1), "Could not select complete karaoke source fold");
	Require(boundaries.SplitSelectedLinesByKaraoke(), "Karaoke split refused a complete selected fold");
	auto const boundary_after = Lines(boundaries);
	std::array<std::string, 6> const boundary_texts{"left", "right", "{\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82", "{\\i1}e\xCC\x81", "a", "b"};
	constexpr std::array boundary_starts{3000, 3100, 1000, 1200, 3000, 3100};
	constexpr std::array boundary_ends{3100, 8000, 1200, 6000, 3100, 5000};
	Require(boundary_after.size() == 9 && boundaries.FoldGroups().empty(), "Complete karaoke replacement cloned source fold boundaries or left an orphan group");
	for (int row = 0; row < 6; ++row) {
		auto expected = boundary_original[row / 2];
		expected.id = boundary_after[row].id;
		expected.text = boundary_texts[row];
		expected.start = boundary_starts[row];
		expected.end = boundary_ends[row];
		Require(boundary_after[row] == expected && std::ranges::none_of(boundary_original, [&](auto const& line) { return line.id == expected.id; }), "Complete karaoke replacement lost literal syllable fields or reused source IDs");
		auto const extras = boundaries.ReadOnlyFile()->GetExtradata(std::next(boundaries.ReadOnlyFile()->Events.begin(), row)->ExtradataIds);
		Require(extras.size() == 1 && extras.front().key == "karaoke-payload", "Complete karaoke replacement copied fold markers into generated syllables");
	}
	Require(std::vector<LineState>(boundary_after.begin() + 6, boundary_after.end()) == std::vector<LineState>(boundary_original.begin() + 3, boundary_original.end()), "Complete karaoke replacement changed unselected rows");
	Bookmark(boundaries, 0, {0, 1, 2, 3, 4, 5});
	Require(boundaries.Undo() && Lines(boundaries) == boundary_original && boundaries.FoldGroups().size() == 1 && boundaries.Redo() && Lines(boundaries) == boundary_after && boundaries.FoldGroups().empty(), "Karaoke boundary replacement did not restore original fold/IDs through Undo/Redo");
	Pass("DocumentKaraokeSplitRemovesReplacedFoldBoundariesWithoutCopyingMarkers");

	SubtitleDocument preview;
	preview.Load("row-karaoke-fold.ass");
	Require(preview.ApplyVisualSelection({1}, 1), "Could not select the karaoke source for rendered font preview");
	auto const pristine = Lines(preview);
	FontFamilySelectionModel const families;
	FontFaceDialogSelection const font{.face_name = "PreviewOnly", .point_size = 47, .face_modified = true};
	Require(preview.BeginFontPreview() && preview.PreviewFontSelection(font, families) && Lines(preview) != pristine && preview.ActiveText().find("PreviewOnly") != std::string::npos && !preview.IsModified() && !preview.CanUndo(), "Karaoke preview fixture did not publish transient font tags without history");
	auto const committed = preview.CommittedRevision();
	Require(preview.SplitSelectedLinesByKaraoke() && preview.CommittedRevision() == committed + 1, "Karaoke preview replacement did not create exactly one permanent transaction");
	auto const preview_after = Lines(preview);
	auto expected_preview = pristine;
	auto first = pristine[1], second = pristine[1];
	first.id = preview_after.at(1).id;
	first.end = 1200;
	first.text = "{\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82";
	second.id = preview_after.at(2).id;
	second.start = 1200;
	second.text = "{\\i1}e\xCC\x81";
	expected_preview[1] = first;
	expected_preview.insert(expected_preview.begin() + 2, second);
	Require(preview_after == expected_preview, "Karaoke replacement committed transient font preview tags instead of pristine syllable text");
	Bookmark(preview, 1, {1, 2});
	preview.CancelFontPreview();
	Require(Lines(preview) == preview_after && preview.Undo() && Lines(preview) == pristine && !preview.CanUndo() && !preview.IsModified(), "Karaoke preview retirement retained stale source ownership or created preview history");
	Bookmark(preview, 1, {1});
	Require(preview.Redo() && Lines(preview) == preview_after, "Karaoke preview replacement Redo restored transient font tags");
	Pass("DocumentKaraokeSplitRetiresRenderedPreviewWithoutPersistingTransientTags");
}

void DocumentOpsSmoke::ModelCursorSplit() {
	constexpr std::array modes{SubtitleCursorSplitMode::Estimate, SubtitleCursorSplitMode::Preserve, SubtitleCursorSplitMode::Video};
	for (auto mode : modes) {
		SubtitleDocument model;
		model.Load("row-cursor-split-fold.ass");
		Require(model.SourceToDisplayRow(1) == -1 && model.SourceToDisplayRow(2) == -1, "Cursor fixture did not initially conceal selected and active sources");
		auto const original = Lines(model);
		auto selected = mode == SubtitleCursorSplitMode::Preserve ? std::vector<int>{0, 1, 2, 4} : std::vector<int>{0, 1, 4};
		SelectRows(model, selected, 2);
		SubtitleTextSelection caret{.insertion_point = 17, .selection_start = 17, .selection_end = 12};
		model.SetTextSelection(caret);
		auto const revision = model.Revision();
		Require(model.SplitLineAtCursor(mode, 4100) && model.RowCount() == 7 && model.Revision() == revision + 1 && model.IsModified(), "Cursor split did not create exactly one structural transaction");
		auto after = Lines(model);
		auto first = original[2];
		first.text = "{\\b1}\xE7\x8C\xAB\xF0\x9F\x99\x82"
					 "e\xCC\x81";
		first.end = mode == SubtitleCursorSplitMode::Estimate ? 5000 : mode == SubtitleCursorSplitMode::Video ? 4100
																											  : 8800;
		auto second = original[2];
		second.id = after[3].id;
		second.text = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE4\xB8\x96\xE7\x95\x8C";
		second.start = mode == SubtitleCursorSplitMode::Estimate ? 5000 : mode == SubtitleCursorSplitMode::Video ? 4100
																												 : 2000;
		auto expected = original;
		expected[2] = first;
		expected.insert(expected.begin() + 3, second);
		Require(after == expected && std::ranges::none_of(original, [&](auto const& line) { return line.id == second.id; }), "Cursor split changed raw multilingual bytes, fields, original identities, neighbor rows or strategy timing");
		for (int& row : selected)
			if (row > 2)
				++row;
		Bookmark(model, 2, selected, {.insertion_point = 10, .selection_start = 10, .selection_end = 10});
		auto const groups = model.FoldGroups();
		Require(groups.size() == 1 && groups[0].start == 0 && groups[0].end == 2 && groups[0].collapsed, "Cursor clone copied a fold boundary or changed its original group");
		auto clone = std::next(model.ReadOnlyFile()->Events.begin(), 3);
		auto const extras = model.ReadOnlyFile()->GetExtradata(clone->ExtradataIds);
		Require(extras.size() == 1 && extras.front().key == "cursor-payload" && extras.front().value == "keep payload" && model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained" && model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"}, "Cursor split discarded unrelated extradata, styles or script metadata");
		auto const saved = mode == SubtitleCursorSplitMode::Estimate ? "cursor-estimate.ass" : mode == SubtitleCursorSplitMode::Preserve ? "cursor-preserve.ass"
																																		 : "cursor-video.ass";
		model.SaveAs(saved);
		Require(!model.IsModified(), "Cursor split SaveAs did not establish a history checkpoint");
		SubtitleDocument disk;
		disk.Load(saved);
		auto persisted = Lines(disk);
		Require(persisted.size() == after.size(), "Cursor split fresh load changed the saved event count");
		for (std::size_t row = 0; row < persisted.size(); ++row)
			persisted[row].id = after[row].id;
		Require(persisted == after && disk.FoldGroups().size() == 1 && disk.FoldGroups()[0].end == 2 && disk.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained", "Saved cursor split lost text, timing, fields, folding or script metadata on fresh load");
		auto const saved_extras = disk.ReadOnlyFile()->GetExtradata(std::next(disk.ReadOnlyFile()->Events.begin(), 3)->ExtradataIds);
		Require(saved_extras.size() == 1 && saved_extras.front().key == "cursor-payload" && saved_extras.front().value == "keep payload" && disk.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"}, "Cursor split fresh load lost unrelated extradata or styles");
		Require(model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "Cursor split Undo did not restore the original snapshot in one transaction");
		for (int& row : selected)
			if (row > 2)
				--row;
		Bookmark(model, 2, selected, caret);
		Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Cursor split Redo lost clone identity or the saved history checkpoint");
		for (int& row : selected)
			if (row > 2)
				++row;
		Bookmark(model, 2, selected, {.insertion_point = 10, .selection_start = 10, .selection_end = 10});
	}
	Pass("DocumentCursorSplitStrategiesPreserveUnicodeSourceIdentitySelectionFoldsAndSaveCheckpoint");

	for (auto mode : modes) {
		SubtitleDocument model;
		Require(!model.SplitLineAtCursor(mode, 0) && model.Revision() == 0 && !model.HasDocument(), "Absent-document cursor split created content or history");
		model.Load("empty-document.ass");
		auto revision = model.Revision();
		Require(!model.SplitLineAtCursor(mode, 0) && model.Revision() == revision && !model.CanUndo(), "Empty-document cursor split created history");
		model.Load("row-order.ass");
		auto const original = Lines(model);
		model.ApplyVisualSelection({}, 0);
		revision = model.Revision();
		Require(!model.SplitLineAtCursor(mode, 0) && Lines(model) == original && model.Revision() == revision && !model.CanUndo(), "Cursor split without a selected source set mutated its document");
		model.ApplyVisualSelection({}, -1);
		revision = model.Revision();
		Require(!model.SplitLineAtCursor(mode, 0) && Lines(model) == original && model.Revision() == revision && !model.CanUndo(), "No-active cursor split mutated its selection or document");
	}
	SubtitleDocument unavailable;
	unavailable.Load("row-order.ass");
	auto const unchanged = Lines(unavailable);
	auto revision = unavailable.Revision();
	Require(!unavailable.SplitLineAtCursor(SubtitleCursorSplitMode::Video) && Lines(unavailable) == unchanged && unavailable.Revision() == revision && !unavailable.CanUndo(), "Video cursor split without a frame-owned time mutated content/history");
	for (auto mode : modes)
		for (std::string const text : {" ", "ab"})
			for (int offset : {0, 2, 99}) {
				SubtitleDocument model;
				model.New();
				model.ApplyText(text);
				model.SaveAs("cursor-empty-baseline.ass");
				model.SetTextSelection({.insertion_point = offset, .selection_start = offset, .selection_end = offset});
				auto const old_id = model.ActiveLine()->Id;
				Require(model.SplitLineAtCursor(mode, 2300) && model.RowCount() == 2 && model.ActiveLine()->Id == old_id && model.SelectedRows() == std::vector<int>{0}, "Endpoint cursor split changed active identity or selected its clone");
				auto const lines = Lines(model);
				bool const at_start = offset == 0;
				bool const blank = text == " ";
				int const estimate = at_start ? 0 : 5000;
				int const expected_end = mode == SubtitleCursorSplitMode::Video ? 2300 : mode == SubtitleCursorSplitMode::Estimate && !blank ? estimate
																																			 : 5000;
				int const expected_start = mode == SubtitleCursorSplitMode::Video ? 2300 : mode == SubtitleCursorSplitMode::Estimate && !blank ? estimate
																																			   : 0;
				Require(lines[0].text == (blank || at_start ? "" : "ab") && lines[1].text == (blank || !at_start ? "" : "ab") && lines[0].start == 0 && lines[1].end == 5000 && lines[0].end == expected_end && lines[1].start == expected_start, "Empty or endpoint cursor split changed trimmed text or strategy timing");
				int const clamped = blank || at_start ? 0 : 2;
				Bookmark(model, 0, {0}, {.insertion_point = clamped, .selection_start = clamped, .selection_end = clamped});
			}
	Pass("DocumentCursorSplitRejectsMissingSourcesAndVideoTimeAndHandlesEmptyTextEndpoints");

	SubtitleDocument anchored;
	anchored.Load("row-order.ass");
	anchored.SelectMouse(1);
	anchored.SelectMouse(3, {.shift = true});
	anchored.SetTextSelection({.insertion_point = 3, .selection_start = 3, .selection_end = 3});
	auto const anchor_id = Lines(anchored)[1].id;
	auto const active_id = anchored.ActiveLine()->Id;
	Require(anchored.SplitLineAtCursor(SubtitleCursorSplitMode::Preserve) && anchored.AnchorRow() == 1 && Lines(anchored)[1].id == anchor_id && anchored.ActiveLine()->Id == active_id && anchored.ActiveRow() == 3 && anchored.SelectedRows() == std::vector<int>{1, 2, 3}, "Cursor split replaced the live Shift anchor or selected its fresh clone");
	anchored.SelectMouse(5, {.shift = true});
	Require(anchored.AnchorRow() == 1 && anchored.ActiveRow() == 5 && anchored.SelectedRows() == std::vector<int>{1, 2, 3, 4, 5}, "Shift selection after cursor split followed the clone rather than its retained anchor");
	Pass("DocumentCursorSplitPreservesLiveShiftAnchor");
}

void DocumentOpsSmoke::ModelFrameSplit() {
	using Mode = aegisub::subtitle_timing_ops::FrameSplitMode;
	agi::vfr::Framerate const fps(25.0);
	for (auto mode : {Mode::Before, Mode::After})
		for (bool complete_fold : {true, false}) {
			SubtitleDocument model;
			model.Load("row-frame-split-fold.ass");
			auto const original = Lines(model);
			auto const selected = complete_fold ? std::vector<int>{0, 1, 4} : std::vector<int>{1, 4};
			Require(model.ApplyVisualSelection(selected, 5) && model.SourceToDisplayRow(1) == -1, "Frame split fixture did not retain a hidden selected source and active nonmember");
			SubtitleTextSelection caret{.insertion_point = 5, .selection_start = 1, .selection_end = 5};
			model.SetTextSelection(caret);
			auto const revision = model.Revision();
			int commits = 0, commit_type = 0;
			agi::signal::Connection connection = model.AddCommitDetailsListener([&](AssFileCommitDetails details) { ++commits; commit_type = details.type; });
			Require(model.SplitSelectedLinesAtFrame(100, fps, mode) && model.Revision() == revision + 1 && commits == 1 && commit_type == AssFile::COMMIT_DIAG_ADDREM, "Frame split did not publish exactly one ADDREM transaction");
			auto const after = Lines(model);
			auto const original_rows = complete_fold ? std::vector<int>{0, 1, 4, 5, 6, 8} : std::vector<int>{0, 1, 3, 4, 5, 7};
			auto const copy_rows = complete_fold ? std::vector<int>{2, 3, 7} : std::vector<int>{2, 6};
			int const boundary = mode == Mode::Before ? 3980 : 4020;
			Require(after.size() == original.size() + selected.size(), "Frame split omitted a source copy or copied an active nonmember");
			for (std::size_t source = 0; source < original.size(); ++source) {
				auto expected = original[source];
				if (std::ranges::find(selected, static_cast<int>(source)) != selected.end())
					expected.end = boundary;
				Require(after[original_rows[source]] == expected, "Frame split changed an original ID, start, text, metadata, unselected timing or run position");
			}
			for (std::size_t copy = 0; copy < copy_rows.size(); ++copy) {
				auto expected = original[selected[copy]];
				expected.id = after[copy_rows[copy]].id;
				expected.start = boundary;
				Require(after[copy_rows[copy]] == expected && std::ranges::none_of(original, [&](auto const& line) { return line.id == expected.id; }), "Frame split copy changed Unicode/ASS bytes, end or metadata, or reused an original ID");
				for (std::size_t previous = 0; previous < copy; ++previous)
					Require(after[copy_rows[previous]].id != expected.id, "Frame split copies share an identity");
				auto const extras = model.ReadOnlyFile()->GetExtradata(std::next(model.ReadOnlyFile()->Events.begin(), copy_rows[copy])->ExtradataIds);
				Require(std::ranges::any_of(extras, [](auto const& item) { return item.key == "frame-extra" && item.value == "retained frame payload"; }), "Frame split removed unrelated copied extradata");
				if (!complete_fold)
					Require(extras.size() == 1, "Partial frame-split copy retained a stale fold marker");
			}
			Bookmark(model, 2, copy_rows);
			auto const groups = model.FoldGroups();
			Require(groups.size() == (complete_fold ? 2 : 1) && groups[0].start == 0 && groups[0].end == 1 && groups[0].collapsed, "Frame split changed the source fold or copied a partial fold");
			if (complete_fold)
				Require(groups[1].start == 2 && groups[1].end == 3 && groups[1].collapsed && groups[0].id != groups[1].id, "Frame split failed to create a fresh complete copied fold");
			Require(model.ReadOnlyFile()->GetStyles() == std::vector<std::string>{"Default", "StyleA", "StyleB"} && model.ReadOnlyFile()->GetScriptInfo("UnknownField") == "retained", "Frame split discarded script metadata or styles");
			auto const saved = mode == Mode::Before ? complete_fold ? "frame-before-complete.ass" : "frame-before-partial.ass" : complete_fold ? "frame-after-complete.ass"
																																			   : "frame-after-partial.ass";
			model.SaveAs(saved);
			SubtitleDocument disk;
			disk.Load(saved);
			auto persisted = Lines(disk);
			Require(persisted.size() == after.size(), "Saved frame split changed its event count after fresh load");
			for (std::size_t row = 0; row < persisted.size(); ++row)
				persisted[row].id = after[row].id;
			Require(persisted == after && disk.FoldGroups().size() == groups.size() && !model.IsModified(), "Saved frame split lost exact fields, fold count or the history checkpoint");
			Require(model.Undo() && Lines(model) == original && model.IsModified() && !model.CanUndo(), "Frame split Undo did not restore original rows and identities in one step");
			Bookmark(model, 5, selected, caret);
			Require(model.Redo() && Lines(model) == after && !model.IsModified(), "Frame split Redo lost copied IDs or the saved checkpoint");
			Bookmark(model, 2, copy_rows);
		}
	Pass("DocumentFrameSplitUsesSharedRunCopiesAndPreservesMetadataFoldsAndHistory");

	struct EdgeCase {
		int start, end, frame;
		bool finite_timecodes;
		std::array<int, 3> before, after;
	};
	constexpr std::array edges{
		EdgeCase{.start = 0, .end = 5000, .frame = 0, .finite_timecodes = false, .before = {0, 0, 5000}, .after = {20, 20, 5000}},
		EdgeCase{.start = 3980, .end = 4020, .frame = 100, .finite_timecodes = false, .before = {3980, 3980, 4020}, .after = {4020, 4020, 4020}},
		EdgeCase{.start = 1000, .end = 2000, .frame = 0, .finite_timecodes = false, .before = {2000, 0, 20}, .after = {2000, 0, 20}},
		EdgeCase{.start = 1000, .end = 2000, .frame = 100, .finite_timecodes = false, .before = {2000, 3980, 4020}, .after = {2000, 3980, 4020}},
		EdgeCase{.start = 0, .end = 140, .frame = 3, .finite_timecodes = true, .before = {100, 100, 140}, .after = {140, 140, 140}},
		EdgeCase{.start = 0, .end = 140, .frame = 4, .finite_timecodes = true, .before = {140, 140, 180}, .after = {140, 140, 180}}};
	for (auto const& edge : edges) {
		SubtitleDocument baseline;
		baseline.New();
		baseline.ApplyTiming(edge.start, edge.end);
		baseline.ApplyText("edge");
		baseline.SaveAs("frame-edge-baseline.ass");
		for (auto mode : {Mode::Before, Mode::After}) {
			SubtitleDocument model;
			model.Load("frame-edge-baseline.ass");
			auto const original = Lines(model);
			model.SetTextSelection({.insertion_point = 3, .selection_start = 1, .selection_end = 3});
			agi::vfr::Framerate const table({0, 40, 80, 120});
			Require(model.SplitSelectedLinesAtFrame(edge.frame, edge.finite_timecodes ? table : fps, mode), "Frame boundary/fallback split refused a selected singleton");
			auto const after = Lines(model);
			auto const& expected = mode == Mode::Before ? edge.before : edge.after;
			Require(after.size() == 2 && after[0].id == original[0].id && after[1].id != original[0].id && after[0].start == edge.start && after[0].end == expected[0] && after[1].start == expected[1] && after[1].end == expected[2] && after[0].text == "edge" && after[1].text == "edge", "Frame edge split normalized a legacy zero range, modified an outside source, or clamped extrapolated frame time");
			Bookmark(model, 1, {1});
			Require(model.Undo() && Lines(model) == original && !model.IsModified() && !model.CanUndo() && model.Redo() && Lines(model) == after, "Frame edge split did not preserve exact endpoint/ID history");
		}
	}
	Pass("DocumentFrameSplitKeepsLegacySingletonFirstLastAndOutsideFrameEndpoints");

	for (auto mode : {Mode::Before, Mode::After}) {
		SubtitleDocument model;
		Require(!model.SplitSelectedLinesAtFrame(100, fps, mode) && !model.HasDocument() && model.Revision() == 0, "No-document frame split created content/history");
		model.Load("row-order.ass");
		model.ApplyVisualSelection({}, 2);
		auto original = Lines(model);
		auto revision = model.Revision();
		Require(!model.SplitSelectedLinesAtFrame(100, fps, mode) && Lines(model) == original && model.Revision() == revision && !model.CanUndo(), "Empty-selection frame split copied its active row");
		model.SelectMouse(2);
		revision = model.Revision();
		for (int frame : {-1, std::numeric_limits<int>::max()}) {
			bool rejected = false;
			try {
				model.SplitSelectedLinesAtFrame(frame, fps, mode);
			}
			catch (agi::InvalidInputException const&) {
				rejected = true;
			}
			Require(rejected && Lines(model) == original && model.Revision() == revision && !model.CanUndo() && !model.IsModified(), "Invalid frame split mutated rows before rejecting its frame");
		}
		bool rejected = false;
		try {
			model.SplitSelectedLinesAtFrame(100, agi::vfr::Framerate(), mode);
		}
		catch (agi::InvalidInputException const&) {
			rejected = true;
		}
		Require(rejected && Lines(model) == original && model.Revision() == revision && !model.CanUndo() && !model.IsModified(), "Unloaded-timecode frame split mutated its document");
	}
	Pass("DocumentFrameSplitRejectsMissingSelectionAndInvalidVideoInputsBeforeMutation");
}

void DocumentOpsSmoke::RowMenuAndGuards() {
	for (auto key : SortKeys)
		for (bool selected_only : {false, true})
			Require(!workspace->Editor().GetSortButton(key, selected_only)->GetEnabled(), "Single-row document enabled a sort submenu item");
	for (std::size_t key = 0; key < SortKeys.size(); ++key)
		for (bool selected_only : {false, true}) {
			OpenDocument(SortFixture(SortKeys[key]), 75);
			auto original = Lines(document);
			Select(0);
			for (int row : {1, 3, 4, 5})
				Select(row, true);
			Select(2, false, false, true);
			workspace->Editor().GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 4));
			SortMenu(SortKeys[key], selected_only);
			auto const& order = selected_only ? SortedRuns[key] : SortedAll[key];
			auto expected = Reordered(original, order);
			Require(Lines(document) == expected, "Actual submenu routed the wrong sort key or selected/all scope");
			std::vector<int> selected;
			int active = -1;
			for (std::size_t row = 0; row < order.size(); ++row) {
				if (order[row] == 2)
					active = static_cast<int>(row);
				else
					selected.push_back(static_cast<int>(row));
			}
			Grid(6, active, selected);
			Require(workspace->Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 1) && workspace->Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 4), "Actual sort lost active text caret");
			Click(EditorAction::Undo);
			Grid(6, 2, {0, 1, 3, 4, 5});
			Require(Lines(document) == original, "Native sort Undo did not restore original cells");
			Click(EditorAction::Redo);
			Grid(6, active, selected);
			Require(Lines(document) == expected, "Native sort Redo did not restore sorted cells");
		}
	for (std::size_t key = 6; key < SortKeys.size(); ++key)
		for (bool selected_only : {false, true}) {
			OpenDocument("row-text-sort.ass", 75);
			Select(0);
			Select(1, true);
			Select(3, true);
			Select(4, true);
			Select(5, true);
			Select(2, false, false, true);
			auto& editor = workspace->Editor();
			editor.GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 4));
			editor.GetStartEditor()->SetText(L"0:00:01.20");
			auto const original = Lines(document);
			auto const revision = document.Revision();
			Require(editor.HasDraft() && !document.CanUndo(), "Valid timing-draft sort fixture unexpectedly committed input");
			bool const enabled = editor.GetSortButton(SortKeys[key], selected_only)->GetEnabled();
			bool const sorted = editor.SortLines(SortKeys[key], selected_only);
			Require(!enabled && !sorted, "Text sort implicitly discarded or applied a valid pending timing draft");
			Require(Lines(document) == original && document.Revision() == revision && !document.IsModified() && !document.CanUndo() && editor.HasDraft() && editor.GetStartEditor()->GetText() == L"0:00:01.20" && editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 1) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 4), "Refused text sort changed valid timing draft, caret, content or history");
			Grid(6, 2, {0, 1, 3, 4, 5});
			Click(EditorAction::Discard);
		}
	Pass("DocumentTextSortRefusesValidTimingDraftWithoutImplicitApplyOrDiscard");
	OpenDocument("many-lines.ass");
	Select(119);
	workspace->Editor().GetGrid()->EnsureItemVisible(119);
	Require(!workspace->Editor().GetButton(EditorAction::MoveDown)->GetEnabled(), "EOF selection can move past the bottom");
	RowMenu(EditorAction::MoveUp);
	Grid(120, 118, {118}, true);
	Require(document.ActiveText() == "row-119", "Move-up menu lost the active row identity");
	RowMenu(EditorAction::MoveDown);
	Grid(120, 119, {119}, true);
	Require(document.ActiveText() == "row-119", "Move-down menu moved the wrong native row");
	RowMenu(EditorAction::Duplicate);
	Grid(121, 120, {120}, true);
	auto duplicate = document.ActiveLine()->Id;
	Require(document.ActiveText() == "row-119", "Duplicate menu did not retain source text");
	Click(EditorAction::Undo);
	Grid(120, 119, {119}, true);
	Click(EditorAction::Redo);
	Grid(121, 120, {120}, true);
	Require(document.ActiveLine()->Id == duplicate, "Menu duplicate Redo created a different copy ID");
	OpenDocument("document.ass");
	auto& editor = workspace->Editor();
	Require(!editor.GetButton(EditorAction::MoveUp)->GetEnabled() && editor.GetButton(EditorAction::MoveDown)->GetEnabled(), "Leading singleton move-menu boundary is wrong");
	OpenRowsMenu();
	SetBody("Row menu must retain live text during invalid timing");
	Require(editor.GetButton(EditorAction::Duplicate)->GetEnabled() && editor.GetButton(EditorAction::MoveDown)->GetEnabled(), "Live body editing still disables row commands");
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	auto timing_text = editor.GetStartEditor()->GetText();
	auto revision = document.Revision();
	auto original = Lines(document);
	auto pixels = Capture();
	auto accepted = workspace->Video().DebugAcceptedFrameCount();
	auto guarded = [&] {
		DrainPopupCloses(TopMenu("Subtitle"));
		for (auto action : {EditorAction::Duplicate, EditorAction::MoveUp, EditorAction::MoveDown})
			Require(!editor.GetButton(action)->GetEnabled(), "Draft/loading left a row-order menu action enabled");
		Require(!editor.DuplicateSelectedLines() && !editor.MoveSelectedLines(true) && !editor.MoveSelectedLines(false), "Draft/loading did not refuse row commands");
		for (auto key : SortKeys)
			for (bool selected_only : {false, true}) {
				Require(!editor.GetSortButton(key, selected_only)->GetEnabled() && !editor.SortLines(key, selected_only), "Draft/loading left a sort menu or direct method available");
			}
		Require(Lines(document) == original && document.Revision() == revision && editor.HasDraft() && editor.GetTextEditor()->GetText() == L"Row menu must retain live text during invalid timing" && editor.GetTextEditor()->GetCaretBegin() == TextPos(0, 2) && editor.GetTextEditor()->GetCaretEnd() == TextPos(0, 7) && editor.GetStartEditor()->GetText() == timing_text, "Blocked Rows operation changed draft/caret or shared history");
		Require(workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels, "Blocked Rows operation changed committed media pixels");
	};
	guarded();
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	timing_text = editor.GetStartEditor()->GetText();
	guarded();
	dialogs->open_path = "replacement.ass";
	dialogs->decisions.push_back(agi::InteractionResult::No);
	Click(EditorAction::Open);
	Require(loader.IsLoading(), "Rows loading guard has no pending completion");
	guarded();
	Click(EditorAction::CancelLoad);
	loader.CancelAndWait();
	queue.Until([&] { return !loader.IsLoading(); });
	guarded();
	Click(EditorAction::Discard);
	Pass("DocumentRowsMenuRoutesCommandsAndPreservesDraftGuards");
}
void DocumentOpsSmoke::ReorderMedia() {
	OpenDocument("row-order-overlay.ass");
	auto generation = workspace->Video().Snapshot().source_generation;
	auto audio_generation = workspace->Audio().Snapshot().source_generation;
	auto original = Lines(document);
	auto blue = Capture();
	auto colors = [](std::vector<unsigned char> const& pixels) {
		std::array<int, 2> count{};
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
			if (pixels[i] > 200 && pixels[i + 1] < 10 && pixels[i + 2] < 10)
				++count[0];
			if (pixels[i + 2] > 200 && pixels[i + 1] < 10 && pixels[i] < 10)
				++count[1];
		}
		return count;
	};
	Require(colors(blue)[1] > 1000 && colors(blue)[0] == 0, "Same-layer vector fixture does not initially show the last blue drawing");
	auto before = workspace->Video().DebugAcceptedFrameCount();
	Select(1);
	WaitFrame(before, 25);
	before = workspace->Video().DebugAcceptedFrameCount();
	RowMenu(EditorAction::MoveUp);
	WaitFrame(before, 25);
	Grid(2, 0, {0});
	auto red = Capture();
	Require(colors(red)[0] > 1000 && colors(red)[1] == 0 && red != blue, "Moving same-layer rows failed to change actual subtitle compositing order");
	Require(Lines(document) == std::vector<LineState>{original[1], original[0]}, "Media reorder replaced identities instead of moving rows");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	Grid(2, 1, {1});
	Require(Capture() == blue, "Reorder Undo did not restore exact original overlay pixels");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Redo);
	WaitFrame(before, 25);
	Grid(2, 0, {0});
	Require(Capture() == red, "Reorder Redo did not restore exact reordered overlay pixels");
	before = workspace->Video().DebugAcceptedFrameCount();
	Click(EditorAction::Undo);
	WaitFrame(before, 25);
	before = workspace->Video().DebugAcceptedFrameCount();
	SortMenu(SubtitleSortKey::Actor, false);
	WaitFrame(before, 25);
	Grid(2, 0, {0});
	Require(Capture() == red && document.ActiveLine()->Id == original[1].id && workspace->Video().Snapshot().source_generation == generation && workspace->Audio().Snapshot().source_generation == audio_generation, "Actor sort did not update live draw order while preserving active/media identities");
	Pass("DocumentReorderRefreshesNativeCellsAndLiveOverlay");
}

void DocumentOpsSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create document-operations report");
	Fixtures();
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
	Require(runtime.Initialize(std::move(options), error), "Document runtime initialization failed: " + error);
	OPT_SET("Timing/Default Duration")->SetInt(1000);
	OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
	OPT_SET("App/Auto/Load Linked Files")->SetInt(0);
	RowOrderFixtures();
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			ModelNew();
			ModelInsert();
			ModelVideoInsert();
			ModelDelete();
			LiveStructural();
			VirtualRows();
			DraftAndLoadingGuards();
			NewGuards();
			NewSaveFailure();
			NewSaveAndDiscard();
			ModelFoldedProjection();
			ModelDuplicate();
			ModelMove();
			ModelSort();
			ModelJoin();
			RunRecombineModelChecks([this](char const *name) { Pass(name); });
			RunDirectTimingModelChecks([this](char const *name) { Pass(name); });
			RunSelectionNavigationModelChecks([this](char const *name) { Pass(name); });
			ModelSwap();
			ModelSelectAll();
			ModelWhitespaceSplit();
			ModelKaraokeSplit();
			ModelCursorSplit();
			ModelFrameSplit();
			RowMenuAndGuards();
			ReorderMedia();
			Require(errors.size() == 2 && dialogs->decisions.empty(), "Document smoke emitted an unexpected error or skipped a scripted dirty-document prompt");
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
	Require(completed, "Document smoke stopped before all checks finished");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process clipboard substitution was not installed");
		DocumentOpsSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("document-ops-result.txt", std::ios::app) << "STATUS failed\n"
																<< Describe(std::current_exception()) << '\n';
	}
}
