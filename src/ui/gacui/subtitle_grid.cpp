#include "subtitle_grid.h"
#include "localization.h"
#include "AegisubSubtitleGridRow.h"

#include "subtitle_document.h"
#include "subtitle_grid_metrics.h"
#include "ass_file.h"
#include "ass_dialogue.h"
#include "options.h"
#include "preferences_options.h"
#include "theme_palette.h"
#include "grid_core/grid_layout.h"
#include "grid_core/subtitle_grid_columns.h"

#include <libaegisub/scope_exit.h>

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

constexpr std::array ColumnTitles{N_("Line"), N_("Layer"), N_("Start"), N_("End"), N_("CPS"), N_("Style"), N_("Actor"), N_("Effect"), N_("Left"), N_("Right"), N_("Vert"), N_("Text")};
constexpr std::array ColumnIds{presentation::SubtitleGridColumnIdLineNumber, presentation::SubtitleGridColumnIdLayer,
	presentation::SubtitleGridColumnIdStart, presentation::SubtitleGridColumnIdEnd, presentation::SubtitleGridColumnIdCps,
	presentation::SubtitleGridColumnIdStyle, presentation::SubtitleGridColumnIdActor, presentation::SubtitleGridColumnIdEffect,
	presentation::SubtitleGridColumnIdMarginLeft, presentation::SubtitleGridColumnIdMarginRight,
	presentation::SubtitleGridColumnIdMarginVertical, presentation::SubtitleGridColumnIdText};

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}

Color ToGacRgb(agi::Color value) {
	return Color(value.r, value.g, value.b);
}

class ColumnArranger final : public list::ListViewColumnItemArranger {
	public:
	bool IsResizing() const { return splitterDragging; }
};
}

class SubtitleGrid::Provider final : public list::ItemProviderBase, public list::IListViewItemView, public list::IColumnItemView {
	SubtitleDocument& document;
	presentation::SubtitleGridWindow cache;
	presentation::SubtitleGridDisplayOptions display_options;
	grid::SubtitleGridWidths column_widths{};
	grid::SubtitleGridWidths native_minimums{};
	grid::SubtitleGridWidths intrinsic{};
	grid::SubtitleGridWidths manual_widths{};
	grid::SubtitleGridWidths header_padding{};
	grid::SubtitleGridWidths allocated_requested{};
	grid::SubtitleGridWidths allocated_minimum{};
	grid::SubtitleGridVisibility allocated_manual{};
	grid::SubtitleGridVisibility allocated_visible{};
	int allocated_viewport = -1;
	grid::SubtitleGridVisibility manual{};
	grid::SubtitleGridVisibility visible = grid::AllSubtitleGridColumnsVisible;
	std::vector<grid::SubtitleGridColumn> displayed;
	std::uint64_t visibility_generation = 0;
	bool metrics_dirty = true;
	bool publishing_columns = false;
	vl::collections::List<list::IColumnItemViewCallback *> column_callbacks;
	int notified_rows;
	int window_size = 32;
	int gutter_width = 0;

	presentation::SubtitleGridRow const& Row(vint index) {
		if (cache.revision != document.Revision() || index < cache.first_row || index >= cache.first_row + static_cast<vint>(cache.rows.size()))
			cache = document.QueryRows(static_cast<int>(index), window_size);
		return cache.rows.at(static_cast<std::size_t>(index - cache.first_row));
	}

	public:
	SubtitleGridMetrics metrics;
	grid::SubtitleGridWidths minimums{};
	std::uint64_t layout_publications = 0;
	std::uint64_t allocations = 0;
	std::function<bool()> is_resizing;
	std::function<void()> columns_changed;
	using list::ItemProviderBase::AttachCallback;
	using list::ItemProviderBase::DetachCallback;

	explicit Provider(SubtitleDocument& document) : document(document), notified_rows(document.DisplayRowCount()) {
		column_widths.fill(32);
		SetVisibility(config::opt ? grid::NormalizeSubtitleGridColumnVisibility(OPT_GET("Subtitle/Grid/Column")->GetListBool()) : grid::AllSubtitleGridColumnsVisible);
		if (auto file = document.ReadOnlyFile())
			metrics.Reset(*file);
	}

