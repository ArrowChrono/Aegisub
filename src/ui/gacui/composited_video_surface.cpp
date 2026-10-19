#include "composited_video_surface.h"

#include "composited_gl_surface.h"
#include "source_frame.h"
#include "subtitle_overlay.h"
#include "translation_service.h"
#include "vector2d.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "legacy_gl_draw.h"
#include "video_renderer_opengl.h"
#ifdef WITH_LIBPLACEBO
#include "video_renderer_placebo_gl.h"
#endif
#include "video_render_opengl_proc_loader.h"

#include <libaegisub/scope_exit.h>
#include <GL/glext.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <limits>
#include <stdexcept>
#include <optional>
#include <utility>

namespace aegisub::gacui {
namespace {
using vl::presentation::compositions::GuiBoundsComposition;
using vl::presentation::controls::GuiWindow;

void CheckCaptureGl(char const *operation) {
	if (auto error = glGetError(); error != GL_NO_ERROR)
		throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(error));
}

template <typename T>
T LoadCaptureFunction(char const *name) {
	auto function = reinterpret_cast<T>(opengl::GetProcAddress(name));
	if (!function)
		throw std::runtime_error(std::string("Video capture requires ") + name);
	return function;
}

void DrawOverscanLayer(RenderViewport const& viewport, float horizontal_percent, float vertical_percent,
					   double scale_x, double scale_y) {
	auto const scale = Vector2D(static_cast<float>(scale_x), static_cast<float>(scale_y));
	auto const origin = Vector2D(viewport.x, viewport.y) / scale;
	auto const extent = Vector2D(viewport.width, viewport.height) / scale;
	auto const inset = Vector2D(horizontal_percent, vertical_percent) / 2 * extent;
	std::array<Vector2D, 4> const outer{
		origin, origin + Vector2D(extent.X(), 0.f), origin + extent, origin + Vector2D(0.f, extent.Y())};
	std::array<Vector2D, 4> const corners{
		origin + inset,
		origin + Vector2D(extent.X() - inset.X(), inset.Y()),
		origin + extent - inset,
		origin + Vector2D(inset.X(), extent.Y() - inset.Y())};
	auto const emit = [scale](Vector2D point) {
		point = point * scale;
		glVertex2f(point.X(), point.Y());
	};
	for (size_t i = 0; i < corners.size(); ++i) {
		auto const previous = (i + 3) % corners.size();
		auto const next = (i + 1) % corners.size();
		auto const start = (corners[previous] + corners[i] * 4) / 5;
		auto const end = (corners[next] + corners[i] * 4) / 5;
		auto const length = static_cast<int>((corners[i] - start).Len() + (end - corners[i]).Len());
		auto const steps = std::max(1, length / 8);
		glBegin(GL_TRIANGLE_FAN);
		emit(outer[i]);
		for (int step = 0; step <= steps; ++step) {
			auto const t = step / static_cast<float>(steps);
			auto const u = 1.f - t;
			emit(start * u * u * u + 3 * corners[i] * t * u * u +
				 3 * corners[i] * t * t * u + end * t * t * t);
		}
		glEnd();
		glBegin(GL_QUADS);
		emit(outer[i]);
		emit(outer[next]);
		emit((corners[i] + corners[next] * 4) / 5);
		emit(end);
		glEnd();
	}
}
}

class CompositedVideoSurface::Impl final {
	std::string const configured_backend;
	std::unique_ptr<IVideoRenderer> renderer;
	std::unique_ptr<OpenGLVideoRenderer> overlay_renderer;
	CompositedVideoSurfaceSnapshot snapshot;
	double source_aspect = 0.0;
	double aspect_override = 0.0;
	double zoom = 0.0;
	double dpi_scale = 1.0;
	double monitor_scale = 1.0;
	double monitor_scale_x = 1.0;
	GLint maximum_viewport[2]{};
	bool scale_with_dpi = false;
	bool fit_viewport = false;
	bool overscan_mask = false;
	VideoDisplayContentTransform content_transform;
	int source_height = 0;
	int frame_width = 0;
	int frame_height = 0;
	// The surface retires callbacks and its GL context before the renderer owner.
	std::unique_ptr<CompositedGlSurface> surface;

	[[nodiscard]] double AspectRatio() const { return aspect_override > 0.0 ? aspect_override : source_aspect; }

	[[nodiscard]] std::optional<std::pair<int, int>> ZoomedSize(double value, double scale, double aspect) const {
		auto height = source_height * value * scale;
		auto width = source_height * aspect * value * scale;
		if (!std::isfinite(width) || !std::isfinite(height) || width < 0.0 || height < 0.0 ||
			width > maximum_viewport[0] || height > maximum_viewport[1])
			return {};
		return std::pair{std::max(1, static_cast<int>(std::lround(width))), std::max(1, static_cast<int>(std::lround(height)))};
	}

