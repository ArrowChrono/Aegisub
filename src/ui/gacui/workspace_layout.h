#pragma once

#include "AegisubWorkspace.h"

namespace aegisub::gacui {

// The generated control owns the visual tree; existing C++ controllers own
// document and media behavior. No runtime reflection is needed for these mounts.
class WorkspaceLayout final : public generated::WorkspaceLayout {
	public:
	[[nodiscard]] vl::presentation::controls::GuiControl *GetMenuMount() const { return menuMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetVideoMount() const { return videoMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetAudioMount() const { return audioMount; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetEditorMount() const { return editorMount; }
	[[nodiscard]] vl::presentation::compositions::GuiTableComposition *GetLayoutTable() const { return table; }
};

}
