#include "preferences_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "ui_timer.h"
#ifdef WITH_DISCORD_PRESENCE
#include "discord_presence_model.h"
#endif
#include "numeric_spinner.h"
#include "keyboard_shortcuts.h"
#include "hotkey_config.h"
#include <libaegisub/hotkey.h>
#include <libaegisub/string_utils.h>
#include "AegisubPreferences.h"
#include "font_picker_dialog.h"
#include "color_picker_dialog.h"
#include "AegisubColorSwatch.h"
#include "options.h"
#include "audio_provider_factory.h"
#include "include/aegisub/audio_player.h"
#include "video_provider_manager.h"
#include "video_property_update.h"
#include "include/aegisub/toolbar.h"
#include "ass_style_storage.h"
#include "preferences_placeholders.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <exception>
#include <initializer_list>
#include <map>
#include <algorithm>
#include <vector>
#include <utility>
namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class PreferencesWindow final : public generated::PreferencesWindow {
	public:
	std::map<std::string, GuiControl *> controls_by_name;

	IDescriptable *QueryService(WString const& identifier) override {
		if (identifier == IGuiAltActionHost::Identifier && GetOpening() && previewValue167 && previewValue167->GetEnabled() && IsBodyEditorFocused(*this, previewValue167))
			return nullptr;
		return generated::PreferencesWindow::QueryService(identifier);
	}
#define EXPOSE(name) using generated::PreferencesWindow::name;
	EXPOSE(pages)
	EXPOSE(generalPage)
	EXPOSE(interfacePage)
	EXPOSE(recentGroup)
	EXPOSE(fontNamesGroup)
	EXPOSE(editGroup)
	EXPOSE(counterGroup)
	EXPOSE(localized)
	EXPOSE(contains)
	EXPOSE(expand)
	EXPOSE(compact)
	EXPOSE(ignoreWhitespace)
	EXPOSE(ignorePunctuation)
	EXPOSE(fontFace)
	EXPOSE(fontSize)
	EXPOSE(gridFontFace)
	EXPOSE(gridFontSize)
	EXPOSE(chooseGridFont)
	EXPOSE(findHistory)
	EXPOSE(chooseFont)
	EXPOSE(validation)
	EXPOSE(accept)
	EXPOSE(cancel)
	EXPOSE(apply)
	EXPOSE(restore)
	EXPOSE(help)
	EXPOSE(previewLabel006)
	EXPOSE(previewLabel017)
	EXPOSE(previewLabel110)
	EXPOSE(previewLabel111)
	EXPOSE(previewLabel194)
	EXPOSE(previewLabel195)
	EXPOSE(previewLabel200)
	EXPOSE(previewLabel201)
	EXPOSE(previewLabel205)
	EXPOSE(previewLabel206)
	EXPOSE(previewLabel208)
	EXPOSE(previewLabel209)
	EXPOSE(previewLabel210)
	EXPOSE(previewValue000)
	EXPOSE(previewValue001)
	EXPOSE(previewValue002)
	EXPOSE(previewValue003)
	EXPOSE(previewValue004)
	EXPOSE(previewValue005)
	EXPOSE(previewValue006)
	EXPOSE(previewValue007)
	EXPOSE(previewValue008)
	EXPOSE(previewValue009)
	EXPOSE(previewValue010)
	EXPOSE(previewValue011)
	EXPOSE(previewValue012)
	EXPOSE(previewValue013)
	EXPOSE(previewValue014)
	EXPOSE(previewValue015)
	EXPOSE(previewValue016)
	EXPOSE(previewValue017)
	EXPOSE(previewValue018)
	EXPOSE(previewValue019)
	EXPOSE(previewValue020)
	EXPOSE(previewValue021)
	EXPOSE(previewValue022)
	EXPOSE(previewValue023)
	EXPOSE(previewValue024)
	EXPOSE(previewValue025)
	EXPOSE(previewValue026)
	EXPOSE(previewValue027)
	EXPOSE(previewValue028)
	EXPOSE(previewValue029)
	EXPOSE(previewValue030)
	EXPOSE(previewValue031)
	EXPOSE(previewValue032)
	EXPOSE(previewValue033)
	EXPOSE(previewValue034)
	EXPOSE(previewValue035)
	EXPOSE(previewValue036)
	EXPOSE(previewValue037)
	EXPOSE(previewValue038)
	EXPOSE(previewValue039)
	EXPOSE(previewValue040)
	EXPOSE(previewValue041)
	EXPOSE(previewValue042)
	EXPOSE(previewValue043)
	EXPOSE(previewValue044)
	EXPOSE(previewValue045)
	EXPOSE(previewValue046)
	EXPOSE(previewValue047)
	EXPOSE(previewValue048)
	EXPOSE(previewValue049)
	EXPOSE(previewValue050)
	EXPOSE(previewValue051)
	EXPOSE(previewValue052)
	EXPOSE(previewValue053)
	EXPOSE(previewValue054)
	EXPOSE(previewValue055)
	EXPOSE(previewValue056)
	EXPOSE(previewValue057)
	EXPOSE(previewValue058)
	EXPOSE(previewValue059)
	EXPOSE(previewValue060)
	EXPOSE(previewValue061)
	EXPOSE(previewValue062)
	EXPOSE(previewValue063)
	EXPOSE(previewValue064)
	EXPOSE(previewValue065)
	EXPOSE(previewValue066)
	EXPOSE(previewValue067)
	EXPOSE(previewValue068)
	EXPOSE(previewValue069)
	EXPOSE(previewValue070)
	EXPOSE(previewValue071)
	EXPOSE(previewValue072)
	EXPOSE(previewValue073)
	EXPOSE(previewValue074)
	EXPOSE(previewValue075)
	EXPOSE(previewValue076)
	EXPOSE(previewValue077)
	EXPOSE(previewValue078)
	EXPOSE(previewValue079)
	EXPOSE(previewValue080)
	EXPOSE(previewValue081)
	EXPOSE(previewValue082)
	EXPOSE(previewValue083)
	EXPOSE(previewValue084)
	EXPOSE(previewValue085)
	EXPOSE(previewValue086)
	EXPOSE(previewValue087)
	EXPOSE(previewValue088)
	EXPOSE(previewValue089)
	EXPOSE(previewValue090)
	EXPOSE(previewValue091)
	EXPOSE(previewValue092)
	EXPOSE(previewValue093)
	EXPOSE(previewValue094)
	EXPOSE(previewValue095)
	EXPOSE(previewValue096)
	EXPOSE(previewValue097)
	EXPOSE(previewValue098)
	EXPOSE(previewValue099)
	EXPOSE(previewValue100)
	EXPOSE(previewValue101)
	EXPOSE(previewValue102)
	EXPOSE(previewValue103)
	EXPOSE(previewValue104)
	EXPOSE(previewValue105)
	EXPOSE(previewValue106)
	EXPOSE(previewValue107)
	EXPOSE(previewValue108)
	EXPOSE(previewValue109)
	EXPOSE(previewValue110)
	EXPOSE(previewValue111)
	EXPOSE(previewValue112)
	EXPOSE(previewValue113)
	EXPOSE(previewValue114)
	EXPOSE(previewValue117)
	EXPOSE(previewValue118)
	EXPOSE(previewValue119)
	EXPOSE(previewValue120)
	EXPOSE(previewValue121)
	EXPOSE(previewValue122)
	EXPOSE(previewValue123)
	EXPOSE(previewValue124)
	EXPOSE(previewValue125)
	EXPOSE(previewValue126)
	EXPOSE(previewValue127)
	EXPOSE(previewValue128)
	EXPOSE(previewValue129)
	EXPOSE(previewValue130)
	EXPOSE(previewValue131)
	EXPOSE(previewValue132)
	EXPOSE(previewValue133)
	EXPOSE(previewValue134)
	EXPOSE(previewValue135)
	EXPOSE(previewValue136)
	EXPOSE(previewValue137)
	EXPOSE(previewValue138)
	EXPOSE(previewValue139)
	EXPOSE(previewValue140)
	EXPOSE(previewValue141)
	EXPOSE(previewValue142)
	EXPOSE(previewValue143)
	EXPOSE(previewValue144)
	EXPOSE(previewValue145)
	EXPOSE(previewValue146)
	EXPOSE(previewValue147)
	EXPOSE(previewValue148)
	EXPOSE(previewValue149)
	EXPOSE(previewValue150)
	EXPOSE(previewValue151)
	EXPOSE(previewValue152)
	EXPOSE(previewValue153)
	EXPOSE(previewValue154)
	EXPOSE(previewValue155)
	EXPOSE(previewValue156)
	EXPOSE(previewValue157)
	EXPOSE(previewValue158)
	EXPOSE(previewValue159)
	EXPOSE(previewValue160)
	EXPOSE(previewValue161)
	EXPOSE(previewValue162)
	EXPOSE(previewValue163)
	EXPOSE(previewValue164)
	EXPOSE(previewValue166)
	EXPOSE(previewValue167)
	EXPOSE(previewValue168)
	EXPOSE(previewValue169)
	EXPOSE(previewValue170)
	EXPOSE(previewValue171)
	EXPOSE(previewLabel168)
	EXPOSE(previewLabel169)
	EXPOSE(previewLabel170)
	EXPOSE(previewLabel171)
	EXPOSE(chooseAutosavePath)
	EXPOSE(previewLabel172)
	EXPOSE(previewLabel173)
	EXPOSE(previewLabel174)
	EXPOSE(chooseAudioCachePath)
	EXPOSE(chooseBackupPath)
	EXPOSE(previewValue172)
	EXPOSE(previewValue173)
	EXPOSE(previewValue174)
	EXPOSE(previewValue175)
	EXPOSE(previewValue176)
	EXPOSE(previewValue177)
	EXPOSE(previewValue178)
	EXPOSE(previewValue179)
	EXPOSE(previewValue180)
	EXPOSE(previewValue181)
	EXPOSE(previewValue182)
	EXPOSE(previewValue183)
	EXPOSE(previewValue184)
	EXPOSE(previewValue185)
	EXPOSE(previewValue186)
	EXPOSE(previewValue187)
	EXPOSE(previewValue188)
	EXPOSE(previewValue189)
	EXPOSE(previewValue190)
	EXPOSE(previewValue191)
	EXPOSE(previewValue192)
	EXPOSE(previewValue193)
	EXPOSE(previewValue194)
	EXPOSE(previewValue195)
	EXPOSE(previewValue196)
	EXPOSE(previewValue197)
	EXPOSE(previewValue198)
	EXPOSE(previewValue199)
	EXPOSE(previewValue200)
	EXPOSE(previewValue201)
	EXPOSE(previewValue202)
	EXPOSE(previewValue203)
	EXPOSE(previewValue204)
	EXPOSE(previewValue205)
	EXPOSE(previewValue206)
	EXPOSE(previewValue207)
	EXPOSE(previewValue208)
	EXPOSE(previewValue209)
	EXPOSE(previewValue210)
	EXPOSE(previewValue211)
	EXPOSE(previewValue212)
	EXPOSE(previewValue213)
	EXPOSE(previewValue214)
	EXPOSE(previewValue215)
	EXPOSE(generalScroll)
	EXPOSE(defaultStylesScroll)
	EXPOSE(discordScroll)
	EXPOSE(audioScroll)
	EXPOSE(videoScroll)
	EXPOSE(visualToolsScroll)
	EXPOSE(interfaceScroll)
	EXPOSE(colorsScroll)
	EXPOSE(commandButtonList)
	EXPOSE(commandButtonNew)
	EXPOSE(commandButtonSeparator)
	EXPOSE(commandButtonEdit)
	EXPOSE(commandButtonDelete)
	EXPOSE(commandButtonUp)
	EXPOSE(commandButtonDown)
	EXPOSE(commandButtonDisplayName)
	EXPOSE(commandButtonCommand)
	EXPOSE(commandButtonCommandChoice)
	EXPOSE(commandButtonCommandItems)
	EXPOSE(commandsBarScroll)
	EXPOSE(hotkeysScroll)
	EXPOSE(hotkeyList)
	EXPOSE(hotkeyNew)
	EXPOSE(hotkeyEdit)
	EXPOSE(hotkeyDelete)
	EXPOSE(hotkeyCommand)
	EXPOSE(hotkeyCommandChoice)
	EXPOSE(hotkeyCommandItems)
	EXPOSE(backupScroll)
	EXPOSE(automationScroll)
	EXPOSE(advancedScroll)
	EXPOSE(advancedAudioScroll)
	EXPOSE(advancedVideoScroll)
#undef EXPOSE
};
WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

std::vector<std::pair<std::string, std::string>> const ffms_audio_error_choices{{N_("Ignore"), "ignore"}, {N_("Clear"), "clear"}, {N_("Stop"), "stop"}, {N_("Abort"), "abort"}};
std::vector<std::pair<std::string, std::string>> const ffms_log_choices{{N_("Quiet"), "quiet"}, {N_("Panic"), "panic"}, {N_("Fatal"), "fatal"}, {N_("Error"), "error"}, {N_("Warning"), "warning"}, {N_("Info"), "info"}, {N_("Verbose"), "verbose"}, {N_("Debug"), "debug"}};
std::vector<std::pair<std::string, std::string>> const scenechange_backend_choices{{"auto", "auto"}, {"scxvid", "scxvid"}, {"wwxd", "wwxd"}};
constexpr std::array script_resolution_modes{
	VideoResolutionMismatchMode::Ignore, VideoResolutionMismatchMode::Prompt,
	VideoResolutionMismatchMode::Set, VideoResolutionMismatchMode::Resample};
