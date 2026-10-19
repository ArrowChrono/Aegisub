#include "subtitle_grid.h"
#include "localization.h"
#include "AegisubSubtitleGridRow.h"

#include "subtitle_document.h"
#include "options.h"
#include "preferences_options.h"
#include "grid_core/grid_layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using vl::vint;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}

}

class SubtitleGrid::Provider final : public list::ItemProviderBase, public list::IListViewItemView, public list::IColumnItemView {
	SubtitleDocument& document;
	presentation::SubtitleGridWindow cache;
	presentation::SubtitleGridDisplayOptions display_options;
	std::array<vint, 8> column_widths{65, 60, 110, 110, 130, 120, 65, 600};
	vl::collections::List<list::IColumnItemViewCallback *> column_callbacks;
	int notified_rows;
	int window_size = 32;

	presentation::SubtitleGridRow const& Row(vint index) {
		if (cache.revision != document.Revision() || index < cache.first_row || index >= cache.first_row + static_cast<vint>(cache.rows.size()))
			cache = document.QueryRows(static_cast<int>(index), window_size);
		return cache.rows.at(static_cast<std::size_t>(index - cache.first_row));
	}

	public:
	std::function<void()> columns_changed;
	using list::ItemProviderBase::AttachCallback;
	using list::ItemProviderBase::DetachCallback;

	explicit Provider(SubtitleDocument& document) : document(document), notified_rows(document.RowCount()) {}

	void SetWindowSize(int rows) { window_size = std::clamp(rows, 1, SubtitleDocument::MaxWindowRows); }
	// True when the cells have to be re-read for a different time display.
	bool SetDisplayOptions(presentation::SubtitleGridDisplayOptions const& value) {
		if (display_options.time_display_mode == value.time_display_mode && display_options.timecodes == value.timecodes &&
			display_options.ignore_whitespace == value.ignore_whitespace && display_options.ignore_punctuation == value.ignore_punctuation &&
			display_options.show_decimal_cps == value.show_decimal_cps && display_options.override_mode == value.override_mode && display_options.override_replacement == value.override_replacement)
			return false;
		display_options = value;
		return true;
	}
	presentation::SubtitleGridRow const& GetRow(int index) { return Row(index); }
	double Cps(int index) { return document.CalculateGridCps(index, display_options); }
	int CachedRows() const { return static_cast<int>(cache.rows.size()); }
	bool RowCountChanged() const { return notified_rows != document.RowCount(); }
	void RefreshDocument() {
		cache = {};
		auto previous_rows = notified_rows;
		notified_rows = document.RowCount();
		InvokeOnItemModified(0, previous_rows, notified_rows, true);
	}

