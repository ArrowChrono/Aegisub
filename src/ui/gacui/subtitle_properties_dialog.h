#pragma once

#include "subtitle_document.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <array>
#include <functional>

namespace aegisub::gacui {
class SubtitlePropertiesDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *modal_owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	std::array<vl::presentation::controls::GuiSinglelineTextBox *, 12> fields{};
	vl::presentation::controls::GuiComboBoxListControl *wrap = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *matrix = nullptr;
	vl::presentation::controls::GuiSelectableButton *scale_border = nullptr;
	vl::presentation::controls::GuiButton *accept = nullptr;
	vl::presentation::controls::GuiButton *cancel = nullptr;
	vl::presentation::controls::GuiButton *help = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 2> from_video{};
	std::optional<std::pair<int, int>> video_resolution;
	std::vector<std::function<void()>> disconnect;
	std::function<void(std::optional<SubtitleScriptProperties>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<SubtitleScriptProperties> result;
	bool open = false;
	bool closing = false;
	bool pending = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void ValidateResolution();
	void Accept();
	void Cancel();

	public:
	SubtitlePropertiesDialog(AssFile const& file, std::optional<std::pair<int, int>> video_resolution,
							 std::function<void(std::optional<SubtitleScriptProperties>)> completed);
	~SubtitlePropertiesDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] auto *GetField(std::size_t index) const { return fields.at(index); }
	[[nodiscard]] auto *GetWrap() const { return wrap; }
	[[nodiscard]] auto *GetMatrix() const { return matrix; }
	[[nodiscard]] auto *GetScaleBorder() const { return scale_border; }
	[[nodiscard]] auto *GetFromVideo(std::size_t index) const { return from_video.at(index); }
	[[nodiscard]] auto *GetAcceptButton() const { return accept; }
	[[nodiscard]] auto *GetCancelButton() const { return cancel; }
	[[nodiscard]] auto *GetHelpButton() const { return help; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};
}
