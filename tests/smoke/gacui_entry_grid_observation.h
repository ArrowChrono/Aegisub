#pragma once

#include "AegisubIntegerSpinner.h"
#include "../../src/ui/gacui/editor_window.h"
#include "../../src/ui/gacui/preferences_dialog.h"
#include "../../src/ui/gacui/workspace_layout.h"
#include "../../src/ui/gacui/workspace_media_commands.h"
#include "../../src/ui/gacui/subtitle_grid.h"
#include "../../src/ass_dialogue.h"
#include "../../src/options.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/charset_conv_win.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.Windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui::smoke {

inline json::Object ObserveEntryGrid(EditorWindow& editor, SubtitleDocument const& document, WorkspaceMediaCommands const& media_commands) {
	using namespace vl::presentation;
	auto *grid = editor.GetGrid();
	if (!grid)
		throw std::runtime_error("The real editor has no subtitle grid");
	auto *arranger = dynamic_cast<controls::list::ListViewColumnItemArranger *>(grid->GetArranger());
	if (!arranger)
		throw std::runtime_error("The real grid does not have a native column arranger");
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
			if (!node->GetVisible())
				continue;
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
				value["bold"] = label->GetFont().bold;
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
	result["view_height"] = static_cast<json::Integer>(grid->GetViewSize().y);
	result["view_x"] = static_cast<json::Integer>(grid->GetViewPosition().x);
	result["view_y"] = static_cast<json::Integer>(grid->GetViewPosition().y);
	result["splitter_width"] = static_cast<json::Integer>(arranger->splitterWidth);
	result["total_rows"] = snapshot.total_rows;
	result["total_source_rows"] = snapshot.total_source_rows;
	result["first_visible_row"] = snapshot.first_visible_row;
	result["visible_rows"] = snapshot.visible_rows;
	result["cached_rows"] = snapshot.cached_rows;
	result["realized_rows"] = snapshot.realized_rows;
	result["anchor_row"] = document.AnchorRow();
	result["metadata_scanned_rows"] = static_cast<json::Integer>(snapshot.metadata_scanned_rows);
	result["metadata_updated_rows"] = static_cast<json::Integer>(snapshot.metadata_updated_rows);
	result["text_measurements"] = static_cast<json::Integer>(snapshot.column_text_measurements);
	result["layout_publications"] = static_cast<json::Integer>(snapshot.column_layout_publications);
	result["layout_attempts"] = static_cast<json::Integer>(snapshot.column_layout_attempts);
	result["column_allocations"] = static_cast<json::Integer>(snapshot.column_allocations);
	result["row_style_refreshes"] = static_cast<json::Integer>(snapshot.row_style_refreshes);
	json::Array visible_columns;
	for (auto value : snapshot.visible_columns)
		visible_columns.emplace_back(value);
	result["column_visibility"] = std::move(visible_columns);
	result["font_size"] = static_cast<json::Integer>(grid->GetDisplayFont().size);
	result["font_face"] = text(grid->GetDisplayFont().fontFamily);
	result["time_mode"] = static_cast<int>(editor.GetTimeDisplayMode());
	result["override_mode"] = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
	result["override_replacement"] = OPT_GET("Subtitle/Grid/Hide Overrides Char")->GetString();
	json::Array columns;
	if (arranger->GetColumnButtons().Count() != static_cast<vl::vint>(snapshot.displayed_columns.size()) ||
		arranger->GetColumnSplitters().Count() != static_cast<vl::vint>(snapshot.displayed_columns.size()))
		throw std::runtime_error("The native grid columns differ from the displayed logical columns");
	for (std::size_t native_index = 0; native_index < snapshot.displayed_columns.size(); ++native_index) {
		auto const index = static_cast<std::size_t>(snapshot.displayed_columns[native_index]);
		auto *header = arranger->GetColumnButtons()[static_cast<vl::vint>(native_index)];
		json::Object column;
		column["title"] = text(header->GetText());
		column["width"] = snapshot.column_widths[index];
		column["minimum"] = snapshot.column_minimums[index];
		column["manual"] = snapshot.manual_columns[index];
		column["bounds"] = bounds(header->GetBoundsComposition()->GetGlobalBounds());
		column["logical_index"] = static_cast<json::Integer>(index);
		column["splitter"] = bounds(arranger->GetColumnSplitters()[static_cast<vl::vint>(native_index)]->GetGlobalBounds());
		column["labels"] = labels(header->GetBoundsComposition());
		columns.emplace_back(std::move(column));
	}
	result["columns"] = std::move(columns);
	json::Array rows;
	Rect first_fold_bounds;
	for (auto display_index : snapshot.visible_display_row_indices) {
		auto const projected = document.DisplayRow(display_index);
		auto *style = arranger->GetVisibleStyle(display_index);
		json::Object row;
		row["index"] = projected.source_row;
		row["source_index"] = projected.source_row;
		row["display_index"] = display_index;
		row["line_id"] = projected.dialogue->Id;
		row["fold_start"] = projected.is_fold_start;
		row["fold_end"] = projected.is_fold_end;
		row["collapsed"] = projected.is_collapsed;
		row["hidden_count"] = projected.hidden_count;
		auto const fold_bounds = grid->DebugFoldBounds(display_index);
		row["fold_bounds"] = bounds(fold_bounds);
		if (first_fold_bounds.Width() == 0 && fold_bounds.Width() > 0)
			first_fold_bounds = fold_bounds;
		row["selected"] = style->GetSelected();
		row["bounds"] = bounds(style->GetGlobalBounds());
		row["labels"] = labels(style);
		rows.emplace_back(std::move(row));
	}
	result["rows"] = std::move(rows);
	json::Object folding;
	folding["show_column"] = OPT_GET("Subtitle/Grid/Show Folding Column")->GetBool();
	folding["gutter_width"] = snapshot.gutter_width;
	folding["gutter_bounds"] = bounds(first_fold_bounds);
	folding["header_bounds"] = bounds(arranger->GetColumnButtons()[0]->GetBoundsComposition()->GetGlobalBounds());
	json::Array display_to_source, source_to_display, groups;
	for (int index = 0; index < document.DisplayRowCount(); ++index)
		display_to_source.emplace_back(document.DisplayToSourceRow(index));
	for (int index = 0; index < document.RowCount(); ++index)
		source_to_display.emplace_back(document.SourceToDisplayRow(index));
	for (auto const& group : document.FoldGroups()) {
		json::Object value;
		value["id"] = std::to_string(group.id);
		value["start"] = group.start;
		value["end"] = group.end;
		value["collapsed"] = group.collapsed;
		value["effective_collapsed"] = document.DisplayRow(document.SourceToDisplayRow(group.start)).is_collapsed;
		groups.emplace_back(std::move(value));
	}
	folding["display_to_source"] = std::move(display_to_source);
	folding["source_to_display"] = std::move(source_to_display);
	folding["groups"] = std::move(groups);
	auto *fold_menu = grid->DebugFoldingMenu();
	auto *fold_item = grid->DebugFoldingMenuButton();
	folding["menu_open"] = fold_menu && fold_menu->GetOpening();
	folding["menu_checked"] = fold_item && fold_item->GetSelected();
	folding["menu_item_present"] = fold_item != nullptr;
	folding["menu_item_enabled"] = fold_item && fold_item->GetEnabled();
	folding["menu_item_visually_enabled"] = fold_item && fold_item->GetVisuallyEnabled();
	if (fold_menu && fold_menu->GetOpening()) {
		auto *native = fold_menu->GetNativeWindow();
		auto *form = native ? windows::GetWindowsForm(native) : nullptr;
		if (!form || !fold_item)
			throw std::runtime_error("The folding popup has no native host or item");
		auto hwnd = form->GetWindowHandle();
		DWORD process_id = 0;
		if (!GetWindowThreadProcessId(hwnd, &process_id))
			throw std::runtime_error("Could not read the folding popup process identity");
		RECT client{};
		if (!GetClientRect(hwnd, &client))
			throw std::runtime_error("Could not read the folding popup native client bounds");
		auto const logical = native->Convert(native->GetClientSize());
		json::Object menu_native;
		menu_native["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
		menu_native["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(hwnd));
		menu_native["process_id"] = static_cast<json::Integer>(process_id);
		menu_native["logical_client"] = bounds(Rect(0, 0, logical.x, logical.y));
		menu_native["device_client"] = bounds(Rect(client.left, client.top, client.right, client.bottom));
		menu_native["root_bounds"] = bounds(fold_menu->GetBoundsComposition()->GetGlobalBounds());
		menu_native["item_bounds"] = bounds(fold_item->GetBoundsComposition()->GetGlobalBounds());
		menu_native["native_visible"] = IsWindowVisible(hwnd) != FALSE;
		menu_native["native_enabled"] = IsWindowEnabled(hwnd) != FALSE;
		folding["menu_native"] = std::move(menu_native);
	}
	result["folding"] = std::move(folding);
	json::Object context;
	auto *context_menu = grid->DebugContextMenu();
	context["open"] = context_menu && context_menu->GetOpening();
	if (context_menu && context_menu->GetOpening()) {
		auto *native = context_menu->GetNativeWindow();
		auto *form = native ? windows::GetWindowsForm(native) : nullptr;
		if (!form)
			throw std::runtime_error("The grid context popup has no native host");
		auto hwnd = form->GetWindowHandle();
		DWORD process_id = 0;
		RECT client{};
		if (!GetWindowThreadProcessId(hwnd, &process_id) || !GetClientRect(hwnd, &client))
			throw std::runtime_error("Could not inspect the grid context popup native client");
		context["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
		context["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(hwnd));
		context["process_id"] = static_cast<json::Integer>(process_id);
		context["dpi"] = static_cast<json::Integer>(GetDpiForWindow(hwnd));
		context["client"] = bounds(Rect(client.left, client.top, client.right, client.bottom));
		context["visible"] = IsWindowVisible(hwnd) != FALSE;
		context["enabled"] = IsWindowEnabled(hwnd) != FALSE;
		json::Object commands;
		for (auto const *name : {"edit/line/duplicate", "edit/line/delete", "edit/line/copy", "edit/line/paste", "grid/fold/toggle", "audio/save/clip"}) {
			if (auto *button = grid->DebugContextCommand(name)) {
				json::Object value;
				value["text"] = text(button->GetText());
				value["enabled"] = button->GetEnabled();
				value["checked"] = button->GetSelected();
				value["bounds"] = bounds(button->GetBoundsComposition()->GetGlobalBounds());
				commands[name] = std::move(value);
			}
		}
		context["commands"] = std::move(commands);
	}
	result["context"] = std::move(context);
	json::Object navigation;
	navigation["can_back"] = document.CanNavigateSelectionBack();
	navigation["can_forward"] = document.CanNavigateSelectionForward();
	navigation["anchor"] = json::Null();
	if (auto const anchor = document.GetSelectionAnchor()) {
		json::Object pin;
		pin["line_id"] = anchor->line_id;
		pin["row"] = anchor->row;
		pin["available"] = anchor->available;
		navigation["anchor"] = std::move(pin);
	}
	auto observe_menu = [&](controls::GuiButton *button, controls::GuiMenu *submenu = nullptr) -> json::UnknownElement {
		auto *menu = submenu ? submenu : button ? dynamic_cast<controls::GuiMenu *>(button->GetBoundsComposition()->GetRelatedControlHost()) : nullptr;
		if (!menu || !menu->GetOpening())
			return json::Null();
		auto *native = menu->GetNativeWindow();
		auto *form = native ? windows::GetWindowsForm(native) : nullptr;
		if (!form)
			throw std::runtime_error("The selection popup has no native host");
		auto hwnd = form->GetWindowHandle();
		DWORD process_id = 0;
		if (!GetWindowThreadProcessId(hwnd, &process_id))
			throw std::runtime_error("Could not read the selection popup process identity");
		RECT client{};
		if (!GetClientRect(hwnd, &client))
			throw std::runtime_error("Could not read the selection popup native client bounds");
		auto *root = menu->GetBoundsComposition();
		auto const minimum = root->GetCachedMinSize();
		auto const logical = native->Convert(native->GetClientSize());
		json::Object menu_native;
		menu_native["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(native));
		menu_native["hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(hwnd));
		menu_native["process_id"] = static_cast<json::Integer>(process_id);
		menu_native["dpi"] = static_cast<json::Integer>(GetDpiForWindow(hwnd));
		menu_native["logical_client"] = bounds(Rect(0, 0, logical.x, logical.y));
		menu_native["device_client"] = bounds(Rect(client.left, client.top, client.right, client.bottom));
		menu_native["root_bounds"] = bounds(root->GetGlobalBounds());
		menu_native["item_bounds"] = bounds(button->GetBoundsComposition()->GetGlobalBounds());
		json::Object size;
		size["x"] = static_cast<json::Integer>(minimum.x);
		size["y"] = static_cast<json::Integer>(minimum.y);
		menu_native["minimum"] = std::move(size);
		menu_native["visible"] = IsWindowVisible(hwnd) != FALSE;
		menu_native["enabled"] = IsWindowEnabled(hwnd) != FALSE;
		return menu_native;
	};
	navigation["menu_native"] = observe_menu(editor.GetCommandButton("grid/selection/anchor"));
	result["tag_menu_native"] = observe_menu(media_commands.GetMenuItem("grid/tags/show"));
	auto *subtitle_recent = media_commands.GetRecentMenuButton("Subtitle");
	result["subtitle_recent_parent_native"] = observe_menu(subtitle_recent);
	result["subtitle_recent_menu_native"] = observe_menu(subtitle_recent, subtitle_recent->GetToolstripSubMenu());
	json::Array subtitle_recent_items;
	if (auto *menu = subtitle_recent->GetToolstripSubMenu(); menu && menu->GetOpening()) {
		std::vector<compositions::GuiGraphicsComposition *> pending{menu->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (!node->GetVisible())
				continue;
			if (auto *button = dynamic_cast<controls::GuiToolstripButton *>(node->GetAssociatedControl()); button && button->GetBoundsComposition() == node) {
				json::Object item;
				item["text"] = text(button->GetText());
				item["enabled"] = button->GetEnabled();
				item["bounds"] = bounds(node->GetGlobalBounds());
				subtitle_recent_items.emplace_back(std::move(item));
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
	}
	result["subtitle_recent_items"] = std::move(subtitle_recent_items);
	json::Array subtitle_recent_entries;
	if (config::mru) {
		auto const& paths = *config::mru->Get("Subtitle");
		for (std::size_t index = 0; index < paths.size(); ++index) {
			json::Object entry;
			entry["path"] = text(vl::WString(paths[index].c_str()));
			auto const name = "recent/subtitle/" + std::to_string(index);
			auto const state = media_commands.QueryCommand(name);
			entry["command"] = name;
			entry["exists"] = state.exists;
			entry["enabled"] = state.enabled;
			subtitle_recent_entries.emplace_back(std::move(entry));
		}
	}
	result["subtitle_recent"] = std::move(subtitle_recent_entries);
	json::Object subtitle_recent_commands;
	for (auto const *name : {"recent/subtitle/0", "recent/subtitle/1", "recent/subtitle/99", "recent/subtitle/invalid", "recent/subtitle/1tail", "recent/subtitle/-1", "recent/subtitle/184467440737095516160"}) {
		auto const state = media_commands.QueryCommand(name);
		json::Object command;
		command["exists"] = state.exists;
		command["enabled"] = state.enabled;
		subtitle_recent_commands[name] = std::move(command);
	}
	result["subtitle_recent_commands"] = std::move(subtitle_recent_commands);
	result["selection_navigation"] = std::move(navigation);
	json::Object commands;
	for (auto const *name : {"grid/tags/show", "grid/tags/simplify", "grid/tags/hide", "grid/tag/cycle_hiding", "grid/selection/back", "grid/selection/forward", "grid/selection/anchor", "grid/line/next", "grid/line/prev", "grid/fold/create", "grid/fold/toggle", "grid/fold/expand", "grid/fold/collapse", "grid/fold/clear", "grid/fold/expand/all", "grid/fold/collapse/all", "grid/fold/clear/all",
							 "grid/sort/text", "grid/sort/text_stripped", "grid/sort/text_length", "grid/sort/text_stripped_length",
							 "grid/sort/text/selected", "grid/sort/text_stripped/selected", "grid/sort/text_length/selected", "grid/sort/text_stripped_length/selected",
							 "time/continuous/start", "time/continuous/end", "time/lead/both",
							 "edit/line/recombine", "edit/line/join/concatenate", "edit/line/join/keep_first", "edit/line/join/as_karaoke", "edit/line/join/with_line_breaks",
							 "grid/swap", "subtitle/select/all", "edit/line/split/by_whitespace", "edit/line/split/by_karaoke",
							 "edit/line/split/estimate", "edit/line/split/preserve", "edit/line/split/video", "edit/line/split/before", "edit/line/split/after",
							 "subtitle/insert/before/videotime", "subtitle/insert/after/videotime", "subtitle/open/video", "subtitle/open/autosave", "video/focus_seek", "audio/save/clip"}) {
		auto state = editor.QueryCommand(name);
		if (!state.exists || std::string_view{name} == "subtitle/open/video")
			state = media_commands.QueryCommand(name);
		json::Object command;
		command["exists"] = state.exists;
		command["enabled"] = state.enabled;
		command["checked"] = state.checked;
		auto *button = media_commands.GetMenuItem(name);
		command["native_selected"] = button ? json::UnknownElement(button->GetSelected()) : json::UnknownElement(json::Null());
		commands[name] = std::move(command);
	}
	result["fold_commands"] = std::move(commands);
	json::Object close_commands;
	for (auto const *name : {"subtitle/close", "app/exit"}) {
		auto const editor_state = editor.QueryCommand(name);
		auto const media_state = media_commands.QueryCommand(name);
		auto *item = media_commands.GetMenuItem(name);
		json::Object command;
		command["editor_exists"] = editor_state.exists;
		command["editor_enabled"] = editor_state.enabled;
		command["media_exists"] = media_state.exists;
		command["media_enabled"] = media_state.enabled;
		command["item_exists"] = item != nullptr;
		command["cached_enabled"] = item ? json::UnknownElement(item->GetEnabled()) : json::UnknownElement(json::Null());
		close_commands[name] = std::move(command);
	}
	result["close_commands"] = std::move(close_commands);
	WorkspaceLayout *layout = nullptr;
	for (controls::GuiControl *control = media_commands.GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	if (!layout)
		throw std::runtime_error("The real entry observer has no workspace layout owner");
	auto *host = layout->GetRelatedControlHost();
	auto *root = host->GetBoundsComposition();
	auto const preferred = root->GetPreferredMinSize();
	auto const minimum = root->GetCachedMinSize();
	auto const client = host->GetNativeWindow()->Convert(host->GetNativeWindow()->GetClientSize());
	json::Object workspace_geometry;
	workspace_geometry["preferred_minimum"] = bounds(Rect(0, 0, preferred.x, preferred.y));
	workspace_geometry["cached_minimum"] = bounds(Rect(0, 0, minimum.x, minimum.y));
	workspace_geometry["logical_client"] = bounds(Rect(0, 0, client.x, client.y));
	workspace_geometry["root"] = bounds(root->GetGlobalBounds());
	workspace_geometry["main_splitter"] = bounds(layout->GetMainSplitter()->GetGlobalBounds());
	workspace_geometry["audio_splitter"] = bounds(layout->GetAudioSplitter()->GetGlobalBounds());
	workspace_geometry["video_splitter"] = bounds(layout->GetVideoSplitter()->GetGlobalBounds());
	result["workspace_geometry"] = std::move(workspace_geometry);
	auto const block_buttons = layout->GetEditorMounts().block_move_buttons;
	json::Object block_commands;
	for (std::size_t index = 0; index < block_buttons.size(); ++index) {
		auto const *name = index == 0 ? "gacui/edit/block/left" : "gacui/edit/block/right";
		auto const state = editor.QueryCommand(name);
		auto *item = block_buttons[index];
		json::Object command;
		command["exists"] = state.exists;
		command["enabled"] = state.enabled;
		command["item_enabled"] = item ? json::UnknownElement(item->GetEnabled()) : json::UnknownElement(json::Null());
		command["item_visible_enabled"] = item ? json::UnknownElement(item->GetVisuallyEnabled()) : json::UnknownElement(json::Null());
		block_commands[name] = std::move(command);
	}
	result["block_commands"] = std::move(block_commands);
	json::Object block_selection;
	block_selection["anchor"] = static_cast<json::Integer>(editor.GetTextEditor()->GetCaretBegin().column);
	block_selection["caret"] = static_cast<json::Integer>(editor.GetTextEditor()->GetCaretEnd().column);
	result["block_selection"] = std::move(block_selection);
	auto *preferences = editor.GetPreferencesDialog();
	bool const preferences_open = preferences && preferences->IsOpen();
	json::Object preferences_data;
	preferences_data["open"] = preferences_open;
	preferences_data["apply_enabled"] = preferences_open && preferences->GetControl("apply")->GetEnabled();
	result["preferences"] = std::move(preferences_data);
	json::Object integrated;
	auto *toolbar = layout->GetToolbarMount();
	integrated["toolbar_id"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(toolbar));
	integrated["toolbar_visible"] = toolbar->GetVisible();
	integrated["toolbar_option"] = OPT_GET("App/Show Toolbar")->GetBool();
	json::Object integrated_commands;
	for (auto const *name : {"app/toggle/toolbar", "video/aspect/default", "video/aspect/full", "video/aspect/wide", "video/aspect/cinematic", "video/aspect/custom",
							 "video/ar/default", "video/ar/full", "video/ar/wide", "video/ar/cinematic", "video/ar/custom", "video/tool/drag", "video/tool/clip", "video/tool/cross"}) {
		auto const state = media_commands.QueryCommand(name);
		auto *item = media_commands.GetMenuItem(name);
		json::Object command;
		command["exists"] = state.exists;
		command["enabled"] = state.enabled;
		command["checked"] = state.checked;
		command["item_id"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(item));
		command["label"] = item ? text(item->GetText()) : std::string{};
		command["native_enabled"] = item ? json::UnknownElement(item->GetEnabled()) : json::UnknownElement(json::Null());
		command["native_selected"] = item ? json::UnknownElement(item->GetSelected()) : json::UnknownElement(json::Null());
		integrated_commands[name] = std::move(command);
	}
	integrated["commands"] = std::move(integrated_commands);
	json::Array visual_tools;
	for (auto *button : layout->GetVideoPanelView().visual_tools) {
		auto *composition = button->GetBoundsComposition();
		auto *host = button->GetRelatedControlHost();
		json::Object tool;
		tool["bounds"] = bounds(composition->GetGlobalBounds());
		tool["visible"] = composition->GetEventuallyVisible();
		tool["enabled"] = button->GetVisuallyEnabled();
		tool["selected"] = button->GetSelected();
		tool["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(host ? host->GetNativeWindow() : nullptr));
		json::Array ancestors;
		for (auto *parent = composition->GetParent(); parent; parent = parent->GetParent())
			ancestors.emplace_back(bounds(parent->GetGlobalBounds()));
		tool["ancestors"] = std::move(ancestors);
		visual_tools.emplace_back(std::move(tool));
	}
	integrated["visual_tools"] = std::move(visual_tools);
	result["integrated"] = std::move(integrated);
	json::Object fields;
	auto field = [&](char const *name, controls::GuiControl *control) {
		json::Object value;
		value["bounds"] = bounds(control->GetBoundsComposition()->GetGlobalBounds());
		value["text"] = text(control->GetText());
		value["enabled"] = control->GetVisuallyEnabled();
		value["focused"] = control->GetBoundsComposition()->GetRelatedGraphicsHost()->GetFocusedComposition() == control->GetFocusableComposition();
		fields[name] = std::move(value);
	};
	field("actor", editor.GetActorEditor());
	field("effect", editor.GetEffectEditor());
	field("actor_combo", editor.GetActorCombo());
	field("effect_combo", editor.GetEffectCombo());
	field("style", editor.GetStyleCombo());
	field("body", editor.GetTextEditor());
	field("start", editor.GetStartEditor());
	field("end", editor.GetEndEditor());
	field("layer", editor.GetLayerEditor());
	field("margin_left", editor.GetMarginEditor(0));
	field("margin_right", editor.GetMarginEditor(1));
	field("margin_vertical", editor.GetMarginEditor(2));
	field("original", editor.GetOriginalEditor());
	field("duration", editor.GetDurationEditor());
	for (int index = 0; index < 3; ++index)
		field(("time_mode_" + std::to_string(index)).c_str(), editor.GetTimeModeButton(static_cast<SubtitleTimeDisplayMode>(index)));
	int format_index = 0;
	for (auto action : {EditorAction::Bold, EditorAction::Italic, EditorAction::Underline, EditorAction::Strikeout, EditorAction::Font,
						EditorAction::ColorPrimary, EditorAction::ColorSecondary, EditorAction::ColorOutline, EditorAction::ColorShadow})
		field(("format_" + std::to_string(format_index++)).c_str(), editor.GetButton(action));
	result["fields"] = std::move(fields);
	json::Object body_colors;
	auto const color_state = editor.GetBodyColorState();
	body_colors["configured_enabled"] = config::opt ? json::UnknownElement(OPT_GET("Subtitle/Highlight/Color Swatches")->GetBool()) : json::UnknownElement(json::Null());
	body_colors["native_visible"] = editor.GetTextEditor()->GetBoundsComposition()->GetEventuallyVisible();
	body_colors["native_text_matches_document"] = SubtitleDocument::NormalizeBodyText(text(editor.GetTextEditor()->GetText())) == document.ActiveText();
	body_colors["enabled"] = color_state.enabled;
	body_colors["layout_ready"] = color_state.layout_ready;
	body_colors["source_matches_document"] = color_state.source == document.ReadOnlyFile();
	body_colors["source_text"] = color_state.source_text;
	body_colors["revision"] = static_cast<json::Integer>(color_state.revision);
	body_colors["line_id"] = color_state.line_id;
	json::Array swatches;
	for (auto const& swatch : color_state.swatches) {
		json::Object value;
		value["bounds"] = bounds(swatch.bounds);
		value["r"] = swatch.color.r;
		value["g"] = swatch.color.g;
		value["b"] = swatch.color.b;
		value["target_utf16"] = swatch.target_utf16;
		swatches.emplace_back(std::move(value));
	}
	body_colors["swatches"] = std::move(swatches);
	result["body_colors"] = std::move(body_colors);
	json::Array bracket_styles;
	auto *body = editor.GetTextEditor();
	auto const body_model = body->GetDocument();
	for (vl::vint row = 0; row < body_model->paragraphs.Count(); ++row) {
		auto const body_text = body_model->paragraphs[row]->ConvertToText(true);
		for (vl::vint column = 0; column < body_text.Length(); ++column) {
			auto const character = body_text[column];
			if (character != L'{' && character != L'}' && character != L'(' && character != L')') continue;
			auto const style = body_model->SummarizeStyle(TextPos(row, column), TextPos(row, column + 1));
			json::Object value;
			value["row"] = static_cast<json::Integer>(row);
			value["column"] = static_cast<json::Integer>(column);
			value["style_present"] = static_cast<bool>(style);
			value["underline_set"] = style && style->underline;
			value["underline"] = style && style->underline && style->underline.Value();
			bracket_styles.emplace_back(std::move(value));
		}
	}
	result["body_brackets"] = std::move(bracket_styles);
	json::Object body_drag;
	auto const drag = editor.GetBodyTextDragState();
	body_drag["phase"] = static_cast<json::Integer>(drag.phase);
	body_drag["copy"] = drag.copy;
	body_drag["target_valid"] = drag.target_valid;
	body_drag["target_utf16"] = drag.target_utf16;
	body_drag["interaction"] = static_cast<json::Integer>(drag.interaction);
	body_drag["marker"] = bounds(drag.marker_bounds);
	auto *native = body->GetRelatedControlHost()->GetNativeWindow();
	auto const marker_start = native->Convert(drag.marker_bounds.LeftTop());
	auto const marker_end = native->Convert(drag.marker_bounds.RightBottom());
	body_drag["native_marker"] = bounds(Rect(marker_start.x.value, marker_start.y.value, marker_end.x.value, marker_end.y.value));
	auto const foreground = OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor();
	json::Object marker_color;
	marker_color["r"] = foreground.r;
	marker_color["g"] = foreground.g;
	marker_color["b"] = foreground.b;
	body_drag["foreground"] = std::move(marker_color);
	json::Array caret_targets;
	compositions::GuiGraphicsComposition *document_composition = nullptr;
	std::vector<compositions::GuiGraphicsComposition *> pending{body->GetBoundsComposition()};
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		if (node->GetOwnedElement().Cast<elements::GuiDocumentElement>()) {
			if (document_composition)
				throw std::runtime_error("The body observer found multiple document elements");
			document_composition = node;
		}
		for (auto *child : node->Children())
			pending.push_back(child);
	}
	if (!document_composition)
		throw std::runtime_error("The body observer has no actual document element");
	auto *composition = document_composition;
	auto const origin = composition->GetGlobalBounds();
	body_drag["single_paragraph"] = body_model->paragraphs.Count() == 1;
	for (int offset : {1, static_cast<int>(body->GetText().Length())}) {
		if (body_model->paragraphs.Count() != 1 || offset > body->GetText().Length()) continue;
		auto const paragraph = body_model->paragraphs[0]->ConvertToText(true);
		if (offset > 0 && offset < paragraph.Length() && IS_HIGH_SURROGATE(paragraph[offset - 1]) && IS_LOW_SURROGATE(paragraph[offset])) continue;
		auto const caret = TextPos(0, offset);
		auto const area = body->GetCaretBounds(caret, false);
		Point const local(area.x1, (area.y1 + area.y2) / 2);
		Point const logical(origin.x1 + local.x, origin.y1 + local.y);
		auto const device = native->Convert(logical);
		auto const back = native->Convert(device);
		bool visible = body->CalculateCaretFromPoint(local) == caret &&
					   body->CalculateCaretFromPoint(Point(back.x - origin.x1, back.y - origin.y1)) == caret;
		for (auto *ancestor = composition; ancestor; ancestor = ancestor->GetParent())
			visible = visible && ancestor->GetVisible() && ancestor->GetGlobalBounds().Contains(logical) && ancestor->GetGlobalBounds().Contains(back);
		json::Object target;
		target["offset"] = offset;
		target["visible"] = visible;
		target["x"] = static_cast<json::Integer>(logical.x);
		target["y"] = static_cast<json::Integer>(logical.y);
		target["device_x"] = device.x.value;
		target["device_y"] = device.y.value;
		caret_targets.emplace_back(std::move(target));
	}
	body_drag["targets"] = std::move(caret_targets);
	result["body_drag"] = std::move(body_drag);
	json::Object numeric;
	auto observe_numeric = [&](char const *name, controls::GuiSinglelineTextBox *input) {
		generated::NumericSpinner *spinner = nullptr;
		for (auto *parent = input->GetParent(); parent && !spinner; parent = parent->GetParent())
			spinner = dynamic_cast<generated::NumericSpinner *>(parent);
		if (!spinner)
			return;
		json::Object value;
		value["bounds"] = bounds(spinner->GetBoundsComposition()->GetGlobalBounds());
		value["valid"] = spinner->GetValid();
		value["minimum"] = spinner->GetMinimum();
		value["maximum"] = spinner->GetMaximum();
		value["step"] = spinner->GetStepValue();
		value["caret_begin"] = bounds(input->GetCaretBounds(TextPos(0, 0), false));
		value["caret_end"] = bounds(input->GetCaretBounds(TextPos(0, input->GetText().Length()), true));
		for (auto const& [key, button] : std::array<std::pair<char const *, controls::GuiButton *>, 2>{{{"up", spinner->GetIncreaseButton()}, {"down", spinner->GetDecreaseButton()}}}) {
			json::Object target;
			target["bounds"] = bounds(button->GetBoundsComposition()->GetGlobalBounds());
			target["text"] = text(button->GetText());
			target["enabled"] = button->GetVisuallyEnabled();
			target["focused"] = button->GetBoundsComposition()->GetRelatedGraphicsHost()->GetFocusedComposition() == button->GetFocusableComposition();
			value[key] = std::move(target);
		}
		numeric[name] = std::move(value);
	};
	observe_numeric("layer", editor.GetLayerEditor());
	observe_numeric("margin_left", editor.GetMarginEditor(0));
	observe_numeric("margin_right", editor.GetMarginEditor(1));
	observe_numeric("margin_vertical", editor.GetMarginEditor(2));
	result["numeric"] = std::move(numeric);
	result["margin_spin_step"] = OPT_GET("Subtitle/Edit Box/Margin Spin Step")->GetInt();
	auto const tip = editor.GetBodyCalltipState();
	json::Object calltip;
	calltip["enabled"] = tip.enabled;
	calltip["visible"] = tip.visible;
	calltip["focused"] = tip.focused;
	calltip["text"] = tip.text;
	calltip["source_text"] = tip.source_text;
	calltip["highlight_start_byte"] = static_cast<json::Integer>(tip.highlight_start_byte);
	calltip["highlight_end_byte"] = static_cast<json::Integer>(tip.highlight_end_byte);
	calltip["highlight_start_utf16"] = tip.highlight_start_utf16;
	calltip["highlight_end_utf16"] = tip.highlight_end_utf16;
	calltip["tag_byte"] = static_cast<json::Integer>(tip.tag_byte);
	calltip["caret_byte"] = static_cast<json::Integer>(tip.caret_byte);
	calltip["tag_utf16"] = tip.tag_utf16;
	calltip["caret_utf16"] = tip.caret_utf16;
	calltip["line_id"] = tip.line_id;
	calltip["revision"] = static_cast<json::Integer>(tip.revision);
	calltip["source_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(tip.source));
	calltip["document_source_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(document.ReadOnlyFile()));
	calltip["focus_hwnd"] = static_cast<json::Integer>(reinterpret_cast<std::uintptr_t>(GetFocus()));
	calltip["anchor_bounds"] = bounds(tip.anchor_bounds);
	auto caret_data = [](TextPos const& value) {
		json::Object result;
		result["row"] = static_cast<json::Integer>(value.row);
		result["column"] = static_cast<json::Integer>(value.column);
		return result;
	};
	calltip["tag_caret"] = caret_data(tip.tag_caret);
	calltip["caret"] = caret_data(tip.caret);
	auto *tip_window = editor.GetBodyCalltipWindow();
	calltip["window_id"] = std::to_string(reinterpret_cast<std::uintptr_t>(tip_window ? tip_window->GetNativeWindow() : nullptr));
	calltip["labels"] = tip.visible ? labels(editor.GetBodyCalltipContent()->GetBoundsComposition()) : json::Array{};
	if (tip.visible) {
		auto *body = editor.GetTextEditor();
		auto *body_root = body->GetBoundsComposition();
		auto const body_bounds = body_root->GetGlobalBounds();
		auto const document_bounds = document_composition->GetGlobalBounds();
		auto measured = body->GetCaretBounds(tip.tag_caret, false);
		measured.x1 += document_bounds.x1 - body_bounds.x1;
		measured.x2 += document_bounds.x1 - body_bounds.x1;
		measured.y1 += document_bounds.y1 - body_bounds.y1;
		measured.y2 += document_bounds.y1 - body_bounds.y1;
		calltip["measured_anchor_bounds"] = bounds(measured);
		auto *owner = body->GetRelatedControlHost()->GetNativeWindow();
		auto const control_origin = owner->Convert(body_bounds.LeftTop());
		auto const client_origin = owner->GetClientBoundsInScreen().LeftTop();
		NativeRect target(owner->Convert(measured.LeftTop()), owner->Convert(measured.GetSize()));
		target.x1 += control_origin.x + client_origin.x;
		target.x2 += control_origin.x + client_origin.x;
		target.y1 += control_origin.y + client_origin.y;
		target.y2 += control_origin.y + client_origin.y;
		auto native_bounds = [&](NativeRect const& value) {
			return bounds(Rect(value.x1.value, value.y1.value, value.x2.value, value.y2.value));
		};
		calltip["native_tag_bounds"] = native_bounds(target);
		calltip["native_popup_bounds"] = native_bounds(tip_window->GetNativeWindow()->GetBounds());
		calltip["native_owner_client_bounds"] = native_bounds(owner->GetClientBoundsInScreen());
		calltip["native_screen_bounds"] = native_bounds(GetCurrentController()->ScreenService()->GetScreen(owner)->GetClientBounds());
	}
	result["calltip"] = std::move(calltip);
	json::Object choices;
	auto candidate_values = [&](char const *name, controls::GuiComboBoxListControl *combo) {
		json::Array values;
		auto *items = combo->GetItemProvider();
		for (vl::vint index = 0; index < items->Count(); ++index)
			values.emplace_back(text(items->GetTextValue(index)));
		choices[name] = std::move(values);
	};
	candidate_values("actor", editor.GetActorCombo());
	candidate_values("effect", editor.GetEffectCombo());
	result["metadata_choices"] = std::move(choices);
	return result;
}

}
