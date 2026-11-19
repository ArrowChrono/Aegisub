#include "workspace_window.h"
#include "localization.h"
#include "translation_service.h"
#include "subtitle_grid.h"
#include "single_choice_dialog.h"
#include "discord_presence_session.h"
#include "periodic_autosave.h"
#include "external_file_changes.h"
#include "native_file_drop.h"
#include "secondary_subtitle_view.h"
#include "secondary_subtitle_watch.h"
#include "styling_assistant_dialog.h"
#include "align_to_video_dialog.h"
#include "align_video_fade.h"
#include "automation_parameter_dialog.h"
#include "progress_dialog.h"
#include "export_dialog.h"
#include "auto4_lua_factory.h"
#include "automation/automation_debug_ui.h"
#include "automation/engine/automation_engine_registry.h"
#include "automation/automation_text_extents.h"
#include <libaegisub/path.h>
#include <libaegisub/split.h>
#include <libaegisub/string_utils.h>

#include "workspace_layout.h"
#include "keyboard_shortcuts.h"
#include "options.h"
#include "resize_repaint.h"
#include <shellapi.h>
#include <libaegisub/hotkey.h>
#include "workspace_media_commands.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "audio_waveform.h"
#include <libaegisub/util.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString AutomationCaption(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

void CalculateHostLayout(GuiWindow& window) {
	auto *native = window.GetNativeWindow();
	if (!native) {
		window.GetBoundsComposition()->ForceCalculateSizeImmediately();
		return;
	}
	auto const client = native->GetClientSize();
	window.GetBoundsComposition()->ForceCalculateSizeImmediately();
	native->SetClientSize(client);
}

class DetachedVideoWindow final : public generated::DetachedVideoWindow {
	std::function<void()> moved;

	void Moved() override {
		generated::DetachedVideoWindow::Moved();
		if (moved)
			moved();
	}

	public:
	explicit DetachedVideoWindow(std::function<void()> moved) : moved(std::move(moved)) { BindLocalization(*this); }
};

void HideVideoHost(GuiWindow& host) {
	// The pinned Windows backend implements both Hide and Close by posting
	// WM_CLOSE. That would re-enter docking and can hide a subsequently reopened
	// host. A synchronous hide keeps the owned HWND and its GacUI show events.
	if (auto *native = host.GetNativeWindow())
		ShowWindow(windows::GetWindowsForm(native)->GetWindowHandle(), SW_HIDE);
}

void SizeVideoHost(GuiWindow& host, Size requested, bool grow_only) {
	auto *native = host.GetNativeWindow();
	auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
	if (IsZoomed(handle))
		return;
	RECT outer{}, client{};
	MONITORINFO monitor{.cbSize = sizeof(MONITORINFO)};
	if (!GetWindowRect(handle, &outer) || !GetClientRect(handle, &client) ||
		!GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor))
		throw std::runtime_error(_("Could not determine the video host's available work area"));
	auto const current = host.GetClientSize();
	auto const logical = grow_only ? Size(std::max(current.x, requested.x), std::max(current.y, requested.y)) : requested;
	auto desired = native->Convert(logical);
	auto const represented = native->Convert(desired);
	if (represented.x < logical.x)
		++desired.x.value;
	if (represented.y < logical.y)
		++desired.y.value;
	if (grow_only) {
		auto const current_native = native->GetClientSize();
		desired.x.value = std::max(desired.x.value, current_native.x.value);
		desired.y.value = std::max(desired.y.value, current_native.y.value);
	}
	auto const width = std::min<vl::vint>(desired.x.value + (outer.right - outer.left) - client.right, monitor.rcWork.right - monitor.rcWork.left);
	auto const height = std::min<vl::vint>(desired.y.value + (outer.bottom - outer.top) - client.bottom, monitor.rcWork.bottom - monitor.rcWork.top);
	auto const x = std::clamp<vl::vint>(outer.left, monitor.rcWork.left, monitor.rcWork.right - width);
	auto const y = std::clamp<vl::vint>(outer.top, monitor.rcWork.top, monitor.rcWork.bottom - height);
	if (!SetWindowPos(handle, nullptr, static_cast<int>(x), static_cast<int>(y), static_cast<int>(width), static_cast<int>(height), SWP_NOACTIVATE | SWP_NOZORDER))
		throw std::runtime_error(_("Could not resize the video host within its work area"));
}
}

