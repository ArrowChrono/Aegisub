// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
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

#pragma once

#include <libaegisub/exception.h>
#include <libaegisub/fs_fwd.h>

#include <span>
#include <vector>

namespace agi::keyframe {
/// An empty list or strictly increasing, nonnegative frame indices.
/// The current video's length does not constrain an external file.
class List {
	std::vector<int> frames;

public:
	List() = default;
	/// Throws std::invalid_argument for invalid generated data.
	explicit List(std::vector<int> values);
	/// Borrow until the list is replaced, moved from or destroyed.
	[[nodiscard]] std::span<int const> Frames() const& noexcept { return frames; }
	[[nodiscard]] std::span<int const> Frames() const&& = delete;
};

/// Load a keyframe file. Format errors and I/O failures are distinct.
List Load(agi::fs::path const& filename);
void Save(agi::fs::path const& filename, List const& keyframes);

DEFINE_EXCEPTION(Error, Exception);
}
