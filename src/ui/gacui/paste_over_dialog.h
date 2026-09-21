#pragma once

#include "paste_over_policy.h"
#include "ui_dispatch.h"

#include <GacUI.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {

enum class PasteOverAction { All,
							 None,
							 Times,
							 Text,
							 Apply,
							 Cancel };

// The editor owns this controller until after the native close callback. The
// owning main window must outlive it, including cancellation during shutdown.
class PasteOverDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::array<vl::presentation::controls::GuiSelectableButton *, paste_over_policy::FieldCount> fields{};
	std::array<vl::presentation::controls::GuiButton *, 6> buttons{};
	std::vector<std::function<void()>> disconnect;
	std::function<void(std::optional<std::vector<bool>>)> completed;
	std::optional<std::vector<bool>> result;
	agi::ui::UiActivationScope activation;
	bool open = false;
	bool closing = false;
	bool pending = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void SetFields(std::vector<bool> const& values);
	void Accept();
	void Cancel();

	public:
	PasteOverDialog(std::vector<bool> const& initial,
					std::function<void(std::optional<std::vector<bool>>)> completed);
	~PasteOverDialog();
	PasteOverDialog(PasteOverDialog const&) = delete;
	PasteOverDialog& operator=(PasteOverDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetField(std::size_t index) const { return fields.at(index); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(PasteOverAction action) const { return buttons.at(static_cast<std::size_t>(action)); }
};

}
