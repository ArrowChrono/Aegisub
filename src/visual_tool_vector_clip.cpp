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

#include "visual_tool_vector_clip.h"

#include "visual_ass_edit.h"
#include "video_display.h"
#include "visual_tool_path.h"
#include "ass/path_layout.h"

#include "ass_dialogue.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "perf_trace.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "utils.h"

#include <libaegisub/make_unique.h>

#include <algorithm>
#include <wx/toolbar.h>

/// Button IDs
enum {
	BUTTON_DRAG = 1300,
	BUTTON_LINE,
	BUTTON_BICUBIC,
	BUTTON_CONVERT,
	BUTTON_INSERT,
	BUTTON_REMOVE,
	BUTTON_FREEHAND,
	BUTTON_FREEHAND_SMOOTH,
	BUTTON_MOVE,
	BUTTON_LAST,
	BUTTON_COPY_DRAWING,
	BUTTON_SNAP
};

static_assert(VisualToolVectorClip::kSubModeCount == BUTTON_LAST - BUTTON_DRAG,
	"vector clip sub-mode count must match toolbar button range");

VisualToolVectorClip::VisualToolVectorClip(VideoDisplay *parent, agi::Context *context)
: VisualTool<VisualToolVectorClipDraggableFeature>(parent, context)
{
}

VisualToolVectorClip::~VisualToolVectorClip() {
	if (toolBar) toolBar->Unbind(wxEVT_TOOL, &VisualToolVectorClip::OnSubTool, this);
}

