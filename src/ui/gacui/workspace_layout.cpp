#include "workspace_layout.h"
#include "localization.h"
#include "theme_palette.h"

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
	auto viewport = std::unique_ptr<VideoScrollContainer, decltype(&SafeDeleteControl)>(new VideoScrollContainer, SafeDeleteControl);
	viewport->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	viewport->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
	if (!videoViewportMount->AddChild(viewport.get()))
		throw vl::Error(L"Video viewport must attach to its XML mount.");
	video_viewport = viewport.release();
	auto const& palette = DarkPalette();
	SetMenuMarkerForeground(palette.menu_marker_foreground);
	SetMenuMarkerDisabled(palette.menu_marker_disabled);
	SetToolbarSeparator(palette.toolbar_separator);
	SetSplitterColor(palette.splitter);
	BindLocalization(*this);
	auto theme_factory = theme::GetCurrentTheme()->CreateStyle(theme::ThemeName::ToolstripButton);
	for (auto *button : {videoVisualNone, videoVisualDrag, videoVisualClip, videoVisualMove, videoAutoscroll, audioToggleLink, audioToggleAutoCommit, audioToggleAutoNext, audioToggleAutoScroll, audioToggleSpectrum, audioToggleMedusa}) {
		bool const visual = button == videoVisualNone || button == videoVisualDrag || button == videoVisualClip || button == videoVisualMove;
		auto const inset = visual ? Margin(5, 5, 5, 5) : button == videoAutoscroll ? Margin(4, 5, 4, 5)
																				   : Margin(4, 4, 4, 4);
		button->SetControlTemplate([theme_factory, inset](vl::reflection::description::Value const& value) -> templates::GuiControlTemplate * {
			auto *theme = dynamic_cast<templates::GuiToolstripButtonTemplate *>(theme_factory(value));
			if (!theme)
				throw vl::Error(L"Workspace requires a toolstrip button theme.");
			auto *layout = new generated::ToolbarIconButtonTemplate;
			layout->SetIconInset(inset);
			layout->InstallTheme(theme);
			return layout;
		});
	}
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
	auto secondary_visibility = secondaryDisplay->VisibleChanged.AttachLambda([this](auto *, auto&) {
		secondaryCell->SetMinSizeLimitation(secondaryDisplay->GetVisible() ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
		ClampSizes();
	});
	disconnect.emplace_back([this, secondary_visibility] { secondaryDisplay->VisibleChanged.Detach(secondary_visibility); });
	auto *secondary_bounds = secondaryStrip->GetBoundsComposition();
	auto secondary_minimum = secondary_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([secondary_bounds, secondary_minimum] { secondary_bounds->CachedMinSizeChanged.Detach(secondary_minimum); });
	auto *editor_bounds = editorMount->GetBoundsComposition();
	auto editor_minimum = editor_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([editor_bounds, editor_minimum] { editor_bounds->CachedMinSizeChanged.Detach(editor_minimum); });
	auto *rail_scroll_bounds = videoVisualScroll->GetBoundsComposition();
	auto *rail_viewport = videoVisualScroll->TypedControlTemplateObject(true)->GetContainerComposition();
	for (auto *composition : {static_cast<GuiGraphicsComposition *>(videoVisualRails), static_cast<GuiGraphicsComposition *>(rail_scroll_bounds), rail_viewport}) {
		auto bounds = composition->CachedBoundsChanged.AttachLambda([this](auto *, auto&) { UpdateVideoToolsMinimum(); });
		disconnect.emplace_back([composition, bounds] { composition->CachedBoundsChanged.Detach(bounds); });
		auto minimum = composition->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { UpdateVideoToolsMinimum(); });
		disconnect.emplace_back([composition, minimum] { composition->CachedMinSizeChanged.Detach(minimum); });
	}
	auto *rail_scrollbar = videoVisualScroll->GetVerticalScroll();
	if (!rail_scrollbar)
		throw vl::Error(L"Visual tool rails require a vertical scrollbar.");
	auto scrollbar_visibility = rail_scrollbar->VisibleChanged.AttachLambda([this](auto *, auto&) { UpdateVideoToolsMinimum(); });
	disconnect.emplace_back([rail_scrollbar, scrollbar_visibility] { rail_scrollbar->VisibleChanged.Detach(scrollbar_visibility); });
	auto scrollbar_small_move = rail_scrollbar->SmallMoveChanged.AttachLambda([this](auto *, auto&) { UpdateVideoToolsMinimum(); });
	disconnect.emplace_back([rail_scrollbar, scrollbar_small_move] { rail_scrollbar->SmallMoveChanged.Detach(scrollbar_small_move); });
	auto *scrollbar_bounds = rail_scrollbar->GetBoundsComposition();
	auto scrollbar_minimum = scrollbar_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { UpdateVideoToolsMinimum(); });
	disconnect.emplace_back([scrollbar_bounds, scrollbar_minimum] { scrollbar_bounds->CachedMinSizeChanged.Detach(scrollbar_minimum); });
	UpdateVideoToolsMinimum();
	auto *video_bounds = videoContent->GetBoundsComposition();
	auto video_minimum = video_bounds->CachedMinSizeChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
	disconnect.emplace_back([video_bounds, video_minimum] { video_bounds->CachedMinSizeChanged.Detach(video_minimum); });
}