void SelectIntegerChoice(GuiComboBoxListControl *control, std::int64_t stored) {
	auto selected = stored >= 0 && stored < control->GetItemProvider()->Count() ? static_cast<vint>(stored) : -1;
	control->SetSelectedIndex(selected);
	if (selected < 0)
		control->SetText(itow(stored));
}
void LoadIntegerChoice(GuiComboBoxListControl *control, std::initializer_list<WString> labels, std::int64_t stored) {
	auto *items = static_cast<GuiTextList *>(control->GetContainedListControl());
	items->GetItems().Clear();
	for (auto const& label : labels)
		items->GetItems().Add(Ptr(new list::TextItem(label)));
	SelectIntegerChoice(control, stored);
}
std::int64_t ReadIntegerChoice(GuiComboBoxListControl *control, std::int64_t stored) {
	auto selected = control->GetSelectedIndex();
	auto *items = static_cast<GuiTextList *>(control->GetContainedListControl());
	return selected >= 0 && selected < items->GetItems().Count() ? selected : stored;
}
std::int64_t ReadScriptResolutionMismatch(GuiComboBoxListControl *control, std::int64_t stored) {
	auto selected = control->GetSelectedIndex();
	return selected >= 0 && static_cast<std::size_t>(selected) < script_resolution_modes.size()
			   ? static_cast<std::int64_t>(script_resolution_modes[selected])
			   : stored;
}
void LoadProviderChoices(GuiComboBoxListControl *control, std::vector<std::pair<std::string, std::string>> const& choices, std::string const& stored) {
	auto *items = static_cast<GuiTextList *>(control->GetContainedListControl());
	items->GetItems().Clear();
	vint selected = -1;
	for (std::size_t index = 0; index < choices.size(); ++index) {
		auto const& [label, id] = choices[index];
		items->GetItems().Add(Ptr(new list::TextItem(Wide(_(label)))));
		if (id == stored)
			selected = static_cast<vint>(index);
	}
	control->SetSelectedIndex(selected);
	if (selected < 0)
		control->SetText(Wide(stored));
	control->SetEnabled(!choices.empty());
}
void LocalizePageNavigation(GuiTreeView& pages) {
	auto nodes = pages.Nodes();
	auto localize = [&](auto const& visit, tree::MemoryNodeProvider& parent) -> void {
		for (auto const& child : parent.Children()) {
			auto data = nodes->GetTreeViewData(child.Obj());
			data->text = TranslateText(data->text);
			nodes->UpdateTreeViewData(child.Obj());
			visit(visit, *child.Obj());
		}
	};
	localize(localize, *nodes.Obj());
}
std::string ReadProviderChoice(GuiComboBoxListControl *control, std::vector<std::pair<std::string, std::string>> const& choices, std::string const& stored) {
	auto selected = control->GetSelectedIndex();
	return selected >= 0 && static_cast<std::size_t>(selected) < choices.size() ? choices[selected].second : stored;
}
}
PreferencesDialog::PreferencesDialog(std::function<void()> changed, std::shared_ptr<agi::hotkey::Hotkey> hotkeys, std::map<std::string, std::string> commands) : hotkeys(std::move(hotkeys)), hotkey_commands(std::move(commands)), changed(std::move(changed)) {
	window = std::make_unique<PreferencesWindow>();
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	BindLocalization(*layout);
	LocalizePageNavigation(*layout->pages);
	ConfigureNumericSpinner(*layout->previewValue003);
	ConfigureNumericSpinner(*layout->previewValue207);
	ConfigureNumericSpinner(*layout->previewValue212);
	ConfigureNumericSpinner(*layout->previewValue214);
	ConfigureNumericSpinner(*layout->previewValue202);
	ConfigureNumericSpinner(*layout->previewValue203);
	ConfigureNumericSpinner(*layout->previewValue049);
	ConfigureNumericSpinner(*layout->fontSize);
	ConfigureNumericSpinner(*layout->gridFontSize);
	ConfigureNumericSpinner(*layout->findHistory);
	for (auto *spinner : {layout->previewValue106, layout->previewValue107, layout->previewValue108}) {
		ConfigureNumericSpinner(*spinner);
		connections.Listen(spinner->GetTextEditor()->TextChanged, [this](auto *, auto&) { Refresh(); });
	}
	connections.Listen(layout->previewValue109->SelectedChanged, [this](auto *, auto&) { Refresh(); });
	ConfigureNumericSpinner(*layout->previewValue006);
	ConfigureNumericSpinner(*layout->previewValue005);
	ConfigureNumericSpinner(*layout->previewValue086);
	ConfigureNumericSpinner(*layout->previewValue057);
	ConfigureNumericSpinner(*layout->previewValue060);
	ConfigureNumericSpinner(*layout->previewValue061);
	ConfigureNumericSpinner(*layout->previewValue193);
	ConfigureNumericSpinner(*layout->previewValue169);
	ConfigureNumericSpinner(*layout->previewValue031);
	ConfigureNumericSpinner(*layout->previewValue032);
	ConfigureNumericSpinner(*layout->previewValue033);
	ConfigureNumericSpinner(*layout->previewValue034);
	ConfigureNumericSpinner(*layout->previewValue024);
	ConfigureNumericSpinner(*layout->previewValue025);
	ConfigureNumericSpinner(*layout->previewValue026);
	ConfigureNumericSpinner(*layout->previewValue027);
	ConfigureNumericSpinner(*layout->previewValue028);
	ConfigureNumericSpinner(*layout->previewValue029);
	ConfigureNumericSpinner(*layout->previewValue030);
	ConfigureNumericSpinner(*layout->previewValue180);

	notifications = CreateNotificationSink(*layout, activation.GetLifetime());
	interactions = CreateInteractionSink(*layout, activation.GetLifetime());
	files = CreateFileDialogService(*layout, activation.GetLifetime());
	connections.Listen(layout->previewValue180->GetTextEditor()->TextChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue181->SelectedChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue182->TextChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue001->SelectedChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue003->GetTextEditor()->TextChanged, [this](auto *, auto&) { Refresh(); });
	for (auto *check : {layout->previewValue017, layout->previewValue050, layout->previewValue117, layout->previewValue002, layout->previewValue037, layout->previewValue012, layout->previewValue197, layout->previewValue198, layout->previewValue199, layout->previewValue213, layout->previewValue019, layout->previewValue036, layout->previewValue039, layout->previewValue022, layout->previewValue164, layout->previewValue168, layout->previewValue171, layout->previewValue174, layout->previewValue172, layout->previewValue052, layout->previewValue080, layout->previewValue113, layout->previewValue112, layout->localized, layout->contains, layout->expand, layout->compact, layout->ignoreWhitespace, layout->ignorePunctuation, layout->previewValue018, layout->previewValue020, layout->previewValue021, layout->previewValue023, layout->previewValue040, layout->previewValue041, layout->previewValue051, layout->previewValue059})
		connections.Listen(check->SelectedChanged, [this](auto *, auto&) { Refresh(); });
	for (auto *text : {layout->previewValue048, layout->previewValue049->GetTextEditor(), layout->previewValue024->GetTextEditor(), layout->previewValue025->GetTextEditor(), layout->previewValue026->GetTextEditor(), layout->previewValue013, layout->previewValue014, layout->previewValue015, layout->previewValue207->GetTextEditor(), layout->previewValue212->GetTextEditor(), layout->previewValue214->GetTextEditor(), layout->previewValue192, layout->previewValue202->GetTextEditor(), layout->previewValue203->GetTextEditor(), layout->previewValue033->GetTextEditor(), layout->previewValue027->GetTextEditor(), layout->previewValue028->GetTextEditor(), layout->previewValue029->GetTextEditor(), layout->previewValue030->GetTextEditor(), layout->previewValue169->GetTextEditor(), layout->previewValue175, layout->previewValue176, layout->previewValue177, layout->previewValue170, layout->previewValue173, layout->previewValue114, layout->gridFontFace, layout->gridFontSize->GetTextEditor(), layout->fontFace, layout->fontSize->GetTextEditor(), layout->findHistory->GetTextEditor(), layout->previewValue006->GetTextEditor(), layout->previewValue005->GetTextEditor(), layout->previewValue086->GetTextEditor(), layout->previewValue057->GetTextEditor(), layout->previewValue060->GetTextEditor(), layout->previewValue061->GetTextEditor(), layout->previewValue193->GetTextEditor(), layout->previewValue031->GetTextEditor(), layout->previewValue032->GetTextEditor(), layout->previewValue034->GetTextEditor(), layout->previewValue058})
		connections.Listen(text->TextChanged, [this](auto *, auto&) { Refresh(); });
	for (auto *choice : {layout->previewValue042, layout->previewValue043, layout->previewValue044, layout->previewValue045, layout->previewValue046, layout->previewValue047, layout->previewValue191, layout->previewValue196, layout->previewValue211, layout->previewValue215, layout->previewValue189, layout->previewValue190, layout->previewValue204, layout->previewValue007, layout->previewValue008, layout->previewValue009, layout->previewValue010, layout->previewValue011})
		connections.Listen(choice->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	std::array grid_swatches{layout->previewValue144, layout->previewValue145, layout->previewValue146, layout->previewValue147, layout->previewValue148, layout->previewValue149, layout->previewValue150, layout->previewValue151, layout->previewValue152, layout->previewValue153, layout->previewValue154, layout->previewValue155, layout->previewValue156};
	for (std::size_t slot = 0; slot < grid_swatches.size(); ++slot)
		connections.Listen(grid_swatches[slot]->GetButton()->Clicked, [this, slot](auto *, auto&) { PickGridColor(slot); });
	std::array swatches{layout->previewValue118, layout->previewValue119, layout->previewValue120, layout->previewValue121};
	for (std::size_t slot = 0; slot < swatches.size(); ++slot)
		connections.Listen(swatches[slot]->GetButton()->Clicked, [this, slot](auto *, auto&) { PickAudioColor(slot); });
	connections.Listen(layout->previewValue123->GetButton()->Clicked, [this](auto *, auto&) { PickAudioSecondsColor(); });
	for (auto *choice : {layout->previewValue142, layout->previewValue143})
		connections.Listen(choice->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue035->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue179->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue178->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue004->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue053->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue054->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue055->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue056->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->previewValue062->SelectedIndexChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->chooseAudioCachePath->Clicked, [this, layout](auto *, auto&) { PickDirectory(*layout->previewValue192, _("Select audio cache folder")); });
	connections.Listen(layout->chooseBackupPath->Clicked, [this, layout](auto *, auto&) {
		if (layout->previewValue172->GetSelected())
			PickDirectory(*layout->previewValue173, _("Select automatic backup folder"));
	});
	connections.Listen(layout->chooseAutosavePath->Clicked, [this, layout](auto *, auto&) {
		if (layout->previewValue168->GetSelected())
			PickDirectory(*layout->previewValue170, _("Select automatic save folder"));
	});
	connections.Listen(layout->chooseFont->Clicked, [this](auto *, auto&) { PickFont(false); });
	connections.Listen(layout->chooseGridFont->Clicked, [this](auto *, auto&) { PickFont(true); });
	layout->previewValue167->SetAcceptTabInput(true);
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewCharInput, [this, layout](auto *, GuiCharEventArgs& args) {
		if (editing_hotkey >= 0 && IsBodyEditorFocused(*window, layout->previewValue167))
			args.handled = true;
	});
	connections.Listen(layout->previewValue166->TextChanged, [this](auto *, auto&) { if (!hotkey_syncing) { editing_hotkey = -1; FilterHotkeys(); } });
	connections.Listen(layout->hotkeyList->SelectionChanged, [this](auto *, auto&) { if (!hotkey_syncing) SelectHotkey(); });
	connections.Listen(layout->hotkeyNew->Clicked, [this](auto *, auto&) { NewHotkey(); });
	connections.Listen(layout->hotkeyEdit->Clicked, [this](auto *, auto&) { EditHotkey(); });
	connections.Listen(layout->hotkeyDelete->Clicked, [this](auto *, auto&) { DeleteHotkey(); });
	connections.Listen(layout->hotkeyCommand->TextChanged, [this](auto *, auto&) { if (!hotkey_syncing) ChangeHotkey(); });
	connections.Listen(layout->hotkeyCommandChoice->SelectedIndexChanged, [this, layout](auto *, auto&) {
		if (!hotkey_syncing && editing_hotkey >= 0 && layout->hotkeyCommandChoice->GetSelectedIndex() >= 0)
			layout->hotkeyCommand->SetText(layout->hotkeyCommandChoice->GetText());
	});
	hotkey_keyboard = std::make_unique<KeyboardShortcuts>(*window, [this, layout](NativeWindowKeyInfo const& info) {
		if (editing_hotkey < 0 || !IsBodyEditorFocused(*window, layout->previewValue167))
			return false;
		auto chord = KeyChord(info);
		switch (info.code) {
			case VKEY::KEY_CONTROL:
			case VKEY::KEY_LCONTROL:
			case VKEY::KEY_RCONTROL: chord = hotkey_config::FormatChord("Control", {.primary = info.ctrl, .alt = info.alt, .shift = info.shift}); break;
			case VKEY::KEY_SHIFT:
			case VKEY::KEY_LSHIFT:
			case VKEY::KEY_RSHIFT: chord = hotkey_config::FormatChord("Shift", {.primary = info.ctrl, .alt = info.alt, .shift = info.shift}); break;
			case VKEY::KEY_MENU:
			case VKEY::KEY_LMENU:
			case VKEY::KEY_RMENU: chord = hotkey_config::FormatChord("Alt", {.primary = info.ctrl, .alt = info.alt, .shift = info.shift}); break;
			default: break;
		}
		layout->previewValue167->SetText(Wide(chord));
		ChangeHotkey();
		return true;
	});
	connections.Listen(layout->previewValue167->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this, layout](auto *, GuiMouseEventArgs& args) {
		if (editing_hotkey < 0 || (args.button != NativeMouseButton::Mouse4 && args.button != NativeMouseButton::Mouse5))
			return;
		layout->previewValue167->SetText(Wide(hotkey_config::FormatChord(args.button == NativeMouseButton::Mouse4 ? "MouseBack" : "MouseForward", {.primary = args.ctrl, .alt = args.alt, .shift = args.shift})));
		ChangeHotkey();
		args.handled = true;
	});
	connections.Listen(layout->commandButtonList->SelectionChanged, [this](auto *, auto&) { if (!command_button_syncing) SelectCommandButton(); });
	connections.Listen(layout->commandButtonNew->Clicked, [this](auto *, auto&) { NewCommandButton(true); });
	connections.Listen(layout->commandButtonSeparator->Clicked, [this](auto *, auto&) { NewCommandButton(false); });
	connections.Listen(layout->commandButtonEdit->Clicked, [this](auto *, auto&) { EditCommandButton(); });
	connections.Listen(layout->commandButtonDelete->Clicked, [this](auto *, auto&) { DeleteCommandButton(); });
	connections.Listen(layout->commandButtonUp->Clicked, [this](auto *, auto&) { MoveCommandButton(-1); });
	connections.Listen(layout->commandButtonDown->Clicked, [this](auto *, auto&) { MoveCommandButton(1); });
	connections.Listen(layout->commandButtonDisplayName->TextChanged, [this](auto *, auto&) { if (!command_button_syncing) ChangeCommandButton(); });
	connections.Listen(layout->commandButtonCommand->TextChanged, [this](auto *, auto&) { if (!command_button_syncing) ChangeCommandButton(); });
	connections.Listen(layout->commandButtonCommandChoice->SelectedIndexChanged, [this, layout](auto *, auto&) {
		if (!command_button_syncing && editing_command_button >= 0 && layout->commandButtonCommandChoice->GetSelectedIndex() >= 0)
			layout->commandButtonCommand->SetText(layout->commandButtonCommandChoice->GetText());
	});
	connections.Listen(layout->accept->Clicked, [this](auto *, auto&) { Apply(true); });
	connections.Listen(layout->apply->Clicked, [this](auto *, auto&) { Apply(false); });
	connections.Listen(layout->restore->Clicked, [this](auto *, auto&) { RestoreDefaults(); });
	connections.Listen(layout->cancel->Clicked, [this](auto *, auto&) { Close(); });
	connections.Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Options/", nullptr, nullptr, SW_SHOWNORMAL); });
	connections.Listen(window->WindowClosed, [this](auto *, auto&) { open = false; StopDiscordStatusTimer(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this, layout](auto *, GuiKeyEventArgs& args) {
		if (!(editing_hotkey >= 0 && IsBodyEditorFocused(*window, layout->previewValue167)) && args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
			args.handled = true;
			Close();
		}
	});
}
PreferencesDialog::~PreferencesDialog() {
	StopDiscordStatusTimer();
	discord_status_timer.reset();
	activation.Deactivate();
	hotkey_keyboard.reset();
	font_picker.reset();
	color_picker.reset();
	if (window->GetOpening())
		window->Close();
	connections.DisconnectAll();
}
GuiControl *PreferencesDialog::GetControl(std::string const& name) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	if (name.starts_with("backendLocale:")) {
		std::map<std::string, GuiControl *> const labels{
			{"backendLocale:previewLabel017", layout->previewLabel017},
			{"backendLocale:previewLabel110", layout->previewLabel110},
			{"backendLocale:previewLabel111", layout->previewLabel111},
			{"backendLocale:previewLabel194", layout->previewLabel194},
			{"backendLocale:previewLabel195", layout->previewLabel195},
			{"backendLocale:previewLabel200", layout->previewLabel200},
			{"backendLocale:previewLabel201", layout->previewLabel201},
			{"backendLocale:previewLabel205", layout->previewLabel205},
			{"backendLocale:previewLabel206", layout->previewLabel206},
			{"backendLocale:previewLabel208", layout->previewLabel208},
			{"backendLocale:previewLabel209", layout->previewLabel209},
			{"backendLocale:previewLabel210", layout->previewLabel210},
		};
		return labels.at(name);
	}
	auto& controls = layout->controls_by_name;
	if (controls.empty()) {
		controls = {
			{"audioSkiaEnabled", layout->previewValue017},
			{"audioDefaultDuration", layout->previewValue024->GetTextEditor()},
			{"audioDefaultDurationUp", layout->previewValue024->GetIncreaseButton()},
			{"audioDefaultDurationDown", layout->previewValue024->GetDecreaseButton()},
			{"audioLeadIn", layout->previewValue025->GetTextEditor()},
			{"audioLeadInUp", layout->previewValue025->GetIncreaseButton()},
			{"audioLeadInDown", layout->previewValue025->GetDecreaseButton()},
			{"audioLeadOut", layout->previewValue026->GetTextEditor()},
			{"audioLeadOutUp", layout->previewValue026->GetIncreaseButton()},
			{"audioLeadOutDown", layout->previewValue026->GetDecreaseButton()},
			{"audioDialogueKeyframes", layout->previewValue037},
			{"videoSliderKeyframes", layout->previewValue050},
			{"audioWaveformStyle", layout->previewValue042},
			{"spectrumQuality", layout->previewValue043},
			{"spectrumInputFormat", layout->previewValue044},
			{"spectrumComputationMode", layout->previewValue045},
			{"spectrumMonoMixMode", layout->previewValue046},
			{"spectrumFreqCurve", layout->previewValue047},
			{"discordEnabled", layout->previewValue012},
			{"discordApplicationId", layout->previewValue013},
			{"discordApplicationName", layout->previewValue014},
			{"discordLargeImageKey", layout->previewValue015},
			{"discordStatus", layout->previewValue016},
			{"audioCacheType", layout->previewValue191},
			{"audioCachePath", layout->previewValue192},
			{"ffmsAudioErrorHandling", layout->previewValue196},
			{"ffmsAudioIndexAllTracks", layout->previewValue197},
			{"ffmsAudioDownmix", layout->previewValue198},
			{"lsmasAudioDownmix", layout->previewValue199},
			{"videoCacheMemory", layout->previewValue207->GetTextEditor()},
			{"videoCacheMemoryUp", layout->previewValue207->GetIncreaseButton()},
			{"videoCacheMemoryDown", layout->previewValue207->GetDecreaseButton()},
			{"ffmsLogLevel", layout->previewValue211},
			{"ffmsVideoThreads", layout->previewValue212->GetTextEditor()},
			{"ffmsVideoThreadsUp", layout->previewValue212->GetIncreaseButton()},
			{"ffmsVideoThreadsDown", layout->previewValue212->GetDecreaseButton()},
			{"ffmsUnsafeSeeking", layout->previewValue213},
			{"lsmasThreads", layout->previewValue214->GetTextEditor()},
			{"lsmasThreadsUp", layout->previewValue214->GetIncreaseButton()},
			{"lsmasThreadsDown", layout->previewValue214->GetDecreaseButton()},
			{"sceneChangeBackend", layout->previewValue215},
			{"chooseAudioCachePath", layout->chooseAudioCachePath},
			{"audioProvider", layout->previewValue189},
			{"audioPlayer", layout->previewValue190},
			{"videoProvider", layout->previewValue204},
			{"audioBufferLatency", layout->previewValue202->GetTextEditor()},
			{"audioBufferLength", layout->previewValue203->GetTextEditor()},
			{"audioBufferLatencyUp", layout->previewValue202->GetIncreaseButton()},
			{"audioBufferLatencyDown", layout->previewValue202->GetDecreaseButton()},
			{"audioBufferLengthUp", layout->previewValue203->GetIncreaseButton()},
			{"audioBufferLengthDown", layout->previewValue203->GetDecreaseButton()},
			{"audioLockScrollOnCursor", layout->previewValue019},
			{"audioLineBoundariesThickness", layout->previewValue033->GetTextEditor()},
			{"audioLineBoundariesThicknessUp", layout->previewValue033->GetIncreaseButton()},
			{"audioLineBoundariesThicknessDown", layout->previewValue033->GetDecreaseButton()},
			{"audioInactiveLinesDisplayMode", layout->previewValue035},
			{"audioInactiveComments", layout->previewValue036},
			{"audioCursorTime", layout->previewValue039},
			{"audioWhenVideoStepping", layout->previewValue022},
			{"audioPlayBefore", layout->previewValue027->GetTextEditor()},
			{"audioPlayBeforeUp", layout->previewValue027->GetIncreaseButton()},
			{"audioPlayBeforeDown", layout->previewValue027->GetDecreaseButton()},
			{"audioPlayAfter", layout->previewValue028->GetTextEditor()},
			{"audioPlayAfterUp", layout->previewValue028->GetIncreaseButton()},
			{"audioPlayAfterDown", layout->previewValue028->GetDecreaseButton()},
			{"audioPlayBegin", layout->previewValue029->GetTextEditor()},
			{"audioPlayBeginUp", layout->previewValue029->GetIncreaseButton()},
			{"audioPlayBeginDown", layout->previewValue029->GetDecreaseButton()},
			{"audioPlayEnd", layout->previewValue030->GetTextEditor()},
			{"audioPlayEndUp", layout->previewValue030->GetIncreaseButton()},
			{"audioPlayEndDown", layout->previewValue030->GetDecreaseButton()},
			{"commandButtonList", layout->commandButtonList},
			{"commandButtonNew", layout->commandButtonNew},
			{"commandButtonSeparator", layout->commandButtonSeparator},
			{"commandButtonEdit", layout->commandButtonEdit},
			{"commandButtonDelete", layout->commandButtonDelete},
			{"commandButtonUp", layout->commandButtonUp},
			{"commandButtonDown", layout->commandButtonDown},
			{"commandButtonDisplayName", layout->commandButtonDisplayName},
			{"commandButtonCommand", layout->commandButtonCommand},
			{"commandButtonCommandChoice", layout->commandButtonCommandChoice},
			{"commandButtonsEnabled", layout->previewValue164},
			{"hotkeySearch", layout->previewValue166},
			{"hotkeyCapture", layout->previewValue167},
			{"hotkeyList", layout->hotkeyList},
			{"hotkeyNew", layout->hotkeyNew},
			{"hotkeyEdit", layout->hotkeyEdit},
			{"hotkeyDelete", layout->hotkeyDelete},
			{"hotkeyCommand", layout->hotkeyCommand},
			{"hotkeyCommandChoice", layout->hotkeyCommandChoice},
			{"autosaveEnabled", layout->previewValue168},
			{"autosaveOnEveryChange", layout->previewValue171},
			{"reloadExternalChanges", layout->previewValue174},
			{"previewLabel174", layout->previewLabel174},
			{"previewLabel171", layout->previewLabel171},
			{"autosaveInterval", layout->previewValue169->GetTextEditor()},
			{"autosaveUp", layout->previewValue169->GetIncreaseButton()},
			{"autosaveDown", layout->previewValue169->GetDecreaseButton()},
			{"autosavePath", layout->previewValue170},
			{"chooseAutosavePath", layout->chooseAutosavePath},
			{"previewLabel168", layout->previewLabel168},
			{"previewLabel169", layout->previewLabel169},
			{"previewLabel170", layout->previewLabel170},
			{"backupEnabled", layout->previewValue172},
			{"backupPath", layout->previewValue173},
			{"chooseBackupPath", layout->chooseBackupPath},
			{"previewLabel172", layout->previewLabel172},
			{"previewLabel173", layout->previewLabel173},
			{"spectrumCacheMemory", layout->previewValue193->GetTextEditor()},
			{"spectrumCacheUp", layout->previewValue193->GetIncreaseButton()},
			{"spectrumCacheDown", layout->previewValue193->GetDecreaseButton()},
			{"pages", layout->pages},
			{"previewValue000", layout->previewValue000},
			{"previewValue001", layout->previewValue001},
			{"showToolbar", layout->previewValue001},
			{"previewValue002", layout->previewValue002},
			{"saveUiState", layout->previewValue002},
			{"previewValue003", layout->previewValue003->GetTextEditor()},
			{"toolbarIconSize", layout->previewValue003->GetTextEditor()},
			{"toolbarIconSizeUp", layout->previewValue003->GetIncreaseButton()},
			{"toolbarIconSizeDown", layout->previewValue003->GetDecreaseButton()},
			{"previewValue004", layout->previewValue004},
			{"previewValue005", layout->previewValue005->GetTextEditor()},
			{"undoLevels", layout->previewValue005->GetTextEditor()},
			{"undoLevelsUp", layout->previewValue005->GetIncreaseButton()},
			{"undoLevelsDown", layout->previewValue005->GetDecreaseButton()},
			{"previewValue006", layout->previewValue006->GetTextEditor()},
			{"mruLimitLabel", layout->previewLabel006},
			{"mruLimit", layout->previewValue006->GetTextEditor()},
			{"mruLimitUp", layout->previewValue006->GetIncreaseButton()},
			{"mruLimitDown", layout->previewValue006->GetDecreaseButton()},
			{"previewValue007", layout->previewValue007},
			{"previewValue008", layout->previewValue008},
			{"previewValue009", layout->previewValue009},
			{"previewValue010", layout->previewValue010},
			{"previewValue011", layout->previewValue011},
			{"previewValue012", layout->previewValue012},
			{"previewValue013", layout->previewValue013},
			{"previewValue014", layout->previewValue014},
			{"previewValue015", layout->previewValue015},
			{"previewValue016", layout->previewValue016},
			{"previewValue017", layout->previewValue017},
			{"previewValue018", layout->previewValue018},
			{"previewValue019", layout->previewValue019},
			{"previewValue020", layout->previewValue020},
			{"previewValue021", layout->previewValue021},
			{"previewValue022", layout->previewValue022},
			{"previewValue023", layout->previewValue023},
			{"previewValue024", layout->previewValue024->GetTextEditor()},
			{"previewValue025", layout->previewValue025->GetTextEditor()},
			{"previewValue026", layout->previewValue026->GetTextEditor()},
			{"previewValue027", layout->previewValue027->GetTextEditor()},
			{"previewValue028", layout->previewValue028->GetTextEditor()},
			{"previewValue029", layout->previewValue029->GetTextEditor()},
			{"previewValue030", layout->previewValue030->GetTextEditor()},
			{"previewValue031", layout->previewValue031},
			{"previewValue032", layout->previewValue032},
			{"previewValue033", layout->previewValue033->GetTextEditor()},
			{"previewValue034", layout->previewValue034},
			{"previewValue035", layout->previewValue035},
			{"previewValue036", layout->previewValue036},
			{"previewValue037", layout->previewValue037},
			{"previewValue038", layout->previewValue038},
			{"previewValue039", layout->previewValue039},
			{"previewValue040", layout->previewValue040},
			{"previewValue041", layout->previewValue041},
			{"audio_seconds", layout->previewValue041},
			{"previewValue042", layout->previewValue042},
			{"previewValue043", layout->previewValue043},
			{"previewValue044", layout->previewValue044},
			{"previewValue045", layout->previewValue045},
			{"previewValue046", layout->previewValue046},
			{"previewValue047", layout->previewValue047},
			{"previewValue048", layout->previewValue048},
			{"previewValue049", layout->previewValue049->GetTextEditor()},
			{"previewValue050", layout->previewValue050},
			{"previewValue051", layout->previewValue051},
			{"previewValue052", layout->previewValue052},
			{"previewValue053", layout->previewValue053},
			{"previewValue054", layout->previewValue054},
			{"previewValue055", layout->previewValue055},
			{"previewValue056", layout->previewValue056},
			{"previewValue057", layout->previewValue057},
			{"previewValue058", layout->previewValue058},
			{"previewValue059", layout->previewValue059},
			{"previewValue060", layout->previewValue060},
			{"previewValue061", layout->previewValue061},
			{"previewValue062", layout->previewValue062},
			{"previewValue063", layout->previewValue063},
			{"previewValue064", layout->previewValue064},
			{"previewValue065", layout->previewValue065},
			{"previewValue066", layout->previewValue066},
			{"previewValue067", layout->previewValue067},
			{"previewValue068", layout->previewValue068},
			{"previewValue069", layout->previewValue069},
			{"previewValue070", layout->previewValue070},
			{"previewValue071", layout->previewValue071},
			{"previewValue072", layout->previewValue072},
			{"previewValue073", layout->previewValue073},
			{"previewValue074", layout->previewValue074},
			{"previewValue075", layout->previewValue075},
			{"previewValue076", layout->previewValue076},
			{"previewValue077", layout->previewValue077},
			{"previewValue078", layout->previewValue078},
			{"previewValue079", layout->previewValue079},
			{"previewValue080", layout->previewValue080},
			{"previewValue081", layout->previewValue081},
			{"previewValue082", layout->previewValue082},
			{"previewValue083", layout->previewValue083},
			{"previewValue084", layout->previewValue084},
			{"previewValue085", layout->previewValue085},
			{"previewValue086", layout->previewValue086->GetTextEditor()},
			{"marginSpinStep", layout->previewValue086->GetTextEditor()},
			{"fastJumpStep", layout->previewValue057->GetTextEditor()},
			{"fastJumpUp", layout->previewValue057->GetIncreaseButton()},
			{"fastJumpDown", layout->previewValue057->GetDecreaseButton()},
			{"scriptResolutionAuto", layout->previewValue059},
			{"scriptResolutionWidth", layout->previewValue060->GetTextEditor()},
			{"scriptResolutionWidthUp", layout->previewValue060->GetIncreaseButton()},
			{"scriptResolutionWidthDown", layout->previewValue060->GetDecreaseButton()},
			{"scriptResolutionHeight", layout->previewValue061->GetTextEditor()},
			{"scriptResolutionHeightUp", layout->previewValue061->GetIncreaseButton()},
			{"scriptResolutionHeightDown", layout->previewValue061->GetDecreaseButton()},
			{"scriptResolutionMismatch", layout->previewValue062},
			{"marginSpinStepUp", layout->previewValue086->GetIncreaseButton()},
			{"marginSpinStepDown", layout->previewValue086->GetDecreaseButton()},
			{"previewValue087", layout->previewValue087},
			{"previewValue088", layout->previewValue088},
			{"previewValue089", layout->previewValue089},
			{"previewValue090", layout->previewValue090},
			{"previewValue091", layout->previewValue091},
			{"previewValue092", layout->previewValue092},
			{"previewValue093", layout->previewValue093},
			{"previewValue094", layout->previewValue094},
			{"previewValue095", layout->previewValue095},
			{"previewValue096", layout->previewValue096},
			{"previewValue097", layout->previewValue097},
			{"previewValue098", layout->previewValue098},
			{"previewValue099", layout->previewValue099},
			{"previewValue100", layout->previewValue100},
			{"previewValue101", layout->previewValue101},
			{"previewValue102", layout->previewValue102},
			{"previewValue103", layout->previewValue103},
			{"previewValue104", layout->previewValue104},
			{"previewValue105", layout->previewValue105},
			{"previewValue106", layout->previewValue106->GetTextEditor()},
			{"previewValue106Up", layout->previewValue106->GetIncreaseButton()},
			{"previewValue106Down", layout->previewValue106->GetDecreaseButton()},
			{"previewValue107", layout->previewValue107->GetTextEditor()},
			{"previewValue107Up", layout->previewValue107->GetIncreaseButton()},
			{"previewValue107Down", layout->previewValue107->GetDecreaseButton()},
			{"previewValue108", layout->previewValue108->GetTextEditor()},
			{"previewValue108Up", layout->previewValue108->GetIncreaseButton()},
			{"previewValue108Down", layout->previewValue108->GetDecreaseButton()},
			{"previewValue109", layout->previewValue109},
			{"previewValue110", layout->previewValue110},
			{"previewValue111", layout->previewValue111},
			{"previewValue112", layout->previewValue112},
			{"previewValue113", layout->previewValue113},
			{"previewValue114", layout->previewValue114},
			{"previewValue117", layout->previewValue117},
			{"previewValue118", layout->previewValue118->GetButton()},
			{"audioPlayCursorColor", layout->previewValue118->GetButton()},
			{"previewValue119", layout->previewValue119->GetButton()},
			{"audioBoundaryStartColor", layout->previewValue119->GetButton()},
			{"previewValue120", layout->previewValue120->GetButton()},
			{"audioBoundaryEndColor", layout->previewValue120->GetButton()},
			{"previewValue121", layout->previewValue121->GetButton()},
			{"audioBoundaryInactiveColor", layout->previewValue121->GetButton()},
			{"previewValue122", layout->previewValue122},
			{"previewValue123", layout->previewValue123->GetButton()},
			{"audio_seconds_color", layout->previewValue123->GetButton()},
			{"previewValue124", layout->previewValue124},
			{"previewValue125", layout->previewValue125},
			{"previewValue126", layout->previewValue126},
			{"previewValue127", layout->previewValue127},
			{"previewValue128", layout->previewValue128},
			{"previewValue129", layout->previewValue129},
			{"previewValue130", layout->previewValue130},
			{"previewValue131", layout->previewValue131},
			{"previewValue132", layout->previewValue132},
			{"previewValue133", layout->previewValue133},
			{"previewValue134", layout->previewValue134},
			{"previewValue135", layout->previewValue135},
			{"previewValue136", layout->previewValue136},
			{"previewValue137", layout->previewValue137},
			{"previewValue138", layout->previewValue138},
			{"previewValue139", layout->previewValue139},
			{"previewValue140", layout->previewValue140},
			{"previewValue141", layout->previewValue141},
			{"previewValue142", layout->previewValue142},
			{"audioSpectrumScheme", layout->previewValue142},
			{"previewValue143", layout->previewValue143},
			{"audioWaveformScheme", layout->previewValue143},
			{"previewValue144", layout->previewValue144->GetButton()},
			{"previewValue145", layout->previewValue145->GetButton()},
			{"previewValue146", layout->previewValue146->GetButton()},
			{"previewValue147", layout->previewValue147->GetButton()},
			{"previewValue148", layout->previewValue148->GetButton()},
			{"previewValue149", layout->previewValue149->GetButton()},
			{"previewValue150", layout->previewValue150->GetButton()},
			{"previewValue151", layout->previewValue151->GetButton()},
			{"previewValue152", layout->previewValue152->GetButton()},
			{"previewValue153", layout->previewValue153->GetButton()},
			{"previewValue154", layout->previewValue154->GetButton()},
			{"previewValue155", layout->previewValue155->GetButton()},
			{"previewValue156", layout->previewValue156->GetButton()},
			{"previewValue157", layout->previewValue157},
			{"previewValue158", layout->previewValue158},
			{"previewValue159", layout->previewValue159},
			{"previewValue160", layout->previewValue160},
			{"previewValue161", layout->previewValue161},
			{"previewValue162", layout->previewValue162},
			{"previewValue163", layout->previewValue163},
			{"previewValue164", layout->previewValue164},
			{"previewValue166", layout->previewValue166},
			{"previewValue167", layout->previewValue167},
			{"previewValue168", layout->previewValue168},
			{"previewValue169", layout->previewValue169},
			{"previewValue170", layout->previewValue170},
			{"previewValue171", layout->previewValue171},
			{"previewValue172", layout->previewValue172},
			{"previewValue173", layout->previewValue173},
			{"previewValue174", layout->previewValue174},
			{"previewValue175", layout->previewValue175},
			{"previewValue176", layout->previewValue176},
			{"previewValue177", layout->previewValue177},
			{"previewValue178", layout->previewValue178},
			{"previewValue179", layout->previewValue179},
			{"previewValue180", layout->previewValue180},
			{"previewValue181", layout->previewValue181},
			{"previewValue182", layout->previewValue182},
			{"previewValue183", layout->previewValue183},
			{"previewValue184", layout->previewValue184},
			{"previewValue185", layout->previewValue185},
			{"previewValue186", layout->previewValue186},
			{"previewValue187", layout->previewValue187},
			{"previewValue188", layout->previewValue188},
			{"previewValue189", layout->previewValue189},
			{"previewValue190", layout->previewValue190},
			{"previewValue191", layout->previewValue191},
			{"previewValue192", layout->previewValue192},
			{"previewValue193", layout->previewValue193},
			{"previewValue194", layout->previewValue194},
			{"previewValue195", layout->previewValue195},
			{"previewValue196", layout->previewValue196},
			{"previewValue197", layout->previewValue197},
			{"previewValue198", layout->previewValue198},
			{"previewValue199", layout->previewValue199},
			{"previewValue200", layout->previewValue200},
			{"previewValue201", layout->previewValue201},
			{"previewValue202", layout->previewValue202->GetTextEditor()},
			{"previewValue203", layout->previewValue203->GetTextEditor()},
			{"previewValue204", layout->previewValue204},
			{"previewValue205", layout->previewValue205},
			{"previewValue206", layout->previewValue206},
			{"previewValue207", layout->previewValue207->GetTextEditor()},
			{"previewValue208", layout->previewValue208},
			{"previewValue209", layout->previewValue209},
			{"previewValue210", layout->previewValue210},
			{"previewValue211", layout->previewValue211},
			{"previewValue212", layout->previewValue212->GetTextEditor()},
			{"previewValue213", layout->previewValue213},
			{"previewValue214", layout->previewValue214->GetTextEditor()},
			{"previewValue215", layout->previewValue215},
			{"page:general", layout->generalScroll},
			{"page:defaultStyles", layout->defaultStylesScroll},
			{"page:discord", layout->discordScroll},
			{"page:audio", layout->audioScroll},
			{"page:video", layout->videoScroll},
			{"page:visualTools", layout->visualToolsScroll},
			{"page:interface", layout->interfaceScroll},
			{"page:colors", layout->colorsScroll},
			{"page:commandsBar", layout->commandsBarScroll},
			{"page:hotkeys", layout->hotkeysScroll},
			{"page:backup", layout->backupScroll},
			{"page:automation", layout->automationScroll},
			{"page:advanced", layout->advancedScroll},
			{"page:advancedAudio", layout->advancedAudioScroll},
			{"page:advancedVideo", layout->advancedVideoScroll},
			{"recentGroup", layout->recentGroup},
			{"fontNamesGroup", layout->fontNamesGroup},
			{"editGroup", layout->editGroup},
			{"counterGroup", layout->counterGroup},
			{"localized", layout->localized},
			{"contains", layout->contains},
			{"expand", layout->expand},
			{"compact", layout->compact},
			{"ignoreWhitespace", layout->ignoreWhitespace},
			{"ignorePunctuation", layout->ignorePunctuation},
			{"fontFace", layout->fontFace},
			{"fontSize", layout->fontSize->GetTextEditor()},
			{"findHistory", layout->findHistory->GetTextEditor()},
			{"historyUp", layout->findHistory->GetIncreaseButton()},
			{"historyDown", layout->findHistory->GetDecreaseButton()},
			{"fontUp", layout->fontSize->GetIncreaseButton()},
			{"fontDown", layout->fontSize->GetDecreaseButton()},
			{"chooseFont", layout->chooseFont},
			{"gridFontFace", layout->gridFontFace},
			{"gridFontSize", layout->gridFontSize->GetTextEditor()},
			{"gridFontUp", layout->gridFontSize->GetIncreaseButton()},
			{"gridFontDown", layout->gridFontSize->GetDecreaseButton()},
			{"chooseGridFont", layout->chooseGridFont},
			{"validation", layout->validation},
			{"accept", layout->accept},
			{"cancel", layout->cancel},
			{"apply", layout->apply},
			{"restore", layout->restore},
			{"help", layout->help}};
	}
	return controls.at(name);
}
GuiTreeView *PreferencesDialog::GetPageTree() const {
	return static_cast<PreferencesWindow *>(window.get())->pages;
}
int PreferencesDialog::SelectedPage() const {
	return static_cast<PreferencesWindow *>(window.get())->GetSelectedPage();
}

