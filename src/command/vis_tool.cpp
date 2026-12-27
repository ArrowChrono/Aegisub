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

#include "command.h"

#include "../include/aegisub/context.h"
#include "../include/aegisub/context_ui.h"
#include "../libresrc/libresrc.h"
#include "../project.h"
#include "../video_display.h"
#include "../visual_tool_clip.h"
#include "../visual_tool_cross.h"
#include "../visual_tool_drag.h"
#include "../visual_tool_measure.h"
#include "../visual_tool_motion_track.h"
#include "../visual_tool_rotatexy.h"
#include "../visual_tool_rotatez.h"
#include "../visual_tool_scale.h"
#include "../visual_tool_shear.h"
#include "../visual_tool_vector_clip.h"
#include "../visual_tool_path.h"
#include "../visual_tool_path_toolbar.h"

#include <libaegisub/make_unique.h>

namespace {
	using cmd::Command;

	template<class T>
	struct visual_tool_command : public Command {
		CMD_TYPE(COMMAND_VALIDATE | COMMAND_RADIO)

		bool Validate(const agi::Context *c) override {
			return !!c->GetCore().project->VideoProvider();
		}

		bool IsActive(const agi::Context *c) override {
			return c->GetUI().videoDisplay->ToolIsType(typeid(T));
		}

		void operator()(agi::Context *c) override {
			auto video_display = c->GetUI().videoDisplay;
			video_display->SetTool(agi::make_unique<T>(video_display, c));
		}
	};

	struct visual_geometry_linking final : public Command {
		CMD_NAME("video/tool/geometry_linking")
		CMD_ICON(toggle_audio_link)
		STR_MENU("Geometry Linking")
		STR_DISP("Geometry Linking")
		STR_HELP("Link origins and clips to supported subtitle geometry edits")
		CMD_TYPE(COMMAND_TOGGLE | COMMAND_VALIDATE)
		bool Validate(agi::Context const *c) override {
			return c->GetUI().videoDisplay != nullptr;
		}
		bool IsActive(agi::Context const *c) override {
			return c->GetUI().videoDisplay->GeometryLinkingEnabled();
		}
		void operator()(agi::Context *c) override {
			c->GetUI().videoDisplay->ToggleGeometryLinking();
		}
	};

	struct visual_mode_cross final : public visual_tool_command<VisualToolCross> {
		CMD_NAME("video/tool/cross")
		CMD_ICON(visual_standard)
		STR_MENU("Standard")
		STR_DISP("Standard")
		STR_HELP("Standard mode, double click sets position")
	};

	struct visual_mode_drag final : public visual_tool_command<VisualToolDrag> {
		CMD_NAME("video/tool/drag")
		CMD_ICON(visual_move)
		STR_MENU("Drag")
		STR_DISP("Drag")
		STR_HELP("Drag subtitles")
	};

	struct visual_mode_measure final : public visual_tool_command<VisualToolMeasure> {
		CMD_NAME("video/tool/measure")
		CMD_ICON(visual_measure)
		STR_MENU("Measure")
		STR_DISP("Measure")
		STR_HELP("Measure with temporary guides")
	};

	struct visual_mode_rotate_z final : public visual_tool_command<VisualToolRotateZ> {
		CMD_NAME("video/tool/rotate/z")
		CMD_ICON(visual_rotatez)
		STR_MENU("Rotate Z")
		STR_DISP("Rotate Z")
		STR_HELP("Rotate subtitles on their Z axis")
	};

	struct visual_mode_rotate_xy final : public visual_tool_command<VisualToolRotateXY> {
		CMD_NAME("video/tool/rotate/xy")
		CMD_ICON(visual_rotatexy)
		STR_MENU("Rotate XY")
		STR_DISP("Rotate XY")
		STR_HELP("Rotate subtitles on their X and Y axes")
	};

	struct visual_mode_scale final : public visual_tool_command<VisualToolScale> {
		CMD_NAME("video/tool/scale")
		CMD_ICON(visual_scale)
		STR_MENU("Scale")
		STR_DISP("Scale")
		STR_HELP("Scale subtitles on X and Y axes")
	};

