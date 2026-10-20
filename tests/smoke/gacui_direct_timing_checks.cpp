#include "gacui_direct_timing_checks.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "subtitle_grid_folding.h"
#include "ui/gacui/subtitle_document.h"

#include <libaegisub/vfr.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace direct_timing_checks {

using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleTextSelection;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

AssDialogue const& Row(SubtitleDocument const& document, int row) {
	Require(document.ReadOnlyFile() && row >= 0 && row < document.RowCount(), "Direct timing assertion addressed a missing row");
	auto line = document.ReadOnlyFile()->Events.begin();
	std::advance(line, row);
	return *line;
}

void Times(SubtitleDocument const& document, int row, int start, int end) {
	auto const& line = Row(document, row);
	Require(line.Start.GetMillisecond() == start && line.End.GetMillisecond() == end,
			"Direct timing row " + std::to_string(row) + " has unexpected endpoints");
}

void WriteFixture() {
	std::ofstream source("direct-timing.ass", std::ios::binary);
	source << "[Script Info]\nScriptType: v4.00+\n[Events]\n"
			  "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			  "Dialogue: 2,0:00:01.00,0:00:02.00,Default,甲,11,22,33,fx,你好\\N世界\n"
			  "Comment: 3,0:00:03.00,0:00:04.00,Default,隠し行,12,23,34,hidden,隠れた日本語\n"
			  "Dialogue: 4,0:00:05.00,0:00:06.00,Default,العربية,13,24,35,tail,مرحبا 🌍\n"
			  "Dialogue: 5,0:00:07.00,0:00:08.00,Default,Latin,14,25,36,last,café\n";
	Require(static_cast<bool>(source), "Could not write direct timing model fixture");
	source.close();
	auto folded = ReadAssFileForCore("direct-timing.ass", "UTF-8");
	auto data = folded.AddExtradata("direct-timing/payload", "preserve multilingual metadata");
	folded.Events.front().ExtradataIds = std::vector<std::uint32_t>{data};
	Require(folded.Folding().Create(folded, 0, 1, true), "Could not create direct timing collapsed fixture");
	AssWriteOptions options;
	options.write_extradata = true;
	WriteAssFileForCore(&folded, "direct-timing-folded.ass", agi::vfr::Framerate(), "UTF-8", options);
}

void HiddenNeighborHistoryAndPersistence() {
	SubtitleDocument model;
	model.Load("direct-timing-folded.ass");
	Require(model.DisplayRowCount() == 3 && model.SourceToDisplayRow(1) < 0, "Direct timing fixture did not hide its source neighbor");
	auto const original = Row(model, 0).GetEntryData();
	auto const hidden = Row(model, 1).GetEntryData();
	auto const selected_id = Row(model, 0).Id;
	SubtitleTextSelection bookmark{.insertion_point = 4, .selection_start = 1, .selection_end = 4};
	model.SetTextSelection(bookmark);
	int changes = 0;
	agi::signal::Connection connection(model.AddContentChangedListener([&] { ++changes; }));
	Require(model.CanAdjoinSelection() && model.AdjoinSelection(false), "A single selected line could not adjoin its hidden source successor");
	Times(model, 0, 1000, 3000);
	Times(model, 1, 3000, 4000);
	Require(model.DisplayRowCount() == 3 && model.FoldGroups().size() == 1 && model.FoldGroups()[0].collapsed,
			"Adjoin exposed or damaged a collapsed source group");
	Require(Row(model, 0).Id == selected_id && Row(model, 0).Text.get() == "你好\\N世界" &&
				Row(model, 0).Actor.get() == "甲" && Row(model, 0).Layer == 2 && Row(model, 0).Margin[0] == 11 &&
				Row(model, 0).Margin[1] == 22 && Row(model, 0).Margin[2] == 33 && Row(model, 0).Effect.get() == "fx" &&
				Row(model, 1).GetEntryData() == hidden,
			"Adjoin changed identity, multilingual content or unrelated metadata");
	Require(model.ActiveRow() == 0 && model.SelectedRows() == std::vector<int>{0} &&
				model.TextSelection().selection_start == bookmark.selection_start && model.TextSelection().selection_end == bookmark.selection_end && changes == 1,
			"Adjoin lost the active selection, text bookmark or single publication");
	auto const revision = model.Revision();
	Require(!model.AdjoinSelection(false) && model.Revision() == revision && changes == 1, "Unchanged adjoin polluted history or publication");
	Require(model.Undo() && Row(model, 0).GetEntryData() == original && !model.IsModified() && !model.CanUndo(),
			"One Undo did not restore the clean timing baseline");
	Require(model.Redo() && Row(model, 0).Id == selected_id && model.SelectedRows() == std::vector<int>{0} &&
				model.TextSelection().insertion_point == bookmark.insertion_point,
			"Adjoin Redo lost source identity or bookmark");
	Times(model, 0, 1000, 3000);
	model.SaveAs("direct-timing-saved.ass");
	SubtitleDocument reopened;
	reopened.Load("direct-timing-saved.ass");
	Times(reopened, 0, 1000, 3000);
	Require(!reopened.IsModified() && reopened.DisplayRowCount() == 3 && reopened.SourceToDisplayRow(1) < 0 &&
				Row(reopened, 1).GetEntryData() == hidden && Row(reopened, 2).Text.get() == "مرحبا 🌍" &&
				Row(reopened, 3).Text.get() == "café",
			"Saved/reopened adjoin lost folding, multilingual content or clean state");
}

