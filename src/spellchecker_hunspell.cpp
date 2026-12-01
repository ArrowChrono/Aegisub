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
//

#ifdef WITH_HUNSPELL
#include "spellchecker_hunspell.h"

#include "options.h"

#include <libaegisub/charset_conv.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/line_iterator.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

#include <hunspell.hxx>

#include <limits>
#include <optional>
#include <set>
#include <sstream>

namespace {
std::string hunspell_path(agi::fs::path const& path) {
#ifdef _WIN32
	// Hunspell selects its wide-character file API only for extended UTF-8 paths.
	auto name = agi::fs::PathToString(std::filesystem::absolute(path).lexically_normal().make_preferred());
	if (name.starts_with(R"(\\?\)")) return name;
	if (name.starts_with(R"(\\)")) return R"(\\?\UNC\)" + name.substr(2);
	return R"(\\?\)" + name;
#else
	return agi::fs::PathToString(path);
#endif
}

bool has_dictionary(agi::fs::path const& dir, std::string const& language) {
	return agi::fs::FileExists(dir / agi::fs::PathFromString(language + ".aff")) &&
	       agi::fs::FileExists(dir / agi::fs::PathFromString(language + ".dic"));
}

// Hunspell stores the byte length of a dictionary word in an unsigned char.
// An oversized word discards the whole native table without failing the constructor.
constexpr size_t max_dictionary_word_bytes = std::numeric_limits<unsigned char>::max();

std::string dictionary_word(std::string line) {
	// Tabs and morphology fields (e.g. " st:root") may follow a word and its flags.
	line.resize(std::min(line.size(), line.find_first_of("\t\r")));
	for (size_t colon = line.find(':', 4); colon != std::string::npos; colon = line.find(':', colon + 1)) {
		if (line[colon - 3] == ' ') {
			line.resize(line.find_last_not_of(' ', colon - 3) + 1);
			break;
		}
	}
	for (size_t slash = line.find('/', 1); slash != std::string::npos; slash = line.find('/', slash)) {
		if (line[slash - 1] != '\\') {
			line.resize(slash);
			break;
		}
		line.erase(slash - 1, 1); // Escaped slash belongs to the word.
	}
	return line;
}

std::vector<std::string> ignored_characters(std::istream& aff) {
	std::vector<std::string> ignored;
	bool utf8 = false;
	for (std::string line; std::getline(aff, line); ) {
		if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
		if (!line.starts_with("SET") && !line.starts_with("IGNORE")) continue;
		std::string directive, value;
		std::istringstream(line) >> directive >> value;
		if (directive == "SET") utf8 = value == "UTF-8";
		if (directive != "IGNORE") continue;
		for (size_t i = 0; i < value.size(); ) {
			auto start = i++;
			while (utf8 && i < value.size() && (static_cast<unsigned char>(value[i]) & 0xc0) == 0x80) ++i;
			ignored.emplace_back(value.substr(start, i - start));
		}
	}
	return ignored;
}

void check_dictionary_files(agi::fs::path const& aff, agi::fs::path const& dic) {
	auto affix = agi::io::Open(aff);
	auto input = agi::io::Open(dic);
	std::string line;
	std::getline(*input, line);
	if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
	int count = 0;
	if (!(std::istringstream(line) >> count) || count <= 0 || input->peek() == std::istream::traits_type::eof())
		throw agi::fs::FileSystemError("Invalid Hunspell dictionary: " + agi::fs::PathToString(dic));

	std::optional<std::vector<std::string>> ignored;
	while (std::getline(*input, line)) {
		if (line.size() <= max_dictionary_word_bytes) continue;
		auto word = dictionary_word(line);
		if (word.size() <= max_dictionary_word_bytes) continue;
		if (!ignored) ignored = ignored_characters(*affix);
		for (auto const& ch : *ignored) agi::util::strings::replace_all_inplace(word, ch, "");
		if (word.size() > max_dictionary_word_bytes)
			throw agi::fs::FileSystemError("Hunspell word exceeds its byte limit in " + agi::fs::PathToString(dic));
	}
	if (input->bad()) throw agi::fs::ReadDenied(dic);
	if (affix->bad()) throw agi::fs::ReadDenied(aff);
}
}

