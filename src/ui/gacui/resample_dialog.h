#pragma once

#include "resample_dialog_policy.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui {
class ResampleDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::array<vl::presentation::controls::GuiSinglelineTextBox *, 8> numbers{};
	std::array<vl::presentation::controls::GuiButton *, 8> up{}, down{};
	std::array<vl::presentation::controls::GuiComboBoxListControl *, 2> matrices{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 4> modes{};
	vl::presentation::controls::GuiSelectableButton *symmetrical = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	ResampleDialogReference reference;
	ResampleSettings settings{};
	std::function<void(std::optional<ResampleSettings>)> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	std::optional<ResampleSettings> result;
	bool open = false, pending = false, closing = false, syncing = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	bool ReadNumbers();
	void Refresh();
	void Step(std::size_t index, int direction);
	void SourceFromScript();
	void DestinationFromVideo();
	void Accept();
	void Cancel();

	public:
	ResampleDialog(ResampleDialogReference reference, std::function<void(std::optional<ResampleSettings>)> completed);
	~ResampleDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] auto *GetControl(std::string_view name) const { return controls.at(std::string(name)); }
	[[nodiscard]] ResampleSettings const& Settings() const { return settings; }
	[[nodiscard]] ResampleDialogReference const& Reference() const { return reference; }
};
}
