#pragma once

#include "ui_dispatch.h"
#include <GacUI.h>
#include <libaegisub/color.h>
#include <array>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui {
class ColorPickerDialog;
namespace generated {
class NumericSpinner;
class ColorSwatchButton;
}
class DummyVideoDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<ColorPickerDialog> color_dialog;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::array<generated::NumericSpinner *, 4> numbers{};
	generated::ColorSwatchButton *color_swatch = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *resolution = nullptr;
	vl::presentation::controls::GuiSelectableButton *pattern = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::function<void(std::optional<std::string>)> completed;
	std::function<void(std::exception_ptr)> report;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	std::optional<std::string> result;
	agi::Color color;
	bool open = false, pending = false, closing = false, syncing = false, owner_enabled = true;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Refresh();
	void RefreshColor();
	void PickColor();
	void Accept();
	void Cancel();

	public:
	DummyVideoDialog(std::function<void(std::optional<std::string>)> completed, std::function<void(std::exception_ptr)> report);
	~DummyVideoDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const;
	[[nodiscard]] auto *GetColorDialog() const { return color_dialog.get(); }
	[[nodiscard]] agi::Color GetColor() const { return color; }
};
}
