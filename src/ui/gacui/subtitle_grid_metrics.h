#pragma once

#include "grid_core/subtitle_grid_columns.h"
#include "presentation/subtitle_grid_display.h"

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>

class AssDialogue;
class AssFile;

namespace aegisub::gacui {

class SubtitleGridMetrics final {
	struct TextMetric {
		std::size_t references = 0;
		int width = -1;
	};

	struct TextIndex {
		using Entries = std::map<std::string, TextMetric>;
		Entries entries;
		std::unordered_set<Entries::value_type *> pending;
		std::map<int, std::size_t> widths;

		Entries::iterator Add(std::string value);
		void Remove(Entries::iterator entry);
		void InvalidateMeasurements();
		int MaximumWidth() const;
	};

	struct RowMetadata {
		int layer;
		int start;
		int end;
		TextIndex::Entries::iterator style;
		TextIndex::Entries::iterator actor;
		TextIndex::Entries::iterator effect;
		std::array<int, 3> margins;
	};

	TextIndex styles;
	TextIndex actors;
	TextIndex effects;
	std::unordered_map<int, RowMetadata> rows;
	std::map<int, std::size_t> layers;
	std::map<int, std::size_t> starts;
	std::map<int, std::size_t> ends;
	std::array<std::map<int, std::size_t>, 3> margins;
	grid::SubtitleGridWidths intrinsic{};
	grid::SubtitleGridWidths minimum{};
	grid::SubtitleGridWidths header_text_widths{};
	grid::SubtitleGridWidths measured_header_padding{};
	vl::presentation::FontProperties measured_font;
	vl::presentation::elements::IGuiGraphicsRenderTarget *measured_target = nullptr;
	std::array<vl::WString, grid::SubtitleGridColumnCount> measured_titles;
	SubtitleTimeDisplayMode measured_mode = SubtitleTimeDisplayMode::Ass;
	agi::vfr::Framerate const *measured_timecodes = nullptr;
	bool measured_decimal_cps = false;
	bool measurement_valid = false;
	bool dirty = true;
	int digit_width = 0;
	int minus_width = 0;
	int colon_width = 0;
	int decimal_width = 0;
	std::uint64_t scanned_rows = 0;
	std::uint64_t updated_rows = 0;
	std::uint64_t text_measurements = 0;

	public:
	SubtitleGridMetrics() = default;
	SubtitleGridMetrics(SubtitleGridMetrics const&) = delete;
	SubtitleGridMetrics& operator=(SubtitleGridMetrics const&) = delete;
	void Reset(AssFile const& file);
	void Update(std::span<AssDialogue const *const> changed);
	void InvalidateMeasurements();
	void InvalidateValues() { dirty = true; }
	grid::SubtitleGridWidths Measure(vl::presentation::FontProperties const& font,
									 vl::presentation::elements::IGuiGraphicsRenderTarget *target,
									 presentation::SubtitleGridDisplayOptions const& options,
									 std::array<vl::WString, grid::SubtitleGridColumnCount> const& titles,
									 grid::SubtitleGridWidths const& header_padding);
	grid::SubtitleGridWidths Minimum() const { return minimum; }
	std::uint64_t ScannedRows() const { return scanned_rows; }
	std::uint64_t UpdatedRows() const { return updated_rows; }
	std::uint64_t TextMeasurements() const { return text_measurements; }
};

}
