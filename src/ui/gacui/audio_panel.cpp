#include "audio_panel.h"

#include "localization.h"
#include "native_bitmaps.h"
#include "theme_palette.h"

#include <memory>

namespace aegisub::gacui {
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

AudioPanel *AudioPanel::Mount(GuiControl& host, bool standalone) {
	auto panel = std::unique_ptr<AudioPanel, decltype(&SafeDeleteControl)>(new AudioPanel(standalone), SafeDeleteControl);
	if (!host.AddChild(panel.get()))
		throw vl::Error(L"Audio panel must attach to its host.");
	return panel.release();
}

AudioPanel::AudioPanel(bool standalone) {
	BindLocalization(*this);
	SetStandalone(standalone);
	SetSplitterColor(DarkPalette().splitter);
	for (auto *button : {audioToggleLink, audioToggleAutoCommit, audioToggleAutoNext, audioToggleAutoScroll, audioToggleSpectrum, audioToggleMedusa})
		SetToolbarIconTemplate(*button, true);
	for (auto *button : {audioPrevious, audioNext, audioPlaySelection, audioPlayLine, audioStop,
						 audioPlayBefore, audioPlayAfter, audioPlayBegin, audioPlayEnd, audioPlayToEnd,
						 audioLeadIn, audioLeadOut, audioCommit, audioFitLine, audioKaraoke})
		SetToolbarIconTemplate(*button);
}

AudioPanelView AudioPanel::GetView() {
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
		.images = {audioImage0->GetImageElement().Obj(), audioImage1->GetImageElement().Obj(), audioImage2->GetImageElement().Obj(), audioImage3->GetImageElement().Obj(), audioImage4->GetImageElement().Obj(), audioImage5->GetImageElement().Obj(), audioImage6->GetImageElement().Obj(), audioImage7->GetImageElement().Obj(), audioImage8->GetImageElement().Obj(), audioImage9->GetImageElement().Obj(), audioImage10->GetImageElement().Obj(), audioImage11->GetImageElement().Obj(), audioImage12->GetImageElement().Obj(), audioImage13->GetImageElement().Obj(), audioImage14->GetImageElement().Obj(), audioImage15->GetImageElement().Obj(), audioImage16->GetImageElement().Obj(), audioImage17->GetImageElement().Obj(), audioImage18->GetImageElement().Obj(), audioImage19->GetImageElement().Obj(), audioImage20->GetImageElement().Obj()},
		.toolbar = audioToolbar,
		.slider_group = audioSliderGroup,
		.toolbar_buttons = {audioPrevious, audioNext, audioPlaySelection, audioPlayLine, audioStop, audioPlayBefore, audioPlayAfter, audioPlayBegin, audioPlayEnd, audioPlayToEnd, audioLeadIn, audioLeadOut, audioCommit, audioFitLine, audioToggleAutoCommit, audioToggleAutoNext, audioToggleAutoScroll, audioToggleSpectrum, audioToggleMedusa, audioKaraoke},
		.separators = {audioSeparator0, audioSeparator1, audioSeparator2, audioSeparator3, audioSeparator4},
		.table = audioPanelTable,
		.track_row = audioTrackRow,
		.activity_row = audioActivityRow,
		.providers = GetStandalone() ? audioProviders : nullptr,
		.provider_items = GetStandalone() ? audioProviderItems : nullptr};
}

}