void ContiguousBlocksAndGuards() {
	SubtitleDocument start;
	start.Load("direct-timing.ass");
	start.SelectMouse(0);
	start.SelectMouse(2, {.shift = true});
	Require(start.SelectedRows() == std::vector<int>({0, 1, 2}) && start.CanAdjoinSelection() && start.AdjoinSelection(true),
			"A contiguous block could not adjoin its internal starts");
	Times(start, 0, 1000, 2000);
	Times(start, 1, 2000, 4000);
	Times(start, 2, 4000, 6000);
	Times(start, 3, 7000, 8000);
	Require(start.Undo() && !start.IsModified(), "Contiguous start adjoin was not one reversible transaction");
	Require(start.Redo(), "Contiguous start adjoin could not redo");
	Times(start, 1, 2000, 4000);

	SubtitleDocument end;
	end.Load("direct-timing.ass");
	end.SelectMouse(0);
	end.SelectMouse(2, {.shift = true});
	Require(end.CanAdjoinSelection() && end.AdjoinSelection(false), "A contiguous block could not adjoin its internal ends");
	Times(end, 0, 1000, 3000);
	Times(end, 1, 3000, 5000);
	Times(end, 2, 5000, 6000);
	Times(end, 3, 7000, 8000);
	Require(end.Undo() && !end.CanUndo() && !end.IsModified(), "Contiguous end adjoin leaked an extra history entry");

	SubtitleDocument gapped;
	gapped.Load("direct-timing.ass");
	gapped.SelectMouse(0);
	gapped.SelectMouse(2, {.ctrl = true});
	auto const revision = gapped.Revision();
	Require(!gapped.CanAdjoinSelection() && !gapped.AdjoinSelection(true) && !gapped.AdjoinSelection(false) &&
				gapped.Revision() == revision && !gapped.IsModified() && !gapped.CanUndo(),
			"A gapped selection bypassed the shared adjoin validator");
	Times(gapped, 0, 1000, 2000);
	Times(gapped, 2, 5000, 6000);
}