	std::size_t LogicalColumn(vint index) const { return static_cast<std::size_t>(displayed.at(static_cast<std::size_t>(index))); }
	std::uint64_t VisibilityGeneration() const { return visibility_generation; }
	vint DisplayedColumn(grid::SubtitleGridColumn column) const {
		auto const found = std::ranges::find(displayed, column);
		return found == displayed.end() ? -1 : static_cast<vint>(found - displayed.begin());
	}
	bool SetVisibility(grid::SubtitleGridVisibility const& value) {
		if (visible == value && !displayed.empty())
			return false;
		visible = value;
		++visibility_generation;
		displayed.clear();
		for (std::size_t i = 0; i < visible.size(); ++i)
			if (visible[i]) {
				displayed.push_back(static_cast<grid::SubtitleGridColumn>(i));
				column_widths[i] = std::max(32, column_widths[i]);
			}
		native_minimums = {};
		return true;
	}
	void RebuildColumns() {
		publishing_columns = true;
		auto reset = agi::make_scope_exit([this] { publishing_columns = false; });
		for (auto column_callback : column_callbacks)
			column_callback->OnColumnRebuilt();
	}
	void InvalidateMeasurements() {
		metrics.InvalidateMeasurements();
		native_minimums = {};
		metrics_dirty = true;
	}
	void TimecodesChanged() {
		metrics.InvalidateValues();
		metrics_dirty = true;
	}
	void MetadataChanged(AssFileCommitDetails const& details) {
		if (details.type == AssFile::COMMIT_NEW || (details.type & AssFile::COMMIT_DIAG_ADDREM))
			metrics.Reset(*document.ReadOnlyFile());
		else if (details.type & (AssFile::COMMIT_DIAG_META | AssFile::COMMIT_DIAG_TIME)) {
			if (details.changed_lines.empty())
				metrics.Reset(*document.ReadOnlyFile());
			else
				metrics.Update(details.changed_lines);
		}
		else
			return;
		metrics_dirty = true;
	}
	void UpdateColumns(FontProperties const& font, elements::IGuiGraphicsRenderTarget *target, int viewport_width, grid::SubtitleGridWidths const& padding) {
		if (!target)
			return;
		if (metrics_dirty || header_padding != padding) {
			std::array<vl::WString, grid::SubtitleGridColumnCount> titles;
			for (std::size_t i = 0; i < titles.size(); ++i)
				titles[i] = Tr(ColumnTitles[i]);
			intrinsic = metrics.Measure(font, target, display_options, titles, padding);
			header_padding = padding;
			minimums = metrics.Minimum();
			metrics_dirty = false;
		}
		auto requested = intrinsic;
		auto minimum = minimums;
		auto const first = LogicalColumn(0);
		requested[first] += gutter_width;
		minimum[first] = std::max(32, minimum[first]) + gutter_width;
		for (std::size_t i = 0; i < requested.size(); ++i) {
			minimum[i] = std::max(minimum[i], native_minimums[i]);
			requested[i] = std::max(manual[i] ? manual_widths[i] + (i == first ? gutter_width : 0) : requested[i], native_minimums[i]);
		}
		if (allocated_viewport == viewport_width && allocated_requested == requested && allocated_minimum == minimum &&
			allocated_manual == manual && allocated_visible == visible)
			return;
		allocated_viewport = viewport_width;
		allocated_requested = requested;
		allocated_minimum = minimum;
		allocated_manual = manual;
		allocated_visible = visible;
		++allocations;
		auto widths = grid::AllocateSubtitleGridColumns(requested, minimum, manual, viewport_width, visible);
		if (widths == column_widths)
			return;
		column_widths = widths;
		PublishColumns();
	}
	void PublishColumns() {
		if (publishing_columns)
			return;
		publishing_columns = true;
		auto reset = agi::make_scope_exit([this] { publishing_columns = false; });
		++layout_publications;
		for (auto column_callback : column_callbacks)
			column_callback->OnColumnChanged(false);
		publishing_columns = false;
		reset.release();
		if (columns_changed)
			columns_changed();
	}
	void SnapshotColumns(SubtitleGridSnapshot& result) const {
		result.column_widths = column_widths;
		result.column_minimums = minimums;
		auto const first = LogicalColumn(0);
		result.column_minimums[first] = std::max(32, result.column_minimums[first]) + gutter_width;
		for (std::size_t i = 0; i < visible.size(); ++i)
			if (!visible[i])
				result.column_minimums[i] = 0;
		result.gutter_width = gutter_width;
		result.manual_columns = manual;
		result.visible_columns = visible;
		result.displayed_columns = displayed;
		result.metadata_scanned_rows = metrics.ScannedRows();
		result.metadata_updated_rows = metrics.UpdatedRows();
		result.column_text_measurements = metrics.TextMeasurements();
		result.column_layout_publications = layout_publications;
		result.column_allocations = allocations;
	}
	bool SetGutterWidth(int width) {
		if (width == gutter_width)
			return false;
		gutter_width = width;
		native_minimums = {};
		return true;
	}
	int GutterWidth() const { return gutter_width; }

	void SetWindowSize(int rows) { window_size = std::clamp(rows, 1, SubtitleDocument::MaxWindowRows); }
	// True when the cells have to be re-read for a different time display.
	bool SetDisplayOptions(presentation::SubtitleGridDisplayOptions const& value) {
		if (display_options.time_display_mode == value.time_display_mode && display_options.timecodes == value.timecodes &&
			display_options.ignore_whitespace == value.ignore_whitespace && display_options.ignore_punctuation == value.ignore_punctuation &&
			display_options.show_decimal_cps == value.show_decimal_cps && display_options.override_mode == value.override_mode && display_options.override_replacement == value.override_replacement)
			return false;
		if (display_options.time_display_mode != value.time_display_mode || display_options.timecodes != value.timecodes || display_options.show_decimal_cps != value.show_decimal_cps)
			metrics_dirty = true;
		display_options = value;
		return true;
	}
	presentation::SubtitleGridRow const& GetRow(int index) { return Row(index); }
	double Cps(int index) { return document.CalculateGridCps(document.DisplayToSourceRow(index), display_options); }
	int CachedRows() const { return static_cast<int>(cache.rows.size()); }
	bool RowCountChanged() const { return notified_rows != document.DisplayRowCount(); }
	void RefreshDocument() {
		cache = {};
		auto previous_rows = notified_rows;
		notified_rows = document.DisplayRowCount();
		InvokeOnItemModified(0, previous_rows, notified_rows, true);
	}

	vint Count() override { return document.DisplayRowCount(); }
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
	vl::WString Cell(vint index, vint column) {
		auto const logical = LogicalColumn(column);
		if (logical == static_cast<std::size_t>(grid::SubtitleGridColumn::Layer))
			return vl::itow(Row(index).layer);
		if (logical == static_cast<std::size_t>(grid::SubtitleGridColumn::Cps))
			return ToGac(presentation::FormatSubtitleGridCps(Cps(static_cast<int>(index)), display_options.show_decimal_cps));
		return ToGac(presentation::FormatSubtitleGridCell(Row(index), ColumnIds[logical], display_options));
	}
	vl::WString GetText(vint index) override { return Cell(index, 0); }
	vl::WString GetSubItem(vint index, vint column) override { return Cell(index, column + 1); }
	vint GetDataColumnCount() override { return static_cast<vint>(displayed.size() - 1); }
	vint GetDataColumn(vint index) override { return index + 1; }
	vint GetColumnCount() override { return static_cast<vint>(displayed.size()); }
	vl::WString GetColumnText(vint index) override { return Tr(ColumnTitles.at(LogicalColumn(index))); }
	bool AttachCallback(list::IColumnItemViewCallback *value) override {
		if (column_callbacks.Contains(value))
			return false;
		column_callbacks.Add(value);
		return true;
	}
	bool DetachCallback(list::IColumnItemViewCallback *value) override { return column_callbacks.Remove(value); }
	vint GetColumnSize(vint index) override { return column_widths.at(LogicalColumn(index)); }
	void SetColumnSize(vint index, vint value) override {
		auto column = LogicalColumn(index);
		auto const gutter = index == 0 ? gutter_width : 0;
		auto width = static_cast<int>(std::max<vint>(32 + gutter, value));
		if (!publishing_columns && is_resizing && is_resizing()) {
			manual.at(column) = true;
			manual_widths.at(column) = width - gutter;
		}
		else
			native_minimums.at(column) = std::max(native_minimums.at(column), width);
		if (column_widths.at(column) == width && value == width)
			return;
		column_widths.at(column) = width;
		allocated_viewport = -1;
		PublishColumns();
	}
	GuiMenu *GetDropdownPopup(vint) override { return nullptr; }
	ColumnSortingState GetSortingState(vint) override { return ColumnSortingState::NotSorted; }
};