struct HunspellSpellChecker::Dictionary {
	Hunspell hunspell;
	agi::charset::IconvWrapper to_dict, from_dict;
	agi::fs::path user_path;
	std::set<std::string> custom_words;

	Dictionary(agi::fs::path const& aff, agi::fs::path const& dic, agi::fs::path user_path)
	: hunspell(hunspell_path(aff).c_str(), hunspell_path(dic).c_str())
	, to_dict("utf-8", hunspell.get_dic_encoding())
	, from_dict(hunspell.get_dic_encoding(), "utf-8")
	, user_path(std::move(user_path))
	{
		try {
			auto stream = agi::io::Open(this->user_path);
			std::copy_if(++agi::line_iterator<std::string>(*stream), agi::line_iterator<std::string>(),
				std::inserter(custom_words, custom_words.end()), [](auto const& word) { return !word.empty(); });
			if (stream->bad()) throw agi::fs::ReadDenied(this->user_path);
		}
		catch (agi::fs::FileNotFound const&) {
			// The user has not added any words for this language yet.
		}
		for (auto const& word : custom_words) {
			try {
				hunspell.add(to_dict.Convert(word).c_str());
			}
			catch (agi::charset::ConvError const&) {
				// Older versions sometimes saved custom words in the wrong charset.
			}
		}
	}
};

HunspellSpellChecker::HunspellSpellChecker()
: lang_listener(OPT_SUB("Tool/Spell Checker/Language", &HunspellSpellChecker::OnLanguageChanged, this))
, dict_path_listener(OPT_SUB("Path/Dictionary", &HunspellSpellChecker::OnPathChanged, this))
{
	OnLanguageChanged();
}

HunspellSpellChecker::~HunspellSpellChecker() = default;

bool HunspellSpellChecker::CanAddWord(std::string const& word) {
	if (!dictionary) return false;
	try {
		dictionary->to_dict.Convert(word);
		return true;
	}
	catch (agi::charset::ConvError const&) {
		return false;
	}
}

bool HunspellSpellChecker::CanRemoveWord(std::string const& word) {
	return dictionary && dictionary->custom_words.contains(word);
}

void HunspellSpellChecker::AddWord(std::string const& word) {
	UpdateWord(word, true);
}

void HunspellSpellChecker::RemoveWord(std::string const& word) {
	UpdateWord(word, false);
}

void HunspellSpellChecker::UpdateWord(std::string const& word, bool add) {
	if (!dictionary) return;
	auto& dict = *dictionary;
	auto encoded = dict.to_dict.Convert(word);
	auto words = dict.custom_words;
	bool changed = add ? words.insert(word).second : words.erase(word) != 0;
	if (changed) {
		agi::fs::CreateDirectory(dict.user_path.parent_path());
		agi::io::Save writer(dict.user_path);
		writer.Get() << words.size() << '\n';
		std::ranges::copy(words, std::ostream_iterator<std::string>(writer.Get(), "\n"));
		writer.Close();
	}
	if (add)
		dict.hunspell.add(encoded.c_str());
	else
		dict.hunspell.remove(encoded.c_str());
	if (!changed) return;
	dict.custom_words.swap(words);

	// Invalidate other checkers, including a pending snapshot of the old file.
	lang_listener.Block();
	auto unblock = agi::make_scope_exit([this] { lang_listener.Unblock(); });
	auto *language = OPT_SET("Tool/Spell Checker/Language");
	language->SetString(language->GetString());
}

bool HunspellSpellChecker::CheckWord(std::string const& word) {
	if (!dictionary) return true;
	try {
#ifdef HUNSPELL_HAS_STRING_API
		return dictionary->hunspell.spell(dictionary->to_dict.Convert(word));
#else
		return dictionary->hunspell.spell(dictionary->to_dict.Convert(word).c_str()) != 0;
#endif
	}
	catch (agi::charset::ConvError const&) {
		return false;
	}
}

