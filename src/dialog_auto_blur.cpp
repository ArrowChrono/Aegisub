#include "dialogs.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "compat.h"
#include "dialog_progress.h"
#include "image_position_picker.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "include/aegisub/subtitles_provider.h"
#include "motion_track/raw_batch_motion_frame_reader.h"
#include "project.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "video_analysis/auto_blur.h"
#include "video_controller.h"
#include "video_frame_wx.h"
#include <libaegisub/exception.h>
#include <libaegisub/vfr.h>
#include <wx/spinctrl.h>
#include <algorithm>
#include <cmath>

namespace {
using namespace aegisub::video_analysis;
namespace ass = aegisub::ass;
using namespace aegisub::motion_track;

void Measure(wxWindow *parent, agi::ContextCoreSession core, RawVideoIdentity identity, int reference, std::vector<Sample>& samples, std::vector<RoiRect> const& path) {
	DialogProgress progress(parent, _("Auto Blur"), _("Measuring defocus..."), true);
	auto lease = core.project->AcquireVideoProviderLease();
	auto provider = core.project->VideoProvider();
	if (!lease || !provider || !identity.Matches(provider->GetRawVideoIdentity())) throw std::runtime_error("video_changed");
	std::exception_ptr error;
	progress.Run([&](agi::ProgressSink *sink) {
		auto guard = std::move(lease);
		try {
			auto fetch = [&](size_t offset, std::span<Patch> output) {
				auto result = provider->RunRawVideoBatch(identity, [&](RawFrameAccess& access) {
					RawBatchMotionFrameReader reader(access);
					GrayPatch gray;
					for (size_t j = 0; j < output.size(); j++) {
						if (guard.ChangeRequested() || sink->IsCancelled()) return RawVideoBatchStatus::ProviderChanged;
						auto i = offset + j;
						auto roi = path[i];
						if (roi.x < 0 || roi.y < 0 || roi.x > identity.width - 64 || roi.y > identity.height - 64) {
							samples[i].fit.failure = Failure::Outside;
							continue;
						}
						if (reader.FetchGray(samples[i].frame, roi, gray).status != FrameReadStatus::Ok) return RawVideoBatchStatus::DecodeError;
						std::ranges::copy(gray.gray, output[j].begin());
					}
					return RawVideoBatchStatus::Completed;
				});
				if (result.status != RawVideoBatchStatus::Completed) throw std::runtime_error("video_unavailable");
			};
			std::vector<Patch> buffer(8);
			fetch(reference, std::span(buffer).first(1));
			Reference model(buffer.front());
			for (size_t i = 0; i < samples.size(); i += buffer.size()) {
				auto batch = std::span(buffer).first(std::min(buffer.size(), samples.size() - i));
				fetch(i, batch);
				for (size_t j = 0; j < batch.size(); j++) {
					if (sink->IsCancelled() || guard.ChangeRequested()) throw std::runtime_error("video_changed");
					if (samples[i + j].fit.failure != Failure::Outside) samples[i + j].fit = model.Measure(batch[j]);
				}
				sink->SetProgress(i + batch.size(), samples.size());
			}
		}
		catch (...) {
			error = std::current_exception();
		}
	});
	if (error) std::rethrow_exception(error);
}

void Run(agi::Context *c) {
	auto core = c->GetCore();
	auto parent = c->GetUI().parent;
	auto title = _("Auto Blur");
	auto& file = *core.ass;
	auto generation = core.subsController->GetDocumentGeneration();
	auto revision = core.subsController->GetDocumentRevision();
	auto identity = core.project->VideoProvider()->GetRawVideoIdentity();
	auto fps = core.project->Timecodes();
	auto selected = core.selectionController->GetSelectedSet();
	std::vector<AssDialogue *> rows;
	for (auto& line : file.Events)
		if (selected.contains(&line)) rows.push_back(&line);
	if (rows.empty() || rows.size() > 2) return;
	bool pair = rows.size() == 2;
	auto& first = *rows.front();
	std::vector<AssDialogueBase> captured;
	for (auto line : rows) {
		if (!line->Effect.get().empty()) throw _("Remove event effects before applying Auto Blur.");
		captured.push_back(*line);
	}
	int start = first.Start, end = first.End;
	int frame = core.videoController->GetFrameN();
	int from = std::max(0, fps.FrameAtTime(start, agi::vfr::START));
	int to = std::min(identity.frame_count - 1, fps.FrameAtTime(end, agi::vfr::END));
	if (frame < from || frame > to || end <= start || std::ranges::any_of(rows, [&](auto row) { return row->Comment || static_cast<int>(row->Start) != start || static_cast<int>(row->End) != end; })) throw _("Choose a sharp frame inside one dialogue or two dialogues with identical timing.");
	std::vector<Sample> samples;
	for (int i = from; i <= to; i++) samples.push_back({.frame = i, .ms = fps.TimeAtFrame(i), .fit = {}});
	auto check = [&] {
		auto provider = core.project->VideoProvider();
		if (!provider || core.ass.get() != &file) throw _("The video, timing or document changed. Reopen Auto Blur.");
		auto const& current = core.project->Timecodes();
		if (std::max(0, current.FrameAtTime(start, agi::vfr::START)) != from || std::min(identity.frame_count - 1, current.FrameAtTime(end, agi::vfr::END)) != to) throw _("The video, timing or document changed. Reopen Auto Blur.");
		if (!identity.Matches(provider->GetRawVideoIdentity()) || generation != core.subsController->GetDocumentGeneration() || revision != core.subsController->GetDocumentRevision() || selected != core.selectionController->GetSelectedSet() || std::ranges::any_of(samples, [&](auto const& s) { return core.project->Timecodes().TimeAtFrame(s.frame) != s.ms; })) throw _("The video, timing or document changed. Reopen Auto Blur.");
		for (size_t i = 0; i < rows.size(); i++) {
			auto const& source = captured[i];
			auto live = std::ranges::find(file.Events, source.Id, &AssDialogue::Id);
			if (live == file.Events.end() || live->Row != source.Row || &*live != rows[i] || live->Text != source.Text || live->Layer != source.Layer || live->Effect != source.Effect || live->Comment != source.Comment || live->Margin != source.Margin || live->Style != source.Style || static_cast<int>(live->Start) != start || static_cast<int>(live->End) != end) throw _("The video, timing or document changed. Reopen Auto Blur.");
		}
	};
	auto raw = [&](int n) {
		check();
		auto image = core.project->VideoProvider()->GetFrameBgra(n, fps.TimeAtFrame(n), true);
		if (!image || image->data.empty()) throw _("Could not capture the requested video frame.");
		return image;
	};
	auto tree = ass::ParseDialogueText(first.Text.get());
	auto style = file.GetStyle(first.Style.get());
	if (!style) throw _("The selected style is missing.");
	auto evaluate = [&](ass::Snapshot const& source, int time) { return ass::Evaluate(source, {.target = ass::Target::Libass, .event = {.border = style->outline_w}, .relative_ms = time - start, .duration_ms = end - start}); };
	auto reference = evaluate(tree, fps.TimeAtFrame(frame));
	if (reference.runs.empty()) throw _("Select visible text.");
	bool bordered = std::ranges::any_of(reference.runs, [](auto const& run) { return run.x.number != 0 || run.y.number != 0; });
	wxDialog pick(parent, -1, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto layout = new wxBoxSizer(wxVERTICAL);
	auto point = new wxStaticText(&pick, -1, _("Pick detailed texture on the same focal plane, at least 32 pixels from the edges."));
	layout->Add(point, 0, wxALL, 6);
	int x = -1, y = -1;
	auto picker = new ImagePositionPicker(&pick, GetImage(*raw(frame)), [&](int px, int py, auto, auto, auto) {
		x = px;
		y = py;
		point->SetLabel(wxString::Format(wxS("(%d, %d)"), x, y));
	});
	picker->SetMinSize(wxSize(600, 330));
	layout->Add(picker, 1, wxEXPAND);
	auto follow = new wxCheckBox(&pick, -1, _("Follow the relative displacement of the first line's move tag"));
	follow->Enable(reference.position.has_value() && ass::FindTag(tree, {.name = "move"}).has_value());
	layout->Add(follow, 0, wxALL, 6);
	layout->Add(pick.CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxALL, 6);
	pick.SetSizerAndFit(layout);
	if (pick.ShowModal() != wxID_OK) return;
	check();
	if (x < 32 || y < 32 || x > identity.width - 32 || y > identity.height - 32) throw _("Pick a point at least 32 pixels from each edge.");
	int w, h;
	file.GetResolution(ScriptResolutionType::PlayRes, w, h);
	std::vector<RoiRect> path;
	for (auto const& s : samples) {
		double px = x, py = y;
		if (follow->IsChecked()) {
			auto pos = evaluate(tree, s.ms).position;
			if (!pos || w <= 0 || h <= 0) throw _("The move path could not be evaluated.");
			px += (pos->x - reference.position->x) * identity.width / w;
			py += (pos->y - reference.position->y) * identity.height / h;
		}
		if (!(px >= 32 && py >= 32 && px <= identity.width - 32 && py <= identity.height - 32))
			path.push_back({.x = -1, .y = -1, .w = 64, .h = 64});
		else
			path.push_back({.x = static_cast<int>(std::round(px)) - 32, .y = static_cast<int>(std::round(py)) - 32, .w = 64, .h = 64});
	}
	try {
		Measure(parent, core, identity, frame - from, samples, path);
	}
	catch (std::invalid_argument const&) {
		throw _("The reference is too soft or ambiguous. Pick sharper, varied texture.");
	}
	check();
	auto measured = std::ranges::count_if(samples, [](auto const& s) { return s.fit.failure == Failure::None; });
	if (measured < 2) throw _("Too few matching frames. Pick another point.");
	auto second = pair ? ass::ParseDialogueText(rows.back()->Text.get()) : tree;
	auto other = evaluate(second, fps.TimeAtFrame(frame));
	if (other.runs.empty()) throw _("Select visible text.");
	bool animated = ass::FindTag(tree, {.name = "blur", .nested = true}) || ass::FindTag(second, {.name = "blur", .nested = true});
	DialogProgress progress(parent);
	std::unique_ptr<SubtitlesProvider> renderer;
	try {
		renderer = SubtitlesProviderFactory::GetProvider({.background_runner = &progress, .transient_fonts = file.GetTransientFonts()});
	}
	catch (std::string const& details) {
		throw _("No subtitles provider.") + wxS("\n") + to_wx(details);
	}
	renderer->OnActivated();
	check();
	wxDialog options(parent, -1, title);
	auto box = new wxBoxSizer(wxVERTICAL);
	auto grid = new wxFlexGridSizer(2, 5, 8);
	auto label = [&](wxString const& text) { grid->Add(new wxStaticText(&options, -1, text), 0, wxALIGN_CENTER_VERTICAL); };
	auto number = [&](wxString const& name, double value, double max) {
		label(name);
		auto spin = new wxSpinCtrlDouble(&options, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 0, max, value, .05);
		spin->SetDigits(3);
		spin->SetValue(value);
		grid->Add(spin, 1, wxEXPAND);
		return spin;
	};
	auto base = number(pair ? _("First line base blur") : _("Base blur"), reference.runs.front().blur.number.value_or(0), 100);
	auto fill = pair ? number(_("Second line base blur"), other.runs.front().blur.number.value_or(0), 100) : nullptr;
	auto strength = number(_("Strength"), 1, 10);
	file.GetResolution(ScriptResolutionType::LayoutRes, w, h);
	// Least-squares straight-edge calibration, see docs/auto-blur.md.
	auto backend = renderer->GetDebugName();
	double units = backend == "libass" ? 1.133 : backend == "CSRI/Kasane" ? 1.126
																		  : 1.;
	auto scale = number(_("Manual blur units per pixel (Gaussian)"), units * h / identity.height, 100);
	scale->SetRange(.001, 100);
	auto integer = [&](wxString const& name, int value, int min, int max) {
		label(name);
		auto spin = new wxSpinCtrl(&options, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, min, max, value);
		grid->Add(spin, 1, wxEXPAND);
		return spin;
	};
	auto smooth = integer(_("Smoothing radius (ms)"), 0, 0, 5000);
	auto preview = integer(_("Preview frame"), frame, from, to);
	box->Add(grid, 0, wxALL, 8);
	auto split = new wxCheckBox(&options, -1, _("Blur fill and outline separately (create two layers)"));
	if (!pair && bordered)
		box->Add(split, 0, wxALL, 6);
	else
		split->Hide();
	auto roles = new wxChoice(&options, -1);
	roles->Append(wxString::Format(_("Outline row %d, fill row %d"), first.Row + 1, rows.back()->Row + 1));
	roles->Append(wxString::Format(_("Outline row %d, fill row %d"), rows.back()->Row + 1, first.Row + 1));
	roles->SetSelection(wxNOT_FOUND);
	if (pair)
		box->Add(roles, 0, wxEXPAND | wxALL, 6);
	else
		roles->Hide();
	auto replace = new wxCheckBox(&options, -1, _("Replace existing blur animation using the displayed base values"));
	if (animated)
		box->Add(replace, 0, wxALL, 6);
	else
		replace->Hide();
	auto buttons = options.CreateButtonSizer(wxOK | wxCANCEL);
	options.FindWindow(wxID_OK)->SetLabel(_("Preview"));
	box->Add(buttons, 0, wxALIGN_RIGHT | wxALL, 6);
	options.SetSizerAndFit(box);
	while (options.ShowModal() == wxID_OK) {
		check();
		if ((pair && roles->GetSelection() == wxNOT_FOUND) || (animated && !replace->IsChecked())) {
			wxMessageBox(_("Confirm the layer roles and any animation replacement first."), title, wxOK, parent);
			continue;
		}
		Settings settings{.base = base->GetValue(), .scale = scale->GetValue(), .strength = strength->GetValue(), .smoothing_ms = smooth->GetValue()};
		auto curve = BuildCurve(samples, start, end, settings);
		settings.base = fill ? fill->GetValue() : settings.base;
		auto other_curve = pair ? BuildCurve(samples, start, end, settings) : curve;
		if (!curve.changed && !other_curve.changed) {
			wxMessageBox(_("No reliable blur change. Nothing to apply."), title, wxOK, parent);
			continue;
		}
		auto make = [&](ass::Snapshot const& source, Curve const& output) {
			auto result = ass::PreviewBlurCurve(source, end - start, output.initial, output.windows, replace->IsChecked());
			for (auto target : {ass::Target::Libass, ass::Target::VSFilter})
				for (size_t i = 0; i < samples.size(); i++) {
					auto read = ass::Evaluate(result, {.target = target, .relative_ms = samples[i].ms - start, .duration_ms = end - start}, ass::EvaluateMode::ValuesOnly);
					for (auto const& run : read.runs)
						if (!run.blur.number || std::abs(*run.blur.number - output.values[i]) > .026) throw wxString::Format(_("Blur readback exceeds tolerance at frame %d."), samples[i].frame);
				}
			return std::string(result->Source());
		};
		bool create = split->IsChecked();
		auto sources = create ? Split(tree) : std::pair{tree, second};
		auto lower = make(sources.first, curve);
		auto upper = pair || create ? make(sources.second, other_curve) : std::string{};
		int layer = first.Layer;
		if (create) {
			if (style->borderstyle != 1) throw _("Only ordinary outlines can be split.");
			auto plan = PlanLayers(file, first, reference.position.has_value());
			layer = plan.fill.value_or(layer);
			if (!plan.fill) {
				wxString affected;
				for (auto [index, number] : plan.overlapping_rows)
					affected += wxString::Format(wxS(" #%d (L%d)"), index + 1, number);
				wxTextEntryDialog choose(parent, wxString::Format(_("Automatic placement may collide. Outline layer %d. Enter the fill layer or cancel. Overlapping rows: %s"), first.Layer, affected), title, wxString::Format(wxS("%d"), layer));
				if (choose.ShowModal() != wxID_OK) continue;
				long value;
				if (!choose.GetValue().ToLong(&value) || value < first.Layer || value > INT_MAX) throw _("Invalid fill layer.");
				layer = static_cast<int>(value);
			}
		}
		check();
		AssFile copy(file);
		auto row = [&](int index) -> AssDialogue& { return *std::next(copy.Events.begin(), index); };
		Output output{.text = std::move(lower), .fill = std::move(upper), .new_layer = create ? std::optional(layer) : std::nullopt};
		output.Install(copy, row(first.Row), pair ? &row(rows.back()->Row) : nullptr);
		int n = preview->GetValue(), ms = fps.TimeAtFrame(n);
		auto image = *raw(n);
		renderer->LoadSubtitles(&copy, ms, &fps);
		renderer->DrawSubtitles(image, ms / 1000.);
		wxDialog confirm(parent, -1, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
		auto content = new wxBoxSizer(wxVERTICAL);
		auto composite = new ImagePositionPicker(&confirm, GetImage(image), [](auto...) {});
		composite->SetMinSize(wxSize(640, 360));
		content->Add(composite, 1, wxEXPAND);
		wxString gaps;
		for (size_t i = 0; i < samples.size(); i++)
			if (curve.coverage[i] != Coverage::Measured) gaps += wxString::Format(wxS(" %d%s"), samples[i].frame, curve.coverage[i] == Coverage::Missing ? wxS("-") : wxS("+"));
		auto summary = wxString::Format(_("%s | %d/%d measured | + interpolated, - uncovered"), to_wx(renderer->GetDebugName()), static_cast<int>(measured), static_cast<int>(samples.size()));
		if (create) summary += wxString::Format(_(" | Outline %d, fill %d"), first.Layer, layer);
		if (pair) summary += wxS(" | ") + roles->GetStringSelection();
		content->Add(new wxStaticText(&confirm, -1, summary), 0, wxALL, 6);
		if (!gaps.empty()) content->Add(new wxTextCtrl(&confirm, -1, gaps, wxDefaultPosition, wxSize(-1, 55), wxTE_MULTILINE | wxTE_READONLY), 0, wxEXPAND);
		content->Add(confirm.CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxALL, 6);
		confirm.FindWindow(wxID_OK)->SetLabel(_("Apply"));
		confirm.FindWindow(wxID_CANCEL)->SetLabel(_("Adjust"));
		confirm.SetSizerAndFit(content);
		if (confirm.ShowModal() != wxID_OK) continue;
		check();
		output.Commit(file, first, pair ? rows.back() : nullptr, from_wx(title));
		return;
	}
}
}
void ShowAutoBlurDialog(agi::Context *c) {
	auto report = [&](wxString const& message) { wxMessageBox(message, _("Auto Blur"), wxOK | wxICON_WARNING, c->GetUI().parent); };
	try {
		Run(c);
	}
	catch (agi::UserCancelException const&) {
		return;
	}
	catch (agi::Exception const& e) {
		report(to_wx(e.GetMessage()));
	}
	catch (wxString const& message) {
		report(message);
	}
	catch (std::invalid_argument const& e) {
		std::string_view reason = e.what();
		if (reason == "time_quantization")
			report(_("Frame times collide or fall outside the saved event. Check the timecodes."));
		else
			report(_("Check for resets, mixed transforms, local blur or conflicting layer tags.") + wxS(" ") + to_wx(e.what()));
	}
	catch (std::exception const& e) {
		report(_("Auto Blur could not process this selection.") + wxS(" ") + to_wx(e.what()));
	}
}
