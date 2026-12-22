#include "dialog_ass_problems.h"
#include "ass_language_options.h"
#include "compat.h"
#include "selection_controller.h"
#include "ass_language_actions.h"
#include "text_selection_controller.h"
#include <libaegisub/icu.h>
#include <libaegisub/log.h>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/listctrl.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>
#include <algorithm>
#include <array>
#include <limits>

using namespace aegisub::ass;
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::array levels{"error", "warning", "incomplete", "info"};
constexpr std::array families{Target::Libass, Target::VSFilter, Target::VSFilterMod, Target::Unspecified};
wxString Names(Diagnostic const& d) {
	wxString result;
	for (auto t : d.targets) {
		if (!result.empty()) result += wxS(" / ");
		result += TargetName(t);
	}
	return result;
}
bool ValidSpan(std::string const& source, TextSpan span) {
	if (span.start > source.size() || span.length > source.size() - span.start || span.End() > std::numeric_limits<int>::max()) return false;
	auto boundary = [&](size_t pos) {
		// A stray continuation byte can itself start a diagnostic. Decode only
		// the possible preceding sequence using the syntax parser's recovery.
		size_t offset = pos - std::min<size_t>(pos, U8_MAX_LENGTH - 1);
		while (offset < pos) agi::unicode::next(source, offset);
		return offset == pos;
	};
	return boundary(span.start) && boundary(span.End());
}
}

AssProblemsDialog::Line::Line(AssDialogue const& line, std::string source, std::vector<Diagnostic> problems, std::optional<uint64_t> buffer)
	: id(line.Id), row(line.Row), start(line.Start.GetAssFormatted()), end(line.End.GetAssFormatted()), source(std::move(source)), problems(std::move(problems)), buffer(buffer) {}

// Virtual rows keep native list operations independent of the document size.
class AssProblemsDialog::List final : public wxListCtrl {
	AssProblemsDialog& dialog;
	struct Entry {
		size_t line, problem;
	};
	static constexpr size_t active = std::numeric_limits<size_t>::max();
	std::vector<Entry> entries;

	public:
	explicit List(AssProblemsDialog& parent) : wxListCtrl(&parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_VIRTUAL), dialog(parent) {
		for (auto const& [name, width] : std::initializer_list<std::pair<wxString, int>>{{_("Line number"), 98}, {_("Start"), 95}, {_("End"), 95}, {_("Severity"), 100}, {_("Target"), 205}, {_("Problem"), 378}})
			AppendColumn(name, wxLIST_FORMAT_LEFT, FromDIP(width));
	}
	[[nodiscard]] Line const& Source(long item) const {
		auto line = entries.at(item).line;
		return line == active ? *dialog.overlay : dialog.rows.at(line);
	}
	[[nodiscard]] Diagnostic const& Problem(long item) const { return Source(item).problems.at(entries.at(item).problem); }
	[[nodiscard]] wxString OnGetItemText(long item, long column) const override {
		if (item < 0 || static_cast<size_t>(item) >= entries.size()) return {};
		auto const& line = Source(item);
		auto const& d = Problem(item);
		switch (column) {
			case 0: return wxString::Format(wxS("%d"), line.row + 1);
			case 1: return to_wx(line.start);
			case 2: return to_wx(line.end);
			case 3: return SeverityName(d.issue.Severity());
			case 4: return Names(d);
			default: return Explain(d.issue);
		}
	}
	void Reset() {
		entries.clear();
		SetItemCount(0);
	}
	size_t Populate(int severity, int target, bool current) {
		entries.clear();
		size_t total = 0;
		auto append = [&](Line const& l, size_t line) {
			total += l.problems.size();
			for (size_t i = 0; i < l.problems.size(); ++i) {
				auto const& d = l.problems[i];
				if (severity && d.issue.Severity() != levels[severity - 1]) continue;
				if (target && std::ranges::find(d.targets, families[target - 1]) == d.targets.end()) continue;
				entries.push_back({.line = line, .problem = i});
			}
		};
		auto const& live = dialog.overlay;
		bool inserted = false;
		if (!current)
			for (size_t i = 0; i < dialog.rows.size(); ++i) {
				auto const& row = dialog.rows[i];
				if (live && !inserted && live->row <= row.row) {
					append(*live, active);
					inserted = true;
				}
				if (!live || live->id != row.id) append(row, i);
			}
		if (live && !inserted) append(*live, active);
		SetItemCount(static_cast<long>(entries.size()));
		Refresh();
		return total;
	}
};

