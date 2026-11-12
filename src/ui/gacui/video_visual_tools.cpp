#include "video_visual_tools.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "composited_video_surface.h"
#include "localization.h"
#include "motion_track_dialog.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "options.h"
#include "subtitle_document.h"
#include "threaded_ui_timer.h"
#include "ui_timer.h"
#include "video_window.h"
#include "visual_ass_edit.h"
#include "visual_tool_measure_shared.h"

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
		case VideoVisualTool::Measure:
		case VideoVisualTool::MotionTrack:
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
			if (!presentation.IsActive())
				Publish(CaptureSnapshot());
		});
	}));
	for (auto const *key : {"Colour/Visual Tools/Lines Primary", "Colour/Visual Tools/Lines Secondary",
							"Colour/Visual Tools/Highlight Primary", "Colour/Visual Tools/Highlight Secondary",
							"Colour/Visual Tools/Perspective Invalid Line", "Colour/Visual Tools/Perspective Invalid Handle",
							"Colour/Visual Tools/Shaded Area Alpha", "Tool/Visual/Autohide"}) {
		connections.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) {
			this->video.RunAction([this] {
				if (!presentation.IsActive())
					Publish(CaptureSnapshot());
				else if (preview && controller) {
					dirty = true;
					Schedule();
				}
			});
		}));
	}
	for (auto const *key : {"Tool/Visual/Perspective/Fit Text", "Tool/Visual/Perspective/Best Fit",
							"Tool/Visual/Perspective/Fax Frz Only", "Tool/Visual/Perspective/Decimal Places",
							"Tool/Visual/Perspective/Shape Tolerance"}) {
		connections.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) {
			this->video.RunAction([this] {
				measure.RefreshOptions();
				if (mode == VideoVisualTool::Measure && !presentation.IsActive())
					Publish(CaptureSnapshot());
				RefreshToolbar();
			});
		}));
	}
	measure.RefreshOptions();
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
	ClearGeometrySources();
	synchronizing = true;
	auto reset = agi::make_scope_exit([this] { synchronizing = false; });
	revision = document.Revision();
	if (auto file = document.ReadOnlyFile())
		file->GetResolution(ScriptResolutionType::PlayRes, video.script_width, video.script_height);
	viewport = CurrentViewport();
	frame_number = std::max(0, video.Snapshot().displayed_frame);
	if (!controller || !document.HasDocument() || !video.Snapshot().summary.timecodes.IsLoaded()) {
		line_ids.clear();
		RebindMeasure(true);
		presentation.Reset();
		pending_final = 0;
		displayed.reset();
		Publish(CaptureSnapshot());
		return;
	}
	auto lines = visual_edit::BuildLines(*document.ReadOnlyFile(), video.Snapshot().summary.timecodes, viewport.script_size);
	line_ids.clear();
	line_ids.reserve(lines.size());
	for (auto const& line : lines)
		line_ids.push_back(line.id);
	std::set<int> selected;
	for (int row : document.SelectedRows())
		selected.insert(line_ids.at(row));
	auto active = document.ActiveRow() >= 0 ? std::optional<int>(line_ids.at(document.ActiveRow())) : std::nullopt;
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
	if (own_selection || own_change || !video.Snapshot().summary.timecodes.IsLoaded())
		return;
	if (mode == VideoVisualTool::Measure) {
		CancelMeasureInteraction();
		revision = document.Revision();
		RebindMeasure(true);
		presentation.Reset();
		displayed.reset();
		Publish(CaptureSnapshot());
		RefreshToolbar();
		return;
	}
	if (!controller)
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
	ClearGeometrySources();
	if (mode == VideoVisualTool::Measure) {
		CancelMeasureInteraction();
		revision = document.Revision();
		if (auto file = document.ReadOnlyFile())
			file->GetResolution(ScriptResolutionType::PlayRes, video.script_width, video.script_height);
		auto const current = CurrentViewport();
		bool const same_coordinates = current.script_size == viewport.script_size && current.layout_size == viewport.layout_size;
		viewport = current;
		RebindMeasure(same_coordinates);
		presentation.Reset();
		pending_final = 0;
		displayed.reset();
		Publish(CaptureSnapshot());
		RefreshToolbar();
		return;
	}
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
	measure.SetActive(mode == VideoVisualTool::Measure);
	cross_hover.reset();
	vector_mode.reset();
	controller = mode == VideoVisualTool::None || mode == VideoVisualTool::Measure || mode == VideoVisualTool::MotionTrack ? nullptr : std::make_unique<visual_edit::Controller>(ControllerMode(mode));
	line_ids.clear();
	presentation.Reset();
	displayed.reset();
	pending_final = 0;
	Synchronize();
	video.RefreshVisualCursor();
	RefreshToolbar();
}

