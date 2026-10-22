#pragma once

#include "autosave_recovery.h"
#include "event_connections.h"
#include "ui_dispatch.h"

#include <GacUI.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {

class AutosaveRecoveryDialog {
	std::vector<autosave_recovery::File> catalog;
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *modal_owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	vl::presentation::controls::GuiTextList *files = nullptr;
	vl::presentation::controls::GuiTextList *versions = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	EventConnections connections;
	std::function<void(std::optional<agi::fs::path>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<agi::fs::path> result;
	vl::vint displayed_file = -1;
	bool open = false;
	bool closing = false;
	bool pending = false;

	void QueueFileSync();
	void SyncFile();
	void SyncSelection();
	void Accept();
	void Cancel();

	public:
	AutosaveRecoveryDialog(std::vector<autosave_recovery::File> files, std::function<void(std::optional<agi::fs::path>)> completed);
	~AutosaveRecoveryDialog();
	AutosaveRecoveryDialog(AutosaveRecoveryDialog const&) = delete;
	AutosaveRecoveryDialog& operator=(AutosaveRecoveryDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetFiles() const { return files; }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetVersions() const { return versions; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetOpenButton() const { return accept; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetCancelButton() const { return cancel; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};

}
