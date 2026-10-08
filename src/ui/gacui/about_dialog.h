#pragma once
#include <GacUI.h>
#include <functional>
#include <memory>
#include <vector>
namespace aegisub::gacui {
class AboutDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiDocumentViewer *credits = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	std::vector<std::function<void()>> disconnect;
	bool open = false;
	bool closing = false;
	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Close();

	public:
	AboutDialog();
	~AboutDialog();
	AboutDialog(AboutDialog const&) = delete;
	AboutDialog& operator=(AboutDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	bool IsOpen() const { return open; }
	vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	vl::presentation::controls::GuiDocumentViewer *GetCredits() const { return credits; }
	vl::presentation::controls::GuiButton *GetAcceptButton() const { return accept; }
};
}
