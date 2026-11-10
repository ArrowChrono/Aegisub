#pragma once

#include "render_types.h"
#include "video_display_layout.h"
#include "video_render_packet.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct SourceFrame;
struct SubtitleOverlay;
struct VideoRenderPacket;
struct VideoOverlayTextExtent;
struct VideoOverlayTextStyle;
class VisualToolRenderSnapshot;

namespace vl::presentation::controls {
class GuiWindow;
}
namespace vl::presentation::compositions {
class GuiBoundsComposition;
}

namespace aegisub::gacui {

struct CompositedVideoFrameImage {
	int width = 0;
	int height = 0;
	std::vector<unsigned char> rgba;
};

enum class CompositedVideoDeliveryStage : std::uint8_t { Uploaded,
														 Drawn,
														 Cleared };

struct CompositedVideoDeliveryEvent {
	CompositedVideoDeliveryStage stage = CompositedVideoDeliveryStage::Uploaded;
	std::chrono::steady_clock::time_point timestamp;
	int frame_number = -1;
	std::optional<VideoRenderDeliveryVersion> version;
	std::uint64_t upload_revision = 0;
	std::uint64_t drawn_revision = 0;
	bool source_reused = false;
};

struct CompositedVideoSurfaceSnapshot {
	// Dimensions and viewport of the last allocated shared output texture.
	int width = 0;
	int height = 0;
	double logical_width = 0.0;
	double logical_height = 0.0;
	double scale_x = 1.0;
	double scale_y = 1.0;
	std::uint64_t source_upload_count = 0;
	std::uint64_t overlay_upload_count = 0;
	RenderViewport viewport;
	RenderViewport base_viewport;
	VideoDisplayContentTransform content_transform;
	// Last successfully uploaded frame, possibly awaiting the next host render.
	// Hidden surfaces retain uploads. Clear or failed uploads reset this index.
	int frame_number = -1;
	// Upload or target invalidation invalidates the previous draw acknowledgement.
	std::uint64_t upload_revision = 0;
	std::uint64_t drawn_revision = 0;
	std::optional<VideoRenderDeliveryVersion> uploaded_frame_version;
	std::optional<VideoRenderDeliveryVersion> drawn_frame_version;
	int drawn_frame_number = -1;
	std::shared_ptr<const VisualToolRenderSnapshot> drawn_visual_tool_snapshot;
	// DrawBitmap submissions, not successful parent swap-chain presentations.
	uint64_t present_count = 0;
	bool visible = false;
	bool failed = false;
	std::string gl_version;
	std::string renderer_backend;
};

// Experimental Windows adapter: the existing GL renderer writes a shared GPU
// texture that GacUI composes in its parent D2D target, with no visible child HWND
// or CPU transfer. Requires Direct2D 1.1, WGL_NV_DX_interop2 and compatible GL/D3D
// adapters; there is no CPU fallback or device-loss recovery. Rendering failures
// are terminal and reported through report_error; recreate the probe to recover.
// UI-thread-only. GuiWindow and composition must outlive the adapter. Destroying
// the native HWND first is safe, but subsequent Present/Clear/Capture calls fail.
// Hosted and remote GacUI controllers are not supported.
class CompositedVideoSurface final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	CompositedVideoSurface(vl::presentation::controls::GuiWindow& window,
						   vl::presentation::compositions::GuiBoundsComposition& composition,
						   std::function<void(std::exception_ptr)> report_error,
						   std::string_view renderer_backend = "opengl");
	~CompositedVideoSurface();
	CompositedVideoSurface(CompositedVideoSurface const&) = delete;
	CompositedVideoSurface& operator=(CompositedVideoSurface const&) = delete;

	// Views are borrowed until the synchronous uploads finish. A null overlay
	// clears the previous subtitles. Uploads request, but do not force, a render.
	void Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay = nullptr);
	void Present(VideoRenderPacket const& packet, std::shared_ptr<const VisualToolRenderSnapshot> displayed_snapshot);
	void SetVisualToolSnapshot(std::shared_ptr<const VisualToolRenderSnapshot> displayed_snapshot);
	[[nodiscard]] VideoOverlayTextExtent MeasureOverlayText(std::string const& text, VideoOverlayTextStyle const& style);
	void Clear();
	void SetZoom(double zoom, bool scale_with_dpi);
	void SetAspectRatio(double ratio);
	[[nodiscard]] bool TrySetAspectRatio(double ratio);
	void SetFitViewport(bool fit);
	void ZoomContent(double zoom, double logical_x, double logical_y);
	void PanContent(double logical_dx, double logical_dy);
	void ResetContentTransform();
	void SetOverscanMask(bool enabled);
	[[nodiscard]] std::pair<double, double> GetSourceDisplaySize() const;
	[[nodiscard]] bool TrySetZoom(double zoom, bool scale_with_dpi);
	void RebindWindow(vl::presentation::controls::GuiWindow& window);
	void SetDeliveryObserver(std::function<void(CompositedVideoDeliveryEvent const&)> observer);
	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSnapshot() const;
	// Completed GL render/unlock transactions; reused textures do not increment.
	[[nodiscard]] uint64_t DebugInteropRenderCount() const;
	[[nodiscard]] CompositedVideoFrameImage CaptureFrameRgba(bool raw = false);
	// Diagnostic only: reads the last completed FBO without rendering/presenting.
	// Pending uploads, Clear, resize or visibility changes do not refresh this
	// image; it may differ from the uploaded frame reported by DebugSnapshot.
	// Returns top-left-origin RGBA8, or empty before the first completed render.
	// Normal rendering never calls glReadPixels.
	std::vector<unsigned char> CaptureRgba();
};

}
