#include "workspace_layout.h"

#include <algorithm>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::compositions;

constexpr vl::vint SplitterSize = 6;
// The editor pane also holds the metadata rows (comment/style/actor/effect,
// timing, margins and the style toggles) above the command and body rows, so its
// minimum must cover them without squeezing the body below its own preferred
// minimum.
constexpr vl::vint EditorMinHeight = 296;
constexpr vl::vint AudioMinHeight = 180;
constexpr vl::vint VideoMinHeight = 320;
constexpr vl::vint GridMinHeight = 140;
constexpr vl::vint VideoMinWidth = 360;
constexpr vl::vint EditorMinWidth = 620;
}

WorkspaceLayout::WorkspaceLayout() {
	// Native table splitters preserve the Absolute/Percentage contract, but only
	// clamp panes to one pixel. Keep both editing controls and the grid usable.
	for (auto *pane : {workTable, mediaTable, audioTable}) {
		auto config = pane->ConfigChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
		disconnect.emplace_back([pane, config] { pane->ConfigChanged.Detach(config); });
		auto bounds = pane->CachedBoundsChanged.AttachLambda([this](auto *, auto&) { ClampSizes(); });
		disconnect.emplace_back([pane, bounds] { pane->CachedBoundsChanged.Detach(bounds); });
	}
}

WorkspaceLayout::~WorkspaceLayout() {
	for (auto const& detach : disconnect)
		detach();
}

void WorkspaceLayout::ClampSizes() {
	if (adjusting)
		return;
	adjusting = true;
	auto height = workTable->GetCachedBounds().Height();
	if (height > 0) {
		auto minimum = std::max(video_visible ? VideoMinHeight : vl::vint{0},
								EditorMinHeight + (audio_visible ? AudioMinHeight + SplitterSize : 0));
		auto upper = std::clamp(workTable->GetRowOption(0).absolute, minimum,
								std::max(minimum, height - SplitterSize - GridMinHeight));
		workTable->SetRowOption(0, GuiCellOption::AbsoluteOption(upper));
		if (audio_visible) {
			auto audio = std::clamp(audioTable->GetRowOption(0).absolute, AudioMinHeight,
									std::max(AudioMinHeight, upper - SplitterSize - EditorMinHeight));
			audioTable->SetRowOption(0, GuiCellOption::AbsoluteOption(audio));
		}
	}
	auto width = mediaTable->GetCachedBounds().Width();
	if (video_visible && width > 0) {
		auto video = std::clamp(mediaTable->GetColumnOption(0).absolute, VideoMinWidth,
								std::max(VideoMinWidth, width - SplitterSize - EditorMinWidth));
		mediaTable->SetColumnOption(0, GuiCellOption::AbsoluteOption(video));
	}
	adjusting = false;
}

void WorkspaceLayout::SetMediaVisible(bool video, bool audio) {
	if (video == video_visible && audio == audio_visible)
		return;
	adjusting = true;
	bool const had_media = video_visible || audio_visible;
	bool const has_media = video || audio;
	if (had_media)
		media_height = workTable->GetRowOption(0).absolute;
	else
		subtitles_height = workTable->GetRowOption(0).absolute;
	if (video_visible)
		video_width = mediaTable->GetColumnOption(0).absolute;
	if (audio_visible)
		audio_height = audioTable->GetRowOption(0).absolute;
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
	if (had_media != has_media)
		workTable->SetRowOption(0, GuiCellOption::AbsoluteOption(has_media ? media_height : subtitles_height));
	adjusting = false;
	ClampSizes();
}

}
