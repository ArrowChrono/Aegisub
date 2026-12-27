#include "dialogs.h"
#include "dialog_typesetting_assist.h"
#include "visual_guide_model.h"
#include <wx/tokenzr.h>
#include <map>
#include "ass_dialogue.h"
#include "ass_file.h"
#include "async_video_provider.h"
#include "auto4_base.h"
#include "compat.h"
#include "dialog_manager.h"
#include "frame_main.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "project.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "subtitle_grid_folding.h"
#include "text_selection_controller.h"
#include "typesetting/assist.h"
#include "typesetting/ink.h"
#include "utils.h"
#include "ui_dispatch.h"
#include "ass/style_match.h"
#include "ass/measure.h"
#include "video_controller.h"
#include <cmath>
#include <utility>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace {
using namespace aegisub::typesetting;
class DraftPanel : public wxDialog {
	std::vector<agi::signal::Connection> connections;
	int id;
	int64_t revision;
	uint64_t generation;
	uint64_t font_generation = aegisub::measure::AssMeasurementService::FontGeneration();
	std::optional<aegisub::ink::Environment> measured_env;
	int measured_version = 0;
	Draft draft;
	wxButton *original, *apply;
	wxCheckBox *live;
	bool held = false;
	[[nodiscard]] AssDialogue *Current() const {
		auto core = c->GetCore();
		auto line = core.selectionController->GetActiveLine();
		if (!line || line->Id != id || revision != core.subsController->GetDocumentRevision() || generation != core.subsController->GetDocumentGeneration() || font_generation != aegisub::measure::AssMeasurementService::FontGeneration()) return nullptr;
		if (measured_env && (!core.project->VideoProvider() || *measured_env != Environment() ||
			measured_version != aegisub::measure::AssMeasurementService::Describe(measured_env->backend).version)) return nullptr;
		return line;
	}
	void Clear() {
		apply->Disable();
		c->GetCore().videoController->SetSubtitlePreview(this, nullptr);
	}
	void Insert(AssFile& file, AssDialogue& line, AssDialogue& extra) {
		extra.Text = draft.extra;
		SubtitleGridFolding::StripMarkers(file, extra);
		file.Events.insert(std::next(file.iterator_to(line)), extra);
	}
	void Publish() {
		auto core = c->GetCore();
		auto line = Current();
		if (!line || !apply->IsEnabled() || !core.videoController->OwnsSubtitlePreview(this)) return Clear();
		auto& file = *core.ass;
		decltype(line->Text) text(draft.text);
		auto extra = draft.extra.empty() ? nullptr : std::make_unique<AssDialogue>(*line);
		auto label = from_wx(GetTitle());
		int commit = -1;
		apply->Disable();
		if (extra) Insert(file, *line, *extra);
		std::swap(line->Text, text);
		try {
			int type = file.PrepareCommit(AssFile::COMMIT_DIAG_FULL | (extra ? AssFile::COMMIT_DIAG_ADDREM : 0));
			file.PublishCommit({.message = label, .commit_id = &commit, .single_line = nullptr, .type = type, .changed_lines = {}});
		}
		catch (...) {
			if (core.subsController->GetDocumentRevision() == revision) {
				std::swap(line->Text, text);
				if (extra) {
					file.Events.erase(file.iterator_to(*extra));
					file.PrepareCommit(AssFile::COMMIT_DIAG_ADDREM);
				}
			}
			else
				extra.release();
			throw;
		}
		extra.release();
		Close();
	}

