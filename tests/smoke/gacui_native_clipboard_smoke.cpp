#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include "ui/gacui/row_clipboard.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using aegisub::gacui::CreateNativeRowClipboard;
using Data = aegisub::subtitle_clipboard::Data;
void Require(bool value, std::string_view reason) {
	if (!value)
		throw std::runtime_error(std::string(reason));
}
class Handle {
	HANDLE value = nullptr;

	public:
	explicit Handle(HANDLE value) : value(value) { Require(value && value != INVALID_HANDLE_VALUE, "Cannot create native clipboard synchronization object"); }
	~Handle() { CloseHandle(value); }
	Handle(Handle const&) = delete;
	Handle& operator=(Handle const&) = delete;
	[[nodiscard]] HANDLE Get() const { return value; }
};
class Window {
	HWND value = nullptr;

	public:
	Window() {
		value = CreateWindowExW(0, L"STATIC", L"Native clipboard smoke", 0, 0, 0, 1, 1, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
		Require(value != nullptr, "Cannot create private clipboard owner");
	}
	~Window() {
		if (value)
			DestroyWindow(value);
	}
	Window(Window const&) = delete;
	Window& operator=(Window const&) = delete;
	[[nodiscard]] HWND Get() const { return value; }
	void Destroy() {
		Require(DestroyWindow(value) != 0, "Cannot destroy private clipboard owner");
		value = nullptr;
	}
};
std::wstring ObjectName(HANDLE object) {
	DWORD bytes = 0;
	GetUserObjectInformationW(object, UOI_NAME, nullptr, 0, &bytes);
	Require(bytes >= sizeof(wchar_t) && bytes < 4096, "Cannot determine private station/desktop name");
	std::vector<wchar_t> name(bytes / sizeof(wchar_t) + 1);
	Require(GetUserObjectInformationW(object, UOI_NAME, name.data(), bytes, &bytes) != 0, "Cannot verify private station/desktop identity");
	return name.data();
}
struct Arguments {
	std::wstring station, desktop, ready, release;
	bool holder = false;
};
Arguments Parse(int count, wchar_t **values) {
	Arguments args;
	for (int i = 1; i < count; ++i) {
		std::wstring_view key = values[i];
		if (key == L"--hold") {
			args.holder = true;
			continue;
		}
		Require(i + 1 < count, "Missing native probe argument value");
		if (key == L"--station")
			args.station = values[++i];
		else if (key == L"--desktop")
			args.desktop = values[++i];
		else if (key == L"--ready")
			args.ready = values[++i];
		else if (key == L"--release")
			args.release = values[++i];
		else
			throw std::runtime_error("Unexpected native clipboard probe argument");
	}
	return args;
}
void VerifyIsolation(Arguments const& args) {
	Require(!args.station.empty() && !args.desktop.empty(), "Private station and desktop must be explicitly supplied");
	Require(_wcsicmp(args.station.c_str(), L"WinSta0") != 0, "Refusing native clipboard acceptance on the user window station");
	Require(ObjectName(GetProcessWindowStation()) == args.station, "Actual process window station does not match the private supervisor station");
	Require(ObjectName(GetThreadDesktop(GetCurrentThreadId())) == args.desktop, "Actual thread desktop does not match the private supervisor desktop");
	// No clipboard APIs, including format/sequence queries, precede this check.
}
bool Equal(Data const& left, Data const& right) { return left.text == right.text && left.exact == right.exact && left.folds == right.folds; }
template <class Action>
void Throws(Action&& action) {
	bool failed = false;
	try {
		action();
	}
	catch (std::exception const&) {
		failed = true;
	}
	Require(failed, "A failing native clipboard operation unexpectedly succeeded");
}
class OpenClipboardScope {
	public:
	explicit OpenClipboardScope(HWND owner) { Require(OpenClipboard(owner) != 0, "Cannot open isolated clipboard for independent verification"); }
	~OpenClipboardScope() { CloseClipboard(); }
	OpenClipboardScope(OpenClipboardScope const&) = delete;
	OpenClipboardScope& operator=(OpenClipboardScope const&) = delete;
};
std::string RawBytes(UINT format) {
	auto memory = GetClipboardData(format);
	Require(memory != nullptr, "Required private native format was not published");
	auto size = GlobalSize(memory);
	auto *bytes = static_cast<char const *>(GlobalLock(memory));
	Require(bytes != nullptr, "Cannot inspect native clipboard allocation");
	while (size && bytes[size - 1] == '\0')
		--size;
	std::string value(bytes, size);
	GlobalUnlock(memory);
	return value;
}
std::wstring RawText() {
	auto memory = GetClipboardData(CF_UNICODETEXT);
	Require(memory != nullptr, "CF_UNICODETEXT was not published");
	auto size = GlobalSize(memory);
	auto *text = static_cast<wchar_t const *>(GlobalLock(memory));
	Require(text != nullptr, "Cannot inspect Unicode clipboard allocation");
	auto *end = text + size / sizeof(wchar_t);
	auto *last = std::find(text, end, L'\0');
	if (last == end) {
		GlobalUnlock(memory);
		throw std::runtime_error("Native Unicode text is not terminated");
	}
	std::wstring result(text, last);
	GlobalUnlock(memory);
	return result;
}
void PublishPlain(HWND owner, std::wstring const& text) {
	auto memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (text.size() + 1) * sizeof(wchar_t));
	Require(memory != nullptr, "Cannot prepare independent Unicode payload");
	auto *bytes = GlobalLock(memory);
	if (!bytes) {
		GlobalFree(memory);
		throw std::runtime_error("Cannot fill independent Unicode payload");
	}
	std::memcpy(bytes, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
	GlobalUnlock(memory);
	OpenClipboardScope clipboard(owner);
	if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory)) {
		GlobalFree(memory);
		throw std::runtime_error("Cannot publish independent Unicode payload");
	}
}
void PublishBytes(HWND owner, UINT format, std::vector<unsigned char> const& bytes, bool unterminated = false) {
	auto memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
	Require(memory != nullptr, "Cannot prepare malformed/padded clipboard fixture");
	auto *target = GlobalLock(memory);
	if (!target) {
		GlobalFree(memory);
		throw std::runtime_error("Cannot fill malformed/padded clipboard fixture");
	}
	// Include allocation rounding in the unterminated fixture, so no incidental
	// allocator NUL can turn it into a valid Unicode string.
	std::memset(target, unterminated ? 0x41 : 0, GlobalSize(memory));
	std::memcpy(target, bytes.data(), bytes.size());
	GlobalUnlock(memory);
	OpenClipboardScope clipboard(owner);
	if (!EmptyClipboard() || !SetClipboardData(format, memory)) {
		GlobalFree(memory);
		throw std::runtime_error("Cannot publish malformed/padded private clipboard fixture");
	}
}
std::wstring Quote(std::wstring const& value) {
	Require(value.find(L'"') == std::wstring::npos, "Unexpected quote in owned test process argument");
	return L"\"" + value + L"\"";
}
class HolderProcess {
	HANDLE process = nullptr;
	HANDLE release;

