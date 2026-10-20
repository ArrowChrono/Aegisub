#include "search_results_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include <libaegisub/format.h>
#include "AegisubSearchResults.h"
#include "ass_dialogue.h"
#include "text_offsets.h"
#include "theme_palette.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <dwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace vl::presentation::elements;
using Microsoft::WRL::ComPtr;
using vl::vint;
vl::WString Wide(std::string const& text) { return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
std::string const& Field(AssDialogue const& line, SearchReplaceSettings::Field field) {
	switch (field) {
		case SearchReplaceSettings::Field::TEXT: return line.Text.get();
		case SearchReplaceSettings::Field::STYLE: return line.Style.get();
		case SearchReplaceSettings::Field::ACTOR: return line.Actor.get();
		case SearchReplaceSettings::Field::EFFECT: return line.Effect.get();
	}
	throw agi::InternalError("Bad field for search results");
}
class ResultsWindow final : public generated::SearchResultsWindow {
	public:
	using generated::SearchResultsWindow::close;
	using generated::SearchResultsWindow::copy;
	using generated::SearchResultsWindow::listMount;
	using generated::SearchResultsWindow::status;
};
void Check(HRESULT result) {
	if (FAILED(result))
		throw std::runtime_error("Could not render search-result highlight");
}
}

class SearchResultsDialog::Provider final : public list::ItemProviderBase, public list::IListViewItemView, public list::IColumnItemView {
	SearchResultsDialog& owner;
	std::vector<vint> widths;
	vl::collections::List<list::IColumnItemViewCallback *> callbacks;

	public:
	using list::ItemProviderBase::AttachCallback;
	using list::ItemProviderBase::DetachCallback;
	explicit Provider(SearchResultsDialog& owner) : owner(owner), widths(owner.replace_report ? std::vector<vint>{50, 90, 100, 120, 120, 300, 300} : std::vector<vint>{50, 90, 100, 120, 300}) {}
	vint Count() override { return static_cast<vint>(owner.hits.size()); }
	vl::WString GetTextValue(vint i) override { return GetText(i); }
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
	vl::WString GetText(vint i) override { return vl::itow(owner.hits.at(i).live.row + 1); }
	vl::WString GetSubItem(vint i, vint column) override {
		auto const& hit = owner.hits.at(i);
		switch (column + 1) {
			case 1: return Wide(hit.live.start_time);
			case 2: return Wide(hit.live.style);
			case 3: return Wide(hit.Matched());
			case 4:
				if (owner.replace_report)
					return Wide(hit.replacement);
				break;
			case 5: break;
			case 6: return Wide(hit.replaced_line);
		}
		return Wide(hit.live.line_text ? *hit.live.line_text : std::string{});
	}
	vint GetDataColumnCount() override { return GetColumnCount() - 1; }
	vint GetDataColumn(vint i) override { return i + 1; }
	vint GetColumnCount() override { return static_cast<vint>(widths.size()); }
	vl::WString GetColumnText(vint i) override {
		std::array titles{Tr("Line number"), Tr("Start"), Tr("Style"), Tr("Match"), Tr("Replacement"), Tr("Context"), Tr("Replaced line")};
		return titles.at(!owner.replace_report && i == 4 ? 5 : i);
	}
	bool AttachCallback(list::IColumnItemViewCallback *value) override {
		if (callbacks.Contains(value))
			return false;
		callbacks.Add(value);
		return true;
	}
	bool DetachCallback(list::IColumnItemViewCallback *value) override { return callbacks.Remove(value); }
	vint GetColumnSize(vint i) override { return widths.at(i); }
	void SetColumnSize(vint i, vint width) override {
		widths.at(i) = std::max<vint>(32, width);
		for (auto *callback : callbacks)
			callback->OnColumnChanged(false);
	}
	GuiMenu *GetDropdownPopup(vint) override { return nullptr; }
	ColumnSortingState GetSortingState(vint) override { return ColumnSortingState::NotSorted; }
};

