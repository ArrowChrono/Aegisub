#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vl::presentation::controls {
class GuiWindow;
}
namespace vl::presentation::compositions {
class GuiBoundsComposition;
}

namespace aegisub::gacui {

struct CompositedGlTarget {
	void const *context_identity = nullptr;
	std::uint64_t context_generation = 0;
	unsigned int framebuffer_id = 0;
	int width = 0;
	int height = 0;
};

struct CompositedGlLayout {
	int width = 0;
	int height = 0;
	double logical_width = 0.0;
	double logical_height = 0.0;
	double scale_x = 1.0;
	double scale_y = 1.0;
	bool operator==(CompositedGlLayout const&) const = default;
};

struct CompositedGlCallbacks {
	// The owning GL context is current and its shared FBO is locked and bound.
	// Submit all writes before returning; the host then transfers ownership to D2D.
	std::function<void(CompositedGlTarget const&)> render;
	// Called with the owning context current and shared FBO locked and bound,
	// before deleting that FBO. Release cached wrappers, including on resize.
	std::function<void()> release_output;
	// Called once while retiring the context or after a terminal output-ownership
	// failure. Must not throw. True permits GL release in the owning context;
	// false requires abandoning context-bound resources, even if that context
	// is current, because the shared target may no longer be accessible to GL.
	std::function<void(bool current)> release_context;
	// Lightweight CPU preparation using exact physical bounds, before GL access.
	// Session work must be deferred; never pump messages or perform provider I/O.
	std::function<void(CompositedGlLayout const&)> prepare;
	std::function<void(std::uint64_t)> on_draw_submitted;
};

struct CompositedGlSurfaceSnapshot {
	int width = 0;
	int height = 0;
	std::uint64_t content_revision = 0;
	std::uint64_t drawn_revision = 0;
	// DrawBitmap submissions, not successful parent Present or physical scan-out.
	std::uint64_t present_count = 0;
	bool visible = false;
	bool failed = false;
	std::string gl_version;
};

// UI-thread-only GL/D3D ownership adapter. GacUI alone presents the composed
// parent target: no visible child HWND, independent swap or regular CPU copy.
// Requires D2D 1.1, WGL_NV_DX_interop2 and compatible GL/D3D adapters. Failures
// are terminal; there is no CPU fallback or device-loss recovery.
// Window/composition and callback owners must outlive this object. Destroying
// the native HWND first is safe, but further work then fails explicitly.
class CompositedGlSurface final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	CompositedGlSurface(vl::presentation::controls::GuiWindow& window,
						vl::presentation::compositions::GuiBoundsComposition& composition,
						CompositedGlCallbacks callbacks,
						std::function<void(std::exception_ptr)> report_error);
	~CompositedGlSurface();
	CompositedGlSurface(CompositedGlSurface const&) = delete;
	CompositedGlSurface& operator=(CompositedGlSurface const&) = delete;

	// Synchronous client upload/initialization, without locking the output FBO.
	// The previously current context is restored on success and failure.
	// Context activation or client callback failures make this surface terminal.
	void WithCurrentContext(std::function<void()> const& action);
	// Revoke the previous draw acknowledgement and request, but never force, render.
	void Invalidate();
	// Reparent the composition first, while both native hosts remain alive.
	// Keeps the same-device texture/context; revokes the old host draw gate.
	void RebindWindow(vl::presentation::controls::GuiWindow& window);
	[[nodiscard]] CompositedGlSurfaceSnapshot DebugSnapshot() const;
	[[nodiscard]] std::uint64_t DebugInteropRenderCount() const;
	// Diagnostic only: last completed texture, top-left RGBA8, without rendering.
	std::vector<unsigned char> CaptureRgba();
};

}