class SubtitleGrid::Style final : public list::DetailListViewItemTemplate {
	SubtitleGrid& grid;
	std::vector<vl::Ptr<elements::GuiSolidBackgroundElement>> separators;
	std::vector<GuiBoundsComposition *> separator_nodes;
	vl::Ptr<elements::GuiSolidBackgroundElement> cps_background;
	GuiCellComposition *cps_cell = nullptr;
	elements::GuiSolidLabelElement *cps_text = nullptr;
	std::uint64_t visibility_generation = 0;
	GuiTableComposition *main_table = nullptr;
	generated::SubtitleGridFoldGutter *gutter = nullptr;

	protected:
	void OnInitialize() override {
		list::DetailListViewItemTemplate::OnInitialize();
		auto *main_cell = textTable->GetSitedCell(0, 0);
		main_table = dynamic_cast<GuiTableComposition *>(main_cell->Children()[0]);
		if (!main_table)
			throw vl::Error(L"SubtitleGrid requires the detail template's main column table.");
		auto *text_bounds = dynamic_cast<GuiBoundsComposition *>(main_table->GetSitedCell(0, 1)->Children()[0]);
		if (!text_bounds)
			throw vl::Error(L"SubtitleGrid requires the detail template's main text bounds.");
		auto *image_cell = main_table->GetSitedCell(1, 0);
		image_cell->SetPreferredMinSize(Size(0, image_cell->GetPreferredMinSize().y));
		image_cell->SetSite(0, 0, 3, 1);
		gutter = new generated::SubtitleGridFoldGutter;
		gutter->SetAlignmentToParent(Margin(0, 0, 0, 0));
		auto const& colors = DarkGridColors();
		gutter->SetForegroundColor(Color(colors[0].r, colors[0].g, colors[0].b));
		gutter->SetLineColor(Color(colors[11].r, colors[11].g, colors[11].b));
		image_cell->AddChild(gutter);
		gutter->GetEventReceiver()->mouseDown.AttachLambda([this](auto *, auto& args) {
			if (args.button != NativeMouseButton::Left || !grid.GetVisuallyEnabled() || !gutter->GetFoldStart())
				return;
			grid.FocusOnMouseDown(nullptr, args);
			grid.ToggleFold(static_cast<int>(GetIndex()));
			args.handled = true;
		});
		gutter->GetEventReceiver()->mouseDoubleClick.AttachLambda([](auto *, auto& args) {
			if (args.button == NativeMouseButton::Left)
				args.handled = true;
		});
		main_table->SetColumnOption(0, GuiCellOption::AbsoluteOption(0));
		main_table->SetCellPadding(0);
		text_bounds->SetAlignmentToParent(Margin(8, 0, 8, 0));
	}

	void OnRefresh() override {
		if (visibility_generation != grid.provider->VisibilityGeneration()) {
			for (auto *node : separator_nodes)
				SafeDeleteComposition(node);
			separator_nodes.clear();
			separators.clear();
			if (cps_cell)
				cps_cell->SetOwnedElement(nullptr);
			// The detail template can reuse this label for another logical column.
			if (cps_text)
				cps_text->SetHorizontalAlignment(Alignment::Left);
			cps_cell = nullptr;
			cps_text = nullptr;
			cps_background = nullptr;
			visibility_generation = grid.provider->VisibilityGeneration();
		}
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
				separator_nodes.push_back(line);
				separators.push_back(element);
			}
			auto const cps_column = grid.provider->DisplayedColumn(grid::SubtitleGridColumn::Cps);
			if (cps_column >= 0) {
				cps_background = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
				cps_background->SetColor(Color(0, 0, 0, 0));
				cps_cell = textTable->GetSitedCell(0, cps_column);
				cps_cell->SetOwnedElement(cps_background);
				cps_text = cps_column == 0 ? text : subItemTexts[cps_column - 1];
				cps_text->SetHorizontalAlignment(Alignment::Center);
			}
		}
	}

	public:
	explicit Style(SubtitleGrid& grid) : grid(grid) {}
	void ApplyFold(SubtitleGridDisplayRow const& row, int width) {
		main_table->SetColumnOption(0, GuiCellOption::AbsoluteOption(width));
		gutter->SetVisible(width != 0);
		gutter->SetFoldStart(row.is_fold_start);
		gutter->SetFoldEnd(row.is_fold_end);
		gutter->SetCollapsed(row.is_collapsed);
		gutter->SetHiddenCount(row.hidden_count);
	}
	Rect FoldBounds() {
		return gutter->GetVisible() && gutter->GetFoldStart() ? gutter->GetGlobalBounds() : Rect();
	}
	void ApplyColors(Color foreground, Color lines, presentation::SubtitleGridCpsColors const& cps) {
		gutter->SetForegroundColor(foreground);
		gutter->SetLineColor(lines);
		text->SetColor(foreground);
		for (auto *label : subItemTexts)
			label->SetColor(foreground);
		for (auto const& line : separators)
			line->SetColor(lines);
		if (cps_background) {
			cps_background->SetColor(cps.highlighted ? Color(cps.background.r, cps.background.g, cps.background.b) : Color(0, 0, 0, 0));
			cps_text->SetColor(Color(cps.text.r, cps.text.g, cps.text.b));
		}
	}
};

SubtitleGrid::SubtitleGrid(SubtitleDocument& document, std::function<void()> selection_changed)
	: SubtitleGrid(document, new Provider(document), std::move(selection_changed)) {}

