#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ui/gacui/subtitle_document.h"
#include "visual_text_edit.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <GacUI.h>

#include <deque>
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
using aegisub::gacui::SubtitleDocument;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

std::vector<std::string> Texts(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back(line.Text.get());
	return result;
}

std::vector<VisualTextEdit> Edits(SubtitleDocument const& document) {
	std::vector<VisualTextEdit> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back({.id = line.Id, .row = line.Row, .original_text = line.Text.get(), .text = "{\\pos(240,160)}" + line.Text.get()});
	return result;
}

void WriteFixture() {
	std::ofstream output("visual-edit-input.ass");
	output << "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n"
			  "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
			  "Style: Default,Arial,28,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1\n\n"
			  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			  "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,first\n"
			  "Dialogue: 1,0:00:01.00,0:00:06.00,Default,,0,0,0,,{\\move(10,20,30,40)}second\n"
			  "Dialogue: 2,0:00:02.00,0:00:07.00,Default,,0,0,0,,{\\clip(5,6,70,80)}third\n";
	output.close();
	Require(static_cast<bool>(output), "Could not write the visual-edit fixture");
}

void VerifyAtomicHistory(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("visual-edit-input.ass");
	document.SelectMouse(0);
	document.SelectMouse(2, {.shift = true});
	document.SetTextSelection({.insertion_point = 7, .selection_start = 3, .selection_end = 7});
	auto const selection = document.SelectedRows();
	auto const before = Texts(document);
	auto const revision = document.Revision();
	auto const committed_revision = document.CommittedRevision();
	auto const anchor = document.AnchorRow();
	std::vector<std::string> const expected{
		R"({\pos(240,160)}first)",
		R"({\pos(240,160)}{\move(10,20,30,40)}second)",
		R"({\pos(240,160)}{\clip(5,6,70,80)}third)"};
	auto require_bookmark = [&](int expected_anchor) {
		auto const caret = document.TextSelection();
		Require(document.SelectedRows() == selection && document.ActiveRow() == 2 && document.AnchorRow() == expected_anchor &&
					caret.insertion_point == 7 && caret.selection_start == 3 && caret.selection_end == 7,
				"The visual edit changed the complete selection/caret bookmark");
	};
	auto edits = Edits(document);
	int notifications = 0;
	std::vector<int> changed_rows;
	agi::signal::Connection listener = document.AddCommitDetailsListener([&](AssFileCommitDetails details) {
		++notifications;
		Require(details.type == AssFile::COMMIT_DIAG_TEXT, "Visual edit published a non-text commit");
		for (auto const *line : details.changed_lines)
			changed_rows.push_back(line->Row);
	});
	Require(document.ApplyVisualEdit(revision, edits, "visual drag"), "The multi-line visual edit was not committed");
	Require(document.Revision() == revision + 1 && notifications == 1 && changed_rows == std::vector<int>({0, 1, 2}), "The visual edit did not publish one complete transaction");
	Require(document.CommittedRevision() == committed_revision + 1 && Texts(document) == expected && document.IsModified(),
			"The visual edit did not publish every independently expected whole ASS text and committed revision");
	require_bookmark(anchor);
	listener.Disconnect();
	Require(document.Undo() && Texts(document) == before && !document.CanUndo() && !document.IsModified(), "One Undo did not restore every row and the saved baseline");
	Require(document.Revision() == revision + 2 && document.CommittedRevision() == committed_revision + 2 && document.CanRedo(), "Undo did not publish exactly one restored document revision");
	require_bookmark(2);
	Require(document.Redo() && Texts(document) == expected && !document.CanRedo() && document.IsModified(), "Redo did not restore every independently expected whole ASS text");
	Require(document.Revision() == revision + 3 && document.CommittedRevision() == committed_revision + 3, "Redo did not publish exactly one restored document revision");
	require_bookmark(2);
	document.SaveAs("visual-edit-output.ass");
	report << "PASS VisualEditCommitsMultipleRowsAsOneUndoEntry\n";
}