std::shared_ptr<const VisualToolRenderSnapshot> VideoVisualTools::CaptureSnapshot() const {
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
	auto measure_text = [this](std::string const& text, VideoOverlayTextStyle const& text_style) {
		return video.surface->MeasureOverlayText(text, text_style);
	};
	bool const active_overlay_visible = !OPT_GET("Tool/Visual/Autohide")->GetBool() || video.visual_pointer_inside || captured;
	auto tool = mode == VideoVisualTool::MotionTrack ? CaptureMotionTrackSnapshot()
				: controller                         ? controller->CaptureSnapshot(presentation.Context(), style)
													 : nullptr;
	return measure.Compose(std::move(tool),
						   presentation.Context(),
						   {.canvas_x = viewport.video_position.X(), .canvas_y = viewport.video_position.Y(), .canvas_width = viewport.video_size.X(), .canvas_height = viewport.video_size.Y(), .script_width = viewport.script_size.X(), .script_height = viewport.script_size.Y()},
						   viewport.canvas_size, measure_text, active_overlay_visible);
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
	ReportGeometryError();
}

bool VideoVisualTools::UsesGeometryLinking() const {
	return geometry_linking && (mode == VideoVisualTool::Drag || mode == VideoVisualTool::RotateZ ||
								mode == VideoVisualTool::RotateXY || mode == VideoVisualTool::Scale);
}

void VideoVisualTools::ClearGeometrySources(bool clear_error) {
	geometry_sources.clear();
	geometry_pointer_start.reset();
	geometry_restore_source = false;
	if (clear_error)
		geometry_error.clear();
}

void VideoVisualTools::CaptureGeometrySources() {
	ClearGeometrySources();
	auto const *file = document.ReadOnlyFile();
	if (!file || !controller)
		throw std::logic_error("Geometry Linking requires the current document and visual controller");
	for (auto const& line : file->Events) {
		if (!controller->SelectedLines().contains(line.Id))
			continue;
		auto const style = std::ranges::find(file->Styles, line.Style.get(), &AssStyle::name);
		geometry_sources.try_emplace(line.Id, line, style == file->Styles.end() ? nullptr : &*style, viewport.script_size);
	}
	if (geometry_sources.size() != controller->SelectedLines().size())
		throw std::logic_error("Geometry Linking selection contains an unknown source line");
}

visual_edit::OverridePlanner VideoVisualTools::GeometryPlanner() {
	if (!UsesGeometryLinking())
		return {};
	return [this](std::span<visual_edit::OverrideEdit const> edits) { return PlanGeometry(edits); };
}

std::optional<std::vector<VisualTextEdit>> VideoVisualTools::PlanGeometry(std::span<visual_edit::OverrideEdit const> edits) {
	struct Group {
		std::vector<visual_geometry::Edit> edits;
		bool restore_source = false;
	};
	std::map<int, Group> groups;
	for (auto const& edit : edits) {
		auto& group = groups[edit.id];
		if (edit.restore_source) {
			group.restore_source = true;
			continue;
		}
		auto kind = visual_geometry::EditKind::Affine;
		switch (edit.intent) {
			case visual_edit::OverrideIntent::Translation: kind = visual_geometry::EditKind::Translation; break;
			case visual_edit::OverrideIntent::Endpoint: kind = visual_geometry::EditKind::Endpoint; break;
			case visual_edit::OverrideIntent::Perspective: kind = visual_geometry::EditKind::Perspective; break;
			case visual_edit::OverrideIntent::Origin:
			case visual_edit::OverrideIntent::Affine: break;
		}
		group.edits.push_back({.tag = edit.tag, .value = edit.value, .kind = kind, .translation = edit.translation});
	}
	std::vector<visual_geometry::Request> requests;
	requests.reserve(groups.size());
	for (auto const& [id, group] : groups)
		requests.push_back({.source = &geometry_sources.at(id), .edits = group.edits, .restore_source = group.restore_source});
	auto result = visual_geometry::Plan(requests, viewport.layout_size, geometry_restore_source);
	if (!result) {
		if (geometry_error.empty())
			geometry_error = std::move(result.error);
		return std::nullopt;
	}
	return std::move(result.edits);
}

