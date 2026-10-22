#include "native_file_drop.h"
#include "localization.h"

#include <GacUI.Windows.h>
#include <CommCtrl.h>
#include <shellapi.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include <libaegisub/scope_exit.h>

#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui {

class NativeFileDropTarget::Impl {
	HWND handle = nullptr;
	std::function<void(std::vector<agi::fs::path>)> dropped;
	std::function<void(std::exception_ptr)> report_error;

	static LRESULT CALLBACK NativeProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) noexcept {
		auto *self = reinterpret_cast<Impl *>(data);
		if (message == WM_NCDESTROY) {
			DragAcceptFiles(hwnd, FALSE);
			RemoveWindowSubclass(hwnd, NativeProc, id);
			self->handle = nullptr;
			return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		if (message != WM_DROPFILES)
			return DefSubclassProc(hwnd, message, wparam, lparam);
		std::function<void(std::exception_ptr)> report_error;
		try {
			std::vector<agi::fs::path> paths;
			{
				auto drop = reinterpret_cast<HDROP>(wparam);
				auto finish = agi::make_scope_exit([drop] { DragFinish(drop); });
				report_error = self->report_error;
				auto const count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
				paths.reserve(count);
				for (UINT index = 0; index < count; ++index) {
					auto const size = DragQueryFileW(drop, index, nullptr, 0);
					if (size == 0 || size == (std::numeric_limits<UINT>::max)())
						throw std::runtime_error(_("Could not query a dropped file path"));
					std::wstring path(static_cast<std::size_t>(size) + 1, L'\0');
					if (DragQueryFileW(drop, index, path.data(), size + 1) != size)
						throw std::runtime_error(_("Could not copy a dropped file path"));
					path.resize(size);
					paths.emplace_back(std::move(path));
				}
			}
			auto dropped = self->dropped;
			dropped(std::move(paths));
		}
		catch (...) {
			if (report_error)
				report_error(std::current_exception());
			else
				self->report_error(std::current_exception());
		}
		return 0;
	}

	public:
	Impl(vl::presentation::controls::GuiWindow& window,
		 std::function<void(std::vector<agi::fs::path>)> dropped,
		 std::function<void(std::exception_ptr)> report_error)
		: dropped(std::move(dropped)), report_error(std::move(report_error)) {
		auto *native = window.GetNativeWindow();
		auto *form = native ? vl::presentation::windows::GetWindowsForm(native) : nullptr;
		if (!form || !form->GetWindowHandle())
			throw std::invalid_argument(_("File drop requires a native Windows GacUI host"));
		handle = form->GetWindowHandle();
		if (!SetWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
			throw std::runtime_error(_("Could not install the native file drop handler"));
		DragAcceptFiles(handle, TRUE);
	}

	~Impl() {
		if (handle) {
			DragAcceptFiles(handle, FALSE);
			RemoveWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this));
		}
	}
};

NativeFileDropTarget::NativeFileDropTarget(vl::presentation::controls::GuiWindow& window,
										   std::function<void(std::vector<agi::fs::path>)> dropped,
										   std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(window, std::move(dropped), std::move(report_error))) {}

NativeFileDropTarget::~NativeFileDropTarget() = default;

}
