#pragma once

#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/subtitle_grid.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/charset_conv_win.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryGrid(EditorWindow& editor, SubtitleDocument const& document) {
	using namespace vl::presentation;
	auto *grid = editor.GetGrid();
	if (!grid)
		throw std::runtime_error("The real editor has no subtitle grid");
	auto *arranger = dynamic_cast<controls::list::ListViewColumnItemArranger *>(grid->GetArranger());
	if (!arranger || arranger->GetColumnButtons().Count() != 8 || arranger->GetColumnSplitters().Count() != 8)
		throw std::runtime_error("The real grid does not have eight native columns");
	auto bounds = [](Rect const& value) {
		json::Object result;
		result["x1"] = static_cast<json::Integer>(value.x1);
		result["y1"] = static_cast<json::Integer>(value.y1);
		result["x2"] = static_cast<json::Integer>(value.x2);
		result["y2"] = static_cast<json::Integer>(value.y2);
		return result;
	};
	auto text = [](vl::WString const& value) { return agi::charset::ConvertW(std::wstring(value.Buffer(), value.Length())); };
	auto labels = [&](compositions::GuiGraphicsComposition *root) {
		json::Array result;
		std::vector<compositions::GuiGraphicsComposition *> pending{root};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>()) {
				auto natural = vl::Ptr(elements::GuiSolidLabelElement::Create());
				natural->SetFont(label->GetFont());
				natural->SetText(label->GetText());
				natural->SetEllipse(false);
				natural->SetWrapLine(false);
				natural->SetMultiline(false);
				auto *renderer = natural->GetRenderer();
				if (!node->GetRenderTarget())
					throw std::runtime_error("A realized grid label has no render target");
				renderer->SetRenderTarget(node->GetRenderTarget());
				auto detach = agi::make_scope_exit([&] { renderer->SetRenderTarget(nullptr); });
				json::Object value;
				value["text"] = text(label->GetText());
				value["bounds"] = bounds(node->GetGlobalBounds());
				value["required_width"] = static_cast<json::Integer>(renderer->GetMinSize().x);
				result.emplace_back(std::move(value));
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return result;
	};
	auto const snapshot = grid->DebugSnapshot();
	json::Object result;
	result["instance"] = std::to_string(reinterpret_cast<std::uintptr_t>(grid));
	result["bounds"] = bounds(grid->GetBoundsComposition()->GetGlobalBounds());
	result["viewport"] = bounds(grid->GetContainerComposition()->GetGlobalBounds());
	result["view_width"] = static_cast<json::Integer>(grid->GetViewSize().x);
	result["view_x"] = static_cast<json::Integer>(grid->GetViewPosition().x);
	result["splitter_width"] = static_cast<json::Integer>(arranger->splitterWidth);
	result["total_rows"] = snapshot.total_rows;
	result["first_visible_row"] = snapshot.first_visible_row;
	result["visible_rows"] = snapshot.visible_rows;
	result["cached_rows"] = snapshot.cached_rows;
	result["realized_rows"] = snapshot.realized_rows;
	result["anchor_row"] = document.AnchorRow();
	result["metadata_scanned_rows"] = static_cast<json::Integer>(snapshot.metadata_scanned_rows);
	result["metadata_updated_rows"] = static_cast<json::Integer>(snapshot.metadata_updated_rows);
	result["text_measurements"] = static_cast<json::Integer>(snapshot.column_text_measurements);
	result["layout_publications"] = static_cast<json::Integer>(snapshot.column_layout_publications);
	result["font_size"] = static_cast<json::Integer>(grid->GetDisplayFont().size);
	result["font_face"] = text(grid->GetDisplayFont().fontFamily);
	result["time_mode"] = static_cast<int>(editor.GetTimeDisplayMode());
	json::Array columns;
	for (int index = 0; index < 8; ++index) {
		auto *header = arranger->GetColumnButtons()[index];
		json::Object column;
		column["title"] = text(header->GetText());
		column["width"] = snapshot.column_widths[index];
		column["minimum"] = snapshot.column_minimums[index];
		column["manual"] = snapshot.manual_columns[index];
		column["bounds"] = bounds(header->GetBoundsComposition()->GetGlobalBounds());
		column["splitter"] = bounds(arranger->GetColumnSplitters()[index]->GetGlobalBounds());
		column["labels"] = labels(header->GetBoundsComposition());
		columns.emplace_back(std::move(column));
	}
	result["columns"] = std::move(columns);
	json::Array rows;
	for (auto index : snapshot.visible_row_indices) {
		auto *style = arranger->GetVisibleStyle(index);
		json::Object row;
		row["index"] = index;
		row["selected"] = style->GetSelected();
		row["bounds"] = bounds(style->GetGlobalBounds());
		row["labels"] = labels(style);
		rows.emplace_back(std::move(row));
	}
	result["rows"] = std::move(rows);
	json::Object fields;
	auto field = [&](char const *name, controls::GuiControl *control) {
		json::Object value;
		value["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
		value["text"] = text(control->GetText());
		value["enabled"] = control->GetVisuallyEnabled();
		fields[name] = std::move(value);
	};
	field("actor", editor.GetActorEditor());
	field("style", editor.GetStyleCombo());
	field("body", editor.GetTextEditor());
	field("end", editor.GetEndEditor());
	result["fields"] = std::move(fields);
	return result;
}

}
