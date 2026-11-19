#include "subtitle_grid_metrics.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "subtitle_document.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {

namespace gui = vl::presentation;
constexpr int CellPadding = 16;

int Width(std::int64_t value) {
	return static_cast<int>(std::min(value, static_cast<std::int64_t>(std::numeric_limits<int>::max())));
}

void AddCount(std::map<int, std::size_t>& values, int value) {
	++values[value];
}

void RemoveCount(std::map<int, std::size_t>& values, int value) {
	auto entry = values.find(value);
	if (entry == values.end())
		throw std::logic_error("Subtitle grid metric value is not indexed");
	if (--entry->second == 0)
		values.erase(entry);
}

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

class NaturalText final {
	vl::Ptr<gui::elements::GuiSolidLabelElement> label{gui::elements::GuiSolidLabelElement::Create()};
	gui::FontProperties font;
	std::uint64_t& measurements;

	public:
	NaturalText(gui::FontProperties const& font, gui::elements::IGuiGraphicsRenderTarget *target,
				std::uint64_t& measurements)
		: font(font), measurements(measurements) {
		label->SetEllipse(false);
		label->SetWrapLine(false);
		label->SetMultiline(false);
		label->GetRenderer()->SetRenderTarget(target);
	}

	~NaturalText() { label->GetRenderer()->SetRenderTarget(nullptr); }

	int Measure(vl::WString const& text) {
		if (text.Length() == 0)
			return 0;
		label->SetText(text);
		font.bold = false;
		label->SetFont(font);
		auto regular = label->GetRenderer()->GetMinSize().x;
		++measurements;
		font.bold = true;
		label->SetFont(font);
		auto bold = label->GetRenderer()->GetMinSize().x;
		++measurements;
		if (regular < 0 || bold < 0)
			throw std::logic_error("Subtitle grid text measurement is negative");
		return Width(std::max(regular, bold));
	}
};

int IntegerWidth(int value, int digit, int minus) {
	auto text = std::to_string(value);
	bool negative = text.front() == '-';
	return Width(static_cast<std::int64_t>(text.size() - (negative ? 1 : 0)) * digit + (negative ? minus : 0));
}

int IntegerRangeWidth(std::map<int, std::size_t> const& values, int digit, int minus) {
	if (values.empty())
		return 0;
	return std::max(IntegerWidth(values.begin()->first, digit, minus),
					IntegerWidth(values.rbegin()->first, digit, minus));
}

int TimeWidth(std::map<int, std::size_t> const& values, bool start,
			  presentation::SubtitleGridDisplayOptions const& options, int digit, int minus, int colon, int decimal) {
	if (values.empty())
		return 0;
	if (options.time_display_mode == SubtitleTimeDisplayMode::Frame) {
		if (!options.timecodes)
			return 0;
		auto type = start ? agi::vfr::START : agi::vfr::END;
		return std::max(IntegerWidth(options.timecodes->FrameAtTime(values.begin()->first, type), digit, minus),
						IntegerWidth(options.timecodes->FrameAtTime(values.rbegin()->first, type), digit, minus));
	}
	auto const text = FormatTimeForDisplay(values.rbegin()->first, options.time_display_mode);
	auto digits = std::count_if(text.begin(), text.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
	return Width(static_cast<std::int64_t>(digits) * digit + 2LL * colon + decimal);
}

}

SubtitleGridMetrics::TextIndex::Entries::iterator SubtitleGridMetrics::TextIndex::Add(std::string value) {
	auto [entry, inserted] = entries.try_emplace(std::move(value));
	++entry->second.references;
	if (inserted)
		pending.insert(&*entry);
	return entry;
}

void SubtitleGridMetrics::TextIndex::Remove(Entries::iterator entry) {
	if (--entry->second.references != 0)
		return;
	if (entry->second.width >= 0)
		RemoveCount(widths, entry->second.width);
	pending.erase(&*entry);
	entries.erase(entry);
}

void SubtitleGridMetrics::TextIndex::InvalidateMeasurements() {
	widths.clear();
	pending.clear();
	for (auto& entry : entries) {
		entry.second.width = -1;
		pending.insert(&entry);
	}
}

int SubtitleGridMetrics::TextIndex::MaximumWidth() const {
	return widths.empty() ? 0 : widths.rbegin()->first;
}

void SubtitleGridMetrics::Reset(AssFile const& file) {
	rows.clear();
	styles = {};
	actors = {};
	effects = {};
	for (auto& margin : margins)
		margin.clear();
	layers.clear();
	starts.clear();
	ends.clear();
	for (auto const& line : file.Events) {
		RowMetadata row{.layer = line.Layer, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .style = styles.Add(SubtitleDocument::BoundGridField(line.Style.get())), .actor = actors.Add(SubtitleDocument::BoundGridField(line.Actor.get())), .effect = effects.Add(SubtitleDocument::BoundGridField(line.Effect.get())), .margins = line.Margin};
		if (!rows.emplace(line.Id, row).second)
			throw std::logic_error("Subtitle grid line identity is not unique");
		AddCount(layers, row.layer);
		AddCount(starts, row.start);
		AddCount(ends, row.end);
		for (std::size_t i = 0; i < margins.size(); ++i)
			AddCount(margins[i], row.margins[i]);
		++scanned_rows;
	}
	dirty = true;
}

