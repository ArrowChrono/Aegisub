#include "composited_video_surface.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <GacUI.Windows.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include "source_frame.h"
#include "subtitle_overlay.h"
#include "video_render_opengl_proc_loader.h"
#include "video_renderer_opengl.h"

#include <libaegisub/scope_exit.h>
#include <GL/glext.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using Microsoft::WRL::ComPtr;

void CheckWindows(bool success, char const *operation) {
	if (!success)
		throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(GetLastError()));
}

void CheckHr(HRESULT result, char const *operation) {
	if (FAILED(result))
		throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(static_cast<unsigned long>(result)));
}

void CheckGl(char const *operation) {
	auto error = glGetError();
	if (error != GL_NO_ERROR)
		throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(error));
}

class CurrentContext final {
	HDC previous_dc = wglGetCurrentDC();
	HGLRC previous_context = wglGetCurrentContext();

	public:
	CurrentContext(HDC dc, HGLRC context) {
		if (!wglMakeCurrent(dc, context)) {
			auto error = GetLastError();
			wglMakeCurrent(previous_dc, previous_context);
			throw std::runtime_error("wglMakeCurrent failed: " + std::to_string(error));
		}
	}
	~CurrentContext() { wglMakeCurrent(previous_dc, previous_context); }
	CurrentContext(CurrentContext const&) = delete;
	CurrentContext& operator=(CurrentContext const&) = delete;
};

template <typename T>
T Load(char const *name) {
	auto proc = reinterpret_cast<T>(opengl::GetProcAddress(name));
	if (!proc)
		throw std::runtime_error(std::string("Composited GL requires ") + name);
	return proc;
}

struct Functions {
	using OpenDevice = HANDLE(WINAPI *)(void *);
	using CloseDevice = BOOL(WINAPI *)(HANDLE);
	using RegisterObject = HANDLE(WINAPI *)(HANDLE, void *, GLuint, GLenum, GLenum);
	using UnregisterObject = BOOL(WINAPI *)(HANDLE, HANDLE);
	using Objects = BOOL(WINAPI *)(HANDLE, GLint, HANDLE *);
	using Extensions = char const *(WINAPI *)(HDC);
	OpenDevice open = Load<OpenDevice>("wglDXOpenDeviceNV");
	CloseDevice close = Load<CloseDevice>("wglDXCloseDeviceNV");
	RegisterObject register_object = Load<RegisterObject>("wglDXRegisterObjectNV");
	UnregisterObject unregister_object = Load<UnregisterObject>("wglDXUnregisterObjectNV");
	Objects lock = Load<Objects>("wglDXLockObjectsNV");
	Objects unlock = Load<Objects>("wglDXUnlockObjectsNV");
	PFNGLGENFRAMEBUFFERSPROC gen_framebuffers = Load<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers");
	PFNGLDELETEFRAMEBUFFERSPROC delete_framebuffers = Load<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers");
	PFNGLBINDFRAMEBUFFERPROC bind_framebuffer = Load<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
	PFNGLFRAMEBUFFERRENDERBUFFERPROC attach = Load<PFNGLFRAMEBUFFERRENDERBUFFERPROC>("glFramebufferRenderbuffer");
	PFNGLCHECKFRAMEBUFFERSTATUSPROC check = Load<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus");
	PFNGLGENRENDERBUFFERSPROC gen_renderbuffers = Load<PFNGLGENRENDERBUFFERSPROC>("glGenRenderbuffers");
	PFNGLDELETERENDERBUFFERSPROC delete_renderbuffers = Load<PFNGLDELETERENDERBUFFERSPROC>("glDeleteRenderbuffers");
};

}

class CompositedVideoSurface::Impl final {
	GuiWindow& window;
	GuiBoundsComposition& composition;
	std::function<void(std::exception_ptr)> report_error;
	vl::Ptr<elements::GuiDirect2DElement> element;
	std::vector<std::function<void()>> disconnect;
	HWND hidden = nullptr;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	std::unique_ptr<Functions> gl;
	std::unique_ptr<OpenGLVideoRenderer> renderer;
	ComPtr<ID3D11Device> device;
	HANDLE interop_device = nullptr;
	ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID2D1Bitmap1> bitmap;
	ID2D1RenderTarget *bitmap_target = nullptr;
	HANDLE interop_object = nullptr;
	GLuint renderbuffer = 0;
	GLuint framebuffer = 0;
	bool locked = false;
	bool dirty = true;
	bool complete = false;
	bool failed = false;
	double aspect = 0.0;
	CompositedVideoSurfaceSnapshot snapshot;
	uint64_t render_count = 0;

