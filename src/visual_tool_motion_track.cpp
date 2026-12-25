#include "visual_tool_motion_track.h"

#include "ass_file.h"
#include "ass_dialogue.h"
#include "ass/workspace.h"
#include "ass_language_options.h"
#include "utils.h"
#include "ui_dispatch.h"
#include "video_color_zoom_preview.h"
#include "video_overlay_draw_context.h"
#include "visual_guide_interaction.h"
#include "visual_guide_overlay.h"
#include <libaegisub/scope_exit.h>
#include <wx/choice.h>
#include <wx/spinctrl.h>

#include "async_video_provider.h"
#include "plane_editing_session.h"
#include "motion_track/dialog_option_events.h"
#include "compat.h"
#include "video_box.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "options.h"
#include "project.h"
#include "selection_controller.h"
#include "video_controller.h"
#include "video_display.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/combobox.h>
#include <wx/dialog.h>
#include <wx/event.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/translation.h>

namespace {
// Canvas pixels. The perspective hit tests multiply these by UiScale() so
// handles stay grabbable on high-DPI screens.
constexpr float kHitTolerance = 5.0f;
constexpr auto kPerspectiveFitTextOption = "Tool/Visual/Perspective/Fit Text";
constexpr auto kTagPolicy = "Tool/Visual/Perspective/Tag Policy";
constexpr auto kPerspectiveDecimalPlacesOption = "Tool/Visual/Perspective/Decimal Places";
constexpr auto kPerspectiveShapeToleranceOption = "Tool/Visual/Perspective/Shape Tolerance";

VisualGuidePoint ToGuidePoint(perspective::Vec2 point) {
	return {.x = point.x, .y = point.y};
}

perspective::Vec2 ToPerspectivePoint(VisualGuidePoint point) {
	return {.x = point.x, .y = point.y};
}

using aegisub::visual_measure::DescribeEdgeAnchor;
using aegisub::visual_measure::DescribePerspectiveFailure;
using aegisub::visual_measure::EdgeAnchorForHandle;
using aegisub::visual_measure::LocalizedAssApplyBlocker;
using aegisub::visual_measure::LocalizedGeometryError;
using aegisub::visual_measure::LocalizedPlanError;
using aegisub::visual_measure::LocalizedQuadEditError;
}

namespace roi = aegisub::visual_motion_track;

using namespace aegisub::motion_track;

VisualToolMotionTrack::VisualToolMotionTrack(VideoDisplay *parent, agi::Context *context)
	: VisualToolBase(parent, context), context(context),
	  fit_text_to_target(OPT_GET(kPerspectiveFitTextOption)->GetBool()),
	  best_fit(OPT_GET(kTagPolicy)->GetInt() == 2), fax_frz_only(OPT_GET(kTagPolicy)->GetInt() == 1),
	  perspective_decimal_places(perspective::ClampPerspectiveDecimalPlaces(OPT_GET(kPerspectiveDecimalPlacesOption)->GetInt())),
	  perspective_shape_tolerance(OPT_GET(kPerspectiveShapeToleranceOption)->GetDouble()),
	  invalid_line_color_opt(OPT_GET("Colour/Visual Tools/Perspective Invalid Line")), invalid_handle_color_opt(OPT_GET("Colour/Visual Tools/Perspective Invalid Handle")) {
	auto& owner = context->GetUI().planeEditor;
	if (!owner) owner = std::make_unique<PlaneEditingSession>(context);
	editor = owner.get();
	connections.emplace_back(editor->binding_reset.Connect([this] {
		magnifier.reset();
		CancelGesture();
		editing_text = true;
		interval.reset();
		locked = false;
		ClearPerspectivePreview();
		if (SubtitleRowsReady()) RebindPerspective();
	}));
	// Every one of these feeds the same solver pipeline, so a change has to
	// re-solve: the previous answer, and any diagnostic derived from it, was
	// computed under the old settings. Clearing the message instead of redoing
	// the work used to leave the user staring at a target with no explanation.
	auto subscribe_solver_option = [this](char const *name, bool& cached) {
		connections.emplace_back(OPT_SUB(name,
									  [this, &cached](agi::OptionValue const& value) {
										  bool const next = value.GetBool();
										  if (cached == next)
											  return;
										  cached = next;
										  RefreshAfterSolverOptionChange();
									  }));
	};
	subscribe_solver_option(kPerspectiveFitTextOption, fit_text_to_target);
	connections.emplace_back(OPT_SUB(kTagPolicy, [this](agi::OptionValue const& value) {
		best_fit = value.GetInt() == 2;
		fax_frz_only = value.GetInt() == 1;
		if (best_fit) perspective_edge_anchor = perspective::PerspectiveEdgeAnchor::None;
		RefreshAfterSolverOptionChange();
	}));
	connections.emplace_back(OPT_SUB(kPerspectiveShapeToleranceOption,
									 [this](agi::OptionValue const& value) {
										 double const next = value.GetDouble();
										 if (perspective_shape_tolerance == next)
											 return;
										 perspective_shape_tolerance = next;
										 RefreshAfterSolverOptionChange();
									 }));
	connections.emplace_back(OPT_SUB(kPerspectiveDecimalPlacesOption,
								  [this](agi::OptionValue const& value) {
									  int const next = perspective::ClampPerspectiveDecimalPlaces(
										  value.GetInt());
									  if (perspective_decimal_places == next)
										  return;
									  perspective_decimal_places = next;
									  RefreshAfterSolverOptionChange();
								  }));

	parent->Bind(wxEVT_KEY_UP, &VisualToolMotionTrack::OnKeyUp, this);
	parent->Bind(wxEVT_KILL_FOCUS, &VisualToolMotionTrack::OnFocusLost, this);
}

VisualToolMotionTrack::~VisualToolMotionTrack() {
	parent->Unbind(wxEVT_KEY_UP, &VisualToolMotionTrack::OnKeyUp, this);
	parent->Unbind(wxEVT_KILL_FOCUS, &VisualToolMotionTrack::OnFocusLost, this);
	preview_lifetime.reset();
	if (handle_latency) handle_latency->Cancel();
	if (release_latency) release_latency->Cancel();
	changed.Disconnect();
	CancelPerspectiveInteraction(false);
	if (roi_controller.Active() || gesture.IsGestureActive()) CancelGesture();
	if (auto *box = dynamic_cast<VideoBox *>(parent->GetParent()); box && bar && !box->IsBeingDeleted()) {
		box->ShowPlaneBar(bar, false);
		bar->Destroy();
	}
}

