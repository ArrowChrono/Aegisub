#include "ass_language_actions.h"
#include "ass/document_edit.h"
#include "ass/output_export.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_language_options.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "options.h"
#include "selection_controller.h"
#include "text_selection_controller.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/string_utils.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/filedlg.h>
#include <wx/menu.h>
#include <wx/listctrl.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stc/stc.h>
#include <wx/textdlg.h>
#include <algorithm>
#include <cmath>

namespace aegisub::ass {

wxString FieldValue(aegisub::ass::Fields key, double value) {
	using namespace aegisub::ass;
	if (key >= field::Color1 && key <= field::Color4 && value >= 0 && value <= 0xffffff)
		return wxString::Format(wxS("&H%06X&"), static_cast<unsigned>(value));
	return wxString::Format(wxS("%.15g"), value == 0 ? 0. : value);
}

wxString FieldLabel(aegisub::ass::Fields key, bool axis) {
	using namespace aegisub::ass;
	if (axis && (key == field::BorderX || key == field::ShadowX || key == field::ScaleX)) return wxS("X");
	if (axis && (key == field::BorderY || key == field::ShadowY || key == field::ScaleY)) return wxS("Y");
	if (auto def = FindFieldDefinition(key)) return to_wx(std::string(def->name));
	return _("Value");
}

wxString TargetNames(std::vector<aegisub::ass::Evaluation> const& models) {
	wxString names;
	for (auto const& model : models) {
		if (!names.empty()) names += wxS(" / ");
		names += TargetName(model.target);
	}
	return names;
}
}

struct AssLanguageActions::StyleNavigation {
	LanguageViewState origin;
	int active, anchor, caret;
	std::string text;
	std::set<int> selected;
	wxWeakRef<wxWindow> focus;
	aegisub::ass::Workspace workspace;
	aegisub::ass::Document references;
	int style = -1;
	size_t next_row = 0, next_match = 0;
};

AssLanguageActions::AssLanguageActions(wxStyledTextCtrl& editor, agi::Context *context, std::function<bool()> composing, std::function<bool()> code_mode, std::function<void()> reset_view, std::function<void()> refresh)
	: editor(editor), context(context), composing(std::move(composing)), code_mode(std::move(code_mode)), reset_view(std::move(reset_view)), refresh(std::move(refresh)) {}
AssLanguageActions::~AssLanguageActions() = default;
bool AssLanguageActions::IsBeingDeleted() const { return editor.IsBeingDeleted(); }
std::string AssLanguageActions::Text() const {
	auto bytes = editor.GetTextRaw();
	return {bytes.data(), bytes.length()};
}
int AssLanguageActions::Caret() const { return editor.GetCurrentPos(); }
void AssLanguageActions::Reveal(int pos) {
	editor.ScrollToLine(editor.LineFromPosition(pos));
	editor.EnsureCaretVisible();
	editor.SetFocus();
}
void AssLanguageActions::BindPlayback(agi::signal::UnscopedConnection seek, agi::signal::UnscopedConnection timecodes) {
	language_connections.emplace_back(seek);
	language_connections.emplace_back(timecodes);
}

void AssLanguageActions::OptionsChanged() {
	InvalidateLanguageActions();
	if (!OPT_GET("App/ASS Language Hints")->GetBool()) ClearNavigation();
	else if (navigation) InvalidateReferences();
	refresh();
}

bool AssLanguageActions::SyncBuffer() {
	if (!language_selection) return false;
	auto line = language_selection->GetActiveLine();
	auto id = line ? line->Id : -1;
	auto document = view_state().document;
	bool changed = buffer_line != id || buffer_document != document;
	buffer_line = id;
	buffer_document = document;
	return changed;
}

bool AssLanguageActions::SyncEvent(std::string const& effect, bool has_extradata) {
	if (effect == event_effect && event_has_extradata == has_extradata) return false;
	event_effect = effect;
	event_has_extradata = has_extradata;
	return true;
}

std::vector<aegisub::ass::Completion> AssLanguageActions::CompletionChoices() const {
	auto line = language_selection ? language_selection->GetActiveLine() : nullptr;
	if (!line || language.empty()) return {};
	return Completions(*language_file, *line, language, Caret());
}
bool AssLanguageActions::Accepts(aegisub::ass::Completion const& choice) const {
	auto line = language_selection ? language_selection->GetActiveLine() : nullptr;
	return line && !language.empty() && CheckCompletion(*language_file, *line, language, Caret(), choice);
}
std::vector<aegisub::ass::Evaluation> AssLanguageActions::HoverModels(aegisub::ass::EventModels& events) const {
	using namespace aegisub::ass;
	std::vector<Evaluation> live;
	if (!language_selection || language.empty() || language.front().target == Target::Unspecified) return live;
	auto line = language_selection->GetActiveLine();
	auto state = view_state();
	if (line && line->Id == buffer_line && state.document == buffer_document && line->Effect.get() == event_effect) {
		events = InspectTargets(*language_file, *line, language.front().tree, SelectedLanguageTargets().Models());
		for (auto const& event : events) live.push_back(event.At(state.video_ms));
	}
	return live;
}

void AssLanguageActions::Analyze(std::string const& source, bool enabled) {
	++buffer_generation;
	diagnostics.clear();
	language.clear();
	if (!enabled) return;
	using namespace aegisub::ass;
	auto line = language_selection ? language_selection->GetActiveLine() : nullptr;
	if (language_selection && (!line || line->Id != buffer_line || view_state().document != buffer_document)) return;
	if (line && ExcludedFromDiagnostics(*line)) return;
	auto targets = SelectedLanguageTargets().Models();
	auto tree = ParseDialogueText(source);
	if (line && line->Comment)
		language.push_back(Evaluate(tree, {.target = Target::Unspecified}));
	else if (line) {
		for (auto const& event : InspectTargets(*language_file, *line, tree, targets))
			language.push_back(event.At(std::nullopt));
	}
	else {
		for (auto target : targets)
			language.push_back(Evaluate(tree, {.target = target, .effect = event_effect, .input = FileInput(event_has_extradata)}));
	}
	diagnostics = CollectDiagnostics(language);
}
bool AssLanguageActions::IsTemplateLine() const {
	auto line = language_selection ? language_selection->GetActiveLine() : nullptr;
	return line && line->Comment && agi::util::strings::istarts_with(line->Effect.get(), "template");
}

void AssLanguageActions::BindLanguageDocument(AssFile& file, SelectionController& selection, std::function<LanguageViewState()> state) {
	InvalidateLanguageActions();
	ClearNavigation();
	buffer_line = -1;
	language_file = &file;
	language_selection = &selection;
	view_state = std::move(state);
	language_connections = agi::signal::make_vector({
		file.AddCommitDetailsListener([this](AssFileCommitDetails const& commit) {
			// History restores the same IDs before it rebinds selection. Force the
			// next SyncBuffer to refresh even when the text is unchanged.
			if (commit.type == AssFile::COMMIT_NEW) buffer_line = -1;
			InvalidateLanguageActions();
			if (navigation) ClearNavigation();
		}),
		selection.AddActiveLineListener([this] {
			InvalidateLanguageActions();
			auto line = language_selection->GetActiveLine();
			if (buffer_line == -1 && line) return;
			// A rapid A → B → A can return before the host has rebound B's text.
			if ((!language.empty() && (!line || line->Id != buffer_line)) || (language.empty() && line && line->Id == buffer_line && OPT_GET("App/ASS Language Hints")->GetBool()))
				refresh();
		}),
		selection.AddSelectionListener([this] { InvalidateLanguageActions(); })});
}

void AssLanguageActions::InvalidateLanguageActions() {
	++language_epoch;
	invalidated();
	reset_view();
}