SubtitleGrid::SubtitleGrid(SubtitleDocument& document, Provider *provider, std::function<void()> selection_changed)
	: GuiVirtualListView(theme::ThemeName::ListView, provider), document(document), provider(provider), selection_changed(std::move(selection_changed)),
	  row_style_settings(ReadRowStyleSettings()) {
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
		auto const& colors = DarkGridColors();
		background->SetRowColor(Color(colors[1].r, colors[1].g, colors[1].b));
		background->SetLeftColumnColor(Color(colors[9].r, colors[9].g, colors[9].b));
		background->SetBorderColor(Color(colors[11].r, colors[11].g, colors[11].b));
		background->InstallTheme(theme_background);
		return background;
	});
	if (row_style_settings.palette)
		TypedControlTemplateObject(true)->SetColumnHeaderTemplate([this](auto const&) {
			auto *header = new generated::SubtitleGridHeader;
			auto const& colors = *row_style_settings.palette;
			header->SetBackgroundColor(ToGacRgb(colors[8]));
			header->SetForegroundColor(ToGacRgb(colors[0]));
			header->SetLineColor(ToGacRgb(colors[11]));
			header->GetEventReceiver()->mouseUp.AttachMethod(this, &SubtitleGrid::ShowHeaderMenu);
			return header;
		});
	auto arranger = vl::Ptr(new ColumnArranger);
	SetStyleAndArranger([this](auto const&) { return new Style(*this); }, arranger);
	provider->is_resizing = [arranger] { return arranger->IsResizing(); };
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
		UpdateColumnLayout(static_cast<int>(GetViewSize().x));
		for (auto *style : visibleStyles.Keys())
			OnStyleInstalled(style->GetIndex(), style, true);
		GetContainerComposition()->ForceCalculateSizeImmediately();
	};
	column_commit_connection = document.AddCommitDetailsListener([this](AssFileCommitDetails const& details) {
		this->provider->MetadataChanged(details);
		if (this->provider->RowCountChanged() || details.type == AssFile::COMMIT_NEW || (details.type & (AssFile::COMMIT_FOLD | AssFile::COMMIT_ORDER)))
			RefreshProjection(details.type != AssFile::COMMIT_NEW);
		RefreshFoldingColumn();
		UpdateColumnLayout(static_cast<int>(GetViewSize().x));
	});
	if (config::opt) {
		folding_column_connection = OPT_SUB("Subtitle/Grid/Show Folding Column", [this] { RefreshFoldingColumn(); });
		column_visibility_connection = OPT_SUB("Subtitle/Grid/Column", [this] { RefreshColumnVisibility(); });
	}
	RefreshFoldingColumn();
	ApplyPalette();
}

SubtitleGrid::~SubtitleGrid() {
	column_commit_connection.Disconnect();
	folding_column_connection.Disconnect();
	column_visibility_connection.Disconnect();
	if (folding_menu)
		folding_menu->Hide();
	if (context_menu)
		context_menu->Hide();
	query_context_command = {};
	execute_context_command = {};
	provider->columns_changed = {};
	provider->is_resizing = {};
}

void SubtitleGrid::RefreshFoldingColumn() {
	auto const show = !config::opt || OPT_GET("Subtitle/Grid/Show Folding Column")->GetBool();
	if (folding_column)
		folding_column->SetSelected(show);
	if (!provider->SetGutterWidth(!document.FoldGroups().empty() && show ? 20 : 0))
		return;
	UpdateColumnLayout(static_cast<int>(GetViewSize().x));
	for (auto *style : visibleStyles.Keys())
		ApplyRowStyle(static_cast<int>(style->GetIndex()), style);
	GetContainerComposition()->ForceCalculateSizeImmediately();
}

void SubtitleGrid::RefreshColumnVisibility() {
	auto const visible = grid::NormalizeSubtitleGridColumnVisibility(OPT_GET("Subtitle/Grid/Column")->GetListBool());
	if (!provider->SetVisibility(visible))
		return;
	auto const position = GetViewPosition();
	updating_columns = true;
	auto reset = agi::make_scope_exit([this] { updating_columns = false; });
	provider->RebuildColumns();
	ReloadVisibleStyles();
	updating_columns = false;
	reset.release();
	UpdateColumnLayout(static_cast<int>(GetViewSize().x));
	GetContainerComposition()->ForceCalculateSizeImmediately();
	SetViewPosition(position);
}

void SubtitleGrid::ShowHeaderMenu(GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
	if (args.button != NativeMouseButton::Right || !GetVisuallyEnabled() || !config::opt)
		return;
	if (!folding_menu) {
		auto layout = std::make_unique<generated::SubtitleGridFoldingMenu>();
		layout->SetMarkerColor(DarkPalette().menu_marker_foreground);
		folding_menu = layout->GetMenu();
		auto *item = layout->GetItem();
		item->SetText(Tr("Folding column"));
		auto *help = new GuiLabel(theme::ThemeName::Label);
		help->SetText(Tr("Show folding controls when the subtitle file contains fold groups"));
		item->SetTooltipControl(help);
		folding_menu_owner = std::move(layout);
		folding_column = item;
		for (std::size_t i = 0; i < visibility_items.size(); ++i) {
			auto *column = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			column->SetAutoSelection(false);
			column->SetEnabled(i != static_cast<std::size_t>(grid::SubtitleGridColumn::Text));
			column->BeforeClicked.AttachLambda([this, i](auto *, auto&) {
				TryDelayExecuteIfNotDeleted([this, i] {
					folding_menu->Hide();
					auto visible = grid::NormalizeSubtitleGridColumnVisibility(OPT_GET("Subtitle/Grid/Column")->GetListBool());
					visible[i] = !visible[i];
					OPT_SET("Subtitle/Grid/Column")->SetListBool(std::vector<bool>(visible.begin(), visible.end()));
				});
			});
			folding_menu->GetToolstripItems().Add(column);
			visibility_items[i] = column;
		}
		item->Clicked.AttachLambda([this](auto *, auto&) {
			auto const show = !OPT_GET("Subtitle/Grid/Show Folding Column")->GetBool();
			TryDelayExecuteIfNotDeleted([this, show] {
				folding_menu->Hide();
				OPT_SET("Subtitle/Grid/Show Folding Column")->SetBool(show);
			});
		});
	}
	folding_column->SetSelected(OPT_GET("Subtitle/Grid/Show Folding Column")->GetBool());
	auto const visible = grid::NormalizeSubtitleGridColumnVisibility(OPT_GET("Subtitle/Grid/Column")->GetListBool());
	for (std::size_t i = 0; i < visible.size(); ++i) {
		visibility_items[i]->SetText((visible[i] ? vl::WString(L"✓  ") : vl::WString(L"    ")) + Tr(ColumnTitles[i]));
		visibility_items[i]->SetSelected(visible[i]);
	}
	auto *root = folding_menu->GetMainComposition();
	root->ForceCalculateSizeImmediately();
	folding_menu->SetClientSize(root->GetCachedMinSize());
	auto *anchor = sender->GetRelatedControl();
	auto offset = sender->GetGlobalBounds().LeftTop() - anchor->GetBoundsComposition()->GetGlobalBounds().LeftTop();
	folding_menu->ShowPopup(anchor, Point(args.x + offset.x, args.y + offset.y));
	args.handled = true;
}