WorkspaceWindow::WorkspaceWindow(vl::presentation::controls::GuiWindow& window,
								 SubtitleDocument& document, SubtitleLoader& loader,
								 std::shared_ptr<agi::FileDialogService> files,
								 std::shared_ptr<agi::InteractionSink> interactions,
								 std::function<void(std::exception_ptr)> report_error,
								 AudioSessionSourceFactory audio_source, AudioSessionPlayerFactory audio_player,
								 VideoSessionSourceFactory video_source, PlaybackClock now, std::shared_ptr<UiTimerHost> timers,
								 std::shared_ptr<RowClipboard> clipboard, std::shared_ptr<agi::hotkey::Hotkey> hotkeys,
								 std::shared_ptr<agi::BackgroundRunnerFactory> background_runners, AudioDisplayBackend audio_backend, std::string discord_endpoint,
								 std::vector<agi::fs::path> startup_paths, bool startup_media)
	: window(window), layout(new WorkspaceLayout), document(document), subtitle_loader(loader), startup_paths(std::move(startup_paths)), startup_media(startup_media), timeline_interactions(interactions), report_error(std::move(report_error)) {
	window.GetContainerComposition()->AddChild(layout->GetBoundsComposition());
	video_content = layout->GetVideoPanelView().content;
	auto secondary_source = video_source;
	video = std::make_unique<VideoWindow>(window, files, this->report_error, video_content, std::move(video_source), true, layout->GetVideoPanelView());
	secondary_files = files;
	secondary_loader = std::make_unique<SecondarySubtitleLoader>();
	secondary_subtitles = std::make_unique<SecondarySubtitleView>(window, *layout->GetSecondaryMount(), std::move(secondary_source), this->report_error);
	video->SetScriptPathCallback([this] { auto const& path = this->document.Path(); return path.empty() ? path : std::filesystem::absolute(path).parent_path(); });
	audio = std::make_unique<AudioWindow>(window, files, this->report_error, layout->GetAudioMount(), std::move(audio_source), std::move(audio_player), audio_backend, true, layout->GetAudioPanelView());
	if (!clipboard)
		clipboard = CreateRowClipboard(window, timeline_activation.GetLifetime());
	bool const injected_background_runners = static_cast<bool>(background_runners);
	if (!background_runners)
		background_runners = CreateBackgroundRunnerFactory(window, timeline_activation.GetLifetime());
	secondary_runners = background_runners;
	editor = std::make_unique<EditorWindow>(window, document, loader, files, std::move(interactions), this->report_error, layout->GetEditorMount(), clipboard, std::move(hotkeys), background_runners, layout->GetEditorMounts(), audio->UsesSkiaAudio());
	video->SetVisualEditCallbacks([this] { return editor->CanVisualEditInput() && !editor->CommandsBlocked(); },
								  [this](bool selection_changed) { editor->RefreshAfterVideoAlignment(selection_changed); });
	autosave = std::make_unique<PeriodicAutosave>(document, timers, [this](auto const& message) { editor->ShowAutosaveStatus(message); });
	discord_presence = std::make_unique<DiscordPresenceSession>(document, timers, std::move(discord_endpoint));
	editor->SetDiscordStatusProvider([this] { return GetDiscordStatus(); });
	auto activated = window.WindowActivated.AttachLambda([this](auto *, auto&) { discord_presence->Activate(); });
	auto discord_closed = window.WindowClosed.AttachLambda([this](auto *, auto&) { discord_presence->Shutdown(); });
	window_disconnect.emplace_back([this, activated, discord_closed] {
		this->window.WindowActivated.Detach(activated);
		this->window.WindowClosed.Detach(discord_closed);
	});
	// A double-clicked colour button samples the frame this pane is showing.
	editor->SetVideoColorPick([this](VideoColorPickCallback done) { return video->BeginColorPick(std::move(done)); },
							  [this] { video->CancelColorPick(); });
	audio->SetTimingCallbacks([this] { return editor->GetTimingRange(); },
							  [this](auto start, auto end) { return editor->SetTimingDraft(start, end); });
	editor->SetTimingStateChangedCallback([this] { audio->RefreshTimingRange(); RefreshAudioMarkers(); video->RefreshVisualToolState(); });
	audio->SetTimingEditCallback([this](AudioTimingEdit const& edit) { return editor->SetAudioTimingDraft(edit, audio_marker_rows); });
	auto secondary_timers = timers;
	playback = std::make_unique<PlaybackController>(*video, *audio, std::move(now), std::move(timers));
	editor->SetStylingAssistantMedia([this] { return StylingAssistantMedia{
												  .audio_available = [this] { return audio->Snapshot().loaded; }, .video_available = [this] { return video->Snapshot().loaded; }, .play_audio = [this] { audio->PlaySelection(); }, .play_video = [this] { playback->PlayLine(); }, .seek = [this] { if(auto* line = this->document.ActiveLine(); line && video->Snapshot().loaded) { playback->Stop(PlaybackDiagnosticCause::UserCommand); video->SeekTime(line->Start); } }}; });
	playback->SetRangeCallback([this]() -> std::optional<std::pair<int, int>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	video->SetTransportCallbacks([this] { SetDisplayMode(true, IsAudioVisible()); playback->Play(); },
								 [this] { SetDisplayMode(true, IsAudioVisible()); playback->PlayLine(); }, [this] { playback->Stop(PlaybackDiagnosticCause::UserStop); });
	video->SetActiveLineRangeCallback([this]() -> std::optional<std::pair<int, int>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	video->SetSeekCallback([this](int frame) { playback->Seek(frame); });
	video->SetBeforeSourceChangeCallback([this] {
		playback->Stop(PlaybackDiagnosticCause::SourceReplacement);
		video_property_choice.reset();
		video_properties.reset();
		video_open_document = this->document.ReadOnlyFile();
		video_open_document_revision = this->document.Revision();
		video_properties_open_revision = video->Snapshot().open_revision + 1;
	});
	audio->SetBeforeCommandCallback([this] { playback->Stop(); });
	audio->SetSeekCallback([this](std::int64_t milliseconds) {
		auto const& state = video->Snapshot();
		if (state.loaded && !state.opening) {
			SetDisplayMode(true, IsAudioVisible());
			auto const frame = state.summary.timecodes.FrameAtTime(static_cast<int>(milliseconds), agi::vfr::START);
			if (seek_diagnostic)
				seek_diagnostic({.timestamp = std::chrono::steady_clock::now(), .gesture_id = audio->Waveform().CurrentSeekGestureId(), .target_ms = milliseconds, .mapped_frame = frame, .video_generation = state.source_generation, .audio_generation = audio->Snapshot().source_generation});
			playback->Seek(frame);
		}
	});
	audio->SetRangeCallback([this]() -> std::optional<std::pair<std::int64_t, std::int64_t>> {
		if (auto const *line = this->document.ActiveLine())
			return std::pair{line->Start.GetMillisecond(), line->End.GetMillisecond()};
		return std::nullopt;
	});
	connections.emplace_back(document.AddContentChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); RefreshAudioMarkers(); }));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { audio->RefreshRangeState(); playback->RefreshRangeState(); RefreshAudioMarkers(); }));
	editor->SetVideoResolutionCallback([this]() -> std::optional<VideoResolution> {
		auto const& state = video->Snapshot();
		auto details = video->Details();
		return state.loaded && details ? std::optional(VideoResolution{.source_generation = state.source_generation, .width = state.width, .height = state.height, .source_matrix = details->source_matrix}) : std::nullopt;
	});
	editor->SetStopVideoCallback([this] { playback->Stop(); });
	editor->SetAlignToVideoCallbacks([this] { ShowAlignToVideo(); }, [this] { return CanAlignToVideo(); });
	editor->SetDisplayedVideoCallback([this]() -> std::optional<DisplayedVideoFrame> {
		auto const& state = video->Snapshot();
		if (!state.loaded || state.displayed_frame < 0)
			return std::nullopt;
		return DisplayedVideoFrame{.frame = state.displayed_frame, .timecodes = &state.summary.timecodes, .opening = state.opening, .frame_count = state.frame_count, .keyframes = &state.summary.keyframes, .presented = video->IsCurrentFrameDrawn() && !video->HasPresentationFailed()};
	});
	editor->SetTimingProcessorReferenceCallback([this] {
		auto const& state = video->Snapshot();
		return TimingProcessorReference{.timecodes = state.summary.timecodes,
										.keyframes = state.summary.keyframes,
										.frame_count = state.loaded ? state.frame_count : 0,
										.source_generation = state.source_generation};
	});
	// Frame timing needs the rate itself, not just a frame that happens to be shown.
	editor->SetExportVideoFramerate([this] {
		auto details = video->Details();
		return details ? details->fps : agi::vfr::Framerate{};
	});
	editor->SetTimecodesCallback([this]() -> agi::vfr::Framerate const * {
		auto const& state = video->Snapshot();
		return state.summary.timecodes.IsLoaded() ? &state.summary.timecodes : nullptr;
	});
	auto update_save_properties = [this] {
		this->document.SetGridViewState(editor->GetGrid()->FirstVisibleRow());
		if (timeline_pending || timeline_loading || (associated_files && !associated_files->ordinary_audio))
			return;
		auto const& state = video->Snapshot();
		this->document.SetTimelineFileReferences({.timecodes = state.timecodes_file, .keyframes = state.keyframes_file});
		auto media = this->document.GetMediaFileReferences();
		if (document_media_preserved || state.source_generation != document_video_generation)
			media.video = state.path;
		if (document_media_preserved || audio->Snapshot().source_generation != document_audio_generation)
			media.audio = audio->Snapshot().path;
		this->document.SetMediaFileReferences(media);
		if (state.loaded && media.video == state.path)
			this->document.SetVideoViewState(std::max(0, state.requested_frame), static_cast<int>(video->GetAspectMode()), video->GetAspectMode() == VideoAspectMode::Custom ? video->GetAspectRatio() : 0.0, video->GetZoom());
		else if (!state.loaded && state.source_generation != document_video_generation)
			this->document.SetVideoViewState(0, 0, 0, video->GetZoom());
	};
	editor->SetBeforeSaveCallback(update_save_properties);
	document.SetSaveEveryChangeCallbacks(std::move(update_save_properties), [this](auto const& message) { editor->ShowAutosaveStatus(message); });
	video->SetBeforeTimecodesChangeCallback([this] {
		preserved_timing_range = editor->GetTimingRange();
		timecodes_changing = true;
	});
	editor->SetEditorHeightRequestCallback([this](vl::vint extra) { layout->SetEditorExtraHeight(extra); });
	auto update_editor_height = [this](agi::OptionValue const& option) { layout->SetEditorPreferredHeight(option.GetInt()); };
	update_editor_height(*OPT_GET("Subtitle/Edit Box/Display Height"));
	connections.emplace_back(OPT_SUB("Subtitle/Edit Box/Display Height", update_editor_height));
	video->SetStateChangedCallback([this] {
		auto const& state = video->Snapshot();
		audio->SetVideoPosition(state.loaded && state.displayed_frame >= 0 ? std::optional<std::int64_t>(state.summary.timecodes.TimeAtFrame(state.displayed_frame)) : std::nullopt);
		// The command guards read the media host as well as the session state.
		RefreshMediaVisibility();
		if (timecodes_changing) {
			editor->RefreshTimingSource(preserved_timing_range);
			preserved_timing_range.reset();
			timecodes_changing = false;
		}
		else
			editor->RefreshVideoState();
		if (state.timing_revision != marker_timing_revision)
			RefreshAudioMarkers();
		playback->RefreshRangeState();
		if (video_size_pending)
			RefreshVideoSize();
		QueueVideoProperties();
		QueueAutomaticSceneChange();
		QueueAssociatedTimelineFiles();
		RefreshSecondarySubtitles();
	});
	video->SetViewportSizeChangedCallback([this] {
		requested_video_size = video->GetRequestedViewportSize();
		video_size_pending = true;
		RefreshVideoSize();
	});
	audio->SetStateChangedCallback([this] {
		RefreshMediaVisibility();
		editor->RefreshCommandPresentation();
		QueueAssociatedTimelineFiles();
	});
	video->BindVisualTools(document);
	connections.emplace_back(document.AddActiveLineChangedListener([this] { SeekActiveLine(); }));
	video->SetOpenedCallback([this] {
		ScheduleVideoProperties();
		ScheduleAutomaticSceneChange();
		RefreshAudioMarkers();
		SeekActiveLine();
		auto const& state = video->Snapshot();
		auto plan = video_session_ops::PlanPostOpen(state.summary,
													OPT_GET("Video/Open Audio")->GetBool(), audio->Snapshot().path, state.path);
		if (plan.auto_load_linked_audio && !(associated_files && associated_files->phase == AssociatedFiles::Phase::VideoOpening && associated_files->video_revision == state.open_revision)) {
			post_open_audio = PostOpenAudio{.video_revision = state.open_revision, .audio_revision = audio->Snapshot().open_revision};
			QueueAssociatedTimelineFiles();
		}
	});
	RefreshAudioMarkers();
	for (auto const *option : {"Audio/Inactive Lines Display Mode", "Audio/Display/Draw/Inactive Comments", "Audio/Display/Draw/Keyframes in Dialogue Mode"})
		connections.emplace_back(OPT_SUB(option, &WorkspaceWindow::RefreshAudioMarkers, this));
	connections.emplace_back(document.AddContentChangedListener([this] { ScheduleAssociatedTimelineFiles(); }));
	ScheduleAssociatedTimelineFiles();
	media_commands = std::make_unique<WorkspaceMediaCommands>(window, layout->GetMenuView(), document, *editor, *audio, *video, *playback, this->report_error, [this](bool video, bool audio) { SetDisplayMode(video, audio); }, [this] { return std::pair{IsVideoVisible(), IsAudioVisible()}; }, [this] { SetVideoDetached(!IsVideoDetached()); }, [this] { return IsVideoDetached(); });
	media_commands->SetSecondarySubtitleCommands({.open_external = [this] { OpenSecondarySubtitles(); },
												  .open_from_video = [this] { OpenSecondaryPath(video->Snapshot().path, true); },
												  .use_current_script = [this] { UseCurrentSecondaryScript(); },
												  .reload = [this] { ReloadSecondarySubtitles(); },
												  .cancel_load = [this] {
			secondary_loader->Cancel();
			secondary_choice.reset();
			media_commands->RefreshState();
			QueueAutomationRefresh(); },
												  .toggle_visibility = [] { OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool()); },
												  .ready = [this] { return SecondaryInputReady(); },
												  .can_open_from_video = [this] { auto const& state = video->Snapshot(); return state.loaded && !state.opening && IsMatroskaSubtitlePath(state.path); },
												  .has_external_source = [this] { return !secondary_subtitles->IsFollowingCurrentScript() && !secondary_subtitles->SourcePath().empty(); },
												  .following_current_script = [this] { return secondary_subtitles->IsFollowingCurrentScript(); },
												  .loading = [this] { return secondary_loader->IsLoading(); },
												  .visibility_enabled = [] { return OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool(); },
												  .sources = [this] { return SecondarySourceMenuItems(); }});
	secondary_watch = std::make_unique<SecondarySubtitleWatch>(std::move(secondary_timers), [this] { return SecondaryInputReady() && OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool(); }, [this](agi::fs::path const& path, std::uint64_t) {
			if (!secondary_subtitles->IsFollowingCurrentScript() && secondary_embedded_video.empty() && secondary_subtitles->SourcePath() == path)
				ReloadSecondarySubtitles(); }, [this](std::string const& message) { editor->ShowAutosaveStatus(message); });
	editor->SetBeforeCommandCallback([this] { video->FinishVisualInteraction(); });
	editor->SetTranslationPlayback({.ready = [this](bool wants_video) {
            if (wants_video) return video->Snapshot().loaded && !video->Snapshot().opening && !audio->Snapshot().opening;
            return audio->Snapshot().loaded && !audio->Snapshot().opening; },
									.play = [this](bool wants_video) {
            if (wants_video) { SetDisplayMode(true, IsAudioVisible()); playback->PlayLine(); }
            else audio->PlaySelection(); },
									.seek = [this](int time) { if (video->Snapshot().loaded && !video->Snapshot().opening) video->SeekTime(time); },
									.stop = [this] { playback->Stop(); },
									.stop_audio = [this] { audio->Stop(); }});
	audio->SetCommandCallback([this](std::string_view name) { editor->ExecuteCommand(std::string(name)); });
	auto closed = window.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
		this->startup_paths.clear();
		++input_generation;
		project_input.reset();
		secondary_subtitles->SetVisible(false);
		playback->Stop(PlaybackDiagnosticCause::Destruction);
		if (detached_video)
			HideVideoHost(*detached_video);
	});
	window_disconnect.emplace_back([this, closed] { this->window.WindowReadyToClose.Detach(closed); });
	auto enabled = window.EnabledChanged.AttachLambda([this](auto *, auto&) {
		agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
			QueueVideoProperties();
			QueueAutomaticSceneChange();
			QueueAssociatedTimelineFiles();
		});
	});
	window_disconnect.emplace_back([this, enabled] { this->window.EnabledChanged.Detach(enabled); });
	SetDisplayMode(false, false);
	AutomationSessionSettings automation_settings;
	automation_progress_observer = [this, weak = timeline_activation.GetLifetime()](GuiWindow *progress, agi::ui::WeakLifetime lifetime) {
		if (weak.expired())
			return;
		if (progress)
			automation_progress_windows.emplace_back(progress, std::move(lifetime));
		else if (!automation_progress_windows.empty())
			automation_progress_windows.pop_back();
	};
	automation_base_services = {.files = std::move(files),
								.background_runners = injected_background_runners ? background_runners : CreateBackgroundRunnerFactory(window, timeline_activation.GetLifetime(), automation_progress_observer),
								.notifications = CreateNotificationSink(window, timeline_activation.GetLifetime())};
	automation_settings.files = automation_base_services.files;
	automation_settings.clipboard = clipboard;
	automation_settings.background_runners = automation_base_services.background_runners;
	automation_settings.notifications = automation_base_services.notifications;
	automation_settings.ui_services = [this](Automation4::AutomationUiAnchor anchor) { return AutomationUiServices(anchor); };
	automation_settings.automation_base_directory = [] { return config::path->Decode(config::GetStringOptionOrDefault("Path/Automation/Base", "?data/automation")); };
	if (config::path) {
		automation_settings.automation_directory = config::path->Decode(config::GetStringOptionOrDefault("Path/Automation/Base", "?data/automation"));
		auto paths = config::GetStringOptionOrDefault("Path/Automation/Autoload", "?data/automation/autoload");
		for (auto directory : agi::Split(paths, '|')) {
			auto decoded = config::path->Decode(agi::str(directory));
			if (!decoded.empty())
				automation_settings.autoload_directories.push_back(std::move(decoded));
		}
	}
	automation_settings.ready = [this] { return AutomationMacroInputReady(); };
	automation_settings.export_ready = [this] {
		auto const& state = video->Snapshot();
		return editor->CanStartAutomationExport() && !state.opening && !state.scenechange_pending && !state.keypoint_pending && !audio->Snapshot().opening;
	};
	automation_settings.changed = [this] { InvalidateAutomationValidation(); };
	automation_settings.status = [this](std::string const& text) { editor->SetLastCommand(AutomationCaption(text)); };
	automation_settings.help = [] { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/automation_manager/", nullptr, nullptr, SW_SHOWNORMAL); };
	automation_settings.show_dialog = [this](Automation4::AutomationDialog& model) { ShowAutomationParameters(model); };
	automation_settings.text_extents = Automation4::CalculateAutomationTextExtents;
	automation_settings.visual_guides = [this]() -> std::optional<Automation4::AutomationVisualGuideSnapshot> {
		auto const& state = video->Snapshot();
		auto const *file = this->document.ReadOnlyFile();
		if (!state.loaded || state.opening || !file)
			return std::nullopt;
		auto source = video->GuideSnapshot();
		Automation4::AutomationVisualGuideSnapshot result;
		result.available = true;
		result.generation = source.generation;
		result.frame = state.displayed_frame;
		file->GetResolution(ScriptResolutionType::PlayRes, result.script_width, result.script_height);
		result.frame_width = state.width;
		result.frame_height = state.height;
		result.selected_id = std::move(source.selected_id);
		result.last_measurement_id = std::move(source.last_measurement_id);
		result.guides.reserve(source.guides.size());
		for (auto const& guide : source.guides)
			result.guides.push_back(Automation4::ToAutomationVisualGuide(guide));
		return result;
	};
	automation_settings.capture_media = [this] {
		auto const& state = video->Snapshot();
		AutomationSessionMediaSnapshot result;
		result.fps = state.summary.timecodes;
		result.state.has_video = state.loaded;
		result.state.has_audio = audio->Snapshot().loaded;
		result.state.video_width = state.width;
		result.state.video_height = state.height;
		result.state.video_aspect_ratio = video->GetAspectRatio();
		result.state.video_aspect_ratio_type = static_cast<int>(video->GetAspectMode());
		result.state.has_timecodes = state.summary.timecodes.IsLoaded();
		result.state.has_keyframes = !state.summary.keyframes.empty();
		result.state.keyframes = state.summary.keyframes;
		if (auto range = editor->GetTimingRange()) {
			result.state.has_audio_selection = result.state.has_audio;
			result.state.audio_selection_begin = static_cast<int>(range->first);
			result.state.audio_selection_end = static_cast<int>(range->second);
		}
		return result;
	};
	automation_settings.focus_editor = [this] { editor->GetTextEditor()->SetFocused(); return true; };
	automation_settings.scroll_audio = [this](int time) {
		if (!audio->Snapshot().loaded)
			return false;
		auto const& view = audio->Waveform().Snapshot();
		auto const span = view.viewport_end_ms - view.viewport_start_ms;
		auto const first = std::max<std::int64_t>(0, time - span / 2);
		audio->Waveform().SetViewport(first, first + span);
		return true;
	};
	automation_settings.editor_cursor = [this]() -> std::optional<Automation4::AutomationSubtitleEditBoxCursor> {
		auto selection = editor->GetAutomationSelection();
		return Automation4::AutomationSubtitleEditBoxCursor{.start = selection.first, .stop = selection.second};
	};
	automation_settings.set_editor_cursor = [this](int position, bool after) { auto offset = position > 0 ? position - 1 + (after ? 1 : 0) : 0; return editor->SetAutomationSelection(offset, offset); };
	automation_settings.set_editor_selection = [this](int start, int stop) { return editor->SetAutomationSelection(start, stop); };
	automation = std::make_unique<AutomationSession>(document, std::move(automation_settings));
	if (!Automation4::AutomationEngineRegistry::FindEngine("Lua"))
		Automation4::AutomationEngineRegistry::Register(std::make_unique<Automation4::LuaAutomationEngine>());
	automation_document = document.ReadOnlyFile();
	editor->SetSaveAsCallback([this](agi::fs::path const& destination) { automation->SaveAs(destination); });
	editor->SetAutomationExport([this] { return automation->ExportContext(); });
	editor->SetExternalCommandsBlocked([this] { return !this->startup_paths.empty() || (project_input && !input_handoff) || AutomationBlocksInput(); });
	connections.emplace_back(document.AddContentChangedListener([this] {
		if (automation_document != this->document.ReadOnlyFile()) {
			automation_document = this->document.ReadOnlyFile();
			if (automation_initialized)
				automation->DocumentAdopted();
		}
		InvalidateAutomationValidation();
	}));
	connections.emplace_back(document.AddActiveLineChangedListener([this] { InvalidateAutomationValidation(); }));
	connections.emplace_back(document.AddSelectedSetChangedListener([this] { InvalidateAutomationValidation(); }));
	media_commands->SetAutomationRefresh([this] {
		// Lua validation and native popup updates stay outside editor publication.
		auto const idle = AutomationCommandsIdle();
		if (UpdateAutomationMenuRows(idle) || (idle && automation_validation_pending && AutomationMacroInputReady()))
			QueueAutomationRefresh();
	});
	auto opening = layout->GetAutomationMenu()->BeforeSubMenuOpening.AttachLambda([this](auto *, auto&) {
		try {
			RefreshAutomationMenu(true);
		}
		catch (...) {
			if (this->report_error)
				this->report_error(std::current_exception());
		}
	});
	window_disconnect.emplace_back([this, opening] { layout->GetAutomationMenu()->BeforeSubMenuOpening.Detach(opening); });
	auto toolbar = std::find_if(editor->GetMainToolbarButtons().begin(), editor->GetMainToolbarButtons().end(), [](auto const& item) { return item.first == "am/meta"; });
	if (toolbar != editor->GetMainToolbarButtons().end()) {
		auto *button = toolbar->second;
		button->SetEnabled(false);
		auto command = std::make_shared<std::string>();
		auto *events = button->GetBoundsComposition()->GetEventReceiver();
		auto down = events->mouseDown.AttachLambda([command](auto *, GuiMouseEventArgs& args) {
			*command = args.ctrl ? (args.shift ? "am/reload" : "am/reload/autoload") : "am/manager";
		});
		auto leave = events->mouseLeave.AttachLambda([command](auto *, auto&) { command->clear(); });
		auto up = events->mouseUp.AttachLambda([command](auto *, auto&) { command->clear(); });
		auto blur = events->lostFocus.AttachLambda([command](auto *, auto&) { command->clear(); });
		auto key = events->keyDown.AttachLambda([command](auto *, auto&) { command->clear(); });
		auto clicked = button->Clicked.AttachLambda([this, command](auto *, auto&) {
			auto name = std::exchange(*command, {});
			editor->ExecuteCommand(name.empty() ? "am/meta" : name);
		});
		window_disconnect.emplace_back([events, button, down, leave, up, blur, key, clicked] {
			events->mouseDown.Detach(down);
			events->mouseLeave.Detach(leave);
			events->mouseUp.Detach(up);
			events->lostFocus.Detach(blur);
			events->keyDown.Detach(key);
			button->Clicked.Detach(clicked);
		});
	}
	UpdateAutomationMenuRows(AutomationCommandsIdle());
	editor->SetWorkspaceCommands({
		.key_context = [this] { return media_commands->KeyboardContext(); },
		.raw_key = [this](NativeWindowKeyInfo const& info) { return &video->GetWindow() == &this->window && video->HandleMeasureKey(info); },
		.describe = [this](std::string_view name) {
			auto descriptor = DescribeAutomationCommand(name);
			return descriptor ? std::move(descriptor) : media_commands->DescribeCommand(name);
		},
		.catalog = [this] {
			auto catalog = media_commands->GetCommandCatalog();
			for (auto const& row : automation_menu_rows)
				if (!row.id.empty())
					catalog.emplace(row.id, DescribeGacCommand(row.id, row.name, false, row.help));
			catalog.emplace("am/meta", catalog.at("am/manager"));
			catalog.emplace("am/reload/autoload", *DescribeAutomationCommand("am/reload/autoload"));
			return catalog;
		},
		.query = [this](std::string_view name) {
			auto const state = QueryAutomationCommand(name);
			return state.exists ? state : media_commands->QueryCommand(name);
		},
		.execute = [this](std::string const& name, bool repeat) { return ExecuteAutomationCommand(name, repeat) || media_commands->Execute(name, repeat); }});
	editor->RefreshCommandPresentation();
	auto opened = window.WindowOpened.AttachLambda([this](auto *, auto&) { QueueAutomationInitialize(); });
	window_disconnect.emplace_back([this, opened] { this->window.WindowOpened.Detach(opened); });
	if (window.GetNativeWindow() && window.GetNativeWindow()->IsVisible())
		QueueAutomationInitialize();
	QueueAutomationRefresh();
	editor->SetDocumentAdoptCallback([this](SubtitleDocument&& loaded, SubtitleAdoptionPolicy policy) {
		if (policy == SubtitleAdoptionPolicy::OrdinaryOpen) {
			this->document.Adopt(std::move(loaded), false);
			return;
		}
		preserving_media_replacement = true;
		discord_presence->SetPreserveDocumentReplacement(true);
		auto restore = agi::make_scope_exit([this] {
			preserving_media_replacement = false;
			discord_presence->SetPreserveDocumentReplacement(false);
		});
		this->document.Adopt(std::move(loaded), policy == SubtitleAdoptionPolicy::ExternalReload);
	});
	external_file_changes = std::make_unique<ExternalFileChanges>(document, GetUiTimerHost(), timeline_interactions, [this] { return editor->ReadyForExternalFilePrompt() && !timeline_pending && !timeline_loading && !associated_files && !secondary_restore && !secondary_loader->IsLoading(); }, [this] { return editor->HasExternalReloadEdits(); }, [this] { editor->ReloadExternalFile(); }, [this](auto const& message) { editor->ShowAutosaveStatus(message); });
	auto *secondary_toggle = layout->GetVideoPanelView().secondary_subtitles;
	secondary_toggle->SetEnabled(true);
	secondary_toggle->SetSelected(OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool());
	auto secondary_clicked = secondary_toggle->Clicked.AttachLambda([this](auto *, auto&) {
		editor->ExecuteCommand("video/secondary_subtitles/toggle");
	});
	window_disconnect.emplace_back([secondary_toggle, secondary_clicked] { secondary_toggle->Clicked.Detach(secondary_clicked); });
	connections.emplace_back(OPT_SUB("Video/Secondary Subtitles/Enabled", [this, secondary_toggle](agi::OptionValue const& option) {
		++secondary_visibility_revision;
		secondary_toggle->SetSelected(option.GetBool());
		RefreshSecondarySubtitles();
	}));
	native_file_drop = std::make_unique<NativeFileDropTarget>(window, [this, weak = timeline_activation.GetLifetime()](std::vector<agi::fs::path> paths) {
		if (weak.expired() || !automation_initialized || project_input || editor->CommandsBlocked())
			return;
		OpenInputs(std::move(paths)); }, this->report_error);
}

