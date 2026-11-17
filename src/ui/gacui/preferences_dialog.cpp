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
#include "include/aegisub/subtitles_provider.h"
#include "video_provider_manager.h"
#include "video_property_update.h"
#include "include/aegisub/toolbar.h"
#include "ass_style_storage.h"
#include "preferences_placeholders.h"
#include "theme_palette.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <exception>
#include <initializer_list>
#include <string_view>
#include <map>
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <vector>
#include <utility>
namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class PreferencesWindow final : public generated::PreferencesWindow {
	Ptr<vl::EventHandler> draft_changed_handler;

	public:
	GuiNotifyEvent DraftEdited;

	PreferencesWindow() : DraftEdited(GetBoundsComposition()) {
		draft_changed_handler = DraftChanged.Add([this] {
			GuiEventArgs args(GetBoundsComposition());
			DraftEdited.Execute(args);
		});
	}
	~PreferencesWindow() override {
		CHECK_ERROR(DraftChanged.Remove(draft_changed_handler), L"Preferences draft event was detached unexpectedly.");
	}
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
	EXPOSE(restoreEditorColors)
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
	EXPOSE(showToolbar)
	EXPOSE(saveUiState)
	EXPOSE(toolbarIconSize)
	EXPOSE(linkedFilePolicy)
	EXPOSE(undoLevels)
	EXPOSE(mruLimit)
	EXPOSE(defaultStyleNewFiles)
	EXPOSE(defaultStyleMicroDvd)
	EXPOSE(defaultStyleSrt)
	EXPOSE(defaultStyleTtxt)
	EXPOSE(defaultStylePlainText)
	EXPOSE(discordEnabled)
	EXPOSE(discordApplicationId)
	EXPOSE(discordApplicationName)
	EXPOSE(discordLargeImageKey)
	EXPOSE(previewValue016)
	EXPOSE(audioSkiaEnabled)
	EXPOSE(wheelZoom)
	EXPOSE(audioLockScrollOnCursor)
	EXPOSE(snapMarkers)
	EXPOSE(audioFocus)
	EXPOSE(audioWhenVideoStepping)
	EXPOSE(dragTiming)
	EXPOSE(audioDefaultDuration)
	EXPOSE(audioLeadIn)
	EXPOSE(audioLeadOut)
	EXPOSE(audioPlayBefore)
	EXPOSE(audioPlayAfter)
	EXPOSE(audioPlayBegin)
	EXPOSE(audioPlayEnd)
	EXPOSE(dragSensitivitySpinner)
	EXPOSE(dragDeadZoneSpinner)
	EXPOSE(audioLineBoundariesThickness)
	EXPOSE(snapDistanceSpinner)
	EXPOSE(audioInactiveLinesDisplayMode)
	EXPOSE(audioInactiveComments)
	EXPOSE(audioDialogueKeyframes)
	EXPOSE(previewValue038)
	EXPOSE(audioCursorTime)
	EXPOSE(videoPosition)
	EXPOSE(audioSeconds)
	EXPOSE(audioWaveformStyle)
	EXPOSE(spectrumQuality)
	EXPOSE(spectrumInputFormat)
	EXPOSE(spectrumComputationMode)
	EXPOSE(spectrumMonoMixMode)
	EXPOSE(spectrumFreqCurve)
	EXPOSE(audioOverlayFontFace)
	EXPOSE(audioOverlayFontSize)
	EXPOSE(videoSliderKeyframes)
	EXPOSE(subtitleSync)
	EXPOSE(videoOpenAudio)
	EXPOSE(videoWheelAction)
	EXPOSE(videoCtrlScroll)
	EXPOSE(videoShiftScroll)
	EXPOSE(defaultZoom)
	EXPOSE(fastJumpStepSpinner)
	EXPOSE(screenshotPath)
	EXPOSE(scriptResolutionAuto)
	EXPOSE(scriptResolutionWidthSpinner)
	EXPOSE(scriptResolutionHeightSpinner)
	EXPOSE(scriptResolutionMismatch)
	EXPOSE(previewValue064)
	EXPOSE(previewValue065)
	EXPOSE(previewValue066)
	EXPOSE(visualPerspectiveBestFit)
	EXPOSE(previewValue067)
	EXPOSE(previewValue068)
	EXPOSE(previewValue069)
	EXPOSE(previewValue070)
	EXPOSE(previewValue071)
	EXPOSE(previewValue072)
	EXPOSE(previewValue073)
	EXPOSE(previewValue074)
	EXPOSE(previewValue075)
	EXPOSE(visualShearStepSpinner)
	EXPOSE(visualShearLargeStepSpinner)
	EXPOSE(previewValue076)
	EXPOSE(previewValue077)
	EXPOSE(previewValue078)
	EXPOSE(callTips)
	EXPOSE(colorSwatchesClickToEdit)
	EXPOSE(timeEditOverwrite)
	EXPOSE(previewValue081)
	EXPOSE(previewValue082)
	EXPOSE(previewValue083)
	EXPOSE(previewValue084)
	EXPOSE(previewValue085)
	EXPOSE(marginSpinStep)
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
	EXPOSE(characterLimit)
	EXPOSE(cpsWarningThreshold)
	EXPOSE(cpsErrorThreshold)
	EXPOSE(showDecimalCps)
	EXPOSE(previewValue110)
	EXPOSE(previewValue111)
	EXPOSE(gridFocusOnClick)
	EXPOSE(gridFrameHighlight)
	EXPOSE(gridOverrideReplacement)
	EXPOSE(translationSkipWhitespace)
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
	EXPOSE(drawingEndpointUnderline)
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
	EXPOSE(audioSpectrumScheme)
	EXPOSE(audioWaveformScheme)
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
	EXPOSE(commandButtonsEnabled)
	EXPOSE(previewValue166)
	EXPOSE(previewValue167)
	EXPOSE(autosaveEnabled)
	EXPOSE(autosaveIntervalSpinner)
	EXPOSE(autosavePath)
	EXPOSE(autosaveOnEveryChange)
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
	EXPOSE(backupEnabled)
	EXPOSE(backupPath)
	EXPOSE(reloadExternalChanges)
	EXPOSE(automationBasePath)
	EXPOSE(automationIncludePath)
	EXPOSE(automationAutoloadPath)
	EXPOSE(automationTraceLevel)
	EXPOSE(automationAutoreloadMode)
	EXPOSE(debugListenPortSpinner)
	EXPOSE(debugRequireToken)
	EXPOSE(debugToken)
	EXPOSE(previewValue183)
	EXPOSE(previewValue184)
	EXPOSE(previewValue185)
	EXPOSE(previewValue186)
	EXPOSE(previewValue187)
	EXPOSE(previewValue188)
	EXPOSE(audioProvider)
	EXPOSE(audioPlayer)
	EXPOSE(audioCacheType)
	EXPOSE(audioCachePath)
	EXPOSE(spectrumCacheMemorySpinner)
	EXPOSE(previewValue194)
	EXPOSE(previewValue195)
	EXPOSE(ffmsAudioErrorHandling)
	EXPOSE(ffmsAudioIndexAllTracks)
	EXPOSE(ffmsAudioDownmix)
	EXPOSE(lsmasAudioDownmix)
	EXPOSE(previewValue200)
	EXPOSE(previewValue201)
	EXPOSE(audioBufferLatency)
	EXPOSE(audioBufferLength)
	EXPOSE(videoProvider)
	EXPOSE(previewValue205)
	EXPOSE(subtitleProvider)
	EXPOSE(secondarySubtitleProvider)
	EXPOSE(videoCacheMemory)
	EXPOSE(previewValue208)
	EXPOSE(previewValue209)
	EXPOSE(previewValue210)
	EXPOSE(ffmsLogLevel)
	EXPOSE(ffmsVideoThreads)
	EXPOSE(ffmsUnsafeSeeking)
	EXPOSE(lsmasThreads)
	EXPOSE(sceneChangeBackend)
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
std::int64_t ReadIntegerChoice(GuiComboBoxListControl *control, vint selected, std::int64_t stored) {
	auto *items = static_cast<GuiTextList *>(control->GetContainedListControl());
	return selected >= 0 && selected < items->GetItems().Count() ? selected : stored;
}
std::int64_t ReadScriptResolutionMismatch(vint selected, std::int64_t stored) {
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
std::string ReadProviderChoice(vint selected, std::vector<std::pair<std::string, std::string>> const& choices, std::string const& stored) {
	return selected >= 0 && static_cast<std::size_t>(selected) < choices.size() ? choices[selected].second : stored;
}
}
PreferencesDialog::PreferencesDialog(std::function<void()> changed, std::shared_ptr<agi::hotkey::Hotkey> hotkeys, std::map<std::string, std::string> commands) : hotkeys(std::move(hotkeys)), hotkey_commands(std::move(commands)), changed(std::move(changed)) {
	window = std::make_unique<PreferencesWindow>();
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	BindLocalization(*layout);
	LocalizePageNavigation(*layout->pages);
	connections.Listen(layout->DraftEdited, [this](auto *, auto&) { Refresh(); });
	ConfigureNumericSpinner(*layout->toolbarIconSize);
	ConfigureNumericSpinner(*layout->videoCacheMemory);
	ConfigureNumericSpinner(*layout->ffmsVideoThreads);
	ConfigureNumericSpinner(*layout->lsmasThreads);
	ConfigureNumericSpinner(*layout->audioBufferLatency);
	ConfigureNumericSpinner(*layout->audioBufferLength);
	ConfigureNumericSpinner(*layout->audioOverlayFontSize);
	ConfigureNumericSpinner(*layout->fontSize);
	ConfigureNumericSpinner(*layout->gridFontSize);
	ConfigureNumericSpinner(*layout->findHistory);
	ConfigureNumericSpinner(*layout->characterLimit);
	ConfigureNumericSpinner(*layout->cpsWarningThreshold);
	ConfigureNumericSpinner(*layout->cpsErrorThreshold);
	ConfigureNumericSpinner(*layout->mruLimit);
	ConfigureNumericSpinner(*layout->undoLevels);
	ConfigureNumericSpinner(*layout->previewValue085);
	ConfigureNumericSpinner(*layout->marginSpinStep);
	ConfigureNumericSpinner(*layout->fastJumpStepSpinner);
	ConfigureNumericSpinner(*layout->previewValue065);
	ConfigureNumericSpinner(*layout->previewValue163);
	for (auto *spinner : {layout->previewValue068, layout->previewValue069, layout->previewValue076, layout->previewValue077,
						  layout->previewValue070, layout->previewValue071, layout->previewValue072,
						  layout->previewValue073, layout->previewValue074, layout->previewValue075,
						  layout->visualShearStepSpinner, layout->visualShearLargeStepSpinner})
		ConfigureNumericSpinner(*spinner);
	ConfigureNumericSpinner(*layout->scriptResolutionWidthSpinner);
	ConfigureNumericSpinner(*layout->scriptResolutionHeightSpinner);
	ConfigureNumericSpinner(*layout->spectrumCacheMemorySpinner);
	ConfigureNumericSpinner(*layout->autosaveIntervalSpinner);
	ConfigureNumericSpinner(*layout->dragSensitivitySpinner);
	ConfigureNumericSpinner(*layout->dragDeadZoneSpinner);
	ConfigureNumericSpinner(*layout->audioLineBoundariesThickness);
	ConfigureNumericSpinner(*layout->snapDistanceSpinner);
	ConfigureNumericSpinner(*layout->audioDefaultDuration);
	ConfigureNumericSpinner(*layout->audioLeadIn);
	ConfigureNumericSpinner(*layout->audioLeadOut);
	ConfigureNumericSpinner(*layout->audioPlayBefore);
	ConfigureNumericSpinner(*layout->audioPlayAfter);
	ConfigureNumericSpinner(*layout->audioPlayBegin);
	ConfigureNumericSpinner(*layout->audioPlayEnd);
	ConfigureNumericSpinner(*layout->debugListenPortSpinner);

	notifications = CreateNotificationSink(*layout, activation.GetLifetime());
	interactions = CreateInteractionSink(*layout, activation.GetLifetime());
	files = CreateFileDialogService(*layout, activation.GetLifetime());
	std::array grid_swatches{layout->previewValue144, layout->previewValue145, layout->previewValue146, layout->previewValue147, layout->previewValue148, layout->previewValue149, layout->previewValue150, layout->previewValue151, layout->previewValue152, layout->previewValue153, layout->previewValue154, layout->previewValue155, layout->previewValue156};
	for (std::size_t slot = 0; slot < grid_swatches.size(); ++slot)
		connections.Listen(grid_swatches[slot]->GetButton()->Clicked, [this, slot](auto *, auto&) { PickGridColor(slot); });
	std::array visual_swatches{layout->previewValue157, layout->previewValue158, layout->previewValue159, layout->previewValue160, layout->previewValue161, layout->previewValue162};
	for (std::size_t slot = 0; slot < visual_swatches.size(); ++slot)
		connections.Listen(visual_swatches[slot]->GetButton()->Clicked, [this, slot](auto *, auto&) { PickVisualColor(slot); });
	std::array swatches{layout->previewValue118, layout->previewValue119, layout->previewValue120, layout->previewValue121};
	for (std::size_t slot = 0; slot < swatches.size(); ++slot)
		connections.Listen(swatches[slot]->GetButton()->Clicked, [this, slot](auto *, auto&) { PickAudioColor(slot); });
	connections.Listen(layout->previewValue123->GetButton()->Clicked, [this](auto *, auto&) { PickAudioSecondsColor(); });
	connections.Listen(layout->chooseAudioCachePath->Clicked, [this, layout](auto *, auto&) { PickDirectory(*layout->audioCachePath, _("Select audio cache folder")); });
	connections.Listen(layout->chooseBackupPath->Clicked, [this, layout](auto *, auto&) {
		if (layout->backupEnabled->GetSelected())
			PickDirectory(*layout->backupPath, _("Select automatic backup folder"));
	});
	connections.Listen(layout->chooseAutosavePath->Clicked, [this, layout](auto *, auto&) {
		if (layout->autosaveEnabled->GetSelected())
			PickDirectory(*layout->autosavePath, _("Select automatic save folder"));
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
	connections.Listen(layout->restoreEditorColors->Clicked, [this](auto *, auto&) { RestoreEditorThemeColors(); });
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
			{"audioSkiaEnabled", layout->audioSkiaEnabled},
			{"audioDefaultDuration", layout->audioDefaultDuration->GetTextEditor()},
			{"audioDefaultDurationUp", layout->audioDefaultDuration->GetIncreaseButton()},
			{"audioDefaultDurationDown", layout->audioDefaultDuration->GetDecreaseButton()},
			{"audioLeadIn", layout->audioLeadIn->GetTextEditor()},
			{"audioLeadInUp", layout->audioLeadIn->GetIncreaseButton()},
			{"audioLeadInDown", layout->audioLeadIn->GetDecreaseButton()},
			{"audioLeadOut", layout->audioLeadOut->GetTextEditor()},
			{"audioLeadOutUp", layout->audioLeadOut->GetIncreaseButton()},
			{"audioLeadOutDown", layout->audioLeadOut->GetDecreaseButton()},
			{"audioDialogueKeyframes", layout->audioDialogueKeyframes},
			{"videoSliderKeyframes", layout->videoSliderKeyframes},
			{"audioWaveformStyle", layout->audioWaveformStyle},
			{"spectrumQuality", layout->spectrumQuality},
			{"spectrumInputFormat", layout->spectrumInputFormat},
			{"spectrumComputationMode", layout->spectrumComputationMode},
			{"spectrumMonoMixMode", layout->spectrumMonoMixMode},
			{"spectrumFreqCurve", layout->spectrumFreqCurve},
			{"discordEnabled", layout->discordEnabled},
			{"discordApplicationId", layout->discordApplicationId},
			{"discordApplicationName", layout->discordApplicationName},
			{"discordLargeImageKey", layout->discordLargeImageKey},
			{"discordStatus", layout->previewValue016},
			{"audioCacheType", layout->audioCacheType},
			{"audioCachePath", layout->audioCachePath},
			{"ffmsAudioErrorHandling", layout->ffmsAudioErrorHandling},
			{"ffmsAudioIndexAllTracks", layout->ffmsAudioIndexAllTracks},
			{"ffmsAudioDownmix", layout->ffmsAudioDownmix},
			{"lsmasAudioDownmix", layout->lsmasAudioDownmix},
			{"videoCacheMemory", layout->videoCacheMemory->GetTextEditor()},
			{"videoCacheMemoryUp", layout->videoCacheMemory->GetIncreaseButton()},
			{"videoCacheMemoryDown", layout->videoCacheMemory->GetDecreaseButton()},
			{"ffmsLogLevel", layout->ffmsLogLevel},
			{"ffmsVideoThreads", layout->ffmsVideoThreads->GetTextEditor()},
			{"ffmsVideoThreadsUp", layout->ffmsVideoThreads->GetIncreaseButton()},
			{"ffmsVideoThreadsDown", layout->ffmsVideoThreads->GetDecreaseButton()},
			{"ffmsUnsafeSeeking", layout->ffmsUnsafeSeeking},
			{"lsmasThreads", layout->lsmasThreads->GetTextEditor()},
			{"lsmasThreadsUp", layout->lsmasThreads->GetIncreaseButton()},
			{"lsmasThreadsDown", layout->lsmasThreads->GetDecreaseButton()},
			{"sceneChangeBackend", layout->sceneChangeBackend},
			{"chooseAudioCachePath", layout->chooseAudioCachePath},
			{"audioProvider", layout->audioProvider},
			{"audioPlayer", layout->audioPlayer},
			{"videoProvider", layout->videoProvider},
			{"videoRenderer", layout->previewValue205},
			{"subtitleProvider", layout->subtitleProvider},
			{"secondarySubtitleProvider", layout->secondarySubtitleProvider},
			{"audioBufferLatency", layout->audioBufferLatency->GetTextEditor()},
			{"audioBufferLength", layout->audioBufferLength->GetTextEditor()},
			{"audioBufferLatencyUp", layout->audioBufferLatency->GetIncreaseButton()},
			{"audioBufferLatencyDown", layout->audioBufferLatency->GetDecreaseButton()},
			{"audioBufferLengthUp", layout->audioBufferLength->GetIncreaseButton()},
			{"audioBufferLengthDown", layout->audioBufferLength->GetDecreaseButton()},
			{"audioLockScrollOnCursor", layout->audioLockScrollOnCursor},
			{"audioLineBoundariesThickness", layout->audioLineBoundariesThickness->GetTextEditor()},
			{"audioLineBoundariesThicknessUp", layout->audioLineBoundariesThickness->GetIncreaseButton()},
			{"audioLineBoundariesThicknessDown", layout->audioLineBoundariesThickness->GetDecreaseButton()},
			{"audioInactiveLinesDisplayMode", layout->audioInactiveLinesDisplayMode},
			{"audioInactiveComments", layout->audioInactiveComments},
			{"audioCursorTime", layout->audioCursorTime},
			{"audioWhenVideoStepping", layout->audioWhenVideoStepping},
			{"audioPlayBefore", layout->audioPlayBefore->GetTextEditor()},
			{"audioPlayBeforeUp", layout->audioPlayBefore->GetIncreaseButton()},
			{"audioPlayBeforeDown", layout->audioPlayBefore->GetDecreaseButton()},
			{"audioPlayAfter", layout->audioPlayAfter->GetTextEditor()},
			{"audioPlayAfterUp", layout->audioPlayAfter->GetIncreaseButton()},
			{"audioPlayAfterDown", layout->audioPlayAfter->GetDecreaseButton()},
			{"audioPlayBegin", layout->audioPlayBegin->GetTextEditor()},
			{"audioPlayBeginUp", layout->audioPlayBegin->GetIncreaseButton()},
			{"audioPlayBeginDown", layout->audioPlayBegin->GetDecreaseButton()},
			{"audioPlayEnd", layout->audioPlayEnd->GetTextEditor()},
			{"audioPlayEndUp", layout->audioPlayEnd->GetIncreaseButton()},
			{"audioPlayEndDown", layout->audioPlayEnd->GetDecreaseButton()},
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
			{"commandButtonsEnabled", layout->commandButtonsEnabled},
			{"hotkeySearch", layout->previewValue166},
			{"hotkeyCapture", layout->previewValue167},
			{"hotkeyList", layout->hotkeyList},
			{"hotkeyNew", layout->hotkeyNew},
			{"hotkeyEdit", layout->hotkeyEdit},
			{"hotkeyDelete", layout->hotkeyDelete},
			{"hotkeyCommand", layout->hotkeyCommand},
			{"hotkeyCommandChoice", layout->hotkeyCommandChoice},
			{"autosaveEnabled", layout->autosaveEnabled},
			{"autosaveOnEveryChange", layout->autosaveOnEveryChange},
			{"reloadExternalChanges", layout->reloadExternalChanges},
			{"previewLabel174", layout->previewLabel174},
			{"previewLabel171", layout->previewLabel171},
			{"autosaveInterval", layout->autosaveIntervalSpinner->GetTextEditor()},
			{"autosaveUp", layout->autosaveIntervalSpinner->GetIncreaseButton()},
			{"autosaveDown", layout->autosaveIntervalSpinner->GetDecreaseButton()},
			{"autosavePath", layout->autosavePath},
			{"chooseAutosavePath", layout->chooseAutosavePath},
			{"previewLabel168", layout->previewLabel168},
			{"previewLabel169", layout->previewLabel169},
			{"previewLabel170", layout->previewLabel170},
			{"backupEnabled", layout->backupEnabled},
			{"backupPath", layout->backupPath},
			{"chooseBackupPath", layout->chooseBackupPath},
			{"previewLabel172", layout->previewLabel172},
			{"previewLabel173", layout->previewLabel173},
			{"spectrumCacheMemory", layout->spectrumCacheMemorySpinner->GetTextEditor()},
			{"spectrumCacheUp", layout->spectrumCacheMemorySpinner->GetIncreaseButton()},
			{"spectrumCacheDown", layout->spectrumCacheMemorySpinner->GetDecreaseButton()},
			{"pages", layout->pages},
			{"previewValue000", layout->previewValue000},
			{"showToolbar", layout->showToolbar},
			{"saveUiState", layout->saveUiState},
			{"toolbarIconSize", layout->toolbarIconSize->GetTextEditor()},
			{"toolbarIconSizeUp", layout->toolbarIconSize->GetIncreaseButton()},
			{"toolbarIconSizeDown", layout->toolbarIconSize->GetDecreaseButton()},
			{"linkedFilePolicy", layout->linkedFilePolicy},
			{"undoLevels", layout->undoLevels->GetTextEditor()},
			{"undoLevelsUp", layout->undoLevels->GetIncreaseButton()},
			{"undoLevelsDown", layout->undoLevels->GetDecreaseButton()},
			{"mruLimit", layout->mruLimit->GetTextEditor()},
			{"mruLimitLabel", layout->previewLabel006},
			{"mruLimitUp", layout->mruLimit->GetIncreaseButton()},
			{"mruLimitDown", layout->mruLimit->GetDecreaseButton()},
			{"defaultStyleNewFiles", layout->defaultStyleNewFiles},
			{"defaultStyleMicroDvd", layout->defaultStyleMicroDvd},
			{"defaultStyleSrt", layout->defaultStyleSrt},
			{"defaultStyleTtxt", layout->defaultStyleTtxt},
			{"defaultStylePlainText", layout->defaultStylePlainText},
			{"previewValue016", layout->previewValue016},
			{"wheelZoom", layout->wheelZoom},
			{"snapMarkers", layout->snapMarkers},
			{"audioFocus", layout->audioFocus},
			{"dragTiming", layout->dragTiming},
			{"dragSensitivitySpinner", layout->dragSensitivitySpinner},
			{"dragDeadZoneSpinner", layout->dragDeadZoneSpinner},
			{"snapDistanceSpinner", layout->snapDistanceSpinner},
			{"previewValue038", layout->previewValue038},
			{"videoPosition", layout->videoPosition},
			{"audioSeconds", layout->audioSeconds},
			{"audio_seconds", layout->audioSeconds},
			{"audioOverlayFontFace", layout->audioOverlayFontFace},
			{"audioOverlayFontSize", layout->audioOverlayFontSize->GetTextEditor()},
			{"subtitleSync", layout->subtitleSync},
			{"videoOpenAudio", layout->videoOpenAudio},
			{"videoWheelAction", layout->videoWheelAction},
			{"videoCtrlScroll", layout->videoCtrlScroll},
			{"videoShiftScroll", layout->videoShiftScroll},
			{"defaultZoom", layout->defaultZoom},
			{"fastJumpStepSpinner", layout->fastJumpStepSpinner},
			{"screenshotPath", layout->screenshotPath},
			{"scriptResolutionAuto", layout->scriptResolutionAuto},
			{"scriptResolutionWidthSpinner", layout->scriptResolutionWidthSpinner},
			{"scriptResolutionHeightSpinner", layout->scriptResolutionHeightSpinner},
			{"scriptResolutionMismatch", layout->scriptResolutionMismatch},
			{"previewValue064", layout->previewValue064},
			{"previewValue065", layout->previewValue065},
			{"previewValue066", layout->previewValue066},
			{"visualPerspectiveBestFit", layout->visualPerspectiveBestFit},
			{"previewValue067", layout->previewValue067},
			{"previewValue068", layout->previewValue068},
			{"previewValue069", layout->previewValue069},
			{"previewValue070", layout->previewValue070},
			{"previewValue071", layout->previewValue071},
			{"previewValue072", layout->previewValue072},
			{"previewValue073", layout->previewValue073},
			{"previewValue074", layout->previewValue074},
			{"previewValue075", layout->previewValue075},
			{"visualShearStepSpinner", layout->visualShearStepSpinner},
			{"visualShearLargeStepSpinner", layout->visualShearLargeStepSpinner},
			{"previewValue076", layout->previewValue076},
			{"previewValue077", layout->previewValue077},
			{"previewValue078", layout->previewValue078},
			{"callTips", layout->callTips},
			{"colorSwatchesClickToEdit", layout->colorSwatchesClickToEdit},
			{"timeEditOverwrite", layout->timeEditOverwrite},
			{"previewValue081", layout->previewValue081},
			{"previewValue082", layout->previewValue082},
			{"previewValue083", layout->previewValue083},
			{"previewValue084", layout->previewValue084},
			{"dictionaryPath", layout->previewValue084},
			{"previewValue085", layout->previewValue085},
			{"editorPreferredHeightSpinner", layout->previewValue085},
			{"editorPreferredHeight", layout->previewValue085->GetTextEditor()},
			{"editorPreferredHeightUp", layout->previewValue085->GetIncreaseButton()},
			{"editorPreferredHeightDown", layout->previewValue085->GetDecreaseButton()},
			{"marginSpinStep", layout->marginSpinStep->GetTextEditor()},
			{"fastJumpStep", layout->fastJumpStepSpinner->GetTextEditor()},
			{"fastJumpUp", layout->fastJumpStepSpinner->GetIncreaseButton()},
			{"fastJumpDown", layout->fastJumpStepSpinner->GetDecreaseButton()},
			{"visualCoordinateFontSize", layout->previewValue065->GetTextEditor()},
			{"visualCoordinateFontSizeUp", layout->previewValue065->GetIncreaseButton()},
			{"visualCoordinateFontSizeDown", layout->previewValue065->GetDecreaseButton()},
			{"visualRotateStep", layout->previewValue070->GetTextEditor()},
			{"visualRotateLargeStep", layout->previewValue071->GetTextEditor()},
			{"visualScaleStep", layout->previewValue072->GetTextEditor()},
			{"visualScaleLargeStep", layout->previewValue073->GetTextEditor()},
			{"visualOriginStep", layout->previewValue074->GetTextEditor()},
			{"visualOriginLargeStep", layout->previewValue075->GetTextEditor()},
			{"visualShearStep", layout->visualShearStepSpinner->GetTextEditor()},
			{"visualShearLargeStep", layout->visualShearLargeStepSpinner->GetTextEditor()},
			{"visualPerspectiveDecimalPlaces", layout->previewValue068->GetTextEditor()},
			{"visualPerspectiveShapeTolerance", layout->previewValue069->GetTextEditor()},
			{"visualPerspectiveStep", layout->previewValue076->GetTextEditor()},
			{"visualPerspectiveLargeStep", layout->previewValue077->GetTextEditor()},
			{"scriptResolutionWidth", layout->scriptResolutionWidthSpinner->GetTextEditor()},
			{"scriptResolutionWidthUp", layout->scriptResolutionWidthSpinner->GetIncreaseButton()},
			{"scriptResolutionWidthDown", layout->scriptResolutionWidthSpinner->GetDecreaseButton()},
			{"scriptResolutionHeight", layout->scriptResolutionHeightSpinner->GetTextEditor()},
			{"scriptResolutionHeightUp", layout->scriptResolutionHeightSpinner->GetIncreaseButton()},
			{"scriptResolutionHeightDown", layout->scriptResolutionHeightSpinner->GetDecreaseButton()},
			{"marginSpinStepUp", layout->marginSpinStep->GetIncreaseButton()},
			{"marginSpinStepDown", layout->marginSpinStep->GetDecreaseButton()},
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
			{"characterLimit", layout->characterLimit->GetTextEditor()},
			{"characterLimitUp", layout->characterLimit->GetIncreaseButton()},
			{"characterLimitDown", layout->characterLimit->GetDecreaseButton()},
			{"cpsWarningThreshold", layout->cpsWarningThreshold->GetTextEditor()},
			{"cpsWarningThresholdUp", layout->cpsWarningThreshold->GetIncreaseButton()},
			{"cpsWarningThresholdDown", layout->cpsWarningThreshold->GetDecreaseButton()},
			{"cpsErrorThreshold", layout->cpsErrorThreshold->GetTextEditor()},
			{"cpsErrorThresholdUp", layout->cpsErrorThreshold->GetIncreaseButton()},
			{"cpsErrorThresholdDown", layout->cpsErrorThreshold->GetDecreaseButton()},
			{"showDecimalCps", layout->showDecimalCps},
			{"previewValue110", layout->previewValue110},
			{"previewValue111", layout->previewValue111},
			{"gridFocusOnClick", layout->gridFocusOnClick},
			{"gridFrameHighlight", layout->gridFrameHighlight},
			{"gridOverrideReplacement", layout->gridOverrideReplacement},
			{"translationSkipWhitespace", layout->translationSkipWhitespace},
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
			{"drawingEndpointUnderline", layout->drawingEndpointUnderline},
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
			{"audioSpectrumScheme", layout->audioSpectrumScheme},
			{"audioWaveformScheme", layout->audioWaveformScheme},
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
			{"previewValue157", layout->previewValue157->GetButton()},
			{"previewValue158", layout->previewValue158->GetButton()},
			{"previewValue159", layout->previewValue159->GetButton()},
			{"previewValue160", layout->previewValue160->GetButton()},
			{"previewValue161", layout->previewValue161->GetButton()},
			{"previewValue162", layout->previewValue162->GetButton()},
			{"previewValue163", layout->previewValue163},
			{"previewValue166", layout->previewValue166},
			{"previewValue167", layout->previewValue167},
			{"autosaveIntervalSpinner", layout->autosaveIntervalSpinner},
			{"automationBasePath", layout->automationBasePath},
			{"automationIncludePath", layout->automationIncludePath},
			{"automationAutoloadPath", layout->automationAutoloadPath},
			{"automationTraceLevel", layout->automationTraceLevel},
			{"automationAutoreloadMode", layout->automationAutoreloadMode},
			{"debugListenPortSpinner", layout->debugListenPortSpinner},
			{"debugRequireToken", layout->debugRequireToken},
			{"debugToken", layout->debugToken},
			{"previewValue183", layout->previewValue183},
			{"previewValue184", layout->previewValue184},
			{"previewValue185", layout->previewValue185},
			{"previewValue186", layout->previewValue186},
			{"previewValue187", layout->previewValue187},
			{"previewValue188", layout->previewValue188},
			{"spectrumCacheMemorySpinner", layout->spectrumCacheMemorySpinner},
			{"previewValue194", layout->previewValue194},
			{"previewValue195", layout->previewValue195},
			{"previewValue200", layout->previewValue200},
			{"previewValue201", layout->previewValue201},
			{"previewValue205", layout->previewValue205},
			{"previewValue206", layout->subtitleProvider},
			{"previewValue208", layout->previewValue208},
			{"previewValue209", layout->previewValue209},
			{"previewValue210", layout->previewValue210},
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
			{"restoreEditorColors", layout->restoreEditorColors},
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
bool PreferencesDialog::CaptureInteger(PreferencesDraft& state, DraftPage page, DraftField field, generated::NumericSpinner& spinner, WString const& raw, WString caption, std::int64_t& value) const {
	auto valid = spinner.GetValid();
	auto parsed = spinner.GetParsedValue();
	if (!valid) {
		state.issues.push_back({.field = field, .page = page, .reason = DraftReason::Integer, .raw = raw, .caption = std::move(caption)});
		return false;
	}
	value = static_cast<std::int64_t>(parsed.Value());
	return true;
}
PreferencesDialog::PreferencesDraft PreferencesDialog::CaptureDraft() const {
	PreferencesDraft state{.options = baseline};
	CaptureGeneralDraft(state);
	CaptureDefaultStylesDraft(state);
	CaptureDiscordDraft(state);
	CaptureAudioDraft(state);
	CaptureVideoDraft(state);
	CaptureVisualToolsDraft(state);
	CaptureInterfaceDraft(state);
	CaptureColorsDraft(state);
	CaptureCommandsBarDraft(state);
	CaptureBackupDraft(state);
	CaptureAutomationDraft(state);
	CaptureAdvancedAudioDraft(state);
	CaptureAdvancedVideoDraft(state);
	return state;
}
void PreferencesDialog::CaptureVisualToolsDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	state.options.visual_autohide = layout->GetVisualAutohide();
	CaptureInteger(state, DraftPage::VisualTools, DraftField::VisualCoordinateFontSize, *layout->previewValue065, layout->GetVisualCoordinateFontSize(), Tr("Coordinate font size"), state.options.visual_coordinate_font_size);
	state.options.visual_perspective_fit_text = layout->GetVisualPerspectiveFitText();
	state.options.visual_perspective_best_fit = layout->GetVisualPerspectiveBestFit();
	state.options.visual_perspective_fax_frz_only = layout->GetVisualPerspectiveFaxFrzOnly();
	CaptureInteger(state, DraftPage::VisualTools, DraftField::VisualPerspectiveDecimalPlaces, *layout->previewValue068, layout->GetVisualPerspectiveDecimalPlaces(), Tr("Decimal places"), state.options.visual_perspective_decimal_places);
	std::array perspective_spinners{layout->previewValue069, layout->previewValue076, layout->previewValue077};
	std::array perspective_fields{DraftField::VisualPerspectiveShapeTolerance, DraftField::VisualPerspectiveStep, DraftField::VisualPerspectiveLargeStep};
	std::array perspective_captions{Tr("Shape tolerance (pixels)"), Tr("Perspective quad step (pixels)"), Tr("Perspective quad large step (pixels)")};
	std::array perspective_values{&state.options.visual_perspective_shape_tolerance, &state.options.visual_perspective_nudge_steps[0], &state.options.visual_perspective_nudge_steps[1]};
	for (std::size_t index = 0; index < perspective_spinners.size(); ++index) {
		auto *spinner = perspective_spinners[index];
		if (spinner->GetValid())
			*perspective_values[index] = spinner->GetParsedValue().Value();
		else if (index != 0 || !state.options.visual_perspective_best_fit)
			state.issues.push_back({.field = perspective_fields[index], .page = DraftPage::VisualTools, .reason = DraftReason::Decimal, .raw = spinner->GetText(), .caption = perspective_captions[index]});
	}
	std::array spinners{layout->previewValue070, layout->previewValue071, layout->previewValue072,
						layout->previewValue073, layout->previewValue074, layout->previewValue075,
						layout->visualShearStepSpinner, layout->visualShearLargeStepSpinner};
	std::array fields{DraftField::VisualRotateStep, DraftField::VisualRotateLargeStep, DraftField::VisualScaleStep,
					  DraftField::VisualScaleLargeStep, DraftField::VisualOriginStep, DraftField::VisualOriginLargeStep,
					  DraftField::VisualShearStep, DraftField::VisualShearLargeStep};
	std::array captions{Tr("Rotate step (degrees)"), Tr("Rotate large step (degrees)"), Tr("Scale step (percent)"),
						Tr("Scale large step (percent)"), Tr("Origin step (pixels)"), Tr("Origin large step (pixels)"),
						Tr("Shear step"), Tr("Shear large step")};
	for (std::size_t index = 0; index < spinners.size(); ++index) {
		auto *spinner = spinners[index];
		if (spinner->GetValid())
			state.options.visual_nudge_steps[index] = spinner->GetParsedValue().Value();
		else
			state.issues.push_back({.field = fields[index], .page = DraftPage::VisualTools, .reason = DraftReason::Decimal, .raw = spinner->GetText(), .caption = captions[index]});
	}
}
void PreferencesDialog::CaptureGeneralDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.linked_file_policy = layout->GetLinkedFilePolicy();
	options.save_ui_state = layout->GetSaveUiState();
	options.show_toolbar = layout->GetShowToolbar();
	options.flags[0] = layout->GetLocalized();
	options.flags[1] = layout->GetContains();
	options.flags[2] = layout->GetExpand();
	options.flags[3] = layout->GetCompact();
	CaptureInteger(state, DraftPage::General, DraftField::ToolbarIconSize, *layout->toolbarIconSize, layout->GetToolbarIconSize(), Tr("Toolbar Icon Size"), options.toolbar_icon_size);
	CaptureInteger(state, DraftPage::General, DraftField::UndoLevels, *layout->undoLevels, layout->GetUndoLevels(), Tr("Undo Levels"), options.undo_levels);
	CaptureInteger(state, DraftPage::General, DraftField::MruLimit, *layout->mruLimit, layout->GetMruLimit(), Tr("Files"), options.mru_limit);
	CaptureInteger(state, DraftPage::General, DraftField::FindHistory, *layout->findHistory, layout->GetFindHistory(), Tr("Find / Replace"), options.find_history);
	if (layout->GetLinkedFilePolicy() < 0)
		state.issues.push_back({.field = DraftField::LinkedFilePolicy, .page = DraftPage::General, .reason = DraftReason::Selection, .raw = itow(layout->GetLinkedFilePolicy()), .caption = Tr("Automatically load linked files")});
}
void PreferencesDialog::CaptureDefaultStylesDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto index0 = layout->GetDefaultStyleNewFilesIndex();
	if (index0 >= 0 && static_cast<std::size_t>(index0) < default_style_catalog_choices.size())
		state.options.default_style_catalogs[0] = Narrow(default_style_catalog_choices[index0]);
	else
		state.issues.push_back({.field = DraftField::DefaultStyle0, .page = DraftPage::DefaultStyles, .reason = DraftReason::Selection, .raw = itow(index0), .caption = Tr("New files")});
	auto index1 = layout->GetDefaultStyleMicroDvdIndex();
	if (index1 >= 0 && static_cast<std::size_t>(index1) < default_style_catalog_choices.size())
		state.options.default_style_catalogs[1] = Narrow(default_style_catalog_choices[index1]);
	else
		state.issues.push_back({.field = DraftField::DefaultStyle1, .page = DraftPage::DefaultStyles, .reason = DraftReason::Selection, .raw = itow(index1), .caption = Tr("MicroDVD import")});
	auto index2 = layout->GetDefaultStyleSrtIndex();
	if (index2 >= 0 && static_cast<std::size_t>(index2) < default_style_catalog_choices.size())
		state.options.default_style_catalogs[2] = Narrow(default_style_catalog_choices[index2]);
	else
		state.issues.push_back({.field = DraftField::DefaultStyle2, .page = DraftPage::DefaultStyles, .reason = DraftReason::Selection, .raw = itow(index2), .caption = Tr("SRT import")});
	auto index3 = layout->GetDefaultStyleTtxtIndex();
	if (index3 >= 0 && static_cast<std::size_t>(index3) < default_style_catalog_choices.size())
		state.options.default_style_catalogs[3] = Narrow(default_style_catalog_choices[index3]);
	else
		state.issues.push_back({.field = DraftField::DefaultStyle3, .page = DraftPage::DefaultStyles, .reason = DraftReason::Selection, .raw = itow(index3), .caption = Tr("TTXT import")});
	auto index4 = layout->GetDefaultStylePlainTextIndex();
	if (index4 >= 0 && static_cast<std::size_t>(index4) < default_style_catalog_choices.size())
		state.options.default_style_catalogs[4] = Narrow(default_style_catalog_choices[index4]);
	else
		state.issues.push_back({.field = DraftField::DefaultStyle4, .page = DraftPage::DefaultStyles, .reason = DraftReason::Selection, .raw = itow(index4), .caption = Tr("Plain text import")});
}
void PreferencesDialog::CaptureDiscordDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.discord_enabled = layout->GetDiscordAvailable() ? layout->GetDiscordEnabled() : baseline.discord_enabled;
	options.discord_application_id = layout->GetDiscordAvailable() ? Narrow(layout->GetDiscordApplicationId()) : baseline.discord_application_id;
	options.discord_application_name = layout->GetDiscordAvailable() ? Narrow(layout->GetDiscordApplicationName()) : baseline.discord_application_name;
	options.discord_large_image_key = layout->GetDiscordAvailable() ? Narrow(layout->GetDiscordLargeImageKey()) : baseline.discord_large_image_key;
#ifdef WITH_DISCORD_PRESENCE
	if (layout->GetDiscordAvailable() && options.discord_enabled && !discord_presence::ParseApplicationId(options.discord_application_id))
		state.issues.push_back({.field = DraftField::DiscordApplicationId, .page = DraftPage::Discord, .reason = DraftReason::DiscordApplicationId, .raw = layout->GetDiscordApplicationId(), .caption = Tr("Application ID")});
#endif
}
void PreferencesDialog::CaptureAudioDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.audio_when_video_stepping = layout->GetAudioWhenVideoStepping();
	options.audio_skia_enabled = layout->GetAudioRenderingAvailable() ? layout->GetAudioSkiaEnabled() : baseline.audio_skia_enabled;
	options.audio_lock_scroll_on_cursor = layout->GetAudioLockScrollOnCursor();
	options.audio_inactive_lines_display_mode = layout->GetAudioInactiveLinesDisplayMode();
	options.audio_inactive_comments = layout->GetAudioInactiveComments();
	options.audio_cursor_time = layout->GetAudioCursorTime();
	options.audio_seconds = layout->GetAudioSeconds();
	options.audio_overlay_font_face = Narrow(layout->GetAudioOverlayFontFace());
	options.audio_dialogue_keyframes = layout->GetAudioDialogueKeyframes();
	options.audio_waveform_style = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->audioWaveformStyle, layout->GetAudioWaveformStyle(), baseline.audio_waveform_style) : baseline.audio_waveform_style;
	options.spectrum_quality = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->spectrumQuality, layout->GetSpectrumQuality(), baseline.spectrum_quality) : baseline.spectrum_quality;
	options.spectrum_input_format = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->spectrumInputFormat, layout->GetSpectrumInputFormat(), baseline.spectrum_input_format) : baseline.spectrum_input_format;
	options.spectrum_computation_mode = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->spectrumComputationMode, layout->GetSpectrumComputationMode(), baseline.spectrum_computation_mode) : baseline.spectrum_computation_mode;
	options.spectrum_mono_mix_mode = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->spectrumMonoMixMode, layout->GetSpectrumMonoMixMode(), baseline.spectrum_mono_mix_mode) : baseline.spectrum_mono_mix_mode;
	options.spectrum_freq_curve = layout->GetAudioRenderingAvailable() ? ReadIntegerChoice(layout->spectrumFreqCurve, layout->GetSpectrumFreqCurve(), baseline.spectrum_freq_curve) : baseline.spectrum_freq_curve;
	options.media_flags[0] = layout->GetWheelZoom();
	options.media_flags[1] = layout->GetSnapMarkers();
	options.media_flags[2] = layout->GetAudioFocus();
	options.media_flags[3] = layout->GetDragTiming();
	options.media_flags[4] = layout->GetVideoPosition();
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioDefaultDuration, *layout->audioDefaultDuration, layout->GetAudioDefaultDuration(), Tr("Default timing length (ms)"), options.audio_default_duration);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioLeadIn, *layout->audioLeadIn, layout->GetAudioLeadIn(), Tr("Default lead-in length (ms)"), options.audio_lead_in);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioLeadOut, *layout->audioLeadOut, layout->GetAudioLeadOut(), Tr("Default lead-out length (ms)"), options.audio_lead_out);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioPlayBefore, *layout->audioPlayBefore, layout->GetAudioPlayBefore(), Tr("Playback length before selection (ms)"), options.audio_playback_lengths[0]);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioPlayAfter, *layout->audioPlayAfter, layout->GetAudioPlayAfter(), Tr("Playback length after selection (ms)"), options.audio_playback_lengths[1]);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioPlayBegin, *layout->audioPlayBegin, layout->GetAudioPlayBegin(), Tr("Playback length at selection start (ms)"), options.audio_playback_lengths[2]);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioPlayEnd, *layout->audioPlayEnd, layout->GetAudioPlayEnd(), Tr("Playback length at selection end (ms)"), options.audio_playback_lengths[3]);
	CaptureInteger(state, DraftPage::Audio, DraftField::DragSensitivity, *layout->dragSensitivitySpinner, layout->GetDragSensitivity(), Tr("Marker drag-start sensitivity (px)"), options.media_values[0]);
	CaptureInteger(state, DraftPage::Audio, DraftField::DragDeadZone, *layout->dragDeadZoneSpinner, layout->GetDragDeadZone(), Tr("Marker drag dead zone (px)"), options.media_values[1]);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioLineBoundariesThickness, *layout->audioLineBoundariesThickness, layout->GetAudioLineBoundariesThickness(), Tr("Line boundary thickness (px)"), options.audio_line_boundaries_thickness);
	CaptureInteger(state, DraftPage::Audio, DraftField::SnapDistance, *layout->snapDistanceSpinner, layout->GetSnapDistance(), Tr("Maximum snap distance (px)"), options.media_values[2]);
	CaptureInteger(state, DraftPage::Audio, DraftField::AudioOverlayFontSize, *layout->audioOverlayFontSize, layout->GetAudioOverlayFontSize(), Tr("Overlay labels and cursor font — Font Size (pt)"), options.audio_overlay_font_size);
	if (layout->GetAudioInactiveLinesDisplayMode() < 0 || !(layout->GetAudioInactiveLinesDisplayMode() <= 3))
		state.issues.push_back({.field = DraftField::AudioInactiveLinesDisplayMode, .page = DraftPage::Audio, .reason = DraftReason::Selection, .raw = itow(layout->GetAudioInactiveLinesDisplayMode()), .caption = Tr("Show inactive lines")});
}
void PreferencesDialog::CaptureVideoDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.video_slider_keyframes = layout->GetVideoSliderKeyframes();
	options.script_resolution_auto = layout->GetScriptResolutionAuto();
	options.script_resolution_mismatch = ReadScriptResolutionMismatch(layout->GetScriptResolutionMismatchIndex(), baseline.script_resolution_mismatch);
	options.video_open_audio = layout->GetVideoOpenAudio();
	options.screenshot_path = Narrow(layout->GetScreenshotPath());
	options.media_flags[5] = layout->GetSubtitleSync();
	options.media_values[3] = layout->GetVideoScroll();
	options.media_values[4] = layout->GetVideoCtrlScroll();
	options.media_values[5] = layout->GetVideoShiftScroll();
	options.media_values[6] = layout->GetDefaultZoom();
	CaptureInteger(state, DraftPage::Video, DraftField::FastJumpStep, *layout->fastJumpStepSpinner, layout->GetFastJumpStep(), Tr("Fast jump step in frames"), options.fast_jump_step);
	CaptureInteger(state, DraftPage::Video, DraftField::ScriptResolutionWidth, *layout->scriptResolutionWidthSpinner, layout->GetScriptResolutionWidth(), Tr("Default width"), options.script_resolution_width);
	CaptureInteger(state, DraftPage::Video, DraftField::ScriptResolutionHeight, *layout->scriptResolutionHeightSpinner, layout->GetScriptResolutionHeight(), Tr("Default height"), options.script_resolution_height);
	if (layout->GetVideoScroll() < 0)
		state.issues.push_back({.field = DraftField::VideoScroll, .page = DraftPage::Video, .reason = DraftReason::Selection, .raw = itow(layout->GetVideoScroll()), .caption = Tr("Scrolling on the video display")});
	if (layout->GetVideoCtrlScroll() < 0)
		state.issues.push_back({.field = DraftField::VideoCtrlScroll, .page = DraftPage::Video, .reason = DraftReason::Selection, .raw = itow(layout->GetVideoCtrlScroll()), .caption = Tr("Ctrl+Scrolling on the video display")});
	if (layout->GetVideoShiftScroll() < 0)
		state.issues.push_back({.field = DraftField::VideoShiftScroll, .page = DraftPage::Video, .reason = DraftReason::Selection, .raw = itow(layout->GetVideoShiftScroll()), .caption = Tr("Shift+Scrolling on the video display")});
	if (layout->GetDefaultZoom() < 0)
		state.issues.push_back({.field = DraftField::DefaultZoom, .page = DraftPage::Video, .reason = DraftReason::Selection, .raw = itow(layout->GetDefaultZoom()), .caption = Tr("Default zoom (new windows)")});
}
void PreferencesDialog::CaptureInterfaceDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.call_tips = layout->GetCallTips();
	options.color_swatches_click_to_edit = layout->GetColorSwatchesClickToEdit();
	options.font_face = Narrow(layout->GetFontFace());
	if (layout->GetDictionaryAvailable())
		options.dictionary_path = Narrow(layout->GetDictionaryPath());
	options.grid_font_face = Narrow(layout->GetGridFontFace());
	options.grid_override_replacement = Narrow(layout->GetGridOverrideReplacement());
	options.grid_focus_on_click = layout->GetGridFocusOnClick();
	options.grid_frame_highlight = layout->GetGridFrameHighlight();
	options.show_decimal_cps = layout->GetShowDecimalCps();
	options.translation_skip_whitespace = layout->GetTranslationSkipWhitespace();
	options.time_edit_overwrite = layout->GetTimeEditOverwrite();
	options.flags[4] = layout->GetIgnoreWhitespace();
	options.flags[5] = layout->GetIgnorePunctuation();
	state.font_size_valid = CaptureInteger(state, DraftPage::Interface, DraftField::FontSize, *layout->fontSize, layout->GetFontSize(), Tr("Font Size"), options.font_size);
	state.grid_font_size_valid = CaptureInteger(state, DraftPage::Interface, DraftField::GridFontSize, *layout->gridFontSize, layout->GetGridFontSize(), Tr("Font Size (pt)"), options.grid_font_size);
	CaptureInteger(state, DraftPage::Interface, DraftField::EditorPreferredHeight, *layout->previewValue085, layout->GetEditorPreferredHeight(), Tr("Edit box height"), options.editor_preferred_height);
	CaptureInteger(state, DraftPage::Interface, DraftField::MarginSpinStep, *layout->marginSpinStep, layout->GetMarginSpinStep(), Tr("Margin spin step"), options.margin_spin_step);
	CaptureInteger(state, DraftPage::Interface, DraftField::CharacterLimit, *layout->characterLimit, layout->GetCharacterLimit(), Tr("Maximum characters per line"), options.character_limit);
	CaptureInteger(state, DraftPage::Interface, DraftField::CpsWarningThreshold, *layout->cpsWarningThreshold, layout->GetCpsWarningThreshold(), Tr("Characters Per Second Warning Threshold"), options.cps_warning_threshold);
	CaptureInteger(state, DraftPage::Interface, DraftField::CpsErrorThreshold, *layout->cpsErrorThreshold, layout->GetCpsErrorThreshold(), Tr("Characters Per Second Error Threshold"), options.cps_error_threshold);
}
void PreferencesDialog::CaptureColorsDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.audio_seconds_color = audio_seconds_color;
	options.audio_colors = layout->GetAudioRenderingAvailable() ? audio_colors : baseline.audio_colors;
	options.audio_spectrum_scheme = layout->GetAudioRenderingAvailable() ? ReadProviderChoice(layout->GetAudioSpectrumSchemeIndex(), audio_scheme_choices, baseline.audio_spectrum_scheme) : baseline.audio_spectrum_scheme;
	options.audio_waveform_scheme = layout->GetAudioRenderingAvailable() ? ReadProviderChoice(layout->GetAudioWaveformSchemeIndex(), audio_scheme_choices, baseline.audio_waveform_scheme) : baseline.audio_waveform_scheme;
	options.grid_colors = grid_colors;
	options.visual_colors = visual_colors;
	if (layout->previewValue163->GetValid())
		options.visual_shaded_alpha = layout->previewValue163->GetParsedValue().Value();
	else
		state.issues.push_back({.field = DraftField::VisualShadedAlpha, .page = DraftPage::Colors, .reason = DraftReason::Decimal, .raw = layout->GetVisualShadedAlpha(), .caption = Tr("Shaded Area")});
	options.editor_colors = editor_colors;
	options.drawing_endpoint_underline = layout->GetDrawingEndpointUnderline();
}
void PreferencesDialog::CaptureCommandsBarDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.command_buttons_enabled = layout->GetCommandButtonsEnabled();
	options.command_buttons = command_buttons;
}
void PreferencesDialog::CaptureBackupDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.autosave_enabled = layout->GetAutosaveEnabled();
	options.autosave_on_every_change = layout->GetAutosaveOnEveryChange();
	options.reload_external_changes = layout->GetReloadExternalChanges();
	options.autosave_path = Narrow(layout->GetAutosavePath());
	options.backup_enabled = layout->GetBackupEnabled();
	options.backup_path = Narrow(layout->GetBackupPath());
	CaptureInteger(state, DraftPage::Backup, DraftField::AutosaveInterval, *layout->autosaveIntervalSpinner, layout->GetAutosaveInterval(), Tr("Interval in seconds"), options.autosave_interval);
}
void PreferencesDialog::CaptureAutomationDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.automation_base_path = Narrow(layout->GetAutomationBasePath());
	options.automation_include_path = Narrow(layout->GetAutomationIncludePath());
	options.automation_autoload_path = Narrow(layout->GetAutomationAutoloadPath());
	options.automation_trace_level = layout->GetAutomationTraceLevel();
	options.automation_autoreload_mode = layout->GetAutomationAutoreloadMode();
	options.debug_require_token = layout->GetDebugRequireToken();
	options.debug_token = Narrow(layout->GetDebugToken());
	CaptureInteger(state, DraftPage::Automation, DraftField::DebugListenPort, *layout->debugListenPortSpinner, layout->GetDebugListenPort(), Tr("Listen port (0 = auto)"), options.debug_listen_port);
	if (layout->GetAutomationTraceLevel() < 0)
		state.issues.push_back({.field = DraftField::AutomationTraceLevel, .page = DraftPage::Automation, .reason = DraftReason::Selection, .raw = itow(layout->GetAutomationTraceLevel()), .caption = Tr("Trace level")});
	if (layout->GetAutomationAutoreloadMode() < 0)
		state.issues.push_back({.field = DraftField::AutomationAutoreloadMode, .page = DraftPage::Automation, .reason = DraftReason::Selection, .raw = itow(layout->GetAutomationAutoreloadMode()), .caption = Tr("Autoreload on Export")});
}
void PreferencesDialog::CaptureAdvancedAudioDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.audio_provider = ReadProviderChoice(layout->GetAudioProviderIndex(), audio_provider_choices, baseline.audio_provider);
	options.audio_player = ReadProviderChoice(layout->GetAudioPlayerIndex(), audio_player_choices, baseline.audio_player);
	options.audio_cache_type = layout->GetAudioCacheTypeIndex() >= 0 && layout->GetAudioCacheTypeIndex() < 3 ? layout->GetAudioCacheTypeIndex() : baseline.audio_cache_type;
	options.audio_cache_path = Narrow(layout->GetAudioCachePath());
	options.ffms_audio_error_handling = layout->GetFFMSAvailable() ? ReadProviderChoice(layout->GetFFMSAudioErrorIndex(), ffms_audio_error_choices, baseline.ffms_audio_error_handling) : baseline.ffms_audio_error_handling;
	options.ffms_audio_index_all_tracks = layout->GetFFMSAvailable() ? layout->GetFFMSAudioIndexAllTracks() : baseline.ffms_audio_index_all_tracks;
	options.ffms_audio_downmix = layout->GetFFMSAvailable() ? layout->GetFFMSAudioDownmix() : baseline.ffms_audio_downmix;
	options.lsmas_audio_downmix = layout->GetLsmasAvailable() ? layout->GetLsmasAudioDownmix() : baseline.lsmas_audio_downmix;
	if (layout->GetSpectrumCacheAvailable())
		CaptureInteger(state, DraftPage::AdvancedAudio, DraftField::SpectrumCacheMemory, *layout->spectrumCacheMemorySpinner, layout->GetSpectrumCacheMemory(), Tr("Cache memory max (MB)"), options.spectrum_cache_memory);
	if (layout->GetAudioBufferAvailable())
		CaptureInteger(state, DraftPage::AdvancedAudio, DraftField::AudioBufferLatency, *layout->audioBufferLatency, layout->GetAudioBufferLatency(), Tr("Buffer latency"), options.audio_buffer_latency);
	if (layout->GetAudioBufferAvailable())
		CaptureInteger(state, DraftPage::AdvancedAudio, DraftField::AudioBufferLength, *layout->audioBufferLength, layout->GetAudioBufferLength(), Tr("Buffer length"), options.audio_buffer_length);
}
void PreferencesDialog::CaptureAdvancedVideoDraft(PreferencesDraft& state) const {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto& options = state.options;
	options.video_provider = ReadProviderChoice(layout->GetVideoProviderIndex(), video_provider_choices, baseline.video_provider);
	options.video_renderer = ReadProviderChoice(layout->GetVideoRendererIndex(), video_renderer_choices, baseline.video_renderer);
	options.subtitle_provider = ReadProviderChoice(layout->GetSubtitleProviderIndex(), subtitle_provider_choices, baseline.subtitle_provider);
	options.secondary_subtitle_provider = ReadProviderChoice(layout->GetSecondarySubtitleProviderIndex(), secondary_subtitle_provider_choices, baseline.secondary_subtitle_provider);
	options.ffms_log_level = layout->GetFFMSAvailable() ? ReadProviderChoice(layout->GetFFMSLogIndex(), ffms_log_choices, baseline.ffms_log_level) : baseline.ffms_log_level;
	options.ffms_unsafe_seeking = layout->GetFFMSAvailable() ? layout->GetFFMSUnsafeSeeking() : baseline.ffms_unsafe_seeking;
	options.scenechange_backend = layout->GetSceneChangeAvailable() ? ReadProviderChoice(layout->GetSceneChangeBackendIndex(), scenechange_backend_choices, baseline.scenechange_backend) : baseline.scenechange_backend;
	CaptureInteger(state, DraftPage::AdvancedVideo, DraftField::VideoCacheMemory, *layout->videoCacheMemory, layout->GetVideoCacheMemory(), Tr("Frame cache memory max (MB)"), options.video_cache_memory);
	if (layout->GetFFMSAvailable())
		CaptureInteger(state, DraftPage::AdvancedVideo, DraftField::FFMSVideoThreads, *layout->ffmsVideoThreads, layout->GetFFMSVideoThreads(), Tr("Decoding threads"), options.ffms_video_threads);
	if (layout->GetLsmasAvailable())
		CaptureInteger(state, DraftPage::AdvancedVideo, DraftField::LsmasThreads, *layout->lsmasThreads, layout->GetLsmasThreads(), Tr("Decoding threads"), options.lsmas_threads);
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
	editor_colors = baseline.editor_colors;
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
	layout->SetCommandButtonsEnabled(baseline.command_buttons_enabled);
	layout->commandButtonCommandItems->GetItems().Clear();
	for (auto const& [name, description] : hotkey_commands)
		layout->commandButtonCommandItems->GetItems().Add(Ptr(new list::TextItem(Wide(name))));
	auto& catalogs = default_style_catalog_choices;
	catalogs = {L"Default"};
	for (auto const& name : AssStyleStorage::GetCatalogs())
		catalogs.push_back(Wide(name));
	for (auto const& name : baseline.default_style_catalogs)
		catalogs.push_back(Wide(name));
	std::ranges::sort(catalogs);
	auto unique = std::ranges::unique(catalogs);
	catalogs.erase(unique.begin(), unique.end());
	std::array choices{layout->defaultStyleNewFiles, layout->defaultStyleMicroDvd, layout->defaultStyleSrt, layout->defaultStyleTtxt, layout->defaultStylePlainText};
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
	SelectIntegerChoice(layout->audioInactiveLinesDisplayMode, baseline.audio_inactive_lines_display_mode);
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
	LoadProviderChoices(layout->audioSpectrumScheme, audio_scheme_choices, baseline.audio_spectrum_scheme);
	LoadProviderChoices(layout->audioWaveformScheme, audio_scheme_choices, baseline.audio_waveform_scheme);
	LoadIntegerChoice(layout->audioWaveformStyle, {Tr("Maximum"), Tr("Maximum + Average")}, baseline.audio_waveform_style);
	layout->SetAudioWaveformStyle(layout->audioWaveformStyle->GetSelectedIndex());
	LoadIntegerChoice(layout->spectrumQuality, {Tr("Regular quality"), Tr("Better quality"), Tr("High quality"), Tr("Insane quality")}, baseline.spectrum_quality);
	layout->SetSpectrumQuality(layout->spectrumQuality->GetSelectedIndex());
	LoadIntegerChoice(layout->spectrumInputFormat, {L"s16 mono", L"float32"}, baseline.spectrum_input_format);
	layout->SetSpectrumInputFormat(layout->spectrumInputFormat->GetSelectedIndex());
	LoadIntegerChoice(layout->spectrumComputationMode, {Tr("Legacy linear"), Tr("Frequency curve")}, baseline.spectrum_computation_mode);
	layout->SetSpectrumComputationMode(layout->spectrumComputationMode->GetSelectedIndex());
	LoadIntegerChoice(layout->spectrumMonoMixMode, {Tr("Time-domain downmix"), Tr("Strongest channel per frequency bin"), Tr("Average channel energy per frequency bin")}, baseline.spectrum_mono_mix_mode);
	layout->SetSpectrumMonoMixMode(layout->spectrumMonoMixMode->GetSelectedIndex());
	LoadIntegerChoice(layout->spectrumFreqCurve, {Tr("Linear"), Tr("Extended"), Tr("Medium"), Tr("Compressed"), Tr("Logarithmic")}, baseline.spectrum_freq_curve);
	layout->SetSpectrumFreqCurve(layout->spectrumFreqCurve->GetSelectedIndex());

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
	SelectIntegerChoice(layout->videoWheelAction, baseline.media_values[3]);
	layout->SetVideoCtrlScroll(baseline.media_values[4]);
	SelectIntegerChoice(layout->videoCtrlScroll, baseline.media_values[4]);
	layout->SetVideoShiftScroll(baseline.media_values[5]);
	SelectIntegerChoice(layout->videoShiftScroll, baseline.media_values[5]);
	layout->SetDefaultZoom(baseline.media_values[6]);
	SelectIntegerChoice(layout->defaultZoom, baseline.media_values[6]);
	layout->SetAutosaveEnabled(baseline.autosave_enabled);
	layout->SetAutosaveOnEveryChange(baseline.autosave_on_every_change);
	layout->SetReloadExternalChanges(baseline.reload_external_changes);
	layout->SetAutomationBasePath(Wide(baseline.automation_base_path));
	layout->SetAutomationIncludePath(Wide(baseline.automation_include_path));
	layout->SetAutomationAutoloadPath(Wide(baseline.automation_autoload_path));
	layout->SetAutomationTraceLevel(baseline.automation_trace_level);
	SelectIntegerChoice(layout->automationTraceLevel, baseline.automation_trace_level);
	layout->SetAutomationAutoreloadMode(baseline.automation_autoreload_mode);
	SelectIntegerChoice(layout->automationAutoreloadMode, baseline.automation_autoreload_mode);
	layout->SetDebugListenPort(itow(baseline.debug_listen_port));
	layout->SetDebugRequireToken(baseline.debug_require_token);
	layout->SetDebugToken(Wide(baseline.debug_token));
	layout->SetAutosaveInterval(itow(baseline.autosave_interval));
	layout->SetAutosavePath(Wide(baseline.autosave_path));
	layout->SetBackupEnabled(baseline.backup_enabled);
	layout->SetBackupPath(Wide(baseline.backup_path));
	layout->SetScreenshotPath(Wide(baseline.screenshot_path));
	layout->SetCallTips(baseline.call_tips);
	layout->SetColorSwatchesClickToEdit(baseline.color_swatches_click_to_edit);
	layout->SetDrawingEndpointUnderline(baseline.drawing_endpoint_underline);
	layout->SetFontFace(Wide(baseline.font_face));
#ifdef WITH_HUNSPELL
	layout->SetDictionaryAvailable(true);
#else
	layout->SetDictionaryAvailable(false);
#endif
	layout->SetDictionaryPath(Wide(baseline.dictionary_path));
	layout->SetFontSize(itow(baseline.font_size));
	layout->SetGridFontFace(Wide(baseline.grid_font_face));
	layout->SetGridFontSize(itow(baseline.grid_font_size));
	layout->SetGridOverrideReplacement(Wide(baseline.grid_override_replacement));
	layout->SetGridFocusOnClick(baseline.grid_focus_on_click);
	layout->SetGridFrameHighlight(baseline.grid_frame_highlight);
	grid_colors = baseline.grid_colors;
	RefreshGridColorSwatches();
	visual_colors = baseline.visual_colors;
	RefreshVisualColorSwatches();
	layout->SetVisualAutohide(baseline.visual_autohide);
	std::array<char, 64> visual_alpha_buffer;
	auto const visual_alpha_formatted = std::to_chars(visual_alpha_buffer.data(), visual_alpha_buffer.data() + visual_alpha_buffer.size(), baseline.visual_shaded_alpha);
	if (visual_alpha_formatted.ec != std::errc{})
		throw std::logic_error("Visual shaded alpha preference cannot be formatted");
	layout->SetVisualShadedAlpha(Wide(std::string(visual_alpha_buffer.data(), visual_alpha_formatted.ptr)));
	layout->SetTranslationSkipWhitespace(baseline.translation_skip_whitespace);
	layout->SetTimeEditOverwrite(baseline.time_edit_overwrite);
	layout->SetLinkedFilePolicy(baseline.linked_file_policy);
	SelectIntegerChoice(layout->linkedFilePolicy, baseline.linked_file_policy);
	layout->SetVideoOpenAudio(baseline.video_open_audio);
	layout->SetFindHistory(itow(baseline.find_history));
	layout->SetMruLimit(itow(baseline.mru_limit));
	layout->SetUndoLevels(itow(baseline.undo_levels));
	layout->SetEditorPreferredHeight(itow(baseline.editor_preferred_height));
	layout->SetMarginSpinStep(itow(baseline.margin_spin_step));
	layout->SetFastJumpStep(itow(baseline.fast_jump_step));
	layout->SetVisualCoordinateFontSize(itow(baseline.visual_coordinate_font_size));
	layout->SetVisualPerspectiveFitText(baseline.visual_perspective_fit_text);
	layout->SetVisualPerspectiveBestFit(baseline.visual_perspective_best_fit);
	layout->SetVisualPerspectiveFaxFrzOnly(baseline.visual_perspective_fax_frz_only);
	layout->SetVisualPerspectiveDecimalPlaces(itow(baseline.visual_perspective_decimal_places));
	std::array perspective_spinners{layout->previewValue069, layout->previewValue076, layout->previewValue077};
	std::array perspective_values{baseline.visual_perspective_shape_tolerance, baseline.visual_perspective_nudge_steps[0], baseline.visual_perspective_nudge_steps[1]};
	for (std::size_t index = 0; index < perspective_spinners.size(); ++index) {
		std::array<char, 64> buffer;
		auto const formatted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), perspective_values[index]);
		if (formatted.ec != std::errc{})
			throw std::logic_error("Perspective preference cannot be formatted");
		perspective_spinners[index]->SetText(Wide(std::string(buffer.data(), formatted.ptr)));
	}
	std::array visual_nudge_spinners{layout->previewValue070, layout->previewValue071, layout->previewValue072,
									 layout->previewValue073, layout->previewValue074, layout->previewValue075,
									 layout->visualShearStepSpinner, layout->visualShearLargeStepSpinner};
	for (std::size_t index = 0; index < visual_nudge_spinners.size(); ++index) {
		std::array<char, 64> buffer;
		auto const formatted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), baseline.visual_nudge_steps[index]);
		if (formatted.ec != std::errc{})
			throw std::logic_error("Visual Nudge preference cannot be formatted");
		visual_nudge_spinners[index]->SetText(Wide(std::string(buffer.data(), formatted.ptr)));
	}
	layout->SetScriptResolutionAuto(baseline.script_resolution_auto);
	layout->SetScriptResolutionWidth(itow(baseline.script_resolution_width));
	layout->SetScriptResolutionHeight(itow(baseline.script_resolution_height));
	auto mismatch = std::ranges::find_if(script_resolution_modes, [this](auto mode) {
		return static_cast<std::int64_t>(mode) == baseline.script_resolution_mismatch;
	});
	LoadIntegerChoice(layout->scriptResolutionMismatch, {Tr("Never"), Tr("Ask"), Tr("Always set"), Tr("Always resample")},
					  mismatch == script_resolution_modes.end() ? -1 : std::distance(script_resolution_modes.begin(), mismatch));
	layout->SetScriptResolutionMismatchIndex(layout->scriptResolutionMismatch->GetSelectedIndex());
	if (mismatch == script_resolution_modes.end())
		layout->scriptResolutionMismatch->SetText(itow(baseline.script_resolution_mismatch));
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
	subtitle_provider_choices = provider_catalog::VisibleProviderChoices(SubtitlesProviderFactory::GetCatalog());
	// The empty first entry follows the main provider; explicit entries are only
	// the providers actually registered by this build. Bitmap subtitle decoders
	// are not text providers and never appear here.
	secondary_subtitle_provider_choices = {{N_("Follow the main subtitles provider"), ""}};
	for (auto& choice : provider_catalog::VisibleProviderChoices(SubtitlesProviderFactory::GetCatalog()))
		secondary_subtitle_provider_choices.push_back(std::move(choice));
	video_renderer_choices = {{"OpenGL", "opengl"}};
