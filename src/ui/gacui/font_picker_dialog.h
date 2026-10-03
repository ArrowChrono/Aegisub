#pragma once

#include "ui_dispatch.h"

#include <GacUI.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace aegisub::gacui {

enum class FontPickerAction { Accept,
							  Cancel };

/// A face name and point size entry seeded with the value in effect at the caret.
/// GacUI has no font dialog, and the wx command's family catalog is wx-side, so
/// this keeps the same tags and the same only-what-changed write rule without
/// pulling the catalog into the host.
///
/// The editor owns this controller until after the native close callback, as it
/// does the colour entry.
class FontPickerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiSinglelineTextBox *face = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *size = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 2> buttons{};
	std::vector<std::function<void()>> disconnect;
	std::function<void(std::optional<std::pair<std::string, int>>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<std::pair<std::string, int>> result;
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
	FontPickerDialog(std::string face, int point_size, std::function<void(std::optional<std::pair<std::string, int>>)> completed);
	~FontPickerDialog();
	FontPickerDialog(FontPickerDialog const&) = delete;
	FontPickerDialog& operator=(FontPickerDialog const&) = delete;

	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(FontPickerAction action) const { return buttons.at(static_cast<std::size_t>(action)); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetFaceEditor() const { return face; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetSizeEditor() const { return size; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};

}
