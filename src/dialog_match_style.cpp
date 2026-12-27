#include "dialogs.h"
#include "dialog_progress.h"
#include "dialog_manager.h"
#include "frame_main.h"
#include "video_controller.h"
#include "font_family_catalog_cache.h"
#include <future>
#include <libaegisub/dispatch.h>
#include <wx/button.h>
#include <wx/statbmp.h>
#include <wx/timer.h>
#include <libaegisub/exception.h>
#include "ass/style_match.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "async_video_provider.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "project.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "utils.h"
#include <cmath>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace {
void MatchSelectedLines(agi::Context *c) {
	namespace f = aegisub::ass::field;
	auto core = c->GetCore();
	auto parent = c->GetUI().parent;
	auto title = _("Match Styles");
	wxDialog options(parent, wxID_ANY, title);
	auto body = new wxBoxSizer(wxVERTICAL);
	auto label = [&](wxString const& text) {
		body->Add(new wxStaticText(&options, wxID_ANY, text), 0, wxALL, 5);
	};
	label(_("Reference line (all other selected lines are targets)"));
	auto reference = new wxChoice(&options, wxID_ANY);
	std::vector<int> ids;
	auto active = core.selectionController->GetActiveLine()->Id;
	for (auto& line : core.ass->Events)
		if (core.selectionController->GetSelectedSet().contains(&line)) {
			auto n = reference->Append(wxString::Format(wxS("#%d  "), line.Row + 1) + to_wx(line.Text.get()).Left(50));
			ids.push_back(line.Id);
			if (line.Id == active) reference->SetSelection(n);
		}
	if (reference->GetSelection() == wxNOT_FOUND || ids.size() < 2) return;
	body->Add(reference, 0, wxEXPAND | wxALL, 5);
	label(_("Target size and distances (%)"));
	auto ratio = new wxSpinCtrlDouble(&options, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
									  wxSP_ARROW_KEYS, 1, 1000, 100, 1);
	ratio->SetDigits(1);
	body->Add(ratio, 0, wxALL, 5);
	auto checks = new wxGridSizer(2, 5, 10);
	std::vector<std::pair<aegisub::ass::Fields, wxCheckBox *>> fields;
	auto field = [&](aegisub::ass::Fields mask, wxString const& text, bool on = true) {
		auto box = new wxCheckBox(&options, wxID_ANY, text);
		box->SetValue(on);
		fields.emplace_back(mask, box);
		checks->Add(box);
	};
	field(f::Size, _("Visual size"));
	field(f::Border, _("Outline width"));
	field(f::Blur, _("Gaussian blur"));
	field(f::Edge, _("Edge blur passes"), false);
	field(f::Colors & ~f::Color4, _("Text and outline colors"));
	field(f::Alpha & ~f::Alpha4, _("Text and outline opacity"));
	field(f::Color4, _("Shadow color"), false);
	field(f::Alpha4, _("Shadow opacity"), false);
	field(f::Shadow, _("Shadow offsets"), false);
	body->Add(checks, 0, wxALL, 8);
	label(_("Reference and target samples (use the same set for shared height)"));
	auto samples = [&] {
		auto input = new wxTextCtrl(&options, wxID_ANY);
		body->Add(input, 0, wxEXPAND | wxALL, 5);
		return input;
	};
	auto from = samples(), to = samples();
	auto resample = [&, from, to, reference] {
		auto [source_text, target_text] = aegisub::ass::MatchSamples(
			*core.ass, ids.at(reference->GetSelection()), std::nullopt, core.selectionController->GetSelectedSet());
		from->ChangeValue(to_wx(source_text));
		to->ChangeValue(to_wx(target_text));
	};
	resample();
	reference->Bind(wxEVT_CHOICE, [resample](wxCommandEvent&) { resample(); });
	auto styles = new wxCheckBox(&options, wxID_ANY, _("Create new styles for compatible groups"));
	body->Add(styles, 0, wxALL, 5);
	body->Add(options.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxALL | wxEXPAND, 5);
	options.SetSizerAndFit(body);
	options.SetAffirmativeId(wxID_OK);
	options.FindWindow(wxID_OK)->SetLabel(_("Preview"));
	auto current = [&] {
		aegisub::ass::MatchRequest r{.reference = ids.at(reference->GetSelection()),
									 .targets = {},
									 .ratio = ratio->GetValue() / 100.,
									 .fields = 0,
									 .new_styles = styles->IsChecked(),
									 .from = from_wx(from->GetValue()),
									 .to = from_wx(to->GetValue())};
		std::vector<int> selected;
		for (auto& row : core.ass->Events)
			if (core.selectionController->GetSelectedSet().contains(&row)) {
				selected.push_back(row.Id);
				if (row.Id != r.reference) r.targets.push_back(row.Id);
			}
		if (selected != ids || !core.selectionController->GetActiveLine() ||
			active != core.selectionController->GetActiveLine()->Id)
			throw std::invalid_argument(from_wx(_("The selection changed. Reopen Match Styles.")));
		for (auto [mask, box] : fields)
			if (box->IsChecked()) r.fields |= mask;
		r.revision = core.subsController->GetDocumentRevision();
		r.document_generation = core.subsController->GetDocumentGeneration();
		if (auto video = core.project->VideoProvider()) {
			r.storage = {.width = video->GetWidth(), .height = video->GetHeight()};
			auto par = video->GetFrameGeometry().pixel_aspect_ratio;
			if (std::isfinite(par) && par > 0)
				r.pixel_aspect = par;
			else
				r.pixel_aspect.reset();
		}
		return r;
	};
	while (options.ShowModal() == wxID_OK) {
		try {
			DialogProgress progress(parent, title, _("Measuring representative text..."));
			auto request = current();
			aegisub::ass::StyleMatchPreview preview(*core.ass, request, &progress);
			if (current() != request)
				throw std::invalid_argument(
					from_wx(_("The selection, document or measurement environment changed. Preview again.")));
			wxDialog confirm(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize,
							 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
			auto layout = new wxBoxSizer(wxVERTICAL);
			layout->Add(new wxTextCtrl(&confirm, wxID_ANY, to_wx(preview.Report()), wxDefaultPosition,
									   confirm.FromDIP(wxSize(600, 320)), wxTE_MULTILINE | wxTE_READONLY),
						1, wxALL | wxEXPAND, 8);
			layout->Add(confirm.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxALL | wxEXPAND, 5);
			confirm.SetSizerAndFit(layout);
			confirm.FindWindow(wxID_OK)->SetLabel(preview.Changed() ? _("Apply") : _("No changes"));
			if (confirm.ShowModal() != wxID_OK) continue;
			preview.Publish(*core.ass, current(), from_wx(title));
			return;
		}
		catch (agi::UserCancelException const&) {
			continue;
		}
		catch (std::exception const& e) {
			wxMessageBox(to_wx(std::string(e.what())), title, wxOK | wxICON_WARNING, parent);
		}
	}
}

namespace f = aegisub::ass::field;
using aegisub::ass::MatchRequest;
using aegisub::ass::SharedStyleMatch;

class MatchPanel final : public wxDialog {
	agi::Context *context;
	wxChoice *target, *axis;
	wxStaticText *source, *status;
	wxTextCtrl *from, *to, *report;
	wxStaticBitmap *overlay;
	wxSpinCtrlDouble *ratio;
	wxCheckBox *margin, *automatic, *apply_inline;
	std::vector<int> locked_selection;
	wxButton *apply, *original, *copy_tags;
	std::vector<std::pair<aegisub::ass::Fields, wxCheckBox *>> fields;
	std::vector<agi::signal::Connection> connections;
	wxTimer timer{this};
	int reference = -1;
	unsigned revision = 0, running = 0;
	bool pending = false, held = false, preview_active = false;
	std::unique_ptr<SharedStyleMatch> draft;
	std::future<std::unique_ptr<SharedStyleMatch>> work;
	// Only one task at a time can borrow this panel's measurement environment.
	std::shared_ptr<SharedStyleMatch::MeasurementSession> session = std::make_shared<SharedStyleMatch::MeasurementSession>();
	std::uint64_t font_generation = 0;

	[[nodiscard]] MatchRequest Current() const {
		auto core = context->GetCore();
		auto video = core.project->VideoProvider();
		if (!video || target->GetSelection() == wxNOT_FOUND) throw std::invalid_argument(from_wx(_("Invalid fields, ratio or selection.")));
		MatchRequest r{.reference = reference,
					   .targets = locked_selection,
					   .ratio = ratio->GetValue() / 100.,
					   .fields = 0,
					   .from = from_wx(from->GetValue()),
					   .to = from_wx(to->GetValue()),
					   .storage = {.width = video->GetWidth(), .height = video->GetHeight()},
					   .revision = core.subsController->GetDocumentRevision(),
					   .document_generation = core.subsController->GetDocumentGeneration()};
		auto par = video->GetFrameGeometry().pixel_aspect_ratio;
		if (std::isfinite(par) && par > 0)
			r.pixel_aspect = par;
		else
			r.pixel_aspect.reset();
		for (auto [mask, box] : fields)
			if (box->IsChecked()) r.fields |= mask;
		if (axis->GetSelection()) r.fields |= f::Size;
		if (axis->GetSelection() == 2) r.axis = aegisub::ink::Axis::Width;
		r.fit_width = axis->GetSelection() == 3;
		r.vertical_margin = margin->IsChecked();
		r.apply_inline = apply_inline->IsChecked();
		return r;
	}
	void Visibility() {
		if (!draft) return;
		auto& vc = *context->GetCore().videoController;
		auto frame = vc.GetPresentedFrameN();
		auto count = draft->Visible(vc.TimeAtFrame(frame < 0 ? vc.GetFrameN() : frame));
		auto text = count ? wxString::Format(_("At this frame: %d"), static_cast<int>(count)) : _("No target lines at this frame.");
		status->SetLabel(text + wxS("\n") + wxString::Format(_("Whole script: %d lines, %d with overrides"), static_cast<int>(draft->Total()), static_cast<int>(draft->Overrides())));
	}
	void InvalidateDraft() {
		++revision;
		pending = false;
		copy_tags->Disable();
		draft.reset();
		apply->Disable();
		held = false;
		if (original->HasCapture()) original->ReleaseMouse();
		original->Disable();
	}
	void Clear() {
		InvalidateDraft();
		report->Clear();
		overlay->SetBitmap(wxNullBitmap);
		status->SetLabel(_("Preview again to see the current references."));
		context->GetCore().videoController->SetSubtitlePreview(this, nullptr);
		preview_active = false;
	}
	void Queue(bool force = false) {
		// Keep the last track on screen until its replacement is ready. The old
		// candidate must no longer be available for publication or comparison.
		InvalidateDraft();
		pending = force || automatic->IsChecked();
		if (pending) {
			status->SetLabel(_("Updating preview..."));
			timer.StartOnce(force ? 1 : 120);
		}
		else if (preview_active)
			status->SetLabel(_("Showing previous preview. Click Preview to update."));
		else
			status->SetLabel(_("Preview again to see the current references."));
	}
	void ShowDraft() {
		auto core = context->GetCore();
		auto copy = draft->Preview(*core.ass, Current());
		if (!core.videoController->SetSubtitlePreview(this, std::move(copy))) {
			Clear();
			status->SetLabel(_("Another tool is previewing subtitles."));
			return;
		}
		preview_active = true;
		copy_tags->Enable(!draft->InlineTags().empty());
		Visibility();
		apply->Enable(draft->Changed());
		original->Enable();
	}
	void DrawMasks() {
		if (!draft->Masks()) {
			overlay->SetBitmap(wxNullBitmap);
			return;
		}
		auto const& [a, b] = *draft->Masks();
		int w = std::max(a.width, b.width), h = std::max(a.height, b.height);
		wxImage image(w, h);
		auto alpha = [&](auto const& mask, int x, int y) {
			x -= (w - mask.width) / 2;
			y -= (h - mask.height) / 2;
			return x < 0 || y < 0 || x >= mask.width || y >= mask.height ? 0 : static_cast<int>(mask.coverage[y * mask.width + x]);
		};
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x) {
				auto u = alpha(a, x, y), v = alpha(b, x, y);
				image.SetRGB(x, y, v, u, std::max(u, v));
			}
		auto scale = static_cast<double>(FromDIP(64)) / std::max(w, h);
		overlay->SetBitmap(wxBitmap(image.Scale(std::max(1, static_cast<int>(w * scale)), std::max(1, static_cast<int>(h * scale)))));
	}
	void Tick() {
		try {
			if (work.valid()) {
				if (work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
					timer.StartOnce(50);
					return;
				}
				auto result = work.get();
				if (running == revision) {
					draft = std::move(result);
					report->ChangeValue(to_wx(draft->Report()));
					DrawMasks();
					ShowDraft();
				}
			}
			if (preview_active && font_generation != font_family_catalog_cache::GetGeneration()) Clear();
			if (pending) {
				pending = false;
				running = revision;
				font_generation = font_family_catalog_cache::GetGeneration();
				auto request = Current();
				auto match = std::make_unique<SharedStyleMatch>(*context->GetCore().ass, request, target->GetSelection());
				status->SetLabel(_("Measuring representative text..."));
				// Dropping the future on close must not join a font catalog scan on the UI thread.
				auto task = std::make_shared<std::packaged_task<std::unique_ptr<SharedStyleMatch>()>>([m = std::move(match), state = session]() mutable {
					m->Measure(*state);
					return std::move(m);
				});
				work = task->get_future();
				agi::dispatch::Background().Async([task] { (*task)(); });
			}
			if (work.valid() || preview_active || draft) timer.StartOnce(work.valid() ? 50 : 500);
		}
		catch (std::exception const& e) {
			Fail(e);
		}
	}
	void Fail(std::exception const& e) {
		Clear();
		report->ChangeValue(to_wx(std::string(e.what())));
	}
	void RestoreDraft() {
		if (!held) return;
		held = false;
		if (original->HasCapture()) original->ReleaseMouse();
		try {
			if (draft) ShowDraft();
		}
		catch (std::exception const& e) {
			Fail(e);
		}
	}
	void ResetAuthorization() {
		apply_inline->SetValue(false);
		locked_selection.clear();
		Clear();
	}
	void SampleSelection(bool preserve_edits = false) {
		auto core = context->GetCore();
		// A punctuation-only reference borrows glyphs from the current target.
		bool keep_source = preserve_edits && from->IsModified();
		auto [source_text, target_text] = aegisub::ass::MatchSamples(
			*core.ass, reference, target->GetSelection(), core.selectionController->GetSelectedSet(),
			keep_source ? from_wx(from->GetValue()) : std::string{});
		if (!keep_source) from->ChangeValue(to_wx(source_text));
		if (!preserve_edits || !to->IsModified()) to->ChangeValue(to_wx(target_text));
		Queue();
	}
	void Pick() {
		auto row = context->GetCore().selectionController->GetActiveLine();
		if (!row) return;
		if (apply_inline->IsChecked()) ResetAuthorization();
		reference = row->Id;
		source->SetLabelText(wxString::Format(wxS("#%d  "), row->Row + 1) + to_wx(row->Text.get()).Left(22));
		SampleSelection();
	}
	void Styles() {
		auto selected = target->GetStringSelection();
		target->Clear();
		for (auto const& style : context->GetCore().ass->Styles) target->Append(to_wx(style.name));
		if (!target->SetStringSelection(selected) && target->GetCount()) target->SetSelection(0);
	}

	public:
	explicit MatchPanel(agi::Context *c) : wxDialog(c->GetUI().parent, wxID_ANY, _("Match Styles")), context(c) {
		auto body = new wxBoxSizer(wxVERTICAL);
		auto row = [&] {
			auto s = new wxBoxSizer(wxHORIZONTAL);
			body->Add(s, 0, wxEXPAND | wxALL, FromDIP(4));
			return s;
		};
		auto first = row();
		source = new wxStaticText(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(180, -1)), wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
		first->Add(source, 1, wxALIGN_CENTER_VERTICAL);
		auto pick = new wxButton(this, wxID_ANY, _("Use active line"));
		first->Add(pick);
		auto second = row();
		second->Add(new wxStaticText(this, wxID_ANY, _("Target style")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
		target = new wxChoice(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(170, -1)));
		second->Add(target, 1);
		Styles();
		auto core = c->GetCore();
		auto active = core.selectionController->GetActiveLine();
		for (auto& line : core.ass->Events)
			if (&line != active && core.selectionController->GetSelectedSet().contains(&line) && target->SetStringSelection(to_wx(line.Style.get()))) break;
		auto dimensions = row();
		axis = new wxChoice(this, wxID_ANY);
		for (auto const& option : {_("Keep size"), _("Ink height"), _("Ink width"), _("Height + width")}) axis->Append(option);
		axis->SetSelection(1);
		dimensions->Add(axis, 1, wxRIGHT, 6);
		ratio = new wxSpinCtrlDouble(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(84, -1)), wxSP_ARROW_KEYS, 1, 1000, 100, 1);
		ratio->SetDigits(1);
		dimensions->Add(ratio);
		dimensions->Add(new wxStaticText(this, wxID_ANY, wxS(" %")), 0, wxALIGN_CENTER_VERTICAL);
		auto checks = new wxGridSizer(2, 4, 8);
		auto field = [&](auto mask, wxString const& text, bool on = false) {
			auto box = new wxCheckBox(this, wxID_ANY, text);
			box->SetValue(on);
			fields.emplace_back(mask, box);
			checks->Add(box);
		};
		field(f::Border, _("Outline width"), true);
		field(f::Spacing, _("Spacing"));
		field(f::Blur, _("Gaussian blur"), true);
		field(f::Edge, _("Edge blur passes"));
		field(f::Colors, _("Colors"));
		field(f::Alpha, _("Opacity"));
		field(f::Shadow, _("Shadow offsets"));
		margin = new wxCheckBox(this, wxID_ANY, _("Vertical margin"));
		checks->Add(margin);
		body->Add(checks, 0, wxALL, 6);
		apply_inline = new wxCheckBox(this, wxID_ANY, _("Also apply inline effects"));
		apply_inline->SetToolTip(_("Select target lines before checking. Only selected effects that cannot be stored in the style are written inline. Uncheck and recheck to update the selection."));
		body->Add(apply_inline, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));
		apply_inline->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& event) {
			locked_selection.clear();
			if (event.IsChecked()) {
				for (auto line : context->GetCore().selectionController->GetSelectedSet())
					locked_selection.push_back(line->Id);
			}
			else
				Clear();
			Queue();
		});
		auto samples = new wxCheckBox(this, wxID_ANY, _("Compare sample glyphs"));
		body->Add(samples, 0, wxLEFT | wxRIGHT, FromDIP(6));
		auto sample = row();
		auto inputs = new wxFlexGridSizer(2, FromDIP(4), FromDIP(6));
		inputs->AddGrowableCol(1);
		from = new wxTextCtrl(this, wxID_ANY);
		to = new wxTextCtrl(this, wxID_ANY);
		inputs->Add(new wxStaticText(this, wxID_ANY, _("Reference (cyan)")), 0, wxALIGN_CENTER_VERTICAL);
		inputs->Add(from, 0, wxEXPAND);
		inputs->Add(new wxStaticText(this, wxID_ANY, _("Target (magenta)")), 0, wxALIGN_CENTER_VERTICAL);
		inputs->Add(to, 0, wxEXPAND);
		sample->Add(inputs, 1, wxALIGN_CENTER_VERTICAL);
		overlay = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap, wxDefaultPosition, FromDIP(wxSize(68, 68)));
		sample->Add(overlay, 0, wxLEFT, 6);
		auto resample = new wxButton(this, wxID_ANY, _("Sample selection"));
		resample->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SampleSelection(); });
		body->Add(resample, 0, wxLEFT | wxRIGHT, FromDIP(6));
		body->Hide(resample);
		auto hint = new wxStaticText(this, wxID_ANY, _("Samples come from the reference and selected target lines. Edit 3 to 12 samples separated by |. The first pair shows glyphs without outlines. White marks overlap."));
		hint->Wrap(FromDIP(310));
		body->Add(hint, 0, wxLEFT | wxRIGHT, FromDIP(6));
		body->Hide(hint);
		body->Hide(sample);
		samples->Bind(wxEVT_CHECKBOX, [this, body, sample, hint, resample](wxCommandEvent& event) {
			body->Show(resample, event.IsChecked());
			body->Show(hint, event.IsChecked());
			body->Show(sample, event.IsChecked());
			body->SetSizeHints(this);
			Layout();
		});
		status = new wxStaticText(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(320, 40)), wxST_NO_AUTORESIZE);
		body->Add(status, 0, wxEXPAND | wxALL, 4);
		report = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(320, 72)), wxTE_MULTILINE | wxTE_READONLY);
		body->Add(report, 1, wxEXPAND | wxALL, 4);
		auto controls = row();
		automatic = new wxCheckBox(this, wxID_ANY, _("Live preview"));
		automatic->SetValue(true);
		controls->Add(automatic, 1, wxALIGN_CENTER_VERTICAL);
		auto preview = new wxButton(this, wxID_ANY, _("Preview"));
		controls->Add(preview);
		original = new wxButton(this, wxID_ANY, _("Hold original"));
		controls->Add(original);
		auto actions = row();
		auto lines = new wxButton(this, wxID_ANY, _("Selected lines..."));
		actions->Add(lines);
		copy_tags = new wxButton(this, wxID_ANY, _("Copy tags"));
		actions->Add(copy_tags);
		copy_tags->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			if (draft && !draft->InlineTags().empty()) SetClipboard(draft->InlineTags());
		});
		actions->AddStretchSpacer();
		apply = new wxButton(this, wxID_ANY, _("Apply"));
		actions->Add(apply);
		actions->Add(new wxButton(this, wxID_CANCEL, _("Close")));
		SetSizerAndFit(body);
		if (auto frame = c->GetUI().frame)
			Move(wxRect(GetSize()).CentreIn(frame->GetScreenRect()).GetPosition());
		else
			CentreOnParent();
		pick->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Pick(); });
		lines->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			auto selection = context->GetCore().selectionController.get();
			auto const& selected = selection->GetSelectedSet();
			if (selected.size() < 2 || !selection->GetActiveLine() || !selected.contains(selection->GetActiveLine())) {
				status->SetLabel(_("Select separate reference and target lines."));
				return;
			}
			Clear();
			MatchSelectedLines(context);
		});
		original->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) {
			if (!draft || held) return;
			held = true;
			original->CaptureMouse();
			context->GetCore().videoController->SetSubtitlePreview(this, nullptr);
			preview_active = false;
			apply->Disable();
		});
		original->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) { RestoreDraft(); });
		original->Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { RestoreDraft(); });
		Bind(wxEVT_ACTIVATE, [this](wxActivateEvent& e) {
			if (!e.GetActive()) RestoreDraft();
			e.Skip();
		});
		preview->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Queue(true); });
		apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			if (!draft || held) return;
			auto match = std::move(draft);
			try {
				match->Publish(*context->GetCore().ass, Current(), from_wx(GetTitle()));
				Clear();
			}
			catch (std::exception const& e) {
				Fail(e);
			}
		});
		Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Tick(); });
		Bind(wxEVT_CHOICE, [this](wxCommandEvent& event) {
			if (event.GetEventObject() == target) {
				if (apply_inline->IsChecked()) ResetAuthorization();
				return SampleSelection(true);
			}
			Queue();
		});
		automatic->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& event) {
			if (event.IsChecked() && !draft && !pending && (!work.valid() || running != revision)) Queue();
		});
		Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { Queue(); });
		Bind(wxEVT_TEXT, [this](wxCommandEvent& e) {
			if (e.GetEventObject() != report) Queue();
			e.Skip();
		});
		Bind(wxEVT_SPINCTRLDOUBLE, [this](wxSpinDoubleEvent&) { Queue(); });
		connections.emplace_back(core.project->AddTimecodesListener([this](auto const&) { Clear(); }));
		connections.emplace_back(core.videoController->AddFramePresentedListener([this](int) { Visibility(); }));
		connections.emplace_back(core.videoController->AddLayoutPreviewInvalidatedListener([this] { Clear(); }));
		connections.emplace_back(core.ass->AddCommitListener([this](int type, AssDialogue const *) {
			ResetAuthorization();
			if (type == AssFile::COMMIT_NEW || type & AssFile::COMMIT_STYLES) Styles();
			auto& events = context->GetCore().ass->Events;
			auto row = std::ranges::find_if(events, [this](auto const& line) { return line.Id == reference; });
			if (row == events.end() || type == AssFile::COMMIT_NEW) {
				reference = -1;
				source->SetLabel(_("Reference line changed."));
			}
			else
				source->SetLabelText(wxString::Format(wxS("#%d  "), row->Row + 1) + to_wx(row->Text.get()).Left(22));
		}));
		connections.emplace_back(core.project->AddVideoProviderListener([this](AsyncVideoProvider *video) { Clear(); if (!video) Close(); }));
		Pick();
	}
	~MatchPanel() override {
		timer.Stop();
		connections.clear();
		context->GetCore().videoController->SetSubtitlePreview(this, nullptr);
#if defined(__WXMSW__) && wxUSE_ACCESSIBILITY
		// wxMSW 3.4 can query the checkbox through MSAA during native focus transfer
		// after its derived destructor has run. Release the typed adapter first.
		for (auto *child : GetChildren()) {
			if (auto *box = wxDynamicCast(child, wxCheckBox)) box->SetAccessible(nullptr);
		}
#endif
	}
};
}
void ShowMatchStyleDialog(agi::Context *c) {
	if (!c->GetCore().project->VideoProvider() || !c->GetCore().selectionController->GetActiveLine()) return;
	if (auto panel = c->GetUI().dialog->ShowOnce<MatchPanel>(c)) panel->Raise();
}
