#pragma once

#include "ui_dispatch.h"

#include <GacUI.h>
#include <libaegisub/vfr.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {

class VideoJumpDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *frame_input = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *time_input = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	agi::vfr::Framerate timecodes;
	std::function<void(std::optional<int>)> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	std::optional<int> result;
	int target = 0;
	vl::vint frame_length = 1;
	bool syncing = false;
	bool open = false;
	bool closing = false;
	bool pending = false;
	bool owner_enabled = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void UpdateFrame();
	void UpdateTime();
	void InputTime(vl::presentation::compositions::GuiCharEventArgs& args);
	void Key(vl::presentation::compositions::GuiKeyEventArgs& args);
	void Accept();

	public:
	VideoJumpDialog(int frame_count, int initial_frame, agi::vfr::Framerate const& timecodes, std::function<void(std::optional<int>)> completed);
	~VideoJumpDialog();
	VideoJumpDialog(VideoJumpDialog const&) = delete;
	VideoJumpDialog& operator=(VideoJumpDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& parent);
	void Cancel();
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetFrameInput() const { return frame_input; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetTimeInput() const { return time_input; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetAcceptButton() const { return accept; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetCancelButton() const { return cancel; }
};

}
