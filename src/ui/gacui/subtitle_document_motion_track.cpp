#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "motion_track/debug_bundle.h"
#include "translation_service.h"
#include "ui_dispatch.h"
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>

namespace aegisub::gacui {

std::optional<MotionTrackDocumentCapture> SubtitleDocument::PrepareMotionTrackSource(
	agi::vfr::Framerate const& timecodes, int frame_count) const {
	agi::ui::VerifyAccess();
	if (!file || !timecodes.IsLoaded() || frame_count <= 0)
		return {};
	std::vector<AssDialogue const *> targets;
	for (auto const& line : file->Events)
		if (!line.Comment && std::ranges::binary_search(selected_rows, line.Row))
			targets.push_back(&line);
	if (targets.empty())
		for (auto const& line : file->Events)
			if (line.Row == active_row && !line.Comment) {
				targets.push_back(&line);
				break;
			}
	if (targets.empty())
		return {};
	motion_track::FrameInterval interval{.first = frame_count, .last = -1};
	for (auto const *line : targets) {
		auto const first = std::clamp(timecodes.FrameAtTime(line->Start.GetMillisecond(), agi::vfr::START), 0, frame_count - 1);
		auto const last = std::clamp(timecodes.FrameAtTime(line->End.GetMillisecond(), agi::vfr::END), 0, frame_count - 1);
		if (last >= first) {
			interval.first = std::min(interval.first, first);
			interval.last = std::max(interval.last, last);
		}
	}
	if (interval.last < interval.first)
		return {};
	MotionTrackDocumentCapture capture{.identity = motion_track_identity, .revision = revision, .decode_interval = interval};
	capture.target_ids.reserve(targets.size());
	for (auto const *line : targets)
		capture.target_ids.push_back(line->Id);
	return capture;
}

std::optional<MotionTrackDocumentCapture> SubtitleDocument::CaptureMotionTrackSource(
	agi::vfr::Framerate const& timecodes, int frame_count, bool keep_existing) {
	agi::ui::VerifyAccess();
	if (motion_track_applying)
		throw std::logic_error("Cannot replace a motion capture during its document transaction");
	auto capture = PrepareMotionTrackSource(timecodes, frame_count);
	if (!capture)
		return {};
	std::vector<AssDialogue *> targets;
	targets.reserve(capture->target_ids.size());
	for (auto& line : file->Events)
		if (std::ranges::find(capture->target_ids, line.Id) != capture->target_ids.end())
			targets.push_back(&line);
	if (!keep_existing || !MotionTrackSourceCurrent(motion_track_identity, timecodes) ||
		motion_track_source.Snapshot().video_frame_count != frame_count || !motion_track_source.ContinueTargetsMatch(targets)) {
		motion_track_source.Capture(*file, targets, timecodes, frame_count);
		motion_track_identity = ++next_motion_track_identity;
		motion_track_current_groups.clear();
		for (auto const *line : targets)
			motion_track_current_groups.push_back({line->Id});
	}
	capture->identity = motion_track_identity;
	return capture;
}

void SubtitleDocument::ClearMotionTrackSource() {
	agi::ui::VerifyAccess();
	if (motion_track_applying) {
		motion_track_clear_pending = true;
		return;
	}
	motion_track_source.Clear();
	motion_track_current_groups.clear();
	motion_track_identity = 0;
}

bool SubtitleDocument::MotionTrackSourceCurrent(std::uint64_t identity, agi::vfr::Framerate const& timecodes) const {
	agi::ui::VerifyAccess();
	return identity && identity == motion_track_identity && file &&
		   motion_track::MotionTrackSourceIsCurrent(*file, motion_track_source.Snapshot(), timecodes);
}

motion_track::MotionTrackApplyPlan SubtitleDocument::BuildMotionTrackPlan(
	std::uint64_t identity, motion_track::ApplyPlanInput const& input) const {
	agi::ui::VerifyAccess();
	if (!MotionTrackSourceCurrent(identity, input.timecodes))
		return {.status = motion_track::ApplyPlanStatus::InvalidInput,
				.message = _("The subtitles or timecodes changed; re-run Analyze first.")};
	if (input.video_frame_count != motion_track_source.Snapshot().video_frame_count)
		return {.status = motion_track::ApplyPlanStatus::InvalidInput,
				.message = _("The video changed since Analyze; re-run Analyze first.")};
	return motion_track::BuildApplyPlan(*file, motion_track_source.Targets(), input);
}

bool SubtitleDocument::ApplyMotionTrackPlan(std::uint64_t identity, presentation::Revision expected_revision,
											motion_track::MotionTrackApplyPlan const& plan,
											agi::vfr::Framerate const& timecodes, std::string& message) {
	agi::ui::VerifyAccess();
	if (revision != expected_revision || !MotionTrackSourceCurrent(identity, timecodes)) {
		message = _("The subtitles or timecodes changed; re-run Analyze first.");
		return false;
	}
	if (!plan.has_mutations()) {
		message = plan.message;
		return false;
	}
	if (plan.event_count > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size())
		throw std::length_error(_("Subtitle document has too many rows"));
	auto const baseline = motion_track_source.Targets();
	struct ReplacementGroup {
		std::size_t index;
		std::size_t count;
	};
	std::vector<ReplacementGroup> replacements;
	std::vector<bool> touched(baseline.size());
	std::size_t output_count = 0;
	for (auto const& planned : plan.lines) {
		auto const found = std::ranges::find(baseline, planned.source);
		if (found == baseline.end() || planned.parts.empty()) {
			message = _("The apply plan does not match the captured subtitle baseline.");
			return false;
		}
		auto const index = static_cast<std::size_t>(found - baseline.begin());
		if (touched[index]) {
			message = _("The apply plan contains a duplicate source line.");
			return false;
		}
		touched[index] = true;
		if (planned.parts.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size() - output_count)
			throw std::length_error(_("Subtitle document has too many rows"));
		replacements.push_back({.index = index, .count = planned.parts.size()});
		output_count += planned.parts.size();
	}
	struct FoldBoundary {
		int first;
		int last;
		bool collapsed;
	};
	std::vector<FoldBoundary> folds;
	for (auto const& group : file->Folding().Groups()) {
		int const first = rows.at(group.start)->Id;
		int const last = rows.at(group.end)->Id;
		bool affected = false;
		for (auto const& replacement : replacements) {
			auto const& previous = motion_track_current_groups.at(replacement.index);
			if (std::ranges::find(previous, first) != previous.end() || std::ranges::find(previous, last) != previous.end())
				affected = true;
		}
		if (affected)
			folds.push_back({.first = first, .last = last, .collapsed = group.collapsed});
	}
	rows.reserve(rows.size() + output_count);
	selected_rows.reserve(output_count);
	int const previous_active = ActiveLine() ? ActiveLine()->Id : -1;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	motion_track_applying = true;
	auto retire = agi::make_scope_exit([this] {
		motion_track_applying = false;
		if (motion_track_clear_pending) {
			motion_track_clear_pending = false;
			ClearMotionTrackSource();
		}
	});
	return motion_track_source.Apply(*file, plan, timecodes, [&](std::vector<AssDialogue *> const& outputs) {
		std::map<int, std::pair<AssDialogue*, AssDialogue*>> changed_boundaries;
		std::size_t offset = 0;
		for (auto const& replacement : replacements) {
			auto& previous = motion_track_current_groups.at(replacement.index);
			for (int id : previous)
				changed_boundaries.emplace(id, std::pair{outputs.at(offset), outputs.at(offset + replacement.count - 1)});
			previous.clear();
			for (std::size_t i = 0; i < replacement.count; ++i) {
				auto* output = outputs.at(offset + i);
				SubtitleGridFolding::StripMarkers(*file, *output);
				previous.push_back(output->Id);
			}
			offset += replacement.count;
		}
		auto boundary = [&](int id, bool last) -> AssDialogue* {
			if (auto const found = changed_boundaries.find(id); found != changed_boundaries.end())
				return last ? found->second.second : found->second.first;
			for (auto& line : file->Events)
				if (line.Id == id)
					return &line;
			throw std::logic_error("A tracked subtitle fold lost an unrelated boundary");
		};
		for (auto const& fold : folds) {
			auto* first = boundary(fold.first, false);
			auto* last = boundary(fold.last, true);
			SubtitleGridFolding::StripMarkers(*file, *first);
			SubtitleGridFolding::StripMarkers(*file, *last);
			if (first != last)
				SubtitleGridFolding::AddCopiedGroup(*file, *first, *last, fold.collapsed);
		}
		RebuildRows();
		selected_rows.clear();
		for (auto const* line : outputs)
			selected_rows.push_back(line->Row);
		std::ranges::sort(selected_rows);
		active_row = outputs.front()->Row;
		anchor_row = active_row;
		text_selection = {};
		RecordChange({}, AssFile::COMMIT_DIAG_TEXT | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_TIME,
					 _("Apply motion track"));
		if (previous_active != outputs.front()->Id)
			active_line_changed();
		selected_set_changed(); }, message);
}

void SubtitleDocument::ExportMotionTrackDebug(
	std::ostream& output, std::uint64_t identity, motion_track::ApplyPlanInput const& input,
	motion_track::MotionTrackApplyPlan const& plan, motion_track::MotionTrackSnapshot const *snapshot,
	std::string const& version) const {
	agi::ui::VerifyAccess();
	if (!MotionTrackSourceCurrent(identity, input.timecodes))
		throw std::invalid_argument(_("The subtitles or timecodes changed; re-run Analyze first."));
	motion_track::WriteMotionTrackDebugBundle(output, *file, motion_track_source.Targets(), input, plan, snapshot, version);
}

}
