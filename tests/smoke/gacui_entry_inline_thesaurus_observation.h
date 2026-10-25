#pragma once

#include "../../src/ui/gacui/editor_window.h"

#include <libaegisub/cajun/elements.h>

#include <GacUI.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryInlineThesaurus(EditorWindow& editor, SubtitleDocument const& document) {
	using namespace vl::presentation;
	auto text = [](vl::WString const& value) {
		auto const bytes = vl::wtou8(value);
		return std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	};
	auto identity = [](auto const *pointer) { return std::to_string(reinterpret_cast<std::uintptr_t>(pointer)); };
	auto state_name = [](Thesaurus::State state) -> std::string {
		switch (state) {
			case Thesaurus::State::Unavailable: return "Unavailable";
			case Thesaurus::State::Loading: return "Loading";
			case Thesaurus::State::Ready: return "Ready";
		}
		throw std::logic_error("Unknown thesaurus state");
	};
	auto const state = editor.GetBodyThesaurusState();
	json::Object result;
	result["provider_present"] = state.provider_present;
	result["language"] = state.language;
	result["state"] = state_name(state.state);
	result["document_source_id"] = identity(document.ReadOnlyFile());
	result["document_revision"] = static_cast<json::Integer>(document.Revision());
	auto *input = GetCurrentController()->InputService();
	auto const apps_name = input->GetKeyName(VKEY::KEY_APPS);
	result["apps_key_name"] = text(apps_name);
	result["apps_key_roundtrip"] = input->GetKey(apps_name) == VKEY::KEY_APPS;

	auto const target = editor.GetBodySpellingMenuState();
	auto *window = editor.GetBodySpellingMenu();
	json::Object menu;
	menu["visible"] = target.visible;
	menu["keyboard"] = target.keyboard;
	menu["interaction"] = static_cast<json::Integer>(target.interaction);
	menu["language"] = target.thesaurus_language;
	menu["state"] = state_name(target.thesaurus_state);
	menu["source_text"] = target.source_text;
	menu["word"] = target.word;
	menu["source_id"] = identity(target.source);
	menu["revision"] = static_cast<json::Integer>(target.revision);
	menu["line_id"] = target.line_id;
	menu["start_byte"] = static_cast<json::Integer>(target.start_byte);
	menu["length_byte"] = static_cast<json::Integer>(target.length_byte);
	menu["start_utf16"] = target.start_utf16;
	menu["end_utf16"] = target.end_utf16;
	json::Object hit;
	hit["row"] = static_cast<json::Integer>(target.hit_caret.row);
	hit["column"] = static_cast<json::Integer>(target.hit_caret.column);
	menu["hit_caret"] = std::move(hit);
	menu["window_id"] = identity(window ? window->GetNativeWindow() : nullptr);
	json::Array groups, languages;
	for (auto const& entry : target.thesaurus_entries) {
		json::Object group;
		group["definition"] = entry.first;
		json::Array suggestions;
		for (auto const& suggestion : entry.second)
			suggestions.emplace_back(suggestion);
		group["suggestions"] = std::move(suggestions);
		groups.emplace_back(std::move(group));
	}
	for (auto const& language : target.thesaurus_languages)
		languages.emplace_back(language);
	menu["groups"] = std::move(groups);
	menu["languages"] = std::move(languages);
	result["menu"] = std::move(menu);

	json::Object control_data;
	auto observe_control = [&](std::string const& name) {
		json::Object value;
		auto const wide_name = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(name.data()), static_cast<vl::vint>(name.size())));
		auto *button = window ? dynamic_cast<controls::GuiToolstripButton *>(window->GetNamedObject(wide_name).GetRawPtr()) : nullptr;
		value["present"] = button != nullptr;
		if (button) {
			value["text"] = text(button->GetText());
			value["enabled"] = button->GetEnabled();
			value["visually_enabled"] = button->GetVisuallyEnabled();
			value["selected"] = button->GetSelected();
			auto *host = button->GetRelatedControlHost();
			value["window_id"] = identity(host ? host->GetNativeWindow() : nullptr);
			auto *submenu = button->GetToolstripSubMenu();
			value["has_submenu"] = submenu != nullptr;
			value["submenu_open"] = submenu && submenu->GetOpening();
			value["submenu_window_id"] = identity(submenu ? submenu->GetNativeWindow() : nullptr);
		}
		control_data[name] = std::move(value);
	};
	for (auto const *name : {"bodyThesaurusSuggestions", "bodyThesaurusStatus", "bodyThesaurusLanguage", "bodyThesaurusDisable"})
		observe_control(name);
	for (std::size_t group = 0; group < target.thesaurus_entries.size(); ++group) {
		observe_control("bodyThesaurusGroup" + std::to_string(group));
		for (std::size_t suggestion = 0; suggestion < target.thesaurus_entries[group].second.size(); ++suggestion)
			observe_control("bodyThesaurusSuggestion" + std::to_string(group) + "_" + std::to_string(suggestion));
	}
	for (std::size_t language = 0; language < target.thesaurus_languages.size(); ++language)
		observe_control("bodyThesaurusLanguage" + std::to_string(language));
	result["controls"] = std::move(control_data);
	return result;
}

}
