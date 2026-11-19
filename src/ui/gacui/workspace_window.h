#pragma once

#include "editor_window.h"
#include "audio_window.h"
#include "playback_controller.h"
#include "video_window.h"
#include "automation_session.h"
#include "project_input_plan.h"
#include "secondary_subtitle_loader.h"

#include <libaegisub/signal.h>

#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aegisub::gacui {
namespace smoke {
class EntryReloadRaceProbe;
}

class WorkspaceMediaCommands;
struct WorkspaceRecentItem;
class PeriodicAutosave;
class DiscordPresenceSession;
class ExternalFileChanges;
class NativeFileDropTarget;
class SecondarySubtitleView;
class SecondarySubtitleWatch;
class WorkspaceLayout;
class KeyboardShortcuts;
class ResizeRepaint;
class AlignToVideoDialog;
struct AlignToVideoParameters;
class AutomationParameterDialog;

enum class SecondarySourceKind { CurrentScript,
								 External,
								 Embedded };

struct SecondarySessionSource {
	std::uint64_t id = 0;
	SecondarySourceKind kind = SecondarySourceKind::External;
	agi::fs::path path;
	SecondarySubtitleSelection selection;
	std::string track_label;
	std::uint64_t video_generation = 0;
};

struct WorkspaceSeekEvent {
	std::chrono::steady_clock::time_point timestamp;
	std::uint64_t gesture_id = 0;
	std::int64_t target_ms = 0;
	int mapped_frame = -1;
	std::uint64_t video_generation = 0;
	std::uint64_t audio_generation = 0;
};

