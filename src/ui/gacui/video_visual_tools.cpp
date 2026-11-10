#include "video_visual_tools.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "composited_video_surface.h"
#include "localization.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "options.h"
#include "subtitle_document.h"
#include "threaded_ui_timer.h"
#include "ui_timer.h"
#include "video_window.h"
#include "visual_ass_edit.h"

#include <libaegisub/color.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <stdexcept>
#include <type_traits>

namespace aegisub::gacui {

namespace {
visual_edit::Mode ControllerMode(VideoVisualTool mode) {
	switch (mode) {
		case VideoVisualTool::Cross: return visual_edit::Mode::Cross;
		case VideoVisualTool::Drag: return visual_edit::Mode::Drag;
		case VideoVisualTool::RectClip: return visual_edit::Mode::RectClip;
		case VideoVisualTool::RotateZ: return visual_edit::Mode::RotateZ;
		case VideoVisualTool::RotateXY: return visual_edit::Mode::RotateXY;
		case VideoVisualTool::Scale: return visual_edit::Mode::Scale;
		case VideoVisualTool::Shear: return visual_edit::Mode::Shear;
		case VideoVisualTool::VectorClip: return visual_edit::Mode::VectorClip;
		case VideoVisualTool::None: break;
	}
	throw std::logic_error("No controller for the inactive visual tool");
}

bool SameViewport(visual_edit::Viewport const& first, visual_edit::Viewport const& second) {
	return first.video_position == second.video_position && first.video_size == second.video_size &&
		   first.script_size == second.script_size && first.layout_size == second.layout_size &&
		   first.canvas_size == second.canvas_size;
}
}

VideoVisualTools::VideoVisualTools(VideoWindow& video, SubtitleDocument& document)
	: video(video), document(document), revision(document.Revision()) {
	auto timers = GetUiTimerHost();
	if (!timers)
		timers = CreateThreadedUiTimerHost();
	timer = timers->CreateTimer([this] { this->video.RunAction([this] {
											 try {
												 Tick();
											 }
											 catch (...) {
												 timer->Stop();
												 throw;
											 }
										 }); });
	connections.emplace_back(document.AddCommitDetailsListener([this](AssFileCommitDetails const& details) {
		this->video.RunAction([this, &details] { DocumentChanged(details); });
	}));
	connections.emplace_back(document.AddSelectedSetChangedListener([this] { this->video.RunAction([this] { SelectionChanged(); }); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { this->video.RunAction([this] { SelectionChanged(); }); }));
	connections.emplace_back(OPT_SUB("Tool/Visual/Coordinate Font Size", [this](agi::OptionValue const&) {
		this->video.RunAction([this] {
			if ((mode == VideoVisualTool::Cross || mode == VideoVisualTool::Shear) && controller && !presentation.IsActive())
				Publish(CaptureSnapshot());
		});
	}));
	video.session->SetSubtitles(document.ReadOnlyFile());
	if (auto file = document.ReadOnlyFile())
		file->GetResolution(ScriptResolutionType::PlayRes, video.script_width, video.script_height);
	RefreshToolbar();
}

VideoVisualTools::~VideoVisualTools() {
	timer->Stop();
	for (auto& connection : connections)
		connection.Disconnect();
	ReleaseCapture();
}

visual_edit::Frame VideoVisualTools::CurrentFrame(int frame) const {
	auto const& timecodes = video.Snapshot().summary.timecodes;
	frame = std::max(0, frame);
	return {.number = frame, .time_ms = timecodes.IsLoaded() ? timecodes.TimeAtFrame(frame) : 0};
}

visual_edit::Viewport VideoVisualTools::CurrentViewport() const {
	auto const surface = video.surface->DebugSnapshot();
	auto const area = video.display->GetCachedClientArea();
	float const sx = surface.width > 0 ? static_cast<float>(area.Width()) / surface.width : 1.0f;
	float const sy = surface.height > 0 ? static_cast<float>(area.Height()) / surface.height : 1.0f;
	int layout_width = 0, layout_height = 0;
	if (auto file = document.ReadOnlyFile())
		file->GetLayoutResolution(layout_width, layout_height);
	if (layout_width <= 0 || layout_height <= 0) {
		layout_width = video.Snapshot().width;
		layout_height = video.Snapshot().height;
	}
	Vector2D const layout_size = layout_width > 0 && layout_height > 0 ? Vector2D(layout_width, layout_height) : Vector2D(video.script_width, video.script_height);
	return {.video_position = {surface.viewport.x * sx, (surface.height - surface.viewport.y - surface.viewport.height) * sy},
			.video_size = {std::max(1.0f, surface.viewport.width * sx), std::max(1.0f, surface.viewport.height * sy)},
			.script_size = {video.script_width, video.script_height},
			.layout_size = layout_size,
			.canvas_size = {static_cast<float>(area.Width()), static_cast<float>(area.Height())}};
}

void VideoVisualTools::Synchronize() {
	pending_discrete.reset();
	nudge_final_pending = false;
	if (synchronizing)
		return;
	synchronizing = true;
	auto reset = agi::make_scope_exit([this] { synchronizing = false; });
	revision = document.Revision();
	if (auto file = document.ReadOnlyFile())
		file->GetResolution(ScriptResolutionType::PlayRes, video.script_width, video.script_height);
	if (!controller || !document.HasDocument() || !video.Snapshot().summary.timecodes.IsLoaded()) {
		line_ids.clear();
		return;
	}
	viewport = CurrentViewport();
	auto lines = visual_edit::BuildLines(*document.ReadOnlyFile(), video.Snapshot().summary.timecodes, viewport.script_size);
	line_ids.clear();
	line_ids.reserve(lines.size());
	for (auto const& line : lines)
		line_ids.push_back(line.id);
	std::set<int> selected;
	for (int row : document.SelectedRows())
		selected.insert(line_ids.at(row));
	auto active = document.ActiveRow() >= 0 ? std::optional<int>(line_ids.at(document.ActiveRow())) : std::nullopt;
	frame_number = std::max(0, video.Snapshot().displayed_frame);
	controller->Reset(std::move(lines), std::move(selected), active, CurrentFrame(frame_number), viewport);
	if (mode == VideoVisualTool::VectorClip && vector_mode)
		controller->SetVectorClipMode(*vector_mode);
	if (mode == VideoVisualTool::Cross && cross_hover)
		controller->Pointer(*cross_hover);
	presentation.Reset();
	pending_final = 0;
	displayed.reset();
	Publish(CaptureSnapshot());
	RefreshToolbar();
}

void VideoVisualTools::SelectionChanged() {
	if (own_selection || own_change || !controller || !video.Snapshot().summary.timecodes.IsLoaded())
		return;
	pending_discrete.reset();
	if (line_ids.size() != static_cast<std::size_t>(document.RowCount())) {
		Synchronize();
		return;
	}
	Finish();
	std::set<int> selected;
	for (int row : document.SelectedRows())
		selected.insert(line_ids.at(row));
	auto active = document.ActiveRow() >= 0 ? std::optional<int>(line_ids.at(document.ActiveRow())) : std::nullopt;
	controller->SetSelection(std::move(selected), active);
	revision = document.Revision();
	if (!presentation.IsActive())
		Publish(CaptureSnapshot());
	RefreshToolbar();
}

void VideoVisualTools::DocumentChanged(AssFileCommitDetails const& details) {
	bool const interrupted = preview;
	video.RefreshTimeFields();
	video.session->UpdateSubtitles(document.ReadOnlyFile(), details);
	if (!own_change && preview) {
		nudging = false;
		command_description.clear();
		controller->FinishInteraction();
		ReleaseCapture();
		dirty = false;
		video.session->EndVisualPreview(document.ReadOnlyFile(), {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal,
																  .visual_interaction_id = presentation.InteractionId(),
																  .force_current_frame_render = true,
																  .visual_tool_snapshot = {}});
		preview = false;
	}
	if (own_change)
		return;
	pending_discrete.reset();
	if (video.before_source_change)
		video.before_source_change();
	AssDialogue const *single = details.single_line;
	auto changed = details.changed_lines;
	if (changed.empty() && single)
		changed = {&single, 1};
	bool const indexed = line_ids.size() == static_cast<std::size_t>(document.RowCount()) && std::ranges::all_of(changed, [this](AssDialogue const *line) {
							 return line->Row >= 0 && static_cast<std::size_t>(line->Row) < line_ids.size() && line_ids[line->Row] == line->Id;
						 });
	if (!interrupted && controller && indexed && details.type == AssFile::COMMIT_DIAG_TEXT && !changed.empty() && video.Snapshot().summary.timecodes.IsLoaded()) {
		auto const& file = *document.ReadOnlyFile();
		std::vector<visual_edit::Line> updates;
		updates.reserve(changed.size());
		for (auto const *line : changed) {
			auto style = std::ranges::find(file.Styles, line->Style.get(), &AssStyle::name);
			updates.push_back(visual_edit::ReadLine(*line, style == file.Styles.end() ? nullptr : &*style,
													viewport.script_size, video.Snapshot().summary.timecodes));
		}
		controller->UpdateLines(updates);
		revision = document.Revision();
		presentation.Reset();
		pending_final = 0;
		displayed.reset();
		Publish(CaptureSnapshot());
		RefreshToolbar();
	}
	else
		Synchronize();
}

void VideoVisualTools::SetMode(VideoVisualTool value) {
	if (mode == value)
		return;
	pending_discrete.reset();
	Finish();
	mode = value;
	cross_hover.reset();
	vector_mode.reset();
	controller = mode == VideoVisualTool::None ? nullptr : std::make_unique<visual_edit::Controller>(ControllerMode(mode));
	line_ids.clear();
	presentation.Reset();
	displayed.reset();
	pending_final = 0;
	if (controller)
		Synchronize();
	else
		Publish({});
	video.RefreshVisualCursor();
	RefreshToolbar();
}

std::shared_ptr<const VisualToolRenderSnapshot> VideoVisualTools::CaptureSnapshot() const {
	if (!controller)
		return {};
	auto color = [](char const *name) {
		auto const value = OPT_GET(name)->GetColor();
		return static_cast<unsigned long>(value.r) | static_cast<unsigned long>(value.g) << 8 | static_cast<unsigned long>(value.b) << 16;
	};
	visual_edit::Style style{.highlight_primary = color("Colour/Visual Tools/Highlight Primary"),
							 .highlight_secondary = color("Colour/Visual Tools/Highlight Secondary"),
							 .line_primary = color("Colour/Visual Tools/Lines Primary"),
							 .line_secondary = color("Colour/Visual Tools/Lines Secondary"),
							 .shaded_alpha = static_cast<float>(OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble()),
							 .coordinate_font_size = static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt(), 6, 72))};
	if (mode == VideoVisualTool::Shear) {
		style.shear_hint = _("Arrows: shear   Alt: large step   Ctrl+Home: fax=0   Ctrl+End: fay=0");
		style.shear_diagnostic = _("Shear editing requires static shear in the initial override block.");
	}
	return controller->CaptureSnapshot(presentation.Context(), style);
}

