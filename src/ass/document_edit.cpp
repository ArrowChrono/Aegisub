#include "document_edit.h"
#include "edit_source.h"
#include "geometry_source.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_style_resolution.h"
#include "../ass_time_projection.h"
#include <algorithm>
#include <iterator>

namespace aegisub::ass {
namespace {
template <class Swap>
void PublishEdit(AssFile& file, std::string const& label, int type, AssDialogueCommitSpan changed, int& id, Swap swap_state, AssDialogue *single_line = nullptr, int amend_id = -1) {
	id = -1;
	// SubtitleHistory skips empty descriptions once a baseline exists.
	if (label.empty()) throw std::invalid_argument("missing_undo_description");
	AssFileCommit commit{.message = label, .commit_id = &id, .single_line = single_line, .type = file.PrepareCommit(type), .changed_lines = changed};
	swap_state();
	id = amend_id;
	try {
		file.PublishCommit(commit);
	}
	catch (...) {
		// SubtitleHistory sets the id on installation. Observer failures after
		// that point must leave the live document consistent with history.
		if (id == amend_id) {
			id = -1;
			swap_state();
		}
		throw;
	}
}
}

FoldRollback::FoldRollback(AssFile& file) : view(file.Folding()) {
	for (auto& line : file.Events)
		if (!line.ExtradataIds.get().empty()) references.emplace_back(&line, line.ExtradataIds);
}

void FoldRollback::Restore(AssFile& file) {
	for (auto& [line, ids] : references) line->ExtradataIds.swap(ids);
	int row = 0;
	for (auto& line : file.Events) line.Row = row++;
	file.Folding() = std::move(view);
}

void PublishDialogueText(AssFile& file, AssDialogue& line, std::string const& text, std::string const& label, int& revision, int amend_id) {
	decltype(line.Text) replacement(text);
	AssDialogue const *changed[] = {&line};
	PublishEdit(file, label, AssFile::COMMIT_DIAG_TEXT, changed, revision, [&] { line.Text.swap(replacement); }, &line, amend_id);
}

AssDialogue StageDialogue(AssDialogue const& source, std::string const& text, std::optional<std::pair<int, int>> output_ms) {
	AssDialogueBase staged = source;
	staged.Text = text;
	if (output_ms) {
		auto const [start, end] = GetAssDialogueTimesForOutput(output_ms->first, output_ms->second, AssTimeOutputMode::LegacyRounding);
		staged.Start = start;
		staged.End = end;
	}
	return AssDialogue(staged);
}

EditLine::EditLine(AssDialogue const& line)
: identity(reinterpret_cast<std::uintptr_t>(&line)), id(line.Id), row(line.Row), comment(line.Comment), layer(line.Layer),
  margins(line.Margin), start_ms(line.Start.GetMillisecond()), end_ms(line.End.GetMillisecond()), style(line.Style.get()),
  actor(line.Actor.get()), effect(line.Effect.get()), extradata_ids(line.ExtradataIds.get()), text(line.Text.get()) {}

bool EditLine::SameIdentity(AssDialogue const& line) const {
	return identity == reinterpret_cast<std::uintptr_t>(&line) && id == line.Id;
}

bool EditLine::Matches(AssDialogue const& line) const {
	return SameIdentity(line) && line.Row == row && line.Comment == comment && line.Layer == layer
		&& line.Margin == margins && line.Start.GetMillisecond() == start_ms && line.End.GetMillisecond() == end_ms
		&& line.Style.get() == style && line.Actor.get() == actor && line.Effect.get() == effect
		&& line.ExtradataIds.get() == extradata_ids && line.Text.get() == text;
}

std::set<EditStyleKey> GeometryStyleKeys(std::span<AssDialogue const *const> lines) {
	using enum EditStyleKey::Lookup;
	std::set<EditStyleKey> keys;
	for (auto const *line : lines) {
		if (!line) continue;
		for (auto lookup : {Source, LibassEvent, VSFilterEvent})
			keys.insert({.name = line->Style.get(), .lookup = lookup});
		VisitGeometryResets(line->Text.get(), [&](std::string_view name) {
			for (auto lookup : {Source, Reset, VSFilterReset})
				keys.insert({.name = std::string(name), .lookup = lookup});
		});
	}
	return keys;
}

namespace {
auto StyleLookup(AssFile const& file) {
	// The graph also serves mutable style editors. Keep it local and expose
	// only read-only definitions while capturing or comparing a document.
	return [&file, graph = ass_style_resolution::BuildStyleDefinitions(const_cast<AssFile&>(file))](EditStyleKey const& key) -> AssStyle const * {
		using enum EditStyleKey::Lookup;
		if (key.lookup == Source) return ass_style_resolution::ResolveEventStyle(file, key.name);
		if (key.lookup == Reset) return ass_style_resolution::ResolveResetStyle(file, key.name);
		int index;
		if (key.lookup == VSFilterReset) {
			auto const found = graph.xy.find(key.name);
			if (found == graph.xy.end()) return nullptr;
			index = found->second.row;
		}
		else {
			auto const event = graph.Event(key.name);
			index = key.lookup == LibassEvent ? event.libass.row : event.xy.row;
		}
		return index < 0 ? nullptr : graph.styles.at(index).style;
	};
}
}

std::set<AssStyle const *> ReferencedGeometryStyles(AssFile const& file, std::span<AssDialogue const *const> lines) {
	auto const resolve = StyleLookup(file);
	std::set<AssStyle const *> referenced;
	for (auto const& key : GeometryStyleKeys(lines))
		if (auto const *style = resolve(key)) referenced.insert(style);
	return referenced;
}

EditScript::EditScript(AssFile const& file, std::span<AssDialogue const *const> lines)
: file_identity(reinterpret_cast<std::uintptr_t>(&file)) {
	script_info_entries.reserve(file.Info.size());
	for (auto const& info : file.Info) script_info_entries.push_back(info.GetEntryData());
	auto const resolve = StyleLookup(file);
	for (auto const& key : GeometryStyleKeys(lines)) {
		auto& saved = styles[key];
		if (auto const *style = resolve(key)) saved = *style;
	}
}

bool EditScript::Matches(AssFile const& file) const {
	if (file_identity != reinterpret_cast<std::uintptr_t>(&file) || file.Info.size() != script_info_entries.size()) return false;
	for (size_t i = 0; i < file.Info.size(); ++i)
		if (file.Info[i].GetEntryData() != script_info_entries[i]) return false;
	auto const resolve = StyleLookup(file);
	for (auto const& [key, saved] : styles) {
		auto const *live = resolve(key);
		if (static_cast<bool>(live) != saved.has_value()) return false;
		if (live && (*live != *saved || live->GetEntryData() != saved->GetEntryData())) return false;
	}
	return true;
}

static bool PreservesFontReferences(ass_style_resolution::StyleResolutionGraph const& before, int index, AssStyle const& replacement) {
	// xy assigns aliases when duplicate definitions differ. Changing only
	// the font cannot affect libass or the event lookup keys.
	AssFile styles;
	for (auto const& entry : before.styles)
		styles.Styles.push_back(*new AssStyle(entry.index == index ? replacement : *entry.style));
	auto after = ass_style_resolution::BuildStyleDefinitions(styles);
	if (before.xy == after.xy) return true;
	// An unused alias may appear or disappear. Only actual uses constrain the edit.
	for (auto const& use : before.usages) {
		auto result = after.Event(use.line->Style.get()).xy;
		if (use.kind == ass_style_resolution::StyleUsageKind::ResetTag) {
			if (use.raw_name.empty()) result.reason = ass_style_resolution::Reason::BareReset;
			else if (auto it = after.xy.find(use.raw_name); it != after.xy.end()) result = it->second;
			else result.reason = ass_style_resolution::Reason::EventFallback;
		}
		if (result != use.targets.xy) return false;
	}
	return true;
}

FontEdit::FontEdit(AssFile& file, LineVersion version, std::vector<Target> targets, std::vector<int> selected, std::string_view font) : version(version), targets(std::move(targets)), selected(std::move(selected)) {
	auto family = ParseAbsolute("fn", font).argument;
	if (this->targets.empty() || std::ranges::find(this->selected, version.line) == this->selected.end()) throw std::invalid_argument("outside_grant");
	auto graph = ass_style_resolution::BuildStyleResolutionGraph(file);
	auto active = std::ranges::find_if(graph.usages, [&](auto const& use) { return use.line->Id == version.line; });
	if (active == graph.usages.end()) throw std::invalid_argument("different_styles");
	for (auto target : this->targets) {
		if (std::ranges::count(this->targets, target) != 1) throw TargetFailure("duplicate_target", target);
		if (StaticCapability(target, StaticAction::Property) < Capability::Publish) throw TargetFailure("missing_style", target, field::Font);
		int row = target == Target::Libass ? active->targets.libass.row : active->targets.xy.row;
		if (row < 0 || (index >= 0 && index != row)) throw std::invalid_argument("different_styles");
		index = row;
	}
	references.resize(this->targets.size());
	Snapshot tree;
	for (auto const& use : graph.usages) {
		auto const& row = *use.line;
		bool reset = use.kind == ass_style_resolution::StyleUsageKind::ResetTag;
		if (!reset) {
			auto const& source = row.Text.get();
			tree = source.find('\\') == std::string::npos ? Snapshot{} : ParseDialogueText(source);
			if (tree && !HasOnlyExactResets(*tree)) throw TargetFailure("unknown_reset", this->targets.front(), field::Font);
		}
		for (size_t i = 0; i < this->targets.size(); ++i) {
			auto target = this->targets[i];
			auto match = target == Target::Libass ? use.targets.libass : use.targets.xy;
			if (match.reason == ass_style_resolution::Reason::Unknown) throw TargetFailure("unknown_reset", target, field::Font);
			if (match.row != index) continue;
			if (reset) {
				// Escapes and HTML comments can hide an otherwise exact source reset.
				auto view = TargetView(tree, target);
				auto const& tags = view->Tags();
				auto tag = std::ranges::lower_bound(tags, use.offset, {}, [](Tag const& item) { return item.argument.start; });
				if (tag == tags.end() || tag->argument.start != use.offset || tag->parent || view->Slice(tag->name) != "r") continue;
			}
			auto& group = references[i];
			if (group.empty() || group.back().id != row.Id)
				group.push_back({.id = row.Id, .line = use.line_number, .text = row.Text.get(), .style = row.Style.get(), .comment = row.Comment});
			if (reset) group.back().resets.push_back(use.offset);
		}
	}
	original = *std::next(file.Styles.begin(), index);
	staged = original;
	staged.font = family;
	staged.UpdateData();
	if (staged.font != family || staged.name != original.name) throw std::invalid_argument("invalid_family");
	if (!PreservesFontReferences(graph, index, staged)) throw std::invalid_argument("redirected_style");
}
bool FontEdit::Includes(StyleReference const& row) const { return !row.comment && std::ranges::find(selected, row.id) != selected.end(); }
bool FontEdit::Publish(AssFile& file, LineVersion current, std::span<Target const> models, std::span<int const> selection, std::string const& label) const {
	if (current != version || !std::ranges::equal(models, targets) || !std::ranges::equal(selection, selected)) return false;
	for (auto const& group : references)
		for (auto const& row : group)
			if (!Includes(row)) return false;
	try {
		FontEdit live(file, current, targets, selected, staged.font);
		if (live.index != index || live.references != references || live.original != original || live.original.GetEntryData() != original.GetEntryData()) return false;
	}
	catch (std::invalid_argument const&) {
		return false;
	}
	if (original.font == staged.font) return true;
	auto& style = *std::next(file.Styles.begin(), index);
	auto replacement = staged;
	int revision;
	PublishEdit(file, label, AssFile::COMMIT_STYLES, {}, revision, [&] { style.SwapFontState(replacement); });
	return true;
}

EditBatch::EditBatch(LineVersion version, std::vector<Target> targets) : version(version), targets(std::move(targets)) {}
EventModels EditBatch::Capture(EventCapture& capture, AssDialogue const& row, Snapshot const& tree) {
	if (failed) throw std::invalid_argument("failed_batch");
	failed = true;
	if (row.Comment || !tree || tree->Source() != row.Text.get()) throw std::invalid_argument("stale_source");
	if (tree->Blocks().empty()) throw std::invalid_argument("empty_scope");
	return capture.CaptureTargets(row, tree, targets);
}
void EditBatch::Append(EventModels events, std::string text) {
	entries.push_back({.events = std::move(events), .text = std::move(text)});
	failed = false;
}
PropertyPreview EditBatch::Property(AssFile& file, AssDialogue const& row, Snapshot const& tree, TextSpan text, std::string_view name, std::string_view argument) {
	EventCapture capture(file);
	return Property(capture, row, tree, text, name, argument);
}
PropertyPreview EditBatch::Property(EventCapture& capture, AssDialogue const& row, Snapshot const& tree, TextSpan text, std::string_view name, std::string_view argument) {
	auto events = Capture(capture, row, tree);
	auto def = Lookup(name);
	if (!def) throw std::invalid_argument("invalid_property");
	auto id = version;
	id.line = row.Id;
	PropertyGrant grant{.version = id, .source = tree, .allowed = text, .text = text, .name = std::string(name), .protected_fields = field::All & ~def->writes, .targets = TargetContexts(events)};
	auto preview = PreviewProperty(grant, id, tree, argument);
	Append(std::move(events), preview.candidate->Source());
	return preview;
}
BorderPreview EditBatch::Border(AssFile& file, AssDialogue const& row, Snapshot const& tree, BorderIntent intent, double value) {
	EventCapture capture(file);
	return Border(capture, row, tree, intent, value);
}
BorderPreview EditBatch::Border(EventCapture& capture, AssDialogue const& row, Snapshot const& tree, BorderIntent intent, double value) {
	auto events = Capture(capture, row, tree);
	auto id = version;
	id.line = row.Id;
	Fields writable = intent == BorderIntent::Both ? field::Border : intent == BorderIntent::Horizontal ? field::BorderX
																										: field::BorderY;
	BorderGrant grant{.version = id, .source = tree, .allowed = {.start = 0, .length = tree->Source().size()}, .text = tree->Blocks().back().span, .intent = intent, .protected_fields = field::All & ~writable, .targets = TargetContexts(events)};
	auto preview = PreviewBorder(grant, id, tree, intent, value);
	Append(std::move(events), preview.candidate->Source());
	return preview;
}
Snapshot EditBatch::BlurTransform(AssFile& file, AssDialogue const& row, Snapshot const& tree, std::string_view values) {
	EventCapture capture(file);
	auto events = Capture(capture, row, tree);
	auto id = version;
	id.line = row.Id;
	PropertyGrant grant{.version = id, .source = tree, .allowed = {.start = 0, .length = tree->Source().size()}, .text = tree->Blocks().back().span, .name = "blur", .action = StaticAction::BlurTransform, .protected_fields = field::All & ~field::Blur, .targets = TargetContexts(events)};
	auto candidate = PreviewBlurTransform(grant, id, tree, values);
	Append(std::move(events), candidate->Source());
	return candidate;
}
std::optional<PositionEdits> EditBatch::Positions(AssFile& file, AssDialogue const& row, Snapshot const& tree, size_t caret, LineVersion version, std::vector<Target> targets, PositionRefusal refusal) {
	EditBatch keep(version, targets), adopt(version, std::move(targets));
	EventCapture capture(file);
	auto events = keep.Capture(capture, row, tree);
	auto preview = PreviewPositions(tree, TargetContexts(events), caret, refusal);
	if (!preview) return {};
	keep.Append(events, std::move(preview->keep));
	adopt.Append(std::move(events), std::move(preview->adopt));
	return PositionEdits{.effective = preview->effective, .ignored = preview->ignored, .keep = std::move(keep), .adopt = std::move(adopt)};
}
EditBatch PlanScalars(AssFile& file, LineVersion version, std::vector<Target> targets, std::span<int const> selection,
					  std::span<ScalarGrant const> grants, std::span<ScalarRequest const> requests) {
	if (selection.empty() || selection.size() != requests.size() || grants.size() != requests.size() ||
		std::ranges::find(selection, version.line) == selection.end()) throw std::invalid_argument("outside_grant");
	EditBatch batch(version, std::move(targets));
	EventCapture capture(file);
	size_t i = 0;
	for (auto const& row : file.Events) {
		if (row.Id != selection[i]) continue;
		auto const& request = requests[i];
		auto const& grant = grants[i];
		auto current = version;
		current.line = row.Id;
		// Final-property grants are narrower than source edits.
		bool supported = request.name == "blur" || request.name == "bord" || request.name == "alpha";
		if (request.line != row.Id || grant.version != current || request.source != row.Text.get()) throw std::invalid_argument("stale_source");
		if (!supported || grant.name != request.name || grant.allowed != request.text) throw std::invalid_argument("outside_grant");
		batch.Property(capture, row, ParseDialogueText(request.source), request.text, request.name, request.argument);
		if (++i == requests.size()) return batch;
	}
	throw std::invalid_argument("invalid_selection");
}
bool EditBatch::Changed() const {
	return !failed && std::ranges::any_of(entries, [](auto const& entry) { return entry.events.front().tree->Source() != entry.text; });
}
std::optional<EditConflict> EditBatch::Publish(AssFile& file, LineVersion current, std::span<Target const> models, std::span<int const> selection, std::string const& label) const {
	if (failed || entries.empty() || current != version || !std::ranges::equal(models, targets) || selection.size() != entries.size() || std::ranges::find(selection, version.line) == selection.end()) return EditConflict{};
	EventCapture capture(file);
	std::vector<AssDialogue *> rows;
	std::vector<boost::flyweight<std::string>> replacements;
	size_t i = 0;
	for (auto& row : file.Events) {
		if (row.Id != selection[i]) continue;
		auto const& entry = entries[i];
		if (row.Comment) return EditConflict{};
		for (auto const& event : entry.events) {
			if (row.Id != event.id || row.Text.get() != event.tree->Source()) return EditConflict{};
			auto live = capture.Capture(row, event.tree, event.context.target);
			if (live != event) return EditConflict{.row = row.Row, .saved = event, .live = std::move(live)};
		}
		if (row.Text.get() != entry.text) {
			rows.push_back(&row);
			replacements.emplace_back(entry.text);
		}
		if (++i == entries.size()) break;
	}
	if (i != entries.size()) return EditConflict{};
	if (!rows.empty()) {
		int revision;
		PublishEdit(file, label, AssFile::COMMIT_DIAG_TEXT, rows, revision, [&] {
			for (size_t j = 0; j < rows.size(); ++j) rows[j]->Text.swap(replacements[j]);
		});
	}
	return {};
}
}
