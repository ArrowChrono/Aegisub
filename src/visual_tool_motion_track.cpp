#include "visual_tool_motion_track.h"

#include <array>
#include <limits>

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
#include <wx/spinctrl.h>

#include "async_video_provider.h"
#include "plane_editing_session.h"
#include "plane_tracking_timeline.h"
#include "plane_editing_feedback.h"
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
#include <wx/tglbtn.h>
#include <wx/toolbar.h>
#include "libresrc/libresrc.h"
#include <wx/translation.h>

namespace {
// Canvas pixels. The perspective hit tests multiply these by UiScale() so
// handles stay grabbable on high-DPI screens.
constexpr float kHitTolerance = 5.0f;
constexpr auto kPerspectiveFitTextOption = "Tool/Visual/Perspective/Fit Text";
constexpr auto kTagPolicy = "Tool/Visual/Perspective/Tag Policy";
constexpr auto kPerspectiveDecimalPlacesOption = "Tool/Visual/Perspective/Decimal Places";
constexpr auto kPerspectiveShapeToleranceOption = "Tool/Visual/Perspective/Shape Tolerance";

aegisub::plane_edit::PlaneEditSession::SnapFrame SnapSource(SubtitlePresentation const& presentation, bool tracked) {
	auto const& packet = presentation.packet;
	auto const& source = packet.source_frame;
	// Compatibility providers bake subtitles into the source. Never snap to
	// the subtitle itself or reinterpret a transformed/native plane as BGRA.
	if (!packet.allow_source_frame_upload_reuse || source.output_mode != SourceFrameOutputMode::Bgra8 || !source.IsValid()
		|| source.geometry.rotation != 0 || source.geometry.display_vflip) {
		return {};
	}
	auto const visible = GetSourceFrameVisibleRect(source);
	auto const& plane = source.planes.front();
	if (visible.x != 0 || visible.y != 0 || visible.width != source.width || visible.height != source.height
		|| plane.stride <= 0 || plane.stride > std::numeric_limits<int>::max()) {
		return {};
	}
	return {.frame = packet.frame_number,
		.image = {.data = plane.data, .stride = static_cast<int>(plane.stride), .width = source.width, .height = source.height, .flipped = source.flipped},
		.width = tracked ? source.width : presentation.viewport.script_width,
		.height = tracked ? source.height : presentation.viewport.script_height};
}

VisualGuidePoint ToGuidePoint(perspective::Vec2 point) {
	return {.x = point.x, .y = point.y};
}

perspective::Vec2 ToPerspectivePoint(VisualGuidePoint point) {
	return {.x = point.x, .y = point.y};
}

using aegisub::plane_edit::DescribeEdgeAnchor;
using aegisub::plane_edit::DescribePerspectiveFailure;
using aegisub::plane_edit::EdgeAnchorForHandle;
using aegisub::plane_edit::LocalizedAssApplyBlocker;
using aegisub::plane_edit::LocalizedGeometryError;
using aegisub::plane_edit::LocalizedPlanError;
using aegisub::plane_edit::LocalizedQuadEditError;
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
	if (editor->session && !editor->edits.TemporaryLine()) mode = Mode::Layout;
	connections.emplace_back(editor->binding_reset.Connect([this](PlaneEditingSession::BindingReset reason) {
		magnifier.reset();
		CancelGesture();
		mode = reason == PlaneEditingSession::BindingReset::Unbound ? Mode::Sample : Mode::Perspective;
		frame_only = compare = false;
		interval.reset();
		locked = false;
		view = {};
		ClearPerspectivePreview();
		if (StaticMode() && SubtitleRowsReady()) RebindPerspective();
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
	if (subtoolbar) subtoolbar->Unbind(wxEVT_TOOL, &VisualToolMotionTrack::OnSubTool, this);
	preview_lifetime.reset();
	if (handle_latency) handle_latency->Cancel();
	if (release_latency) release_latency->Cancel();
	changed.Disconnect();
	ShowSubtitlePreview(nullptr);
	if (IsPerspectiveInteractionActive() || roi_controller.Active()) CancelGesture();
	if (auto *box = dynamic_cast<VideoBox *>(parent->GetParent()); box && bar && !box->IsBeingDeleted()) {
		// Removing either row can synchronously resize the other.
		auto *toolbar = bar;
		bar = nullptr;
		timeline->SetTrack({}, {}, -1, false);
		timeline->Destroy();
		timeline = nullptr;
		box->ShowPlaneBar(toolbar, false);
		toolbar->Destroy();
	}
}

void VisualToolMotionTrack::OnSubTool(wxCommandEvent& event) {
	if (!SubtitleRowsReady()) return;
	if (event.GetId() == perspective_id) SelectMode(Mode::Perspective);
	else if (event.GetId() == tracking_id && StaticMode()) SelectMode(editor->session ? Mode::Layout : Mode::Sample);
	else RefreshBar();
}

void VisualToolMotionTrack::SetToolbar(wxToolBar *toolbar) {
	if (subtoolbar) subtoolbar->Unbind(wxEVT_TOOL, &VisualToolMotionTrack::OnSubTool, this);
	subtoolbar = toolbar;
	if (!toolbar) return;
	int const size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	toolbar->SetToolBitmapSize({size, size});
	toolbar->AddSeparator();
#ifdef wxHAS_SVG
	auto const quad = wxBitmapBundle::FromSVG(R"(<svg width="24" height="24" xmlns="http://www.w3.org/2000/svg">
		<path d="M4 6L20 3V21L4 18Z" fill="#d2eaff" stroke="#1769ab" stroke-width="2"/>
		<path fill="#124d85" d="M1 3h6v6H1zM17 0h6v6h-6zM17 18h6v6h-6zM1 15h6v6H1z"/></svg>)", {size, size});
	auto const track = wxBitmapBundle::FromSVG(R"(<svg width="24" height="24" xmlns="http://www.w3.org/2000/svg">
		<path d="M2 18L10 7L17 14L22 5M16 5H22V11" stroke="#168448" stroke-width="2.5" fill="none"/>
		<g fill="#66ed98" stroke="#10613c" stroke-width="1.5"><circle cx="4" cy="17" r="3"/>
		<circle cx="10" cy="7" r="3"/><circle cx="17" cy="14" r="3"/></g></svg>)", {size, size});
#else
	auto const quad = CMD_ICON_BUNDLE_GET(visual_rotatexy, wxLayout_Default);
	auto const track = CMD_ICON_BUNDLE_GET(visual_move_conv_move, wxLayout_Default);
#endif
	toolbar->AddRadioTool(perspective_id, _("Static perspective"), quad, wxNullBitmap, _("Static perspective"));
	toolbar->AddRadioTool(tracking_id, _("Motion Track"), track, wxNullBitmap, _("Motion Track"));
	toolbar->Realize();
	toolbar->Show();
	toolbar->Bind(wxEVT_TOOL, &VisualToolMotionTrack::OnSubTool, this);
	if (bar) return RefreshBar();
	auto *box = dynamic_cast<VideoBox *>(parent->GetParent());
	if (!box) return;
	bar = new wxPanel(box);
	auto *row = new wxBoxSizer(wxHORIZONTAL);
	auto toggle = [&](wxString const& label, auto action) {
		auto *control = new wxToggleButton(bar, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		control->Bind(wxEVT_TOGGLEBUTTON, [action](wxCommandEvent&) { action(); });
		row->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 2);
		return control;
	};
	sample = toggle(_("Sample region"), [this] { SelectMode(Mode::Sample); });
	layout_mode = toggle(_("Text box"), [this] { SelectMode(Mode::Layout); });
	auto scope = [this](bool single) {
		CancelGesture();
		interval.reset();
		compare = false;
		frame_only = single;
		RefreshBar();
		parent->SetFocus();
		parent->Render();
	};
	whole = toggle(_("All frames"), [scope] { scope(false); });
	current_frame = toggle(_("Frame"), [scope] { scope(true); });
	whole->SetToolTip(_("Drag the box to move the whole line. Drag the white dot to adjust only this frame."));
	current_frame->SetToolTip(_("Adjust the box on this frame without moving neighboring frames."));
	row->AddSpacer(bar->FromDIP(6));
	auto combo = [&](wxString const& label, std::initializer_list<wxString> values, int selection) {
		auto *choice = new wxComboBox(bar, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
		choice->SetName(label);
		for (auto const& value : values) choice->Append(value);
		choice->SetSelection(selection);
		row->Add(choice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return choice;
	};
	model = combo(_("Model"), {_("Position only"), _("Similarity"), _("Affine"), _("Perspective")}, editor->model);
	direction = combo(_("Direction"), {_("Forward"), _("Backward"), _("Both")}, editor->direction);
	for (auto *choice : {model, direction}) {
		choice->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent&) { UpdateSettings(); });
	}
	auto button = [&](wxString const& label, auto action) {
		auto *control = new wxButton(bar, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		control->Bind(wxEVT_BUTTON, [action](wxCommandEvent&) { action(); });
		row->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return control;
	};
	restore = button(_("Restore last track"), [this] { RestoreTracking(); });
	redraw = button(_("Redraw"), [this] { ResetOutline(false); });
	reset_outline = button(_("Reset outline"), [this] { ResetOutline(true); });
	fit = combo(_("Text fitting"), {_("Fit text"), _("Keep font size")}, fit_text_to_target ? 0 : 1);
	policy = combo(_("Tag policy"), {_("Automatic"), _("In-plane only"), _("Best fit")}, best_fit ? 2 : fax_frz_only ? 1 : 0);
	policy->SetToolTip(_("In-plane only keeps the existing perspective angles while allowing position, scale, shear and rotation."));
	policy->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent&) { OPT_SET(kTagPolicy)->SetInt(policy->GetSelection()); });
	fit->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent&) { OPT_SET(kPerspectiveFitTextOption)->SetBool(fit->GetSelection() == 0); });
	repair = button(_("Repair range"), [this] { Run(PlaneAction::Repair); });
	undo = button(_("Undo repair"), [this] { Run(PlaneAction::Undo); });
	lock = button(_("Lock view"), [this] { Run(PlaneAction::Lock); });
	previous = button(_("Previous issue"), [this] { Run(PlaneAction::Previous); });
	next = button(_("Next issue"), [this] { Run(PlaneAction::Next); });
	reset = button(_("Reset layout"), [this] { Run(PlaneAction::Reset); });
	unbind = button(_("Unbind..."), [this] { Run(PlaneAction::Unbind); });
	update = button(_("Update layout"), [this] { editor->UpdateLayout(); });
	status = new wxStaticText(bar, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	status->SetMinSize(wxSize(1, -1));
	row->Add(status, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 3);
	settings = button(_("Tracking settings"), [this] { Run(PlaneAction::Settings); });
	more = button(_("More actions"), [this] { ShowActions(); });
	analyze = button(_("Start tracking"), [this] { Run(PlaneAction::Analyze); });
	apply = button(_("Apply tracking"), [this] { Apply(); });
	bar->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
		RefreshBar();
		event.Skip();
	});
	timeline = new PlaneTrackingTimeline(*box, [this](int first, int last) { SetRange(first, last); });
	connections.emplace_back(context->GetCore().videoController->AddFramePresentedListener([this](int frame) {
		if (timeline) timeline->SetFrame(frame);
	}));
	bar->SetSizer(row);
	bar->SetMinSize(wxSize(1, row->CalcMin().y));
	changed = editor->changed.Connect(&VisualToolMotionTrack::RefreshBar, this);
	if (StaticMode())
		RebindPerspective(SelectedLineMatchesSource() && editor->edits.QuadEditor().IsModified()
			? PerspectiveRebindMode::PreserveTarget : PerspectiveRebindMode::AcceptCurrent, true);
	RefreshBar();
	box->ShowPlaneBar(bar, true);
}