void VideoVisualTools::Schedule() {
	if (!presentation_failed && !timer->IsRunning())
		timer->StartRepeating(17);
}

void VideoVisualTools::Publish(std::shared_ptr<const VisualToolRenderSnapshot> snapshot) {
	if (presentation_failed)
		return;
	video.surface->SetVisualToolSnapshot(snapshot);
	pending = std::move(snapshot);
	awaiting_draw = true;
	RefreshToolbar();
	Schedule();
}

void VideoVisualTools::Begin() {
	if (preview)
		return;
	if (!presentation.Begin(++next_interaction, displayed))
		throw std::logic_error(_("Visual interaction needs a matching presentation context"));
	if (!video.session->BeginVisualPreview(document.ReadOnlyFile(), next_interaction))
		throw std::logic_error(_("Visual preview requires a ready subtitle renderer"));
	preview = true;
	RefreshToolbar();
	revision = document.Revision();
	pending_final = 0;
	Schedule();
}

void VideoVisualTools::ReleaseCapture() {
	if (!captured)
		return;
	captured = false;
	if (auto native = video.window->GetNativeWindow(); native && native->IsCapturing())
		native->ReleaseCapture();
}

void VideoVisualTools::ApplyResult(visual_edit::Result const& result) {
	if (result.selection_changed) {
		std::vector<int> rows;
		for (std::size_t row = 0; row < line_ids.size(); ++row)
			if (controller->SelectedLines().contains(line_ids[row]))
				rows.push_back(static_cast<int>(row));
		int active = -1;
		if (auto id = controller->ActiveLine()) {
			auto found = std::ranges::find(line_ids, *id);
			if (found == line_ids.end())
				throw std::logic_error(_("Visual tool selected an unknown subtitle"));
			active = static_cast<int>(found - line_ids.begin());
		}
		own_selection = true;
		auto reset = agi::make_scope_exit([this] { own_selection = false; });
		if (document.ApplyVisualSelection(std::move(rows), active) && video.visual_edit_applied)
			video.visual_edit_applied(true);
		revision = document.Revision();
	}
	if (result.interaction_began)
		Begin();
	if (result.capture == visual_edit::CaptureAction::Capture) {
		auto native = video.window->GetNativeWindow();
		if (!native)
			throw std::logic_error(_("Visual tool capture requires a native window"));
		if (!native->RequireCapture())
			throw std::runtime_error(_("Could not capture visual tool pointer input"));
		captured = true;
	}
	if (result.capture == visual_edit::CaptureAction::Release)
		ReleaseCapture();
	if (!controller->DraftChanges().empty()) {
		if (!preview)
			Begin();
		dirty = true;
		Schedule();
	}
	else if (preview && result.geometry_changed) {
		dirty = true;
		Schedule();
	}
	else if (result.geometry_changed && !presentation.IsActive())
		Publish(CaptureSnapshot());
	if (result.interaction_ended || (preview && !controller->IsInteracting() && !nudging))
		Finish();
	if (result.toolbar_changed || result.selection_changed)
		RefreshToolbar();
}

