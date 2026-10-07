#pragma once
#include "timing_processor_settings.h"
#include "ui_dispatch.h"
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
class KeyboardShortcuts;
class TimingProcessorDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::array<vl::presentation::controls::GuiSinglelineTextBox *, 8> numbers{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 5> checks{};
	vl::presentation::controls::GuiScroll *bias = nullptr;
	vl::presentation::controls::GuiTextList *styles = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	TimingProcessorReference reference;
	TimingProcessorSettings settings;
	std::function<void(TimingProcessorSettings const&)> apply;
	std::function<void()> completed;
	std::shared_ptr<agi::NotificationSink> error_notifications;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	bool open = false, pending = false, closing = false;
	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	bool ReadNumbers();
	void Refresh();
	void CheckAll(bool checked);
	void Accept();
	void Cancel();

	public:
	TimingProcessorDialog(std::vector<std::string> const& style_names, TimingProcessorReference reference, std::function<void(TimingProcessorSettings const&)> apply, std::function<void()> completed);
	~TimingProcessorDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	auto *GetWindow() const { return window.get(); }
	auto *GetControl(std::string const& name) const { return controls.at(name); }
	bool IsOpen() const { return open || pending; }
	TimingProcessorSettings const& Settings() const { return settings; }
};
}
