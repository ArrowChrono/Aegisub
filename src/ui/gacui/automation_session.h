#pragma once

#include "automation_manager_dialog.h"
#include "automation/automation_features.h"
#include "automation/automation_runtime_services.h"
#include "ui_services.h"

#include <libaegisub/vfr.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class AssStyle;
struct lua_State;

namespace aegisub::gacui {
class RowClipboard;
class SubtitleDocument;
struct AutomationExportContext;

struct AutomationSessionMediaSnapshot {
	Automation4::AutomationMediaSnapshot state;
	agi::vfr::Framerate fps;
	agi::fs::path audio_file;
	agi::fs::path video_file;
};

struct AutomationSessionUiServices {
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::BackgroundRunnerFactory> background_runners;
	std::shared_ptr<agi::NotificationSink> notifications;
};

struct AutomationSessionSettings {
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::BackgroundRunnerFactory> background_runners;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::function<AutomationSessionUiServices(Automation4::AutomationUiAnchor)> ui_services;
	std::shared_ptr<RowClipboard> clipboard;
	std::vector<agi::fs::path> autoload_directories;
	agi::fs::path automation_directory;
	std::function<agi::fs::path()> automation_base_directory;
	std::function<bool()> ready;
	std::function<bool()> export_ready;
	std::function<void()> changed;
	std::function<void(std::string const&)> status;
	std::function<void()> help;
	std::function<void(Automation4::AutomationDialog&)> show_dialog;
	std::function<AutomationSessionMediaSnapshot()> capture_media;
	std::function<std::optional<Automation4::AutomationVisualGuideSnapshot>()> visual_guides;
	std::function<bool(int)> scroll_audio;
	std::function<bool()> focus_editor;
	std::function<std::optional<Automation4::AutomationSubtitleEditBoxCursor>()> editor_cursor;
	std::function<bool(int, bool)> set_editor_cursor;
	std::function<bool(int, int)> set_editor_selection;
	std::function<bool(AssStyle const&, std::string const&, double&, double&, double&, double&)> text_extents;
	std::function<std::string(std::string const&)> translate;
	std::function<void(lua_State *)> install_lua_modules;
};

struct AutomationMacroRow {
	std::string id, name, help;
	bool enabled = false;
	bool checked = false;
};

class AutomationSession {
	class Impl;
	std::shared_ptr<Impl> impl;

	public:
	AutomationSession(SubtitleDocument& document, AutomationSessionSettings settings);
	~AutomationSession();
	AutomationSession(AutomationSession const&) = delete;
	AutomationSession& operator=(AutomationSession const&) = delete;
	[[nodiscard]] std::shared_ptr<Automation4::AutomationRuntimeServices> RuntimeServices() const;
	void Initialize();
	void DocumentAdopted();
	void ReloadAutoload();
	void AddLocalScript(agi::fs::path const& filename);
	void RemoveScript(std::string const& id);
	void ReloadScript(std::string const& id);
	[[nodiscard]] AutomationManagerSnapshot Snapshot() const;
	[[nodiscard]] AutomationManagerActions ManagerActions();
	[[nodiscard]] std::vector<AutomationMacroRow> Macros(bool validate = true);
	[[nodiscard]] bool HasMacro(std::string_view id) const;
	Automation4::AutomationInvocationOutcome RunMacro(std::string const& id);
	[[nodiscard]] std::vector<Automation4::AutomationExportFilter *> Filters() const;
	[[nodiscard]] AutomationExportContext ExportContext();
	[[nodiscard]] std::string ReferencesForSaveAs(agi::fs::path const& destination) const;
	void SaveAs(agi::fs::path const& destination);
	[[nodiscard]] bool Busy() const;
};
}
