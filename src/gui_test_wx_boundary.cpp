#include "gui_test_wx_boundary.h"

#include <wx/defs.h>

#ifdef __WXMSW__

#include "app_launch_plan.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_karaoke.h"
#include "audio_karaoke.h"
#include "audio_box.h"
#include "audio_display.h"
#include "audio_renderer.h"
#include <chrono>
#include "audio_controller.h"
#include "audio_timing.h"
#include "auto4_base.h"
#include "base_grid.h"
#include "theme/wx_theme_helpers.h"
#include "theme/refresh_counts.h"
#include <libaegisub/path.h>
#ifdef WITH_WXSTC
#include "lua_workspace_frame.h"
#endif
#include "preferences.h"
#include <wx/choice.h>
#include <wx/button.h>
#include <wx/propgrid/advprops.h>
#include <wx/propgrid/propgrid.h>
#include <wx/treebook.h>
#include "command/command.h"
#include "plane_editing_session.h"
#include "motion_track/raw_batch_motion_frame_reader.h"
#include "plane_edit/translation_backend.h"
#include "dialog_manager.h"
#include "dialogs.h"
#include "dialog_typesetting_assist.h"
#include "async_video_provider.h"
#include "video_frame.h"
#include <wx/checkbox.h>
#include <wx/app.h>
#include <wx/evtloop.h>
#include <wx/stattext.h>
#include "dialog_styling_assistant.h"
#include "project.h"
#include <wx/combobox.h>
#include "placeholder_ctrl.h"
#include "options.h"
#include "subs_edit_box.h"
#include "text_selection_controller.h"
#ifdef WITH_WXSTC
#include "subs_edit_ctrl_stc.h"
#endif
#include <tuple>
#include "compat.h"
#include "frame_main.h"
#include "grid_column.h"
#include "grid_column_painter.h"
#ifdef AEGISUB_WITH_GRID_RASTER
#include "subtitle_grid_renderer_slot.h"
#endif
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "status_sink.h"
#include "subtitle_grid_folding.h"
#include "subtitle_format.h"
#include "transient_font_set.h"
#include "video_box.h"
#include "video_controller.h"
#include "video_display.h"
#include "visual_tool_bar.h"
#include "visual_guide_overlay.h"
#include "visual_tool.h"
#include "visual_tool_drag.h"
#include "visual_tool_motion_track.h"
#include "visual_tool_path.h"
#include "include/aegisub/hotkey.h"
#include <libaegisub/hotkey.h>
#include <wx/toolbar.h>
#include "plane_tracking_timeline.h"

#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/scope_exit.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/scrolbar.h>
#include <wx/sizer.h>
#include <wx/debug.h>
#include <wx/eventfilter.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/modalhook.h>
#include <wx/msgdlg.h>
#include <wx/textctrl.h>
#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
wxAssertHandler_t startup_assertion_handler = nullptr;

wxAssertHandler_t CurrentAssertionHandler() noexcept {
#if wxDEBUG_LEVEL
	return wxTheAssertHandler;
#else
	return nullptr;
#endif
}

json::Object AssertionChannelState() {
	auto const handler = CurrentAssertionHandler();
	json::Object state;
	state["wx_debug_level"] = wxDEBUG_LEVEL;
	state["mode"] = startup_assertion_handler ? "startup-opt-in" : "ordinary-startup";
	state["handler_enabled"] = handler != nullptr;
	state["handler_matches_startup"] = startup_assertion_handler && handler == startup_assertion_handler;
	return state;
}
}

void EnableWxBoundaryTestAssertions(AppLaunchPlan const& launch_plan) {
	if (!launch_plan.ParseSucceeded() || launch_plan.RequestedPlainProcess() || launch_plan.mode != AppLaunchMode::GuiTest || !launch_plan.gui_test_host || !launch_plan.gui_test_run)
		return;
	auto const *value = std::getenv("AEGISUB_GUI_TEST_WX_ASSERTIONS");
	if (!value || std::string_view(value) != "1")
		return;
	if (startup_assertion_handler)
		throw std::logic_error("wx boundary assertion channel was already initialized");
	wxSetDefaultAssertHandler();
	startup_assertion_handler = CurrentAssertionHandler();
	if (!startup_assertion_handler)
		throw std::runtime_error("wx boundary assertion channel requires compiled wx assertions");
}

class GuiTestWxBoundary final : public wxEventFilter {
	agi::Context& context;
	VideoDisplay& display;
	json::Object& receipt;
	json::Array events, native_events, assertions, steps;
	int64_t step_index = -1;
	char const *step_name = "outside-step";
	HWND hwnd;
	inline static thread_local GuiTestWxBoundary *active = nullptr;

