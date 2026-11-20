#include "workspace_layout.h"
#include "audio_panel.h"
#include "editor_panel.h"
#include "localization.h"
#include "theme_palette.h"
#include "video_panel.h"

#include <AegisubToolbarIcon.h>

#include <algorithm>
#include <memory>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::compositions;

constexpr vl::vint SplitterSize = 6;
// The editor pane holds the wx metadata row, the caption-free numeric row and the
// style/colour button bar above the body, so its minimum must cover them without
// squeezing the body below its own preferred minimum.
constexpr vl::vint EditorMinHeight = 240;
constexpr vl::vint AudioMinHeight = 180;
constexpr vl::vint VideoMinHeight = 320;
constexpr vl::vint GridMinHeight = 140;
constexpr vl::vint VideoMinWidth = 360;
constexpr vl::vint EditorMinWidth = 620;
}

VideoContextMenu::VideoContextMenu() { BindLocalization(*this); }

std::array<vl::presentation::controls::GuiMenuButton *, 6> VideoContextMenu::GetButtons() const {
	return {saveFrame, copyFrame, saveRawFrame, copyRawFrame, copyCoordinates, resetPan};
}

WorkspaceLayout::WorkspaceLayout() {
	video_panel = VideoPanel::Mount(*videoMount);
	audio_panel = AudioPanel::Mount(*audioMount);
	editor_panel = EditorPanel::Mount(*editorSlot);
	auto const& palette = DarkPalette();
	SetMenuMarkerForeground(palette.menu_marker_foreground);
	SetMenuMarkerDisabled(palette.menu_marker_disabled);
	SetToolbarSeparator(palette.toolbar_separator);
	SetSplitterColor(palette.splitter);
	BindLocalization(*this);
	applied_upper_height = workTable->GetRowOption(0).absolute;
	applied_audio_height = audioTable->GetRowOption(0).absolute;
	applied_video_width = mediaTable->GetColumnOption(0).absolute;
	// Native table splitters preserve the Absolute/Percentage contract, but only
	// clamp panes to one pixel. Keep both editing controls and the grid usable.
	for (auto *pane : {workTable, mediaTable, audioTable}) {
		auto config = pane->ConfigChanged.AttachLambda([this, pane](auto *, auto&) {
			if (adjusting)
				return;
			auto const upper_changed = pane == workTable && workTable->GetRowOption(0).absolute != applied_upper_height;
			auto const audio_changed = pane == audioTable && audio_visible && audioTable->GetRowOption(0).absolute != applied_audio_height;
			auto const video_changed = pane == mediaTable && video_visible && mediaTable->GetColumnOption(0).absolute != applied_video_width;
			if (upper_changed)
				(video_visible || audio_visible ? media_height : subtitles_height) = workTable->GetRowOption(0).absolute - (automatic_editor_height ? editor_extra_height : 0);
			else if (audio_changed)
				audio_height = audioTable->GetRowOption(0).absolute;
			else if (video_changed)
				video_width = mediaTable->GetColumnOption(0).absolute;
			ClampSizes();
			if (upper_changed)
				(video_visible || audio_visible ? media_height : subtitles_height) = applied_upper_height - (automatic_editor_height ? editor_extra_height : 0);
			else if (audio_changed)
				audio_height = applied_audio_height;
			else if (video_changed)
				video_width = applied_video_width;
		});
		disconnect.emplace_back([pane, config] { pane->ConfigChanged.Detach(config); });
		auto bounds = pane->CachedBoundsChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
		disconnect.emplace_back([pane, bounds] { pane->CachedBoundsChanged.Detach(bounds); });
	}
	auto *secondary = video_panel->GetSecondaryMount();
	auto secondary_visibility = secondary->VisibleChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([secondary, secondary_visibility] { secondary->VisibleChanged.Detach(secondary_visibility); });
	auto *secondary_bounds = video_panel->GetSecondaryStrip()->GetBoundsComposition();
	auto secondary_minimum = secondary_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([secondary_bounds, secondary_minimum] { secondary_bounds->CachedMinSizeChanged.Detach(secondary_minimum); });
	auto *editor_bounds = editor_panel->GetBoundsComposition();
	auto editor_minimum = editor_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([editor_bounds, editor_minimum] { editor_bounds->CachedMinSizeChanged.Detach(editor_minimum); });
	auto *video_bounds = video_panel->GetBoundsComposition();
	auto video_minimum = video_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([video_bounds, video_minimum] { video_bounds->CachedMinSizeChanged.Detach(video_minimum); });
}

