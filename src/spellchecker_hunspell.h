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
// Aegisub Project http://www.aegisub.org/

/// @file spellchecker_hunspell.h
/// @see spellchecker_hunspell.cpp
/// @ingroup spelling
///

#ifdef WITH_HUNSPELL
#include <libaegisub/spellchecker.h>

#include "ui_dispatch.h"

#include <memory>

/// @brief Hunspell-based spell checker implementation
class HunspellSpellChecker final : public agi::SpellChecker {
	struct Dictionary;
	std::unique_ptr<Dictionary> dictionary;
	State state = State::Disabled;
	std::vector<std::string> languages;

	// Only the current request may publish, and only while this checker exists.
	agi::ui::Lifetime load_lifetime;
	agi::signal::Connection lang_listener;
	agi::signal::Connection dict_path_listener;
	void OnLanguageChanged();
	void OnPathChanged();
	void UpdateWord(std::string const& word, bool add);

public:
	HunspellSpellChecker();
	~HunspellSpellChecker() override;

	State GetState() const override { return state; }
	void AddWord(std::string const& word) override;
	void RemoveWord(std::string const& word) override;
	bool CanAddWord(std::string const& word) override;
	bool CanRemoveWord(std::string const& word) override;
	bool CheckWord(std::string const& word) override;
	std::vector<std::string> GetSuggestions(std::string const& word) override;
	std::vector<std::string> GetLanguageList() override;
};

#endif