	vint Count() override { return document.RowCount(); }
	vl::WString GetTextValue(vint index) override { return ToGac(presentation::FormatSubtitleGridCell(Row(index), presentation::SubtitleGridColumnIdText, display_options)); }
	vl::reflection::description::Value GetBindingValue(vint) override { return {}; }
	vl::reflection::IDescriptable *RequestView(vl::WString const& name) override {
		if (name == list::IListViewItemView::Identifier)
			return static_cast<list::IListViewItemView *>(this);
		if (name == list::IColumnItemView::Identifier)
			return static_cast<list::IColumnItemView *>(this);
		return nullptr;
	}
	vl::Ptr<GuiImageData> GetSmallImage(vint) override { return nullptr; }
	vl::Ptr<GuiImageData> GetLargeImage(vint) override { return nullptr; }
	vl::WString GetText(vint index) override { return vl::itow(Row(index).row_index + 1); }
	vl::WString GetSubItem(vint index, vint column) override {
		auto const& row = Row(index);
		switch (column) {
			case 0: return vl::itow(row.layer);
			case 1: return ToGac(presentation::FormatSubtitleGridCell(row, presentation::SubtitleGridColumnIdStart, display_options));
			case 2: return ToGac(presentation::FormatSubtitleGridCell(row, presentation::SubtitleGridColumnIdEnd, display_options));
			case 3: return ToGac(row.style);
			case 4: return ToGac(row.actor);
			case 5: return ToGac(presentation::FormatSubtitleGridCps(Cps(index), display_options.show_decimal_cps));
			case 6: return ToGac(presentation::FormatSubtitleGridCell(row, presentation::SubtitleGridColumnIdText, display_options));
			default: return {};
		}
	}
	vint GetDataColumnCount() override { return 7; }
	vint GetDataColumn(vint index) override { return index + 1; }
	vint GetColumnCount() override { return static_cast<vint>(column_widths.size()); }
	vl::WString GetColumnText(vint index) override {
		static constexpr std::array titles{N_("Line"), N_("Layer"), N_("Start"), N_("End"), N_("Style"), N_("Actor"), N_("CPS"), N_("Text")};
		return Tr(titles.at(static_cast<std::size_t>(index)));
	}
	bool AttachCallback(list::IColumnItemViewCallback *value) override {
		if (column_callbacks.Contains(value))
			return false;
		column_callbacks.Add(value);
		return true;
	}
	bool DetachCallback(list::IColumnItemViewCallback *value) override { return column_callbacks.Remove(value); }
	vint GetColumnSize(vint index) override { return column_widths.at(static_cast<std::size_t>(index)); }
	void SetColumnSize(vint index, vint value) override {
		column_widths.at(static_cast<std::size_t>(index)) = std::max<vint>(32, value);
		for (auto column_callback : column_callbacks)
			column_callback->OnColumnChanged(false);
		if (columns_changed)
			columns_changed();
	}
	GuiMenu *GetDropdownPopup(vint) override { return nullptr; }
	ColumnSortingState GetSortingState(vint) override { return ColumnSortingState::NotSorted; }
};

class SubtitleGrid::Style final : public list::DetailListViewItemTemplate {
	std::vector<vl::Ptr<elements::GuiSolidBackgroundElement>> separators;
	vl::Ptr<elements::GuiSolidBackgroundElement> cps_background;

	protected:
	void OnRefresh() override {
		list::DetailListViewItemTemplate::OnRefresh();
		if (separators.empty()) {
			for (auto *cell : textTable->Children()) {
				auto *line = new GuiBoundsComposition;
				line->SetAlignmentToParent(Margin(-1, 0, 0, 0));
				line->SetPreferredMinSize(Size(1, 0));
				line->SetTransparentToMouse(true);
				auto element = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
				element->SetColor(static_cast<GuiVirtualListView *>(listControl)->TypedControlTemplateObject(true)->GetItemSeparatorColor());
				line->SetOwnedElement(element);
				cell->AddChild(line);
				separators.push_back(element);
			}
			cps_background = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
			cps_background->SetColor(Color(0, 0, 0, 0));
			subItemCells[5]->SetOwnedElement(cps_background);
			subItemTexts[5]->SetHorizontalAlignment(Alignment::Center);
		}
	}

	public:
	void ApplyColors(Color foreground, Color lines, presentation::SubtitleGridCpsColors const& cps) {
		text->SetColor(foreground);
		for (auto *label : subItemTexts)
			label->SetColor(foreground);
		for (auto const& line : separators)
			line->SetColor(lines);
		cps_background->SetColor(cps.highlighted ? Color(cps.background.r, cps.background.g, cps.background.b) : Color(0, 0, 0, 0));
		subItemTexts[5]->SetColor(Color(cps.text.r, cps.text.g, cps.text.b));
	}
};

SubtitleGrid::SubtitleGrid(SubtitleDocument& document, std::function<void()> selection_changed)
	: SubtitleGrid(document, new Provider(document), std::move(selection_changed)) {}

