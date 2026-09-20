#pragma once

#include "subtitle_document.h"
#include "ui_dispatch.h"

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace agi {
class FileDialogService;
class InteractionSink;
}

namespace aegisub::gacui {

class SubtitleGrid;
class SubtitleLoader;

enum class EditorAction : std::uint8_t { Open,
										 Save,
										 SaveAs,
										 Undo,
										 Redo,
										 Apply,
										 Discard,
										 CancelLoad };

// A single-window editor adapter. The native window owns its controls; the
// controller must be destroyed before the window and after loader shutdown.
class EditorWindow {
	vl::presentation::controls::GuiWindow& window;
	vl::presentation::controls::GuiControl& container;
	SubtitleDocument& document;
	SubtitleLoader& loader;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::InteractionSink> interactions;
	std::function<void(std::exception_ptr)> report_error;
	agi::ui::UiActivationScope activation;
	std::vector<std::function<void()>> disconnect;
	std::array<vl::presentation::controls::GuiButton *, 8> buttons{};
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *summary = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *editor = nullptr;
	SubtitleGrid *grid = nullptr;
	SubtitleTextSelection before_selection;
	bool updating_editor = false;
	bool draft = false;
	bool refreshing_rows = false;
	bool cancel_requested = false;
	vl::WString activity;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	void RunAction(std::function<void()> const& action);
	void RefreshState();
	void LoadEditor();
	void SelectionChanged();
	void RefreshRows(bool ensure_active_visible);
	SubtitleTextSelection CaptureTextSelection() const;
	void RestoreTextSelection(SubtitleTextSelection const& selection);
	bool ConfirmDiscardChanges(bool allow_save_while_loading = false);
	bool SaveDocument(bool save_as);
	bool ApplyDraft();
	void OnKey(vl::presentation::compositions::GuiKeyEventArgs& args);

	public:
	EditorWindow(vl::presentation::controls::GuiWindow& window, SubtitleDocument& document,
				 SubtitleLoader& loader, std::shared_ptr<agi::FileDialogService> files,
				 std::shared_ptr<agi::InteractionSink> interactions,
				 std::function<void(std::exception_ptr)> report_error,
				 vl::presentation::controls::GuiControl *container = nullptr);
	~EditorWindow();
	EditorWindow(EditorWindow const&) = delete;
	EditorWindow& operator=(EditorWindow const&) = delete;

	void Open();
	bool Save(bool save_as = false);
	bool ApplyText();
	void DiscardDraft();
	void Undo();
	void Redo();
	void CancelLoad();
	bool RequestClose();

	[[nodiscard]] bool HasDraft() const { return draft; }
	[[nodiscard]] SubtitleGrid *GetGrid() const { return grid; }
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetTextEditor() const { return editor; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(EditorAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
};

}
