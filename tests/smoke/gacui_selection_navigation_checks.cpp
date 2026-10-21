#include "gacui_selection_navigation_checks.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "subtitle_grid_folding.h"
#include "ui/gacui/subtitle_document.h"

#include <libaegisub/exception.h>
#include <libaegisub/vfr.h>

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace selection_navigation_checks {

using aegisub::gacui::SubtitleDocument;
using Action = SubtitleDocument::AnchorAction;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

void WriteFixture() {
	std::ofstream source("selection-navigation.ass", std::ios::binary);
	source << "[Script Info]\nScriptType: v4.00+\n[Events]\n"
			  "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			  "Dialogue: 0,0:00:01.00,0:00:02.00,Default,甲,1,2,3,,你好\\N世界\n"
			  "Comment: 0,0:00:03.00,0:00:04.00,Default,日本語,4,5,6,,隠れた行\n"
			  "Dialogue: 0,0:00:05.00,0:00:06.00,Default,العربية,7,8,9,,مرحبا 🌍\n"
			  "Dialogue: 0,0:00:07.00,0:00:08.00,Default,Latin,0,0,0,,café\n";
	Require(static_cast<bool>(source), "Could not create selection navigation fixture");
}

void BranchesSelectionsAndEdits() {
	SubtitleDocument model;
	model.Load("selection-navigation.ass");
	auto const first_id = model.ActiveLine()->Id;
	Require(!model.CanNavigateSelectionBack() && !model.CanNavigateSelectionForward(), "Loaded document has stale navigation");
	model.SelectMouse(1);
	model.SelectMouse(3);
	Require(model.NavigateSelectionBack() && model.ActiveRow() == 1 && model.CanNavigateSelectionForward(), "Back did not restore preceding identity");
	model.SelectAllLines();
	model.SetTextSelection({.insertion_point = 2, .selection_start = 1, .selection_end = 2});
	Require(model.CanNavigateSelectionForward() && model.NavigateSelectionForward() && model.ActiveRow() == 3 &&
				model.SelectedRows() == std::vector<int>{3} && model.TextSelection().selection_end == 0 && model.AnchorRow() == 3,
			"Forward did not normalize multi-selection and text/range selection");
	Require(model.NavigateSelectionBack() && model.ActiveRow() == 1, "Second Back lost its stack");
	Require(model.ApplyText("編集 café"), "Representative edit failed");
	Require(model.CanNavigateSelectionForward(), "An edit incorrectly cleared Forward");
	Require(model.NavigateSelectionForward() && model.ActiveRow() == 3, "Forward after edit lost its target");
	Require(model.NavigateSelectionBack() && model.ActiveRow() == 1, "Back after edit lost its target");
	model.SelectMouse(2);
	Require(!model.CanNavigateSelectionForward(), "An ordinary navigation branch retained Forward");
	Require(model.NavigateSelectionBack() && model.ActiveRow() == 1 && model.NavigateSelectionBack() && model.ActiveLine()->Id == first_id,
			"Branch did not retain earlier source identities");
	Require(model.Undo() && !model.CanUndo() && !model.IsModified(), "Navigation manufactured content Undo entries");
	Require(model.Redo() && std::next(model.ReadOnlyFile()->Events.begin())->Text.get() == "編集 café", "Navigation corrupted content Redo bookmark");
}

void AnchorIdentityAndDeletion() {
	SubtitleDocument model;
	model.Load("selection-navigation.ass");
	model.SelectMouse(1);
	auto const pinned_id = model.ActiveLine()->Id;
	auto const revision = model.Revision();
	Require(model.ToggleSelectionAnchor().action == Action::Pinned && model.Revision() == revision && !model.CanUndo(), "Pin changed content or revision");
	Require(model.MoveSelectedLines(false), "Could not reorder pinned identity");
	model.SelectMouse(3);
	auto pin = model.GetSelectionAnchor();
	Require(pin && pin->available && pin->line_id == pinned_id && pin->row == 2, "Reorder retargeted pinned identity");
	Require(model.ToggleSelectionAnchor().action == Action::Returned && model.ActiveLine()->Id == pinned_id && !model.GetSelectionAnchor(), "Pin return failed one-shot identity semantics");
	Require(model.NavigateSelectionBack() && model.ActiveRow() == 3, "Pin return was not ordinary navigable history");
	model.SelectMouse(2);
	Require(model.ToggleSelectionAnchor().action == Action::Pinned, "Could not pin deletion target");
	Require(model.DeleteSelectedLines(), "Could not delete pinned target");
	pin = model.GetSelectionAnchor();
	Require(pin && !pin->available && pin->line_id == pinned_id && pin->row == 2, "Deleted pin resolved to a replacement row");
	Require(model.Undo(), "Could not restore deleted pinned identity");
	pin = model.GetSelectionAnchor();
	Require(pin && pin->available && pin->line_id == pinned_id, "Undo did not restore the same pinned identity");
	Require(model.Redo(), "Could not redo pinned deletion");
	Require(model.ToggleSelectionAnchor().action == Action::Missing && !model.GetSelectionAnchor(), "Missing pin did not report and clear");
	model.SelectMouse(0);
	Require(model.ToggleSelectionAnchor().action == Action::Pinned, "Could not repin current row");
	auto const unchanged = model.Revision();
	Require(model.ToggleSelectionAnchor().action == Action::Cleared && model.Revision() == unchanged, "Clearing current pin mutated selection");
}

void FoldedTargetAndDeadHistory() {
	SubtitleDocument model;
	model.Load("selection-navigation.ass");
	model.SelectMouse(1);
	auto const hidden_id = model.ActiveLine()->Id;
	model.SelectMouse(0);
	model.SelectMouse(1, {.shift = true});
	Require(model.ApplyFold(aegisub::gacui::SubtitleFoldAction::Create), "Could not create navigation fold");
	Require(model.ActiveRow() == 0 && model.SourceToDisplayRow(1) < 0, "Collapse did not hide previous active identity");
	Require(model.NavigateSelectionBack() && model.ActiveLine()->Id == hidden_id && model.SourceToDisplayRow(1) >= 0,
			"Back did not reveal hidden source target");
	model.SelectMouse(2);
	model.SelectMouse(3);
	Require(model.ApplyAutomationSelection({2}, 3), "Could not select history-only deletion target");
	Require(model.DeleteSelectedLines(), "Could not remove history source identity");
	Require(model.NavigateSelectionBack() && model.ActiveLine()->Id == hidden_id, "Back failed to skip deleted/current history identities");
}

void SessionReplacementAndPersistence() {
	SubtitleDocument model;
	model.Load("selection-navigation.ass");
	model.SelectMouse(2);
	Require(model.ToggleSelectionAnchor().action == Action::Pinned, "Could not pin session source");
	model.SaveAs("selection-navigation-saved.ass");
	Require(model.GetSelectionAnchor() && model.CanNavigateSelectionBack(), "Save As cleared in-session navigation");
	std::stop_source cancel;
	cancel.request_stop();
	bool cancelled = false;
	try {
		model.Load("selection-navigation.ass", "UTF-8", cancel.get_token());
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	Require(cancelled && model.GetSelectionAnchor() && model.CanNavigateSelectionBack() && model.ActiveRow() == 2,
			"Cancelled load consumed session navigation");
	SubtitleDocument reopened;
	reopened.Load("selection-navigation-saved.ass");
	Require(!reopened.GetSelectionAnchor() && !reopened.CanNavigateSelectionBack() && !reopened.CanNavigateSelectionForward(), "Saved file persisted session navigation");
	model.Load("selection-navigation-saved.ass");
	Require(!model.GetSelectionAnchor() && !model.CanNavigateSelectionBack(), "Successful load retained old session identities");
	model.SelectMouse(2);
	model.ToggleSelectionAnchor();
	model.Adopt(std::move(reopened));
	Require(!model.GetSelectionAnchor() && !model.CanNavigateSelectionBack(), "Adopt retained outgoing navigation");
	model.SelectMouse(1);
	model.ToggleSelectionAnchor();
	model.New();
	Require(!model.GetSelectionAnchor() && !model.CanNavigateSelectionBack(), "New retained previous document navigation");
}

void ExactLineCommandsAndEmptyGuards() {
	SubtitleDocument model;
	model.Load("selection-navigation.ass");
	auto const revision = model.Revision();
	Require(!model.MoveActiveLine(false) && model.Revision() == revision, "Previous at source start changed state");
	Require(model.MoveActiveLine(true) && model.ActiveRow() == 1, "Next skipped a comment source row");
	Require(model.ApplyAutomationSelection({0, 3}, 3) && model.NavigateSelectionBack() && model.ActiveRow() == 1, "Automation selection bypassed navigation owner");
	Require(model.ApplyVisualSelection({0, 2}, 2) && model.NavigateSelectionBack() && model.ActiveRow() == 1, "Visual selection bypassed navigation owner");
	model.SelectMouse(3);
	auto const end_revision = model.Revision();
	Require(!model.MoveActiveLine(true) && model.RowCount() == 4 && model.Revision() == end_revision && !model.CanUndo(), "Next at source end created content");
	std::ofstream("selection-navigation-empty.ass") << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
	model.Load("selection-navigation-empty.ass");
	auto const empty_revision = model.Revision();
	Require(!model.NavigateSelectionBack() && !model.NavigateSelectionForward() && !model.MoveActiveLine(true) &&
				!model.MoveActiveLine(false) && model.ToggleSelectionAnchor().action == Action::None && model.Revision() == empty_revision,
			"Empty navigation synthesized selection or revision");
}

}

void RunSelectionNavigationModelChecks(std::function<void(char const *)> const& pass) {
	selection_navigation_checks::WriteFixture();
	selection_navigation_checks::BranchesSelectionsAndEdits();
	pass("DocumentSelectionNavigationBranchesPreserveIndependentContentHistory");
	selection_navigation_checks::AnchorIdentityAndDeletion();
	pass("DocumentSelectionAnchorTracksIdentityAcrossReorderDeleteUndoRedo");
	selection_navigation_checks::FoldedTargetAndDeadHistory();
	pass("DocumentSelectionNavigationRevealsFoldedTargetsAndSkipsDeadIds");
	selection_navigation_checks::SessionReplacementAndPersistence();
	pass("DocumentSelectionNavigationSessionStateSurvivesSaveNotReplacement");
	selection_navigation_checks::ExactLineCommandsAndEmptyGuards();
	pass("DocumentSelectionNavigationExactVisibleRoutesAndEmptyGuards");
}