	protected:
	agi::Context *c;
	std::optional<Source> source;
	wxBoxSizer *body = new wxBoxSizer(wxVERTICAL);
	wxStaticText *status;
	bool ready = false;
	agi::ui::Lifetime measurement;
	[[nodiscard]] aegisub::ink::Environment Environment() const {
		auto core = c->GetCore();
		auto *video = core.project->VideoProvider();
		return MeasurementEnvironment(*core.ass, {.width = video->GetWidth(), .height = video->GetHeight()});
	}
	void StartMeasurement(std::function<std::function<void()>(aegisub::ink::Environment const&)> compute) {
		measured_env = Environment();
		measured_version = aegisub::measure::AssMeasurementService::Describe(measured_env->backend).version;
		measurement = agi::ui::MakeLifetime();
		apply->Disable();
		status->SetLabel(_("Measuring..."));
		agi::dispatch::Background().Async([this, lifetime = agi::ui::WeakLifetime(measurement), env = *measured_env, compute = std::move(compute)] {
			if (lifetime.expired()) return;
			std::string error;
			std::function<void()> update;
			try {
				update = compute(env);
			}
			catch (std::exception const& e) {
				error = e.what();
			}
			agi::ui::MainAsyncIfAlive(lifetime, [this, update, error] {
				if (!ready || IsBeingDeleted()) return;
				if (!Current()) return RefreshDraft();
				if (update) update();
				RefreshDraft();
				if (!error.empty()) {
					status->SetLabelText(to_wx(error));
					status->Wrap(FromDIP(345));
				}
			});
		});
	}
	virtual Draft Compute() = 0;
	virtual void InvalidateOutput() {}
	void RefreshDraft(bool force = false) {
		measurement.reset();
		if (!ready || held) return;
		auto core = c->GetCore();
		auto line = Current();
		apply->Disable();
		try {
			draft = Compute();
			if (!line && source) throw std::invalid_argument(from_wx(_("The target changed. Reopen the panel.")));
			if (!line || !source || (!live->IsChecked() && !force)) {
				Clear();
				status->SetLabel(!source ? _("Copy only. Select a static single line to apply.") : _("Click Preview to update."));
				return;
			}
			bool shown;
			if (draft.extra.empty()) {
				if (split_preview) Clear();
				shown = core.videoController->PreviewLineText(this, *line, draft.text);
			}
			else {
				auto copy = std::make_unique<AssFile>(*core.ass);
				auto row = std::next(copy->Events.begin(), line->Row);
				row->Text = draft.text;
				auto extra = std::make_unique<AssDialogue>(*row);
				Insert(*copy, *row, *extra);
				extra.release();
				int i = 0;
				for (auto& item : copy->Events) item.Row = i++;
				shown = core.videoController->SetSubtitlePreview(this, std::move(copy));
			}
			split_preview = !draft.extra.empty();
			if (!shown) throw std::invalid_argument(from_wx(_("Another tool is previewing subtitles.")));
			status->SetLabel(wxString::Format(wxS("#%d"), line->Row + 1));
			apply->Enable(draft.text != line->Text.get() || split_preview);
		}
		catch (std::exception const& e) {
			Clear();
			status->SetLabelText(to_wx(e.what()));
			status->Wrap(FromDIP(345));
		}
		Layout();
	}
	bool split_preview = false;
	explicit DraftPanel(agi::Context *context, wxString const& title, bool copy_only_allowed = false) : wxDialog(context->GetUI().parent, wxID_ANY, title), c(context) {
		SetSizer(body);
		auto core = c->GetCore();
		auto line = core.selectionController->GetActiveLine();
		id = line ? line->Id : -1;
		revision = core.subsController->GetDocumentRevision();
		generation = core.subsController->GetDocumentGeneration();
		if (line) {
			try {
				source.emplace(*core.ass, *line);
			}
			catch (std::invalid_argument const&) {
				if (!copy_only_allowed) throw;
			}
		}
	}
	void Finish() {
		status = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, FromDIP(wxSize(350, 42)), wxST_NO_AUTORESIZE);
		body->Add(status, 0, wxALL, 5);
		auto row = new wxBoxSizer(wxHORIZONTAL);
		live = new wxCheckBox(this, wxID_ANY, _("Live preview"));
		live->SetValue(true);
		row->Add(live, 0, wxALIGN_CENTER_VERTICAL);
		original = new wxButton(this, wxID_ANY, _("Hold original"));
		row->Add(original, 0, wxLEFT, 5);
		auto preview = new wxButton(this, wxID_ANY, _("Preview"));
		row->Add(preview, 0, wxLEFT, 5);
		body->Add(row, 0, wxALL, 5);
		auto buttons = new wxBoxSizer(wxHORIZONTAL);
		apply = new wxButton(this, wxID_APPLY);
		buttons->Add(apply);
		buttons->Add(new wxButton(this, wxID_CANCEL), 0, wxLEFT, 5);
		body->Add(buttons, 0, wxALL | wxALIGN_RIGHT, 5);
		original->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) {
			held = true;
			original->CaptureMouse();
			Clear();
		});
		auto restore = [this](auto&) {
			if (!held) return;
			held = false;
			if (original->HasCapture()) original->ReleaseMouse();
			RefreshDraft(true);
		};
		original->Bind(wxEVT_LEFT_UP, restore);
		original->Bind(wxEVT_MOUSE_CAPTURE_LOST, restore);
		apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Publish(); });
		preview->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { RefreshDraft(true); });
		Bind(wxEVT_TEXT, [this](wxCommandEvent& event) {
			RefreshDraft();
			event.Skip();
		});
		Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { RefreshDraft(); });
		auto core = c->GetCore();
		auto invalidate = [this] {
			measurement.reset();
			Clear();
			ready = false;
			InvalidateOutput();
			status->SetLabel(_("The target changed. Reopen the panel."));
		};
		connections.emplace_back(core.ass->AddCommitListener([invalidate](int, AssDialogue const *) { invalidate(); }));
		connections.emplace_back(core.selectionController->AddActiveLineListener([this, invalidate](AssDialogue *line) {
			if (!line || line->Id != id) invalidate();
		}));
		connections.emplace_back(core.videoController->AddLayoutPreviewInvalidatedListener(invalidate));
		connections.emplace_back(core.project->AddVideoProviderListener([invalidate](AsyncVideoProvider *) { invalidate(); }));
		Fit();
		if (auto frame = c->GetUI().frame)
			Move(wxRect(GetSize()).CentreIn(frame->GetScreenRect()).GetPosition());
		else
			CentreOnParent();
		ready = true;
		RefreshDraft();
	}
	static double Read(wxTextCtrl *field, double min = -100000, double max = 100000) {
		double n = 0;
		if (!field->GetValue().ToCDouble(&n) || !(n >= min && n <= max)) throw std::invalid_argument(from_wx(_("Invalid numeric value.")));
		return n;
	}

	public:
	[[nodiscard]] bool Reusable() const {
		return ready && (id == -1 ? !c->GetCore().selectionController->GetActiveLine() : Current() != nullptr);
	}
	void Dismiss() {
		ready = false;
		Clear();
		Close();
	}
	~DraftPanel() override {
		connections.clear();
		c->GetCore().videoController->SetSubtitlePreview(this, nullptr);
#if defined(__WXMSW__) && wxUSE_ACCESSIBILITY
		for (auto child : GetChildren())
			if (auto box = wxDynamicCast(child, wxCheckBox)) box->SetAccessible(nullptr);
#endif
	}
};
class GlyphPanel final : public DraftPanel {
	size_t start, end;
	wxTextCtrl *font, *size, *sx, *sy, *dx, *dy;
	wxCheckBox *split;
	Draft Compute() override {
		bool separate = split->IsChecked();
		dx->Enable(separate);
		dy->Enable(separate);
		return source->Replace({.start = start, .end = end, .font = from_wx(font->GetValue()), .size = Read(size, .01, 10000), .sx = Read(sx, .01, 10000), .sy = Read(sy, .01, 10000), .split = separate, .dx = separate ? Read(dx) : 0, .dy = separate ? Read(dy) : 0}, Automation4::CalculateTextExtents);
	}

