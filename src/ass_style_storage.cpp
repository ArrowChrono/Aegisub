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

#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/line_iterator.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/path.h>
#include <libaegisub/string_utils.h>

AssStyleStorage::~AssStyleStorage() { }
void AssStyleStorage::clear() { style.clear(); }
void AssStyleStorage::push_back(std::unique_ptr<AssStyle> new_style) { style.emplace_back(std::move(new_style)); }

AssStyleStorage::AssStyleStorage(AssStyleStorage const& other)
: file(other.file), partial(other.partial) {
	style.reserve(other.size());
	for (auto const& item : other)
		push_back(std::make_unique<AssStyle>(*item));
}

void AssStyleStorage::Save() const {
	if (!CanSave()) throw agi::fs::WriteDenied(file);

	agi::fs::CreateDirectory(file.parent_path());
	agi::io::Save out(file);
	try {
		out.Get() << "\xEF\xBB\xBF";
		for (auto const& cur : style)
			out.Get() << cur->GetEntryData() << '\n';
		out.Close();
	}
	catch (...) {
		out.Cancel();
		throw;
	}
}

void AssStyleStorage::Load(agi::fs::path const& filename) {
	AssStyleStorage loaded;
	loaded.file = filename;
	try {
		auto in = agi::io::Open(filename);
		for (auto line : agi::line_iterator<std::string>(*in)) {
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
		if (in->bad() || !in->eof()) throw agi::fs::ReadDenied(filename);
	}
	catch (agi::fs::FileNotFound const&) {
		// New catalogs start empty.
	}
	*this = std::move(loaded);
}

void AssStyleStorage::LoadCatalog(std::string const& catalogname) {
	auto filename = GetCatalogPath(catalogname);
	if (filename.empty())
		return;
	Load(filename);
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