VideoPanelView WorkspaceLayout::GetVideoPanelView() const {
	return video_panel->GetView();
}

vl::presentation::controls::GuiControl *WorkspaceLayout::GetSecondaryMount() const {
	return video_panel->GetSecondaryMount();
}

AudioPanelView WorkspaceLayout::GetAudioPanelView() const {
	return audio_panel->GetView();
}

EditorStatusView WorkspaceLayout::GetStatusView() const {
	return {.labels = {statusAnchor, statusActivity, statusCommand, statusSelection}, .table = statusTable};
}

vl::presentation::controls::GuiControl *WorkspaceLayout::GetEditorMount() const {
	return editor_panel;
}

EditorMounts WorkspaceLayout::GetEditorMounts() const {
	EditorMounts mounts{.grid = gridMount, .toolbar = toolbarMount, .toolbar_flow = mainToolbar, .workspace_table = table, .status = statusMount};
	mounts.status_panel = GetStatusView();
	mounts.edit_menu = editMenu;
	mounts.text_command_buttons = {editTextUndo, editTextRedo, editTextSelectAll};
	mounts.block_move_buttons = {editBlockLeft, editBlockRight};
	mounts.buttons[static_cast<std::size_t>(EditorAction::New)] = mainButton0;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Open)] = mainButton1;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Save)] = mainButton2;
	mounts.buttons[static_cast<std::size_t>(EditorAction::SnapStart)] = mainButton8;
	mounts.buttons[static_cast<std::size_t>(EditorAction::SnapEnd)] = mainButton9;
	mounts.buttons[static_cast<std::size_t>(EditorAction::CancelLoad)] = cancelButton;
	mounts.buttons[static_cast<std::size_t>(EditorAction::SaveAs)] = fileSaveAs;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Undo)] = editUndo;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Redo)] = editRedo;
	mounts.buttons[static_cast<std::size_t>(EditorAction::InsertBefore)] = subtitleInsertBefore;
	mounts.buttons[static_cast<std::size_t>(EditorAction::InsertAfter)] = subtitleInsertAfter;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Delete)] = subtitleDelete;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Duplicate)] = subtitleDuplicate;
	mounts.buttons[static_cast<std::size_t>(EditorAction::MoveUp)] = subtitleMoveUp;
	mounts.buttons[static_cast<std::size_t>(EditorAction::MoveDown)] = subtitleMoveDown;
	mounts.buttons[static_cast<std::size_t>(EditorAction::CopyLines)] = editCopy;
	mounts.buttons[static_cast<std::size_t>(EditorAction::CutLines)] = editCut;
	mounts.buttons[static_cast<std::size_t>(EditorAction::PasteLines)] = editPaste;
	mounts.buttons[static_cast<std::size_t>(EditorAction::PasteOver)] = editPasteOver;
	mounts.buttons[static_cast<std::size_t>(EditorAction::CheckFonts)] = subtitleCheckFonts;
	mounts.toolbar_buttons = {mainButton0, mainButton1, mainButton2, mainButton3, mainButton4, mainButton5, mainButton6, mainButton7, mainButton8, mainButton9, mainButton10, mainButton11, mainButton12, mainButton13, mainButton14, mainButton15, mainButton16, mainButton17, mainButton18, mainButton19, mainButton20, mainButton21, mainButton22, mainButton23, mainButton24, mainButton25, mainButton26, mainButton27, mainButton28};
	mounts.toolbar_images = {mainImage0->GetImageElement().Obj(), mainImage1->GetImageElement().Obj(), mainImage2->GetImageElement().Obj(), mainImage3->GetImageElement().Obj(), mainImage4->GetImageElement().Obj(), mainImage5->GetImageElement().Obj(), mainImage6->GetImageElement().Obj(), mainImage7->GetImageElement().Obj(), mainImage8->GetImageElement().Obj(), mainImage9->GetImageElement().Obj(), mainImage10->GetImageElement().Obj(), mainImage11->GetImageElement().Obj(), mainImage12->GetImageElement().Obj(), mainImage13->GetImageElement().Obj(), mainImage14->GetImageElement().Obj(), mainImage15->GetImageElement().Obj(), mainImage16->GetImageElement().Obj(), mainImage17->GetImageElement().Obj(), mainImage18->GetImageElement().Obj(), mainImage19->GetImageElement().Obj(), mainImage20->GetImageElement().Obj(), mainImage21->GetImageElement().Obj(), mainImage22->GetImageElement().Obj(), mainImage23->GetImageElement().Obj(), mainImage24->GetImageElement().Obj(), mainImage25->GetImageElement().Obj(), mainImage26->GetImageElement().Obj(), mainImage27->GetImageElement().Obj(), mainImage28->GetImageElement().Obj()};
	mounts.navigation_buttons = {subtitleSelectionBack, subtitleSelectionForward, subtitleSelectionAnchor, subtitleLinePrevious, subtitleLineNext};
	mounts.sort_menus = {subtitleSortAll, subtitleSortSelected};
	mounts.sort_buttons[0] = {subtitleSortAllStart, subtitleSortAllEnd, subtitleSortAllStyle, subtitleSortAllActor, subtitleSortAllEffect, subtitleSortAllLayer, subtitleSortAllText, subtitleSortAllTextStripped, subtitleSortAllTextLength, subtitleSortAllTextStrippedLength};
	mounts.sort_buttons[1] = {subtitleSortSelectedStart, subtitleSortSelectedEnd, subtitleSortSelectedStyle, subtitleSortSelectedActor, subtitleSortSelectedEffect, subtitleSortSelectedLayer, subtitleSortSelectedText, subtitleSortSelectedTextStripped, subtitleSortSelectedTextLength, subtitleSortSelectedTextStrippedLength};
	editor_panel->PopulateMounts(mounts);
	return mounts;
}