AssProblemsDialog::AssProblemsDialog(wxWindow *parent, AssFile& file, SelectionController& selection, TextSelectionController& text, AssLanguageActions& editor)
	: wxDialog(parent, wxID_ANY, _("ASS Problems"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER), file(file), selection(selection), text(text), editor(editor) {
	auto root = new wxBoxSizer(wxVERTICAL);
	auto filters = new wxBoxSizer(wxHORIZONTAL);
	auto choice = [&](wxString const& name) {
		auto box = new wxChoice(this, wxID_ANY);
		box->SetName(name);
		box->Append(name);
		box->SetSelection(0);
		filters->Add(box, 0, wxRIGHT, FromDIP(6));
		box->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) {
			pending = 0;
			RefreshList();
		});
		return box;
	};
	scope = choice(_("Whole document"));
	scope->Append(_("Current line"));
	level = choice(_("All severities"));
	for (auto s : levels) level->Append(SeverityName(s));
	target = choice(_("All targets"));
	for (auto t : families) target->Append(TargetName(t));
	filters->AddStretchSpacer();
	auto button = [&](wxSizer *bar, wxString const& name, auto action) {
		auto b = new wxButton(this, wxID_ANY, name);
		bar->Add(b, 0, wxLEFT, FromDIP(5));
		b->Bind(wxEVT_BUTTON, [action](wxCommandEvent&) { action(); });
		return b;
	};
	button(filters, _("Refresh"), [this] { Reload(); });
	cancel = button(filters, _("Cancel scan"), [this] {
		Stop(State::Cancelled);
		RefreshList();
	});
	root->Add(filters, 0, wxEXPAND | wxALL, FromDIP(8));
	list = new List(*this);
	root->Add(list, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
	details = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(420, 84)), wxTE_MULTILINE | wxTE_READONLY);
	root->Add(details, 0, wxEXPAND | wxALL, FromDIP(8));
	status = new wxStaticText(this, wxID_ANY, {}, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE);
	root->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
	auto actions = new wxBoxSizer(wxHORIZONTAL);
	previous = button(actions, _("Previous problem"), [this] { Step(-1); });
	next = button(actions, _("Next problem"), [this] { Step(1); });
	go = button(actions, _("Go to problem"), [this] { Navigate(index, false); });
	related = button(actions, _("Related source"), [this] { Navigate(index, true); });
	fix = button(actions, _("Quick fix..."), [this] { ReviewProblem(false); });
	video = button(actions, _("View in video..."), [this] { ReviewProblem(true); });
	if (editor.CanInspect()) {
		button(actions, _("Find subtitle sources..."), [this] { this->editor.InspectVideo(*this, {}); });
	}
	actions->AddStretchSpacer();
	button(actions, _("Close"), [this] { Close(); });
	root->Add(actions, 0, wxEXPAND | wxALL, FromDIP(8));
	SetSizer(root);
	SetMinSize(root->ComputeFittingWindowSize(this));
	SetSize(FromDIP(wxSize(1000, 510)));
	CentreOnParent();
	list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent& e) {
		index = e.GetIndex();
		ShowDetails();
	});
	list->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&) {
		index = -1;
		ShowDetails();
	});
	list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent& e) { Navigate(e.GetIndex(), false); });
	Bind(wxEVT_TIMER, [this](wxTimerEvent&) { if (state == State::Waiting) Batch(request); }, debounce.GetId());
	// A chain of CallAfter events can drain before wx dispatches native clicks.
	Bind(wxEVT_IDLE, [this](wxIdleEvent& event) {
		if (state == State::Scanning) Batch(request);
		if (state == State::Scanning) event.RequestMore();
		event.Skip();
	});
	connections = agi::signal::make_vector({file.AddCommitDetailsListener([this](AssFileCommitDetails const& change) {
		Restart(true, change.type == AssFile::COMMIT_DIAG_TEXT && !change.changed_lines.empty());
	}),
											selection.AddActiveLineListener([this] { BufferChanged(); }),
											selection.AddSelectionListener([this] { if (!dirty && selected) ShowDetails(); }),
											text.AddSelectionListener([this] { if (!dirty && selected) ShowDetails(); }),
											editor.AddDiagnosticsListener([this] { BufferChanged(); })});
	for (auto key : {"App/ASS Language Hints", "App/ASS Language Targets/libass", "App/ASS Language Targets/VSFilter", "App/ASS Language Targets/VSFilterMod"})
		connections.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) {
			if (state == State::Closed) return;
			if (!OPT_GET("App/ASS Language Hints")->GetBool()) {
				Stop(State::Closed);
				CallAfter([this] { if (!IsBeingDeleted()) Close(); });
			}
			else
				Reload();
		}));
	Reload();
}