void CrossingNeighborsKeepSharedEndpoints() {
	std::ofstream source("direct-timing-crossing.ass", std::ios::binary);
	source << "[Script Info]\nScriptType: v4.00+\n[Events]\n"
			  "Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,first\n"
			  "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,second\n";
	Require(static_cast<bool>(source), "Could not write crossing-neighbor timing fixture");
	source.close();
	SubtitleDocument model;
	model.Load("direct-timing-crossing.ass");
	Require(model.AdjoinSelection(false), "Crossing neighbors refused the shared end-adjoin operation");
	Times(model, 0, 3000, 1000);
	Times(model, 1, 1000, 2000);
	Require(model.Undo(), "Crossing-neighbor end adjoin could not undo");
	model.SelectMouse(1);
	Require(model.AdjoinSelection(true), "Crossing neighbors refused the shared start-adjoin operation");
	Times(model, 0, 3000, 4000);
	Times(model, 1, 4000, 2000);
	Require(model.Undo() && !model.IsModified() && !model.CanUndo(), "Crossing-neighbor adjoin normalized endpoints or polluted history");
}

void SingletonBoundariesAndCompleteSelection() {
	SubtitleDocument model;
	model.Load("direct-timing.ass");
	auto const revision = model.Revision();
	auto const committed_revision = model.CommittedRevision();
	Require(model.CanAdjoinSelection() && !model.AdjoinSelection(true) && model.Revision() == revision &&
				model.CommittedRevision() == committed_revision && !model.IsModified() && !model.CanUndo() && !model.CanRedo(),
			"The first line synthesized a predecessor or no-op history");
	model.SelectMouse(3);
	auto const last_selected_revision = model.Revision();
	Require(model.CanAdjoinSelection() && !model.AdjoinSelection(false) && model.Revision() == last_selected_revision &&
				model.CommittedRevision() == committed_revision && !model.IsModified() && !model.CanUndo() && !model.CanRedo() &&
				model.ActiveRow() == 3 && model.SelectedRows() == std::vector<int>{3},
			"The last line synthesized a successor or no-op history");
	Times(model, 0, 1000, 2000);
	Times(model, 1, 3000, 4000);
	Times(model, 2, 5000, 6000);
	Times(model, 3, 7000, 8000);
	model.SelectMouse(2);
	Require(model.AdjoinSelection(true), "An interior singleton could not adjoin its preceding source row");
	Times(model, 2, 4000, 6000);
	Times(model, 1, 3000, 4000);
	Require(model.Undo(), "Interior singleton start adjoin could not undo");
	model.SelectAllLines();
	Require(model.CanAdjoinSelection() && model.AdjoinSelection(false), "Complete source selection could not adjoin");
	Times(model, 0, 1000, 3000);
	Times(model, 1, 3000, 5000);
	Times(model, 2, 5000, 7000);
	Times(model, 3, 7000, 8000);
	Require(model.Undo() && !model.IsModified() && !model.CanUndo(), "Full-file adjoin was not one reversible transaction");
	std::ofstream("direct-timing-empty.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	SubtitleDocument empty;
	empty.Load("direct-timing-empty.ass");
	auto const empty_revision = empty.Revision();
	Require(!empty.CanAdjoinSelection() && !empty.AdjoinSelection(false) && empty.Revision() == empty_revision && !empty.CanUndo(),
			"An empty file synthesized timing rows or history");
}

}

void RunDirectTimingModelChecks(std::function<void(char const *)> const& pass) {
	direct_timing_checks::WriteFixture();
	direct_timing_checks::HiddenNeighborHistoryAndPersistence();
	pass("DocumentDirectTimingUsesHiddenSourceNeighborAndPreservesUnicodeHistorySave");
	direct_timing_checks::ContiguousBlocksAndGuards();
	pass("DocumentDirectTimingAdjoinsContiguousBlocksAndRefusesGappedSelection");
	direct_timing_checks::CrossingNeighborsKeepSharedEndpoints();
	pass("DocumentDirectTimingPreservesSharedCrossingNeighborEndpoints");
	direct_timing_checks::SingletonBoundariesAndCompleteSelection();
	pass("DocumentDirectTimingHandlesSingletonEdgesFullSelectionAndEmptyFile");
}