WorkspaceMenuView WorkspaceLayout::GetMenuView() {
	return {
		.bar = mainMenuBar,
		.aspect_menu = mediaVideoAspectMenu,
		.top_level = {{"File", fileMenu}, {"Edit", editMenu}, {"Subtitle", subtitleMenu}, {"Timing", timingMenu}, {"Video", videoMenu}, {"Audio", audioMenu}, {"Automation", automationMenu}, {"View", viewMenu}, {"Help", helpMenu}},
		.editor_items = {{"app/log", helpItem9},
						 {"app/options", appPreferences},
						 {"app/language", appLanguage},
						 {"subtitle/close", fileClose},
						 {"app/exit", fileExit},
						 {"grid/tags/show", gridTagsShow},
						 {"grid/tags/simplify", gridTagsSimplify},
						 {"grid/tags/hide", gridTagsHide},
						 {"subtitle/new", fileNew},
						 {"subtitle/open", fileOpen},
						 {"subtitle/open/charset", fileUnbound0},
						 {"subtitle/open/autosave", fileUnbound2},
						 {"subtitle/save", fileSave},
						 {"subtitle/save/as", fileSaveAs},
						 {"subtitle/properties", fileUnbound4},
						 {"tool/font_collector", fileUnbound6},
						 {"tool/font_usage_inventory", fontUsageInventory},
						 {"tool/font_portability_audit", fontPortabilityAudit},
						 {"tool/export", fileUnbound3},
						 {"tool/style/manager", subtitleUnbound0},
						 {"tool/line/select", subtitleSelectLines},
						 {"tool/time/postprocess", timingPostProcessor},
						 {"tool/time/kanji", timingKaraokeCopier},
						 {"tool/style/assistant", subtitleUnbound1},
						 {"tool/translation_assistant", subtitleUnbound2},
						 {"tool/resampleres", subtitleUnbound3},
						 {"subtitle/spellcheck", subtitleUnbound4},
						 {"time/shift", timingUnbound0},
						 {"subtitle/attachment", fileAttachments},
						 {"subtitle/attachment", subtitleAttachments},
						 {"edit/undo", editUndo},
						 {"edit/redo", editRedo},
						 {"edit/line/cut", editCut},
						 {"edit/line/copy", editCopy},
						 {"edit/line/paste", editPaste},
						 {"edit/line/paste/over", editPasteOver},
						 {"subtitle/find", editUnbound0},
						 {"subtitle/find/next", editUnbound1},
						 {"subtitle/find/all", editUnbound2},
						 {"edit/find_replace", editUnbound3},
						 {"subtitle/insert/before", subtitleInsertBefore},
						 {"subtitle/insert/after", subtitleInsertAfter},
						 {"subtitle/insert/before/videotime", subtitleInsertBeforeVideoTime},
						 {"subtitle/insert/after/videotime", subtitleInsertAfterVideoTime},
						 {"edit/line/duplicate", subtitleDuplicate},
						 {"edit/line/delete", subtitleDelete},
						 {"edit/line/join/concatenate", subtitleJoinConcatenate},
						 {"edit/line/join/keep_first", subtitleJoinKeepFirst},
						 {"edit/line/join/as_karaoke", subtitleJoinKaraoke},
						 {"edit/line/join/with_line_breaks", subtitleJoinLineBreaks},
						 {"edit/line/recombine", subtitleRecombine},
						 {"grid/selection/back", subtitleSelectionBack},
						 {"grid/selection/forward", subtitleSelectionForward},
						 {"grid/selection/anchor", subtitleSelectionAnchor},
						 {"grid/line/prev", subtitleLinePrevious},
						 {"grid/line/next", subtitleLineNext},
						 {"edit/line/split/by_karaoke", subtitleSplitKaraoke},
						 {"grid/swap", subtitleSwap},
						 {"edit/line/split/by_whitespace", subtitleSplitWhitespace},
						 {"edit/line/split/estimate", subtitleSplitEstimate},
						 {"edit/line/split/preserve", subtitleSplitPreserve},
						 {"edit/line/split/video", subtitleSplitVideo},
						 {"edit/line/split/before", subtitleSplitBefore},
						 {"edit/line/split/after", subtitleSplitAfter},
						 {"subtitle/select/all", subtitleSelectAll},
						 {"grid/fold/create", subtitleFoldCreate},
						 {"grid/fold/toggle", subtitleFoldToggle},
						 {"grid/fold/expand", subtitleFoldExpand},
						 {"grid/fold/collapse", subtitleFoldCollapse},
						 {"grid/fold/clear", subtitleFoldClear},
						 {"grid/fold/expand/all", subtitleFoldExpandAll},
						 {"grid/fold/collapse/all", subtitleFoldCollapseAll},
						 {"grid/fold/clear/all", subtitleFoldClearAll},
						 {"grid/sort/start", subtitleSortAllStart},
						 {"grid/sort/end", subtitleSortAllEnd},
						 {"grid/sort/style", subtitleSortAllStyle},
						 {"grid/sort/actor", subtitleSortAllActor},
						 {"grid/sort/effect", subtitleSortAllEffect},
						 {"grid/sort/layer", subtitleSortAllLayer},
						 {"grid/sort/text", subtitleSortAllText},
						 {"grid/sort/text_stripped", subtitleSortAllTextStripped},
						 {"grid/sort/text_length", subtitleSortAllTextLength},
						 {"grid/sort/text_stripped_length", subtitleSortAllTextStrippedLength},
						 {"grid/sort/start/selected", subtitleSortSelectedStart},
						 {"grid/sort/end/selected", subtitleSortSelectedEnd},
						 {"grid/sort/style/selected", subtitleSortSelectedStyle},
						 {"grid/sort/actor/selected", subtitleSortSelectedActor},
						 {"grid/sort/effect/selected", subtitleSortSelectedEffect},
						 {"grid/sort/layer/selected", subtitleSortSelectedLayer},
						 {"grid/sort/text/selected", subtitleSortSelectedText},
						 {"grid/sort/text_stripped/selected", subtitleSortSelectedTextStripped},
						 {"grid/sort/text_length/selected", subtitleSortSelectedTextLength},
						 {"grid/sort/text_stripped_length/selected", subtitleSortSelectedTextStrippedLength},
						 {"grid/move/up", subtitleMoveUp},
						 {"grid/move/down", subtitleMoveDown},
						 {"gacui/tool/check-fonts", subtitleCheckFonts},
						 {"time/continuous/start", timingContinuousStart},
						 {"time/continuous/end", timingContinuousEnd},
						 {"time/snap/start_video", timingSnapStart},
						 {"time/snap/end_video", timingSnapEnd},
						 {"time/frame/current", timingFrameCurrent},
						 {"time/snap/scene", timingSnapScene}},
		.media_items = {{"app/toggle/toolbar", appToggleToolbar}, {"subtitle/open/video", fileUnbound1}, {"time/lead/both", timingLeadBoth}, {"app/about", helpItem8}, {"help/contents", helpItem0}, {"help/changelog", helpItem1}, {"help/video", helpItem2}, {"help/website", helpItem3}, {"help/bugs", helpItem5}, {"audio/open", mediaAudioOpen}, {"audio/open/video", mediaAudioFromVideo}, {"audio/open/blank", mediaAudioBlank}, {"audio/open/noise", mediaAudioNoise}, {"audio/save/clip", mediaAudioSaveClip}, {"audio/close", mediaAudioClose}, {"gacui/audio/cancel-open", mediaGacuiAudioCancelOpen}, {"audio/play/line", mediaAudioPlayLine}, {"audio/play/current", mediaAudioPlayCurrent}, {"audio/play/selection", mediaAudioPlaySelection}, {"audio/play/toggle", mediaAudioPlayToggle}, {"audio/play/to_end", mediaAudioPlayToEnd}, {"audio/play/selection/before", mediaAudioPlaySelectionBefore}, {"audio/play/selection/after", mediaAudioPlaySelectionAfter}, {"audio/play/selection/begin", mediaAudioPlaySelectionBegin}, {"audio/play/selection/end", mediaAudioPlaySelectionEnd}, {"audio/commit", mediaAudioCommit}, {"audio/commit/stay", mediaAudioCommitStay}, {"audio/commit/next", mediaAudioCommitNext}, {"audio/commit/default", mediaAudioCommitDefault}, {"time/next", mediaTimeNext}, {"time/prev", mediaTimePrev}, {"time/lead/in", mediaTimeLeadIn}, {"time/lead/out", mediaTimeLeadOut}, {"time/start/decrease", mediaTimeStartDecrease}, {"time/length/decrease", mediaTimeLengthDecrease}, {"time/length/decrease/shift", mediaTimeLengthDecreaseShift}, {"time/start/increase", mediaTimeStartIncrease}, {"time/length/increase", mediaTimeLengthIncrease}, {"time/length/increase/shift", mediaTimeLengthIncreaseShift}, {"audio/scroll/left", mediaAudioScrollLeft}, {"audio/scroll/right", mediaAudioScrollRight}, {"audio/go_to", mediaAudioGoTo}, {"audio/opt/autocommit", mediaAudioOptAutocommit}, {"audio/opt/autonext", mediaAudioOptAutonext}, {"audio/opt/autoscroll", mediaAudioOptAutoscroll}, {"audio/opt/vertical_link", mediaAudioOptVerticalLink}, {"app/toggle/global_hotkeys", mediaAppToggleGlobalHotkeys}, {"gacui/audio/play-applied-line", mediaGacuiAudioPlayAppliedLine}, {"audio/stop", mediaAudioStop}, {"gacui/audio/pan-left", mediaGacuiAudioPanLeft}, {"gacui/audio/pan-right", mediaGacuiAudioPanRight}, {"gacui/audio/zoom-in", mediaGacuiAudioZoomIn}, {"gacui/audio/zoom-out", mediaGacuiAudioZoomOut}, {"gacui/audio/fit-selection", mediaGacuiAudioFitSelection}, {"audio/view/spectrum", mediaAudioViewSpectrum}, {"audio/view/waveform", mediaAudioViewWaveform}, {"audio/opt/spectrum", mediaAudioOptSpectrum}, {"video/open", mediaVideoOpen}, {"video/secondary_subtitles/open", mediaVideoSecondaryOpen}, {"video/secondary_subtitles/open/from_video", mediaVideoSecondaryFromVideo}, {"video/secondary_subtitles/current", mediaVideoSecondaryCurrent}, {"video/secondary_subtitles/reload", mediaVideoSecondaryReload}, {"video/secondary_subtitles/cancel", mediaVideoSecondaryCancel}, {"video/secondary_subtitles/toggle", mediaVideoSecondaryToggle}, {"video/open/dummy", mediaVideoDummy}, {"video/ar/default", mediaVideoAspectDefault}, {"video/ar/full", mediaVideoAspectFull}, {"video/ar/wide", mediaVideoAspectWide}, {"video/ar/cinematic", mediaVideoAspectCinematic}, {"video/ar/custom", mediaVideoAspectCustom}, {"video/details", mediaVideoDetails}, {"video/close", mediaVideoClose}, {"video/jump", mediaVideoJump}, {"video/frame/prev/large", mediaVideoFastJumpBackward}, {"video/frame/next/large", mediaVideoFastJumpForward}, {"video/jump/start", mediaVideoJumpStart}, {"video/jump/end", mediaVideoJumpEnd}, {"timecode/open", mediaTimecodeOpen}, {"timecode/save", mediaTimecodeSave}, {"timecode/close", mediaTimecodeClose}, {"video/keyframes/generate", mediaVideoKeyframesGenerate}, {"keyframe/open", mediaKeyframeOpen}, {"keyframe/save", mediaKeyframeSave}, {"keyframe/close", mediaKeyframeClose}, {"video/zoom/50", mediaVideoZoom50}, {"video/zoom/100", mediaVideoZoom100}, {"video/zoom/200", mediaVideoZoom200}, {"video/opt/scale_with_dpi", mediaVideoScaleWithDpi}, {"video/show_overscan", mediaVideoOverscan}, {"video/pan_reset", mediaVideoPanReset}, {"app/display/subs", mediaAppDisplaySubs}, {"app/display/audio_subs", mediaAppDisplayAudioSubs}, {"app/display/video_subs", mediaAppDisplayVideoSubs}, {"app/display/full", mediaAppDisplayFull}, {"video/detach", mediaVideoDetach}},
		.secondary_sources_menu = mediaVideoSecondarySources,
		.recent_menus = {{"Subtitle", subtitleRecent}, {"Timecodes", mediaTimecodeRecent}, {"Keyframes", mediaKeyframeRecent}, {"Audio", mediaAudioRecent}, {"Video", mediaVideoRecent}},
		.set_recent_items = [this](std::string const& type, std::vector<WorkspaceRecentItem> const& items) {
			ClearRecentItems(vl::atow(type.c_str()));
			for (auto const& item : items)
				AddRecentItem(vl::atow(type.c_str()), vl::WString(item.label.c_str()), vl::WString(item.alt.c_str()), item.enabled,
							  vl::Func<void()>{item.execute}); },
		.set_recent_enabled = [this](std::string const& type, bool enabled) { SetRecentEnabled(vl::atow(type.c_str()), enabled); },
		.set_secondary_source_items = [this](std::vector<WorkspaceRecentItem> const& items) {
			ClearSecondarySourceItems();
			for (auto const& item : items)
				AddSecondarySourceItem(vl::WString(item.label.c_str()), item.enabled, item.checked, vl::Func<void()>{item.execute});
			std::size_t captions = 0;
			auto elide = [&](auto&& visit, GuiGraphicsComposition *composition) -> void {
				auto *button = dynamic_cast<vl::presentation::controls::GuiToolstripButton *>(composition->GetRelatedControl());
				auto *label = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj());
				if (button && label && label->GetText() == button->GetText()) {
					// A full path must not become the bounded popup's minimum width.
					label->SetEllipse(true);
					++captions;
				}
				for (vl::vint index = 0; index < composition->Children().Count(); ++index)
					visit(visit, composition->Children().Get(index));
			};
			elide(elide, secondarySourceScroll->GetBoundsComposition());
			if (captions != items.size())
				throw vl::Error(L"Every source menu item must expose its stock caption.");
			auto *popup = mediaVideoSecondarySources->GetToolstripSubMenu();
			popup->GetBoundsComposition()->ForceCalculateSizeImmediately();
			mediaVideoSecondarySources->SetPreferredMenuClientSize(popup->GetBoundsComposition()->GetCachedMinSize()); }};
}