void VisualToolMotionTrack::SetToolbar(wxToolBar *) {
	if (bar) return;
	auto *box = dynamic_cast<VideoBox *>(parent->GetParent());
	if (!box) return;
	bar = new wxPanel(box);
	auto *row = new wxBoxSizer(wxHORIZONTAL);
	auto combo = [&](wxString const& label, std::initializer_list<wxString> values, int selection) {
		auto *choice = new wxComboBox(bar, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
		choice->SetName(label);
		for (auto const& value : values) choice->Append(value);
		choice->SetSelection(selection);
		row->Add(choice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return choice;
	};
	model = combo(_("Model"), {_("Position"), _("Similarity"), _("Affine"), _("Perspective")}, editor->model);
	direction = combo(_("Direction"), {_("Forward"), _("Backward"), _("Both")}, editor->direction);
	for (auto *choice : {model, direction}) {
		BindDialogOptionChanges(*choice, DialogOptionControl::Choice, [this] { UpdateSettings(); });
	}
	auto button = [&](wxString const& label, auto action) {
		auto *control = new wxButton(bar, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		control->Bind(wxEVT_BUTTON, [action](wxCommandEvent&) { action(); });
		row->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return control;
	};
	binding = combo(_("Line motion"), {_("Follow track"), _("Static only (whole line)")}, 0);
	BindDialogOptionChanges(*binding, DialogOptionControl::Choice, [this] { ChangeBinding(); });
	restore = button(_("Restore last track"), [this] { RestoreTracking(); });
	mode = button(_("Add tracking"), [this] { SelectText(!editing_text); });
	redraw = button(_("Redraw"), [this] { ResetOutline(false); });
	reset_outline = button(_("Reset outline"), [this] { ResetOutline(true); });
	auto toggle_fit = [this] { OPT_SET(kPerspectiveFitTextOption)->SetBool(!fit_text_to_target); };
	fit = button(_("Fit text"), toggle_fit);
	repair = button(_("Repair range"), [this] { SelectInterval(); });
	undo = button(_("Undo repair"), [this] { UndoRepair(); });
	lock = button(_("Lock view"), [this] { ToggleLock(); });
	previous = button(_("Previous issue"), [this] { editor->JumpIssue(true); });
	next = button(_("Next issue"), [this] { editor->JumpIssue(false); });
	reset = button(_("Reset layout"), [this] { ResetLayout(); });
	analyze = button(_("Start tracking"), [this] { editor->Analyze(); });
	update = button(_("Update layout"), [this] { editor->UpdateLayout(); });
	apply = button(_("Apply"), [this] { Apply(); });
	status = new wxStaticText(bar, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	status->SetMinSize(wxSize(1, -1));
	row->Add(status, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 3);
	advanced = button(_("Advanced..."), [this, toggle_fit] {
		if (fit->IsShown()) return ShowAdvanced();
		wxMenu menu;
		menu.Append(1, redraw->GetLabel())->Enable(redraw->IsEnabled());
		menu.Append(2, reset_outline->GetLabel())->Enable(reset_outline->IsEnabled());
		menu.Append(3, fit->GetLabel())->Enable(fit->IsEnabled());
		menu.Append(4, _("Advanced..."));
		switch (bar->GetPopupMenuSelectionFromUser(menu)) {
			case 1: ResetOutline(false); break;
			case 2: ResetOutline(true); break;
			case 3: toggle_fit(); break;
			case 4: ShowAdvanced(); break;
		}
	});
	more = button(_("Settings..."), [this] { ShowActions(); });
	bar->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
		RefreshBar();
		event.Skip();
	});
	bar->SetSizer(row);
	bar->SetMinSize(wxSize(1, row->CalcMin().y));
	changed = editor->changed.Connect(&VisualToolMotionTrack::RefreshBar, this);
	if (StaticMode())
		RebindPerspective(SelectedLineMatchesSource() && editor->static_state.IsModified()
			? PerspectiveRebindMode::PreserveTarget : PerspectiveRebindMode::AcceptCurrent, true);
	RefreshBar();
	box->ShowPlaneBar(bar, true);
}

bool VisualToolMotionTrack::StaticMode() const {
	if (!editor->session) return true;
	auto *line = c->GetCore().selectionController->GetActiveLine();
	return editor->static_index && editor->static_index == editor->apply_source_.BoundIndex(line);
}

void VisualToolMotionTrack::ChangeBinding() {
	bool const make_static = binding->GetSelection() == 1;
	if (make_static == StaticMode() || !editor->session || editor->analyze_running_) return RefreshBar();
	CancelGesture();
	if (make_static) {
		auto core = c->GetCore();
		core.videoController->Stop();
		auto const index = editor->apply_source_.BoundIndex(active_line);
		auto const capture = CurrentPerspectiveApplyContext();
		if (!active_line || !index || !capture || editor->static_index || editor->apply_source_.Applied()
			|| active_line != core.selectionController->GetActiveLine() || editor->rejected.contains(*index)
			|| frame_number != core.videoController->GetPresentedFrameN() || frame_number != core.videoController->GetFrameN())
			return RefreshBar();
		auto target = editor->TargetAt(*index, frame_number);
		if (!target) {
			c->ShowStatus(from_wx(_("Select a tracked frame with a visible subtitle outline.")));
			return RefreshBar();
		}
		for (auto& p : *target) {
			p.x /= capture->output_mapping.scale_x;
			p.y /= capture->output_mapping.scale_y;
		}
		editor->static_index = index;
		locked = false;
		interval.reset();
		ResetView();
		RebindPerspective(PerspectiveRebindMode::AcceptCurrent, true);
		if (editor->static_state.IsEditable()) {
			auto error = editor->static_state.ReplaceTarget(*target);
			if (error != perspective::PerspectiveQuadEditError::None) perspective_diagnostic = LocalizedQuadEditError(error);
			UpdatePerspectivePreview();
		}
	}
	else {
		editor->static_index.reset();
		editor->static_checkpoint.reset();
		ClearPerspectiveBinding();
	}
	SelectText(true);
}

void VisualToolMotionTrack::RestoreTracking() {
	auto const track = editor->CaptureForOverlay();
	if (!track || editor->analyze_running_) return;
	model->SetSelection(track->model == TrackModel::Translation ? 0 : track->model == TrackModel::Similarity ? 1
		: track->model == TrackModel::Affine ? 2 : 3);
	direction->SetSelection(static_cast<int>(track->direction));
	UpdateSettings();
}

void VisualToolMotionTrack::UpdateSettings() {
	editor->model = model->GetSelection();
	editor->direction = direction->GetSelection();
	OPT_SET("Tool/Motion Track/Direction")->SetInt(editor->direction);
	OPT_SET("Tool/Motion Track/Model")->SetInt(editor->model);
	if (!editor->session) return;
	// Model and direction describe the next analysis. Its settings alone
	// cannot change the already verified output of the accepted track.
	if (editor->plan) RefreshBar();
	else editor->RefreshPlan();
}

void VisualToolMotionTrack::SelectText(bool text) {
	CancelGesture();
	editing_text = text;
	if (!text) editor->region_visible = true;
	RefreshBar();
	parent->SetFocus();
	parent->Render();
}

void VisualToolMotionTrack::UndoRepair() {
	CancelGesture();
	if (editor->repair_history.empty()) return;
	editor->repairs = std::move(editor->repair_history.back());
	editor->repair_history.pop_back();
	editor->RefreshPlan();
}

void VisualToolMotionTrack::ResetLayout() {
	CancelGesture();
	auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine());
	if (!index) return;
	editor->layouts.erase(*index);
	editor->rejected.erase(*index);
	editor->RefreshPlan();
}

void VisualToolMotionTrack::ToggleLock() {
	CancelGesture();
	locked = !locked;
	RefreshBar();
	parent->Render();
}

bool VisualToolMotionTrack::CanApply() const {
	if (editor->analyze_running_ || gesture.IsGestureActive() || roi_controller.Active()) return false;
	if (StaticMode()) return CanApplyPerspective();
	return editor->CanApplyTrack();
}

void VisualToolMotionTrack::Apply() {
	if (!SubtitleRowsReady() || !CanApply()) return;
	if (StaticMode() && frame_number != c->GetCore().videoController->GetPresentedFrameN()) return;
	if (!StaticMode()) editor->Apply();
	else ApplyPerspective();
}

void VisualToolMotionTrack::RefreshBar() {
	if (!bar) return;
	auto snapshot = editor->CaptureForOverlay();
	bool const running = editor->analyze_running_;
	model->SetSelection(editor->model);
	direction->SetSelection(editor->direction);
	bool const available = !editor->bound_outlines.empty();
	bool const single = StaticMode() && editing_text;
	bool const detached = snapshot && single;
	auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine());
	binding->Show(snapshot && editing_text && index && !editor->apply_source_.Applied());
	binding->SetSelection(detached ? 1 : 0);
	// Reserve space for the selected label. The longer whole-line warning belongs in the popup.
	binding->SetMinSize(wxSize(binding->GetTextExtent(binding->GetStringSelection()).x + bar->FromDIP(36), -1));
	binding->Enable(!running && (detached || (!editor->static_index && index && active_line && !editor->stale_layout && !editor->rejected.contains(*index))));
	restore->Show(snapshot && !detached && !MotionTrackSettingsMatch(*snapshot, editor->SelectedDirection(), editor->SelectedModel()));
	restore->Enable(!running);
	mode->Show(!detached);
	redraw->Show(single);
	reset_outline->Show(single);
	fit->Show(single);
	advanced->Show(single);
	more->Show(!single);
	if (gesture.IsGestureActive() && gesture_generation != editor->plan_generation) CancelGesture();
	mode->Enable(!running);
	if (!editing_text) {
		locked = false;
		interval.reset();
	}
	repair->Show(snapshot && editing_text && !single && available);
	repair->SetLabel(interval ? _("Whole track") : _("Repair range"));
	undo->Show(!single && !editor->repair_history.empty());
	lock->Show(snapshot && editing_text && !single && available);
	lock->Enable(parent->CanLockPlaneView());
	lock->SetLabel(locked ? _("Unlock view") : _("Lock view"));
	lock->SetToolTip(_("Preview only. Requires paused OpenGL video with combined subtitles."));
	mode->SetLabel(!editing_text ? _("Adjust text") : editor->region_visible ? _("Select region") : _("Add tracking"));
	previous->Show(!single && !editor->issues.empty());
	next->Show(!single && !editor->issues.empty());
	reset->Show(!single && index && (editor->rejected.contains(*index) || editor->layouts.contains(*index)));
	model->Show(!editing_text);
	direction->Show(!editing_text);
	analyze->Show(!editing_text);
	analyze->Enable(!running);
	update->Show(!single && editor->stale_layout && !editor->layout_timer.IsRunning());
	apply->Enable(CanApply());
	if (single) {
		bool const editable = active_line && editor->static_state.IsEditable() && !IsPerspectiveInteractionActive();
		redraw->Enable(editable && editor->static_state.HasTarget());
		reset_outline->Enable(editable && editor->static_state.CanInitializeFromCurrent());
		fit->Enable(editable);
		fit->SetLabel(fit_text_to_target ? _("Fit text") : _("Keep font size"));
		wxString message = to_wx(LocalizedDiagnostic());
		if (message.empty()) {
			if (CanApplyPerspective()) {
				auto const& target = *editor->static_state.Target();
				auto const distance = aegisub::visual_measure::DrawnDeviation(*perspective_plan, target,
					perspective_plan->Source().context);
				double const ratio = std::sqrt(std::abs(perspective::SignedArea(perspective_plan->ResultQuad())
					/ perspective::SignedArea(target)));
				message = std::abs(ratio - 1) > 0.01
					? wxString::Format(_("Size %.1f%% of target, deviation %.2f px"), 100 * ratio, distance)
					: wxString::Format(_("Ready to apply (deviation %.2f px)"), distance);
			}
			else if (!editor->static_state.HasTarget()) message = _("Drag to draw an outline");
			else message = _("Tab selects a handle. Shift + arrows nudges by 0.1 px. Hold Z to magnify or H to hide guides.");
		}
		if (status->GetLabel() != message) {
			status->SetLabel(message);
			status->SetToolTip(message);
		}
		if (bar->GetSizer()->CalcMin().x + bar->FromDIP(80) > bar->GetClientSize().x) {
			redraw->Hide();
			reset_outline->Hide();
			fit->Hide();
		}
		bar->Layout();
		return;
	}
	wxString message = to_wx(editor->diagnostic);
	if (message.empty() && !editor->issues.empty()) {
		auto const& issue = editor->issues[editor->issue.value_or(0)];
		message = wxString::Format(issue.held ? _("Line %d held on frames %d–%d") : _("Line %d missing frames %d–%d"),
			static_cast<int>(issue.line + 1), issue.range.first, issue.range.last);
	}
	if (message.empty()) {
		if (running) message = _("Tracking...");
		else if (!snapshot) message = _("Select a textured area that moves with the text.");
		else if (editor->static_index) message = _("Return to the static line and choose Follow track before applying the group.");
		else if (editor->stale_layout) message = _("Subtitles changed. Update the layout to keep the track.");
		else if (!MotionTrackSettingsMatch(*snapshot, editor->SelectedDirection(), editor->SelectedModel()))
			message = _("Restore the previous model and direction or track again.");
		else if (!index) message = _("Select a line in the tracked group to apply the result.");
		else if (editor->roi_changed) message = _("Region changed. Preview still uses the last track.");
		else if (editor->plan_preview_ && !available) message = _("Position preview only (font not measured)");
		else if (apply->IsEnabled()) message = _("Ready to apply");
		else message = _("Choose a larger textured region and try again.");
	}
	more->SetLabel(snapshot ? _("...") : _("Settings..."));
	if (snapshot) {
		wxWindow *secondary[]{previous, next, direction, model, undo, repair, reset, lock};
		for (auto *item : secondary) {
			if (bar->GetSizer()->CalcMin().x + bar->FromDIP(binding->IsShown() ? 36 : 125) <= bar->GetClientSize().x) break;
			item->Hide();
		}
	}
	status->SetLabel(message);
	status->SetToolTip(message);
	bar->Layout();
}

