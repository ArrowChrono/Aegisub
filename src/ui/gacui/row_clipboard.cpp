#include "row_clipboard.h"
#include "translation_service.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace aegisub::gacui {
namespace {

constexpr char const *N_(char const *source) { return source; }

[[noreturn]] void Fail(char const *operation) {
	auto error = GetLastError();
	throw std::system_error(static_cast<int>(error ? error : ERROR_GEN_FAILURE), std::system_category(), _(operation));
}

UINT Format(char const *name) {
	auto format = RegisterClipboardFormatA(name);
	if (!format)
		Fail(N_("Register clipboard format"));
	return format;
}

class ClipboardOpen {
	bool open = true;

	public:
	explicit ClipboardOpen(HWND owner) {
		if (!OpenClipboard(owner))
			Fail(N_("Open clipboard"));
	}
	~ClipboardOpen() {
		if (open)
			CloseClipboard();
	}
	void Close() {
		if (!CloseClipboard())
			Fail(N_("Close clipboard"));
		open = false;
	}
	ClipboardOpen(ClipboardOpen const&) = delete;
	ClipboardOpen& operator=(ClipboardOpen const&) = delete;
};

class GlobalMemory {
	HGLOBAL handle;

	public:
	explicit GlobalMemory(std::size_t size) : handle(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size)) {
		if (!handle)
			Fail(N_("Allocate clipboard data"));
	}
	~GlobalMemory() {
		if (handle)
			GlobalFree(handle);
	}
	GlobalMemory(GlobalMemory const&) = delete;
	GlobalMemory& operator=(GlobalMemory const&) = delete;
	void Copy(void const *source, std::size_t size) const {
		auto *destination = GlobalLock(handle);
		if (!destination)
			Fail(N_("Lock clipboard allocation"));
		std::memcpy(destination, source, size);
		GlobalUnlock(handle);
	}
	void Publish(UINT format) {
		if (!SetClipboardData(format, handle))
			Fail(N_("Publish clipboard data"));
		handle = nullptr; // Windows now owns the allocation.
	}
};

class ClipboardDataLock {
	HGLOBAL handle;
	void const *bytes = nullptr;
	std::size_t size = 0;

	public:
	explicit ClipboardDataLock(UINT format) : handle(GetClipboardData(format)) {
		if (!handle)
			Fail(N_("Read clipboard data"));
		size = GlobalSize(handle);
		if (!size)
			throw std::runtime_error(_("Clipboard data has no readable storage"));
		bytes = GlobalLock(handle);
		if (!bytes)
			Fail(N_("Lock clipboard data"));
	}
	~ClipboardDataLock() { GlobalUnlock(handle); }
	ClipboardDataLock(ClipboardDataLock const&) = delete;
	ClipboardDataLock& operator=(ClipboardDataLock const&) = delete;
	[[nodiscard]] void const *Data() const { return bytes; }
	[[nodiscard]] std::size_t Size() const { return size; }
};

std::string ReadBytes(UINT format) {
	if (!IsClipboardFormatAvailable(format))
		return {};
	ClipboardDataLock data(format);
	auto *first = static_cast<char const *>(data.Data());
	auto size = data.Size();
	// wxCustomDataObject on Windows publishes verbatim bytes, without a size
	// prefix. GlobalAlloc may round the allocation and leave trailing NUL padding.
	while (size && first[size - 1] == '\0')
		--size;
	return {first, size};
}

std::string ReadText() {
	if (!IsClipboardFormatAvailable(CF_UNICODETEXT))
		return {};
	ClipboardDataLock data(CF_UNICODETEXT);
	if (data.Size() % sizeof(wchar_t))
		throw std::runtime_error(_("Clipboard Unicode text has an invalid byte length"));
	auto *first = static_cast<wchar_t const *>(data.Data());
	auto *end = first + data.Size() / sizeof(wchar_t);
	auto *last = std::find(first, end, L'\0');
	if (last == end)
		throw std::runtime_error(_("Clipboard Unicode text is not terminated"));
	auto length = last - first;
	if (!length)
		return {};
	if (length > std::numeric_limits<int>::max())
		throw std::length_error(_("Clipboard Unicode text exceeds the Windows conversion range"));
	auto count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, first, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
	if (!count)
		Fail(N_("Decode clipboard Unicode text"));
	std::string result(static_cast<std::size_t>(count), '\0');
	if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, first, static_cast<int>(length), result.data(), count, nullptr, nullptr))
		Fail(N_("Decode clipboard Unicode text"));
	return result;
}