void VerifyStaleAndInvalidBatches(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("visual-edit-input.ass");
	auto const before = Texts(document);
	auto const revision = document.Revision();
	auto const committed_revision = document.CommittedRevision();
	auto const selection = document.SelectedRows();
	auto const active = document.ActiveRow();
	auto const anchor = document.AnchorRow();
	auto const caret = document.TextSelection();
	auto edits = Edits(document);
	int notifications = 0;
	agi::signal::Connection listener = document.AddCommitDetailsListener([&](auto const&) { ++notifications; });
	Require(!document.ApplyVisualEdit(revision + 1, edits, "stale"), "A stale revision was accepted");
	auto stale = edits;
	++stale.back().id;
	Require(!document.ApplyVisualEdit(revision, stale, "stale identity"), "A replaced row identity was accepted");
	stale = edits;
	stale.back().original_text += "changed";
	Require(!document.ApplyVisualEdit(revision, stale, "stale text"), "A changed source text was accepted");
	stale = edits;
	stale.back().row = document.RowCount();
	Require(!document.ApplyVisualEdit(revision, stale, "missing row"), "A removed row was accepted");
	auto duplicate = edits;
	duplicate.push_back(edits.front());
	bool rejected_duplicate = false;
	try {
		document.ApplyVisualEdit(revision, duplicate, "duplicate row");
	}
	catch (std::invalid_argument const&) {
		rejected_duplicate = true;
	}
	Require(rejected_duplicate, "A duplicate target row did not expose the invalid batch");
	for (auto& edit : edits)
		edit.text = edit.original_text;
	Require(!document.ApplyVisualEdit(revision, edits, "unchanged") && !document.ApplyVisualEdit(revision, {}, "empty"), "An unchanged batch created a commit");
	Require(Texts(document) == before && document.Revision() == revision && !document.CanUndo() && !document.IsModified() && notifications == 0, "A rejected batch mutated content, history, revision, or notifications");
	Require(document.CommittedRevision() == committed_revision && document.SelectedRows() == selection && document.ActiveRow() == active &&
				document.AnchorRow() == anchor && document.TextSelection().insertion_point == caret.insertion_point &&
				document.TextSelection().selection_start == caret.selection_start && document.TextSelection().selection_end == caret.selection_end,
			"A rejected batch changed the committed revision or selection/caret bookmark");
	report << "PASS VisualEditRejectsStaleAndDuplicateBatchesAtomically\n";
}

void VerifyVisualSelection(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("visual-edit-input.ass");
	int selected_notifications = 0;
	int active_notifications = 0;
	agi::signal::Connection selected = document.AddSelectedSetChangedListener([&] { ++selected_notifications; });
	agi::signal::Connection active = document.AddActiveLineChangedListener([&] { ++active_notifications; });
	auto const revision = document.Revision();
	Require(document.ApplyVisualSelection({2, 0, 2}, 2), "The visual feature selection did not change");
	Require(document.SelectedRows() == std::vector<int>({0, 2}) && document.ActiveRow() == 2 && document.AnchorRow() == 2 && document.Revision() == revision + 1, "The visual selection did not normalize the selected set and active bookmark");
	Require(selected_notifications == 1 && active_notifications == 1 && !document.CanUndo() && !document.IsModified(), "The visual selection emitted repeated signals or changed document history");
	Require(!document.ApplyVisualSelection({0, 2}, 2), "An identical visual selection changed the document revision");
	Require(document.Revision() == revision + 1 && selected_notifications == 1 && active_notifications == 1,
			"An identical visual selection published another revision or selection signal");
	bool invalid = false;
	try {
		document.ApplyVisualSelection({0, 3}, 2);
	}
	catch (std::invalid_argument const&) {
		invalid = true;
	}
	Require(invalid && document.SelectedRows() == std::vector<int>({0, 2}) && document.Revision() == revision + 1, "An invalid visual selection was partially applied");
	Require(document.ActiveRow() == 2 && document.AnchorRow() == 2 && selected_notifications == 1 && active_notifications == 1 &&
				!document.CanUndo() && !document.IsModified(),
			"An invalid visual selection changed its active bookmark, signals, or history");
	report << "PASS VisualFeatureSelectionPublishesOneNormalizedBookmark\n";
}
void Run() {
	std::ofstream report("visual-edit-document-result.txt");
	Require(static_cast<bool>(report), "Could not create the visual-edit report");
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	std::deque<agi::dispatch::Thunk> pending;
	std::mutex pending_mutex;
	auto const ui_thread = std::this_thread::get_id();
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = {
		.invoke_main = [&](auto task) { std::scoped_lock lock(pending_mutex); pending.push_back(std::move(task)); },
		.is_main_thread = [&] { return std::this_thread::get_id() == ui_thread; },
		.flush_main_jobs = [&] {
			std::deque<agi::dispatch::Thunk> ready;
			{
				std::scoped_lock lock(pending_mutex);
				ready.swap(pending);
			}
			for (auto& task : ready)
				task();
			return ready.size(); }};
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Could not initialize the visual-edit runtime: " + error);
	WriteFixture();
	VerifyVisualSelection(report);
	VerifyAtomicHistory(report);
	VerifyStaleAndInvalidBatches(report);
	runtime.Shutdown();
	report << "STATUS passed\n";
}
}

void GuiMain() {
	try {
		Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("visual-edit-document-result.txt", std::ios::app) << "STATUS failed\n"
																		<< error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("visual-edit-document-result.txt", std::ios::app) << "STATUS failed\n"
																		<< error.what() << '\n';
	}
}