void WorkspaceLayout::SetAutomationItems(std::vector<AutomationMacroRow> const& rows, std::function<void(std::string const&)> const& execute) {
	ClearAutomationItems();
	for (auto const& row : rows)
		AddAutomationItem(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(row.name.data()), static_cast<vl::vint>(row.name.size()))), row.enabled, row.checked, vl::Func<void()>{[execute, id = row.id] { execute(id); }});
}

std::map<std::string, vl::presentation::compositions::GuiBoundsComposition *, std::less<>> WorkspaceLayout::GetMenuSelectionMarks() const {
	return {
		{"grid/tags/show", gridTagsShowMark},
		{"grid/tags/simplify", gridTagsSimplifyMark},
		{"grid/tags/hide", gridTagsHideMark},
		{"audio/opt/autocommit", mediaAudioOptAutocommitMark},
		{"audio/opt/autonext", mediaAudioOptAutonextMark},
		{"audio/opt/autoscroll", mediaAudioOptAutoscrollMark},
		{"audio/opt/vertical_link", mediaAudioOptVerticalLinkMark},
		{"app/toggle/global_hotkeys", mediaAppToggleGlobalHotkeysMark},
		{"audio/view/spectrum", mediaAudioViewSpectrumMark},
		{"audio/view/waveform", mediaAudioViewWaveformMark},
		{"audio/opt/spectrum", mediaAudioOptSpectrumMark},
		{"app/display/subs", mediaAppDisplaySubsMark},
		{"app/display/audio_subs", mediaAppDisplayAudioSubsMark},
		{"app/display/video_subs", mediaAppDisplayVideoSubsMark},
		{"app/display/full", mediaAppDisplayFullMark},
		{"video/detach", mediaVideoDetachMark},
		{"video/secondary_subtitles/toggle", mediaVideoSecondaryToggleMark},
		{"video/zoom/50", mediaVideoZoom50Mark},
		{"video/zoom/100", mediaVideoZoom100Mark},
		{"video/zoom/200", mediaVideoZoom200Mark},
		{"video/opt/scale_with_dpi", mediaVideoScaleWithDpiMark},
		{"video/show_overscan", mediaVideoOverscanMark}};
}