std::function<bool()> AssLanguageActions::LanguageActionGuard(bool edit, bool batch) {
	if (!language_selection || language.empty()) return [] { return false; };
	// An undo can restore both the revision and the bytes while a modal dialog is open.
	return [this, view = wxWeakRef<AssLanguageActions>(this), edit, batch, epoch = language_epoch, source = language.front().tree,
			pos = editor.GetCurrentPos(), anchor = editor.GetAnchor(), revision = view_state().revision, generation = buffer_generation] {
		if (!view || view->IsBeingDeleted() || composing() || code_mode() || epoch != language_epoch || language.empty() || language.front().tree != source || generation != buffer_generation || pos != editor.GetCurrentPos() || anchor != editor.GetAnchor() || (edit && editor.GetReadOnly())) return false;
		auto state = view_state();
		auto line = language_selection->GetActiveLine();
		if (!line || line->Id != buffer_line || line->Text.get() != source->Source() || line->Effect.get() != event_effect || state.document != buffer_document || state.revision != revision || IsTemplateLine()) return false;
		auto const& selected = language_selection->GetSelectedSet();
		if (edit && ((!batch && selected.size() != 1) || !selected.contains(line))) return false;
		auto buffer = editor.GetTextRaw();
		return std::string_view(buffer.data(), buffer.length()) == source->Source();
	};
}

std::function<bool()> AssLanguageActions::ReportExpired(std::function<bool()> guard) {
	return [view = wxWeakRef<AssLanguageActions>(this), guard = std::move(guard)] {
		if (!view || view->IsBeingDeleted()) return false;
		if (guard()) return true;
		if (view->context) view->context->ShowStatus(from_wx(_("The selected subtitles changed. Open a new preview.")));
		return false;
	};
}

void AssLanguageActions::AppendLanguageActions(wxMenu& menu) {
	using namespace aegisub::ass;
	auto allow = [&](StaticAction action, Capability needed) {
		return !language.empty() && std::ranges::all_of(language, [&](auto const& model) {
			return StaticCapability(model.target, action) >= needed;
		});
	};
	if (allow(StaticAction::Border, Capability::Publish)) AddBorderPreviews(menu);
	for (auto const& d : diagnostics) {
		if (d.issue.code != "occupied_position") continue;
		auto span = d.issue.span;
		auto start = static_cast<size_t>(editor.GetSelectionStart()), end = static_cast<size_t>(editor.GetSelectionEnd());
		if (start == end ? start >= span.start && start < span.End() : start == span.start && end == span.End()) {
			PositionActions(d, &menu, [] { return true; });
			break;
		}
	}
	if (allow(StaticAction::Output, Capability::Preview)) AddOutputPreview(menu);
	if (allow(StaticAction::Property, Capability::Publish)) AddPropertyPreviews(menu);
	if (allow(StaticAction::BlurTransform, Capability::Publish)) AddTransformPreview(menu);
	if (allow(StaticAction::Output, Capability::Preview)) AddOutputExport(menu);
	AddNavigationActions(menu);
	if (inspect_video && !language.empty() && !composing() && editor.GetCurrentPos() >= 0) {
		auto item = menu.Append(wxID_ANY, _("View in video..."));
		menu.Bind(wxEVT_MENU, [view = wxWeakRef<AssLanguageActions>(this), generation = buffer_generation, pos = editor.GetCurrentPos(), anchor = editor.GetAnchor()](wxCommandEvent&) {
			if (view && !view->IsBeingDeleted() && view->inspect_video && !view->IsComposing() && generation == view->BufferGeneration() && pos == view->editor.GetCurrentPos() && anchor == view->editor.GetAnchor())
				view->inspect_video(view->editor, static_cast<size_t>(std::min(pos, anchor))); }, item->GetId());
	}
	if (language_file && !language.empty()) {
		EventCapture capture(*language_file);
		for (auto const& model : language)
			if (model.target != Target::Unspecified) AddStyleActions(menu, capture, model);
	}
}

void AssLanguageActions::ClearNavigation() {
	++navigation_epoch;
	navigation.reset();
}

void AssLanguageActions::InvalidateReferences() {
	++navigation_epoch;
	navigation->workspace.Cancel();
	navigation->references.reset();
}

void AssLanguageActions::SelectSource(int anchor, int caret) {
	if (context) context->GetCore().textSelectionController->SetSelection(std::min(anchor, caret), std::max(anchor, caret));
	// wxTextEntry sets sorted endpoints. Restore the direction in Scintilla.
	editor.SetAnchor(anchor);
	editor.SetCurrentPos(caret);
	editor.EnsureCaretVisible();
}

// Template and Lua rows can be references even though they have no ASS analysis.
bool AssLanguageActions::CanBrowseReferences() {
	if (!navigation || composing()) return false;
	auto line = language_selection->GetActiveLine();
	return line && line->Effect.get() == event_effect && HasLanguageSource(view_state().document, line->Id, line->Text.get());
}

void AssLanguageActions::AddNavigationActions(wxMenu& menu) {
	if (navigation) {
		auto state = view_state();
		if (state.document != navigation->origin.document || state.revision != navigation->origin.revision) ClearNavigation();
	}
	if (!CanBrowseReferences()) return;
	auto add = [&](wxString const& label, bool back) {
		auto item = menu.Append(wxID_ANY, label);
		menu.Bind(wxEVT_MENU, [this, view = wxWeakRef<AssLanguageActions>(this), epoch = navigation_epoch, back](wxCommandEvent&) {
			if (view && !view->IsBeingDeleted() && navigation && epoch == navigation_epoch) NavigateStyle(back); }, item->GetId());
	};
	menu.AppendSeparator();
	if (auto snapshot = navigation->references; navigation->workspace.Current(snapshot))
		add(_("Next style reference") + wxS(" — ") + TargetName(snapshot->target), false);
	add(_("Return to original position"), true);
}

void AssLanguageActions::RememberOrigin(wxWindow *focus) {
	if (navigation) return;
	navigation = std::make_unique<StyleNavigation>();
	navigation->origin = view_state();
	navigation->active = buffer_line;
	navigation->text = Text();
	navigation->anchor = editor.GetAnchor();
	navigation->caret = editor.GetCurrentPos();
	navigation->focus = focus;
	for (auto row : language_selection->GetSelectedSet()) navigation->selected.insert(row->Id);
}

void AssLanguageActions::NavigateVideoSource(int id, std::string const& source, aegisub::ass::TextSpan span, wxWindow *focus) {
	if (composing() || !language_selection || !OPT_GET("App/ASS Language Hints")->GetBool()) return;
	auto active = language_selection->GetActiveLine();
	auto row = language_selection->GetDialogueById(id);
	if (!active || !HasLanguageSource(view_state().document, active->Id, active->Text.get()) || !row || row->Comment || row->Text.get() != source || span.start > source.size() || span.length > source.size() - span.start) return;
	RememberOrigin(focus);
	NavigateSource(id, source, static_cast<int>(span.start), static_cast<int>(span.End()), false);
}