VideoVisualInteractionSnapshot VideoVisualTools::DebugInteractionSnapshot() const noexcept {
	return {.controller_interacting = controller && controller->IsInteracting(), .captured = captured, .interaction_id = presentation.InteractionId()};
}

void VideoVisualTools::Pointer(visual_edit::PointerPhase phase, vl::presentation::compositions::GuiMouseEventArgs& args) {
	bool const cross_motion = mode == VideoVisualTool::Cross &&
							  (phase == visual_edit::PointerPhase::Move || phase == visual_edit::PointerPhase::Release);
	if (presentation_failed || !controller || !video.Snapshot().loaded || video.Snapshot().opening || !video.Snapshot().subtitles_ready || (video.playback_active && !cross_motion) || video.IsDialogOpen())
		return;
	Tick(false, phase != visual_edit::PointerPhase::Release);
	if (phase == visual_edit::PointerPhase::Press || phase == visual_edit::PointerPhase::DoubleClick) {
		if (mode == VideoVisualTool::VectorClip && pending_discrete)
			return;
		pending_discrete.reset();
		if (nudging)
			Finish();
	}
	if ((phase == visual_edit::PointerPhase::Press || phase == visual_edit::PointerPhase::DoubleClick) &&
		(!CanEdit() || (!controller->IsInteracting() && presentation.IsActive()) || !presentation.Matches(displayed) ||
		 (mode == VideoVisualTool::VectorClip && (awaiting_draw || pending_discrete))))
		return;
	visual_edit::PointerInput input{.phase = phase, .position = {static_cast<float>(args.x), static_cast<float>(args.y)}, .left_down = args.left, .shift = args.shift, .control = args.ctrl, .alt = args.alt};
	if (mode == VideoVisualTool::Cross) {
		cross_hover = input;
		cross_hover->phase = visual_edit::PointerPhase::Move;
		cross_hover->left_down = false;
	}
	ApplyResult(controller->Pointer(input, displayed.get()));
	if (mode == VideoVisualTool::Cross && !presentation.IsActive())
		Publish(CaptureSnapshot());
	video.RefreshVisualCursor();
	args.handled = true;
}

