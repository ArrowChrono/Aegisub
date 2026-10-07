#pragma once
#include "ui_dispatch.h"
#include "ui_services.h"
#include <GacUI.h>
#include <libaegisub/signal.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace aegisub::gacui {
class SubtitleDocument;
class KeyboardShortcuts;
class AttachmentManagerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiListView *list = nullptr;
	std::map<std::string, vl::presentation::controls::GuiButton *, std::less<>> buttons;
	SubtitleDocument& document;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::function<void()> completed;
	std::function<void(bool)> restore_history;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	agi::signal::Connection content_connection;
	bool open = false, pending = false, closing = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Run(std::function<void()> const& action);
	void Attach(bool font);
	void Extract();
	void Delete();
	void Close();
	void UpdateButtons();
	std::vector<int> Selection() const;

	public:
	AttachmentManagerDialog(SubtitleDocument& document, std::function<void()> completed, std::function<void(bool)> restore_history);
	~AttachmentManagerDialog();
	void Refresh();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiListView *GetList() const { return list; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(std::string const& name) const { return buttons.at(name); }
};
}
