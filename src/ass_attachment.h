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

#pragma once

#include "ass_entry.h"

#include <libaegisub/fs_fwd.h>

#include <boost/flyweight.hpp>
#include <memory>
#include <vector>

/// @class AssAttachment
class AssAttachment final : public AssEntry {
	/// ASS uuencoded entry data, including header.
	std::shared_ptr<const std::string> entry_data;

	/// Name of the attached file, with SSA font mangling if it is a ttf
	boost::flyweight<std::string> filename;

	AssEntryGroup group;
	[[nodiscard]] std::vector<char> Decode() const;

public:
	/// Get the size of the attached file in bytes
	size_t GetSize() const;

	/// Extract the contents of this attachment to a file
	/// @param filename Path to save the attachment to
	void Extract(agi::fs::path const& filename) const;
	/// Batch extraction never replaces a file created since planning.
	void ExtractNew(agi::fs::path const& target) const;

	/// Get the name of the attached file
	/// @param raw If false, remove the SSA filename mangling
	std::string GetFileName(bool raw=false) const;

	/// Borrowed until the last copy of this entry is released.
	std::string const& GetEntryData() const { return *entry_data; }
	AssEntryGroup Group() const override;

	/// Complete encoded entry, including the CRLF after the header.
	AssAttachment(std::string entry, AssEntryGroup group);
	AssAttachment(agi::fs::path const& name, AssEntryGroup group);
};

std::string AttachmentLeafName(std::string name);
std::vector<agi::fs::path> PlanAttachmentExtraction(agi::fs::path const& directory, std::vector<std::string> const& names);
