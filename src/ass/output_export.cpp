#include "output_export.h"

#include "workspace.h"
#include "../ass_attachment.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_io_core.h"
#include "../ass_style.h"

#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace aegisub::ass {
namespace {
OutputStatus ClassifyOutput(AssDialogue const& row, SyntaxTree const& tree) {
	if (row.Comment) return OutputStatus::Comment;
	if (!row.Effect.get().empty()) return OutputStatus::Effect;
	for (auto const& tag : tree.Tags()) {
		auto def = Lookup(tree.Slice(tag.name));
		if (!def) return OutputStatus::Unsupported;
		if (def->name == "t" || def->motion_arguments != 0 || def->name == "movevc" || def->writes == field::Fade) return OutputStatus::Animation;
		if (def->writes == field::Karaoke) return OutputStatus::Karaoke;
		if (def->writes == field::Drawing) return OutputStatus::Drawing;
	}
	return OutputStatus::Unchanged;
}

// Mark both participants in every overlap, including unselected events.
// The longest preceding interval also catches a row nested in an earlier one.
std::vector<bool> IsolatedEvents(AssFile const& file) {
	struct Interval {
		int start, end;
		size_t ordinal;
	};
	std::vector<Interval> intervals;
	size_t ordinal = 0;
	for (auto const& row : file.Events) {
		++ordinal;
		if (!row.Comment && row.Start.GetMillisecond() < row.End.GetMillisecond())
			intervals.push_back({.start = row.Start.GetMillisecond(), .end = row.End.GetMillisecond(), .ordinal = ordinal});
	}
	std::ranges::sort(intervals, {}, &Interval::start);
	std::vector<bool> isolated(ordinal + 1);
	int latest_end = 0;
	for (size_t i = 0; i < intervals.size(); ++i) {
		auto const& interval = intervals[i];
		isolated[interval.ordinal] = interval.start >= latest_end && (i + 1 == intervals.size() || interval.end <= intervals[i + 1].start);
		latest_end = std::max(latest_end, interval.end);
	}
	return isolated;
}

bool SameStaticEvent(AssDialogue const& left, AssDialogue const& right) {
	auto boundary = left.End.GetMillisecond();
	return boundary == right.Start.GetMillisecond() && boundary % 10 == 0 && left.Layer == right.Layer && left.Margin == right.Margin &&
		   left.Actor == right.Actor && left.Style == right.Style && left.ExtradataIds.get().empty() && right.ExtradataIds.get().empty();
}
}

bool SameScript(AssFile const& expected, AssFile const& actual) {
	auto event = [](AssDialogue const& a, AssDialogue const& b) {
		return a.Start.GetMillisecond() == b.Start.GetMillisecond() && a.End.GetMillisecond() == b.End.GetMillisecond() &&
			   a.Layer == b.Layer && a.Margin == b.Margin && a.Comment == b.Comment && a.Actor == b.Actor && a.Style == b.Style &&
			   a.Effect == b.Effect && a.Text == b.Text && a.ExtradataIds == b.ExtradataIds;
	};
	auto extra = [](ExtradataEntry const& a, ExtradataEntry const& b) { return a.id == b.id && a.key == b.key && a.value == b.value; };
	auto attachment = [](AssAttachment const& a, AssAttachment const& b) { return a.Group() == b.Group() && a.GetEntryData() == b.GetEntryData(); };
	return std::ranges::equal(expected.Info, actual.Info, {}, &AssInfo::GetEntryData, &AssInfo::GetEntryData) &&
		   std::ranges::equal(expected.Styles, actual.Styles) && std::ranges::equal(expected.Events, actual.Events, event) &&
		   std::ranges::equal(expected.Extradata, actual.Extradata, extra) && std::ranges::equal(expected.Attachments, actual.Attachments, attachment);
}