void VideoVisualTools::ReportGeometryError() {
	if (geometry_error.empty())
		return;
	video.activity->SetText(vl::u8tow(vl::U8String::CopyFrom(
		reinterpret_cast<char8_t const *>(geometry_error.data()), static_cast<vl::vint>(geometry_error.size()))));
	if (!captured && !preview && !presentation.IsActive())
		video.activity->SetVisible(true);
}

bool VideoVisualTools::CanToggleGeometryLinking() const {
	return video.CanSetVisualTool() && !video.playback_active && !video.IsDialogOpen() && CanEdit();
}

void VideoVisualTools::ToggleGeometryLinking() {
	if (!CanToggleGeometryLinking() || captured || (controller && controller->IsInteracting()) ||
		measure.IsInteracting() || presentation.IsActive())
		return;
	ClearGeometrySources();
	geometry_linking = !geometry_linking;
	RefreshToolbar();
}

VideoVisualInteractionSnapshot VideoVisualTools::DebugInteractionSnapshot() const noexcept {
	return {.controller_interacting = mode == VideoVisualTool::Measure ? measure.IsInteracting() : mode == VideoVisualTool::MotionTrack ? motion_track.IsInteracting()
																																		: controller && controller->IsInteracting(),
			.captured = captured,
			.interaction_id = presentation.InteractionId()};
}

void VideoVisualTools::Pointer(visual_edit::PointerPhase phase, vl::presentation::compositions::GuiMouseEventArgs& args) {
	if (mode == VideoVisualTool::MotionTrack) {
		PointerMotionTrack(phase, args);
		return;
	}
	if (mode == VideoVisualTool::Measure) {
		if (presentation_failed || !video.Snapshot().loaded || video.Snapshot().opening ||
			video.playback_active || video.IsDialogOpen())
			return;
		Tick(false, phase != visual_edit::PointerPhase::Release);
		if (!CanMeasureCommand(true))
			return;
		if (phase == visual_edit::PointerPhase::Press && (awaiting_draw || measure.IsInteracting()))
			return;
		visual_edit::PointerInput input{.phase = phase, .position = {static_cast<float>(args.x), static_cast<float>(args.y)}, .left_down = args.left, .shift = args.shift, .control = args.ctrl, .alt = args.alt};
		auto const action = measure.Pointer(input,
											{.canvas_x = viewport.video_position.X(), .canvas_y = viewport.video_position.Y(), .canvas_width = viewport.video_size.X(), .canvas_height = viewport.video_size.Y(), .script_width = viewport.script_size.X(), .script_height = viewport.script_size.Y()}, displayed.get());
		if (action == visual_edit::CaptureAction::Capture) {
			auto rollback = agi::make_scope_exit([this] { CancelMeasureInteraction(); });
			auto native = video.window->GetNativeWindow();
			if (!native || !native->RequireCapture())
				throw std::runtime_error(_("Could not capture visual tool pointer input"));
			captured = true;
			rollback.release();
		}
		else if (action == visual_edit::CaptureAction::Release)
			ReleaseCapture();
		if (phase == visual_edit::PointerPhase::Press || measure.IsInteracting() || action == visual_edit::CaptureAction::Release)
			Publish(CaptureSnapshot());
		RefreshToolbar();
		args.handled = true;
		return;
	}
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
		 !VideoMeasure::ActiveOverlayVisible(displayed.get()) ||
		 (mode == VideoVisualTool::VectorClip && (awaiting_draw || pending_discrete))))
		return;
	visual_edit::PointerInput input{.phase = phase, .position = {static_cast<float>(args.x), static_cast<float>(args.y)}, .left_down = args.left, .shift = args.shift, .control = args.ctrl, .alt = args.alt};
	if (mode == VideoVisualTool::Cross) {
		cross_hover = input;
		cross_hover->phase = visual_edit::PointerPhase::Move;
		cross_hover->left_down = false;
	}
	auto planner = GeometryPlanner();
	if (planner && phase == visual_edit::PointerPhase::DoubleClick)
		planner = [this](std::span<visual_edit::OverrideEdit const> edits) {
			CaptureGeometrySources();
			return PlanGeometry(edits);
		};
	geometry_restore_source = planner && geometry_pointer_start && input.position == *geometry_pointer_start &&
							  (phase == visual_edit::PointerPhase::Move || phase == visual_edit::PointerPhase::Release);
	ApplyResult(controller->Pointer(input, VideoMeasure::Unwrap(displayed.get()),
									planner && phase == visual_edit::PointerPhase::Press, planner));
	if (planner && phase == visual_edit::PointerPhase::Press) {
		CaptureGeometrySources();
		geometry_pointer_start = input.position;
		bool preserve_move_times = false;
		for (int id : controller->SelectedMoveLines()) {
			auto const& source = geometry_sources.at(id);
			preserve_move_times |= source.HasClip() || source.HasOrigin();
		}
		ApplyResult(controller->BeginPreparedPress(preserve_move_times, planner));
		if (!controller->IsInteracting())
			ClearGeometrySources(false);
	}
	if (mode == VideoVisualTool::Cross && !presentation.IsActive())
		Publish(CaptureSnapshot());
	video.RefreshVisualCursor();
	args.handled = true;
}

