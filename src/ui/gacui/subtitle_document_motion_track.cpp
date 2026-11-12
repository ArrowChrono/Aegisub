#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "motion_track/debug_bundle.h"
#include "translation_service.h"
#include "save_every_change.h"
#include "options.h"
#include "ui_dispatch.h"
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <type_traits>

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
	auto prepared = motion_track_source.Prepare(*file, plan, timecodes, message);
	if (!prepared)
		return false;
	auto& candidate = prepared->Candidate();
	auto const& outputs = prepared->Outputs();
	auto next_groups = motion_track_current_groups;
	std::map<int, std::pair<AssDialogue *, AssDialogue *>> changed_boundaries;
	std::size_t offset = 0;
	for (auto const& replacement : replacements) {
		auto& previous = next_groups.at(replacement.index);
		for (int id : previous)
			changed_boundaries.emplace(id, std::pair{outputs.at(offset), outputs.at(offset + replacement.count - 1)});
		previous.clear();
		for (std::size_t i = 0; i < replacement.count; ++i) {
			auto *output = outputs.at(offset + i);
			SubtitleGridFolding::StripMarkers(candidate, *output);
			previous.push_back(output->Id);
		}
		offset += replacement.count;
	}
	auto boundary = [&](int id, bool last) -> AssDialogue * {
		if (auto const found = changed_boundaries.find(id); found != changed_boundaries.end())
			return last ? found->second.second : found->second.first;
		for (auto& line : candidate.Events)
			if (line.Id == id)
				return &line;
		throw std::logic_error("A tracked subtitle fold lost an unrelated boundary");
	};
	for (auto const& fold : folds) {
		auto *first = boundary(fold.first, false);
		auto *last = boundary(fold.last, true);
		SubtitleGridFolding::StripMarkers(candidate, *first);
		SubtitleGridFolding::StripMarkers(candidate, *last);
		if (first != last)
			SubtitleGridFolding::AddCopiedGroup(candidate, *first, *last, fold.collapsed);
	}
	std::vector<std::pair<AssDialogue *, boost::flyweight<std::string>>> preview_restores;
	for (auto const& preview : font_preview_lines) {
		if (std::ranges::find(rows, preview.line) == rows.end() || preview.line->Id != preview.line_id || preview.line->Text.get() != preview.rendered)
			continue;
		for (auto& line : candidate.Events)
			if (line.Id == preview.line_id) {
				line.Text = preview.pristine;
				preview_restores.emplace_back(preview.line, line.Text);
				break;
			}
	}
	int const type = candidate.PrepareCommit(AssFile::COMMIT_DIAG_TEXT | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_TIME);
	int const next_active = outputs.front()->Row;
	candidate.Folding().EnsureVisible(next_active);
	std::vector<AssDialogue const *> next_rows;
	next_rows.reserve(candidate.Events.size());
	for (auto const& line : candidate.Events)
		next_rows.push_back(prepared->LiveLine(&line));
	std::vector<int> next_selected;
	next_selected.reserve(outputs.size());
	SubtitleHistoryBookmark next_bookmark;
	next_bookmark.active_line_id = outputs.front()->Id;
	for (auto const *output : outputs) {
		next_selected.push_back(output->Row);
		next_bookmark.selected_line_ids.push_back(output->Id);
	}
	std::ranges::sort(next_selected);
	auto previous_bookmark = CaptureBookmark();
	if (!font_preview_lines.empty() && text_selection.insertion_point == font_preview_rendered_selection.insertion_point && text_selection.selection_start == font_preview_rendered_selection.selection_start && text_selection.selection_end == font_preview_rendered_selection.selection_end) {
		previous_bookmark.insertion_point = font_preview_selection.insertion_point;
		previous_bookmark.selection_start = font_preview_selection.selection_start;
		previous_bookmark.selection_end = font_preview_selection.selection_end;
	}
	auto next_navigation = selection_navigation;
	if (!restoring_selection_navigation) {
		next_navigation.RecordTransition(navigation_active_id, previous_bookmark.active_line_id);
		next_navigation.RecordTransition(previous_bookmark.active_line_id, next_bookmark.active_line_id);
	}
	auto next_anchor = pinned_selection_anchor;
	next_anchor.Refresh([&](int id) -> std::optional<int> {
		for (auto const& line : candidate.Events)
			if (line.Id == id)
				return line.Row;
		return {};
	});
	std::unique_ptr<SubtitleHistory> next_history;
	auto *history_owner = history.get();
	int commit = -1;
	if (!history_owner) {
		next_history = std::make_unique<SubtitleHistory>();
		next_history->Record(*file, {.message = "", .commit_id = &commit, .single_line = nullptr, .type = AssFile::COMMIT_NEW, .changed_lines = {}}, [&] { return previous_bookmark; }, HistoryLimit(), SubtitleHistory::EmptyDialoguePolicy::Preserve, SubtitleHistory::EmptyStylePolicy::Preserve);
		next_history->MarkSaved(next_history->CurrentRevision());
		history_owner = next_history.get();
		commit = -1;
	}
	auto const description = _("Apply motion track");
	AssFileCommit const details{.message = description, .commit_id = &commit, .single_line = nullptr, .type = type, .changed_lines = {}};
	auto prepared_history = history_owner->PrepareRecord(candidate, details, [&] { return next_bookmark; }, HistoryLimit(), SubtitleHistory::EmptyDialoguePolicy::Preserve, SubtitleHistory::EmptyStylePolicy::Preserve, &previous_bookmark);
	prepared->Finalize(timecodes);
	std::optional<SaveEveryChange::PreparedRevision> save_revision;
	if (save_every_change)
		save_revision.emplace(save_every_change->PrepareRevision());
	int const previous_active = ActiveLine() ? ActiveLine()->Id : -1;
	motion_track_applying = true;
	auto retire = agi::make_scope_exit([this] {
		motion_track_applying = false;
		if (motion_track_clear_pending) {
			motion_track_clear_pending = false;
			ClearMotionTrackSource();
		}
	});
	prepared->Install();
	for (auto& [line, text] : preview_restores)
		line->Text.swap(text);
	history_owner->InstallRecord(std::move(prepared_history));
	if (next_history)
		history = std::move(next_history);
	rows.swap(next_rows);
	selected_rows.swap(next_selected);
	motion_track_current_groups.swap(next_groups);
	static_assert(std::is_nothrow_move_assignable_v<selection_navigation_history::History>);
	selection_navigation = std::move(next_navigation);
	pinned_selection_anchor = next_anchor;
	navigation_active_id = next_bookmark.active_line_id;
	active_row = next_active;
	anchor_row = next_active;
	text_selection = {};
	font_preview_lines.clear();
	text_commit_id = timing_commit_id = metadata_commit_id = -1;
	automatic_save_deferred = false;
	++revision;
	++committed_revision;
	if (save_revision)
		save_revision->Install();
	save_revision.reset();
	try {
		if (save_every_change)
			save_every_change->ApplyCompletedWrites();
		file->PublishCommit(details, false);
		content_changed();
		commit_details({.type = type, .single_line = nullptr, .changed_lines = {}});
		if (CanSave() && config::opt && OPT_GET("App/Auto/Save on Every Change")->GetBool()) {
			if (!save_every_change)
				save_every_change = std::make_unique<SaveEveryChange>(*this);
			save_every_change->Queue();
		}
		if (previous_active != next_bookmark.active_line_id)
			active_line_changed();
		selected_set_changed();
	}
	catch (...) {
		throw motion_track::MotionTrackApplyPublicationError(std::current_exception());
	}
	return true;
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
