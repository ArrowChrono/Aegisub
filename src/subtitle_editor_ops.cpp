#include "subtitle_editor_ops.h"

#include "ass_dialogue.h"
#include "ass_karaoke.h"
#include "subtitle_grid_folding.h"

#include <algorithm>
#include <iterator>

namespace aegisub::subtitle_editor_ops {

std::vector<CopiedFoldGroup> CaptureCopiedFoldGroups(AssFile& file, std::vector<AssDialogue *> const& selection) {
	std::vector<CopiedFoldGroup> result;
	for (auto const& group : file.Folding().Groups()) {
		auto first = std::ranges::lower_bound(selection, group.start, {}, &AssDialogue::Row);
		int length = group.end - group.start + 1;
		if (first == selection.end() || (*first)->Row != group.start || selection.end() - first < length || (*(first + length - 1))->Row != group.end)
			continue;
		auto start = static_cast<std::size_t>(first - selection.begin());
		result.push_back({.start = start, .end = start + static_cast<std::size_t>(length) - 1, .collapsed = group.collapsed});
	}
	return result;
}

LineSelectionResult DuplicateLines(AssFile& file, std::set<AssDialogue *> const& selection,
								   std::function<void(AssDialogue&, AssDialogue&)> const& adjust_timing) {
	auto in_selection = [&selection](AssDialogue const& line) { return selection.contains(const_cast<AssDialogue *>(&line)); };
	auto originals = SelectMatchingLines(file.Events, in_selection);
	LineSelectionResult result;
	if (originals.ordered_lines.empty())
		return result;
	auto groups = CaptureCopiedFoldGroups(file, originals.ordered_lines);

	// Prepare all clones before insertion so failures while cloning or stripping
	// markers leave Events unchanged. Uninserted clones remain owned.
	std::vector<std::unique_ptr<AssDialogue>> prepared;
	prepared.reserve(originals.ordered_lines.size());
	result.ordered_lines.reserve(originals.ordered_lines.size());
	for (auto *original : originals.ordered_lines) {
		auto copy = std::make_unique<AssDialogue>(*original);
		SubtitleGridFolding::StripMarkers(file, *copy);
		result.ordered_lines.push_back(copy.get());
		prepared.push_back(std::move(copy));
	}
	result.active_line = result.ordered_lines.front();

	std::size_t copy_index = 0;
	auto start = file.Events.begin();
	auto end = file.Events.end();
	while (start != end) {
		start = std::ranges::find_if(start, end, in_selection);
		if (start == end)
			break;
		auto insert_pos = std::ranges::find_if_not(start, end, in_selection);
		auto last = std::prev(insert_pos);
		do {
			auto *copy = prepared[copy_index].get();
			file.Events.insert(insert_pos, *copy);
			prepared[copy_index++].release();
			if (adjust_timing)
				adjust_timing(*start, *copy);
		} while (start++ != last);
		start = insert_pos;
	}
	for (auto const& group : groups)
		SubtitleGridFolding::AddCopiedGroup(file, *result.ordered_lines[group.start], *result.ordered_lines[group.end], group.collapsed);
	return result;
}

DeleteLinesResult DeleteSelectedLines(EntryList<AssDialogue>& events, std::set<AssDialogue *> const& selection) {
	DeleteLinesResult result;
	AssDialogue *predecessor = nullptr;
	bool hit_selection = false;
	for (auto& line : events) {
		if (selection.contains(&line))
			hit_selection = true;
		else if (hit_selection) {
			result.active_line = &line;
			break;
		}
		else
			predecessor = &line;
	}
	if (!hit_selection)
		return result;
	if (!result.active_line)
		result.active_line = predecessor;

	// Allocate before unlinking anything, including the replacement needed when
	// all events are removed. The erase disposer only transfers ownership.
	result.removed_lines.reserve(selection.size());
	auto replacement = result.active_line ? nullptr : std::make_unique<AssDialogue>();
	events.remove_and_dispose_if([&selection](AssDialogue const& line) { return selection.contains(const_cast<AssDialogue *>(&line)); }, [&result](AssDialogue *line) { result.removed_lines.emplace_back(line); });
	if (replacement) {
		events.push_back(*replacement);
		result.active_line = replacement.release();
	}
	return result;
}

std::unique_ptr<AssDialogue> CreateLineAtVideoTime(AssDialogue const& active_line, int video_ms, int default_duration) {
	auto line = std::make_unique<AssDialogue>();
	line->Start = video_ms;
	line->End = video_ms + default_duration;
	line->Style = active_line.Style;
	return line;
}

std::vector<std::unique_ptr<AssDialogue>> CreateKaraokeSplitLines(AssFile const& file, AssDialogue const& source) {
	std::vector<std::unique_ptr<AssDialogue>> result;
	AssKaraoke karaoke(&source);
	if (karaoke.size() < 2)
		return result;

	result.reserve(karaoke.size());
	for (auto const& syllable : karaoke) {
		auto line = std::make_unique<AssDialogue>(source);
		SubtitleGridFolding::StripMarkers(file, *line);
		line->Start = syllable.start_time;
		line->End = syllable.start_time + syllable.duration;
		line->Text = syllable.GetText(false);
		result.push_back(std::move(line));
	}
	return result;
}

std::unique_ptr<AssDialogue> CreateLineAfterActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration) {
	auto line = std::make_unique<AssDialogue>();
	line->Style = active_line.Style;
	line->Start = active_line.End;
	line->End = line->Start + default_duration;

	for (auto& diag : events) {
		if (diag.Start >= line->Start)
			line->End = std::min<int>(line->End, diag.Start);
	}

	return line;
}

std::unique_ptr<AssDialogue> CreateLineBeforeActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration) {
	auto line = std::make_unique<AssDialogue>();
	line->Style = active_line.Style;
	line->End = active_line.Start;
	line->Start = line->End - default_duration;

	for (auto& diag : events) {
		if (diag.End <= line->End)
			line->Start = std::max<int>(line->Start, diag.End);
	}

	return line;
}

LineSelectionResult SelectMatchingLines(EntryList<AssDialogue>& events, std::function<bool(AssDialogue const&)> const& predicate) {
	LineSelectionResult result;
	for (auto& diag : events) {
		if (!predicate(diag))
			continue;

		if (!result.active_line)
			result.active_line = &diag;
		result.ordered_lines.push_back(&diag);
	}
	return result;
}

}