void VideoVisualTools::Leave() {
	cross_hover.reset();
	if (!controller || captured)
		return;
	ApplyResult(controller->Pointer({.phase = visual_edit::PointerPhase::Leave, .position = {}}, displayed.get()));
	if (mode == VideoVisualTool::Cross && !presentation.IsActive())
		Publish(CaptureSnapshot());
}

void VideoVisualTools::SubmitPreview() {
	if (!preview || !dirty)
		return;
	auto snapshot = CaptureSnapshot();
	if (!video.session->UpdateVisualPreview(controller->DraftChanges(), {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate,
																		 .visual_interaction_id = presentation.InteractionId(),
																		 .force_current_frame_render = true,
																		 .visual_tool_snapshot = std::move(snapshot)}))
		throw std::logic_error(_("Visual preview lost its subtitle baseline"));
	dirty = false;
}

void VideoVisualTools::Finish() {
	if (nudging && preview)
		nudge_final_pending = true;
	nudging = false;
	pending_discrete.reset();
	auto clear_description = agi::make_scope_exit([this] { command_description.clear(); });
	if (!controller)
		return;
	auto const finished = controller->FinishInteraction();
	if (finished.toolbar_changed)
		RefreshToolbar();
	ReleaseCapture();
	if (!preview)
		return;
	dirty = false;
	own_change = true;
	auto reset = agi::make_scope_exit([this] { own_change = false; });
	bool const changed = !controller->DraftChanges().empty();
	if (changed && (!CanEdit() || !document.ApplyVisualEdit(revision, controller->DraftChanges(),
															(!command_description.empty() ? command_description : mode == VideoVisualTool::Drag || mode == VideoVisualTool::Cross        ? _("positioning")
																											  : mode == VideoVisualTool::RectClip || mode == VideoVisualTool::VectorClip ? _("Clip")
																											  : mode == VideoVisualTool::RotateZ                                         ? _("Rotate Z")
																											  : mode == VideoVisualTool::RotateXY                                        ? _("Rotate XY")
																											  : mode == VideoVisualTool::Shear                                           ? _("shearing")
																																														 : _("Scale"))))) {
		video.session->EndVisualPreview(document.ReadOnlyFile(), {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal,
																  .visual_interaction_id = presentation.InteractionId(),
																  .force_current_frame_render = true,
																  .visual_tool_snapshot = {}});
		preview = false;
		Synchronize();
		return;
	}
	if (changed && video.visual_edit_applied)
		video.visual_edit_applied(false);
	revision = document.Revision();
	controller->AcceptChanges();
	video.session->EndVisualPreview(document.ReadOnlyFile(), {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal,
															  .visual_interaction_id = presentation.InteractionId(),
															  .force_current_frame_render = true,
															  .visual_tool_snapshot = CaptureSnapshot()});
	preview = false;
	Schedule();
	RefreshToolbar();
}

