#include "composited_video_surface.h"

#include "composited_gl_surface.h"
#include "source_frame.h"
#include "subtitle_overlay.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "video_renderer_opengl.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <optional>
#include <utility>

namespace aegisub::gacui {
namespace {
using vl::presentation::compositions::GuiBoundsComposition;
using vl::presentation::controls::GuiWindow;
}

class CompositedVideoSurface::Impl final {
	std::unique_ptr<OpenGLVideoRenderer> renderer;
	CompositedVideoSurfaceSnapshot snapshot;
	double aspect = 0.0;
	double zoom = 0.0;
	double dpi_scale = 1.0;
	double monitor_scale = 1.0;
	GLint maximum_viewport[2]{};
	bool scale_with_dpi = false;
	bool fit_viewport = false;
	int source_height = 0;
	// The surface retires callbacks and its GL context before the renderer owner.
	std::unique_ptr<CompositedGlSurface> surface;

	[[nodiscard]] std::optional<std::pair<int, int>> ZoomedSize(double value, double scale) const {
		auto height = source_height * value * scale;
		auto width = source_height * aspect * value * scale;
		if (!std::isfinite(width) || !std::isfinite(height) || width < 0.0 || height < 0.0 ||
			width > maximum_viewport[0] || height > maximum_viewport[1])
			return {};
		return std::pair{std::max(1, static_cast<int>(std::lround(width))), std::max(1, static_cast<int>(std::lround(height)))};
	}

	void Render(CompositedGlTarget const& target) {
		auto& viewport = snapshot.viewport;
		viewport = {.x = 0, .y = 0, .width = target.width, .height = target.height};
		if (!fit_viewport && zoom > 0.0 && aspect > 0.0 && source_height > 0) {
			auto size = ZoomedSize(zoom, dpi_scale);
			if (!size)
				throw std::runtime_error("Video zoom exceeds the current OpenGL viewport limits");
			viewport.width = size->first;
			viewport.height = size->second;
			viewport.x = (target.width - viewport.width) / 2;
			viewport.y = (target.height - viewport.height) / 2;
		}
		else if (aspect > 0.0) {
			if (static_cast<double>(target.width) / target.height > aspect)
				viewport.width = std::max(1, static_cast<int>(std::lround(target.height * aspect)));
			else
				viewport.height = std::max(1, static_cast<int>(std::lround(target.width / aspect)));
			viewport.x = (target.width - viewport.width) / 2;
			viewport.y = (target.height - viewport.height) / 2;
		}
		if (snapshot.frame_number >= 0)
			renderer->Render(viewport, target.width, target.height);
	}

	public:
	Impl(GuiWindow& window, GuiBoundsComposition& composition, std::function<void(std::exception_ptr)> report_error) {
		surface = std::make_unique<CompositedGlSurface>(window, composition, CompositedGlCallbacks{
																				 .render = [this](CompositedGlTarget const& target) { Render(target); },
																				 .release_output = {},
																				 .release_context = [this](bool) { renderer.reset(); },
																				 .prepare = [this](CompositedGlLayout const& layout) { monitor_scale = layout.scale_y; dpi_scale = scale_with_dpi ? monitor_scale : 1.0; },
																			 },
														std::move(report_error));
		surface->WithCurrentContext([this] {
			renderer = std::make_unique<OpenGLVideoRenderer>(true, true, false);
			glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maximum_viewport);
			if (glGetError() != GL_NO_ERROR || maximum_viewport[0] <= 0 || maximum_viewport[1] <= 0)
				throw std::runtime_error("Could not query OpenGL viewport limits");
		});
	}