void VisualToolVectorClip::SetToolbar(wxToolBar *toolBar) {
	if (this->toolBar)
		this->toolBar->Unbind(wxEVT_TOOL, &VisualToolVectorClip::OnSubTool, this);
	this->toolBar = toolBar;

	const int icon_size = GetVideoUiIconSize(toolBar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	toolBar->SetToolBitmapSize(wxSize(icon_size, icon_size));

#define ICON(name) wxBitmapBundle::FromBitmap(CMD_ICON_GET(name, wxLayout_Default, icon_size))
	toolBar->AddTool(BUTTON_DRAG, _("Drag"), ICON(visual_vector_clip_drag), _("Drag control points"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_LINE, _("Line"), ICON(visual_vector_clip_line), _("Appends a line"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_MOVE, _("Move"), ICON(visual_vector_clip_move), _("Appends a move point"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_BICUBIC, _("Bicubic"), ICON(visual_vector_clip_bicubic), _("Appends a bezier bicubic curve"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_CONVERT, _("Convert"), ICON(visual_vector_clip_convert), _("Converts a segment between line and bicubic"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_INSERT, _("Insert"), ICON(visual_vector_clip_insert), _("Inserts a control point"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_REMOVE, _("Remove"), ICON(visual_vector_clip_remove), _("Removes a control point"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_FREEHAND, _("Freehand"), ICON(visual_vector_clip_freehand), _("Draws a freehand shape"), wxITEM_CHECK);
	toolBar->AddTool(BUTTON_FREEHAND_SMOOTH, _("Freehand smooth"), ICON(visual_vector_clip_freehand_smooth), _("Draws a smoothed freehand shape"), wxITEM_CHECK);
	toolBar->ToggleTool(BUTTON_DRAG, true);
	toolBar->AddTool(BUTTON_COPY_DRAWING, _("Copy to vector drawing"), ICON(visual_vector_clip), _("Copy the current clip to a drawing draft"));
	toolBar->AddTool(BUTTON_SNAP, _("Snapping"), ICON(visual_snap), _("Snap to nodes, curve extrema and intersections"), wxITEM_CHECK);
	toolBar->ToggleTool(BUTTON_SNAP, snapping);
	toolBar->Realize();
	toolBar->Show(true);
	toolBar->Bind(wxEVT_TOOL, &VisualToolVectorClip::OnSubTool, this);
	SetMode(features.empty());
#undef ICON
}

void VisualToolVectorClip::OnSubTool(wxCommandEvent &event) {
	if (event.GetId() == BUTTON_SNAP) {
		if (!IsInteracting()) snapping = event.IsChecked();
		toolBar->ToggleTool(BUTTON_SNAP, snapping);
		return;
	}
	if (event.GetId() == BUTTON_COPY_DRAWING) {
		if (!active_line || IsInteracting()) return;
		try {
			bool excluded = false;
			auto core = c->GetCore();
			auto ref = aegisub::path_layout::Reference(*core.ass, *active_line, false, aegisub::path_layout::ClipSlot::Vector, &excluded);
			if (ref.different) throw std::invalid_argument("Ambiguous clip");
			auto copy = aegisub::drawing::CopyReference(ref.data);
			parent->CallAfter([display = parent, context = c, owner = this, excluded, id = active_line->Id, revision = core.subsController->GetDocumentRevision(), generation = core.subsController->GetDocumentGeneration(), copy = std::move(copy)]() mutable {
				if (display->CurrentTool() != owner || display->IsBeingDeleted() || !owner->SubtitleRowsReady() || owner->IsInteracting() || !owner->active_line || owner->active_line->Id != id) return;
				auto current = context->GetCore();
				if (current.subsController->GetDocumentRevision() != revision || current.subsController->GetDocumentGeneration() != generation) return;
				auto next = std::make_unique<VisualToolPath>(display, context, true);
				auto *tool = next.get();
				display->SetTool(std::move(next));
				tool->LoadReference(std::move(copy), excluded);
			});
		}
		catch (std::invalid_argument const&) {
			c->ShowStatus(from_wx(_("Cannot copy this clip. Check its scale and drawing commands.")));
		}
		return;
	}
	if (event.GetId() < BUTTON_DRAG || event.GetId() >= BUTTON_LAST) {
		event.Skip();
		return;
	}
	SetSubMode(event.GetId() - BUTTON_DRAG);
}

void VisualToolVectorClip::SetMode(int new_mode) {
	mode = new_mode;
	parent->RefreshCursor();

	// Toolbar is null until SetToolbar runs; command/hotkey paths may call earlier.
	if (!toolBar)
		return;

	// Manually enforce radio behavior as we want one selection in the bar
	// rather than one per group
	for (int i = BUTTON_DRAG; i < BUTTON_LAST; i++)
		toolBar->ToggleTool(i, i == new_mode + BUTTON_DRAG);
}

bool VisualToolVectorClip::SetSubMode(int new_mode) {
	if (new_mode < 0 || new_mode >= kSubModeCount)
		return false;
	SetMode(IsInteracting() ? mode : new_mode);
	return !IsInteracting();
}

void VisualToolVectorClip::DrawOverlay(VideoOverlayDrawContext &context) {
	if (!active_line || path.empty()) return;
	assert(overlay_features.size() == features.size());
	std::size_t index = 0;
	for (auto& feature : features) {
		auto& overlay = overlay_features[index++];
		overlay.position = feature.pos;
		overlay.active = &feature == active_feature;
		overlay.selected = sel_features.count(&feature) != 0;
	}
	aegisub::visual_vector_clip::DrawOverlay(context, {
														  .path = path,
														  .features = overlay_features,
														  .mode = static_cast<aegisub::visual_vector_clip::Mode>(mode),
														  .inverse = inverse,
														  .video_position = video_pos,
														  .video_size = video_res,
														  .pointer = mouse_pos,
														  .pointer_valid = static_cast<bool>(mouse_pos),
														  .holding = holding && static_cast<bool>(drag_start),
														  .drag_start = drag_start,
														  .line_colour = Palette().primary,
														  .highlight_primary = Palette().highlight_primary,
														  .highlight_secondary = Palette().highlight_secondary,
														  .shaded_alpha = preview_mode == PreviewMode::Wire ? 0.f : static_cast<float>(shaded_area_alpha_opt->GetDouble()),
													  });
	if (IsInteracting() && snap_guide) aegisub::visual_vector_clip::DrawSnap(context, *snap_guide, video_res, Palette().highlight_secondary, video_pos);
}

Vector2D VisualToolVectorClip::Snap(Vector2D point, std::optional<aegisub::visual_vector_clip::Node> moving) {
	using namespace aegisub::visual_vector_clip;
	snap_guide.reset();
	if (!snapping || shift_down) return point;
	snap_guide = SnapTarget(path, point, {1, 1}, video_res, {.canvas = false, .grid = false, .geometry = {.implicit_close = true}}, moving ? NodeSelection{*moving} : PendingAppendNodes(path));
	return snap_guide ? snap_guide->position : point;
}

void VisualToolVectorClip::MakeFeature(size_t idx) {
	auto const start = overlay_features.size();
	aegisub::visual_vector_clip::AppendFeatures(path, idx, overlay_features);
	for (std::size_t i = start; i < overlay_features.size(); ++i) {
		auto const& source = overlay_features[i];
		auto feature = agi::make_unique<Feature>();
		feature->idx = source.curve_index;
		feature->point = source.point;
		feature->pos = source.position;
		feature->type = source.square ? DRAG_SMALL_SQUARE : DRAG_SMALL_CIRCLE;
		features.push_back(*feature.release());
	}
}

void VisualToolVectorClip::MakeFeatures() {
	overlay_features.clear();
	sel_features.clear();
	features.clear();
	active_feature = nullptr;
	for (size_t i = 0; i < path.commands.size(); ++i)
		MakeFeature(i);
}

std::optional<std::string> VisualToolVectorClip::BuildClipValue() const {
	aegisub::visual_vector_clip::ClipCoordinates coords{.video_position = video_pos, .video_size = video_res, .script_size = script_res};
	if (!aegisub::visual_vector_clip::IsEncodable(path, coords, scale)) return {};
	return aegisub::visual_vector_clip::BuildClipValue(coords.Encode(path, scale), scale);
}

bool VisualToolVectorClip::Save(std::string const& value) {
	auto core = c->GetCore();
	bool changed = false;
	for (auto line : core.selectionController->GetSelectedSet()) {
		std::string const previous_text = line->Text.get();
		SetOverride(line, "\\clip", value);
		changed |= previous_text != line->Text.get();
	}
	return changed;
}

void VisualToolVectorClip::Commit(wxString message) {
	auto value = BuildClipValue();
	if (!value) {
		CancelInteraction(true);
		c->ShowStatus(from_wx(_("This clip exceeds the coordinate range at its current scale.")));
		DoRefresh();
		return;
	}
	// Selection-only events must not rewrite other selected subtitle lines.
	if (value == last_committed_clip)
		return;

	auto const& selected = c->GetCore().selectionController->GetSelectedSet();
	bool const has_selection = !selected.empty();
	perf_trace::VideoUiDurationScope total_trace(
		"visual_tool.vector_clip.commit",
		mode,
		static_cast<int>(selected.size()));
	bool changed = false;
	{
		perf_trace::VideoUiDurationScope save_trace(
			"visual_tool.vector_clip.save",
			static_cast<int>(path.commands.size()),
			static_cast<int>(selected.size()));
		changed = Save(*value);
	}
	if (changed) {
		VisualToolBase::Commit(message);
	}
	else {
		ClearChangedLines();
	}
	if (has_selection)
		last_committed_clip = std::move(*value);
}

void VisualToolVectorClip::UpdateDrag(Feature *feature) {
	using namespace aegisub::visual_vector_clip;
	if (sel_features.size() == 1 && mouse_pos != drag_start)
		feature->pos = Snap(feature->pos, Node{feature->idx, feature->point});
	else
		snap_guide.reset();
	agi::ass::drawing::Point target{.x = feature->pos.X(), .y = feature->pos.Y()};
	if (sel_features.size() != 1)
		Control(path.commands.at(feature->idx), feature->point) = target;
	else if (MoveNode(path, constraints, {feature->idx, feature->point}, target, alt_down)) {
		for (auto& f : features) {
			auto p = Control(path.commands.at(f.idx), f.point);
			f.pos = {static_cast<float>(p.x), static_cast<float>(p.y)};
		}
	}
}

bool VisualToolVectorClip::InterruptGesture(bool release_capture) {
	if (!IsInteracting()) return false;
	auto revision = command_session.GetCommitId();
	CancelInteraction(release_capture);
	// Only undo the live edit owned by this gesture. A box or an unmoved
	// handle has no commit, and another editor may already own the revision.
	auto& subs = c->GetCore().subsController;
	if (revision >= 0 && subs->GetDocumentRevision() == revision && !subs->IsUndoStackEmpty())
		subs->Undo();
	else
		DoRefresh();
	parent->RenderToolFeedback();
	return true;
}

bool VisualToolVectorClip::OnKeyDown(wxKeyEvent& event) {
	return event.GetKeyCode() == WXK_ESCAPE && !event.HasModifiers() && InterruptGesture(true);
}

void VisualToolVectorClip::OnDoubleClick() {
	if (mode == 0 && active_feature)
		aegisub::visual_vector_clip::CycleConstraint(path, constraints, {active_feature->idx, active_feature->point});
}

bool VisualToolVectorClip::InitializeDrag(Feature *feature) {
	snap_guide.reset();
	command_session.ResetCommitId();
	if (!CanEditSelectedClips(true)) return false;
	if (mode != 5) return true;
	aegisub::visual_vector_clip::RemovePoint(path, feature->idx, feature->point, false);
	constraints.clear();
	active_feature = nullptr;
	MakeFeatures();
	Commit(_("delete control point"));
	return false;
}

bool VisualToolVectorClip::InitializeHold() {
	snap_guide.reset();
	command_session.ResetCommitId();
	if (!CanEditSelectedClips(true)) return false;
	using namespace aegisub::visual_vector_clip;
	auto const submode = static_cast<Mode>(mode);
	if (submode == Mode::Drag) {
		box_start.clear();
		for (auto f : sel_features) box_start.emplace(f->idx, f->point);
		return true;
	}
	if (submode == Mode::Line || submode == Mode::Bicubic) {
		Append(path, submode, mouse_pos);
		sel_features.clear();
		MakeFeature(path.commands.size() - 1);
		UpdateHold();
		return true;
	}
	if (submode == Mode::Convert || submode == Mode::Insert) {
		if (auto const closest = FindClosest(path, mouse_pos)) {
			if (submode == Mode::Insert)
				Insert(path, *closest);
			else
				Convert(path, *closest);
			constraints.clear();
		}
		MakeFeatures();
		Commit();
		return false;
	}
	if (submode == Mode::Freehand || submode == Mode::FreehandSmooth) {
		sel_features.clear();
		features.clear();
		overlay_features.clear();
		active_feature = nullptr;
		constraints.clear();
		BeginFreehand(path, mouse_pos);
		return true;
	}
	if (submode == Mode::Move) {
		Append(path, submode, mouse_pos);
		MakeFeatures();
		Commit(_("append move point"));
	}
	return false;
}

void VisualToolVectorClip::UpdateHold() {
	// Box selection
	if (mode == 0) {
		auto selected = aegisub::visual_vector_clip::BoxSelection(aegisub::visual_vector_clip::MakeFeatures(path), drag_start, mouse_pos, box_start);
		sel_features.clear();
		for (auto& f : features)
			if (selected.contains({f.idx, f.point})) sel_features.insert(&f);

		return;
	}

	auto const submode = static_cast<aegisub::visual_vector_clip::Mode>(mode);
	if (mode == 1 || mode == 2) {
		auto const point = Snap(mouse_pos);
		aegisub::visual_vector_clip::UpdateAppend(path, submode, point);
		if (mode == 1)
			features.back().pos = point;
		else
			MakeFeatures();
	}
	else if (mode == 6 || mode == 7) {
		auto const original_size = path.commands.size();
		aegisub::visual_vector_clip::UpdateFreehand(path, submode, mouse_pos, !holding);
		if (path.commands.size() != original_size)
			MakeFeature(path.commands.size() - 1);
		if (!holding) {
			SetMode(0);
			MakeFeatures();
		}
	}
}

void VisualToolVectorClip::DoRefresh() {
	constraints.clear();
	PreviewChanged();
	if (!active_line) {
		path.commands.clear();
		last_committed_clip.clear();
		MakeFeatures();
		return;
	}

	aegisub::visual_vector_clip::ClipDecoder decoder{.coordinates = {.video_position = video_pos, .video_size = video_res, .script_size = script_res}};
	inverse = aegisub::visual_edit::ReadVectorClip(active_line->Text.get(), &decoder).inverse;
	scale = decoder.scale;
	path = std::move(decoder.path);
	auto value = BuildClipValue();
	if (!value) path.commands.clear();
	last_committed_clip = value.value_or("");

	MakeFeatures();
}