// A workspace for the existing document/history and media adapters.
// Video can move to an owned secondary host without replacing its session.
// The document, loader, GuiWindow and AppRuntime outlive this controller.
class WorkspaceWindow {
	friend class smoke::EntryReloadRaceProbe;
	vl::presentation::controls::GuiWindow& window;
	WorkspaceLayout *layout;
	SubtitleDocument& document;
	SubtitleLoader& subtitle_loader;
	std::vector<agi::fs::path> startup_paths;
	bool const startup_media;
	enum class InputPhase { Selecting,
							Reading,
							Resources };
	struct ProjectInput {
		aegisub::project_input::Plan plan;
		InputPhase phase = InputPhase::Selecting;
		std::uint64_t revision = 0;
		agi::fs::path previous_path;
		bool main_adopted = false;
		std::shared_ptr<SubtitleDocument> secondary;
		std::optional<SecondarySubtitleLoadResult> advanced_secondary;
		bool resources_started = false;
		bool video_failed = false;
	};
	std::optional<ProjectInput> project_input;
	std::uint64_t input_generation = 0;
	std::vector<agi::fs::path> input_paths;
	std::unique_ptr<SingleChoiceDialog> input_destination;
	std::unique_ptr<SecondarySubtitleView> secondary_subtitles;
	std::unique_ptr<SecondarySubtitleLoader> secondary_loader;
	std::unique_ptr<SecondarySubtitleWatch> secondary_watch;
	std::unique_ptr<SingleChoiceDialog> secondary_choice;
	std::shared_ptr<agi::FileDialogService> secondary_files;
	std::shared_ptr<agi::BackgroundRunnerFactory> secondary_runners;
	SecondarySubtitleSelection secondary_selection;
	std::vector<SecondarySessionSource> secondary_sources;
	std::uint64_t selected_secondary_source = 0;
	std::uint64_t next_secondary_source_id = 1;
	std::uint64_t secondary_visibility_revision = 0;
	void RememberSecondarySource(SecondarySessionSource source);
	std::vector<WorkspaceRecentItem> SecondarySourceMenuItems();
	agi::fs::path secondary_embedded_video;
	std::uint64_t secondary_embedded_generation = 0;
	std::uint64_t secondary_intent = 0;
	enum class SecondaryOpenMode { User,
								   Reload,
								   Restore };
	struct SecondaryRestore {
		SecondarySubtitleAssociation association;
		agi::fs::path path;
		std::uint64_t document_generation;
		std::uint64_t intent;
	};
	std::optional<SecondaryRestore> secondary_restore;
	bool SecondaryInputReady() const;
	void RestoreSecondarySubtitles();
	void OpenSecondarySubtitles();
	void OpenSecondaryPath(agi::fs::path path, bool embedded, SecondaryOpenMode mode = SecondaryOpenMode::User, SecondarySubtitleSelection selection = {});
	void LoadAdvancedSecondary(agi::fs::path path, SecondarySubtitleSelection selection, SecondarySubtitleLoader::Completion completed);
	void PublishSecondary(SecondarySubtitleLoadResult result, bool embedded, bool enable);
	void UseCurrentSecondaryScript();
	void ReloadSecondarySubtitles();
	bool input_handoff = false;
	bool AutomationBlocksInput() const;
	bool PostOpenCommandsBlocked() const;
	void SelectInputDestination(std::uint64_t generation, std::optional<agi::fs::path> selected);
	void ReadInputSubtitle(std::uint64_t generation, agi::fs::path path, SubtitleInputDestination destination);
	void BeginInputResources();
	void FinishInputResources();
	void RefreshSecondarySubtitles();
	std::shared_ptr<agi::InteractionSink> timeline_interactions;
	agi::ui::UiActivationScope timeline_activation;
	AssFile const *timeline_document = nullptr;
	std::uint64_t timeline_document_generation = 0;
	std::uint64_t document_video_generation = 0;
	std::uint64_t document_audio_generation = 0;
	std::uint64_t document_video_open_revision = 0;
	std::uint64_t document_audio_open_revision = 0;
	bool timeline_pending = false;
	bool timeline_queued = false;
	bool timeline_loading = false;
	struct AssociatedFiles {
		enum class Phase { VideoOpening,
						   Automatic,
						   AudioOpening };
		MediaFileReferences media;
		TimelineFileReferences timeline;
		Phase phase = Phase::Automatic;
		std::uint64_t video_revision = 0;
		std::uint64_t audio_revision = 0;
		bool loaded_video = false;
		bool ordinary_audio = false;
		bool explicit_video = false;
		bool explicit_audio = false;
		int video_position = 0;
		int aspect_mode = 0;
		double aspect_ratio = 0;
		double zoom = 0;
	};
	std::optional<AssociatedFiles> associated_files;
	struct PostOpenAudio {
		std::uint64_t video_revision;
		std::uint64_t audio_revision;
	};
	std::optional<PostOpenAudio> post_open_audio;
	AssFile const *video_open_document = nullptr;
	presentation::Revision video_open_document_revision = 0;
	std::uint64_t video_properties_open_revision = 0;
	struct VideoPropertiesUpdate {
		VideoPropertyUpdateInput input;
		VideoPropertyUpdatePlan plan;
		presentation::Revision document_revision;
		AssFile const *file;
		std::uint64_t video_generation;
		std::uint64_t open_revision;
	};
	std::optional<VideoPropertiesUpdate> video_properties;
	std::unique_ptr<SingleChoiceDialog> video_property_choice;
	bool video_properties_queued = false;
	void ScheduleVideoProperties();
	void QueueVideoProperties();
	void ContinueVideoProperties();
	bool VideoPropertiesCurrent() const;
	bool automatic_scenechange_enabled = true;
	bool automatic_scenechange_pending = false;
	bool automatic_scenechange_queued = false;
	bool automatic_scenechange_starting = false;
	bool automatic_scenechange_running = false;
	std::uint64_t automatic_scenechange_generation = 0;
	std::uint64_t automatic_scenechange_keyframe_revision = 0;
	std::function<void(std::exception_ptr)> report_error;
	vl::presentation::controls::GuiCustomControl *video_content;
	std::unique_ptr<vl::presentation::controls::GuiWindow> detached_video;
	std::unique_ptr<KeyboardShortcuts> detached_keyboard;
	std::unique_ptr<ResizeRepaint> docked_repaint;
	std::vector<std::function<void()>> window_disconnect;
	bool video_detached = false;
	bool changing_video_host = false;
	bool restoring_detached_video = false;
	bool sizing_video = false;
	bool video_size_pending = false;
	vl::presentation::Size requested_video_size;
	std::unique_ptr<VideoWindow> video;
	std::unique_ptr<AudioWindow> audio;
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<PeriodicAutosave> autosave;
	std::unique_ptr<DiscordPresenceSession> discord_presence;
	std::unique_ptr<ExternalFileChanges> external_file_changes;
	std::unique_ptr<NativeFileDropTarget> native_file_drop;
	bool preserving_media_replacement = false;
	bool document_media_preserved = false;
	std::unique_ptr<PlaybackController> playback;
	std::function<void(WorkspaceSeekEvent const&)> seek_diagnostic;
	std::unique_ptr<WorkspaceMediaCommands> media_commands;
	std::unique_ptr<AlignToVideoDialog> align_dialog;
	std::unique_ptr<AutomationSession> automation;
	std::unique_ptr<AutomationManagerDialog> automation_manager;
	std::unique_ptr<AutomationParameterDialog> automation_parameters;
	AutomationSessionUiServices automation_base_services;
	std::vector<std::pair<vl::presentation::controls::GuiWindow *, agi::ui::WeakLifetime>> automation_progress_windows;
	std::function<void(vl::presentation::controls::GuiWindow *, agi::ui::WeakLifetime)> automation_progress_observer;
	std::pair<vl::presentation::controls::GuiWindow *, agi::ui::WeakLifetime> AutomationOwner(Automation4::AutomationUiAnchor anchor = {});
	AutomationSessionUiServices AutomationUiServices(Automation4::AutomationUiAnchor anchor);
	std::vector<AutomationMacroRow> automation_menu_rows;
	std::vector<AutomationMacroRow> automation_macros;
	bool automation_validation_pending = true;
	bool automation_initialized = false;
	bool automation_initialization_queued = false;
	void QueueAutomationInitialize();
	AssFile const *automation_document = nullptr;
	bool automation_refresh_queued = false;
	bool automation_menu_dirty = false;
	bool AutomationCommandsIdle() const;
	bool AutomationMacroInputReady() const;
	void InvalidateAutomationValidation();
	void RefreshAutomationValidation();
	[[nodiscard]] std::optional<CommandDescriptor> DescribeAutomationCommand(std::string_view name) const;
	[[nodiscard]] EditorCommandState QueryAutomationCommand(std::string_view name) const;
	bool UpdateAutomationMenuRows(bool idle);
	void RefreshAutomationMenu(bool validate = false);
	void QueueAutomationRefresh();
	void ShowAutomationManager();
	void ShowAutomationParameters(Automation4::AutomationDialog& model);
	std::uint64_t align_intent = 0;
	void ShowAlignToVideo();
	bool CanAlignToVideo() const;
	std::vector<agi::signal::Connection> connections;
	bool video_available = false;
	bool audio_available = false;
	bool video_opening = false;
	bool audio_opening = false;
	std::vector<int> audio_marker_rows;
	std::uint64_t marker_video_generation = 0;
	std::uint64_t marker_timing_revision = 0;
	bool timecodes_changing = false;
	std::optional<std::pair<std::int64_t, std::int64_t>> preserved_timing_range;

