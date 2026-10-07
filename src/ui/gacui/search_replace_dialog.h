#pragma once
#include "subtitle_document.h"
#include "keyboard_shortcuts.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <map>
#include <memory>

namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
class SearchResultsDialog;
class SearchReplaceDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	SubtitleDocument& document;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::function<void()> applied;
	std::function<bool()> prepare;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *find_text = nullptr, *replace_text = nullptr;
	vl::presentation::controls::GuiTextList *style_list = nullptr, *find_items = nullptr, *replace_items = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *find_combo = nullptr, *replace_combo = nullptr;
	vl::presentation::controls::GuiLabel *replace_label = nullptr;
	std::array<std::vector<vl::presentation::controls::GuiSelectableButton *>, 2> groups;
	std::map<std::string, vl::presentation::controls::GuiButton *> buttons;
	std::vector<std::function<void()>> disconnect;
	agi::signal::Connection document_connection, selection_connection;
	SearchCursor cursor;
	std::optional<SearchReplaceSettings> last_settings;
	std::unique_ptr<SearchResultsDialog> results;
	agi::ui::UiActivationScope activation;
	std::vector<std::string> styles;
	bool open = false, closing = false, has_replace = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	SearchReplaceSettings Settings() const;
	void Persist();
	void PopulateStyles();
	void UpdateHistory();
	void Process(SearchOperation operation, bool last = false);
	void Close();
	void Focus();

	public:
	SearchReplaceDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<void()> applied, std::function<bool()> prepare);
	~SearchReplaceDialog();
	void Show(vl::presentation::controls::GuiWindow& parent, bool replace);
	bool ExecuteLast(SearchOperation operation);
	bool IsOpen() const { return open; }
	bool HasSearch() const { return last_settings.has_value(); }
	auto *GetWindow() const { return window.get(); }
	auto *GetFindText() const { return find_text; }
	auto *GetReplaceText() const { return replace_text; }
	auto *GetStyles() const { return style_list; }
	auto *GetResults() const { return results.get(); }
	auto *GetButton(std::string const& name) const { return buttons.at(name); }
};
}
