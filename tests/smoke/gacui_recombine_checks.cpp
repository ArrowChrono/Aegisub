#include "gacui_recombine_checks.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ui/gacui/subtitle_document.h"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui::smoke::recombine {

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

void WriteFixture(char const *path, bool empty = false) {
	std::ofstream out(path, std::ios::binary);
	out << "[Script Info]\nScriptType: v4.00+\nTitle: Recombine 中文 日本語 café 🌏\n"
		   "UnknownField: retained recombine metadata\n\n[V4+ Styles]\n"
		   "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
		   "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,20,30,1\n\n"
		   "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
	if (!empty)
		out << "Comment: 3,0:00:00.00,0:00:00.90,Default,語り手,0011,0022,0033,keep,見出し 日本語\n"
			   "Dialogue: 1,0:00:01.00,0:00:01.50,Default,first,0001,0002,0003,, 你好 🌏\\N\n"
			   "Comment: 7,0:00:01.20,0:00:02.60,Default,unselected,0044,0055,0066,sentinel,Unselected café\n"
			   "Dialogue: 5,0:00:01.60,0:00:02.20,Default,生存者,0004,0005,0006,retained,你好 🌏\n"
			   "Dialogue: 2,0:00:02.70,0:00:02.80,Default,blank,0007,0008,0009,, \\N\t\n"
			   "Dialogue: 9,0:00:03.00,0:00:04.00,Default,終,0010,0011,0012,tail,終わり Ω\n";
	out.close();
	Require(static_cast<bool>(out), "Cannot write the Recombine fixture");
}

AssDialogue const& Row(SubtitleDocument const& document, int index) {
	Require(document.ReadOnlyFile() && index >= 0 && index < document.RowCount(), "Recombine assertion addressed an absent row");
	auto line = document.ReadOnlyFile()->Events.begin();
	std::advance(line, index);
	return *line;
}

std::vector<std::string> Entries(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back(line.GetEntryData());
	return result;
}

std::vector<int> Ids(SubtitleDocument const& document) {
	std::vector<int> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back(line.Id);
	return result;
}

bool Bookmark(SubtitleDocument const& document, SubtitleTextSelection expected) {
	auto const actual = document.TextSelection();
	return actual.insertion_point == expected.insertion_point && actual.selection_start == expected.selection_start && actual.selection_end == expected.selection_end;
}

void DenialAndNoOp(std::function<void(char const *)> const& pass) {
	SubtitleDocument absent;
	Require(!absent.RecombineSelectedLines() && !absent.HasDocument() && absent.Revision() == 0 && !absent.CanUndo(), "Absent Recombine created a document or history");
	WriteFixture("recombine-empty.ass", true);
	SubtitleDocument document;
	document.Load("recombine-empty.ass");
	auto revision = document.Revision();
	Require(!document.RecombineSelectedLines() && document.RowCount() == 0 && document.Revision() == revision && !document.CanUndo(), "Empty Recombine changed content or history");
	WriteFixture("recombine-model.ass");
	document.Load("recombine-model.ass");
	auto const original = Entries(document);
	SubtitleTextSelection const bookmark{.insertion_point = 2, .selection_start = 1, .selection_end = 2};
	document.SetTextSelection(bookmark);
	revision = document.Revision();
	Require(!document.RecombineSelectedLines() && Entries(document) == original && document.Revision() == revision && !document.CanUndo() && Bookmark(document, bookmark), "Singleton Recombine changed text, bookmark or history");
	Require(document.ApplyText("Temporary redo branch") && document.Undo(), "Cannot prepare the Recombine redo boundary");
	document.ApplyVisualSelection({0, 2}, 0);
	document.SetTextSelection(bookmark);
	revision = document.Revision();
	auto const committed = document.CommittedRevision();
	Require(document.CanRedo() && !document.IsModified(), "The Recombine no-op did not start with a clean redo branch");
	Require(!document.RecombineSelectedLines() && Entries(document) == original && document.SelectedRows() == std::vector<int>({0, 2}) && document.ActiveRow() == 0 && Bookmark(document, bookmark) && document.Revision() == revision && document.CommittedRevision() == committed && !document.IsModified() && !document.CanUndo() && document.CanRedo(), "Unrelated Recombine changed content, selection, history, revision or dirty state");
	pass("RecombineAbsentEmptySingletonAndNoOpPreserveHistory");
}

