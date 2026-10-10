#pragma once

#include "event_connections.h"

#include "ui_dispatch.h"

#include <GacUI.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aegisub::gacui {

class VideoAspectDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *aspect_input = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	std::function<void(std::optional<double>)> completed;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	std::optional<double> result;
	bool showing_error = false;
	bool open = false;
	bool closing = false;
	bool pending = false;
	bool owner_enabled = false;

	void Key(vl::presentation::compositions::GuiKeyEventArgs& args);
	void Accept();

	public:
	VideoAspectDialog(double initial, std::function<void(std::optional<double>)> completed);
	~VideoAspectDialog();
	VideoAspectDialog(VideoAspectDialog const&) = delete;
	VideoAspectDialog& operator=(VideoAspectDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& parent);
	void Cancel();
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string const& name) const;
};

}