	void ScheduleAutomaticSceneChange();
	void QueueAutomaticSceneChange();
	void RefreshAutomaticSceneChange();
	bool CanLoadAssociatedTimelineFiles() const;
	void ScheduleAssociatedTimelineFiles();
	void QueueAssociatedTimelineFiles();
	void LoadAssociatedTimelineFiles();
	void ContinueAssociatedFiles();
	void CancelAssociatedFiles();
	void SeekActiveLine();
	void RefreshMediaVisibility();
	void RefreshAudioMarkers();
	void CreateDetachedVideo();
	void ChangeVideoHost(bool detached);
	void RestoreDetachedVideoPosition();
	void SaveDetachedVideoPosition();
	void RefreshVideoSize();
	bool DetachedKey(vl::presentation::NativeWindowKeyInfo const& info);

	public:
	WorkspaceWindow(vl::presentation::controls::GuiWindow& window,
					SubtitleDocument& document, SubtitleLoader& loader,
					std::shared_ptr<agi::FileDialogService> files,
					std::shared_ptr<agi::InteractionSink> interactions,
					std::function<void(std::exception_ptr)> report_error,
					AudioSessionSourceFactory audio_source = {}, AudioSessionPlayerFactory audio_player = {},
					VideoSessionSourceFactory video_source = {}, PlaybackClock now = {}, std::shared_ptr<UiTimerHost> timers = {},
					std::shared_ptr<RowClipboard> clipboard = {}, std::shared_ptr<agi::hotkey::Hotkey> hotkeys = {},
					std::shared_ptr<agi::BackgroundRunnerFactory> background_runners = {},
					AudioDisplayBackend audio_backend = AudioDisplayBackend::Configured, std::string discord_endpoint = {},
					std::vector<agi::fs::path> startup_paths = {}, bool startup_media = false);
	~WorkspaceWindow();
	WorkspaceWindow(WorkspaceWindow const&) = delete;
	void OpenInputs(std::vector<agi::fs::path> paths);
	[[nodiscard]] bool IsInputBusy() const { return project_input.has_value(); }
	[[nodiscard]] std::uint64_t InputGeneration() const { return input_generation; }
	[[nodiscard]] std::vector<agi::fs::path> const& InputPaths() const { return input_paths; }
	[[nodiscard]] SingleChoiceDialog *GetInputDestinationDialog() const { return input_destination.get(); }
	[[nodiscard]] SecondarySubtitleView& SecondarySubtitles() const { return *secondary_subtitles; }
	[[nodiscard]] std::vector<SecondarySessionSource> const& SecondarySources() const { return secondary_sources; }
	[[nodiscard]] std::uint64_t SelectedSecondarySource() const { return selected_secondary_source; }
	[[nodiscard]] SingleChoiceDialog *GetSecondaryChoiceDialog() const { return secondary_choice.get(); }
	void SelectSecondarySource(std::uint64_t id);
	WorkspaceWindow& operator=(WorkspaceWindow const&) = delete;
	[[nodiscard]] std::string GetDiscordStatus() const;
	void SetAutomaticSceneChangeEnabled(bool enabled);
	[[nodiscard]] bool IsAssociatedMediaComplete() const { return !timeline_pending && !timeline_loading && !associated_files && !post_open_audio; }
	[[nodiscard]] std::uint64_t GetAutomaticSceneChangeGeneration() const { return automatic_scenechange_generation; }
	[[nodiscard]] bool IsAutomaticSceneChangeComplete() const { return !automatic_scenechange_pending && !automatic_scenechange_starting && !automatic_scenechange_running; }
	// Display modes change only the visual layout, never media ownership.
	void SetDisplayMode(bool video, bool audio);
	[[nodiscard]] bool IsVideoVisible() const;
	[[nodiscard]] bool IsAudioVisible() const;
	void SetVideoDetached(bool detached);
	[[nodiscard]] bool IsVideoDetached() const { return video_detached; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetDetachedVideoWindow() const { return detached_video.get(); }

	[[nodiscard]] EditorWindow& Editor() const { return *editor; }
	[[nodiscard]] VideoWindow& Video() const { return *video; }
	[[nodiscard]] AudioWindow& Audio() const { return *audio; }
	[[nodiscard]] PlaybackController& Playback() const { return *playback; }
	void SetSeekDiagnosticCallback(std::function<void(WorkspaceSeekEvent const&)> callback);
	[[nodiscard]] WorkspaceMediaCommands& MediaCommands() const { return *media_commands; }
	[[nodiscard]] AlignToVideoDialog *GetAlignToVideoDialog() const { return align_dialog.get(); }
	[[nodiscard]] SingleChoiceDialog *GetVideoPropertyChoiceDialog() const { return video_property_choice.get(); }
	bool ExecuteAutomationCommand(std::string const& name, bool repeat = false);
	[[nodiscard]] AutomationSession *GetAutomationSession() const { return automation.get(); }
	[[nodiscard]] bool IsAutomationInitialized() const { return automation_initialized; }
	[[nodiscard]] AutomationManagerDialog *GetAutomationManagerDialog() const { return automation_manager.get(); }
	[[nodiscard]] AutomationParameterDialog *GetAutomationParameterDialog() const { return automation_parameters.get(); }
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetAutomationMenu() const;
	[[nodiscard]] std::vector<AutomationMacroRow> const& GetAutomationMenuRows() const { return automation_menu_rows; }
};

}
