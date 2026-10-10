#pragma once
#include "preferences_options.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
namespace agi {
class NotificationSink;
class InteractionSink;
}
namespace aegisub::gacui {
class FontPickerDialog;
class PreferencesDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<FontPickerDialog> font_picker;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::shared_ptr<agi::InteractionSink> interactions;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	int show_generation = 0;
	agi::ui::UiActivationScope activation;
	PreferencesOptions baseline;
	std::function<void()> changed;
	std::vector<std::function<void()>> disconnect;
	bool open = false, syncing = false, reopen = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	std::optional<PreferencesOptions> ReadForm() const;
	void Load();
	void Refresh();
	void Apply(bool close);
	void PickFont(bool grid);
	void RestoreDefaults();
	void Close();

	public:
	explicit PreferencesDialog(std::function<void()> changed = {});
	~PreferencesDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open; }
	[[nodiscard]] int ShowGeneration() const { return show_generation; }
	[[nodiscard]] auto *GetWindow() const { return window.get(); }
	[[nodiscard]] FontPickerDialog *GetFontPickerDialog() const { return font_picker.get(); }
	[[nodiscard]] vl::presentation::controls::GuiTreeView *GetPageTree() const;
	[[nodiscard]] int SelectedPage() const;
	[[nodiscard]] vl::presentation::compositions::GuiGraphicsComposition *GetComposition(std::string const& name) const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string const& name) const;
};
}
