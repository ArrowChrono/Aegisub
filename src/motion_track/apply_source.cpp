#include "apply_source.h"
#include "../video_analysis/auto_blur.h"

#include "../ass_attachment.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_style.h"
#include "../ass_time_projection.h"
#include "../subtitle_grid_folding.h"

#include <algorithm>
#include <utility>
#include <map>

namespace aegisub::motion_track {

void MotionTrackApplySource::Capture(AssFile const& file,
									 std::vector<AssDialogue *> const& targets,
									 agi::vfr::Framerate const& timecodes, int video_frame_count) {
	Clear();
	*snapshot_ = CaptureMotionTrackSource(file, targets, timecodes, video_frame_count);
	for (auto const& line : snapshot_->lines) binding_ids_.push_back(line.id);
	for (auto *line : targets) {
		originals_.push_back(std::make_unique<AssDialogue>(*line));
		current_lines_.push_back({line});
	}
}

std::vector<AssDialogue *> MotionTrackApplySource::OriginalLines() const {
	std::vector<AssDialogue *> lines;
	if (!applied_)
		for (auto const& group : current_lines_) lines.push_back(group.front());
	return lines;
}

bool MotionTrackApplySource::Unbind(AssFile& file, int line_id, agi::vfr::Framerate const& timecodes) {
	if (applied_ || !MotionTrackTimecodesMatch(*snapshot_, timecodes)) return false;
	std::string message;
	auto remaining = ResolveMotionTrackSourceLines(file, *snapshot_, message);
	if (!std::erase_if(remaining, [line_id](auto const *line) { return line->Id == line_id; })) return false;

	// Recapture dependencies and renew every planner identity, including for a
	// plan that omitted the removed line outside its tracking interval.
	MotionTrackApplySource next;
	if (!remaining.empty()) next.Capture(file, remaining, timecodes, snapshot_->video_frame_count);
	*this = std::move(next);
	return true;
}

bool MotionTrackApplySource::RefreshLayout(AssFile const& file,
	std::vector<AssDialogue *> const& targets, agi::vfr::Framerate const& timecodes,
	std::optional<FrameInterval> coverage) {
	if (applied_ || targets.empty() || targets.size() != snapshot_->lines.size()
		|| snapshot_->script.file_identity != reinterpret_cast<std::uintptr_t>(&file)
		|| !MotionTrackTimecodesMatch(*snapshot_, timecodes))
		return false;
	std::size_t index = 0;
	for (auto const& line : file.Events) {
		if (&line != targets[index]) continue;
		auto const& original = snapshot_->lines[index];
		if (line.Comment || !original.SameIdentity(line) || line.Row != original.row
			|| line.Layer != original.layer || line.Actor.get() != original.actor
			|| line.Effect.get() != original.effect || line.ExtradataIds.get() != original.extradata_ids)
			return false;
		bool const start_changed = line.Start.GetMillisecond() != original.start_ms;
		bool const end_changed = line.End.GetMillisecond() != original.end_ms;
		if (start_changed || end_changed) {
			auto const [start, end] = GetAssDialogueTimesForOutput(line.Start, line.End, AssTimeOutputMode::LegacyRounding);
			int const first = timecodes.FrameAtTime(start, agi::vfr::Time::START);
			int const last = timecodes.FrameAtTime(end, agi::vfr::Time::END);
			if (end <= start || first < 0 || last < first || last >= snapshot_->video_frame_count) return false;
			// One-way tracking preserves the untouched prefix or suffix outside the tracked arm.
			if (coverage && (last < coverage->first || first > coverage->last
				|| (start_changed && first < coverage->first) || (end_changed && last > coverage->last))) {
				return false;
			}
		}
		if (++index == targets.size()) break;
	}
	if (index != targets.size()) return false;

	// Keep the previous originals alive until all new identities are allocated.
	// An outstanding plan borrows those identities and must fail Prepare.
	MotionTrackApplySource next;
	next.Capture(file, targets, timecodes, snapshot_->video_frame_count);
	if (next.snapshot_->script.script_info_entries != snapshot_->script.script_info_entries) return false;
	for (auto const& [ref, style] : next.snapshot_->script.styles)
		if (!style && !ref.name.empty() && (ref.lookup == ass::EditStyleKey::Lookup::Source || ref.lookup == ass::EditStyleKey::Lookup::Reset)) return false;
	*this = std::move(next);
	return true;
}

std::optional<size_t> MotionTrackApplySource::BoundIndex(AssDialogue const *line) const {
	for (size_t index = 0; index < current_lines_.size(); ++index)
		if (std::ranges::find(current_lines_[index], line) != current_lines_[index].end()) return index;
	return std::nullopt;
}

void MotionTrackApplySource::Clear() {
	*snapshot_ = {};
	binding_ids_.clear();
	originals_.clear();
	current_lines_.clear();
	applied_ = false;
}

std::vector<AssDialogue *> MotionTrackApplySource::Targets() const {
	std::vector<AssDialogue *> targets;
	targets.reserve(originals_.size());
	for (auto const& line : originals_)
		targets.push_back(line.get());
	return targets;
}

bool MotionTrackApplySource::ContinueTargetsMatch(
	std::vector<AssDialogue *> const& targets) const {
	// An explicit Analyze after Apply starts a new subtitle baseline. Reusing
	// the old origin with already transformed text would apply motion twice.
	return !applied_ && MotionTrackContinueTargetsMatch(*snapshot_, targets);
}

struct MotionTrackApplySource::PreparedApply::State {
	MotionTrackApplySource *source = nullptr;
	int baseline_id = 0;
	AssFile *live = nullptr;
	AssFile candidate;
	std::map<AssDialogue const *, AssDialogue *> live_lines;
	std::vector<AssDialogue *> outputs;
	std::vector<AssDialogue *> order;
	std::vector<AssDialogue *> removed;
	std::vector<std::vector<AssDialogue *>> groups;
	std::unique_ptr<MotionTrackSourceSnapshot> snapshot;
	bool finalized = false;
	bool installed = false;
};

MotionTrackApplySource::PreparedApply::PreparedApply() : state(std::make_unique<State>()) {}
MotionTrackApplySource::PreparedApply::~PreparedApply() {
	if (state->installed)
		for (auto *line : state->removed)
			delete line;
}
AssFile& MotionTrackApplySource::PreparedApply::Candidate() { return state->candidate; }
std::vector<AssDialogue *> const& MotionTrackApplySource::PreparedApply::Outputs() const { return state->outputs; }
AssDialogue *MotionTrackApplySource::PreparedApply::LiveLine(AssDialogue const *line) const {
	if (auto const found = state->live_lines.find(line); found != state->live_lines.end())
		return found->second;
	throw std::logic_error("A prepared Motion Track line has no live identity");
}

std::unique_ptr<MotionTrackApplySource::PreparedApply> MotionTrackApplySource::Prepare(
	AssFile& file, MotionTrackApplyPlan const& plan, agi::vfr::Framerate const& timecodes, std::string& message, ApplyDiagnostic *failure) {
	if (!plan.can_publish()) {
		if (failure) *failure = plan.diagnostic;
		message = plan.has_mutations() ? plan.publication_error : plan.message;
		return {};
	}
	return Stage(file, plan, timecodes, message, failure);
}

std::unique_ptr<AssFile> MotionTrackApplySource::PreviewCopy(AssFile& file, MotionTrackApplyPlan const& plan,
	agi::vfr::Framerate const& timecodes, std::vector<AssDialogue *>& outputs) {
	std::string message;
	auto staged = Stage(file, plan, timecodes, message);
	if (!staged) {
		return {};
	}
	auto copy = std::make_unique<AssFile>();
	copy->swap(staged->Candidate());
	outputs = std::move(staged->state->outputs);
	return copy;
}

std::unique_ptr<MotionTrackApplySource::PreparedApply> MotionTrackApplySource::Stage(
	AssFile& file, MotionTrackApplyPlan const& plan, agi::vfr::Framerate const& timecodes, std::string& message, ApplyDiagnostic *failure) {
	if (!MotionTrackSourceIsCurrent(file, *snapshot_, timecodes)) {
		if (failure) *failure = {.reason = ApplyFailure::StaleSource};
		message = "The subtitles or timecodes changed; re-run Analyze first.";
		return {};
	}
	if (!plan.has_mutations()) {
		if (failure) *failure = plan.diagnostic;
		message = plan.message;
		return {};
	}
	if (failure) *failure = {};
	auto prepared = std::make_unique<PreparedApply>();
	auto& state = *prepared->state;
	state.source = this;
	// Capture gives every private baseline copy a fresh ID, even for unchanged live rows.
	state.baseline_id = originals_.front()->Id;
	state.live = &file;
	state.candidate.Info = file.Info;
	state.candidate.Attachments = file.Attachments;
	state.candidate.Properties = file.Properties;
	state.candidate.transient_fonts = file.transient_fonts;
	for (auto const& style : file.Styles)
		state.candidate.Styles.push_back(*new AssStyle(style));
	state.candidate.Extradata = file.Extradata;
	state.candidate.next_extradata_id = file.next_extradata_id;
	state.candidate.InheritFoldingView(file);
	std::map<AssDialogue *, AssDialogue *> candidates;
	for (auto& line : file.Events) {
		auto candidate = std::make_unique<AssDialogue>(static_cast<AssDialogueBase const&>(line));
		candidates.emplace(&line, candidate.get());
		state.live_lines.emplace(candidate.get(), &line);
		state.candidate.Events.push_back(*candidate.release());
	}
	state.groups.resize(current_lines_.size());
	for (std::size_t i = 0; i < current_lines_.size(); ++i)
		for (auto *line : current_lines_[i])
			state.groups[i].push_back(candidates.at(line));
	std::vector<bool> touched(originals_.size());
	for (auto const& line : plan.lines) {
		auto const found = std::ranges::find_if(originals_, [&](auto const& candidate) { return candidate.get() == line.source; });
		if (found == originals_.end() || (*found)->Id != line.source_id || line.parts.empty()) {
			if (failure) *failure = {.reason = ApplyFailure::Baseline};
			message = "The apply plan does not match the captured subtitle baseline.";
			return {};
		}
		auto const index = static_cast<std::size_t>(found - originals_.begin());
		if (touched[index]) {
			if (failure) *failure = {.reason = ApplyFailure::Duplicate, .line = index};
			message = "The apply plan contains a duplicate source line.";
			return {};
		}
		touched[index] = true;
		auto& previous = state.groups[index];
		// Only the live group occupies the source's place in document order.
		// Exclude its old split rows from overlap checks on reapplication.
		auto const anchor = std::next(state.candidate.Events.iterator_to(*previous.back()));
		for (auto *candidate : previous) {
			state.removed.push_back(prepared->LiveLine(candidate));
			state.candidate.Events.erase(state.candidate.Events.iterator_to(*candidate));
			state.live_lines.erase(candidate);
			delete candidate;
		}
		std::vector<AssDialogue *> next;
		std::optional<int> fill_layer;
		for (auto const& part : line.parts) {
			auto insert = [&](std::string const& text, int layer) {
				auto output = std::make_unique<AssDialogue>(*line.source);
				output->Start = part.start_ms;
				output->End = part.end_ms;
				output->Text = text;
				output->Layer = layer;
				next.push_back(output.get());
				state.outputs.push_back(output.get());
				state.live_lines.emplace(output.get(), output.get());
				state.candidate.Events.insert(anchor, *output.release());
			};
			insert(part.text, line.source->Layer);
			if (part.fill_text) {
				if (!fill_layer)
					fill_layer = video_analysis::PlanLayers(state.candidate, *next.back(), true,
						{{line.source->Start, line.source->End}}).fill;
				insert(*part.fill_text, fill_layer.value());
			}
		}
		previous = std::move(next);
	}
	return prepared;
}

void MotionTrackApplySource::PreparedApply::Finalize(agi::vfr::Framerate const& timecodes) {
	if (state->installed || state->finalized)
		throw std::logic_error("A Motion Track transaction can only be finalized once");
	std::vector<AssDialogue *> current;
	auto groups = state->groups;
	for (auto& group : groups)
		for (auto *& line : group) {
			current.push_back(line);
			line = LiveLine(line);
		}
	auto snapshot = std::make_unique<MotionTrackSourceSnapshot>(CaptureMotionTrackSource(state->candidate, current, timecodes, state->source->snapshot_->video_frame_count));
	snapshot->script.file_identity = reinterpret_cast<std::uintptr_t>(state->live);
	for (size_t i = 0; i < current.size(); ++i)
		snapshot->lines[i].identity = reinterpret_cast<std::uintptr_t>(LiveLine(current[i]));
	std::vector<AssDialogue *> order;
	for (auto& line : state->candidate.Events)
		order.push_back(LiveLine(&line));
	state->candidate.Folding().RemapPreparedRows([this](AssDialogue *line) { return LiveLine(line); });
	state->groups.swap(groups);
	state->order.swap(order);
	state->snapshot = std::move(snapshot);
	state->finalized = true;
}

void MotionTrackApplySource::PreparedApply::Install() {
	if (!state->finalized || state->installed)
		throw std::logic_error("A Motion Track transaction must be finalized before installation");
	if (state->source->originals_.empty() || state->source->originals_.front()->Id != state->baseline_id)
		throw std::logic_error("The Motion Track binding changed before installation");
	for (auto& candidate : state->candidate.Events) {
		auto *live = LiveLine(&candidate);
		if (live != &candidate) {
			live->Row = candidate.Row;
			live->ExtradataIds.swap(candidate.ExtradataIds);
		}
	}
	state->live->Events.clear();
	for (auto *line : state->order) {
		if (line->is_linked())
			line->unlink();
		state->live->Events.push_back(*line);
	}
	state->live->InstallMotionTrackMetadata(state->candidate);
	state->source->current_lines_.swap(state->groups);
	state->source->snapshot_.swap(state->snapshot);
	state->source->applied_ = true;
	state->installed = true;
}

bool MotionTrackApplySource::Apply(AssFile& file, MotionTrackApplyPlan const& plan,
								   agi::vfr::Framerate const& timecodes,
								   std::function<void(std::vector<AssDialogue *> const&)> const& publish,
								   std::string& message) {
	auto prepared = Prepare(file, plan, timecodes, message);
	if (!prepared)
		return false;
	prepared->Candidate().PrepareCommit(AssFile::COMMIT_DIAG_TEXT | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_TIME);
	prepared->Finalize(timecodes);
	prepared->Install();
	try {
		publish(prepared->Outputs());
	}
	catch (...) {
		throw MotionTrackApplyPublicationError(std::current_exception());
	}
	return true;
}

} // namespace aegisub::motion_track