void WorkspaceWindow::QueueAutomationInitialize() {
	if (automation_initialized || automation_initialization_queued)
		return;
	automation_initialization_queued = true;
	agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
		try {
			automation->Initialize();
		}
		catch (...) {
			if (report_error)
				report_error(std::current_exception());
		}
		automation_initialized = true;
		automation_initialization_queued = false;
		auto paths = std::exchange(startup_paths, {});
		if (paths.size() == 1 && !aegisub::project_input::IsStandaloneMediaStartup(paths.front(), startup_media))
			editor->OpenPath(std::move(paths.front()));
		else
			OpenInputs(std::move(paths));
		QueueAutomationRefresh();
	});
}

void WorkspaceWindow::QueueAutomationRefresh() {
	if (!automation || automation_refresh_queued)
		return;
	automation_refresh_queued = true;
	agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
		automation_refresh_queued = false;
		try {
			RefreshAutomationMenu();
		}
		catch (...) {
			if (report_error)
				report_error(std::current_exception());
		}
	});
}

bool WorkspaceWindow::AutomationCommandsIdle() const {
	return automation_initialized && automation && !automation->Busy() && !editor->CommandsBlocked() &&
		   !video->IsDialogOpen() && !video->Snapshot().opening && !audio->Snapshot().opening;
}

