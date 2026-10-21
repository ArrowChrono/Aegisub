#pragma once

#include "event_connections.h"
#include "ui_dispatch.h"
#include "ui_services.h"

#include <GacUI.h>

#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

namespace aegisub::gacui {

using SingleChoiceRequestHandler = std::function<void(agi::SingleChoiceInteractionRequest const&, std::function<void(std::optional<int>)>)>;

std::shared_ptr<agi::SingleChoiceInteractionSink> CreateWorkerSingleChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, SingleChoiceRequestHandler show);

class SingleChoiceDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *modal_owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	vl::presentation::controls::GuiTextList *choices = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	EventConnections connections;
	std::function<void(std::optional<int>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<int> result;
	bool scrollable = false;
	bool syncing = false;
	bool open = false;
	bool closing = false;
	bool pending = false;

	void SyncSelection();
	void QueueSelectionSync();
	void Accept();
	void Cancel();

	public:
	SingleChoiceDialog(agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> completed);
	~SingleChoiceDialog();
	SingleChoiceDialog(SingleChoiceDialog const&) = delete;
	SingleChoiceDialog& operator=(SingleChoiceDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetChoices() const { return choices; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetAcceptButton() const { return accept; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetCancelButton() const { return cancel; }
	[[nodiscard]] bool IsScrollable() const { return scrollable; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};

}