void VideoVisualTools::ToggleMove() {
	Tick(false);
	if (!controller || mode != VideoVisualTool::Drag || !video.Snapshot().subtitles_ready || !CanEdit() || presentation.IsActive() || !presentation.Matches(displayed))
		return;
	Finish();
	ApplyResult(controller->ToggleMovePosition());
	Finish();
}

bool VideoVisualTools::CanCommand() const {
	auto const& state = video.Snapshot();
	return controller && video.CanSetVisualTool() && state.subtitles_ready && !video.playback_active &&
		   !video.IsDialogOpen() && CanEdit() && !controller->IsInteracting() &&
		   revision == document.Revision() && generation == state.source_generation &&
		   frame_number == state.displayed_frame && state.requested_frame == state.displayed_frame &&
		   presentation.Matches(displayed);
}

bool VideoVisualTools::CanNudge() const {
	return !pending_discrete && CanCommand() && (!presentation.IsActive() || nudging) && controller->CanNudge();
}

void VideoVisualTools::Nudge(Vector2D direction, bool large) {
	Tick(false);
	if (!CanNudge())
		return;
	auto const step = mode == VideoVisualTool::Scale
						  ? (large ? "Tool/Visual/Nudge/Scale Step Large" : "Tool/Visual/Nudge/Scale Step")
					  : mode == VideoVisualTool::Shear
						  ? (large ? "Tool/Visual/Nudge/Shear Step Large" : "Tool/Visual/Nudge/Shear Step")
						  : (large ? "Tool/Visual/Nudge/Rotate Step Large" : "Tool/Visual/Nudge/Rotate Step");
	auto result = controller->Nudge(direction, static_cast<float>(OPT_GET(step)->GetDouble()),
									static_cast<float>(OPT_GET(large ? "Tool/Visual/Nudge/Origin Step Large" : "Tool/Visual/Nudge/Origin Step")->GetDouble()));
	if (!result.geometry_changed)
		return;
	nudging = true;
	nudge_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
	command_description = mode == VideoVisualTool::Shear ? _("shearing") : _("visual typesetting");
	ApplyResult(result);
}

