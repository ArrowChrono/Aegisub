#pragma once
#include "subtitle_document.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace agi {
class NotificationSink;
namespace hotkey {
class Hotkey;
}
}
namespace aegisub::gacui {
class KeyboardShortcuts;
struct TranslationPlayback {
	std::function<bool(bool)> ready;
	std::function<void(bool)> play;
	std::function<void(int)> seek;
	std::function<void()> stop;
	std::function<void()> stop_audio;
};
class TranslationAssistantDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	SubtitleDocument& document;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::shared_ptr<agi::NotificationSink> error_notifications;
	std::string completion_notice;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	TranslationPlayback playback;
	std::function<void()> completed;
	std::function<bool(std::string const&, bool)> host_command;
	agi::ui::UiActivationScope activation;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	vl::presentation::controls::GuiDocumentViewer *original = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *translation = nullptr;
	vl::presentation::controls::GuiLabel *line_number = nullptr;
	vl::presentation::controls::GuiSelectableButton *preview = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *> controls;
	std::vector<std::function<void()>> disconnect;
	agi::signal::Connection content_connection, active_connection;
	std::vector<std::unique_ptr<AssDialogueBlock>> blocks;
	std::size_t block = 0;
	std::string active_text;
	int line_id = -1;
	presentation::Revision revision = 0;
	bool open = false, closing = false, pending = false, local = false, suppress_char = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	bool BadBlock(std::size_t index) const;
	bool Move(bool forward);
	void ObserveDocument();
	void Reset(bool initial = false);
	void Display();
	void Commit(bool advance);
	void InsertOriginal();
	void Finish();
	void Close();
	bool Key(vl::presentation::NativeWindowKeyInfo const& info);
	bool Execute(std::string const& command, bool repeat = false);

	public:
	TranslationAssistantDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications,
							   std::shared_ptr<agi::hotkey::Hotkey> hotkeys, TranslationPlayback playback, std::function<void()> completed, std::function<bool(std::string const&, bool)> host_command);
	~TranslationAssistantDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void SetPlayback(TranslationPlayback callbacks) {
		playback = std::move(callbacks);
		RefreshPlayback();
	}
	void RefreshPlayback();
	auto *GetWindow() const { return window.get(); }
	auto *GetControl(std::string const& name) const { return controls.at(name); }
	auto *GetTranslation() const { return translation; }
	auto *GetOriginal() const { return original; }
	std::size_t CurrentBlock() const { return block; }
	bool IsOpen() const { return open || pending; }
};
}
