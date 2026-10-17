#include "subtitle_document.h"
#include "translation_service.h"
#include "timing_processor_settings.h"
#include "timing_processor_plan.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>
#include <libaegisub/format.h>
#include <algorithm>
#include <functional>
#include <set>
namespace aegisub::gacui {
bool SubtitleDocument::ProcessTiming(TimingProcessorSettings const& settings, TimingProcessorReference const& reference, presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		throw agi::InvalidInputException(_("Subtitle state changed while choosing timing settings; no subtitles were changed"));
	if (std::ranges::any_of(settings.milliseconds, [](int value) { return value < 0; }) || settings.bias < 0 || settings.bias > 100)
		throw agi::InvalidInputException(_("Timing thresholds must be nonnegative integers and bias must be between 0 and 100"));
	if (settings.keyframes && !reference.KeysAvailable())
		throw agi::InvalidInputException(_("Keyframe snapping requires keyframes and loaded timecodes"));
	std::set<boost::flyweight<std::string>> styles;
	for (auto const& style : settings.styles)
		styles.insert(boost::flyweight<std::string>(style));
	std::vector<AssDialogue *> original;
	int row = 0;
	for (auto& line : file->Events) {
		bool selected = !settings.only_selection || std::ranges::binary_search(selected_rows, row);
		if (selected && !line.Comment && styles.count(line.Style))
			original.push_back(&line);
		++row;
	}
	if (settings.only_selection)
		std::ranges::sort(original, [this](auto *a, auto *b) { return std::less<AssDialogue const *>{}(rows[a->Row], rows[b->Row]); });
	for (auto *line : original)
		if (line->Start > line->End)
			throw agi::InvalidInputException(agi::format(_("One of the lines in the file (%d) has negative duration. Aborting.").c_str(), line->Row));
	if (original.empty())
		return false;
	std::ranges::sort(original, [](auto *a, auto *b) { return a->Start < b->Start; });
	std::vector<TimingProcessorLine> ordered_lines;
	ordered_lines.reserve(original.size());
	for (auto *line : original)
		ordered_lines.push_back({.start = line->Start, .end = line->End});
	auto const& ms = settings.milliseconds;
	TimingProcessorParameters parameters;
	parameters.lead_in_ms = ms[0];
	parameters.lead_out_ms = ms[1];
	parameters.adjacent_gap_ms = ms[2];
	parameters.adjacent_overlap_ms = ms[3];
	parameters.key_start_before_ms = ms[4];
	parameters.key_start_after_ms = ms[5];
	parameters.key_end_before_ms = ms[6];
	parameters.key_end_after_ms = ms[7];
	parameters.adjacent_bias_percent = settings.bias;
	parameters.lead_in_enabled = settings.lead_in;
	parameters.lead_out_enabled = settings.lead_out;
	parameters.adjacent_enabled = settings.adjacent;
	parameters.keyframes_enabled = settings.keyframes;
	auto keys = reference.keyframes;
	if (settings.keyframes && reference.frame_count > 0)
		keys.push_back(reference.frame_count - 1);
	auto pending = PrepareTimingProcessor(ordered_lines, parameters, reference.timecodes, keys);
	bool changed = false;
	for (std::size_t i = 0; i < original.size(); ++i)
		changed |= original[i]->Start.GetMillisecond() != pending[i].start.GetMillisecond() || original[i]->End.GetMillisecond() != pending[i].end.GetMillisecond();
	if (!changed)
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	for (std::size_t i = 0; i < original.size(); ++i) {
		original[i]->Start = pending[i].start;
		original[i]->End = pending[i].end;
	}
	RecordChange({}, AssFile::COMMIT_DIAG_TIME, _("timing processor"));
	return true;
}
}