SubtitleGrid::SubtitleGrid(SubtitleDocument& document, Provider *provider, std::function<void()> selection_changed)
	: GuiVirtualListView(theme::ThemeName::ListView, provider), document(document), provider(provider), selection_changed(std::move(selection_changed)) {
	auto original = TypedControlTemplateObject(true)->GetBackgroundTemplate();
	if (!original) {
		auto factory = theme::GetCurrentTheme()->CreateStyle(theme::ThemeName::ListItemBackground);
		original = [factory](vl::reflection::description::Value const& value) {
			return dynamic_cast<templates::GuiSelectableButtonTemplate *>(factory(value));
		};
	}
	TypedControlTemplateObject(true)->SetBackgroundTemplate([original](vl::reflection::description::Value const& value) {
		auto *theme_background = original(value);
		if (!theme_background)
			throw vl::Error(L"SubtitleGrid requires a selectable row background theme.");
		auto *background = new generated::SubtitleGridRowBackground;
		background->InstallTheme(theme_background);
		return background;
	});
	if (config::opt)
		TypedControlTemplateObject(true)->SetColumnHeaderTemplate([](auto const&) { return new generated::SubtitleGridHeader; });
	SetStyleAndArranger([](auto const&) { return new Style; }, vl::Ptr(new list::ListViewColumnItemArranger));
	// Release 1.4.1.2 installs its nonvirtual selection handlers in these three
	// public events and no other handlers there. Replace them before clients can
	// subscribe, preserving their compositions. Native scroll, focus, headers and
	// virtualization use different events and remain untouched. Do not run and
	// then reconcile a second, framework-owned selection policy.
	ItemLeftButtonDown = GuiItemMouseEvent(ItemLeftButtonDown.GetAssociatedComposition());
	ItemRightButtonDown = GuiItemMouseEvent(ItemRightButtonDown.GetAssociatedComposition());
	auto& key_down = GetFocusableComposition()->GetEventReceiver()->keyDown;
	key_down = GuiKeyEvent(key_down.GetAssociatedComposition());
	ItemLeftButtonDown.AttachMethod(this, &SubtitleGrid::OnMouse);
	ItemRightButtonDown.AttachMethod(this, &SubtitleGrid::OnMouse);
	key_down.AttachMethod(this, &SubtitleGrid::OnKey);
	auto& mouse_down = GetBoundsComposition()->GetEventReceiver()->mouseDown;
	mouse_down = GuiMouseEvent(mouse_down.GetAssociatedComposition());
	mouse_down.AttachMethod(this, &SubtitleGrid::FocusOnMouseDown);
	auto *resize_cursor = GetCurrentController()->ResourceService()->GetSystemCursor(INativeCursor::SizeWE);
	std::vector<GuiGraphicsComposition *> pending;
	for (auto *child : GetContainerComposition()->Children())
		if (!dynamic_cast<GuiVirtualRepeatCompositionBase *>(child))
			pending.push_back(child);
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		if (node->GetAssociatedCursor() == resize_cursor)
			node->GetEventReceiver()->mouseDown.AttachMethod(this, &SubtitleGrid::FocusOnMouseDown);
		for (auto *child : node->Children())
			pending.push_back(child);
	}
	provider->columns_changed = [this] {
		for (auto *style : visibleStyles.Keys())
			OnStyleInstalled(style->GetIndex(), style, true);
		GetContainerComposition()->ForceCalculateSizeImmediately();
	};
	RefreshPalette();
}

SubtitleGrid::~SubtitleGrid() = default;

