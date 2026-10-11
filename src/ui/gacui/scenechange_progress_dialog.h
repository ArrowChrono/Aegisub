#pragma once

#include <GacUI.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace aegisub::gacui {
struct VideoOpenProgress;

class SceneChangeProgressDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	vl::presentation::controls::GuiScroll *progress = nullptr;
	vl::presentation::controls::GuiLabel *message = nullptr;
	vl::presentation::controls::GuiLabel *progress_label = nullptr;
	std::function<void()> request_cancel;
	std::vector<std::function<void()>> disconnect;
	bool open = false;
	bool cancelling = false;
	bool can_cancel = true;
	std::string default_message;
	bool allow_close = false;

	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void RequestCancel();

	public:
	explicit SceneChangeProgressDialog(std::function<void()> cancel, bool can_cancel = true,
									   std::string const& window_title = "Generating keyframes", std::string message = "Generating keyframes...");
	~SceneChangeProgressDialog();
	SceneChangeProgressDialog(SceneChangeProgressDialog const&) = delete;
	SceneChangeProgressDialog& operator=(SceneChangeProgressDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Update(VideoOpenProgress const& state, bool cancelling = false);
	void Close();
	bool IsOpen() const { return open; }
	bool IsCancelling() const { return cancelling; }
	vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	vl::presentation::controls::GuiButton *GetCancelButton() const { return cancel; }
	vl::presentation::controls::GuiScroll *GetProgress() const { return progress; }
	vl::presentation::controls::GuiLabel *GetMessageLabel() const { return message; }
	vl::presentation::controls::GuiLabel *GetProgressLabel() const { return progress_label; }
};
}