WorkspaceLayout::~WorkspaceLayout() {
	for (auto const& detach : disconnect)
		detach();
}

vl::vint WorkspaceLayout::GetEditorMinimumHeight() const {
	return std::max(EditorMinHeight + editor_extra_height, editor_panel->GetBoundsComposition()->GetCachedMinSize().y);
}

Size WorkspaceLayout::GetVideoMinimumSize() const {
	auto const controls = video_panel->GetBoundsComposition()->GetCachedMinSize();
	auto const secondary_height = GetSecondaryMount()->GetVisible() ? video_panel->GetSecondaryStrip()->GetBoundsComposition()->GetCachedMinSize().y : vl::vint{0};
	return Size(std::max(VideoMinWidth, controls.x), std::max(VideoMinHeight + secondary_height, controls.y));
}

void WorkspaceLayout::ClampSizes() {
	if (adjusting)
		return;
	adjusting = true;
	auto const editor_min = GetEditorMinimumHeight();
	auto const video_min = GetVideoMinimumSize();
	auto height = workTable->GetCachedBounds().Height();
	if (height > 0) {
		auto minimum = std::max(video_visible ? video_min.y : vl::vint{0},
								editor_min + (audio_visible ? AudioMinHeight + SplitterSize : 0));
		auto const preferred = video_visible || audio_visible ? media_height : subtitles_height;
		auto const requested = preferred + (automatic_editor_height ? editor_extra_height : 0);
		auto upper = std::clamp(requested, minimum,
								std::max(minimum, height - SplitterSize - GridMinHeight));
		workTable->SetRowOption(0, GuiCellOption::AbsoluteOption(upper));
		if (audio_visible) {
			auto audio = std::clamp(audio_height, AudioMinHeight,
									std::max(AudioMinHeight, upper - SplitterSize - editor_min));
			audioTable->SetRowOption(0, GuiCellOption::AbsoluteOption(audio));
		}
	}
	auto width = mediaTable->GetCachedBounds().Width();
	if (video_visible && width > 0) {
		auto video = std::clamp(video_width, video_min.x,
								std::max(video_min.x, width - SplitterSize - EditorMinWidth));
		mediaTable->SetColumnOption(0, GuiCellOption::AbsoluteOption(video));
	}
	applied_upper_height = workTable->GetRowOption(0).absolute;
	applied_audio_height = audioTable->GetRowOption(0).absolute;
	applied_video_width = mediaTable->GetColumnOption(0).absolute;
	adjusting = false;
}