void VisualToolMotionTrack::SelectMode(Mode next) {
	if (editor->analyze_running_ || next == mode || (next == Mode::Layout && !editor->session)) return RefreshBar();
	CancelGesture();
	magnifier.reset();
	locked = compare = false;
	ResetView();
	if (StaticMode()) {
		if (editor->edits.TemporaryLine()) {
			editor->edits.EndTemporary();
			editor->static_checkpoint.reset();
			ClearPerspectiveBinding();
		}
		else editor->SaveStaticOutline();
		ClearPerspectivePreview();
	}
	mode = next;
	if (StaticMode()) RebindPerspective(SelectedLineMatchesSource() && editor->edits.QuadEditor().IsModified()
		? PerspectiveRebindMode::PreserveTarget : PerspectiveRebindMode::AcceptCurrent);
	RefreshBar();
	parent->SetFocus();
	parent->Render();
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
	editor->diagnostic.clear();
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

void VisualToolMotionTrack::UndoRepair() {
	CancelGesture();
	if (!editor->edits.UndoRepair()) return;
	editor->RefreshPlan();
}

void VisualToolMotionTrack::ResetLayout() {
	CancelGesture();
	auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine());
	if (!index) return;
	editor->edits.ResetLayout(*index);
	editor->RefreshPlan();
}

void VisualToolMotionTrack::ToggleLock() {
	CancelGesture();
	locked = !locked;
	RefreshBar();
	parent->Render();
}

bool VisualToolMotionTrack::CanApply() const {
	return mode == Mode::Layout && !dragging && editor->CanApplyTrack();
}

void VisualToolMotionTrack::Apply() {
	if (SubtitleRowsReady() && CanApply()) editor->Apply();
}

void VisualToolMotionTrack::CommitPerspective(bool nudge) {
	if (!nudge) command_session.ResetCommitId();
	if (!SubtitleRowsReady() || !StaticMode() || editor->analyze_running_ || !perspective_plan || !editor->static_source
		|| !active_line || !editor->IndependentLine(*active_line) || IsPerspectiveInteractionActive()
		|| frame_number != c->GetCore().videoController->GetPresentedFrameN()) return;
	auto const capture = CurrentPerspectiveApplyContext();
	auto const& selection = c->GetCore().selectionController;
	if (!capture)
		perspective_diagnostic = LocalizedPlanError(perspective::PerspectivePlanError::InvalidContext);
	else if (selection->GetDialogueById(editor->static_source->fingerprint.line.id) != active_line
		|| selection->GetActiveLine() != active_line)
		perspective_diagnostic = LocalizedPlanError(perspective::PerspectivePlanError::StaleSource);
	else {
		// Publication retires the old fingerprint before the view is rebound.
		// Keep the requested corners and selected handle across that refresh.
		auto const plan = *perspective_plan;
		auto const outline = editor->edits.QuadEditor();
		perspective_diagnostic = editor->ApplyStatic(*capture, plan, command_session);
		if (!nudge) command_session.ResetCommitId();
		if (perspective_diagnostic.empty()) {
			if (nudge) commit_id_reset_timer.StartOnce(500);
			if (active_line && active_line->Id == plan.LineId() && SelectedLineMatchesSource()) {
				auto const fit_message = aegisub::plane_edit::DescribePerspectiveFit(plan, *outline.Target());
				editor->static_checkpoint = outline.Target();
				editor->edits.QuadEditor() = outline;
				RebindPerspective(PerspectiveRebindMode::PreserveTarget);
				c->ShowStatus(fit_message);
			}
			return;
		}
	}
	ClearPerspectivePreview();
	RefreshBar();
	parent->Render();
	c->ShowStatus(perspective_diagnostic);
}

bool VisualToolMotionTrack::CanRun(PlaneAction action) const {
	if (!bar || editor->analyze_running_) return false;
	if (action == PlaneAction::Settings) return !StaticMode();
	if (action == PlaneAction::Analyze) return mode == Mode::Sample;
	if (mode != Mode::Layout || !editor->CaptureForOverlay()) return false;
	auto const index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine());
	if (action == PlaneAction::Unbind)
		return index && !editor->edits.TemporaryLine() && !editor->apply_source_.Applied() && !editor->stale_layout;
	switch (action) {
		case PlaneAction::Repair:
		case PlaneAction::Timeline: return editor->edits.HasOutline() && !editor->stale_layout;
		case PlaneAction::Undo: return editor->edits.CanUndoRepair();
		case PlaneAction::Lock: return editor->edits.HasOutline() && parent->CanLockPlaneView();
		case PlaneAction::Previous:
		case PlaneAction::Next: return !editor->issues.empty();
		case PlaneAction::Reset: return index && (editor->edits.At(*index).rejected || editor->edits.At(*index).layout);
		default: return false;
	}
}

void VisualToolMotionTrack::Run(PlaneAction action) {
	if (!CanRun(action)) return;
	switch (action) {
		case PlaneAction::Settings: return ShowPlaneSettings();
		case PlaneAction::Timeline: return timeline->SetFocus();
		case PlaneAction::Unbind:
			CancelGesture();
			editor->UnbindActiveLine();
			return;
		case PlaneAction::Repair: SelectInterval(); return;
		case PlaneAction::Undo: UndoRepair(); return;
		case PlaneAction::Lock: ToggleLock(); return;
		case PlaneAction::Previous: editor->JumpIssue(true); return;
		case PlaneAction::Next: editor->JumpIssue(false); return;
		case PlaneAction::Reset: ResetLayout(); return;
		case PlaneAction::Analyze: {
			auto const previous_track = editor->CaptureForOverlay();
			std::weak_ptr<void> lifetime = preview_lifetime;
			editor->Analyze();
			if (!lifetime.expired() && editor->session && previous_track != editor->CaptureForOverlay()) {
				interval.reset();
				frame_only = false;
				SelectMode(Mode::Layout);
			}
			return;
		}
	}
}