void SubtitleGrid::ApplyRowStyle(int row, ItemStyle *style) {
	auto const& selected = document.SelectedRows();
	style->SetSelected(std::ranges::binary_search(selected, row));
	auto display_font = GetDisplayFont();
	auto const& item = provider->GetRow(row);
	auto *button = dynamic_cast<GuiSelectableButton *>(style->GetRelatedControl());
	auto *background = button ? dynamic_cast<generated::SubtitleGridRowBackground *>(button->GetControlTemplateObject()) : nullptr;
	if (!background)
		throw vl::Error(L"SubtitleGrid row background template is not installed.");
	background->SetComment(item.comment);
	background->SetPaletteEnabled(config::opt != nullptr);
	bool const enabled = !config::opt || OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool();
	background->SetVisibleAtCurrentFrame(enabled && frame_visible && frame_visible(item.start_ms, item.end_ms));
	if (config::opt) {
		auto color = [](int index) { return OPT_GET(GridColorKeys()[index])->GetColor(); };
		auto native = [](agi::Color value) { return Color(value.r, value.g, value.b); };
		bool const selected_row = style->GetSelected();
		auto row_color = color(selected_row ? (item.comment ? 7 : 3) : (item.comment ? 6 : 1));
		auto foreground = color(item.state.collides_with_active ? 4 : (selected_row ? 2 : 0));
		background->SetRowColor(native(row_color));
		background->SetLeftColumnColor(native(color(9)));
		background->SetLeftColumnWidth(provider->GetColumnSize(0));
		background->SetBorderColor(native(color(row == document.ActiveRow() ? 10 : 11)));
		auto highlight = color(5);
		background->SetHighlightColor(native(highlight));
		if (background->GetVisibleAtCurrentFrame() && !selected_row && !item.comment) {
			auto blend = [](unsigned char bg, unsigned char fg) { return static_cast<unsigned char>((bg * 191 + fg * 64) / 255); };
			row_color = agi::Color(blend(row_color.r, highlight.r), blend(row_color.g, highlight.g), blend(row_color.b, highlight.b));
		}
		auto cps = presentation::ResolveSubtitleGridCpsColors(provider->Cps(row),
															  static_cast<int>(OPT_GET("Subtitle/Character Counter/CPS Warning Threshold")->GetInt()),
															  static_cast<int>(OPT_GET("Subtitle/Character Counter/CPS Error Threshold")->GetInt()), color(12), row_color, foreground);
		if (cps.highlighted) {
			auto linear = [](unsigned char channel) {
				double const value = channel / 255.0;
				return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
			};
			double const luminance = 0.2126 * linear(cps.background.r) + 0.7152 * linear(cps.background.g) + 0.0722 * linear(cps.background.b);
			cps.text = (luminance + 0.05) / 0.05 >= 1.05 / (luminance + 0.05) ? agi::Color(0, 0, 0) : agi::Color(255, 255, 255);
		}
		static_cast<Style *>(style)->ApplyColors(native(foreground), native(color(11)), cps);
	}
	display_font.bold = row == document.ActiveRow();
	style->SetFont(display_font);
}

void SubtitleGrid::SetFrameVisibilityQuery(std::function<bool(int, int)> query) {
	frame_visible = std::move(query);
	RefreshFrameHighlight();
}

void SubtitleGrid::RefreshPalette() {
	if (config::opt) {
		auto native = [](int index) {
			auto value = OPT_GET(GridColorKeys()[index])->GetColor();
			return Color(value.r, value.g, value.b);
		};
		auto background = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
		background->SetColor(native(1));
		GetContainerComposition()->SetOwnedElement(background);
		auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(GetArranger());
		for (auto *button : arranger->GetColumnButtons()) {
			auto *header = static_cast<generated::SubtitleGridHeader *>(button->GetControlTemplateObject());
			header->SetBackgroundColor(native(8));
			header->SetForegroundColor(native(0));
			header->SetLineColor(native(11));
		}
	}
	RefreshFrameHighlight();
}

void SubtitleGrid::RefreshFrameHighlight() {
	auto const row_count = document.RowCount();
	for (auto *style : visibleStyles.Keys()) {
		auto const row = style->GetIndex();
		if (row >= 0 && row < row_count)
			ApplyRowStyle(static_cast<int>(row), style);
	}
}

void SubtitleGrid::OnStyleInstalled(vint item_index, ItemStyle *style, bool refresh_properties_only) {
	GuiVirtualListView::OnStyleInstalled(item_index, style, refresh_properties_only);
	ApplyRowStyle(static_cast<int>(item_index), style);
}

