#include "visual_tool_measure.h"
#include "visual_tool_measure_shared.h"

#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "project.h"
#include "compat.h"
#include "utils.h"
#include "video_display.h"
#include "video_overlay_draw_context.h"
#include "visual_guide_interaction.h"
#include "visual_guide_overlay.h"
#include <algorithm>
#include <wx/event.h>
#include <wx/toolbar.h>
#include <wx/translation.h>

namespace {
constexpr float kHitTolerance = 5.0f;

VisualGuide const* FindGuide(
	VisualGuideSnapshotView const& snapshot,
	std::string const& id) {
	auto const found = std::find_if(
		snapshot.guides.begin(), snapshot.guides.end(), [&id](VisualGuide const& guide) {
			return guide.id == id;
		});
	return found == snapshot.guides.end() ? nullptr : &*found;
}

VisualGuideOverlayStyle MakeOverlayStyle(
	agi::OptionValue const* line_colour,
	agi::OptionValue const* highlight_colour) {
	VisualGuideOverlayStyle style;
	style.line_colour = line_colour->GetColor();
	style.highlight_colour = highlight_colour->GetColor();
	// Fixed white label border for contrast; the selected state borrows the
	// highlight colour instead. Not user-configurable to avoid a new option.
	style.label_border_colour = {255, 255, 255};
	style.label_font_size = OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt();
	return style;
}

wxString MaximumGuidesStatusMessage() {
	return fmt_tl(
		"A maximum of %d visual guides is allowed.",
		static_cast<int>(VisualGuideController::MaximumGuideCount));
}

}

VisualToolMeasure::VisualToolMeasure(VideoDisplay *parent, agi::Context *context)
	: VisualToolBase(parent, context), controller(context->GetUI().visualGuideController) {
	auto core = c->GetCore();
	connections.push_back(core.project->AddVideoProviderListener([this](AsyncVideoProvider *) {
		if (!SubtitleRowsReady()) return;
		CancelInteraction(false);
		this->parent->Render();
	}));
	connections.push_back(core.project->AddTimecodesListener([this](agi::vfr::Framerate const&) {
		if (!SubtitleRowsReady()) return;
		CancelInteraction(false);
		this->parent->Render();
	}));
}

VisualToolMeasure::~VisualToolMeasure() {
	CancelInteraction(false);
	if (toolbar)
		toolbar->Unbind(wxEVT_TOOL, &VisualToolMeasure::OnSubTool, this);
}

std::optional<VisualGuidePoint> VisualToolMeasure::CurrentGuidePoint(bool clamp) const {
	auto point = CanvasToVisualGuide(mouse_pos, parent->GetVisualGuideViewport());
	if (!point)
		return std::nullopt;
	if (clamp)
		return ClampVisualGuidePointToScript(*point, parent->GetVisualGuideViewport());
	return point;
}

bool VisualToolMeasure::IsInsideVideoViewport(Vector2D point) const {
	auto const& viewport = parent->GetVisualGuideViewport();
	return IsVisualGuideViewportMappable(viewport)
		&& point.X() >= viewport.canvas_x
		&& point.Y() >= viewport.canvas_y
		&& point.X() <= viewport.canvas_x + viewport.canvas_width
		&& point.Y() <= viewport.canvas_y + viewport.canvas_height;
}

