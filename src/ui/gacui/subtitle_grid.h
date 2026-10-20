#pragma once

#include "presentation/presentation_contract.h"
#include "presentation/subtitle_grid_display.h"

#include <GacUI.h>
#include <libaegisub/signal.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace aegisub::gacui {

class SubtitleDocument;

struct SubtitleGridSnapshot {
	presentation::Revision revision = 0;
	int total_rows = 0;
	int total_source_rows = 0;
	int gutter_width = 0;
	int first_visible_row = -1;
	int visible_rows = 0;
	int cached_rows = 0;
	int realized_rows = 0;
	int active_row = -1;
	std::vector<int> visible_line_ids;
	std::vector<int> visible_row_indices;
	std::vector<int> visible_display_row_indices;
	std::vector<int> visible_selected_rows;
	std::vector<int> selected_rows;
	std::array<int, 8> column_widths{};
	std::array<int, 8> column_minimums{};
	std::array<bool, 8> manual_columns{};
	std::uint64_t metadata_scanned_rows = 0;
	std::uint64_t metadata_updated_rows = 0;
	std::uint64_t column_text_measurements = 0;
	std::uint64_t column_layout_publications = 0;
};

// GacUI owns only visible row compositions; SubtitleDocument owns selection.
class SubtitleGrid final : public vl::presentation::controls::GuiVirtualListView {
	class Provider;
	class Style;

	SubtitleDocument& document;
	Provider *provider;
	std::function<void()> selection_changed;
	std::function<bool(int)> fold_toggle_handler;
	std::function<bool(int, int)> frame_visible;
	int line_height = 24;
	int viewport_anchor_line_id = -1;
	std::uint64_t restore_generation = 0;
	agi::signal::Connection column_commit_connection;
	agi::signal::Connection folding_column_connection;
	std::unique_ptr<vl::presentation::controls::GuiCustomControl> folding_menu_owner;
	vl::presentation::controls::GuiToolstripMenu *folding_menu = nullptr;
	vl::presentation::controls::GuiToolstripButton *folding_column = nullptr;
	bool updating_columns = false;

	SubtitleGrid(SubtitleDocument& document, Provider *provider, std::function<void()> selection_changed);
	void OnStyleInstalled(vl::vint item_index, ItemStyle *style, bool refresh_properties_only) override;
	void UpdateView(vl::presentation::Rect bounds) override;
	void OnRenderTargetChanged(vl::presentation::elements::IGuiGraphicsRenderTarget *target) override;
	void UpdateDisplayFont() override;
	void UpdateColumnLayout(int viewport_width);
	void RefreshSelection();
	void RefreshProjection(bool preserve_anchor);
	int DisplayAnchor(int source_row) const;
	void RefreshFoldingColumn();
	void ToggleFold(int display_row);
	void ShowHeaderMenu(vl::presentation::compositions::GuiGraphicsComposition *, vl::presentation::compositions::GuiMouseEventArgs& args);
	void ApplyRowStyle(int row, ItemStyle *style);
	int RealizedLineHeight() const;
	void FocusOnMouseDown(vl::presentation::compositions::GuiGraphicsComposition *, vl::presentation::compositions::GuiMouseEventArgs& args);
	void OnMouse(vl::presentation::compositions::GuiGraphicsComposition *, vl::presentation::compositions::GuiItemMouseEventArgs& args);
	void OnKey(vl::presentation::compositions::GuiGraphicsComposition *, vl::presentation::compositions::GuiKeyEventArgs& args);

	// Prevent callers from accidentally creating a second selection model.
	using GuiVirtualListView::ClearSelection;
	using GuiVirtualListView::GetMultiSelect;
	using GuiVirtualListView::GetSelected;
	using GuiVirtualListView::GetSelectedItemIndex;
	using GuiVirtualListView::GetSelectedItems;
	using GuiVirtualListView::GetSelectedItemText;
	using GuiVirtualListView::SelectionChanged;
	using GuiVirtualListView::SelectItemsByClick;
	using GuiVirtualListView::SelectItemsByKey;
	using GuiVirtualListView::SetMultiSelect;
	using GuiVirtualListView::SetSelected;

	public:
	explicit SubtitleGrid(SubtitleDocument& document, std::function<void()> selection_changed = {});
	~SubtitleGrid() override;

	// Call after atomically replacing the document on the UI thread.
	void RefreshDocument();
	void RestoreFirstVisibleRow(int row);
	[[nodiscard]] int FirstVisibleRow();
	// Start and End follow the edit box's time display mode. Frame mode needs the
	// loaded timecodes; without them the shared formatter leaves the cells empty.
	void SetDisplayOptions(presentation::SubtitleGridDisplayOptions const& options, bool timecodes_changed = false);
	void ApplyDisplayFont(vl::presentation::FontProperties const& font);
	void SetFrameVisibilityQuery(std::function<bool(int, int)> query);
	void SetFoldToggleHandler(std::function<bool(int)> handler);
	void RefreshFrameHighlight();
	void RefreshPalette();
	// Notify structural row-count changes before refreshing native properties.
	// Same-count edits preserve native rows; neither path resets the viewport.
	void RefreshRows(bool ensure_active_visible = false);
	SubtitleGridSnapshot DebugSnapshot();
	[[nodiscard]] vl::presentation::Rect DebugFoldBounds(int display_row);
	[[nodiscard]] vl::presentation::controls::GuiToolstripMenu *DebugFoldingMenu() const { return folding_menu; }
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *DebugFoldingMenuButton() const { return folding_column; }
};

}
