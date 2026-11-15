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

#include <stop_token>
#include <string>

class AssFile;
namespace agi { namespace vfr { class Framerate; } }

struct AssWriteOptions {
	bool write_generator = false;
	std::string generator_header;
	bool write_project_garbage = false;
	bool write_ui_state = false;
	bool write_extradata = false;
	// Legacy callers keep file references independently of UI positions.
	bool write_secondary_subtitles_reference = true;
};

// Cancellation is checked before opening the file and between input lines.
// The caller owns any partially read target and decides whether to publish it.
void ReadAssFileForCore(AssFile *target, agi::fs::path const& filename, std::string const& encoding, std::stop_token const& stop = {});
AssFile ReadAssFileForCore(agi::fs::path const& filename, std::string const& encoding, std::stop_token const& stop = {});

char const* AssStorageLineBreak();

void WriteAssFileForCore(const AssFile *src,
                         agi::fs::path const& filename,
                         agi::vfr::Framerate const& fps,
                         std::string const& encoding,
                         AssWriteOptions const& options);