	[[nodiscard]] VideoDisplayViewportLayout BaseLayout(int width, int height, double value, double scale, double aspect) const {
		RenderViewport viewport{.x = 0, .y = 0, .width = width, .height = height};
		if (!fit_viewport && value > 0.0 && aspect > 0.0 && source_height > 0) {
			auto size = ZoomedSize(value, scale, aspect);
			if (!size)
				throw std::invalid_argument("Video zoom exceeds the current OpenGL viewport limits");
			viewport.width = size->first;
			viewport.height = size->second;
		}
		else if (aspect > 0.0 && height > 0) {
			if (static_cast<double>(width) / height > aspect)
				viewport.width = std::max(1, static_cast<int>(std::lround(height * aspect)));
			else
				viewport.height = std::max(1, static_cast<int>(std::lround(width / aspect)));
		}
		viewport.x = (width - viewport.width) / 2;
		viewport.y = (height - viewport.height) / 2;
		return {.viewport_left = viewport.x, .viewport_width = viewport.width, .viewport_bottom = viewport.y, .viewport_top = height - viewport.y - viewport.height, .viewport_height = viewport.height};
	}

	[[nodiscard]] bool FitsContent(VideoDisplayViewportLayout const& base, VideoDisplayContentTransform transform) const {
		if (fit_viewport)
			transform.zoom = 1.0;
		auto layout = BuildVideoDisplayContentLayout(base, 0, true, transform);
		return layout.viewport_width <= maximum_viewport[0] && layout.viewport_height <= maximum_viewport[1];
	}

	void Render(CompositedGlTarget const& target) {
		auto const aspect = AspectRatio();
		if (fit_viewport && (snapshot.width != target.width || snapshot.height != target.height))
			content_transform = {};
		snapshot.width = target.width;
		snapshot.height = target.height;
		auto const base = BaseLayout(target.width, target.height, zoom, dpi_scale, aspect);
		if (!fit_viewport && base.viewport_width > 0 && base.viewport_height > 0)
			content_transform.zoom = std::min({content_transform.zoom,
											   static_cast<double>(maximum_viewport[0]) / base.viewport_width,
											   static_cast<double>(maximum_viewport[1]) / base.viewport_height});
		content_transform = ClampVideoDisplayContentTransform(base, content_transform);
		auto const layout = BuildVideoDisplayContentLayout(base, target.height, true, content_transform);
		snapshot.base_viewport = {.x = base.viewport_left, .y = base.viewport_bottom, .width = base.viewport_width, .height = base.viewport_height};
		snapshot.content_transform = content_transform;
		auto& viewport = snapshot.viewport;
		viewport = {.x = layout.viewport_left, .y = layout.viewport_bottom, .width = layout.viewport_width, .height = layout.viewport_height};
		if (snapshot.frame_number >= 0) {
			renderer->Render(viewport, target.width, target.height);
			overlay_renderer->Render(viewport, target.width, target.height);
			if (overscan_mask) {
				legacy_gl::ResetCompatibilityState();
				glViewport(0, 0, target.width, target.height);
				legacy_gl::SetupBottomLeftOrtho(target.width, target.height);
				glEnable(GL_BLEND);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glColor4f(30.f / 255, 70.f / 255, 200.f / 255, .5f);
				DrawOverscanLayer(viewport, aspect > 1.75 ? .1f : .067f, .05f, monitor_scale_x, monitor_scale);
				DrawOverscanLayer(viewport, aspect > 1.75 ? .035f : .033f, .035f, monitor_scale_x, monitor_scale);
				glDisable(GL_BLEND);
			}
		}
	}

