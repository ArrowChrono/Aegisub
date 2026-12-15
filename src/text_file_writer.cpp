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

/// @file text_file_writer.cpp
/// @brief Write plain text files line by line
/// @ingroup utility
///

#include "text_file_writer.h"

#include <libaegisub/charset_conv.h>
#include <unicode/utf8.h>

static bool IsValidUtf8(std::string const& text) {
	for (size_t offset = 0; offset < text.size();) {
		UChar32 codepoint;
		U8_NEXT(reinterpret_cast<uint8_t const *>(text.data()), offset, text.size(), codepoint);
		if (codepoint < 0) {
			return false;
		}
	}
	return true;
}

// Delegation makes rollback active even if encoding or BOM setup throws.
TextFileWriter::TextFileWriter(agi::fs::path const& filename)
: file(filename, true) { }

TextFileWriter::TextFileWriter(agi::fs::path const& filename, std::string const& encoding)
: TextFileWriter(filename)
{
	auto const name = agi::charset::GetEncodingName(encoding);
	// An empty argument defaults to UTF-8, but "Local" resolves to iconv's empty locale name.
	if (encoding.empty() || name == "utf-8" || name == "UTF-8") {
		validate_utf8 = name != encoding;
	}
	else {
		conv = std::make_unique<agi::charset::IconvWrapper>("utf-8", name.c_str(), true);
		newline = conv->Convert(newline);
	}

	try {
		// Write the BOM
		WriteLineToFile("\xEF\xBB\xBF", false);
	}
	catch (agi::charset::ConversionFailure&) {
		// If the BOM could not be converted to the target encoding it isn't needed
	}
}

TextFileWriter::~TextFileWriter() {
	file.Cancel();
}

void TextFileWriter::Close() {
	file.Close();
}

void TextFileWriter::WriteLineToFile(std::string const& line, bool addLineBreak) {
	// Only the display name historically passed malformed UTF-8 through the platform converter.
	if (validate_utf8 && !IsValidUtf8(line)) {
		conv = std::make_unique<agi::charset::IconvWrapper>("utf-8", "utf-8", true);
		validate_utf8 = false;
	}
	if (conv) {
		auto converted = conv->Convert(line);
		file.Get().write(converted.data(), converted.size());
	}
	else
		file.Get().write(line.data(), line.size());

	if (addLineBreak)
		file.Get().write(newline.data(), newline.size());
}