	public:
	DWORD id = 0;
	HolderProcess(Arguments const& args, std::wstring const& ready_name, std::wstring const& release_name, HANDLE release) : release(release) {
		std::vector<wchar_t> path(32768);
		auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
		Require(length > 0 && length < path.size(), "Cannot determine owned native probe executable");
		std::wstring executable(path.data(), length);
		auto command = Quote(executable) + L" --hold --station " + Quote(args.station) + L" --desktop " + Quote(args.desktop) + L" --ready " + Quote(ready_name) + L" --release " + Quote(release_name);
		auto desktop = args.station + L"\\" + args.desktop;
		STARTUPINFOW startup{};
		startup.cb = sizeof(startup);
		startup.lpDesktop = desktop.data();
		startup.dwFlags = STARTF_USESHOWWINDOW;
		startup.wShowWindow = SW_HIDE;
		PROCESS_INFORMATION info{};
		Require(CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info) != 0, "Cannot start the owned private-station clipboard holder");
		process = info.hProcess;
		id = info.dwProcessId;
		CloseHandle(info.hThread);
	}
	~HolderProcess() {
		if (!process)
			return;
		if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
			SetEvent(release);
			if (WaitForSingleObject(process, 500) == WAIT_TIMEOUT) {
				TerminateProcess(process, 90);
				WaitForSingleObject(process, 1000);
			}
		}
		CloseHandle(process);
	}
	HolderProcess(HolderProcess const&) = delete;
	HolderProcess& operator=(HolderProcess const&) = delete;
	void WaitReady(HANDLE ready) {
		HANDLE waits[]{ready, process};
		Require(WaitForMultipleObjects(2, waits, FALSE, 5000) == WAIT_OBJECT_0, "Private clipboard holder did not acquire its lock before the finite deadline");
	}
	void Finish() {
		Require(SetEvent(release) != 0 && WaitForSingleObject(process, 5000) == WAIT_OBJECT_0, "Private clipboard holder did not exit after release");
		DWORD code = 0;
		Require(GetExitCodeProcess(process, &code) != 0 && code == 0, "Private clipboard holder reported a failure");
	}
};
int Hold(Arguments const& args) {
	Require(!args.ready.empty() && !args.release.empty(), "Holder events were not supplied");
	Handle ready(OpenEventW(EVENT_MODIFY_STATE, FALSE, args.ready.c_str()));
	Handle release(OpenEventW(SYNCHRONIZE, FALSE, args.release.c_str()));
	Window window;
	OpenClipboardScope clipboard(window.Get());
	Require(SetEvent(ready.Get()) != 0, "Cannot announce private clipboard lock");
	Require(WaitForSingleObject(release.Get(), 10000) == WAIT_OBJECT_0, "Private clipboard holder exceeded its total lock deadline");
	return 0;
}
void Run(Arguments const& args, std::ofstream& report) {
	auto pass = [&](char const *name) { report << "PASS " << name << '\n'
											   << std::flush; };
	pass("NativeClipboardVerifiesPrivateWindowStation");
	Window owner;
	auto lifetime = agi::ui::MakeLifetime();
	auto clipboard = CreateNativeRowClipboard(reinterpret_cast<std::uintptr_t>(owner.Get()), lifetime);
	Data expected{.text = "Unicode 字幕 🌏\r\nnext", .exact = "Dialogue: 2,0:00:01.234,0:00:02.789,Default,,0,0,0,,字幕 🌏", .folds = "0 1 1\n"};
	clipboard->Write(expected);
	auto exact = RegisterClipboardFormatW(L"AegisubInternalDialogueExactMsV1");
	auto folds = RegisterClipboardFormatW(L"AegisubInternalDialogueFoldingV1");
	Require(exact && folds, "Cannot identify shared wx/Gac private formats");
	{
		OpenClipboardScope open(owner.Get());
		Require(RawText() == L"Unicode 字幕 🌏\r\nnext" && RawBytes(exact) == expected.exact && RawBytes(folds) == expected.folds, "Native publication lost independent UTF16 or verbatim private-format bytes");
	}
	Require(Equal(clipboard->Read(), expected), "Native adapter did not read its complete row clipboard publication");
	clipboard->Write({.text = "plain only", .exact = {}, .folds = {}});
	Require(!IsClipboardFormatAvailable(exact) && !IsClipboardFormatAvailable(folds) && Equal(clipboard->Read(), {.text = "plain only", .exact = {}, .folds = {}}), "Plain replacement retained stale private exact/fold formats");
	PublishPlain(owner.Get(), L"Externally supplied Ω\n字幕 🌏");
	Require(Equal(clipboard->Read(), {.text = "Externally supplied Ω\n字幕 🌏", .exact = {}, .folds = {}}), "Adapter failed to decode independently supplied CF_UNICODETEXT");
	{
		OpenClipboardScope open(owner.Get());
		Require(EmptyClipboard() != 0, "Cannot empty the private clipboard");
	}
	Require(Equal(clipboard->Read(), {}), "Empty private clipboard did not read as empty data");
	PublishBytes(owner.Get(), CF_UNICODETEXT, {0x00, 0xD8, 0x00, 0x00});
	Throws([&] { (void)clipboard->Read(); });
	PublishBytes(owner.Get(), CF_UNICODETEXT, std::vector<unsigned char>(8, 0x41), true);
	Throws([&] { (void)clipboard->Read(); });
	std::vector<unsigned char> padded(expected.exact.begin(), expected.exact.end());
	padded.resize(padded.size() + 5, 0);
	PublishBytes(owner.Get(), exact, padded);
	Require(Equal(clipboard->Read(), {.text = {}, .exact = expected.exact, .folds = {}}), "Custom format trailing allocation NUL padding leaked into row data");
	clipboard->Write(expected);
	Throws([&] { clipboard->Write({.text = std::string("bad\0text", 8), .exact = {}, .folds = {}}); });
	Throws([&] { clipboard->Write({.text = std::string("\xF0\x28\x8C\x28", 4), .exact = {}, .folds = {}}); });
	Require(Equal(clipboard->Read(), expected), "Invalid text validation cleared the previous clipboard");
	pass("NativeClipboardPublishesUnicodeAndExactRowFormats");
	auto token = std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
	auto ready_name = L"Local\\AegisubClipboardReady_" + token;
	auto release_name = L"Local\\AegisubClipboardRelease_" + token;
	Handle ready(CreateEventW(nullptr, TRUE, FALSE, ready_name.c_str()));
	Handle release(CreateEventW(nullptr, TRUE, FALSE, release_name.c_str()));
	HolderProcess holder(args, ready_name, release_name, release.Get());
	holder.WaitReady(ready.Get());
	DWORD lock_process = 0;
	auto lock_window = GetOpenClipboardWindow();
	GetWindowThreadProcessId(lock_window, &lock_process);
	Require(lock_window && lock_process == holder.id, "Clipboard contention was not owned by the isolated holder process");
	Throws([&] { (void)clipboard->Read(); });
	Throws([&] { clipboard->Write({.text = "must not replace", .exact = {}, .folds = {}}); });
	holder.Finish();
	Require(Equal(clipboard->Read(), expected), "Failed locked write replaced previously accepted clipboard data");
	pass("NativeClipboardRejectsLockedReadWriteWithoutReplacingData");
	auto short_life = agi::ui::MakeLifetime();
	auto expired = CreateNativeRowClipboard(reinterpret_cast<std::uintptr_t>(owner.Get()), short_life);
	short_life.reset();
	Throws([&] { (void)expired->Read(); });
	Throws([&] { expired->Write({.text = "expired", .exact = {}, .folds = {}}); });
	Window retired;
	auto destroyed = CreateNativeRowClipboard(reinterpret_cast<std::uintptr_t>(retired.Get()), lifetime);
	retired.Destroy();
	Throws([&] { (void)destroyed->Read(); });
	Throws([&] { destroyed->Write({.text = "destroyed", .exact = {}, .folds = {}}); });
	std::exception_ptr thread_error;
	bool wrong_thread_rejected = false;
	std::thread wrong_thread([&] {
		try {
			VerifyIsolation(args);
			Throws([&] { (void)clipboard->Read(); });
			Throws([&] { clipboard->Write({.text = "wrong thread", .exact = {}, .folds = {}}); });
			wrong_thread_rejected = true;
		}
		catch (...) {
			thread_error = std::current_exception();
		}
	});
	wrong_thread.join();
	if (thread_error)
		std::rethrow_exception(thread_error);
	Require(wrong_thread_rejected, "Native owner-thread boundary was not exercised");
	Require(Equal(clipboard->Read(), expected), "Expired/destroyed owner operation touched private clipboard data");
	pass("NativeClipboardRejectsExpiredAndDestroyedOwners");
}
}
int wmain(int count, wchar_t **values) {
	bool holder = false;
	try {
		auto args = Parse(count, values);
		holder = args.holder;
		VerifyIsolation(args);
		if (holder)
			return Hold(args);
		std::ofstream report("native-clipboard-result.txt");
		Require(static_cast<bool>(report), "Cannot create native clipboard report");
		Run(args, report);
		report << "STATUS passed\n"
			   << std::flush;
		return 0;
	}
	catch (std::exception const& error) {
		std::ofstream(holder ? "native-clipboard-holder-result.txt" : "native-clipboard-result.txt", std::ios::app) << "STATUS failed\n"
																													<< error.what() << '\n';
		return 1;
	}
}
