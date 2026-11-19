#pragma once

#include "command_catalog.h"

#include <optional>

#include <exception>
#include <functional>
#include <memory>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vl::presentation::controls {
class GuiToolstripMenuBar;
class GuiWindow;
class GuiToolstripButton;
}

namespace aegisub::gacui {

class EditorWindow;
class SubtitleDocument;
class AudioWindow;
class VideoWindow;
class PlaybackController;
class AboutDialog;

struct WorkspaceRecentItem {
	std::wstring label;
	std::wstring alt;
	bool enabled;
	std::function<void()> execute;
	bool checked = false;
};

struct SecondarySubtitleCommands {
	std::function<void()> open_external;
	std::function<void()> open_from_video;
	std::function<void()> use_current_script;
	std::function<void()> reload;
	std::function<void()> cancel_load;
	std::function<void()> toggle_visibility;
	std::function<bool()> ready;
	std::function<bool()> can_open_from_video;
	std::function<bool()> has_external_source;
	std::function<bool()> following_current_script;
	std::function<bool()> loading;
	std::function<bool()> visibility_enabled;
	std::function<std::vector<WorkspaceRecentItem>()> sources;
};

struct WorkspaceMenuView {
	vl::presentation::controls::GuiToolstripMenuBar *bar;
	vl::presentation::controls::GuiToolstripButton *aspect_menu;
	std::map<std::string, vl::presentation::controls::GuiToolstripButton *, std::less<>> top_level;
	std::multimap<std::string, vl::presentation::controls::GuiToolstripButton *, std::less<>> editor_items;
	std::map<std::string, vl::presentation::controls::GuiToolstripButton *, std::less<>> media_items;
	vl::presentation::controls::GuiToolstripButton *secondary_sources_menu = nullptr;
	std::map<std::string, vl::presentation::controls::GuiToolstripButton *, std::less<>> recent_menus;
	std::function<void(std::string const&, std::vector<WorkspaceRecentItem> const&)> set_recent_items;
	std::function<void(std::string const&, bool)> set_recent_enabled;
	std::function<void(std::vector<WorkspaceRecentItem> const&)> set_secondary_source_items;
};

// UI-only routing over the existing media adapters. The window owns the menu
// controls; destroy this adapter before its borrowed editor/media controllers.
class WorkspaceMediaCommands final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	WorkspaceMediaCommands(vl::presentation::controls::GuiWindow& window,
						   WorkspaceMenuView const& menu_view, SubtitleDocument& document, EditorWindow& editor,
						   AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
						   std::function<void(std::exception_ptr)> report_error,
						   std::function<void(bool, bool)> set_display,
						   std::function<std::pair<bool, bool>()> display_state,
						   std::function<void()> toggle_detached = {}, std::function<bool()> const& is_detached = {});
	~WorkspaceMediaCommands();
	WorkspaceMediaCommands(WorkspaceMediaCommands const&) = delete;
	WorkspaceMediaCommands& operator=(WorkspaceMediaCommands const&) = delete;

	// Known disabled/repeated commands are consumed without execution.
	void RefreshState();
	[[nodiscard]] EditorCommandState QueryCommand(std::string_view name) const;
	void SetAutomationRefresh(std::function<void()> refresh);
	void SetSecondarySubtitleCommands(SecondarySubtitleCommands callbacks);
	void SetExternalUrlLauncher(std::function<void(std::string const&)> launcher);
	bool Execute(std::string const& name, bool repeat = false);
	[[nodiscard]] std::string KeyboardContext() const;
	[[nodiscard]] CommandCatalog GetCommandCatalog() const;
	[[nodiscard]] std::optional<CommandDescriptor> DescribeCommand(std::string_view name) const;
	[[nodiscard]] AboutDialog *GetAboutDialog() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetHelpMenuButton() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetMenuButton(bool audio) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetViewMenuButton() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetMenuItem(std::string const& name) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetRecentMenuButton(bool timecodes) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetRecentMenuButton(std::string const& type) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetRecentMenuButton(char const *type) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetAspectMenuButton() const;
};

}
