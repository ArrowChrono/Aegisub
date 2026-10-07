#pragma once

#include "subtitle_document.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
class SelectLinesDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	SubtitleDocument& document;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::function<void(std::string const&, bool)> applied;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *match_text = nullptr;
	std::map<std::string, vl::presentation::controls::GuiButton *> buttons;
	std::array<std::vector<vl::presentation::controls::GuiSelectableButton *>, 4> groups;
	std::vector<std::function<void()>> disconnect;
	bool open = false, closing = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Persist();
	void Process(bool accept);
	void Close();
	int Selected(std::size_t group) const;
	bool Checked(char const *name) const;

	public:
	SelectLinesDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<void(std::string const&, bool)> applied);
	~SelectLinesDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	auto *GetWindow() const { return window.get(); }
	auto *GetMatchText() const { return match_text; }
	auto *GetButton(std::string const& name) const { return buttons.at(name); }
	bool IsOpen() const { return open; }
};
}