void SubtitleGrid::SetContextCommandCallbacks(std::function<std::optional<ContextCommand>(std::string_view)> query,
	std::function<void(std::string const&)> execute) {
	++context_generation;
	if (context_menu)
		context_menu->Hide();
	query_context_command = std::move(query);
	execute_context_command = std::move(execute);
}

bool SubtitleGrid::IsContextTargetCurrent(ContextTarget const& target) {
	if (!GetVisuallyEnabled() || !query_context_command || !execute_context_command ||
		target.generation != context_generation || target.source != document.ReadOnlyFile() ||
		target.revision != document.Revision())
		return false;
	auto const *line = document.SpellCheckLine(target.source_row);
	if (!line || line->Id != target.line_id)
		return false;
	auto const *active = document.SpellCheckLine(document.ActiveRow());
	if ((active ? active->Id : -1) != target.active_id || document.SelectedRows().size() != target.selected_ids.size())
		return false;
	for (std::size_t i = 0; i < target.selected_ids.size(); ++i) {
		auto const *selected = document.SpellCheckLine(document.SelectedRows()[i]);
		if (!selected || selected->Id != target.selected_ids[i])
			return false;
	}
	return true;
}

bool SubtitleGrid::ShowContextMenu(int source_row, Point anchor) {
	if (!GetVisuallyEnabled() || !query_context_command || !execute_context_command || (context_menu && context_menu->GetOpening()))
		return false;
	auto const *line = document.SpellCheckLine(source_row);
	if (!line)
		return false;
	ContextTarget target{.source = document.ReadOnlyFile(), .revision = document.Revision(), .generation = ++context_generation,
		.source_row = source_row, .line_id = line->Id};
	if (auto const *active = document.SpellCheckLine(document.ActiveRow()))
		target.active_id = active->Id;
	for (auto row : document.SelectedRows()) {
		auto const *selected = document.SpellCheckLine(row);
		if (!selected)
			return false;
		target.selected_ids.push_back(selected->Id);
	}

	auto snapshot = std::make_shared<ContextTarget>(std::move(target));
	context_items.clear();
	context_menu = std::make_unique<GuiToolstripMenu>(theme::ThemeName::Menu, this);
	auto add_item = [&](GuiToolstripMenu& menu, char const *id, ContextCommand const& descriptor) {
		auto item = std::make_unique<GuiToolstripButton>(theme::ThemeName::MenuItemButton);
		item->BeforeClicked.AttachLambda([this, snapshot, name = std::string(id)](auto *, auto&) {
			if (!context_menu || !context_menu->GetOpening() || !IsContextTargetCurrent(*snapshot))
				return;
			TryDelayExecuteIfNotDeleted([this, snapshot, name] {
				if (!IsContextTargetCurrent(*snapshot))
					return;
				auto descriptor = query_context_command(name);
				if (descriptor && descriptor->enabled && IsContextTargetCurrent(*snapshot))
					execute_context_command(name);
			});
		});
		item->SetText(descriptor.label);
		item->SetAlt(L"");
		item->SetAutoSelection(false);
		item->SetEnabled(descriptor.enabled);
		item->SetSelected(descriptor.checked);
		auto *button = item.get();
		menu.GetToolstripItems().Add(button);
		item.release();
		context_items.emplace(id, button);
		return true;
	};
	auto add_group = [&](std::initializer_list<char const *> ids, bool separate = true) {
		bool has_item = false;
		for (auto id : ids) {
			auto descriptor = query_context_command(id);
			if (!descriptor)
				continue;
			if (!has_item && separate && context_menu->GetToolstripItems().Count())
				context_menu->GetToolstripItems().Add(new GuiControl(theme::ThemeName::MenuSplitter));
			has_item |= add_item(*context_menu, id, *descriptor);
		}
	};
	add_group({"subtitle/insert/before", "subtitle/insert/after", "subtitle/insert/before/videotime", "subtitle/insert/after/videotime"});
	add_group({"edit/line/duplicate", "edit/line/split/before", "edit/line/split/after", "edit/line/split/by_whitespace"});
	constexpr std::array fold_ids{"grid/fold/create", "grid/fold/toggle", "grid/fold/expand", "grid/fold/collapse", "grid/fold/clear", "grid/fold/expand/all", "grid/fold/collapse/all", "grid/fold/clear/all"};
	std::array<std::optional<ContextCommand>, fold_ids.size()> fold_commands;
	for (std::size_t i = 0; i < fold_ids.size(); ++i)
		fold_commands[i] = query_context_command(fold_ids[i]);
	bool const has_fold = std::ranges::any_of(fold_commands, [](auto const& command) { return command.has_value(); });
	if (has_fold) {
		if (context_menu->GetToolstripItems().Count())
			context_menu->GetToolstripItems().Add(new GuiControl(theme::ThemeName::MenuSplitter));
		auto *fold = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		fold->SetText(Tr("Fold Groups"));
		fold->CreateToolstripSubMenu({});
		context_menu->GetToolstripItems().Add(fold);
		auto *submenu = fold->GetToolstripSubMenu();
		bool added_second_group = false;
		for (std::size_t i = 0; i < fold_ids.size(); ++i) {
			if (!fold_commands[i])
				continue;
			if (i >= 5 && !added_second_group) {
				if (submenu->GetToolstripItems().Count())
					submenu->GetToolstripItems().Add(new GuiControl(theme::ThemeName::MenuSplitter));
				added_second_group = true;
			}
			add_item(*submenu, fold_ids[i], *fold_commands[i]);
		}
	}
	add_group({"grid/swap", "edit/line/join/concatenate", "edit/line/join/with_line_breaks", "edit/line/join/keep_first", "edit/line/join/as_karaoke"}, !has_fold);
	add_group({"time/continuous/start", "time/continuous/end", "edit/line/recombine"});
	add_group({"audio/save/clip"});
	add_group({"edit/line/cut", "edit/line/copy", "edit/line/paste", "edit/line/paste/over"});
	add_group({"edit/line/delete"});
	if (!context_menu->GetToolstripItems().Count())
		return false;
	auto *root = context_menu->GetMainComposition();
	root->ForceCalculateSizeImmediately();
	context_menu->SetClientSize(root->GetCachedMinSize());
	context_menu->ShowPopup(this, anchor);
	return true;
}

