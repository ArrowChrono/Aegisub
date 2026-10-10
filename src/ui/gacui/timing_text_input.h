#pragma once
#include "time_display_mode.h"
#include <GacUI.h>
#include <functional>
#include <optional>
namespace aegisub::gacui {
int ParseTimingText(vl::WString const& text, bool exact);
class TimingTextInput {
	vl::presentation::controls::GuiSinglelineTextBox& control;
	std::function<SubtitleTimeDisplayMode()> mode;
	std::function<bool()> character_allowed;
	vl::presentation::compositions::GuiCharEvent& character_event;
	vl::Ptr<vl::presentation::compositions::IGuiGraphicsEventHandler> handler;

	public:
	TimingTextInput(vl::presentation::controls::GuiSinglelineTextBox& control,
					std::function<SubtitleTimeDisplayMode()> mode, std::function<bool()> character_allowed = {});
	~TimingTextInput();
	TimingTextInput(TimingTextInput const&) = delete;
	TimingTextInput& operator=(TimingTextInput const&) = delete;
	vl::presentation::controls::GuiSinglelineTextBox& GetControl() const { return control; }
	std::optional<bool> HandleClipboardKey(vl::presentation::NativeWindowKeyInfo const& info);
	bool HandleDeleteKey(vl::presentation::NativeWindowKeyInfo const& info);
};
}
