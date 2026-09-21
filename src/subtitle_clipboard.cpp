#include "subtitle_clipboard.h"

#include "ass_time_projection.h"
#include "ass_parse_error.h"
#include "subtitle_grid_folding.h"

#include <libaegisub/string_utils.h>

#include <sstream>
#include <utility>

namespace aegisub::subtitle_clipboard {
namespace {
using Lines = std::vector<std::unique_ptr<AssDialogue>>;
using subtitle_editor_ops::CopiedFoldGroup;

Lines ParseDialogues(std::string const& data) {
	auto trimmed = agi::util::strings::trim_copy(data);
	if (!agi::util::strings::starts_with(trimmed, "Dialogue:") && !agi::util::strings::starts_with(trimmed, "Comment:"))
		return {};
	Lines lines;
	try {
		agi::util::strings::for_each_split_any(trimmed, "\r\n", [&](agi::util::strings::view line) {
			auto text = agi::util::strings::trim_copy(line);
			if (!text.empty())
				lines.push_back(std::make_unique<AssDialogue>(text));
		});
	}
	catch (SubtitleFormatParseError const&) {
		return {};
	}
	return lines;
}

std::unique_ptr<AssDialogue> ParseTextLine(agi::util::strings::view line) {
	auto text = agi::util::strings::trim_copy(line);
	try {
		return std::make_unique<AssDialogue>(text);
	}
	catch (SubtitleFormatParseError const&) {
		auto dialogue = std::make_unique<AssDialogue>();
		dialogue->End = 0;
		dialogue->Text = std::move(text);
		return dialogue;
	}
}

std::vector<CopiedFoldGroup> ParseFoldGroups(std::string const& data, std::size_t line_count) {
	std::vector<CopiedFoldGroup> groups;
	std::istringstream stream(data);
	std::size_t start = 0;
	std::size_t end = 0;
	int collapsed = 0;
	while (stream >> std::ws && !stream.eof()) {
		if (!(stream >> start >> end >> collapsed) || start >= end || end >= line_count || (collapsed != 0 && collapsed != 1) || (!groups.empty() && start <= groups.back().end))
			return {};
		groups.push_back({.start = start, .end = end, .collapsed = collapsed != 0});
	}
	return groups;
}
}

Data Copy(AssFile& file, std::vector<AssDialogue *> const& selection, agi::vfr::Framerate const& fps) {
	std::vector<std::string> text_lines;
	std::vector<std::string> exact_lines;
	text_lines.reserve(selection.size());
	exact_lines.reserve(selection.size());
	for (auto const *dialogue : selection) {
		AssDialogue copy(*dialogue);
		SubtitleGridFolding::StripMarkers(file, copy);
		text_lines.push_back(SerializeAssDialogueForOutput(copy, AssTimeOutputMode::LegacyRounding, &fps));
		exact_lines.push_back(copy.GetEntryData(copy.Start.GetAssFormatted(true), copy.End.GetAssFormatted(true)));
	}
	std::ostringstream folds;
	for (auto const& group : subtitle_editor_ops::CaptureCopiedFoldGroups(file, selection))
		folds << group.start << ' ' << group.end << ' ' << group.collapsed << '\n';
	return {
		.text = agi::util::strings::join(text_lines, "\r\n"),
		.exact = agi::util::strings::join(exact_lines, "\r\n"),
		.folds = folds.str()};
}

PreparedPaste PreparePaste(AssFile& file, Data const& data, bool restore_folds, bool require_dialogue) {
	PreparedPaste prepared;
	prepared.lines = ParseDialogues(data.exact);
	bool const exact = !prepared.lines.empty();
	if (!exact) {
		if (require_dialogue)
			prepared.lines = ParseDialogues(data.text);
		else
			agi::util::strings::for_each_split_any(data.text, "\r\n", [&](agi::util::strings::view line) {
				prepared.lines.push_back(ParseTextLine(line));
			});
	}
	for (auto const& line : prepared.lines)
		SubtitleGridFolding::StripMarkers(file, *line);
	if (exact && restore_folds)
		prepared.folds = ParseFoldGroups(data.folds, prepared.lines.size());
	return prepared;
}

void RestoreFoldGroups(AssFile& file, PreparedPaste const& prepared) {
	for (auto const& group : prepared.folds)
		SubtitleGridFolding::AddCopiedGroup(file, *prepared.lines[group.start], *prepared.lines[group.end], group.collapsed);
}

std::size_t CountPasteLines(Data const& data) {
	auto exact = ParseDialogues(data.exact);
	if (!exact.empty())
		return exact.size();
	std::size_t count = 0;
	agi::util::strings::for_each_split_any(data.text, "\r\n", [&](agi::util::strings::view) { ++count; });
	return count;
}

}
