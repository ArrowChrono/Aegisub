#pragma once

#include "ui_dispatch.h"
#include "ui_services.h"
#include <GacUI.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui {
class KeyboardShortcuts;
struct AutomationManagerRow {
	std::string id, name, filename, description, author, version, engine, info;
	bool is_global = false;
	bool loaded = false;
};
struct AutomationManagerSnapshot {
	std::vector<AutomationManagerRow> rows;
	std::string info, status;
	bool busy = false;
};
struct AutomationManagerActions {
	std::function<AutomationManagerSnapshot()> snapshot;
	std::function<void()> add, rescan, help;
	std::function<void(std::string const&)> remove, reload;
};
class AutomationManagerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window, info_window;
	vl::presentation::controls::GuiListView *list = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *info_text = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::unique_ptr<KeyboardShortcuts> keyboard, info_keyboard;
	std::shared_ptr<agi::NotificationSink> notifications;
	AutomationManagerActions actions;
	AutomationManagerSnapshot state;
	std::function<void()> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation, completion_activation;
	bool open = false, closing = false, pending = false, running = false, syncing = false, info_open = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	AutomationManagerRow const *Selected() const;
	void UpdateDisplay();
	void Run(std::function<void()> const& action);
	void ShowInfo();
	void CopyInfo();
	void Detach();

	public:
	AutomationManagerDialog(AutomationManagerActions actions, std::function<void()> completed);
	~AutomationManagerDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Close();
	void Refresh();
	void SetSnapshot(AutomationManagerSnapshot snapshot);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetInfoWindow() const { return info_open ? info_window.get() : nullptr; }
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetInfoText() const { return info_text; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const { return controls.at(std::string(name)); }
	[[nodiscard]] vl::presentation::controls::GuiListView *GetListView() const { return list; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] agi::ui::WeakLifetime GetLifetime() const { return activation.GetLifetime(); }
};
}
