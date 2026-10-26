#ifndef AEGISUB_GACUI_ENTRY_ENDPOINT_OBSERVATION_H
#define AEGISUB_GACUI_ENTRY_ENDPOINT_OBSERVATION_H

#include "../../src/options.h"
#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/preferences_dialog.h"

#include <libaegisub/cajun/elements.h>

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryEndpointUnderline(EditorWindow& editor) {
	using namespace vl::presentation;
	auto text = [](vl::WString const& value) {
		auto const bytes = vl::wtou8(value);
		return std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	};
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
	auto style = [&](int begin, int end) {
		auto value = editor.GetTextEditor()->SummarizeStyle(TextPos(0, begin), TextPos(0, end));
		json::Object result;
		result["underline"] = value && value->underline ? json::UnknownElement(value->underline.Value()) : json::UnknownElement(json::Null());
		json::Array color;
		if (value && value->color) {
			auto const rgba = value->color.Value();
			for (auto channel : {rgba.r, rgba.g, rgba.b, rgba.a})
				color.emplace_back(static_cast<json::Integer>(channel));
		}
		result["color"] = std::move(color);
		return result;
	};
	json::Object result;
	result["endpoint_option"] = OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool();
	result["syntax_option"] = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
	auto *viewer = editor.GetTextEditor();
	auto const source = text(viewer->GetText());
	result["viewer_text"] = source;
	result["body_local_undo"] = viewer->CanUndo();
	result["body_local_redo"] = viewer->CanRedo();
	result["body_anchor"] = caret(viewer->GetCaretBegin());
	result["body_caret"] = caret(viewer->GetCaretEnd());
	std::string const literal = "你😀{\\p1}m 0 0 b 10 20 30 40 50 60{\\p0}尾";
	json::Array ranges;
	if (source == literal || source == literal + " speling") {
		struct Range {
			char const *name;
			int byte_begin, byte_end, utf16_begin, utf16_end;
		};
		for (auto const& range : std::array{
				 Range{.name = "endpoint_x", .byte_begin = 32, .byte_end = 35, .utf16_begin = 28, .utf16_end = 31}, Range{.name = "endpoint_y", .byte_begin = 35, .byte_end = 37, .utf16_begin = 31, .utf16_end = 33}, Range{.name = "control_y", .byte_begin = 29, .byte_end = 31, .utf16_begin = 25, .utf16_end = 27}}) {
			json::Object value;
			value["name"] = std::string(range.name);
			value["start_byte"] = range.byte_begin;
			value["end_byte"] = range.byte_end;
			value["start_utf16"] = range.utf16_begin;
			value["end_utf16"] = range.utf16_end;
			value["text"] = source.substr(static_cast<std::size_t>(range.byte_begin), static_cast<std::size_t>(range.byte_end - range.byte_begin));
			value["style"] = style(range.utf16_begin, range.utf16_end);
			ranges.emplace_back(std::move(value));
		}
		if (source == literal + " speling")
			result["spelling_style"] = style(40, 47);
	}
	result["literal_ranges"] = std::move(ranges);
	json::Object fields;
	auto field = [&](char const *name, controls::GuiSinglelineTextBox *input) {
		json::Object value;
		value["text"] = text(input->GetText());
		value["anchor"] = caret(input->GetCaretBegin());
		value["caret"] = caret(input->GetCaretEnd());
		value["local_undo"] = input->CanUndo();
		value["local_redo"] = input->CanRedo();
		fields[name] = std::move(value);
	};
	field("layer", editor.GetLayerEditor());
	field("margin_left", editor.GetMarginEditor(0));
	field("margin_right", editor.GetMarginEditor(1));
	field("margin_vertical", editor.GetMarginEditor(2));
	field("actor", editor.GetActorEditor());
	field("effect", editor.GetEffectEditor());
	field("start", editor.GetStartEditor());
	field("end", editor.GetEndEditor());
	result["fields"] = std::move(fields);
	json::Object preferences;
	auto *dialog = editor.GetPreferencesDialog();
	bool const open = dialog && dialog->IsOpen();
	preferences["open"] = open;
	if (open) {
		auto *window = dialog->GetWindow();
		auto *checkbox = dynamic_cast<controls::GuiSelectableButton *>(dialog->GetControl("drawingEndpointUnderline"));
		if (!checkbox)
			throw std::logic_error("Endpoint preference is not the declared selectable checkbox");
		preferences["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(window->GetNativeWindow()));
		preferences["generation"] = dialog->ShowGeneration();
		preferences["selected"] = checkbox->GetSelected();
		preferences["changed"] = dialog->GetControl("apply")->GetEnabled();
		json::Object targets;
		for (auto const& [name, kind] : {std::pair{"drawingEndpointUnderline", "CheckBox"}, std::pair{"restoreEditorColors", "Button"}}) {
			auto *control = dialog->GetControl(name);
			json::Object target;
			target["control"] = std::string(kind);
			target["text"] = text(control->GetText());
			target["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
			target["enabled"] = control->GetVisuallyEnabled();
			target["visible"] = control->GetBoundsComposition()->GetVisible();
			targets[name] = std::move(target);
		}
		preferences["targets"] = std::move(targets);
	}
	result["preferences"] = std::move(preferences);
	return result;
}

}

#endif