	public:
	Impl(GuiWindow& window, GuiBoundsComposition& composition, std::function<void(std::exception_ptr)> report_error,
		 std::string_view renderer_backend)
		: configured_backend(renderer_backend) {
		surface = std::make_unique<CompositedGlSurface>(window, composition, CompositedGlCallbacks{
																				 .render = [this](CompositedGlTarget const& target) { Render(target); },
																				 .release_output = {},
																				 .release_context = [this](bool current) noexcept {
											 if (!current && (overlay_renderer || renderer))
												 std::terminate();
											 overlay_renderer.reset();
											 renderer.reset(); },
																				 .prepare = [this](CompositedGlLayout const& layout) { monitor_scale_x = layout.scale_x; monitor_scale = layout.scale_y; dpi_scale = scale_with_dpi ? monitor_scale : 1.0; },
																			 },
														std::move(report_error));
		surface->WithCurrentContext([this] {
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
			if (!renderer) {
				if (configured_backend != "opengl" && configured_backend != "libplacebo")
					throw std::invalid_argument(_("Unsupported GacUI video renderer") + ": " + configured_backend);
#ifdef WITH_LIBPLACEBO
				if (configured_backend == "libplacebo")
					renderer = std::make_unique<PlaceboRendererGL>();
				else
					renderer = std::make_unique<OpenGLVideoRenderer>(true, false, false);
#else
				if (configured_backend == "libplacebo")
					throw std::runtime_error(_("libplacebo video renderer support is not compiled into this build"));
				renderer = std::make_unique<OpenGLVideoRenderer>(true, false, false);
#endif
				overlay_renderer = std::make_unique<OpenGLVideoRenderer>(false, true, false);
			}
			try {
				renderer->UploadFrame(frame);
				overlay_renderer->UploadFrame(frame);
				overlay_renderer->UploadOverlay(overlay);
				if (snapshot.renderer_backend.empty()) {
					snapshot.renderer_backend = renderer->GetDebugName();
					std::ranges::transform(snapshot.renderer_backend, snapshot.renderer_backend.begin(),
										   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
				}
			}
			catch (...) {
				snapshot.frame_number = -1;
				renderer->Reset();
				overlay_renderer->Reset();
				throw;
			}
		});
		source_aspect = GetSourceFrameDisplayAspectRatio(frame.geometry);
		if (!(source_aspect > 0.0) || !std::isfinite(source_aspect))
			source_aspect = static_cast<double>(frame.width) / frame.height;
		snapshot.frame_number = frame_number;
		auto const visible = GetSourceFrameVisibleRect(frame);
		frame_width = visible.width;
		frame_height = visible.height;
		source_height = GetSourceFrameDisplayOutputRect(frame.geometry).height;
		if (source_height <= 0)
			source_height = frame.height;
	}

	bool TrySetZoom(double value, bool use_dpi) {
		if (!std::isfinite(value) || value < 0.0)
			return false;
		auto scale = use_dpi ? monitor_scale : 1.0;
		auto const aspect = AspectRatio();
		if (value > 0.0 && source_height > 0 && aspect > 0.0 && !ZoomedSize(value, scale, aspect))
			return false;
		auto state = surface->DebugSnapshot();
		if (!FitsContent(BaseLayout(state.width, state.height, value, scale, aspect), content_transform))
			return false;
		if (fit_viewport)
			content_transform = {};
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

	bool TrySetAspectRatio(double value) {
		if (!std::isfinite(value) || value < 0.0)
			return false;
		auto const aspect = value > 0.0 ? value : source_aspect;
		if (!fit_viewport && zoom > 0.0 && source_height > 0 && aspect > 0.0 && !ZoomedSize(zoom, dpi_scale, aspect))
			return false;
		auto state = surface->DebugSnapshot();
		if (!FitsContent(BaseLayout(state.width, state.height, zoom, dpi_scale, aspect), content_transform))
			return false;
		if (fit_viewport)
			content_transform = {};
		aspect_override = value;
		surface->Invalidate();
		return true;
	}

	void SetAspectRatio(double value) {
		if (!TrySetAspectRatio(value))
			throw std::invalid_argument("Video aspect ratio exceeds the current viewport limits");
	}

	void ZoomContent(double value, double logical_x, double logical_y) {
		if (fit_viewport)
			return;
		if (!std::isfinite(value) || !std::isfinite(logical_x) || !std::isfinite(logical_y))
			throw std::invalid_argument("Invalid video content zoom");
		auto state = surface->DebugSnapshot();
		auto base = BaseLayout(state.width, state.height, zoom, dpi_scale, AspectRatio());
		Vector2D position(static_cast<float>(logical_x * monitor_scale_x), static_cast<float>(logical_y * monitor_scale));
		auto transform = ZoomVideoDisplayContent(base, content_transform, value,
												 GetVideoDisplayZoomAnchorPoint(base, content_transform, position), position);
		if (!FitsContent(base, transform))
			throw std::invalid_argument("Video content zoom exceeds the current OpenGL viewport limits");
		content_transform = transform;
		surface->Invalidate();
	}
	void PanContent(double logical_dx, double logical_dy) {
		if (!std::isfinite(logical_dx) || !std::isfinite(logical_dy))
			throw std::invalid_argument("Invalid video content pan");
		auto state = surface->DebugSnapshot();
		auto base = BaseLayout(state.width, state.height, zoom, dpi_scale, AspectRatio());
		content_transform = PanVideoDisplayContent(base, content_transform,
												   Vector2D(static_cast<float>(logical_dx * monitor_scale_x), static_cast<float>(logical_dy * monitor_scale)));
		surface->Invalidate();
	}
	void ResetContentTransform() {
		content_transform = {};
		surface->Invalidate();
	}
	void SetFitViewport(bool fit) {
		content_transform = {};
		fit_viewport = fit;
		surface->Invalidate();
	}
	void SetOverscanMask(bool enabled) {
		if (overscan_mask == enabled)
			return;
		overscan_mask = enabled;
		surface->Invalidate();
	}
	[[nodiscard]] std::pair<double, double> GetSourceDisplaySize() const {
		return {source_height * AspectRatio(), source_height};
	}

	void RebindWindow(GuiWindow& window) { surface->RebindWindow(window); }

	void Clear() {
		surface->Invalidate();
		if (renderer)
			surface->WithCurrentContext([this] { renderer->Reset(); overlay_renderer->Reset(); });
		snapshot.frame_number = -1;
		content_transform = {};
		source_aspect = 0;
		source_height = 0;
		frame_width = 0;
		frame_height = 0;
	}

	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSnapshot() const {
		auto const state = surface->DebugSnapshot();
		auto result = snapshot;
		result.content_transform = content_transform;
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
	CompositedVideoFrameImage CaptureFrameRgba(bool raw) {
		if (snapshot.frame_number < 0 || frame_width <= 0 || frame_height <= 0)
			throw std::runtime_error("No uploaded video frame is available for capture");
		if (frame_width > maximum_viewport[0] || frame_height > maximum_viewport[1])
			throw std::runtime_error("Video capture exceeds the current OpenGL viewport limits");
		auto pitch = static_cast<size_t>(frame_width) * 4;
		if (static_cast<size_t>(frame_height) > std::numeric_limits<size_t>::max() / pitch)
			throw std::overflow_error("Video capture is too large");
		CompositedVideoFrameImage image{.width = frame_width, .height = frame_height, .rgba = std::vector<unsigned char>(pitch * frame_height)};
		std::exception_ptr capture_error;
		surface->WithCurrentContext([&] {
			try {
				auto gen = LoadCaptureFunction<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers");
				auto remove = LoadCaptureFunction<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers");
				auto bind = LoadCaptureFunction<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
				auto attach = LoadCaptureFunction<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D");
				auto check = LoadCaptureFunction<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus");
				auto bind_buffer = LoadCaptureFunction<PFNGLBINDBUFFERPROC>("glBindBuffer");
				auto use_program = LoadCaptureFunction<PFNGLUSEPROGRAMPROC>("glUseProgram");
				GLint framebuffer = 0, program = 0, array_buffer = 0, element_buffer = 0, pack_buffer = 0, matrix_mode = 0;
				glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
				glGetIntegerv(GL_CURRENT_PROGRAM, &program);
				glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer);
				glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &element_buffer);
				glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
				glGetIntegerv(GL_MATRIX_MODE, &matrix_mode);
				CheckCaptureGl("Query video capture state");
				glPushAttrib(GL_ALL_ATTRIB_BITS);
				CheckCaptureGl("Save video capture attributes");
				auto restore_attributes = agi::make_scope_exit([&] {
					bind(GL_FRAMEBUFFER, framebuffer);
					glPopAttrib();
				});
				glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
				CheckCaptureGl("Save video capture client attributes");
				auto restore_client = agi::make_scope_exit([&] {
					glPopClientAttrib();
					bind_buffer(GL_ARRAY_BUFFER, array_buffer);
					bind_buffer(GL_ELEMENT_ARRAY_BUFFER, element_buffer);
					bind_buffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
					use_program(program);
				});
				glMatrixMode(GL_PROJECTION);
				glPushMatrix();
				CheckCaptureGl("Save video capture projection");
				auto restore_projection = agi::make_scope_exit([&] {
					glMatrixMode(GL_PROJECTION);
					glPopMatrix();
					glMatrixMode(matrix_mode);
				});
				glMatrixMode(GL_MODELVIEW);
				glPushMatrix();
				CheckCaptureGl("Save video capture model view");
				auto restore_modelview = agi::make_scope_exit([] {
					glMatrixMode(GL_MODELVIEW);
					glPopMatrix();
				});
				GLuint output_framebuffer = 0, texture = 0;
				auto cleanup = agi::make_scope_exit([&] {
					if (texture)
						glDeleteTextures(1, &texture);
					if (output_framebuffer)
						remove(1, &output_framebuffer);
				});
				gen(1, &output_framebuffer);
				CheckCaptureGl("Create video capture framebuffer");
				bind(GL_FRAMEBUFFER, output_framebuffer);
				CheckCaptureGl("Bind video capture framebuffer");
				glGenTextures(1, &texture);
				glBindTexture(GL_TEXTURE_2D, texture);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, frame_width, frame_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
				attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
				CheckCaptureGl("Allocate video capture framebuffer");
				if (check(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
					throw std::runtime_error("Video capture framebuffer is incomplete");
				glDrawBuffer(GL_COLOR_ATTACHMENT0);
				glReadBuffer(GL_COLOR_ATTACHMENT0);
				glDisable(GL_SCISSOR_TEST);
				glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
				glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
				glClear(GL_COLOR_BUFFER_BIT);
				RenderViewport viewport{.x = 0, .y = 0, .width = frame_width, .height = frame_height};
				renderer->Render(viewport, frame_width, frame_height);
				if (!raw)
					overlay_renderer->Render(viewport, frame_width, frame_height);
				bind_buffer(GL_PIXEL_PACK_BUFFER, 0);
				glPixelStorei(GL_PACK_ALIGNMENT, 1);
				glPixelStorei(GL_PACK_ROW_LENGTH, 0);
				glPixelStorei(GL_PACK_SKIP_ROWS, 0);
				glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
				glReadPixels(0, 0, frame_width, frame_height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
				CheckCaptureGl("Read video capture framebuffer");
			}
			catch (...) {
				capture_error = std::current_exception();
			}
			try {
				CheckCaptureGl("Restore video capture state");
			}
			catch (...) {
				if (!capture_error)
					capture_error = std::current_exception();
			}
			if (capture_error)
				for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
				}
		});
		if (capture_error)
			std::rethrow_exception(capture_error);
		for (int y = 0; y < frame_height / 2; ++y) {
			auto first = image.rgba.begin() + static_cast<ptrdiff_t>(pitch * y);
			auto last = image.rgba.begin() + static_cast<ptrdiff_t>(pitch * (frame_height - 1 - y));
			std::swap_ranges(first, first + static_cast<ptrdiff_t>(pitch), last);
		}
		return image;
	}
	std::vector<unsigned char> CaptureRgba() { return surface->CaptureRgba(); }
};

CompositedVideoSurface::CompositedVideoSurface(GuiWindow& window, GuiBoundsComposition& composition,
											   std::function<void(std::exception_ptr)> report_error, std::string_view renderer_backend)
	: impl(std::make_unique<Impl>(window, composition, std::move(report_error), renderer_backend)) {}
CompositedVideoSurface::~CompositedVideoSurface() = default;
void CompositedVideoSurface::Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay) { impl->Present(frame, frame_number, overlay); }
void CompositedVideoSurface::RebindWindow(GuiWindow& window) { impl->RebindWindow(window); }
void CompositedVideoSurface::ZoomContent(double zoom, double x, double y) { impl->ZoomContent(zoom, x, y); }
void CompositedVideoSurface::PanContent(double dx, double dy) { impl->PanContent(dx, dy); }
void CompositedVideoSurface::ResetContentTransform() { impl->ResetContentTransform(); }
void CompositedVideoSurface::SetZoom(double zoom, bool scale_with_dpi) { impl->SetZoom(zoom, scale_with_dpi); }
bool CompositedVideoSurface::TrySetZoom(double zoom, bool scale_with_dpi) { return impl->TrySetZoom(zoom, scale_with_dpi); }
void CompositedVideoSurface::SetAspectRatio(double ratio) { impl->SetAspectRatio(ratio); }
bool CompositedVideoSurface::TrySetAspectRatio(double ratio) { return impl->TrySetAspectRatio(ratio); }
void CompositedVideoSurface::SetFitViewport(bool fit) { impl->SetFitViewport(fit); }
void CompositedVideoSurface::SetOverscanMask(bool enabled) { impl->SetOverscanMask(enabled); }
std::pair<double, double> CompositedVideoSurface::GetSourceDisplaySize() const { return impl->GetSourceDisplaySize(); }
void CompositedVideoSurface::Clear() { impl->Clear(); }
CompositedVideoSurfaceSnapshot CompositedVideoSurface::DebugSnapshot() const { return impl->DebugSnapshot(); }
uint64_t CompositedVideoSurface::DebugInteropRenderCount() const { return impl->DebugInteropRenderCount(); }
CompositedVideoFrameImage CompositedVideoSurface::CaptureFrameRgba(bool raw) { return impl->CaptureFrameRgba(raw); }
std::vector<unsigned char> CompositedVideoSurface::CaptureRgba() { return impl->CaptureRgba(); }

}