std::wstring EncodeText(std::string const& text) {
	if (text.find('\0') != std::string::npos)
		throw std::invalid_argument(_("Clipboard text cannot contain an embedded NUL"));
	if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
		throw std::length_error(_("Clipboard text exceeds the Windows conversion range"));
	if (text.empty())
		return {};
	auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
	if (!count)
		Fail(N_("Encode clipboard Unicode text"));
	std::wstring result(static_cast<std::size_t>(count), L'\0');
	if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), count))
		Fail(N_("Encode clipboard Unicode text"));
	return result;
}

class NativeRowClipboard final : public RowClipboard {
	HWND owner;
	DWORD thread;
	agi::ui::WeakLifetime lifetime;

	void RequireOwner() const {
		DWORD process = 0;
		if (lifetime.expired() || GetCurrentThreadId() != thread ||
			GetWindowThreadProcessId(owner, &process) != thread || process != GetCurrentProcessId())
			throw std::runtime_error("The clipboard owner is no longer available on this thread");
	}

	public:
	NativeRowClipboard(HWND owner, agi::ui::WeakLifetime lifetime)
		: owner(owner), thread(GetCurrentThreadId()), lifetime(std::move(lifetime)) {
		RequireOwner();
	}
	subtitle_clipboard::Data Read() override {
		RequireOwner();
		auto exact = Format(subtitle_clipboard::ExactFormat);
		auto folds = Format(subtitle_clipboard::FoldingFormat);
		ClipboardOpen clipboard(owner);
		subtitle_clipboard::Data result{.text = ReadText(), .exact = ReadBytes(exact), .folds = ReadBytes(folds)};
		clipboard.Close();
		return result;
	}
	void Write(subtitle_clipboard::Data const& data) override {
		RequireOwner();
		auto exact = Format(subtitle_clipboard::ExactFormat);
		auto folds = Format(subtitle_clipboard::FoldingFormat);
		auto text = EncodeText(data.text);
		auto text_size = (text.size() + 1) * sizeof(wchar_t);
		GlobalMemory text_memory(text_size);
		text_memory.Copy(text.c_str(), text_size);
		std::unique_ptr<GlobalMemory> exact_memory;
		std::unique_ptr<GlobalMemory> folds_memory;
		if (!data.exact.empty()) {
			exact_memory = std::make_unique<GlobalMemory>(data.exact.size());
			exact_memory->Copy(data.exact.data(), data.exact.size());
		}
		if (!data.folds.empty()) {
			folds_memory = std::make_unique<GlobalMemory>(data.folds.size());
			folds_memory->Copy(data.folds.data(), data.folds.size());
		}
		// Prepare every buffer before clearing the old clipboard. Publishing
		// multiple Win32 formats is not atomic: any failure remains an error, so
		// the caller retains cut rows even if an earlier format was published.
		ClipboardOpen clipboard(owner);
		if (!EmptyClipboard())
			Fail(N_("Clear clipboard for row copy"));
		text_memory.Publish(CF_UNICODETEXT);
		if (exact_memory)
			exact_memory->Publish(exact);
		if (folds_memory)
			folds_memory->Publish(folds);
		clipboard.Close();
	}
};

}

std::shared_ptr<RowClipboard> CreateNativeRowClipboard(std::uintptr_t owner_handle, agi::ui::WeakLifetime lifetime) {
	return std::make_shared<NativeRowClipboard>(reinterpret_cast<HWND>(owner_handle), std::move(lifetime));
}

}
