#include "subtitle_document.h"
#include "translation_service.h"
#include "shift_times_settings.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "shift_times_input.h"
#include "shift_times_plan.h"

#include <libaegisub/exception.h>
#include <algorithm>
#include <charconv>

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
		throw agi::InvalidInputException(_("Invalid Shift Times settings"));
	if (!settings.by_time && !fps.IsLoaded())
		throw agi::InvalidInputException(_("Frame shifting requires loaded timecodes"));
	auto amount = settings.by_time ? std::optional(settings.time) : ParseShiftFrames(settings.frames);
	if (!amount)
		throw agi::InvalidInputException(_("Frame shift must fit the signed integer range"));
	auto directed = dialog_shift_times_detail::ApplyDirection(*amount, settings.backward);
	if (!directed)
		throw agi::InvalidInputException(_("Backward frame shift exceeds the signed integer range"));
	ShiftTimesResult result;
	if (settings.by_time && !*amount)
		return result;
	std::vector<ShiftTimesLine> ordered_lines;
	ordered_lines.reserve(rows.size());
	for (int row = 0; row < RowCount(); ++row) {
		bool selected = std::ranges::find(selected_rows, row) != selected_rows.end();
		auto *line = rows[static_cast<std::size_t>(row)];
		ordered_lines.push_back({.start = line->Start, .end = line->End, .selected = selected});
	}
	auto prepared = PrepareShiftTimes(ordered_lines,
									  {.amount = *directed, .mode = settings.mode, .fields = settings.fields, .by_time = settings.by_time}, fps);
	result.selected_blocks = std::move(prepared.selected_blocks);
	std::vector<AssDialogue const *> affected;
	affected.reserve(prepared.edits.size());
	for (auto const& edit : prepared.edits)
		affected.push_back(rows[edit.row]);
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const& edit : prepared.edits) {
		auto *line = const_cast<AssDialogue *>(rows[edit.row]);
		line->Start = edit.start;
		line->End = edit.end;
	}
	RecordChange(affected, AssFile::COMMIT_DIAG_TIME, _("shifting"));
	result.committed = true;
	return result;
}
}