	void TagEvent(json::Object& event) const {
		event["step_index"] = step_index;
		event["step_name"] = step_name;
	}

	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
		auto& observer = *reinterpret_cast<GuiTestWxBoundary *>(data);
		if (message == WM_MOUSEMOVE || message == WM_MOUSELEAVE || message == WM_CAPTURECHANGED || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) {
			json::Object event;
			observer.TagEvent(event);
			event["canvas_identity"] = reinterpret_cast<int64_t>(window);
			event["message"] = static_cast<int64_t>(message);
			event["wparam"] = static_cast<int64_t>(wp);
			event["lparam"] = static_cast<int64_t>(lp);
			event["capture_owner"] = reinterpret_cast<int64_t>(::GetCapture());
			observer.native_events.emplace_back(std::move(event));
		}
		return ::DefSubclassProc(window, message, wp, lp);
	}

	int FilterEvent(wxEvent& event) override {
		if (event.GetEventObject() != &display)
			return Event_Skip;
		json::Object value;
		if (event.GetEventType() == wxEVT_ENTER_WINDOW || event.GetEventType() == wxEVT_LEAVE_WINDOW || event.GetEventType() == wxEVT_MOTION || event.GetEventType() == wxEVT_LEFT_DOWN || event.GetEventType() == wxEVT_LEFT_UP) {
			auto const& mouse = static_cast<wxMouseEvent const&>(event);
			value["kind"] = mouse.Entering() ? "enter" : mouse.Leaving() ? "leave"
													 : mouse.LeftDown()  ? "left-down"
													 : mouse.LeftUp()    ? "left-up"
																		 : "motion";
			value["x"] = mouse.GetX();
			value["y"] = mouse.GetY();
			value["left_down"] = mouse.LeftIsDown();
			value["shift_down"] = mouse.ShiftDown();
			value["control_down"] = mouse.ControlDown();
			value["alt_down"] = mouse.AltDown();
		}
		else if (event.GetEventType() == wxEVT_MOUSE_CAPTURE_LOST)
			value["kind"] = "capture-lost";
		else
			return Event_Skip;
		TagEvent(value);
		if (step_index >= 0)
			value["state_before"] = State(context, display);
		value["native_capture"] = display.HasCapture();
		value["visual_interacting"] = display.IsVisualToolInteracting();
		events.emplace_back(std::move(value));
		return Event_Skip;
	}

	class KeyboardState final {
		std::array<BYTE, 256> previous{};

		public:
		KeyboardState(bool left, bool shift, bool control, bool alt) {
			if (!::GetKeyboardState(previous.data()))
				throw std::runtime_error("could not read GUI thread keyboard state");
			auto next = previous;
			for (int key : {VK_LBUTTON, VK_MBUTTON, VK_RBUTTON, VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU})
				next[key] = 0;
			next[VK_LBUTTON] = left ? 0x80 : 0;
			next[VK_SHIFT] = next[VK_LSHIFT] = shift ? 0x80 : 0;
			next[VK_CONTROL] = next[VK_LCONTROL] = control ? 0x80 : 0;
			next[VK_MENU] = next[VK_LMENU] = alt ? 0x80 : 0;
			if (!::SetKeyboardState(next.data()))
				throw std::runtime_error("could not set GUI thread fixture keyboard state");
		}
		~KeyboardState() {
			if (!::SetKeyboardState(previous.data()))
				std::terminate();
		}
		KeyboardState(KeyboardState const&) = delete;
		KeyboardState& operator=(KeyboardState const&) = delete;
	};

	static POINT Cursor(json::Object& result, VideoDisplay& display) {
		POINT point{};
		::SetLastError(0);
		bool const actual = ::GetCursorPos(&point) != FALSE;
		result["get_cursor_pos_succeeded"] = actual;
		result["get_cursor_pos_error"] = static_cast<int64_t>(actual ? 0 : ::GetLastError());
		auto const message_position = ::GetMessagePos();
		result["message_position"] = static_cast<int64_t>(message_position);
		if (!actual) {
			point.x = GET_X_LPARAM(message_position);
			point.y = GET_Y_LPARAM(message_position);
		}
		result["cursor_source"] = actual ? "GetCursorPos" : "GetMessagePos";
		result["cursor_x"] = static_cast<int64_t>(point.x);
		result["cursor_y"] = static_cast<int64_t>(point.y);
		auto window = ::WindowFromPoint(point);
		result["cursor_window"] = reinterpret_cast<int64_t>(window);
		while (window && window != display.GetHandle())
			window = ::GetParent(window);
		result["cursor_window_matches"] = window != nullptr;
		auto client = point;
		if (!::ScreenToClient(static_cast<HWND>(display.GetHandle()), &client))
			throw std::runtime_error("could not convert observed cursor to canvas coordinates");
		result["client_x"] = static_cast<int64_t>(client.x);
		result["client_y"] = static_cast<int64_t>(client.y);
		return point;
	}

	GuiTestWxBoundary(agi::Context& context, VideoDisplay& display, json::Object& receipt)
		: context(context), display(display), receipt(receipt), hwnd(static_cast<HWND>(display.GetHandle())) {
		if (active || !agi::dispatch::IsMainThread())
			throw std::runtime_error("wx boundary observer requires a non-nested GUI thread dispatch");
		if (!::SetWindowSubclass(hwnd, WindowProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
			throw std::runtime_error("could not observe owned canvas native messages");
		wxEvtHandler::AddFilter(this);
		active = this;
	}

	~GuiTestWxBoundary() override {
		active = nullptr;
		wxEvtHandler::RemoveFilter(this);
		if (!::RemoveWindowSubclass(hwnd, WindowProc, reinterpret_cast<UINT_PTR>(this)))
			std::terminate();
		receipt["wx_events"] = std::move(events);
		receipt["native_events"] = std::move(native_events);
		receipt["assertions"] = std::move(assertions);
		receipt["steps"] = std::move(steps);
	}

	static json::Object State(agi::Context& context, VideoDisplay& display) {
		auto const core = context.GetCore();
		auto const& selected = core.selectionController->GetSelectedSet();
		auto const *active_line = core.selectionController->GetActiveLine();
		auto& folding = core.ass->Folding();
		json::Object state;
		state["document_revision"] = core.subsController->GetDocumentRevision();
		state["document_generation"] = static_cast<int64_t>(core.subsController->GetDocumentGeneration());
		state["modified"] = core.subsController->IsModified();
		state["undo_empty"] = core.subsController->IsUndoStackEmpty();
		state["redo_empty"] = core.subsController->IsRedoStackEmpty();
		state["undo_description"] = core.subsController->GetUndoDescription();
		state["redo_description"] = core.subsController->GetRedoDescription();
		state["active_id"] = static_cast<int64_t>(active_line ? active_line->Id : -1);
		state["video_frame"] = static_cast<int64_t>(core.videoController->GetFrameN());
		if (auto const *edit_box = context.GetUI().subsEditBox) {
			if (auto const caret = edit_box->GetEditControlCaret()) {
				state["editor_selection_start"] = caret->first;
				state["editor_selection_end"] = caret->second;
			}
		}
		json::Array selected_ids, rows, groups;
		for (auto const *line : selected)
			selected_ids.emplace_back(static_cast<int64_t>(line->Id));
		int source_row = 0;
		for (auto const& line : core.ass->Events) {
			json::Object row;
			row["source_id"] = static_cast<int64_t>(line.Id);
			row["source_row"] = source_row;
			row["display_row"] = folding.SourceToDisplay(source_row++);
			row["selected"] = std::ranges::any_of(selected, [&line](auto const *item) { return item == &line; });
			row["text"] = line.Text.get();
			row["event"] = line.GetEntryData();
			rows.emplace_back(std::move(row));
		}
		for (auto const& group : folding.Groups()) {
			json::Object row;
			row["id"] = static_cast<int64_t>(group.id);
			row["start"] = group.start;
			row["end"] = group.end;
			row["collapsed"] = folding.IsCollapsed(group);
			groups.emplace_back(std::move(row));
		}
		state["selected_ids"] = std::move(selected_ids);
		state["rows"] = std::move(rows);
		state["fold_groups"] = std::move(groups);
		state["display_rows"] = static_cast<int64_t>(folding.DisplayRows().size());
		state["native_capture"] = display.HasCapture();
		state["visual_interacting"] = display.IsVisualToolInteracting();
		state["presentation_snapshot_available"] = static_cast<bool>(display.GetToolPresentationSnapshot());
		if (!display.tool)
			throw std::runtime_error("wx boundary test requires an active visual tool");
		state["interaction_pacing_active"] = display.tool->interaction_render_pacer.IsActive();
		for (auto const& [prefix, point] : {std::pair{"display", display.mouse_pos}, std::pair{"tool", display.tool->mouse_pos}}) {
			state[std::string(prefix) + "_mouse_valid"] = static_cast<bool>(point);
			state[std::string(prefix) + "_mouse_x"] = point ? json::UnknownElement(point.X()) : json::UnknownElement(json::Null{});
			state[std::string(prefix) + "_mouse_y"] = point ? json::UnknownElement(point.Y()) : json::UnknownElement(json::Null{});
		}
		auto const viewport = display.GetVisualGuideViewport();
		json::Object allocation;
		allocation["x"] = viewport.canvas_x;
		allocation["y"] = viewport.canvas_y;
		allocation["width"] = viewport.canvas_width;
		allocation["height"] = viewport.canvas_height;
		allocation["script_width"] = viewport.script_width;
		allocation["script_height"] = viewport.script_height;
		state["viewport"] = std::move(allocation);
		return state;
	}

	static AudioDisplay *WxAudioDisplay(AudioBox *box) {
		if (!box) return nullptr;
#ifdef AEGISUB_WITH_SKIA_AUDIO_DISPLAY
		return dynamic_cast<AudioDisplay *>(box->GetAudioDisplayWindow());
#else
		return box->audioDisplay;
#endif
	}

	static json::Object MotionBorrowState(agi::Context& context, VideoDisplay& display) {
		auto core = context.GetCore();
		auto ui = context.GetUI();
		auto *styling = ui.dialog->Get<DialogStyling>();
		if (!styling || !ui.subsEditBox->edit_ctrl_tc)
			throw std::runtime_error("Motion Apply native probe requires Styling Assistant and native text editor");
		json::Object result;
		auto live = [&](AssDialogue const *borrowed) {
			return !borrowed || std::ranges::any_of(core.ass->Events, [&](auto const& row) { return &row == borrowed; });
		};
		bool grid_live = true;
		for (int i = 0; i < ui.subsGrid->GetRows(); ++i)
			grid_live = grid_live && live(ui.subsGrid->GetDialogue(i));
		result["grid_borrows_live"] = grid_live;
		result["edit_borrow_live"] = live(ui.subsEditBox->line);
		result["edit_can_focus"] = ui.subsEditBox->CanFocusEditControl();
		result["pending_text_after"] = ui.subsEditBox->visual_tool_text_sync_pending;
		result["styling_borrow_live"] = live(styling->active_line);
		result["visual_borrow_live"] = live(display.tool->active_line);
		result["karaoke_present"] = ui.karaoke != nullptr;
		result["karaoke_borrow_live"] = !ui.karaoke || live(ui.karaoke->active_line);
		result["row_count"] = static_cast<int64_t>(core.ass->Events.size());
		result["undo_available"] = !core.subsController->IsUndoStackEmpty();
		result["all_borrows_live"] = grid_live && live(ui.subsEditBox->line) && live(styling->active_line) && live(display.tool->active_line) && (!ui.karaoke || live(ui.karaoke->active_line));
		auto *audio = WxAudioDisplay(ui.audioBox);
		if (!audio)
			throw std::runtime_error("Motion Apply native probe requires wx AudioDisplay");
		result["karaoke_timing_enabled"] = ui.karaoke->IsEnabled();
		result["audio_marker_present"] = static_cast<bool>(audio->audio_marker);
		result["audio_dragged_present"] = audio->dragged_object != nullptr;
		result["audio_scroll_timer"] = audio->scroll_timer.IsRunning();
		result["audio_capture"] = audio->HasCapture();
		result["audio_hwnd"] = static_cast<int64_t>(reinterpret_cast<uintptr_t>(audio->GetHandle()));
		auto *timing = core.audioController->GetTimingController();
		AudioMarkerVector markers;
		timing->GetMarkers(TimeRange(0, 2000), markers);
		result["audio_marker_count"] = static_cast<int64_t>(markers.size());
		result["audio_timing_ready"] = timing->IsSubtitleRowBindingReady();
		result["visual_ready"] = display.tool->SubtitleRowsReady();
		result["styling_ready"] = styling->row_borrows_ready;
		result["grid_ready"] = ui.subsGrid->row_borrows_ready;
		result["grid_font_size"] = ui.subsGrid->font.GetPointSize();
		result["grid_line_height"] = ui.subsGrid->lineHeight;
		result["grid_background"] = static_cast<int64_t>(ui.subsGrid->row_colors.Default.GetColour().GetRGB());
		result["requested_grid_font_size"] = static_cast<int64_t>(OPT_GET("Subtitle/Grid/Font Size")->GetInt());
		result["requested_grid_background"] = static_cast<int64_t>(to_wx(aegisub::theme::Themes().Current().grid.background).GetRGB());
		auto *drag = dynamic_cast<VisualToolDrag *>(display.tool.get());
		if (!drag)
			throw std::runtime_error("Motion Apply native probe requires Drag");
		auto feature_live = [&](VisualToolDragDraggableFeature const *borrowed) {
			return !borrowed || std::ranges::any_of(drag->features, [&](auto const& feature) { return &feature == borrowed && live(feature.line); });
		};
		bool drag_live = feature_live(drag->primary) && feature_live(drag->active_feature);
		for (auto const& feature : drag->features) drag_live = drag_live && live(feature.line);
		for (auto const *feature : drag->sel_features) drag_live = drag_live && feature_live(feature);
		for (auto const *line : drag->selection) drag_live = drag_live && live(line);
		for (auto const *line : drag->double_click_selection) drag_live = drag_live && live(line);
		if (drag->frame_visibility)
			for (auto const *line : drag->frame_visibility->Visible()) drag_live = drag_live && live(line);
		result["drag_borrows_live"] = drag_live;
		result["drag_features"] = static_cast<int64_t>(drag->features.size());
		result["drag_selected_features"] = static_cast<int64_t>(drag->sel_features.size());
		result["drag_cached_selection"] = static_cast<int64_t>(drag->selection.size());
		result["drag_visibility_present"] = static_cast<bool>(drag->frame_visibility);
		result["drag_primary_present"] = drag->primary != nullptr;
		result["all_borrows_live"] = static_cast<json::Boolean const&>(result.at("all_borrows_live")) && drag_live;
		result["grid_capture"] = ui.subsGrid->HasCapture();
		result["edit_ready"] = ui.subsEditBox->row_borrows_ready;
		result["edit_hwnd"] = static_cast<int64_t>(reinterpret_cast<uintptr_t>(ui.subsEditBox->edit_ctrl_tc->GetHandle()));
		result["styling_hwnd"] = static_cast<int64_t>(reinterpret_cast<uintptr_t>(styling->style_name->GetHandle()));
		result["edit_text"] = from_wx(ui.subsEditBox->edit_ctrl_tc->GetValue());
		result["styling_text"] = from_wx(styling->style_name->GetValue());
		auto combo_state = [](auto *combo) {
			json::Object state;
			json::Array candidates;
			for (auto const& value : combo->GetStrings()) candidates.push_back(from_wx(value));
			state["candidates"] = std::move(candidates);
			state["value"] = from_wx(combo->GetValue());
			return state;
		};
		result["style_combo"] = combo_state(ui.subsEditBox->style_box);
		result["actor_combo"] = combo_state(ui.subsEditBox->actor_box);
		result["effect_combo"] = combo_state(ui.subsEditBox->effect_box);
		return result;
	}

	static void CheckUnavailableLease(agi::Context& context) {
		struct WarningHook final : wxModalDialogHook {
			int warnings = 0;
			int Enter(wxDialog *dialog) override {
				if (!dynamic_cast<wxMessageDialog *>(dialog)) return wxID_NONE;
				++warnings;
				return wxID_OK;
			}
		} dialogs;
		struct Status final : agi::StatusSink {
			bool shown = false;
			void ShowStatus(std::string const&, int) override { shown = true; }
		};
		auto core = context.GetCore();
		auto status = std::make_shared<Status>();
		auto previous = std::exchange(core.statusSink, status);
		dialogs.Register();
		core.project->BeginVideoProviderRetirement();
		auto restore = agi::make_scope_exit([&] {
			core.project->CompleteVideoProviderRetirement();
			dialogs.Unregister();
			core.statusSink = std::move(previous);
		});
		PlaneEditingSession editor(&context);
		editor.Analyze();
		if (dialogs.warnings != 1 || status->shown || !editor.diagnostic.empty() || !editor.plan_diagnostic.empty())
			throw std::runtime_error("Unavailable provider lease produced tracking advice");
	}

	static json::Object StaticApplyFault(agi::Context& context, bool late) {
		using namespace aegisub::motion_track;
		auto core = context.GetCore();
		auto& file = *core.ass;
		auto *provider = core.project->VideoProvider();
		auto lease = core.project->AcquireVideoProviderLease();
		if (file.Events.size() != 2 || !provider || !lease)
			throw std::runtime_error("Static Apply fault probe requires two rows and video");
		PlaneEditingSession editor(&context);
		std::vector<AssDialogue *> targets{&file.Events.front(), &file.Events.back()};
		editor.apply_source_.Capture(file, targets, core.project->Timecodes(), 20);
		constexpr FrameInterval seed{.first = 0, .last = 0};
		SessionDomains domains{.decode_interval = seed, .direction_domain = seed, .video_frame_count = 20,
			.storage_width = 640, .storage_height = 480};
		auto const roi = editor.roi_draft->bounds;
		editor.session = std::make_unique<MotionTrackSession>(domains, roi, TrackDirection::Forward, TrackModel::Translation);
		editor.session->SetBackendSeed(0, roi, roi.x + (roi.w - 1) * 0.5, roi.y + (roi.h - 1) * 0.5);
		RawBatchMotionFrameReader reader(*provider, provider->GetRawVideoIdentity());
		aegisub::plane_edit::TranslationTrackerBackend backend;
		if (editor.session->RunAnalyze(reader, backend, lease, {}) != AnalyzeStopReason::Completed)
			throw std::runtime_error("Could not seed static Apply fault probe");
		editor.CaptureOutlines(targets, false);
		if (!editor.TargetAt(1, 0)) throw std::runtime_error("Missing second tracked outline");
		perspective::PerspectiveApplyContext capture{.frame_number = 0, .capture_time_ms = 0,
			.play_resolution = {.width = 640, .height = 480}};
		auto source = editor.CaptureStatic(*targets.front(), capture);
		if (!source || !source.source->current_quad) throw std::runtime_error("Missing static outline");
		auto target = *source.source->current_quad;
		for (auto& point : target) point.x += 10;
		auto plan = perspective::BuildPerspectiveMutationPlan(file, capture, *source.source, target, 0.1, &Automation4::CalculateTextExtents);
		if (!plan) throw std::runtime_error(perspective::DescribePerspectivePlanError(plan.error));

		aegisub::SubtitleCommandSession commands(&file);
		if (editor.ApplyStatic(capture, *plan.plan, commands).empty() || !core.subsController->IsUndoStackEmpty())
			throw std::runtime_error("Bound line accepted static Apply");
		if (!editor.apply_source_.Unbind(file, targets.front()->Id, core.project->Timecodes()))
			throw std::runtime_error("Failed to unbind static Apply target");
		editor.edits.Bind(editor.apply_source_.BindingIds());
		if (!editor.TargetAt(0, 0)) throw std::runtime_error("Unbinding lost remaining outline");

		bool injected = false, notified = false;
		auto fail = [&] {
			injected = true;
			throw std::runtime_error("injected static publication fault");
		};
		agi::signal::Connection details = file.AddCommitDetailsListener([&] {
			if (!late) fail();
		});
		// An independent write alone does not dirty the remaining group's layout.
		// Model a pending layout change so the real commit listener queues a refresh.
		editor.stale_layout = late;
		agi::signal::Connection changed = editor.changed.Connect([&] {
			if (late && !injected && editor.layout_timer.IsRunning()) fail();
			if (injected && editor.stale_layout && !editor.layout_timer.IsRunning()) notified = true;
		});
		auto message = editor.ApplyStatic(capture, *plan.plan, commands);
		details.Disconnect();
		changed.Disconnect();
		json::Object result;
		result["injected"] = injected;
		result["diagnostic"] = message;
		result["committed"] = targets.front()->Text.get() == plan.plan->ReplacementText() && !core.subsController->IsUndoStackEmpty();
		result["notified"] = notified;
		result["other_outline_visible"] = editor.TargetAt(0, 0).has_value();
		result["refresh_pending"] = editor.layout_timer.IsRunning();
		// Like a reopened visual tool, subscribe after the persistent editing session.
		if (!editor.edits.BeginTemporary(0)) throw std::runtime_error("Missing temporary binding before Undo");
		bool reset_before_view = false;
		agi::signal::Connection view = file.AddCommitListener([&](int type, AssDialogue const *) {
			if (type == AssFile::COMMIT_NEW) reset_before_view = !editor.edits.TemporaryLine();
		});
		core.subsController->Undo();
		if (!reset_before_view) throw std::runtime_error("View observed a retired temporary binding");
		return result;
	}

	static json::Object MotionApplyFault(agi::Context& context, VideoDisplay& display, bool selection_fault, bool karaoke_timing, bool grid_capture) {
		using namespace aegisub::motion_track;
		auto core = context.GetCore();
		auto ui = context.GetUI();
		if (!ui.subsGrid || !ui.subsEditBox || !display.tool)
			throw std::runtime_error("Motion Apply fault probe requires real grid, edit box and visual tool");
		auto *styling = ui.dialog->ShowOnce<DialogStyling>(&context);
		if (!styling)
			throw std::runtime_error("Motion Apply fault probe could not create Styling Assistant");
		PlaneEditingSession editor(&context);
		cmd::call("video/tool/drag", &context);
		ApplyPlanInput input;
		input.timecodes = core.project->Timecodes();
		if (!input.timecodes.IsLoaded())
			throw std::runtime_error("Motion Apply fault probe requires loaded video timecodes");
		input.storage_width = input.script_width = 640;
		input.storage_height = input.script_height = 480;
		input.video_frame_count = 20;
		input.decode_interval = input.direction_domain = {.first = 0, .last = 19};
		input.options.compact_epsilon = 100;
		for (int frame = 0; frame < 20; ++frame) {
			TrackSample sample;
			sample.frame = frame;
			sample.status = TrackStatus::Ok;
			sample.center_x = frame * 2;
			sample.transform.matrix[2] = frame * 2;
			input.samples.push_back(sample);
		}
		auto targets = core.selectionController->GetSortedSelection();
		if (targets.empty())
			throw std::runtime_error("Motion Apply fault probe requires selected lines");
		editor.apply_source_.Capture(*core.ass, targets, input.timecodes, input.video_frame_count);
		std::string message;
		auto apply = [&](ApplyMode mode) {
			input.options.mode = mode;
			auto plan = BuildApplyPlan(*core.ass, editor.apply_source_.Targets(), input);
			if (!plan.has_mutations())
				throw std::runtime_error("Motion Apply fault probe plan failed: " + plan.message);
			if (!editor.InstallApplyPlan(plan, message))
				throw std::runtime_error("Motion Apply fault probe setup failed: " + message);
		};
		json::Object result;
		if (karaoke_timing)
			ui.karaoke->SetEnabled(true);
		if (selection_fault) {
			apply(ApplyMode::Exact);
			auto state = MotionBorrowState(context, display);
			result["initial_exact_all_ready"] = static_cast<json::Boolean const&>(state.at("grid_ready")) && static_cast<json::Boolean const&>(state.at("edit_ready")) && static_cast<json::Boolean const&>(state.at("styling_ready")) && static_cast<json::Boolean const&>(state.at("visual_ready")) && static_cast<json::Boolean const&>(state.at("audio_timing_ready"));
		}
		auto drag_state = MotionBorrowState(context, display);
		result["drag_features_before"] = std::move(drag_state.at("drag_features"));
		result["drag_selected_features_before"] = std::move(drag_state.at("drag_selected_features"));
		result["drag_cached_selection_before"] = std::move(drag_state.at("drag_cached_selection"));
		result["drag_visibility_before"] = std::move(drag_state.at("drag_visibility_present"));
		auto *audio = WxAudioDisplay(ui.audioBox);
		if (!audio)
			throw std::runtime_error("Motion Apply fault probe requires wx AudioDisplay");
		auto *timing = core.audioController->GetTimingController();
		AudioMarkerVector markers;
		timing->GetMarkers(TimeRange(0, 2000), markers);
		auto marker = std::ranges::find_if(markers, [&](auto const *item) { return timing->IsNearbyMarker(item->GetPosition(), 1, false); });
		if (marker == markers.end())
			throw std::runtime_error("Motion Apply native probe requires a draggable timing marker");
		auto const marker_time = (*marker)->GetPosition();
		audio->ScrollTimeRangeInView(TimeRange(std::max(0, marker_time - 100), marker_time + 100));
		auto const marker_x = audio->RelativeXFromTime(marker_time);
		auto const marker_y = audio->audio_top + audio->audio_height / 2;
		if (!audio->GetClientRect().Contains(marker_x, marker_y))
			throw std::runtime_error("Motion Apply native audio marker is outside its client");
		if (grid_capture) {
			auto *grid = ui.subsGrid;
			auto const point = MAKELPARAM(grid->GetClientSize().x / 2, grid->lineHeight + grid->lineHeight / 2);
			::SendMessage(grid->GetHandle(), WM_LBUTTONDOWN, MK_LBUTTON, point);
			result["capture_owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<uintptr_t>(grid->GetHandle()));
			result["capture_owner_point"] = static_cast<int64_t>(point);
		}
		else {
			::SendMessage(audio->GetHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(marker_x, marker_y));
			result["capture_owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<uintptr_t>(audio->GetHandle()));
			result["capture_owner_point"] = static_cast<int64_t>(MAKELPARAM(marker_x, marker_y));
		}
		result["grid_capture_before"] = ui.subsGrid->HasCapture();
		result["audio_marker_point"] = static_cast<int64_t>(MAKELPARAM(marker_x, marker_y));
		result["audio_marker_before"] = static_cast<bool>(audio->audio_marker);
		result["audio_dragged_before"] = audio->dragged_object != nullptr;
		ui.subsEditBox->QueueVisualToolTextSync();
		result["pending_text_before"] = ui.subsEditBox->visual_tool_text_sync_pending;
		result["styling_borrow_before"] = styling->active_line != nullptr;
		result["visual_borrow_before"] = display.tool->active_line != nullptr;
		int fault_count = 0;
		// Grid rebinds on commit details, before ordinary commit notifications.
		agi::signal::Connection fault = selection_fault
											? core.selectionController->AddSelectionListener([&] { ++fault_count; throw std::runtime_error("injected Motion Apply selection fault"); })
											: core.ass->AddCommitDetailsListener([&] { ++fault_count; throw std::runtime_error("injected Motion Apply early commit fault"); });
		bool publication_failed = false;
		try {
			apply(selection_fault ? ApplyMode::Compact : ApplyMode::Exact);
		}
		catch (MotionTrackApplyPublicationError const&) {
			publication_failed = true;
		}
		fault.Disconnect();
		result["publication_failed"] = publication_failed;
		result["fault_count"] = fault_count;
		for (auto& [key, value] : MotionBorrowState(context, display))
			result[key] = std::move(value);
		return result;
	}

	static json::Array EventSlice(json::Array const& source, size_t first) {
		json::Array result;
		for (size_t i = first; i < source.size(); ++i) {
			std::stringstream serialized;
			agi::JsonWriter::Write(source[i], serialized);
			json::UnknownElement copy;
			json::Reader::Read(copy, serialized);
			result.emplace_back(std::move(copy));
		}
		return result;
	}

	static bool StableCursor(json::Object const& before, json::Object const& after) {
		for (char const *field : {"cursor_x", "cursor_y", "client_x", "client_y", "cursor_window", "get_cursor_pos_error"}) {
			if (static_cast<json::Integer const&>(before.at(field)) != static_cast<json::Integer const&>(after.at(field)))
				return false;
		}
		return static_cast<json::String const&>(before.at("cursor_source")) == static_cast<json::String const&>(after.at("cursor_source")) &&
			   static_cast<json::Boolean const&>(before.at("get_cursor_pos_succeeded")) == static_cast<json::Boolean const&>(after.at("get_cursor_pos_succeeded")) &&
			   static_cast<json::Boolean const&>(before.at("cursor_window_matches")) && static_cast<json::Boolean const&>(after.at("cursor_window_matches"));
	}

	template <typename Action>
	void Step(char const *name, bool require_stable_cursor, Action&& action) {
		step_index = static_cast<int64_t>(steps.size());
		step_name = name;
		json::Object step, cursor_before, cursor_after;
		step["index"] = step_index;
		step["name"] = name;
		step["before"] = State(context, display);
		auto const first_wx = events.size(), first_native = native_events.size();
		Cursor(cursor_before, display);
		std::exception_ptr error;
		try {
			action();
		}
		catch (...) {
			error = std::current_exception();
		}
		Cursor(cursor_after, display);
		auto const stable = StableCursor(cursor_before, cursor_after);
		step["cursor_before"] = std::move(cursor_before);
		step["cursor_after"] = std::move(cursor_after);
		step["after"] = State(context, display);
		step["wx_events"] = EventSlice(events, first_wx);
		step["native_events"] = EventSlice(native_events, first_native);
		steps.emplace_back(std::move(step));
		if (error)
			std::rethrow_exception(error);
		if (require_stable_cursor && !stable)
			throw std::runtime_error("native transaction cursor observation changed or left owned canvas");
	}

	void NativeTransaction(FrameMain& frame, std::optional<wxPoint>& saved_position, int x, int y, bool idle) {
		if (display.HasCapture() || display.IsVisualToolInteracting())
			throw std::runtime_error("native transaction requires idle state without capture");
		if (!display.GetClientRect().Contains(x, y) || ::GetCapture() || ::GetWindowThreadProcessId(hwnd, nullptr) != ::GetCurrentThreadId())
			throw std::runtime_error("native transaction requires an owned client point and GUI thread without capture");
		Step("align", false, [&] {
			if (saved_position && !idle)
				throw std::runtime_error("native fixture alignment is already active");
			json::Object observation;
			auto const cursor = Cursor(observation, display);
			auto const screen = display.ClientToScreen(wxPoint(x, y));
			if (!saved_position)
				saved_position = frame.GetPosition();
			frame.Move(frame.GetPosition() + wxPoint(cursor.x - screen.x, cursor.y - screen.y));
			Cursor(observation, display);
			if (!static_cast<json::Boolean const&>(observation.at("cursor_window_matches")) ||
				static_cast<json::Integer const&>(observation.at("client_x")) != x || static_cast<json::Integer const&>(observation.at("client_y")) != y)
				throw std::runtime_error("observed cursor does not match owned canvas point after alignment");
		});
		auto dispatch = [&](char const *name, UINT message, bool left, bool shift = false, bool control = false) {
			Step(name, true, [&] {
				KeyboardState keyboard(left, shift, control, false);
				WPARAM const flags = (left ? MK_LBUTTON : 0) | (shift ? MK_SHIFT : 0) | (control ? MK_CONTROL : 0);
				::SendMessageW(hwnd, message, flags, MAKELPARAM(static_cast<short>(x), static_cast<short>(y)));
			});
		};
		dispatch("prime-leave", WM_MOUSELEAVE, false);
		dispatch("enter", WM_MOUSEMOVE, false);
		if (!idle)
			dispatch("down", WM_LBUTTONDOWN, true);
		dispatch("leave", WM_MOUSELEAVE, false, !idle, !idle);
		if (!idle)
			dispatch("reenter", WM_MOUSEMOVE, true);
	}

	static json::Array DocumentSwitch(agi::Context& context, agi::fs::path const& artifacts) {
		auto core = context.GetCore();
		auto& selection = *core.selectionController;
		auto& subs = *core.subsController;
		auto const path = artifacts / "rebind.ass";
		auto check = [](bool valid, char const *message) {
			if (!valid) throw std::runtime_error(message);
		};
		auto multi = [&] {
			check(core.ass->Events.size() >= 2, "document fixture needs two rows");
			auto *first = &core.ass->Events.front();
			auto *last = &core.ass->Events.back();
			selection.SetSelectionAndActive({first}, first);
			selection.SetSelectionAndActive({first, last}, last);
			selection.ToggleSelectionAnchor();
			check(selection.CanNavigateSelectionBack() && selection.GetSelectionAnchor(), "missing navigation setup");
		};
		auto current = [&] {
			auto *line = selection.GetActiveLine();
			return line && std::ranges::any_of(core.ass->Events, [line](auto& row) { return &row == line; })
				&& selection.GetSelectedSet() == Selection{line};
		};
		multi();
		auto const previous = selection.GetSelectedSet();
		auto const generation = subs.GetDocumentGeneration();
		auto const revision = subs.GetDocumentRevision();
		auto unchanged = [&] {
			return generation == subs.GetDocumentGeneration() && revision == subs.GetDocumentRevision()
				&& selection.GetSelectedSet() == previous && selection.GetActiveLine() == &core.ass->Events.back()
				&& selection.CanNavigateSelectionBack() && selection.GetSelectionAnchor();
		};
		{
			context.lua_workspace_invocation_active = true;
			auto restore = agi::make_scope_exit([&] { context.lua_workspace_invocation_active = false; });
			check(!core.project->ReloadSubtitles(path, "UTF-8") && unchanged(), "cancel changed the document");
		}
		try {
			subs.Load(artifacts / "missing.ass", "UTF-8");
			throw std::runtime_error("missing file loaded");
		}
		catch (agi::fs::FileNotFound const&) {
			check(unchanged(), "read failure changed the document");
		}

		json::Array events;
		auto replace = [&](char const *name, auto action, int row) {
			events.emplace_back(name);
			// The swapped-out AssFile releases this last member reference after disposing its rows.
			core.ass->SetTransientFonts(std::make_shared<TransientFontSet>());
			std::weak_ptr<const TransientFontSet> owner = core.ass->GetTransientFonts();
			{
				agi::signal::Connection commit = core.ass->AddCommitDetailsListener([&] {
					check(current(), "commit observed a foreign selection");
					events.emplace_back("commit");
				});
				agi::signal::Connection selected = selection.AddSelectionListener([&] {
					check(current() && !owner.expired(), "selection changed after old document disposal");
					events.emplace_back("selection");
				});
				agi::signal::Connection active = selection.AddActiveLineListener([&] {
					check(current() && !owner.expired(), "active line changed after old document disposal");
					events.emplace_back("active");
				});
				action();
			}
			check(owner.expired(), "old document still retained");
			events.emplace_back("disposed");
			check(current() && selection.GetActiveLine()->Row == row && context.GetUI().subsEditBox->line == selection.GetActiveLine(), "incorrect replacement row");
			check(!selection.CanNavigateSelectionBack() && !selection.CanNavigateSelectionForward() && !selection.GetSelectionAnchor(), "navigation crossed documents");
			GridLayout(context);
			int const id = selection.GetActiveLine()->Id;
			selection.GetActiveLine()->Text = "bookmark probe";
			core.ass->Commit("bookmark probe", AssFile::COMMIT_DIAG_TEXT);
			subs.Undo();
			check(current() && selection.GetActiveLine()->Id == id && selection.GetActiveLine()->Text.get() != "bookmark probe", "undo restored foreign bookmark");
		};
		replace("open", [&] { subs.Load(path, "UTF-8"); }, 1);
		multi();
		replace("reload", [&] { check(core.project->ReloadSubtitles(path, "UTF-8"), "reload failed"); }, 1);
		multi();
		replace("new", [&] { core.project->CloseSubtitles(); }, 0);
		replace("empty", [&] { subs.Load(artifacts / "empty.ass", "UTF-8"); }, 0);
		check(core.ass->Events.size() == 1, "empty document must have one editable row");
		struct ObserverFailure {};
		agi::signal::Connection fault = selection.AddSelectionListener([] { throw ObserverFailure{}; });
		try {
			subs.Load(path, "UTF-8");
			throw std::runtime_error("selection fault was not delivered");
		}
		catch (ObserverFailure const&) {
			auto *editor = context.GetUI().subsEditBox->line;
			check(current() && (!editor || editor == selection.GetActiveLine()), "dangling selection or editor after observer failure");
			events.emplace_back("observer failure");
		}
		return events;
	}

	static json::Array LuaMacroFault(agi::Context& context, agi::fs::path const& artifacts) {
		auto core = context.GetCore();
		auto ui = context.GetUI();
		auto& selection = *core.selectionController;
		auto check = [](bool valid, char const *message) {
			if (!valid) throw std::runtime_error(message);
		};
		auto is_live_in_events = [&](AssDialogue const *line) {
			return line && std::ranges::any_of(core.ass->Events, [line](auto const& row) { return &row == line; });
		};
		auto selection_is_live = [&] {
			if (!is_live_in_events(selection.GetActiveLine()))
				return false;
			for (auto const *line : selection.GetSelectedSet()) {
				if (!is_live_in_events(line))
					return false;
			}
			return true;
		};

		check(core.ass->Events.size() >= 4, "lua macro fault probe needs at least four rows");
		core.project->LoadVideo("?dummy:24.000000:240:640:480:0:0:0:");
		core.project->LoadAudio("dummy-audio:silence?sr=44100&bd=16&ch=1&ln=441000");
		ui.frame->SetDisplayMode(1, 1);
		check(core.project->VideoProvider() != nullptr && core.project->AudioProvider() != nullptr &&
			ui.audioBox != nullptr && ui.karaoke != nullptr && core.audioController->GetTimingController() != nullptr,
			"lua macro fault probe requires audio and video controls");
		auto const script_path = artifacts / "lua-macro-fault.lua";
		{
			auto out = agi::io::Save(script_path);
			out.Get() <<
				"script_name = 'Lua Macro Fault Probe'\n"
				"aegisub.register_macro('Fault/ReplaceActive', 'Replace active line', function(subs, selected, active)\n"
				"  local line = subs[active]\n"
				"  line.text = 'fault replacement'\n"
				"  subs[active] = line\n"
				"  aegisub.set_undo_point('Fault replace active')\n"
				"end)\n"
				"aegisub.register_macro('Fault/DeleteOther', 'Delete non-active line', function(subs, selected, active)\n"
				"  subs.delete(active + 1)\n"
				"  aegisub.set_undo_point('Fault delete other')\n"
				"end)\n"
				"aegisub.register_macro('Fault/ReplaceOther', 'Replace unrelated rows', function(subs, selected, active)\n"
				"  local line = subs[active + 1]\n"
				"  line.text = 'unrelated replacement'\n"
				"  subs[active + 1] = line\n"
				"  aegisub.set_undo_point('Edit other dialogue')\n"
				"  local style = subs[active - 1]\n"
				"  style.fontsize = style.fontsize + 1\n"
				"  subs[active - 1] = style\n"
				"end)\n"
				"aegisub.register_macro('Fault/ToInfo', 'Replace dialogue with info', function(subs, selected, active)\n"
				"  subs[active] = {class='info', key='ReviewFlag', value='1'}\n"
				"  return {}\n"
				"end)\n"
				"aegisub.register_macro('Fault/ToStyle', 'Replace dialogue with style', function(subs, selected, active)\n"
				"  local style = subs[active - 1]\n"
				"  style.name = 'Extra'\n"
				"  subs[active] = style\n"
				"  return {}\n"
				"end)\n"
				"aegisub.register_macro('Fault/Checkpoints', 'Delete then edit', function(subs, selected, active)\n"
				"  subs.delete(active)\n"
				"  aegisub.set_undo_point('Delete active')\n"
				"  local line = subs[active]\n"
				"  line.text = 'second checkpoint'\n"
				"  subs[active] = line\n"
				"  aegisub.set_undo_point('Edit survivor')\n"
				"  return {#subs}, #subs\n"
				"end)\n"
				"aegisub.register_macro('Fault/Collect', 'Collect', function() collectgarbage() end)\n"
				"aegisub.register_macro('Fault/DeleteAll', 'Delete all', function(subs, selected, active)\n"
				"  subs.deleterange(active, #subs)\n"
				"  return {}\n"
				"end)\n";
			out.Close();
		}

		bool recognised = false;
		auto script = Automation4::ScriptFactory::CreateFromFile(script_path, false, &recognised);
		check(recognised && script && script->GetLoadedState(), "failed to load lua macro fault probe script");
		auto *raw_script = script.get();
		core.local_scripts->Add(std::move(script));
		auto remove_script = agi::make_scope_exit([&] { core.local_scripts->Remove(raw_script); });

		auto find_macro = [&](char const *display_name) -> cmd::Command * {
			for (auto *macro : raw_script->GetMacros()) {
				if (from_wx(macro->StrDisplay(&context)) == display_name)
					return macro;
			}
			return nullptr;
		};
		auto *replace_macro = find_macro("Fault/ReplaceActive");
		auto *delete_other_macro = find_macro("Fault/DeleteOther");
		auto *replace_other = find_macro("Fault/ReplaceOther");
		auto *to_info = find_macro("Fault/ToInfo");
		auto *to_style = find_macro("Fault/ToStyle");
		check(replace_other != nullptr && to_info != nullptr && to_style != nullptr, "missing row replacement probe commands");
		auto *checkpoints = find_macro("Fault/Checkpoints");
		auto *collect = find_macro("Fault/Collect");
		auto *delete_all = find_macro("Fault/DeleteAll");
		check(replace_macro != nullptr && delete_other_macro != nullptr && checkpoints != nullptr &&
			collect != nullptr && delete_all != nullptr, "missing lua macro fault probe commands");

		struct ObserverFailure {};
		json::Array events;

		// 1. Selection listener throws after Lua replaces the active line.
		auto *first = &core.ass->Events.front();
		auto *second = &*std::next(core.ass->Events.begin());
		selection.SetSelectionAndActive({first, second}, first);
		check(ui.subsEditBox->line == first && ui.subsEditBox->row_borrows_ready, "edit box must borrow active line before selection fault");
		AssDialogue *old_first = first;
		int const old_first_id = first->Id;
		{
			agi::signal::Connection fault = selection.AddSelectionListener([] { throw ObserverFailure{}; });
			bool caught = false;
			try {
				(*replace_macro)(&context);
			}
			catch (ObserverFailure const&) {
				caught = true;
			}
			check(caught, "selection fault was not delivered during Lua macro");
		}
		check(selection_is_live(), "selection holds non-live pointer after Lua selection fault");
		check(selection.GetActiveLine() != old_first && selection.GetActiveLine()->Id == old_first_id, "active line was not replaced");
		check(selection.GetActiveLine()->Text.get() == "fault replacement", "active line text was not updated");
		check(ui.subsEditBox->line == nullptr && !ui.subsEditBox->row_borrows_ready, "SubsEditBox retained dangling row after Lua selection fault");
		check(ui.karaoke->active_line == nullptr && !ui.karaoke->subtitle_rows_ready, "AudioKaraoke retained dangling row after Lua selection fault");
		check(ui.subsGrid->row_borrows_ready && ui.subsGrid->GetDialogue(0) == selection.GetActiveLine(), "BaseGrid did not rebind to live replacement rows");
		GridLayout(context);
		events.emplace_back("selection-fault-retired");

		// Rebind UI borrowers with an ordinary selection transition and verify edit box sync.
		auto *last = &core.ass->Events.back();
		selection.SetSelectionAndActive({last}, last);
		auto *rebound_first = &core.ass->Events.front();
		selection.SetSelectionAndActive({rebound_first}, rebound_first);
		check(ui.subsEditBox->line == rebound_first && ui.subsEditBox->row_borrows_ready, "SubsEditBox did not rebind after recovery");
		events.emplace_back("selection-fault-recovered");

		// A structural edit away from the active line must leave pending audio timing alone.
		{
			auto const auto_commit = OPT_GET("Audio/Auto/Commit")->GetBool();
			OPT_SET("Audio/Auto/Commit")->SetBool(false);
			auto const inactive_mode = OPT_GET("Audio/Inactive Lines Display Mode")->GetInt();
			OPT_SET("Audio/Inactive Lines Display Mode")->SetInt(0);
			auto const sync = OPT_GET("Video/Subtitle Sync")->GetBool();
			OPT_SET("Video/Subtitle Sync")->SetBool(true);
			auto restore = agi::make_scope_exit([&] {
				OPT_SET("Audio/Auto/Commit")->SetBool(auto_commit);
				OPT_SET("Video/Subtitle Sync")->SetBool(sync);
				OPT_SET("Audio/Inactive Lines Display Mode")->SetInt(inactive_mode);
			});
			core.videoController->JumpToFrame(72);
			check(core.videoController->GetFrameN() == 72 && core.videoController->FrameAtTime(rebound_first->Start) != 72,
				"video seek probe not established");
			auto *timing = core.audioController->GetTimingController();
			int const original_start = rebound_first->Start;
			timing->ModifyStart(5);
			check(timing->GetActiveLineRange().begin() == original_start + 50 && rebound_first->Start == original_start, "pending timing not established");
			int active_events = 0;
			agi::signal::Connection active_conn = selection.AddActiveLineListener([&] { ++active_events; });
			(*delete_other_macro)(&context);
			check(active_events == 0, "non-active delete announced a spurious active-line change");
			check(timing->GetActiveLineRange().begin() == original_start + 50, "non-active delete discarded pending timing");
			auto *audio = WxAudioDisplay(ui.audioBox);
			check(audio != nullptr && !audio->style_ranges.empty(), "non-active delete left the waveform with no rendering ranges");
			timing->Commit();
			check(rebound_first->Start == original_start + 50, "preserved timing could not be committed");
			check(core.videoController->GetFrameN() == 72, "non-active delete moved the video");

			selection.SetSelectionAndActive({rebound_first, last}, rebound_first);
			auto const drag = timing->OnLeftClick(original_start + 50, false, true, 0, 0);
			int const last_start = last->Start;
			timing->OnMarkerDrag(drag, original_start + 150, 0);
			check(drag.size() == 4 && last->Start == last_start, "pending multi-line timing not established");
			(*replace_other)(&context);
			timing->Commit();
			check(rebound_first->Start == original_start + 150 && last->Start == last_start + 100,
				"unrelated replacement discarded pending timing on a selected line");
			selection.SetSelectionAndActive({rebound_first}, rebound_first);

			auto *karaoke = ui.karaoke;
			karaoke->SetEnabled(true);
			auto const original_text = rebound_first->Text.get();
			auto const syllables = karaoke->kara->size();
			karaoke->kara->AddSplit(0, 2);
			auto const pending = karaoke->kara->GetText();
			check(karaoke->kara->size() == syllables + 1 && pending != original_text, "pending karaoke split not established");
			(*replace_other)(&context);
			check(active_events == 0 && core.videoController->GetFrameN() == 72, "unrelated replacement moved the video");
			check(karaoke->subtitle_rows_ready && karaoke->active_line == rebound_first &&
				karaoke->kara->GetText() == pending && rebound_first->Text.get() == original_text,
				"unrelated replacement discarded or committed a pending karaoke split");
			karaoke->AcceptSplit();
			check(rebound_first->Text.get() == pending, "preserved karaoke split could not be committed");
			karaoke->SetEnabled(false);
		}
		check(selection.GetActiveLine() == rebound_first, "non-active delete changed active line");
		check(ui.subsEditBox->line == rebound_first && ui.subsEditBox->row_borrows_ready, "SubsEditBox stayed retired after non-active delete");
		check(ui.subsGrid->row_borrows_ready, "BaseGrid stayed retired after non-active delete");
		GridLayout(context);
		events.emplace_back("non-active-delete-rebound");

		// 3. Commit listener throws during Lua active-line replacement.
		AssDialogue *before_commit_fault = selection.GetActiveLine();
		{
			agi::signal::Connection fault = core.ass->AddCommitListener([](int, AssDialogue const *) { throw ObserverFailure{}; });
			bool caught = false;
			try {
				(*replace_macro)(&context);
			}
			catch (ObserverFailure const&) {
				caught = true;
			}
			check(caught, "commit fault was not delivered during Lua macro");
		}
		check(selection_is_live() && selection.GetActiveLine() != before_commit_fault, "selection not live after Lua commit fault");
		check(ui.subsEditBox->line == nullptr && !ui.subsEditBox->row_borrows_ready, "SubsEditBox retained dangling row after Lua commit fault");
		events.emplace_back("commit-fault-retired");

		// Ordinary macro run after commit fault rebinds both grid and editor cleanly.
		(*replace_macro)(&context);
		check(selection_is_live(), "selection not live after post-fault macro");
		check(ui.subsEditBox->line == selection.GetActiveLine() && ui.subsEditBox->row_borrows_ready, "SubsEditBox did not rebind on subsequent macro");
		check(ui.subsGrid->row_borrows_ready && ui.subsGrid->GetDialogue(0) == selection.GetActiveLine(), "BaseGrid did not rebind on subsequent macro");
		GridLayout(context);
		events.emplace_back("commit-fault-recovered");

		// Changing a row's class must invalidate both its old and new sections.
		auto check_replacement = [&](auto *macro, int section) {
			auto const count = core.ass->Events.size();
			auto *next = &*std::next(core.ass->Events.begin());
			int flags = 0;
			agi::signal::Connection conn = core.ass->AddCommitListener([&](int type, AssDialogue const *) { flags = type; });
			(*macro)(&context);
			conn.Disconnect();
			check((flags & AssFile::COMMIT_DIAG_ADDREM) && (flags & section), "cross-type replacement lost commit flags");
			check(core.ass->Events.size() == count - 1 && selection.GetActiveLine() == next &&
				selection.GetSelectedSet() == Selection{next}, "cross-type replacement lost the surviving selection");
			auto const& folding = core.ass->Folding();
			check(folding.DisplayRows().size() == count - 1 && ui.subsGrid->GetDisplayRows() == static_cast<int>(count - 1),
				"cross-type replacement left stale display rows");
			int row = 0;
			for (auto& line : core.ass->Events) {
				check(line.Row == row && folding.SourceToDisplay(row) == row && ui.subsGrid->GetDialogue(row) == &line,
					"cross-type replacement left stale grid pointers");
				++row;
			}
			ui.subsGrid->Refresh(false);
			ui.subsGrid->Update();
			GridLayout(context);
			core.subsController->Undo();
			check(core.ass->Events.size() == count && selection.GetActiveLine() == &core.ass->Events.front(), "replacement undo lost active row");
		};
		check_replacement(to_info, AssFile::COMMIT_SCRIPTINFO);
		check_replacement(to_style, AssFile::COMMIT_STYLES);

		// The first checkpoint must stand on its own when the second never runs.
		auto const original_count = core.ass->Events.size();
		auto const survivor_id = std::next(core.ass->Events.begin())->Id;
		{
			agi::signal::Connection fault = core.ass->AddCommitListener([] { throw ObserverFailure{}; });
			bool caught = false;
			try {
				(*checkpoints)(&context);
			}
			catch (ObserverFailure const&) {
				caught = true;
			}
			check(caught && selection_is_live(), "intermediate commit fault left a stale selection");
		}
		auto check_survivor = [&] {
			check(core.ass->Events.size() == original_count - 1 && selection_is_live() &&
				selection.GetActiveLine()->Id == survivor_id && selection.GetSelectedSet() == Selection{selection.GetActiveLine()},
				"invalid intermediate selection or document");
		};
		check_survivor();
		(*collect)(&context);
		check_survivor();
		core.subsController->Undo();
		check(core.ass->Events.size() == original_count && selection.GetActiveLine() == &core.ass->Events.front(), "fault undo lost original active line");
		(*checkpoints)(&context);
		auto check_final = [&] {
			check(selection_is_live() && selection.GetActiveLine() == &core.ass->Events.back() &&
				core.ass->Events.front().Text.get() == "second checkpoint", "final selection did not follow macro result");
		};
		check_final();
		core.subsController->Undo();
		check_survivor();
		core.subsController->Redo();
		check_final();

		auto *remaining = &core.ass->Events.front();
		selection.SetSelectionAndActive({remaining}, remaining);
		(*delete_all)(&context);
		auto check_default = [&] {
			check(core.ass->Events.size() == 1 && selection_is_live() && selection.GetSelectedSet() == Selection{&core.ass->Events.front()} &&
				ui.subsEditBox->row_borrows_ready && ui.subsEditBox->line == selection.GetActiveLine() &&
				ui.subsGrid->GetDisplayRows() == 1 && ui.subsGrid->GetDialogue(0) == selection.GetActiveLine(),
				"deleting all rows left no editable default line");
		};
		check_default();
		core.subsController->Undo();
		check_survivor();
		core.subsController->Redo();
		check_default();
		GridLayout(context);
		return events;
	}

	static json::Object GridLayout(agi::Context& context) {
		auto& grid = *context.GetUI().subsGrid;
		auto reference = GetGridColumns();
		wxClientDC dc(&grid);
		auto painter = MakeWxDcGridColumnPainter(dc);
		json::Object result;
		result["backend"] = "wx";
#ifdef AEGISUB_WITH_GRID_RASTER
		if (grid.CanUseRasterRenderer()) {
			painter = grid.renderer_slot->CreateMeasurementPainter(grid.font);
			if (!painter) throw std::runtime_error("cannot measure reference layout");
			result["backend"] = grid.renderer_slot->BackendName();
		}
#endif
		painter->SetFont(grid.font);
		WidthHelper helper;
		helper.SetPainter(painter.get());
		auto const rows = grid.ProjectRowsForWidths(grid.ProjectionColumnIdsForWidths());
		int right = grid.FoldColumnWidth();
		std::vector<wxRect> refresh;
		json::Object widths;
		for (size_t i = 0; i < reference.size(); ++i) {
			auto& column = *reference[i];
			column.SetVisible(grid.columns_visible.at(i));
			column.SetDisplayMode(grid.display_mode);
			column.UpdateWidth(&context, helper, rows);
			auto const width = grid.columns.at(i)->Width();
			if (width != column.Width())
				throw std::runtime_error(std::string(column.ProjectionColumnId()) + " width " + std::to_string(width) + " differs from full scan " + std::to_string(column.Width()));
			if (width > 0 && column.RefreshOnTextChange())
				refresh.emplace_back(right, 0, width, grid.GetClientSize().y);
			right += width;
			widths[column.ProjectionColumnId()] = width;
		}
		if (refresh != grid.text_refresh_rects) throw std::runtime_error("stale grid refresh positions");
		result["widths"] = std::move(widths);
		result["line_height"] = grid.lineHeight;
		result["scroll_range"] = grid.scrollBar->GetRange();
		result["revision"] = context.GetCore().subsController->GetDocumentRevision();
		return result;
	}

	static void CheckPlaneRows(agi::Context& context, VideoDisplay& display) {
		auto& box = dynamic_cast<VideoBox&>(*display.GetParent());
		for (bool measure : {false, true}) {
			// A detached canvas gains a column when the vertical subtools disappear.
			// Isolate the horizontal row by matching each tool's subtoolbar visibility.
			auto const baseline = measure ? "video/tool/drag" : "video/tool/cross";
			cmd::call(baseline, &context);
			auto const count = box.GetSizer()->GetItemCount();
			auto const canvas = display.GetClientSize();
			display.SetTool(std::make_unique<VisualToolMotionTrack>(&display, &context, measure));
			auto& tool = dynamic_cast<VisualToolMotionTrack&>(*display.CurrentTool());
			auto& bar = *tool.bar;
			box.ShowVisualToolRow(&bar, true);
			box.ShowVisualToolRow(tool.timeline, false);
			if (box.GetSizer()->GetItemCount() != count + 1 || display.GetClientSize() != canvas)
				throw std::runtime_error(std::string(baseline) + " -> plane: expected " + std::to_string(count + 1) + " rows at "
					+ std::to_string(canvas.x) + "x" + std::to_string(canvas.y) + ", got " + std::to_string(box.GetSizer()->GetItemCount())
					+ " at " + std::to_string(display.GetClientSize().x) + "x" + std::to_string(display.GetClientSize().y));
			if (tool.apply->IsShown() != measure) throw std::runtime_error("Unexpected perspective Apply visibility");
			if (!display.freeSize) {
				display.SetWindowZoom(1.5);
				auto const zoomed = display.GetClientSize();
				if (zoomed != wxSize(960, 720))
					throw std::runtime_error("Unexpected canvas at 150% zoom: " + std::to_string(zoomed.x) + "x" + std::to_string(zoomed.y));
				display.SetWindowZoom(1.0);
			}
			// Exercise the DPI handler with a label wider than the whole row.
			tool.redraw->SetLabel(wxString('W', bar.GetClientSize().x));
			wxDPIChangedEvent dpi(wxSize(96, 96), wxSize(144, 144));
			bar.ProcessWindowEvent(dpi);
			if (tool.redraw->IsShown() || tool.apply->IsShown() != measure)
				throw std::runtime_error("Long label displaced the primary plane action");
			cmd::call(baseline, &context);
			if (box.GetSizer()->GetItemCount() != count || display.GetClientSize() != canvas)
				throw std::runtime_error("Removing the plane row left a gap");
		}
	}

	struct DraftPanelProbe {
		agi::Context& context;
		agi::ContextCoreSession core = context.GetCore();
		AssFile& file = *core.ass;
		SubsController& history = *core.subsController;
		SelectionController& selection = *core.selectionController;
		VideoController& video = *core.videoController;
		VisualGuide const guide{.first = {.x = 100, .y = 100}, .second = {.x = 300, .y = 150}};
		// One deadline for the entire request, within the driver's 15-second budget.
		std::chrono::steady_clock::time_point const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(11);

		using DocumentState = std::pair<int64_t, std::vector<std::string>>;
		[[nodiscard]] DocumentState Document() const {
			std::vector<std::string> rows;
			for (auto const& style : file.Styles) rows.push_back(style.GetEntryData());
			for (auto const& row : file.Events) rows.push_back(row.GetEntryData());
			return {history.GetDocumentRevision(), std::move(rows)};
		}
		[[nodiscard]] auto Pixels() const {
			auto frame = core.project->VideoProvider()->GetFrameBgra(0, 0);
			if (!frame || frame->data.empty()) throw std::runtime_error("Missing panel video frame");
			return frame->data;
		}
		static wxDialog& Panel(wxString const& title) {
			for (auto *window : wxTopLevelWindows)
				if (auto *dialog = dynamic_cast<wxDialog *>(window); dialog && dialog->IsShown() && !dialog->IsBeingDeleted() && dialog->GetTitle() == title)
					return *dialog;
			throw std::runtime_error("Missing panel " + from_wx(title));
		}
		template <class T = wxControl>
		static T& Control(wxDialog& dialog, wxString const& name) {
			for (auto *child : dialog.GetChildren())
				if (auto *item = dynamic_cast<T *>(child); item && item->GetLabelText() == name) return *item;
			throw std::runtime_error("Missing panel control " + from_wx(name));
		}
		static wxTextCtrl& Input(wxDialog& dialog, wxString const& name) {
			auto& label = Control(dialog, name);
			// Match Styles creates both text boxes before their labels. Follow layout order.
			if (auto *grid = label.GetContainingSizer()) {
				for (size_t i = 1; i < grid->GetItemCount(); ++i) {
					if (grid->GetItem(i - 1)->GetWindow() != &label) continue;
					if (auto *text = dynamic_cast<wxTextCtrl *>(grid->GetItem(i)->GetWindow()); text && text->IsEditable()) return *text;
				}
			}
			throw std::runtime_error("Missing input for " + from_wx(name));
		}
		static void Click(wxWindow& child) {
			auto *box = dynamic_cast<wxCheckBox *>(&child);
			wxCommandEvent event(box ? wxEVT_CHECKBOX : wxEVT_BUTTON, child.GetId());
			event.SetEventObject(&child);
			if (box) {
				box->SetValue(!box->IsChecked());
				event.SetInt(box->IsChecked());
			}
			child.ProcessWindowEvent(event);
		}
		static void Shortcut(wxWindow& child, int key) {
			child.SetFocus();
			wxKeyEvent event(wxEVT_CHAR_HOOK);
			event.m_keyCode = key;
			event.SetControlDown(key != WXK_ESCAPE);
			event.SetEventObject(&child);
			if (!child.ProcessWindowEvent(event)) throw std::runtime_error("Panel shortcut escaped");
		}
		void Wait(wxDialog& dialog, auto done) const {
			while (!done()) {
				if (std::chrono::steady_clock::now() >= deadline) {
					auto message = "Missing preview for " + from_wx(dialog.GetTitle());
					for (auto *child : dialog.GetChildren()) {
						if (auto *label = dynamic_cast<wxStaticText *>(child)) message += " / " + from_wx(label->GetLabel());
						if (auto *text = dynamic_cast<wxTextCtrl *>(child); text && !text->IsEditable()) message += " / " + from_wx(text->GetValue());
					}
					throw std::runtime_error(message);
				}
				// Match Styles polls a native timer. Screen and glyph measurements
				// return through wxApp::QueueEvent, outside the native message pump.
				wxEventLoopBase::GetActive()->DispatchTimeout(10);
				wxTheApp->ProcessPendingEvents();
			}
		}
		void WaitForStyleMeasurement(wxDialog& dialog) const {
			Wait(dialog, [&] { return wxWindow::FindWindowByLabel(_("Measuring representative text..."), &dialog) != nullptr; });
		}

		void CheckScreenMeasurement(DocumentState const& before) const {
			// The first measurement can still finish after newer edits and Undo.
			ShowScreenTextMatch(&context, guide, true);
			auto& screen = Panel(_("Match screen text"));
			auto& position = Input(screen, wxS("\\pos"));
			auto& preview = Control(screen, _("Preview"));
			auto& apply = Control(screen, _("Apply"));
			position.SetValue(wxS("240,12"));
			position.AppendText(wxS("0"));
			Shortcut(preview, 'Z');
			if (position.GetValue() != wxS("200,125")) throw std::runtime_error("Text edit was not grouped");
			Shortcut(preview, 'Y');
			if (position.GetValue() != wxS("240,120")) throw std::runtime_error("Panel redo lost input");
			// Let the next measurement complete after the superseded one.
			ShowScreenTextMatch(&context, {.first = {.x = 200, .y = 120}, .second = {.x = 400, .y = 180}}, true);
			Wait(screen, [&] { return apply.IsEnabled(); });
			preview.SetFocus();
			if (!Control<wxCheckBox>(screen, wxS("\\fs")).IsChecked() || position.GetValue() == wxS("240,120"))
				throw std::runtime_error("Missing fitted parameters");
			if (cmd::get("edit/undo")->Validate(&context)) throw std::runtime_error("Measurement recorded a parameter edit");
			auto& hold = Control(screen, _("Hold original"));
			wxMouseEvent down(wxEVT_LEFT_DOWN), up(wxEVT_LEFT_UP);
			hold.ProcessWindowEvent(down);
			if (!video.PreviewLineText(&video, file.Events.front(), "Other tool")) throw std::runtime_error("Comparison kept ownership");
			hold.ProcessWindowEvent(up);
			Click(apply);
			if (apply.IsEnabled() || !video.OwnsSubtitlePreview(&video) || Document() != before) throw std::runtime_error("Comparison took another preview");
			video.SetSubtitlePreview(&video, nullptr);
			Click(preview);
			selection.SetSelectionAndActive({&file.Events.back()}, &file.Events.back());
			Click(apply);
			if (apply.IsEnabled() || video.OwnsSubtitlePreview(&screen) || Document() != before) throw std::runtime_error("Screen target drifted");
			screen.Close();
		}

		void CheckGlyphSelection(DocumentState const& before) const {
			selection.SetSelectionAndActive({&file.Events.front()}, &file.Events.front());
			auto start = static_cast<long>(file.Events.front().Text.get().find("Example"));
			core.textSelectionController->SetSelection(start, start + 3);
			ShowGlyphReplacement(&context);
			auto& glyph = Panel(_("Replace Selected Glyphs"));
			auto& font = Input(glyph, _("Replacement font"));
			font.SetFocus();
			auto previous = font.GetValue();
			font.SetInsertionPointEnd();
			for (auto ch : std::wstring_view(L"\u4e2d\u6587"))
				::SendMessageW(static_cast<HWND>(font.GetHandle()), WM_CHAR, ch, 1);
			if (!font.GetValue().ends_with(wxS("\u4e2d\u6587"))) throw std::runtime_error("Lost Chinese input");
			cmd::call("edit/undo", &context);
			if (font.GetValue() != previous || Document() != before) throw std::runtime_error("Panel stole native text undo");
			Control(glyph, _("Preview")).SetFocus();
			if (cmd::get("edit/undo")->Validate(&context)) throw std::runtime_error("Native undo left a no-op parameter edit");
			Click(Control(glyph, _("Match ink height")));
			Input(glyph, _("Font size")).SetValue(wxS("48"));
			auto& publish = Control(glyph, _("Apply"));
			if (!publish.IsEnabled()) throw std::runtime_error("Inline preview missing");
			core.textSelectionController->SetSelection(start, start + 1);
			Click(publish);
			if (publish.IsEnabled() || Document() != before) throw std::runtime_error("Glyph selection drifted");
			glyph.Close();
			ShowGlyphReplacement(&context);
			auto& inline_panel = Panel(_("Replace Selected Glyphs"));
			Input(inline_panel, _("Font size")).SetValue(wxS("48"));
			Click(Control(inline_panel, _("Apply")));
			if (file.Events.size() != 2 || file.Events.front().Text.get().find("\\fs48") == std::string::npos) throw std::runtime_error("Inline glyph Apply failed");
			history.Undo();
			if (Document() != before) throw std::runtime_error("Inline glyph undo failed");
		}

		void CheckCopyOnly() const {
			ShowScreenTextMatch(&context, guide, true);
			auto& stale = Panel(_("Match screen text"));
			file.Events.front().Text = R"(Complex{\b1}text)";
			file.Commit("copy-only fixture", AssFile::COMMIT_DIAG_TEXT);
			Click(Control(stale, _("Apply")));
			if (video.OwnsSubtitlePreview(&stale)) throw std::runtime_error("External edit retained preview");
			ShowScreenTextMatch(&context, guide, false);
			auto& copy = Panel(_("Match screen text"));
			auto complex = Document();
			Click(Control(copy, _("Preview")));
			Click(Control(copy, _("Apply")));
			if (!Control(copy, _("Copy tags")).IsEnabled() || Control(copy, _("Apply")).IsEnabled() || video.OwnsSubtitlePreview(&copy) || Document() != complex)
				throw std::runtime_error("Copy-only panel acquired a candidate");
			copy.Close();
			history.Undo();
		}

		void CheckStyleAxis(wxDialog& dialog, wxWindow& refresh, wxWindow& apply) const {
			WaitForStyleMeasurement(dialog);
			// Supersede the outstanding height measurement with an outline-only preview.
			wxChoice *axis_control = nullptr;
			for (auto *child : dialog.GetChildren()) {
				auto *choice = dynamic_cast<wxChoice *>(child);
				if (choice && choice->GetStringSelection() == _("Ink height")) axis_control = choice;
			}
			if (!axis_control) throw std::runtime_error("Missing style axis");
			auto& axis = *axis_control;
			axis.SetSelection(0);
			wxCommandEvent change(wxEVT_CHOICE, axis.GetId());
			change.SetEventObject(&axis);
			axis.ProcessWindowEvent(change);
			Shortcut(refresh, 'Z');
			if (axis.GetSelection() != 1) throw std::runtime_error("Lost style option history");
			Shortcut(refresh, 'Y');
			if (axis.GetSelection() != 0) throw std::runtime_error("Lost style option redo");
			Wait(dialog, [&] { return apply.IsEnabled(); });
			Shortcut(refresh, 'Z');
			if (apply.IsEnabled() || !video.OwnsSubtitlePreview(&dialog)) throw std::runtime_error("Style undo did not retain only the picture");
		}

		void CheckStyleSamples(wxDialog& dialog, wxWindow& refresh, wxWindow& apply, wxWindow& hold) const {
			auto& live = Control<wxCheckBox>(dialog, _("Live preview"));
			auto& samples = Control<wxCheckBox>(dialog, _("Compare sample glyphs"));
			auto& resample = Control(dialog, _("Sample selection"));
			auto& copy = Control(dialog, _("Copy tags"));
			auto lease = video.SubtitlePreviewLease(&dialog);
			auto check = [&](bool automatic, bool expanded) {
				if (live.IsChecked() != automatic || samples.IsChecked() != expanded || resample.IsShown() != expanded)
					throw std::runtime_error("Style panel option was not restored");
				if (!apply.IsEnabled() || !hold.IsEnabled() || !copy.IsEnabled() || video.SubtitlePreviewLease(&dialog) != lease)
					throw std::runtime_error("Display-only change discarded the current style match");
			};
			Shortcut(refresh, 'Z');
			check(true, false);
			Shortcut(refresh, 'Y');
			check(false, false);
			Click(samples);
			check(false, true);
			Shortcut(refresh, 'Z');
			check(false, false);
			Shortcut(refresh, 'Y');
			check(false, true);

			auto& target = Input(dialog, _("Target (magenta)"));
			auto old_sample = target.GetValue();
			target.SetFocus();
			target.SetValue(wxS("X|Y|Z"));
			selection.SetSelectedSet({&file.Events.front()});
			resample.SetFocus();
			Click(resample);
			auto sampled = target.GetValue();
			if (sampled == old_sample || sampled == wxS("X|Y|Z")) throw std::runtime_error("Missing fresh style samples");
			Shortcut(refresh, 'Z');
			if (samples.IsChecked() || target.GetValue() != sampled) throw std::runtime_error("Undo crossed the new sample baseline");
			Shortcut(refresh, 'Y');
			if (!samples.IsChecked() || target.GetValue() != sampled) throw std::runtime_error("Redo replaced the fresh samples");
			selection.SetSelectedSet({&file.Events.front(), &file.Events.back()});
		}

		void CheckInlinePermission(wxDialog& dialog, wxWindow& option, wxWindow& refresh) const {
			auto& grant = Control<wxCheckBox>(dialog, _("Also apply inline effects"));
			Click(grant);
			Click(option);
			Click(grant);
			Shortcut(refresh, 'Z');
			if (grant.IsChecked()) throw std::runtime_error("Undo restored inline permission");
			Click(grant);
			selection.SetSelectedSet({&file.Events.front()});
		}

		void CheckSaved(agi::fs::path const& path, wxString const& title) const {
			SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8");
			AssFile saved;
			SubtitleFormat::GetReader(path, "UTF-8")->ReadFile(&saved, path, {}, "UTF-8", {});
			if (!std::ranges::equal(file.Styles, saved.Styles) || !std::ranges::equal(file.Events, saved.Events, [](auto const& a, auto const& b) {
					return a.GetEntryData() == b.GetEntryData() && a.ExtradataIds == b.ExtradataIds;
				})) throw std::runtime_error("Panel save mismatch " + from_wx(title));
		}

		[[nodiscard]] auto CheckComparison(wxDialog& dialog, DocumentState const& before, std::vector<unsigned char> const& original) const {
			auto& hold = Control(dialog, _("Hold original"));
			auto& apply = Control(dialog, _("Apply"));
			auto preview = Pixels();
			if (preview == original) throw std::runtime_error("Invisible panel preview " + from_wx(dialog.GetTitle()));
			enum class Finish : std::uint8_t { CaptureLoss,
											   Deactivation,
											   Release };
			for (auto finish : {Finish::CaptureLoss, Finish::Deactivation, Finish::Release}) {
				wxMouseEvent down(wxEVT_LEFT_DOWN), up(wxEVT_LEFT_UP);
				hold.ProcessWindowEvent(down);
				if (!hold.HasCapture() || apply.IsEnabled() || Pixels() != original) throw std::runtime_error("Original comparison failed");
				Click(apply);
				if (finish == Finish::CaptureLoss && !::ReleaseCapture()) throw std::runtime_error("Capture loss failed");
				if (finish == Finish::Deactivation) {
					wxActivateEvent inactive(wxEVT_ACTIVATE, false);
					dialog.ProcessWindowEvent(inactive);
				}
				if (finish == Finish::Release) hold.ProcessWindowEvent(up);
				auto lease = video.SubtitlePreviewLease(&dialog);
				hold.ProcessWindowEvent(up);
				if (!lease.owner || video.SubtitlePreviewLease(&dialog) != lease || hold.HasCapture() || !apply.IsEnabled() || Pixels() != preview || Document() != before)
					throw std::runtime_error("Panel failed to restore the same preview " + from_wx(dialog.GetTitle()));
			}
			return preview;
		}

		enum class Tool : std::uint8_t { Screen,
										 Glyph,
										 Style };
		void CheckPanel(Tool tool, wxString const& title, wxString const& option_name, agi::fs::path const& path,
						DocumentState const& before, std::vector<unsigned char> const& original) const {
			bool const style = tool == Tool::Style, glyph = tool == Tool::Glyph;
			auto open = [&] {
				if (style)
					ShowMatchStyleDialog(&context);
				else if (glyph)
					ShowGlyphReplacement(&context);
				else
					ShowScreenTextMatch(&context, guide, false);
			};
			auto *first = &file.Events.front();
			selection.SetSelectionAndActive({first, &file.Events.back()}, first);
			auto start = static_cast<long>(first->Text.get().find("Example"));
			core.textSelectionController->SetSelection(start, start + 3);
			open();
			auto& dialog = Panel(title);
			auto& apply = Control(dialog, _("Apply"));
			auto& refresh = Control(dialog, _("Preview"));
			auto& hold = Control(dialog, _("Hold original"));
			auto& option = Control<wxCheckBox>(dialog, option_name);
			auto centered = wxRect(dialog.GetSize()).CentreIn(context.GetUI().frame->GetScreenRect()).GetPosition();
			if (dialog.GetPosition() != centered) throw std::runtime_error("Misplaced panel " + from_wx(title));
			dialog.Move(centered + wxPoint(12, 18));
			Shortcut(refresh, 'Z');
			if (Document() != before || cmd::get("edit/undo")->Validate(&context)) throw std::runtime_error("Empty panel history escaped");
			if (glyph && apply.IsEnabled()) throw std::runtime_error("Unchanged replacement is writable");
			Click(option);
			Shortcut(refresh, 'Z');
			if (option.IsChecked() || (tool == Tool::Screen && !Control<wxCheckBox>(dialog, wxS("\\pos")).IsChecked()))
				throw std::runtime_error("Linked panel undo failed");
			cmd::call("edit/redo", &context);
			if (!option.IsChecked() || Document() != before) throw std::runtime_error("Panel redo failed");
			if (style) CheckStyleAxis(dialog, refresh, apply);
			Wait(dialog, [&] { return apply.IsEnabled(); });
			open();
			if (&Panel(title) != &dialog || dialog.GetPosition() != centered + wxPoint(12, 18) || !option.IsChecked())
				throw std::runtime_error("Reactivation replaced draft or position");
			Click(Control<wxCheckBox>(dialog, _("Live preview")));
			if (apply.IsEnabled() != style) throw std::runtime_error("Unexpected manual preview policy");
			if (style) CheckStyleSamples(dialog, refresh, apply, hold);
			Click(option);
			if (apply.IsEnabled() || hold.IsEnabled() || video.OwnsSubtitlePreview(&dialog) != style)
				throw std::runtime_error("Previous preview retained authority");
			Click(apply);
			if (Document() != before) throw std::runtime_error("Disabled command published");
			Click(option);
			if (style) CheckInlinePermission(dialog, option, refresh);
			Click(refresh);
			Wait(dialog, [&] { return apply.IsEnabled(); });
			auto preview = CheckComparison(dialog, before, original);
			Click(apply);
			if (Document() == before || Pixels() != preview || (style && (file.Events.back().Text.get().find("\\blur3") == std::string::npos || file.Styles.front().outline_w != 6)))
				throw std::runtime_error("Applied panel differs from preview " + from_wx(title));
			CheckSaved(path, title);
			if (glyph && (file.Events.size() != 3 || !std::next(file.Events.begin())->ExtradataIds.get().empty())) throw std::runtime_error("Invalid split or copied fold marker");
			if (style) {
				if (apply.IsEnabled()) throw std::runtime_error("Repeated style Apply");
				dialog.Close();
			}
			history.Undo();
			if (Document() != before || Pixels() != original || file.Folding().Groups().size() != 1) throw std::runtime_error("Panel Apply was not one undo");
			if (glyph) core.textSelectionController->SetSelection(start, start + 3);
			open();
			auto& cancel = Panel(title);
			if (glyph) Click(Control(cancel, _("Match ink height")));
			if (style) WaitForStyleMeasurement(cancel);
			Shortcut(Control(cancel, _("Preview")), WXK_ESCAPE);
			if ((!cancel.IsBeingDeleted() && cancel.IsShown()) || video.OwnsSubtitlePreview(&cancel) || Document() != before) throw std::runtime_error("Escape retained preview");
		}

		void Run(agi::fs::path const& artifacts, bool measurements) const {
			auto initial = Document();
			file.Events.front().Text = R"({\bord6\blur3}Example)";
			SubtitleGridFolding::AddCopiedGroup(file, file.Events.front(), file.Events.back(), false);
			file.Commit("panel fixture", AssFile::COMMIT_DIAG_FULL);
			auto before = Document();
			auto original = Pixels();
			if (measurements) {
				CheckScreenMeasurement(before);
				CheckGlyphSelection(before);
				CheckCopyOnly();
			}
			else {
				CheckPanel(Tool::Screen, _("Match screen text"), wxS("\\move"), artifacts / "screen.ass", before, original);
				CheckPanel(Tool::Glyph, _("Replace Selected Glyphs"), _("Place replacement on a separate line"), artifacts / "split.ass", before, original);
				CheckPanel(Tool::Style, _("Match Styles"), _("Spacing"), artifacts / "match.ass", before, original);
			}
			history.Undo();
			if (Document() != initial) throw std::runtime_error("Panel fixture not restored");
		}
	};

	static void ClickPathButton(wxToolBar& bar, int index) {
		RECT bounds{};
		auto hwnd = bar.GetHandle();
		if (!::SendMessageW(hwnd, TB_GETRECT, bar.GetToolByPos(index)->GetId(), reinterpret_cast<LPARAM>(&bounds)))
			throw std::runtime_error("Missing native path button");
		auto point = MAKELPARAM((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
		::SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, point);
		::SendMessageW(hwnd, WM_LBUTTONUP, 0, point);
	}

	static void CheckPathModes(agi::Context& context, VideoDisplay& display) {
		using Mode = aegisub::visual_vector_clip::Mode;
		auto& bar = *display.toolBar;
		for (auto prefix : {"video/tool/vector_clip/", "typesetting/vector_drawing/", "typesetting/text_on_path/"}) {
			bool const clip = std::string_view(prefix) == "video/tool/vector_clip/";
			bool const drawing = std::string_view(prefix) == "typesetting/vector_drawing/";
			if (clip) cmd::call("video/tool/vector_clip", &context);
			else display.SetTool(std::make_unique<VisualToolPath>(&display, &context, drawing));
			auto const scope = display.CurrentTool()->GetHotkeyContext();
			if (scope != (clip ? "Visual Vector Clip" : drawing ? "Vector Drawing" : "Text on Path"))
				throw std::runtime_error("Wrong path hotkey context");
			if (bar.GetToolsCount() != (clip ? 12u : drawing ? 11u : 9u)) throw std::runtime_error("Wrong path toolbar length");
			if (clip) ClickPathButton(bar, 10); // Snapping must stay checked independently of the mode.
			auto check = [&](int index) {
				for (int i = 0; i < (drawing ? 10 : 9); ++i) {
					auto *button = bar.GetToolByPos(i);
					if (!button->IsSeparator() && !!::SendMessageW(bar.GetHandle(), TB_ISBUTTONCHECKED, button->GetId(), 0) != (i == index))
						throw std::runtime_error("Path modes are not mutually exclusive");
				}
				if (clip && !bar.GetToolState(bar.GetToolByPos(10)->GetId())) throw std::runtime_error("Lost snapping");
			};
			int pos = 0;
			auto select = [&](Mode mode, char const *suffix) {
				auto name = std::string(prefix) + suffix;
				auto *button = bar.GetToolByPos(pos);
				if (button->IsSeparator() || !button->GetNormalBitmapBundle().IsOk() || button->GetShortHelp().empty())
					throw std::runtime_error("Missing button for " + name);
				cmd::call(name, &context);
				if (!cmd::get(name)->IsActive(&context) || display.GetToolSubMode() != static_cast<int>(mode))
					throw std::runtime_error("Wrong command state for " + name);
				check(pos);
				ClickPathButton(bar, pos);
				check(pos++);
			};
			select(Mode::Drag, clip ? "drag" : "select");
			select(Mode::Line, drawing ? "pen" : "line");
			if (clip || drawing) select(Mode::Move, clip ? "move" : "shape");
			select(Mode::Bicubic, "bicubic");
			if (!clip && !bar.GetToolByPos(pos++)->IsSeparator()) throw std::runtime_error("Missing segment separator");
			select(Mode::Convert, "convert");
			select(Mode::Insert, "insert");
			if (clip) select(Mode::Remove, "remove");
			else if (!bar.GetToolByPos(pos++)->IsSeparator()) throw std::runtime_error("Missing freehand separator");
			select(Mode::Freehand, "freehand");
			select(Mode::FreehandSmooth, "freehand_smooth");
			auto *icon_size = OPT_SET("App/Toolbar Icon Size");
			auto original_size = icon_size->GetInt();
			auto old_bitmap = bar.GetToolBitmapSize();
			icon_size->SetInt(original_size == 16 ? 24 : 16);
			if (bar.GetToolBitmapSize() == old_bitmap) throw std::runtime_error("Path icon scale did not change");
			check(pos - 1);
			icon_size->SetInt(original_size);
			check(pos - 1);
			ClickPathButton(bar, 0);
			check(0);
			auto const name = std::string(prefix) + (drawing ? "pen" : "line");
			auto original = hotkey::inst->GetHotkeyMap();
			auto bindings = original;
			bindings.erase(name);
			for (auto code : {WXK_F6, WXK_F7, WXK_NONE}) {
				auto keys = bindings;
				if (code != WXK_NONE) keys.emplace(name, agi::hotkey::Combo(scope, name, hotkey::keypress_to_str(code, 0)));
				hotkey::inst->SetHotkeyMap(std::move(keys));
				auto help = bar.GetToolByPos(1)->GetShortHelp();
				if (help.Contains(wxS("F6")) != (code == WXK_F6) || help.Contains(wxS("F7")) != (code == WXK_F7))
					throw std::runtime_error("Stale path shortcut for " + name);
				wxKeyEvent event(code == WXK_F6 ? wxEVT_CHAR_HOOK : wxEVT_KEY_DOWN);
				event.m_keyCode = code == WXK_NONE ? WXK_F7 : code;
				event.SetEventObject(&display);
				if (display.ProcessWindowEvent(event) != (code != WXK_NONE)) throw std::runtime_error("Wrong path key dispatch for " + name);
				check(code == WXK_NONE ? 0 : 1);
				ClickPathButton(bar, 0);
			}
			hotkey::inst->SetHotkeyMap(std::move(original));
			if (clip) continue;

			auto& draft = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
			auto rectangle = aegisub::drawing::MakeShape({});
			draft.LoadReference({.path = rectangle});
			display.SetFocus();
			for (auto code : {WXK_DELETE, WXK_NUMPAD_DELETE}) {
				draft.selected.emplace(1, 1);
				wxKeyEvent event(code == WXK_DELETE ? wxEVT_CHAR_HOOK : wxEVT_KEY_DOWN);
				event.m_keyCode = code;
				event.SetEventObject(&display);
				if (!display.ProcessWindowEvent(event) || draft.path.commands.size() + 1 != rectangle.commands.size())
					throw std::runtime_error("Delete did not remove one path node");
				cmd::call("edit/undo", &context);
				if (!aegisub::visual_vector_clip::SamePath(rectangle, draft.path)) throw std::runtime_error("Delete escaped draft history");
			}
			display.BeginPointSelection("path-test", 1, false, [](auto const&, int, bool) {});
			wxKeyEvent escape(wxEVT_KEY_DOWN);
			escape.m_keyCode = WXK_ESCAPE;
			escape.SetEventObject(&display);
			if (!display.ProcessWindowEvent(escape) || display.point_selection || draft.ending)
				throw std::runtime_error("Escape closed the draft instead of cancelling point selection");
		}
		cmd::call("video/tool/drag", &context);
	}

	static void CheckDraftHistory(agi::Context& context, VideoDisplay& display) {
		CheckPathModes(context, display);
		auto core = context.GetCore();
		auto& history = *core.subsController;
		auto& selection = *core.selectionController;
		auto snapshot = [&] {
			return std::tuple{history.GetDocumentRevision(), history.IsModified(), history.IsUndoStackEmpty(),
				history.GetRedoDescription(), selection.GetSortedSelectionIds(), selection.GetActiveLine()->GetEntryData()};
		};
		selection.GetActiveLine()->Actor = "Draft redo probe";
		core.ass->Commit("draft redo probe", AssFile::COMMIT_DIAG_META);
		history.Undo();
		if (history.IsRedoStackEmpty()) throw std::runtime_error("Missing document redo fixture");
		auto before = snapshot();
		auto check = [&](bool undo, bool redo) {
			if (snapshot() != before || history.IsRedoStackEmpty()) throw std::runtime_error("Draft changed document history");
			if (cmd::get("edit/undo")->Validate(&context) != undo || cmd::get("edit/redo")->Validate(&context) != redo)
				throw std::runtime_error("Unexpected draft command availability");
		};
		auto key = [&](int code) {
			wxKeyEvent event(wxEVT_CHAR_HOOK);
			event.m_keyCode = code;
			event.SetControlDown(code == 'Z' || code == 'Y');
			event.SetEventObject(&display);
			if (!display.ProcessWindowEvent(event)) throw std::runtime_error("Draft shortcut escaped canvas");
		};
		enum class Finish : uint8_t { Release, Escape, FocusLoss, CaptureLoss, Switch };
		auto drag = [&](Vector2D origin, Finish finish) {
			auto start = display.CurrentTool()->FromScriptCoords(origin);
			auto send = [&](wxEventType type, int offset) {
				wxMouseEvent mouse(type);
				mouse.SetPosition({wxRound(start.X()) + offset, wxRound(start.Y()) + (dynamic_cast<VisualToolPath *>(display.CurrentTool()) ? offset : 0)});
				mouse.SetLeftDown(type != wxEVT_LEFT_UP);
				mouse.SetEventObject(&display);
				display.ProcessWindowEvent(mouse);
			};
			send(wxEVT_LEFT_DOWN, 0);
			if (!display.HasCapture()) throw std::runtime_error("Draft drag missed its handle");
			send(wxEVT_MOTION, 10);
			if (display.GetToolSubMode() >= 0) {
				auto& bar = *display.toolBar;
				int id = bar.GetToolByPos(1)->GetId();
				bar.ToggleTool(id, true);
				wxCommandEvent click(wxEVT_TOOL, id);
				click.SetEventObject(&bar);
				if (!bar.ProcessWindowEvent(click) || bar.GetToolState(id)) throw std::runtime_error("Mode changed during drag");
			}
			if (finish == Finish::Escape) key(WXK_ESCAPE);
			if (finish == Finish::FocusLoss) ::SendMessageW(display.GetHandle(), WM_KILLFOCUS, 0, 0);
			if (finish == Finish::CaptureLoss && !::ReleaseCapture()) throw std::runtime_error("Capture loss failed");
			if (finish == Finish::Switch) cmd::call("video/tool/clip", &context);
			if (finish != Finish::Release && display.HasCapture()) throw std::runtime_error("Interrupted drag kept capture");
			send(wxEVT_LEFT_UP, 20);
			if (display.HasCapture()) throw std::runtime_error("Draft drag kept capture");
		};
		for (bool drawing : {true, false}) {
			if (drawing) display.SetTool(std::make_unique<VisualToolPath>(&display, &context, true));
			else display.SetTool(std::make_unique<VisualToolMotionTrack>(&display, &context, true));
			display.SetFocus();
			check(false, false);
			key('Y');
			if (drawing) {
				auto& tool = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
				tool.corner->SetFocus();
				tool.corner->WriteText(wxS("1"));
				cmd::call("edit/undo", &context);
				if (tool.corner->GetValue() != wxS("0")) throw std::runtime_error("Inspector lost native undo");
				cmd::call("typesetting/vector_drawing/shape", &context);
			}
			Vector2D origin = drawing ? Vector2D(160, 160) : Vector2D(320, 345);
			display.SetFocus();
			drag(origin, Finish::Escape);
			check(false, false);
			drag(origin, Finish::Release);
			display.SetFocus();
			check(true, false);
			key('Z');
			check(false, true);
			key('Z');
			check(false, true);
			key(WXK_F8);
			check(true, false);
			cmd::call("edit/undo", &context);
			check(false, true);
			cmd::call("edit/redo", &context);
			check(true, false);
			if (!drawing) {
				auto& tool = dynamic_cast<VisualToolMotionTrack&>(*display.CurrentTool());
				auto& quad = tool.editor->edits.QuadEditor();
				auto valid = tool.CaptureOutline();
				if (!valid.checkpoint || !valid.target.target) throw std::runtime_error("Missing reachable checkpoint");
				auto invalid = *valid.target.target;
				invalid[0] = invalid[1];
				if (quad.ReplaceTarget(invalid) != perspective::PerspectiveQuadEditError::None)
					throw std::runtime_error("Cannot stage invalid outline");
				tool.RecordOutline(valid);
				tool.UpdatePerspectivePreview();
				auto rejected = quad.CaptureTarget();
				key(WXK_ESCAPE);
				if (!quad.MatchesTarget(valid.target)) throw std::runtime_error("Escape missed the checkpoint");
				key('Z');
				if (!quad.MatchesTarget(rejected)) throw std::runtime_error("Undo skipped the rejected outline");
				key('Y');
				tool.ResetOutline(false);
				tool.OnFileChanged();
				tool.OnCoordinateSystemsChanged();
				if (quad.HasTarget()) throw std::runtime_error("Refresh discarded Redraw");
				key('Z');
				if (!quad.MatchesTarget(valid.target)) throw std::runtime_error("Refresh lost the prior outline");
				check(true, true);
			}
		}
		cmd::call("video/tool/drag", &context);
		context.GetUI().subsEditBox->FocusEditControl();
		cmd::call("edit/redo", &context);
		if (selection.GetActiveLine()->Actor.get() != "Draft redo probe") throw std::runtime_error("Document redo was lost");
		cmd::call("edit/undo", &context);
		if (snapshot() != before) throw std::runtime_error("Document undo failed to restore the fixture");

		auto document = [&] {
			std::vector<std::string> rows;
			for (auto const& line : core.ass->Events) rows.push_back(line.GetEntryData());
			return std::tuple{rows, selection.GetSortedSelectionIds(), selection.GetActiveLine()->Id, history.IsModified()};
		};
		auto baseline = document();
		for (bool drawing : {true, false}) {
			if (drawing) {
				display.SetTool(std::make_unique<VisualToolPath>(&display, &context, true));
				auto& tool = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
				auto centered = [&](wxDialog& inspector) {
					if (inspector.GetPosition() != wxRect(inspector.GetSize()).CentreIn(context.GetUI().frame->GetScreenRect()).GetPosition())
						throw std::runtime_error("Path inspector missed the main window");
				};
				centered(*tool.panel);
				tool.LoadReference({.path = aegisub::drawing::MakeShape({})});
				tool.panel->Move(tool.panel->GetPosition() + wxPoint(12, 18));
				auto moved = tool.panel->GetScreenRect();
				tool.Focus();
				if (tool.panel->GetScreenRect() != moved) throw std::runtime_error("Drawing inspector moved on focus");
				tool.SwitchEditor(aegisub::drawing::ReferenceCopy{.path = tool.path});
				auto& text = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
				centered(*text.panel);
				text.SwitchEditor(std::nullopt);
				auto& resumed = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
				if (resumed.panel->GetScreenRect() != moved || !resumed.CanStepHistory(false)) throw std::runtime_error("Lost suspended drawing");
				resumed.Apply();
			}
			else {
				display.SetTool(std::make_unique<VisualToolMotionTrack>(&display, &context, true));
				drag(Vector2D(320, 345), Finish::Release);
				dynamic_cast<VisualToolMotionTrack&>(*display.CurrentTool()).Apply();
			}
			if (history.IsUndoStackEmpty() || !history.IsRedoStackEmpty() || document() == baseline)
				throw std::runtime_error(drawing ? "Drawing Apply failed" : "Perspective Apply failed");
			cmd::call("video/tool/drag", &context);
			context.GetUI().subsEditBox->FocusEditControl();
			cmd::call("edit/undo", &context);
			if (!history.IsUndoStackEmpty() || document() != baseline) throw std::runtime_error("Apply was not one reversible edit");
		}

		selection.GetActiveLine()->Text = R"({\clip(m 20 20 l 320 20 320 320 20 320)}Clip)";
		core.ass->Commit("vector clip fixture", AssFile::COMMIT_DIAG_TEXT);
		auto clipped = document();
		for (auto finish : {Finish::Escape, Finish::FocusLoss, Finish::CaptureLoss, Finish::Switch}) {
			cmd::call("video/tool/vector_clip", &context);
			cmd::call("video/tool/vector_clip/drag", &context);
			drag(Vector2D(20, 20), finish);
			if (document() != clipped) throw std::runtime_error("Interrupted vector clip published an edit");
		}
		cmd::call("video/tool/vector_clip", &context);
		cmd::call("video/tool/vector_clip/drag", &context);
		drag(Vector2D(20, 20), Finish::Release);
		if (document() == clipped) throw std::runtime_error("Vector clip did not commit on release");
		cmd::call("edit/undo", &context);
		if (document() != clipped) throw std::runtime_error("Vector clip drag was not one direct edit");
		for (bool apply : {false, true}) {
			ClickPathButton(*display.toolBar, 9);
			wxTheApp->ProcessPendingEvents(); // The clip hands the copy off after the toolbar event.
			auto& drawing = dynamic_cast<VisualToolPath&>(*display.CurrentTool());
			auto original = drawing.path;
			for (auto finish : {Finish::Escape, Finish::FocusLoss, Finish::CaptureLoss}) {
				drag(Vector2D(20, 20), finish);
				if (!aegisub::visual_vector_clip::SamePath(original, drawing.path) || document() != clipped)
					throw std::runtime_error("Interrupted drawing did not restore the copied clip");
			}
			drag(Vector2D(20, 20), Finish::Release);
			auto moved = drawing.path;
			if (aegisub::visual_vector_clip::SamePath(original, moved) || document() != clipped) throw std::runtime_error("Drawing drag escaped its draft");
			display.SetFocus();
			key('Z');
			if (!aegisub::visual_vector_clip::SamePath(original, drawing.path) || document() != clipped) throw std::runtime_error("Copy Undo failed");
			key('Y');
			if (!aegisub::visual_vector_clip::SamePath(moved, drawing.path) || document() != clipped) throw std::runtime_error("Copy Redo failed");
			if (apply) drawing.Apply();
			else key(WXK_ESCAPE);
			wxTheApp->ProcessPendingEvents();
			if (!cmd::get("video/tool/vector_clip/drag")->IsActive(&context)) throw std::runtime_error("Clip mode not restored");
			if (apply) {
				if (document() == clipped) throw std::runtime_error("Copied drawing Apply failed");
				cmd::call("edit/undo", &context);
			}
			if (document() != clipped) throw std::runtime_error("Copied drawing left document edits");
		}
		cmd::call("edit/undo", &context);
		if (document() != baseline) throw std::runtime_error("Vector clip fixture was not restored");
	}

	static void CheckActorRescan(agi::Context& context) {
		auto& ass = *context.GetCore().ass;
		auto& row = ass.Events.front();
		auto const previous = row.Actor;
		row.Actor = "WWWWWWWWWWWWWWWWWWWW";
		ass.Commit("unique maximum", AssFile::COMMIT_DIAG_META, -1, &row);
		row.Actor = previous;
		ass.Commit("rescan maximum", AssFile::COMMIT_DIAG_META, -1, &row);
		GridLayout(context);
	}

	static void CaptureGrid(BaseGrid& grid, agi::fs::path const& path) {
		grid.Update();
		wxClientDC source(&grid);
		auto size = grid.GetClientSize();
		size.x -= grid.scrollBar->GetSize().x;
		size.y = std::min(size.y, 5 * grid.lineHeight);
		wxBitmap image(size, 24);
		{
			wxMemoryDC target(image);
			if (!target.Blit(wxPoint(), size, &source, wxPoint())) throw std::runtime_error("cannot read grid surface");
		}
		if (!image.SaveFile(to_wx(agi::fs::PathToString(path)), wxBITMAP_TYPE_BMP)) throw std::runtime_error("cannot save grid surface");
	}

	static json::Object CheckAppearance(agi::Context& context, FrameMain& frame, int index, bool stress) {
		using namespace aegisub::theme;
		constexpr std::array modes{"system", "light", "dark"};
		if (index < 0 || std::cmp_greater_equal(index, modes.size())) throw std::runtime_error("Invalid appearance index");
		auto core = context.GetCore();
		auto& selection = *core.selectionController;
		auto& history = *core.subsController;
		auto *line = selection.GetActiveLine();
		auto *box = context.GetUI().subsEditBox;
		if (!line || !box) throw std::runtime_error("Missing editor fixture");
		if (stress) {
			line->Text = "Recorded change";
			core.ass->Commit("appearance probe", AssFile::COMMIT_DIAG_TEXT);
#ifdef WITH_WXSTC
			if (box->use_stc) box->edit_ctrl_stc->SetTextTo("Pending text");
			else
#endif
				box->edit_ctrl_tc->ChangeValue(wxS("Pending text"));
			box->FocusEditControl();
			core.textSelectionController->SetSelection(1, 5);
			if (box->GetEditControlSelectedText() != "endi" || history.IsUndoStackEmpty() || line->Text.get() != "Recorded change")
				throw std::runtime_error("Missing pending editor state");
		}
		auto snapshot = [&] {
			return std::tuple{history.GetDocumentRevision(), history.GetDocumentGeneration(), history.IsModified(), history.IsUndoStackEmpty(),
				history.GetUndoDescription(), history.IsRedoStackEmpty(), history.GetRedoDescription(), selection.GetActiveLine(), selection.GetSelectedSet(),
				selection.GetActiveLine()->Text.get(), box->GetEditControlSelectedText(), core.textSelectionController->GetSelectionStart(), core.textSelectionController->GetSelectionEnd()};
		};
		auto before = snapshot();
		auto& service = Themes();
		auto undo = agi::make_scope_exit([&] { if (stress) history.Undo(); });
		auto apply = [&](int mode) {
			auto revision = service.Current().revision;
			OPT_SET("App/Appearance")->SetString(modes.at(mode));
			if (service.Current().revision > revision + 1 || snapshot() != before) throw std::runtime_error("Theme change modified editing state or published twice");
			if (mode && !service.Current().high_contrast && (service.Current().tone == ThemeTone::Dark) != (mode == 2))
				throw std::runtime_error("Requested appearance did not take effect");
		};
		if (stress) {
			apply(1);
			{
				Preferences prefs(&frame);
				wxTreebook *book = nullptr;
				for (auto *child : prefs.GetChildren())
					if (auto *tree = dynamic_cast<wxTreebook *>(child)) book = tree;
				if (!book) throw std::runtime_error("Missing preference pages");
				wxPropertyGrid *appearance = nullptr;
				for (size_t i = 0; !appearance && i < book->GetPageCount(); ++i) {
					book->SetSelection(i);
					for (auto *child : book->GetCurrentPage()->GetChildren()) {
						auto *grid = dynamic_cast<wxPropertyGrid *>(child);
						if (grid && grid->GetPropertyByName(wxS("App/Appearance"))) appearance = grid;
					}
				}
				if (!appearance || !appearance->ChangePropertyValue(wxS("App/Appearance"), wxVariant(2L)) || OPT_GET("App/Appearance")->GetString() != "light")
					throw std::runtime_error("Appearance preference missing or applied before Apply");
				auto revision = service.Current().revision;
				wxCommandEvent commit(wxEVT_BUTTON, wxID_APPLY);
				prefs.ProcessWindowEvent(commit);
				if (OPT_GET("App/Appearance")->GetString() != "dark" || snapshot() != before ||
					(!service.Current().high_contrast && (service.Current().tone != ThemeTone::Dark || service.Current().revision != revision + 1)))
					throw std::runtime_error("Appearance Apply did not switch cleanly");
			}
			for (int round = 0; round < 5; ++round) {
				apply(1);
				auto prefs = std::make_unique<Preferences>(&frame);
				auto close = service.Subscribe([&] { prefs.reset(); });
				apply(2);
				if (prefs) throw std::runtime_error("Missing close during theme publication");
				apply(0);
				apply(1);
			}
		}
		else apply(index);
		json::Object result;
		result["theme_name"] = service.Current().name;
		result["editor_background"] = service.Current().editor.bg.GetHexFormatted();
		result["icon_foreground"] = service.Current().icons.foreground.GetHexFormatted();
		result["dark"] = service.Current().tone == ThemeTone::Dark;
		result["high_contrast"] = service.Current().high_contrast;
		result["revision"] = static_cast<int64_t>(service.Current().revision);
		return result;
	}

	static void CheckSchemeDraft(FrameMain& frame, bool persist) {
		constexpr auto light = "Colour/Subtitle/Background";
		constexpr auto dark = "Colour/Dark/Subtitle/Background";
		auto const original_light = OPT_GET(light)->GetColor();
		auto const original_dark = OPT_GET(dark)->GetColor();
		auto const original_page = OPT_GET("Tool/Preferences/Page")->GetInt();
		auto dir = config::path->Decode("?user/themes");
		auto dark_file = dir / "Dark.json";
		if (std::filesystem::exists(dark_file) || std::filesystem::exists(dir / "Light.json"))
			throw std::runtime_error("Draft probe requires a fresh profile");
		auto const& keys = aegisub::theme::ColorSchemeKeyTable().paired;
		auto const& background = *std::ranges::find(keys, light, &aegisub::theme::SchemeKey::light);
		auto read_dark = [&](auto& files) {
			return files.Select("Dark", aegisub::theme::ThemeTone::Dark).Get(*config::opt, background);
		};
		auto restore = agi::make_scope_exit([&] {
			if (persist) return;
			std::filesystem::remove(dark_file);
			aegisub::theme::Themes().ReloadFiles();
			OPT_SET(light)->SetColor(original_light);
			OPT_SET("Tool/Preferences/Page")->SetInt(original_page);
			config::opt->Flush();
		});
		enum class DraftAction : std::uint8_t { CancelCopy,
												ApplyReset,
												ApplyInactive };
		for (auto action : {DraftAction::CancelCopy, DraftAction::ApplyReset, DraftAction::ApplyInactive}) {
			Preferences prefs(&frame);
			wxTreebook *book = nullptr;
			for (auto *child : prefs.GetChildren())
				if (auto *tree = dynamic_cast<wxTreebook *>(child)) book = tree;
			if (!book) throw std::runtime_error("Preferences book unavailable");
			for (size_t i = 0; i < book->GetPageCount(); ++i) {
				book->SetSelection(i); // Pages build their controls on first selection.
				bool found = false;
				for (auto *child : book->GetPage(i)->GetChildren())
					if (auto *pg = dynamic_cast<wxPropertyGrid *>(child); pg && pg->GetPropertyByName(to_wx(light))) found = true;
				if (found) break;
			}
			wxChoice *choice = nullptr, *source = nullptr;
			wxPropertyGrid *grid = nullptr;
			std::vector<wxButton *> buttons;
			for (auto *child : book->GetCurrentPage()->GetChildren()) {
				if (auto *schemes = dynamic_cast<wxChoice *>(child)) {
					if (schemes->GetName() == _("Edit color scheme")) choice = schemes;
					else source = schemes;
				}
				if (auto *properties = dynamic_cast<wxPropertyGrid *>(child)) grid = properties;
				if (auto *button = dynamic_cast<wxButton *>(child)) buttons.push_back(button);
			}
			if (!choice || !source || !grid || buttons.size() != 3) throw std::runtime_error("Missing color scheme controls");
			source->SetSelection(0);
			auto select = [&](int index) {
				choice->SetSelection(index);
				wxCommandEvent event(wxEVT_CHOICE, choice->GetId());
				choice->ProcessWindowEvent(event);
			};
			auto edit = [&](wxColour const& colour) {
				wxVariant value;
				value << colour;
				if (!grid->ChangePropertyValue(to_wx(light), value)) throw std::runtime_error("Colour edit rejected");
			};
			auto const& current = aegisub::theme::Themes().Current();
			auto const revision = current.revision;
			wxCommandEvent commit(wxEVT_BUTTON, wxID_APPLY);
			if (action == DraftAction::ApplyInactive) {
				bool const edit_dark = current.tone == aegisub::theme::ThemeTone::Light;
				select(edit_dark ? 1 : 0);
				edit(wxColour(71, 23, 89));
				prefs.ProcessWindowEvent(commit);
				aegisub::theme::ThemeFiles saved_files(dir);
				if (current.revision != revision || (edit_dark ? read_dark(saved_files) : OPT_GET(light)->GetColor()) != agi::Color(71, 23, 89))
					throw std::runtime_error("Inactive scheme edit lost or triggered a theme refresh");
				continue;
			}
			bool const apply = action == DraftAction::ApplyReset;
			if (persist) {
				prefs.SetOption(std::make_unique<agi::OptionValueColor>("Colour/Visual Tools/Lines Primary", agi::Color(23, 45, 67)));
				prefs.SetOption(std::make_unique<agi::OptionValueBool>("Colour/Subtitle/Syntax/Bold/Normal", !OPT_GET("Colour/Subtitle/Syntax/Bold/Normal")->GetBool()));
			}
			select(0);
			edit(wxColour(12, 34, 56));
			select(1);
			auto *button = buttons[apply ? 0 : 1];
			wxCommandEvent click(wxEVT_BUTTON, button->GetId());
			button->ProcessWindowEvent(click);
			if (!apply && read_dark(*prefs.theme_files) != agi::Color(12, 34, 56)) throw std::runtime_error("Copy ignored staged light color");
			edit(wxColour(65, 43, 21));
			if (OPT_GET(light)->GetColor() != original_light || OPT_GET(dark)->GetColor() != original_dark)
				throw std::runtime_error("Draft escaped preferences");
			if (apply) {
				prefs.ProcessWindowEvent(commit);
				if (!current.high_contrast && current.revision != revision + 1)
					throw std::runtime_error("Applying a color draft did not publish exactly once");
				aegisub::theme::ThemeFiles saved_files(dir);
				if (OPT_GET(dark)->GetColor() != original_dark || read_dark(saved_files) != agi::Color(65, 43, 21) || OPT_GET(light)->GetColor() != agi::Color(12, 34, 56))
					throw std::runtime_error("Apply lost edits after reset");
			}
		}
	}

	static json::Object GridTheme(agi::Context& context, agi::fs::path const& artifacts) {
		using namespace aegisub::theme;
		auto& service = Themes();
		auto& grid = *context.GetUI().subsGrid;
		auto const& theme = service.Current();
		bool const dark = theme.tone == ThemeTone::Dark;
		auto *light = OPT_SET("Colour/Subtitle Grid/Background/Background");
		auto *night = OPT_SET("Colour/Dark/Subtitle Grid/Background/Background");
		auto *active = dark ? night : light;
		auto *inactive = dark ? light : night;
		auto const initial = active->GetColor();
		auto const other = inactive->GetColor();
		auto *editor = OPT_SET(dark ? "Colour/Subtitle/Background" : "Colour/Dark/Subtitle/Background");
		auto const previous_editor = editor->GetColor();
		auto restore = agi::make_scope_exit([&] {
			editor->SetColor(previous_editor);
			inactive->SetColor(other);
			active->SetColor(initial);
		});
		auto const revision = theme.revision;
		auto const grid_revision = grid.grid_revision;
		RefreshCounts counts;
		refresh_probe = &counts;
		auto disconnect_probe = agi::make_scope_exit([] { refresh_probe = nullptr; });
		auto *audio = WxAudioDisplay(context.GetUI().audioBox);
		auto const serial = audio ? audio->analysis_serial : 0;
		inactive->SetColor(agi::Color(19, 87, 105));
		editor->SetColor(agi::Color(38, 81, 124));
		if (counts != RefreshCounts{} || (audio && serial != audio->analysis_serial))
			throw std::runtime_error("Inactive scheme rebuilt grid, STC, toolbar or audio resources");
		if (theme.revision != revision || grid.grid_revision != grid_revision)
			throw std::runtime_error("Inactive colour scheme invalidated the grid");
		auto const original = grid.row_colors.Default.GetColour();
		CaptureGrid(grid, artifacts / "theme-before.bmp");
		agi::Color changed(255 - initial.r, 255 - initial.g, 255 - initial.b);
		active->SetColor(changed);
		if (grid.row_colors.Default.GetColour() != (theme.high_contrast ? original : to_wx(changed)))
			throw std::runtime_error("Grid did not follow the effective theme");
		CaptureGrid(grid, artifacts / "theme-after.bmp");
		json::Object reply;
		reply["dark"] = dark;
		reply["high_contrast"] = theme.high_contrast;
		reply["revision_delta"] = static_cast<int64_t>(theme.revision - revision);
		reply["grid_delta"] = static_cast<int64_t>(grid.grid_revision - grid_revision);
		reply["layout"] = GridLayout(context);
		return reply;
	}

	static json::Object AudioThemeBenchmark(agi::Context& context) {
		auto *audio = WxAudioDisplay(context.GetUI().audioBox);
		if (!audio || !audio->IsShownOnScreen() || audio->pixel_audio_width < audio->GetClientSize().x + 400)
			throw std::runtime_error("audio viewport missing or too short");
		json::Object result;
		result["width"] = audio->GetClientSize().x;
		result["height"] = audio->GetClientSize().y;
		result["ms_per_pixel"] = audio->ms_per_pixel;
		result["spectrum"] = audio->request.spectrum;
		for (bool play : {false, true}) {
			json::Array samples;
			for (int i = 0; i < 144; ++i) {
				auto start = std::chrono::steady_clock::now();
				if (play)
					audio->OnPlaybackPosition(audio->TimeFromRelativeX(100 + i));
				else
					audio->ScrollPixelToLeft(100 + (i % 2) * 120);
				for (;;) {
					audio->DrainAnalysis();
					audio->Update();
					if (audio->scroll_left == audio->scroll_target && !audio->audio_renderer->HasPendingBitmaps() && !GetUpdateRect(static_cast<HWND>(audio->GetHandle()), nullptr, FALSE)) break;
					if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) throw std::runtime_error("paint did not finish");
				}
				GdiFlush();
				if (i >= 16) samples.emplace_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
			}
			result[play ? "cursor" : "scroll"] = std::move(samples);
		}
		return result;
	}

	static json::Array TimecodeChanges(agi::Context& context, agi::fs::path const& artifacts) {
		auto core = context.GetCore();
		auto& grid = *context.GetUI().subsGrid;
		json::Array states;
		auto change = [&](int fps, std::string const& name, bool edit_other = false) {
			grid.Update();
			core.project->LoadTimecodes(artifacts / (std::to_string(fps) + ".txt"));
			if (states.empty()) context.GetUI().subsEditBox->ApplyTimeDisplayMode(SubtitleTimeDisplayMode::Frame);
			if (edit_other) {
				auto& other = *std::next(core.ass->Events.begin());
				other.Actor = "B";
				core.ass->Commit("other row", AssFile::COMMIT_DIAG_META, -1, &other);
			}
			CaptureGrid(grid, artifacts / (name + ".bmp"));
			auto layout = GridLayout(context);
			layout["start"] = core.videoController->FrameAtTime(core.ass->Events.front().Start, agi::vfr::START);
			states.emplace_back(std::move(layout));
			grid.Refresh(false);
			CaptureGrid(grid, artifacts / (name + "-full.bmp"));
		};
		change(24, "initial");
		change(25, "same-width");
		change(24, "reset");
		change(25, "other-row", true);
		change(100, "wider");
		core.project->CloseTimecodes();
		if (grid.display_mode == SubtitleTimeDisplayMode::Frame) throw std::runtime_error("frame mode survived closing timecodes");
		states.emplace_back(GridLayout(context));
		OPT_SET("Subtitle/Grid/Font Size")->SetInt(grid.font.GetPointSize() + 5);
		CheckActorRescan(context);
		// Exercise the DPI event path without changing the desktop's scale.
		wxDPIChangedEvent dpi(wxSize(96, 96), wxSize(144, 144));
		grid.GetEventHandler()->ProcessEvent(dpi);
		CheckActorRescan(context);
		return states;
	}

	static json::Object GridFallback(agi::Context& context, agi::fs::path const& artifacts, bool measurement) {
		auto& grid = *context.GetUI().subsGrid;
		auto& ass = *context.GetCore().ass;
		if (ass.Events.size() < 2) throw std::runtime_error("fallback fixture needs two rows");
		auto& first = ass.Events.front();
		first.Actor = "WWWWWWWW";
		std::next(ass.Events.begin())->Actor = first.Actor;
		ass.Commit("tied actors", AssFile::COMMIT_DIAG_META);
		grid.Update();
		json::Object result;
		result["initial"] = GridLayout(context);
#ifdef AEGISUB_WITH_GRID_RASTER
		if (measurement) {
			// Inject the factory failure at the slot boundary, then take the normal META path.
			auto const generation = grid.renderer_slot->Generation();
			grid.renderer_slot->FallbackToWx("measurement probe");
			grid.renderer_slot->FallbackToWx("duplicate failure");
			if (grid.renderer_slot->Generation() != generation + 1) throw std::runtime_error("expected one backend change");
			ass.Commit("measurement probe", AssFile::COMMIT_DIAG_META, -1, &first);
			result["measured"] = GridLayout(context);
		}
#else
		if (measurement) throw std::runtime_error("requires a raster grid");
#endif
		OPT_SET("Colour/Subtitle Grid/Standard")->SetColor(agi::Color(20, 20, 20, 128));
		grid.Update();
		// Expose a small area before any queued full refresh can run.
		grid.RefreshRect(wxRect(1, 1, 10, 10), false);
		CaptureGrid(grid, artifacts / "first-wx.bmp");
		result["first"] = GridLayout(context);
		first.Actor = "i";
		ass.Commit("shorten tie", AssFile::COMMIT_DIAG_META, -1, &first);
		CaptureGrid(grid, artifacts / "shorter.bmp");
		result["shorter"] = GridLayout(context);
		CheckActorRescan(context);
		return result;
	}

	static void ProbeAssertionChannel() {
		wxFAIL_MSG(wxS("AEGISUB_WX_BOUNDARY_ASSERTION_PROBE"));
	}

	public:
	GuiTestWxBoundary(GuiTestWxBoundary const&) = delete;
	GuiTestWxBoundary& operator=(GuiTestWxBoundary const&) = delete;

	static bool RecordAssertion(wxString const& file, int line, wxString const& function, wxString const& condition, wxString const& message) {
		if (!active)
			return false;
		json::Object assertion;
		active->TagEvent(assertion);
		assertion["file"] = from_wx(wxFileName(file).GetFullName());
		assertion["line"] = line;
		assertion["function"] = from_wx(function);
		assertion["condition"] = from_wx(condition);
		assertion["message"] = from_wx(message);
		active->assertions.emplace_back(std::move(assertion));
		return true;
	}

	static void Install(FrameMain& frame, agi::Context& context, agi::fs::path const& artifacts, WxBoundaryPublisher const& publish) {
		auto target = MakeWxBoundaryTarget([&context] { return context.GetUI().videoDisplay; });
		frame.Bind(wxEVT_MENU, [&context, target, publish, sequence = 0](wxCommandEvent&) mutable {
			json::Object state;
			try { state = State(context, *target()); }
			catch (agi::Exception const& error) { state["error"] = error.GetMessage(); }
			catch (std::exception const& error) { state["error"] = error.what(); }
			state["sequence"] = ++sequence;
			publish("visual-state-" + std::to_string(sequence) + ".json", std::move(state)); }, 0x7FFD);
		frame.Bind(wxEVT_MENU, [&frame, &context, artifacts, target, publish, sequence = 0, saved_position = std::optional<wxPoint>{}](wxCommandEvent&) mutable {
			json::Object reply;
			auto const current = ++sequence;
			reply["sequence"] = current;
			reply["status"] = "failed";
			reply["assertion_channel_before"] = AssertionChannelState();
			try {
				if (!frame.GetMenuBar() || frame.GetMenuBar()->FindItem(0x7FF6) || frame.FindWindow(0x7FF6))
					throw std::runtime_error("wx boundary command collides with a real control");
				auto stream = agi::io::Open(artifacts / "wx-boundary-request.json");
				json::UnknownElement parsed;
				json::Reader::Read(parsed, *stream);
				auto const& request = static_cast<json::Object const&>(parsed);
				auto integer = [&request](char const* name) { return static_cast<int64_t>(static_cast<json::Integer const&>(request.at(name))); };
				auto boolean = [&request](char const* name) { return static_cast<bool>(static_cast<json::Boolean const&>(request.at(name))); };
				auto const token = static_cast<json::String const&>(request.at("token"));
				auto const kind = static_cast<json::String const&>(request.at("kind"));
				bool const visual = kind != "document-switch" && kind != "lua-macro-fault" && !kind.starts_with("grid-");
				auto *display = visual ? target() : nullptr;
				auto const identity = visual ? display->GetHandle() : frame.GetHandle();
				auto const x = integer("x"), y = integer("y");
				if (integer("sequence") != current || token.empty() || integer("canvas_identity") != reinterpret_cast<int64_t>(identity) || x < -32768 || x > 32767 || y < -32768 || y > 32767)
					throw std::runtime_error("wx boundary request identity or coordinates are invalid");
				reply["token"] = token;
				reply["kind"] = kind;
				reply["canvas_identity"] = integer("canvas_identity");
				if (!startup_assertion_handler || CurrentAssertionHandler() != startup_assertion_handler)
					throw std::runtime_error("wx boundary dispatch requires the enabled startup assertion channel");
				if (kind == "document-switch")
					reply["events"] = DocumentSwitch(context, artifacts);
				else if (kind == "lua-macro-fault")
					reply["events"] = LuaMacroFault(context, artifacts);
				else if (kind == "grid-media-snapshot") {
					auto *video = context.GetUI().videoDisplay;
					if (!video || !context.GetCore().project->VideoProvider()) throw std::runtime_error("Video is not loaded");
					for (bool raw : {true, false}) {
						auto image = video->GetFrameImage(raw);
						auto path = artifacts / (raw ? "raw.png" : "subtitled.png");
						if (!image.IsOk() || !image.SaveFile(path.wstring(), wxBITMAP_TYPE_PNG)) throw std::runtime_error("Cannot capture video image");
					}
					cmd::call("video/tool/drag", &context);
				}
				else if (kind == "grid-viewport") {
					auto *video = context.GetUI().videoDisplay;
					if (!video) throw std::runtime_error("Missing video display");
					auto capture = video->CaptureRenderedViewport();
					if (!capture.current || !capture.swapped || !capture.image.IsOk()) throw std::runtime_error("Unavailable viewport: " + capture.error);
					if (!capture.image.SaveFile((artifacts / "viewport.png").wstring(), wxBITMAP_TYPE_PNG)) throw std::runtime_error("Cannot save viewport");
				}
				else if (kind == "grid-karaoke-play") {
					auto *karaoke = context.GetUI().karaoke;
					if (!karaoke) throw std::runtime_error("Missing karaoke control");
					karaoke->SetEnabled(true);
					cmd::call("audio/play/line", &context);
				}
				else if (kind == "grid-playback-state") {
					auto& controller = *context.GetCore().audioController;
					reply["playing"] = controller.IsPlaying();
					if (controller.IsPlaying()) reply["position"] = controller.GetPlaybackPosition();
				}
#ifdef WITH_WXSTC
				else if (kind == "grid-lua-editor") {
					auto *workspace = frame.GetLuaWorkspace();
					if (!workspace->OpenFile(artifacts / "theme.lua")) throw std::runtime_error("Cannot open Lua fixture");
					if (x) {
						auto *source = dynamic_cast<wxStyledTextCtrl *>(wxWindow::FindWindowByName(wxS("Lua source"), workspace));
						if (!source || source->GetLineCount() < 4) throw std::runtime_error("Missing Lua editor fixture");
						source->MarkerAdd(1, 1);
						source->MarkerAdd(2, 2);
						source->SetIndicatorCurrent(8);
						source->IndicatorFillRange(source->PositionFromLine(2) + 4, 6);
						source->GotoLine(3);
						source->AutoCompShow(0, wxS("greet print"));
					}
				}
#endif
				else if (kind == "grid-appearance")
					reply["appearance"] = CheckAppearance(context, frame, static_cast<int>(x), y != 0);
				else if (kind == "grid-scheme-draft")
					CheckSchemeDraft(frame, x == 1);
				else if (kind == "grid-theme")
					reply["theme"] = GridTheme(context, artifacts);
				else if (kind == "grid-audio-benchmark")
					reply["audio"] = AudioThemeBenchmark(context);
				else if (kind == "grid-fallback" || kind == "grid-measurement")
					reply["fallback"] = GridFallback(context, artifacts, kind == "grid-measurement");
#ifdef AEGISUB_WITH_GRID_RASTER
				else if (kind == "grid-paint") {
					auto& grid = *context.GetUI().subsGrid;
					if (!grid.CanUseRasterRenderer()) throw std::runtime_error("paint probe requires a raster grid");
					grid.Update();
					grid.RefreshRect(wxRect(1, 1, 10, 10), false);
					grid.Update();
					grid.Refresh(false);
					grid.Update();
				}
#endif
				else if (kind == "grid-timecodes")
					reply["states"] = TimecodeChanges(context, artifacts);
				else if (kind == "grid-layout" || kind == "grid-edit-other") {
					if (kind == "grid-edit-other") {
						auto& ass = *context.GetCore().ass;
						if (ass.Events.size() < 2) throw std::runtime_error("missing second row");
						auto& other = *std::next(ass.Events.begin());
						other.Actor = "B";
						ass.Commit("other row", AssFile::COMMIT_DIAG_META, -1, &other);
					}
					reply["layout"] = GridLayout(context);
				}
				else {
					if (!display) throw std::runtime_error("unknown grid request");
					reply["before"] = State(context, *display);
					GuiTestWxBoundary observer(context, *display, reply);
					if (kind == "assertion-channel-probe")
						ProbeAssertionChannel();
					else if (kind == "release-capture" || kind == "native-capture-loss") {
						if (!display->HasCapture() || !display->IsVisualToolInteracting())
							throw std::runtime_error("capture transition requires an active captured interaction");
						if (kind == "release-capture")
							display->ReleaseMouse();
						else if (!::ReleaseCapture())
							throw std::runtime_error("native capture release failed");
					}
					else if (kind == "native-boundary-transaction" || kind == "native-idle-boundary-transaction") {
						observer.NativeTransaction(frame, saved_position, static_cast<int>(x), static_cast<int>(y), kind == "native-idle-boundary-transaction");
					}
					else if (kind == "native-restore") {
						if (display->HasCapture() || display->IsVisualToolInteracting() || !saved_position)
							throw std::runtime_error("native fixture restore requires idle state and a saved frame position");
						frame.Move(*saved_position);
						saved_position.reset();
					}
					else if (kind == "plane-rows") CheckPlaneRows(context, *display);
					else if (kind == "draft-history") {
						CheckDraftHistory(context, *display);
						cmd::call("video/tool/drag", &context);
					}
					else if (kind == "draft-panels" || kind == "draft-measurements")
						DraftPanelProbe{.context = context}.Run(artifacts, kind == "draft-measurements");
					else if (kind == "plane-history") {
						auto& tool = dynamic_cast<VisualToolMotionTrack&>(*display->CurrentTool());
						tool.timeline->SetFocus();
						if (!tool.timeline->HasFocus()) throw std::runtime_error("Timeline missing focus for repair undo");
						cmd::call("edit/undo", &context);
						if (!tool.CanRun(PlaneAction::Undo)) throw std::runtime_error("Undo did not restore the repair");
						cmd::call("edit/redo", &context);
						if (tool.CanRun(PlaneAction::Undo)) throw std::runtime_error("Redo left a consumed repair");
					}
					else if (kind == "plane-delete") {
						if (!display->HasFocus() || !dynamic_cast<VisualToolMotionTrack *>(display->CurrentTool()))
							throw std::runtime_error("Delete requires the focused plane canvas");
						// Posted WM_KEYDOWN bypasses wxMSW's keyboard hook. Queue the hook event
						// so the driver can respond if the tool opens a confirmation dialog.
						wxKeyEvent shortcut(wxEVT_CHAR_HOOK);
						shortcut.m_keyCode = WXK_DELETE;
						shortcut.SetEventObject(display);
						wxPostEvent(display, shortcut);
					}
					else if (kind == "plane-timeline-keys") {
						auto *tool = dynamic_cast<VisualToolMotionTrack *>(display->tool.get());
						if (!tool || !tool->interval) throw std::runtime_error("Expected a selected repair range");
						display->SetFocus();
						wxKeyEvent shortcut(wxEVT_CHAR_HOOK);
						shortcut.m_keyCode = WXK_F9;
						shortcut.SetEventObject(display);
						display->ProcessWindowEvent(shortcut);
						if (!tool->timeline->HasFocus()) throw std::runtime_error("Plane shortcut did not focus the timeline");
						if (tool->FocusedDraftHistory() != tool) throw std::runtime_error("Timeline did not claim draft history");
						auto const original = *tool->interval;
						auto adjust = [&](int key, bool shift, int first, int last) {
							wxKeyEvent event(wxEVT_KEY_DOWN);
							event.m_keyCode = key;
							event.SetShiftDown(shift);
							event.SetEventObject(tool->timeline);
							tool->timeline->ProcessWindowEvent(event);
							if (!tool->interval || tool->interval->first != first || tool->interval->last != last)
								throw std::runtime_error("Timeline keys changed the wrong endpoint");
						};
						adjust(WXK_RIGHT, false, original.first + 1, original.last);
						adjust(WXK_LEFT, true, original.first + 1, original.last - 1);
						adjust(WXK_LEFT, false, original.first, original.last - 1);
						adjust(WXK_RIGHT, true, original.first, original.last);
					}
					else if (kind == "motion-analysis-timecodes") {
						CheckUnavailableLease(context);
						PlaneEditingSession editor(&context);
						auto core = context.GetCore();
						bool interrupted = false;
						agi::signal::Connection change = editor.changed.Connect([&] {
							if (!editor.analyze_running_ || interrupted) return;
							interrupted = true;
							core.project->LoadTimecodes(artifacts / "25fps.txt");
							if (!editor.pending_session_clear_) throw std::runtime_error("First analysis ignored new timecodes");
							core.project->CloseTimecodes();
						});
						editor.Analyze();
						if (!interrupted || editor.session || editor.plan || editor.analyze_running_ || editor.pending_session_clear_)
							throw std::runtime_error("Invalidated analysis survived timecode restoration");
						change.Disconnect();

						// The completion notification may itself start work on a new timeline.
						bool finished = false;
						bool reset = false;
						agi::signal::Connection binding = editor.binding_reset.Connect([&](PlaneEditingSession::BindingReset reason) {
							reset = reason == PlaneEditingSession::BindingReset::SourceChanged;
						});
						agi::signal::Connection complete = editor.changed.Connect([&] {
							if (editor.analyze_running_ || finished) return;
							finished = true;
							core.project->LoadTimecodes(artifacts / "25fps.txt");
							core.project->CloseTimecodes();
						});
						editor.Analyze();
						if (!finished || !reset || editor.session || editor.plan || editor.pending_session_clear_)
							throw std::runtime_error("Completed analysis survived a changed timeline");
					}
					else if (kind == "static-apply-early" || kind == "static-apply-late") {
						reply["static_apply"] = StaticApplyFault(context, kind == "static-apply-late");
					}
					else if (kind == "motion-apply-load-rebind") {
						context.GetCore().project->LoadSubtitles(artifacts / "rebind.ass", "UTF-8", false);
						reply["motion_apply"] = MotionBorrowState(context, *display);
					}
					else if (kind == "motion-apply-retired-style") {
						if (context.GetUI().subsGrid->row_borrows_ready)
							throw std::runtime_error("Grid style recovery probe requires retired row borrows");
						OPT_SET("Subtitle/Grid/Font Size")->SetInt(OPT_GET("Subtitle/Grid/Font Size")->GetInt() + 5);
						auto *background = OPT_SET(aegisub::theme::Themes().Current().tone == aegisub::theme::ThemeTone::Dark
							? "Colour/Dark/Subtitle Grid/Background/Background" : "Colour/Subtitle Grid/Background/Background");
						auto const previous = background->GetColor();
						background->SetColor(agi::Color(255 - previous.r, 255 - previous.g, 255 - previous.b));
						reply["motion_apply"] = MotionBorrowState(context, *display);
					}
					else if (kind == "motion-apply-inspect") {
						reply["motion_apply"] = MotionBorrowState(context, *display);
					}
					else if (kind == "motion-apply-early" || kind == "motion-apply-selection" || kind == "motion-apply-early-karaoke" || kind == "motion-apply-selection-karaoke" || kind == "motion-apply-early-grid" || kind == "motion-apply-selection-grid") {
						reply["motion_apply"] = MotionApplyFault(context, *display, kind == "motion-apply-selection" || kind == "motion-apply-selection-karaoke" || kind == "motion-apply-selection-grid", kind == "motion-apply-early-karaoke" || kind == "motion-apply-selection-karaoke", kind == "motion-apply-early-grid" || kind == "motion-apply-selection-grid");
					}
					else if (kind == "enter" || kind == "leave" || kind == "motion") {
						wxMouseEvent event(kind == "enter" ? wxEVT_ENTER_WINDOW : kind == "leave" ? wxEVT_LEAVE_WINDOW
																								  : wxEVT_MOTION);
						event.SetPosition(wxPoint(static_cast<int>(x), static_cast<int>(y)));
						event.SetLeftDown(boolean("left_down"));
						event.SetShiftDown(boolean("shift_down"));
						event.SetControlDown(boolean("control_down"));
						event.SetAltDown(boolean("alt_down"));
						event.SetEventObject(display);
						event.SetId(display->GetId());
						reply["processed"] = display->ProcessWindowEvent(event);
					}
					else
						throw std::runtime_error("unknown wx boundary request kind");
				}
				if (visual) reply["after"] = State(context, *target());
				reply["status"] = "dispatched";
			}
			catch (agi::Exception const& error) { reply["error"] = error.GetMessage(); }
			catch (std::exception const& error) { reply["error"] = error.what(); }
			reply["assertion_channel_after"] = AssertionChannelState();
			publish("wx-boundary-" + std::to_string(current) + ".json", std::move(reply)); }, 0x7FF6);
	}
};

void InstallWxBoundaryTestHost(FrameMain& frame, agi::Context& context, agi::fs::path const& artifacts, WxBoundaryPublisher const& publish) {
	GuiTestWxBoundary::Install(frame, context, artifacts, publish);
}
bool RecordWxBoundaryTestAssertion(wxString const& file, int line, wxString const& function, wxString const& condition, wxString const& message) {
	return GuiTestWxBoundary::RecordAssertion(file, line, function, condition, message);
}
#endif
