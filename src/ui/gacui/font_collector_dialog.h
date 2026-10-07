#pragma once

#include "font_collector_core.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

class AssFile;
namespace aegisub::gacui {
class FontCollectorDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::array<vl::presentation::controls::GuiSelectableButton *, 4> modes{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 2> matchers{};
	vl::presentation::controls::GuiSinglelineTextBox *destination = nullptr;
	vl::presentation::controls::GuiLabel *destination_label = nullptr;
	vl::presentation::controls::GuiDocumentViewer *log = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::shared_ptr<AssFile const> snapshot;
	agi::fs::path script_path;
	std::function<void()> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	FontCollectionMode mode = FontCollectionMode::CheckFontsOnly;
	FontCollectorMatcher matcher = FontCollectorMatcher::Platform;
	std::vector<std::pair<std::string, int>> messages;
	std::string log_text;
	bool open = false, pending = false, running = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Refresh(bool normalize = false);
	void Start();
	void Browse();
	void Append(FontCollectorEvent const& event);
	void Append(std::string const& text, int severity);

	public:
	FontCollectorDialog(std::shared_ptr<AssFile const> snapshot, agi::fs::path script_path,
						std::function<void()> completed);
	~FontCollectorDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] bool IsRunning() const { return running; }
	[[nodiscard]] auto *GetControl(std::string_view name) const { return controls.at(std::string(name)); }
	[[nodiscard]] std::string const& LogText() const { return log_text; }
};
}
