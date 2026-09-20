#pragma once

#include <GacUI.Windows.h>
#include <CommCtrl.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include <libaegisub/scope_exit.h>
#include <exception>
#include <functional>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
// GacUI Direct2D WM_PAINT marks the host dirty; native sizing may starve its
// ordinary timer. Run its public render tick after resize paint, without a
// nested message loop or an extra drawing/presentation transaction. UI thread only.
class ResizeRepaint {
	HWND handle = nullptr;
	bool pending = false;
	bool refreshing = false;
	std::function<void(std::exception_ptr)> error;

	static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
								 UINT_PTR id, DWORD_PTR data) noexcept {
		auto *self = reinterpret_cast<ResizeRepaint *>(data);
		if (message == WM_NCDESTROY) {
			RemoveWindowSubclass(hwnd, Proc, id);
			self->handle = nullptr;
			return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		auto result = DefSubclassProc(hwnd, message, wparam, lparam);
		DWORD_PTR current = 0;
		if (!GetWindowSubclass(hwnd, Proc, id, &current) || current != data)
			return result;
		if (message == WM_SIZE && wparam != SIZE_MINIMIZED)
			self->pending = true;
		if ((message == WM_PAINT || message == WM_EXITSIZEMOVE) && self->pending && !self->refreshing) {
			self->pending = false;
			self->refreshing = true;
			auto reset = agi::make_scope_exit([&] { self->refreshing = false; });
			try {
				vl::presentation::GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			}
			catch (...) {
				try {
					if (self->error)
						self->error(std::current_exception());
				}
				catch (...) {
				}
			}
		}
		return result;
	}

	public:
	ResizeRepaint(vl::presentation::controls::GuiWindow& window,
				  std::function<void(std::exception_ptr)> report_error) : error(std::move(report_error)) {
		auto *native = window.GetNativeWindow();
		auto *form = native ? vl::presentation::windows::GetWindowsForm(native) : nullptr;
		if (!form || !form->GetWindowHandle())
			throw std::invalid_argument("Resize repaint requires a native Windows GacUI host");
		handle = form->GetWindowHandle();
		if (!SetWindowSubclass(handle, Proc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
			throw std::runtime_error("Could not install the native resize repaint handler");
	}
	~ResizeRepaint() {
		if (handle)
			RemoveWindowSubclass(handle, Proc, reinterpret_cast<UINT_PTR>(this));
	}
	ResizeRepaint(ResizeRepaint const&) = delete;
	ResizeRepaint& operator=(ResizeRepaint const&) = delete;
};
}