void SubtitleGrid::ToggleFold(int display_row) {
	auto const row = document.DisplayRow(display_row);
	if (!row.is_fold_start)
		return;
	auto const revision = document.Revision();
	auto const source = row.source_row;
	auto const line_id = row.dialogue->Id;
	TryDelayExecuteIfNotDeleted([this, revision, source, line_id] {
		if (revision != document.Revision())
			return;
		auto const *line = document.SpellCheckLine(source);
		if (!line || line->Id != line_id)
			return;
		if (fold_toggle_handler) {
			fold_toggle_handler(source);
			return;
		}
		if (document.ApplyFold(SubtitleFoldAction::Toggle, source))
			RefreshRows();
	});
}

void SubtitleGrid::UpdateColumnLayout(int viewport_width) {
	++column_layout_attempts;
	if (updating_columns)
		return;
	auto *arranger = dynamic_cast<ColumnArranger *>(GetArranger());
	if (!arranger)
		return;
	updating_columns = true;
	auto reset = agi::make_scope_exit([this] { updating_columns = false; });
	grid::SubtitleGridWidths padding;
	padding.fill(16);
	auto const& headers = arranger->GetColumnButtons();
	for (vint i = 0; i < headers.Count(); ++i)
		padding.at(provider->LogicalColumn(i)) = std::max(16, static_cast<int>(headers[i]->GetControlTemplateObject()->GetCachedMinSize().x));
	provider->UpdateColumns(GetDisplayFont(), GetBoundsComposition()->GetRenderTarget(), std::max(0, viewport_width - static_cast<int>(arranger->splitterWidth)), padding);
}

void SubtitleGrid::UpdateDisplayFont() {
	auto previous = GetDisplayFont();
	GuiVirtualListView::UpdateDisplayFont();
	if (previous != GetDisplayFont()) {
		provider->InvalidateMeasurements();
		UpdateColumnLayout(static_cast<int>(GetViewSize().x));
	}
}

void SubtitleGrid::OnRenderTargetChanged(elements::IGuiGraphicsRenderTarget *target) {
	provider->InvalidateMeasurements();
	GuiVirtualListView::OnRenderTargetChanged(target);
	if (target)
		UpdateColumnLayout(static_cast<int>(GetViewSize().x));
}

SubtitleGrid::RowStyleSettings SubtitleGrid::ReadRowStyleSettings() {
	RowStyleSettings settings;
	settings.frame_tint = DarkPalette().grid_unconfigured_highlight;
	if (!config::opt)
		return settings;

	auto const& keys = GridColorKeys();
	auto& colors = settings.palette.emplace();
	for (std::size_t index = 0; index < keys.size(); ++index)
		colors[index] = OPT_GET(keys[index])->GetColor();
	auto const& highlight = colors[5];
	settings.frame_tint = Color(highlight.r, highlight.g, highlight.b, GridInframeOpacity);
	settings.highlight_in_frame = OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool();
	settings.cps_warning_threshold = static_cast<int>(OPT_GET("Subtitle/Character Counter/CPS Warning Threshold")->GetInt());
	settings.cps_error_threshold = static_cast<int>(OPT_GET("Subtitle/Character Counter/CPS Error Threshold")->GetInt());
	return settings;
}

void SubtitleGrid::ApplyRowStyle(int row, ItemStyle *style) {
	++row_style_refreshes;
	auto const source_row = document.DisplayToSourceRow(row);
	auto const& selected = document.SelectedRows();
	style->SetSelected(std::ranges::binary_search(selected, source_row));
	auto display_font = GetDisplayFont();
	auto const& item = provider->GetRow(row);
	static_cast<Style *>(style)->ApplyFold(document.DisplayRow(row), provider->GutterWidth());
	auto *button = dynamic_cast<GuiSelectableButton *>(style->GetRelatedControl());
	auto *background = button ? dynamic_cast<generated::SubtitleGridRowBackground *>(button->GetControlTemplateObject()) : nullptr;
	if (!background)
		throw vl::Error(L"SubtitleGrid row background template is not installed.");
	background->SetComment(item.comment);
	auto const& settings = row_style_settings;
	auto const tint = settings.frame_tint;
	background->SetPaletteEnabled(settings.palette.has_value());
	background->SetHighlightColor(tint);
	background->SetVisibleAtCurrentFrame(settings.highlight_in_frame && frame_visible && frame_visible(item.start_ms, item.end_ms));
	if (settings.palette) {
		auto const& colors = *settings.palette;
		bool const selected_row = style->GetSelected();
		auto row_color = colors[selected_row ? (item.comment ? 7 : 3) : (item.comment ? 6 : 1)];
		auto const foreground = colors[item.state.collides_with_active ? 4 : (selected_row ? 2 : 0)];
		auto const left_color = colors[9];
		background->SetLeftColumnColor(ToGacRgb(left_color));
		background->SetLeftColumnWidth(provider->GetColumnSize(0));
		background->SetBorderColor(ToGacRgb(colors[source_row == document.ActiveRow() ? 10 : 11]));
		if (background->GetVisibleAtCurrentFrame() && !selected_row && !item.comment) {
			auto blend = [alpha = tint.a](unsigned char bg, unsigned char fg) {
				return static_cast<unsigned char>((bg * (255 - alpha) + fg * alpha) / 255);
			};
			row_color = agi::Color(blend(row_color.r, tint.r), blend(row_color.g, tint.g), blend(row_color.b, tint.b));
		}
		background->SetRowColor(ToGacRgb(row_color));
		auto const cps_row_color = provider->DisplayedColumn(grid::SubtitleGridColumn::Cps) == 0 ? left_color : row_color;
		auto cps = presentation::ResolveSubtitleGridCpsColors(
			provider->Cps(row), settings.cps_warning_threshold, settings.cps_error_threshold, colors[12], cps_row_color, foreground);
		if (cps.highlighted) {
			auto linear = [](unsigned char channel) {
				double const value = channel / 255.0;
				return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
			};
			double const luminance = 0.2126 * linear(cps.background.r) + 0.7152 * linear(cps.background.g) + 0.0722 * linear(cps.background.b);
			cps.text = (luminance + 0.05) / 0.05 >= 1.05 / (luminance + 0.05) ? agi::Color(0, 0, 0) : agi::Color(255, 255, 255);
		}
		static_cast<Style *>(style)->ApplyColors(ToGacRgb(foreground), ToGacRgb(colors[11]), cps);
	}
	display_font.bold = source_row == document.ActiveRow();
	style->SetFont(display_font);
}