#ifdef WITH_LIBPLACEBO
	video_renderer_choices.emplace_back("libplacebo", "libplacebo");
#endif
	LoadProviderChoices(layout->audioProvider, audio_provider_choices, baseline.audio_provider);
	LoadProviderChoices(layout->audioPlayer, audio_player_choices, baseline.audio_player);
	LoadProviderChoices(layout->videoProvider, video_provider_choices, baseline.video_provider);
	LoadProviderChoices(layout->previewValue205, video_renderer_choices, baseline.video_renderer);
	LoadProviderChoices(layout->subtitleProvider, subtitle_provider_choices, baseline.subtitle_provider);
	LoadProviderChoices(layout->secondarySubtitleProvider, secondary_subtitle_provider_choices, baseline.secondary_subtitle_provider);
	layout->SetAudioProviderIndex(layout->audioProvider->GetSelectedIndex());
	layout->SetAudioPlayerIndex(layout->audioPlayer->GetSelectedIndex());
	layout->SetVideoProviderIndex(layout->videoProvider->GetSelectedIndex());
	layout->SetVideoRendererIndex(layout->previewValue205->GetSelectedIndex());
	layout->SetSubtitleProviderIndex(layout->subtitleProvider->GetSelectedIndex());
	layout->SetSecondarySubtitleProviderIndex(layout->secondarySubtitleProvider->GetSelectedIndex());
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
	auto *cache_items = static_cast<GuiTextList *>(layout->audioCacheType->GetContainedListControl());
	cache_items->GetItems().Clear();
	for (auto const& label : {Tr("None"), WString(L"RAM"), Tr("Hard Disk")})
		cache_items->GetItems().Add(Ptr(new list::TextItem(label)));
	auto cache_index = baseline.audio_cache_type >= 0 && baseline.audio_cache_type < 3 ? static_cast<vint>(baseline.audio_cache_type) : -1;
	layout->audioCacheType->SetSelectedIndex(cache_index);
	if (cache_index < 0)
		layout->audioCacheType->SetText(itow(baseline.audio_cache_type));
	layout->SetAudioCacheTypeIndex(cache_index);
	layout->SetAudioCachePath(Wide(baseline.audio_cache_path));
	LoadProviderChoices(layout->ffmsAudioErrorHandling, ffms_audio_error_choices, baseline.ffms_audio_error_handling);
	layout->SetFFMSAudioErrorIndex(layout->ffmsAudioErrorHandling->GetSelectedIndex());
	layout->ffmsAudioErrorHandling->SetEnabled(layout->GetFFMSAvailable());
	layout->SetFFMSAudioIndexAllTracks(baseline.ffms_audio_index_all_tracks);
	layout->SetFFMSAudioDownmix(baseline.ffms_audio_downmix);
	layout->SetLsmasAudioDownmix(baseline.lsmas_audio_downmix);
	layout->SetVideoCacheMemory(itow(baseline.video_cache_memory));
	LoadProviderChoices(layout->ffmsLogLevel, ffms_log_choices, baseline.ffms_log_level);
	layout->SetFFMSLogIndex(layout->ffmsLogLevel->GetSelectedIndex());
	layout->ffmsLogLevel->SetEnabled(layout->GetFFMSAvailable());
	layout->SetFFMSVideoThreads(itow(baseline.ffms_video_threads));
	layout->SetFFMSUnsafeSeeking(baseline.ffms_unsafe_seeking);
	layout->SetLsmasThreads(itow(baseline.lsmas_threads));
	LoadProviderChoices(layout->sceneChangeBackend, scenechange_backend_choices, baseline.scenechange_backend);
	layout->SetSceneChangeBackendIndex(layout->sceneChangeBackend->GetSelectedIndex());
	layout->sceneChangeBackend->SetEnabled(layout->GetSceneChangeAvailable());

	syncing = false;
	Refresh();
}
void PreferencesDialog::Refresh() {
	if (syncing)
		return;
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	draft = CaptureDraft();
	layout->SetSpectrumMonoMixAvailable(layout->GetAudioRenderingAvailable() && draft.options.spectrum_input_format == 1);
	layout->SetSpectrumFreqCurveAvailable(layout->GetAudioRenderingAvailable() && draft.options.spectrum_computation_mode != 0);
	layout->SetFontSizeValid(draft.font_size_valid);
	layout->SetGridFontSizeValid(draft.grid_font_size_valid);
	layout->SetValid(draft.IsValid());
	WString validation_text;
	if (!draft.issues.empty()) {
		auto const& issue = draft.issues.front();
		WString page;
		switch (issue.page) {
			case DraftPage::General: page = Tr("General"); break;
			case DraftPage::DefaultStyles: page = Tr("Default styles"); break;
			case DraftPage::Discord: page = Tr("Discord"); break;
			case DraftPage::Audio: page = Tr("Audio"); break;
			case DraftPage::Video: page = Tr("Video"); break;
			case DraftPage::VisualTools: page = Tr("Visual Tools"); break;
			case DraftPage::Interface: page = Tr("Interface"); break;
			case DraftPage::Colors: page = Tr("Colors"); break;
			case DraftPage::CommandsBar: page = Tr("Commands Bar"); break;
			case DraftPage::Backup: page = Tr("Backup"); break;
			case DraftPage::Automation: page = Tr("Automation"); break;
			case DraftPage::AdvancedAudio: page = Tr("Audio"); break;
			case DraftPage::AdvancedVideo: page = Tr("Video"); break;
		}
		validation_text = page + L": " + issue.caption + L"\n";
		validation_text += issue.field == DraftField::VisualShadedAlpha
							   ? Tr("Enter a number from 0 to 1 with at most two decimal places.")
						   : issue.field == DraftField::VisualPerspectiveDecimalPlaces
							   ? Tr("Enter an integer from 0 to 6.")
						   : issue.field == DraftField::VisualPerspectiveShapeTolerance
							   ? Tr("Enter a number from 0.001 to 100 with at most three decimal places.")
						   : issue.field == DraftField::VisualPerspectiveStep || issue.field == DraftField::VisualPerspectiveLargeStep
							   ? Tr("Enter a number from 0.01 to 1000 with at most two decimal places.")
						   : issue.reason == DraftReason::DiscordApplicationId
							   ? Tr("Enter a non-zero decimal Discord Application ID.")
						   : issue.reason == DraftReason::Decimal
							   ? Tr("Enter a number with at most two decimal places: rotate steps 0.01–180, scale steps 0.01–100, and origin steps 0.01–1000.")
							   : Tr("Enter valid integers for toolbar icon size, font size, history, audio timing and playback lengths, character counters, markers, script resolution, cache memory and Live Debug port (0..65535); select a video action and zoom.");
	}
	layout->SetValidationText(validation_text);
	layout->SetChanged(draft.IsValid() && (draft.options != baseline || hotkeys_changed));
}
void PreferencesDialog::Apply(bool close) {
	if (!open || !draft.IsValid())
		return;
	auto options = draft.options;
	try {
		ApplyHotkeys();
		WritePreferencesOptions(options);
		baseline = options;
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
void PreferencesDialog::RefreshVisualColorSwatches() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	std::array swatches{layout->previewValue157, layout->previewValue158, layout->previewValue159, layout->previewValue160, layout->previewValue161, layout->previewValue162};
	for (std::size_t slot = 0; slot < swatches.size(); ++slot) {
		auto const& color = visual_colors[slot];
		swatches[slot]->SetSwatchColor(Color(color.r, color.g, color.b));
	}
}
void PreferencesDialog::PickVisualColor(std::size_t slot) {
	if (!open || (color_picker && color_picker->IsOpen()))
		return;
	auto const generation = show_generation;
	color_picker = std::make_unique<ColorPickerDialog>(Tr("Select Color"), visual_colors[slot], [this, slot, generation, weak = activation.GetLifetime()](std::optional<agi::Color> color) {
		if (weak.expired())
			return;
		if (open && show_generation == generation && color) {
			visual_colors[slot] = *color;
			RefreshVisualColorSwatches();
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
void PreferencesDialog::RestoreEditorThemeColors() {
	if (!open)
		return;
	editor_colors = DarkEditorColors();
	RefreshEditorColorPreview();
	Refresh();
}
void PreferencesDialog::RefreshEditorColorPreview() {
	auto *layout = static_cast<PreferencesWindow *>(window.get());
	auto preview = vl::reflection::description::IValueList::Create();
	auto current = layout->GetPreviewValues();
	auto const fields = PreferencesPlaceholderFields();
	auto const& keys = EditorColorKeys();
	for (vint index = 0; index < current->GetCount(); ++index) {
		auto value = current->Get(index);
		auto const key = std::string_view(fields[static_cast<std::size_t>(index)].option_key);
		for (std::size_t slot = 0; slot < keys.size(); ++slot) {
			if (key != keys[slot])
				continue;
			auto const& color = editor_colors[slot];
			value = vl::reflection::description::BoxValue(Wide(color.GetHexFormatted() + " / A:" + std::to_string(color.a)));
			break;
		}
		preview->Add(value);
	}
	layout->SetPreviewValues(preview);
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
	editor_colors = baseline.editor_colors;
	RefreshEditorColorPreview();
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