	void Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay) {
		surface->Invalidate();
		if (!frame.IsValid() || frame.pixel_format != SourceFramePixelFormat::Bgra8 || frame_number < 0)
			throw std::invalid_argument("Composited video requires a valid BGRA frame and nonnegative index");
		surface->WithCurrentContext([&] {
			try {
				renderer->UploadFrame(frame);
				renderer->UploadOverlay(overlay);
			}
			catch (...) {
				snapshot.frame_number = -1;
				renderer->Reset();
				throw;
			}
		});
		aspect = GetSourceFrameDisplayAspectRatio(frame.geometry);
		if (!(aspect > 0.0) || !std::isfinite(aspect))
			aspect = static_cast<double>(frame.width) / frame.height;
		snapshot.frame_number = frame_number;
		source_height = GetSourceFrameDisplayOutputRect(frame.geometry).height;
		if (source_height <= 0)
			source_height = frame.height;
	}

	bool TrySetZoom(double value, bool use_dpi) {
		if (!std::isfinite(value) || value < 0.0)
			return false;
		auto scale = use_dpi ? monitor_scale : 1.0;
		if (value > 0.0 && source_height > 0 && aspect > 0.0 && !ZoomedSize(value, scale))
			return false;
		zoom = value;
		scale_with_dpi = use_dpi;
		dpi_scale = scale;
		surface->Invalidate();
		return true;
	}

	void SetZoom(double value, bool use_dpi) {
		if (!TrySetZoom(value, use_dpi))
			throw std::invalid_argument("Video zoom exceeds the current viewport limits");
	}

	void SetFitViewport(bool fit) {
		fit_viewport = fit;
		surface->Invalidate();
	}
	[[nodiscard]] std::pair<double, double> GetSourceDisplaySize() const {
		return {source_height * aspect, source_height};
	}

	void RebindWindow(GuiWindow& window) { surface->RebindWindow(window); }

	void Clear() {
		surface->Invalidate();
		surface->WithCurrentContext([this] { renderer->Reset(); });
		snapshot.frame_number = -1;
		aspect = 0;
		source_height = 0;
	}

	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSnapshot() const {
		auto const state = surface->DebugSnapshot();
		auto result = snapshot;
		result.width = state.width;
		result.height = state.height;
		result.upload_revision = state.content_revision;
		result.drawn_revision = state.drawn_revision;
		result.drawn_frame_number = state.drawn_revision == state.content_revision ? result.frame_number : -1;
		result.present_count = state.present_count;
		result.visible = state.visible;
		result.failed = state.failed;
		result.gl_version = state.gl_version;
		return result;
	}
	[[nodiscard]] uint64_t DebugInteropRenderCount() const { return surface->DebugInteropRenderCount(); }
	std::vector<unsigned char> CaptureRgba() { return surface->CaptureRgba(); }
};

CompositedVideoSurface::CompositedVideoSurface(GuiWindow& window, GuiBoundsComposition& composition,
											   std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(window, composition, std::move(report_error))) {}
CompositedVideoSurface::~CompositedVideoSurface() = default;
void CompositedVideoSurface::Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay) { impl->Present(frame, frame_number, overlay); }
void CompositedVideoSurface::RebindWindow(GuiWindow& window) { impl->RebindWindow(window); }
void CompositedVideoSurface::SetZoom(double zoom, bool scale_with_dpi) { impl->SetZoom(zoom, scale_with_dpi); }
bool CompositedVideoSurface::TrySetZoom(double zoom, bool scale_with_dpi) { return impl->TrySetZoom(zoom, scale_with_dpi); }
void CompositedVideoSurface::SetFitViewport(bool fit) { impl->SetFitViewport(fit); }
std::pair<double, double> CompositedVideoSurface::GetSourceDisplaySize() const { return impl->GetSourceDisplaySize(); }
void CompositedVideoSurface::Clear() { impl->Clear(); }
CompositedVideoSurfaceSnapshot CompositedVideoSurface::DebugSnapshot() const { return impl->DebugSnapshot(); }
uint64_t CompositedVideoSurface::DebugInteropRenderCount() const { return impl->DebugInteropRenderCount(); }
std::vector<unsigned char> CompositedVideoSurface::CaptureRgba() { return impl->CaptureRgba(); }

}