class SearchResultsDialog::ResultsList final : public GuiVirtualListView {
	class Style final : public list::DetailListViewItemTemplate {
		SearchResultsDialog& owner;
		std::vector<vl::Ptr<GuiDirect2DElement>> markers;
		bool drawing_failed = false;
		void Draw(GuiDirect2DElementEventArgs& args, bool replacement, GuiSolidLabelElement *label) {
			if (!args.rt || !args.factoryDWrite || args.bounds.Width() <= 0 || args.bounds.Height() <= 0)
				return;
			if (drawing_failed || GetIndex() < 0 || static_cast<std::size_t>(GetIndex()) >= owner.hits.size())
				return;
			auto const& hit = owner.hits[GetIndex()];
			if (hit.orphaned)
				return;
			auto const& value = replacement ? hit.replaced_line : *hit.live.line_text;
			auto const range = std::pair(hit.live.start, hit.live.end);
			auto const ranges = owner.replace_report ? std::span(replacement ? hit.replacement_ranges : hit.original_ranges) : std::span(&range, 1);
			auto wide = Wide(value);
			auto font = label->GetFont();
			if (!font.fontFamily.Length())
				font.fontFamily = GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily;
			ComPtr<IDWriteTextLayout> layout;
			if (wide.Length() > 0) {
				ComPtr<IDWriteTextFormat> format;
				Check(args.factoryDWrite->CreateTextFormat(font.fontFamily.Buffer(), nullptr, font.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
														   font.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(font.size ? font.size : 12), L"", &format));
				Check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));

				Check(args.factoryDWrite->CreateTextLayout(wide.Buffer(), static_cast<UINT32>(wide.Length()), format.Get(), 1000000.0f, static_cast<float>(args.bounds.Height()), &layout));
			}
			ComPtr<ID2D1SolidColorBrush> brush;
			auto const color = replacement ? DarkPalette().search_replaced : DarkPalette().search_match;
			Check(args.rt->CreateSolidColorBrush(D2D1::ColorF(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f), &brush));
			args.rt->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(args.bounds.x1), static_cast<float>(args.bounds.y1), static_cast<float>(args.bounds.x2), static_cast<float>(args.bounds.y2)), D2D1_ANTIALIAS_MODE_ALIASED);
			auto clip = agi::make_scope_exit([&] { args.rt->PopAxisAlignedClip(); });
			auto fill = [&](float x, float width) { args.rt->FillRectangle(D2D1::RectF(args.bounds.x1 + x, args.bounds.y1 + 1.0f, args.bounds.x1 + x + std::max(width, 3.0f), args.bounds.y2 - 1.0f), brush.Get()); };
			for (auto const& [start, end] : ranges) {
				auto first = TextOffsetOf(value, static_cast<int>(std::min(start, value.size())));
				auto last = TextOffsetOf(value, static_cast<int>(std::min(end, value.size())));
				if (wide.Length() == 0)
					fill(0, 3);
				else if (first == last) {
					FLOAT x, y;
					DWRITE_HIT_TEST_METRICS m;
					Check(layout->HitTestTextPosition(first, FALSE, &x, &y, &m));
					fill(x, 3);
				}
				else {
					UINT32 count = 0;
					auto hr = layout->HitTestTextRange(first, last - first, 0, 0, nullptr, 0, &count);
					if (hr != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER))
						Check(hr);
					std::vector<DWRITE_HIT_TEST_METRICS> metrics(count);
					Check(layout->HitTestTextRange(first, last - first, 0, 0, metrics.data(), count, &count));
					for (auto const& m : metrics)
						fill(m.left, m.width);
				}
			}
		}
		void InstallRule(GuiGraphicsComposition *parent, bool vertical) {
			auto *rule = new GuiBoundsComposition;
			rule->SetAlignmentToParent(vertical ? Margin(-1, 0, 0, 0) : Margin(0, -1, 0, 0));
			rule->SetPreferredMinSize(vertical ? Size(1, 0) : Size(0, 1));
			auto element = GuiSolidBackgroundElement::Create();
			auto *theme = static_cast<templates::GuiListViewTemplate *>(listControl->TypedControlTemplateObject(true));
			element->SetColor(theme->GetItemSeparatorColor());
			rule->SetOwnedElement(vl::Ptr(element));
			parent->AddChild(rule);
		}
		void InstallMarker(vint column, bool replacement) {
			auto *bounds = subItemCells[column - 1]->Children().Get(0);
			auto label = bounds->GetOwnedElement();
			bounds->SetOwnedElement(nullptr);
			auto *background = new GuiBoundsComposition;
			background->SetAlignmentToParent(Margin(0, 0, 0, 0));
			bounds->AddChild(background);
			auto element = vl::Ptr(GuiDirect2DElement::Create());
			background->SetOwnedElement(element);
			markers.push_back(element);
			element->Rendering.AttachLambda([this, replacement, label](auto *, GuiDirect2DElementEventArgs& args) {
				try {
					Draw(args, replacement, static_cast<GuiSolidLabelElement *>(label.Obj()));
				}
				catch (...) {
					drawing_failed = true;
					owner.MarkStale();
				}
			});
			auto *text = new GuiBoundsComposition;
			text->SetAlignmentToParent(Margin(0, 0, 0, 0));
			text->SetOwnedElement(label);
			bounds->AddChild(text);
		}

		protected:
		void OnRefresh() override {
			list::DetailListViewItemTemplate::OnRefresh();
			text->SetHorizontalAlignment(Alignment::Right);
			if (markers.empty()) {
				InstallRule(this, false);
				for (auto *cell : textTable->Children())
					InstallRule(cell, true);
				InstallMarker(owner.replace_report ? 5 : 4, false);
				if (owner.replace_report)
					InstallMarker(6, true);
			}
			if (owner.hits.at(GetIndex()).orphaned) {
				text->SetColor(DarkPalette().stale_text);
				for (auto *label : subItemTexts)
					label->SetColor(DarkPalette().stale_text);
			}
		}

		public:
		explicit Style(SearchResultsDialog& owner) : owner(owner) {}
	};

	public:
	explicit ResultsList(SearchResultsDialog& owner) : GuiVirtualListView(theme::ThemeName::ListView, new Provider(owner)) {
		SetStyleAndArranger([&owner](auto const&) { return new Style(owner); }, vl::Ptr(new list::ListViewColumnItemArranger));
		SetMultiSelect(true);
	}
	void Refresh(std::vector<std::size_t> const& touched) {
		for (auto *style : visibleStyles.Keys())
			if (std::ranges::find(touched, static_cast<std::size_t>(style->GetIndex())) != touched.end())
				OnStyleInstalled(style->GetIndex(), style, true);
	}
};