void VisualToolMotionTrack::ShowActions() {
	if (!editor->CaptureForOverlay()) return ShowSettings();
	wxMenu menu;
	menu.Append(1, _("Settings..."));
	menu.Append(2, _("Try tracking"));
	if (interval) menu.Append(3, _("Retrack range..."));
	if (!editor->issues.empty()) {
		menu.Append(4, _("Previous issue"));
		menu.Append(5, _("Next issue"));
	}
	if (!editor->repair_history.empty()) menu.Append(6, _("Undo repair"));
	auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine());
	if (index && (editor->rejected.contains(*index) || editor->layouts.contains(*index))) menu.Append(7, _("Reset layout"));
	if (editing_text) menu.Append(8, lock->GetLabel())->Enable(lock->IsEnabled());
	if (editing_text && !repair->IsShown() && !editor->bound_outlines.empty()) menu.Append(32, repair->GetLabel());
	menu.Append(9, _("Start tracking"));
	if (editing_text) menu.Append(30, _("Use this frame as the line reference"));
	if (!editor->apply_source_.Applied()) menu.AppendCheckItem(31, _("Fit new text to the previous outline"))->Check(editor->fit_layout);
	for (auto *choice : {model, direction}) {
		auto *sub = new wxMenu;
		for (unsigned i = 0; i < choice->GetCount(); ++i)
			sub->AppendRadioItem((choice == model ? 10 : 20) + i, choice->GetString(i))->Check(static_cast<int>(i) == choice->GetSelection());
		menu.AppendSubMenu(sub, choice->GetName());
	}
	int const id = bar->GetPopupMenuSelectionFromUser(menu);
	switch (id) {
		case 1: return ShowSettings();
		case 2: return editor->Trial(interval);
		case 3: if (interval) editor->Retrack(*interval, agreement); return;
		case 4: return editor->JumpIssue(true);
		case 5: return editor->JumpIssue(false);
		case 6: return UndoRepair();
		case 7: return ResetLayout();
		case 8: return ToggleLock();
		case 9: return editor->Analyze();
		case 30: return editor->BindCurrentFrame();
		case 31: editor->fit_layout = !editor->fit_layout; return;
		case 32: return SelectInterval();
	}
	if (id >= 10 && id < 23) {
		auto *choice = id < 20 ? model : direction;
		choice->SetSelection(id % 10);
		UpdateSettings();
	}
}

void VisualToolMotionTrack::SelectInterval() {
	CancelGesture();
	if (interval) interval.reset();
	else {
		auto snapshot = editor->CaptureForOverlay();
		if (!snapshot) return;
		auto const generation = editor->plan_generation;
		auto const domain = snapshot->direction_domain;
		if (domain.last - domain.first < 2) return;
		wxDialog dialog(bar, wxID_ANY, _("Repair range"));
		auto *layout = new wxBoxSizer(wxVERTICAL);
		auto spin = [&](wxString const& label, int value) {
			layout->Add(new wxStaticText(&dialog, wxID_ANY, label), 0, wxALL, 6);
			auto *field = new wxSpinCtrl(&dialog);
			field->SetRange(domain.first, domain.last);
			field->SetValue(value);
			layout->Add(field, 0, wxEXPAND | wxALL, 6);
			return field;
		};
		auto *first = spin(_("First fixed frame"), domain.first);
		auto *last = spin(_("Last fixed frame"), domain.last);
		layout->Add(new wxStaticText(&dialog, wxID_ANY, _("Maximum disagreement (px)")), 0, wxALL, 6);
		auto *threshold = new wxSpinCtrlDouble(&dialog);
		threshold->SetRange(0.01, 10);
		threshold->SetDigits(2);
		threshold->SetIncrement(0.1);
		threshold->SetValue(agreement);
		layout->Add(threshold, 0, wxEXPAND | wxALL, 6);
		layout->Add(dialog.CreateButtonSizer(wxOK | wxCANCEL), 0, wxALL, 6);
		dialog.SetSizerAndFit(layout);
		if (dialog.ShowModal() != wxID_OK || generation != editor->plan_generation) return;
		if (last->GetValue() - first->GetValue() < 2) {
			context->ShowStatus(from_wx(_("Leave at least one frame between the two fixed frames.")));
			return;
		}
		agreement = threshold->GetValue();
		interval = FrameInterval{.first = first->GetValue(), .last = last->GetValue()};
	}
	RefreshBar();
	parent->Render();
}

void VisualToolMotionTrack::ShowSettings() {
	auto *video = context->GetCore().videoController.get();
	video->Stop();
	int const frame = video->GetPresentedFrameN();
	auto const generation = editor->analysis_generation;
	auto roi = editor->roi_draft;
	if (auto snap = editor->CaptureForOverlay()) roi = MapRoiToFrame(*snap, frame, roi, editor->roi_anchor_);
	wxDialog dialog(bar, wxID_ANY, _("Tracking settings"));
	auto *layout = new wxBoxSizer(wxVERTICAL);
	auto *fields = new wxFlexGridSizer(2, 5, 8);
	auto label = [&](wxString const& name) {
		// Windows associates the preceding static label with each native spin control.
		fields->Add(new wxStaticText(&dialog, wxID_ANY, name), 0, wxALIGN_CENTER_VERTICAL);
	};
	auto spin = [&](wxString const& name, int value, int lo, int hi) {
		label(name);
		auto *control = new wxSpinCtrl(&dialog);
		control->SetRange(std::min(lo, value), std::max(hi, value));
		control->SetValue(value);
		fields->Add(control, 0, wxEXPAND);
		return control;
	};
	auto *x = spin(_("ROI X"), roi.x, 0, 32767);
	auto *y = spin(_("ROI Y"), roi.y, 0, 32767);
	auto *w = spin(_("ROI W"), roi.w, roi::RoiMinSide, roi::RoiMaxSide);
	auto *h = spin(_("ROI H"), roi.h, roi::RoiMinSide, roi::RoiMaxSide);
	auto& options = editor->options;
	label(_("Output"));
	auto *mode = new wxComboBox(&dialog, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
	mode->Append(_("Compact"));
	mode->Append(_("Exact"));
	mode->SetSelection(options.mode == ApplyMode::Exact ? 1 : 0);
	fields->Add(mode, 0, wxEXPAND);
	label(_("Allowed deviation (px)"));
	auto *epsilon = new wxSpinCtrlDouble(&dialog);
	epsilon->SetRange(0.01, 10);
	epsilon->SetDigits(2);
	epsilon->SetIncrement(0.01);
	epsilon->SetValue(options.compact_epsilon);
	fields->Add(epsilon, 0, wxEXPAND);
	auto *digits = spin(_("Position decimals"), options.position_decimals, 0, 6);
	auto *smooth = spin(_("Smooth frames"), options.smooth_frames, 0, 15);
	auto check = [&](wxString const& name, bool enabled) {
		label(name);
		auto *control = new wxCheckBox(&dialog, wxID_ANY, wxString());
		control->SetValue(enabled);
		fields->Add(control, 0, wxEXPAND);
		return control;
	};
	auto *refresh = check(_("Template refresh"), editor->template_refresh);
	auto *stabilize = check(_("Reduce trajectory jitter"), options.stabilization.enable);
	auto *growth = check(_("Scale border, shadow and blur"), options.scale_border);
	auto *fade = check(_("Write fade tags"), options.apply_fad);
	smooth->Enable(editor->model == 0);
	refresh->Enable(editor->model == 0);
	stabilize->Enable(editor->model <= 1);
	fade->Enable(editor->model == 0);
	auto availability = [&] {
		epsilon->Enable(mode->GetSelection() == 0);
		growth->Enable(editor->model == 1 && mode->GetSelection() == 1);
	};
	availability();
	BindDialogOptionChanges(*mode, DialogOptionControl::Choice, availability);
	layout->Add(fields, 0, wxALL, 10);
	auto *suggest = new wxButton(&dialog, wxID_ANY, _("Suggest region from text"));
	suggest->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
		auto region = editor->SuggestedRegion();
		if (!region) {
			wxMessageBox(_("Choose a smaller textured area inside the video on the same plane as the text."),
				_("Tracking settings"), wxOK | wxICON_INFORMATION, &dialog);
			return;
		}
		x->SetValue(region->x);
		y->SetValue(region->y);
		w->SetValue(region->w);
		h->SetValue(region->h);
	});
	layout->Add(suggest, 0, wxLEFT, 10);
	auto *trial = new wxButton(&dialog, wxID_ANY, _("Try tracking"));
	trial->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { dialog.EndModal(wxID_EXECUTE); });
	layout->Add(trial, 0, wxLEFT, 10);
	auto *export_btn = new wxButton(&dialog, wxID_ANY, _("Export debug data..."));
	auto const track = editor->CaptureForOverlay();
	export_btn->Enable(editor->plan && track && MotionTrackSettingsMatch(*track, editor->SelectedDirection(), editor->SelectedModel()));
	export_btn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { dialog.EndModal(wxID_SAVE); });
	layout->Add(export_btn, 0, wxLEFT, 10);
	layout->Add(dialog.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
	dialog.SetSizerAndFit(layout);
	int const result = dialog.ShowModal();
	if ((result != wxID_OK && result != wxID_SAVE && result != wxID_EXECUTE) || generation != editor->analysis_generation) return;
	if (x->GetValue() != roi.x || y->GetValue() != roi.y || w->GetValue() != roi.w || h->GetValue() != roi.h) {
		if (frame < 0 || frame != video->GetPresentedFrameN()) return;
		editor->SetOverlayRoi({.x = x->GetValue(), .y = y->GetValue(), .w = w->GetValue(), .h = h->GetValue()}, true);
		RefreshBar();
		parent->Render();
	}
	editor->template_refresh = refresh->GetValue();
	OPT_SET("Tool/Motion Track/Template Refresh")->SetBool(editor->template_refresh);
	auto const selected_mode = mode->GetSelection() == 1 ? ApplyMode::Exact : ApplyMode::Compact;
	if (options.mode != selected_mode || options.compact_epsilon != epsilon->GetValue()
		|| options.position_decimals != digits->GetValue() || options.smooth_frames != smooth->GetValue()
		|| options.stabilization.enable != stabilize->GetValue() || options.scale_border != growth->GetValue()
		|| options.apply_fad != fade->GetValue()) {
		options.mode = selected_mode;
		options.compact_epsilon = epsilon->GetValue();
		options.position_decimals = digits->GetValue();
		options.smooth_frames = smooth->GetValue();
		options.stabilization.enable = stabilize->GetValue();
		options.scale_border = growth->GetValue();
		options.apply_fad = fade->GetValue();
		OPT_SET("Tool/Motion Track/Apply Mode")->SetInt(mode->GetSelection());
		OPT_SET("Tool/Motion Track/Compact Error")->SetDouble(options.compact_epsilon);
		OPT_SET("Tool/Motion Track/Position Decimals")->SetInt(options.position_decimals);
		OPT_SET("Tool/Motion Track/Smooth Frames")->SetInt(options.smooth_frames);
		OPT_SET("Tool/Motion Track/Stabilize")->SetBool(options.stabilization.enable);
		OPT_SET("Tool/Motion Track/Scale Border Shadow Blur")->SetBool(options.scale_border);
		OPT_SET("Tool/Motion Track/Apply Fad")->SetBool(options.apply_fad);
		editor->RefreshPlan();
	}
	if (result == wxID_SAVE) editor->ExportDebug();
	if (result == wxID_EXECUTE) editor->Trial(interval);
}