	struct visual_mode_clip final : public visual_tool_command<VisualToolClip> {
		CMD_NAME("video/tool/clip")
		CMD_ICON(visual_clip)
		STR_MENU("Clip")
		STR_DISP("Clip")
		STR_HELP("Clip subtitles to a rectangle")
	};

	struct visual_mode_vector_clip final : public visual_tool_command<VisualToolVectorClip> {
		CMD_NAME("video/tool/vector_clip")
		CMD_ICON(visual_vector_clip)
		STR_MENU("Vector Clip")
		STR_DISP("Vector Clip")
		STR_HELP("Clip subtitles to a vectorial area")
	};

	struct visual_mode_shear final : public visual_tool_command<VisualToolShear> {
		CMD_NAME("video/tool/shear")
		CMD_ICON(visual_shear)
		STR_MENU("Shear")
		STR_DISP("Shear")
		STR_HELP("Shear subtitles on X and Y axes")
	};

	template <VisualShearAxis Axis>
	struct visual_shear_reset : public Command {
		CMD_TYPE(COMMAND_VALIDATE)

		bool Validate(const agi::Context *c) override {
			auto *display = c->GetUI().videoDisplay;
			return display && display->CanResetShearTool(Axis);
		}

		void operator()(agi::Context *c) override {
			if (auto *display = c->GetUI().videoDisplay)
				display->ResetShearTool(Axis);
		}
	};

	struct visual_shear_reset_x final : public visual_shear_reset<VisualShearAxis::X> {
		CMD_NAME("video/tool/shear/reset/x")
		CMD_ICON(visual_shear)
		STR_MENU("Shear: Reset X")
		STR_DISP("Shear: Reset X")
		STR_HELP("Set X shear to zero for the selected subtitles")
	};

	struct visual_shear_reset_y final : public visual_shear_reset<VisualShearAxis::Y> {
		CMD_NAME("video/tool/shear/reset/y")
		CMD_ICON(visual_shear)
		STR_MENU("Shear: Reset Y")
		STR_DISP("Shear: Reset Y")
		STR_HELP("Set Y shear to zero for the selected subtitles")
	};

	template<VisualScaleAxis Axis>
	struct visual_scale_normalize : public Command {
		CMD_TYPE(COMMAND_VALIDATE)

		bool Validate(const agi::Context *c) override {
			auto *display = c->GetUI().videoDisplay;
			return display && display->CanNormalizeScaleTool(Axis);
		}

		void operator()(agi::Context *c) override {
			if (auto *display = c->GetUI().videoDisplay)
				display->NormalizeScaleTool(Axis);
		}
	};

	struct visual_scale_normalize_x final : public visual_scale_normalize<VisualScaleAxis::X> {
		CMD_NAME("video/tool/scale/normalize/x")
		CMD_ICON(visual_scale_x_100)
		STR_MENU("Scale: Set X to 100%")
		STR_DISP("Scale: Set X to 100%")
		STR_HELP("Set X scale to 100% and adjust Y to preserve the ratio")
	};

	struct visual_scale_normalize_y final : public visual_scale_normalize<VisualScaleAxis::Y> {
		CMD_NAME("video/tool/scale/normalize/y")
		CMD_ICON(visual_scale_y_100)
		STR_MENU("Scale: Set Y to 100%")
		STR_DISP("Scale: Set Y to 100%")
		STR_HELP("Set Y scale to 100% and adjust X to preserve the ratio")
	};

	template<int dx, int dy, VisualNudgeMagnitude Mag>
	struct visual_tool_nudge : public Command {
		CMD_TYPE(COMMAND_VALIDATE)

		bool Validate(const agi::Context *c) override {
			return c->GetUI().videoDisplay->CanNudgeTool();
		}

		void operator()(agi::Context *c) override {
			c->GetUI().videoDisplay->NudgeTool(Vector2D(dx, dy), Mag);
		}
	};