GuiGraphicsComposition *PreferencesDialog::GetComposition(std::string const& name) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	std::map<std::string, GuiGraphicsComposition *> const compositions{
		{"generalPage", layout->generalPage}, {"interfacePage", layout->interfacePage}, {"recentGroup", layout->recentGroup->GetBoundsComposition()}, {"fontNamesGroup", layout->fontNamesGroup->GetBoundsComposition()}, {"editGroup", layout->editGroup->GetBoundsComposition()}, {"counterGroup", layout->counterGroup->GetBoundsComposition()}};
	return compositions.at(name);
}
std::optional<PreferencesOptions> PreferencesDialog::ReadForm() const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	if (!layout->previewValue003->GetValid())
		return {};
	for (auto *choice : {layout->previewValue007, layout->previewValue008, layout->previewValue009, layout->previewValue010, layout->previewValue011})
		if (choice->GetSelectedIndex() < 0)
			return {};
	if (!layout->previewValue024->GetValid() || !layout->previewValue025->GetValid() || !layout->previewValue026->GetValid())
		return {};
	if (!layout->previewValue106->GetValid() || !layout->previewValue107->GetValid() || !layout->previewValue108->GetValid())
		return {};
	auto size = layout->fontSize->GetParsedValue();
	auto history = layout->findHistory->GetParsedValue();
	if (!layout->fontSize->GetValid() || !layout->gridFontSize->GetValid() || !layout->findHistory->GetValid() || !layout->previewValue006->GetValid() || !layout->previewValue005->GetValid() || !layout->previewValue086->GetValid() || !layout->previewValue057->GetValid() || !layout->previewValue060->GetValid() || !layout->previewValue061->GetValid())
		return {};
	if (!layout->previewValue049->GetValid())
		return {};
	if (!layout->previewValue169->GetValid())
		return {};
	if (!layout->previewValue031->GetValid())
		return {};
	if (!layout->previewValue032->GetValid())
		return {};
	if (!layout->previewValue033->GetValid() || layout->previewValue035->GetSelectedIndex() < 0 || layout->previewValue035->GetSelectedIndex() > 3)
		return {};
	if (!layout->previewValue034->GetValid())
		return {};
	if (!layout->previewValue027->GetValid())
		return {};
	if (!layout->previewValue028->GetValid())
		return {};
	if (!layout->previewValue029->GetValid())
		return {};
	if (!layout->previewValue030->GetValid())
		return {};
	if (layout->previewValue178->GetSelectedIndex() < 0 || layout->previewValue179->GetSelectedIndex() < 0)
		return {};
	if (!layout->previewValue180->GetValid())
		return {};
	if (layout->previewValue004->GetSelectedIndex() < 0)
		return {};
	if (layout->previewValue053->GetSelectedIndex() < 0)
		return {};
	if (layout->previewValue054->GetSelectedIndex() < 0)
		return {};
	if (layout->previewValue055->GetSelectedIndex() < 0)
		return {};
	if (layout->previewValue056->GetSelectedIndex() < 0)
		return {};
	if (layout->GetSpectrumCacheAvailable() && !layout->previewValue193->GetValid())
		return {};
	if (layout->GetAudioBufferAvailable() && (!layout->previewValue202->GetValid() || !layout->previewValue203->GetValid()))
		return {};
	if (!layout->previewValue207->GetValid() || (layout->GetFFMSAvailable() && !layout->previewValue212->GetValid()) || (layout->GetLsmasAvailable() && !layout->previewValue214->GetValid()))
		return {};