void VisualToolMotionTrack::ResetView() {
	view = {};
	if (lock && lock->IsEnabled() != parent->CanLockPlaneView()) lock->Enable(parent->CanLockPlaneView());
}

std::optional<VisualToolMotionTrack::PlaneView> VisualToolMotionTrack::PrepareView(int frame) {
	if (!locked || !editing_text) return std::nullopt;
	auto track = editor->CaptureForOverlay();
	if (!track) return std::nullopt;
	auto pose = roi::LockedView(*track, frame);
	if (!pose) return std::nullopt;
	view = *pose;
	return PlaneView{.transform = perspective::Matrix3(view.inverse.matrix), .width = track->storage_width, .height = track->storage_height};
}

roi::OverlaySnapshot VisualToolMotionTrack::CaptureOverlay(int frame) const {
	roi::OverlaySnapshot snapshot;
	snapshot.viewport.origin = video_pos;
	snapshot.viewport.extent = video_res;
	snapshot.identity.frame = frame;
	snapshot.editing_pose = roi_controller.CapturedPose();
	if (editor->session && StaticMode()) return snapshot;
	snapshot.track = editor->CaptureForOverlay();
	snapshot.plan = editor->plan_preview_;
	snapshot.active_line = editor->apply_source_.BoundIndex(context->GetCore().selectionController->GetActiveLine());
	snapshot.editing_text = editing_text;
	snapshot.repair = interval;
	snapshot.view = view;
	if (snapshot.active_line) {
		auto const index = *snapshot.active_line;
		snapshot.draft = editor->TargetAt(index, frame, !compare || !interval);
		if (auto it = editor->rejected.find(index); it != editor->rejected.end() && it->second.frame == frame && !editor->stale_layout)
			snapshot.draft = it->second.target;
		if (gesture.IsGestureActive() && gesture_frame == frame && gesture_line == index)
			snapshot.draft = gesture.Target();
	}
	if (editor->region_visible) snapshot.roi = editor->roi_draft;
	snapshot.anchor = editor->roi_anchor_;
	if (auto *provider = context->GetCore().project->VideoProvider()) {
		snapshot.identity.source_id = reinterpret_cast<std::uintptr_t>(provider);
		snapshot.identity.generation = provider->GetRawVideoIdentity().generation;
		snapshot.viewport.storage_width = provider->GetWidth();
		snapshot.viewport.storage_height = provider->GetHeight();
	}
	if (snapshot.track && snapshot.track->storage_width > 0 && snapshot.track->storage_height > 0) {
		snapshot.viewport.storage_width = snapshot.track->storage_width;
		snapshot.viewport.storage_height = snapshot.track->storage_height;
	}
	return snapshot;
}

void VisualToolMotionTrack::OnMouseEvent(wxMouseEvent& event) {
	if (editor->analyze_running_) return;
	if (event.LeftDown()) context->GetCore().videoController->Stop();
	auto snapshot = CaptureOverlay(context->GetCore().videoController->GetPresentedFrameN());
	if (snapshot.identity.frame < 0 || snapshot.identity.frame != context->GetCore().videoController->GetFrameN()) {
		CancelGesture();
		parent->Render();
		return;
	}
	auto const position = event.GetPosition();
	Vector2D const point(position.x, position.y);
	using namespace perspective;
	auto storage = roi::CanvasToStorage(snapshot.viewport, point);
	if (storage) storage = roi::PoseToStorage(snapshot.view, *storage);
	PerspectiveQuadHandle handle = PerspectiveQuadHandle::None;
	if (event.LeftDown()) {
		parent->SetFocus();
		if (snapshot.draft) {
			auto canvas = *snapshot.draft;
			for (auto& corner : canvas) {
				auto mapped = roi::PoseToAnchor(snapshot.view, {static_cast<float>(corner.x), static_cast<float>(corner.y)});
				if (!mapped) return;
				corner.x = video_pos.X() + mapped->X() * video_res.X() / snapshot.viewport.storage_width;
				corner.y = video_pos.Y() + mapped->Y() * video_res.Y() / snapshot.viewport.storage_height;
			}
			handle = HitTestPerspectiveQuad(canvas, {.x = point.X(), .y = point.Y()}, parent->FromDIP(8));
		}
		else if (!snapshot.track && editor->static_state.Target()) {
			auto canvas = *editor->static_state.Target();
			for (auto& corner : canvas) {
				auto pos = VisualGuideToCanvas(ToGuidePoint(corner), parent->GetVisualGuideViewport());
				corner = {.x = pos.X(), .y = pos.Y()};
			}
			handle = HitTestPerspectiveQuad(canvas, {.x = point.X(), .y = point.Y()}, 8 * UiScale());
		}
		bool const hit_text = handle != PerspectiveQuadHandle::None;
		bool const hit_region = snapshot.roi && roi::HitRegion(snapshot, point) != roi::RoiGrab::None;
		if (!locked && hit_text != hit_region && editing_text != hit_text) SelectText(hit_text);
	}
	if (editing_text && !snapshot.track) return StaticMouse(event);
	if (editing_text) {
		int const frame = snapshot.identity.frame;
		if (!storage || !snapshot.active_line || !snapshot.draft ||
			(gesture.IsGestureActive() && (gesture_frame != frame || gesture_line != snapshot.active_line))) {
			CancelGesture();
			return;
		}
		Vec2 const pointer{.x = storage->X(), .y = storage->Y()};
		if (event.LeftDown()) {
			if (handle == PerspectiveQuadHandle::None || gesture.Bind({}, true, false) != PerspectiveQuadEditError::None ||
				gesture.ReplaceTarget(*snapshot.draft) != PerspectiveQuadEditError::None ||
				gesture.BeginGesture(handle, pointer) != PerspectiveQuadEditError::None) return;
			gesture_start = *snapshot.draft;
			gesture_generation = editor->plan_generation;
			gesture_frame = frame;
			gesture_line = *snapshot.active_line;
			if (!parent->HasCapture()) parent->CaptureMouse();
		}
		else if (gesture.IsGestureActive() && (event.Dragging() || event.LeftUp())) {
			if (gesture.UpdateGesture(pointer, {.axis_locked = event.ShiftDown(), .symmetric = event.CmdDown()}) != PerspectiveQuadEditError::None) {
				CancelGesture();
				return;
			}
			if (event.LeftUp()) {
				if (parent->HasCapture()) parent->ReleaseMouse();
				if (gesture.FinishGesture() == PerspectiveQuadEditError::None &&
					!std::ranges::equal(*gesture.Target(), gesture_start, [](Vec2 a, Vec2 b) { return (a - b).SquareLength() == 0; }))
					editor->EditLayout(gesture_line, frame, *gesture.Target(), interval);
			}
			parent->Render();
		}
		return;
	}
	if (roi_controller.Active() && !roi::CanvasToStorage(snapshot.viewport, point)) {
		EndRoiDrag();
		parent->Render();
		return;
	}
	roi::InteractionResult result;
	if (event.LeftDown()) {
		result = roi_controller.Press(snapshot, point);
		if (roi_controller.Active()) {
			roi_changed_before_drag = editor->roi_changed;
			roi_before_drag = editor->roi_draft;
			anchor_before_drag = editor->roi_anchor_;
		}
	}
	else if (event.LeftUp())
		result = roi_controller.Release(snapshot, point);
	else if (event.Dragging())
		result = roi_controller.Move(snapshot, point);
	if (result.cancelled) {
		EndRoiDrag();
		parent->Render();
		return;
	}
	if (result.edit) {
		editor->SetOverlayRoi(result.edit->roi, result.edit->reanchor);
		editor->roi_changed = editor->session != nullptr;
		parent->Render();
	}
	if (event.LeftUp()) {
		roi_before_drag.reset();
		RefreshBar();
	}
	if (result.handled) {
		mouse_pos = point;
		if (roi_controller.Active()) {
			if (!parent->HasCapture())
				parent->CaptureMouse();
		}
		else if (parent->HasCapture())
			parent->ReleaseMouse();
	}
	event.Skip(!result.handled);
}