bool VideoVisualTools::CanNormalizeScale(visual_tool_scale_policy::Axis axis) const {
	return CanDiscreteCommand(axis);
}

void VideoVisualTools::NormalizeScale(visual_tool_scale_policy::Axis axis) {
	Tick(false);
	ExecuteDiscreteCommand(axis);
}

bool VideoVisualTools::CanResetShear(visual_shear::Axis axis) const {
	return CanDiscreteCommand(axis);
}

void VideoVisualTools::ResetShear(visual_shear::Axis axis) {
	Tick(false);
	ExecuteDiscreteCommand(axis);
}

bool VideoVisualTools::CanSetVectorClipMode(visual_vector_clip::Mode value) const {
	auto const& state = video.Snapshot();
	return mode == VideoVisualTool::VectorClip && static_cast<int>(value) < visual_vector_clip::kModeCount &&
		   !pending_discrete && controller && video.CanSetVisualTool() && state.subtitles_ready && !video.playback_active &&
		   !video.IsDialogOpen() && CanEdit() && revision == document.Revision() &&
		   generation == state.source_generation && frame_number == state.displayed_frame &&
		   state.requested_frame == state.displayed_frame && presentation.Matches(displayed) &&
		   SameViewport(CurrentViewport(), viewport);
}

void VideoVisualTools::SetVectorClipMode(visual_vector_clip::Mode value) {
	Tick(false);
	ExecuteDiscreteCommand(value);
}

visual_vector_clip::Mode VideoVisualTools::GetVectorClipMode() const {
	return controller && mode == VideoVisualTool::VectorClip ? controller->VectorClipMode() : visual_vector_clip::Mode::Drag;
}

