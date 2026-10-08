#pragma once
#include "ui_dispatch.h"
#include <GacUI.h>
#include <libaegisub/log.h>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace aegisub::gacui {
struct LogViewerEntry {
	agi::log::Severity severity;
	int64_t time;
	vl::WString text, searchable;
	std::string key;
};
class LogViewerDialog {
	class Provider;
	class Rows;
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiSinglelineTextBox *search = nullptr;
	vl::presentation::controls::GuiTextList *levels = nullptr, *modes = nullptr;
	Rows *rows = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *level_combo = nullptr, *mode_combo = nullptr;
	agi::log::LogSink *sink = nullptr;
	agi::log::Emitter *emitter = nullptr;
	agi::ui::UiActivationScope activation;
	std::vector<LogViewerEntry> entries;
	std::vector<vl::WString> visible_lines;
	std::vector<std::pair<vl::vint, std::size_t>> matches;
	std::unordered_set<std::string> seen;
	std::vector<std::function<void()>> disconnect;
	std::size_t visible_entries = 0, active_match = 0;
	std::function<void(std::exception_ptr)> report_error;
	std::exception_ptr render_failure;
	bool open = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Append(LogViewerEntry entry);
	bool AppendVisible(LogViewerEntry const& entry);
	void Refresh(bool follow);
	void UpdateStatus();
	void NextMatch();
	void Attach();
	void Detach();

	public:
	explicit LogViewerDialog(std::function<void(std::exception_ptr)> report_error);
	~LogViewerDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Close();
	bool IsOpen() const { return open; }
	auto *GetWindow() const { return window.get(); }
	auto *GetSearch() const { return search; }
	auto *GetLevels() const { return levels; }
	auto *GetModes() const { return modes; }
	auto *GetLevelCombo() const { return level_combo; }
	auto *GetModeCombo() const { return mode_combo; }
	vl::presentation::controls::GuiSelectableListControl *GetRows() const;
	std::vector<LogViewerEntry> const& Entries() const { return entries; }
	std::vector<vl::WString> const& VisibleLines() const { return visible_lines; }
	std::size_t VisibleEntries() const { return visible_entries; }
	std::size_t MatchCount() const { return matches.size(); }
	vl::WString StatusText() const;
	bool HasRenderingFailure() const { return static_cast<bool>(render_failure); }
};
}
