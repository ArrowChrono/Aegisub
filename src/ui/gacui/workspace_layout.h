#pragma once

#include "AegisubWorkspace.h"

#include <functional>
#include <vector>

namespace aegisub::gacui {

// The generated control owns the visual tree; existing C++ controllers own
// document and media behavior. No runtime reflection is needed for these mounts.
class WorkspaceLayout final : public generated::WorkspaceLayout {
	bool video_visible = true;
	bool audio_visible = true;
	bool adjusting = false;
	vl::vint video_width = 400;
	vl::vint audio_height = 210;
	vl::vint media_height = 480;
	vl::vint subtitles_height = 210;
	std::vector<std::function<void()>> disconnect;

	void ClampSizes();

	public:
	WorkspaceLayout();
	~WorkspaceLayout();
	void SetMediaVisible(bool video, bool audio);
	[[nodiscard]] bool IsVideoVisible() const { return video_visible; }
	[[nodiscard]] bool IsAudioVisible() const { return audio_visible; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetMenuMount() const { return menuMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetToolbarMount() const { return toolbarMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetVideoMount() const { return videoMount; }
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