	struct visual_tool_nudge_left final : public visual_tool_nudge<-1, 0, VisualNudgeMagnitude::Normal> {
		CMD_NAME("video/tool/nudge/left")
		STR_MENU("Nudge left")
		STR_DISP("Nudge left")
		STR_HELP("Nudge the current visual tool value left by one step")
	};
	struct visual_tool_nudge_right final : public visual_tool_nudge<1, 0, VisualNudgeMagnitude::Normal> {
		CMD_NAME("video/tool/nudge/right")
		STR_MENU("Nudge right")
		STR_DISP("Nudge right")
		STR_HELP("Nudge the current visual tool value right by one step")
	};
	struct visual_tool_nudge_up final : public visual_tool_nudge<0, -1, VisualNudgeMagnitude::Normal> {
		CMD_NAME("video/tool/nudge/up")
		STR_MENU("Nudge up")
		STR_DISP("Nudge up")
		STR_HELP("Nudge the current visual tool value up by one step")
	};
	struct visual_tool_nudge_down final : public visual_tool_nudge<0, 1, VisualNudgeMagnitude::Normal> {
		CMD_NAME("video/tool/nudge/down")
		STR_MENU("Nudge down")
		STR_DISP("Nudge down")
		STR_HELP("Nudge the current visual tool value down by one step")
	};
	struct visual_tool_nudge_left_large final : public visual_tool_nudge<-1, 0, VisualNudgeMagnitude::Large> {
		CMD_NAME("video/tool/nudge/left/large")
		STR_MENU("Nudge left (large)")
		STR_DISP("Nudge left (large)")
		STR_HELP("Nudge the current visual tool value left by a large step")
	};
	struct visual_tool_nudge_right_large final : public visual_tool_nudge<1, 0, VisualNudgeMagnitude::Large> {
		CMD_NAME("video/tool/nudge/right/large")
		STR_MENU("Nudge right (large)")
		STR_DISP("Nudge right (large)")
		STR_HELP("Nudge the current visual tool value right by a large step")
	};
	struct visual_tool_nudge_up_large final : public visual_tool_nudge<0, -1, VisualNudgeMagnitude::Large> {
		CMD_NAME("video/tool/nudge/up/large")
		STR_MENU("Nudge up (large)")
		STR_DISP("Nudge up (large)")
		STR_HELP("Nudge the current visual tool value up by a large step")
	};
	struct visual_tool_nudge_down_large final : public visual_tool_nudge<0, 1, VisualNudgeMagnitude::Large> {
		CMD_NAME("video/tool/nudge/down/large")
		STR_MENU("Nudge down (large)")
		STR_DISP("Nudge down (large)")
		STR_HELP("Nudge the current visual tool value down by a large step")
	};

	template <PlaneAction Action>
	struct plane_action : Command {
		CMD_TYPE(COMMAND_VALIDATE)
		bool Validate(const agi::Context *c) override {
			return c->GetUI().videoDisplay->CanRunPlaneAction(Action);
		}
		void operator()(agi::Context *c) override {
			c->GetUI().videoDisplay->RunPlaneAction(Action);
		}
	};

	struct plane_settings final : plane_action<PlaneAction::Settings> {
		CMD_NAME("video/tool/motion_track/settings")
		STR_MENU("Output settings")
		STR_DISP("Output settings")
		STR_HELP("Open tracking output settings")
	};

	struct plane_unbind final : plane_action<PlaneAction::Unbind> {
		CMD_NAME("video/tool/motion_track/unbind")
		STR_MENU("Remove current line from group...")
		STR_DISP("Remove current line from group...")
		STR_HELP("Remove the active line from the tracked group")
	};

	struct plane_repair final : plane_action<PlaneAction::Repair> {
		CMD_NAME("video/tool/motion_track/repair")
		STR_MENU("Toggle repair range")
		STR_DISP("Toggle repair range")
		STR_HELP("Choose a repair range or return to the whole track")
	};