void VisualToolMotionTrack::RefreshBar() {
	if (!bar) return;
	RefreshTrackingPreview();
	auto snapshot = editor->CaptureForOverlay();
	bool const running = editor->analyze_running_;
	model->SetSelection(editor->model);
	direction->SetSelection(editor->direction);
	bool const available = editor->edits.HasOutline();
	bool const single = StaticMode();
	bool const sampling = mode == Mode::Sample;
	bool const layout = mode == Mode::Layout;
	if (interval && (!snapshot || !available || !snapshot->CanRepair(*interval))) interval.reset();
	timeline->SetTrack(single ? nullptr : snapshot, layout ? interval : std::nullopt,
		context->GetCore().videoController->GetPresentedFrameN(), layout && available && !running && !editor->stale_layout);
	auto *line = c->GetCore().selectionController->GetActiveLine();
	auto index = editor->apply_source_.BoundIndex(line);
	if (subtoolbar) {
		subtoolbar->ToggleTool(single ? perspective_id : tracking_id, true);
		subtoolbar->EnableTool(perspective_id, !running);
		subtoolbar->EnableTool(tracking_id, !running);
	}
	sample->SetLabel(layout ? _("Sample") : _("Sample region"));
	sample->SetValue(sampling);
	layout_mode->SetValue(false);
	whole->SetValue(layout && !interval && !frame_only);
	current_frame->SetValue(layout && frame_only);
	for (auto *control : {sample, layout_mode, whole, current_frame}) {
		control->SetFont(control->GetValue() ? bar->GetFont().Bold() : bar->GetFont());
		control->Enable(!running);
	}
	sample->Show(!single);
	layout_mode->Show(sampling && snapshot);
	whole->Show(layout && available && !interval);
	current_frame->Show(layout && available && !interval);
	unbind->Show(CanRun(PlaneAction::Unbind));
	restore->Show(sampling && snapshot && !MotionTrackSettingsMatch(*snapshot, editor->SelectedDirection(), editor->SelectedModel()));
	restore->Enable(!running);
	redraw->Show(single);
	reset_outline->Show(single);
	fit->Show(single);
	policy->Show(single);
	settings->SetLabel(sampling ? _("Tracking settings") : _("Output settings"));
	settings->Show(!single);
	settings->Enable(CanRun(PlaneAction::Settings));
	more->Enable(!running);
	more->SetLabel(_("More actions"));
	more->Show(layout);
	if (dragging && !GestureMatches(c->GetCore().videoController->GetPresentedFrameN())) CancelGesture();
	repair->Show(layout && snapshot && available);
	repair->Enable(CanRun(PlaneAction::Repair));
	repair->SetLabel(layout && interval ? _("End repair") : _("Range"));
	undo->Show(CanRun(PlaneAction::Undo));
	lock->Show(layout && snapshot && available);
	lock->Enable(CanRun(PlaneAction::Lock));
	lock->SetLabel(locked ? _("Unlock view") : _("Lock view"));
	lock->SetToolTip(_("Preview only. Requires paused OpenGL video with combined subtitles."));
	previous->Show(CanRun(PlaneAction::Previous));
	next->Show(CanRun(PlaneAction::Next));
	reset->Show(CanRun(PlaneAction::Reset));
	model->Show(sampling);
	direction->Show(sampling);
	analyze->Show(sampling);
	analyze->Enable(CanRun(PlaneAction::Analyze));
	update->Show(layout && editor->stale_layout && !editor->layout_timer.IsRunning());
	apply->Show(layout);
	apply->Enable(CanApply());
	auto fits = [&] { return bar->GetSizer()->CalcMin().x <= bar->GetClientSize().x; };
	if (!fits()) {
		more->SetLabel(_("More"));
		more->Show();
		// Keep the exit for an active lock or repair visible as the available actions change.
		wxWindow *secondary[]{previous, next, reset_outline, settings, unbind,
			locked && !interval ? repair : lock, direction, model, restore,
			locked && !interval ? lock : repair, reset, update, undo, fit, policy, redraw};
		for (auto *item : secondary) {
			if (fits()) break;
			item->Hide();
		}
	}
	if (single) {
		bool const editable = active_line && editor->edits.QuadEditor().IsEditable() && !IsPerspectiveInteractionActive();
		redraw->Enable(editable && editor->edits.QuadEditor().HasTarget());
		reset_outline->Enable(editable && editor->edits.QuadEditor().CanInitializeFromCurrent());
		fit->Enable(editable);
		policy->Enable(editable);
		policy->SetSelection(best_fit ? 2 : fax_frz_only ? 1 : 0);
		fit->SetSelection(fit_text_to_target ? 0 : 1);
		bool const bound = line && !editor->IndependentLine(*line);
		wxString message = to_wx(LocalizedDiagnostic());
		if (bound && message.empty()) message = _("Tracked line - draft only");
		if (message.empty() && !best_fit) message = _("Alt+click edge to toggle hold");
		status->SetLabel(message);
		status->SetToolTip(message);
		bar->Layout();
		return;
	}
	wxString message = to_wx(editor->diagnostic.empty() ? editor->plan_diagnostic : editor->diagnostic);
	if (message.empty() && !editor->issues.empty()) {
		auto const& issue = editor->issues[editor->issue.value_or(0)];
		message = wxString::Format(issue.held ? _("Line %d held on frames %d–%d") : _("Line %d missing frames %d–%d"),
			static_cast<int>(issue.line + 1), issue.range.first, issue.range.last);
	}
	if (message.empty()) {
		if (running) message = _("Tracking...");
		else if (!snapshot) message = wxString::Format(wxS("%d × %d"), editor->roi_draft.bounds.w, editor->roi_draft.bounds.h);
		else if (editor->stale_layout) message = _("Subtitles changed. Update the layout to keep the track.");
		else if (!MotionTrackSettingsMatch(*snapshot, editor->SelectedDirection(), editor->SelectedModel()))
			message = _("Restore the previous model and direction or track again.");
		else if (editor->edits.HasRejected()) message = _("Correct the remaining outlines before applying.");
		else if (!index) message = _("Select a line in the tracked group to apply the result.");
		else if (editor->roi_changed) message = _("Region changed. Preview still uses the last track.");
		else if (editor->plan_preview_ && !available) message = _("Position preview only (font not measured)");
		else if (editor->CanApplyTrack()) message = _("Ready to apply");
		else message = _("Choose a larger textured region and try again.");
	}
	if (snapshot) {
		wxString rows;
		auto const& lines = editor->apply_source_.Snapshot().lines;
		for (size_t i = 0; i < lines.size(); ++i) {
			if (!rows.empty()) rows += wxS(", ");
			int const first = lines[i].row;
			while (i + 1 < lines.size() && lines[i + 1].row == lines[i].row + 1) ++i;
			rows += wxString::Format(wxS("%d"), first + 1);
			if (lines[i].row != first) rows += wxString::Format(wxS("–%d"), lines[i].row + 1);
		}
		message = wxString::Format(_("Tracked lines %s - %s"), rows, message);
	}
	if (layout && interval) message = wxString::Format(_("Repair %d-%d: %s"), interval->first, interval->last, message);
	if (!roi_warning.empty()) message = to_wx(roi_warning);
	status->SetLabel(message);
	status->SetToolTip(message);
	bar->Layout();
}