	public:
	[[nodiscard]] bool Reusable() const {
		auto const& selection = c->GetCore().textSelectionController;
		return DraftPanel::Reusable() && std::cmp_equal(start, selection->GetSelectionStart()) && std::cmp_equal(end, selection->GetSelectionEnd());
	}
	explicit GlyphPanel(agi::Context *context) : DraftPanel(context, _("Replace Selected Glyphs")) {
		auto core = c->GetCore();
		start = core.textSelectionController->GetSelectionStart();
		end = core.textSelectionController->GetSelectionEnd();
		auto& style = source->style;
		auto const& text = core.selectionController->GetActiveLine()->Text.get();
		(void)source->CountSelection(start, end);
		auto sample = new wxStaticText(this, wxID_ANY, wxEmptyString);
		sample->SetLabelText(to_wx(text.substr(start, end - start)).Left(24) + wxS("  ·  ") + to_wx(style.font));
		body->Add(sample, 0, wxALL, 6);
		split = new wxCheckBox(this, wxID_ANY, _("Place replacement on a separate line"));
		body->Add(split, 0, wxALL, 6);
		auto grid = new wxFlexGridSizer(2, 4, 8);
		grid->AddGrowableCol(1);
		auto add = [&](wxString const& name, std::string const& value) {
			grid->Add(new wxStaticText(this, wxID_ANY, name), 0, wxALIGN_CENTER_VERTICAL);
			auto input = new wxTextCtrl(this, wxID_ANY, to_wx(value));
			grid->Add(input, 1, wxEXPAND);
			return input;
		};
		font = add(_("Replacement font"), style.font);
		size = add(_("Font size"), Number(style.fontsize));
		sx = add(wxS("\\fscx"), Number(style.scalex));
		sy = add(wxS("\\fscy"), Number(style.scaley));
		dx = add(_("Horizontal offset"), "0");
		dy = add(_("Vertical offset"), "0");
		body->Add(grid, 0, wxALL | wxEXPAND, 6);
		auto match = new wxButton(this, wxID_ANY, _("Match ink height"));
		body->Add(match, 0, wxALL, 5);
		auto prefix = text.size() - source->plain.size();
		match->Enable(start >= prefix && end - start < source->plain.size());
		match->Bind(wxEVT_BUTTON, [this, prefix](wxCommandEvent&) {
			if (!ready || start < prefix) return;
			auto from = aegisub::ass::PlainMatchSamples(std::string(source->plain).erase(start - prefix, end - start));
			auto to = aegisub::ass::PlainMatchSamples(source->plain.substr(start - prefix, end - start));
			auto target = source->style;
			target.font = from_wx(font->GetValue());
			if (!sy->GetValue().ToCDouble(&target.scaley) || !(target.scaley > 0 && target.scaley <= 10000)) return;
			StartMeasurement([this, reference = source->style, target, from, to, failure = from_wx(_("Unable to measure the replacement position."))](auto const& env) {
				auto fit = aegisub::ink::Meter(env).Solve(reference, target, from, to, 1);
				if (!fit.accepted) throw std::invalid_argument(failure);
				return [this, value = Number(fit.size)] { size->ChangeValue(to_wx(value)); };
			});
		});
		Finish();
	}
};
class ScreenPanel final : public DraftPanel {
	struct Field {
		wxCheckBox *check;
		wxTextCtrl *input;
	};
	std::map<std::string, Field> fields;
	wxButton *copy;
	wxStaticText *dimensions;
	std::string tags;
	void InvalidateOutput() override { copy->Disable(); }
	void Set(std::string const& key, std::string const& value, bool enabled = true) {
		auto& f = fields.at(key);
		f.input->ChangeValue(to_wx(value));
		f.check->SetValue(enabled);
	}
	Draft Compute() override {
		copy->Disable();
		tags.clear();
		for (auto const& [name, f] : fields) {
			if (!f.check->IsChecked()) continue;
			auto value = from_wx(f.input->GetValue());
			if (name == "pos" || name == "move") {
				wxStringTokenizer parts(f.input->GetValue(), wxS(","), wxTOKEN_RET_EMPTY_ALL);
				if (parts.CountTokens() != (name == "pos" ? 2 : 4)) throw std::invalid_argument(from_wx(_("Invalid coordinates.")));
				value = "(";
				while (parts.HasMoreTokens()) {
					double n = 0;
					if (!parts.GetNextToken().ToCDouble(&n) || !(std::abs(n) <= 100000)) throw std::invalid_argument(from_wx(_("Invalid coordinates.")));
					if (value.size() > 1) value += ",";
					value += Number(n);
				}
				value += ")";
			}
			else if (name == "1c" || name == "3c") {
				if (value.size() != 9 || !value.starts_with("&H") || !value.ends_with('&') || value.substr(2, 6).find_first_not_of("abcdefABCDEF0123456789") != value.npos) throw std::invalid_argument(from_wx(_("Use &HBBGGRR& for colors.")));
			}
			else {
				double n = Read(f.input);
				if ((name == "an" && (n < 1 || n > 9 || n != std::floor(n))) || ((name == "fs" || name == "fscx" || name == "fscy") && !(n > 0 && n <= 10000)) || ((name == "bord" || name == "blur") && !(n >= 0 && n <= 1000))) throw std::invalid_argument(from_wx(_("Invalid numeric value.")));
				value = Number(n);
			}
			tags += '\\';
			tags += name;
			tags += value;
		}
		if (tags.empty()) throw std::invalid_argument(from_wx(_("Select at least one field.")));
		copy->Enable();
		return source ? source->Edit(tags) : Draft{};
	}