void WorkspaceLayout::SetMediaVisible(bool video, bool audio) {
	if (video == video_visible && audio == audio_visible)
		return;
	adjusting = true;
	video_visible = video;
	audio_visible = audio;
	videoCell->SetVisible(video);
	videoMount->SetVisible(video);
	videoSplitter->SetVisible(video);
	mediaTable->SetColumnOption(0, GuiCellOption::AbsoluteOption(video ? video_width : 0));
	mediaTable->SetCellPadding(video ? SplitterSize : 0);
	audioCell->SetVisible(audio);
	audioMount->SetVisible(audio);
	audioSplitter->SetVisible(audio);
	audioTable->SetRowOption(0, GuiCellOption::AbsoluteOption(audio ? audio_height : 0));
	audioTable->SetCellPadding(audio ? SplitterSize : 0);
	adjusting = false;
	ClampSizes();
}

void WorkspaceLayout::SetEditorExtraHeight(vl::vint extra) {
	extra = std::max<vl::vint>(extra, 0);
	if (extra == editor_extra_height)
		return;
	editor_extra_height = extra;
	ClampSizes();
}

void WorkspaceLayout::SetEditorPreferredHeight(vl::vint height) {
	automatic_editor_height = height < 0;
	media_height = automatic_editor_height ? 480 : height;
	subtitles_height = automatic_editor_height ? 210 : height;
	ClampSizes();
}