AssProblemsDialog::~AssProblemsDialog() { Stop(State::Closed); }
bool AssProblemsDialog::Destroy() {
	Stop(State::Closed);
	connections.clear();
	return wxDialog::Destroy();
}
void AssProblemsDialog::Stop(State reason) {
	++request;
	state = reason;
	pending = 0;
	dirty = false;
	debounce.Stop();
	scan.reset();

	list->Reset();
	selected.reset();
	index = -1;
	rows.clear();
	overlay.reset();
}

bool AssProblemsDialog::Current(uint64_t token) const {
	if (token != request || state == State::Closed || !OPT_GET("App/ASS Language Hints")->GetBool()) return false;
	auto now = editor.LanguageState();
	return now.document == document && now.revision == revision && targets == SelectedLanguageTargets().Models();
}
void AssProblemsDialog::Reload() { Restart(false); }
void AssProblemsDialog::Restart(bool defer, bool retain) {
	if (state == State::Closed) return;
	// Release borrowed iterators and styles synchronously, including during debounce.
	scan.reset();
	auto now = editor.LanguageState();
	if (retain && now.document == document && targets == SelectedLanguageTargets().Models()) {
		++request;
		state = State::Waiting;
		pending = 0;
		dirty = false;
		debounce.Stop();
	}
	else Stop(State::Waiting);
	document = now.document;
	revision = now.revision;
	targets = SelectedLanguageTargets().Models();
	processed = 0;
	if (defer) {
		// Coalesce typing bursts while the active buffer updates immediately.
		BufferChanged();
		debounce.StartOnce(180);
	}
	else {
		RefreshList();
		CallAfter([this, token = request] { Batch(token); });
	}
}
void AssProblemsDialog::BufferChanged() {
	pending = 0;
	if (state == State::Closed || dirty) return;
	dirty = true;
	CallAfter([this, token = request] { if (Current(token) && dirty) RefreshList(); });
}
std::vector<Diagnostic> AssProblemsDialog::Analyze(AssDialogue const& line, EventCapture& capture) const {
	if (ExcludedFromDiagnostics(line)) return {};
	auto tree = ParseDialogueText(line.Text.get());
	std::vector<Evaluation> models;
	if (line.Comment)
		models.push_back(Evaluate(tree, {.target = Target::Unspecified}, EvaluateMode::DiagnosticsOnly));
	else
		for (auto family : targets) models.push_back(capture.Capture(line, tree, family).At(std::nullopt, EvaluateMode::DiagnosticsOnly));
	return CollectDiagnostics(models);
}
void AssProblemsDialog::Batch(uint64_t token) {
	if (token != request || (state != State::Waiting && state != State::Scanning)) return;
	if (!Current(token)) return Reload();
	try {
		auto begin = Clock::now();
		if (!scan) {
			state = State::Scanning;
			scan.emplace(file.Events.begin(), EventCapture(file));
			wxWakeUpIdle();
		}
		// Only the cursor and style graph borrow the live document. Commit details
		// discard them synchronously, before any subsequent event-loop turn.
		while (scan->next != file.Events.end()) {
			auto const& line = *scan->next++;
			++processed;
			auto problems = Analyze(line, scan->capture);
			if (!problems.empty()) scan->rows.emplace_back(line, line.Text.get(), std::move(problems));
			if (Clock::now() - begin >= std::chrono::milliseconds(5)) break;
		}
		if (token != request) return;
		if (!Current(token)) return Reload();
		if (scan->next == file.Events.end()) {
			state = State::Complete;
			RefreshList();
		}
	}
	catch (std::exception const& e) {
		LOG_E("ass/problems") << e.what();
		Stop(State::Failed);
		RefreshList();
	}
	if (state == State::Complete && pending) Step(std::exchange(pending, 0));
}

