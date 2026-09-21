#include "gacui_owned_io.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>

#include <GacUI.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::EditorAction;
using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleTextSelection;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
}

template <class Action>
void RequireFailure(Action&& action, std::string_view message) {
	bool failed = false;
	try {
		action();
	}
	catch (agi::Exception const&) {
		failed = true;
	}
	catch (std::exception const&) {
		failed = true;
	}
	Require(failed, message);
}

std::string ReadBytes(agi::fs::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	Require(static_cast<bool>(stream), "Could not read a required editor artifact");
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string LongText(std::string_view prefix) {
	return std::string(prefix) + R"( {\u1})" + std::string(5000, 'x') + " 你好 🌏\\N日本語, café";
}

vl::WString ToGac(std::string const& value) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(value.data()), static_cast<vl::vint>(value.size())));
}

std::string FromGac(vl::WString const& value) {
	auto utf8 = vl::wtou8(value);
	return {reinterpret_cast<char const *>(utf8.Buffer()), static_cast<std::size_t>(utf8.Length())};
}

void WriteFixture(agi::fs::path const& path) {
	std::ofstream out(path, std::ios::binary);
	out << R"([Script Info]
Title: Editable 字幕 fixture
ScriptType: v4.00+
PlayResX: 1280
PlayResY: 720
WrapStyle: 2
UnknownField: retained value

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1

[Aegisub Project Garbage]
Audio File: audio.wav
Video File: video.mkv
Scroll Position: 7
Active Line: 1

[Aegisub Extradata]
Data: 0,editor.key,epayload

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 3,0:00:01.23,0:00:04.56,Default,語り手,0011,0022,0033,review,{=0})"
		<< LongText("Original") << "\nComment: 5,0:00:05.00,0:00:06.50,Default,Reviewer,0000,0000,0000,,Unchanged comment\n";
	Require(static_cast<bool>(out), "Could not create the metadata-rich ASS artifact");
}

void WriteViewportFixture() {
	std::ofstream out("viewport.ass", std::ios::binary);
	out << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	for (int row = 0; row < 200; ++row) {
		out << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0000,0000,0000,,row-" << row << '\n';
	}
	Require(static_cast<bool>(out), "Could not create the editor viewport fixture");
}

void RequireBookmark(SubtitleDocument const& document, SubtitleTextSelection expected) {
	auto actual = document.TextSelection();
	Require(actual.insertion_point == expected.insertion_point && actual.selection_start == expected.selection_start && actual.selection_end == expected.selection_end,
			"The shared history restored the wrong text bookmark");
}

class ScriptedDialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	agi::fs::path save_path;
	std::deque<agi::InteractionResult> decisions;
	std::vector<agi::InteractionRequest> interactions;
	int open_requests = 0;
	int save_requests = 0;

	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.must_exist, "The editor allowed selection of a nonexistent input file");
		++open_requests;
		return open_path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
		throw std::runtime_error("The single-document editor requested a multi-open dialog");
	}
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(request.prompt_overwrite, "SaveAs disabled overwrite confirmation");
		++save_requests;
		return save_path;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
		throw std::runtime_error("The subtitle editor requested a directory dialog");
	}
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel, "The dirty-document guard did not offer Save, Discard and Cancel");
		Require(!decisions.empty(), "The editor displayed an unexpected dirty-document prompt");
		interactions.push_back(request);
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};