int SubtitleGrid::RealizedLineHeight() const {
	for (auto style : visibleStyles.Keys()) {
		auto height = style->GetCachedBounds().Height();
		if (height > 0)
			return static_cast<int>(height);
	}
	return line_height;
}

void SubtitleGrid::UpdateView(Rect bounds) {
	line_height = RealizedLineHeight();
	auto layout = grid::CalculateGridLayout({.client_width = static_cast<int>(bounds.Width()),
											 .client_height = static_cast<int>(bounds.Height()),
											 .line_height = line_height,
											 .row_count = document.RowCount()});
	provider->SetWindowSize(layout.rows_per_screen + 4);
	GuiVirtualListView::UpdateView(bounds);
	// The native arranger replaces visible styles immediately, but only sets
	// their expected bounds. GacUI 1.4.1.2 draws cached bounds before its next
	// layout pass; commit this subtree now so wheel input cannot expose a frame
	// with removed old rows and not-yet-positioned new rows.
	GetContainerComposition()->ForceCalculateSizeImmediately();
}

void SubtitleGrid::RefreshSelection() {
	for (auto style : visibleStyles.Keys())
		ApplyRowStyle(static_cast<int>(style->GetIndex()), style);
}

void SubtitleGrid::RefreshDocument() {
	++restore_generation;
	provider->RefreshDocument();
	SetViewPosition(Point(0, 0));
	RefreshSelection();
	if (selection_changed)
		selection_changed();
}

int SubtitleGrid::FirstVisibleRow() {
	return static_cast<int>(std::clamp(GetViewPosition().y / std::max(1, RealizedLineHeight()), static_cast<vl::vint>(0), static_cast<vl::vint>(std::max(0, document.RowCount() - 1))));
}

void SubtitleGrid::RestoreFirstVisibleRow(int row) {
	auto const generation = ++restore_generation;
	GetContainerComposition()->ForceCalculateSizeImmediately();
	CalculateView();
	TryDelayExecuteIfNotDeleted([this, generation, row] {
		if (generation != restore_generation)
			return;
		auto const target_row = std::clamp(row, 0, std::max(0, document.RowCount() - 1));
		SetViewPosition(Point(0, static_cast<vl::vint>(target_row) * std::max(1, RealizedLineHeight())));
		GetContainerComposition()->ForceCalculateSizeImmediately();
	});
}

void SubtitleGrid::SetDisplayOptions(presentation::SubtitleGridDisplayOptions const& options, bool timecodes_changed) {
	// Re-read the realized cells only. A row refresh would notify the selection
	// listener, and a display mode is not a document change.
	auto const options_changed = provider->SetDisplayOptions(options);
	if (!options_changed && !(timecodes_changed && options.time_display_mode == SubtitleTimeDisplayMode::Frame))
		return;
	for (auto *style : visibleStyles.Keys())
		OnStyleInstalled(style->GetIndex(), style, true);
	GetContainerComposition()->ForceCalculateSizeImmediately();
}

void SubtitleGrid::ApplyDisplayFont(FontProperties const& display_font) {
	if (GetDisplayFont() == display_font)
		return;
	auto const position = GetViewPosition();
	auto const previous_height = std::max(1, RealizedLineHeight());
	auto const first_row = position.y / previous_height;
	auto const within_row = position.y % previous_height;
	SetViewPosition(Point(0, 0));
	SetFont(display_font);
	ReloadVisibleStyles();
	GetContainerComposition()->ForceCalculateSizeImmediately();
	line_height = RealizedLineHeight();
	SetViewPosition(Point(position.x, first_row * line_height + within_row * line_height / previous_height));
	GetContainerComposition()->ForceCalculateSizeImmediately();
}