OutputExport::OutputExport(AssFile& file, LineVersion version, std::vector<int> selected, ExportSettings settings)
	: version(version), selected(std::move(selected)), settings(std::move(settings)), original(std::make_shared<AssFile>(file)) {
	auto const& policy = this->settings;
	if (policy.targets.empty() || this->selected.empty() || policy.preset > OutputPreset::Consolidate)
		throw std::invalid_argument("invalid_preset");
	CheckOutputBudget(policy.budget, policy.preset == OutputPreset::Compact && !(policy.protected_sources & field::Blur));
	OutputOptions options;
	bool consolidate = policy.preset == OutputPreset::Consolidate;
	if (consolidate || policy.preset == OutputPreset::Compact) options.order = {OutputRank::Bytes, OutputRank::Editability};
	bool cleanup = policy.preset != OutputPreset::PreserveSources;
	EventCapture capture(file);
	for (auto target : policy.targets) {
		if (StaticCapability(target, StaticAction::Output) < Capability::Preview || std::ranges::count(policy.targets, target) != 1)
			throw TargetFailure("unsupported_target", target);
	}
	order.reserve(file.Events.size());
	rows.reserve(this->selected.size());
	auto isolated = consolidate && !policy.protected_sources ? IsolatedEvents(file) : std::vector<bool>{};
	AssDialogue const *previous = nullptr;
	size_t retained = 0;
	size_t ordinal = 0;
	for (auto const& line : file.Events) {
		++ordinal;
		order.push_back(line.Id);
		if (rows.size() == this->selected.size() || this->selected[rows.size()] != line.Id) {
			previous = nullptr;
			continue;
		}
		auto tree = ParseDialogueText(line.Text.get());
		auto& row = rows.emplace_back(OutputRow{.ordinal = ordinal, .start_ms = line.Start.GetMillisecond(),
			.end_ms = line.End.GetMillisecond(), .output_end_ms = line.End.GetMillisecond(), .before = tree->Source(), .after = tree->Source(), .status = ClassifyOutput(line, *tree)});
		if (row.status != OutputStatus::Unchanged || (!consolidate && tree->Tags().empty())) {
			previous = nullptr;
			continue;
		}
		auto identity = version;
		identity.line = line.Id;
		OutputGrant grant{.version = identity, .source = tree, .allowed = {.start = 0, .length = tree->Source().size()}, .protected_sources = policy.protected_sources, .remove_unused = cleanup, .simplify_axes = cleanup, .multiple_runs = true, .reuse_static = consolidate, .budget = policy.budget};
		grant.targets.reserve(policy.targets.size());
		for (auto target : policy.targets) grant.targets.push_back(capture.Capture(line, tree, target).context);
		try {
			auto copies = PreviewOutput(grant, identity, tree, options);
			row.candidates = copies.size();
			row.after = copies.front().tree->Source();
			row.error = copies.front().error;
			if (row.before != row.after) row.status = OutputStatus::Changed;
			if (!isolated.empty() && isolated[ordinal]) {
				if (previous && rows[retained].after == row.after && SameStaticEvent(*previous, line)) {
					auto& head = rows[retained];
					head.status = OutputStatus::Changed;
					head.output_end_ms = row.end_ms;
					row.status = OutputStatus::Merged;
					row.merged_into = head.ordinal;
				}
				else retained = rows.size() - 1;
				previous = &line;
			}
			else
				previous = nullptr;
		}
		catch (TargetFailure const& failure) {
			previous = nullptr;
			row.status = OutputStatus::Unsupported;
			row.failure = failure;
		}
		catch (std::invalid_argument const&) {
			previous = nullptr;
			row.status = OutputStatus::Unsupported;
		}
	}
	if (rows.size() != this->selected.size()) throw std::invalid_argument("invalid_selection");
}

void OutputExport::Publish(AssFile& live, LineVersion current, std::span<int const> selection, agi::fs::path const& path, std::stop_token stop) const {
	auto check = [&] {
		if (stop.stop_requested()) throw std::runtime_error("cancelled");
	};
	check();
	if (!agi::fs::HasExtension(path, "ass")) throw std::invalid_argument("expected_ass_path");
	if (current != version || !std::ranges::equal(selected, selection) || !std::ranges::equal(live.Events, order, {}, &AssDialogue::Id) ||
		live.GetTransientFonts() != original->GetTransientFonts() || !SameScript(*original, live)) throw std::invalid_argument("stale_source");
	AssFile staged(*original);
	size_t ordinal = 0, index = 0;
	for (auto it = staged.Events.begin(); it != staged.Events.end();) {
		auto event = it++;
		++ordinal;
		if (index == rows.size() || rows[index].ordinal != ordinal) continue;
		auto const& row = rows[index++];
		if (row.status == OutputStatus::Merged)
			staged.Events.erase_and_dispose(event, [](AssDialogue *removed) { delete removed; });
		else {
			event->Text = row.after;
			event->End = row.output_end_ms;
		}
	}
	auto dir = path.parent_path() / agi::fs::UniquePath(".ass-export-%%%%%%%%%%%%%%%%");
	auto temp = dir / "copy.ass";
	if (!std::filesystem::create_directory(dir)) throw std::runtime_error("temporary_directory_conflict");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove(temp, ec);
		if (ec) LOG_W("ass/export") << ec.message();
		std::filesystem::remove(dir, ec);
		if (ec) LOG_W("ass/export") << ec.message();
	});
	WriteAssFileForCore(&staged, temp, {}, "UTF-8", {.write_extradata = true});
	check();
	auto loaded = ReadAssFileForCore(temp, "UTF-8");
	if (!SameScript(staged, loaded)) throw std::runtime_error("output_roundtrip_changed");
	// Dialogue IDs are local to each parsed document. Match by verified order.
	EventCapture capture(loaded);
	auto output = loaded.Events.begin();
	index = ordinal = 0;
	for (auto const& source : original->Events) {
		check();
		++ordinal;
		auto row = index < rows.size() && rows[index].ordinal == ordinal ? &rows[index++] : nullptr;
		bool merged = row && row->status == OutputStatus::Merged;
		auto const& event = merged ? *std::prev(output) : *output++;
		if (!row || (!merged && row->status != OutputStatus::Changed)) continue;
		auto a = ParseDialogueText(source.Text.get()), b = ParseDialogueText(event.Text.get());
		for (auto target : settings.targets) {
			auto context = capture.Capture(event, b, target).context;
			auto error = VerifyOutput(a, b, context);
			if (error > settings.budget.limit) throw TargetFailure("output_budget_exceeded", target);
		}
	}
	auto input = agi::io::Open(temp, true);
	std::array<char, 65536> buffer;
	auto result = agi::io::PublishNew(path, [&]() -> std::span<char const> {
		check();
		input->read(buffer.data(), buffer.size());
		if (input->bad() || (input->fail() && !input->eof())) throw std::runtime_error("output_read_failed");
		return {buffer.data(), static_cast<size_t>(input->gcount())};
	});
	if (result.error) throw std::system_error(result.error, "publish_output");
}
}