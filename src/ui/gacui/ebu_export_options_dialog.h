#pragma once

#include "../../ebu_export_settings.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {
class KeyboardShortcuts;
namespace generated {
class NumericSpinner;
}
enum class EbuExportOptionsAction { Accept,
									Cancel };
class EbuExportOptionsDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::array<vl::presentation::controls::GuiSelectableButton *, 6> tv{}, encoding{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 4> wrapping{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 3> display{};
	std::array<vl::presentation::controls::GuiButton *, 2> buttons{};
	vl::presentation::controls::GuiSinglelineTextBox *timecode = nullptr;
	generated::NumericSpinner *max_line_length = nullptr;
	vl::presentation::controls::GuiSelectableButton *inclusive = nullptr, *alignments = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	EbuExportSettings initial;
	std::optional<EbuExportSettings> result;
	std::function<void(std::optional<EbuExportSettings>)> completed;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	bool open = false, closing = false, pending = false;
	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	std::optional<EbuExportSettings> Read() const;
	void Refresh();
	void Accept();
	void Cancel();

	public:
	EbuExportOptionsDialog(EbuExportSettings initial, std::function<void(std::optional<EbuExportSettings>)> completed);
	~EbuExportOptionsDialog();
	EbuExportOptionsDialog(EbuExportOptionsDialog const&) = delete;
	EbuExportOptionsDialog& operator=(EbuExportOptionsDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] bool IsBlockingOwner() const { return IsOpen(); }
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] auto *GetTvStandardControl(EbuExportSettings::TvStandard value) const { return tv.at(static_cast<std::size_t>(value)); }
	[[nodiscard]] auto *GetTextEncodingControl(EbuExportSettings::TextEncoding value) const { return encoding.at(static_cast<std::size_t>(value)); }
	[[nodiscard]] auto *GetWrappingControl(EbuExportSettings::LineWrappingMode value) const { return wrapping.at(static_cast<std::size_t>(value)); }
	[[nodiscard]] auto *GetDisplayStandardControl(EbuExportSettings::DisplayStandard value) const { return display.at(static_cast<std::size_t>(value)); }
	[[nodiscard]] auto *GetTimecodeEditor() const { return timecode; }
	[[nodiscard]] auto *GetMaxLineLengthSpinner() const { return max_line_length; }
	[[nodiscard]] auto *GetInclusiveEndTimesControl() const { return inclusive; }
	[[nodiscard]] auto *GetTranslateAlignmentsControl() const { return alignments; }
	[[nodiscard]] auto *GetStatusControl() const { return status; }
	[[nodiscard]] auto *GetButton(EbuExportOptionsAction action) const { return buttons.at(static_cast<std::size_t>(action)); }
};
}