std::vector<std::string> HunspellSpellChecker::GetSuggestions(std::string const& word) {
	std::vector<std::string> suggestions;
	if (!dictionary) return suggestions;

#ifdef HUNSPELL_HAS_STRING_API
	std::vector<std::string> suggestions_dic_encoding = dictionary->hunspell.suggest(dictionary->to_dict.Convert(word));
	suggestions.reserve(suggestions_dic_encoding.size());
	for (std::string& result : suggestions_dic_encoding)
		suggestions.push_back(dictionary->from_dict.Convert(result));
#else
	char **results;
	int n = dictionary->hunspell.suggest(&results, dictionary->to_dict.Convert(word).c_str());

	suggestions.reserve(n);
	// Convert suggestions to UTF-8
	for (int i = 0; i < n; ++i) {
		try {
			suggestions.push_back(dictionary->from_dict.Convert(results[i]));
		}
		catch (agi::charset::ConvError const&) {
			// Shouldn't ever actually happen...
		}
		free(results[i]);
	}

	free(results);
#endif

	return suggestions;
}

std::vector<std::string> HunspellSpellChecker::GetLanguageList() {
	if (languages.empty()) {
		for (auto const& dir : {config::path->Decode("?dictionary/"), config::path->Decode(OPT_GET("Path/Dictionary")->GetString())}) {
			for (auto const& file : agi::fs::DirectoryIterator(dir, "*.dic")) {
				auto lang = file.substr(0, file.size() - 4);
				if (has_dictionary(dir, lang)) languages.push_back(std::move(lang));
			}
		}
		std::ranges::sort(languages);
		languages.erase(std::ranges::unique(languages).begin(), languages.end());
	}
	return languages;
}

void HunspellSpellChecker::OnLanguageChanged() {
	load_lifetime.reset();
	dictionary.reset();
	auto language = OPT_GET("Tool/Spell Checker/Language")->GetString();
	if (language.empty()) {
		state = State::Disabled;
		dictionary_changed();
		return;
	}

	state = State::Loading;
	load_lifetime = agi::ui::MakeLifetime();
	agi::ui::WeakLifetime request = load_lifetime;
	auto preferred = config::path->Decode(OPT_GET("Path/Dictionary")->GetString() + "/");
	auto packaged = config::path->Decode("?dictionary/");
	auto user_path = config::path->Decode("?user/dictionaries") / agi::fs::PathFromString("user_" + language + ".dic");
	agi::dispatch::Background().Async([this, request, language, preferred, packaged, user_path] {
		if (request.expired()) return;
		std::unique_ptr<Dictionary> result;
		std::string diagnostic;
		try {
			auto const& dir = has_dictionary(preferred, language) ? preferred : packaged;
			auto aff = dir / agi::fs::PathFromString(language + ".aff");
			auto dic = dir / agi::fs::PathFromString(language + ".dic");
			check_dictionary_files(aff, dic);
			diagnostic = agi::fs::PathToString(dic);
			result = std::make_unique<Dictionary>(aff, dic, user_path);
		}
		catch (agi::Exception const& e) { diagnostic = e.GetMessage(); }
		catch (std::exception const& e) { diagnostic = e.what(); }

		if (request.expired()) return;
		agi::ui::MainAsyncIfAlive(request, [this, result = std::move(result), diagnostic = std::move(diagnostic)]() mutable {
			dictionary = std::move(result);
			state = dictionary ? State::Ready : State::Failed;
			if (dictionary) LOG_I("dictionary/file") << diagnostic;
			else LOG_E("dictionary/load") << diagnostic;
			dictionary_changed();
		});
	});
	dictionary_changed();
}

void HunspellSpellChecker::OnPathChanged() {
	languages.clear();
	OnLanguageChanged();
}

#endif // WITH_HUNSPELL
