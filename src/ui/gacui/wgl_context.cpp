#include "wgl_context.h"

namespace aegisub::gacui {

WglContext::~WglContext() { Reset(); }

char const *WglContext::Create() {
	constexpr wchar_t class_name[] = L"AegisubGacCompositedGLContext";
	WNDCLASSW cls{};
	cls.style = CS_OWNDC;
	cls.lpfnWndProc = DefWindowProcW;
	cls.hInstance = GetModuleHandleW(nullptr);
	cls.lpszClassName = class_name;
	if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		return "RegisterClassW";
	window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, class_name, L"", WS_POPUP,
							 0, 0, 1, 1, nullptr, nullptr, cls.hInstance, nullptr);
	if (!window)
		return "CreateWindowExW hidden context";
	dc = GetDC(window);
	if (!dc)
		return "GetDC";
	PIXELFORMATDESCRIPTOR format{};
	format.nSize = sizeof(format);
	format.nVersion = 1;
	format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	format.iPixelType = PFD_TYPE_RGBA;
	format.cColorBits = 32;
	format.cAlphaBits = 8;
	auto pixel_format = ChoosePixelFormat(dc, &format);
	if (!pixel_format || !SetPixelFormat(dc, pixel_format, &format))
		return "SetPixelFormat";
	context = wglCreateContext(dc);
	return context ? nullptr : "wglCreateContext";
}

void WglContext::Reset() noexcept {
	if (context) {
		if (wglGetCurrentContext() == context)
			wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(context);
		context = nullptr;
	}
	if (dc) {
		ReleaseDC(window, dc);
		dc = nullptr;
	}
	if (window) {
		DestroyWindow(window);
		window = nullptr;
	}
}

}
