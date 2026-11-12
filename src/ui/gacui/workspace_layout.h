#pragma once

#include "AegisubWorkspace.h"
#include "editor_window.h"
#include "audio_window.h"
#include "video_window.h"
#include "workspace_media_commands.h"
#include "automation_session.h"

#include <array>
#include <functional>
#include <vector>

namespace aegisub::gacui {

class VideoContextMenu final : public generated::VideoContextMenu {
	public:
	VideoContextMenu();
	[[nodiscard]] vl::presentation::controls::GuiToolstripMenu *GetMenu() const { return popup; }
	[[nodiscard]] std::array<vl::presentation::controls::GuiMenuButton *, 6> GetButtons() const;
};

// The generated control owns the visual tree; existing C++ controllers own
// document and media behavior. No runtime reflection is needed for these mounts.
class WorkspaceLayout final : public generated::WorkspaceLayout {
	VideoScrollContainer *video_viewport = nullptr;
	bool video_visible = true;
	bool audio_visible = true;
	bool adjusting = false;
	bool updating_video_tools_minimum = false;
	vl::vint video_width = 400;
	vl::vint audio_height = 210;
	vl::vint media_height = 480;
	vl::vint subtitles_height = 210;
	vl::vint applied_upper_height = 0;
	vl::vint applied_audio_height = 0;
	vl::vint applied_video_width = 0;
	bool automatic_editor_height = true;
	vl::vint editor_extra_height = 0;
	std::vector<std::function<void()>> disconnect;

	void ClampSizes();
	void UpdateVideoToolsMinimum();
	[[nodiscard]] vl::vint GetEditorMinimumHeight() const;
	[[nodiscard]] vl::presentation::Size GetVideoMinimumSize() const;

	public:
	WorkspaceLayout();
	void SetAutomationItems(std::vector<AutomationMacroRow> const& rows, std::function<void(std::string const&)> const& execute);
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetAutomationMenu() const { return automationMenu; }
	[[nodiscard]] EditorMounts GetEditorMounts() const;
	[[nodiscard]] EditorStatusView GetStatusView() const;
	[[nodiscard]] AudioPanelView GetAudioPanelView() const;
	[[nodiscard]] VideoPanelView GetVideoPanelView() const;
	[[nodiscard]] WorkspaceMenuView GetMenuView();
	[[nodiscard]] std::map<std::string, vl::presentation::compositions::GuiBoundsComposition *, std::less<>> GetMenuSelectionMarks() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripMenuBar *GetMenuBar() const { return mainMenuBar; }
	~WorkspaceLayout();
	void SetMediaVisible(bool video, bool audio);
	void SetVideoViewportSize(vl::presentation::Size size);
	[[nodiscard]] vl::presentation::Size GetRequestedVideoPaneSize(vl::presentation::Size viewport) const;
	[[nodiscard]] vl::presentation::Size GetRequestedWorkspaceSize(vl::presentation::Size viewport) const;
	void SetEditorExtraHeight(vl::vint extra);
	void SetEditorPreferredHeight(vl::vint height);
	[[nodiscard]] bool IsVideoVisible() const { return video_visible; }
	[[nodiscard]] bool IsAudioVisible() const { return audio_visible; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetMenuMount() const { return menuMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetToolbarMount() const { return toolbarMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetVideoMount() const { return videoMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetSecondaryMount() const { return secondaryDisplay; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetAudioMount() const { return audioMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetEditorMount() const { return editorMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetGridMount() const { return gridMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetStatusMount() const { return statusMount; }
	[[nodiscard]] vl::presentation::compositions::GuiTableComposition *GetLayoutTable() const { return table; }
	[[nodiscard]] vl::presentation::compositions::GuiTableComposition *GetWorkTable() const { return workTable; }
	[[nodiscard]] vl::presentation::compositions::GuiTableComposition *GetMediaTable() const { return mediaTable; }
	[[nodiscard]] vl::presentation::compositions::GuiTableComposition *GetAudioTable() const { return audioTable; }
	[[nodiscard]] vl::presentation::compositions::GuiRowSplitterComposition *GetMainSplitter() const { return mainSplitter; }
	[[nodiscard]] vl::presentation::compositions::GuiRowSplitterComposition *GetAudioSplitter() const { return audioSplitter; }
	[[nodiscard]] vl::presentation::compositions::GuiColumnSplitterComposition *GetVideoSplitter() const { return videoSplitter; }
};

}
