#pragma once
#include "subtitle_document.h"
#include "keyboard_shortcuts.h"
#include <GacUI.h>
#include <unordered_map>

namespace agi {
class NotificationSink;
}
namespace aegisub::gacui {
struct SearchDisplayHit {
	subtitle_match_report::MatchHit live;
	std::shared_ptr<std::string const> original_text;
	std::size_t original_start = 0, original_end = 0;
	std::size_t jump_start = 0, jump_end = 0;
	std::string replacement, replaced_line;
	bool orphaned = false;
};
class SearchResultsDialog {
	class Provider;
	class ResultsList;
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	SubtitleDocument& document;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::function<void()> applied, return_focus;
	std::function<bool()> prepare;
	vl::presentation::controls::GuiWindow& owner;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiButton *copy_button = nullptr, *close_button = nullptr;
	ResultsList *list = nullptr;
	std::vector<SearchDisplayHit> hits;
	std::unordered_map<int, std::vector<std::size_t>> by_line;
	SearchReplaceSettings settings;
	SubtitleMatchEnumerator enumerate;
	agi::signal::Connection commit_connection;
	std::vector<std::function<void()>> disconnect;
	bool replace_report = false, replacements_applied = false, stale = false, open = true;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void MarkStale();
	void UpdateStatus();
	bool Recompute(AssDialogue const& line, std::vector<std::size_t>& touched);
	bool Reconcile();
	void OnCommit(AssFileCommitDetails commit);
	void Jump(int index);
	void CopySelected();
	void Init();

	public:
	SearchResultsDialog(SubtitleDocument& document, vl::presentation::controls::GuiWindow& owner, std::shared_ptr<agi::NotificationSink> notifications,
						SearchReplaceSettings settings, SearchResult result, bool replace, std::function<void()> applied, std::function<bool()> prepare, std::function<void()> return_focus);
	~SearchResultsDialog();
	void Close();
	bool IsOpen() const { return open; }
	auto *GetWindow() const { return window.get(); }
	vl::presentation::controls::GuiVirtualListView *GetList() const;
	auto *GetCopyButton() const { return copy_button; }
	auto *GetCloseButton() const { return close_button; }
	std::vector<SearchDisplayHit> const& Hits() const { return hits; }
	vl::WString StatusText() const { return status->GetText(); }
	bool IsStale() const { return stale; }
	bool ReplacementsApplied() const { return replacements_applied; }
	bool IsReplaceReport() const { return replace_report; }
};
}