void VideoVisualTools::Enter() {
	if (OPT_GET("Tool/Visual/Autohide")->GetBool() && !captured && !presentation.IsActive())
		Publish(CaptureSnapshot());
}

void VideoVisualTools::Leave() {
	cross_hover.reset();
	if (captured)
		return;
	if (controller)
		ApplyResult(controller->Pointer({.phase = visual_edit::PointerPhase::Leave, .position = {}}, VideoMeasure::Unwrap(displayed.get())));
	if ((mode == VideoVisualTool::Cross || OPT_GET("Tool/Visual/Autohide")->GetBool()) && !presentation.IsActive())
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
	if (mode == VideoVisualTool::MotionTrack) {
		bool const changed = motion_track.IsInteracting() || captured;
		motion_track.Finish();
		ReleaseCapture();
		if (changed)
			Publish(CaptureSnapshot());
		return;
	}
	if (mode == VideoVisualTool::Measure) {
		CancelMeasureInteraction();
		return;
	}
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
	if (!preview) {
		ClearGeometrySources(false);
		ReportGeometryError();
		return;
	}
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
	ClearGeometrySources(false);
	video.session->EndVisualPreview(document.ReadOnlyFile(), {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal,
															  .visual_interaction_id = presentation.InteractionId(),
															  .force_current_frame_render = true,
															  .visual_tool_snapshot = CaptureSnapshot()});
	preview = false;
	Schedule();
	RefreshToolbar();
	ReportGeometryError();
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
	if (mode == VideoVisualTool::Measure)
		return CanMeasureCommand() && !awaiting_draw && measure.CanNudge();
	return !pending_discrete && CanCommand() && (!presentation.IsActive() || nudging) && controller->CanNudge();
}

