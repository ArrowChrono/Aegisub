// Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "ass_entry.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

class AssFile;

class AssParser {
	class HeaderToProperty;
	std::unique_ptr<HeaderToProperty> property_handler;

	AssFile *target;
	int version;
	std::vector<std::string> compatibility_warnings;
	struct PendingAttachment {
		std::string entry;
		AssEntryGroup group;
	};
	std::optional<PendingAttachment> attach;
	void (AssParser::*state)(std::string const&);

	void ParseAttachmentLine(std::string const& data);
	void ParseEventLine(std::string const& data);
	void ParseStyleLine(std::string const& data);
	void ParseScriptInfoLine(std::string const& data);
	void ParseMetadataLine(std::string const& data);
	void ParseFontLine(std::string const& data);
	void ParseGraphicsLine(std::string const& data);
	void ParseExtradataLine(std::string const &data);
	void UnknownLine(std::string const&) { }
	static std::string SanitizeLine(std::string const& data);
public:
	AssParser(AssFile *target, int version);
	~AssParser();

	std::vector<std::string> const& CompatibilityWarnings() const { return compatibility_warnings; }
	void AddLine(std::string const& data);
	/// Complete a pending full-width or empty attachment at the end of input.
	void Finish();
};