void SubtitleGrid::SetFrameVisibilityQuery(std::function<bool(int, int)> query) {
	frame_visible = std::move(query);
	RefreshFrameHighlight();
}

void SubtitleGrid::SetFoldToggleHandler(std::function<bool(int)> handler) {
	fold_toggle_handler = std::move(handler);
}

void SubtitleGrid::ApplyPalette() {
	if (!row_style_settings.palette)
		return;

	auto const& colors = *row_style_settings.palette;
	auto background = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
	background->SetColor(ToGacRgb(colors[1]));
	GetContainerComposition()->SetOwnedElement(background);
	auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(GetArranger());
	for (auto *button : arranger->GetColumnButtons()) {
		auto *header = static_cast<generated::SubtitleGridHeader *>(button->GetControlTemplateObject());
		header->SetBackgroundColor(ToGacRgb(colors[8]));
		header->SetForegroundColor(ToGacRgb(colors[0]));
		header->SetLineColor(ToGacRgb(colors[11]));
	}
}

void SubtitleGrid::RefreshStyleOptions() {
	auto const settings = ReadRowStyleSettings();
	bool const palette_changed = settings.palette != row_style_settings.palette;
	row_style_settings = settings;
	if (palette_changed)
		ApplyPalette();
	RefreshFrameHighlight();
}

void SubtitleGrid::RefreshFrameHighlight() {
	auto const row_count = document.DisplayRowCount();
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
	UpdateColumnLayout(static_cast<int>(bounds.Width()));
	line_height = RealizedLineHeight();
	auto layout = grid::CalculateGridLayout({.client_width = static_cast<int>(bounds.Width()),
											 .client_height = static_cast<int>(bounds.Height()),
											 .line_height = line_height,
											 .row_count = document.DisplayRowCount()});
	provider->SetWindowSize(layout.rows_per_screen + 4);
	GuiVirtualListView::UpdateView(bounds);
	// The native arranger replaces visible styles immediately, but only sets
	// their expected bounds. GacUI 1.4.1.2 draws cached bounds before its next
	// layout pass; commit this subtree now so wheel input cannot expose a frame
	// with removed old rows and not-yet-positioned new rows.
	GetContainerComposition()->ForceCalculateSizeImmediately();
	auto const first = FirstVisibleRow();
	auto const *line = document.SpellCheckLine(first);
	viewport_anchor_line_id = line ? line->Id : -1;
}

void SubtitleGrid::RefreshSelection() {
	for (auto style : visibleStyles.Keys())
		ApplyRowStyle(static_cast<int>(style->GetIndex()), style);
}

void SubtitleGrid::RefreshDocument() {
	++context_generation;
	if (context_menu)
		context_menu->Hide();
	++restore_generation;
	RefreshProjection(false);
	RefreshSelection();
	if (selection_changed)
		selection_changed();
}

int SubtitleGrid::FirstVisibleRow() {
	auto const display = static_cast<int>(std::clamp(GetViewPosition().y / std::max(1, RealizedLineHeight()), static_cast<vl::vint>(0), static_cast<vl::vint>(std::max(0, document.DisplayRowCount() - 1))));
	return document.DisplayToSourceRow(display);
}

int SubtitleGrid::DisplayAnchor(int source_row) const {
	auto display = document.SourceToDisplayRow(source_row);
	if (display < 0) {
		for (auto const& group : document.FoldGroups()) {
			if (source_row >= group.start && source_row <= group.end) {
				display = document.SourceToDisplayRow(group.start);
				break;
			}
		}
	}
	return std::max(0, display);
}

void SubtitleGrid::RefreshProjection(bool preserve_anchor) {
	auto const anchor_id = preserve_anchor ? viewport_anchor_line_id : -1;
	auto const position = GetViewPosition();
	auto const within_row = position.y % std::max(1, RealizedLineHeight());
	provider->RefreshDocument();
	if (!preserve_anchor)
		SetViewPosition(Point(0, 0));
	else if (anchor_id >= 0) {
		for (int source = 0; source < document.RowCount(); ++source) {
			if (document.SpellCheckLine(source)->Id != anchor_id)
				continue;
			SetViewPosition(Point(position.x, static_cast<vint>(DisplayAnchor(source)) * std::max(1, RealizedLineHeight()) + within_row));
			break;
		}
	}
}

