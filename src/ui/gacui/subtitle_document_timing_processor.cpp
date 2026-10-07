#include "subtitle_document.h"
#include "timing_processor_settings.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>
#include <algorithm>
#include <functional>
#include <cstdint>
#include <limits>
#include <set>
#include <stdexcept>
namespace aegisub::gacui {
namespace {
int ClosestKeyframe(std::vector<int> const& keys, int frame) {
	auto const pos = std::ranges::upper_bound(keys, frame);
	if (pos == keys.end())
		return keys.back();
	return (pos == keys.begin() || *pos - frame < frame - *(pos - 1)) ? *pos : *(pos - 1);
}
template <class Iter, class Field>
int SafeTime(Iter begin, Iter end, AssDialogue *line, std::int64_t value, Field field, std::int64_t const& (*compare)(std::int64_t const&, std::int64_t const&)) {
	for (; begin != end; ++begin)
		if (!line->CollidesWith(*begin))
			value = compare(value, static_cast<std::int64_t>(static_cast<int>((*begin)->*field)));
	if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
		throw std::overflow_error("Timing processor lead-in/out exceeds the time range");
	return static_cast<int>(value);
}
}
bool SubtitleDocument::ProcessTiming(TimingProcessorSettings const& settings, TimingProcessorReference const& reference, presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		throw agi::InvalidInputException("Subtitle state changed while choosing timing settings; no subtitles were changed");
	if (std::ranges::any_of(settings.milliseconds, [](int value) { return value < 0; }) || settings.bias < 0 || settings.bias > 100)
		throw agi::InvalidInputException("Timing thresholds must be nonnegative integers and bias must be between 0 and 100");
	if (settings.keyframes && !reference.KeysAvailable())
		throw agi::InvalidInputException("Keyframe snapping requires keyframes and loaded timecodes");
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
			throw agi::InvalidInputException("One of the lines in the file (" + std::to_string(line->Row) + ") has negative duration. Aborting.");
	if (original.empty())
		return false;
	std::ranges::sort(original, [](auto *a, auto *b) { return a->Start < b->Start; });
	std::vector<AssDialogue> pending;
	std::vector<AssDialogue *> sorted;
	pending.reserve(original.size());
	sorted.reserve(original.size());
	for (auto *line : original) {
		pending.emplace_back(static_cast<AssDialogueBase const&>(*line));
		sorted.push_back(&pending.back());
	}
	auto const& ms = settings.milliseconds;
	if (settings.lead_in && ms[0])
		for (std::size_t i = 0; i < sorted.size(); ++i)
			sorted[i]->Start = SafeTime(sorted.rend() - i, sorted.rend(), sorted[i], static_cast<std::int64_t>(static_cast<int>(sorted[i]->Start)) - ms[0], &AssDialogue::End, &std::max<std::int64_t>);
	if (settings.lead_out && ms[1])
		for (std::size_t i = 0; i < sorted.size(); ++i)
			sorted[i]->End = SafeTime(sorted.begin() + i + 1, sorted.end(), sorted[i], static_cast<std::int64_t>(static_cast<int>(sorted[i]->End)) + ms[1], &AssDialogue::Start, &std::min<std::int64_t>);
	if (settings.adjacent) {
		double bias = settings.bias / 100.0;
		for (std::size_t i = 1; i < sorted.size(); ++i) {
			auto *prev = sorted[i - 1];
			auto *cur = sorted[i];
			int dist = cur->Start.GetMillisecond() - prev->End.GetMillisecond();
			if ((dist < 0 && -dist <= ms[3]) || (dist > 0 && dist <= ms[2])) {
				int position = prev->End.GetMillisecond() + static_cast<int>(dist * bias + 0.5);
				cur->Start = position;
				prev->End = position;
			}
		}
	}
	if (settings.keyframes) {
		auto keys = reference.keyframes;
		auto const& fps = reference.timecodes;
		if (reference.frame_count > 0)
			keys.push_back(reference.frame_count - 1);
		for (auto *cur : sorted) {
			int start = fps.FrameAtTime(cur->Start, agi::vfr::START);
			int end = fps.FrameAtTime(cur->End, agi::vfr::END);
			int closest = ClosestKeyframe(keys, start);
			int time = fps.TimeAtFrame(closest, agi::vfr::START);
			if ((closest > start && time - cur->Start <= ms[4]) || (closest < start && cur->Start - time <= ms[5]))
				cur->Start = time;
			closest = ClosestKeyframe(keys, end) - 1;
			time = fps.TimeAtFrame(closest, agi::vfr::END);
			if ((closest > end && time - cur->End <= ms[6]) || (closest < end && cur->End - time <= ms[7]))
				cur->End = time;
		}
	}
	bool changed = false;
	for (std::size_t i = 0; i < original.size(); ++i)
		changed |= original[i]->Start.GetMillisecond() != pending[i].Start.GetMillisecond() || original[i]->End.GetMillisecond() != pending[i].End.GetMillisecond();
	if (!changed)
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	for (std::size_t i = 0; i < original.size(); ++i) {
		original[i]->Start = pending[i].Start;
		original[i]->End = pending[i].End;
	}
	RecordChange({}, AssFile::COMMIT_DIAG_TIME, "timing processor");
	return true;
}
}
