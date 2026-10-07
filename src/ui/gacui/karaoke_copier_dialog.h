#pragma once

#include "subtitle_document.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
class KeyboardShortcuts;
class KaraokeCopierDialog {
	class Session;
	std::unique_ptr<Session> session;
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::function<void(std::vector<std::pair<int, std::string>> const&)> apply;
	std::function<void()> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	bool open = false, pending = false, closing = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Run(std::function<void()> const& action);
	void Refresh();
	void RefreshPair();
	void Start();
	void Link();
	void Accept();
	void Close();
	bool OnKey(vl::presentation::NativeWindowKeyInfo const& info);
	[[nodiscard]] bool Interpolate() const;

	public:
	struct Observation {
		int source_row = -1, target_row = -1;
		std::size_t source_remaining = 0, target_remaining = 0;
		std::size_t source_selected = 0, target_selected = 0, groups = 0, stages = 0;
		std::string output;
	};
	KaraokeCopierDialog(AssFile const& file,
						std::function<void(std::vector<std::pair<int, std::string>> const&)> apply,
						std::function<void()> completed);
	~KaraokeCopierDialog();
	void Show(vl::presentation::controls::GuiWindow& parent);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] auto *GetControl(std::string const& name) const { return controls.at(name); }
	[[nodiscard]] Observation Observe() const;
};
}