void VisualToolMotionTrack::OnDisplayAreaChanged() {
	CancelGesture();
}

void VisualToolMotionTrack::OnFocusLost(wxFocusEvent& event) {
	magnifier.reset();
	if (compare || hide_guides) {
		compare = hide_guides = false;
		parent->Render();
	}
	event.Skip();
}

void VisualToolMotionTrack::OnKeyUp(wxKeyEvent& event) {
	if (event.GetKeyCode() == 'Z' || event.GetKeyCode() == WXK_SHIFT) magnifier.reset();
	if (event.GetKeyCode() == 'H') hide_guides = false;
	else if (event.GetKeyCode() == 'C') compare = false;
	else { event.Skip(); return; }
	parent->Render();
}

bool VisualToolMotionTrack::OnKeyDown(wxKeyEvent& event) {
	if (!event.HasAnyModifiers() && (event.GetKeyCode() == 'H' || (interval && event.GetKeyCode() == 'C'))) {
		if (event.GetKeyCode() == 'H') hide_guides = true;
		else compare = true;
		parent->Render();
		return true;
	}
	if (!parent->HasFocus() && !parent->HasCapture()) return false;
	if (StaticKey(event)) return true;
	if ((event.GetKeyCode() == WXK_RETURN || event.GetKeyCode() == WXK_NUMPAD_ENTER) && !event.HasAnyModifiers() && CanApply()) {
		Apply();
		return true;
	}
	if (event.GetKeyCode() != WXK_ESCAPE) return false;
	if (!gesture.IsGestureActive() && !IsPerspectiveInteractionActive() && !roi_controller.Active()) {
		if (auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine()); !StaticMode() && index && editor->rejected.erase(*index)) {
			editor->RefreshPlan();
		}
		else if (StaticMode() && editor->static_state.IsEditable()) {
			if (editor->static_checkpoint && !perspective_plan) {
				(void)editor->static_state.ReplaceTarget(*editor->static_checkpoint);
				UpdatePerspectivePreview();
				RefreshBar();
			}
			else ResetOutline(true);
		}
		else return false;
	}
	CancelGesture();
	parent->Render();
	return true;
}

void VisualToolMotionTrack::CancelGesture() {
	CancelPerspectiveInteraction(false);
	gesture.Clear();
	EndRoiDrag();
}

void VisualToolMotionTrack::EndRoiDrag() {
	if (roi_before_drag && editor->region_visible) {
		editor->roi_changed = roi_changed_before_drag;
		editor->roi_draft = *roi_before_drag;
		editor->roi_anchor_ = anchor_before_drag;
	}
	roi_before_drag.reset();
	roi_controller.CaptureLost();
	if (parent->HasCapture())
		parent->ReleaseMouse();
}

void VisualToolMotionTrack::OnMouseCaptureLost(wxMouseCaptureLostEvent& event) {
	CancelPerspectiveInteraction(false);
	gesture.Clear();
	EndRoiDrag();
	VisualToolBase::OnMouseCaptureLost(event);
	parent->Render();
}

void VisualToolMotionTrack::DrawOverlay(VideoOverlayDrawContext& draw) {
	if (hide_guides) return;
	if (StaticMode() && parent->ComposingFrame() == frame_number) {
		DrawPerspective(draw);
		if (handle_latency) handle_latency->SetDetails(coalesced_inputs);
		handle_latency.reset();
		release_latency.reset();
		coalesced_inputs = 0;
	}
	auto overlay = CaptureOverlay(parent->ComposingFrame());
	roi::DrawOverlay(draw, overlay, {.primary = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor(), .secondary = OPT_GET("Colour/Visual Tools/Lines Secondary")->GetColor()});
}

double VisualToolMotionTrack::UiScale() const {
	return std::max(1.0, GetWindowScaleFactor(parent));
}

std::string VisualToolMotionTrack::LocalizedDiagnostic() const {
	if (auto const& validation = editor->static_state.Validation();
		validation && !*validation)
		return LocalizedGeometryError(validation->error);
	return perspective_diagnostic;
}

bool VisualToolMotionTrack::IsInsideVideoViewport(Vector2D point) const {
	auto const& viewport = parent->GetVisualGuideViewport();
	return IsVisualGuideViewportMappable(viewport)
		&& point.X() >= viewport.canvas_x
		&& point.Y() >= viewport.canvas_y
		&& point.X() <= viewport.canvas_x + viewport.canvas_width
		&& point.Y() <= viewport.canvas_y + viewport.canvas_height;
}

std::optional<perspective::Vec2> VisualToolMotionTrack::CurrentPerspectivePoint() const {
	auto point = CanvasToVisualGuide(mouse_pos, parent->GetVisualGuideViewport());
	if (!point)
		return std::nullopt;
	return ToPerspectivePoint(*point);
}

std::string VisualToolMotionTrack::UnreachableTargetDiagnostic() const {
	return aegisub::visual_measure::UnreachableTargetDiagnostic(perspective_no_feasible_reason,
																perspective_no_feasible_metrics, perspective_decimal_places);
}

void VisualToolMotionTrack::ClearPerspectivePreview() {
	++preview_revision;
	perspective_plan.reset();
	perspective_no_feasible_reason = perspective::NoFeasibleReason::None;
	perspective_no_feasible_metrics.reset();
	perspective_preview.reset();
}

void VisualToolMotionTrack::UpdatePerspectivePreview() {
	// Reset before any early return: every exit path must leave the Apply gate
	// closed unless the solve below explicitly proves the target reachable.
	ClearPerspectivePreview();
	// A diagnostic from Apply or from rebinding is more specific than anything
	// this can say, so only the solver-owned slot is refreshed here.
	bool const owns_diagnostic = perspective_diagnostic.empty()
		|| perspective_diagnostic_depends_on_solver_options;
	if (owns_diagnostic) {
		perspective_diagnostic.clear();
		perspective_diagnostic_depends_on_solver_options = false;
	}

	if (!StaticMode() || !active_line || !editor->static_source
		|| !editor->static_state.IsBound() || !editor->static_state.IsEditable()
		|| !editor->static_state.IsModified())
		return;
	auto const& target = editor->static_state.Target();
	if (!target)
		return;
	// An invalid quad already has its own live message; solving it would only
	// restate a geometry error the user is mid-gesture on.
	auto const& validation = editor->static_state.Validation();
	if (!validation || !*validation)
		return;
	auto const context = CurrentPerspectiveApplyContext();
	if (!context)
		return;

	aegisub::visual_measure::PerspectiveOptions const options{
			.fit_text = fit_text_to_target, .best_fit = best_fit, .fax_frz_only = fax_frz_only,
			.decimal_places = perspective_decimal_places, .shape_tolerance = perspective_shape_tolerance,
			.edge_anchor = perspective_edge_anchor};
	if (IsPerspectiveInteractionActive()) {
		if (preview_running) return;
		preview_running = true;
		auto const revision = preview_revision;
		agi::dispatch::Background().Async([this, revision, source = *editor->static_source, quad = *target,
			mapping = context->output_mapping, options, lifetime = agi::ui::WeakLifetime(preview_lifetime)] {
			auto solved = aegisub::visual_measure::SolvePerspectivePreview(source, quad, mapping, options);
			agi::ui::MainAsyncIfAlive(lifetime, [this, revision, solved] {
				preview_running = false;
				if (!SubtitleRowsReady() || !editor->static_state.IsGestureActive()) return;
				if (revision != preview_revision) {
					UpdatePerspectivePreview();
					return;
				}
				perspective_preview = solved.reachable;
				if (solved.error == perspective::SolverError::NoFeasibleCandidate
					&& (perspective_diagnostic.empty() || perspective_diagnostic_depends_on_solver_options)) {
					perspective_no_feasible_reason = solved.no_feasible_reason;
					perspective_no_feasible_metrics = solved.no_feasible_metrics;
					perspective_diagnostic = UnreachableTargetDiagnostic();
					perspective_diagnostic_depends_on_solver_options = true;
				}
				RefreshBar();
				parent->RenderToolFeedback();
			});
		});
		return;
	}

	// Capture, text measurement and readback require the live UI document.
	auto planned = editor->PlanStatic(*context, options);
	if (planned) {
		editor->static_checkpoint = *target;
		perspective_preview = planned.plan->ResultQuad();
		perspective_plan = std::move(planned.plan);
	}
	else if (owns_diagnostic) {
		if (planned.error == perspective::PerspectivePlanError::NoChange)
			perspective_diagnostic = from_wx(_("The outline already matches the written tags."));
		else if (planned.solver_error == perspective::SolverError::NoFeasibleCandidate) {
			perspective_no_feasible_reason = planned.solver_no_feasible_reason;
			perspective_no_feasible_metrics = planned.solver_no_feasible_metrics;
			perspective_diagnostic = UnreachableTargetDiagnostic();
		}
		else
			perspective_diagnostic = DescribePerspectiveFailure(planned);
		perspective_diagnostic_depends_on_solver_options = true;
	}
}

