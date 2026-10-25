#pragma once

#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/font_usage_inventory_dialog.h"
#include "../../src/ui/gacui/search_replace_dialog.h"
#include "../../src/ui/gacui/search_results_dialog.h"
#include "../../src/ui/gacui/select_lines_dialog.h"
#include "../../src/font_family_catalog_cache.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/charset_conv_win.h>

#include <GacUI.Windows.h>

#include <cstdint>
#include <string>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryTools(EditorWindow& editor) {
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
	auto window_identity = [&](json::Object& value, controls::GuiWindow *window) {
		auto *native = window->GetNativeWindow();
		auto *form = native ? windows::GetWindowsForm(native) : nullptr;
		value["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
		value["hwnd"] = static_cast<json::Integer>(form ? reinterpret_cast<std::uintptr_t>(form->GetWindowHandle()) : 0);
		value["title"] = text(window->GetText());
		auto client = window->GetClientSize();
		value["native_client"] = bounds(Rect(Point(0, 0), client));
		value["dpi"] = static_cast<json::Integer>(form ? GetDpiForWindow(form->GetWindowHandle()) : 0);
	};
	auto target = [&](controls::GuiControl *control, std::string const& type) {
		json::Object result;
		result["control"] = type;
		result["text"] = text(control->GetText());
		result["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
		result["enabled"] = control->GetVisuallyEnabled();
		result["visible"] = control->GetBoundsComposition()->GetVisible();
		return result;
	};
	auto ranges = [](auto const& values) {
		json::Array result;
		for (auto const& [start, end] : values) {
			json::Object range;
			range["start"] = static_cast<json::Integer>(start);
			range["end"] = static_cast<json::Integer>(end);
			result.emplace_back(std::move(range));
		}
		return result;
	};
	json::Object result;
	json::Array native_windows;
	vl::collections::List<windows::IWindowsForm *> forms;
	windows::GetAllCreatedWindows(forms, false);
	for (auto *form : forms) {
		auto *native = dynamic_cast<INativeWindow *>(form);
		if (!native)
			throw std::runtime_error("A Windows form has no native window identity");
		auto hwnd = form->GetWindowHandle();
		DWORD process = 0;
		GetWindowThreadProcessId(hwnd, &process);
		json::Object identity;
		identity["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
		identity["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(hwnd));
		identity["process_id"] = static_cast<json::Integer>(process);
		identity["visible"] = IsWindowVisible(hwnd) != FALSE;
		identity["enabled"] = IsWindowEnabled(hwnd) != FALSE;
		native_windows.emplace_back(std::move(identity));
	}
	result["native_windows"] = std::move(native_windows);
	json::Object selection;
	auto *select_lines = editor.GetSelectLinesDialog();
	selection["open"] = select_lines && select_lines->IsOpen();
	if (select_lines && select_lines->IsOpen()) {
		window_identity(selection, select_lines->GetWindow());
		selection["text"] = text(select_lines->GetMatchText()->GetText());
		json::Object fields;
		json::Object targets;
		targets["text"] = target(select_lines->GetMatchText(), "SinglelineTextBox");
		for (auto name : {"matches", "unmatching", "caseSensitive", "exact", "contains", "regex", "textField", "styleField", "actorField", "effectField", "dialogue", "comments", "set", "add", "subtract", "intersect"}) {
			auto *button = dynamic_cast<controls::GuiSelectableButton *>(select_lines->GetButton(name));
			if (!button)
				throw std::runtime_error("Select Lines option is not a selectable native control");
			fields[name] = button->GetSelected();
			targets[name] = target(button, "SelectableButton");
		}
		targets["accept"] = target(select_lines->GetButton("accept"), "Button");
		selection["fields"] = std::move(fields);
		selection["targets"] = std::move(targets);
	}
	result["select_lines"] = std::move(selection);
	json::Object query;
	auto *search = editor.GetSearchReplaceDialog();
	query["open"] = search && search->IsOpen();
	if (search && search->IsOpen()) {
		window_identity(query, search->GetWindow());
		json::Object fields;
		fields["find"] = text(search->GetFindText()->GetText());
		fields["replace"] = text(search->GetReplaceText()->GetText());
		json::Object targets;
		targets["find"] = target(search->GetFindText(), "SinglelineTextBox");
		targets["replace"] = target(search->GetReplaceText(), "SinglelineTextBox");
		for (auto name : {"matchCase", "regex", "unicodeEscapes", "skipComments", "skipTags", "textField", "styleField", "actorField", "effectField", "allRows", "selectedRows"}) {
			auto *button = static_cast<controls::GuiSelectableButton *>(search->GetButton(name));
			fields[name] = button->GetSelected();
			targets[name] = target(button, name == std::string("textField") || name == std::string("styleField") || name == std::string("actorField") || name == std::string("effectField") || name == std::string("allRows") || name == std::string("selectedRows") ? "RadioButton" : "CheckBox");
		}
		for (auto name : {"replaceAll", "findAll", "cancel"})
			targets[name] = target(search->GetButton(name), "Button");
		query["fields"] = std::move(fields);
		query["targets"] = std::move(targets);
	}
	result["query"] = std::move(query);
	json::Object report;
	auto *search_report = search ? search->GetResults() : nullptr;
	report["open"] = search_report && search_report->IsOpen();
	if (search_report && search_report->IsOpen()) {
		window_identity(report, search_report->GetWindow());
		report["instance"] = std::to_string(reinterpret_cast<std::uintptr_t>(search_report));
		report["replacement"] = search_report->IsReplaceReport();
		report["stale"] = search_report->IsStale();
		report["applied"] = search_report->ReplacementsApplied();
		report["status_text"] = text(search_report->StatusText());
		report["row_count"] = static_cast<json::Integer>(search_report->Hits().size());
		json::Array rows;
		std::size_t occurrences = 0;
		for (auto const& hit : search_report->Hits()) {
			json::Object row;
			row["line"] = hit.live.row + 1;
			row["line_id"] = hit.live.line_id;
			row["original"] = *hit.original_text;
			row["context"] = *hit.live.line_text;
			row["final"] = hit.replaced_line;
			row["ranges"] = ranges(hit.original_ranges);
			row["final_ranges"] = ranges(hit.replacement_ranges);
			row["jump_start"] = static_cast<json::Integer>(hit.jump_start);
			row["jump_end"] = static_cast<json::Integer>(hit.jump_end);
			row["grey"] = hit.orphaned;
			row["jump_enabled"] = !search_report->IsStale() && !hit.orphaned;
			occurrences += search_report->IsReplaceReport() ? hit.original_ranges.size() : 1;
			rows.emplace_back(std::move(row));
		}
		report["occurrence_count"] = static_cast<json::Integer>(occurrences);
		report["rows"] = std::move(rows);
		json::Object targets;
		targets["list"] = target(search_report->GetList(), "ListView");
		targets["copy"] = target(search_report->GetCopyButton(), "Button");
		targets["close"] = target(search_report->GetCloseButton(), "Button");
		report["targets"] = std::move(targets);
	}
	result["report"] = std::move(report);
	json::Object inventory;
	auto *font_usage = editor.GetFontUsageInventoryDialog();
	inventory["open"] = font_usage && font_usage->IsOpen();
	if (font_usage) {
		inventory["catalog_generation"] = static_cast<json::Integer>(font_family_catalog_cache::GetGeneration());
		inventory["snapshot_catalog_generation"] = font_usage->Result() ? json::UnknownElement(static_cast<json::Integer>(font_usage->Result()->catalog_generation)) : json::UnknownElement(json::Null());
		inventory["instance"] = std::to_string(reinterpret_cast<std::uintptr_t>(font_usage));
		inventory["busy"] = font_usage->IsRunning();
		inventory["can_copy"] = font_usage->CanCopyList();
		inventory["generation"] = static_cast<json::Integer>(font_usage->Generation());
		inventory["published_generation"] = static_cast<json::Integer>(font_usage->PublishedGeneration());
		inventory["scan_count"] = static_cast<json::Integer>(font_usage->ScanCount());
		inventory["source_text"] = font_usage->SourceText();
		inventory["status_text"] = font_usage->StatusText();
	}
	if (font_usage && font_usage->IsOpen()) {
		window_identity(inventory, font_usage->GetWindow());
		inventory["recursive"] = static_cast<controls::GuiSelectableButton *>(font_usage->GetControl("recursive"))->GetSelected();
		inventory["threshold"] = text(font_usage->GetControl("threshold")->GetText());
		if (auto *snapshot = font_usage->Result())
			inventory["result"] = font_usage_inventory::ToJson(*snapshot);
		else
			inventory["result"] = json::Null();
		json::Object targets;
		for (auto name : {"files", "choose", "recursive", "threshold", "copyNames", "copyFull", "close"})
			targets[name] = target(font_usage->GetControl(name), name == std::string("recursive") ? "CheckBox" : name == std::string("threshold") ? "SinglelineTextBox"
																																				  : "Button");
		inventory["targets"] = std::move(targets);
		json::Array fields;
		if (auto *snapshot = font_usage->Result())
			for (std::size_t i = 0; i < snapshot->rows.size(); ++i) {
				json::Object row;
				for (bool summary : {false, true})
					if (auto *field = font_usage->GetField(i, summary)) {
						auto value = target(field, "DocumentLabel");
						auto *tooltip = field->GetTooltipControl();
						value["tooltip"] = tooltip ? text(tooltip->GetText()) : "";
						row[summary ? "summary" : "name"] = std::move(value);
					}
				fields.emplace_back(std::move(row));
			}
		inventory["fields"] = std::move(fields);
	}
	result["inventory"] = std::move(inventory);
	json::Object clipboard;
	auto *service = GetCurrentController()->ClipboardService();
	clipboard["owned"] = dynamic_cast<FakeClipboardService *>(service) != nullptr;
	auto contents = service->ReadClipboard();
	clipboard["text"] = contents && contents->ContainsText() ? text(contents->GetText()) : "";
	result["clipboard"] = std::move(clipboard);
	return result;
}

}
