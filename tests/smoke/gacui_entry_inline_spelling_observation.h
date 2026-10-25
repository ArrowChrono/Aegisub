#pragma once

#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/spell_checker_dialog.h"
#include "../../src/ui/gacui/text_offsets.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/cajun/elements.h>

#include <GacUI.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryInlineSpelling(EditorWindow& editor, SubtitleDocument const& document) {
	using namespace vl::presentation;
	auto text = [](vl::WString const& value) {
		auto const bytes = vl::wtou8(value);
		return std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	};
	auto identity = [](auto const *pointer) { return std::to_string(reinterpret_cast<std::uintptr_t>(pointer)); };
	auto bounds = [](Rect const& value) {
		json::Object result;
		result["x1"] = static_cast<json::Integer>(value.x1);
		result["y1"] = static_cast<json::Integer>(value.y1);
		result["x2"] = static_cast<json::Integer>(value.x2);
		result["y2"] = static_cast<json::Integer>(value.y2);
		return result;
	};
	auto caret = [](TextPos value) {
		json::Object result;
		result["row"] = static_cast<json::Integer>(value.row);
		result["column"] = static_cast<json::Integer>(value.column);
		return result;
	};
	auto const& state = editor.GetBodySpellingState();
	json::Object result;
	result["provider_present"] = state.provider_present;
	result["enabled"] = state.enabled;
	result["available"] = state.available;
	result["syntax_enabled"] = state.syntax_enabled;
	result["language"] = state.language;
	result["source_text"] = state.source_text;
	result["checker_id"] = identity(state.checker);
	result["source_id"] = identity(state.source);
	result["document_source_id"] = identity(document.ReadOnlyFile());
	result["revision"] = static_cast<json::Integer>(state.revision);
	result["line_id"] = state.line_id;
	json::Array misspellings;
	for (auto const& range : state.misspellings) {
		json::Object value;
		value["start_byte"] = static_cast<json::Integer>(range.start_byte);
		value["length_byte"] = static_cast<json::Integer>(range.length_byte);
		value["start_utf16"] = range.start_utf16;
		value["end_utf16"] = range.end_utf16;
		value["start_caret"] = caret(range.start_caret);
		value["end_caret"] = caret(range.end_caret);
		misspellings.emplace_back(std::move(value));
	}
	result["misspellings"] = std::move(misspellings);

	auto *viewer = editor.GetTextEditor();
	auto const source = text(viewer->GetText());
	result["viewer_text"] = source;
	compositions::GuiGraphicsComposition *document_composition = nullptr;
	std::vector<compositions::GuiGraphicsComposition *> pending{viewer->GetBoundsComposition()};
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		if (node->GetOwnedElement().Cast<elements::GuiDocumentElement>()) {
			if (document_composition)
				throw std::runtime_error("Inline spelling observation found multiple body document elements");
			document_composition = node;
		}
		for (auto *child : node->Children())
			pending.push_back(child);
	}
	if (!document_composition)
		throw std::runtime_error("Inline spelling observation has no actual body document element");
	auto const document_bounds = document_composition->GetGlobalBounds();
	result["document_bounds"] = bounds(document_bounds);
	result["viewer_bounds"] = bounds(viewer->GetBoundsComposition()->GetGlobalBounds());
	json::Array ancestors;
	for (auto *node = document_composition; node; node = node->GetParent())
		ancestors.emplace_back(bounds(node->GetGlobalBounds()));
	result["ancestors"] = std::move(ancestors);
	auto actual_style = [&](int begin, int end) {
		auto style = viewer->SummarizeStyle(TextPos(0, begin), TextPos(0, end));
		json::Object result;
		result["underline"] = style && style->underline ? json::UnknownElement(style->underline.Value()) : json::UnknownElement(json::Null());
		result["bold"] = style && style->bold ? json::UnknownElement(style->bold.Value()) : json::UnknownElement(json::Null());
		result["italic"] = style && style->italic ? json::UnknownElement(style->italic.Value()) : json::UnknownElement(json::Null());
		json::Array color;
		if (style && style->color) {
			auto const value = style->color.Value();
			for (auto channel : {value.r, value.g, value.b, value.a})
				color.emplace_back(static_cast<json::Integer>(channel));
		}
		result["color"] = std::move(color);
		return result;
	};
	auto actual_bounds = [&](TextPos position, bool front_side) {
		auto rect = viewer->GetCaretBounds(position, front_side);
		rect.x1 += document_bounds.x1;
		rect.x2 += document_bounds.x1;
		rect.y1 += document_bounds.y1;
		rect.y2 += document_bounds.y1;
		return bounds(rect);
	};
	result["caret_bounds"] = actual_bounds(viewer->GetCaretEnd(), false);
	auto tokens = agi::ass::TokenizeDialogueBody(source);
	agi::ass::SplitWords(source, tokens);
	json::Array words, syntax;
	std::size_t byte = 0;
	for (auto const& token : tokens) {
		if (token.type == agi::ass::DialogueTokenType::WORD) {
			auto const first = TextOffsetOf(source, static_cast<int>(byte));
			auto const last = TextOffsetOf(source, static_cast<int>(byte + token.length));
			json::Object word;
			word["word"] = source.substr(byte, token.length);
			word["start_byte"] = static_cast<json::Integer>(byte);
			word["length_byte"] = static_cast<json::Integer>(token.length);
			word["start_utf16"] = first;
			word["end_utf16"] = last;
			word["style"] = actual_style(first, last);
			word["start_bounds"] = actual_bounds(TextPos(0, first), false);
			word["end_bounds"] = actual_bounds(TextPos(0, last), true);
			word["end_following_bounds"] = actual_bounds(TextPos(0, last), false);
			words.emplace_back(std::move(word));
		}
		byte += token.length;
	}
	byte = 0;
	for (auto const& token : agi::ass::SyntaxHighlight(source, tokens, nullptr)) {
		if (token.length) {
			json::Object span;
			span["type"] = static_cast<json::Integer>(token.type);
			span["start_byte"] = static_cast<json::Integer>(byte);
			span["length_byte"] = static_cast<json::Integer>(token.length);
			span["text"] = source.substr(byte, token.length);
			span["style"] = actual_style(TextOffsetOf(source, static_cast<int>(byte)), TextOffsetOf(source, static_cast<int>(byte + token.length)));
			syntax.emplace_back(std::move(span));
		}
		byte += token.length;
	}
	result["words"] = std::move(words);
	result["syntax"] = std::move(syntax);

	auto const& menu_state = editor.GetBodySpellingMenuState();
	json::Object menu;
	menu["visible"] = menu_state.visible;
	menu["keyboard"] = menu_state.keyboard;
	menu["language"] = menu_state.language;
	menu["source_text"] = menu_state.source_text;
	menu["word"] = menu_state.word;
	menu["start_byte"] = static_cast<json::Integer>(menu_state.start_byte);
	menu["length_byte"] = static_cast<json::Integer>(menu_state.length_byte);
	menu["start_utf16"] = menu_state.start_utf16;
	menu["end_utf16"] = menu_state.end_utf16;
	menu["hit_caret"] = caret(menu_state.hit_caret);
	menu["source_id"] = identity(menu_state.source);
	menu["revision"] = static_cast<json::Integer>(menu_state.revision);
	menu["line_id"] = menu_state.line_id;
	json::Array suggestions, languages;
	for (auto const& value : menu_state.suggestions)
		suggestions.emplace_back(value);
	for (auto const& value : menu_state.languages)
		languages.emplace_back(value);
	menu["suggestions"] = std::move(suggestions);
	menu["languages"] = std::move(languages);
	auto *menu_window = editor.GetBodySpellingMenu();
	menu["window_id"] = identity(menu_window ? menu_window->GetNativeWindow() : nullptr);
	result["menu"] = std::move(menu);

	json::Object standalone;
	auto *dialog = editor.GetSpellCheckerDialog();
	standalone["open"] = dialog && dialog->IsOpen();
	if (dialog && dialog->IsOpen()) {
		standalone["window_id"] = identity(dialog->GetWindow()->GetNativeWindow());
		json::Object fields;
		for (auto const *name : {"original", "replacement", "language", "cancel"}) {
			auto *control = dialog->GetControl(name);
			json::Object field;
			field["text"] = text(control->GetText());
			field["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
			field["enabled"] = control->GetVisuallyEnabled();
			fields[name] = std::move(field);
		}
		standalone["fields"] = std::move(fields);
	}
	result["standalone"] = std::move(standalone);
	return result;
}

}
