#pragma once

#include "event_connections.h"
#include "shift_times_settings.h"
#include "ui_dispatch.h"
#include "shift_times_history.h"
#include "ui_services.h"
#include <libaegisub/fs_fwd.h>
#include <GacUI.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string_view>

namespace aegisub::gacui {
class KeyboardShortcuts;
class TimingTextInput;
class ShiftTimesDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::unique_ptr<TimingTextInput> timing_input;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::array<vl::presentation::controls::GuiSelectableButton *, 2> units{}, directions{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 3> modes{}, fields{};
	vl::presentation::controls::GuiSinglelineTextBox *time = nullptr, *frames = nullptr;
	vl::presentation::controls::GuiTextList *history_list = nullptr;
	ShiftTimesSettings settings;
	agi::vfr::Framerate fps;
	ShiftHistory history;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::optional<int> frame_value;
	bool time_valid = false, restoring_history = false, history_writable = true;
	agi::fs::path history_filename;
	std::function<void(ShiftTimesSettings const&, agi::vfr::Framerate const&)> apply;
	std::function<void()> completed;
	std::function<void(std::exception_ptr)> report;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	bool open = false, pending = false, closing = false;
	void Refresh();
	bool Read() const;
	void ReadTime();
	void ReadFrames();
	void LoadHistory();
	void LoadEntry();
	void PersistOptions();
	void Accept();
	void Cancel();

	public:
	ShiftTimesDialog(std::function<void(ShiftTimesSettings const&, agi::vfr::Framerate const&)> apply, std::function<void()> completed, std::function<void(std::exception_ptr)> report);
	~ShiftTimesDialog();
	void UpdateContext(bool has_selection, agi::vfr::Framerate const *timecodes);
	void SaveHistory(std::string const& filename, ShiftTimesResult const& result);
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] auto *GetControl(std::string_view name) const { return controls.at(std::string(name)); }
	[[nodiscard]] ShiftTimesSettings const& Settings() const { return settings; }
	[[nodiscard]] std::size_t HistorySize() const { return history.size(); }
};
}
