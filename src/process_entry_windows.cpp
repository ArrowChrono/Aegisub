#include "process_entry_windows.h"

#include <libaegisub/scope_exit.h>

#include <cstdio>
#include <iostream>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

namespace aegisub::process_entry {

static std::string WideToUtf8(wchar_t const *value) {
	if (!value)
		return {};
	int size = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1)
		return {};
	std::string out(static_cast<size_t>(size - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, value, -1, out.data(), size, nullptr, nullptr);
	return out;
}

std::vector<std::string> CurrentProcessArgs() {
	int argc = 0;
	auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv)
		return {};
	auto release = agi::make_scope_exit([&] { LocalFree(argv); });
	std::vector<std::string> args;
	args.reserve(argc);
	for (int i = 0; i < argc; ++i)
		args.push_back(WideToUtf8(argv[i]));
	return args;
}

static bool HasBoundStdHandle(DWORD handle_id) {
	auto handle = GetStdHandle(handle_id);
	if (!handle || handle == INVALID_HANDLE_VALUE)
		return false;
	SetLastError(ERROR_SUCCESS);
	auto const file_type = GetFileType(handle);
	if (file_type != FILE_TYPE_UNKNOWN)
		return true;
	return GetLastError() == ERROR_SUCCESS;
}

static bool EnsurePlainProcessConsoleStreams() {
	auto const needs_stdout = !HasBoundStdHandle(STD_OUTPUT_HANDLE);
	auto const needs_stderr = !HasBoundStdHandle(STD_ERROR_HANDLE);
	if (!needs_stdout && !needs_stderr)
		return false;
	if (!AttachConsole(ATTACH_PARENT_PROCESS))
		return false;
	FILE *stream = nullptr;
	if (needs_stdout) {
		freopen_s(&stream, "CONOUT$", "w", stdout);
		setvbuf(stdout, nullptr, _IONBF, 0);
	}
	if (needs_stderr) {
		freopen_s(&stream, "CONOUT$", "w", stderr);
		setvbuf(stderr, nullptr, _IONBF, 0);
	}
	std::ios::sync_with_stdio(true);
	std::cout.clear();
	std::cerr.clear();
	std::clog.clear();
	return true;
}

ScopedParentConsoleAttachment::ScopedParentConsoleAttachment()
	: attached(EnsurePlainProcessConsoleStreams()) {
}

ScopedParentConsoleAttachment::~ScopedParentConsoleAttachment() {
	if (!attached)
		return;
	std::cout.flush();
	std::cerr.flush();
	std::clog.flush();
	fflush(stdout);
	fflush(stderr);
	FreeConsole();
}

}
