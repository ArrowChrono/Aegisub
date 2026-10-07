#include "subtitle_document.h"
#include "shift_times_settings.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "shift_times_input.h"

#include <libaegisub/exception.h>
#include <algorithm>
#include <charconv>
#include <limits>

namespace aegisub::gacui {
std::optional<int> ParseShiftFrames(std::string_view text) {
	while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' || text.front() == '\r' || text.front() == '\v' || text.front() == '\f'))
		text.remove_prefix(1);
	if (text.empty())
		return std::nullopt;
	if (text.front() == '+') {
		text.remove_prefix(1);
		if (text.empty() || text.front() == '-')
			return std::nullopt;
	}
	int value = 0;
	auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc{} || end != text.data() + text.size())
		return std::nullopt;
	return value;
}
ShiftTimesResult SubtitleDocument::ShiftTimes(ShiftTimesSettings const& settings, agi::vfr::Framerate const& fps) {
	if (!file || settings.mode < 0 || settings.mode > 2 || settings.fields < 0 || settings.fields > 2 || settings.time < 0)
		throw agi::InvalidInputException("Invalid Shift Times settings");
	if (!settings.by_time && !fps.IsLoaded())
		throw agi::InvalidInputException("Frame shifting requires loaded timecodes");
	auto amount = settings.by_time ? std::optional(settings.time) : ParseShiftFrames(settings.frames);
	if (!amount)
		throw agi::InvalidInputException("Frame shift must fit the signed integer range");
	auto directed = dialog_shift_times_detail::ApplyDirection(*amount, settings.backward);
	if (!directed)
		throw agi::InvalidInputException("Backward frame shift exceeds the signed integer range");
	ShiftTimesResult result;
	if (settings.by_time && !*amount)
		return result;
	int block_start = 0;
	for (int row = 0; row < RowCount(); ++row) {
		bool selected = std::ranges::find(selected_rows, row) != selected_rows.end();
		if (selected && !block_start)
			block_start = row + 1;
		if (!selected && block_start) {
			result.selected_blocks.emplace_back(block_start, row);
			block_start = 0;
		}
	}
	if (block_start)
		result.selected_blocks.emplace_back(block_start, RowCount());
	auto shift = [&](agi::Time time, agi::vfr::Time boundary) {
		int initial = time;
		std::int64_t shifted = static_cast<std::int64_t>(initial) + *directed;
		if (!settings.by_time) {
			shifted = static_cast<std::int64_t>(fps.FrameAtTime(initial, boundary)) + *directed;
			if (shifted < std::numeric_limits<int>::min() || shifted > std::numeric_limits<int>::max())
				throw agi::InvalidInputException("Shifted frame exceeds the signed integer range");
			shifted = fps.TimeAtFrame(static_cast<int>(shifted), boundary);
		}
		if (shifted < std::numeric_limits<int>::min() || shifted > std::numeric_limits<int>::max())
			throw agi::InvalidInputException("Shifted time exceeds the signed integer range");
		return agi::Time(static_cast<int>(shifted));
	};
	std::vector<SubtitleTimingEdit> prepared;
	std::vector<AssDialogue const *> affected;
	for (int row = 0; row < RowCount(); ++row) {
		bool selected = std::ranges::find(selected_rows, row) != selected_rows.end();
		if (settings.mode == 1 && !selected)
			continue;
		if (settings.mode == 2 && (result.selected_blocks.empty() || row + 1 < result.selected_blocks.front().first))
			continue;
		auto *line = rows[static_cast<std::size_t>(row)];
		prepared.push_back({.row = row,
							.start_ms = settings.fields == 2 ? line->Start.GetMillisecond() : shift(line->Start, agi::vfr::START).GetMillisecond(),
							.end_ms = settings.fields == 1 ? line->End.GetMillisecond() : shift(line->End, agi::vfr::END).GetMillisecond()});
		affected.push_back(line);
	}
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const& edit : prepared) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(edit.row)]);
		line->Start = static_cast<int>(edit.start_ms);
		line->End = static_cast<int>(edit.end_ms);
	}
	RecordChange(affected, AssFile::COMMIT_DIAG_TIME, "shifting");
	result.committed = true;
	return result;
}
}