void VisualToolMotionTrack::BeginPerspectiveInteraction() {
	auto const point = CurrentPerspectivePoint();
	auto const& viewport = parent->GetVisualGuideViewport();
	if (!point || !editor->static_state.IsEditable()
		|| (editor->static_state.IsBound() && !active_line)
		|| !IsVisualGuideViewportMappable(viewport)
		|| !IsInsideVideoViewport(mouse_pos))
		return;

	// A previous Apply failure describes the old target. Once the user starts
	// repairing or replacing it, let live validation own the toolbar message.
	bool const had_diagnostic = !perspective_diagnostic.empty();
	perspective_diagnostic.clear();
	perspective_diagnostic_depends_on_solver_options = false;
	if (had_diagnostic)
		c->ShowStatus({});
	RefreshBar();

	if (auto const& target = editor->static_state.Target()) {
		perspective::Quad canvas_target;
		for (std::size_t index = 0; index < target->size(); ++index) {
			auto const canvas_point = VisualGuideToCanvas(
				ToGuidePoint((*target)[index]), viewport);
			canvas_target[index] = {.x = canvas_point.X(), .y = canvas_point.Y()};
		}
		auto const handle = perspective::HitTestPerspectiveQuad(
			canvas_target, {.x = mouse_pos.X(), .y = mouse_pos.Y()},
			8.0 * UiScale());
		// Alt+click on an edge marks that edge as the one to trust, instead of
		// starting a drag. Averaging opposite edges is only right when both were
		// measured equally well; when one is aligned to something visible in the
		// frame, averaging moves it off by half the other edge's error.
		if (alt_down) {
			if (auto const anchor = EdgeAnchorForHandle(handle);
				anchor != perspective::PerspectiveEdgeAnchor::None) {
				if (best_fit) return;
				perspective_edge_anchor =
					perspective_edge_anchor == anchor
						? perspective::PerspectiveEdgeAnchor::None
						: anchor;
				perspective_diagnostic.clear();
				perspective_diagnostic_depends_on_solver_options = false;
				UpdatePerspectivePreview();
				RefreshBar();
				c->ShowStatus(DescribeEdgeAnchor(perspective_edge_anchor));
				parent->Render();
				return;
			}
		}
		if (handle != perspective::PerspectiveQuadHandle::None) {
			auto const error = editor->static_state.BeginGesture(handle, *point);
			if (error == perspective::PerspectiveQuadEditError::None) {
				dragging = true;
				parent->CaptureMouse();
				return;
			}
			perspective_diagnostic = LocalizedQuadEditError(error);
			perspective_diagnostic_depends_on_solver_options = false;
			c->ShowStatus(perspective_diagnostic);
			RefreshBar();
		}
		return;
	}

	perspective_creation = PerspectiveCreationGesture {
		.anchor = *point,
		.canvas_anchor = mouse_pos,
		.preview = perspective::PerspectiveQuadFromOppositeCorners(
			*point, *point,
			editor->static_source
				? perspective::PerspectiveFirstEdgeDirection(*editor->static_source)
				: std::optional<perspective::Vec2> {})};
	dragging = true;
	parent->CaptureMouse();
}

void VisualToolMotionTrack::UpdatePerspectiveInteraction() {
	if (!IsPerspectiveInteractionActive())
		return;
	if (auto point = CurrentPerspectivePoint()) {
		if (editor->static_state.IsGestureActive()) {
			perspective::PerspectiveQuadGestureModifiers modifiers;
			modifiers.axis_locked = shift_down;
			modifiers.symmetric = ctrl_down;
			if (auto const error =
					editor->static_state.UpdateGesture(*point, modifiers);
				error != perspective::PerspectiveQuadEditError::None) {
				// Mid-drag rejections are the ones users read as the tool being
				// broken: the handle stops following the cursor with no reason
				// given. Report it without cancelling, so releasing still keeps
				// the last good shape.
				perspective_diagnostic = LocalizedQuadEditError(error);
				perspective_diagnostic_depends_on_solver_options = false;
				c->ShowStatus(perspective_diagnostic);
			}
			else {
				UpdatePerspectivePreview();
			}
		}
		else if (perspective_creation) {
			perspective_creation->preview =
				perspective::PerspectiveQuadFromOppositeCorners(
					perspective_creation->anchor, *point,
					editor->static_source
						? perspective::PerspectiveFirstEdgeDirection(
							*editor->static_source)
						: std::optional<perspective::Vec2> {});
		}
	}
	RefreshBar();
}

void VisualToolMotionTrack::FinishPerspectiveInteraction() {
	if (!IsPerspectiveInteractionActive())
		return;

	if (editor->static_state.IsGestureActive()) {
		if (auto const error = editor->static_state.FinishGesture();
			error != perspective::PerspectiveQuadEditError::None) {
			perspective_diagnostic = LocalizedQuadEditError(error);
			perspective_diagnostic_depends_on_solver_options = false;
		}
	}
	else if (perspective_creation) {
		perspective::Vec2 const first_canvas {
			.x = perspective_creation->canvas_anchor.X(),
			.y = perspective_creation->canvas_anchor.Y()};
		perspective::Vec2 const second_canvas {.x = mouse_pos.X(), .y = mouse_pos.Y()};
		if (perspective::IsPerspectiveQuadCreationDrag(
				first_canvas, second_canvas, kHitTolerance * UiScale())) {
			// A too-small drag is a click and is meant to do nothing. Anything
			// larger that still fails is a real refusal and gets said out loud.
			if (auto const validation =
					perspective::ValidateQuad(perspective_creation->preview);
				!validation) {
				perspective_diagnostic = LocalizedGeometryError(validation.error);
				perspective_diagnostic_depends_on_solver_options = false;
			}
			else if (auto const error = editor->static_state.ReplaceTarget(
					perspective_creation->preview);
				error != perspective::PerspectiveQuadEditError::None) {
				perspective_diagnostic = LocalizedQuadEditError(error);
				perspective_diagnostic_depends_on_solver_options = false;
			}
		}
	}
	perspective_creation.reset();
	dragging = false;
	if (parent->HasCapture())
		parent->ReleaseMouse();
	parent->SetFocus();
	UpdatePerspectivePreview();
	RefreshBar();

	if (auto const& validation = editor->static_state.Validation();
		validation && !*validation)
		c->ShowStatus(LocalizedGeometryError(validation->error));
	else if (!perspective_diagnostic.empty())
		c->ShowStatus(perspective_diagnostic);
}

void VisualToolMotionTrack::CancelPerspectiveInteraction(bool render) {
	if (!IsPerspectiveInteractionActive())
		return;

	// Cancelling restores the pre-gesture target, so a failure here means the
	// state machine is inconsistent rather than the user doing something odd.
	// Still worth surfacing: silently leaving a half-applied drag is worse.
	if (editor->static_state.IsGestureActive()) {
		if (auto const error = editor->static_state.CancelGesture();
			error != perspective::PerspectiveQuadEditError::None) {
			perspective_diagnostic = LocalizedQuadEditError(error);
			perspective_diagnostic_depends_on_solver_options = false;
			c->ShowStatus(perspective_diagnostic);
		}
	}
	perspective_creation.reset();
	dragging = false;
	if (parent->HasCapture())
		parent->ReleaseMouse();
	UpdatePerspectivePreview();
	RefreshBar();
	if (render)
		parent->Render();
}

bool VisualToolMotionTrack::IsPerspectiveInteractionActive() const noexcept {
	return editor->static_state.IsGestureActive()
		|| perspective_creation.has_value();
}

std::optional<perspective::PerspectiveApplyContext>
VisualToolMotionTrack::CurrentPerspectiveApplyContext() const {
	auto const viewport = parent->GetVisualGuideViewport();
	if (!IsVisualGuideViewportMappable(viewport))
		return std::nullopt;

	auto core = c->GetCore();
	auto const* provider = core.project->VideoProvider();
	if (!provider || provider->GetWidth() <= 0 || provider->GetHeight() <= 0)
		return std::nullopt;

	perspective::PerspectiveApplyContext context;
	context.frame_number = frame_number;
	context.capture_time_ms = core.videoController->TimeAtFrame(frame_number);
	context.play_resolution = {.width = viewport.script_width, .height = viewport.script_height};
	int layout_width = 0;
	int layout_height = 0;
	core.ass->GetLayoutResolution(layout_width, layout_height);
	if (layout_width > 0 && layout_height > 0) {
		context.layout_resolution = perspective::Resolution {
			.width = static_cast<double>(layout_width), .height = static_cast<double>(layout_height)};
	}
	context.video_storage_resolution = perspective::Resolution {
		.width = static_cast<double>(provider->GetWidth()),
		.height = static_cast<double>(provider->GetHeight())};
	// The solver budget is measured in subtitle render pixels. Canvas zoom,
	// letterboxing, pan and DPI are display-only and must not enter this mapping.
	context.output_mapping = {
		.scale_x = provider->GetWidth() / viewport.script_width,
		.scale_y = provider->GetHeight() / viewport.script_height,
	};
	return context;
}

bool VisualToolMotionTrack::SelectedLineMatchesSource() const {
	if (!editor->static_source)
		return false;
	auto core = c->GetCore();
	auto const* selected = core.selectionController->GetActiveLine();
	if (!selected)
		return false;
	// The same identity triple OnFileChanged uses: a recycled Id must not pass
	// as the captured source, or a deleted-and-retyped line would resurrect a
	// target captured against a different line object.
	auto const& fingerprint = editor->static_source->fingerprint;
	return fingerprint.line.SameIdentity(*selected)
		&& editor->MatchesStatic(fingerprint);
}

bool VisualToolMotionTrack::CanApplyPerspective() const {
	return StaticMode()
		&& active_line != nullptr
		&& editor->static_source.has_value()
		&& editor->static_state.IsBound()
		&& editor->static_state.IsEditable()
		&& editor->static_state.HasTarget()
		&& editor->static_state.IsModified()
		&& !IsPerspectiveInteractionActive()
		&& editor->static_state.Validation().has_value()
		&& static_cast<bool>(*editor->static_state.Validation())
		&& perspective_plan.has_value();
}

