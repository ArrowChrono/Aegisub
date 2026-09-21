#pragma once

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace vl::presentation::controls {
class GuiControl;
class GuiWindow;
class GuiToolstripButton;
}

namespace aegisub::gacui {

class EditorWindow;
class AudioWindow;
class VideoWindow;
class PlaybackController;

// UI-only routing over the existing media adapters. The window owns the menu
// controls; destroy this adapter before its borrowed editor/media controllers.
class WorkspaceMediaCommands final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	WorkspaceMediaCommands(vl::presentation::controls::GuiWindow& window,
						   vl::presentation::controls::GuiControl& menu_container, EditorWindow& editor,
						   AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
						   std::function<void(std::exception_ptr)> report_error,
						   std::function<void(bool, bool)> set_display,
						   std::function<std::pair<bool, bool>()> display_state,
						   std::function<void()> toggle_detached = {}, std::function<bool()> is_detached = {});
	~WorkspaceMediaCommands();
	WorkspaceMediaCommands(WorkspaceMediaCommands const&) = delete;
	WorkspaceMediaCommands& operator=(WorkspaceMediaCommands const&) = delete;

	// Known disabled/repeated commands are consumed without execution.
	bool Execute(std::string const& name, bool repeat = false);
	[[nodiscard]] std::string KeyboardContext() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetMenuButton(bool audio) const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetViewMenuButton() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetMenuItem(std::string const& name) const;
};

}
