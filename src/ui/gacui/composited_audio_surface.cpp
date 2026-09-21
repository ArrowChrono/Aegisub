#include "composited_audio_surface.h"

#include <optional>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

class CompositedAudioSurface::Impl {
	std::optional<aegisub::skia::audio::ContentFrame> frame;
	std::unique_ptr<aegisub::skia::audio::Presenter> presenter;
	SkiaGlContextToken context;
	std::uint64_t renderer_generation = 0;
	bool reset_content = false;
	PrepareFrame prepare;
	std::unique_ptr<CompositedGlSurface> surface;

	void ReleasePresenter(bool current) noexcept {
		if (!presenter) {
			return;
		}
		if (current) {
			presenter->Release(context);
		}
		else {
			presenter->Abandon();
		}
		presenter.reset();
	}

	void Render(CompositedGlTarget const& output) {
		if (reset_content) {
			ReleasePresenter(true);
			reset_content = false;
		}
		if (!frame) {
			return;
		}
		context = {.identity = output.context_identity, .generation = output.context_generation};
		if (!presenter) {
			presenter = std::make_unique<aegisub::skia::audio::Presenter>(aegisub::skia::audio::FailureInjection::None);
			++renderer_generation;
		}
		aegisub::skia::audio::FrameTarget target{
			.context_generation = output.context_generation,
			.width = output.width,
			.height = output.height,
			.sample_count = 0,
			.stencil_bits = 0,
			.framebuffer_id = output.framebuffer_id,
			.bottom_left_origin = true,
		};
		// Prepared models track static revisions across cursor ticks. Explicit
		// Present calls remain full content replacements, as before.
		bool rendered = prepare && presenter->RenderCursorFrame(context, target, *frame);
		if (!rendered) {
			// Missing retained layers are normal after static changes or resize.
			// A failed GL operation is not a cache miss and must remain terminal.
			auto const health = presenter->Health();
			if (health == SkiaGlDeviceHealth::Uninitialized || health == SkiaGlDeviceHealth::Healthy)
				rendered = presenter->RenderContentFrame(context, target, *frame);
		}
		if (!rendered) {
			auto message = presenter->TakeFailureLogMessage();
			throw std::runtime_error(message.empty() ? "Skia audio presenter did not complete its frame" : message);
		}
	}

	public:
	Impl(vl::presentation::controls::GuiWindow& window,
		 vl::presentation::compositions::GuiBoundsComposition& composition,
		 std::function<void(std::exception_ptr)> report_error, PrepareFrame prepare) : prepare(std::move(prepare)) {
		CompositedGlCallbacks callbacks{
			.render = [this](CompositedGlTarget const& output) { Render(output); },
			// Ganesh retains a wrapped FBO surface. Retire it while the old FBO
			// and context still exist, not lazily after the driver's name reuse.
			.release_output = [this] { ReleasePresenter(true); },
			.release_context = [this](bool current) { ReleasePresenter(current); },
			.prepare = [this](CompositedGlLayout const& layout) {
				if (this->prepare)
					frame = this->prepare(layout); },
		};
		surface = std::make_unique<CompositedGlSurface>(window, composition, std::move(callbacks), std::move(report_error));
	}
	~Impl() { surface.reset(); }

	void Present(aegisub::skia::audio::ContentFrame next) {
		// Check native ownership before replacing the retained model. No decode
		// or GPU upload happens until the parent requests its next render.
		surface->WithCurrentContext([&] { frame = std::move(next); });
		surface->Invalidate();
	}
	void Clear() {
		surface->WithCurrentContext([&] { frame.reset(); });
		surface->Invalidate();
	}
	void Invalidate() { surface->Invalidate(); }
	void ResetContent() {
		reset_content = true;
		surface->Invalidate();
	}
	[[nodiscard]] CompositedAudioSurfaceSnapshot DebugSnapshot() const {
		return {
			.surface = surface->DebugSnapshot(),
			.renderer_generation = renderer_generation,
			.has_content = frame.has_value(),
			.presenter = presenter ? presenter->Metrics() : aegisub::skia::audio::PresenterMetrics{},
		};
	}
	[[nodiscard]] std::uint64_t DebugInteropRenderCount() const { return surface->DebugInteropRenderCount(); }
	std::vector<unsigned char> CaptureRgba() { return surface->CaptureRgba(); }
};

CompositedAudioSurface::CompositedAudioSurface(vl::presentation::controls::GuiWindow& window,
											   vl::presentation::compositions::GuiBoundsComposition& composition,
											   std::function<void(std::exception_ptr)> report_error, PrepareFrame prepare)
	: impl(std::make_unique<Impl>(window, composition, std::move(report_error), std::move(prepare))) {}
CompositedAudioSurface::~CompositedAudioSurface() = default;
void CompositedAudioSurface::Present(aegisub::skia::audio::ContentFrame frame) { impl->Present(std::move(frame)); }
void CompositedAudioSurface::Clear() { impl->Clear(); }
void CompositedAudioSurface::Invalidate() { impl->Invalidate(); }
void CompositedAudioSurface::ResetContent() { impl->ResetContent(); }
CompositedAudioSurfaceSnapshot CompositedAudioSurface::DebugSnapshot() const { return impl->DebugSnapshot(); }
std::uint64_t CompositedAudioSurface::DebugInteropRenderCount() const { return impl->DebugInteropRenderCount(); }
std::vector<unsigned char> CompositedAudioSurface::CaptureRgba() { return impl->CaptureRgba(); }

}
