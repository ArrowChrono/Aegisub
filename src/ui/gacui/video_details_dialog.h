#pragma once

#include "video_session.h"

#include <GacUI.h>

#include <array>
#include <memory>
#include <vector>

namespace aegisub::gacui {

class VideoDetailsDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::array<vl::presentation::controls::GuiLabel *, 11> labels{};
	std::array<vl::presentation::controls::GuiSinglelineTextBox *, 11> values{};
	vl::presentation::controls::GuiButton *accept = nullptr;
	std::vector<std::function<void()>> disconnect;
	bool open = false;
	bool closing = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Accept();

	public:
	VideoDetailsDialog(VideoSessionSnapshot const& state, VideoSessionDetails const& details);
	~VideoDetailsDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetAcceptButton() const { return accept; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetLabel(std::size_t index) const { return labels.at(index); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetValue(std::size_t index) const { return values.at(index); }
};

}
