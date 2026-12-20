// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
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

/// @file visual_tool_scale.cpp
/// @brief X/Y scaling visual typesetting tool
/// @ingroup visual_ts

#include "visual_tool_scale.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "libresrc/libresrc.h"
#include "numeric_utils.h"
#include "options.h"
#include "selection_controller.h"
#include "utils.h"
#include "video_overlay_draw_context.h"
#include "video_overlay_helpers.h"
#include "visual_ass_edit.h"
#include "visual_tool_render_snapshot.h"
#include "visual_tool_scale_policy.h"
#include "visual_tool_transform_overlay.h"

#include <libaegisub/scope_exit.h>

#include <cmath>
#include <optional>
#include <utility>
#include <vector>
#include <wx/colour.h>
#include <wx/toolbar.h>

namespace {
using visual_tool_scale_policy::Axis;
using visual_tool_scale_policy::NormalizeSelectionTo100;

std::optional<Axis> ToPolicyAxis(VisualScaleAxis axis) {
	switch (axis) {
		case VisualScaleAxis::X: return Axis::X;
		case VisualScaleAxis::Y: return Axis::Y;
	}
	return std::nullopt;
}

using aegisub::visual_transform::DrawScaleOverlay;
using aegisub::visual_transform::ScaleOverlayState;

class ScaleRenderSnapshot final : public VisualToolRenderSnapshot {
	ScaleOverlayState state;
public:
	ScaleRenderSnapshot(std::shared_ptr<const VisualToolRenderContext> context, ScaleOverlayState const& state)
	: VisualToolRenderSnapshot(std::move(context)), state(state) {}

	void Draw(VideoOverlayDrawContext &context) const override { DrawScaleOverlay(context, state); }
};
}

VisualToolScale::VisualToolScale(VideoDisplay *parent, agi::Context *context)
: VisualTool<VisualDraggableFeature>(parent, context)
{
	connections.push_back(context->GetCore().selectionController->AddSelectionListener(
		&VisualToolScale::UpdateToolbarState, this));
}

VisualToolScale::~VisualToolScale() {
	if (toolbar)
		toolbar->Unbind(wxEVT_TOOL, &VisualToolScale::OnSubTool, this);
}

void VisualToolScale::SetToolbar(wxToolBar *new_toolbar) {
	if (toolbar)
		toolbar->Unbind(wxEVT_TOOL, &VisualToolScale::OnSubTool, this);
	toolbar = new_toolbar;
	normalize_x_button = -1;
	normalize_y_button = -1;
	if (!toolbar)
		return;

	int const icon_size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	toolbar->SetToolBitmapSize(wxSize(icon_size, icon_size));
	toolbar->AddSeparator();
	normalize_x_button = toolbar->AddTool(
		wxID_ANY, _("Set X to 100%"),
		wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_scale_x_100, wxLayout_Default, icon_size)),
		_("Set X scale to 100% and adjust Y to preserve the ratio"))->GetId();
	normalize_y_button = toolbar->AddTool(
		wxID_ANY, _("Set Y to 100%"),
		wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_scale_y_100, wxLayout_Default, icon_size)),
		_("Set Y scale to 100% and adjust X to preserve the ratio"))->GetId();
	toolbar->Realize();
	toolbar->Show(true);
	toolbar->Bind(wxEVT_TOOL, &VisualToolScale::OnSubTool, this);
	UpdateToolbarState();
}

void VisualToolScale::OnSubTool(wxCommandEvent &event) {
	if (!SubtitleRowsReady()) return;
	if (event.GetId() == normalize_x_button) {
		NormalizeScale(VisualScaleAxis::X);
		return;
	}
	if (event.GetId() == normalize_y_button)
		NormalizeScale(VisualScaleAxis::Y);
}

void VisualToolScale::UpdateToolbarState() {
	if (!toolbar)
		return;

	if (normalize_x_button >= 0)
		toolbar->EnableTool(normalize_x_button, CanNormalizeScale(VisualScaleAxis::X));
	if (normalize_y_button >= 0)
		toolbar->EnableTool(normalize_y_button, CanNormalizeScale(VisualScaleAxis::Y));
}

bool VisualToolScale::CanNormalizeScale(VisualScaleAxis axis) {
	auto const fixed_axis = ToPolicyAxis(axis);
	if (!active_line || !fixed_axis)
		return false;

	auto const& selected = c->GetCore().selectionController->GetSelectedSet();
	if (selected.empty())
		return false;

	std::vector<Vector2D> current;
	current.reserve(selected.size());
	for (auto *line : selected) {
		Vector2D scale;
		GetLineScale(line, scale);
		current.push_back(scale);
	}
	return NormalizeSelectionTo100(current, *fixed_axis).has_value();
}