Size WorkspaceLayout::GetRequestedVideoPaneSize(Size viewport) const {
	auto const minimum = GetVideoMinimumSize();
	auto const pane = video_panel->GetBoundsComposition()->GetCachedBounds().GetSize();
	auto const view = video_panel->GetViewport()->GetViewSize();
	auto const padding = Size(pane.x - view.x, pane.y - view.y);
	return Size(std::max(minimum.x, viewport.x + padding.x + 1),
				std::max(minimum.y, viewport.y + padding.y + 1));
}

Size WorkspaceLayout::GetRequestedWorkspaceSize(Size viewport) const {
	auto const pane = GetRequestedVideoPaneSize(viewport);
	auto const editor = GetEditorMinimumHeight() + (audio_visible ? AudioMinHeight + SplitterSize : 0);
	auto const outside = table->GetCachedBounds().Height() - workTable->GetCachedBounds().Height();
	auto const horizontal_outside = table->GetCachedBounds().Width() - mediaTable->GetCachedBounds().Width();
	return Size(pane.x + SplitterSize + EditorMinWidth + horizontal_outside, std::max(pane.y, editor) + SplitterSize + GridMinHeight + outside);
}

void WorkspaceLayout::SetVideoViewportSize(Size size) {
	auto const pane = GetRequestedVideoPaneSize(size);
	adjusting = true;
	video_width = pane.x;
	if (automatic_editor_height)
		media_height = pane.y - editor_extra_height;
	if (video_visible)
		mediaTable->SetColumnOption(0, GuiCellOption::AbsoluteOption(video_width));
	adjusting = false;
	ClampSizes();
}
}
