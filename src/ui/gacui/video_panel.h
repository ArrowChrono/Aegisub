#pragma once

#include "AegisubVideoPanel.h"
#include "event_connections.h"
#include "video_window.h"

namespace aegisub::gacui {
class VideoPanel final : public generated::VideoPanelLayout {
	VideoScrollContainer *video_viewport = nullptr;
	vl::vint rail_scroll_chrome_width = 0;
	bool updating_video_tools_minimum = false;
	EventConnections connections;

	explicit VideoPanel(bool standalone);
	void UpdateVideoToolsMinimum();

	public:
	static VideoPanel *Mount(vl::presentation::controls::GuiControl& host, bool standalone = false);
	[[nodiscard]] VideoPanelView GetView();
	[[nodiscard]] auto *GetSecondaryMount() const { return secondaryDisplay; }
	[[nodiscard]] auto *GetSecondaryStrip() const { return secondaryStrip; }
	[[nodiscard]] auto *GetViewport() const { return video_viewport; }
};
}