void AssLanguageActions::NavigateStyle(bool back) {
	using namespace aegisub::ass;
	if (!CanBrowseReferences()) return;
	int id = navigation->active, anchor = navigation->anchor, caret = navigation->caret;
	auto source = navigation->text;
	if (!back) {
		auto snapshot = navigation->references;
		if (!navigation->workspace.Current(snapshot)) return;
		auto const& ids = snapshot->references.at(navigation->style);
		id = ids.at(navigation->next_row);
		auto const& event = *snapshot->Find(id);
		source = event.tree->Source();
		// The index contains distinct events. Expand occurrences only on the row being visited.
		std::vector<TextSpan> spans;
		if (event.event_style == navigation->style) spans.push_back({});
		auto view = TargetView(event.tree, snapshot->target);
		for (auto const& op : aegisub::ass::Bind(*view, snapshot->target)) {
			if (op.transform || !op.definition || op.definition->name != "r" || !op.argument.length) continue;
			auto match = event.resets.find(view->Slice(op.argument));
			if (match != event.resets.end() && match->second == navigation->style) spans.push_back(op.argument);
		}
		if (spans.empty()) return InvalidateReferences();
		auto span = spans.at(navigation->next_match++);
		anchor = static_cast<int>(span.start);
		caret = static_cast<int>(span.End());
		if (navigation->next_match == spans.size()) {
			navigation->next_match = 0;
			navigation->next_row = (navigation->next_row + 1) % ids.size();
		}
	}
	NavigateSource(id, source, anchor, caret, back);
}

void AssLanguageActions::NavigateSource(int id, std::string const& source, int anchor, int caret, bool back) {
	auto const epoch = navigation_epoch;
	auto const origin = navigation->origin;
	auto valid = [&] {
		auto state = view_state();
		return navigation && epoch == navigation_epoch && origin.document == state.document && origin.revision == state.revision;
	};
	if (!valid()) return ClearNavigation();
	Selection selected;
	if (back) {
		for (auto& row : language_file->Events)
			if (navigation->selected.contains(row.Id)) selected.insert(&row);
		if (selected.size() != navigation->selected.size()) return ClearNavigation();
	}
	auto row = language_selection->GetDialogueById(id);
	if (!row || row->Text.get() != source || anchor < 0 || caret < 0 || static_cast<size_t>(std::max(anchor, caret)) > source.size())
		return ClearNavigation();
	if (!back) selected.insert(row);
	// Normal selection notifications rebind the editor and own video synchronization.
	language_selection->SetSelectionAndActive(std::move(selected), row);
	if (!valid() || row != language_selection->GetActiveLine() || row != language_selection->GetDialogueById(id) || !HasLanguageSource(origin.document, id, source)) return ClearNavigation();
	SelectSource(anchor, caret);
	if (back && valid()) {
		auto focus = navigation->focus;
		ClearNavigation();
		if (focus && !focus->IsBeingDeleted())
			focus->SetFocus();
		else
			editor.SetFocus();
	}
	else
		editor.SetFocus();
}

void AssLanguageActions::AddStyleActions(wxMenu& menu, aegisub::ass::EventCapture& capture, aegisub::ass::Evaluation const& model) {
	using namespace aegisub::ass;
	if (!language_selection || editor.GetCurrentPos() < 0) return;
	auto active = language_selection->GetActiveLine();
	if (!active || active->Text.get() != model.tree->Source()) return;
	auto pos = static_cast<size_t>(editor.GetCurrentPos());
	auto event = capture.Capture(*active, model.tree, model.target);
	if (event.context.renderer_script) return;
	// A completed reset leaves the insertion point just past the name.
	if (pos && std::ranges::any_of(model.operations, [&](auto const& op) {
			return op.consumed.End() == pos && op.definition && op.definition->name == "r";
		})) --pos;
	auto const definition = event.StyleDefinitionAt(model, pos);
	if (!definition) {
		return;
	}
	int const index = *definition;
	auto current = LanguageActionGuard(false);
	if (!current()) return;
	auto suffix = language.size() > 1 ? wxS(" — ") + TargetName(model.target) : wxString{};
	menu.AppendSeparator();
	if (open_style && !editor.GetReadOnly()) {
		auto edit = menu.Append(wxID_ANY, _("Open referenced style...") + suffix);
		menu.Bind(wxEVT_MENU, [this, current = ReportExpired(current), index](wxCommandEvent&) {
			if (!current() || editor.GetReadOnly()) return;
			wxWeakRef<wxWindow> focus(wxWindow::FindFocus());
			auto anchor = editor.GetAnchor(), caret = editor.GetCurrentPos();
			open_style(index);
			if (!current()) return;
			SelectSource(anchor, caret);
			if (focus && !focus->IsBeingDeleted()) focus->SetFocus(); }, edit->GetId());
	}
	auto find = menu.Append(wxID_ANY, _("Select all lines referencing this style") + suffix);
	menu.Bind(wxEVT_MENU, [this, current = ReportExpired(current), index, target = model.target](wxCommandEvent&) {
		if (!current()) return;
		auto state = view_state();
		RememberOrigin(wxWindow::FindFocus());
		auto snapshot = navigation->workspace.Update(*language_file, state.document, state.revision, target);
		auto const& ids = snapshot->references.at(index);
		std::set<int> matches(ids.begin(), ids.end());
		Selection selected;
		for (auto& line : language_file->Events)
			if (matches.contains(line.Id)) selected.insert(&line);
		if (!current() || !navigation || !navigation->workspace.Current(snapshot) || selected.size() != ids.size()) return;
		++navigation_epoch;
		navigation->references = std::move(snapshot);
		navigation->style = index;
		navigation->next_row = navigation->next_match = 0;
		language_selection->SetSelectedSet(std::move(selected)); }, find->GetId());
}

bool AssLanguageActions::HasLanguageSource(uint64_t document, int id, std::string_view source) {
	if (buffer_document != document || buffer_line != id) return false;
	auto bytes = editor.GetTextRaw();
	return std::string_view(bytes.data(), bytes.length()) == source;
}