#ifdef WITH_DISCORD_PRESENCE
	if (layout->GetDiscordAvailable() && layout->previewValue012->GetSelected() && !discord_presence::ParseApplicationId(Narrow(layout->previewValue013->GetText())))
		return {};
#endif
	return PreferencesOptions{
		.default_style_catalogs = {Narrow(layout->previewValue007->GetText()), Narrow(layout->previewValue008->GetText()), Narrow(layout->previewValue009->GetText()), Narrow(layout->previewValue010->GetText()), Narrow(layout->previewValue011->GetText())},
		.flags = {layout->localized->GetSelected(), layout->contains->GetSelected(), layout->expand->GetSelected(), layout->compact->GetSelected(), layout->ignoreWhitespace->GetSelected(), layout->ignorePunctuation->GetSelected()},
		.media_flags = {layout->previewValue018->GetSelected(), layout->previewValue020->GetSelected(), layout->previewValue021->GetSelected(), layout->previewValue023->GetSelected(), layout->previewValue040->GetSelected(), layout->previewValue051->GetSelected()},
		.media_values = {static_cast<std::int64_t>(layout->previewValue031->GetParsedValue().Value()), static_cast<std::int64_t>(layout->previewValue032->GetParsedValue().Value()), static_cast<std::int64_t>(layout->previewValue034->GetParsedValue().Value()), layout->previewValue053->GetSelectedIndex(), layout->previewValue054->GetSelectedIndex(), layout->previewValue055->GetSelectedIndex(), layout->previewValue056->GetSelectedIndex()},
		.audio_playback_lengths = {static_cast<std::int64_t>(layout->previewValue027->GetParsedValue().Value()), static_cast<std::int64_t>(layout->previewValue028->GetParsedValue().Value()), static_cast<std::int64_t>(layout->previewValue029->GetParsedValue().Value()), static_cast<std::int64_t>(layout->previewValue030->GetParsedValue().Value())},
		.audio_when_video_stepping = layout->previewValue022->GetSelected(),
		.audio_skia_enabled = layout->GetAudioRenderingAvailable() ? layout->previewValue017->GetSelected() : baseline.audio_skia_enabled,
		.audio_lock_scroll_on_cursor = layout->previewValue019->GetSelected(),
		.audio_line_boundaries_thickness = static_cast<std::int64_t>(layout->previewValue033->GetParsedValue().Value()),
		.audio_inactive_lines_display_mode = layout->previewValue035->GetSelectedIndex(),
		.audio_inactive_comments = layout->previewValue036->GetSelected(),
		.audio_cursor_time = layout->previewValue039->GetSelected(),
		.audio_seconds = layout->previewValue041->GetSelected(),
		.audio_seconds_color = audio_seconds_color,
		.audio_overlay_font_face = Narrow(layout->previewValue048->GetText()),
		.audio_overlay_font_size = static_cast<std::int64_t>(layout->previewValue049->GetParsedValue().Value()),
		.audio_default_duration = static_cast<std::int64_t>(layout->previewValue024->GetParsedValue().Value()),
		.audio_lead_in = static_cast<std::int64_t>(layout->previewValue025->GetParsedValue().Value()),
		.audio_lead_out = static_cast<std::int64_t>(layout->previewValue026->GetParsedValue().Value()),
		.audio_dialogue_keyframes = layout->previewValue037->GetSelected(),
		.video_slider_keyframes = layout->previewValue050->GetSelected(),
		.audio_waveform_style = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue042, baseline.audio_waveform_style) : baseline.audio_waveform_style,
		.audio_colors = layout->GetAudioRenderingAvailable() ? audio_colors : baseline.audio_colors,
		.audio_spectrum_scheme = layout->GetAudioRenderingAvailable() ? ReadProviderChoice(layout->previewValue142, audio_scheme_choices, baseline.audio_spectrum_scheme) : baseline.audio_spectrum_scheme,
		.audio_waveform_scheme = layout->GetAudioRenderingAvailable() ? ReadProviderChoice(layout->previewValue143, audio_scheme_choices, baseline.audio_waveform_scheme) : baseline.audio_waveform_scheme,
		.spectrum_quality = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue043, baseline.spectrum_quality) : baseline.spectrum_quality,
		.spectrum_input_format = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue044, baseline.spectrum_input_format) : baseline.spectrum_input_format,
		.spectrum_computation_mode = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue045, baseline.spectrum_computation_mode) : baseline.spectrum_computation_mode,
		.spectrum_mono_mix_mode = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue046, baseline.spectrum_mono_mix_mode) : baseline.spectrum_mono_mix_mode,
		.spectrum_freq_curve = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->previewValue047, baseline.spectrum_freq_curve) : baseline.spectrum_freq_curve,
		.autosave_enabled = layout->previewValue168->GetSelected(),
		.autosave_on_every_change = layout->previewValue171->GetSelected(),
		.reload_external_changes = layout->previewValue174->GetSelected(),
		.automation_base_path = Narrow(layout->previewValue175->GetText()),
		.automation_include_path = Narrow(layout->previewValue176->GetText()),
		.automation_autoload_path = Narrow(layout->previewValue177->GetText()),
		.automation_trace_level = layout->previewValue178->GetSelectedIndex(),
		.automation_autoreload_mode = layout->previewValue179->GetSelectedIndex(),
		.debug_listen_port = static_cast<std::int64_t>(layout->previewValue180->GetParsedValue().Value()),
		.debug_require_token = layout->previewValue181->GetSelected(),
		.debug_token = Narrow(layout->previewValue182->GetText()),
		.autosave_interval = static_cast<std::int64_t>(layout->previewValue169->GetParsedValue().Value()),
		.autosave_path = Narrow(layout->previewValue170->GetText()),
		.backup_enabled = layout->previewValue172->GetSelected(),
		.backup_path = Narrow(layout->previewValue173->GetText()),
		.screenshot_path = Narrow(layout->previewValue058->GetText()),
		.font_face = Narrow(layout->fontFace->GetText()),
		.font_size = static_cast<int>(size.Value()),
		.margin_spin_step = static_cast<std::int64_t>(layout->previewValue086->GetParsedValue().Value()),
		.fast_jump_step = static_cast<std::int64_t>(layout->previewValue057->GetParsedValue().Value()),
		.script_resolution_auto = layout->previewValue059->GetSelected(),
		.script_resolution_width = static_cast<std::int64_t>(layout->previewValue060->GetParsedValue().Value()),
		.script_resolution_height = static_cast<std::int64_t>(layout->previewValue061->GetParsedValue().Value()),
		.script_resolution_mismatch = ReadScriptResolutionMismatch(layout->previewValue062, baseline.script_resolution_mismatch),
		.grid_font_face = Narrow(layout->gridFontFace->GetText()),
		.grid_font_size = static_cast<int>(layout->gridFontSize->GetParsedValue().Value()),
		.grid_override_replacement = Narrow(layout->previewValue114->GetText()),
		.grid_focus_on_click = layout->previewValue112->GetSelected(),
		.grid_frame_highlight = layout->previewValue113->GetSelected(),
		.grid_colors = grid_colors,
		.character_limit = static_cast<std::int64_t>(layout->previewValue106->GetParsedValue().Value()),
		.cps_warning_threshold = static_cast<std::int64_t>(layout->previewValue107->GetParsedValue().Value()),
		.cps_error_threshold = static_cast<std::int64_t>(layout->previewValue108->GetParsedValue().Value()),
		.show_decimal_cps = layout->previewValue109->GetSelected(),
		.translation_skip_whitespace = layout->previewValue117->GetSelected(),
		.time_edit_overwrite = layout->previewValue080->GetSelected(),
		.linked_file_policy = layout->previewValue004->GetSelectedIndex(),
		.video_open_audio = layout->previewValue052->GetSelected(),
		.find_history = static_cast<int>(history.Value()),
		.mru_limit = static_cast<std::int64_t>(layout->previewValue006->GetParsedValue().Value()),
		.undo_levels = static_cast<std::int64_t>(layout->previewValue005->GetParsedValue().Value()),
		.save_ui_state = layout->previewValue002->GetSelected(),
		.spectrum_cache_memory = layout->GetSpectrumCacheAvailable() ? static_cast<std::int64_t>(layout->previewValue193->GetParsedValue().Value()) : baseline.spectrum_cache_memory,

		.audio_provider = ReadProviderChoice(layout->previewValue189, audio_provider_choices, baseline.audio_provider),
		.audio_player = ReadProviderChoice(layout->previewValue190, audio_player_choices, baseline.audio_player),
		.video_provider = ReadProviderChoice(layout->previewValue204, video_provider_choices, baseline.video_provider),
		.audio_buffer_latency = layout->GetAudioBufferAvailable() ? static_cast<std::int64_t>(layout->previewValue202->GetParsedValue().Value()) : baseline.audio_buffer_latency,
		.audio_buffer_length = layout->GetAudioBufferAvailable() ? static_cast<std::int64_t>(layout->previewValue203->GetParsedValue().Value()) : baseline.audio_buffer_length,
		.audio_cache_type = layout->previewValue191->GetSelectedIndex() >= 0 && layout->previewValue191->GetSelectedIndex() < 3 ? layout->previewValue191->GetSelectedIndex() : baseline.audio_cache_type,
		.audio_cache_path = Narrow(layout->previewValue192->GetText()),
		.ffms_audio_error_handling = layout->GetFFMSAvailable() ? ReadProviderChoice(layout->previewValue196, ffms_audio_error_choices, baseline.ffms_audio_error_handling) : baseline.ffms_audio_error_handling,
		.ffms_audio_index_all_tracks = layout->GetFFMSAvailable() ? layout->previewValue197->GetSelected() : baseline.ffms_audio_index_all_tracks,
		.ffms_audio_downmix = layout->GetFFMSAvailable() ? layout->previewValue198->GetSelected() : baseline.ffms_audio_downmix,
		.lsmas_audio_downmix = layout->GetLsmasAvailable() ? layout->previewValue199->GetSelected() : baseline.lsmas_audio_downmix,
		.video_cache_memory = static_cast<std::int64_t>(layout->previewValue207->GetParsedValue().Value()),
		.ffms_log_level = layout->GetFFMSAvailable() ? ReadProviderChoice(layout->previewValue211, ffms_log_choices, baseline.ffms_log_level) : baseline.ffms_log_level,
		.ffms_video_threads = layout->GetFFMSAvailable() ? static_cast<std::int64_t>(layout->previewValue212->GetParsedValue().Value()) : baseline.ffms_video_threads,
		.ffms_unsafe_seeking = layout->GetFFMSAvailable() ? layout->previewValue213->GetSelected() : baseline.ffms_unsafe_seeking,
		.lsmas_threads = layout->GetLsmasAvailable() ? static_cast<std::int64_t>(layout->previewValue214->GetParsedValue().Value()) : baseline.lsmas_threads,
		.scenechange_backend = layout->GetSceneChangeAvailable() ? ReadProviderChoice(layout->previewValue215, scenechange_backend_choices, baseline.scenechange_backend) : baseline.scenechange_backend,
		.discord_enabled = layout->GetDiscordAvailable() ? layout->previewValue012->GetSelected() : baseline.discord_enabled,
		.discord_application_id = layout->GetDiscordAvailable() ? Narrow(layout->previewValue013->GetText()) : baseline.discord_application_id,
		.discord_application_name = layout->GetDiscordAvailable() ? Narrow(layout->previewValue014->GetText()) : baseline.discord_application_name,
		.discord_large_image_key = layout->GetDiscordAvailable() ? Narrow(layout->previewValue015->GetText()) : baseline.discord_large_image_key,
		.command_buttons_enabled = layout->previewValue164->GetSelected(),
		.command_buttons = command_buttons,
		.show_toolbar = layout->previewValue001->GetSelected(),
		.toolbar_icon_size = static_cast<std::int64_t>(layout->previewValue003->GetParsedValue().Value())};
}
void PreferencesDialog::RefreshCommandButtons(int selected) {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	command_button_syncing = true;
	layout->commandButtonList->GetItems().Clear();
	for (auto const& entry : command_buttons) {
		auto [command, display] = toolbar::ParseCommandEntry(entry);
		auto item = Ptr(new list::ListViewItem);
		item->SetText(Wide(display));
		item->GetSubItems().Add(Wide(command.empty() ? "-" : command));
		auto found = command_descriptions.find(command);
		auto label = hotkey_commands.find(command);
		item->GetSubItems().Add(Wide(command.empty() ? _("Separator") : found != command_descriptions.end() ? found->second
																	: label != hotkey_commands.end()        ? label->second
																											: _("Unknown command")));
		layout->commandButtonList->GetItems().Add(item);
	}
	if (selected >= 0 && static_cast<std::size_t>(selected) < command_buttons.size())
		layout->commandButtonList->SetSelected(selected, true);
	command_button_syncing = false;
	if (editing_command_button < 0)
		SelectCommandButton();
}
void PreferencesDialog::SelectCommandButton() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->commandButtonList->GetSelectedItems();
	int row = selected.Count() == 1 ? static_cast<int>(selected[0]) : -1;
	editing_command_button = -1;
	command_button_syncing = true;
	layout->commandButtonEdit->SetEnabled(row >= 0);
	layout->commandButtonDelete->SetEnabled(row >= 0);
	layout->commandButtonUp->SetEnabled(row > 0);
	layout->commandButtonDown->SetEnabled(row >= 0 && static_cast<std::size_t>(row + 1) < command_buttons.size());
	auto entry = row >= 0 ? toolbar::ParseCommandEntry(command_buttons[row]) : std::pair<std::string, std::string>{};
	layout->commandButtonDisplayName->SetText(Wide(entry.second));
	layout->commandButtonCommand->SetText(Wide(entry.first));
	layout->commandButtonDisplayName->SetEnabled(false);
	layout->commandButtonCommand->SetEnabled(false);
	layout->commandButtonCommandChoice->SetEnabled(false);
	command_button_syncing = false;
}
void PreferencesDialog::EditCommandButton() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->commandButtonList->GetSelectedItems();
	if (selected.Count() != 1)
		return;
	editing_command_button = static_cast<int>(selected[0]);
	layout->commandButtonDisplayName->SetEnabled(true);
	layout->commandButtonCommand->SetEnabled(true);
	layout->commandButtonCommandChoice->SetEnabled(true);
	layout->commandButtonDisplayName->SetFocused();
}
void PreferencesDialog::NewCommandButton(bool edit) {
	command_buttons.emplace_back();
	editing_command_button = -1;
	RefreshCommandButtons(static_cast<int>(command_buttons.size() - 1));
	if (edit)
		EditCommandButton();
	Refresh();
}
void PreferencesDialog::DeleteCommandButton() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->commandButtonList->GetSelectedItems();
	if (selected.Count() != 1)
		return;
	int row = static_cast<int>(selected[0]);
	command_buttons.erase(command_buttons.begin() + row);
	editing_command_button = -1;
	RefreshCommandButtons(std::min(row, static_cast<int>(command_buttons.size()) - 1));
	Refresh();
}
void PreferencesDialog::MoveCommandButton(int direction) {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->commandButtonList->GetSelectedItems();
	if (selected.Count() != 1)
		return;
	int row = static_cast<int>(selected[0]);
	int destination = row + direction;
	if (destination < 0 || static_cast<std::size_t>(destination) >= command_buttons.size())
		return;
	std::swap(command_buttons[row], command_buttons[destination]);
	editing_command_button = -1;
	RefreshCommandButtons(destination);
	Refresh();
}
void PreferencesDialog::ChangeCommandButton() {
	if (editing_command_button < 0)
		return;
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto display = Narrow(layout->commandButtonDisplayName->GetText());
	agi::util::strings::trim_inplace(display);
	auto command = toolbar::NormalizeCommandButtonValue(Narrow(layout->commandButtonCommand->GetText()));
	command_buttons[editing_command_button] = toolbar::MakeCommandEntry(command, display);
	RefreshCommandButtons(editing_command_button);
	Refresh();
}
void PreferencesDialog::LoadHotkeys() {
	hotkey_syncing = true;
	hotkey_rows.clear();
	hotkey_contexts = {"Visual Vector Clip"};
	if (hotkeys)
		for (auto const& [command, combo] : hotkeys->GetHotkeyMap()) {
			hotkey_rows.emplace_back(combo.Context(), combo.CmdName(), combo.Str());
			hotkey_contexts.insert(combo.Context());
		}
	hotkeys_changed = false;
	editing_hotkey = -1;
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	layout->previewValue166->SetText(L"");
	layout->hotkeyCommandItems->GetItems().Clear();
	for (auto const& [name, description] : hotkey_commands)
		layout->hotkeyCommandItems->GetItems().Add(Ptr(new list::TextItem(Wide(name))));
	hotkey_syncing = false;
	FilterHotkeys();
}
void PreferencesDialog::FilterHotkeys() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto filter = agi::util::strings::to_lower_copy(Narrow(layout->previewValue166->GetText()));
	hotkey_syncing = true;
	layout->hotkeyList->GetItems().Clear();
	visible_hotkey_rows.clear();
	visible_hotkey_contexts.clear();
	vint selection = -1;
	std::vector<std::string> contexts(hotkey_contexts.begin(), hotkey_contexts.end());
	if (auto it = std::ranges::find(contexts, "Default"); it != contexts.end())
		std::rotate(contexts.begin(), it, it + 1);
	for (auto const& context : contexts) {
		auto header = Ptr(new list::ListViewItem);
		header->SetText(Wide(_(context)));
		layout->hotkeyList->GetItems().Add(header);
		visible_hotkey_rows.push_back(-1);
		visible_hotkey_contexts.push_back(context);
		for (std::size_t i = 0; i < hotkey_rows.size(); ++i) {
			auto const& row = hotkey_rows[i];
			if (row.Context() != context || (std::cmp_not_equal(i, editing_hotkey) && !agi::util::strings::contains(agi::util::strings::to_lower_copy(row.CmdName()), filter) && !agi::util::strings::contains(agi::util::strings::to_lower_copy(row.Str()), filter)))
				continue;
			auto item = Ptr(new list::ListViewItem);
			item->SetText(Wide(row.Str()));
			item->GetSubItems().Add(Wide(row.CmdName()));
			auto command = hotkey_commands.find(row.CmdName());
			auto help = command_descriptions.find(row.CmdName());
			item->GetSubItems().Add(Wide(help != command_descriptions.end() ? help->second
										 : command == hotkey_commands.end() ? _("No host label available")
																			: command->second));
			layout->hotkeyList->GetItems().Add(item);
			visible_hotkey_rows.push_back(static_cast<int>(i));
			visible_hotkey_contexts.push_back(context);
			if (std::cmp_equal(i, editing_hotkey))
				selection = static_cast<vint>(visible_hotkey_rows.size() - 1);
		}
	}
	if (selection >= 0)
		layout->hotkeyList->SetSelected(selection, true);
	hotkey_syncing = false;
	layout->hotkeyNew->SetEnabled(hotkeys && layout->hotkeyList->GetSelectedItems().Count() == 1);
	layout->hotkeyEdit->SetEnabled(editing_hotkey >= 0);
	layout->hotkeyDelete->SetEnabled(editing_hotkey >= 0);
	if (editing_hotkey < 0)
		SelectHotkey();
}
void PreferencesDialog::SelectHotkey() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	editing_hotkey = -1;
	hotkey_syncing = true;
	auto const& selected = layout->hotkeyList->GetSelectedItems();
	int row = selected.Count() == 1 ? visible_hotkey_rows[static_cast<std::size_t>(selected[0])] : -1;
	layout->hotkeyNew->SetEnabled(hotkeys && selected.Count() == 1);
	layout->hotkeyEdit->SetEnabled(row >= 0);
	layout->hotkeyDelete->SetEnabled(row >= 0);
	layout->previewValue167->SetText(row >= 0 ? Wide(hotkey_rows[row].Str()) : L"");
	layout->hotkeyCommand->SetText(row >= 0 ? Wide(hotkey_rows[row].CmdName()) : L"");
	layout->previewValue167->SetEnabled(false);
	layout->hotkeyCommand->SetEnabled(false);
	layout->hotkeyCommandChoice->SetEnabled(false);
	hotkey_syncing = false;
}
void PreferencesDialog::EditHotkey() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->hotkeyList->GetSelectedItems();
	if (selected.Count() != 1)
		return;
	editing_hotkey = visible_hotkey_rows[static_cast<std::size_t>(selected[0])];
	if (editing_hotkey < 0)
		return;
	layout->previewValue167->SetEnabled(true);
	layout->hotkeyCommand->SetEnabled(true);
	layout->hotkeyCommandChoice->SetEnabled(true);
	layout->previewValue167->SetFocused();
}
void PreferencesDialog::NewHotkey() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->hotkeyList->GetSelectedItems();
	if (!hotkeys || selected.Count() != 1)
		return;
	auto context = visible_hotkey_contexts[static_cast<std::size_t>(selected[0])];
	hotkey_rows.emplace_back(context, "", "");
	editing_hotkey = static_cast<int>(hotkey_rows.size() - 1);
	FilterHotkeys();
	hotkey_syncing = true;
	layout->previewValue167->SetText(L"");
	layout->hotkeyCommand->SetText(L"");
	hotkey_syncing = false;
	EditHotkey();
}
void PreferencesDialog::DeleteHotkey() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto const& selected = layout->hotkeyList->GetSelectedItems();
	if (selected.Count() != 1)
		return;
	auto row = visible_hotkey_rows[static_cast<std::size_t>(selected[0])];
	if (row < 0)
		return;
	hotkey_rows.erase(hotkey_rows.begin() + row);
	editing_hotkey = -1;
	hotkeys_changed = true;
	FilterHotkeys();
	Refresh();
}
void PreferencesDialog::ChangeHotkey() {
	if (editing_hotkey < 0)
		return;
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& row = hotkey_rows[static_cast<std::size_t>(editing_hotkey)];
	row = HotkeyRow(row.Context(), Narrow(layout->hotkeyCommand->GetText()), Narrow(layout->previewValue167->GetText()));
	hotkeys_changed = true;
	FilterHotkeys();
	Refresh();
}
void PreferencesDialog::ApplyHotkeys() {
	if (!hotkeys || !hotkeys_changed)
		return;
	auto merged = hotkeys->GetHotkeyMap();
	for (auto it = merged.begin(); it != merged.end();)
		if (hotkey_contexts.contains(it->second.Context()))
			it = merged.erase(it);
		else
			++it;
	for (auto const& row : hotkey_rows)
		if (!row.CmdName().empty() || !row.Str().empty())
			merged.emplace(row.CmdName(), agi::hotkey::Combo(row.Context(), row.CmdName(), row.Str()));
	hotkeys->SetHotkeyMap(std::move(merged));
	hotkeys_changed = false;
}
void PreferencesDialog::Load() {
	baseline = ReadPreferencesOptions();
	LoadHotkeys();
	command_buttons = baseline.command_buttons;
	editing_command_button = -1;
	RefreshCommandButtons();
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto preview = vl::reflection::description::IValueList::Create();
	for (auto const& field : ReadPreferencesPlaceholderSnapshot(*config::opt))
		preview->Add(vl::reflection::description::BoxValue(Wide(field.value)));
	layout->SetPreviewValues(preview);
	syncing = true;
	layout->previewValue164->SetSelected(baseline.command_buttons_enabled);
	layout->commandButtonCommandItems->GetItems().Clear();
	for (auto const& [name, description] : hotkey_commands)
		layout->commandButtonCommandItems->GetItems().Add(Ptr(new list::TextItem(Wide(name))));
	std::vector<WString> catalogs{L"Default"};
	for (auto const& name : AssStyleStorage::GetCatalogs())
		catalogs.push_back(Wide(name));
	for (auto const& name : baseline.default_style_catalogs)
		catalogs.push_back(Wide(name));
	std::ranges::sort(catalogs);
	auto unique = std::ranges::unique(catalogs);
	catalogs.erase(unique.begin(), unique.end());
	std::array choices{layout->previewValue007, layout->previewValue008, layout->previewValue009, layout->previewValue010, layout->previewValue011};
	for (std::size_t index = 0; index < choices.size(); ++index) {
		auto *items = static_cast<GuiTextList *>(choices[index]->GetContainedListControl());
		items->GetItems().Clear();
		for (auto const& name : catalogs)
			items->GetItems().Add(vl::Ptr(new list::TextItem(name)));
		auto selected = std::ranges::find(catalogs, Wide(baseline.default_style_catalogs[index]));
		choices[index]->SetSelectedIndex(static_cast<vint>(selected - catalogs.begin()));
	}

#ifdef WITH_DISCORD_PRESENCE
	layout->SetDiscordAvailable(true);
#else
	layout->SetDiscordAvailable(false);
#endif
	layout->SetDiscordEnabled(baseline.discord_enabled);
	layout->SetDiscordApplicationId(Wide(baseline.discord_application_id));
	layout->SetDiscordApplicationName(Wide(baseline.discord_application_name));
	layout->SetDiscordLargeImageKey(Wide(baseline.discord_large_image_key));
	layout->SetLocalized(baseline.flags[0]);
	layout->SetContains(baseline.flags[1]);
	layout->SetExpand(baseline.flags[2]);
	layout->SetCompact(baseline.flags[3]);
	layout->SetIgnoreWhitespace(baseline.flags[4]);
	layout->SetIgnorePunctuation(baseline.flags[5]);
	layout->SetCharacterLimit(itow(baseline.character_limit));
	layout->SetCpsWarningThreshold(itow(baseline.cps_warning_threshold));
	layout->SetCpsErrorThreshold(itow(baseline.cps_error_threshold));
	layout->SetShowDecimalCps(baseline.show_decimal_cps);
	layout->SetAudioSkiaEnabled(baseline.audio_skia_enabled);
	layout->SetWheelZoom(baseline.media_flags[0]);
	layout->SetSnapMarkers(baseline.media_flags[1]);
	layout->SetAudioFocus(baseline.media_flags[2]);
	layout->SetAudioWhenVideoStepping(baseline.audio_when_video_stepping);
	layout->SetAudioLockScrollOnCursor(baseline.audio_lock_scroll_on_cursor);
	layout->SetAudioLineBoundariesThickness(itow(baseline.audio_line_boundaries_thickness));
	layout->SetAudioInactiveLinesDisplayMode(baseline.audio_inactive_lines_display_mode);
	SelectIntegerChoice(layout->previewValue035, baseline.audio_inactive_lines_display_mode);
	layout->SetAudioInactiveComments(baseline.audio_inactive_comments);
	layout->SetAudioCursorTime(baseline.audio_cursor_time);
	layout->SetAudioSeconds(baseline.audio_seconds);
	layout->SetAudioOverlayFontFace(Wide(baseline.audio_overlay_font_face));
	layout->SetAudioOverlayFontSize(itow(baseline.audio_overlay_font_size));
	layout->SetAudioDefaultDuration(itow(baseline.audio_default_duration));
	layout->SetAudioLeadIn(itow(baseline.audio_lead_in));
	layout->SetAudioLeadOut(itow(baseline.audio_lead_out));
	layout->SetAudioDialogueKeyframes(baseline.audio_dialogue_keyframes);
	layout->SetVideoSliderKeyframes(baseline.video_slider_keyframes);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	layout->SetAudioRenderingAvailable(true);
#else
	layout->SetAudioRenderingAvailable(false);
#endif
	audio_colors = baseline.audio_colors;
	RefreshAudioColorSwatches();
	audio_seconds_color = baseline.audio_seconds_color;
	layout->previewValue123->SetSwatchColor(Color(audio_seconds_color.r, audio_seconds_color.g, audio_seconds_color.b));
	audio_scheme_choices.clear();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	for (auto const& scheme : OPT_GET("Audio/Colour Schemes")->GetListString())
		audio_scheme_choices.emplace_back(scheme, scheme);
#endif
	LoadProviderChoices(layout->previewValue142, audio_scheme_choices, baseline.audio_spectrum_scheme);
	LoadProviderChoices(layout->previewValue143, audio_scheme_choices, baseline.audio_waveform_scheme);
	LoadIntegerChoice(layout->previewValue042, {Tr("Maximum"), Tr("Maximum + Average")}, baseline.audio_waveform_style);
	layout->SetAudioWaveformStyle(layout->previewValue042->GetSelectedIndex());
	LoadIntegerChoice(layout->previewValue043, {Tr("Regular quality"), Tr("Better quality"), Tr("High quality"), Tr("Insane quality")}, baseline.spectrum_quality);
	layout->SetSpectrumQuality(layout->previewValue043->GetSelectedIndex());
	LoadIntegerChoice(layout->previewValue044, {L"s16 mono", L"float32"}, baseline.spectrum_input_format);
	layout->SetSpectrumInputFormat(layout->previewValue044->GetSelectedIndex());
	LoadIntegerChoice(layout->previewValue045, {Tr("Legacy linear"), Tr("Frequency curve")}, baseline.spectrum_computation_mode);
	layout->SetSpectrumComputationMode(layout->previewValue045->GetSelectedIndex());
	LoadIntegerChoice(layout->previewValue046, {Tr("Time-domain downmix"), Tr("Strongest channel per frequency bin"), Tr("Average channel energy per frequency bin")}, baseline.spectrum_mono_mix_mode);
	layout->SetSpectrumMonoMixMode(layout->previewValue046->GetSelectedIndex());
	LoadIntegerChoice(layout->previewValue047, {Tr("Linear"), Tr("Extended"), Tr("Medium"), Tr("Compressed"), Tr("Logarithmic")}, baseline.spectrum_freq_curve);
	layout->SetSpectrumFreqCurve(layout->previewValue047->GetSelectedIndex());

	layout->SetAudioPlayBefore(itow(baseline.audio_playback_lengths[0]));
	layout->SetAudioPlayAfter(itow(baseline.audio_playback_lengths[1]));
	layout->SetAudioPlayBegin(itow(baseline.audio_playback_lengths[2]));
	layout->SetAudioPlayEnd(itow(baseline.audio_playback_lengths[3]));
	layout->SetDragTiming(baseline.media_flags[3]);
	layout->SetVideoPosition(baseline.media_flags[4]);
	layout->SetSubtitleSync(baseline.media_flags[5]);
	layout->SetDragSensitivity(itow(baseline.media_values[0]));
	layout->SetDragDeadZone(itow(baseline.media_values[1]));
	layout->SetSnapDistance(itow(baseline.media_values[2]));
	layout->SetVideoScroll(baseline.media_values[3]);
	SelectIntegerChoice(layout->previewValue053, baseline.media_values[3]);
	layout->SetVideoCtrlScroll(baseline.media_values[4]);
	SelectIntegerChoice(layout->previewValue054, baseline.media_values[4]);
	layout->SetVideoShiftScroll(baseline.media_values[5]);
	SelectIntegerChoice(layout->previewValue055, baseline.media_values[5]);
	layout->SetDefaultZoom(baseline.media_values[6]);
	SelectIntegerChoice(layout->previewValue056, baseline.media_values[6]);
	layout->SetAutosaveEnabled(baseline.autosave_enabled);
	layout->SetAutosaveOnEveryChange(baseline.autosave_on_every_change);
	layout->SetReloadExternalChanges(baseline.reload_external_changes);
	layout->SetAutomationBasePath(Wide(baseline.automation_base_path));
	layout->SetAutomationIncludePath(Wide(baseline.automation_include_path));
	layout->SetAutomationAutoloadPath(Wide(baseline.automation_autoload_path));
	layout->SetAutomationTraceLevel(baseline.automation_trace_level);
	SelectIntegerChoice(layout->previewValue178, baseline.automation_trace_level);
	layout->SetAutomationAutoreloadMode(baseline.automation_autoreload_mode);
	SelectIntegerChoice(layout->previewValue179, baseline.automation_autoreload_mode);
	layout->SetDebugListenPort(itow(baseline.debug_listen_port));
	layout->SetDebugRequireToken(baseline.debug_require_token);
	layout->SetDebugToken(Wide(baseline.debug_token));
	layout->SetAutosaveInterval(itow(baseline.autosave_interval));
	layout->SetAutosavePath(Wide(baseline.autosave_path));
	layout->SetBackupEnabled(baseline.backup_enabled);
	layout->SetBackupPath(Wide(baseline.backup_path));
	layout->SetScreenshotPath(Wide(baseline.screenshot_path));
	layout->SetFontFace(Wide(baseline.font_face));
	layout->SetFontSize(itow(baseline.font_size));
	layout->SetGridFontFace(Wide(baseline.grid_font_face));
	layout->SetGridFontSize(itow(baseline.grid_font_size));
	layout->SetGridOverrideReplacement(Wide(baseline.grid_override_replacement));
	layout->SetGridFocusOnClick(baseline.grid_focus_on_click);
	layout->SetGridFrameHighlight(baseline.grid_frame_highlight);
	grid_colors = baseline.grid_colors;
	RefreshGridColorSwatches();
	layout->SetTranslationSkipWhitespace(baseline.translation_skip_whitespace);
	layout->SetTimeEditOverwrite(baseline.time_edit_overwrite);
	layout->SetLinkedFilePolicy(baseline.linked_file_policy);
	SelectIntegerChoice(layout->previewValue004, baseline.linked_file_policy);
	layout->SetVideoOpenAudio(baseline.video_open_audio);
	layout->SetFindHistory(itow(baseline.find_history));
	layout->SetMruLimit(itow(baseline.mru_limit));
	layout->SetUndoLevels(itow(baseline.undo_levels));
	layout->SetMarginSpinStep(itow(baseline.margin_spin_step));
	layout->SetFastJumpStep(itow(baseline.fast_jump_step));
	layout->SetScriptResolutionAuto(baseline.script_resolution_auto);
	layout->SetScriptResolutionWidth(itow(baseline.script_resolution_width));
	layout->SetScriptResolutionHeight(itow(baseline.script_resolution_height));
	auto mismatch = std::ranges::find_if(script_resolution_modes, [this](auto mode) {
		return static_cast<std::int64_t>(mode) == baseline.script_resolution_mismatch;
	});
	LoadIntegerChoice(layout->previewValue062, {Tr("Never"), Tr("Ask"), Tr("Always set"), Tr("Always resample")},
					  mismatch == script_resolution_modes.end() ? -1 : std::distance(script_resolution_modes.begin(), mismatch));
	layout->SetScriptResolutionMismatchIndex(layout->previewValue062->GetSelectedIndex());
	if (mismatch == script_resolution_modes.end())
		layout->previewValue062->SetText(itow(baseline.script_resolution_mismatch));
	layout->SetSaveUiState(baseline.save_ui_state);
	layout->SetShowToolbar(baseline.show_toolbar);
	layout->SetToolbarIconSize(itow(baseline.toolbar_icon_size));
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	layout->SetSpectrumCacheAvailable(true);
#else
	layout->SetSpectrumCacheAvailable(false);
#endif
	layout->SetSpectrumCacheMemory(itow(baseline.spectrum_cache_memory));

	audio_provider_choices = GetAudioProviderChoices();
	audio_player_choices.clear();
	for (auto const& name : AudioPlayerFactory::GetClasses())
		audio_player_choices.emplace_back(name, name);
	video_provider_choices = VideoProviderFactory::GetChoices();
	LoadProviderChoices(layout->previewValue189, audio_provider_choices, baseline.audio_provider);
	LoadProviderChoices(layout->previewValue190, audio_player_choices, baseline.audio_player);
	LoadProviderChoices(layout->previewValue204, video_provider_choices, baseline.video_provider);
	layout->SetAudioProviderIndex(layout->previewValue189->GetSelectedIndex());
	layout->SetAudioPlayerIndex(layout->previewValue190->GetSelectedIndex());
	layout->SetVideoProviderIndex(layout->previewValue204->GetSelectedIndex());
#if defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2)
	layout->SetAudioBufferAvailable(true);
#else
	layout->SetAudioBufferAvailable(false);
#endif
	layout->SetAudioBufferLatency(itow(baseline.audio_buffer_latency));
	layout->SetAudioBufferLength(itow(baseline.audio_buffer_length));
#ifdef WITH_FFMS2
	layout->SetFFMSAvailable(true);
#else
	layout->SetFFMSAvailable(false);
#endif
#ifdef WITH_LSMASNATIVE
	layout->SetLsmasAvailable(true);
#else
	layout->SetLsmasAvailable(false);
#endif
#ifdef WITH_SCENECHANGE
	layout->SetSceneChangeAvailable(true);
#else
	layout->SetSceneChangeAvailable(false);
#endif
	auto *cache_items = static_cast<GuiTextList *>(layout->previewValue191->GetContainedListControl());
	cache_items->GetItems().Clear();
	for (auto const& label : {Tr("None"), WString(L"RAM"), Tr("Hard Disk")})
		cache_items->GetItems().Add(Ptr(new list::TextItem(label)));
	auto cache_index = baseline.audio_cache_type >= 0 && baseline.audio_cache_type < 3 ? static_cast<vint>(baseline.audio_cache_type) : -1;
	layout->previewValue191->SetSelectedIndex(cache_index);
	if (cache_index < 0)
		layout->previewValue191->SetText(itow(baseline.audio_cache_type));
	layout->SetAudioCacheTypeIndex(cache_index);
	layout->SetAudioCachePath(Wide(baseline.audio_cache_path));
	LoadProviderChoices(layout->previewValue196, ffms_audio_error_choices, baseline.ffms_audio_error_handling);
	layout->SetFFMSAudioErrorIndex(layout->previewValue196->GetSelectedIndex());
	layout->previewValue196->SetEnabled(layout->GetFFMSAvailable());
	layout->SetFFMSAudioIndexAllTracks(baseline.ffms_audio_index_all_tracks);
	layout->SetFFMSAudioDownmix(baseline.ffms_audio_downmix);
	layout->SetLsmasAudioDownmix(baseline.lsmas_audio_downmix);
	layout->SetVideoCacheMemory(itow(baseline.video_cache_memory));
	LoadProviderChoices(layout->previewValue211, ffms_log_choices, baseline.ffms_log_level);
	layout->SetFFMSLogIndex(layout->previewValue211->GetSelectedIndex());
	layout->previewValue211->SetEnabled(layout->GetFFMSAvailable());
	layout->SetFFMSVideoThreads(itow(baseline.ffms_video_threads));
	layout->SetFFMSUnsafeSeeking(baseline.ffms_unsafe_seeking);
	layout->SetLsmasThreads(itow(baseline.lsmas_threads));
	LoadProviderChoices(layout->previewValue215, scenechange_backend_choices, baseline.scenechange_backend);
	layout->SetSceneChangeBackendIndex(layout->previewValue215->GetSelectedIndex());
	layout->previewValue215->SetEnabled(layout->GetSceneChangeAvailable());

	syncing = false;
	Refresh();
}
void PreferencesDialog::Refresh() {
	if (syncing)
		return;
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	syncing = true;
	layout->SetDiscordEnabled(layout->previewValue012->GetSelected());
	layout->SetDiscordApplicationId(layout->previewValue013->GetText());
	layout->SetDiscordApplicationName(layout->previewValue014->GetText());
	layout->SetDiscordLargeImageKey(layout->previewValue015->GetText());
	layout->SetLocalized(layout->localized->GetSelected());
	layout->SetContains(layout->contains->GetSelected());
	layout->SetExpand(layout->expand->GetSelected());
	layout->SetCompact(layout->compact->GetSelected());
	layout->SetIgnoreWhitespace(layout->ignoreWhitespace->GetSelected());
	layout->SetIgnorePunctuation(layout->ignorePunctuation->GetSelected());
	layout->SetCharacterLimit(layout->previewValue106->GetText());
	layout->SetCpsWarningThreshold(layout->previewValue107->GetText());
	layout->SetCpsErrorThreshold(layout->previewValue108->GetText());
	layout->SetShowDecimalCps(layout->previewValue109->GetSelected());
	layout->SetAudioSkiaEnabled(layout->previewValue017->GetSelected());
	layout->SetWheelZoom(layout->previewValue018->GetSelected());
	layout->SetSnapMarkers(layout->previewValue020->GetSelected());
	layout->SetAudioFocus(layout->previewValue021->GetSelected());
	layout->SetAudioWhenVideoStepping(layout->previewValue022->GetSelected());
	layout->SetAudioLockScrollOnCursor(layout->previewValue019->GetSelected());
	layout->SetAudioLineBoundariesThickness(layout->previewValue033->GetText());
	layout->SetAudioInactiveLinesDisplayMode(layout->previewValue035->GetSelectedIndex());
	layout->SetAudioInactiveComments(layout->previewValue036->GetSelected());
	layout->SetAudioCursorTime(layout->previewValue039->GetSelected());
	layout->SetAudioSeconds(layout->previewValue041->GetSelected());
	layout->SetAudioDefaultDuration(layout->previewValue024->GetText());
	layout->SetAudioLeadIn(layout->previewValue025->GetText());
	layout->SetAudioLeadOut(layout->previewValue026->GetText());
	layout->SetAudioDialogueKeyframes(layout->previewValue037->GetSelected());
	layout->SetVideoSliderKeyframes(layout->previewValue050->GetSelected());
	layout->SetAudioWaveformStyle(layout->previewValue042->GetSelectedIndex());
	layout->SetSpectrumQuality(layout->previewValue043->GetSelectedIndex());
	layout->SetSpectrumInputFormat(layout->previewValue044->GetSelectedIndex());
	layout->SetSpectrumComputationMode(layout->previewValue045->GetSelectedIndex());
	layout->SetSpectrumMonoMixMode(layout->previewValue046->GetSelectedIndex());
	layout->SetSpectrumFreqCurve(layout->previewValue047->GetSelectedIndex());
	layout->previewValue046->SetEnabled(layout->GetAudioRenderingAvailable() && ReadIntegerChoice(layout->previewValue044, baseline.spectrum_input_format) == 1);
	layout->previewValue047->SetEnabled(layout->GetAudioRenderingAvailable() && ReadIntegerChoice(layout->previewValue045, baseline.spectrum_computation_mode) != 0);

	layout->SetAudioPlayBefore(layout->previewValue027->GetText());
	layout->SetAudioPlayAfter(layout->previewValue028->GetText());
	layout->SetAudioPlayBegin(layout->previewValue029->GetText());
	layout->SetAudioPlayEnd(layout->previewValue030->GetText());
	layout->SetDragTiming(layout->previewValue023->GetSelected());
	layout->SetVideoPosition(layout->previewValue040->GetSelected());
	layout->SetSubtitleSync(layout->previewValue051->GetSelected());
	layout->SetDragSensitivity(layout->previewValue031->GetText());
	layout->SetDragDeadZone(layout->previewValue032->GetText());
	layout->SetSnapDistance(layout->previewValue034->GetText());
	layout->SetVideoScroll(layout->previewValue053->GetSelectedIndex());
	layout->SetVideoCtrlScroll(layout->previewValue054->GetSelectedIndex());
	layout->SetVideoShiftScroll(layout->previewValue055->GetSelectedIndex());
	layout->SetDefaultZoom(layout->previewValue056->GetSelectedIndex());
	layout->SetAutosaveEnabled(layout->previewValue168->GetSelected());
	layout->SetAutosaveOnEveryChange(layout->previewValue171->GetSelected());
	layout->SetReloadExternalChanges(layout->previewValue174->GetSelected());
	layout->SetAutomationBasePath(layout->previewValue175->GetText());
	layout->SetAutomationIncludePath(layout->previewValue176->GetText());
	layout->SetAutomationAutoloadPath(layout->previewValue177->GetText());
	layout->SetAutomationTraceLevel(layout->previewValue178->GetSelectedIndex());
	layout->SetAutomationAutoreloadMode(layout->previewValue179->GetSelectedIndex());
	layout->SetDebugListenPort(layout->previewValue180->GetText());
	layout->SetDebugRequireToken(layout->previewValue181->GetSelected());
	layout->SetDebugToken(layout->previewValue182->GetText());
	layout->SetAutosaveInterval(layout->previewValue169->GetText());
	layout->SetAutosavePath(layout->previewValue170->GetText());
	layout->SetBackupEnabled(layout->previewValue172->GetSelected());
	layout->SetBackupPath(layout->previewValue173->GetText());
	layout->SetScreenshotPath(layout->previewValue058->GetText());
	layout->SetAudioOverlayFontFace(layout->previewValue048->GetText());
	layout->SetAudioOverlayFontSize(layout->previewValue049->GetText());
	layout->SetFontFace(layout->fontFace->GetText());
	layout->SetFontSize(layout->fontSize->GetText());
	layout->SetGridFontFace(layout->gridFontFace->GetText());
	layout->SetGridFontSize(layout->gridFontSize->GetText());
	layout->SetGridOverrideReplacement(layout->previewValue114->GetText());
	layout->SetGridFocusOnClick(layout->previewValue112->GetSelected());
	layout->SetGridFrameHighlight(layout->previewValue113->GetSelected());
	layout->SetTranslationSkipWhitespace(layout->previewValue117->GetSelected());
	layout->SetTimeEditOverwrite(layout->previewValue080->GetSelected());
	layout->SetLinkedFilePolicy(layout->previewValue004->GetSelectedIndex());
	layout->SetVideoOpenAudio(layout->previewValue052->GetSelected());
	layout->SetFindHistory(layout->findHistory->GetText());
	layout->SetMruLimit(layout->previewValue006->GetText());
	layout->SetUndoLevels(layout->previewValue005->GetText());
	layout->SetMarginSpinStep(layout->previewValue086->GetText());
	layout->SetFastJumpStep(layout->previewValue057->GetText());
	layout->SetScriptResolutionAuto(layout->previewValue059->GetSelected());
	layout->SetScriptResolutionWidth(layout->previewValue060->GetText());
	layout->SetScriptResolutionHeight(layout->previewValue061->GetText());
	layout->SetScriptResolutionMismatchIndex(layout->previewValue062->GetSelectedIndex());
	layout->SetSaveUiState(layout->previewValue002->GetSelected());
	layout->SetShowToolbar(layout->previewValue001->GetSelected());
	layout->SetToolbarIconSize(layout->previewValue003->GetText());
	layout->SetSpectrumCacheMemory(layout->previewValue193->GetText());

	layout->SetAudioProviderIndex(layout->previewValue189->GetSelectedIndex());
	layout->SetAudioPlayerIndex(layout->previewValue190->GetSelectedIndex());
	layout->SetVideoProviderIndex(layout->previewValue204->GetSelectedIndex());
	layout->SetAudioBufferLatency(layout->previewValue202->GetText());
	layout->SetAudioBufferLength(layout->previewValue203->GetText());
	layout->SetAudioCacheTypeIndex(layout->previewValue191->GetSelectedIndex());
	layout->SetAudioCachePath(layout->previewValue192->GetText());
	layout->SetFFMSAudioErrorIndex(layout->previewValue196->GetSelectedIndex());
	layout->SetFFMSAudioIndexAllTracks(layout->previewValue197->GetSelected());
	layout->SetFFMSAudioDownmix(layout->previewValue198->GetSelected());
	layout->SetLsmasAudioDownmix(layout->previewValue199->GetSelected());
	layout->SetVideoCacheMemory(layout->previewValue207->GetText());
	layout->SetFFMSLogIndex(layout->previewValue211->GetSelectedIndex());
	layout->SetFFMSVideoThreads(layout->previewValue212->GetText());
	layout->SetFFMSUnsafeSeeking(layout->previewValue213->GetSelected());
	layout->SetLsmasThreads(layout->previewValue214->GetText());
	layout->SetSceneChangeBackendIndex(layout->previewValue215->GetSelectedIndex());

	syncing = false;
	auto options = ReadForm();
	layout->SetFontSizeValid(layout->fontSize->GetValid());
	layout->SetGridFontSizeValid(layout->gridFontSize->GetValid());
	layout->SetValid(options.has_value());
#ifdef WITH_DISCORD_PRESENCE
	if (layout->GetDiscordAvailable() && layout->previewValue012->GetSelected() && !discord_presence::ParseApplicationId(Narrow(layout->previewValue013->GetText())))
		layout->validation->SetText(Tr("Enter a non-zero decimal Discord Application ID."));
	else
#endif
		layout->validation->SetText(Tr("Enter valid integers for toolbar icon size, font size, history, audio timing and playback lengths, character counters, markers, script resolution, cache memory and Live Debug port (0..65535); select a video action and zoom."));
	layout->SetChanged(options && (*options != baseline || hotkeys_changed));
}
void PreferencesDialog::Apply(bool close) {
	auto options = ReadForm();
	if (!open || !options)
		return;
	try {
		ApplyHotkeys();
		WritePreferencesOptions(*options);
		baseline = *options;
		Refresh();
		if (changed)
			changed();
		RefreshDiscordStatus();
		if (close)
			Close();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Preferences"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Preferences"), error.what());
	}
}
void PreferencesDialog::RefreshAudioColorSwatches() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	std::array swatches{layout->previewValue118, layout->previewValue119, layout->previewValue120, layout->previewValue121};
	for (std::size_t slot = 0; slot < swatches.size(); ++slot) {
		auto const& color = audio_colors[slot];
		swatches[slot]->SetSwatchColor(Color(color.r, color.g, color.b));
	}
}
void PreferencesDialog::PickAudioColor(std::size_t slot) {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	if (!open || !layout->GetAudioRenderingAvailable() || (color_picker && color_picker->IsOpen()))
		return;
	auto const generation = show_generation;
	color_picker = std::make_unique<ColorPickerDialog>(Tr("Select Color"), audio_colors[slot], [this, slot, generation, weak = activation.GetLifetime()](std::optional<agi::Color> color) {
		if (weak.expired())
			return;
		if (open && show_generation == generation && color) {
			audio_colors[slot] = *color;
			RefreshAudioColorSwatches();
			Refresh();
		}
	});
	color_picker->SetAlphaEnabled(false);
	color_picker->Show(*window);
}
void PreferencesDialog::PickAudioSecondsColor() {
	if (!open || (color_picker && color_picker->IsOpen()))
		return;
	auto const generation = show_generation;
	color_picker = std::make_unique<ColorPickerDialog>(Tr("Select Color"), audio_seconds_color, [this, generation, weak = activation.GetLifetime()](std::optional<agi::Color> color) {
		if (weak.expired())
			return;
		if (open && show_generation == generation && color) {
			audio_seconds_color = *color;
			auto *layout = static_cast<PreferencesWindow *>(window.get());
			layout->previewValue123->SetSwatchColor(Color(color->r, color->g, color->b));
			Refresh();
		}
	});
	color_picker->SetAlphaEnabled(false);
	color_picker->Show(*window);
}
void PreferencesDialog::RefreshGridColorSwatches() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	std::array swatches{layout->previewValue144, layout->previewValue145, layout->previewValue146, layout->previewValue147, layout->previewValue148, layout->previewValue149, layout->previewValue150, layout->previewValue151, layout->previewValue152, layout->previewValue153, layout->previewValue154, layout->previewValue155, layout->previewValue156};
	for (std::size_t slot = 0; slot < swatches.size(); ++slot) {
		auto const& color = grid_colors[slot];
		swatches[slot]->SetSwatchColor(Color(color.r, color.g, color.b));
	}
}
void PreferencesDialog::PickGridColor(std::size_t slot) {
	if (!open || (color_picker && color_picker->IsOpen()))
		return;
	auto const generation = show_generation;
	color_picker = std::make_unique<ColorPickerDialog>(Tr("Select Color"), grid_colors[slot], [this, slot, generation, weak = activation.GetLifetime()](std::optional<agi::Color> color) {
		if (weak.expired())
			return;
		if (open && show_generation == generation && color) {
			grid_colors[slot] = *color;
			RefreshGridColorSwatches();
			Refresh();
		}
	});
	color_picker->SetAlphaEnabled(false);
	color_picker->Show(*window);
}
void PreferencesDialog::PickFont(bool grid) {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto *face = grid ? layout->gridFontFace : layout->fontFace;
	auto *spinner = grid ? layout->gridFontSize : layout->fontSize;
	auto size = spinner->GetParsedValue();
	if (!open || !spinner->GetValid())
		return;
	auto seed_face = Narrow(face->GetText());
	if (grid && seed_face.empty())
		seed_face = "Tahoma";
	font_picker = std::make_unique<FontPickerDialog>(std::move(seed_face), static_cast<int>(size.Value()), [this, grid, weak = activation.GetLifetime()](auto result) {
		if (weak.expired() || !open || !result)
			return;
		auto *layout = static_cast<PreferencesWindow *>(window.get());
		auto *face = grid ? layout->gridFontFace : layout->fontFace;
		auto *spinner = grid ? layout->gridFontSize : layout->fontSize;
		face->SetText(Wide(result->first));
		spinner->SetText(itow(result->second));
	});
	font_picker->Show(*window);
}
void PreferencesDialog::PickDirectory(GuiSinglelineTextBox& text, std::string const& title) {
	if (!open)
		return;
	auto weak = activation.GetLifetime();
	auto picker = files;
	auto feedback = notifications;
	auto generation = show_generation;
	try {
		auto selected = picker->RequestSelectDirectory({.title = title, .default_path = Narrow(text.GetText())});
		if (!weak.expired() && open && show_generation == generation && !selected.empty())
			text.SetText(Wide(agi::fs::PathToString(selected)));
	}
	catch (agi::Exception const& error) {
		if (!weak.expired() && open && show_generation == generation)
			feedback->ShowError(_("Preferences"), error.GetMessage());
	}
	catch (std::exception const& error) {
		if (!weak.expired() && open && show_generation == generation)
			feedback->ShowError(_("Preferences"), error.what());
	}
}
void PreferencesDialog::RestoreDefaults() {
	if (!open)
		return;
	try {
		if (interactions->Request({.title = _("Restore defaults?"), .message = _("Restore the default values for all editable settings? Read-only settings will not be changed."), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Question}) != agi::InteractionResult::Yes)
			return;
		if (hotkeys) {
			auto defaults = EditorHotkeyDefaults();
			agi::hotkey::Hotkey compiled({}, std::pair{defaults.data(), defaults.size()});
			hotkeys->SetHotkeyMap(compiled.GetHotkeyMap());
		}
		ResetPreferencesOptions();
		if (changed)
			changed();
		reopen = true;
		Close();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Preferences"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Preferences"), error.what());
	}
}
void PreferencesDialog::SetDiscordStatusProvider(std::function<std::string()> provider) {
	discord_status_provider = std::move(provider);
	if (open)
		RefreshDiscordStatus();
}
void PreferencesDialog::RefreshDiscordStatus() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	layout->SetDiscordStatus(layout->GetDiscordAvailable() && discord_status_provider ? Wide(discord_status_provider()) : Tr("Unavailable"));
}
void PreferencesDialog::StartDiscordStatusTimer() {
	if (!discord_status_timer) {
		if (auto timers = GetUiTimerHost())
			discord_status_timer = timers->CreateTimer([this, weak = activation.GetLifetime()] {
				if (!weak.expired() && open)
					RefreshDiscordStatus();
			});
	}
	if (discord_status_timer)
		discord_status_timer->StartRepeating(1000);
}
void PreferencesDialog::StopDiscordStatusTimer() {
	if (discord_status_timer)
		discord_status_timer->Stop();
}
void PreferencesDialog::Close() {
	StopDiscordStatusTimer();
	color_picker.reset();
	if (open)
		window->Close();
}
void PreferencesDialog::Show(GuiWindow& owner) {
	if (open)
		return;
	Load();
	this->owner = &owner;
	++show_generation;
	open = true;
	RefreshDiscordStatus();
	StartDiscordStatusTimer();
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this, weak = activation.GetLifetime()] {
		if (weak.expired())
			return;
		open = false;
		StopDiscordStatusTimer();
		if (reopen)
			agi::ui::MainAsyncIfAlive(weak, [this] { reopen = false; Show(*this->owner); });
	});
}
}