	struct plane_timeline final : plane_action<PlaneAction::Timeline> {
		CMD_NAME("video/tool/motion_track/timeline")
		STR_MENU("Focus tracking timeline")
		STR_DISP("Focus tracking timeline")
		STR_HELP("Move keyboard focus to tracking coverage")
	};

	struct plane_apply final : public Command {
		CMD_NAME("video/tool/motion_track/apply")
		CMD_ICON(button_audio_commit)
		STR_MENU("Apply tracking")
		STR_DISP("Apply tracking")
		STR_HELP("Write the tracked group to subtitles")
		CMD_TYPE(COMMAND_VALIDATE)

		bool Validate(const agi::Context *c) override {
			return c->GetUI().videoDisplay->CanApplyPlane();
		}

		void operator()(agi::Context *c) override {
			c->GetUI().videoDisplay->ApplyPlane();
		}
	};

	struct measure_guide_delete final : public Command {
		CMD_NAME("video/tool/measure/guide/delete")
		CMD_ICON(delete_button)
		STR_MENU("Measure: Delete Guide")
		STR_DISP("Measure: Delete Guide")
		STR_HELP("Delete the selected measurement guide")
		CMD_TYPE(COMMAND_VALIDATE)

		bool Validate(const agi::Context *c) override {
			return c->GetUI().videoDisplay->CanRemoveMeasureGuide();
		}

		void operator()(agi::Context *c) override {
			c->GetUI().videoDisplay->RemoveMeasureGuide();
		}
	};

	using namespace aegisub::path_tools;
	struct path_mode_command final : Command {
		CMD_TYPE(COMMAND_VALIDATE | COMMAND_RADIO)
		ModeSpec const& spec;
		Tool tool;
		ModeCommand const& item;
		path_mode_command(ModeSpec const& spec, Tool tool) : spec(spec), tool(tool), item(spec.For(tool)) {}
		[[nodiscard]] char const *name() const override { return item.id; }
		wxString StrDisplay(agi::Context const *) const override { return wxGetTranslation(item.display); }
		wxString StrMenu(agi::Context const *c) const override { return StrDisplay(c); }
		[[nodiscard]] wxString StrHelp() const override { return wxGetTranslation(item.help ? item.help : item.display); }
		[[nodiscard]] wxBitmap Icon(int size, wxLayoutDirection dir) const override { return IconBundle(dir).GetBitmap({size, size}); }
		[[nodiscard]] wxBitmapBundle IconBundle(wxLayoutDirection dir) const override { return IconProvider::Bundle(spec.icon, dir); }
		[[nodiscard]] wxBitmapBundle StateIcon(IconState state, wxLayoutDirection dir) const override { return IconProvider::Bundle(spec.icon, dir, state); }
		bool Validate(agi::Context const *c) override {
			auto *display = c->GetUI().videoDisplay;
			if (!display) return false;
			if (tool == Tool::Clip) return display->ToolIsType(typeid(VisualToolVectorClip));
			auto *path = dynamic_cast<VisualToolPath *>(display->CurrentTool());
			return path && path->IsDrawing() == (tool == Tool::Drawing);
		}
		bool IsActive(agi::Context const *c) override {
			return Validate(c) && c->GetUI().videoDisplay->GetToolSubMode() == static_cast<int>(spec.mode);
		}
		void operator()(agi::Context *c) override {
			if (Validate(c)) c->GetUI().videoDisplay->SetToolSubMode(static_cast<int>(spec.mode));
		}
	};

	struct path_delete_selection final : Command {
		CMD_NAME("typesetting/path/delete")
		CMD_TYPE(COMMAND_VALIDATE)
		STR_MENU("Delete selected nodes")
		STR_DISP("Delete selected nodes")
		STR_HELP("Remove selected points from the path draft")
		bool Validate(agi::Context const *c) override {
			auto *display = c->GetUI().videoDisplay;
			return display && display->ToolIsType(typeid(VisualToolPath));
		}
		void operator()(agi::Context *c) override {
			if (Validate(c)) static_cast<VisualToolPath *>(c->GetUI().videoDisplay->CurrentTool())->DeleteSelection();
		}
	};
}