bool WorkspaceWindow::AutomationMacroInputReady() const {
	auto const& state = video->Snapshot();
	return editor->CanRunAutomation() && !state.opening && !state.scenechange_pending && !state.keypoint_pending && !audio->Snapshot().opening;
}

void WorkspaceWindow::InvalidateAutomationValidation() {
	automation_validation_pending = true;
	QueueAutomationRefresh();
}

void WorkspaceWindow::RefreshAutomationValidation() {
	if (!automation_validation_pending || !AutomationCommandsIdle())
		return;
	bool const ready = AutomationMacroInputReady();
	// Keep the catalog available while draft input prevents running validators.
	automation_macros = automation->Macros(ready);
	automation_validation_pending = !ready;
}

bool WorkspaceWindow::UpdateAutomationMenuRows(bool idle) {
	auto *debug_service = config::automation_debug_service;
	bool const debug_enabled = debug_service && debug_service->IsEnabled();
	std::string debug_label = debug_enabled ? _("Live Debug: Enabled") : (debug_service ? _("Live Debug: Disabled") : _("Live Debug: Unavailable"));
	if (debug_enabled) {
		auto const endpoint = debug_service->GetEndpoint();
		if (endpoint.available)
			debug_label += " (" + endpoint.host + ":" + std::to_string(endpoint.port) + ")";
	}
	std::vector<AutomationMacroRow> rows{
		{.id = "am/manager", .name = _("Automation Manager..."), .help = _("Manage local and autoload scripts"), .enabled = idle},
		{.id = "am/reload", .name = _("Reload All Scripts"), .help = _("Reload local and autoload scripts"), .enabled = idle},
		{.id = "am/debug/toggle", .name = std::move(debug_label), .help = _("Enable or disable live automation debug mode in the running Aegisub process"),
		 .enabled = idle && debug_service, .checked = debug_enabled}};
	if (automation_macros.empty())
		rows.push_back({.id = "", .name = _("No automation macros loaded"), .help = "", .enabled = false});
	else {
		bool const can_run_macros = idle && AutomationMacroInputReady();
		for (auto row : automation_macros) {
			row.enabled = row.enabled && can_run_macros;
			rows.push_back(std::move(row));
		}
	}
	if (std::ranges::equal(rows, automation_menu_rows, [](auto const& left, auto const& right) {
			return left.id == right.id && left.name == right.name && left.help == right.help &&
				   left.enabled == right.enabled && left.checked == right.checked;
		}))
		return false;
	if (!std::ranges::equal(rows, automation_menu_rows, [](auto const& left, auto const& right) {
		return left.id == right.id && left.name == right.name && left.help == right.help;
	}))
		editor->InvalidateCommandCatalog();
	automation_menu_rows = std::move(rows);
	automation_menu_dirty = true;
	return true;
}

void WorkspaceWindow::RefreshAutomationMenu(bool validate) {
	if (validate)
		automation_validation_pending = true;
	RefreshAutomationValidation();
	bool const rows_changed = UpdateAutomationMenuRows(AutomationCommandsIdle());
	if (automation_menu_dirty) {
		layout->SetAutomationItems(automation_menu_rows, [this, weak = timeline_activation.GetLifetime()](std::string const& id) {
			agi::ui::MainAsyncIfAlive(weak, [this, id = std::string(id)] { editor->ExecuteCommand(id); });
		});
		automation_menu_dirty = false;
	}
	if (automation_manager && automation_manager->IsOpen())
		automation_manager->Refresh();
	if (rows_changed)
		editor->RefreshCommandPresentation();
}

void WorkspaceWindow::ShowAutomationManager() {
	automation_manager = std::make_unique<AutomationManagerDialog>(automation->ManagerActions(), [this] { QueueAutomationRefresh(); });
	automation_manager->Show(window);
	QueueAutomationRefresh();
}

std::pair<GuiWindow *, agi::ui::WeakLifetime> WorkspaceWindow::AutomationOwner(Automation4::AutomationUiAnchor anchor) {
	GuiWindow *owner = &window;
	auto lifetime = timeline_activation.GetLifetime();
	if (anchor.native_parent) {
		auto *dialog = editor->GetExportDialog();
		if (!dialog || !dialog->IsOpen() || dialog->GetWindow() != anchor.native_parent)
			throw agi::UserCancelException(_("Automation owner is no longer available"));
		owner = dialog->GetWindow();
		lifetime = dialog->GetLifetime();
	}
	else if (!automation_progress_windows.empty()) {
		owner = automation_progress_windows.back().first;
		lifetime = automation_progress_windows.back().second;
	}
	else if (automation_manager && automation_manager->IsOpen()) {
		owner = automation_manager->GetWindow();
		lifetime = automation_manager->GetLifetime();
	}
	else if (auto *dialog = editor->GetExportDialog(); dialog && dialog->IsOpen()) {
		owner = dialog->GetWindow();
		lifetime = dialog->GetLifetime();
	}
	if (lifetime.expired() || !owner->GetEnabled())
		throw agi::UserCancelException(_("Automation owner is unavailable"));
	return {owner, lifetime};
}

AutomationSessionUiServices WorkspaceWindow::AutomationUiServices(Automation4::AutomationUiAnchor anchor) {
	auto [owner, lifetime] = AutomationOwner(anchor);
	if (owner == &window)
		return automation_base_services;
	return {.files = CreateFileDialogService(*owner, lifetime),
			.background_runners = CreateBackgroundRunnerFactory(*owner, lifetime, automation_progress_observer),
			.notifications = CreateNotificationSink(*owner, lifetime)};
}

void WorkspaceWindow::ShowAutomationParameters(Automation4::AutomationDialog& model) {
	auto [owner, owner_lifetime] = AutomationOwner();
	auto completed = std::make_shared<bool>(false);
	automation_parameters = std::make_unique<AutomationParameterDialog>(model, [completed] { *completed = true; });
	automation_parameters->Show(*owner);
	try {
		while (!*completed && automation_parameters->IsOpen()) {
			if (!GetApplication()->RunOneCycle()) {
				automation_parameters->Cancel();
				PostQuitMessage(0);
				break;
			}
			if (!timeline_activation.IsActive() || owner_lifetime.expired()) {
				automation_parameters->Cancel();
				break;
			}
		}
	}
	catch (...) {
		automation_parameters->Cancel();
		automation_parameters.reset();
		throw;
	}
	automation_parameters.reset();
}

std::optional<CommandDescriptor> WorkspaceWindow::DescribeAutomationCommand(std::string_view name) const {
	if (name == "am/reload/autoload")
		return DescribeGacCommand(name, _("Rescan Autoload Directory"));
	if (name == "am/meta")
		name = "am/manager";
	auto const row = std::ranges::find(automation_menu_rows, name, &AutomationMacroRow::id);
	if (!QueryAutomationCommand(name).exists || row == automation_menu_rows.end())
		return {};
	return DescribeGacCommand(row->id, row->name, false, row->help);
}

EditorCommandState WorkspaceWindow::QueryAutomationCommand(std::string_view name) const {
	if (name == "am/meta" || name == "am/manager" || name == "am/reload" || name == "am/reload/autoload")
		return {.exists = true, .enabled = AutomationCommandsIdle()};
	if (name == "am/debug/toggle") {
		auto *service = config::automation_debug_service;
		return {.exists = true, .enabled = service && AutomationCommandsIdle(), .checked = service && service->IsEnabled()};
	}
	if (!automation || !automation->HasMacro(name))
		return {};
	auto const row = std::ranges::find(automation_macros, name, &AutomationMacroRow::id);
	return {.exists = true,
			.enabled = row != automation_macros.end() && row->enabled && AutomationCommandsIdle() && AutomationMacroInputReady(),
			.checked = row != automation_macros.end() && row->checked};
}

