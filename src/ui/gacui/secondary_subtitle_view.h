#pragma once

#include "composited_video_surface.h"
#include "video_session.h"

namespace vl::presentation::controls {
class GuiControl;
}

namespace aegisub::gacui {

class SubtitleDocument;

struct SecondarySubtitleViewSnapshot {
	VideoSessionSnapshot video;
	std::uint64_t source_revision = 0;
	std::uint64_t drawn_source_revision = 0;
	std::uint64_t video_source_generation = 0;
	std::uint64_t drawn_video_source_generation = 0;
	std::uint64_t video_open_revision = 0;
	std::uint64_t drawn_video_open_revision = 0;
	// Subtitle-renderer revision that produced the uploaded frame and the revision
	// the surface acknowledged as actually drawn. A frame drawn by a retired
	// renderer is never current for its replacement.
	std::uint64_t uploaded_subtitle_renderer_revision = 0;
	std::uint64_t drawn_subtitle_renderer_revision = 0;
	bool current_frame_drawn = false;
};

class SecondarySubtitleView final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	SecondarySubtitleView(vl::presentation::controls::GuiWindow& window,
						  vl::presentation::controls::GuiControl& mount,
						  VideoSessionSourceFactory source_factory,
						  std::function<void(std::exception_ptr)> report_error);
	~SecondarySubtitleView();
	SecondarySubtitleView(SecondarySubtitleView const&) = delete;
	SecondarySubtitleView& operator=(SecondarySubtitleView const&) = delete;
	void Publish(std::shared_ptr<SubtitleDocument> source);
	void PublishBitmap(std::shared_ptr<const SecondarySubtitlePacketStream> source, agi::fs::path path);
	void FollowCurrentScript(SubtitleDocument& source);
	[[nodiscard]] bool IsFollowingCurrentScript() const;
	void Sync(VideoSessionSnapshot const& main);
	void SetVisible(bool visible);
	void RebindWindow(vl::presentation::controls::GuiWindow& window);
	[[nodiscard]] agi::fs::path const& SourcePath() const;
	[[nodiscard]] SubtitleDocument const *Document() const;
	[[nodiscard]] SecondarySubtitleViewSnapshot Snapshot() const;
	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSurfaceSnapshot() const;
	[[nodiscard]] bool IsCurrentFrameDrawn() const;
	[[nodiscard]] vl::presentation::controls::GuiWindow& GetWindow() const;
	[[nodiscard]] vl::presentation::compositions::GuiBoundsComposition *GetDisplayComposition() const;
	CompositedVideoFrameImage CaptureFrameRgba();
};

}