VideoPanelView WorkspaceLayout::GetVideoPanelView() const {
	return {
		.content = videoContent,
		.play = videoPlay,
		.play_line = videoPlayLine,
		.stop = videoStop,
		.autoscroll = videoAutoscroll,
		.secondary_subtitles = videoSecondarySubtitles,
		.seek = videoSeek,
		.frame_up = videoFrameUp,
		.frame_down = videoFrameDown,
		.frame_number = videoFrameNumber,
		.frame_time = videoFrameTime,
		.relative_time = videoRelativeTime,
		.zoom = videoZoom,
		.zoom_items = videoZoomItems,
		.zoom_editor = videoZoomEditor,
		.display = video_viewport->GetCanvas(),
		.image_scroll = video_viewport,
		.visual_tools = {videoVisualNone, videoVisualDrag, videoVisualClip, videoVisualRotateZ, videoVisualRotateXY, videoVisualScale, videoVisualShear, videoVisualVectorClip, videoVisualMeasure},
		.visual_move = videoVisualMove,
		.visual_normalize = {videoVisualNormalizeX, videoVisualNormalizeY},
		.visual_images = {videoVisualImage0.Obj(), videoVisualImage1.Obj(), videoVisualImage2.Obj(), videoVisualImage3.Obj(), videoVisualImage4.Obj(), videoVisualImage5.Obj(), videoVisualImage6.Obj(), videoVisualImage7.Obj(), videoVisualImage8.Obj(), videoVisualImage9.Obj(), videoVisualImage10.Obj(), videoVisualImage11.Obj()},
		.visual_labels = {videoVisualLabel0, videoVisualLabel1, videoVisualLabel2, videoVisualLabel3, videoVisualLabel4, videoVisualLabel5, videoVisualLabel6, videoVisualLabel7, videoVisualLabel8, videoVisualLabel9, videoVisualLabel10, videoVisualLabel11},
		.motion_track = videoMotionTrack,
		.motion_track_image = videoMotionTrackImage.Obj(),
		.motion_track_label = videoMotionTrackLabel,
		.geometry_linking = videoGeometryLinking,
		.geometry_linking_image = videoGeometryLinkingImage.Obj(),
		.geometry_linking_label = videoGeometryLinkingLabel,
		.visual_vector_toolbar = videoVisualVectorToolbar,
		.visual_vector_modes = {videoVisualVectorDrag, videoVisualVectorLine, videoVisualVectorBicubic, videoVisualVectorConvert, videoVisualVectorInsert, videoVisualVectorRemove, videoVisualVectorFreehand, videoVisualVectorFreehandSmooth, videoVisualVectorMove},
		.visual_vector_images = {videoVisualVectorImage0.Obj(), videoVisualVectorImage1.Obj(), videoVisualVectorImage2.Obj(), videoVisualVectorImage3.Obj(), videoVisualVectorImage4.Obj(), videoVisualVectorImage5.Obj(), videoVisualVectorImage6.Obj(), videoVisualVectorImage7.Obj(), videoVisualVectorImage8.Obj()},
		.visual_vector_labels = {videoVisualVectorLabel0, videoVisualVectorLabel1, videoVisualVectorLabel2, videoVisualVectorLabel3, videoVisualVectorLabel4, videoVisualVectorLabel5, videoVisualVectorLabel6, videoVisualVectorLabel7, videoVisualVectorLabel8},
		.visual_measure_toolbar = videoVisualMeasureToolbar,
		.visual_measure_modes = {videoVisualMeasureSegment, videoVisualMeasurePerspective},
		.visual_measure_actions = {videoVisualMeasureClearGuides, videoVisualMeasureUseCurrent, videoVisualMeasureFitText, videoVisualMeasureBestFit, videoVisualMeasureFaxFrzOnly, videoVisualMeasureApply, videoVisualMeasureClearTarget},
		.visual_measure_images = {videoVisualMeasureImage0.Obj(), videoVisualMeasureImage1.Obj(), videoVisualMeasureImage2.Obj(), videoVisualMeasureImage3.Obj(), videoVisualMeasureImage4.Obj(), videoVisualMeasureImage5.Obj(), videoVisualMeasureImage6.Obj(), videoVisualMeasureImage7.Obj(), videoVisualMeasureImage8.Obj()},
		.visual_measure_labels = {videoVisualMeasureLabel0, videoVisualMeasureLabel1, videoVisualMeasureLabel2, videoVisualMeasureLabel3, videoVisualMeasureLabel4, videoVisualMeasureLabel5, videoVisualMeasureLabel6, videoVisualMeasureLabel7, videoVisualMeasureLabel8},
		.buttons = {videoOpen, videoPrevious, videoNext, videoClose, videoCancelOpen, videoChooseTrack, videoPlay, videoPlayLine, videoStop},
		.images = {videoImage0.Obj(), videoImage1.Obj(), videoImage2.Obj(), videoImage3.Obj(), videoImage4.Obj()},
		.tracks = videoTracks,
		.track_items = videoTrackItems,
		.status = videoStatus,
		.activity = videoActivity,
		.transport_status = videoTransportStatus};
}