void VisualToolMotionTrack::ShowActions() {
	auto const snapshot = editor->CaptureForOverlay();
	auto const current_mode = mode;
	auto const generation = editor->plan_generation;
	auto *line = c->GetCore().selectionController->GetActiveLine();
	auto const selected = interval;
	std::weak_ptr<void> lifetime = preview_lifetime;
	wxMenu menu;
	if (!StaticMode() && !settings->IsShown()) menu.Append(1, settings->GetLabel());
	if (StaticMode()) {
		if (!redraw->IsShown()) menu.Append(40, redraw->GetLabel())->Enable(redraw->IsEnabled());
		if (!reset_outline->IsShown()) menu.Append(41, reset_outline->GetLabel())->Enable(reset_outline->IsEnabled());
		if (!policy->IsShown()) {
			auto *sub = new wxMenu;
			for (int i = 0; i < 3; ++i)
				sub->AppendRadioItem(44 + i, policy->GetString(i))->Check(i == policy->GetSelection());
			menu.AppendSubMenu(sub, policy->GetName())->Enable(policy->IsEnabled());
		}
		if (!fit->IsShown()) {
			menu.AppendRadioItem(42, fit->GetString(0))->Check(fit_text_to_target);
			menu.AppendRadioItem(43, fit->GetString(1))->Check(!fit_text_to_target);
		}
	}
	else if (mode == Mode::Sample) {
		if (!restore->IsShown() && snapshot && !MotionTrackSettingsMatch(*snapshot, editor->SelectedDirection(), editor->SelectedModel()))
			menu.Append(35, restore->GetLabel());
		for (auto *choice : {model, direction}) {
			if (choice->IsShown()) continue;
			auto *sub = new wxMenu;
			for (unsigned i = 0; i < choice->GetCount(); ++i)
				sub->AppendRadioItem((choice == model ? 10 : 20) + i, choice->GetString(i))->Check(static_cast<int>(i) == choice->GetSelection());
			menu.AppendSubMenu(sub, choice->GetName());
		}
	}
	else {
		if (editor->stale_layout && !editor->layout_timer.IsRunning() && !update->IsShown()) menu.Append(36, update->GetLabel());
		if (interval) menu.Append(3, _("Retrack range..."));
		if (CanRun(PlaneAction::Previous)) {
			menu.Append(4, previous->GetLabel());
			menu.Append(5, next->GetLabel());
		}
		if (CanRun(PlaneAction::Undo)) menu.Append(6, undo->GetLabel());
		if (!unbind->IsShown() && CanRun(PlaneAction::Unbind)) menu.Append(33, unbind->GetLabel());
		if (CanRun(PlaneAction::Reset)) menu.Append(7, reset->GetLabel());
		if (!lock->IsShown()) menu.Append(8, lock->GetLabel())->Enable(CanRun(PlaneAction::Lock));
		if (!repair->IsShown() && CanRun(PlaneAction::Repair)) menu.Append(32, repair->GetLabel());
		if (CanRun(PlaneAction::Timeline)) menu.Append(34, _("Focus tracking timeline"));
		menu.Append(30, _("Use this frame as the line reference"))->Enable(CanRun(PlaneAction::Unbind));
		if (!editor->apply_source_.Applied()) menu.AppendCheckItem(31, _("Fit new text to the previous outline"))->Check(editor->fit_layout);
	}
	int const id = bar->GetPopupMenuSelectionFromUser(menu);
	if (lifetime.expired() || current_mode != mode || !SubtitleRowsReady() || editor->analyze_running_ || generation != editor->plan_generation || snapshot != editor->CaptureForOverlay() || line != c->GetCore().selectionController->GetActiveLine() || selected.has_value() != interval.has_value() || (selected && (selected->first != interval->first || selected->last != interval->last))) return;
	switch (id) {
		case 1: return Run(PlaneAction::Settings);
		case 3: if (interval) editor->Retrack(*interval, agreement); return;
		case 4: return Run(PlaneAction::Previous);
		case 5: return Run(PlaneAction::Next);
		case 6: return Run(PlaneAction::Undo);
		case 7: return Run(PlaneAction::Reset);
		case 8: return Run(PlaneAction::Lock);
		case 35: return RestoreTracking();
		case 36: return editor->UpdateLayout();
		case 40: return ResetOutline(false);
		case 41: return ResetOutline(true);
		case 44:
		case 45:
		case 46: return OPT_SET(kTagPolicy)->SetInt(id - 44);
		case 42:
		case 43: return OPT_SET(kPerspectiveFitTextOption)->SetBool(id == 42);
		case 30: return editor->BindCurrentFrame();
		case 31: editor->fit_layout = !editor->fit_layout; return;
		case 32: return Run(PlaneAction::Repair);
		case 33: return Run(PlaneAction::Unbind);
		case 34: return Run(PlaneAction::Timeline);
	}
	if (id >= 10 && id < 23) {
		auto *choice = id < 20 ? model : direction;
		choice->SetSelection(id % 10);
		UpdateSettings();
	}
}

void VisualToolMotionTrack::SetRange(int first, int last, std::optional<double> threshold) {
	auto const snapshot = editor->CaptureForOverlay();
	if (!snapshot || mode != Mode::Layout || !editor->edits.HasOutline() || editor->analyze_running_ || editor->stale_layout) return;
	FrameInterval const selected{.first = first, .last = last};
	if (!snapshot->CanRepair(selected)) {
		context->ShowStatus(from_wx(_("Choose two tracked frames with at least one frame between them.")));
		return;
	}
	CancelGesture();
	if (threshold) agreement = *threshold;
	frame_only = compare = false;
	interval = selected;
	RefreshBar();
	auto *video = context->GetCore().videoController.get();
	video->Stop();
	int const frame = video->GetFrameN();
	if (frame <= selected.first || frame >= selected.last)
		video->JumpToFrame(selected.first + (selected.last - selected.first) / 2);
	else parent->Render();
}

void VisualToolMotionTrack::SelectInterval() {
	CancelGesture();
	if (interval) {
		interval.reset();
		compare = false;
	}
	else {
		auto snapshot = editor->CaptureForOverlay();
		if (!snapshot) return;
		auto const generation = editor->plan_generation;
		auto const domain = snapshot->direction_domain;
		if (domain.last - domain.first < 2) return;
		wxDialog dialog(wxGetTopLevelParent(bar), wxID_ANY, _("Repair range"));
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
		dialog.CenterOnParent();
		if (dialog.ShowModal() != wxID_OK || generation != editor->plan_generation) return;
		return SetRange(first->GetValue(), last->GetValue(), threshold->GetValue());
	}
	RefreshBar();
	parent->Render();
}

void VisualToolMotionTrack::ShowPlaneSettings() {
	auto *video = context->GetCore().videoController.get();
	video->Stop();
	int const frame = video->GetPresentedFrameN();
	std::weak_ptr<void> lifetime = preview_lifetime;
	auto const generation = editor->analysis_generation;
	auto const plan_generation = editor->plan_generation;
	wxDialog dialog(wxGetTopLevelParent(bar), wxID_ANY, mode == Mode::Sample ? _("Tracking settings") : _("Output settings"));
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
	auto decimal = [&](wxString const& name, double value, double lo, double hi, int precision, double increment) {
		label(name);
		auto *control = new wxSpinCtrlDouble(&dialog);
		control->SetRange(lo, hi);
		control->SetDigits(precision);
		control->SetIncrement(increment);
		control->SetValue(value);
		fields->Add(control, 0, wxEXPAND);
		return control;
	};
	layout->Add(fields, 0, wxALL, 10);
	auto show = [&] {
		layout->Add(dialog.CreateButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
		dialog.SetSizerAndFit(layout);
		dialog.CenterOnParent();
		return dialog.ShowModal();
	};
	auto& options = editor->options;
	auto check = [&](wxString const& name, bool enabled) {
		label(name);
		auto *control = new wxCheckBox(&dialog, wxID_ANY, wxString());
		control->SetValue(enabled);
		fields->Add(control, 0, wxEXPAND);
		return control;
	};
	if (mode == Mode::Layout) {
		label(_("Output"));
		auto *output = new wxComboBox(&dialog, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
		output->Append(_("Compact"));
		output->Append(_("Exact"));
		output->SetSelection(options.mode == ApplyMode::Exact ? 1 : 0);
		fields->Add(output, 0, wxEXPAND);
		auto *epsilon = decimal(_("Allowed deviation (px)"), options.compact_epsilon, 0.01, 10, 2, 0.01);
		auto *digits = spin(_("Position decimals"), options.position_decimals, 0, 6);
		auto *growth = check(_("Scale border, shadow and blur"), options.scale_border);
		auto *fade = check(_("Write fade tags"), options.apply_fad);
		auto selected_mode = [&] { return output->GetSelection() == 1 ? ApplyMode::Exact : ApplyMode::Compact; };
		auto availability = [&] {
			auto pending = options;
			pending.mode = selected_mode();
			auto const available = aegisub::plane_edit::ResolveTrackingSettings(editor->SelectedModel(), pending, editor->template_refresh);
			fade->Enable(available.translation);
			epsilon->Enable(available.apply.mode == ApplyMode::Compact);
			growth->Enable(available.can_scale_effects);
		};
		availability();
		output->Bind(wxEVT_COMBOBOX, [&](wxCommandEvent&) { availability(); });
		if (editor->plan && editor->plan->has_mutations()) {
			size_t count = 0;
			for (auto const& line : editor->plan->lines) count += line.parts.size();
			layout->Add(new wxStaticText(&dialog, wxID_ANY, wxString::Format(_("Current output: %d lines"), static_cast<int>(count))), 0, wxLEFT, 10);
		}
		if (show() != wxID_OK || lifetime.expired() || generation != editor->analysis_generation || plan_generation != editor->plan_generation || editor->analyze_running_) return;
		auto pending = options;
		pending.mode = selected_mode();
		pending.compact_epsilon = epsilon->GetValue();
		pending.position_decimals = digits->GetValue();
		pending.scale_border = growth->GetValue();
		pending.apply_fad = fade->GetValue();
		if (options.mode != pending.mode || options.compact_epsilon != pending.compact_epsilon || options.position_decimals != pending.position_decimals || options.scale_border != pending.scale_border || options.apply_fad != pending.apply_fad) {
			options = pending;
			OPT_SET("Tool/Motion Track/Apply Mode")->SetInt(output->GetSelection());
			OPT_SET("Tool/Motion Track/Compact Error")->SetDouble(options.compact_epsilon);
			OPT_SET("Tool/Motion Track/Position Decimals")->SetInt(options.position_decimals);
			OPT_SET("Tool/Motion Track/Scale Border Shadow Blur")->SetBool(options.scale_border);
			OPT_SET("Tool/Motion Track/Apply Fad")->SetBool(options.apply_fad);
			editor->RefreshPlan();
		}
		return;
	}

	auto mapped_region = editor->roi_draft;
	if (auto snap = editor->CaptureForOverlay()) {
		mapped_region = MapRegionToFrame(*snap, frame, mapped_region, editor->roi_anchor_);
	}
	auto const roi = mapped_region.bounds;
	auto *smooth = spin(_("Smooth frames"), options.smooth_frames, 0, 15);
	auto *stabilize = check(_("Reduce trajectory jitter"), options.stabilization.enable);
	auto *advanced = new wxToggleButton(&dialog, wxID_ANY, _("Advanced"));
	auto *details = new wxBoxSizer(wxVERTICAL);
	fields = new wxFlexGridSizer(2, 5, 8);
	details->Add(fields, 0, wxALL, 10);
	auto *x = spin(_("ROI X"), roi.x, 0, 32767);
	auto *y = spin(_("ROI Y"), roi.y, 0, 32767);
	auto *w = spin(_("ROI W"), roi.w, roi::RoiMinSide, roi::RoiMaxSide);
	auto *h = spin(_("ROI H"), roi.h, roi::RoiMinSide, roi::RoiMaxSide);
	auto const initial_box = std::array{x->GetValue(), y->GetValue(), w->GetValue(), h->GetValue()};
	auto *refresh = check(_("Template refresh"), editor->template_refresh);
	auto const available = aegisub::plane_edit::ResolveTrackingSettings(editor->SelectedModel(), options, editor->template_refresh);
	smooth->Enable(available.translation);
	refresh->Enable(available.translation);
	stabilize->Enable(available.can_stabilize);
	auto show_details = [&] {
		details->ShowItems(advanced->GetValue());
		layout->Fit(&dialog);
		dialog.Layout();
	};
	advanced->Bind(wxEVT_TOGGLEBUTTON, [&](wxCommandEvent&) { show_details(); });
	bool suggested = false;
	auto *suggest = new wxButton(&dialog, wxID_ANY, _("Suggest region from text"));
	suggest->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
		auto region = editor->SuggestedRegion();
		if (!region) {
			wxMessageBox(_("Choose a smaller textured area inside the video on the same plane as the text."),
				_("Tracking settings"), wxOK | wxICON_INFORMATION, &dialog);
			return;
		}
		advanced->SetValue(true);
		show_details();
		suggested = true;
		x->SetValue(region->x);
		y->SetValue(region->y);
		w->SetValue(region->w);
		h->SetValue(region->h);
	});
	layout->Add(suggest, 0, wxLEFT, 10);
	layout->Add(advanced, 0, wxLEFT | wxTOP, 10);
	layout->Add(details, 0, wxEXPAND);
	auto *export_btn = new wxButton(&dialog, wxID_ANY, _("Export debug data..."));
	auto const track = editor->CaptureForOverlay();
	export_btn->Enable(editor->plan && track && MotionTrackSettingsMatch(*track, editor->SelectedDirection(), editor->SelectedModel()));
	export_btn->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { dialog.EndModal(wxID_SAVE); });
	details->Add(export_btn, 0, wxLEFT, 10);
	if (export_btn->IsEnabled()) details->Add(new wxStaticText(&dialog, wxID_ANY, _("Export uses the accepted track and settings. Unsaved changes are ignored.")), 0, wxALL, 10);
	details->ShowItems(false);
	int const result = show();
	if (lifetime.expired() || generation != editor->analysis_generation || plan_generation != editor->plan_generation || editor->analyze_running_) return;
	if (result == wxID_SAVE) return editor->ExportDebug();
	if (result != wxID_OK) return;
	if (frame < 0 || frame != video->GetPresentedFrameN()) return;
	bool const region_changed = suggested || initial_box != std::array{x->GetValue(), y->GetValue(), w->GetValue(), h->GetValue()};
	if (region_changed)
		editor->SetOverlayRoi({.bounds = {.x = x->GetValue(), .y = y->GetValue(), .w = w->GetValue(), .h = h->GetValue()}}, true);
	auto pending = options;
	pending.smooth_frames = smooth->GetValue();
	pending.stabilization.enable = stabilize->GetValue();
	bool const tracking_changed = region_changed || editor->template_refresh != refresh->GetValue();
	editor->template_refresh = refresh->GetValue();
	OPT_SET("Tool/Motion Track/Template Refresh")->SetBool(editor->template_refresh);
	if (options.smooth_frames != pending.smooth_frames || options.stabilization.enable != pending.stabilization.enable) {
		options = pending;
		OPT_SET("Tool/Motion Track/Smooth Frames")->SetInt(options.smooth_frames);
		OPT_SET("Tool/Motion Track/Stabilize")->SetBool(options.stabilization.enable);
		editor->RefreshPlan();
	}
	else if (tracking_changed) {
		editor->diagnostic.clear();
		RefreshBar();
		if (region_changed) parent->Render();
	}
}