namespace aegisub::path_tools {
std::span<ModeSpec const> Modes() {
	// Display order is independent of the saved mode numbers. An empty command
	// omits the mode from that tool, including its shortcuts and toolbar events.
	static constexpr ModeSpec modes[] = {
		{.mode = Mode::Drag, .icon = svg_visual_vector_clip_drag,
			.clip = {.id = "video/tool/vector_clip/drag", .display = wxTRANSLATE("Vector clip: Drag"), .help = wxTRANSLATE("Drag vector clip control points"), .label = wxTRANSLATE("Drag"), .tooltip = wxTRANSLATE("Drag control points")},
			.drawing = {.id = "typesetting/vector_drawing/select", .display = wxTRANSLATE("Select nodes"), .label = wxTRANSLATE("Drag")},
			.text = {.id = "typesetting/text_on_path/select", .display = wxTRANSLATE("Select nodes"), .label = wxTRANSLATE("Drag")}},
		{.mode = Mode::Line, .icon = svg_visual_vector_clip_line,
			.clip = {.id = "video/tool/vector_clip/line", .display = wxTRANSLATE("Vector clip: Line"), .help = wxTRANSLATE("Append a line to the vector clip"), .label = wxTRANSLATE("Line"), .tooltip = wxTRANSLATE("Appends a line")},
			.drawing = {.id = "typesetting/vector_drawing/pen", .display = wxTRANSLATE("Pen")},
			.text = {.id = "typesetting/text_on_path/line", .display = wxTRANSLATE("Line")}},
		{.mode = Mode::Move, .icon = svg_visual_vector_clip_move,
			.clip = {.id = "video/tool/vector_clip/move", .display = wxTRANSLATE("Vector clip: Move"), .help = wxTRANSLATE("Append a move point to the vector clip"), .label = wxTRANSLATE("Move"), .tooltip = wxTRANSLATE("Appends a move point")},
			.drawing = {.id = "typesetting/vector_drawing/shape", .display = wxTRANSLATE("Shape")}},
		{.mode = Mode::Bicubic, .icon = svg_visual_vector_clip_bicubic,
			.clip = {.id = "video/tool/vector_clip/bicubic", .display = wxTRANSLATE("Vector clip: Bicubic"), .help = wxTRANSLATE("Append a bicubic curve to the vector clip"), .label = wxTRANSLATE("Bicubic"), .tooltip = wxTRANSLATE("Appends a bezier bicubic curve")},
			.drawing = {.id = "typesetting/vector_drawing/bicubic", .display = wxTRANSLATE("Bicubic")},
			.text = {.id = "typesetting/text_on_path/bicubic", .display = wxTRANSLATE("Bicubic")}},
		{.mode = Mode::Convert, .icon = svg_visual_vector_clip_convert,
			.clip = {.id = "video/tool/vector_clip/convert", .display = wxTRANSLATE("Vector clip: Convert"), .help = wxTRANSLATE("Convert a vector clip segment between line and bicubic"), .label = wxTRANSLATE("Convert"), .tooltip = wxTRANSLATE("Converts a segment between line and bicubic")},
			.drawing = {.id = "typesetting/vector_drawing/convert", .display = wxTRANSLATE("Convert segment"), .label = wxTRANSLATE("Convert")},
			.text = {.id = "typesetting/text_on_path/convert", .display = wxTRANSLATE("Convert segment"), .label = wxTRANSLATE("Convert")}, .separate_workbench_group = true},
		{.mode = Mode::Insert, .icon = svg_visual_vector_clip_insert,
			.clip = {.id = "video/tool/vector_clip/insert", .display = wxTRANSLATE("Vector clip: Insert"), .help = wxTRANSLATE("Insert a control point into the vector clip"), .label = wxTRANSLATE("Insert"), .tooltip = wxTRANSLATE("Inserts a control point")},
			.drawing = {.id = "typesetting/vector_drawing/insert", .display = wxTRANSLATE("Insert point")},
			.text = {.id = "typesetting/text_on_path/insert", .display = wxTRANSLATE("Insert point")}},
		{.mode = Mode::Remove, .icon = svg_visual_vector_clip_remove,
			.clip = {.id = "video/tool/vector_clip/remove", .display = wxTRANSLATE("Vector clip: Remove"), .help = wxTRANSLATE("Remove a control point from the vector clip"), .label = wxTRANSLATE("Remove"), .tooltip = wxTRANSLATE("Removes a control point")}},
		{.mode = Mode::Freehand, .icon = svg_visual_vector_clip_freehand,
			.clip = {.id = "video/tool/vector_clip/freehand", .display = wxTRANSLATE("Vector clip: Freehand"), .help = wxTRANSLATE("Draw a freehand vector clip shape"), .label = wxTRANSLATE("Freehand"), .tooltip = wxTRANSLATE("Draws a freehand shape")},
			.drawing = {.id = "typesetting/vector_drawing/freehand", .display = wxTRANSLATE("Freehand")},
			.text = {.id = "typesetting/text_on_path/freehand", .display = wxTRANSLATE("Freehand")}, .separate_workbench_group = true},
		{.mode = Mode::FreehandSmooth, .icon = svg_visual_vector_clip_freehand_smooth,
			.clip = {.id = "video/tool/vector_clip/freehand_smooth", .display = wxTRANSLATE("Vector clip: Freehand smooth"), .help = wxTRANSLATE("Draw a smoothed freehand vector clip shape"), .label = wxTRANSLATE("Freehand smooth"), .tooltip = wxTRANSLATE("Draws a smoothed freehand shape")},
			.drawing = {.id = "typesetting/vector_drawing/freehand_smooth", .display = wxTRANSLATE("Freehand smooth")},
			.text = {.id = "typesetting/text_on_path/freehand_smooth", .display = wxTRANSLATE("Freehand smooth")}},
	};
	return modes;
}
}