void VisualToolMotionTrack::ApplyPerspective() {
	if (!SubtitleRowsReady()) return;
	command_session.ResetCommitId();
	auto reset_commit_id = agi::make_scope_exit(
		[this] { command_session.ResetCommitId(); });
	if (!CanApplyPerspective())
		return;
	perspective_diagnostic_depends_on_solver_options = false;

	auto const current_context = CurrentPerspectiveApplyContext();
	auto const& target = editor->static_state.Target();
	if (!current_context || !target || !editor->static_source) {
		perspective_diagnostic = LocalizedPlanError(
			perspective::PerspectivePlanError::InvalidContext);
		ClearPerspectivePreview();
		RefreshBar();
		parent->Render();
		c->ShowStatus(perspective_diagnostic);
		return;
	}
	// Copied on purpose: the commit below uses ObserveSelf, whose synchronous
	// OnFileChanged rebinds the state and assigns the just-applied quad into
	// this very target optional. The success report compares the written quad
	// against what the user drew, which only the pre-commit copy still holds.
	perspective::Quad const drawn_target = *target;

	auto core = c->GetCore();
	auto* const resolved = core.selectionController->GetDialogueById(
		editor->static_source->fingerprint.line.id);
	if (!resolved || resolved != active_line
		|| resolved != core.selectionController->GetActiveLine()) {
		perspective_diagnostic = LocalizedPlanError(
			perspective::PerspectivePlanError::StaleSource);
		ClearPerspectivePreview();
		RefreshBar();
		parent->Render();
		c->ShowStatus(perspective_diagnostic);
		return;
	}

	// ObserveSelf can replace the cache synchronously during publication.
	auto const plan = *perspective_plan;
	perspective_diagnostic = editor->ApplyStatic(*current_context, plan, command_session);
	if (!perspective_diagnostic.empty()) {
		ClearPerspectivePreview();
		RefreshBar();
		parent->Render();
		c->ShowStatus(perspective_diagnostic);
		return;
	}

	c->ShowStatus(aegisub::visual_measure::DescribePerspectiveApplySuccess(plan, drawn_target, *current_context));
}

void VisualToolMotionTrack::ClearPerspectiveBinding() {
	CancelPerspectiveInteraction(false);
	editor->static_state.Clear();
	editor->static_source.reset();
	perspective_diagnostic.clear();
	perspective_diagnostic_depends_on_solver_options = false;
	ClearPerspectivePreview();
	// The anchor names an edge of a specific quad, so it cannot outlive it.
	perspective_edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	RefreshBar();
}

void VisualToolMotionTrack::RebindPerspective(
	PerspectiveRebindMode mode,
	bool announce_diagnostic) {
	CancelPerspectiveInteraction(false);
	if (!StaticMode()) {
		ClearPerspectivePreview();
		return;
	}
	if (!editor->session && !SelectedLineMatchesSource()) editor->SaveStaticOutline();
	perspective_diagnostic.clear();
	perspective_diagnostic_depends_on_solver_options = false;

	auto set_diagnostic = [&](std::string message) {
		ClearPerspectiveBinding();
		perspective_diagnostic = std::move(message);
		RefreshBar();
		if (announce_diagnostic)
			c->ShowStatus(perspective_diagnostic);
	};
	// The selected line simply is not displayed on this frame: park the
	// binding and target read-only instead of destroying the editing state,
	// so seeking back into range restores it.
	auto keep_off_frame = [&]() {
		perspective_diagnostic = from_wx(_(
			"The active subtitle line is not displayed on this frame; "
			"the Perspective target is kept."));
		// The captured source belongs to a frame the line is no longer on, so
		// any reachable shape derived from it would be stale.
		ClearPerspectivePreview();
		RefreshBar();
		if (announce_diagnostic)
			c->ShowStatus(perspective_diagnostic);
	};

	auto const current_context = CurrentPerspectiveApplyContext();
	if (!current_context) {
		set_diagnostic(from_wx(_("Perspective Quad requires a valid video coordinate system.")));
		return;
	}
	if (!active_line) {
		if (SelectedLineMatchesSource()) {
			keep_off_frame();
			return;
		}
		set_diagnostic(from_wx(_("Perspective Quad requires an active subtitle line on this frame.")));
		return;
	}

	auto core = c->GetCore();
	auto captured = editor->CaptureStatic(*active_line, *current_context);
	if (!captured) {
		// OnFrameChanged runs while the previous frame's active_line is still
		// cached; a capture time outside the event means the seek just left
		// the line's display range.
		if (SelectedLineMatchesSource()
			&& captured.error == perspective::PerspectivePlanError::StateEvaluationFailed
			&& captured.state_error == perspective::AssStateError::InvalidCaptureTime) {
			keep_off_frame();
			return;
		}
		set_diagnostic(DescribePerspectiveFailure(captured));
		return;
	}

	bool const editable =
		captured.source->apply_blocker == perspective::AssApplyBlocker::None;
	perspective::PerspectiveQuadEditError bind_error =
		perspective::PerspectiveQuadEditError::InvalidSource;
	switch (mode) {
		case PerspectiveRebindMode::PreserveTarget:
			bind_error = editor->static_state.RefreshCurrent(
				captured.source->current_quad, editable);
			break;
		case PerspectiveRebindMode::AcceptCurrent:
			editor->static_checkpoint.reset();
			bind_error = editor->static_state.Bind(
				captured.source->current_quad,
				editable,
				captured.source->current_quad.has_value());
			break;
	}
	if (bind_error != perspective::PerspectiveQuadEditError::None) {
		set_diagnostic(from_wx(_("Perspective Quad could not bind the evaluated geometry.")));
		return;
	}
	editor->static_source = std::move(*captured.source);
	if (!editor->session && mode == PerspectiveRebindMode::AcceptCurrent) {
		auto saved = editor->static_outlines.extract(active_line->Id);
		if (editable && !saved.empty() && editor->MatchesStatic(saved.mapped().source)) {
			auto error = editor->static_state.ReplaceTarget(saved.mapped().target);
			if (error != perspective::PerspectiveQuadEditError::None) perspective_diagnostic = LocalizedQuadEditError(error);
		}
	}
	if (editor->static_source->apply_blocker != perspective::AssApplyBlocker::None) {
		perspective_diagnostic = LocalizedAssApplyBlocker(
			editor->static_source->apply_blocker);
	}
	// A preserved target now sits against freshly captured source geometry, so
	// what the tags can reach may have moved with it.
	UpdatePerspectivePreview();
	RefreshBar();
	if (!announce_diagnostic) return;
	if (!perspective_diagnostic.empty()) {
		c->ShowStatus(perspective_diagnostic);
		return;
	}
	// Compare only on explicit tool entry. Dragging and playback retain the
	// existing geometry path and never resolve the document's styles here.
	if (!OPT_GET("App/ASS Language Hints")->GetBool() || !editor->static_source->current_quad) return;
	using namespace aegisub::ass;
	auto tree = ParseDialogueText(active_line->Text.get());
	wxString report;
	for (auto const& event : InspectTargets(*core.ass, *active_line, tree, SelectedLanguageTargets().Models())) {
		auto target = event.context.target;
		if (target == Target::Unspecified) continue;
		auto error = perspective::CompareLanguageProjection(*editor->static_source, event);
		if (!report.empty()) report += wxS(" | ");
		if (error)
			report += wxString::Format(wxS("%s %.3g"), TargetName(target), *error);
		else
			report += wxString::Format(_("%s N/A"), TargetName(target));
	}
	// The status can outlive this selection. Identify the sample without
	// clearing unrelated messages from another tool on a later rebind.
	if (!report.empty()) c->ShowStatus(from_wx(wxString::Format(_("#%d F%d delta (px) %s"),
		editor->static_source->fingerprint.line.row + 1, current_context->frame_number, report)));
}

void VisualToolMotionTrack::UpdateMagnifier() {
	if (!magnifier) return;
	wxPoint const pointer = parent->ScreenToClient(wxGetMousePosition());
	wxPoint sample = pointer;
	if (auto point = editor->static_state.SelectedPoint()) {
		auto const canvas = VisualGuideToCanvas(ToGuidePoint(*point), parent->GetVisualGuideViewport());
		sample = wxPoint(wxRound(canvas.X()), wxRound(canvas.Y()));
	}
	magnifier->UpdateAt(parent->MapClientToStoragePixel(sample), pointer);
}

void VisualToolMotionTrack::StaticMouse(wxMouseEvent& event) {
	shift_down = event.ShiftDown();
	ctrl_down = event.CmdDown();
	alt_down = event.AltDown();
	if (event.Leaving() && !IsPerspectiveInteractionActive()) {
		mouse_pos = Vector2D();
		parent->RenderToolFeedback();
		return;
	}

	auto const point = event.GetPosition();
	mouse_pos = Vector2D(point.x, point.y);

	if (event.LeftDown())
		BeginPerspectiveInteraction();
	else if (IsPerspectiveInteractionActive()) {
		// Enter, leave and synthetic motion can report no pressed buttons.
		// Only an actual release supplies the final drag coordinates.
		if (event.LeftUp()) {
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Video))
				release_latency.emplace("perspective.release_to_outline");
			UpdatePerspectiveInteraction();
			FinishPerspectiveInteraction();
			if (!perspective_plan && release_latency) {
				release_latency->Cancel();
				release_latency.reset();
			}
		}
		else if (event.Dragging() && event.LeftIsDown()) {
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Video)) {
				if (!handle_latency) handle_latency.emplace("perspective.input_to_handle");
				++coalesced_inputs;
			}
			UpdatePerspectiveInteraction();
		}
	}

	UpdateMagnifier();
	parent->RenderToolFeedback();
}