void AssProblemsDialog::RefreshList() {
	if (state == State::Closed) return;
	auto keep = selected;
	auto top = list->GetTopItem();
	std::optional<Item> first;
	if (top >= 0 && top < list->GetItemCount()) first = Item{.id = list->Source(top).id, .problem = list->Problem(top)};
	if (state == State::Complete && scan) {
		rows.swap(scan->rows);
		scan.reset();
	}
	dirty = false;
	auto line = selection.GetActiveLine();
	overlay.reset();
	if (line && state != State::Cancelled && state != State::Failed) {
		auto source = editor.Text();
		if (editor.HasLanguageSource(document, line->Id, source)) overlay.emplace(*line, std::move(source), editor.Diagnostics(), editor.BufferGeneration());
	}
	auto total = list->Populate(level->GetSelection(), target->GetSelection(), scope->GetSelection() != 0);
	long count = list->GetItemCount();
	long chosen = -1;
	if (keep)
		for (long i = 0; i < count; ++i)
			if (list->Source(i).id == keep->id && list->Problem(i) == keep->problem) {
				chosen = i;
				break;
			}
	if (first && count && list->GetCountPerPage() > 0) {
		for (long i = 0; i < count; ++i) {
			if (list->Source(i).id != first->id || list->Problem(i) != first->problem) continue;
			if (i != list->GetTopItem()) {
				list->EnsureVisible(std::min(count - 1, i + list->GetCountPerPage() - 1));
				list->EnsureVisible(i);
			}
			break;
		}
	}
	if (chosen >= 0)
		list->SetItemState(chosen, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
	else
		list->SetItemState(-1, 0, wxLIST_STATE_SELECTED);
	index = chosen;
	ShowDetails();
	bool running = state == State::Waiting || state == State::Scanning;
	cancel->Enable(running);
	wxString message;
	if (running)
		message = wxString::Format(_("Scanning... %zu lines checked"), processed);
	else if (state == State::Cancelled)
		message = _("Scan cancelled");
	else if (state == State::Failed)
		message = _("Scan failed. See the log for details.");
	else if (!count)
		message = total ? _("No matching problems") : _("No problems found");
	else
		message = _("Scan complete");
	status->SetLabel(wxString::Format(_("%ld matches   %s"), count, message));
}

void AssProblemsDialog::ShowDetails() {
	auto count = list->GetItemCount();
	bool ready = (state == State::Complete ? count > 0 : state == State::Waiting || state == State::Scanning) && !editor.IsComposing();
	previous->Enable(ready);
	next->Enable(ready);
	bool valid = index >= 0 && index < count;
	go->Enable(valid && !editor.IsComposing());
	related->Enable(valid && !editor.IsComposing() && list->Problem(index).issue.related.has_value());
	fix->Disable();
	video->Enable(valid && !editor.IsComposing() && editor.CanInspect());
	selected.reset();
	if (!valid) {
		details->Clear();
		return;
	}
	auto const& d = list->Problem(index);
	auto const& issue = d.issue;
	selected = Item{.id = list->Source(index).id, .problem = d};
	auto const& source = list->Source(index).source;
	auto value = SeverityName(issue.Severity()) + wxS("   ") + Names(d) + wxS("\n") + Explain(issue);
	if (issue.span.length) value += wxString::Format(_("\nAffected text  %s"), SourceFragment(source, issue.span));
	else {
		auto start = issue.span.start;
		for (int i = 0; i < 20 && start; ++i) {
			--start;
			while (start && !ValidSpan(source, {.start = start})) --start;
		}
		value += wxString::Format(_(L"\nInsert here  %s▏%s"), SourceFragment(source, {.start = start, .length = issue.span.start - start}),
			SourceFragment(source, {.start = issue.span.start, .length = source.size() - issue.span.start}));
	}
	if (issue.related) value += wxString::Format(_("\nRelated source  %s"), SourceFragment(source, *issue.related));
	if (d.consumed && *d.consumed != issue.span) value += wxString::Format(_("\nRead as  %s"), SourceFragment(source, *d.consumed));
	auto const& line = list->Source(index);
	wxString reason;
	if (issue.code != "occupied_position") reason = _("No automatic fix is available for this problem.");
	else if (!line.buffer) reason = _("Use Go to problem first, then review the active line.");
	else if (dirty || !Current(request) || !CanNavigate(index)) reason = _("The source changed. Refreshing problems...");
	else reason = editor.QuickFix(d);
	if (reason.empty()) fix->Enable();
	else value += wxS("\n") + reason;
	details->ChangeValue(value);
}

void AssProblemsDialog::Step(int direction) {
	if (!Current(request) || editor.IsComposing()) return;
	if (dirty) RefreshList();
	bool running = state == State::Waiting || state == State::Scanning;
	long count = list->GetItemCount();
	if (!count) {
		if (running) pending = direction;
		return;
	}
	long edge = direction > 0 ? 0 : count - 1;
	long item = -1;
	if (index >= 0)
		item = index + direction;
	else if (auto line = selection.GetActiveLine()) {
		auto caret = std::pair{line->Row, static_cast<size_t>(editor.Caret())};
		for (long i = edge; i >= 0 && i < count; i += direction) {
			auto at = std::pair{list->Source(i).row, list->Problem(i).issue.span.start};
			if (direction > 0 ? at > caret : at < caret) {
				item = i;
				break;
			}
		}
	}
	// The active buffer can be the only published row until the first scan finishes.
	bool wrap = item < 0 || item >= count;
	if (running && (wrap || !CanNavigate(item))) {
		pending = direction;
		return;
	}
	pending = 0;
	Navigate(wrap ? edge : item, false);
}
bool AssProblemsDialog::CanNavigate(long item) const {
	auto const& line = list->Source(item);
	auto row = selection.GetDialogueById(line.id);
	if (!row) return false;
	auto const& problem = list->Problem(item);
	if (line.buffer) {
		auto const& live = editor.Diagnostics();
		return row == selection.GetActiveLine() && editor.BufferGeneration() == *line.buffer
			&& editor.HasLanguageSource(document, line.id, line.source) && std::ranges::find(live, problem) != live.end();
	}
	if (row == selection.GetActiveLine() || row->Text.get() != line.source) return false;
	EventCapture capture(file);
	auto current = Analyze(*row, capture);
	return std::ranges::find(current, problem) != current.end();
}
void AssProblemsDialog::ReviewProblem(bool in_video) {
	if (!Current(request) || dirty || index < 0 || index >= list->GetItemCount()) {
		status->SetLabel(_("The source changed. Refreshing problems..."));
		return;
	}
	auto const& line = list->Source(index);
	if (!line.buffer || selection.GetActiveLine() != selection.GetDialogueById(line.id)
		|| !editor.HasLanguageSource(document, line.id, line.source) || editor.BufferGeneration() != *line.buffer) {
		status->SetLabel(_("Use Go to problem first, then review the active line."));
		return;
	}
	if (in_video) {
		if (editor.CanInspect()) editor.InspectVideo(*this, list->Problem(index).issue.span.start);
		return;
	}
	auto reason = editor.QuickFix(list->Problem(index), [view = wxWeakRef<AssProblemsDialog>(this), token = request, item = selected] {
		return view && !view->IsBeingDeleted() && view->Current(token) && !view->dirty && view->selected == item;
	});
	if (!reason.empty()) status->SetLabel(reason);
}

void AssProblemsDialog::Navigate(long item, bool origin) {
	if (state == State::Closed || editor.IsComposing() || item < 0 || item >= list->GetItemCount()) return;
	auto token = request;
	auto const& line = list->Source(item);
	auto const& d = list->Problem(item);
	if (origin && !d.issue.related) return;
	auto span = origin ? *d.issue.related : d.issue.span;
	auto stale = [this] {
		Reload();
		status->SetLabel(_("The source changed. Refreshing problems..."));
	};
	if (!Current(token) || dirty || !ValidSpan(line.source, span)) return stale();
	int id = line.id;
	auto row = selection.GetDialogueById(id);
	if (!CanNavigate(item)) {
		if (state == State::Waiting || state == State::Scanning) return;
		return stale();
	}
	auto source = line.source;
	list->SetItemState(item, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
	list->EnsureVisible(item);
	if (row != selection.GetActiveLine()) selection.SetSelectionAndActive({row}, row);
	// Selection notifications can rebind the editor or replace the document.
	if (!Current(token) || !selection.GetActiveLine() || selection.GetActiveLine() != selection.GetDialogueById(id) || !editor.HasLanguageSource(document, id, source)) return stale();
	text.SetSelection(static_cast<long>(span.start), static_cast<long>(span.End()));
	editor.Reveal(static_cast<int>(span.start));
	if (!dirty && Current(token)) ShowDetails();
}