void SubtitleGrid::RestoreFirstVisibleRow(int row) {
	auto const generation = ++restore_generation;
	GetContainerComposition()->ForceCalculateSizeImmediately();
	CalculateView();
	TryDelayExecuteIfNotDeleted([this, generation, row] {
		if (generation != restore_generation)
			return;
		auto const target_row = DisplayAnchor(std::clamp(row, 0, std::max(0, document.RowCount() - 1)));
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
	if (timecodes_changed)
		provider->TimecodesChanged();
	UpdateColumnLayout(static_cast<int>(GetViewSize().x));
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
		RefreshProjection(true);
		RefreshSelection();
	}
	else {
		// Same-count edits preserve native rows and the current viewport.
		for (auto *style : visibleStyles.Keys())
			OnStyleInstalled(style->GetIndex(), style, true);
	}
	if (ensure_active_visible && document.ActiveRow() >= 0)
		EnsureItemVisible(document.SourceToDisplayRow(document.ActiveRow()));
	GetContainerComposition()->ForceCalculateSizeImmediately();
	if (selection_changed)
		selection_changed();
}

void SubtitleGrid::FocusOnMouseDown(GuiGraphicsComposition *, GuiMouseEventArgs&) {
	if (GetVisuallyEnabled() && (!config::opt || OPT_GET("Subtitle/Grid/Focus Allow")->GetBool()))
		SetFocused();
}

void SubtitleGrid::OnMouse(GuiGraphicsComposition *, GuiItemMouseEventArgs& args) {
	if (!GetVisuallyEnabled() || args.handled)
		return;
	if (args.button == NativeMouseButton::Right) {
		auto *style = GetArranger()->GetVisibleStyle(args.itemIndex);
		if (!style)
			return;
		FocusOnMouseDown(nullptr, args);
		auto const bounds = style->GetGlobalBounds();
		auto const viewport = GetContainerComposition()->GetGlobalBounds();
		auto const origin = GetBoundsComposition()->GetGlobalBounds().LeftTop();
		auto const anchor = Point(std::max(bounds.x1, viewport.x1) - origin.x, std::min(bounds.y2, viewport.y2) - origin.y);
		args.handled = ShowContextMenu(document.DisplayToSourceRow(static_cast<int>(args.itemIndex)), anchor);
		return;
	}
	auto plan = document.SelectMouse(document.DisplayToSourceRow(static_cast<int>(args.itemIndex)), {.shift = args.shift, .ctrl = args.ctrl, .alt = args.alt});
	if (!plan.handled)
		return;
	FocusOnMouseDown(nullptr, args);
	RefreshSelection();
	if (plan.make_active_visible)
		EnsureItemVisible(document.SourceToDisplayRow(document.ActiveRow()));
	if (selection_changed)
		selection_changed();
	args.handled = true;
}

void SubtitleGrid::OnKey(GuiGraphicsComposition *, GuiKeyEventArgs& args) {
	if (!GetVisuallyEnabled() || args.osSuper || document.DisplayRowCount() == 0)
		return;
	if (!args.ctrl && !args.alt && ((args.code == VKEY::KEY_APPS && !args.shift) || (args.code == VKEY::KEY_F10 && args.shift))) {
		auto const source = document.ActiveRow();
		if (!document.SpellCheckLine(source))
			return;
		auto const display = DisplayAnchor(source);
		EnsureItemVisible(display);
		auto *style = GetArranger()->GetVisibleStyle(display);
		if (!style)
			return;
		auto const bounds = style->GetGlobalBounds();
		auto const viewport = GetContainerComposition()->GetGlobalBounds();
		auto const origin = GetBoundsComposition()->GetGlobalBounds().LeftTop();
		auto const anchor = Point(std::max(bounds.x1, viewport.x1) - origin.x, std::min(bounds.y2, viewport.y2) - origin.y);
		args.handled = ShowContextMenu(source, anchor);
		return;
	}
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
	auto target = GetArranger()->FindItemByVirtualKeyDirection(document.SourceToDisplayRow(document.ActiveRow()), direction);
	auto plan = document.SelectKeyboard(document.DisplayToSourceRow(static_cast<int>(target)), {.shift = args.shift, .ctrl = args.ctrl, .alt = args.alt});
	if (!plan.handled)
		return;
	RefreshSelection();
	EnsureItemVisible(document.SourceToDisplayRow(document.ActiveRow()));
	if (selection_changed)
		selection_changed();
	args.handled = true;
}

SubtitleGridSnapshot SubtitleGrid::DebugSnapshot() {
	SubtitleGridSnapshot result;
	provider->SnapshotColumns(result);
	result.column_layout_attempts = column_layout_attempts;
	result.row_style_refreshes = row_style_refreshes;
	result.revision = document.Revision();
	result.total_rows = document.DisplayRowCount();
	result.total_source_rows = document.RowCount();
	result.cached_rows = provider->CachedRows();
	result.realized_rows = static_cast<int>(visibleStyles.Count());
	result.active_row = document.ActiveRow();
	result.selected_rows = document.SelectedRows();
	auto viewport = GetContainerComposition()->GetGlobalBounds();
	for (auto style : visibleStyles.Keys()) {
		auto bounds = style->GetGlobalBounds();
		auto const index = static_cast<int>(style->GetIndex());
		if (index >= 0 && index < result.total_rows && bounds.y1 < viewport.y2 && bounds.y2 > viewport.y1)
			result.visible_display_row_indices.push_back(index);
	}
	std::ranges::sort(result.visible_display_row_indices);
	for (auto index : result.visible_display_row_indices) {
		auto const source = document.DisplayToSourceRow(index);
		result.visible_row_indices.push_back(source);
		result.visible_line_ids.push_back(document.QueryRows(index, 1).rows.front().line_id);
		if (GetArranger()->GetVisibleStyle(index)->GetSelected())
			result.visible_selected_rows.push_back(source);
	}
	result.visible_rows = static_cast<int>(result.visible_row_indices.size());
	if (!result.visible_row_indices.empty())
		result.first_visible_row = result.visible_row_indices.front();
	return result;
}

GuiToolstripButton *SubtitleGrid::DebugContextCommand(std::string_view name) const {
	auto const found = context_items.find(std::string(name));
	return found == context_items.end() ? nullptr : found->second;
}

Rect SubtitleGrid::DebugFoldBounds(int display_row) {
	auto *style = GetArranger()->GetVisibleStyle(display_row);
	return style ? static_cast<Style *>(style)->FoldBounds() : Rect();
}
}