void VisualToolMeasure::BeginInteraction(wxMouseEvent&) {
	if (!controller || !IsInsideVideoViewport(mouse_pos))
		return;

	auto const viewport = parent->GetVisualGuideViewport();
	if (auto hit = parent->HitTestGuides(mouse_pos, controller->CaptureView(), viewport, kHitTolerance)) {
		std::optional<VisualGuide> guide;
		{
			auto const snapshot = controller->CaptureView();
			if (auto const* found = FindGuide(snapshot, hit.id))
				guide = *found;
		}
		if (!guide)
			return;
		controller->Select(hit.id);

		auto point = CanvasToVisualGuide(mouse_pos, viewport);
		if (!point)
			return;

		original_guide = std::move(*guide);
		editing_id = hit.id;
		drag_start_point = ClampVisualGuidePointToScript(*point, viewport);
		switch (hit.part) {
			case VisualGuideHitPart::FirstEndpoint:
				interaction = Interaction::DraggingFirstEndpoint;
				break;
			case VisualGuideHitPart::SecondEndpoint:
				interaction = Interaction::DraggingSecondEndpoint;
				break;
			case VisualGuideHitPart::Line:
			case VisualGuideHitPart::Label:
				// Dragging the info box translates the whole guide, like the body.
				interaction = Interaction::DraggingLine;
				break;
			case VisualGuideHitPart::None:
				return;
		}
	}
	else {
		auto point = CurrentGuidePoint(true);
		if (!point)
			return;

		controller->Select(std::nullopt);
		VisualGuide preview;
		preview.id = "preview";
		preview.first = *point;
		preview.second = *point;
		preview_guide = preview;
		interaction = Interaction::CreatingMeasurement;
	}

	dragging = true;
	parent->CaptureMouse();
}

void VisualToolMeasure::UpdateInteraction() {
	if (interaction == Interaction::None)
		return;

	auto const viewport = parent->GetVisualGuideViewport();
	if (interaction == Interaction::CreatingMeasurement) {
		auto point = CurrentGuidePoint(true);
		if (point && preview_guide)
			preview_guide->second = SnapVisualGuideMeasurementPoint(
				preview_guide->first, *point, shift_down);
		return;
	}

	if (!editing_id || !original_guide)
		return;

	auto point = CanvasToVisualGuide(mouse_pos, viewport);
	if (!point)
		return;
	point = ClampVisualGuidePointToScript(*point, viewport);

	VisualGuideDragAction action = VisualGuideDragAction::MoveGuide;
	switch (interaction) {
		case Interaction::DraggingLine:
			break;
		case Interaction::DraggingFirstEndpoint:
			action = VisualGuideDragAction::MoveFirstEndpoint;
			break;
		case Interaction::DraggingSecondEndpoint:
			action = VisualGuideDragAction::MoveSecondEndpoint;
			break;
		case Interaction::None:
		case Interaction::CreatingMeasurement:
			return;
	}
	auto updated = ApplyVisualGuideDrag(
		*original_guide, action, drag_start_point, *point, shift_down, viewport);
	controller->Update(*editing_id, std::move(updated));
}

void VisualToolMeasure::FinishInteraction() {
	if (interaction == Interaction::None)
		return;

	if (interaction == Interaction::CreatingMeasurement && preview_guide) {
		auto const viewport = parent->GetVisualGuideViewport();
		auto const first = VisualGuideToCanvas(preview_guide->first, viewport);
		auto const second = VisualGuideToCanvas(preview_guide->second, viewport);
		if ((first - second).SquareLen() > kHitTolerance * kHitTolerance) {
			preview_guide->id.clear();
			if (auto id = controller->Add(*preview_guide))
				controller->Select(*id);
			else
				c->ShowStatus(from_wx(MaximumGuidesStatusMessage()));
		}
	}

	interaction = Interaction::None;
	editing_id.reset();
	original_guide.reset();
	preview_guide.reset();
	dragging = false;
	if (parent->HasCapture())
		parent->ReleaseMouse();
	parent->SetFocus();
}

void VisualToolMeasure::CancelInteraction(bool render) {
	if (interaction == Interaction::None)
		return;

	auto id = editing_id;
	auto original = original_guide;
	interaction = Interaction::None;
	editing_id.reset();
	original_guide.reset();
	preview_guide.reset();
	dragging = false;

	if (id && original)
		controller->Update(*id, std::move(*original));
	if (parent->HasCapture())
		parent->ReleaseMouse();
	if (render)
		parent->Render();
}

