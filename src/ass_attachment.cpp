// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "ass_attachment.h"

#include <libaegisub/ass/uuencode.h>
#include <libaegisub/fs.h>
#include <libaegisub/file_mapping.h>
#include <libaegisub/io.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <string_view>

// Out-of-line to anchor vtable
AssEntryGroup AssAttachment::Group() const { return group; }

AssAttachment::AssAttachment(std::string const& header, AssEntryGroup group)
: entry_data(header + "\r\n")
, filename(header.substr(10))
, group(group)
{
}

AssAttachment::AssAttachment(agi::fs::path const& name, AssEntryGroup group)
: filename(agi::fs::PathToString(name.filename()))
, group(group)
{
	// SSA stuffs some information about the font in the embedded filename, but
	// nothing else uses it so just do the absolute minimum (0 is the encoding)
	if (agi::util::strings::iends_with(filename.get(), ".ttf"))
		filename = filename.get().substr(0, filename.get().size() - 4) + "_0" + filename.get().substr(filename.get().size() - 4);

	agi::read_file_mapping file(name);
	auto buff = file.read();
	entry_data = (group == AssEntryGroup::FONT ? "fontname: " : "filename: ") + filename.get() + "\r\n";
	entry_data += agi::ass::UUEncode(buff, buff + file.size());
}

namespace {
std::string_view EncodedBody(std::string_view entry) {
	return entry.substr(entry.find('\n') + 1);
}
}

size_t AssAttachment::GetSize() const {
	// UUDecode ignores NUL and line breaks. Each partial group yields one
	// fewer byte than its number of symbols, including a lone trailing symbol.
	auto const symbols = std::ranges::count_if(EncodedBody(entry_data), [](char c) {
		return c && c != '\r' && c != '\n';
	});
	return symbols / 4 * 3 + symbols % 4 * 3 / 4;
}

void AssAttachment::Extract(agi::fs::path const& filename) const {
	auto body = EncodedBody(entry_data);
	auto decoded = agi::ass::UUDecode(body.data(), body.data() + body.size());
	agi::io::Save(filename, true).Get().write(&decoded[0], decoded.size());
}

std::string AssAttachment::GetFileName(bool raw) const {
	if (raw || !agi::util::strings::iends_with(filename.get(), ".ttf")) return filename;

	// Remove stuff after last underscore if it's a font
	std::string::size_type last_under = filename.get().find_last_of('_');
	if (last_under == std::string::npos)
		return filename;

	return filename.get().substr(0, last_under) + ".ttf";
}