bool VideoVisualTools::CanDiscreteCommand(DiscreteCommand const& command) const {
	if (auto const value = std::get_if<visual_vector_clip::Mode>(&command))
		return CanSetVectorClipMode(*value);
	return !pending_discrete && CanCommand() && (!presentation.IsActive() || nudging || nudge_final_pending) &&
		   std::visit([this](auto axis) {
			   if constexpr (std::is_same_v<decltype(axis), visual_tool_scale_policy::Axis>)
				   return controller->CanNormalizeScale(axis);
			   else if constexpr (std::is_same_v<decltype(axis), visual_shear::Axis>)
				   return controller->CanResetShear(axis);
			   else
				   return false;
		   },
					  command);
}

void VideoVisualTools::ExecuteDiscreteCommand(DiscreteCommand const& command) {
	if (!CanDiscreteCommand(command))
		return;
	if (auto const value = std::get_if<visual_vector_clip::Mode>(&command); value && *value == controller->VectorClipMode())
		return;
	if (presentation.IsActive()) {
		Finish();
		pending_discrete = command;
		RefreshToolbar();
		Schedule();
		return;
	}
	auto clear_description = agi::make_scope_exit([this] { command_description.clear(); });
	std::visit([this](auto axis) {
		if constexpr (std::is_same_v<decltype(axis), visual_tool_scale_policy::Axis>) {
			command_description = _("scale normalization");
			ApplyResult(controller->NormalizeScale(axis));
		}
		else if constexpr (std::is_same_v<decltype(axis), visual_shear::Axis>) {
			command_description = _("shear reset");
			ApplyResult(controller->ResetShear(axis));
		}
		else {
			auto const result = controller->SetVectorClipMode(axis);
			if (result.geometry_changed) {
				presentation.Reset();
				displayed.reset();
				Publish(CaptureSnapshot());
			}
			RefreshToolbar();
		}
	},
			   command);
}

void VideoVisualTools::InvalidateViewport() {
	pending_discrete.reset();
	Finish();
	Schedule();
}

void VideoVisualTools::SourceChanged() {
	pending_discrete.reset();
	Finish();
	generation = 0;
	presentation.Reset();
	displayed.reset();
	pending_final = 0;
	Publish({});
}

void VideoVisualTools::HostDestroying() {
	pending_discrete.reset();
	Finish();
	timer->Stop();
}

void VideoVisualTools::PresentationFailed() {
	if (presentation_failed)
		return;
	presentation_failed = true;
	pending_discrete.reset();
	nudging = false;
	command_description.clear();
	timer->Stop();
	ReleaseCapture();
	video.session->CancelVisualPreview();
	preview = false;
	dirty = false;
	awaiting_draw = false;
	pending_final = 0;
	pending.reset();
	displayed.reset();
	presentation.Reset();
	video.surface->SetVisualToolSnapshot({});
	controller = mode == VideoVisualTool::None ? nullptr : std::make_unique<visual_edit::Controller>(ControllerMode(mode));
	Synchronize();
	RefreshToolbar();
}

void VideoVisualTools::Present(VideoRenderPacket const& packet) {
	if (presentation_failed || generation != video.Snapshot().source_generation) {
		presentation_failed = false;
		generation = video.Snapshot().source_generation;
		Synchronize();
	}
	if (!controller) {
		video.surface->Present(packet, {});
		return;
	}
	if (frame_number != packet.frame_number) {
		pending_discrete.reset();
		Finish();
		frame_number = packet.frame_number;
		controller->SetFrame(CurrentFrame(frame_number));
		presentation.Reset();
		displayed.reset();
		pending_final = 0;
	}
	auto snapshot = presentation.IsActive() ? presentation.Select(packet.visual_tool_snapshot) : CaptureSnapshot();
	video.surface->Present(packet, snapshot);
	pending = std::move(snapshot);
	awaiting_draw = true;
	pending_final = packet.delivery_class == VideoRenderDeliveryClass::VisualSubtitleFinal &&
							presentation.MatchesActiveInteraction(packet.visual_interaction_id, packet.visual_tool_snapshot)
						? packet.visual_interaction_id
						: 0;
	Schedule();
}

