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

/// @file io.h
/// @brief Public interface for IO methods.
/// @ingroup libaegisub

#include <libaegisub/exception.h>
#include <libaegisub/fs_fwd.h>
#include <libaegisub/fs_native.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <span>

namespace agi {
	namespace io {

DEFINE_EXCEPTION(IOError, Exception);
DEFINE_EXCEPTION(IOFatal, IOError);

inline void OpenFileStream(std::ifstream& stream, fs::path const& file, std::ios::openmode mode = std::ios::in) {
#ifdef _WIN32
	std::error_code error;
	auto const native = fs::detail::NativePath(file, error);
	if (error) {
		stream.setstate(std::ios::failbit);
		return;
	}
	stream.open(native.c_str(), mode);
#else
	stream.open(file, mode);
#endif
}

inline void OpenFileStream(std::ofstream& stream, fs::path const& file, std::ios::openmode mode = std::ios::out) {
#ifdef _WIN32
	std::error_code error;
	auto const native = fs::detail::NativePath(file, error);
	if (error) {
		stream.setstate(std::ios::failbit);
		return;
	}
	stream.open(native.c_str(), mode);
#else
	stream.open(file, mode);
#endif
}

inline std::ifstream OpenInputFileStream(fs::path const& file, std::ios::openmode mode = std::ios::in) {
	std::ifstream stream;
	OpenFileStream(stream, file, mode);
	return stream;
}

inline std::ofstream OpenOutputFileStream(fs::path const& file, std::ios::openmode mode = std::ios::out) {
	std::ofstream stream;
	OpenFileStream(stream, file, mode);
	return stream;
}

std::unique_ptr<std::istream> Open(fs::path const& file, bool binary = false);

struct PublishResult {
	std::error_code error;
	/// Only a conflict at the final destination permits comparing the winner.
	bool already_exists = false;
};

/// Publish a complete sibling temporary file without replacing a destination.
/// Consume each chunk before requesting the next. An empty span ends the stream.
/// Source exceptions propagate after cleanup. Unsupported filesystems fail closed.
[[nodiscard]] PublishResult PublishNew(fs::path target, std::function<std::span<const char>()> const& next);

/// Replace the destination only after the writer, flush, and close succeed.
/// Propagate failures after discarding the temporary file.
void SaveWith(fs::path const& file, std::function<void(std::ostream&)> const& write, bool binary = false);

class Save {
	std::unique_ptr<std::ofstream> fp;
	const fs::path file_name;
	const fs::path tmp_name;

public:
	Save(fs::path const& file, bool binary = false);
	~Save();
	std::ostream& Get() { return *fp; }
	/// A throwing check stops publication before any rename attempt, including retries.
	void Close(std::function<void()> const& before_replace = {});
	/// Discard an unfinished save without replacing the destination. Idempotent.
	void Cancel() noexcept;
};

	} // namespace io
} // namespace agi