class EditorSmoke {
	std::ofstream report{"editor-result.txt"};
	SubtitleDocument ui_document;
	aegisub::gacui::SubtitleLoader loader;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<aegisub::gacui::EditorWindow> editor;
	std::shared_ptr<ScriptedDialogs> dialogs = std::make_shared<ScriptedDialogs>();
	std::mutex pending_mutex;
	std::condition_variable pending_cv;
	std::deque<agi::dispatch::Thunk> pending;
	std::vector<std::string> errors;
	std::thread::id gui_thread = std::this_thread::get_id();
	bool dispatch_initialized = false;
	bool completed = false;
	std::string ui_failure;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void ModelEditsAndBookmarks() {
		WriteFixture("model.ass");
		auto original_bytes = ReadBytes("model.ass");
		SubtitleDocument document;
		document.Load("model.ass");
		Require(document.ActiveText() == LongText("Original") && document.ActiveText().size() > 4096,
				"ActiveText truncated the editable document to the visible-grid field limit");
		Require(document.QueryRows(0, 1).rows[0].text.size() <= 4096, "Editing removed the visible-grid bound");
		Require(!document.IsModified() && document.CanSave() && !document.CanUndo() && !document.CanRedo(),
				"A newly loaded editable document did not begin clean");
		auto revision = document.Revision();
		Require(!document.ApplyText(document.ActiveText()) && document.Revision() == revision && !document.CanUndo(),
				"Applying unchanged text created history");
		RequireFailure([&] { document.ApplyText(std::string("bad\0text", 8)); }, "A NUL-containing edit was accepted");
		RequireFailure([&] { document.ApplyText(std::string("\xF0\x28\x8C\x28", 4)); }, "An invalid UTF-8 edit was accepted");
		Require(document.ActiveText() == LongText("Original") && !document.IsModified() && document.Revision() == revision,
				"A rejected edit changed content or history");

		document.SelectMouse(1);
		document.SelectMouse(0, {.ctrl = true});
		SubtitleTextSelection before{.insertion_point = 3, .selection_start = 1, .selection_end = 3};
		SubtitleTextSelection after{.insertion_point = 8, .selection_start = 4, .selection_end = 8};
		Require(document.ApplyText(LongText("Edited"), before, after), "A real Unicode text edit was not committed");
		Require(document.ActiveText() == LongText("Edited") && document.IsModified() && document.CanUndo(),
				"Applying the long edit lost text or dirty state");
		RequireBookmark(document, after);
		Require(ReadBytes("model.ass") == original_bytes, "Apply wrote the source file before Save");
		Require(document.Undo(), "The shared history could not undo the applied edit");
		Require(document.ActiveText() == LongText("Original") && !document.IsModified() && document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({0, 1}),
				"Undo lost original text, clean checkpoint, or selection");
		RequireBookmark(document, before);
		Require(document.Redo(), "The shared history could not redo the applied edit");
		Require(document.ActiveText() == LongText("Edited") && document.IsModified(), "Redo did not restore the complete edited text");
		RequireBookmark(document, after);

		document.SelectMouse(1);
		document.SetTextSelection({.insertion_point = 6, .selection_start = 2, .selection_end = 6});
		Require(document.Undo(), "Undo after moving selection failed");
		Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>({0, 1}),
				"Undo did not restore the pre-edit selected rows");
		RequireBookmark(document, before);
		Require(document.Redo(), "Redo after moving selection failed");
		Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1},
				"Redo did not restore the latest post-edit selected rows");
		RequireBookmark(document, {.insertion_point = 6, .selection_start = 2, .selection_end = 6});
		Require(ReadBytes("model.ass") == original_bytes, "Undo or Redo wrote the source file before Save");
		document.SelectMouse(0);
		document.SaveAs("model-saved.ass");
		Require(document.Path() == agi::fs::path("model-saved.ass") && !document.IsModified(),
				"SaveAs did not publish its path and clean checkpoint");
		SubtitleDocument reopened;
		reopened.Load("model-saved.ass");
		Require(reopened.ActiveText() == LongText("Edited") && !reopened.IsModified(), "Save/reload truncated or changed Unicode text");
		Require(ReadBytes("model.ass") == original_bytes, "SaveAs modified the original source file");
		Pass("ModelFullTextApplyUndoRedoRestoresBookmarksWithoutImplicitSave");
	}

	void SavedMetadataAndFailureInvariants() {
		auto saved = ReadAssFileForCore("model-saved.ass", "UTF-8");
		Require(saved.GetScriptInfo("Title") == "Editable 字幕 fixture" && saved.GetScriptInfo("UnknownField") == "retained value" && saved.GetScriptInfo("WrapStyle") == "2",
				"Saving the edit lost known or unknown script metadata");
		Require(saved.Properties.audio_file == "audio.wav" && saved.Properties.video_file == "video.mkv" && saved.Properties.scroll_position == 7 && saved.Properties.active_row == 1,
				"Saving the edit lost project metadata or UI state");
		Require(saved.Extradata.size() == 1 && saved.Extradata[0].id == 0 && saved.Extradata[0].key == "editor.key" && saved.Extradata[0].value == "payload",
				"Saving the edit lost extradata values");
		auto const& first = saved.Events.front();
		Require(first.ExtradataIds.get() == std::vector<std::uint32_t>{0} && first.Text.get() == LongText("Edited") && first.Layer == 3 && first.Start == 1230 && first.End == 4560 && first.Actor == "語り手",
				"Saving text changed event metadata or extradata references");
		Require(saved.Events.back().Comment && saved.Events.back().Text.get() == "Unchanged comment",
				"Saving the active line changed an unrelated comment");
		Require(saved.Styles.front().font == "Arial" && saved.Styles.front().fontsize == 27 && saved.Styles.front().Margin == std::array<int, 3>{11, 22, 33},
				"Saving text changed style metadata");
		Pass("ModelSavePreservesMetadataExtradataAndUnrelatedRows");

		SubtitleDocument document;
		document.Load("model-saved.ass");
		document.ApplyText("Unsaved failure sentinel");
		auto revision = document.Revision();
		auto saved_bytes = ReadBytes("model-saved.ass");
		std::filesystem::create_directory("blocked.ass");
		for (auto const *target : {"blocked.ass", "unsupported.ssa"}) {
			RequireFailure([&] { document.SaveAs(target); }, "Invalid save target unexpectedly succeeded");
			Require(document.Path() == agi::fs::path("model-saved.ass") && document.IsModified() && document.CanUndo() && document.ActiveText() == "Unsaved failure sentinel" && document.Revision() == revision,
					"Failed SaveAs changed path, dirty state, history, or document");
			Require(ReadBytes("model-saved.ass") == saved_bytes, "Failed SaveAs changed the previously saved file");
		}
		Pass("ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes");
	}

	void BranchingAndExternalChanges() {
		SubtitleDocument document;
		document.Load("model-saved.ass");
		Require(document.ApplyText("Saved branch"), "The branch checkpoint edit was ignored");
		document.Save();
		auto revision = document.Revision();
		Require(!document.IsModified() && document.CanUndo(), "Save did not mark the history checkpoint clean");
		Require(document.Undo() && document.IsModified(), "Undo across the saved checkpoint did not become dirty");
		Require(document.ApplyText("Divergent branch") && document.IsModified() && !document.CanRedo() && document.Revision() > revision,
				"Save -> Undo -> Edit reused the saved revision or retained redo");
		Require(ReadAssFileForCore("model-saved.ass", "UTF-8").Events.front().Text.get() == "Saved branch",
				"Branching history wrote to disk without Save");
		Pass("ModelSaveUndoEditKeepsDistinctDirtyHistoryBranch");

		for (bool remove_source : {false, true}) {
			WriteFixture("external.ass");
			SubtitleDocument guarded;
			guarded.Load("external.ass");
			guarded.ApplyText("Keep this unsaved edit");
			if (remove_source) {
				Require(std::filesystem::remove("external.ass"), "Could not remove the test-owned external-change fixture");
			}
			else {
				std::ofstream("external.ass", std::ios::binary) << "Externally changed bytes\n";
			}
			auto guarded_revision = guarded.Revision();
			RequireFailure([&] { guarded.Save(); }, "Save silently overwrote an externally changed or deleted source");
			Require(guarded.Path() == agi::fs::path("external.ass") && guarded.IsModified() && guarded.ActiveText() == "Keep this unsaved edit" && guarded.Revision() == guarded_revision,
					"External-change rejection lost the unsaved editor state");
			if (remove_source) {
				Require(!std::filesystem::exists("external.ass"), "Rejected Save recreated a deleted source");
			}
			else {
				Require(ReadBytes("external.ass") == "Externally changed bytes\n", "Rejected Save overwrote external changes");
			}
		}
		Pass("ModelSaveRejectsExternalChangesWithoutLosingEdits");
	}

	void ModelLineBreaksAndEmptyDocument() {
		SubtitleDocument document;
		document.Load("unicode.ass");
		auto original = document.ActiveText();
		Require(document.ApplyText("first\r\nsecond\rthird\nfourth"), "A multiline edit was ignored");
		Require(document.ActiveText() == R"(first\Nsecond\Nthird\Nfourth)", "Mixed native line breaks were not normalized to ASS escapes");
		Require(document.Undo() && document.ActiveText() == original, "Undo did not restore text before line-break normalization");
		document.Load("empty.ass");
		Require(!document.ApplyText("Do not synthesize a line") && document.RowCount() == 0 && !document.IsModified() && !document.CanUndo(),
				"Applying text to an empty document synthesized an event or history");
		Pass("ModelNormalizesLineBreaksWithoutEditingEmptyDocuments");
	}

	void ModelSsaRequiresAssSaveAs() {
		{
			std::ofstream legacy("legacy.ssa", std::ios::binary);
			legacy << R"([Script Info]
ScriptType: v4.00
Title: Legacy SSA fixture
[V4 Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding
Style: Default,Arial,27,16777215,255,0,0,0,0,1,2,1,2,11,22,33,0,1
[Events]
Format: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: Marked=0,0:00:01.23,0:00:04.56,Default,,0011,0022,0033,,Legacy 字幕
)";
			Require(static_cast<bool>(legacy), "Could not create the legacy SSA artifact");
		}
		auto original = ReadBytes("legacy.ssa");
		SubtitleDocument document;
		document.Load("legacy.ssa");
		Require(!document.CanSave() && document.ActiveText() == "Legacy 字幕" && document.QueryRows(0, 1).rows.front().layer == 0,
				"Legacy SSA parsing failed or allowed in-place ASS output");
		document.ApplyText("Converted SSA text 🌏");
		auto revision = document.Revision();
		RequireFailure([&] { document.Save(); }, "Save overwrote an SSA input without SaveAs");
		Require(document.Path() == agi::fs::path("legacy.ssa") && document.IsModified() && document.Revision() == revision && ReadBytes("legacy.ssa") == original,
				"Rejected in-place SSA Save changed the source or editor state");
		document.SaveAs("legacy-converted.ass");
		Require(document.Path() == agi::fs::path("legacy-converted.ass") && document.CanSave() && !document.IsModified() && ReadAssFileForCore("legacy-converted.ass", "UTF-8").Events.front().Text.get() == "Converted SSA text 🌏" && ReadBytes("legacy.ssa") == original,
				"SSA SaveAs failed to preserve text or changed the original source");
		auto converted = ReadAssFileForCore("legacy-converted.ass", "UTF-8");
		Require(converted.GetScriptInfo("ScriptType") == "v4.00+" && converted.Styles.front().font == "Arial" && converted.Styles.front().fontsize == 27 && converted.Styles.front().Margin == std::array<int, 3>{11, 22, 33},
				"SSA SaveAs did not produce ASS while preserving legacy style fields");
		Pass("ModelSsaRequiresExplicitAssSaveAs");
	}

	void Click(EditorAction action) {
		auto *button = editor->GetButton(action);
		Require(button->GetEnabled(), "The requested editor button was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}

	void SetDraft(std::string const& text) {
		auto *text_box = editor->GetTextEditor();
		Require(text_box->GetEnabled(), "The text editor was disabled before a draft edit");
		text_box->SelectAll();
		text_box->SetSelectionText(ToGac(text));
		Require(editor->HasDraft() && FromGac(text_box->GetText()) == text, "The real text control lost its draft");
		Require(!text_box->CanUndo() && !text_box->CanRedo(), "The native text box retained a second undo authority");
	}

	void WaitForCompletionPost() {
		std::unique_lock lock(pending_mutex);
		Require(pending_cv.wait_for(lock, std::chrono::seconds(5), [&] { return !pending.empty(); }),
				"The real subtitle worker did not post completion before its deadline");
	}

	void PumpCompletion() {
		WaitForCompletionPost();
		agi::dispatch::Thunk task;
		{
			std::scoped_lock lock(pending_mutex);
			Require(pending.size() == 1, "The editor worker queued duplicate completion tasks");
			task = std::move(pending.front());
			pending.pop_front();
		}
		Require(std::this_thread::get_id() == gui_thread, "Editor completion was pumped off the GUI thread");
		task();
		Require(!loader.IsLoading(), "The completed editor load did not become idle");
	}

	void Open(agi::fs::path const& path) {
		dialogs->open_path = path;
		Click(EditorAction::Open);
	}

	bool ClosingEvent() {
		GuiRequestEventArgs args(window->GetBoundsComposition());
		window->WindowClosing.Execute(args);
		return !args.cancel;
	}

	void PreviewKey(VKEY key) {
		auto *source = window->GetBoundsComposition();
		int propagated = 0;
		auto handler = source->GetEventReceiver()->keyDown.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) {if(args.code==key) ++propagated; });
		Require(window->GetGraphicsHost()->SetFocus(editor->GetTextEditor()->GetFocusableComposition()), "Cannot set the editor's framework focus");
		auto command = key == VKEY::KEY_RETURN ? L"!KeyPress:Ctrl+Enter" : key == VKEY::KEY_Z ? L"!KeyPress:Ctrl+Z"
																							  : L"!KeyPress:Ctrl+Y";
		try {
			aegisub::gacui::smoke::OwnedKeyIo(*window).Run(command);
		}
		catch (...) {
			source->GetEventReceiver()->keyDown.Detach(handler);
			throw;
		}
		source->GetEventReceiver()->keyDown.Detach(handler);
		Require(propagated == 0, "The editor did not intercept its Ctrl command");
	}
	bool HasRenderedLabel(GuiGraphicsComposition *composition, std::string const& text) const {
		if (auto *label = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj())) {
			if (FromGac(label->GetText()) == text) {
				return true;
			}
		}
		for (auto *child : composition->Children()) {
			if (HasRenderedLabel(child, text)) {
				return true;
			}
		}
		return false;
	}

	void EditorRefreshesRealizedCells() {
		auto *grid = editor->GetGrid();
		grid->EnsureItemVisible(100);
		Require(grid->GetArranger()->GetVisibleStyle(100) != nullptr, "The middle document row was not actually realized");
		GuiItemMouseEventArgs click(grid->GetBoundsComposition());
		click.itemIndex = 100;
		click.left = true;
		grid->ItemLeftButtonDown.Execute(click);
		Require(ui_document.ActiveRow() == 100 && FromGac(editor->GetTextEditor()->GetText()) == "row-100",
				"Clicking the realized middle row did not update the current-text editor");
		auto viewport = grid->GetViewPosition();
		Require(viewport.y > 0, "The viewport preservation check did not start scrolled");
		SetDraft("Updated visible row 😀");
		Click(EditorAction::Apply);
		auto *row = grid->GetArranger()->GetVisibleStyle(100);
		Require(grid->GetViewPosition() == viewport && row != nullptr && HasRenderedLabel(row, "Updated visible row 😀") && ui_document.SelectedRows() == std::vector<int>{100},
				"Apply lost the scrolled viewport, selection, or actual native cell text");
		Click(EditorAction::Undo);
		row = grid->GetArranger()->GetVisibleStyle(100);
		Require(row != nullptr && HasRenderedLabel(row, "row-100"), "Undo did not refresh the realized native text cell");
		Click(EditorAction::Redo);
		row = grid->GetArranger()->GetVisibleStyle(100);
		Require(row != nullptr && HasRenderedLabel(row, "Updated visible row 😀"), "Redo did not refresh the realized native text cell");
		Click(EditorAction::Save);
		auto saved = ReadAssFileForCore("viewport.ass", "UTF-8");
		auto event = saved.Events.begin();
		std::advance(event, 100);
		Require(event->Text.get() == "Updated visible row 😀", "Saving the middle active line updated the wrong event");
		Open("ui.ass");
		PumpCompletion();
		Pass("EditorApplyRefreshesRealizedCellsWithoutJumpingViewport");
	}

	void EditorControlsRoundTrip() {
		auto *text_box = editor->GetTextEditor();
		auto original = LongText("Original");
		auto bytes = ReadBytes("ui.ass");
		Require(FromGac(text_box->GetText()) == original, "The editor loaded only the grid's truncated display text");
		auto wide_original = ToGac(original);
		auto globe = std::wstring(wide_original.Buffer(), static_cast<std::size_t>(wide_original.Length())).find(L"🌏");
		Require(globe != std::wstring::npos, "The non-BMP text fixture did not contain its sentinel");
		auto column = static_cast<int>(globe);
		text_box->SetCaret(TextPos(0, column), TextPos(0, column + 2));
		text_box->SetSelectionText(L"✨🌟");
		auto edited = original;
		edited.replace(edited.find("🌏"), std::string("🌏").size(), "✨🌟");
		Require(editor->HasDraft() && FromGac(text_box->GetText()) == edited && ui_document.ActiveText() == original && !ui_document.CanUndo() && !ui_document.IsModified(),
				"Typing changed the document before Apply or corrupted a non-BMP draft edit");
		Require(!text_box->CanUndo() && !text_box->CanRedo() && !text_box->Undo(),
				"Native undo remained independently available for an unapplied draft");
		Require(!editor->GetGrid()->GetEnabled() && !editor->GetButton(EditorAction::Undo)->GetEnabled() && editor->GetButton(EditorAction::Apply)->GetEnabled(),
				"Draft state did not guard row navigation and shared undo");
		Click(EditorAction::Apply);
		Require(!editor->HasDraft() && ui_document.ActiveText() == edited && ui_document.IsModified(),
				"Apply did not commit the complete draft through shared history");
		RequireBookmark(ui_document, {.insertion_point = column + 3, .selection_start = column + 3, .selection_end = column + 3});
		Require(ReadBytes("ui.ass") == bytes, "Typing or Apply wrote the file without Save");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && FromGac(text_box->GetText()) == original && !ui_document.IsModified(),
				"The Undo button did not restore the complete original document and control text");
		Require(text_box->GetCaretBegin() == TextPos(0, column) && text_box->GetCaretEnd() == TextPos(0, column + 2),
				"Undo did not restore the UTF-16 selection around the original non-BMP character");
		Click(EditorAction::Redo);
		Require(ui_document.ActiveText() == edited && FromGac(text_box->GetText()) == edited && !text_box->CanUndo() && !text_box->CanRedo(),
				"Redo restored the wrong text or introduced native undo history");
		Require(text_box->GetCaretBegin() == TextPos(0, column + 3) && text_box->GetCaretEnd() == TextPos(0, column + 3),
				"Redo did not restore the post-edit UTF-16 caret");
		Click(EditorAction::Save);
		Require(!ui_document.IsModified() && ReadAssFileForCore("ui.ass", "UTF-8").Events.front().Text.get() == edited,
				"The Save button did not persist the Unicode edit");
		dialogs->save_path = "ui-saved.ass";
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == agi::fs::path("ui-saved.ass") && !ui_document.IsModified() && ReadAssFileForCore("ui-saved.ass", "UTF-8").Events.front().Text.get() == edited,
				"The SaveAs button did not publish the chosen ASS file");
		Require(dialogs->save_requests == 1 && errors.empty(), "The happy-path controls used an unexpected dialog or reported an error");
		Pass("EditorControlsApplyUndoRedoSaveFullUnicodeText");
	}

	void EditorMultilineReverseBookmark() {
		auto *text_box = editor->GetTextEditor();
		auto original = ui_document.ActiveText();
		auto original_length = static_cast<int>(text_box->GetText().Length());
		auto bytes = ReadBytes(ui_document.Path());
		text_box->SelectAll();
		text_box->SetSelectionText(L"A🙂\r\nB🌏\nC");
		text_box->SetCaret(TextPos(1, 3), TextPos(0, 1));
		PreviewKey(VKEY::KEY_RETURN);
		Require(ui_document.ActiveText() == R"(A🙂\NB🌏\NC)" && !editor->HasDraft(), "Ctrl+Enter did not normalize and commit the complete multiline draft");
		RequireBookmark(ui_document, {.insertion_point = 1, .selection_start = 1, .selection_end = 8});
		Require(text_box->GetCaretBegin() == TextPos(0, 8) && text_box->GetCaretEnd() == TextPos(0, 1),
				"Apply lost the direction or UTF-16 offsets of the reverse multiline selection");
		PreviewKey(VKEY::KEY_Z);
		Require(ui_document.ActiveText() == original && !ui_document.IsModified() && text_box->GetCaretBegin() == TextPos(0, 0) && text_box->GetCaretEnd() == TextPos(0, original_length),
				"Ctrl+Z did not restore the clean pre-draft text and bookmark");
		PreviewKey(VKEY::KEY_Y);
		Require(ui_document.ActiveText() == R"(A🙂\NB🌏\NC)" && text_box->GetCaretBegin() == TextPos(0, 8) && text_box->GetCaretEnd() == TextPos(0, 1) && !text_box->CanUndo() && !text_box->CanRedo(),
				"Ctrl+Y did not restore the normalized reverse bookmark exclusively through shared history");
		Click(EditorAction::Undo);
		Require(ui_document.ActiveText() == original && !ui_document.IsModified() && ReadBytes(ui_document.Path()) == bytes,
				"Multiline history or shortcuts wrote to disk without Save");
		Pass("EditorMultilineShortcutsRestoreReverseUtf16Bookmark");
	}

	void EditorDraftAndLoadGuards() {
		SetDraft(LongText("Unapplied"));
		auto draft_text = FromGac(editor->GetTextEditor()->GetText());
		auto committed_text = ui_document.ActiveText();
		auto path = ui_document.Path();
		auto revision = ui_document.Revision();
		auto can_redo = ui_document.CanRedo();
		auto bytes = ReadBytes(path);
		PreviewKey(VKEY::KEY_Z);
		PreviewKey(VKEY::KEY_Y);
		auto assert_preserved = [&] {
			Require(ui_document.Path() == path && ui_document.Revision() == revision && ui_document.ActiveText() == committed_text && !ui_document.IsModified() && ui_document.CanUndo() && ui_document.CanRedo() == can_redo && editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == draft_text && ReadBytes(path) == bytes,
					"An aborted open lost committed state, draft, history, path, or source bytes");
		};

		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Open("unicode.ass");
		Require(!loader.IsLoading(), "Cancel in the dirty-document guard still started loading");
		assert_preserved();
		Pass("EditorOpenCancelPreservesUnappliedDraftAndHistory");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("missing.ass");
		Require(loader.IsLoading(), "Discard then Open did not start the real reader");
		PumpCompletion();
		assert_preserved();
		Require(errors.size() == 1, "Failed Open did not report exactly one load error");
		Pass("EditorFailedOpenRetainsDraftUntilSuccessfulPublication");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		WaitForCompletionPost();
		Require(!editor->GetTextEditor()->GetEnabled() && !editor->GetButton(EditorAction::Apply)->GetEnabled() && !editor->GetButton(EditorAction::Save)->GetEnabled() && !editor->GetGrid()->GetEnabled(),
				"Loading left editing or saving enabled");
		Require(!editor->ApplyText() && !editor->Save(), "Loading accepted an edit or Save command");
		Click(EditorAction::CancelLoad);
		PumpCompletion();
		assert_preserved();
		Require(errors.size() == 1 && editor->GetTextEditor()->GetEnabled(), "Cancelled Open reported an error or left editing disabled");
		Pass("EditorLoadingDisablesEditsAndCancellationPreservesDraft");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		WaitForCompletionPost();
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(!ClosingEvent(), "Close Cancel during loading was accepted");
		PumpCompletion();
		assert_preserved();
		Pass("EditorCloseDuringLoadCancelsWorkerBeforeDirtyPrompt");

		dialogs->decisions.push_back(agi::InteractionResult::No);
		Open("unicode.ass");
		PumpCompletion();
		Require(ui_document.Path() == agi::fs::path("unicode.ass") && ui_document.RowCount() == 6 && !ui_document.IsModified() && !ui_document.CanUndo() && !editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == R"({\u1}你好 🌏\N日本語, café)",
				"Successful Open failed to replace the old document and draft together");
		Require(ReadBytes(path) == bytes, "Discard then Open saved the abandoned draft");
		Pass("EditorOpenDiscardPublishesDocumentAndClearsHistoryAtomically");
	}

	void EditorSaveAndCloseGuards() {
		SetDraft("Saved before opening 🌏");
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Open("empty.ass");
		Require(loader.IsLoading() && !ui_document.IsModified() && !editor->HasDraft() && ReadAssFileForCore("unicode.ass", "UTF-8").Events.front().Text.get() == "Saved before opening 🌏",
				"Save then Open did not persist the draft before replacement");
		PumpCompletion();
		Require(ui_document.RowCount() == 0 && !editor->GetTextEditor()->GetEnabled() && !editor->GetButton(EditorAction::Apply)->GetEnabled(),
				"Opening an empty document enabled editing a nonexistent line");
		Pass("EditorOpenSavePersistsDraftBeforeReplacement");

		Open("ui-saved.ass");
		PumpCompletion();
		SetDraft("Close guard draft");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Require(!ClosingEvent() && editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == "Close guard draft",
				"Close Cancel dropped an unapplied draft");
		auto bytes = ReadBytes("ui-saved.ass");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Require(ClosingEvent() && ReadBytes("ui-saved.ass") == bytes, "Close Discard wrote the draft or blocked closing");
		Click(EditorAction::Discard);
		SetDraft("Close saved 😀");
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Require(ClosingEvent() && !editor->HasDraft() && !ui_document.IsModified() && ReadAssFileForCore("ui-saved.ass", "UTF-8").Events.front().Text.get() == "Close saved 😀",
				"Close Save did not persist the draft before allowing close");
		Pass("EditorCloseSaveDiscardCancelUsesDirtyGuard");

		SetDraft("Keep after failed close");
		Click(EditorAction::Apply);
		std::ofstream("ui-saved.ass", std::ios::binary) << "External bytes must survive\n";
		auto path = ui_document.Path();
		auto revision = ui_document.Revision();
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Require(!ClosingEvent() && ui_document.Path() == path && ui_document.Revision() == revision && ui_document.IsModified() && ui_document.ActiveText() == "Keep after failed close" && ReadBytes(path) == "External bytes must survive\n",
				"A failed Save allowed closing or lost unsaved/external data");
		Require(errors.size() == 2, "Failed close Save did not report exactly one additional error");
		Pass("EditorFailedCloseSavePreservesUnsavedAndExternalData");

		dialogs->save_path.clear();
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == path && ui_document.IsModified() && ui_document.ActiveText() == "Keep after failed close",
				"Cancelling SaveAs changed the current document");
		dialogs->save_path = "ui-final.ass";
		Click(EditorAction::SaveAs);
		Require(ui_document.Path() == agi::fs::path("ui-final.ass") && !ui_document.IsModified() && ReadAssFileForCore("ui-final.ass", "UTF-8").Events.front().Text.get() == "Keep after failed close",
				"SaveAs could not recover the unsaved document after an external-file conflict");
		Require(dialogs->decisions.empty(), "A dirty-state prompt was skipped");
		Pass("EditorSaveAsCancelAndRecoveryPreserveCurrentDocument");
	}

	void RunEditorWindow() {
		WriteFixture("ui.ass");
		WriteViewportFixture();
		ui_document.Load("viewport.ass");
		agi::dispatch::Init([this](agi::dispatch::Thunk task) {
			{
				std::scoped_lock lock(pending_mutex);
				pending.push_back(std::move(task));
			}
			pending_cv.notify_one(); }, [this] { return std::this_thread::get_id() == gui_thread; });
		dispatch_initialized = true;
		window = std::make_unique<GuiWindow>(vl::presentation::theme::ThemeName::Window);
		window->SetText(L"AegisubGac editor smoke");
		window->SetClientSize(Size(960, 640));
		editor = std::make_unique<aegisub::gacui::EditorWindow>(*window, ui_document, loader, dialogs, dialogs, [this](std::exception_ptr const& error) {
																	try {
																		std::rethrow_exception(error);
																	}
																	catch (agi::Exception const& exception) {
																		errors.push_back(exception.GetMessage());
																	}
																	catch (std::exception const& exception) {
																		errors.emplace_back(exception.what());
																	} }, nullptr, std::shared_ptr<aegisub::gacui::RowClipboard>{}, std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]},"GacUI":{"gacui/edit/apply":["Ctrl-Enter"]}})"));
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				EditorRefreshesRealizedCells();
				EditorControlsRoundTrip();
				EditorMultilineReverseBookmark();
				EditorDraftAndLoadGuards();
				EditorSaveAndCloseGuards();
				completed = true;
				window->Close();
			}
			catch (std::exception const& error) {
				ui_failure = error.what();
				dialogs->decisions.push_back(agi::InteractionResult::No);
				window->Close();
			}
			catch (agi::Exception const& error) {
				ui_failure = error.GetMessage();
				dialogs->decisions.push_back(agi::InteractionResult::No);
				window->Close();
			}
		},
												   100);
		GetApplication()->Run(window.get());
		Require(ui_failure.empty(), ui_failure);
		Require(completed, "The editor window closed before its checks finished");
	}

	public:
	~EditorSmoke() {
		loader.CancelAndWait();
		editor.reset();
		if (dispatch_initialized) {
			agi::dispatch::Shutdown();
		}
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the editor smoke report");
		ModelEditsAndBookmarks();
		SavedMetadataAndFailureInvariants();
		BranchingAndExternalChanges();
		ModelLineBreaksAndEmptyDocument();
		ModelSsaRequiresAssSaveAs();
		RunEditorWindow();
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		EditorSmoke smoke;
		smoke.Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\n"
														  << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\n"
														  << error.what() << '\n';
	}
	catch (...) {
		std::ofstream("editor-result.txt", std::ios::app) << "STATUS failed\nUnexpected non-standard editor smoke exception\n";
	}
}