namespace {
std::vector<int> SelectedIds(SelectionController const& selection) {
	std::vector<int> ids;
	for (auto row : selection.GetSortedSelection()) ids.push_back(row->Id);
	return ids;
}

wxString ExplainFailure(aegisub::ass::TargetFailure const& failure) {
	using namespace aegisub::ass;
	if (std::string_view(failure.what()) == "unmodeled_markup")
		return wxString::Format(_("%s may interpret markup or escaped braces differently. This operation requires plain text."), TargetName(failure.target));
	auto value = [&](std::optional<double> number) { return number ? FieldValue(failure.field, *number) : _("unavailable"); };
	return wxString::Format(_("%s could not verify %s. Original %s, candidate %s. Check the style, duration and effect."),
							TargetName(failure.target), failure.field ? FieldLabel(failure.field, false) : _("the event context"), value(failure.original), value(failure.candidate));
}

wxString DescribeChange(int row, aegisub::ass::EventSnapshot const& saved, aegisub::ass::EventSnapshot const& live) {
	using namespace aegisub::ass;
	auto const& a = saved.context;
	auto const& b = live.context;
	auto changed = [&](wxString const& name, wxString const& before, wxString const& now) {
		return wxString::Format(_("Line %d, %s. %s changed. Preview value %s, current value %s. Open a new preview."),
								row + 1, TargetName(a.target), name, before, now);
	};
	auto number = [&](wxString const& name, std::optional<double> before, std::optional<double> now, Fields key = 0) {
		return changed(name, before ? FieldValue(key, *before) : _("unavailable"), now ? FieldValue(key, *now) : _("unavailable"));
	};
	if (saved.style != live.style) return changed(_("Style"), to_wx(saved.style), to_wx(live.style));
	if (a.event.family != b.event.family) return changed(_("Font"), to_wx(a.event.family), to_wx(b.event.family));
	if (a.event.border_style != b.event.border_style) return number(wxS("BorderStyle"), a.event.border_style, b.event.border_style);
	for (Fields key = 1; key <= field::Alignment; key <<= 1) {
		if (key == field::Position) continue;
		auto before = a.event.Number(key), now = b.event.Number(key);
		if (before != now) return number(FieldLabel(key, false), before, now, key);
	}
	if (saved.event_style != live.event_style) return number(_("Style index"), saved.event_style, live.event_style);
	if (saved.start != live.start) return number(_("Start time"), saved.start, live.start);
	if (a.duration_ms != b.duration_ms) return number(_("Duration"), a.duration_ms, b.duration_ms);
	if (a.effect != b.effect) return changed(_("Effect"), to_wx(a.effect), to_wx(b.effect));
	if (a.wrap != b.wrap) return number(wxS("WrapStyle"), a.wrap, b.wrap);
	if (a.scaled_border_and_shadow != b.scaled_border_and_shadow)
		return changed(wxS("ScaledBorderAndShadow"), to_wx(a.scaled_border_and_shadow), to_wx(b.scaled_border_and_shadow));
	if (a.play_width != b.play_width) return number(wxS("PlayResX"), a.play_width, b.play_width);
	if (a.play_height != b.play_height) return number(wxS("PlayResY"), a.play_height, b.play_height);
	if (a.layout_width != b.layout_width) return number(wxS("LayoutResX"), a.layout_width, b.layout_width);
	if (a.layout_height != b.layout_height) return number(wxS("LayoutResY"), a.layout_height, b.layout_height);
	return wxString::Format(_("Line %d, %s. The event context changed. Open a new preview."), row + 1, TargetName(a.target));
}

void FocusCancelOnOpen(wxDialog& dialog) {
	auto *cancel = static_cast<wxButton *>(dialog.FindWindow(wxID_CANCEL));
	cancel->SetDefault();
	// A focused OK button handles Enter even when Cancel is the default.
	dialog.Bind(wxEVT_INIT_DIALOG, [cancel](wxInitDialogEvent& event) {
		cancel->SetFocus();
		event.Skip();
	});
}

bool ShowPreview(wxWindow *parent, wxString const& label, wxString const& message, int buttons) {
	wxDialog dialog(parent, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto layout = new wxBoxSizer(wxVERTICAL);
	auto text = new wxTextCtrl(&dialog, wxID_ANY, message, wxDefaultPosition, dialog.FromDIP(wxSize(560, 300)),
							   wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
	layout->Add(text, 1, wxEXPAND | wxALL, dialog.FromDIP(8));
	layout->Add(dialog.CreateSeparatedButtonSizer(buttons), 0, wxEXPAND | wxALL, dialog.FromDIP(8));
	dialog.SetSizerAndFit(layout);
	if ((buttons & wxCANCEL) != 0) {
		FocusCancelOnOpen(dialog);
	}
	return dialog.ShowModal() == wxID_OK;
}

wxString BorderSummary(aegisub::ass::Snapshot const& tree, aegisub::ass::Run const& run) {
	auto axis = [&](aegisub::ass::Property const& property) {
		return wxString::Format(_("%s from %s"), to_wx(aegisub::ass::FormatValue("bord", *property.number).value()),
								to_wx(std::string(tree->Slice(tree->Tags().at(*property.source).span))));
	};
	return wxString::Format(wxS("X = %s, Y = %s"), axis(run.x), axis(run.y));
}
}

aegisub::ass::LineVersion AssLanguageActions::EditVersion() const {
	auto state = view_state();
	return {.document = state.document, .revision = state.revision, .line = buffer_line, .context = language_epoch};
}

void AssLanguageActions::PublishCandidates(aegisub::ass::EditBatch const& batch, wxString const& label) {
	auto conflict = batch.Publish(*language_file, EditVersion(), aegisub::ass::SelectedLanguageTargets().Models(), SelectedIds(*language_selection), from_wx(label));
	if (!conflict) return;
	auto error = conflict->live ? DescribeChange(conflict->row, *conflict->saved, *conflict->live) : _("The selected subtitles changed. Open a new preview.");
	wxMessageBox(error, label, wxOK | wxICON_WARNING, &editor);
}

void AssLanguageActions::AddOutputPreview(wxMenu& menu) {
	using namespace aegisub::ass;
	if (language.empty() || !language_selection || language_selection->GetSelectedSet().size() != 1 || language.front().tree->Tags().empty()) return;
	auto valid = LanguageActionGuard(false);
	if (!valid() || !language_selection->GetSelectedSet().contains(language_selection->GetActiveLine()) || language_selection->GetActiveLine()->Comment) return;
	auto const& first = language.front().tree->Tags().front();
	auto name = language.front().tree->Slice(first.name);
	if (name != "bord" && name != "xbord" && name != "ybord" && name != "blur" && name != "c" && name != "1c") return;
	auto label = _("Compare optimized output copies");
	auto item = menu.Append(wxID_ANY, label + wxS("..."));
	menu.Bind(wxEVT_MENU, [this, valid = ReportExpired(valid), label](wxCommandEvent&) {
		if (!valid()) return;
		auto row = language_selection->GetActiveLine();
		if (row->Comment) return;
		auto source = language.front().tree;
		auto events = InspectTargets(*language_file, *row, source, SelectedLanguageTargets().Models());
		auto state = view_state();
		OutputGrant grant{.version = {.document = state.document, .revision = state.revision, .line = row->Id, .context = language_epoch},
			.source = source, .allowed = source->Blocks().front().span, .targets = TargetContexts(events)};
		std::vector<OutputCandidate> copies;
		try {
			copies = PreviewOutput(grant, grant.version, source, {});
		}
		catch (TargetFailure const& failure) {
			wxMessageBox(ExplainFailure(failure), label, wxOK | wxICON_INFORMATION, &editor);
			return;
		}
		catch (std::invalid_argument const&) {
			wxMessageBox(_("Cannot verify this line. Use one static leading block with decimal \\bord, \\xbord, \\ybord, \\blur or six-digit \\c and \\1c colors, one text run, a resolved style, positive duration and no effect."), label, wxOK | wxICON_INFORMATION, &editor);
			return;
		}
		// The first minimum keeps the editability ordering for equal byte counts.
		auto smallest = std::ranges::min_element(copies, {}, [](auto const& copy) { return copy.tree->Source().size(); });
		auto message = wxString::Format(_("Read-only comparison for %s. Static values and text were checked against each original. Pixels and playback cost were not measured. Select text to copy it."), TargetNames(language));
		auto append = [&](wxString const& title, Snapshot const& tree) {
			message += wxString::Format(_("\n\n%s (%zu UTF-8 bytes)\n%s"), title, tree->Source().size(), to_wx(tree->Source()));
		};
		append(_("Original"), source);
		append(_("Editability first"), copies.front().tree);
		append(_("Smallest verified copy"), smallest->tree);
		ShowPreview(&editor, label, message, wxOK); }, item->GetId());
}

namespace {
using namespace aegisub::ass;
wxString OutputState(OutputStatus status) {
	switch (status) {
		case OutputStatus::Merged: return _("Merged");
		case OutputStatus::Changed: return _("Changed");
		case OutputStatus::Unchanged: return _("Unchanged");
		case OutputStatus::Comment: return _("Skipped comment");
		case OutputStatus::Effect: return _("Skipped effect");
		case OutputStatus::Animation: return _("Skipped animation");
		case OutputStatus::Karaoke: return _("Skipped karaoke");
		case OutputStatus::Drawing: return _("Skipped drawing");
		case OutputStatus::Unsupported: return _("Unverified");
	}
	throw std::logic_error("unknown output status");
}

class OutputList final : public wxListCtrl {
	std::span<OutputRow const> rows;
public:
	explicit OutputList(wxWindow *parent)
	: wxListCtrl(parent, wxID_ANY, wxDefaultPosition, parent->FromDIP(wxSize(800, 225)), wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_VIRTUAL) {
		AppendColumn(_("Line number"), wxLIST_FORMAT_LEFT, FromDIP(90));
		AppendColumn(_("Status"), wxLIST_FORMAT_LEFT, FromDIP(145));
		AppendColumn(_("Original"), wxLIST_FORMAT_LEFT, FromDIP(265));
		AppendColumn(_("Candidate"), wxLIST_FORMAT_LEFT, FromDIP(265));
	}
	void SetRows(std::span<OutputRow const> value) {
		rows = value;
		SetItemCount(static_cast<long>(rows.size()));
		Refresh();
	}
	[[nodiscard]] wxString OnGetItemText(long item, long column) const override {
		if (item < 0 || static_cast<size_t>(item) >= rows.size()) return {};
		auto const& row = rows[item];
		if (column == 0) return wxString::Format(wxS("#%zu"), row.ordinal);
		if (column == 1) return OutputState(row.status);
		if (column == 2) return to_wx(row.before);
		if (row.status == OutputStatus::Merged) return wxString::Format(_("Merged into #%zu"), row.merged_into);
		return to_wx(row.after);
	}
};

wxString OutputDetails(OutputRow const& row, wxString const& targets, double budget) {
	auto reason = OutputState(row.status);
	if (row.status == OutputStatus::Merged) reason = wxString::Format(_("Merged into #%zu"), row.merged_into);
	if (row.status == OutputStatus::Unsupported)
		reason = row.failure ? ExplainFailure(*row.failure) : _("Cannot verify static values for all targets");
	if (row.end_ms != row.output_end_ms)
		reason += wxString::Format(_(" (%d-%d ms -> %d-%d ms)"), row.start_ms, row.end_ms, row.start_ms, row.output_end_ms);
	auto bytes = row.status == OutputStatus::Merged ? size_t{} : row.after.size();
	auto text = wxString::Format(_("#%zu %s  %s\n%zu candidates, %zu -> %zu bytes, blur error %g px, limit %g px\n%s"),
		row.ordinal, reason, targets, row.candidates, row.before.size(), bytes, row.error, budget, to_wx(row.before));
	if (row.before != row.after && row.status != OutputStatus::Merged) text += wxS("\n") + to_wx(row.after);
	return text;
}
}

void AssLanguageActions::AddOutputExport(wxMenu& menu) {
	using namespace aegisub::ass;
	if (!language_selection || !language_file || language_selection->GetSelectedSet().empty()) return;
	auto valid = LanguageActionGuard(false);
	if (!valid()) return;
	auto selection = [this] {
		std::vector<int> ids;
		for (auto& row : language_file->Events)
			if (language_selection->GetSelectedSet().contains(&row)) ids.push_back(row.Id);
		return ids;
	};
	auto label = _("Export optimized copy...");
	auto *item = menu.Append(wxID_ANY, label);
	menu.Bind(wxEVT_MENU, [this, valid = ReportExpired(valid), label, selection](wxCommandEvent&) {
		if (!valid()) return;
		auto version = EditVersion();
		auto ids = selection();
		auto targets = TargetNames(language);
		ExportSettings settings;
		for (auto const& model : language) settings.targets.push_back(model.target);
		std::optional<OutputExport> plan;
		wxDialog dialog(&editor, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
		auto *layout = new wxBoxSizer(wxVERTICAL);
		auto *details = new wxTextCtrl(&dialog, wxID_ANY, {}, wxDefaultPosition, dialog.FromDIP(wxSize(650, 115)), wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
		auto *choice = new wxChoice(&dialog, wxID_ANY);
		for (auto const& name : {_("Editability first"), _("Smallest verified copy"), _("Keep all tag sources"), _("Compact with a blur budget"), _("Reuse static values and merge isolated events")}) choice->Append(name);
		choice->SetSelection(0);
		auto *advanced = new wxStaticBoxSizer(wxHORIZONTAL, &dialog, _("Advanced"));
		auto *box = advanced->GetStaticBox();
		auto *budget = new wxTextCtrl(box, wxID_ANY, wxS("0"));
		budget->SetName(wxS("blur-budget"));
		advanced->Add(new wxStaticText(box, wxID_ANY, _("Maximum sum of absolute blur radius changes across text runs per line (pixels, per target)")), 1, wxALIGN_CENTER_VERTICAL);
		advanced->Add(budget);
		auto *summary = new wxStaticText(&dialog, wxID_ANY, {}, wxDefaultPosition, dialog.FromDIP(wxSize(760, 110)), wxST_NO_AUTORESIZE);
		auto *list = new OutputList(&dialog);
		int pad = dialog.FromDIP(6);
		layout->Add(choice, 0, wxEXPAND | wxALL, pad);
		layout->Add(advanced, 0, wxEXPAND | wxLEFT | wxRIGHT, pad);
		layout->Add(summary, 0, wxEXPAND | wxALL, pad);
		layout->Add(list, 2, wxEXPAND | wxLEFT | wxRIGHT, pad);
		layout->Add(details, 1, wxEXPAND | wxALL, pad);
		layout->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, pad);
		dialog.SetSizerAndFit(layout);
		auto *ok = dialog.FindWindow(wxID_OK);
		int reviewed = wxNOT_FOUND;
		wxString reviewed_budget;
		auto show = [&](long index) {
			if (plan && index >= 0 && static_cast<size_t>(index) < plan->Rows().size())
				details->ChangeValue(OutputDetails(plan->Rows()[index], targets, settings.budget.limit));
		};
		auto rebuild = [&] {
			ok->Disable();
			list->SetRows({});
			plan.reset();
			details->Clear();
			auto index = choice->GetSelection();
			budget->Enable(index == 3);
			if (!valid()) return summary->SetLabel(_("The selected subtitles changed. Open a new preview."));
			constexpr std::array presets{OutputPreset::Editable, OutputPreset::Compact, OutputPreset::PreserveSources, OutputPreset::Compact, OutputPreset::Consolidate};
			settings.preset = presets.at(index);
			settings.budget = {};
			if (index == 3) {
				settings.budget.metric = OutputMetric::TotalBlurPixels;
				if (!budget->GetValue().ToDouble(&settings.budget.limit) || !std::isfinite(settings.budget.limit) || settings.budget.limit < 0)
					return summary->SetLabel(_("Enter a finite non-negative blur budget."));
			}
			try {
				plan.emplace(*language_file, version, ids, settings);
			}
			catch (std::invalid_argument const&) {
				return summary->SetLabel(_("The selected subtitles changed. Open a new preview."));
			}
			std::map<OutputStatus, size_t> counts;
			size_t before = 0, after = 0;
			for (auto const& row : plan->Rows()) {
				++counts[row.status];
				before += row.before.size();
				if (row.status != OutputStatus::Merged) after += row.after.size();
			}
			auto message = wxString::Format(_("%s. Export all events to a new file. Only selected lines may change.\nSelected text (%zu lines)  %zu -> %zu UTF-8 bytes"), targets, ids.size(), before, after);
			message += wxS("\n");
			for (auto [status, count] : counts) message += wxString::Format(wxS("%s %zu   "), OutputState(status), count);
			if (settings.preset == OutputPreset::Consolidate) message += _("\nAllow repeated static values to be removed and isolated adjacent events to merge. This may reduce the event count.");
			summary->SetLabel(message);
			summary->Wrap(summary->GetClientSize().x);
			list->SetRows(plan->Rows());
			list->SetItemState(0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
			show(0);
			reviewed = index;
			reviewed_budget = budget->GetValue();
			ok->Enable();
		};
		list->Bind(wxEVT_LIST_ITEM_SELECTED, [&](wxListEvent& event) { show(event.GetIndex()); });
		choice->Bind(wxEVT_CHOICE, [&](wxCommandEvent&) { rebuild(); });
		budget->Bind(wxEVT_TEXT, [&](wxCommandEvent&) { rebuild(); });
		agi::signal::Connection changes = invalidated.Connect([&] {
			ok->Disable();
			summary->SetLabel(_("The selected subtitles changed. Open a new preview."));
		});
		FocusCancelOnOpen(dialog);
		try {
			rebuild();
			if (dialog.ShowModal() != wxID_OK || !valid() || !ok->IsEnabled() || !plan || reviewed != choice->GetSelection() || reviewed_budget != budget->GetValue()) return;
			auto title = _("Choose a new ASS file");
			auto filter = _("ASS subtitles (*.ass)|*.ass");
			agi::fs::path path;
			if (context) {
				path = context->RequestSaveFile({.title = from_wx(title), .default_extension = ".ass", .wildcard = from_wx(filter), .prompt_overwrite = false});
			}
			else {
				wxFileDialog output(&editor, title, {}, {}, filter, wxFD_SAVE);
				if (output.ShowModal() != wxID_OK) return;
				path = agi::fs::PathFromString(from_wx(output.GetPath()));
			}
			if (!path.empty() && valid()) plan->Publish(*language_file, EditVersion(), selection(), path);
		}
		catch (agi::Exception const& error) {
			wxMessageBox(to_wx(error.GetMessage()), label, wxOK | wxICON_ERROR, &editor);
		}
		catch (std::exception const& error) {
			wxMessageBox(wxString::Format(_("Could not export the ASS copy. Choose a new path and check that the script survives saving and reloading.\n%s"), to_wx(std::string(error.what()))), label, wxOK | wxICON_ERROR, &editor);
		} }, item->GetId());
}

void AssLanguageActions::AddSharedFontPreview(wxMenu& menu) {
	using namespace aegisub::ass;
	auto valid = LanguageActionGuard(true, true);
	auto label = _("Change shared style font");
	menu.AppendSeparator();
	auto item = menu.Append(wxID_ANY, label + wxS("..."));
	menu.Bind(wxEVT_MENU, [this, valid = ReportExpired(valid), label](wxCommandEvent&) {
		if (!valid()) return;
		wxTextEntryDialog input(&editor, _("Enter the font family for the active line's shared style. To override only selected lines, use Set final property with \\fn instead."), label);
		if (input.ShowModal() != wxID_OK || !valid()) return;
		std::optional<FontEdit> plan;
		try {
			plan.emplace(*language_file, EditVersion(), SelectedLanguageTargets().Models(), SelectedIds(*language_selection), from_wx(input.GetValue()));
		}
		catch (std::invalid_argument const& error) {
			auto reason = std::string_view(error.what());
			auto warning = reason == "invalid_family" ? _("The style cannot preserve this font name exactly.")
				: reason == "redirected_style" ? _("This font would redirect style references. Use a line override instead.")
				: _("Check the font name and style references. All targets must resolve the same style and all resets must be known.");
			wxMessageBox(warning, label, wxOK | wxICON_WARNING, &editor);
			return;
		}
		auto const& original = plan->Original();
		auto const& font = plan->Proposed().font;
		if (original.font == font) return;
		auto message = wxString::Format(_("Style %s, font %s to %s. Dialogue bytes and all other style fields are protected."),
			to_wx(original.name), to_wx(original.font), to_wx(font));
		bool authorized = true;
		for (size_t i = 0; i < language.size(); ++i) {
			message += wxS("\n\n") + TargetName(language[i].target);
			for (auto const& row : plan->References(i)) {
				message += wxString::Format(_("\nLine %d (%s) %s"), row.line, to_wx(row.style), to_wx(row.text));
				if (!row.resets.empty()) {
					auto view = TargetView(ParseDialogueText(row.text), language[i].target);
					for (auto const& tag : view->Tags())
						if (std::ranges::find(row.resets, tag.argument.start) != row.resets.end())
							message += wxS("  ") + SourceFragment(row.text, tag.span);
				}
				if (!plan->Includes(row)) {
					authorized = false;
					message += _(" (outside authorization)");
				}
			}
		}
		if (!authorized) {
			wxMessageBox(message + _("\n\nSelect every referenced dialogue or use a line override. Comment references prevent shared edits."), label, wxOK | wxICON_INFORMATION, &editor);
			return;
		}
		if (!ShowPreview(&editor, label, message, wxOK | wxCANCEL) || !valid()) return;
		if (!plan->Publish(*language_file, EditVersion(), SelectedLanguageTargets().Models(), SelectedIds(*language_selection), from_wx(label)))
			wxMessageBox(_("The shared style or its references changed. Open a new preview."), label, wxOK | wxICON_WARNING, &editor); }, item->GetId());
}

void AssLanguageActions::AddTransformPreview(wxMenu& menu) {
	using namespace aegisub::ass;
	if (!language_selection || editor.GetReadOnly() || editor.GetCurrentPos() < 0 || editor.GetSelectionStart() != editor.GetSelectionEnd()) return;
	auto tree = language.front().tree;
	auto pos = static_cast<size_t>(editor.GetCurrentPos());
	if (std::ranges::none_of(tree->Tags(), [&](Tag const& tag) {
			return tree->Slice(tag.name) == "t" && pos >= tag.span.start && pos < tag.span.End();
		})) return;
	auto valid = LanguageActionGuard(true);
	if (!valid()) return;
	auto label = _("Edit blur transform");
	menu.AppendSeparator();
	auto item = menu.Append(wxID_ANY, label + wxS("..."));
	menu.Bind(wxEVT_MENU, [this, tree, valid = ReportExpired(valid), label](wxCommandEvent&) {
		if (!valid()) return;
		wxTextEntryDialog input(&editor, _("Enter start ms, end ms, acceleration and final blur, e.g. 200,1000,2,8."), label);
		if (input.ShowModal() != wxID_OK || !valid()) return;
		auto row = language_selection->GetActiveLine();
		EditBatch batch(EditVersion(), SelectedLanguageTargets().Models());
		Snapshot candidate;
		try {
			candidate = batch.BlurTransform(*language_file, *row, tree, from_wx(input.GetValue()));
		}
		catch (std::invalid_argument const&) {
			auto warning = wxString::Format(_("%s\n%s\nBlur may vary across the entire event. Only one explicit blur transform with increasing integer times inside the event can be edited. Nested or overlapping transforms require manual review."),
				TargetNames(language), to_wx(tree->Source()));
			wxMessageBox(warning, label, wxOK | wxICON_INFORMATION, &editor);
			return;
		}
		if (candidate->Source() == tree->Source()) return;
		auto message = wxString::Format(_("%s\nOriginal\n%s\nProposed text\n%s\nOnly blur may change, from 0 to %d ms. The endpoint persists after the window. Other properties are protected."),
			TargetNames(language), to_wx(tree->Source()), to_wx(candidate->Source()), row->End.GetMillisecond() - row->Start.GetMillisecond());
		if (!ShowPreview(&editor, label, message, wxOK | wxCANCEL) || !valid()) return;
		PublishCandidates(batch, label); }, item->GetId());
}

void AssLanguageActions::AddPropertyPreviews(wxMenu& menu) {
	using namespace aegisub::ass;
	if (!language_selection || editor.GetReadOnly() || editor.GetSelectionStart() < 0) return;
	bool local = editor.GetSelectionStart() != editor.GetSelectionEnd();
	auto start = static_cast<size_t>(editor.GetSelectionStart());
	if (!local && std::ranges::none_of(language.front().runs, [&](Run const& run) {
			return start >= run.text.start && start <= run.text.End();
		})) return;
	auto valid = LanguageActionGuard(true, !local);
	if (!valid()) return;
	if (!local) AddSharedFontPreview(menu);
	auto label = local ? _("Set final property in selection") : _("Set final property on selected lines");
	menu.AppendSeparator();
	auto item = menu.Append(wxID_ANY, label + wxS("..."));
	menu.Bind(wxEVT_MENU, [this, valid = ReportExpired(valid), label, start, local](wxCommandEvent&) {
		if (!valid()) return;
		wxTextEntryDialog input(&editor, _("Enter one absolute ASS tag, e.g. \\1c&H0000FF&, \\alpha&H80&, \\blur2, \\xbord3, \\fs40 or \\i1."), label);
		if (input.ShowModal() != wxID_OK || !valid()) return;
		auto tag = from_wx(input.GetValue());
		auto command = std::string_view(tag);
		if (command.starts_with('\\')) command.remove_prefix(1);
		auto name = Recognize(command).name;
		auto def = Lookup(name);
		if (!def || !command.starts_with(name)) {
			wxMessageBox(_("Enter a supported absolute property."), label, wxOK | wxICON_WARNING, &editor);
			return;
		}
		EditBatch batch(EditVersion(), SelectedLanguageTargets().Models());
		auto message = _("Only the requested property changes. Other fields and text outside the range are protected. Layout and glyph shapes may change.");
		for (EventCapture capture(*language_file); auto *row : language_selection->GetSortedSelection()) {
			auto tree = row->Id == buffer_line ? language.front().tree : ParseDialogueText(row->Text.get());
			TextSpan all{.start = 0, .length = tree->Source().size()};
			auto text = local ? TextSpan{.start = start, .length = static_cast<size_t>(editor.GetSelectionEnd()) - start} : all;
			try {
				auto preview = batch.Property(capture, *row, tree, text, name, command.substr(name.size()));
				message += wxString::Format(_("\n\nLine %d\n%s\nProposed text\n%s"), row->Row + 1, to_wx(tree->Source()), to_wx(preview.candidate->Source()));
				for (auto const& before : preview.originals) {
					message += wxS("\n") + TargetName(before.target);
					if (std::ranges::find(preview.position_class_changes, before.target) != preview.position_class_changes.end()) {
						message += _("\nPlacement rules change for the entire line. Check positioning in the black bars.");
					}
					for (auto const& run : before.runs) {
						if (run.text.End() <= text.start || run.text.start >= text.End()) continue;
						for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
							if (!(def->writes & bit)) continue;
							auto const& p = run.At(bit);
							auto origin = p.source ? to_wx(std::string(tree->Slice(tree->Tags().at(*p.source).span))) : to_wx(row->Style.get());
							message += wxString::Format(_("\n%s (%s = %s from %s)"), to_wx(std::string(tree->Slice(run.text))), FieldLabel(bit, false),
								p.number ? FieldValue(bit, *p.number) : to_wx(run.font.family.get()), origin);
						}
					}
				}
			}
			catch (TargetFailure const& failure) {
				wxMessageBox(wxString::Format(_("Line %d. %s No lines were changed."), row->Row + 1, ExplainFailure(failure)), label, wxOK | wxICON_WARNING, &editor);
				return;
			}
			catch (std::invalid_argument const&) {
				wxMessageBox(wxString::Format(_("Line %d cannot be verified. Check the absolute value, selection boundaries and static tags."), row->Row + 1), label, wxOK | wxICON_WARNING, &editor);
				return;
			}
		}
		if (!batch.Changed()) return;
		if (!valid() || !ShowPreview(&editor, label, message, wxOK | wxCANCEL) || !valid()) return;
		PublishCandidates(batch, label); }, item->GetId());
}

void AssLanguageActions::AddBorderPreviews(wxMenu& menu) {
	using namespace aegisub::ass;
	if (language.empty() || !language_selection || editor.GetReadOnly() || editor.GetCurrentPos() < 0) return;
	auto const& tags = language.front().tree->Tags();
	auto caret = static_cast<size_t>(editor.GetCurrentPos());
	if (std::ranges::none_of(tags, [&](Tag const& tag) {
			auto name = language.front().tree->Slice(tag.name);
			return (name == "bord" || name == "xbord") && caret >= tag.span.start && caret < tag.span.End();
		})) return;
	auto valid = LanguageActionGuard(true, true);
	if (!valid()) return;
	menu.AppendSeparator();
	auto add = [&](wxString const& label, BorderIntent intent) {
		auto item = menu.Append(wxID_ANY, label + wxS("..."));
		menu.Bind(wxEVT_MENU, [this, valid = ReportExpired(valid), label, intent](wxCommandEvent&) {
			if (!valid()) return;
			if (!agi::util::strings::iequals(language_file->GetScriptInfo("ScaledBorderAndShadow"), "yes")) {
				wxMessageBox(_("Border previews in script pixels require ScaledBorderAndShadow=yes. No lines were changed."), label, wxOK | wxICON_WARNING, &editor);
				return;
			}
			wxTextEntryDialog input(&editor, _("Enter a non-negative border width in script pixels for all selected lines."), label);
			if (input.ShowModal() != wxID_OK || !valid()) return;
			auto value = ParseValue("bord", from_wx(input.GetValue())).number;
			if (!value) {
				wxMessageBox(_("Expected a finite non-negative decimal number."), label, wxOK | wxICON_WARNING, &editor);
				return;
			}
			EditBatch batch(EditVersion(), SelectedLanguageTargets().Models());
			auto message = wxString::Format(_("Whole-line static borders for %s. Values were checked by reparsing for each target. Actual pixels have not been verified for these lines."), TargetNames(language));
			for (EventCapture capture(*language_file); auto *row : language_selection->GetSortedSelection()) {
				auto tree = row->Id == buffer_line ? language.front().tree : ParseDialogueText(row->Text.get());
				try {
					auto preview = batch.Border(capture, *row, tree, intent, *value);
					message += wxString::Format(_("\n\nLine %d\n%s\n%s\nProposed text\n%s\n%s"), row->Row + 1, to_wx(tree->Source()),
						BorderSummary(tree, preview.before), to_wx(preview.candidate->Source()), BorderSummary(preview.candidate, preview.after));
				}
				catch (TargetFailure const& failure) {
					wxMessageBox(wxString::Format(_("Line %d. %s No lines were changed."), row->Row + 1, ExplainFailure(failure)), label, wxOK | wxICON_WARNING, &editor);
					return;
				}
				catch (std::invalid_argument const&) {
					wxMessageBox(wxString::Format(_("Line %d cannot be verified. Each selected dialogue must have a single static \\bord followed by \\xbord, one text run, a resolved style and no effect. No lines were changed."), row->Row + 1), label, wxOK | wxICON_WARNING, &editor);
					return;
				}
			}
			if (!batch.Changed() || !valid()) return;
			if (!ShowPreview(&editor, label, message, wxOK | wxCANCEL) || !valid()) return;
			PublishCandidates(batch, label); }, item->GetId());
	};
	add(_("Change only the numeric value of \\bord"), BorderIntent::Source);
	add(_("Set horizontal and vertical borders"), BorderIntent::Both);
	add(_("Change only the horizontal border"), BorderIntent::Horizontal);
}

namespace {
wxString PositionReason(aegisub::ass::TargetFailure const& failure) {
	std::string_view code = failure.what();
	wxString reason;
	if (code == "unsupported_target" || code == "duplicate_target")
		reason = _("Select libass, VSFilter or both without other targets.");
	else if (code == "missing_style" || code == "incomplete_styles")
		reason = _("A complete style and a known alignment are required.");
	else if (code == "invalid_duration")
		reason = _("The event must have positive duration.");
	else if (code == "nonempty_effect")
		reason = _("The Effect field must be empty.");
	else if (code == "invalid_coordinates")
		reason = _("Both positions need two complete decimal coordinates.");
	else if (code == "position_count" || code == "unsupported_command")
		reason = _("Only two static positions and single-digit alignments are supported.");
	else if (code == "invalid_syntax" || code == "inexact_binding" || code == "mixed_block" || code == "other_diagnostics")
		reason = _("Check the override syntax and other diagnostics first.");
	else if (code == "stale_source")
		reason = _("The selected subtitles changed. Open a new preview.");
	else if (code == "unresolved_position")
		reason = _("The effective position could not be determined.");
	else if (code == "position_conflict")
		reason = _("The candidate failed the whole-line position check.");
	else
		return ExplainFailure(failure);
	return TargetName(failure.target) + wxS(" — ") + reason;
}
}

wxString AssLanguageActions::QuickFix(aegisub::ass::Diagnostic problem, std::function<bool()> current) {
	return PositionActions(std::move(problem), nullptr, std::move(current));
}

wxString AssLanguageActions::PositionActions(aegisub::ass::Diagnostic problem, wxMenu *menu, std::function<bool()> current) {
	using namespace aegisub::ass;
	auto reject = [&](wxString const& reason) {
		if (menu)
			menu->Append(wxID_ANY, reason)->Enable(false);
		return reason;
	};
	auto const span = problem.issue.span;
	if (problem.issue.code != "occupied_position" || !problem.issue.related)
		return reject(_("Only a second static position has a quick fix."));
	bool const checking = !current;
	if (checking) current = [] { return true; };
	if (!current() || !language_file || !language_selection || !view_state || language.empty() || buffer_line < 0 || std::ranges::find(diagnostics, problem) == diagnostics.end())
		return reject(_("The selected subtitles changed. Open a new preview."));
	auto active = language_selection->GetActiveLine();
	if (!active || active->Comment || active->Id != buffer_line || language_selection->GetSelectedSet().size() != 1)
		return reject(_("Select just the active dialogue line first."));
	auto start = static_cast<size_t>(editor.GetSelectionStart()), end = static_cast<size_t>(editor.GetSelectionEnd());
	if (editor.GetSelections() != 1 || (start == end ? start < span.start || start >= span.End() : start != span.start || end != span.End()))
		return reject(_("Place the caret inside the second position or select that whole command."));
	auto targets = SelectedLanguageTargets().Models();
	auto valid = [this, guard = LanguageActionGuard(true), current = std::move(current), targets, problem] {
		return guard() && current() && editor.GetSelections() == 1 && !language_selection->GetActiveLine()->Comment && targets == SelectedLanguageTargets().Models() && std::ranges::find(diagnostics, problem) != diagnostics.end();
	};
	if (!valid()) return reject(_("Finish editing and composition in a writable dialogue line first."));
	auto tree = language.front().tree;
	std::optional<PositionEdits> preview;
	try {
		preview = EditBatch::Positions(*language_file, *active, tree, span.start, EditVersion(), targets, PositionRefusal::Explain);
	}
	catch (TargetFailure const& failure) {
		return reject(PositionReason(failure));
	}
	catch (std::invalid_argument const& error) {
		std::string_view code = error.what();
		if (code == "missing_target") return reject(_("Select at least one analysis target."));
		if (code != "stale_source" && code != "empty_scope") throw;
		return reject(_("The selected subtitles changed. Open a new preview."));
	}
	if (!preview || preview->ignored != span || preview->effective != *problem.issue.related)
		return reject(_("The selected subtitles changed. Open a new preview."));
	if (checking) return {};
	auto options = std::array{_("Remove ignored position and keep current anchor"), _("Use the second position for the whole line")};
	auto open = [this, valid = ReportExpired(valid), tree, options, edits = std::move(*preview), consumed = false](int intent) mutable {
		if (consumed || !valid()) return;
		consumed = true;
		wxDialog dialog(&editor, wxID_ANY, _("Review whole-line position"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
		auto layout = new wxBoxSizer(wxVERTICAL);
		auto text = new wxTextCtrl(&dialog, wxID_ANY, {}, wxDefaultPosition, dialog.FromDIP(wxSize(590, 250)), wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2);
		auto choice = new wxChoice(&dialog, wxID_ANY, wxDefaultPosition, wxDefaultSize, 2, options.data());
		choice->SetSelection(intent);
		layout->Add(choice, 0, wxEXPAND | wxALL, dialog.FromDIP(8));
		layout->Add(text, 1, wxEXPAND | wxALL, dialog.FromDIP(8));
		auto compare = compare_video ? compare_video(dialog, *layout, edits.ignored.start) : VideoComparison{};
		layout->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, dialog.FromDIP(8));
		auto ok = dialog.FindWindow(wxID_OK);
		int reviewed = wxNOT_FOUND;
		auto update = [&] {
			auto selected = choice->GetSelection();
			if (!valid() || selected == wxNOT_FOUND) return;
			bool adopt = selected == 1;
			auto const& candidate = (adopt ? edits.adopt : edits.keep).Text(0);
			auto from = edits.effective, to = adopt ? edits.ignored : from;
			auto message = wxString::Format(_("Whole-line position for %s. Anchor changes from %s to %s. Alignment is preserved. A frame sample only describes its renderer and time."), TargetNames(language), to_wx(std::string(tree->Slice(from))), to_wx(std::string(tree->Slice(to))));
			message += wxString::Format(_("\nOriginal  %s\nCandidate  %s"), to_wx(tree->Source()), to_wx(candidate));
			auto row = language_selection->GetActiveLine();
			auto next = ParseDialogueText(candidate);
			EventCapture capture(*language_file);
			for (auto const& model : language) {
				auto after = capture.Capture(*row, next, model.target).At({});
				std::string affected;
				for (auto const& run : after.runs) affected += after.tree->Slice(run.text);
				message += wxString::Format(_("\n%s   (%.12g, %.12g) to (%.12g, %.12g)   alignment %.0f\n%s   [%d, %d) ms"), TargetName(model.target), model.position.value().x, model.position->y, after.position.value().x, after.position->y, after.alignment.number.value(), to_wx(affected), row->Start.GetMillisecond(), row->End.GetMillisecond());
				for (auto const& issue : after.issues) message += wxS("\n") + Explain(issue);
			}
			text->ChangeValue(message);
			if (compare) compare(capture, next);
			reviewed = selected;
		};
		choice->Bind(wxEVT_CHOICE, [&](wxCommandEvent&) { update(); });
		auto invalidate = [&] {
			if (!ok->IsEnabled()) return;
			ok->Disable();
			choice->Disable();
			text->ChangeValue(_("The selected subtitles changed. Open a new preview."));
		};
		agi::signal::Connection changes = invalidated.Connect(invalidate);
		agi::signal::Connection diagnostics_change = AddDiagnosticsListener([&] { if (!valid()) invalidate(); });
		update();
		dialog.SetSizerAndFit(layout);
		FocusCancelOnOpen(dialog);
		if (dialog.ShowModal() != wxID_OK || !ok->IsEnabled() || !valid()) return;
		ok->Disable();
		if (reviewed == wxNOT_FOUND || reviewed != choice->GetSelection()) return;
		PublishCandidates(reviewed ? edits.adopt : edits.keep, options.at(reviewed));
	};
	if (!menu) {
		open(0);
		return {};
	}
	menu->AppendSeparator();
	for (int i : {0, 1}) {
		auto item = menu->Append(wxID_ANY, options[i] + wxS("..."));
		menu->Bind(wxEVT_MENU, [open, i](wxCommandEvent&) mutable { open(i); }, item->GetId());
	}
	return {};
}