void VideoVisualTools::Tick(bool submit, bool check_capture) {
	if (presentation_failed) {
		timer->Stop();
		return;
	}
	if (nudging && std::chrono::steady_clock::now() >= nudge_deadline)
		Finish();
	if (captured && check_capture) {
		auto native = video.window->GetNativeWindow();
		if (!native || !native->IsCapturing())
			Finish();
	}
	auto const current = CurrentViewport();
	if (controller && !SameViewport(current, viewport)) {
		pending_discrete.reset();
		Finish();
		viewport = current;
		controller->SetViewport(viewport);
		presentation.Reset();
		pending_final = 0;
		displayed.reset();
		Publish(CaptureSnapshot());
	}
	auto const surface = video.surface->DebugSnapshot();
	if (awaiting_draw && surface.drawn_frame_number >= 0 && surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot == pending) {
		displayed = std::move(pending);
		awaiting_draw = false;
		if (pending_final && presentation.OnFinalPresented(pending_final)) {
			pending_final = 0;
			nudge_final_pending = false;
			Publish(CaptureSnapshot());
		}
		RefreshToolbar();
	}
	if (pending_discrete && !presentation.IsActive() && !awaiting_draw) {
		auto const command = *pending_discrete;
		pending_discrete.reset();
		ExecuteDiscreteCommand(command);
		RefreshToolbar();
	}
	if (submit)
		SubmitPreview();
	if (!captured && !dirty && ((!awaiting_draw && !presentation.IsActive()) || !surface.visible || !video.Snapshot().loaded))
		timer->Stop();
}

bool VideoVisualTools::CanEdit() const {
	return !presentation_failed && (!video.visual_edit_allowed || video.visual_edit_allowed());
}

void VideoVisualTools::RefreshToolbar() {
	if (mode == VideoVisualTool::VectorClip && controller)
		vector_mode = controller->VectorClipMode();
	for (std::size_t i = 0; i < video.panel.visual_tools.size(); ++i)
		if (auto button = video.panel.visual_tools[i]) {
			button->SetEnabled(true);
			button->SetSelected(mode == VideoVisualToolbarModes[i]);
		}
	if (auto button = video.panel.visual_move) {
		button->SetVisible(mode == VideoVisualTool::Drag);
		bool const has_move = controller && controller->ActiveLineHasMove();
		if (button->GetSelected() != has_move)
			SetBitmapImage(*video.panel.visual_images[6], has_move ? AEGISUB_NATIVE_BITMAP(visual_move_conv_pos) : AEGISUB_NATIVE_BITMAP(visual_move_conv_move), 16);
		button->SetEnabled(mode == VideoVisualTool::Drag && controller && controller->ActiveLine().has_value() && video.Snapshot().subtitles_ready && CanEdit() && !presentation.IsActive() && presentation.Matches(displayed));
		button->SetSelected(has_move);
	}
	for (std::size_t i = 0; i < video.panel.visual_normalize.size(); ++i)
		if (auto button = video.panel.visual_normalize[i]) {
			button->SetVisible(mode == VideoVisualTool::Scale);
			button->SetEnabled(CanNormalizeScale(i == 0 ? visual_tool_scale_policy::Axis::X : visual_tool_scale_policy::Axis::Y));
		}
	if (auto *toolbar = video.panel.visual_vector_toolbar)
		toolbar->SetVisible(mode == VideoVisualTool::VectorClip);
	for (std::size_t i = 0; i < video.panel.visual_vector_modes.size(); ++i)
		if (auto *button = video.panel.visual_vector_modes[i]) {
			auto const value = static_cast<visual_vector_clip::Mode>(i);
			button->SetEnabled(CanSetVectorClipMode(value));
			button->SetSelected(mode == VideoVisualTool::VectorClip && GetVectorClipMode() == value);
		}
}

}
