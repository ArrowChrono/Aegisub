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

#include <libaegisub/fs_native.h>
#include <unicode/unistr.h>

#include <algorithm>
#include <cstdio>
#include <set>
#include <string_view>
#include <utility>

// Out-of-line to anchor vtable
AssEntryGroup AssAttachment::Group() const { return group; }

namespace {
std::string EncodeAttachment(agi::fs::path const& name, AssEntryGroup group) {
	auto filename = agi::fs::PathToString(name.filename());
	// SSA stores the encoding in the TTF filename.
	if (agi::util::strings::iends_with(filename, ".ttf"))
		filename.insert(filename.size() - 4, "_0");

	agi::read_file_mapping file(name);
	auto buff = file.read();
	auto entry = (group == AssEntryGroup::FONT ? "fontname: " : "filename: ") + filename + "\r\n";
	entry += agi::ass::UUEncode(buff, buff + file.size());
	return entry;
}
}

AssAttachment::AssAttachment(std::string entry, AssEntryGroup group)
: entry_data(std::make_shared<const std::string>(std::move(entry)))
, filename(entry_data->substr(10, entry_data->find("\r\n") - 10))
, group(group)
{
}

AssAttachment::AssAttachment(agi::fs::path const& name, AssEntryGroup group)
: AssAttachment(EncodeAttachment(name, group), group)
{
}

namespace {
std::string_view EncodedBody(std::string_view entry) {
	return entry.substr(entry.find('\n') + 1);
}
}

size_t AssAttachment::GetSize() const {
	// UUDecode ignores NUL and line breaks. Each partial group yields one
	// fewer byte than its number of symbols, including a lone trailing symbol.
	auto const symbols = std::ranges::count_if(EncodedBody(*entry_data), [](char c) {
		return c && c != '\r' && c != '\n';
	});
	return symbols / 4 * 3 + symbols % 4 * 3 / 4;
}

std::vector<char> AssAttachment::Decode() const {
	auto body = EncodedBody(*entry_data);
	return agi::ass::UUDecode(body.data(), body.data() + body.size());
}

void AssAttachment::Extract(agi::fs::path const& filename) const {
	auto decoded = Decode();
	agi::io::Save output(filename, true);
	try {
		if (!decoded.empty())
			output.Get().write(decoded.data(), decoded.size());
		output.Close();
	}
	catch (...) {
		output.Cancel();
		throw;
	}
}

void AssAttachment::ExtractNew(agi::fs::path const& target) const {
	auto decoded = Decode();
	// A file can appear after planning. Never replace it without confirmation.
#ifdef _WIN32
	std::error_code ec;
	auto path = agi::fs::detail::NativePath(target, ec);
	if (ec) throw agi::fs::WriteDenied(target);
	auto *out = _wfopen(path.c_str(), L"wbx");
#else
	auto const& path = target;
	auto *out = std::fopen(path.c_str(), "wbx");
#endif
	if (!out) throw agi::fs::WriteDenied(target);
	bool written = decoded.empty() || std::fwrite(decoded.data(), 1, decoded.size(), out) == decoded.size();
	if (std::fclose(out) != 0 || !written) {
		std::filesystem::remove(path);
		throw agi::fs::WriteDenied(target);
	}
}

std::string AssAttachment::GetFileName(bool raw) const {
	auto name = filename.get();
	if (!raw && agi::util::strings::iends_with(name, "_0.ttf"))
		name.erase(name.size() - 6, 2);
	return name;
}

std::string AttachmentLeafName(std::string name) {
	// ASS files may contain paths from a different operating system.
	name.erase(0, name.find_last_of("/\\") + 1);
	for (char& c : name)
		if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"|?*").find(c) != std::string_view::npos) c = '_';
	name.erase(name.find_last_not_of(" .") + 1);
	if (name.empty()) return "attachment";
	auto stem = agi::util::strings::to_lower_copy(name.substr(0, name.find('.')));
	stem.erase(stem.find_last_not_of(' ') + 1);
	if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" || stem == "conout$" ||
		((stem.starts_with("com") || stem.starts_with("lpt")) && stem.size() == 4 && stem[3] >= '0' && stem[3] <= '9'))
		name.insert(name.begin(), '_');
	return name;
}

std::vector<agi::fs::path> PlanAttachmentExtraction(agi::fs::path const& directory, std::vector<std::string> const& names) {
	std::set<std::string> used;
	auto reserve = [&](agi::fs::path const& name) {
		std::string key;
		icu::UnicodeString::fromUTF8(agi::fs::PathToString(name)).foldCase().toUTF8String(key);
		return used.insert(key).second;
	};
	for (auto const& item : std::filesystem::directory_iterator(directory))
		reserve(item.path().filename());

	std::vector<agi::fs::path> targets;
	targets.reserve(names.size());
	for (auto const& name : names) {
		auto base = agi::fs::PathFromString(AttachmentLeafName(name));
		auto leaf = base;
		for (size_t n = 2; !reserve(leaf); ++n) {
			leaf = base.stem();
			leaf += "-" + std::to_string(n);
			leaf += base.extension();
		}
		targets.push_back(directory / leaf);
	}
	return targets;
}