	void InvalidateDraw() {
		++snapshot.upload_revision;
		snapshot.drawn_frame_number = -1;
	}

	[[nodiscard]] HWND NativeOwner() const {
		auto native = window.GetNativeWindow();
		auto form = native ? windows::GetWindowsForm(native) : nullptr;
		return form ? form->GetWindowHandle() : nullptr;
	}

	void RequireUsable() {
		if (!IsWindow(NativeOwner())) {
			failed = true;
			throw std::runtime_error("The composited video native owner has been destroyed");
		}
		if (windows::GetD3D11Device() != device.Get())
			failed = true;
		if (failed)
			throw std::runtime_error("Restart the composited video probe after a rendering failure or device change");
	}

	[[nodiscard]] bool IsVisible() const {
		auto native = window.GetNativeWindow();
		if (failed || !native || !IsWindowVisible(NativeOwner()) ||
			composition.GetRelatedControlHost() != &window || !composition.GetEventuallyVisible() ||
			composition.GetOwnedElement().Obj() != element.Obj())
			return false;
		auto clip = composition.GetGlobalBounds();
		for (auto ancestor = composition.GetParent(); ancestor; ancestor = ancestor->GetParent()) {
			auto bounds = ancestor->GetGlobalBounds();
			auto margin = ancestor->GetInternalMargin();
			clip.x1 = std::max(clip.x1, bounds.x1 + margin.left);
			clip.y1 = std::max(clip.y1, bounds.y1 + margin.top);
			clip.x2 = std::min(clip.x2, bounds.x2 - margin.right);
			clip.y2 = std::min(clip.y2, bounds.y2 - margin.bottom);
		}
		auto client = native->Convert(native->GetClientSize());
		return std::min(clip.x2, client.x) > std::max(clip.x1, vl::vint{0}) &&
			   std::min(clip.y2, client.y) > std::max(clip.y1, vl::vint{0});
	}

	void ReleaseOutput() {
		InvalidateDraw();
		bitmap.Reset();
		complete = false;
		if (locked) {
			Unlock();
		}
		if (framebuffer) {
			gl->delete_framebuffers(1, &framebuffer);
			framebuffer = 0;
		}
		if (interop_object) {
			CheckWindows(gl->unregister_object(interop_device, interop_object), "wglDXUnregisterObjectNV");
			interop_object = nullptr;
		}
		if (renderbuffer) {
			gl->delete_renderbuffers(1, &renderbuffer);
			renderbuffer = 0;
		}
		texture.Reset();
	}

	void Cleanup() noexcept {
		bitmap.Reset();
		if (context) {
			auto old_dc = wglGetCurrentDC();
			auto old_context = wglGetCurrentContext();
			if (wglMakeCurrent(dc, context)) {
				try {
					ReleaseOutput();
				}
				catch (...) {
					// Best effort on terminal device/interop failure. Keep COM resources
					// alive until the owning context has released its driver resources.
				}
				renderer.reset();
				if (interop_device) {
					gl->close(interop_device);
					interop_device = nullptr;
				}
			}
			else {
				// Failed wglMakeCurrent leaves this thread with no current context,
				// so renderer destruction cannot delete names in a foreign context.
				// Deleting our context releases any remaining driver resources.
				renderer.reset();
			}
			wglMakeCurrent(old_context == context ? nullptr : old_dc, old_context == context ? nullptr : old_context);
			wglDeleteContext(context);
			context = nullptr;
		}
		if (dc) {
			ReleaseDC(hidden, dc);
			dc = nullptr;
		}
		if (hidden) {
			DestroyWindow(hidden);
			hidden = nullptr;
		}
	}