void SubtitleGridMetrics::Update(std::span<AssDialogue const *const> changed) {
	for (auto const *line : changed) {
		auto& row = rows.at(line->Id);
		auto update_integer = [&](std::map<int, std::size_t>& values, int& old_value, int value) {
			if (old_value == value)
				return;
			RemoveCount(values, old_value);
			AddCount(values, value);
			old_value = value;
			dirty = true;
		};
		auto update_text = [&](TextIndex& index, TextIndex::Entries::iterator& old_value, std::string value) {
			if (old_value->first == value)
				return;
			auto entry = index.Add(std::move(value));
			index.Remove(old_value);
			old_value = entry;
			dirty = true;
		};
		update_integer(layers, row.layer, line->Layer);
		update_integer(starts, row.start, line->Start.GetMillisecond());
		update_integer(ends, row.end, line->End.GetMillisecond());
		update_text(styles, row.style, SubtitleDocument::BoundGridField(line->Style.get()));
		update_text(actors, row.actor, SubtitleDocument::BoundGridField(line->Actor.get()));
		update_text(effects, row.effect, SubtitleDocument::BoundGridField(line->Effect.get()));
		for (std::size_t i = 0; i < margins.size(); ++i)
			update_integer(margins[i], row.margins[i], line->Margin[i]);
		++updated_rows;
	}
}

void SubtitleGridMetrics::InvalidateMeasurements() {
	styles.InvalidateMeasurements();
	actors.InvalidateMeasurements();
	effects.InvalidateMeasurements();
	measurement_valid = false;
	dirty = true;
}

grid::SubtitleGridWidths SubtitleGridMetrics::Measure(gui::FontProperties const& font,
													  gui::elements::IGuiGraphicsRenderTarget *target, presentation::SubtitleGridDisplayOptions const& options,
													  std::array<vl::WString, grid::SubtitleGridColumnCount> const& titles,
													  grid::SubtitleGridWidths const& header_padding) {
	if (!target)
		throw std::logic_error("Subtitle grid measurements require an attached render target");
	if (measured_font != font || measured_target != target || measured_titles != titles)
		InvalidateMeasurements();
	bool measure_context = !measurement_valid;
	if (measure_context || !styles.pending.empty() || !actors.pending.empty() || !effects.pending.empty()) {
		NaturalText text(font, target, text_measurements);
		if (measure_context) {
			digit_width = 0;
			for (wchar_t digit = L'0'; digit <= L'9'; ++digit)
				digit_width = std::max(digit_width, text.Measure(vl::WString::CopyFrom(&digit, 1)));
			minus_width = text.Measure(L"-");
			colon_width = text.Measure(L":");
			decimal_width = text.Measure(L".");
			for (std::size_t i = 0; i < titles.size(); ++i)
				header_text_widths[i] = text.Measure(titles[i]);
			measured_font = font;
			measured_target = target;
			measured_titles = titles;
			measurement_valid = true;
		}
		for (auto *index : {&styles, &actors, &effects}) {
			for (auto *entry : index->pending) {
				entry->second.width = text.Measure(ToGac(entry->first));
				AddCount(index->widths, entry->second.width);
			}
			index->pending.clear();
		}
		dirty = true;
	}
	if (!dirty && measured_header_padding == header_padding && measured_mode == options.time_display_mode && measured_timecodes == options.timecodes && measured_decimal_cps == options.show_decimal_cps)
		return intrinsic;

	for (std::size_t i = 0; i < titles.size(); ++i)
		minimum[i] = std::max(32, Width(static_cast<std::int64_t>(header_text_widths[i]) + header_padding[i]));
	constexpr auto text_column = static_cast<std::size_t>(grid::SubtitleGridColumn::Text);
	minimum[text_column] = std::max(minimum[text_column], Width(12LL * digit_width + CellPadding));
	intrinsic = minimum;
	auto apply = [&](std::size_t column, int width) {
		intrinsic[column] = std::max(minimum[column], Width(static_cast<std::int64_t>(width) + CellPadding));
	};
	if (!rows.empty())
		apply(0, Width(static_cast<std::int64_t>(std::to_string(rows.size()).size()) * digit_width));
	if (layers.size() != 1 || layers.begin()->first != 0)
		apply(1, IntegerRangeWidth(layers, digit_width, minus_width));
	apply(2, TimeWidth(starts, true, options, digit_width, minus_width, colon_width, decimal_width));
	apply(3, TimeWidth(ends, false, options, digit_width, minus_width, colon_width, decimal_width));
	apply(4, Width((options.show_decimal_cps ? 4LL : 3LL) * digit_width + (options.show_decimal_cps ? decimal_width : 0)));
	int text_cap = Width(24LL * digit_width);
	apply(5, std::min(styles.MaximumWidth(), text_cap));
	apply(6, std::min(actors.MaximumWidth(), text_cap));
	apply(7, std::min(effects.MaximumWidth(), text_cap));
	for (std::size_t i = 0; i < margins.size(); ++i) {
		if (margins[i].size() != 1 || margins[i].begin()->first != 0)
			apply(8 + i, IntegerRangeWidth(margins[i], digit_width, minus_width));
	}
	measured_mode = options.time_display_mode;
	measured_timecodes = options.timecodes;
	measured_decimal_cps = options.show_decimal_cps;
	measured_header_padding = header_padding;
	dirty = false;
	return intrinsic;
}

}