void SubtitleGrid::RefreshRows(bool ensure_active_visible) {
	if (provider->RowCountChanged()) {
		// Structural edits and their Undo/Redo must notify the native arranger
		// before it can ask for properties of rows which no longer exist.
		provider->RefreshDocument();
		RefreshSelection();
	}
	else {
		// Same-count edits preserve native rows and the current viewport.
		for (auto *style : visibleStyles.Keys())
			OnStyleInstalled(style->GetIndex(), style, true);
	}
	if (ensure_active_visible && document.ActiveRow() >= 0)
		EnsureItemVisible(document.ActiveRow());
	GetContainerComposition()->ForceCalculateSizeImmediately();
	if (selection_changed)
		selection_changed();
}

void SubtitleGrid::FocusOnMouseDown(GuiGraphicsComposition *, GuiMouseEventArgs&) {
	if (GetVisuallyEnabled() && (!config::opt || OPT_GET("Subtitle/Grid/Focus Allow")->GetBool()))
		SetFocused();
}

void SubtitleGrid::OnMouse(GuiGraphicsComposition *, GuiItemMouseEventArgs& args) {
	if (!GetVisuallyEnabled())
		return;
	auto plan = document.SelectMouse(static_cast<int>(args.itemIndex), {.shift = args.shift, .ctrl = args.ctrl, .alt = args.alt});
	if (!plan.handled)
		return;
	FocusOnMouseDown(nullptr, args);
	RefreshSelection();
	if (plan.make_active_visible)
		EnsureItemVisible(document.ActiveRow());
	if (selection_changed)
		selection_changed();
	args.handled = true;
}

void SubtitleGrid::OnKey(GuiGraphicsComposition *, GuiKeyEventArgs& args) {
	if (!GetVisuallyEnabled() || args.osSuper || document.RowCount() == 0)
		return;
	KeyDirection direction;
	switch (args.code) {
		case VKEY::KEY_UP: direction = KeyDirection::Up; break;
		case VKEY::KEY_DOWN: direction = KeyDirection::Down; break;
		case VKEY::KEY_HOME: direction = KeyDirection::Home; break;
		case VKEY::KEY_END: direction = KeyDirection::End; break;
		case VKEY::KEY_PRIOR: direction = KeyDirection::PageUp; break;
		case VKEY::KEY_NEXT: direction = KeyDirection::PageDown; break;
		default: return;
	}
	auto target = GetArranger()->FindItemByVirtualKeyDirection(document.ActiveRow(), direction);
	auto plan = document.SelectKeyboard(static_cast<int>(target), {.shift = args.shift, .ctrl = args.ctrl, .alt = args.alt});
	if (!plan.handled)
		return;
	RefreshSelection();
	EnsureItemVisible(document.ActiveRow());
	if (selection_changed)
		selection_changed();
	args.handled = true;
}

SubtitleGridSnapshot SubtitleGrid::DebugSnapshot() {
	SubtitleGridSnapshot result;
	result.revision = document.Revision();
	result.total_rows = document.RowCount();
	result.cached_rows = provider->CachedRows();
	result.realized_rows = static_cast<int>(visibleStyles.Count());
	result.active_row = document.ActiveRow();
	result.selected_rows = document.SelectedRows();
	auto viewport = GetContainerComposition()->GetGlobalBounds();
	for (auto style : visibleStyles.Keys()) {
		auto bounds = style->GetGlobalBounds();
		auto const index = static_cast<int>(style->GetIndex());
		if (index >= 0 && index < result.total_rows && bounds.y1 < viewport.y2 && bounds.y2 > viewport.y1)
			result.visible_row_indices.push_back(index);
	}
	std::ranges::sort(result.visible_row_indices);
	for (auto index : result.visible_row_indices) {
		result.visible_line_ids.push_back(document.QueryRows(index, 1).rows.front().line_id);
		if (GetArranger()->GetVisibleStyle(index)->GetSelected())
			result.visible_selected_rows.push_back(index);
	}
	result.visible_rows = static_cast<int>(result.visible_row_indices.size());
	if (!result.visible_row_indices.empty())
		result.first_visible_row = result.visible_row_indices.front();
	return result;
}

}