	void InitializeGraphics() {
		constexpr wchar_t class_name[] = L"AegisubGacCompositedGLContext";
		WNDCLASSW cls{};
		cls.style = CS_OWNDC;
		cls.lpfnWndProc = DefWindowProcW;
		cls.hInstance = GetModuleHandleW(nullptr);
		cls.lpszClassName = class_name;
		CheckWindows(RegisterClassW(&cls) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "RegisterClassW");
		hidden = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, class_name, L"", WS_POPUP,
								 0, 0, 1, 1, nullptr, nullptr, cls.hInstance, nullptr);
		CheckWindows(hidden != nullptr, "CreateWindowExW hidden context");
		dc = GetDC(hidden);
		CheckWindows(dc != nullptr, "GetDC");
		PIXELFORMATDESCRIPTOR format{};
		format.nSize = sizeof(format);
		format.nVersion = 1;
		format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		format.iPixelType = PFD_TYPE_RGBA;
		format.cColorBits = 32;
		format.cAlphaBits = 8;
		auto pixel_format = ChoosePixelFormat(dc, &format);
		CheckWindows(pixel_format && SetPixelFormat(dc, pixel_format, &format), "SetPixelFormat");
		context = wglCreateContext(dc);
		CheckWindows(context != nullptr, "wglCreateContext");
		CurrentContext current(dc, context);
		auto extensions = Load<Functions::Extensions>("wglGetExtensionsStringARB")(dc);
		std::string extension_list = " " + std::string(extensions ? extensions : "") + " ";
		if (extension_list.find(" WGL_NV_DX_interop2 ") == std::string::npos)
			throw std::runtime_error("Composited video requires WGL_NV_DX_interop2; no CPU fallback is available");
		auto version = glGetString(GL_VERSION);
		if (!version)
			throw std::runtime_error("Composited GL did not report its version");
		snapshot.gl_version = reinterpret_cast<char const *>(version);
		gl = std::make_unique<Functions>();
		device = windows::GetD3D11Device();
		if (!device)
			throw std::runtime_error("Composited GL requires the GacUI Direct2D 1.1 D3D11 device");
		interop_device = gl->open(device.Get());
		CheckWindows(interop_device != nullptr, "wglDXOpenDeviceNV (compatible GL/D3D adapter required)");
		renderer = std::make_unique<OpenGLVideoRenderer>(true, true, false);
	}

	void Resize(int width, int height) {
		if (texture && snapshot.width == width && snapshot.height == height)
			return;
		ReleaseOutput();
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = static_cast<UINT>(width);
		desc.Height = static_cast<UINT>(height);
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		CheckHr(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "CreateTexture2D");
		gl->gen_renderbuffers(1, &renderbuffer);
		interop_object = gl->register_object(interop_device, texture.Get(), renderbuffer, GL_RENDERBUFFER, 0x0001 /* WGL_ACCESS_READ_WRITE_NV */);
		CheckWindows(interop_object != nullptr, "wglDXRegisterObjectNV");
		gl->gen_framebuffers(1, &framebuffer);
		CheckGl("Allocate interop framebuffer");
		snapshot.width = width;
		snapshot.height = height;
		dirty = true;
	}

	void Lock() {
		CheckWindows(gl->lock(interop_device, 1, &interop_object), "wglDXLockObjectsNV");
		locked = true;
		gl->bind_framebuffer(GL_FRAMEBUFFER, framebuffer);
		gl->attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderbuffer);
		if (gl->check(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			throw std::runtime_error("Shared GL framebuffer is incomplete");
		glDrawBuffer(GL_COLOR_ATTACHMENT0);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
	}

	void Unlock() {
		gl->bind_framebuffer(GL_FRAMEBUFFER, 0);
		if (!gl->unlock(interop_device, 1, &interop_object)) {
			failed = true;
			CheckWindows(false, "wglDXUnlockObjectsNV");
		}
		locked = false;
	}

	void UnlockOnFailure() noexcept {
		if (!locked)
			return;
		gl->bind_framebuffer(GL_FRAMEBUFFER, 0);
		if (gl->unlock(interop_device, 1, &interop_object))
			locked = false;
		else
			failed = true;
	}

	void UpdateViewport() {
		auto& viewport = snapshot.viewport;
		viewport = {.x = 0, .y = 0, .width = snapshot.width, .height = snapshot.height};
		if (aspect > 0.0) {
			if (static_cast<double>(snapshot.width) / snapshot.height > aspect)
				viewport.width = std::max(1, static_cast<int>(std::lround(snapshot.height * aspect)));
			else
				viewport.height = std::max(1, static_cast<int>(std::lround(snapshot.width / aspect)));
			viewport.x = (snapshot.width - viewport.width) / 2;
			viewport.y = (snapshot.height - viewport.height) / 2;
		}
	}

	void RenderTexture() {
		auto unlock = agi::make_scope_exit([&] { UnlockOnFailure(); });
		Lock();
		UpdateViewport();
		glDisable(GL_SCISSOR_TEST);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);
		if (snapshot.frame_number >= 0)
			renderer->Render(snapshot.viewport, snapshot.width, snapshot.height);
		CheckGl("Render shared GL texture");
		// A failed ownership handoff is terminal, not an invitation to retry
		// and submit an uncertain texture. Cleanup retains the lock state.
		unlock.release();
		Unlock();
		complete = true;
		dirty = false;
		++render_count;
	}

	void OnRendering(elements::GuiDirect2DElementEventArgs& args) {
		if (failed || !args.rt || args.bounds.Width() <= 0 || args.bounds.Height() <= 0) {
			snapshot.visible = false;
			return;
		}
		RequireUsable();
		float dpi_x = 96, dpi_y = 96;
		args.rt->GetDpi(&dpi_x, &dpi_y);
		// Match GacUI's independently truncated physical edges at fractional DPI.
		// Scaling a width in isolation can disagree with the composed rectangle.
		auto width = std::max(1, static_cast<int>(args.bounds.x2 * dpi_x / 96.0) - static_cast<int>(args.bounds.x1 * dpi_x / 96.0));
		auto height = std::max(1, static_cast<int>(args.bounds.y2 * dpi_y / 96.0) - static_cast<int>(args.bounds.y1 * dpi_y / 96.0));
		{
			CurrentContext current(dc, context);
			Resize(width, height);
			if (dirty)
				RenderTexture();
		}
		if (bitmap_target != args.rt) {
			bitmap.Reset();
			bitmap_target = args.rt;
		}
		if (!bitmap) {
			ComPtr<ID2D1DeviceContext> target;
			CheckHr(args.rt->QueryInterface(IID_PPV_ARGS(target.GetAddressOf())), "Query D2D1.1 device context");
			ComPtr<IDXGISurface> surface;
			CheckHr(texture.As(&surface), "Query shared DXGI surface");
			auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
													  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
			CheckHr(target->CreateBitmapFromDxgiSurface(surface.Get(), &properties, bitmap.GetAddressOf()), "Create interop D2D bitmap");
		}
		// GL bottom row maps to D3D top row. Flip only this image, preserving
		// the composition's existing transform and clip for subsequent controls.
		D2D1_MATRIX_3X2_F old_transform{};
		args.rt->GetTransform(&old_transform);
		auto restore = agi::make_scope_exit([&] { args.rt->SetTransform(old_transform); });
		auto flip = D2D1::Matrix3x2F::Scale(1.0f, -1.0f,
											D2D1::Point2F(0, static_cast<float>(args.bounds.y1 + args.bounds.y2) / 2.0f));
		args.rt->SetTransform(flip * old_transform);
		args.rt->DrawBitmap(bitmap.Get(),
							D2D1::RectF(static_cast<float>(args.bounds.x1), static_cast<float>(args.bounds.y1),
										static_cast<float>(args.bounds.x2), static_cast<float>(args.bounds.y2)),
							1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
		snapshot.visible = true;
		snapshot.drawn_revision = snapshot.upload_revision;
		snapshot.drawn_frame_number = snapshot.frame_number;
		++snapshot.present_count;
	}

	void ReportError() noexcept {
		InvalidateDraw();
		failed = true;
		snapshot.visible = false;
		try {
			if (report_error)
				report_error(std::current_exception());
		}
		catch (...) {
		}
	}

	public:
	Impl(GuiWindow& window, GuiBoundsComposition& composition, std::function<void(std::exception_ptr)> report_error)
		: window(window), composition(composition), report_error(std::move(report_error)) {
		if (!IsWindow(NativeOwner()))
			throw std::invalid_argument("Composited video requires a Windows native GacUI window, not hosted or remote mode");
		if (composition.GetOwnedElement())
			throw std::invalid_argument("Composited video requires a dedicated empty composition");
		try {
			InitializeGraphics();
			element = vl::Ptr(elements::GuiDirect2DElement::Create());
			auto before = element->BeforeRenderTargetChanged.AttachLambda([this](GuiGraphicsComposition *, elements::GuiDirect2DElementEventArgs&) {
				InvalidateDraw();
				bitmap.Reset();
				bitmap_target = nullptr;
				snapshot.visible = false;
			});
			disconnect.emplace_back([this, before] { element->BeforeRenderTargetChanged.Detach(before); });
			auto render = element->Rendering.AttachLambda([this](GuiGraphicsComposition *, elements::GuiDirect2DElementEventArgs& args) {
				try {
					OnRendering(args);
				}
				catch (...) {
					ReportError();
				}
			});
			disconnect.emplace_back([this, render] { element->Rendering.Detach(render); });
			composition.SetOwnedElement(element);
			window.GetGraphicsHost()->RequestRender();
		}
		catch (...) {
			for (auto const& detach : disconnect)
				detach();
			Cleanup();
			throw;
		}
	}

	~Impl() {
		for (auto const& detach : disconnect)
			detach();
		if (composition.GetOwnedElement().Obj() == element.Obj())
			composition.SetOwnedElement(nullptr);
		Cleanup();
	}

	void Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay) {
		InvalidateDraw();
		RequireUsable();
		if (!frame.IsValid() || frame.pixel_format != SourceFramePixelFormat::Bgra8 || frame_number < 0)
			throw std::invalid_argument("Composited video requires a valid BGRA frame and nonnegative index");
		// Context acquisition can fail before the upload catch has a usable GL
		// context. Mark it terminal without resetting resources in another context.
		auto mark_failure = agi::make_scope_exit([&] { failed = true; });
		CurrentContext current(dc, context);
		try {
			renderer->UploadFrame(frame);
			renderer->UploadOverlay(overlay);
		}
		catch (...) {
			failed = true;
			snapshot.frame_number = -1;
			dirty = true;
			renderer->Reset();
			window.GetGraphicsHost()->RequestRender();
			throw;
		}
		aspect = GetSourceFrameDisplayAspectRatio(frame.geometry);
		if (!(aspect > 0.0) || !std::isfinite(aspect))
			aspect = static_cast<double>(frame.width) / frame.height;
		snapshot.frame_number = frame_number;
		dirty = true;
		window.GetGraphicsHost()->RequestRender();
		mark_failure.release();
	}

	void Clear() {
		InvalidateDraw();
		RequireUsable();
		CurrentContext current(dc, context);
		renderer->Reset();
		snapshot.frame_number = -1;
		aspect = 0;
		dirty = true;
		window.GetGraphicsHost()->RequestRender();
	}

	[[nodiscard]] CompositedVideoSurfaceSnapshot DebugSnapshot() const {
		auto result = snapshot;
		result.visible = result.visible && IsVisible();
		result.failed = failed;
		return result;
	}
	[[nodiscard]] uint64_t DebugInteropRenderCount() const { return render_count; }

	std::vector<unsigned char> CaptureRgba() {
		RequireUsable();
		if (!complete || !texture)
			return {};
		CurrentContext current(dc, context);
		auto unlock = agi::make_scope_exit([&] { UnlockOnFailure(); });
		Lock();
		auto pitch = static_cast<size_t>(snapshot.width) * 4;
		if (static_cast<size_t>(snapshot.height) > std::numeric_limits<size_t>::max() / pitch)
			throw std::overflow_error("Composited video capture is too large");
		std::vector<unsigned char> pixels(pitch * snapshot.height);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, snapshot.width, snapshot.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
		CheckGl("Read diagnostic interop framebuffer");
		unlock.release();
		Unlock();
		for (int y = 0; y < snapshot.height / 2; ++y) {
			auto first = pixels.begin() + static_cast<ptrdiff_t>(pitch * y);
			auto last = pixels.begin() + static_cast<ptrdiff_t>(pitch * (snapshot.height - 1 - y));
			std::swap_ranges(first, first + static_cast<ptrdiff_t>(pitch), last);
		}
		return pixels;
	}
};

CompositedVideoSurface::CompositedVideoSurface(GuiWindow& window, GuiBoundsComposition& composition,
											   std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(window, composition, std::move(report_error))) {}
CompositedVideoSurface::~CompositedVideoSurface() = default;
void CompositedVideoSurface::Present(SourceFrame const& frame, int frame_number, SubtitleOverlay const *overlay) { impl->Present(frame, frame_number, overlay); }
void CompositedVideoSurface::Clear() { impl->Clear(); }
CompositedVideoSurfaceSnapshot CompositedVideoSurface::DebugSnapshot() const { return impl->DebugSnapshot(); }
uint64_t CompositedVideoSurface::DebugInteropRenderCount() const { return impl->DebugInteropRenderCount(); }
std::vector<unsigned char> CompositedVideoSurface::CaptureRgba() { return impl->CaptureRgba(); }

}