namespace cmd {
	void init_visual_tools() {
		reg(agi::make_unique<visual_geometry_linking>());
		reg(agi::make_unique<visual_mode_cross>());
		reg(agi::make_unique<visual_mode_drag>());
		reg(agi::make_unique<visual_mode_rotate_z>());
		reg(agi::make_unique<visual_mode_rotate_xy>());
		reg(agi::make_unique<visual_mode_scale>());
		reg(agi::make_unique<visual_scale_normalize_x>());
		reg(agi::make_unique<visual_scale_normalize_y>());
		reg(agi::make_unique<visual_mode_clip>());
		reg(agi::make_unique<visual_mode_vector_clip>());
		for (auto const& spec : aegisub::path_tools::Modes()) {
			for (auto tool : {Tool::Clip, Tool::Drawing, Tool::Text}) {
				if (spec.For(tool).id) reg(agi::make_unique<path_mode_command>(spec, tool));
			}
		}
		reg(agi::make_unique<path_delete_selection>());
		reg(agi::make_unique<visual_mode_shear>());
		reg(agi::make_unique<visual_shear_reset_x>());
		reg(agi::make_unique<visual_shear_reset_y>());
		reg(agi::make_unique<visual_mode_measure>());
		reg(agi::make_unique<plane_settings>());
		reg(agi::make_unique<plane_unbind>());
		reg(agi::make_unique<plane_repair>());
		reg(agi::make_unique<plane_timeline>());
		reg(agi::make_unique<plane_apply>());
		reg(agi::make_unique<measure_guide_delete>());

		reg(agi::make_unique<visual_tool_nudge_left>());
		reg(agi::make_unique<visual_tool_nudge_right>());
		reg(agi::make_unique<visual_tool_nudge_up>());
		reg(agi::make_unique<visual_tool_nudge_down>());
		reg(agi::make_unique<visual_tool_nudge_left_large>());
		reg(agi::make_unique<visual_tool_nudge_right_large>());
		reg(agi::make_unique<visual_tool_nudge_up_large>());
		reg(agi::make_unique<visual_tool_nudge_down_large>());
	}
}