void VisualToolMotionTrack::ResetView() {
	view = {};
	if (lock) lock->Enable(CanRun(PlaneAction::Lock));
}

std::optional<VisualToolMotionTrack::PlaneView> VisualToolMotionTrack::PrepareView(int frame) {
	if (!locked || mode != Mode::Layout) return std::nullopt;
	auto track = editor->CaptureForOverlay();
	if (!track) return std::nullopt;
	auto pose = roi::LockedView(*track, frame);
	if (!pose) return std::nullopt;
	view = *pose;
	return PlaneView{.transform = perspective::Matrix3(view.inverse.matrix), .width = track->storage_width, .height = track->storage_height};
}

VisualToolMotionTrack::GestureContext VisualToolMotionTrack::CurrentGestureContext(int frame) const {
	auto const *line = c->GetCore().selectionController->GetActiveLine();
	// A delayed track layout refresh does not invalidate an independent static outline.
	return {.line_id = line ? line->Id : -1, .frame = frame,
		.generation = StaticMode() ? std::nullopt : std::optional{editor->plan_generation}};
}

bool VisualToolMotionTrack::GestureMatches(int frame) const {
	auto const current = CurrentGestureContext(frame);
	return perspective_creation ? perspective_creation->context == current : editor->edits.DragMatches(current);
}

