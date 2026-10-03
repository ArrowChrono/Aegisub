#pragma once

#include "ui_dispatch.h"

#include <libaegisub/color.h>

#include <GacUI.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aegisub::gacui {

enum class ColorPickerAction { Accept,
							   Cancel };

/// The ASS style colour form the entry field uses, "&HAABBGGRR" with the alpha
/// byte first and 0 meaning opaque.
std::string FormatColorText(agi::Color color);

/// Read that form back, also accepting the six-digit "&HBBGGRR" spelling whose
/// omitted alpha byte is opaque. Returns nullopt for anything else so the dialog
/// can refuse to apply a value it cannot name.
std::optional<agi::Color> ParseColorText(std::string const& text);

/// A colour entry seeded with the value in effect at the caret. The editor owns
/// this controller until after the native close callback, as it does the
/// paste-over chooser.
class ColorPickerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiSinglelineTextBox *value = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 2> buttons{};
	std::vector<std::function<void()>> disconnect;
	std::function<void(std::optional<agi::Color>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<agi::Color> result;
	bool open = false;
	bool closing = false;
	bool pending = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Accept();
	void Cancel();

	public:
	ColorPickerDialog(vl::WString title, agi::Color initial, std::function<void(std::optional<agi::Color>)> completed);
	~ColorPickerDialog();
	ColorPickerDialog(ColorPickerDialog const&) = delete;
	ColorPickerDialog& operator=(ColorPickerDialog const&) = delete;

	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(ColorPickerAction action) const { return buttons.at(static_cast<std::size_t>(action)); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetValueEditor() const { return value; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};

}
