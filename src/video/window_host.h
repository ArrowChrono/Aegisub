#pragma once

#include <wx/window.h>
#ifdef _WIN32
#include <wx/app.h>
#include <windows.h>
#include <stdexcept>

// Keep the existing Win32 class and private DC for UI automation and late
// WGL fallback. Native windows need neither a pixel format nor a GL context.
class VideoWindowHost : public wxWindow {
	protected:
	explicit VideoWindowHost(wxWindow *parent) {
		if (!CreateBase(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxFULL_REPAINT_ON_RESIZE))
			throw std::runtime_error("Could not initialize video window");
		parent->AddChild(this);
		WXDWORD ex = 0;
		auto flags = MSWGetCreateWindowFlags(&ex) | WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
		auto name = wxApp::GetRegisteredClassName(wxS("wxGLCanvas"), -1, CS_OWNDC);
		if (!name || !MSWCreate(name, nullptr, wxDefaultPosition, wxDefaultSize, flags, ex))
			throw std::runtime_error("Could not create video window");
	}
};

class VideoGLContext final {
	HWND window;
	HDC dc;
	HGLRC context = nullptr;

	public:
	explicit VideoGLContext(wxWindow *host) : window(host->GetHandle()), dc(window ? ::GetDC(window) : nullptr) {
		if (!dc) return;
		if (!GetPixelFormat(dc)) {
			PIXELFORMATDESCRIPTOR spec{};
			spec.nSize = sizeof(spec);
			spec.nVersion = 1;
			spec.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
			spec.iPixelType = PFD_TYPE_RGBA;
			spec.cColorBits = 24;
			spec.cAlphaBits = 8;
			spec.cStencilBits = 8;
			int format = ChoosePixelFormat(dc, &spec);
			if (!format || !SetPixelFormat(dc, format, &spec)) return;
		}
		context = wglCreateContext(dc);
	}
	VideoGLContext(VideoGLContext const&) = delete;
	VideoGLContext& operator=(VideoGLContext const&) = delete;
	~VideoGLContext() {
		if (context) {
			if (wglGetCurrentContext() == context) wglMakeCurrent(nullptr, nullptr);
			wglDeleteContext(context);
		}
		if (dc) ::ReleaseDC(window, dc);
	}
	[[nodiscard]] HGLRC GetGLRC() const noexcept { return context; }
	[[nodiscard]] HDC GetHDC() const noexcept { return dc; }
	[[nodiscard]] bool IsOK() const noexcept { return context != nullptr; }
	bool Activate() const { return context && wglMakeCurrent(dc, context); }
};
#else
#include <wx/glcanvas.h>
using VideoGLContext = wxGLContext;
class VideoWindowHost : public wxGLCanvas {
	protected:
	explicit VideoWindowHost(wxWindow *parent);
};
#endif