AudioPanelView WorkspaceLayout::GetAudioPanelView() const {
	return {
		.buttons = {audioOpen, audioPlayLine, audioStop, audioClose, audioCancelOpen, audioChooseTrack, audioZoomIn, audioZoomOut, audioFitLine, audioPlaySelection, audioPanLeft, audioPanRight, audioToggleSpectrum, audioPrevious, audioNext, audioPlayBefore, audioPlayAfter, audioPlayBegin, audioPlayEnd, audioPlayToEnd, audioLeadIn, audioLeadOut, audioCommit, audioToggleAutoCommit, audioToggleAutoNext, audioToggleAutoScroll, audioToggleLink, audioSpectrumOptions, audioToggleMedusa},
		.tracks = audioTracks,
		.track_items = audioTrackItems,
		.status = audioStatus,
		.activity = audioActivity,
		.volume = audioVolume,
		.amplitude = audioAmplitude,
		.horizontal_zoom = audioHorizontalZoom,
		.scrollbar = audioScrollbar,
		.display = audioDisplay,
		.images = {audioImage0.Obj(), audioImage1.Obj(), audioImage2.Obj(), audioImage3.Obj(), audioImage4.Obj(), audioImage5.Obj(), audioImage6.Obj(), audioImage7.Obj(), audioImage8.Obj(), audioImage9.Obj(), audioImage10.Obj(), audioImage11.Obj(), audioImage12.Obj(), audioImage13.Obj(), audioImage14.Obj(), audioImage15.Obj(), audioImage16.Obj(), audioImage17.Obj(), audioImage18.Obj(), audioImage19.Obj(), audioImage20.Obj()},
		.toolbar = audioToolbar,
		.slider_group = audioSliderGroup,
		.toolbar_buttons = {audioPrevious, audioNext, audioPlaySelection, audioPlayLine, audioStop, audioPlayBefore, audioPlayAfter, audioPlayBegin, audioPlayEnd, audioPlayToEnd, audioLeadIn, audioLeadOut, audioCommit, audioFitLine, audioToggleAutoCommit, audioToggleAutoNext, audioToggleAutoScroll, audioToggleSpectrum, audioToggleMedusa, audioKaraoke},
		.separators = {audioSeparator0, audioSeparator1, audioSeparator2, audioSeparator3, audioSeparator4},
		.table = audioPanelTable,
		.track_row = audioTrackRow,
		.activity_row = audioActivityRow};
}