bool WorkspaceWindow::ExecuteAutomationCommand(std::string const& name, bool repeat) {
	if (!QueryAutomationCommand(name).exists)
		return false;
	if (repeat)
		return true;
	try {
		bool const macro = automation->HasMacro(name);
		if (macro)
			RefreshAutomationValidation();
		if (!QueryAutomationCommand(name).enabled)
			return true;
		video->FinishVisualInteraction();
		if (macro)
			RefreshAutomationValidation();
		if (!QueryAutomationCommand(name).enabled)
			return true;
		if (name == "am/debug/toggle") {
			auto const result = Automation4::ToggleAutomationDebugService(config::automation_debug_service);
			if (result.show_error)
				throw std::runtime_error(result.message);
			editor->SetLastCommand(AutomationCaption(result.message));
		}
		else if (name == "am/manager" || name == "am/meta")
			ShowAutomationManager();
		else if (name == "am/reload/autoload")
			automation->ReloadAutoload();
		else if (name == "am/reload") {
			automation->ReloadAutoload();
			automation->DocumentAdopted();
		}
		else {
			playback->Stop(PlaybackDiagnosticCause::UserCommand);
			automation->RunMacro(name);
			editor->RefreshAfterAutomation();
		}
	}
	catch (...) {
		if (report_error)
			report_error(std::current_exception());
	}
	QueueAutomationRefresh();
	return true;
}

vl::presentation::controls::GuiToolstripButton *WorkspaceWindow::GetAutomationMenu() const { return layout->GetAutomationMenu(); }

void WorkspaceWindow::SetSeekDiagnosticCallback(std::function<void(WorkspaceSeekEvent const&)> callback) {
	seek_diagnostic = std::move(callback);
}

bool WorkspaceWindow::CanAlignToVideo() const {
	auto const& state = video->Snapshot();
	return editor->CanAlignToVideoInput() &&
		   state.loaded && !state.opening && !state.scenechange_pending && !state.keypoint_pending &&
		   state.requested_frame >= 0 && state.summary.timecodes.IsLoaded() && !video->HasPresentationFailed() &&
		   (!align_dialog || !align_dialog->IsOpen());
}

void WorkspaceWindow::ShowAlignToVideo() {
	if (!CanAlignToVideo())
		return;
	playback->Stop(PlaybackDiagnosticCause::UserCommand);
	video->CancelColorPick();
	auto const& state = video->Snapshot();
	auto const frame = state.requested_frame;
	auto const source_generation = state.source_generation;
	auto const timing_revision = state.timing_revision;
	auto const fps = state.summary.timecodes;
	fps.CheckedTimeAtFrame(frame, agi::vfr::EXACT);
	auto preview = video->AlignmentPreviewFrame(frame);
	if (!preview)
		throw agi::InvalidInputException(_("Could not retrieve a CPU-readable frame for key-point alignment."));
	auto const revision = document.Revision();
	auto const line_id = document.ActiveLine()->Id;
	auto const text = document.ActiveText();
	auto const intent = ++align_intent;
	auto const weak = timeline_activation.GetLifetime();
	align_dialog = std::make_unique<AlignToVideoDialog>(std::move(preview), [this, weak, intent, frame, source_generation, timing_revision, fps, revision, line_id, text](AlignToVideoParameters const& parameters) {
			if (weak.expired() || intent != align_intent)
				return false;
			auto const& current = video->Snapshot();
			if (!current.loaded || current.opening || current.source_generation != source_generation || current.timing_revision != timing_revision) {
				align_dialog->Finish(_("The video has changed. Reopen the align tool and select the key point again."));
				return false;
			}
			KeyPointRangeScanRequest request{.frame = frame, .x = parameters.x, .y = parameters.y,
				.r = parameters.color.r, .g = parameters.color.g, .b = parameters.color.b,
				.tolerance = static_cast<unsigned char>(parameters.tolerance), .scan_step = 1, .bounds_tolerance = 5,
				.detect_fade = parameters.detect_fade};
			if (parameters.detect_fade) {
				auto const anchor = static_cast<std::int64_t>(fps.CheckedTimeAtFrame(frame, agi::vfr::EXACT));
				auto const before = static_cast<std::int64_t>(frame) - fps.CheckedFrameAtTime(anchor - 2000, agi::vfr::EXACT);
				auto const after = static_cast<std::int64_t>(fps.CheckedFrameAtTime(anchor + 2000, agi::vfr::EXACT)) - frame;
				request.max_fade_frames = static_cast<int>(std::clamp(std::max({before, after, std::int64_t{1}}), std::int64_t{1}, std::int64_t{240}));
			}
			return video->FindKeyPointRange(request,
				[this, weak, intent, source_generation, timing_revision, fps, revision, line_id, text, round = parameters.round_fade_times](VideoKeyPointScanCompletion completion) {
					if (weak.expired() || intent != align_intent || !align_dialog || !align_dialog->IsOpen())
						return;
					try {
						if (completion.error)
							std::rethrow_exception(completion.error);
						auto const& current = video->Snapshot();
						if (!current.loaded || current.source_generation != source_generation || current.timing_revision != timing_revision ||
							completion.source_generation != source_generation || completion.timing_revision != timing_revision)
							throw agi::InvalidInputException(_("The video has changed. Reopen the align tool and select the key point again."));
						if (!completion.result || completion.result->status != KeyPointRangeScanStatus::Success) {
							auto const status = completion.result ? completion.result->status : KeyPointRangeScanStatus::InvalidRequest;
							throw agi::InvalidInputException(status == KeyPointRangeScanStatus::AnchorMismatch
																 ? _("Selected position and color are not within tolerance!")
															 : status == KeyPointRangeScanStatus::FrameUnavailable
																 ? _("Could not retrieve a CPU-readable frame for key-point alignment.")
																 : _("Could not scan the requested key point range."));
						}
						auto const& scan = *completion.result;
						auto const timing = align_video_fade::BuildAssFadeTiming(fps, scan.left, scan.right, scan.fade_in_end, scan.fade_out_start, scan.fade_in_detected, scan.fade_out_detected);
						auto updated_text = text;
						if (completion.request.detect_fade && (scan.fade_in_detected || scan.fade_out_detected)) {
							auto const tags = round ? align_video_fade::RoundAssFadeTimingToCentiseconds(timing) : timing;
							updated_text = align_video_fade::ApplyAssFade(text, tags.end_ms - tags.start_ms, tags.fade_in_ms, tags.fade_out_ms).text;
						}
						document.ApplyVideoAlignment(revision, line_id, timing.start_ms, timing.end_ms, updated_text);
						editor->RefreshAfterVideoAlignment();
						align_dialog->Finish({});
					}
					catch (agi::Exception const& error) { align_dialog->Finish(error.GetMessage()); }
					catch (std::exception const& error) { align_dialog->Finish(error.what()); }
					catch (...) {
						align_dialog->Finish(_("Could not align the subtitle to the video."));
					}
				}); }, [this, weak, intent] { if (!weak.expired() && intent == align_intent) editor->RefreshVideoCommandState(); }, report_error);
	align_dialog->Show(window);
	editor->RefreshVideoCommandState();
}

std::string WorkspaceWindow::GetDiscordStatus() const {
	return discord_presence->GetStatus();
}

WorkspaceWindow::~WorkspaceWindow() {
	native_file_drop.reset();
	timeline_activation.Deactivate();
	++secondary_intent;
	secondary_watch.reset();
	// Closing modal choices can synchronously refresh commands, so the joined
	// loader must outlive those callbacks until the workspace members retire.
	secondary_loader->CancelAndWait();
	secondary_choice.reset();
	++input_generation;
	input_destination.reset();
	project_input.reset();
	startup_paths.clear();
	video->SetVisualEditCallbacks({}, {});
	editor->SetDiscordStatusProvider({});
	discord_presence->Shutdown();
	external_file_changes.reset();
	editor->SetDocumentAdoptCallback({});
	document.SetSaveEveryChangeCallbacks({}, {});
	autosave.reset();
	media_commands->SetAutomationRefresh({});
	editor->SetWorkspaceCommands({});
	video_property_choice.reset();
	video_properties.reset();
	editor->SetExternalCommandsBlocked({});
	editor->SetSaveAsCallback({});
	editor->SetAutomationExport({});
	if (automation_parameters)
		automation_parameters->Cancel();
	automation_parameters.reset();
	if (automation_manager)
		automation_manager->Close();
	automation_manager.reset();
	automation.reset();
	editor->SetAlignToVideoCallbacks({}, {});
	video->CancelKeyPointRange();
	align_dialog.reset();
	editor->SetBeforeSaveCallback({});
	editor->SetBeforeCommandCallback({});
	for (auto const& disconnect : window_disconnect)
		disconnect();
	detached_keyboard.reset();
	docked_repaint.reset();
	editor->SetTranslationPlayback({});
	editor->SetStylingAssistantMedia({});
	editor->SetTimingProcessorReferenceCallback({});
	editor->SetDisplayedVideoCallback({});
	audio->SetCommandCallback({});
	media_commands.reset();
	connections.clear();
	editor->SetStopVideoCallback({});
	editor->SetTimingStateChangedCallback({});
	audio->SetTimingCallbacks({}, {});
	audio->SetTimingEditCallback({});
	audio->SetStateChangedCallback({});
	video->SetOpenedCallback({});
	video->SetStateChangedCallback({});
	video->SetViewportSizeChangedCallback({});
	video->SetSeekCallback({});
	video->SetBeforeSourceChangeCallback({});
	video->SetBeforeTimecodesChangeCallback({});
	video->SetTransportCallbacks({}, {}, {});
	secondary_subtitles.reset();
	audio->SetBeforeCommandCallback({});
	audio->SetSeekCallback({});
	playback.reset();
	// The edit box holds no session of its own; unmount the pane it picks from
	// before the pane goes.
	editor->SetVideoColorPick({}, {});
	// Stop media producers before destroying editor callbacks; AppRuntime remains
	// installed until the owner has joined the subtitle loader and drained jobs.
	audio.reset();
	video.reset();
	if (detached_video) {
		auto *bounds = video_content->GetBoundsComposition();
		auto *destination = layout->GetVideoMount();
		auto *parent = bounds->GetParent();
		if (parent != destination->GetContainerComposition()) {
			if (parent)
				parent->RemoveChild(bounds);
			destination->AddChild(video_content);
		}
	}
	detached_video.reset();
	editor.reset();
}

