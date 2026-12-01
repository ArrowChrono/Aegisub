/// @file dialog_search_results.h
/// @brief Results panel for Find All / Replace All.

#pragma once

#include "subtitle_match_report.h"

#include <libaegisub/signal.h>
#include <wx/dialog.h>

#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace agi { struct Context; }
struct AssFileCommitDetails;
class AssDialogue;
class wxDataViewCtrl;
class wxDataViewEvent;
class wxStaticText;
class wxButton;

/// Modeless list of matches or replacements produced by SearchReplaceEngine.
/// Not registered with DialogManager: construction needs the hit vectors, not
/// only an agi::Context*. Closed via Destroy (not Hide) so commit listeners
/// cannot accumulate.
class DialogSearchResults final : public wxDialog {
	class ResultsModel;

	/// One reported subtitle line, with its matches in source order.
	struct ResultRow {
		int line_id = 0;
		int subtitle_row = -1;
		std::string start_time;
		std::string style;
		std::string matched;
		std::shared_ptr<std::string const> line_text;
		/// Pre-replacement text used to recognize an undo of Replace All.
		std::shared_ptr<std::string const> original_line_text;
		std::string replacement;
		std::shared_ptr<std::string const> replaced_line;
		std::vector<std::pair<std::size_t, std::size_t>> match_ranges;
		std::vector<std::pair<std::size_t, std::size_t>> replacement_ranges;
		/// Keep the reported hits in order so edits can realign them and undo can restore them.
		std::vector<aegisub::subtitle_match_report::MatchHit> find_hits;
		bool stale = false;

		void AppendMatch(aegisub::subtitle_match_report::MatchHit const& hit);
	};

	agi::Context *c;
	/// Whether this panel came from Replace All. Drives RecomputeChangedLine:
	/// replace reports grey a changed row instead of re-running substitution.
	bool is_replace_report = false;
	/// Whether the document still has those replacements applied. Cleared when
	/// undo restores pre-replacement field text so status/jumps stay honest.
	bool replacements_applied = false;
	bool stale = false;
	/// Original search settings, kept so a changed row can be re-matched in
	/// place rather than invalidating the whole report.
	SearchReplaceSettings settings;
	/// Compiled matcher built once from `settings`; reused for every recompute.
	/// Empty when the panel is a replace report or the matcher failed to build.
	aegisub::subtitle_match_report::MatchEnumerator enumerator;

	wxDataViewCtrl *list = nullptr;
	ResultsModel *model = nullptr;
	wxStaticText *status = nullptr;
	wxButton *copy_button = nullptr;
	agi::signal::Connection file_changed_slot;

	std::vector<ResultRow> rows;
	std::unordered_map<int, std::size_t> row_index_by_line;

	ResultRow& RowForMatch(aegisub::subtitle_match_report::MatchHit const& hit);
	void InitCommon();
	/// (Re)build the per-panel matcher from `settings`. For a Find report this
	/// uses a copy with `replace_with` cleared so the enumerator's per-match
	/// format expansion short-circuits (the panel never reads replacements on
	/// the recompute path). No-op for replace reports. Catches construction
	/// failures (bad regex) and leaves `enumerator` empty.
	void RebuildEnumerator();
	void PopulateList();
	void UpdateStatusBar();
	void MarkStale();
	/// Undo/redo COMMIT_NEW keeps AssDialogue::Id values. Find reports re-match
	/// every resolved report line against the rebuilt document; replace reports
	/// restore their historical coordinates only when all original field text is
	/// back. A missing line or failed match marks the report stale.
	bool TryReconcileAfterDocumentRebuild();
	/// Refresh the reported matches on an edited subtitle. A matcher failure marks the report stale.
	bool RecomputeChangedLine(ResultRow& row, AssDialogue const& line);
	void OnCommit(AssFileCommitDetails commit);
	void OnActivate(wxDataViewEvent& evt);
	void OnCopySelected(wxCommandEvent&);
	/// Close a user-dismissed results dialog and return keyboard focus to the
	/// still-visible Find/Replace dialog which launched it.
	void CloseAndReturnFocus();
	void JumpToRow(std::size_t row_index);

	DialogSearchResults(agi::Context *c, SearchReplaceSettings settings,
	                    std::vector<aegisub::subtitle_match_report::MatchHit> const& matches);
	DialogSearchResults(agi::Context *c, SearchReplaceSettings settings,
	                    std::vector<aegisub::subtitle_match_report::ReplacementHit> const& replacements);

public:
	static void Show(agi::Context *context, SearchReplaceSettings settings,
	                 std::vector<aegisub::subtitle_match_report::MatchHit> const& matches);
	static void Show(agi::Context *context, SearchReplaceSettings settings,
	                 std::vector<aegisub::subtitle_match_report::ReplacementHit> const& replacements);
	/// Close any open results panel (e.g. after a search with zero hits).
	static void Dismiss(agi::Context *context);

	~DialogSearchResults();
};