roi::OverlaySnapshot VisualToolMotionTrack::CaptureOverlay(int frame) const {
	roi::OverlaySnapshot snapshot;
	snapshot.viewport.origin = video_pos;
	snapshot.viewport.extent = video_res;
	snapshot.identity.frame = frame;
	snapshot.editing_pose = roi_controller.CapturedPose();
	if (StaticMode()) return snapshot;
	snapshot.track = editor->CaptureForOverlay();
	snapshot.plan = editor->plan_preview_;
	snapshot.active_line = editor->apply_source_.BoundIndex(context->GetCore().selectionController->GetActiveLine());
	snapshot.editing_text = mode == Mode::Layout;
	snapshot.ui_scale = static_cast<float>(UiScale());
	if (snapshot.editing_text) snapshot.repair = interval;
	snapshot.view = view;
	if (snapshot.active_line) {
		auto const index = *snapshot.active_line;
		snapshot.draft = editor->TargetAt(index, frame, !compare || (!interval && !frame_only));
		if (auto const& draft = editor->edits.At(index).rejected; draft && draft->frame == frame && !editor->stale_layout) {
			snapshot.draft = draft->target;
			snapshot.rejected = true;
		}
		if (editor->edits.QuadEditor().IsProjectedGesture() && editor->edits.DragMatches(CurrentGestureContext(frame)))
			snapshot.draft = editor->edits.QuadEditor().Target();
	}
	snapshot.roi = editor->roi_draft.bounds;
	snapshot.region = editor->roi_draft.quad;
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
	if (snapshot.identity.frame < 0 || snapshot.identity.frame != context->GetCore().videoController->GetFrameN()
		|| (dragging && !GestureMatches(snapshot.identity.frame))) {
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
		if (IsPerspectiveInteractionActive() || roi_controller.Active()) return;
		parent->SetFocus();
		if (snapshot.editing_text)
			handle = roi::HitTextBox(snapshot, point);
		else if (StaticMode() && editor->edits.QuadEditor().Target()) {
			auto canvas = *editor->edits.QuadEditor().Target();
			for (auto& corner : canvas) {
				auto pos = VisualGuideToCanvas(ToGuidePoint(corner), parent->GetVisualGuideViewport());
				corner = {.x = pos.X(), .y = pos.Y()};
			}
			handle = HitTestPerspectiveQuad(canvas, {.x = point.X(), .y = point.Y()}, 8 * UiScale());
		}
	}
	// Keep the packet owner alive until the synchronous update has finished.
	auto const& quad = editor->edits.QuadEditor();
	auto const presentation = (quad.ActiveCorner() || quad.ActiveEdge()) && !event.AltDown() && !event.ShiftDown() && !event.CmdDown()
		&& (event.Dragging() || event.LeftUp()) ? parent->PresentedSubtitle() : std::nullopt;
	auto const snap = presentation ? SnapSource(*presentation, quad.IsProjectedGesture()) : SnapFrame{};
	if (StaticMode()) {
		shift_down = event.ShiftDown();
		ctrl_down = event.CmdDown();
		alt_down = event.AltDown();
		mouse_pos = event.Leaving() && !IsPerspectiveInteractionActive() ? Vector2D() : point;
		if (event.LeftDown()) BeginPerspectiveInteraction(handle, snapshot.identity.frame);
		else if (IsPerspectiveInteractionActive() && (event.LeftUp() || (event.Dragging() && event.LeftIsDown())))
			UpdatePerspectiveInteraction(event.LeftUp(), snap);
		if (!event.Leaving() || IsPerspectiveInteractionActive()) UpdateMagnifier();
		parent->RenderToolFeedback();
		return;
	}
	if (mode == Mode::Layout) {
		int const frame = snapshot.identity.frame;
		if (!storage || !snapshot.active_line || !snapshot.draft) {
			CancelGesture();
			return;
		}
		Vec2 const pointer{.x = storage->X(), .y = storage->Y()};
		auto const current = CurrentGestureContext(frame);
		if (event.LeftDown()) {
			if (handle == PerspectiveQuadHandle::None || editor->edits.BeginDrag(current, handle, pointer, snapshot.draft) != PerspectiveQuadEditError::None) return;
			drag_frame_only = !interval && (frame_only || roi::HitTextMarker(snapshot, point));
			dragging = true;
			if (!parent->HasCapture()) parent->CaptureMouse();
		}
		else if (editor->edits.DragMatches(current) && (event.Dragging() || event.LeftUp())) {
			PerspectiveQuadGestureModifiers const modifiers{.axis_locked = event.ShiftDown(), .symmetric = event.CmdDown()};
			if (event.LeftUp()) {
				auto target = editor->edits.FinishTrackedDrag(current, pointer, modifiers, snap);
				dragging = false;
				if (parent->HasCapture()) parent->ReleaseMouse();
				if (target && current == CurrentGestureContext(c->GetCore().videoController->GetPresentedFrameN()))
					editor->EditLayout(*snapshot.active_line, frame, *target,
						drag_frame_only ? FrameInterval{.first = frame, .last = frame} : interval);
			}
			else if (editor->edits.UpdateDrag(current, pointer, modifiers, snap) != PerspectiveQuadEditError::None) {
				CancelGesture();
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
		result = roi_controller.Press(snapshot, point, event.ShiftDown());
		if (roi_controller.Active()) {
			roi_before_drag = RoiCheckpoint{.region = editor->roi_draft, .anchor = editor->roi_anchor_, .changed = editor->roi_changed};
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
		editor->SetOverlayRoi({.bounds = result.edit->roi, .quad = result.edit->region}, result.edit->reanchor);
		editor->roi_changed = editor->session != nullptr;
		parent->Render();
	}
	if (event.LeftUp()) roi_before_drag.reset();
	if (result.handled) {
		std::string warning;
		if (roi_controller.Active()) {
			switch (result.limit) {
				case roi::RoiLimit::TooSmall: warning = from_wx(wxString::Format(_("The region must be at least %d pixels wide and high."), roi::RoiMinSide)); break;
				case roi::RoiLimit::TooLarge: warning = from_wx(wxString::Format(_("The region cannot exceed %d pixels on either side."), roi::RoiMaxSide)); break;
				case roi::RoiLimit::OutsideFrame: warning = from_wx(_("Keep the region inside the video frame.")); break;
				case roi::RoiLimit::None: warning = aegisub::plane_edit::LocalizedGeometryError(result.geometry_error); break;
			}
		}
		bool const feedback_changed = warning != roi_warning;
		roi_warning = std::move(warning);
		if (feedback_changed || event.LeftUp()) RefreshBar();
		if (feedback_changed && status) c->ShowStatus(from_wx(status->GetLabel()));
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
	if (dragging || IsPerspectiveInteractionActive() || roi_controller.Active() || compare || hide_guides) {
		CancelGesture();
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
	if (!event.HasAnyModifiers() && (event.GetKeyCode() == 'H' || (mode == Mode::Layout && (interval || frame_only) && event.GetKeyCode() == 'C'))) {
		if (event.GetKeyCode() == 'H') hide_guides = true;
		else compare = true;
		parent->Render();
		return true;
	}
	if (!parent->HasFocus() && !parent->HasCapture()) return false;
	if (StaticMode() && active_line && parent->HasFocus()
		&& !IsPerspectiveInteractionActive() && editor->edits.QuadEditor().IsEditable()
		&& editor->edits.QuadEditor().HasTarget()) {
		if (event.GetModifiers() == wxMOD_NONE && event.GetKeyCode() == 'Z') {
			if (!magnifier) magnifier = std::make_unique<VideoColorZoomPreview>(c, parent);
			UpdateMagnifier();
			return true;
		}
		if (event.GetKeyCode() == WXK_TAB && !event.ControlDown() && !event.AltDown()) {
			editor->edits.QuadEditor().CycleHandle(event.ShiftDown());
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
	if (event.GetKeyCode() != WXK_ESCAPE) return false;
	if (!IsPerspectiveInteractionActive() && !roi_controller.Active()) {
		if (auto index = editor->apply_source_.BoundIndex(c->GetCore().selectionController->GetActiveLine()); mode == Mode::Layout && index && editor->edits.DiscardDraft(*index)) {
			editor->RefreshPlan();
		}
		else if (StaticMode() && editor->edits.QuadEditor().IsEditable()) {
			if (editor->static_checkpoint && !perspective_plan) {
				(void)editor->edits.QuadEditor().ReplaceTarget(*editor->static_checkpoint);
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
	dragging = false;
	EndRoiDrag();
}

void VisualToolMotionTrack::EndRoiDrag() {
	if (roi_before_drag) {
		editor->roi_changed = roi_before_drag->changed;
		editor->roi_draft = roi_before_drag->region;
		editor->roi_anchor_ = roi_before_drag->anchor;
	}
	roi_before_drag.reset();
	roi_controller.CaptureLost();
	if (!roi_warning.empty()) {
		roi_warning.clear();
		RefreshBar();
		if (status) c->ShowStatus(from_wx(status->GetLabel()));
	}
	if (parent->HasCapture())
		parent->ReleaseMouse();
}

void VisualToolMotionTrack::OnMouseCaptureLost(wxMouseCaptureLostEvent& event) {
	CancelGesture();
	VisualToolBase::OnMouseCaptureLost(event);
	parent->Render();
}

void VisualToolMotionTrack::DrawOverlay(VideoOverlayDrawContext& draw) {
	if (hide_guides) return;
	if (StaticMode() && parent->ComposingFrame() == frame_number) {
		roi::DrawOutline(draw, parent->GetVisualGuideViewport(), canvas_size,
			{.editor = editor->edits.QuadEditor(), .creation = perspective_creation ? &perspective_creation->preview : nullptr,
			 .reachable = perspective_preview, .verified = perspective_plan.has_value(),
			 .active_line = active_line != nullptr, .protected_line = active_line && !editor->IndependentLine(*active_line), .best_fit = best_fit, .edge_anchor = perspective_edge_anchor},
			{.line_primary = agi::Color(42, 152, 255), .line_secondary = line_color_secondary_opt->GetColor(),
			 .highlight_primary = highlight_color_primary_opt->GetColor(), .highlight_secondary = highlight_color_secondary_opt->GetColor(),
			 .invalid_line = invalid_line_color_opt->GetColor(), .invalid_handle = invalid_handle_color_opt->GetColor(), .ui_scale = UiScale()});
		if (handle_latency) handle_latency->SetDetails(coalesced_inputs);
		handle_latency.reset();
		release_latency.reset();
		coalesced_inputs = 0;
	}
	auto overlay = CaptureOverlay(parent->ComposingFrame());
	roi::DrawOverlay(draw, overlay, {.primary = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor(), .secondary = OPT_GET("Colour/Visual Tools/Lines Secondary")->GetColor()});
	auto const hit = editor->edits.SnapPoint();
	if (!hit || !editor->edits.DragMatches(CurrentGestureContext(parent->ComposingFrame()))) {
		return;
	}
	auto center = VisualGuideToCanvas(ToGuidePoint(*hit), parent->GetVisualGuideViewport());
	if (editor->edits.QuadEditor().IsProjectedGesture()) {
		auto mapped = roi::PoseToAnchor(overlay.view, {static_cast<float>(hit->x), static_cast<float>(hit->y)});
		if (!mapped || overlay.viewport.storage_width <= 0 || overlay.viewport.storage_height <= 0) {
			return;
		}
		center = {video_pos.X() + (mapped->X() * video_res.X() / overlay.viewport.storage_width),
			video_pos.Y() + (mapped->Y() * video_res.Y() / overlay.viewport.storage_height)};
	}
	draw.SetLineColour(highlight_color_primary_opt->GetColor(), 1.F, 2);
	draw.SetFillColour(highlight_color_primary_opt->GetColor(), 0.F);
	draw.DrawCircle(center, static_cast<float>(10 * UiScale()));
}

double VisualToolMotionTrack::UiScale() const {
	return std::max(1.0, GetWindowScaleFactor(parent));
}

std::string VisualToolMotionTrack::LocalizedDiagnostic() const {
	if (auto const& validation = editor->edits.QuadEditor().Validation();
		validation && !*validation)
		return LocalizedGeometryError(validation->error);
	return perspective_diagnostic.empty() ? solver_diagnostic : perspective_diagnostic;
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
	return aegisub::plane_edit::UnreachableTargetDiagnostic(perspective_no_feasible_reason,
																perspective_no_feasible_metrics, perspective_decimal_places);
}

void VisualToolMotionTrack::ShowSubtitlePreview(std::unique_ptr<AssFile> subtitles) {
	if (!subtitles && !preview_subtitles) return;
	auto core = c->GetCore();
	if (auto *provider = core.project->VideoProvider()) {
		core.videoController->InvalidateRenderPacketCache();
		provider->LoadSubtitles(subtitles ? subtitles.get() : core.ass.get());
	}
	preview_subtitles = std::move(subtitles);
}

void VisualToolMotionTrack::RefreshTrackingPreview() {
	if (mode != Mode::Layout || editor->applied_generation == editor->plan_generation || !editor->CanApplyTrack()) {
		if (previewed_plan || !StaticMode()) ShowSubtitlePreview(nullptr);
		previewed_plan.reset();
		return;
	}
	if (previewed_plan == editor->plan_generation) return;
	auto core = c->GetCore();
	std::vector<AssDialogue *> outputs;
	ShowSubtitlePreview(editor->apply_source_.PreviewCopy(*core.ass, *editor->plan, core.project->Timecodes(), outputs));
	previewed_plan = editor->plan_generation;
}

void VisualToolMotionTrack::ClearPerspectivePreview() {
	++preview_revision;
	solver_diagnostic.clear();
	perspective_plan.reset();
	perspective_no_feasible_reason = perspective::NoFeasibleReason::None;
	perspective_no_feasible_metrics.reset();
	perspective_preview.reset();
}

void VisualToolMotionTrack::FinishPerspectivePreview(unsigned long long revision, perspective::PerspectivePreview const& solved) {
	preview_running = false;
	if (!SubtitleRowsReady() || !StaticMode() || !IsPerspectiveInteractionActive() || !GestureMatches(c->GetCore().videoController->GetPresentedFrameN())) return;
	if (revision != preview_revision) return UpdatePerspectivePreview();
	perspective_preview = solved.reachable;
	if (solved.text && active_line && editor->IndependentLine(*active_line)) {
		// A drag owns a detached copy. Subsequent samples can use the provider's
		// normal single-row update without touching history or the live line.
		if (!preview_subtitles) {
			auto copy = std::make_unique<AssFile>(*c->GetCore().ass);
			std::next(copy->Events.begin(), active_line->Row)->Text = *solved.text;
			ShowSubtitlePreview(std::move(copy));
		}
		else if (auto *provider = c->GetCore().project->VideoProvider()) {
			auto row = std::next(preview_subtitles->Events.begin(), active_line->Row);
			row->Text = *solved.text;
			c->GetCore().videoController->InvalidateRenderPacketCache();
			provider->UpdateSubtitles(preview_subtitles.get(), &*row);
		}
	}
	else ShowSubtitlePreview(nullptr);
	if (solved.error == perspective::SolverError::NoFeasibleCandidate) {
		perspective_no_feasible_reason = solved.no_feasible_reason;
		perspective_no_feasible_metrics = solved.no_feasible_metrics;
		solver_diagnostic = UnreachableTargetDiagnostic();
	}
	RefreshBar();
	parent->RenderToolFeedback();
}

void VisualToolMotionTrack::UpdatePerspectivePreview(bool refit) {
	ClearPerspectivePreview();
	if (!StaticMode()) return;
	auto const& quad = editor->edits.QuadEditor();
	if (!IsPerspectiveInteractionActive()) ShowSubtitlePreview(nullptr);
	if (!active_line || !editor->static_source || !quad.IsBound() || !quad.IsEditable()) return;
	auto const target = perspective_creation ? std::optional{perspective_creation->preview} : quad.Target();
	if (!target || (!perspective_creation && !quad.IsModified() && !(refit && editor->static_checkpoint)) || !perspective::ValidateQuad(*target)) {
		ShowSubtitlePreview(nullptr);
		return;
	}
	auto const context = CurrentPerspectiveApplyContext();
	if (!context)
		return;

	perspective::PerspectiveOptions const options{
			.scale_policy = fit_text_to_target ? perspective::PerspectiveScalePolicy::Fit : perspective::PerspectiveScalePolicy::Preserve,
			.best_fit = best_fit,
			.representation_policy = fax_frz_only ? perspective::PerspectiveRepresentationPolicy::FaxFrzOnly : perspective::PerspectiveRepresentationPolicy::Automatic,
			.decimal_places = perspective_decimal_places, .shape_tolerance = perspective_shape_tolerance,
			.edge_anchor = perspective_edge_anchor};
	if (IsPerspectiveInteractionActive()) {
		if (preview_running) return;
		preview_running = true;
		auto const revision = preview_revision;
		agi::dispatch::Background().Async([this, revision, source = *editor->static_source, quad = *target,
			mapping = context->output_mapping, options, lifetime = agi::ui::WeakLifetime(preview_lifetime)] {
			auto solved = perspective::SolvePerspectivePreview(source, quad, mapping, options);
			agi::ui::MainAsyncIfAlive(lifetime, [this, revision, solved] {
				FinishPerspectivePreview(revision, solved);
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
	else {
		if (planned.error == perspective::PerspectivePlanError::NoChange) return;
		if (planned.solver_error == perspective::SolverError::NoFeasibleCandidate) {
			perspective_no_feasible_reason = planned.solver_no_feasible_reason;
			perspective_no_feasible_metrics = planned.solver_no_feasible_metrics;
			solver_diagnostic = UnreachableTargetDiagnostic();
		}
		else
			solver_diagnostic = DescribePerspectiveFailure(planned);
	}
}

void VisualToolMotionTrack::BeginPerspectiveInteraction(perspective::PerspectiveQuadHandle handle, int frame) {
	auto const point = CurrentPerspectivePoint();
	auto const& viewport = parent->GetVisualGuideViewport();
	if (!point || !editor->edits.QuadEditor().IsEditable()
		|| (editor->edits.QuadEditor().IsBound() && !active_line)
		|| !IsVisualGuideViewportMappable(viewport)
		|| !IsInsideVideoViewport(mouse_pos))
		return;

	// A previous Apply failure describes the old target. Once the user starts
	// repairing or replacing it, let live validation own the toolbar message.
	bool const had_diagnostic = !LocalizedDiagnostic().empty();
	solver_diagnostic.clear();
	perspective_diagnostic.clear();
	if (had_diagnostic)
		c->ShowStatus({});
	RefreshBar();

	if (editor->edits.QuadEditor().HasTarget()) {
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
				UpdatePerspectivePreview();
				CommitPerspective();
				RefreshBar();
				c->ShowStatus(DescribeEdgeAnchor(perspective_edge_anchor));
				parent->Render();
				return;
			}
		}
		if (handle != perspective::PerspectiveQuadHandle::None) {
			auto const error = editor->edits.BeginDrag(CurrentGestureContext(frame), handle, *point);
			if (error == perspective::PerspectiveQuadEditError::None) {
				dragging = true;
				if (!parent->HasCapture()) parent->CaptureMouse();
				return;
			}
			perspective_diagnostic = LocalizedQuadEditError(error);
			c->ShowStatus(perspective_diagnostic);
			RefreshBar();
		}
		return;
	}

	perspective_creation = PerspectiveCreationGesture {
		.context = CurrentGestureContext(frame),
		.anchor = *point,
		.canvas_anchor = mouse_pos,
		.preview = perspective::PerspectiveQuadFromOppositeCorners(
			*point, *point,
			editor->static_source
				? perspective::PerspectiveFirstEdgeDirection(*editor->static_source)
				: std::optional<perspective::Vec2> {})};
	dragging = true;
	if (!parent->HasCapture()) parent->CaptureMouse();
}

void VisualToolMotionTrack::UpdatePerspectiveInteraction(bool release, SnapFrame const& frame) {
	if (perf_trace::IsCategoryEnabled(perf_trace::Category::Video)) {
		if (release) release_latency.emplace("perspective.release_to_outline");
		else {
			if (!handle_latency) handle_latency.emplace("perspective.input_to_handle");
			++coalesced_inputs;
		}
	}
	if (auto point = CurrentPerspectivePoint()) {
		if (editor->edits.QuadEditor().IsGestureActive()) {
			perspective::PerspectiveQuadGestureModifiers modifiers;
			modifiers.axis_locked = shift_down;
			modifiers.symmetric = ctrl_down;
			if (auto const error =
					editor->edits.UpdateDrag(CurrentGestureContext(c->GetCore().videoController->GetPresentedFrameN()), *point, modifiers, frame);
				error != perspective::PerspectiveQuadEditError::None) {
				// Mid-drag rejections are the ones users read as the tool being
				// broken: the handle stops following the cursor with no reason
				// given. Report it without cancelling, so releasing still keeps
				// the last good shape.
				perspective_diagnostic = LocalizedQuadEditError(error);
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
			UpdatePerspectivePreview();
		}
	}
	RefreshBar();
	if (release) {
		FinishPerspectiveInteraction();
		if (!perspective_plan && release_latency) {
			release_latency->Cancel();
			release_latency.reset();
		}
	}
}

void VisualToolMotionTrack::FinishPerspectiveInteraction() {
	if (!IsPerspectiveInteractionActive())
		return;

	bool const modified = editor->edits.QuadEditor().GestureChanged() || perspective_creation.has_value();
	if (editor->edits.QuadEditor().IsGestureActive()) {
		if (auto const error = editor->edits.QuadEditor().FinishGesture();
			error != perspective::PerspectiveQuadEditError::None) {
			perspective_diagnostic = LocalizedQuadEditError(error);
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
			}
			else if (auto const error = editor->edits.QuadEditor().ReplaceTarget(
					perspective_creation->preview);
				error != perspective::PerspectiveQuadEditError::None) {
				perspective_diagnostic = LocalizedQuadEditError(error);
			}
		}
	}
	perspective_creation.reset();
	dragging = false;
	if (parent->HasCapture())
		parent->ReleaseMouse();
	parent->SetFocus();
	UpdatePerspectivePreview();
	if (modified && perspective_diagnostic.empty()) CommitPerspective();
	RefreshBar();

	if (auto const& validation = editor->edits.QuadEditor().Validation();
		validation && !*validation)
		c->ShowStatus(LocalizedGeometryError(validation->error));
	else if (auto message = LocalizedDiagnostic(); !message.empty())
		c->ShowStatus(message);
}

void VisualToolMotionTrack::CancelPerspectiveInteraction(bool render) {
	if (!IsPerspectiveInteractionActive())
		return;

	// Cancelling restores the pre-gesture target, so a failure here means the
	// state machine is inconsistent rather than the user doing something odd.
	// Still worth surfacing: silently leaving a half-applied drag is worse.
	if (editor->edits.QuadEditor().IsGestureActive()) {
		if (auto const error = editor->edits.QuadEditor().CancelGesture();
			error != perspective::PerspectiveQuadEditError::None) {
			perspective_diagnostic = LocalizedQuadEditError(error);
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
	return editor->edits.QuadEditor().IsGestureActive()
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

void VisualToolMotionTrack::ClearPerspectiveBinding() {
	CancelPerspectiveInteraction(false);
	editor->edits.QuadEditor().Clear();
	editor->static_source.reset();
	perspective_diagnostic.clear();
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
	if (!SelectedLineMatchesSource()) editor->SaveStaticOutline();
	auto const *selected = c->GetCore().selectionController->GetActiveLine();
	if (auto id = editor->edits.TemporaryLine(); id && (!selected || selected->Id != *id)) {
		editor->edits.EndTemporary();
		editor->static_source.reset();
		mode = PerspectiveRebindMode::AcceptCurrent;
	}
	perspective_diagnostic.clear();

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

	std::optional<perspective::Quad> tracked_target;
	if (mode == PerspectiveRebindMode::AcceptCurrent && editor->session && !editor->stale_layout
		&& !editor->apply_source_.Applied() && !editor->edits.TemporaryLine()) {
		if (auto index = editor->apply_source_.BoundIndex(active_line); index && active_line == selected) {
			auto target = editor->TargetAt(*index, frame_number);
			if (target && editor->edits.BeginTemporary(*index)) {
				for (auto& p : *target) {
					p.x /= current_context->output_mapping.scale_x;
					p.y /= current_context->output_mapping.scale_y;
				}
				tracked_target = target;
			}
		}
	}
	bool const editable =
		captured.source->apply_blocker == perspective::AssApplyBlocker::None;
	perspective::PerspectiveQuadEditError bind_error =
		perspective::PerspectiveQuadEditError::InvalidSource;
	switch (mode) {
		case PerspectiveRebindMode::PreserveTarget:
			bind_error = editor->edits.QuadEditor().RefreshCurrent(
				captured.source->current_quad, editable);
			break;
		case PerspectiveRebindMode::AcceptCurrent:
			editor->static_checkpoint.reset();
			bind_error = editor->edits.QuadEditor().Bind(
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
	if (editable && tracked_target) {
		auto error = editor->edits.QuadEditor().ReplaceTarget(*tracked_target);
		if (error != perspective::PerspectiveQuadEditError::None) perspective_diagnostic = LocalizedQuadEditError(error);
	}
	else if (editor->IndependentLine(*active_line) && mode == PerspectiveRebindMode::AcceptCurrent) {
		auto saved = editor->static_outlines.extract(active_line->Id);
		if (editable && !saved.empty() && editor->MatchesStatic(saved.mapped().source)) {
			auto error = editor->edits.QuadEditor().ReplaceTarget(saved.mapped().target);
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
	if (auto message = LocalizedDiagnostic(); !message.empty()) {
		c->ShowStatus(message);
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
	if (auto point = editor->edits.QuadEditor().SelectedPoint()) {
		auto const canvas = VisualGuideToCanvas(ToGuidePoint(*point), parent->GetVisualGuideViewport());
		sample = wxPoint(wxRound(canvas.X()), wxRound(canvas.Y()));
	}
	magnifier->UpdateAt(parent->MapClientToStoragePixel(sample), pointer);
}

bool VisualToolMotionTrack::SupportsNudge() const {
	return StaticMode();
}

bool VisualToolMotionTrack::Nudge(Vector2D direction, VisualNudgeMagnitude magnitude) {
	if (!StaticMode() || !active_line || IsPerspectiveInteractionActive())
		return false;
	if (!editor->edits.QuadEditor().IsBound() || !editor->edits.QuadEditor().IsEditable()
		|| !editor->edits.QuadEditor().HasTarget())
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
	if (editor->edits.QuadEditor().SelectedPoint() && !magnifier)
		magnifier = std::make_unique<VideoColorZoomPreview>(c, parent);
	auto const& scale = context->output_mapping;
	return NudgePerspective({.x = direction.x * 0.1 / scale.scale_x, .y = direction.y * 0.1 / scale.scale_y});
}

bool VisualToolMotionTrack::NudgePerspective(perspective::Vec2 delta) {
	perspective_diagnostic.clear();
	// Nudging into the coordinate limit is the common rejection here, and a
	// keypress that does nothing at all reads as a dead hotkey.
	if (auto const error = editor->edits.QuadEditor().Nudge(delta);
		error != perspective::PerspectiveQuadEditError::None) {
		perspective_diagnostic = LocalizedQuadEditError(error);
		c->ShowStatus(perspective_diagnostic);
		RefreshBar();
		parent->Render();
		return false;
	}
	UpdateMagnifier();
	UpdatePerspectivePreview();
	CommitPerspective(true);
	RefreshBar();
	parent->Render();
	return true;
}

void VisualToolMotionTrack::ResetOutline(bool use_current) {
	if (!active_line || !editor->edits.QuadEditor().IsEditable()) return;
	CancelPerspectiveInteraction(false);
	editor->static_checkpoint.reset();
	if (use_current) {
		(void)editor->edits.QuadEditor().UseCurrent();
	}
	else (void)editor->edits.QuadEditor().DropTarget();
	perspective_diagnostic.clear();
	perspective_edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	UpdatePerspectivePreview();
	RefreshBar();
	parent->SetFocus();
	parent->Render();
}


void VisualToolMotionTrack::RefreshAfterSolverOptionChange() {
	if (!SubtitleRowsReady() || !StaticMode()) return;
	UpdatePerspectivePreview(true);
	CommitPerspective();
	c->ShowStatus(LocalizedDiagnostic());
	RefreshBar();
	parent->Render();
}

void VisualToolMotionTrack::OnFileChanged() {
	previewed_plan.reset();
	if (!command_session.IsLocalCommitInProgress()) command_session.ResetCommitId();
	CancelGesture();
	if (!StaticMode()) {
		ClearPerspectivePreview();
		RefreshBar();
		return;
	}

	if (command_session.IsLocalCommitInProgress()) {
		RebindPerspective(PerspectiveRebindMode::AcceptCurrent);
		return;
	}

	bool const preserve_target = editor->edits.QuadEditor().IsModified() && SelectedLineMatchesSource();
	RebindPerspective(preserve_target
		? PerspectiveRebindMode::PreserveTarget
		: PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnFrameChanged() {
	command_session.ResetCommitId();
	magnifier.reset();
	CancelGesture();
	// The same line's geometry is frame-invariant unless it is animated, and
	// animated geometry is already read-only, so an edited target must survive
	// seeks instead of being discarded.
	if (StaticMode())
		RebindPerspective(editor->edits.QuadEditor().IsModified() ? PerspectiveRebindMode::PreserveTarget : PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnLineChanged() {
	command_session.ResetCommitId();
	CancelGesture();
	if (!StaticMode()) return RefreshBar();
	locked = false;
	interval.reset();
	RebindPerspective(SelectedLineMatchesSource()
		? PerspectiveRebindMode::PreserveTarget
		: PerspectiveRebindMode::AcceptCurrent);
}

void VisualToolMotionTrack::OnCoordinateSystemsChanged() {
	CancelGesture();
	RebindPerspective();
}
