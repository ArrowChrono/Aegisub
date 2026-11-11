// Copyright (c) 2011, 2013, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include "visual_tool_edit_adapter.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "project.h"
#include "perf_trace.h"
#include "selection_controller.h"
#include "video_controller.h"
#include "video_display.h"
#include "video_overlay_draw_context_opengl.h"
#include "visual_ass_edit.h"

#include <libaegisub/scope_exit.h>

#include <algorithm>

#include <wx/event.h>

using namespace aegisub::visual_edit;

VisualToolEditAdapter::VisualToolEditAdapter(VideoDisplay *parent, agi::Context *context, Mode mode)
	: VisualToolBase(parent, context), controller(mode) {
	auto core = c->GetCore();
	connections.emplace_back(core.selectionController->AddSelectionListener(&VisualToolEditAdapter::SynchronizeSelection, this));
	connections.emplace_back(core.project->AddTimecodesListener([this](agi::vfr::Framerate const&) {
		FinishCurrentInteraction();
		OnFileChanged();
		this->parent->Render();
	}));
}

void VisualToolEditAdapter::OnFileChanged() {
	controller.FinishInteraction();
	if (!(video_res.X() > 0 && video_res.Y() > 0))
		return;
	auto core = c->GetCore();
	lines.clear();
	for (auto& line : core.ass->Events)
		lines.emplace(line.Id, &line);
	std::set<int> selected;
	for (auto line : core.selectionController->GetSelectedSet())
		selected.insert(line->Id);
	auto active = core.selectionController->GetActiveLine();
	controller.Reset(BuildLines(*core.ass, core.project->Timecodes(), script_res), std::move(selected),
					 active ? std::optional<int>(active->Id) : std::nullopt,
					 {.number = frame_number, .time_ms = core.videoController->TimeAtFrame(frame_number)}, {.video_position = video_pos, .video_size = video_res, .script_size = script_res});
	initialized = true;
	parent->ResetToolPresentation();
	UpdateToolbar();
}

void VisualToolEditAdapter::OnFileChanged(int type, AssDialogue const *changed) {
	if (!initialized || !changed || type != AssFile::COMMIT_DIAG_TEXT || !lines.contains(changed->Id) || controller.IsInteracting() || !controller.DraftChanges().empty()) {
		OnFileChanged();
		return;
	}
	auto core = c->GetCore();
	auto line = ReadLine(*changed, core.ass->GetStyle(changed->Style), script_res, core.project->Timecodes());
	controller.UpdateLines(std::span(&line, 1));
	parent->ResetToolPresentation();
	UpdateToolbar();
}
void VisualToolEditAdapter::FinishCurrentInteraction() {
	if (controller.IsInteracting())
		ApplyResult(controller.FinishInteraction());
}

void VisualToolEditAdapter::SynchronizeSelection() {
	if (!initialized || synchronizing_selection)
		return;
	FinishCurrentInteraction();
	auto core = c->GetCore();
	std::set<int> selected;
	for (auto line : core.selectionController->GetSelectedSet())
		selected.insert(line->Id);
	auto active = core.selectionController->GetActiveLine();
	if ((active && !lines.contains(active->Id)) || std::ranges::any_of(selected, [&](int id) { return !lines.contains(id); })) {
		OnFileChanged();
		return;
	}
	controller.SetSelection(std::move(selected), active ? std::optional<int>(active->Id) : std::nullopt);
	parent->ResetToolPresentation();
	parent->Render();
	UpdateToolbar();
}

void VisualToolEditAdapter::OnLineChanged() { SynchronizeSelection(); }
void VisualToolEditAdapter::OnCoordinateSystemsChanged() { OnFileChanged(); }
void VisualToolEditAdapter::OnDisplayAreaChanged() {
	if (!initialized)
		OnFileChanged();
	else {
		FinishCurrentInteraction();
		controller.SetViewport({.video_position = video_pos, .video_size = video_res, .script_size = script_res});
	}
}
void VisualToolEditAdapter::OnFrameChanged() {
	if (!initialized)
		return;
	FinishCurrentInteraction();
	controller.SetFrame({.number = frame_number, .time_ms = c->GetCore().videoController->TimeAtFrame(frame_number)});
	UpdateToolbar();
}

std::optional<std::vector<VisualTextEdit>> VisualToolEditAdapter::PlanOverrides(std::span<OverrideEdit const> edits) {
	for (auto const& edit : edits) {
		auto *line = lines.at(edit.id);
		CaptureGeometrySnapshot(line);
		if (edit.restore_source) {
			geometry_overrides.try_emplace(line);
			continue;
		}
		switch (edit.intent) {
			case OverrideIntent::Translation: SetGeometryEditKind(GeometryEditKind::Translation, edit.translation); break;
			case OverrideIntent::Endpoint: SetGeometryEditKind(GeometryEditKind::Endpoint); break;
			case OverrideIntent::Origin:
			case OverrideIntent::Affine: SetGeometryEditKind(GeometryEditKind::Affine); break;
			case OverrideIntent::Perspective: SetGeometryEditKind(GeometryEditKind::Perspective); break;
		}
		QueueGeometryOverride(line, edit.tag, edit.value);
	}
	auto planned = PlanGeometryEdit();
	if (!planned)
		return std::nullopt;
	std::vector<VisualTextEdit> result;
	result.reserve(planned->size());
	for (auto const& [line, text] : *planned)
		result.push_back({.id = line->Id, .row = line->Row, .original_text = geometry_snapshots.at(line).Source().Text.get(), .text = text});
	return result;
}

