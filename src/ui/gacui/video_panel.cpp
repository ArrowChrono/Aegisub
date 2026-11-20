#include "video_panel.h"

#include "localization.h"
#include "native_bitmaps.h"
#include "theme_palette.h"

#include <algorithm>
#include <memory>
#include <Skins/DarkSkin/DarkSkin.h>

namespace aegisub::gacui {
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

VideoPanel *VideoPanel::Mount(GuiControl& host, bool standalone) {
	auto panel = std::unique_ptr<VideoPanel, decltype(&SafeDeleteControl)>(new VideoPanel(standalone), SafeDeleteControl);
	if (!host.AddChild(panel.get()))
		throw vl::Error(L"Video panel must attach to its host.");
	return panel.release();
}

VideoPanel::VideoPanel(bool standalone) {
	BindLocalization(*this);
	SetStandalone(standalone);
	SetToolbarSeparator(DarkPalette().toolbar_separator);
	auto viewport = std::unique_ptr<VideoScrollContainer, decltype(&SafeDeleteControl)>(new VideoScrollContainer, SafeDeleteControl);
	viewport->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	viewport->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
	if (!videoViewportMount->AddChild(viewport.get()))
		throw vl::Error(L"Video viewport must attach to its XML mount.");
	video_viewport = viewport.release();
	for (auto *button : {videoVisualNone, videoVisualDrag, videoVisualClip, videoVisualMove, videoAutoscroll})
		SetToolbarIconTemplate(*button, true);
	for (auto *button : {videoVisualRotateZ, videoVisualRotateXY, videoVisualScale, videoVisualVectorClip, videoVisualShear, videoVisualMeasure,
						 videoMotionTrack, videoGeometryLinking, videoVisualNormalizeX, videoVisualNormalizeY, videoVisualVectorDrag, videoVisualVectorLine,
						 videoVisualVectorMove, videoVisualVectorBicubic, videoVisualVectorConvert, videoVisualVectorInsert, videoVisualVectorRemove, videoVisualVectorFreehand,
						 videoVisualVectorFreehandSmooth, videoVisualMeasureSegment, videoVisualMeasurePerspective, videoVisualMeasureClearGuides, videoVisualMeasureUseCurrent, videoVisualMeasureFitText,
						 videoVisualMeasureBestFit, videoVisualMeasureFaxFrzOnly, videoVisualMeasureApply, videoVisualMeasureClearTarget, videoPlay, videoPlayLine,
						 videoStop, videoSecondarySubtitles})
		SetToolbarIconTemplate(*button);
	connections.Listen(secondaryDisplay->VisibleChanged, [this](auto *, auto&) {
		secondaryCell->SetMinSizeLimitation(secondaryDisplay->GetVisible() ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	});
	auto update_minimum = [this](auto *, auto&) { UpdateVideoToolsMinimum(); };
	auto *rail_scroll_bounds = videoVisualScroll->GetBoundsComposition();
	auto *rail_template = dynamic_cast<generated::VideoRailScrollTemplate *>(videoVisualScroll->TypedControlTemplateObject(true));
	if (!rail_template)
		throw vl::Error(L"Visual tool rails require their scroll template.");
	auto const colors = darkskin::Theme::GetColorPackage();
	rail_template->SetBackgroundColor(colors.ContentBackground);
	rail_template->SetBorderColor(colors.ContentBorder);
	rail_scroll_chrome_width = rail_template->GetScrollChromeWidth();
	auto *rail_viewport = rail_template->GetContainerComposition();
	connections.Listen(videoVisualRails->CachedMinSizeChanged, update_minimum);
	connections.Listen(rail_scroll_bounds->CachedBoundsChanged, update_minimum);
	connections.Listen(rail_viewport->CachedBoundsChanged, update_minimum);
	auto *rail_scrollbar = videoVisualScroll->GetVerticalScroll();
	if (!rail_scrollbar)
		throw vl::Error(L"Visual tool rails require a vertical scrollbar.");
	connections.Listen(rail_scrollbar->SmallMoveChanged, update_minimum);
	UpdateVideoToolsMinimum();
}

VideoPanelView VideoPanel::GetView() {
	return {
		.content = this,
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
		.visual_images = {videoVisualImage0->GetImageElement().Obj(), videoVisualImage1->GetImageElement().Obj(), videoVisualImage2->GetImageElement().Obj(), videoVisualImage3->GetImageElement().Obj(), videoVisualImage4->GetImageElement().Obj(), videoVisualImage5->GetImageElement().Obj(), videoVisualImage6->GetImageElement().Obj(), videoVisualImage7->GetImageElement().Obj(), videoVisualImage8->GetImageElement().Obj(), videoVisualImage9->GetImageElement().Obj(), videoVisualImage10->GetImageElement().Obj(), videoVisualImage11->GetImageElement().Obj()},
		.visual_labels = {videoVisualLabel0, videoVisualLabel1, videoVisualLabel2, videoVisualLabel3, videoVisualLabel4, videoVisualLabel5, videoVisualLabel6, videoVisualLabel7, videoVisualLabel8, videoVisualLabel9, videoVisualLabel10, videoVisualLabel11},
		.motion_track = videoMotionTrack,
		.motion_track_image = videoMotionTrackImage->GetImageElement().Obj(),
		.motion_track_label = videoMotionTrackLabel,
		.geometry_linking = videoGeometryLinking,
		.geometry_linking_image = videoGeometryLinkingImage->GetImageElement().Obj(),
		.geometry_linking_label = videoGeometryLinkingLabel,
		.visual_vector_toolbar = videoVisualVectorToolbar,
		.visual_vector_modes = {videoVisualVectorDrag, videoVisualVectorLine, videoVisualVectorBicubic, videoVisualVectorConvert, videoVisualVectorInsert, videoVisualVectorRemove, videoVisualVectorFreehand, videoVisualVectorFreehandSmooth, videoVisualVectorMove},
		.visual_vector_images = {videoVisualVectorImage0->GetImageElement().Obj(), videoVisualVectorImage1->GetImageElement().Obj(), videoVisualVectorImage2->GetImageElement().Obj(), videoVisualVectorImage3->GetImageElement().Obj(), videoVisualVectorImage4->GetImageElement().Obj(), videoVisualVectorImage5->GetImageElement().Obj(), videoVisualVectorImage6->GetImageElement().Obj(), videoVisualVectorImage7->GetImageElement().Obj(), videoVisualVectorImage8->GetImageElement().Obj()},
		.visual_vector_labels = {videoVisualVectorLabel0, videoVisualVectorLabel1, videoVisualVectorLabel2, videoVisualVectorLabel3, videoVisualVectorLabel4, videoVisualVectorLabel5, videoVisualVectorLabel6, videoVisualVectorLabel7, videoVisualVectorLabel8},
		.visual_measure_toolbar = videoVisualMeasureToolbar,
		.visual_measure_modes = {videoVisualMeasureSegment, videoVisualMeasurePerspective},
		.visual_measure_actions = {videoVisualMeasureClearGuides, videoVisualMeasureUseCurrent, videoVisualMeasureFitText, videoVisualMeasureBestFit, videoVisualMeasureFaxFrzOnly, videoVisualMeasureApply, videoVisualMeasureClearTarget},
		.visual_measure_images = {videoVisualMeasureImage0->GetImageElement().Obj(), videoVisualMeasureImage1->GetImageElement().Obj(), videoVisualMeasureImage2->GetImageElement().Obj(), videoVisualMeasureImage3->GetImageElement().Obj(), videoVisualMeasureImage4->GetImageElement().Obj(), videoVisualMeasureImage5->GetImageElement().Obj(), videoVisualMeasureImage6->GetImageElement().Obj(), videoVisualMeasureImage7->GetImageElement().Obj(), videoVisualMeasureImage8->GetImageElement().Obj()},
		.visual_measure_labels = {videoVisualMeasureLabel0, videoVisualMeasureLabel1, videoVisualMeasureLabel2, videoVisualMeasureLabel3, videoVisualMeasureLabel4, videoVisualMeasureLabel5, videoVisualMeasureLabel6, videoVisualMeasureLabel7, videoVisualMeasureLabel8},
		.buttons = {videoOpen, videoPrevious, videoNext, videoClose, videoCancelOpen, videoChooseTrack, videoPlay, videoPlayLine, videoStop},
		.images = {videoImage0->GetImageElement().Obj(), videoImage1->GetImageElement().Obj(), videoImage2->GetImageElement().Obj(), videoImage3->GetImageElement().Obj(), videoImage4->GetImageElement().Obj()},
		.tracks = videoTracks,
		.track_items = videoTrackItems,
		.status = videoStatus,
		.activity = videoActivity,
		.transport_status = videoTransportStatus,
		.providers = GetStandalone() ? videoProviders : nullptr,
		.provider_items = GetStandalone() ? videoProviderItems : nullptr};
}

void VideoPanel::UpdateVideoToolsMinimum() {
	if (updating_video_tools_minimum)
		return;
	updating_video_tools_minimum = true;
	auto *bounds = videoVisualScroll->GetBoundsComposition();
	auto const content = videoVisualRails->GetCachedMinSize();
	auto const allocation_height = bounds->GetCachedBounds().Height();
	auto const viewport_height = videoVisualScroll->GetViewSize().y;
	if (viewport_height > 0)
		videoVisualScroll->SetExtendToFullHeight(content.y <= viewport_height);
	auto *scrollbar = videoVisualScroll->GetVerticalScroll();
	auto const chrome_height = viewport_height > 0 ? std::max(vl::vint{0}, allocation_height - viewport_height) : vl::vint{0};
	auto const button_height = std::max({videoVisualNone->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualMove->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualVectorLine->GetBoundsComposition()->GetCachedMinSize().y,
										 videoVisualMeasureSegment->GetBoundsComposition()->GetCachedMinSize().y});
	// Reserve the track before visibility changes can shrink the viewport.
	auto const minimum = Size(content.x + rail_scroll_chrome_width, button_height + 2 * scrollbar->GetSmallMove() + chrome_height);
	if (bounds->GetPreferredMinSize() != minimum)
		bounds->SetPreferredMinSize(minimum);
	updating_video_tools_minimum = false;
}

VideoScrollContainer::VideoScrollContainer() : GuiScrollContainer(theme::ThemeName::ScrollView) {
	auto element = std::unique_ptr<GuiCustomControl, decltype(&SafeDeleteControl)>(new GuiCustomControl(theme::ThemeName::CustomControl), SafeDeleteControl);
	element->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	if (!AddChild(element.get()))
		throw vl::Error(L"Video canvas must belong to its scrolling container.");
	canvas = element.release();
	SetHorizontalAlwaysVisible(false);
	SetVerticalAlwaysVisible(false);
}

Size VideoScrollContainer::QueryFullSize() {
	return canvas_minimum;
}

void VideoScrollContainer::UpdateView(Rect view_bounds) {
	GetContainerComposition()->SetPreferredMinSize(Size(std::max(canvas_minimum.x, view_bounds.Width()),
														std::max(canvas_minimum.y, view_bounds.Height())));
	GuiScrollContainer::UpdateView(view_bounds);
}

void VideoScrollContainer::SetCanvasMinimum(Size size) {
	if (size.x < 0 || size.y < 0)
		throw vl::Error(L"Video canvas minimum must be nonnegative.");
	if (canvas_minimum == size)
		return;
	canvas_minimum = size;
	CalculateView();
}

}
