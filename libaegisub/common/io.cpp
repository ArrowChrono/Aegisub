// Copyright (c) 2010, Amar Takhar <verm@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

/// @file io.cpp
/// @brief Windows IO methods.
/// @ingroup libaegisub

#include "libaegisub/io.h"

#include <libaegisub/access.h>
#include "libaegisub/fs.h"
#include "libaegisub/fs_native.h"
#include "libaegisub/log.h"
#include "libaegisub/make_unique.h"
#include "libaegisub/scope_exit.h"
#include "libaegisub/util.h"

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <fcntl.h>
#endif

namespace agi {
	namespace io {

	namespace {
	fs::path TemporaryPath(fs::path const& file) {
		auto temporary = fs::UniquePath(file.parent_path() / fs::PathFromString(fs::PathToString(file.stem()) + "_tmp_%%%%%%%%" + fs::PathToString(file.extension())));
#ifdef _WIN32
		std::error_code error;
		auto native = fs::detail::NativePath(temporary, error);
		if (error)
			throw std::filesystem::filesystem_error("absolute", temporary, error);
		return native;
#else
		return temporary;
#endif
	}
	}

std::unique_ptr<std::istream> Open(fs::path const& file, bool binary) {
	LOG_D("agi/io/open/file") << fs::PathToString(file);

	auto stream = agi::make_unique<std::ifstream>();
	OpenFileStream(*stream, file, binary ? std::ios::binary : std::ios::in);
	if (stream->fail()) {
		acs::CheckFileRead(file);
		throw IOFatal("Unknown fatal error occurred opening " + fs::PathToString(file));
	}

	return std::unique_ptr<std::istream>(stream.release());
}

PublishResult PublishNew(fs::path target, std::function<std::span<const char>()> const& next) {
	auto temporary = target.parent_path() / fs::UniquePath(".aegisub-%%%%%%%%%%%%%%%%.tmp");
#ifdef _WIN32
	std::error_code error;
	target = fs::detail::NativePath(target, error);
	if (error) return {.error = error};
	temporary = fs::detail::NativePath(temporary, error);
	if (error) return {.error = error};
	auto *output = _wfopen(temporary.c_str(), L"wbx");
#else
	auto *output = std::fopen(temporary.c_str(), "wbx");
#endif
	if (!output) return {.error = {errno, std::generic_category()}};
	auto cleanup = agi::make_scope_exit([&] {
		if (output) std::fclose(output);
		std::error_code ec;
		std::filesystem::remove(temporary, ec);
		if (ec) LOG_W("agi/io/publish") << "Removing temporary file failed: " << ec.message();
	});
	for (auto bytes = next(); !bytes.empty(); bytes = next()) {
		if (std::fwrite(bytes.data(), 1, bytes.size(), output) != bytes.size())
			return {.error = {errno, std::generic_category()}};
	}
	if (std::fclose(std::exchange(output, nullptr)) != 0)
		return {.error = {errno, std::generic_category()}};

	// After a rename the temporary name is free for another writer to reuse.
	std::error_code status;
#ifdef _WIN32
	if (!MoveFileExW(temporary.c_str(), target.c_str(), 0))
		status = {static_cast<int>(GetLastError()), std::system_category()};
#elif defined(__linux__) && defined(RENAME_NOREPLACE)
	if (renameat2(AT_FDCWD, temporary.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) != 0)
		status = {errno, std::generic_category()};
#elif defined(__APPLE__) && defined(RENAME_EXCL)
	if (renamex_np(temporary.c_str(), target.c_str(), RENAME_EXCL) != 0)
		status = {errno, std::generic_category()};
#else
	std::filesystem::create_hard_link(temporary, target, status);
	if (!status) return {}; // The original link still needs cleanup.
#endif
	if (!status) cleanup.release();
	return {.error = status, .already_exists = status == std::errc::file_exists};
}

void SaveWith(fs::path const& file, std::function<void(std::ostream&)> const& write, bool binary) {
	Save output(file, binary);
	auto cancel = agi::make_scope_exit([&] { output.Cancel(); });
	write(output.Get());
	output.Close();
	cancel.release();
}

Save::Save(fs::path const& file, bool binary)
	: file_name(file), tmp_name(TemporaryPath(file)) {
	LOG_D("agi/io/save/file") << fs::PathToString(file);

	auto output = agi::make_unique<std::ofstream>();
	OpenFileStream(*output, tmp_name, binary ? std::ios::binary : std::ios::out);
	fp = std::move(output);
	if (!fp->good()) {
		acs::CheckDirWrite(file.parent_path());
		acs::CheckFileWrite(file);
		throw fs::WriteDenied(tmp_name);
	}
}

void Save::Close(std::function<void()> const& before_replace) {
	if (!fp) return;
	fp->flush();
	if (!fp->good()) {
		auto failed_tmp = tmp_name;
		fp.reset();
		throw fs::WriteDenied(failed_tmp);
	}
	fp->close();
	bool const close_failed = fp->fail();
	fp.reset(); // Need to close before rename on Windows to unlock the file
	if (close_failed)
		throw fs::WriteDenied(tmp_name);
	for (int i = 0; i < 10; ++i) {
		if (before_replace) before_replace();
		try {
			fs::Rename(tmp_name, file_name);
			return;
		}
		catch (agi::fs::FileSystemError const&) {
			// Retry up to ten times in case it's just locked by a poorly-written antivirus scanner
			if (i == 9)
				throw;
			util::sleep_for(100);
		}
	}
}

void Save::Cancel() noexcept {
	fp.reset();
	std::error_code error;
	std::filesystem::remove(tmp_name, error);
}

Save::~Save() {
	try {
		Close();
	}
	catch (agi::fs::FileSystemError const&) {}
}

	} // namespace io
} // namespace agi
