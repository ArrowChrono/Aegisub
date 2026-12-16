// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file ass_style_storage.cpp
/// @brief Manage stores of styles
/// @ingroup style_editor
///

#include "ass_style_storage.h"

#include "ass_file.h"
#include "ass_parse_error.h"
#include "ass_style.h"
#include "options.h"

#include <algorithm>
#include <sstream>
#include <utility>

#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/line_iterator.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

AssStyleStorage::~AssStyleStorage() { }
void AssStyleStorage::clear() { style.clear(); }
void AssStyleStorage::push_back(std::unique_ptr<AssStyle> new_style) { style.emplace_back(std::move(new_style)); }

AssStyleStorage::AssStyleStorage(AssStyleStorage const& other)
: file(other.file), original(other.original), published(other.published), partial(other.partial) {
	style.reserve(other.size());
	for (auto const& item : other)
		push_back(std::make_unique<AssStyle>(*item));
}

namespace {
std::string read_catalog(agi::fs::path const& path) {
	auto length = agi::fs::Size(path);
	if (!std::in_range<std::streamsize>(length) || length > std::string{}.max_size())
		throw agi::fs::ReadDenied(path);
	auto in = agi::io::Open(path, true);
	std::string bytes(static_cast<size_t>(length), '\0');
	if (!in->read(bytes.data(), static_cast<std::streamsize>(length)) || in->peek() != std::char_traits<char>::eof() || in->bad())
		throw agi::fs::ReadDenied(path);
	return bytes;
}
}

std::string AssStyleStorage::Serialize() const {
	std::string bytes = "\xEF\xBB\xBF";
	for (auto const& row : style) {
		bytes += row->GetEntryData();
#ifdef _WIN32
		bytes += '\r';
#endif
		bytes += '\n';
	}
	return bytes;
}

void AssStyleStorage::CheckUnchanged() const {
	try {
		if (read_catalog(file) == original) return;
	}
	catch (agi::Exception const& err) {
		throw Conflict(err.GetMessage());
	}
	throw Conflict(agi::fs::PathToString(file));
}

void AssStyleStorage::SaveNew(agi::fs::path filename) {
	if (partial || filename.empty()) throw agi::fs::WriteDenied(filename);
	auto bytes = Serialize();
	auto output = bytes;
	agi::fs::CreateDirectory(filename.parent_path());
	std::span<const char> remaining(bytes);
	auto result = agi::io::PublishNew(filename, [&] { return std::exchange(remaining, {}); });
	if (result.already_exists) throw Conflict(agi::fs::PathToString(filename));
	if (result.error) throw agi::fs::WriteDenied(filename);
	file = std::move(filename);
	original = std::move(bytes);
	published = std::move(output);
}

void AssStyleStorage::Save() {
	if (!CanSave()) throw agi::fs::WriteDenied(file);
	auto bytes = Serialize();
	CheckUnchanged();
	if (bytes == published) return;

	auto output = bytes;
	agi::io::Save out(file, true);
	auto cancel = agi::make_scope_exit([&] { out.Cancel(); });
	out.Get() << bytes;
	// There is still a race between the last read and the filesystem operation.
	out.Close([&] { CheckUnchanged(); });
	cancel.release();
	original = std::move(bytes);
	published = std::move(output);
}

void AssStyleStorage::RemoveCatalog() {
	if (!CanSave()) throw agi::fs::WriteDenied(file);
	CheckUnchanged();
	if (!agi::fs::Remove(file)) throw Conflict(agi::fs::PathToString(file));
	*this = AssStyleStorage{};
}

void AssStyleStorage::Load(agi::fs::path const& filename) {
	AssStyleStorage loaded;
	loaded.file = filename;
	loaded.original = read_catalog(filename);
	std::istringstream in(loaded.original);
	for (auto line : agi::line_iterator<std::string>(in)) {
		if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
		if (line.empty()) continue;
		if (!line.starts_with("Style:")) {
			loaded.partial = true;
			continue;
		}
		try {
			loaded.push_back(std::make_unique<AssStyle>(line));
		}
		catch (SubtitleFormatParseError const&) {
			loaded.partial = true;
		}
	}
	if (in.bad() || !in.eof()) throw agi::fs::ReadDenied(filename);
	loaded.published = loaded.Serialize();
	*this = std::move(loaded);
}

void AssStyleStorage::LoadCatalog(std::string const& catalogname) {
	Load(GetCatalogPath(catalogname));
}

void AssStyleStorage::Delete(int idx) {
	style.erase(style.begin() + idx);
}

std::vector<std::string> AssStyleStorage::GetNames() {
	std::vector<std::string> names;
	for (auto const& cur : style)
		names.emplace_back(cur->name);
	return names;
}

AssStyle *AssStyleStorage::GetStyle(std::string const& name) {
	for (auto& cur : style) {
		if (agi::util::strings::iequals(cur->name, name))
			return cur.get();
	}
	return nullptr;
}

std::vector<std::string> AssStyleStorage::GetCatalogs() {
	std::vector<std::string> catalogs;
	if (!config::path)
		return catalogs;
	for (auto const& file : agi::fs::DirectoryIterator(config::path->Decode("?user/catalog/"), "*.sty"))
		catalogs.push_back(agi::fs::PathToString(agi::fs::PathFromString(file).stem()));
	return catalogs;
}

agi::fs::path AssStyleStorage::GetCatalogPath(std::string const& catalogname) {
	if (catalogname.empty() || !config::path)
		return {};
	return config::path->Decode("?user/catalog/" + catalogname + ".sty");
}

bool AssStyleStorage::CatalogExists(std::string const& catalogname) {
	auto filename = GetCatalogPath(catalogname);
	if (filename.empty()) return false;
	return agi::fs::FileExists(filename);
}

void AssStyleStorage::ReplaceIntoFile(AssFile &file) {
	// Only replace the seed from LoadDefault, never an earlier catalog row.
	if (file.Styles.size() == 1 && file.Styles.front().name == "Default"
		&& std::ranges::any_of(style, [](auto const& item) { return item->name == "Default"; }))
		delete &file.Styles.front();
	for (auto const& s : style) {
		file.Styles.push_back(*new AssStyle(*s));
	}
}