void VideoVisualTools::Nudge(Vector2D direction, bool large) {
	Tick(false);
	if (!CanNudge())
		return;
	if (mode == VideoVisualTool::Measure) {
		measure.Nudge(direction, OPT_GET(large ? "Tool/Visual/Nudge/Perspective Step Large" : "Tool/Visual/Nudge/Perspective Step")->GetDouble());
		Publish(CaptureSnapshot());
		RefreshToolbar();
		return;
	}
	auto const step = mode == VideoVisualTool::Scale
						  ? (large ? "Tool/Visual/Nudge/Scale Step Large" : "Tool/Visual/Nudge/Scale Step")
					  : mode == VideoVisualTool::Shear
						  ? (large ? "Tool/Visual/Nudge/Shear Step Large" : "Tool/Visual/Nudge/Shear Step")
						  : (large ? "Tool/Visual/Nudge/Rotate Step Large" : "Tool/Visual/Nudge/Rotate Step");
	auto const planner = GeometryPlanner();
	if (planner && !nudging)
		CaptureGeometrySources();
	auto result = controller->Nudge(direction, static_cast<float>(OPT_GET(step)->GetDouble()),
									static_cast<float>(OPT_GET(large ? "Tool/Visual/Nudge/Origin Step Large" : "Tool/Visual/Nudge/Origin Step")->GetDouble()), planner);
	if (!result.geometry_changed) {
		ReportGeometryError();
		if (!nudging)
			ClearGeometrySources(false);
		return;
	}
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

void VideoVisualTools::RebindMeasure(bool preserve_target, bool accept_current) {
	if (mode != VideoVisualTool::Measure)
		return;
	std::optional<perspective::PerspectiveApplyContext> context;
	auto const *file = document.ReadOnlyFile();
	auto const& state = video.Snapshot();
	if (file && state.loaded && state.width > 0 && state.height > 0 &&
		viewport.script_size.X() > 0 && viewport.script_size.Y() > 0 && state.summary.timecodes.IsLoaded()) {
		int layout_width = 0, layout_height = 0;
		file->GetLayoutResolution(layout_width, layout_height);
		context = perspective::PerspectiveApplyContext{
			.frame_number = frame_number,
			.capture_time_ms = CurrentFrame(frame_number).time_ms,
			.play_resolution = {.width = viewport.script_size.X(), .height = viewport.script_size.Y()},
			.layout_resolution = layout_width > 0 && layout_height > 0
									 ? std::optional<perspective::Resolution>{{.width = static_cast<double>(layout_width), .height = static_cast<double>(layout_height)}}
									 : std::nullopt,
			.video_storage_resolution = perspective::Resolution{.width = static_cast<double>(state.width), .height = static_cast<double>(state.height)},
			.output_mapping = {.scale_x = state.width / static_cast<double>(viewport.script_size.X()), .scale_y = state.height / static_cast<double>(viewport.script_size.Y())}};
	}
	measure.Rebind(file, document.ActiveLine(), context, preserve_target, accept_current);
}

bool VideoVisualTools::CanMeasureCommand(bool allow_interaction) const {
	auto const& state = video.Snapshot();
	return mode == VideoVisualTool::Measure && video.CanSetVisualTool() && state.subtitles_ready &&
		   !video.playback_active && !video.IsDialogOpen() && CanEdit() &&
		   !presentation.IsActive() && (allow_interaction || !measure.IsInteracting()) &&
		   revision == document.Revision() && generation == state.source_generation &&
		   frame_number == state.displayed_frame && state.requested_frame == state.displayed_frame &&
		   presentation.Matches(displayed) && SameViewport(CurrentViewport(), viewport);
}

bool VideoVisualTools::CanSetMeasureMode(MeasureMode value) const {
	return (value == MeasureMode::Segment || value == MeasureMode::PerspectiveQuad) &&
		   CanMeasureCommand(true) && !awaiting_draw;
}

void VideoVisualTools::SetMeasureMode(MeasureMode value) {
	Tick(false);
	if (!CanSetMeasureMode(value) || measure.Mode() == value)
		return;
	CancelMeasureInteraction();
	measure.SetMode(value);
	RebindMeasure(false);
	presentation.Reset();
	displayed.reset();
	Publish(CaptureSnapshot());
	RefreshToolbar();
}

bool VideoVisualTools::CanMeasureAction(MeasureAction action) const {
	return CanMeasureCommand(action == MeasureAction::ClearGuides || action == MeasureAction::DeleteGuide ||
							 action == MeasureAction::FitText || action == MeasureAction::BestFit || action == MeasureAction::FaxFrzOnly) &&
		   !awaiting_draw && measure.CanAction(action);
}

void VideoVisualTools::ExecuteMeasureAction(MeasureAction action) {
	Tick(false);
	if (!CanMeasureAction(action))
		return;
	if (action != MeasureAction::Apply) {
		measure.Action(action);
		if (!measure.IsInteracting())
			ReleaseCapture();
		Publish(CaptureSnapshot());
		RefreshToolbar();
		return;
	}
	auto const *file = document.ReadOnlyFile();
	auto const planned = measure.Plan(*file);
	if (!planned) {
		measure.ReportPlan(planned);
		Publish(CaptureSnapshot());
		RefreshToolbar();
		return;
	}
	auto const& plan = *planned.plan;
	if (!CanMeasureCommand() || !perspective::MatchesPerspectiveSource(*file, *measure.ApplyContext(), plan.Source()) ||
		!document.ActiveLine() || document.ActiveLine()->Id != plan.LineId())
		return;
	VisualTextEdit const edit{.id = plan.LineId(), .row = plan.Source().line.row, .original_text = plan.Source().line.text, .text = plan.ReplacementText()};
	auto const feedback = visual_measure::DescribePerspectiveApplySuccess(
		plan, *measure.Snapshot().target_quad, *measure.ApplyContext());
	Begin();
	own_change = true;
	auto reset = agi::make_scope_exit([this] { own_change = false; });
	bool const changed = document.ApplyVisualEdit(revision, {&edit, 1}, _("apply Perspective quad"));
	revision = document.Revision();
	RebindMeasure(false, changed);
	if (changed)
		measure.SetFeedback(feedback);
	video.session->EndVisualPreview(document.ReadOnlyFile(),
									{.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal,
									 .visual_interaction_id = presentation.InteractionId(),
									 .force_current_frame_render = true,
									 .visual_tool_snapshot = CaptureSnapshot()});
	preview = false;
	if (changed && video.visual_edit_applied)
		video.visual_edit_applied(false);
	Schedule();
	RefreshToolbar();
}

bool VideoVisualTools::CancelMeasureInteraction() {
	if (!measure.Cancel())
		return false;
	ReleaseCapture();
	if (!presentation_failed && !presentation.IsActive())
		Publish(CaptureSnapshot());
	RefreshToolbar();
	return true;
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
			auto const planner = GeometryPlanner();
			if (planner)
				CaptureGeometrySources();
			ApplyResult(controller->NormalizeScale(axis, planner));
			if (!preview)
				ClearGeometrySources(false);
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

void VideoVisualTools::SourceChanged(bool reset_guides) {
	pending_discrete.reset();
	Finish();
	ClearGeometrySources();
	if (reset_guides) {
		measure.ResetVideo();
		guide_generation = 0;
	}
	else
		measure.Rebind(nullptr, nullptr, std::nullopt, false);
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
	ClearGeometrySources();
	video.session->CancelVisualPreview();
	preview = false;
	dirty = false;
	awaiting_draw = false;
	pending_final = 0;
	pending.reset();
	displayed.reset();
	presentation.Reset();
	video.surface->SetVisualToolSnapshot({});
	measure.Cancel();
	motion_track.Finish();
	controller = mode == VideoVisualTool::None || mode == VideoVisualTool::Measure || mode == VideoVisualTool::MotionTrack ? nullptr : std::make_unique<visual_edit::Controller>(ControllerMode(mode));
	Synchronize();
	RefreshToolbar();
}

void VideoVisualTools::Present(VideoRenderPacket const& packet) {
	if (guide_generation != video.Snapshot().source_generation) {
		measure.ResetVideo();
		guide_generation = video.Snapshot().source_generation;
	}
	if (presentation_failed || generation != video.Snapshot().source_generation) {
		presentation_failed = false;
		generation = video.Snapshot().source_generation;
		Synchronize();
	}
	if (frame_number != packet.frame_number) {
		pending_discrete.reset();
		Finish();
		frame_number = packet.frame_number;
		if (controller)
			controller->SetFrame(CurrentFrame(frame_number));
		RebindMeasure(true);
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
	if (!SameViewport(current, viewport)) {
		pending_discrete.reset();
		Finish();
		bool const same_coordinates = viewport.script_size == current.script_size && viewport.layout_size == current.layout_size;
		viewport = current;
		if (controller)
			controller->SetViewport(viewport);
		RebindMeasure(same_coordinates);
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
			ReportGeometryError();
			Publish(CaptureSnapshot());
		}
		RefreshToolbar();
		video.RefreshMotionTrack();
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
	if (auto *button = video.panel.motion_track) {
		button->SetEnabled(video.CanShowMotionTrack());
		button->SetSelected(mode == VideoVisualTool::MotionTrack);
	}
	if (auto *button = video.panel.geometry_linking) {
		button->SetEnabled(video.CanToggleGeometryLinking());
		button->SetSelected(geometry_linking);
	}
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
			video.UpdateToolbarBitmap(*video.panel.visual_images[6], has_move ? AEGISUB_NATIVE_BITMAP(visual_move_conv_pos) : AEGISUB_NATIVE_BITMAP(visual_move_conv_move));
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
	if (auto *toolbar = video.panel.visual_measure_toolbar)
		toolbar->SetVisible(mode == VideoVisualTool::Measure);
	for (std::size_t i = 0; i < video.panel.visual_measure_modes.size(); ++i)
		if (auto *button = video.panel.visual_measure_modes[i]) {
			auto const value = static_cast<MeasureMode>(i);
			button->SetEnabled(CanSetMeasureMode(value));
			button->SetSelected(mode == VideoVisualTool::Measure && measure.Mode() == value);
		}
	for (std::size_t i = 0; i < video.panel.visual_measure_actions.size(); ++i)
		if (auto *button = video.panel.visual_measure_actions[i]) {
			auto const action = static_cast<MeasureAction>(i);
			button->SetVisible(mode == VideoVisualTool::Measure &&
							   ((i == 0) == (measure.Mode() == MeasureMode::Segment)));
			button->SetEnabled(CanMeasureAction(action));
			button->SetSelected(measure.ActionChecked(action));
		}
}

}
