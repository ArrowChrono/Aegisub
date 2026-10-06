#pragma once
#include "ui_dispatch.h"
#include <GacUI.h>
#include <functional>
#include <memory>
#include <vector>

namespace aegisub::gacui {
class TextImportOptionsDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *actor_separator = nullptr, *comment_starter = nullptr;
	vl::presentation::controls::GuiSelectableButton *include_blank = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr, *cancel = nullptr;
	std::vector<std::function<void()>> disconnect;
	std::function<void(bool)> completed;
	agi::ui::UiActivationScope activation;
	bool open = false, pending = false, closing = false, accepted = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Close(bool accept);

	public:
	explicit TextImportOptionsDialog(std::function<void(bool)> completed);
	~TextImportOptionsDialog();
	void Show(vl::presentation::controls::GuiWindow& parent);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] auto GetWindow() const { return window.get(); }
	[[nodiscard]] auto GetActorSeparator() const { return actor_separator; }
	[[nodiscard]] auto GetCommentStarter() const { return comment_starter; }
	[[nodiscard]] auto GetIncludeBlank() const { return include_blank; }
	[[nodiscard]] auto GetAcceptButton() const { return accept; }
	[[nodiscard]] auto GetCancelButton() const { return cancel; }
};
}
