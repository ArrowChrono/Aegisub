// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
// Copyright (c) 2026, MIR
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
//
// Aegisub Project http://www.aegisub.org/

#pragma once

#include <libaegisub/fs_fwd.h>

#include <string>
#include <vector>

class AssFile;
struct ProjectProperties;
namespace agi { namespace vfr { class Framerate; } }

struct AssReadOptions {
	/// Set each parsed event's Row to its zero-based physical line instead of leaving it unset.
	bool set_source_rows = false;
	/// Append one-based physical lines in parsed style order, including duplicate names.
	std::vector<int> *style_lines = nullptr;
};

struct AssWriteOptions {
	bool write_generator = false;
	std::string generator_header;
	bool write_project_garbage = false;
	bool write_ui_state = false;
	bool write_extradata = false;
	ProjectProperties const *project_override = nullptr;
};

void ReadAssFileForCore(AssFile *target, agi::fs::path const& filename, std::string const& encoding,
                        AssReadOptions options = {});
AssFile ReadAssFileForCore(agi::fs::path const& filename, std::string const& encoding);

char const* AssStorageLineBreak();

void WriteAssFileForCore(const AssFile *src,
                         agi::fs::path const& filename,
                         agi::vfr::Framerate const& fps,
                         std::string const& encoding,
                         AssWriteOptions const& options);