bool VisualToolMotionTrack::StaticKey(wxKeyEvent& event) {
	if (editing_text && StaticMode() && active_line && parent->HasFocus()
		&& !IsPerspectiveInteractionActive() && editor->static_state.IsEditable()
		&& editor->static_state.HasTarget()) {
		if (event.GetModifiers() == wxMOD_NONE && event.GetKeyCode() == 'Z') {
			if (!magnifier) magnifier = std::make_unique<VideoColorZoomPreview>(c, parent);
			UpdateMagnifier();
			return true;
		}
		if (event.GetKeyCode() == WXK_TAB && !event.ControlDown() && !event.AltDown()) {
			editor->static_state.CycleHandle(event.ShiftDown());
			UpdateMagnifier();
			parent->RenderToolFeedback();
			return true;
		}
		if (event.GetModifiers() == wxMOD_SHIFT) {
			switch (event.GetKeyCode()) {
				case WXK_LEFT: return NudgeFine({.x = -1, .y = 0});
				case WXK_RIGHT: return NudgeFine({.x = 1, .y = 0});
				case WXK_UP: return NudgeFine({.x = 0, .y = -1});
				case WXK_DOWN: return NudgeFine({.x = 0, .y = 1});
			}
		}
	}
	return false;
}

bool VisualToolMotionTrack::SupportsNudge() const {
	return editing_text && StaticMode();
}

bool VisualToolMotionTrack::Nudge(Vector2D direction, VisualNudgeMagnitude magnitude) {
	if (!editing_text || !StaticMode() || !active_line || IsPerspectiveInteractionActive())
		return false;
	if (!editor->static_state.IsBound() || !editor->static_state.IsEditable()
		|| !editor->static_state.HasTarget())
		return false;

	double const step = GetNudgeStep(
		"Tool/Visual/Nudge/Perspective Step",
		"Tool/Visual/Nudge/Perspective Step Large",
		magnitude);
	return NudgePerspective({.x = direction.X() * step, .y = direction.Y() * step});
}

bool VisualToolMotionTrack::NudgeFine(perspective::Vec2 direction) {
	auto const context = CurrentPerspectiveApplyContext();
	if (!context) return false;
	if (editor->static_state.SelectedPoint() && !magnifier)
		magnifier = std::make_unique<VideoColorZoomPreview>(c, parent);
	auto const& scale = context->output_mapping;
	return NudgePerspective({.x = direction.x * 0.1 / scale.scale_x, .y = direction.y * 0.1 / scale.scale_y});
}

bool VisualToolMotionTrack::NudgePerspective(perspective::Vec2 delta) {
	perspective_diagnostic.clear();
	// Nudging into the coordinate limit is the common rejection here, and a
	// keypress that does nothing at all reads as a dead hotkey.
	if (auto const error = editor->static_state.Nudge(delta);
		error != perspective::PerspectiveQuadEditError::None) {
		perspective_diagnostic = LocalizedQuadEditError(error);
		perspective_diagnostic_depends_on_solver_options = false;
		c->ShowStatus(perspective_diagnostic);
		RefreshBar();
		parent->Render();
		return false;
	}
	UpdateMagnifier();
	UpdatePerspectivePreview();
	RefreshBar();
	parent->Render();
	return true;
}

void VisualToolMotionTrack::DrawPerspective(VideoOverlayDrawContext& context) {
	auto const preview_validation = perspective_creation
										? std::optional<perspective::GeometryValidation>(perspective::ValidateQuad(perspective_creation->preview))
										: std::nullopt;
	auto const& validation = editor->static_state.Validation();
	aegisub::visual_measure::PerspectiveOverlay overlay{
		.current = editor->static_state.Current(),
		.target = perspective_creation ? std::optional<perspective::Quad>(perspective_creation->preview) : editor->static_state.Target(),
		.reachable = perspective_preview,
		.verified = perspective_plan.has_value(),
		.creating = perspective_creation.has_value(),
		.editable = editing_text && editor->static_state.IsEditable(),
		.off_frame = editor->static_state.IsBound() && !active_line,
		.modified = editor->static_state.IsModified(),
		.valid = preview_validation ? static_cast<bool>(*preview_validation) : validation && static_cast<bool>(*validation),
		.best_fit = best_fit,
		.active_handle = editor->static_state.IsGestureActive()
			? editor->static_state.ActiveHandle() : editor->static_state.SelectedHandle(),
		.edge_anchor = perspective_edge_anchor,
		.diagnostic = {}};
	aegisub::visual_measure::PerspectiveOverlayStyle style{
		.line_primary = line_color_primary_opt->GetColor(), .line_secondary = line_color_secondary_opt->GetColor(), .highlight_primary = highlight_color_primary_opt->GetColor(), .highlight_secondary = highlight_color_secondary_opt->GetColor(), .invalid_line = invalid_line_color_opt->GetColor(), .invalid_handle = invalid_handle_color_opt->GetColor(), .label_font_size = static_cast<int>(OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt()), .ui_scale = UiScale()};
	aegisub::visual_measure::DrawPerspective(context, parent->GetVisualGuideViewport(), canvas_size, overlay, style);
}

void VisualToolMotionTrack::ResetOutline(bool use_current) {
	if (!active_line || !editor->static_state.IsEditable()) return;
	CancelPerspectiveInteraction(false);
	editor->static_checkpoint.reset();
	if (use_current) {
		(void)editor->static_state.UseCurrent();
	}
	else (void)editor->static_state.DropTarget();
	perspective_diagnostic.clear();
	perspective_edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	UpdatePerspectivePreview();
	RefreshBar();
	parent->SetFocus();
	parent->Render();
}

void VisualToolMotionTrack::ShowAdvanced() {
	wxDialog dialog(bar, wxID_ANY, _("Perspective settings"));
	auto *layout = new wxBoxSizer(wxVERTICAL);
	auto *fields = new wxFlexGridSizer(2, 6, 8);
	auto add = [&](wxString const& label, wxWindow *control) {
		fields->Add(new wxStaticText(&dialog, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
		fields->Add(control, 1, wxEXPAND);
	};
	auto *policy = new wxChoice(&dialog, wxID_ANY);
	policy->Append(_("Automatic reduction"));
	policy->Append(_("Shear and rotation only"));
	policy->Append(_("Best fit (no reduction)"));
	policy->SetSelection(best_fit ? 2 : fax_frz_only ? 1 : 0);
	add(_("Tag policy"), policy);
	auto *digits = new wxSpinCtrl(&dialog, wxID_ANY);
	digits->SetRange(0, 6);
	digits->SetValue(perspective_decimal_places);
	add(_("Decimal places"), digits);
	auto *tolerance = new wxSpinCtrlDouble(&dialog, wxID_ANY);
	tolerance->SetRange(0.001, 100);
	tolerance->SetDigits(3);
	tolerance->SetIncrement(0.1);
	tolerance->SetValue(perspective_shape_tolerance);
	add(_("Shape tolerance (px)"), tolerance);
	auto *clear = new wxButton(&dialog, wxID_ANY, _("Clear held edge"));
	add(to_wx(DescribeEdgeAnchor(perspective_edge_anchor)), clear);
	bool clear_edge = false;
	auto enable = [&] {
		tolerance->Enable(policy->GetSelection() != 2);
		clear->Enable(tolerance->IsEnabled() && !clear_edge && perspective_edge_anchor != perspective::PerspectiveEdgeAnchor::None);
	};
	clear->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { clear_edge = true; enable(); });
	policy->Bind(wxEVT_CHOICE, [&](wxCommandEvent&) { enable(); });
	enable();
	layout->Add(fields, 0, wxALL, 10);
	layout->Add(dialog.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
	dialog.SetSizerAndFit(layout);
	if (dialog.ShowModal() != wxID_OK) return;
	OPT_SET(kTagPolicy)->SetInt(policy->GetSelection());
	OPT_SET(kPerspectiveDecimalPlacesOption)->SetInt(digits->GetValue());
	OPT_SET(kPerspectiveShapeToleranceOption)->SetDouble(tolerance->GetValue());
	if (clear_edge) {
		perspective_edge_anchor = perspective::PerspectiveEdgeAnchor::None;
		RefreshAfterSolverOptionChange();
	}
}

void VisualToolMotionTrack::RefreshAfterSolverOptionChange() {
	if (!SubtitleRowsReady()) return;
	if (perspective_diagnostic_depends_on_solver_options) {
		perspective_diagnostic.clear();
		perspective_diagnostic_depends_on_solver_options = false;
	}
	UpdatePerspectivePreview();
	c->ShowStatus(perspective_diagnostic);
	RefreshBar();
	parent->Render();
}

void VisualToolMotionTrack::OnFileChanged() {
	CancelGesture();
	if (!StaticMode()) {
		RefreshBar();
		return;
	}

	if (command_session.IsLocalCommitInProgress()) {
		RebindPerspective(PerspectiveRebindMode::AcceptCurrent);
		return;
	}

	bool const preserve_target = editor->static_state.IsModified() && SelectedLineMatchesSource();
	RebindPerspective(preserve_target
		? PerspectiveRebindMode::PreserveTarget
		: PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnFrameChanged() {
	magnifier.reset();
	CancelGesture();
	// The same line's geometry is frame-invariant unless it is animated, and
	// animated geometry is already read-only, so an edited target must survive
	// seeks instead of being discarded.
	if (StaticMode())
		RebindPerspective(editor->static_state.IsModified() ? PerspectiveRebindMode::PreserveTarget : PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnLineChanged() {
	CancelGesture();
	if (!StaticMode()) return RefreshBar();
	if (editor->static_index) editing_text = true;
	RebindPerspective(SelectedLineMatchesSource()
		? PerspectiveRebindMode::PreserveTarget
		: PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnCoordinateSystemsChanged() {
	CancelGesture();
	if (StaticMode())
		RebindPerspective();
}