bool VisualToolScale::NormalizeScale(VisualScaleAxis axis) {
	if (!SubtitleRowsReady()) return false;
	BeginGeometryGesture();
	auto const fixed_axis = ToPolicyAxis(axis);
	if (!active_line || !fixed_axis)
		return false;

	auto const& selected = c->GetCore().selectionController->GetSelectedSet();
	std::vector<AssDialogue *> lines;
	std::vector<Vector2D> current;
	lines.reserve(selected.size());
	current.reserve(selected.size());
	for (auto *line : selected) {
		Vector2D scale;
		GetLineScale(line, scale);
		lines.push_back(line);
		current.push_back(scale);
	}
	auto normalized = NormalizeSelectionTo100(current, *fixed_axis);
	if (!normalized)
		return false;

	command_session.ResetCommitId();
	auto reset_commit_id = agi::make_scope_exit([this] { command_session.ResetCommitId(); });
	for (std::size_t i = 0; i < lines.size(); ++i) {
		QueueGeometryOverride(lines[i], "\\fscx", float_to_string((*normalized)[i].X()));
		QueueGeometryOverride(lines[i], "\\fscy", float_to_string((*normalized)[i].Y()));
	}
	if (!FinishGeometryEdit()) {
		ReportGeometryError();
		return false;
	}
	CommitAndRefresh(_("scale normalization"));
	return true;
}

void VisualToolScale::DrawOverlay(VideoOverlayDrawContext &context) {
	if (!active_line) return;

	ScaleOverlayState const state{
		.scale = scale,
		.pos = pos,
		.video_res = video_res,
		.rx = rx,
		.ry = ry,
		.rz = rz,
		.perspective_z_scale = video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(script_res, layout_res),
		.line_color_primary = to_wx(line_color_primary_opt->GetColor()).GetRGB(),
		.line_color_secondary = to_wx(line_color_secondary_opt->GetColor()).GetRGB(),
		.highlight_color = to_wx(highlight_color_primary_opt->GetColor()).GetRGB(),
	};
	DrawScaleOverlay(context, state);
}

std::shared_ptr<const VisualToolRenderSnapshot> VisualToolScale::CaptureRenderSnapshot(
	std::shared_ptr<const VisualToolRenderContext> const& context) const {
	if (!active_line || rx != 0.f || ry != 0.f || rz != 0.f)
		return {};

	ScaleOverlayState const state{
		.scale = scale,
		.pos = pos,
		.video_res = video_res,
		.rx = rx,
		.ry = ry,
		.rz = rz,
		.perspective_z_scale = video_overlay_helpers::GetLayoutResAdjustedPerspectiveZScale(script_res, layout_res),
		.line_color_primary = to_wx(line_color_primary_opt->GetColor()).GetRGB(),
		.line_color_secondary = to_wx(line_color_secondary_opt->GetColor()).GetRGB(),
		.highlight_color = to_wx(highlight_color_primary_opt->GetColor()).GetRGB(),
	};
	return std::make_shared<ScaleRenderSnapshot>(context, state);
}

bool VisualToolScale::InitializeHold() {
	initial_scale = scale;
	return true;
}

void VisualToolScale::UpdateHold() {
	auto value = visual_tool_scale_policy::ScaleDrag(initial_scale, mouse_pos - drag_start, shift_down, alt_down, ctrl_down);
	if (!value)
		return;
	scale = *value;

	QueueSelectedGeometryOverride("\\fscx", std::to_string(static_cast<int>(scale.X())));
	QueueSelectedGeometryOverride("\\fscy", std::to_string(static_cast<int>(scale.Y())));
}

void VisualToolScale::DoRefresh() {
	if (!active_line) {
		UpdateToolbarState();
		return;
	}

	auto const line = aegisub::visual_edit::ReadLine(*active_line, c->GetCore().ass->GetStyle(active_line->Style), script_res);
	scale = line.scale;
	rx = line.rotation_x;
	ry = line.rotation_y;
	rz = line.rotation_z;
	pos = FromScriptCoords(line.position);
	UpdateToolbarState();
}

bool VisualToolScale::Nudge(Vector2D direction, VisualNudgeMagnitude magnitude) {
	BeginGeometryGesture();
	if (!active_line)
		return false;

	float const step = static_cast<float>(GetNudgeStep(
		"Tool/Visual/Nudge/Scale Step",
		"Tool/Visual/Nudge/Scale Step Large",
		magnitude));

	auto const next = visual_tool_scale_policy::Nudge(scale, direction, step);
	if (!next)
		return false;
	scale = *next;
	QueueSelectedGeometryOverride("\\fscx", float_to_string(scale.X()));
	QueueSelectedGeometryOverride("\\fscy", float_to_string(scale.Y()));

	if (!FinishGeometryEdit()) {
		DoRefresh();
		ReportGeometryError();
		return false;
	}
	DoRefresh();
	CommitNudge();
	return true;
}
