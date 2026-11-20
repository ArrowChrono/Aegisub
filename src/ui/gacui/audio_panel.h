#pragma once

#include "AegisubAudioPanel.h"
#include "audio_window.h"

namespace aegisub::gacui {
class AudioPanel final : public generated::AudioPanelLayout {
	explicit AudioPanel(bool standalone);

	public:
	static AudioPanel *Mount(vl::presentation::controls::GuiControl& host, bool standalone = false);
	[[nodiscard]] AudioPanelView GetView();
};
}