EditorStatusView WorkspaceLayout::GetStatusView() const {
	return {.labels = {statusAnchor, statusActivity, statusCommand, statusSelection}, .table = statusTable};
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
	mounts.toolbar_images = {mainImage0.Obj(), mainImage1.Obj(), mainImage2.Obj(), mainImage3.Obj(), mainImage4.Obj(), mainImage5.Obj(), mainImage6.Obj(), mainImage7.Obj(), mainImage8.Obj(), mainImage9.Obj(), mainImage10.Obj(), mainImage11.Obj(), mainImage12.Obj(), mainImage13.Obj(), mainImage14.Obj(), mainImage15.Obj(), mainImage16.Obj(), mainImage17.Obj(), mainImage18.Obj(), mainImage19.Obj(), mainImage20.Obj(), mainImage21.Obj(), mainImage22.Obj(), mainImage23.Obj(), mainImage24.Obj(), mainImage25.Obj(), mainImage26.Obj(), mainImage27.Obj(), mainImage28.Obj()};
	mounts.navigation_buttons = {subtitleSelectionBack, subtitleSelectionForward, subtitleSelectionAnchor, subtitleLinePrevious, subtitleLineNext};
	mounts.sort_menus = {subtitleSortAll, subtitleSortSelected};
	mounts.sort_buttons[0] = {subtitleSortAllStart, subtitleSortAllEnd, subtitleSortAllStyle, subtitleSortAllActor, subtitleSortAllEffect, subtitleSortAllLayer, subtitleSortAllText, subtitleSortAllTextStripped, subtitleSortAllTextLength, subtitleSortAllTextStrippedLength};
	mounts.sort_buttons[1] = {subtitleSortSelectedStart, subtitleSortSelectedEnd, subtitleSortSelectedStyle, subtitleSortSelectedActor, subtitleSortSelectedEffect, subtitleSortSelectedLayer, subtitleSortSelectedText, subtitleSortSelectedTextStripped, subtitleSortSelectedTextLength, subtitleSortSelectedTextStrippedLength};
	mounts.buttons[static_cast<std::size_t>(EditorAction::Apply)] = editApply;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Discard)] = editDiscard;
	mounts.panel = {
		.body = editBody,
		.start = editStart,
		.end = editEnd,
		.duration = editDuration,
		.comment = editComment,
		.style = editStyle,
		.style_items = editStyleItems,
		.style_edit = editStyleEdit,
		.actor_combo = editActorCombo,
		.actor_items = editActorItems,
		.actor = editActor,
		.effect_combo = editEffectCombo,
		.effect_items = editEffectItems,
		.effect = editEffect,
		.layer = editLayer,
		.margins = {editMargin0, editMargin1, editMargin2},
		.char_count = editCharCount,
		.button_images = {editImage0.Obj(), editImage1.Obj(), editImage2.Obj(), editImage3.Obj(), editImage4.Obj(), editImage5.Obj(), editImage6.Obj(), editImage7.Obj(), editImage8.Obj(), editImage9.Obj()},
		.modes = {editModeAss, editModeExact, editModeFrame},
		.show_original = editShowOriginal,
		.original = editOriginal,
		.original_row = editOriginalRow,
		.table = editTable};
	mounts.buttons[static_cast<std::size_t>(EditorAction::Bold)] = editBold;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Italic)] = editItalic;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Underline)] = editUnderline;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Strikeout)] = editStrikeout;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Font)] = editFont;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorPrimary)] = editColorPrimary;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorSecondary)] = editColorSecondary;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorOutline)] = editColorOutline;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorShadow)] = editColorShadow;
	mounts.buttons[static_cast<std::size_t>(EditorAction::NextLine)] = editNextLine;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Revert)] = editRevert;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Clear)] = editClear;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ClearText)] = editClearText;
	mounts.buttons[static_cast<std::size_t>(EditorAction::InsertOriginal)] = editInsertOriginal;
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
	return std::max(EditorMinHeight + editor_extra_height, editorMount->GetBoundsComposition()->GetCachedMinSize().y);
}

void WorkspaceLayout::UpdateVideoToolsMinimum() {
	if (updating_video_tools_minimum)
		return;
	updating_video_tools_minimum = true;
	auto *bounds = videoVisualScroll->GetBoundsComposition();
	auto const content = videoVisualRails->GetCachedMinSize();
	auto const allocation = bounds->GetCachedBounds().GetSize();
	auto const viewport = videoVisualScroll->GetViewSize();
	if (viewport.y > 0)
		videoVisualScroll->SetExtendToFullHeight(content.y <= viewport.y);
	auto *scrollbar = videoVisualScroll->GetVerticalScroll();
	auto chrome_width = viewport.x > 0 ? std::max(vl::vint{0}, allocation.x - viewport.x) : vl::vint{0};
	auto const chrome_height = viewport.y > 0 ? std::max(vl::vint{0}, allocation.y - viewport.y) : vl::vint{0};
	if (!scrollbar->GetVisible() || allocation.x <= 0 || viewport.x <= 0)
		chrome_width += scrollbar->GetBoundsComposition()->GetCachedMinSize().x;
	auto const button_height = std::max({videoVisualNone->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualMove->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualVectorLine->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualMeasureSegment->GetBoundsComposition()->GetCachedMinSize().y});
	auto const minimum = Size(content.x + chrome_width, button_height + 2 * scrollbar->GetSmallMove() + chrome_height);
	if (bounds->GetPreferredMinSize() != minimum)
		bounds->SetPreferredMinSize(minimum);
	updating_video_tools_minimum = false;
}

Size WorkspaceLayout::GetVideoMinimumSize() const {
	auto const controls = videoContent->GetBoundsComposition()->GetCachedMinSize();
	auto const secondary_height = secondaryDisplay->GetVisible() ? secondaryStrip->GetBoundsComposition()->GetCachedMinSize().y : vl::vint{0};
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
	auto const pane = videoContent->GetBoundsComposition()->GetCachedBounds().GetSize();
	auto const view = video_viewport->GetViewSize();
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
