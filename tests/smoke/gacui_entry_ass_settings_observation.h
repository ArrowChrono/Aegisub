#ifndef AEGISUB_GACUI_ENTRY_ASS_SETTINGS_OBSERVATION_H
#define AEGISUB_GACUI_ENTRY_ASS_SETTINGS_OBSERVATION_H

#include "../../src/ui/gacui/automation_parameter_dialog.h"
#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/export_dialog.h"
#include "AegisubIntegerSpinner.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/charset_conv_win.h>

#include <GacUI.Windows.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryAssSettingsExport(EditorWindow& editor) {
	using namespace vl::presentation;
	auto text = [](vl::WString const& value) { return agi::charset::ConvertW(std::wstring(value.Buffer(), value.Length())); };
	auto bounds = [](Rect const& value) {
		json::Object result;
		result["x1"] = static_cast<json::Integer>(value.x1);
		result["y1"] = static_cast<json::Integer>(value.y1);
		result["x2"] = static_cast<json::Integer>(value.x2);
		result["y2"] = static_cast<json::Integer>(value.y2);
		return result;
	};
	auto target = [&](controls::GuiControl *control, char const *kind) {
		json::Object result;
		result["control"] = kind;
		result["text"] = text(control->GetText());
		result["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
		result["enabled"] = control->GetVisuallyEnabled();
		result["visible"] = control->GetBoundsComposition()->GetVisible();
		return result;
	};
	json::Object result;
	auto *dialog = editor.GetExportDialog();
	result["open"] = dialog && dialog->IsOpen();
	result["outcome"] = dialog ? dialog->Outcome() : std::string{};
	result["writer"] = dialog ? dialog->Output().writer : std::string{};
	result["busy_observed"] = dialog != nullptr;
	if (dialog)
		result["busy"] = dialog->IsBusy();
	result["dialog_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(dialog));
	if (!dialog)
		return result;
	auto *window = dialog->GetWindow();
	auto *native = window->GetNativeWindow();
	auto *form = native ? windows::GetWindowsForm(native) : nullptr;
	result["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
	result["hwnd"] = static_cast<json::Integer>(form ? reinterpret_cast<std::uintptr_t>(form->GetWindowHandle()) : 0);
	result["title"] = text(window->GetText());
	if (!dialog->IsOpen())
		return result;
	json::Array filters;
	for (auto const& filter : dialog->Settings().filters) {
		json::Object row;
		row["name"] = ExportFilterName(filter);
		row["checked"] = filter.checked;
		filters.emplace_back(std::move(row));
	}
	result["filters"] = std::move(filters);
	json::Object targets;
	auto *rows = dynamic_cast<controls::GuiTextList *>(dialog->GetControl("filters"));
	if (!rows)
		throw std::logic_error("Export filter control is not a text list");
	result["selected_index"] = static_cast<json::Integer>(rows->GetSelectedItemIndex());
	for (vl::vint index = 0; index < rows->GetItemProvider()->Count(); ++index) {
		if (auto *style = rows->GetArranger()->GetVisibleStyle(index)) {
			json::Object row;
			row["bounds"] = bounds(rows->GetArranger()->GetCallback()->GetItemBounds(style)->GetGlobalBounds());
			row["enabled"] = rows->GetVisuallyEnabled();
			targets["row" + std::to_string(index)] = std::move(row);
		}
	}
	targets["filters"] = target(rows, "TextList");
	for (auto const *name : {"accept", "cancel", "none"})
		targets[name] = target(dialog->GetControl(name), "Button");
	json::Object fields;
	if (auto *configuration = dialog->GetScriptConfiguration()) {
		for (auto const *name : {"assText", "assInteger", "assDecimal", "assEnabled", "assFail", "assCancel"}) {
			if (auto *control = configuration->GetControl(name)) {
				json::Object field;
				field["text"] = text(control->GetText());
				if (auto *check = dynamic_cast<controls::GuiSelectableButton *>(control)) {
					field["selected"] = check->GetSelected();
					targets[name] = target(control, "CheckBox");
				}
				else if (auto *number = dynamic_cast<generated::NumericSpinner *>(control)) {
					targets[name] = target(number->GetTextEditor(), "SinglelineTextBox");
					targets[std::string(name) + "Up"] = target(number->GetIncreaseButton(), "Button");
				}
				else
					targets[name] = target(control, "SinglelineTextBox");
				fields[name] = std::move(field);
			}
		}
	}
	result["fields"] = std::move(fields);
	result["targets"] = std::move(targets);
	return result;
}

}

#endif
