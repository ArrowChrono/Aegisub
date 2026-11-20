#pragma once

#include "AegisubEditorPanel.h"

namespace aegisub::gacui {
struct EditorMounts;

class EditorPanel final : public generated::EditorPanelLayout {
	EditorPanel();

	public:
	static EditorPanel *Mount(vl::presentation::compositions::GuiGraphicsComposition& host);
	void PopulateMounts(EditorMounts& mounts) const;
};
}
