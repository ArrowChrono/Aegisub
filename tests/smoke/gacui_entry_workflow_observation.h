#ifndef AEGISUB_GACUI_ENTRY_WORKFLOW_OBSERVATION_H
#define AEGISUB_GACUI_ENTRY_WORKFLOW_OBSERVATION_H

#include "gacui_entry_grid_observation.h"
#include "gacui_entry_ass_settings_observation.h"
#include "gacui_entry_endpoint_observation.h"
#include "gacui_entry_inline_spelling_observation.h"
#include "gacui_entry_inline_thesaurus_observation.h"
#include "../../src/ui/gacui/single_choice_dialog.h"
#include "../../src/ui/gacui/localization.h"
#include <clocale>
#include "gacui_entry_tools_observation.h"
#include "gacui_entry_font_resource.h"
#include "gacui_entry_reload_race_probe.h"
#include "gacui_entry_video02_observation.h"
#include "gacui_test_services.h"

#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "../../src/skia/audio/skia_audio_presenter.h"
#include "../../src/ui/gacui/audio_skia_view.h"
#endif
#include "../../src/ui/gacui/composited_video_surface.h"
#include "../../src/ui/gacui/preferences_options.h"
#include "../../src/ui/gacui/subtitle_document.h"
#include "../../src/ui/gacui/subtitle_loader.h"
#include "../../src/ui/gacui/workspace_window.h"
#include "../../src/ui/gacui/workspace_layout.h"
#include "../../src/ui/gacui/secondary_subtitle_view.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_attachment.h"
#include "../../src/ass_file.h"
#include "../../src/ass_info.h"
#include "../../src/ass_style.h"

#include <libaegisub/cajun/writer.h>
#include <libaegisub/charset_conv_win.h>
#include <libaegisub/fs.h>
#include <libaegisub/fs_native.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.Windows.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryAss(AssFile const *file) {
	json::Object ass_data;
	if (file) {
		json::Array events, styles, info, row_ids;
		for (auto const& line : file->Events) {
			events.emplace_back(line.GetEntryData());
			row_ids.emplace_back(line.Id);
		}
		for (auto const& style : file->Styles)
			styles.emplace_back(style.GetEntryData());
		for (auto const& entry : file->Info)
			info.emplace_back(entry.GetEntryData());
		ass_data["events"] = std::move(events);
		ass_data["styles"] = std::move(styles);
		ass_data["info"] = std::move(info);
		ass_data["row_ids"] = std::move(row_ids);
		json::Array extradata, attachments;
		for (auto const& entry : file->Extradata) {
			json::Object value;
			value["id"] = static_cast<json::Integer>(entry.id);
			value["key"] = entry.key;
			value["value"] = entry.value;
			extradata.emplace_back(std::move(value));
		}
		for (auto const& attachment : file->Attachments)
			attachments.emplace_back(attachment.GetEntryData());
		ass_data["extradata"] = std::move(extradata);
		ass_data["attachments"] = std::move(attachments);
		auto const& properties = file->Properties;
		json::Object project;
		project["automation_scripts"] = properties.automation_scripts;
		project["export_filters"] = properties.export_filters;
		project["export_encoding"] = properties.export_encoding;
		project["style_storage"] = properties.style_storage;
		project["audio_file"] = properties.audio_file;
		project["video_file"] = properties.video_file;
		project["timecodes_file"] = properties.timecodes_file;
		project["keyframes_file"] = properties.keyframes_file;
		project["secondary_subtitles_file"] = properties.secondary_subtitles_file;
		project["video_zoom"] = properties.video_zoom;
		project["ar_value"] = properties.ar_value;
		project["scroll_position"] = properties.scroll_position;
		project["active_row"] = properties.active_row;
		project["ar_mode"] = properties.ar_mode;
		project["video_position"] = properties.video_position;
		json::Object settings;
		for (auto const& [key, value] : properties.automation_settings)
			settings[key] = value;
		project["automation_settings"] = std::move(settings);
		ass_data["project_properties"] = std::move(project);
	}
	return ass_data;
}

