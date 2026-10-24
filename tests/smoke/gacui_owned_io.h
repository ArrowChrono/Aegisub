#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage

#include <libaegisub/scope_exit.h>

#include <array>
#include <chrono>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

namespace aegisub::gacui::smoke {

// The framework IO command activates its target. Never run it on the user's
// interactive desktop; the smoke supervisor supplies a fresh private desktop.
inline void RequireIsolatedKeyDesktop() {
	auto name = [](HANDLE object) {
		std::array<wchar_t, 256> value{};
		DWORD needed = 0;
		if (!GetUserObjectInformationW(object, UOI_NAME, value.data(), static_cast<DWORD>(sizeof(value)), &needed))
			throw std::runtime_error("Cannot verify keyboard smoke desktop isolation");
		return std::wstring(value.data());
	};
	auto own = GetThreadDesktop(GetCurrentThreadId());
	auto current = name(own);
	if (!current.starts_with(L"AegisubResizeProbe_"))
		throw std::runtime_error("Native key IO requires the supervisor's isolated desktop");
	BOOL receives_input = TRUE;
	DWORD needed = 0;
	if (!GetUserObjectInformationW(own, UOI_IO, &receives_input, static_cast<DWORD>(sizeof(receives_input)), &needed))
		throw std::runtime_error("Cannot verify the keyboard smoke is off the input desktop");
	if (receives_input)
		throw std::runtime_error("Refusing native key IO on the active input desktop");
}

inline void FlushOwnedWindowTasks(vl::presentation::controls::GuiWindow& window, void (&require_desktop)() = RequireIsolatedKeyDesktop, std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5)) {
	using namespace vl::presentation;
	require_desktop();
	auto *native = window.GetNativeWindow();
	auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
	if (!native || !service || !service->IsInMainThread(native))
		throw std::runtime_error("Owned task dispatch requires the native UI async service");
	auto finished = std::make_shared<bool>(false);
	vl::Func<void()> barrier = [finished] { *finished = true; };
	try {
		service->InvokeInMainThread(native, barrier);
	}
	catch (...) {
		std::terminate();
	}
	if (auto const local_limit = std::chrono::steady_clock::now() + std::chrono::seconds(5); deadline > local_limit) deadline = local_limit;
	std::exception_ptr failure;
	for (int attempt = 0; attempt < 32 && !*finished && std::chrono::steady_clock::now() < deadline; ++attempt) {
		try {
			service->ExecuteAsyncTasks();
		}
		catch (...) {
			if (!failure)
				failure = std::current_exception();
		}
	}
	if (!*finished)
		std::terminate();
	if (failure)
		std::rethrow_exception(failure);
}

class OwnedKeyIo {
	vl::presentation::controls::GuiWindow& window;
	vl::presentation::IoCommandState state;

	public:
	explicit OwnedKeyIo(vl::presentation::controls::GuiWindow& owner) : window(owner) {}
	OwnedKeyIo(OwnedKeyIo const&) = delete;
	OwnedKeyIo& operator=(OwnedKeyIo const&) = delete;
	void RunWithOSSuper(vl::WString const& command) {
		using namespace vl::presentation;
		RequireIsolatedKeyDesktop();
		bool const already_pressed = state.pressingKeys.Contains(VKEY::KEY_LWIN);
		if (!already_pressed)
			state.pressingKeys.Add(VKEY::KEY_LWIN);
		auto restore = agi::make_scope_exit([&] {
			if (!already_pressed)
				state.pressingKeys.Remove(VKEY::KEY_LWIN);
		});
		Run(command);
	}
	void Run(vl::WString const& command) {
		using namespace vl::presentation;
		RequireIsolatedKeyDesktop();
		auto *native = window.GetNativeWindow();
		auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
		if (!native || !service || !service->IsInMainThread(native))
			throw std::runtime_error("Owned key IO requires the native UI async service");
		auto result = windows::RunIOCommandOnWindowsNativeWindow(&state, native, command);
		if (result != L"Queued") {
			auto detail = vl::wtou8(vl::WString(L"Native key IO rejected [") + command + L"]: " + result);
			throw std::runtime_error(std::string(reinterpret_cast<char const *>(detail.Buffer()), static_cast<std::size_t>(detail.Length())));
		}
		FlushOwnedWindowTasks(window);
	}
};
}
