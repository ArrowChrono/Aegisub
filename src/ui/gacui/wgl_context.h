#pragma once

#include <Windows.h>

namespace aegisub::gacui {

// Owns a hidden native window and a legacy WGL context on the calling thread.
class WglContext final {
	HWND window = nullptr;
	HDC dc = nullptr;
	HGLRC context = nullptr;

	public:
	WglContext() = default;
	WglContext(WglContext const&) = delete;
	WglContext& operator=(WglContext const&) = delete;
	~WglContext();

	// Returns the failed Win32 operation, leaving GetLastError available.
	[[nodiscard]] char const *Create();
	void Reset() noexcept;
	[[nodiscard]] HDC Dc() const { return dc; }
	[[nodiscard]] HGLRC Handle() const { return context; }
};

}
