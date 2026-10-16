#pragma once
#include "event_connections.h"
#include "preferences_options.h"
#include "ui_dispatch.h"
#include <map>
#include <set>
#include <vector>
#include <utility>
#include <GacUI.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
class UiTimer;
namespace agi {
class NotificationSink;
class InteractionSink;
class FileDialogService;
namespace hotkey {
class Hotkey;
}
}
namespace aegisub::gacui {
class FontPickerDialog;
class ColorPickerDialog;
class KeyboardShortcuts;
class PreferencesDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<FontPickerDialog> font_picker;
	std::unique_ptr<ColorPickerDialog> color_picker;
	std::array<agi::Color, 4> audio_colors;
	agi::Color audio_seconds_color;
	std::array<agi::Color, 13> grid_colors;
	std::vector<std::pair<std::string, std::string>> audio_scheme_choices;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::shared_ptr<agi::InteractionSink> interactions;
	std::shared_ptr<agi::FileDialogService> files;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	int show_generation = 0;
	agi::ui::UiActivationScope activation;
	PreferencesOptions baseline;
	std::vector<std::pair<std::string, std::string>> audio_provider_choices, audio_player_choices, video_provider_choices;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	struct HotkeyRow {
		std::string context, command, keys;
		HotkeyRow(std::string context, std::string command, std::string keys) : context(std::move(context)), command(std::move(command)), keys(std::move(keys)) {}
		std::string const& Context() const { return context; }
		std::string const& CmdName() const { return command; }
		std::string const& Str() const { return keys; }
	};
	std::vector<HotkeyRow> hotkey_rows;
	std::set<std::string> hotkey_contexts;
	std::vector<int> visible_hotkey_rows;
	std::vector<std::string> visible_hotkey_contexts;
	std::map<std::string, std::string> hotkey_commands;
	std::unique_ptr<KeyboardShortcuts> hotkey_keyboard;
	int editing_hotkey = -1;
	bool hotkeys_changed = false, hotkey_syncing = false;
	std::map<std::string, std::string> command_descriptions;
	std::vector<std::string> command_buttons;
	bool command_button_syncing = false;
	int editing_command_button = -1;
	void RefreshCommandButtons(int selected = -1);
	void SelectCommandButton();
	void EditCommandButton();
	void NewCommandButton(bool edit);
	void DeleteCommandButton();
	void MoveCommandButton(int direction);
	void ChangeCommandButton();
	void LoadHotkeys();
	void FilterHotkeys();
	void SelectHotkey();
	void EditHotkey();
	void NewHotkey();
	void DeleteHotkey();
	void ChangeHotkey();
	void ApplyHotkeys();
	std::function<std::string()> discord_status_provider;
	std::unique_ptr<UiTimer> discord_status_timer;
	void RefreshDiscordStatus();
	void StartDiscordStatusTimer();
	void StopDiscordStatusTimer();
	std::function<void()> changed;
	EventConnections connections;
	bool open = false, syncing = false, reopen = false;
	std::optional<PreferencesOptions> ReadForm() const;
	void Load();
	void Refresh();
	void Apply(bool close);
	void PickFont(bool grid);
	void PickAudioColor(std::size_t slot);
	void PickAudioSecondsColor();
	void PickGridColor(std::size_t slot);
	void RefreshAudioColorSwatches();
	void RefreshGridColorSwatches();
	void PickDirectory(vl::presentation::controls::GuiSinglelineTextBox& text, std::string const& title);
	void RestoreDefaults();
	void Close();

	public:
	explicit PreferencesDialog(std::function<void()> changed = {}, std::shared_ptr<agi::hotkey::Hotkey> hotkeys = {}, std::map<std::string, std::string> commands = {});
	~PreferencesDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void SetDiscordStatusProvider(std::function<std::string()> provider);
	void SetCommandLabels(std::map<std::string, std::string> labels) { hotkey_commands = std::move(labels); }
	void SetCommandDescriptions(std::map<std::string, std::string> descriptions) { command_descriptions = std::move(descriptions); }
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