	public:
	explicit ScreenPanel(agi::Context *context) : DraftPanel(context, _("Match screen text"), true) {
		dimensions = new wxStaticText(this, wxID_ANY, wxEmptyString);
		body->Add(dimensions, 0, wxALL, 5);
		auto grid = new wxFlexGridSizer(4, 3, 5);
		grid->AddGrowableCol(1);
		grid->AddGrowableCol(3);
		for (auto key : {"an", "pos", "fs", "move", "fscx", "fscy", "frz", "frx", "fry", "fax", "fay", "bord", "1c", "3c", "blur"}) {
			auto check = new wxCheckBox(this, wxID_ANY, wxS("\\") + to_wx(key));
			auto input = new wxTextCtrl(this, wxID_ANY, wxS("0"), wxDefaultPosition, FromDIP(wxSize(120, -1)));
			fields.emplace(key, Field{.check = check, .input = input});
			grid->Add(check, 0, wxALIGN_CENTER_VERTICAL);
			grid->Add(input, 0, wxEXPAND);
		}
		for (auto name : {"pos", "move"}) fields.at(name).check->Bind(wxEVT_CHECKBOX, [this, name](wxCommandEvent& event) {
			if (event.IsChecked()) fields.at(std::string_view(name) == "pos" ? "move" : "pos").check->SetValue(false);
			event.Skip();
		});
		body->Add(grid, 0, wxALL | wxEXPAND, 6);
		auto style = source ? source->style : AssStyle{};
		Set("an", "5", false);
		Set("fs", Number(style.fontsize), false);
		Set("fscx", Number(style.scalex), false);
		Set("fscy", Number(style.scaley), false);
		Set("bord", Number(style.outline_w), false);
		Set("1c", style.primary.GetAssOverrideFormatted(), false);
		Set("3c", style.outline.GetAssOverrideFormatted(), false);
		copy = new wxButton(this, wxID_ANY, _("Copy tags"));
		body->Add(copy, 0, wxALL, 5);
		copy->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetClipboard("{" + tags + "}"); });
		Finish();
	}
	void Measure(VisualGuide const& guide, bool rectangle) {
		auto m = CalculateVisualGuideMetrics(guide);
		auto w = std::abs(m.delta_x), h = std::abs(m.delta_y);
		auto x = (guide.first.x + guide.second.x) / 2, y = (guide.first.y + guide.second.y) / 2;
		auto pair = [](double a, double b) { return Number(a) + "," + Number(b); };
		dimensions->SetLabelText(to_wx(Number(w) + " × " + Number(h)));
		Set("an", "5", rectangle);
		Set("move", pair(guide.first.x, guide.first.y) + "," + pair(guide.second.x, guide.second.y), false);
		Set("frz", rectangle ? "0" : Number(-m.angle_horizontal), !rectangle);
		Set("fax", m.delta_y ? Number(m.shear_x) : "0", false);
		Set("fay", m.delta_x ? Number(m.shear_y) : "0", false);
		fields.at("fs").check->SetValue(false);
		fields.at("fscx").check->SetValue(false);
		Set("pos", pair(x, y));
		RefreshDraft();
		if (ready && rectangle && source && source->style.angle == 0) {
			StartMeasurement([this, style = source->style, text = source->plain, w, h, x, y, pair](auto const& env) {
				auto fit = FitScreen(env, style, text, w, h, x, y);
				return [this, pos = pair(fit.x, fit.y), size = Number(fit.size), scale = Number(fit.scale)] {
					Set("pos", pos);
					Set("fs", size);
					Set("fscx", scale);
				};
			});
		}
		Layout();
	}
};
template <class Panel>
Panel *OpenPanel(agi::Context *c) {
	auto& manager = c->GetUI().dialog;
	if (auto *panel = manager->Get<Panel>(); panel && !panel->Reusable()) panel->Dismiss();
	return manager->ShowOnce<Panel>(c);
}
}
void ShowScreenTextMatch(agi::Context *c, VisualGuide const& guide, bool rectangle) {
	c->GetCore().videoController->Stop();
	if (auto panel = OpenPanel<ScreenPanel>(c)) {
		panel->Measure(guide, rectangle);
		panel->Raise();
	}
}
void CloseScreenTextMatch(agi::Context *c) {
	if (auto panel = c->GetUI().dialog->Get<ScreenPanel>()) panel->Dismiss();
}
void ShowGlyphReplacement(agi::Context *c) {
	auto core = c->GetCore();
	if (!core.selectionController->GetActiveLine() || !core.project->VideoProvider()) return;
	core.videoController->Stop();
	try {
		if (auto panel = OpenPanel<GlyphPanel>(c)) panel->Raise();
	}
	catch (std::exception const& e) {
		wxMessageBox(to_wx(e.what()), _("Replace Selected Glyphs"), wxOK | wxICON_INFORMATION, c->GetUI().parent);
	}
}