void WorkspaceWindow::ScheduleAssociatedTimelineFiles() {
	if (timeline_document == document.ReadOnlyFile())
		return;
	if (project_input && project_input->phase == InputPhase::Resources)
		project_input.reset();
	timeline_document = document.ReadOnlyFile();
	document_media_preserved = preserving_media_replacement;
	++timeline_document_generation;
	post_open_audio.reset();
	document_video_generation = video->Snapshot().source_generation;
	document_audio_generation = audio->Snapshot().source_generation;
	document_video_open_revision = video->Snapshot().open_revision;
	document_audio_open_revision = audio->Snapshot().open_revision;
	CancelAssociatedFiles();
	++secondary_intent;
	secondary_restore.reset();
	secondary_loader->Cancel();
	secondary_choice.reset();
	if (preserving_media_replacement)
		return;
	if (secondary_watch)
		secondary_watch->Clear();
	secondary_embedded_video.clear();
	secondary_embedded_generation = 0;
	secondary_selection = {};
	// Adopting a primary document must not erase its not-yet-restored UI metadata.
	secondary_subtitles->FollowCurrentScript(document);
	RememberSecondarySource({.kind = SecondarySourceKind::CurrentScript});
	timeline_pending = true;
	QueueAssociatedTimelineFiles();
}

void WorkspaceWindow::SetAutomaticSceneChangeEnabled(bool enabled) {
	automatic_scenechange_enabled = enabled;
	if (!enabled && !automatic_scenechange_starting && !automatic_scenechange_running) {
		automatic_scenechange_pending = false;
	}
	QueueAutomaticSceneChange();
	QueueAssociatedTimelineFiles();
}

void WorkspaceWindow::ScheduleAutomaticSceneChange() {
	auto const& state = video->Snapshot();
	automatic_scenechange_generation = state.source_generation;
	automatic_scenechange_keyframe_revision = state.keyframe_revision;
	automatic_scenechange_pending = automatic_scenechange_enabled && state.scenechange_available;
	automatic_scenechange_running = false;
	QueueAutomaticSceneChange();
}

void WorkspaceWindow::RefreshAutomaticSceneChange() {
	if (automatic_scenechange_starting)
		return;
	auto const& state = video->Snapshot();
	if ((automatic_scenechange_pending || automatic_scenechange_running) &&
		(!state.loaded || state.source_generation != automatic_scenechange_generation ||
		 (automatic_scenechange_pending && state.keyframe_revision != automatic_scenechange_keyframe_revision))) {
		automatic_scenechange_pending = false;
		automatic_scenechange_running = false;
	}
	if (automatic_scenechange_running && !state.scenechange_pending) {
		automatic_scenechange_running = false;
	}
}

void WorkspaceWindow::QueueAutomaticSceneChange() {
	RefreshAutomaticSceneChange();
	if (video_properties || !automatic_scenechange_pending || automatic_scenechange_queued || automatic_scenechange_starting ||
		timeline_loading || (associated_files && associated_files->phase == AssociatedFiles::Phase::VideoOpening) || !window.GetEnabled() || PostOpenCommandsBlocked() ||
		video->Snapshot().opening || video->IsDialogOpen())
		return;
	automatic_scenechange_queued = true;
	agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
		automatic_scenechange_queued = false;
		RefreshAutomaticSceneChange();
		if (video_properties || !automatic_scenechange_pending || timeline_loading || (associated_files && associated_files->phase == AssociatedFiles::Phase::VideoOpening) || !window.GetEnabled() ||
			PostOpenCommandsBlocked() || video->Snapshot().opening || video->IsDialogOpen()) {
			QueueAssociatedTimelineFiles();
			return;
		}
		auto const weak = timeline_activation.GetLifetime();
		auto const generation = automatic_scenechange_generation;
		automatic_scenechange_pending = false;
		automatic_scenechange_starting = true;
		auto finish = agi::make_scope_exit([this, weak, generation] {
			if (weak.expired())
				return;
			automatic_scenechange_starting = false;
			if (generation == automatic_scenechange_generation) {
				automatic_scenechange_running = video->Snapshot().source_generation == generation && video->Snapshot().scenechange_pending;
			}
			QueueAutomaticSceneChange();
			QueueAssociatedTimelineFiles();
		});
		video->GenerateSceneChangeKeyframes(true);
	});
}

bool WorkspaceWindow::CanLoadAssociatedTimelineFiles() const {
	if (video_properties || timeline_loading || !window.GetEnabled() || PostOpenCommandsBlocked() || video->IsDialogOpen())
		return false;
	if (post_open_audio)
		return !video->Snapshot().opening && !audio->Snapshot().opening && IsAutomaticSceneChangeComplete() && !video->Snapshot().scenechange_pending;
	if (associated_files) {
		if (associated_files->phase == AssociatedFiles::Phase::VideoOpening)
			return !video->Snapshot().opening || video->Snapshot().open_revision != associated_files->video_revision;
		if (associated_files->phase == AssociatedFiles::Phase::AudioOpening)
			return !audio->Snapshot().opening || audio->Snapshot().open_revision != associated_files->audio_revision;
		return !video->Snapshot().opening && IsAutomaticSceneChangeComplete() && !video->Snapshot().scenechange_pending &&
			   (!associated_files->loaded_video || video->CanSetAspectRatio() || video->HasPresentationFailed() || !video->Snapshot().last_frame_error.empty());
	}
	return timeline_pending && !video->Snapshot().opening && !audio->Snapshot().opening &&
		   IsAutomaticSceneChangeComplete() && !video->Snapshot().scenechange_pending;
}

void WorkspaceWindow::QueueAssociatedTimelineFiles() {
	if (!timeline_loading && post_open_audio &&
		(!video->Snapshot().loaded || video->Snapshot().open_revision != post_open_audio->video_revision || audio->Snapshot().open_revision != post_open_audio->audio_revision))
		post_open_audio.reset();
	if (timeline_pending && !timeline_loading && !associated_files &&
		(video->Snapshot().open_revision != document_video_open_revision || audio->Snapshot().open_revision != document_audio_open_revision))
		timeline_pending = false;
	if (!timeline_loading && associated_files) {
		auto const& pending = *associated_files;
		bool const video_changed = pending.phase != AssociatedFiles::Phase::VideoOpening && video->Snapshot().open_revision != pending.video_revision;
		bool const audio_changed = pending.phase != AssociatedFiles::Phase::AudioOpening && audio->Snapshot().open_revision != pending.audio_revision;
		if (video_changed || audio_changed)
			CancelAssociatedFiles();
	}
	if (timeline_queued || (!CanLoadAssociatedTimelineFiles() && !(secondary_restore && SecondaryInputReady())))
		return;
	timeline_queued = true;
	agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
		timeline_queued = false;
		try {
			if (CanLoadAssociatedTimelineFiles())
				LoadAssociatedTimelineFiles();
			else
				RestoreSecondarySubtitles();
		}
		catch (...) {
			secondary_restore.reset();
			CancelAssociatedFiles();
			project_input.reset();
			if (report_error)
				report_error(std::current_exception());
		}
	});
}

void WorkspaceWindow::CancelAssociatedFiles() {
	if (!associated_files)
		return;
	auto const previous = *associated_files;
	associated_files.reset();
	if (previous.phase == AssociatedFiles::Phase::VideoOpening && video->Snapshot().opening && video->Snapshot().open_revision == previous.video_revision)
		video->CancelOpen();
	if (previous.phase == AssociatedFiles::Phase::AudioOpening && audio->Snapshot().opening && audio->Snapshot().open_revision == previous.audio_revision)
		audio->CancelOpen();
}

void WorkspaceWindow::LoadAssociatedTimelineFiles() {
	if (!CanLoadAssociatedTimelineFiles())
		return;
	timeline_loading = true;
	auto const weak = timeline_activation.GetLifetime();
	auto finish = agi::make_scope_exit([this, weak] {
		if (weak.expired())
			return;
		timeline_loading = false;
		FinishInputResources();
		QueueAutomaticSceneChange();
		QueueAssociatedTimelineFiles();
	});
	if (post_open_audio) {
		auto const pending = *post_open_audio;
		post_open_audio.reset();
		auto const generation = timeline_document_generation;
		auto const& state = video->Snapshot();
		auto const plan = video_session_ops::PlanPostOpen(state.summary, OPT_GET("Video/Open Audio")->GetBool(), audio->Snapshot().path, state.path);
		if (plan.auto_load_linked_audio) {
			associated_files = AssociatedFiles{.phase = AssociatedFiles::Phase::AudioOpening, .video_revision = pending.video_revision, .audio_revision = pending.audio_revision, .ordinary_audio = true};
			audio->Open(state.path, OPT_GET("Audio/Provider")->GetString());
			if (weak.expired() || generation != timeline_document_generation)
				return;
			associated_files->audio_revision = audio->Snapshot().open_revision;
			if (timeline_pending)
				document_audio_open_revision = audio->Snapshot().open_revision;
		}
		return;
	}
	if (associated_files) {
		ContinueAssociatedFiles();
		return;
	}
	timeline_pending = false;
	auto const generation = timeline_document_generation;
	auto const mode = config::GetIntOptionOrDefault("App/Auto/Load Linked Files", 2);
	bool const aggregate = project_input && project_input->phase == InputPhase::Resources && !project_input->resources_started;
	if (aggregate)
		project_input->resources_started = true;
	if (mode == 0 && !aggregate)
		return;
	auto const current = video->Snapshot();
	auto wanted = document.GetTimelineFileReferences();
	auto media = document.GetMediaFileReferences();
	bool const linked = !aggregate || (project_input->main_adopted && mode != 0);
	if (!linked) {
		media.video = current.path;
		media.audio = audio->Snapshot().path;
		wanted.timecodes = current.timecodes_file;
		wanted.keyframes = current.keyframes_file;
	}
	auto const explicit_video = aggregate && project_input->plan.video.has_value();
	auto const explicit_audio = aggregate && project_input->plan.audio.has_value();
	auto const explicit_timecodes = aggregate && project_input->plan.timecodes.has_value();
	auto const explicit_keyframes = aggregate && project_input->plan.keyframes.has_value();
	if (aggregate) {
		auto const& plan = project_input->plan;
		if (plan.video) media.video = *plan.video;
		if (plan.audio) media.audio = *plan.audio;
		if (!linked && plan.video && *plan.video != current.path) {
			wanted.timecodes.clear();
			wanted.keyframes.clear();
		}
		if (plan.timecodes) wanted.timecodes = *plan.timecodes;
		if (plan.keyframes) wanted.keyframes = *plan.keyframes;
	}
	if (linked) {
		auto association = document.GetSecondarySubtitleAssociation();
		if (association.kind != SecondarySubtitleAssociation::Kind::CurrentScript) {
			auto path = association.kind == SecondarySubtitleAssociation::Kind::Embedded ? document.GetMediaFileReferences().video : association.path;
			if (association.kind == SecondarySubtitleAssociation::Kind::Embedded && explicit_video && path != media.video)
				document.SetSecondarySubtitleAssociation({});
			else
				secondary_restore = SecondaryRestore{.association = std::move(association), .path = std::move(path), .document_generation = generation, .intent = secondary_intent};
		}
	}
	bool change_video = media.video != current.path;
	bool change_audio = media.audio != audio->Snapshot().path;
	bool change_timecodes = wanted.timecodes != current.timecodes_file;
	bool change_keyframes = wanted.keyframes != current.keyframes_file;
	if (mode == 2 && linked && ((change_video && !explicit_video) || (change_audio && !explicit_audio) || (change_timecodes && !explicit_timecodes) || (change_keyframes && !explicit_keyframes) || secondary_restore)) {
		std::string message = _("Do you want to load/unload the associated files?\n");
		if (change_audio && !explicit_audio)
			message += media.audio.empty() ? _("\nUnload audio") : FormatTr("\nLoad audio file: {}", agi::fs::PathToString(media.audio));
		if (change_video && !explicit_video)
			message += media.video.empty() ? _("\nUnload video") : FormatTr("\nLoad video file: {}", agi::fs::PathToString(media.video));
		if (change_timecodes && !explicit_timecodes)
			message += wanted.timecodes.empty() ? _("\nUnload timecodes") : FormatTr("\nLoad timecodes file: {}", agi::fs::PathToString(wanted.timecodes));
		if (change_keyframes && !explicit_keyframes)
			message += wanted.keyframes.empty() ? _("\nUnload keyframes") : FormatTr("\nLoad keyframes file: {}", agi::fs::PathToString(wanted.keyframes));
		if (secondary_restore)
			message += FormatTr("\nLoad secondary subtitle source: {}", agi::fs::PathToString(secondary_restore->path));
		if (timeline_interactions->Request({.title = _("(Un)Load files?"), .message = message, .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Question}) != agi::InteractionResult::Yes) {
			secondary_restore.reset();
			if (!explicit_video) media.video = current.path;
			if (!explicit_audio) media.audio = audio->Snapshot().path;
			if (!explicit_timecodes) wanted.timecodes = current.timecodes_file;
			if (!explicit_keyframes) wanted.keyframes = current.keyframes_file;
			change_video = media.video != current.path;
			change_audio = media.audio != audio->Snapshot().path;
			change_timecodes = wanted.timecodes != current.timecodes_file;
			change_keyframes = wanted.keyframes != current.keyframes_file;
		}
	}
	if (weak.expired() || generation != timeline_document_generation)
		return;
	if (!change_video && !change_audio && !change_timecodes && !change_keyframes)
		return;
	auto const *file = document.ReadOnlyFile();
	associated_files = AssociatedFiles{.media = media, .timeline = wanted, .video_revision = current.open_revision, .audio_revision = audio->Snapshot().open_revision, .explicit_video = explicit_video, .explicit_audio = explicit_audio, .video_position = file && !explicit_video ? file->Properties.video_position : 0, .aspect_mode = file && !explicit_video ? file->Properties.ar_mode : 0, .aspect_ratio = file && !explicit_video ? file->Properties.ar_value : 0, .zoom = file && !explicit_video ? file->Properties.video_zoom : 0};
	if (change_video) {
		if (media.video.empty()) {
			video->Close();
			if (weak.expired() || generation != timeline_document_generation)
				return;
			associated_files->video_revision = video->Snapshot().open_revision;
		}
		else {
			associated_files->phase = AssociatedFiles::Phase::VideoOpening;
			video->Open(media.video, OPT_GET("Video/Provider")->GetString());
			if (weak.expired() || generation != timeline_document_generation)
				return;
			associated_files->video_revision = video->Snapshot().open_revision;
			return;
		}
	}
	ContinueAssociatedFiles();
}

