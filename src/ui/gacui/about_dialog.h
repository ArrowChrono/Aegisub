#pragma once
#include "event_connections.h"
#include <GacUI.h>
#include <memory>
namespace aegisub::gacui {
class AboutDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiDocumentViewer *credits = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	EventConnections connections;
	bool open = false;
	bool closing = false;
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