void VisualToolEditAdapter::ApplyResult(Result const& result, wxString message, bool focus) {
	auto core = c->GetCore();
	if (result.interaction_ended) {
		dragging = false;
		holding = false;
	}
	if (result.selection_changed) {
		synchronizing_selection = true;
		auto guard = agi::make_scope_exit([&] { synchronizing_selection = false; });
		Selection selected;
		for (int id : controller.SelectedLines())
			selected.insert(lines.at(id));
		auto active = controller.ActiveLine();
		core.selectionController->SetSelectionAndActive(std::move(selected), active ? lines.at(*active) : nullptr);
	}
	dragging = controller.IsInteracting();
	holding = false;
	if (result.interaction_began) {
		commit_id_reset_timer.Stop();
		if (!parent->HasCapture())
			parent->CaptureMouse();
		BeginInteractionPacing(static_cast<int>(controller.SelectedLines().size()));
	}
	for (auto const& edit : controller.IncrementalChanges()) {
		auto line = lines.at(edit.id);
		if (line->Text.get() == edit.text)
			continue;
		line->Text = edit.text;
		if (changed_line_set.insert(line).second) {
			single_changed_line = changed_lines.empty() ? line : nullptr;
			changed_lines.push_back(line);
		}
	}
	Commit(std::move(message));
	if (result.interaction_ended) {
		EndInteractionPacing(true, static_cast<int>(controller.SelectedLines().size()));
		if (parent->HasCapture())
			parent->ReleaseMouse();
		if (focus)
			parent->SetFocus();
	}
	else if (controller.IsInteracting() && !controller.IncrementalChanges().empty())
		ScheduleInteractionRender();
	else if (result.geometry_changed)
		parent->RenderToolFeedback();
	if (!controller.IsInteracting()) {
		controller.AcceptChanges();
		command_session.ResetCommitId();
		ReportGeometryError();
	}
	if (result.toolbar_changed)
		UpdateToolbar();
}

void VisualToolEditAdapter::OnMouseEvent(wxMouseEvent& event) {
	if (!initialized)
		return;
	PointerPhase phase = PointerPhase::Move;
	if (event.Leaving())
		phase = PointerPhase::Leave;
	else if (event.Entering())
		phase = PointerPhase::Enter;
	else if (event.LeftDown())
		phase = PointerPhase::Press;
	else if (event.LeftUp())
		phase = PointerPhase::Release;
	else if (event.LeftDClick())
		phase = PointerPhase::DoubleClick;
	if (event.LeftDown() || event.LeftDClick() || event.LeftUp() || (controller.IsInteracting() && (event.Moving() || event.Dragging()))) {
		char const *trace_phase = event.LeftDown() || event.LeftDClick() ? "visual_tool.input.down"
								  : event.LeftUp()                       ? "visual_tool.input.up"
																		 : "visual_tool.input.motion";
		perf_trace::ObserveVideoUiDuration(trace_phase, 0.0, event.LeftIsDown() ? 1 : 0, controller.IsInteracting() ? 1 : 0);
	}
	auto point = event.GetPosition();
	mouse_pos = {point.x, point.y};
	PointerInput input{.phase = phase, .position = mouse_pos, .left_down = event.LeftIsDown(), .shift = event.ShiftDown(), .control = event.CmdDown(), .alt = event.AltDown()};
	auto displayed = parent->GetToolPresentationSnapshot();
	OverridePlanner planner;
	if (GeometryLinkingEnabled()) {
		planner = [this](std::span<OverrideEdit const> edits) { return PlanOverrides(edits); };
		if (phase == PointerPhase::DoubleClick)
			BeginGeometryGesture();
	}
	ApplyResult(controller.Pointer(input, displayed.get(), phase == PointerPhase::Press, planner), phase == PointerPhase::DoubleClick ? _("positioning") : wxString{});
	if (phase == PointerPhase::Press) {
		bool preserve_move_times = false;
		if (planner) {
			drag_start = mouse_pos;
			BeginGeometryGesture(true);
			for (int id : controller.SelectedMoveLines()) {
				auto const& snapshot = geometry_snapshots.at(lines.at(id));
				preserve_move_times |= snapshot.HasClip() || snapshot.HasOrigin();
			}
		}
		ApplyResult(controller.BeginPreparedPress(preserve_move_times, planner));
	}
}

void VisualToolEditAdapter::OnMouseCaptureLost(wxMouseCaptureLostEvent&) {
	ApplyResult(controller.FinishInteraction(), {}, false);
	parent->RenderNow();
}

void VisualToolEditAdapter::ToggleMovePosition() {
	FinishCurrentInteraction();
	ApplyResult(controller.ToggleMovePosition());
	parent->ResetToolPresentation();
	parent->Render();
}

std::shared_ptr<const VisualToolRenderSnapshot> VisualToolEditAdapter::CaptureRenderSnapshot(
	std::shared_ptr<const VisualToolRenderContext> const& context) const {
	if (!initialized)
		return {};
	Style style;
	style.highlight_primary = to_wx(highlight_color_primary_opt->GetColor()).GetRGB();
	style.highlight_secondary = to_wx(highlight_color_secondary_opt->GetColor()).GetRGB();
	style.line_primary = to_wx(line_color_primary_opt->GetColor()).GetRGB();
	style.line_secondary = to_wx(line_color_secondary_opt->GetColor()).GetRGB();
	style.shaded_alpha = static_cast<float>(shaded_area_alpha_opt->GetDouble());
	return controller.CaptureSnapshot(context, style);
}

void VisualToolEditAdapter::DrawOverlay(VideoOverlayDrawContext& context) {
	if (auto snapshot = CaptureRenderSnapshot({}))
		snapshot->Draw(context);
}
void VisualToolEditAdapter::Draw() {
	OpenGLVideoOverlayDrawContext context(gl);
	DrawOverlay(context);
}