inline void ProcessWorkflowRequest(agi::fs::path const& directory,
								   vl::presentation::controls::GuiWindow& main_window, WorkspaceWindow& workspace,
								   SubtitleDocument const& document, SubtitleLoader const& loader,
								   std::string (*describe_exception)(std::exception_ptr const&), EntryPrivateFontResource& font_resource,
								   EntryVideo02Trace const *video02_trace = nullptr, PlayerControl *player_control = nullptr,
								   MemoryRowClipboard const *row_clipboard = nullptr, EntryReloadRaceProbe *reload_race_probe = nullptr) {
	using namespace vl::presentation;
	auto workflow_path = [&directory](std::string const& filename) {
		std::error_code error;
		auto path = agi::fs::detail::NativePath(directory / agi::fs::PathFromString(filename), error);
		if (error)
			throw std::system_error(error, "Could not resolve the workflow observation path");
		return path;
	};
	auto request_path = workflow_path("workflow.request");
	if (!std::filesystem::exists(request_path))
		return;
	std::uint64_t sequence = 0;
	std::uint64_t window_id = 0;
	std::uintptr_t hwnd_value = 0;
	std::uintptr_t capture_hwnd = 0;
	std::string desktop_name;
	bool success = false;
	bool consumed = false;
	std::string failure;
	json::Object document_data;
	json::Object ass_data;
	json::Object video_data;
	json::Object audio_data;
	json::Object playback_data, waveform_data, services_data;
	json::Object input_data, secondary_data;
	json::Object grid_data;
	json::Object inline_spelling_data;
	json::Object inline_thesaurus_data;
	json::Object tools_data;
	json::Object ass_settings_export_data, endpoint_style_data;
	json::Object language_data;
	bool observe_grid = false;
	std::string font_action;
	CompositedVideoFrameImage frame;
	std::string frame_filename;
	try {
		std::array<char, 129> bytes{};
		std::streamsize length = 0;
		{
			auto request = CreateFileW(request_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
									   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (request == INVALID_HANDLE_VALUE)
				throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Could not read the workflow observation request");
			auto close_request = agi::make_scope_exit([&] { CloseHandle(request); });
			DWORD read = 0;
			if (!ReadFile(request, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr))
				throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Could not read the workflow observation request");
			length = static_cast<std::streamsize>(read);
		}
		if (!std::filesystem::remove(request_path))
			throw std::runtime_error("Could not consume the workflow observation request");
		consumed = true;
		std::istringstream request(std::string(bytes.data(), static_cast<std::size_t>(length)));
		std::string sequence_text;
		std::string window_text;
		std::string extra;
		auto positive_integer = [](std::string const& text, std::uint64_t& value) {
			auto const result = std::from_chars(text.data(), text.data() + text.size(), value);
			return result.ec == std::errc{} && result.ptr == text.data() + text.size() && value > 0;
		};
		bool const parsed = static_cast<bool>(request >> sequence_text >> window_text);
		if (request >> extra) {
			observe_grid = extra == "grid" || extra == "font-add" || extra == "font-remove";
			if (extra != "grid") font_action = extra;
			if (!observe_grid || request >> extra)
				throw std::runtime_error("Unknown workflow observation scope");
		}
		bool const valid_sequence = positive_integer(sequence_text, sequence);
		bool const valid_window = positive_integer(window_text, window_id);
		if (length > 128 || !parsed || !valid_sequence || !valid_window)
			throw std::runtime_error("Workflow observation requires a positive sequence and main native window identifier");
		auto *native = main_window.GetNativeWindow();
		if (!native || reinterpret_cast<std::uintptr_t>(native) != window_id || !main_window.GetVisible())
			throw std::runtime_error("The requested window is not the visible main window");
		auto *form = windows::GetWindowsForm(native);
		if (!form)
			throw std::runtime_error("The main window has no native Windows form");
		auto hwnd = form->GetWindowHandle();
		hwnd_value = reinterpret_cast<std::uintptr_t>(hwnd);
		DWORD process_id = 0;
		auto thread_id = GetWindowThreadProcessId(hwnd, &process_id);
		if (process_id != GetCurrentProcessId() || thread_id != GetCurrentThreadId() || !IsWindowVisible(hwnd))
			throw std::runtime_error("The main window is not owned by the current visible UI thread");
		auto desktop = GetThreadDesktop(GetCurrentThreadId());
		DWORD desktop_bytes = 0;
		GetUserObjectInformationW(desktop, UOI_NAME, nullptr, 0, &desktop_bytes);
		if (!desktop_bytes || desktop_bytes % sizeof(wchar_t))
			throw std::runtime_error("Could not query the workflow observation desktop name size");
		std::wstring desktop_text(desktop_bytes / sizeof(wchar_t), L'\0');
		if (!GetUserObjectInformationW(desktop, UOI_NAME, desktop_text.data(), desktop_bytes, &desktop_bytes))
			throw std::runtime_error("Could not read the workflow observation desktop name");
		desktop_name = agi::charset::ConvertW(std::wstring(desktop_text.c_str()));
		capture_hwnd = reinterpret_cast<std::uintptr_t>(GetCapture());
		if (reload_race_probe)
			reload_race_probe->ProcessCommand(directory);
		if (!font_action.empty())
			font_resource.Apply(font_action);
		if (observe_grid) {
			grid_data = ObserveEntryGrid(workspace.Editor(), document, workspace.MediaCommands());
			inline_spelling_data = ObserveEntryInlineSpelling(workspace.Editor(), document);
			inline_thesaurus_data = ObserveEntryInlineThesaurus(workspace.Editor(), document);
			tools_data = ObserveEntryTools(workspace.Editor());
			ass_settings_export_data = ObserveEntryAssSettingsExport(workspace.Editor());
			endpoint_style_data = ObserveEntryEndpointUnderline(workspace.Editor());
		}

		language_data["configured"] = OPT_GET("App/Language")->GetString();
		language_data["sdk_locale"] = agi::charset::ConvertW(std::wstring(controls::GetApplication()->GetLocale().GetName().Buffer()));
		language_data["gettext_cancel"] = TranslationContext::Get().Translate("Cancel");
		language_data["numeric_locale"] = std::string(std::setlocale(LC_NUMERIC, nullptr));
		language_data["command_enabled"] = workspace.Editor().QueryCommand("app/language").enabled;
		json::Object language_dialog;
		auto *dialog = workspace.Editor().GetLanguageDialog();
		language_dialog["open"] = dialog && dialog->IsOpen();
		if (dialog && dialog->IsOpen()) {
			language_dialog["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(dialog->GetWindow()->GetNativeWindow()));
			language_dialog["selected"] = static_cast<json::Integer>(dialog->GetChoices()->GetSelectedItemIndex());
			json::Array choices;
			for (vl::vint index = 0; index < dialog->GetChoices()->GetItems().Count(); ++index)
				choices.emplace_back(agi::charset::ConvertW(std::wstring(dialog->GetChoices()->GetItems().Get(index)->GetText().Buffer())));
			language_dialog["choices"] = std::move(choices);
		}
		language_data["dialog"] = std::move(language_dialog);
		document_data["path"] = agi::fs::PathToString(document.Path());
		document_data["revision"] = static_cast<json::Integer>(document.Revision());
		document_data["committed_revision"] = static_cast<json::Integer>(document.CommittedRevision());
		document_data["modified"] = document.IsModified();
		document_data["can_undo"] = document.CanUndo();
		document_data["can_redo"] = document.CanRedo();
		document_data["active_row"] = document.ActiveRow();
		json::Array selected_rows;
		for (auto row : document.SelectedRows())
			selected_rows.emplace_back(row);
		document_data["selected_rows"] = std::move(selected_rows);
		auto const bookmark = document.TextSelection();
		json::Object bookmark_data;
		bookmark_data["insertion_point"] = bookmark.insertion_point;
		bookmark_data["selection_start"] = bookmark.selection_start;
		bookmark_data["selection_end"] = bookmark.selection_end;
		document_data["bookmark"] = std::move(bookmark_data);
		document_data["draft"] = workspace.Editor().HasDraft();
		document_data["loading"] = loader.IsLoading();
		ass_data = ObserveEntryAss(document.ReadOnlyFile());

		input_data["busy"] = workspace.IsInputBusy();
		input_data["generation"] = static_cast<json::Integer>(workspace.InputGeneration());
		json::Array input_paths;
		for (auto const& path : workspace.InputPaths())
			input_paths.emplace_back(agi::fs::PathToString(path));
		input_data["paths"] = std::move(input_paths);
		auto bounds_data = [](Rect const& bounds) {
			json::Object result;
			result["x1"] = static_cast<json::Integer>(bounds.x1);
			result["y1"] = static_cast<json::Integer>(bounds.y1);
			result["x2"] = static_cast<json::Integer>(bounds.x2);
			result["y2"] = static_cast<json::Integer>(bounds.y2);
			return result;
		};
		auto ancestor_clip_bounds = [](auto *display) {
			auto clip = display->GetGlobalBounds();
			for (auto *ancestor = display->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
				auto const bounds = ancestor->GetGlobalBounds();
				clip.x1 = std::max(clip.x1, bounds.x1);
				clip.y1 = std::max(clip.y1, bounds.y1);
				clip.x2 = std::min(clip.x2, bounds.x2);
				clip.y2 = std::min(clip.y2, bounds.y2);
			}
			return clip;
		};
		auto& secondary = workspace.SecondarySubtitles();
		auto const secondary_state = secondary.Snapshot();
		auto const secondary_surface = secondary.DebugSurfaceSnapshot();
		secondary_data["loaded"] = secondary.Document() != nullptr;
		secondary_data["path"] = agi::fs::PathToString(secondary.SourcePath());
		secondary_data["revision"] = static_cast<json::Integer>(secondary.Document() ? secondary.Document()->Revision() : 0);
		secondary_data["ass"] = ObserveEntryAss(secondary.Document() ? secondary.Document()->ReadOnlyFile() : nullptr);
		secondary_data["frame_pending"] = secondary_state.video.opening || secondary_state.video.frame_pending || secondary_state.video.subtitles_pending;
		secondary_data["provider_preference"] = ReadPreferencesOptions().secondary_subtitle_provider;
		secondary_data["provider"] = secondary_state.video.subtitles_provider;
		secondary_data["renderer_revision"] = static_cast<json::Integer>(secondary_state.video.subtitle_renderer_revision);
		secondary_data["uploaded_renderer_revision"] = static_cast<json::Integer>(secondary_state.uploaded_subtitle_renderer_revision);
		secondary_data["drawn_renderer_revision"] = static_cast<json::Integer>(secondary_state.drawn_subtitle_renderer_revision);
		secondary_data["current_frame_drawn"] = secondary_state.current_frame_drawn;
		secondary_data["source_revision"] = static_cast<json::Integer>(secondary_state.source_revision);
		secondary_data["drawn_source_revision"] = static_cast<json::Integer>(secondary_state.drawn_source_revision);
		secondary_data["video_source_generation"] = static_cast<json::Integer>(secondary_state.video_source_generation);
		secondary_data["drawn_video_source_generation"] = static_cast<json::Integer>(secondary_state.drawn_video_source_generation);
		secondary_data["video_open_revision"] = static_cast<json::Integer>(secondary_state.video_open_revision);
		secondary_data["drawn_video_open_revision"] = static_cast<json::Integer>(secondary_state.drawn_video_open_revision);
		secondary_data["requested_frame"] = secondary_state.video.requested_frame;
		secondary_data["drawn_frame_number"] = secondary_surface.drawn_frame_number;
		secondary_data["drawn_revision"] = static_cast<json::Integer>(secondary_surface.drawn_revision);
		auto *secondary_display = secondary.GetDisplayComposition();
		secondary_data["display_bounds"] = bounds_data(secondary_display->GetGlobalBounds());
		secondary_data["ancestor_clip_bounds"] = bounds_data(ancestor_clip_bounds(secondary_display));
		auto& secondary_host = secondary.GetWindow();
		auto *secondary_native = secondary_host.GetNativeWindow();
		auto *secondary_form = secondary_native ? windows::GetWindowsForm(secondary_native) : nullptr;
		if (!secondary_form)
			throw std::runtime_error("The secondary subtitle host has no native Windows form");
		auto secondary_hwnd = secondary_form->GetWindowHandle();
		DWORD secondary_process = 0;
		GetWindowThreadProcessId(secondary_hwnd, &secondary_process);
		json::Object secondary_host_data;
		secondary_host_data["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(secondary_native));
		secondary_host_data["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(secondary_hwnd));
		secondary_host_data["process_id"] = static_cast<json::Integer>(secondary_process);
		secondary_host_data["visible"] = secondary_host.GetVisible() && IsWindowVisible(secondary_hwnd) && secondary_surface.visible;
		secondary_host_data["display_host_matches"] = secondary.GetDisplayComposition()->GetRelatedControlHost() == &secondary_host;
		secondary_data["host"] = std::move(secondary_host_data);

		services_data["silent_player_owned"] = player_control != nullptr;
		if (player_control) {
			std::scoped_lock lock(player_control->mutex);
			services_data["players_created"] = player_control->created;
			services_data["players_destroyed"] = player_control->destroyed;
			services_data["player_wrong_thread"] = player_control->wrong_thread;
			json::Array starts;
			for (auto const& [first, count] : player_control->starts) {
				json::Object start;
				start["first"] = static_cast<json::Integer>(first);
				start["count"] = static_cast<json::Integer>(count);
				starts.emplace_back(std::move(start));
			}
			services_data["audio_starts"] = std::move(starts);
		}
		services_data["row_clipboard_owned"] = row_clipboard != nullptr;
		if (row_clipboard) {
			services_data["row_clipboard_reads"] = row_clipboard->reads;
			services_data["row_clipboard_writes"] = row_clipboard->writes;
			services_data["row_clipboard_text"] = row_clipboard->Snapshot().text;
		}

		auto const& audio_state = workspace.Audio().Snapshot();
		audio_data["loaded"] = audio_state.loaded;
		audio_data["opening"] = audio_state.opening;
		audio_data["path"] = agi::fs::PathToString(audio_state.path);
		audio_data["source_generation"] = static_cast<json::Integer>(audio_state.source_generation);
		audio_data["open_revision"] = static_cast<json::Integer>(audio_state.open_revision);
		audio_data["selected_provider"] = audio_state.selected_provider;
		audio_data["sample_rate"] = audio_state.sample_rate;
		audio_data["total_samples"] = static_cast<json::Integer>(audio_state.total_samples);
		auto& audio = workspace.Audio();
		bool const uses_skia = audio.UsesSkiaAudio();
		audio_data["renderer"] = uses_skia ? "Skia" : "Direct2D";
		audio_data["requested_skia"] = OPT_GET("Audio/Display/Skia/Enabled")->GetBool();
		auto const& wave_data = audio.WaveformData();
		bool waveform_drawn = !uses_skia && audio_state.loaded && wave_data.request_id &&
			wave_data.source_generation == audio_state.source_generation && !wave_data.pending &&
			wave_data.error.empty() && audio.Waveform().Snapshot().current_columns_drawn;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		audio_data["skia_available"] = true;
		if (auto* view = audio.SkiaView()) {
			auto const snapshot = view->DebugSnapshot();
			auto const& content = audio.ContentData();
			waveform_drawn = audio_state.loaded && !snapshot.pending && !content.pending &&
				snapshot.error.empty() && content.error.empty() && snapshot.request_id &&
				snapshot.request_id == content.request_id && snapshot.source_generation == audio_state.source_generation &&
				content.source_generation == audio_state.source_generation && snapshot.frame &&
				snapshot.frame->kind == skia::audio::ContentKind::Waveform && !snapshot.frame->tiles.empty() &&
				snapshot.surface.visible && !snapshot.surface.failed && snapshot.surface.drawn_revision &&
				snapshot.surface.drawn_revision == snapshot.surface.content_revision;
		}
#else
		audio_data["skia_available"] = false;
#endif
		audio_data["waveform_drawn"] = waveform_drawn;
		json::Object audio_playback;
		audio_playback["id"] = static_cast<json::Integer>(audio_state.playback_id);
		audio_playback["playing"] = audio_state.playing;
		audio_playback["starting"] = audio_state.starting;
		audio_playback["stopping"] = audio_state.stopping;
		audio_playback["completed"] = audio_state.completed;
		audio_playback["first"] = static_cast<json::Integer>(audio_state.range_start_sample);
		audio_playback["end"] = static_cast<json::Integer>(audio_state.range_end_sample);
		audio_playback["current"] = static_cast<json::Integer>(audio_state.current_sample);
		audio_playback["position_sampled_at_us"] = audio_state.position_sampled_at == std::chrono::steady_clock::time_point{}
													   ? json::UnknownElement(json::Null())
													   : json::UnknownElement(Video02Time(audio_state.position_sampled_at));
		audio_data["playback"] = std::move(audio_playback);
		auto const& playback_state = workspace.Playback().Snapshot();
		playback_data["phase"] = Video02Phase(playback_state.phase);
		playback_data["audio_clock"] = playback_state.audio_clock;
		playback_data["target_frame"] = playback_state.target_frame;
		playback_data["error"] = playback_state.error;
		if (video02_trace && video02_trace->Enabled()) {
			auto& waveform = workspace.Audio().Waveform();
			auto const& waveform_state = waveform.Snapshot();
			auto *waveform_display = waveform.GetComposition();
			auto *waveform_host = waveform_display->GetRelatedControlHost();
			auto *waveform_native = waveform_host ? waveform_host->GetNativeWindow() : nullptr;
			auto *waveform_form = waveform_native ? windows::GetWindowsForm(waveform_native) : nullptr;
			if (!waveform_form) throw std::runtime_error("The waveform has no native Windows host");
			auto waveform_hwnd = waveform_form->GetWindowHandle();
			DWORD waveform_process = 0;
			GetWindowThreadProcessId(waveform_hwnd, &waveform_process);
			auto waveform_client = waveform_native->Convert(waveform_native->GetClientSize());
			auto waveform_clip = ancestor_clip_bounds(waveform_display);
			waveform_clip.x1 = std::max(waveform_clip.x1, vl::vint{0});
			waveform_clip.y1 = std::max(waveform_clip.y1, vl::vint{0});
			waveform_clip.x2 = std::min(waveform_clip.x2, waveform_client.x);
			waveform_clip.y2 = std::min(waveform_clip.y2, waveform_client.y);
			waveform_data["bounds"] = bounds_data(waveform_display->GetGlobalBounds());
			waveform_data["clip_bounds"] = bounds_data(waveform_clip);
			waveform_data["native_client_bounds"] = bounds_data(Rect(0, 0, waveform_client.x, waveform_client.y));
			waveform_data["viewport_start_ms"] = static_cast<json::Integer>(waveform_state.viewport_start_ms);
			waveform_data["viewport_end_ms"] = static_cast<json::Integer>(waveform_state.viewport_end_ms);
			waveform_data["duration_ms"] = static_cast<json::Integer>(waveform_state.duration_ms);
			waveform_data["width"] = waveform_state.width;
			waveform_data["height"] = waveform_state.height;
			waveform_data["enabled"] = waveform_state.enabled;
			waveform_data["dragging"] = waveform_state.dragging;
			waveform_data["gesture_id"] = static_cast<json::Integer>(waveform.CurrentSeekGestureId());
			waveform_data["focused"] = waveform.GetControl()->GetFocused();
			json::Object waveform_host_data;
			waveform_host_data["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(waveform_native));
			waveform_host_data["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(waveform_hwnd));
			waveform_host_data["process_id"] = static_cast<json::Integer>(waveform_process);
			waveform_host_data["display_host_matches"] = waveform_host == &main_window;
			waveform_data["host"] = std::move(waveform_host_data);
		}
		auto const& clip_export = workspace.Audio().ClipExportSnapshot();
		json::Object clip_data;
		clip_data["request_id"] = static_cast<json::Integer>(clip_export.request_id);
		clip_data["source_generation"] = static_cast<json::Integer>(clip_export.source_generation);
		clip_data["source_path"] = agi::fs::PathToString(clip_export.source_path);
		clip_data["path"] = agi::fs::PathToString(clip_export.path);
		clip_data["start_ms"] = clip_export.start_ms;
		clip_data["end_ms"] = clip_export.end_ms;
		clip_data["status"] = static_cast<int>(clip_export.status);
		clip_data["error"] = clip_export.error;
		audio_data["clip_export"] = std::move(clip_data);
		auto& video = workspace.Video();
		auto const& state = video.Snapshot();
		auto const surface = video.DebugSurfaceSnapshot();
		video_data["submitted_version"] = Video02Version(state.submitted_frame_version);
		video_data["accepted_version"] = Video02Version(state.accepted_frame_version);
		video_data["uploaded_version"] = Video02Version(surface.uploaded_frame_version);
		video_data["drawn_version"] = Video02Version(surface.drawn_frame_version);
		bool const current_frame_drawn = video.IsCurrentFrameDrawn();
		video_data["timecodes_file"] = agi::fs::PathToString(state.timecodes_file);
		video_data["keyframes_file"] = agi::fs::PathToString(state.keyframes_file);
		video_data["open_error"] = state.last_open.error;
		json::Object last_open;
		last_open["kind"] = static_cast<int>(state.last_open.kind);
		last_open["status"] = static_cast<int>(state.last_open.status);
		last_open["opened"] = state.last_open.opened;
		last_open["error"] = state.last_open.error;
		video_data["last_open"] = std::move(last_open);
		json::Array frame_times, keyframes;
		if (state.summary.timecodes.IsLoaded()) {
			for (int index = 0; index < std::min(state.frame_count, 50); ++index)
				frame_times.emplace_back(state.summary.timecodes.TimeAtFrame(index));
		}
		for (auto frame_number : state.summary.keyframes)
			keyframes.emplace_back(frame_number);
		video_data["frame_times_ms"] = std::move(frame_times);
		video_data["keyframes"] = std::move(keyframes);
		video_data["loaded"] = state.loaded;
		video_data["opening"] = state.opening;
		video_data["path"] = agi::fs::PathToString(state.path);
		video_data["source_generation"] = static_cast<json::Integer>(state.source_generation);
		video_data["open_revision"] = static_cast<json::Integer>(state.open_revision);
		video_data["selected_provider"] = state.selected_provider;
		video_data["decoder_name"] = state.decoder_name;
		video_data["timing_revision"] = static_cast<json::Integer>(state.timing_revision);
		video_data["frame_revision"] = static_cast<json::Integer>(state.frame_revision);
		video_data["frame_pending"] = state.frame_pending;
		video_data["playback_request_pending"] = state.playback_request_pending;
		video_data["last_frame_error"] = state.last_frame_error;
		video_data["frame_count"] = state.frame_count;
		video_data["requested_frame"] = state.requested_frame;
		video_data["displayed_frame"] = state.displayed_frame;
		auto *seek = video.GetSeekBar();
		video_data["seek_bounds"] = bounds_data(seek->GetBoundsComposition()->GetGlobalBounds());
		video_data["seek_total_size"] = static_cast<json::Integer>(seek->GetTotalSize());
		video_data["seek_page_size"] = static_cast<json::Integer>(seek->GetPageSize());
		video_data["seek_enabled"] = seek->GetVisuallyEnabled();
		video_data["seek_focused"] = video.GetWindow().GetGraphicsHost()->GetFocusedComposition() == video.GetSeekBar()->GetFocusableComposition();
		video_data["display_focused"] = video.GetWindow().GetGraphicsHost()->GetFocusedComposition() == video.GetDisplayComposition();
		video_data["keyboard_context"] = workspace.MediaCommands().KeyboardContext();
		WorkspaceLayout *layout = nullptr;
		for (auto *control = static_cast<controls::GuiControl *>(workspace.MediaCommands().GetMenuButton(false)); control && !layout; control = control->GetParent())
			layout = dynamic_cast<WorkspaceLayout *>(control);
		if (!layout)
			throw std::runtime_error("The real video panel has no workspace layout owner");
		auto const panel = layout->GetVideoPanelView();
		for (auto const& [name, button] : {std::pair{"frame_up", panel.frame_up}, {"frame_down", panel.frame_down}}) {
			video_data[std::string(name) + "_bounds"] = bounds_data(button->GetBoundsComposition()->GetGlobalBounds());
			video_data[std::string(name) + "_enabled"] = button->GetVisuallyEnabled();
		}
		auto const frame_text = panel.frame_number->GetText();
		video_data["frame_input_text"] = agi::charset::ConvertW(std::wstring(frame_text.Buffer(), frame_text.Length()));
		video_data["frame_input_bounds"] = bounds_data(panel.frame_number->GetBoundsComposition()->GetGlobalBounds());
		video_data["frame_input_focused"] = panel.frame_number->GetFocused();
		video_data["next_command_enabled"] = workspace.MediaCommands().QueryCommand("video/frame/next").enabled;
		video_data["previous_command_enabled"] = workspace.MediaCommands().QueryCommand("video/frame/prev").enabled;
		auto const time_text = panel.frame_time->GetText();
		video_data["frame_time_text"] = agi::charset::ConvertW(std::wstring(time_text.Buffer(), time_text.Length()));
		auto const time_style = panel.frame_time->SummarizeStyle(TextPos(0, 0), TextPos(0, time_text.Length()));
		json::Array time_color;
		if (time_style && time_style->color) {
			auto const color = time_style->color.Value();
			time_color.emplace_back(static_cast<int>(color.r));
			time_color.emplace_back(static_cast<int>(color.g));
			time_color.emplace_back(static_cast<int>(color.b));
			time_color.emplace_back(static_cast<int>(color.a));
		}
		video_data["frame_time_color"] = std::move(time_color);
		video_data["subtitles_ready"] = state.subtitles_ready;
		video_data["subtitles_pending"] = state.subtitles_pending;
		video_data["subtitle_provider_preference"] = ReadPreferencesOptions().subtitle_provider;
		video_data["subtitle_provider_name"] = state.subtitles_provider;
		video_data["subtitle_renderer_revision"] = static_cast<json::Integer>(state.subtitle_renderer_revision);
		video_data["subtitles_error"] = state.subtitles_error;
		video_data["renderer_backend"] = surface.renderer_backend;
		video_data["visible"] = surface.visible;
		video_data["failed"] = surface.failed;
		video_data["current_frame_drawn"] = current_frame_drawn;
		video_data["visual_pending"] = video.DebugVisualInteractionPending();
		video_data["visual_mode"] = static_cast<int>(video.GetVisualTool());
		video_data["aspect_mode"] = static_cast<int>(video.GetAspectMode());
		video_data["aspect_ratio"] = video.GetAspectRatio();
		video_data["frame_number"] = surface.frame_number;
		video_data["upload_revision"] = static_cast<json::Integer>(surface.upload_revision);
		video_data["drawn_revision"] = static_cast<json::Integer>(surface.drawn_revision);
		video_data["drawn_frame_number"] = surface.drawn_frame_number;
		video_data["width"] = surface.width;
		video_data["height"] = surface.height;
		video_data["logical_width"] = surface.logical_width;
		video_data["logical_height"] = surface.logical_height;
		json::Object viewport;
		viewport["x"] = surface.viewport.x;
		viewport["y"] = surface.viewport.y;
		viewport["width"] = surface.viewport.width;
		viewport["height"] = surface.viewport.height;
		video_data["viewport"] = std::move(viewport);
		auto *display = video.GetDisplayComposition();
		video_data["display_bounds"] = bounds_data(display->GetGlobalBounds());
		auto clip = ancestor_clip_bounds(display);
		video_data["ancestor_clip_bounds"] = bounds_data(clip);
		auto& host = video.GetWindow();
		auto *host_native = host.GetNativeWindow();
		auto *host_form = host_native ? windows::GetWindowsForm(host_native) : nullptr;
		if (!host_form)
			throw std::runtime_error("The video host has no native Windows form");
		auto host_hwnd = host_form->GetWindowHandle();
		DWORD host_process_id = 0;
		auto host_thread_id = GetWindowThreadProcessId(host_hwnd, &host_process_id);
		RECT client{};
		if (!GetClientRect(host_hwnd, &client))
			throw std::runtime_error("Could not read the video host client bounds");
		video_data["native_client_device_bounds"] = bounds_data(Rect(client.left, client.top, client.right, client.bottom));
		auto const logical_client = host_native->Convert(host_native->GetClientSize());
		video_data["native_client_bounds"] = bounds_data(Rect(0, 0, logical_client.x, logical_client.y));
		clip.x1 = std::max(clip.x1, vl::vint{0});
		clip.y1 = std::max(clip.y1, vl::vint{0});
		clip.x2 = std::min(clip.x2, logical_client.x);
		clip.y2 = std::min(clip.y2, logical_client.y);
		video_data["clip_bounds"] = bounds_data(clip);
		auto *display_host = display->GetRelatedControlHost();
		json::Object host_data;
		host_data["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(host_native));
		host_data["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(host_hwnd));
		host_data["process_id"] = static_cast<json::Integer>(host_process_id);
		host_data["thread_id"] = static_cast<json::Integer>(host_thread_id);
		host_data["visible"] = host.GetVisible() && IsWindowVisible(host_hwnd);
		host_data["display_host_window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(display_host ? display_host->GetNativeWindow() : nullptr));
		host_data["display_host_matches"] = display_host == &host;
		video_data["host"] = std::move(host_data);

		if (state.loaded && current_frame_drawn) {
			auto const generation = state.source_generation;
			auto const frame_revision = state.frame_revision;
			auto const renderer_revision = state.subtitle_renderer_revision;
			auto const subtitle_provider = state.subtitles_provider;
			frame = video.CaptureFrameRgba();
			auto const after = video.DebugSurfaceSnapshot();
			if (!video.IsCurrentFrameDrawn() || state.source_generation != generation || state.frame_revision != frame_revision ||
				state.subtitle_renderer_revision != renderer_revision || state.subtitles_provider != subtitle_provider ||
				after.upload_revision != surface.upload_revision || after.drawn_revision != surface.drawn_revision ||
				after.frame_number != surface.frame_number || after.drawn_frame_number != surface.drawn_frame_number)
				throw std::runtime_error("Video presentation identity changed during workflow frame export");
			frame_filename = "workflow-frame-" + std::to_string(sequence) + ".rgba";
			video_data["filename"] = frame_filename;
			video_data["frame_width"] = frame.width;
			video_data["frame_height"] = frame.height;
		}
		success = true;
	}
	catch (...) {
		if (!consumed)
			throw;
		failure = describe_exception(std::current_exception());
	}
	if (success && !frame_filename.empty()) {
		std::ofstream output(workflow_path(frame_filename), std::ios::binary | std::ios::trunc);
		output.write(reinterpret_cast<char const *>(frame.rgba.data()), static_cast<std::streamsize>(frame.rgba.size()));
		output.close();
		if (!output)
			throw std::runtime_error("Could not write the workflow observation frame");
	}
	auto temporary = workflow_path("workflow.result.tmp");
	std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
	output << R"({"sequence":)" << sequence << R"(,"window_id":")" << window_id
		   << R"(","process_id":)" << GetCurrentProcessId() << R"(,"hwnd":)" << hwnd_value
		   << R"(,"desktop_name":)";
	agi::JsonWriter::Write(desktop_name, output);
	output << R"(,"capturing":)" << (capture_hwnd ? "true" : "false") << R"(,"capture_hwnd":)" << capture_hwnd
		   << R"(,"success":)" << (success ? "true" : "false") << R"(,"error":)";
	agi::JsonWriter::Write(failure, output);
	output << R"(,"font_resource":)";
	agi::JsonWriter::Write(font_resource.Observe(), output);
	if (success) {
		output << R"(,"observed_at_us":)" << Video02Time(std::chrono::steady_clock::now());
		if (reload_race_probe) {
			output << R"(,"reload_race":)";
			agi::JsonWriter::Write(reload_race_probe->Observe(), output);
		}
		output << R"(,"services":)";
		agi::JsonWriter::Write(services_data, output);
		output << R"(,"playback":)";
		agi::JsonWriter::Write(playback_data, output);
		output << R"(,"waveform":)";
		agi::JsonWriter::Write(waveform_data, output);
		if (video02_trace) {
			output << R"(,"diagnostic_trace":)";
			agi::JsonWriter::Write(video02_trace->Observe(), output);
		}
		output << R"(,"language":)";
		agi::JsonWriter::Write(language_data, output);
		output << R"(,"document":)";
		agi::JsonWriter::Write(document_data, output);
		output << R"(,"ass":)";
		agi::JsonWriter::Write(ass_data, output);
		if (observe_grid) {
			output << R"(,"grid":)";
			agi::JsonWriter::Write(grid_data, output);
			output << R"(,"inline_spelling":)";
			agi::JsonWriter::Write(inline_spelling_data, output);
			output << R"(,"inline_thesaurus":)";
			agi::JsonWriter::Write(inline_thesaurus_data, output);
			output << R"(,"tools":)";
			agi::JsonWriter::Write(tools_data, output);
			output << R"(,"ass_settings_export":)";
			agi::JsonWriter::Write(ass_settings_export_data, output);
			output << R"(,"endpoint_style":)";
			agi::JsonWriter::Write(endpoint_style_data, output);
		}
		output << R"(,"video":)";
		agi::JsonWriter::Write(video_data, output);
		output << R"(,"project_input":)";
		agi::JsonWriter::Write(input_data, output);
		output << R"(,"secondary":)";
		agi::JsonWriter::Write(secondary_data, output);
		output << R"(,"audio":)";
		agi::JsonWriter::Write(audio_data, output);
	}
	output << "}\n";
	output.close();
	if (!output)
		throw std::runtime_error("Could not write the workflow observation result");
	auto result_path = workflow_path("workflow.result");
	if (!MoveFileExW(temporary.c_str(), result_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		throw std::runtime_error("Could not publish the workflow observation result");
}
}

#endif
