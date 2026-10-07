#pragma once
#include "subtitle_document.h"
#include <GacUI.h>
#include <libaegisub/spellchecker.h>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
class SpellCheckerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	SubtitleDocument& document;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::unique_ptr<agi::SpellChecker> engine;
	std::function<bool()> prepare;
	std::function<void(bool)> changed;
	std::map<std::string, vl::presentation::controls::GuiControl *> controls;
	std::vector<std::function<void()>> disconnect;
	std::vector<std::string> language_codes;
	std::map<std::string, std::string> replacements;
	std::set<std::string> ignored;
	agi::signal::Connection content_connection, active_connection;
	presentation::Revision revision = 0;
	int row = -1, line_id = -1, start_row = -1, automatic_commit = -1;
	std::size_t cursor = 0, word_start = 0, word_length = 0;
	std::string current_word, checked_text;
	bool wrapped = false, open = false, closing = false, local = false, syncing = false, had_word = false, stale = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Reset();
	void FindNext();
	void Display(std::string const& word);
	void Replace(bool all);
	void RefreshDictionaryButtons();
	void Observe();
	void Close();
	void Run(std::function<void()> const& action, bool prepare_owner = true);

	public:
	SpellCheckerDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<bool()> prepare, std::function<void(bool)> changed);
	~SpellCheckerDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	bool IsOpen() const { return open; }
	void SetOwnerReady(bool ready);
	auto *GetWindow() const { return window.get(); }
	auto *GetControl(std::string const& name) const { return controls.at(name); }
};
}