void WorkspaceWindow::ContinueAssociatedFiles() {
	if (!associated_files)
		return;
	auto const weak = timeline_activation.GetLifetime();
	auto const generation = timeline_document_generation;
	auto& pending = *associated_files;
	auto const phase = pending.phase;
	if (phase == AssociatedFiles::Phase::AudioOpening) {
		associated_files.reset();
		return;
	}
	if (phase == AssociatedFiles::Phase::VideoOpening) {
		if (video->Snapshot().open_revision != pending.video_revision) {
			associated_files.reset();
			return;
		}
		pending.loaded_video = video->Snapshot().last_open.opened && video->Snapshot().path == pending.media.video;
		if (!pending.loaded_video && pending.explicit_video) {
			pending.timeline.timecodes = video->Snapshot().timecodes_file;
			pending.timeline.keyframes = video->Snapshot().keyframes_file;
			if (project_input)
				project_input->video_failed = true;
		}
		pending.phase = AssociatedFiles::Phase::Automatic;
		if (pending.loaded_video)
			video->Seek(pending.video_position);
		return;
	}
	auto const accepted = pending;
	if (accepted.loaded_video && video->CanSetAspectRatio()) {
		auto const mode = accepted.aspect_mode >= 0 && accepted.aspect_mode <= static_cast<int>(VideoAspectMode::Custom)
							  ? static_cast<VideoAspectMode>(accepted.aspect_mode)
							  : VideoAspectMode::Default;
		if (!video->SetAspectRatio(mode, accepted.aspect_ratio))
			throw std::runtime_error(_("Could not restore the associated video's aspect ratio"));
		if (accepted.zoom > 0 && !video->SetZoom(accepted.zoom))
			throw std::runtime_error(_("Could not restore the associated video's zoom"));
	}
	if (weak.expired() || generation != timeline_document_generation)
		return;
	if (accepted.timeline.timecodes != video->Snapshot().timecodes_file) {
		if (accepted.timeline.timecodes.empty())
			video->CloseTimecodes();
		else
			video->LoadTimecodes(accepted.timeline.timecodes);
	}
	if (weak.expired() || generation != timeline_document_generation)
		return;
	if ((!accepted.loaded_video || !accepted.timeline.keyframes.empty()) && accepted.timeline.keyframes != video->Snapshot().keyframes_file) {
		if (accepted.timeline.keyframes.empty())
			video->CloseKeyframes();
		else
			video->LoadKeyframes(accepted.timeline.keyframes);
	}
	if (weak.expired() || generation != timeline_document_generation)
		return;
	auto audio_path = accepted.media.audio;
	if (!accepted.explicit_audio && audio_path == audio->Snapshot().path && accepted.loaded_video) {
		auto const plan = video_session_ops::PlanPostOpen(video->Snapshot().summary, OPT_GET("Video/Open Audio")->GetBool(), audio->Snapshot().path, video->Snapshot().path);
		if (plan.auto_load_linked_audio)
			audio_path = video->Snapshot().path;
	}
	if (audio_path != audio->Snapshot().path) {
		if (audio_path.empty())
			audio->Close();
		else {
			associated_files->phase = AssociatedFiles::Phase::AudioOpening;
			audio->Open(audio_path, OPT_GET("Audio/Provider")->GetString());
			if (weak.expired() || generation != timeline_document_generation)
				return;
			associated_files->audio_revision = audio->Snapshot().open_revision;
			return;
		}
	}
	associated_files.reset();
}

void WorkspaceWindow::SetDisplayMode(bool video, bool audio) {
	if (!video)
		this->video->ClearSeekFocus();
	if (IsVideoVisible() == video && IsAudioVisible() == audio)
		return;
	// Leave no focus on a control whose ancestors are about to become hidden.
	for (auto *focused = window.GetGraphicsHost()->GetFocusedComposition(); focused; focused = focused->GetParent()) {
		if ((!video && focused == layout->GetVideoMount()->GetBoundsComposition()) ||
			(!audio && focused == layout->GetAudioMount()->GetBoundsComposition())) {
			window.GetGraphicsHost()->SetFocus(editor->GetTextEditor()->GetFocusableComposition());
			break;
		}
	}
	layout->SetMediaVisible(video && !video_detached, audio);
	if (video_detached) {
		if (video) {
			detached_video->ShowDeactivated();
			CalculateHostLayout(*detached_video);
		}
		else {
			detached_video->GetGraphicsHost()->ClearFocus();
			window.GetGraphicsHost()->SetFocus(editor->GetTextEditor()->GetFocusableComposition());
			HideVideoHost(*detached_video);
		}
	}
	CalculateHostLayout(window);
	// Match wx's explicit display-mode change, not ordinary resize/sash events.
	// Hidden video cannot satisfy the transport's first/final-frame draw gate.
	auto const phase = playback->Snapshot().phase;
	if (phase != PlaybackPhase::Stopped && phase != PlaybackPhase::Error)
		playback->Stop();
}

bool WorkspaceWindow::IsVideoVisible() const { return video_detached ? detached_video->GetOpening() : layout->IsVideoVisible(); }
bool WorkspaceWindow::IsAudioVisible() const { return layout->IsAudioVisible(); }

void WorkspaceWindow::CreateDetachedVideo() {
	if (detached_video)
		return;
	detached_video = std::make_unique<DetachedVideoWindow>([this] {
		try {
			SaveDetachedVideoPosition();
		}
		catch (...) {
			report_error(std::current_exception());
		}
	});
	detached_video->GetNativeWindow()->SetParent(window.GetNativeWindow());
	detached_video->SetEnabled(window.GetEnabled());
	auto enabled = window.EnabledChanged.AttachLambda([this](auto *, auto&) { detached_video->SetEnabled(window.GetEnabled()); });
	window_disconnect.emplace_back([this, enabled] { window.EnabledChanged.Detach(enabled); });
	auto closing = detached_video->WindowClosing.AttachLambda([this](auto *, GuiRequestEventArgs& args) {
		args.cancel = true;
		try {
			SetVideoDetached(false);
		}
		catch (...) {
			report_error(std::current_exception());
		}
	});
	window_disconnect.emplace_back([this, closing] { detached_video->WindowClosing.Detach(closing); });
	detached_keyboard = std::make_unique<KeyboardShortcuts>(*detached_video, [this](auto const& info) { return DetachedKey(info); });
}

void WorkspaceWindow::RefreshVideoSize() {
	if (changing_video_host || sizing_video || !video->Snapshot().loaded || !IsVideoVisible())
		return;
	sizing_video = true;
	auto reset = agi::make_scope_exit([this] { sizing_video = false; });
	video_size_pending = false;
	auto const size = requested_video_size;
	if (size.x <= 0 || size.y <= 0)
		return;
	CalculateHostLayout(video->GetWindow());
	if (video_detached) {
		auto const restoring = restoring_detached_video;
		restoring_detached_video = true;
		auto restore = agi::make_scope_exit([this, restoring] { restoring_detached_video = restoring; });
		for (int pass = 0; pass < 2; ++pass) {
			CalculateHostLayout(*detached_video);
			auto const client = detached_video->GetClientSize();
			auto const display = video->GetDisplayComposition()->GetGlobalBounds().GetSize();
			auto const chrome = Size(client.x - display.x, client.y - display.y);
			SizeVideoHost(*detached_video, Size(std::max<vl::vint>(360, size.x + chrome.x), size.y + chrome.y), false);
		}
		CalculateHostLayout(*detached_video);
	}
	else {
		SizeVideoHost(window, layout->GetRequestedWorkspaceSize(size), true);
		CalculateHostLayout(window);
		layout->SetVideoViewportSize(size);
		CalculateHostLayout(window);
	}
}