void VisualToolMeasure::OnMouseEvent(wxMouseEvent& event) {
	shift_down = event.ShiftDown();
	ctrl_down = event.CmdDown();
	alt_down = event.AltDown();
	if (event.Leaving() && interaction == Interaction::None) {
		mouse_pos = Vector2D();
		parent->RenderToolFeedback();
		return;
	}

	auto const point = event.GetPosition();
	mouse_pos = Vector2D(point.x, point.y);
	if (event.ButtonDown())
		parent->SetFocus();

	if (event.LeftDown())
		BeginInteraction(event);
	else if (interaction != Interaction::None) {
		if (event.LeftIsDown())
			UpdateInteraction();
		else {
			// wx can deliver the release position without a preceding motion event.
			// Apply it before committing so guides end exactly where the user let go.
			UpdateInteraction();
			FinishInteraction();
		}
	}
	parent->RenderToolFeedback();
}

bool VisualToolMeasure::OnKeyDown(wxKeyEvent& event) {
	if (event.GetKeyCode() == WXK_ESCAPE && interaction != Interaction::None) {
		CancelInteraction();
		return true;
	}
	return event.GetKeyCode() == WXK_DELETE && RemoveSelectedGuide();
}

bool VisualToolMeasure::RemoveSelectedGuide() {
	if (!controller)
		return false;

	auto const view = controller->CaptureView();
	if (!view.selected_id)
		return false;
	auto const selected_id = *view.selected_id;
	auto const* guide = FindGuide(view, selected_id);
	if (!guide) {
		// Stale selection must not swallow Video-context Delete hotkeys.
		controller->Select(std::nullopt);
		return false;
	}
	return controller->Remove(selected_id);
}

void VisualToolMeasure::DrawHandles(VideoOverlayDrawContext& context, VisualGuide const& guide) {
	aegisub::visual_measure::DrawGuideHandles(context, parent->GetVisualGuideViewport(), guide,
											  MakeOverlayStyle(line_color_primary_opt, highlight_color_primary_opt));
}

void VisualToolMeasure::DrawOverlay(VideoOverlayDrawContext& context) {
	if (preview_guide) {
		VisualGuideOverlay overlay;
		overlay.DrawGuide(
			context,
			parent->GetVisualGuideViewport(),
			*preview_guide,
			true,
			MakeOverlayStyle(line_color_primary_opt, highlight_color_primary_opt));
		DrawHandles(context, *preview_guide);
		return;
	}

	if (!controller)
		return;
	auto const view = controller->CaptureView();
	if (!view.selected_id)
		return;
	if (auto const* guide = FindGuide(view, *view.selected_id))
		DrawHandles(context, *guide);
}

void VisualToolMeasure::OnSubTool(wxCommandEvent& event) {
	if (!SubtitleRowsReady()) return;
	if (event.GetId() == clear_button && controller) {
		CancelInteraction();
		controller->Clear();
	}
}

void VisualToolMeasure::SetToolbar(wxToolBar *new_toolbar) {
	if (toolbar)
		toolbar->Unbind(wxEVT_TOOL, &VisualToolMeasure::OnSubTool, this);
	toolbar = new_toolbar;
	if (!toolbar)
		return;
	toolbar->ClearTools();
	toolbar->Bind(wxEVT_TOOL, &VisualToolMeasure::OnSubTool, this);
	int const icon_size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	toolbar->SetToolBitmapSize(wxSize(icon_size, icon_size));
	clear_button = toolbar->AddTool(
							  wxID_ANY, _("Clear all guides"),
							  wxBitmapBundle::FromBitmap(CMD_ICON_GET(delete_button, wxLayout_Default, icon_size)),
							  _("Remove all visual guides"))
					   ->GetId();
	toolbar->Realize();
	toolbar->Show(true);
}

void VisualToolMeasure::OnFileChanged() { CancelInteraction(false); }
void VisualToolMeasure::OnFrameChanged() { CancelInteraction(false); }
void VisualToolMeasure::OnLineChanged() { CancelInteraction(false); }
void VisualToolMeasure::OnCoordinateSystemsChanged() { CancelInteraction(false); }
void VisualToolMeasure::OnDisplayAreaChanged() { CancelInteraction(false); }

void VisualToolMeasure::OnMouseCaptureLost(wxMouseCaptureLostEvent& event) {
	if (!SubtitleRowsReady()) return;
	CancelInteraction(false);
	VisualToolBase::OnMouseCaptureLost(event);
}