SearchResultsDialog::SearchResultsDialog(SubtitleDocument& document, GuiWindow& owner, std::shared_ptr<agi::NotificationSink> notifications,
										 SearchReplaceSettings settings, SearchResult result, bool replace, std::function<void()> applied, std::function<bool()> prepare, std::function<void()> return_focus)
	: document(document), notifications(std::move(notifications)), applied(std::move(applied)), return_focus(std::move(return_focus)), prepare(std::move(prepare)), owner(owner), settings(std::move(settings)), replace_report(replace), replacements_applied(replace) {
	if (replace) {
		for (auto& hit : result.replaced) {
			SearchDisplayHit display;
			display.matched = std::move(hit.matched);
			display.replaced_line = std::move(hit.replaced_line);
			display.replacement = std::move(hit.replacement);
			display.jump_start = hit.replacement_ranges.front().first;
			display.jump_end = hit.replacement_ranges.front().second;
			display.original_ranges = std::move(hit.original_ranges);
			display.replacement_ranges = std::move(hit.replacement_ranges);
			display.live = std::move(hit.first);
			hits.push_back(std::move(display));
		}
	}
	else
		for (auto& hit : result.matches) {
			SearchDisplayHit display;
			display.jump_start = hit.start;
			display.jump_end = hit.end;
			display.live = std::move(hit);
			hits.push_back(std::move(display));
		}
	for (std::size_t i = 0; i < hits.size(); ++i) {
		auto& h = hits[i];
		h.original_text = h.live.line_text;
		h.original_start = h.live.start;
		h.original_end = h.live.end;
		by_line[h.live.line_id].push_back(i);
	}
	if (!replace_report) {
		auto find_only = this->settings;
		find_only.replace_with.clear();
		enumerate = MakeSubtitleMatchEnumerator(find_only);
	}
	Init();
}
void SearchResultsDialog::Init() {
	window = std::make_unique<ResultsWindow>();
	auto *layout = static_cast<ResultsWindow *>(window.get());
	BindLocalization(*layout);
	layout->SetText(replace_report ? Tr("Replace results") : Tr("Search results"));
	status = layout->status;
	copy_button = layout->copy;
	close_button = layout->close;
	list = new ResultsList(*this);
	list->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	layout->listMount->AddChild(list);
	connections.Listen(list->ItemLeftButtonDoubleClick, [this](auto *, auto& args) { Jump(static_cast<int>(args.itemIndex)); });
	connections.Listen(copy_button->Clicked, [this](auto *, auto&) { CopySelected(); });
	connections.Listen(close_button->Clicked, [this](auto *, auto&) { Close(); });
	connections.Listen(window->WindowClosed, [this](auto *, auto&) {open=false;commit_connection.Disconnect();if(return_focus)return_focus(); });
	connections.Listen(owner.EnabledChanged, [this](auto *, auto&) {if(open)window->SetEnabled(owner.GetEnabled()); });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& key) {
		if (!open || !window->GetEnabled() || key.alt || key.shift || key.osSuper)
			return false;
		if (key.code == VKEY::KEY_ESCAPE && !key.ctrl) {
			Close();
			return true;
		}
		if (IsBodyEditorFocused(*window, list)) {
			if (key.code == VKEY::KEY_RETURN && !key.ctrl) {
				Jump(static_cast<int>(list->GetSelectedItemIndex()));
				return true;
			}
			if (key.code == VKEY::KEY_C && key.ctrl) {
				CopySelected();
				return true;
			}
		}
		return false;
	});
	commit_connection = document.AddCommitDetailsListener([this](AssFileCommitDetails commit) { OnCommit(commit); });
	UpdateStatus();
	window->SetClientSize(Size(1000, 440));
	window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->Show();
	window->GetNativeWindow()->SetActivate();
	list->SetFocused();
}
SearchResultsDialog::~SearchResultsDialog() {
	commit_connection.Disconnect();
	keyboard.reset();
	connections.DisconnectAll();
	if (open)
		window->Close();
	window.reset();
}
GuiVirtualListView *SearchResultsDialog::GetList() const { return list; }
void SearchResultsDialog::Close() {
	if (open)
		window->Close();
}
void SearchResultsDialog::MarkStale() {
	if (stale)
		return;
	stale = true;
	copy_button->SetEnabled(false);
	status->SetText(Tr("Results are out of date. Re-run Find All or Replace All."));
}
void SearchResultsDialog::UpdateStatus() {
	if (stale)
		return;
	auto grey = static_cast<int>(std::ranges::count_if(hits, [](auto const& h) { return h.orphaned; }));
	auto total = 0;
	for (auto const& hit : hits)
		total += replace_report ? static_cast<int>(hit.original_ranges.size()) : 1;
	auto usable = replace_report ? total : total - grey;
	std::string text = replacements_applied ? agi::format(_n("One match was replaced.", "%d matches were replaced.", total).c_str(), total) : agi::format(_n("One match found.", "%d matches found.", usable).c_str(), usable);
	if (grey)
		text += replace_report ? agi::format(_n("  (one row re-edited)", "  (%d rows re-edited)", grey).c_str(), grey) : agi::format(_n("  (one no longer matches)", "  (%d no longer match)", grey).c_str(), grey);
	status->SetText(Wide(text));
}
bool SearchResultsDialog::Recompute(AssDialogue const& line, std::vector<std::size_t>& touched) {
	auto group = by_line.find(line.Id);
	if (group == by_line.end())
		return true;
	auto const& indices = group->second;
	touched.insert(touched.end(), indices.begin(), indices.end());
	if (replace_report || !enumerate) {
		auto live = std::make_shared<std::string const>(Field(line, hits[indices.front()].live.field));
		for (auto i : indices) {
			auto& h = hits[i];
			h.live.row = line.Row;
			h.live.start_time = line.Start.GetAssFormatted();
			h.live.style = line.Style.get();
			h.live.line_text = live;
			h.orphaned = true;
		}
		return true;
	}
	std::vector<subtitle_match_report::MatchHit> mirror;
	mirror.reserve(indices.size());
	for (auto i : indices)
		mirror.push_back(hits[i].live);
	try {
		auto result = subtitle_match_report::RecomputeLineHits(line, settings, enumerate, mirror.begin(), mirror.end());
		for (std::size_t k = 0; k < indices.size(); ++k) {
			auto& h = hits[indices[k]];
			h.live = std::move(mirror[k]);
			h.orphaned = k >= result.refreshed;
			if (!h.orphaned) {
				h.jump_start = h.live.start;
				h.jump_end = h.live.end;
			}
		}
		return true;
	}
	catch (...) {
		enumerate = {};
		MarkStale();
		return false;
	}
}
bool SearchResultsDialog::Reconcile() {
	auto *file = document.ReadOnlyFile();
	if (!file)
		return false;
	std::unordered_map<int, AssDialogue const *> resolved;
	for (auto const& line : file->Events)
		if (by_line.contains(line.Id))
			resolved.emplace(line.Id, &line);
	if (resolved.size() != by_line.size())
		return false;
	std::vector<std::size_t> touched;
	if (!replace_report) {
		if (!enumerate) {
			auto find_only = settings;
			find_only.replace_with.clear();
			enumerate = MakeSubtitleMatchEnumerator(find_only);
		}
		for (auto const& [id, line] : resolved)
			if (!Recompute(*line, touched))
				return false;
	}
	else {
		for (auto const& h : hits)
			if (Field(*resolved.at(h.live.line_id), h.live.field) != *h.original_text)
				return false;
		for (auto& h : hits) {
			auto *line = resolved.at(h.live.line_id);
			h.live.row = line->Row;
			h.live.start_time = line->Start.GetAssFormatted();
			h.live.style = line->Style.get();
			h.live.line_text = h.original_text;
			h.live.start = h.original_start;
			h.live.end = h.original_end;
			h.live.matched = h.original_text->substr(h.original_start, h.original_end - h.original_start);
			h.jump_start = h.original_start;
			h.jump_end = h.original_end;
			h.orphaned = false;
		}
		for (std::size_t i = 0; i < hits.size(); ++i)
			touched.push_back(i);
	}
	replacements_applied = false;
	stale = false;
	copy_button->SetEnabled(true);
	list->Refresh(touched);
	UpdateStatus();
	return true;
}
void SearchResultsDialog::OnCommit(AssFileCommitDetails commit) {
	if (!open)
		return;
	try {
		if (commit.type == AssFile::COMMIT_NEW) {
			if (!Reconcile())
				MarkStale();
			return;
		}
		if (commit.type & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_ORDER)) {
			MarkStale();
			return;
		}
		if (!(commit.type & AssFile::COMMIT_DIAG_FULL))
			return;
		if (commit.changed_lines.empty()) {
			MarkStale();
			return;
		}
		if (stale)
			return;
		std::vector<std::size_t> touched;
		for (auto *line : commit.changed_lines)
			if (line && !Recompute(*line, touched))
				return;
		if (!touched.empty()) {
			list->Refresh(touched);
			UpdateStatus();
		}
	}
	catch (...) {
		enumerate = {};
		MarkStale();
	}
}
void SearchResultsDialog::Jump(int index) {
	if (stale || index < 0 || static_cast<std::size_t>(index) >= hits.size())
		return;

	if (hits[index].orphaned) {
		MessageBeep(MB_OK);
		return;
	}
	try {
		if (prepare && !prepare())
			return;
		if (stale || hits[index].orphaned)
			return;
		auto const hit = hits[index];
		auto *file = document.ReadOnlyFile();
		if (!file)
			return;
		int row = 0;
		for (auto const& line : file->Events) {
			if (line.Id == hit.live.line_id) {
				document.SelectMouse(row);
				if (hit.live.field == SearchReplaceSettings::Field::TEXT)
					document.SetTextSelection({.insertion_point = TextOffsetOf(line.Text.get(), static_cast<int>(hit.jump_end)), .selection_start = TextOffsetOf(line.Text.get(), static_cast<int>(hit.jump_start)), .selection_end = TextOffsetOf(line.Text.get(), static_cast<int>(hit.jump_end))});
				if (applied)
					applied();
				return;
			}
			++row;
		}
	}
	catch (std::exception const& e) {
		notifications->ShowError(_("Search results"), e.what());
	}
}
void SearchResultsDialog::CopySelected() {
	if (stale)
		return;
	std::string text;
	bool selected = false;
	for (auto i : list->GetSelectedItems()) {
		selected = true;
		auto const& h = hits.at(i);
		if (h.orphaned)
			continue;
		if (!text.empty())
			text += '\n';
		text += *h.live.line_text;
	}
	if (text.empty()) {
		if (selected)
			MessageBeep(MB_OK);
		return;
	}
	try {
		auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
		if (!writer)
			throw std::runtime_error(_("Clipboard writer unavailable"));
		writer->SetText(Wide(text));
		if (!writer->Submit())
			throw std::runtime_error(_("Clipboard write failed"));
	}
	catch (std::exception const& e) {
		notifications->ShowError(_("Search results"), e.what());
	}
}
}