bool WorkspaceWindow::DetachedKey(NativeWindowKeyInfo const& info) {
	if (editor->CommandsBlocked())
		return true;
	if (auto *popup = GetOwnedPopup(*detached_video)) {
		if (info.code == VKEY::KEY_ESCAPE && !info.ctrl && !info.alt && !info.shift && !info.osSuper) {
			popup->Hide();
			return true;
		}
		return !IsFocusedComboPopup(*detached_video, popup) || !PreserveControlInput(*detached_video, info);
	}
	bool const display = detached_video->GetGraphicsHost()->GetFocusedComposition() == video->GetDisplayComposition();
	if (info.osSuper || (info.ctrl && info.alt))
		return false;
	auto chord = KeyChord(info);
	if (chord.empty())
		return false;
	auto keys = editor->GetHotkeys();
	bool const always = config::opt && OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool();
	auto command = always ? keys->ScanExact("Always", chord) : std::string{};
	if (command.empty()) {
		if (&video->GetWindow() == detached_video.get() && video->HandleMeasureKey(info))
			return true;
		if (!display && PreserveControlInput(*detached_video, info))
			return false;
		if (display)
			command = keys->ScanExact(video->VisualToolKeyboardContext(), chord);
		if (command.empty())
			command = keys->Scan(display ? "Video" : "Default", chord, false);
	}
	if (command.empty())
		command = keys->ScanExact("GacUI", chord);
	return editor->ExecuteShortcutCommand(command, info, *detached_video);
}

void WorkspaceWindow::SetVideoDetached(bool detached) {
	OPT_SET("Video/Detached/Enabled")->SetBool(detached);
	if ((detached && !video->Snapshot().loaded) || video_detached == detached)
		return;
	ChangeVideoHost(detached);
	editor->RefreshCommandPresentation();
}

void WorkspaceWindow::ChangeVideoHost(bool detached) {
	if (video_detached == detached)
		return;
	if (detached)
		CreateDetachedVideo();
	changing_video_host = true;
	auto restore_host_change = agi::make_scope_exit([this] { changing_video_host = false; });
	restoring_detached_video = true;
	auto restore_position = agi::make_scope_exit([this] { restoring_detached_video = false; });
	auto const phase = playback->Snapshot().phase;
	if (phase != PlaybackPhase::Stopped && phase != PlaybackPhase::Error)
		playback->Stop();
	// A moved composition loses its old host target. Keep the decoder and GL
	// upload, but require the new parent to submit a real draw before playback.
	auto& previous = video->GetWindow();
	if (auto *popup = GetOwnedPopup(previous))
		popup->Hide();
	previous.GetGraphicsHost()->ClearFocus();
	auto *bounds = video_content->GetBoundsComposition();
	auto *old_parent = bounds->GetParent();
	auto *destination = detached ? static_cast<GuiControl *>(detached_video.get()) : layout->GetVideoMount();
	old_parent->RemoveChild(bounds);
	destination->AddChild(video_content);
	try {
		if (detached)
			docked_repaint = std::make_unique<ResizeRepaint>(window, report_error);
		video->RebindWindow(detached ? *detached_video : window);
		secondary_subtitles->RebindWindow(detached ? *detached_video : window);
		video->SetDetachedViewport(detached);
	}
	catch (...) {
		bounds->GetParent()->RemoveChild(bounds);
		old_parent->AddChild(bounds);
		if (detached)
			docked_repaint.reset();
		throw;
	}
	video_detached = detached;
	if (!detached)
		docked_repaint.reset();
	layout->SetMediaVisible(!detached, IsAudioVisible());
	if (detached) {
		detached_video->SetText(AutomationCaption(FormatTr("Video: {}", agi::fs::PathToString(video->Snapshot().path.filename()))));
		RestoreDetachedVideoPosition();
		detached_video->ShowDeactivated();
		CalculateHostLayout(*detached_video);
		detached_video->GetGraphicsHost()->SetFocus(video->GetDisplayComposition());
	}
	else {
		HideVideoHost(*detached_video);
		window.GetGraphicsHost()->SetFocus(video->GetDisplayComposition());
	}
	CalculateHostLayout(window);
	changing_video_host = false;
	video_size_pending = true;
	RefreshVideoSize();
	if (detached && OPT_GET("Video/Detached/Maximized")->GetBool()) {
		auto handle = windows::GetWindowsForm(detached_video->GetNativeWindow())->GetWindowHandle();
		WINDOWPLACEMENT placement{.length = sizeof(WINDOWPLACEMENT)};
		if (!GetWindowPlacement(handle, &placement))
			throw std::runtime_error(_("Could not determine detached video placement"));
		placement.showCmd = SW_SHOWMAXIMIZED;
		if (!SetWindowPlacement(handle, &placement))
			throw std::runtime_error(_("Could not maximize detached video"));
	}
}

void WorkspaceWindow::SaveDetachedVideoPosition() {
	if (restoring_detached_video || !video_detached || !detached_video->GetOpening())
		return;
	auto handle = windows::GetWindowsForm(detached_video->GetNativeWindow())->GetWindowHandle();
	if (IsIconic(handle))
		return;
	OPT_SET("Video/Detached/Maximized")->SetBool(IsZoomed(handle));
	RECT bounds{};
	if (!GetWindowRect(handle, &bounds))
		throw std::runtime_error(_("Could not determine detached video position"));
	OPT_SET("Video/Detached/Last/X")->SetInt(bounds.left);
	OPT_SET("Video/Detached/Last/Y")->SetInt(bounds.top);
}

void WorkspaceWindow::RestoreDetachedVideoPosition() {
	auto handle = windows::GetWindowsForm(detached_video->GetNativeWindow())->GetWindowHandle();
	if (IsZoomed(handle) || IsIconic(handle)) {
		WINDOWPLACEMENT placement{.length = sizeof(WINDOWPLACEMENT)};
		if (!GetWindowPlacement(handle, &placement))
			throw std::runtime_error(_("Could not determine detached video placement"));
		placement.showCmd = SW_SHOWNOACTIVATE;
		if (!SetWindowPlacement(handle, &placement))
			throw std::runtime_error(_("Could not restore detached video"));
	}
	auto x = OPT_GET("Video/Detached/Last/X")->GetInt();
	auto y = OPT_GET("Video/Detached/Last/Y")->GetInt();
	if (x == -1 && y == -1) {
		RECT parent{}, bounds{};
		auto parent_handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		if (!GetWindowRect(parent_handle, &parent) || !GetWindowRect(handle, &bounds))
			throw std::runtime_error(_("Could not center detached video"));
		x = parent.left + ((parent.right - parent.left) - (bounds.right - bounds.left)) / 2;
		y = parent.top + ((parent.bottom - parent.top) - (bounds.bottom - bounds.top)) / 2;
	}
	if (!SetWindowPos(handle, nullptr, static_cast<int>(x), static_cast<int>(y), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER))
		throw std::runtime_error(_("Could not restore detached video position"));
	SizeVideoHost(*detached_video, detached_video->GetClientSize(), false);
}

void WorkspaceWindow::RefreshMediaVisibility() {
	editor->RefreshTranslationPlayback();
	if (!changing_video_host) {
		if (video_detached && !video->Snapshot().loaded)
			ChangeVideoHost(false);
		else if (!video_detached && video->Snapshot().loaded && OPT_GET("Video/Detached/Enabled")->GetBool())
			ChangeVideoHost(true);
		if (video_detached && video->Snapshot().loaded)
			detached_video->SetText(AutomationCaption(FormatTr("Video: {}", agi::fs::PathToString(video->Snapshot().path.filename()))));
	}
	if (marker_video_generation != video->Snapshot().source_generation)
		RefreshAudioMarkers();
	auto needs_view = [](auto const& state) {
		auto const result = state.last_open.status;
		return state.loaded || state.opening ||
			   (result != media_open::OpenStatus::NotStarted && result != media_open::OpenStatus::Opened && result != media_open::OpenStatus::Cancelled);
	};
	bool const video_ready = needs_view(video->Snapshot());
	bool const audio_ready = needs_view(audio->Snapshot());
	// Opening a replacement must reveal progress/track choice even if an old
	// provider is still loaded. Keep an unsuccessful first open's error visible.
	bool const show_video = (video->Snapshot().opening && !video_opening) ||
							(video_ready == video_available ? IsVideoVisible() : video_ready);
	bool const show_audio = (audio->Snapshot().opening && !audio_opening) ||
							(audio_ready == audio_available ? IsAudioVisible() : audio_ready);
	video_available = video_ready;
	audio_available = audio_ready;
	video_opening = video->Snapshot().opening;
	audio_opening = audio->Snapshot().opening;
	SetDisplayMode(show_video, show_audio);
}

void WorkspaceWindow::RefreshAudioMarkers() {
	std::vector<AudioWaveformContextRange> ranges;
	std::vector<std::int64_t> points;
	audio_marker_rows.clear();
	auto const active = document.ActiveRow();
	auto const mode = OPT_GET("Audio/Inactive Lines Display Mode")->GetInt();
	bool const comments = OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool();
	std::vector<AssDialogue const *> rows;
	if (auto const *file = document.ReadOnlyFile())
		for (auto const& row : file->Events)
			rows.push_back(&row);
	int previous = -1, next = -1;
	for (int index = 0; std::cmp_less(index, rows.size()); ++index) {
		if (!comments && rows[index]->Comment)
			continue;
		if (index < active)
			previous = index;
		else if (index > active && next < 0)
			next = index;
	}
	for (int index = 0; std::cmp_less(index, rows.size()); ++index) {
		if (index == active)
			continue;
		bool const selected = std::ranges::find(document.SelectedRows(), index) != document.SelectedRows().end();
		bool const inactive = (comments || !rows[index]->Comment) &&
							  (mode == 3 || (mode >= 1 && index == previous) || (mode == 2 && index == next));
		if (!selected && !inactive)
			continue;
		if (auto range = editor->GetTimingRange(index)) {
			ranges.push_back({.range = *range, .selected = selected});
			audio_marker_rows.push_back(index);
		}
	}
	auto const& state = video->Snapshot();
	marker_video_generation = state.source_generation;
	marker_timing_revision = state.timing_revision;
	std::vector<std::int64_t> keyframes;
	if (state.summary.timecodes.IsLoaded() && OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool())
		for (auto frame : state.summary.keyframes) {
			auto time = state.summary.timecodes.TimeAtFrame(frame);
			points.push_back(time);
			keyframes.push_back(time);
		}
	audio->SetKeyframes(std::move(keyframes));
	audio->SetContextRanges(std::move(ranges));
	audio->SetSnapPoints(std::move(points));
}

void WorkspaceWindow::SeekActiveLine() {
	video->RefreshTimeFields();
	if (preserving_media_replacement || video->IsVisualSelectionUpdate() || !OPT_GET("Video/Subtitle Sync")->GetBool())
		return;
	try {
		playback->Stop();
		if (auto const *line = document.ActiveLine())
			video->SeekTime(line->Start);
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

}