void HiddenSelectionHistoryAndSave(std::function<void(char const *)> const& pass) {
	SubtitleDocument document;
	document.Load("recombine-model.ass");
	document.ApplyVisualSelection({0, 5}, 0);
	Require(document.ApplyFold(SubtitleFoldAction::Create), "Cannot prepare the collapsed Recombine group");
	document.ApplyVisualSelection({0, 1, 3, 4}, 0);
	Require(document.DisplayRowCount() == 1 && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(3) < 0, "The Recombine source selection was not hidden by its fold");
	SubtitleTextSelection const bookmark{.insertion_point = 2, .selection_start = 1, .selection_end = 2};
	document.SetTextSelection(bookmark);
	document.SaveAs("recombine-folded.ass");
	auto const original = Entries(document);
	auto const ids = Ids(document);
	auto const revision = document.Revision();
	auto const committed = document.CommittedRevision();
	int notifications = 0;
	agi::signal::Connection connection = document.AddContentChangedListener([&] {
		++notifications;
		Require(document.RowCount() == 4 && document.SelectedRows() == std::vector<int>({0, 2}) && document.ActiveRow() == 0 && Row(document, 2).Id == ids[3], "Recombine published stale rows or selection to synchronous observers");
	});
	Require(document.RecombineSelectedLines(), "Hidden selected duplicates were not recombined");
	connection.Disconnect();
	Require(notifications == 1 && document.Revision() == revision + 1 && document.CommittedRevision() == committed + 1 && document.IsModified(), "Recombine did not publish exactly one content/history transaction");
	Require(Ids(document) == std::vector<int>({ids[0], ids[2], ids[3], ids[5]}) && Row(document, 0).GetEntryData() == original[0] && Row(document, 1).GetEntryData() == original[2] && Row(document, 3).GetEntryData() == original[5], "Recombine changed unselected/boundary rows, metadata or survivor identities");
	Require(Row(document, 2).Text.get() == "你好 🌏" && Row(document, 2).Start == 1000 && Row(document, 2).End == 2200 && Row(document, 2).Layer == 5 && Row(document, 2).Actor == "生存者" && Row(document, 2).Effect == "retained", "Recombine did not retain the shared duplicate survivor and expanded timing");
	Require(document.FoldGroups().size() == 1 && document.FoldGroups()[0].collapsed && document.DisplayRowCount() == 1 && Bookmark(document, bookmark), "Recombine lost its surviving fold or unchanged active-body bookmark");
	auto const recombined = Entries(document);
	Require(document.Undo() && Entries(document) == original && Ids(document) == ids && document.SelectedRows() == std::vector<int>({0, 1, 3, 4}) && document.ActiveRow() == 0 && Bookmark(document, bookmark) && !document.IsModified(), "One Recombine Undo did not restore exact source rows, hidden selection, bookmark and saved checkpoint");
	Require(document.Redo() && Entries(document) == recombined && document.SelectedRows() == std::vector<int>({0, 2}) && document.ActiveRow() == 0 && Bookmark(document, bookmark) && document.IsModified(), "One Recombine Redo did not restore survivor selection and content");
	document.Save();
	SubtitleDocument reopened;
	reopened.Load("recombine-folded.ass");
	Require(Entries(reopened) == recombined && reopened.FoldGroups().size() == 1 && reopened.FoldGroups()[0].collapsed && reopened.DisplayRowCount() == 1 && !reopened.IsModified() && !reopened.CanUndo(), "Save/reload lost the recombined multilingual content, metadata or collapsed fold");
	pass("RecombineHiddenNoncontiguousSelectionUndoRedoAndSaveReload");
}

void ActiveRemovalAndPartialText(std::function<void(char const *)> const& pass) {
	SubtitleDocument document;
	document.Load("recombine-model.ass");
	document.ApplyVisualSelection({1, 3, 4}, 1);
	SubtitleTextSelection const bookmark{.insertion_point = 3, .selection_start = 1, .selection_end = 3};
	document.SetTextSelection(bookmark);
	auto const ids = Ids(document);
	auto const original = Entries(document);
	Require(document.RecombineSelectedLines() && document.SelectedRows() == std::vector<int>{2} && document.ActiveRow() == 2 && document.ActiveLine()->Id == ids[3] && Bookmark(document, {}), "Removing the active duplicate did not select its surviving source row and clear the stale caret");
	Require(document.Undo() && Entries(document) == original && Ids(document) == ids && document.SelectedRows() == std::vector<int>({1, 3, 4}) && document.ActiveLine()->Id == ids[1] && Bookmark(document, bookmark), "Undo did not restore the removed active identity and exact bookmark");
	Require(document.Redo() && document.ActiveLine()->Id == ids[3] && document.SelectedRows() == std::vector<int>{2} && Bookmark(document, {}), "Redo did not restore the active survivor");

	document.Load("recombine-model.ass");
	document.ApplyVisualSelection({1}, 1);
	Require(document.ApplyText("こんにちは café🌏"), "Cannot stage the prefix/suffix Recombine fixture");
	document.ApplyVisualSelection({3}, 3);
	Require(document.ApplyText("café🌏"), "Cannot stage the suffix Recombine fixture");
	document.ApplyVisualSelection({1, 3}, 3);
	document.SetTextSelection(bookmark);
	auto const before = Entries(document);
	auto const active_id = document.ActiveLine()->Id;
	Require(document.RecombineSelectedLines() && document.RowCount() == 6 && Row(document, 1).Text.get() == "こんにちは" && Row(document, 1).Start == 1000 && Row(document, 1).End == 1500 && Row(document, 3).Text.get() == "café🌏" && Row(document, 3).Start == 1000 && Row(document, 3).End == 2200 && document.ActiveLine()->Id == active_id && document.SelectedRows() == std::vector<int>({1, 3}) && Bookmark(document, bookmark), "Suffix Recombine did not use shared text/timing behavior while retaining unchanged active text and selection");
	Require(document.Undo() && Entries(document) == before && document.ActiveLine()->Id == active_id && Bookmark(document, bookmark), "One suffix Recombine Undo did not restore all prior text/timing and bookmark");
	pass("RecombineActiveRemovalAndSuffixPreserveIdentityAndBookmarks");
}

}

void RunRecombineModelChecks(std::function<void(char const *)> const& pass) {
	aegisub::gacui::smoke::recombine::DenialAndNoOp(pass);
	aegisub::gacui::smoke::recombine::HiddenSelectionHistoryAndSave(pass);
	aegisub::gacui::smoke::recombine::ActiveRemovalAndPartialText(pass);
}
