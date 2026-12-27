#include "structured_edit.h"
#include "command_scan.h"
#include "../ass_compat.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/icu.h>
#include <libaegisub/unicode.h>
#include <libaegisub/string_utils.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace aegisub::ass {
static std::optional<PositionPreview> VerifyPosition(Evaluation const& evaluation, Context const& context, size_t caret, PositionRefusal refusal = PositionRefusal::Empty) {
	auto target = evaluation.target;
	auto reject = [&](char const *reason) -> std::optional<PositionPreview> {
		if (refusal == PositionRefusal::Explain) throw TargetFailure(reason, target, field::Position);
		return {};
	};
	if (StaticCapability(target, StaticAction::Position) < Capability::Preview || !evaluation.position || !evaluation.tree || evaluation.runs.empty()) return reject("unresolved_position");
	auto const& tree = *evaluation.tree;
	if (HasUnmodeledMarkup(target, tree)) return reject("unmodeled_markup");
	if (!tree.Diagnostics().empty()) return reject("invalid_syntax");
	auto const& tags = tree.Tags();
	size_t positions = 0;
	for (auto const& tag : tags) {
		auto name = tree.Slice(tag.name);
		if (name == "pos") {
			// Ignored positions bypass coordinate evaluation, but adopting one would
			// make both of its coordinates effective.
			if (tag.slots.size() != 2 || !ParseTagDecimal(tree.Slice(tag.slots[0])) || !ParseTagDecimal(tree.Slice(tag.slots[1]))) return reject("invalid_coordinates");
			++positions;
		}
		else if (name != "an" || tree.Slice(tag.argument).size() != 1 || tree.Slice(tag.argument).find_first_not_of("123456789") != std::string_view::npos)
			return reject("unsupported_command");
	}
	if (positions != 2) return reject("position_count");
	if (std::ranges::any_of(evaluation.operations, [](Operation const& op) { return op.binding != Binding::Exact; })) return reject("inexact_binding");
	// Retain comments and refuse mixed blocks where removing a tag could expose
	// additional slash-prefixed text or change a block's interpretation.
	for (auto const& block : tree.Blocks()) {
		if (block.kind == BlockKind::Text && tree.Slice(block.span).find('{') != std::string_view::npos) return reject("mixed_block");
		if (block.kind == BlockKind::Override && block.span.length > 2 && tree.Source()[block.span.start + 1] != '\\') return reject("mixed_block");
	}
	Issue const *duplicate = nullptr;
	for (auto const& issue : evaluation.issues) {
		if (issue.code == "occupied_position")
			duplicate = &issue;
		else if (issue.code != "occupied_alignment")
			return reject("other_diagnostics");
	}
	if (!duplicate || !duplicate->related || caret < duplicate->span.start || caret >= duplicate->span.End()) return reject("stale_source");
	auto ignored = duplicate->span;
	auto effective = *duplicate->related;
	auto keep = tree.Source();
	keep.erase(ignored.start, ignored.length);
	auto adopt = keep;
	adopt.replace(effective.start, effective.length, tree.Slice(ignored));
	auto verified = [&](std::string const& candidate, TextSpan expected) {
		auto after = Evaluate(ParseDialogueText(candidate), context);
		if (!after.tree->Diagnostics().empty() || !after.position || after.alignment.number != evaluation.alignment.number || after.runs.size() != evaluation.runs.size()) return false;
		if (std::ranges::any_of(after.issues, [](Issue const& issue) { return issue.code != "occupied_alignment"; })) return false;
		auto anchor = after.tree->Tags()[after.position->source].span;
		if (after.tree->Slice(anchor) != tree.Slice(expected)) return false;
		for (size_t i = 0; i < after.runs.size(); ++i)
			if (after.tree->Slice(after.runs[i].text) != tree.Slice(evaluation.runs[i].text)) return false;
		return true;
	};
	if (!verified(keep, effective) || !verified(adopt, ignored)) return reject("position_conflict");
	return PositionPreview{.effective = effective, .ignored = ignored, .keep = std::move(keep), .adopt = std::move(adopt)};
}

std::optional<PositionPreview> PreviewPositions(Snapshot const& tree, std::span<Context const> targets, size_t caret, PositionRefusal refusal) {
	CheckTargets(targets, StaticAction::Position);
	std::optional<PositionPreview> shared;
	for (auto const& context : targets) {
		auto preview = VerifyPosition(Evaluate(tree, context), context, caret, refusal);
		if (!preview) return {};
		if (shared && *shared != *preview) throw TargetFailure("position_conflict", context.target, field::Position);
		shared = std::move(preview);
	}
	return shared;
}

std::optional<PositionPreview> PreviewPosition(Evaluation const& evaluation, size_t caret) {
	return VerifyPosition(evaluation, {.target = evaluation.target, .event = {.alignment = evaluation.alignment.source ? std::nullopt : evaluation.alignment.number}}, caret);
}

std::optional<PositionPreview> PreviewPosition(Snapshot const& tree, Context const& context, size_t caret) {
	return VerifyPosition(Evaluate(tree, context), context, caret);
}

namespace {
std::string Format(std::string_view name, double number) {
	auto def = Lookup(name);
	if (!def || !def->Writable()) throw std::invalid_argument("unsupported_type");
	auto value = FormatValue(name, number);
	if (!value) throw std::invalid_argument("invalid_value");
	return *value;
}
}
bool TagQuery::Matches(SyntaxTree const& tree, Tag const& tag) const {
	return tree.Blocks()[tag.block].kind == BlockKind::Override && (!block || tag.block == *block) && (!nested || tag.parent.has_value() == *nested) && (!name || tree.Slice(tag.name) == *name);
}

std::optional<TagHandle> FindTag(Snapshot const& tree, TagQuery const& query) {
	if (!tree) throw std::invalid_argument("missing_snapshot");
	for (size_t i = 0; i < tree->Tags().size(); ++i) {
		if (query.Matches(*tree, tree->Tags()[i])) return TagHandle{.tree = tree, .index = i};
	}
	return {};
}

std::string PreviewScalar(ScalarGrant const& grant, LineVersion current, Snapshot const& live, TagHandle const& requested, double value) {
	if (grant.version != current || !live || live != requested.tree) throw std::invalid_argument("stale_source");
	if (requested.index >= live->Tags().size()) throw std::invalid_argument("foreign_node");
	auto const& tag = live->Tags()[requested.index];
	auto span = grant.allowed;
	if (span.start > live->Source().size() || span.length > live->Source().size() - span.start ||
		tag.value.digits.start < span.start || tag.value.digits.End() > span.End() || live->Slice(tag.name) != grant.name)
		throw std::invalid_argument("outside_grant");
	StructuredEdit edit(live);
	edit.SetValue(requested, value);
	return edit.Apply();
}

namespace {
// A closed grammar makes every non-border property invariant by construction.
// Comments may surround the override, but no second text run can share its scope.
Run StaticBorderRun(Snapshot const& tree, Context const& context) {
	auto const& tags = tree->Tags();
	if (tags.size() != 2 || tree->Slice(tags[0].name) != "bord" || tree->Slice(tags[1].name) != "xbord" ||
		tags[0].block != tags[1].block || !tags[0].editable || !tags[1].editable || !tree->Diagnostics().empty())
		throw std::invalid_argument("unsupported_border_scope");
	auto block = tree->Blocks().at(tags[0].block).span;
	if (block.start + 1 != tags[0].span.start || tags[1].span.End() + 1 != block.End())
		throw std::invalid_argument("unsupported_border_scope");
	auto line = Evaluate(tree, context);
	if (line.runs.size() != 1 || line.runs.front().text.start < block.End() || !line.issues.empty() ||
		std::ranges::any_of(line.operations, [](auto const& op) { return op.binding != Binding::Exact || op.transform; }))
		throw std::invalid_argument("unsupported_border_scope");
	auto const& run = line.runs.front();
	if (run.timed || !run.x.number || !run.y.number || run.x.source != 1 || run.y.source != 0 ||
		*run.y.number != *tags[0].value.number || run.x.number != tags[1].value.number)
		throw std::invalid_argument("unverified_border");
	return run;
}
}

BorderPreview PreviewBorder(BorderGrant const& grant, LineVersion current, Snapshot const& live, BorderIntent intent, double value) {
	if (!live || grant.version != current || grant.source != live) throw std::invalid_argument("stale_source");
	CheckTargets(grant.targets, StaticAction::Border);
	std::vector<Run> originals;
	for (auto const& context : grant.targets) {
		if (HasUnmodeledMarkup(context.target, *live)) throw TargetFailure("unmodeled_markup", context.target);
		if (!agi::util::strings::iequals(context.scaled_border_and_shadow, "yes"))
			throw TargetFailure("unsupported_context", context.target, field::Border);
		originals.push_back(StaticBorderRun(live, context));
	}
	auto span = grant.allowed;
	if (intent != grant.intent || (intent != BorderIntent::Source && intent != BorderIntent::Both && intent != BorderIntent::Horizontal) ||
		span.start > live->Source().size() || span.length > live->Source().size() - span.start || grant.text != originals.front().text)
		throw std::invalid_argument("outside_grant");
	StructuredEdit edit(live);
	auto set = [&](size_t index) {
		auto const& tag = live->Tags()[index];
		auto digits = tag.value.digits;
		if (digits.start < span.start || digits.End() > span.End()) throw std::invalid_argument("outside_grant");
		edit.SetValue({.tree = live, .index = index}, value);
	};
	if (intent != BorderIntent::Horizontal) set(0);
	if (intent != BorderIntent::Source) set(1);
	auto candidate = ParseDialogueText(edit.Apply());
	BorderPreview preview{.source = live, .candidate = candidate};
	for (size_t i = 0; i < grant.targets.size(); ++i) {
		auto const& context = grant.targets[i];
		auto& before = originals[i];
		auto after = StaticBorderRun(candidate, context);
		if (live->Slice(before.text) != candidate->Slice(after.text)) throw TargetFailure("unverified_text", context.target);
		auto verify = [&](Fields key, Property const& old, Property const& next, bool change) {
			if (next.number != (change ? value : *old.number) || ((grant.protected_fields & key) && old != next))
				throw TargetFailure("unverified_border", context.target, key, old.number, next.number);
		};
		verify(field::BorderX, before.x, after.x, intent != BorderIntent::Source);
		verify(field::BorderY, before.y, after.y, intent != BorderIntent::Horizontal);
		auto expected = before;
		expected.text = after.text;
		expected.x = after.x;
		expected.y = after.y;
		if (expected != after) throw TargetFailure("protected_field", context.target);
		// Both axes have explicit source tags, so the displayed widths are shared.
		if (i == 0) {
			preview.before = std::move(before);
			preview.after = std::move(after);
		}
	}
	return preview;
}

namespace {
void CheckPropertyLine(Evaluation const& line, Context const& context, std::string_view property) {
	auto const& tree = *line.tree;
	if (HasUnmodeledMarkup(context.target, tree)) throw TargetFailure("unmodeled_markup", context.target);
	if (!tree.Diagnostics().empty() || !line.issues.empty() || line.runs.empty() || line.damage || line.uncertain_line)
		throw TargetFailure("unsupported_scope", context.target);
	for (auto const& op : line.operations) {
		if (op.binding != Binding::Exact || !op.definition || op.transform || op.definition->scope != Scope::Run)
			throw TargetFailure("unsupported_scope", context.target);
		auto name = op.definition->name;
		auto raw = tree.Slice(op.argument);
		if (name == "r") {
			if (raw.find_first_of("()") != raw.npos || (!raw.empty() && !context.styles.contains(raw)))
				throw TargetFailure("unknown_reset", context.target);
		}
		else if (property != "bord" || name != "bord" || !raw.empty()) {
			ParseAbsolute(name, raw);
		}
	}
}

bool Matches(Run const& run, Fields bit, AbsoluteValue const& value) {
	auto const& p = run.At(bit);
	return p.state == ValueState::Known && (value.number ? p.number == value.number : bit == field::Font && run.font.family == value.argument);
}

std::string Restore(SyntaxTree const& tree, Run const& run, Fields mask, std::string_view name) {
	// A bare border follows the named style on libass and the event style on VSFilter.
	// Replaying the reset preserves both baselines without resetting unrelated properties.
	if (name == "bord" && run.x.source && run.x.source == run.y.source) {
		auto const& tag = tree.Tags().at(*run.x.source);
		if (tree.Slice(tag.name) == "bord" && tag.argument.length == 0) {
			return R"({\bord})";
		}
	}
	std::string result = "{";
	for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
		if (!(mask & bit)) continue;
		auto const& p = run.At(bit);
		auto tag = name;
		if (mask != bit) {
			for (auto const& def : Definitions())
				if (def.writes == bit) { tag = def.name; break; }
		}
		result += "\\";
		result += tag;
		result += p.number ? FormatAbsolute(tag, *p.number) : ParseAbsolute(tag, run.font.family.get()).argument;
	}
	return result + "}";
}
}

PropertyPreview PreviewProperty(PropertyGrant const& grant, LineVersion current, Snapshot const& live, std::string_view argument) {
	if (!live || live != grant.source || current != grant.version) throw std::invalid_argument("stale_source");
	if (grant.action != StaticAction::Property) throw std::invalid_argument("outside_grant");
	CheckTargets(grant.targets, grant.action);
	auto const& source = live->Source();
	auto allowed = grant.allowed, text = grant.text;
	auto inside = [&](TextSpan span) { return span.start <= source.size() && span.length <= source.size() - span.start; };
	if (!inside(allowed) || !inside(text) || !text.length || text.start < allowed.start || text.End() > allowed.End())
		throw std::invalid_argument("outside_grant");
	auto value = ParseAbsolute(grant.name, argument);
	auto mask = Lookup(grant.name)->writes;
	if ((mask & grant.protected_fields) || !grant.budget || live->Blocks().size() > grant.budget || live->Tags().size() > grant.budget)
		throw std::invalid_argument("outside_grant");
	PropertyPreview preview;
	preview.originals.reserve(grant.targets.size());
	for (auto const& context : grant.targets) {
		if ((mask & field::Border) && !agi::util::strings::iequals(context.scaled_border_and_shadow, "yes"))
			throw TargetFailure("unsupported_context", context.target, mask);
		auto& before = preview.originals.emplace_back(Evaluate(live, context));
		CheckPropertyLine(before, context, grant.name);
	}
	auto const& runs = preview.originals.front().runs;
	auto boundary = [&](size_t pos) {
		if (pos == 0 || pos == source.size()) return true;
		if ((static_cast<unsigned char>(source[pos]) & 0xc0) == 0x80 || source[pos - 1] == '\\') return false;
		return std::ranges::any_of(runs, [&](Run const& run) { return pos >= run.text.start && pos <= run.text.End(); });
	};
	if (!boundary(text.start) || !boundary(text.End())) throw std::invalid_argument("split_token");

	// Work backwards in source coordinates. An explicit source is reusable only
	// when it cannot reach earlier text and there is no following text to restore.
	std::string result = source;
	bool selected = false;
	for (size_t i = runs.size(); i-- > 0;) {
		auto const& run = runs[i];
		auto start = std::max(run.text.start, text.start), end = std::min(run.text.End(), text.End());
		if (start >= end) continue;
		selected = true;
		bool change = false;
		for (auto const& before : preview.originals) {
			for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
				if (!(mask & bit)) continue;
				auto const& old = before.runs.at(i).At(bit);
				if (old.state != ValueState::Known) throw TargetFailure("unknown_source", before.target, bit);
				change |= !Matches(before.runs.at(i), bit, value);
			}
		}
		if (!change) continue;
		if (std::has_single_bit(mask) && end == runs.back().text.End() && start == run.text.start) {
			auto node = run.At(mask).source;
			if (node) {
				auto const& tag = live->Tags().at(*node);
				if (live->Slice(tag.name) == grant.name && tag.argument.start >= allowed.start &&
					(!i || tag.span.start >= runs[i - 1].text.End())) {
					result.replace(tag.argument.start, tag.argument.length, value.argument);
					continue;
				}
			}
		}
		if (end < runs.back().text.End()) result.insert(end, Restore(*live, run, mask, grant.name));
		result.insert(start, "{\\" + grant.name + value.argument + "}");
	}
	if (!selected) throw std::invalid_argument("empty_scope");
	if (result == source) {
		preview.candidate = live;
		return preview;
	}
	preview.candidate = ParseDialogueText(std::move(result));
	// Align the text streams independently of override block offsets. Insertions
	// can split runs but cannot remove a pre-existing boundary.
	for (size_t t = 0; t < grant.targets.size(); ++t) {
		auto const& before = preview.originals[t];
		auto after = Evaluate(preview.candidate, grant.targets[t]);
		CheckPropertyLine(after, grant.targets[t], grant.name);
		if (before.Layout().level != after.Layout().level) {
			preview.position_class_changes.push_back(before.target);
		}
		size_t index = 0;
		for (auto const& original : before.runs) {
			auto pos = original.text.start;
			while (pos < original.text.End()) {
				if (index == after.runs.size()) throw TargetFailure("lost_text", before.target);
				auto const& actual = after.runs[index++];
				auto length = actual.text.length;
				if (!length || length > original.text.End() - pos || live->Slice({.start = pos, .length = length}) != preview.candidate->Slice(actual.text))
					throw TargetFailure("changed_text", before.target);
				bool changed = pos < text.End() && pos + length > text.start;
				bool contained = pos >= text.start && pos + length <= text.End();
				for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
					auto const& old = original.At(bit);
					auto const& next = actual.At(bit);
					bool same = original.SameValue(actual, bit);
					if ((!same && (!contained || !(mask & bit))) || (changed && (mask & bit) && !Matches(actual, bit, value)))
						throw TargetFailure("property_mismatch", before.target, bit, old.number, next.number);
				}
				pos += length;
			}
		}
		if (index != after.runs.size()) throw TargetFailure("extra_text", before.target);
	}
	return preview;
}

Snapshot PreviewBlurTransform(PropertyGrant const& grant, LineVersion current, Snapshot const& live, std::string_view values) {
	if (!live || grant.version != current || live != grant.source) throw std::invalid_argument("stale_source");
	if (grant.action != StaticAction::BlurTransform) throw std::invalid_argument("outside_grant");
	CheckTargets(grant.targets, grant.action);
	auto const& tags = live->Tags();
	if (grant.name != "blur" || (grant.protected_fields & field::Blur) || grant.budget < 3 || tags.size() != 3 ||
		live->Blocks().size() != 2 || live->Blocks().back().kind != BlockKind::Text || grant.text != live->Blocks().back().span ||
		grant.allowed.start > tags[1].span.start || grant.allowed.start > live->Source().size() ||
		grant.allowed.length > live->Source().size() - grant.allowed.start || grant.allowed.End() < tags[1].span.End())
		throw std::invalid_argument("outside_grant");
	if (values.size() > 64 || values.find_first_not_of("0123456789.,") != values.npos) throw std::invalid_argument("invalid_window");
	auto args = SplitLibassArgs(values);
	if (args.size() != 4 || std::ranges::count(values, ',') != 3) throw std::invalid_argument("invalid_window");
	auto replacement = "\\t(" + std::string(args[0]) + "," + std::string(args[1]) + "," + std::string(args[2]) +
		",\\blur" + ParseAbsolute("blur", args[3]).argument + ")";
	auto candidate = ParseDialogueText(std::string(live->Source()).replace(tags[1].span.start, tags[1].span.length, replacement));
	// The closed grammar proves that no other field can vary at any time.
	// Only blur is intentionally allowed to differ throughout this event.
	for (auto const& context : grant.targets) {
		for (auto const& tree : {live, candidate}) {
			auto ops = Bind(*tree, context.target);
			if (HasUnmodeledMarkup(context.target, *tree)) throw TargetFailure("unmodeled_markup", context.target);
			if (!tree->Diagnostics().empty() || ops.size() != 3 || ops[0].definition != Lookup("blur") || ops[1].definition != Lookup("t") ||
				ops[2].definition != Lookup("blur") || ops[2].transform != 1 || ops[1].parameters.size() != 4 ||
				std::ranges::any_of(ops, [](auto const& op) { return op.binding != Binding::Exact; }))
				throw TargetFailure("unsupported_transform", context.target, field::Blur);
			auto arg = [&](size_t index) { return tree->Slice(ops[1].parameters[index]); };
			auto start = ParseValue("bord", arg(0)).number, end = ParseValue("bord", arg(1)).number;
			auto accel = ParseValue("bord", arg(2)).number;
			if (!start || !end || !accel || *accel < 0.1 || *accel > 10 || *start >= *end || *end > *context.duration_ms ||
				arg(0).find_first_not_of("0123456789") != values.npos || arg(1).find_first_not_of("0123456789") != values.npos ||
				arg(2).find_first_not_of("0123456789.") != values.npos)
				throw TargetFailure("invalid_window", context.target, field::Blur);
			ParseAbsolute("blur", tree->Slice(ops[0].argument));
			ParseAbsolute("blur", tree->Slice(ops[2].argument));
		}
	}
	return candidate;
}

namespace {
// A later animated alpha makes the leading animation local styling. Motion
// splits and the alignment tool must agree on which source ranges they own.
struct FadeCommand {
	bool padded = false;
	bool removed = false;
	bool kept_child = false;
};

struct ClaimableFade {
	std::vector<FadeCommand> commands;
	bool has_fade = false;
	bool has_fad = false;
	bool leading_alpha = false;
	std::optional<int> middle_alpha;
};

ClaimableFade DetectClaimableFade(FadeGrant const& grant, LineVersion current, Snapshot const& live) {
	if (!live || live != grant.source || current != grant.version) throw std::invalid_argument("stale_source");
	auto const& tree = *live;
	if (grant.duration <= 0 || std::ranges::any_of(tree.Diagnostics(), [](auto const& issue) { return issue.code != "command_padding"; })) throw std::invalid_argument("invalid_source");
	ClaimableFade claim;
	bool later_alpha = false;
	claim.commands.reserve(tree.Tags().size());
	for (auto const& tag : tree.Tags()) {
		// Recognition of a padded command does not grant edits to its children.
		auto& command = claim.commands.emplace_back();
		command.padded = tag.name.start != tag.span.start + 1 || (tag.parent && claim.commands[*tag.parent].padded);
		if (command.padded) {
			continue;
		}
		auto name = tree.Slice(tag.name);
		if (!tag.parent) {
			claim.has_fade |= name == "fade";
			claim.has_fad |= name == "fad";
			command.removed = name == "fad" || name == "fade";
		}
		if (!grant.leading_alpha || name != "alpha") {
			continue;
		}
		if (tag.block != 0) {
			later_alpha |= tag.parent.has_value();
			continue;
		}
		claim.leading_alpha |= tag.parent.has_value();
		auto raw = tree.Slice(tag.argument);
		raw.remove_prefix(CommandPadding(raw));
		raw = ReadScalarArgument(raw.substr(0, raw.find_last_not_of(" \t") + 1));
		if (!raw.empty()) {
			auto value = ReadOverrideChannel(raw, false);
			int alpha = 0;
			if (value) {
				alpha = static_cast<int>(*value);
			}
			else {
				// Retain the alignment tool's legacy short hexadecimal forms.
				AssCompat::ParseOverrideAlpha(raw, alpha);
			}
			claim.middle_alpha = std::min(claim.middle_alpha.value_or(255), alpha);
		}
	}
	claim.leading_alpha &= !later_alpha;
	return claim;
}

void MarkFadeCommands(SyntaxTree const& tree, ClaimableFade& claim) {
	// Visit children first. Drop an enclosing transform only when this edit
	// removed its last command, leaving mixed transforms in their original slots.
	for (size_t i = tree.Tags().size(); i-- > 0;) {
		auto const& tag = tree.Tags()[i];
		auto& mark = claim.commands[i];
		if (!mark.padded && claim.leading_alpha && tag.block == 0 && tree.Slice(tag.name) == "alpha") {
			mark.removed = true;
		}
		if (mark.kept_child) {
			mark.removed = false;
		}
		if (tag.parent) {
			auto& parent = claim.commands[*tag.parent];
			parent.removed |= mark.removed;
			parent.kept_child |= !mark.removed;
		}
	}
}

Snapshot InsertInitial(Snapshot const& tree, std::string const& sequence, bool prepend) {
	if (sequence.empty()) return tree;
	std::string text(tree->Source());
	if (!tree->Blocks().empty() && tree->Blocks().front().kind == BlockKind::Override) {
		auto span = tree->Blocks().front().span;
		text.insert(prepend ? span.start + 1 : span.End() - 1, sequence);
	}
	else
		text.insert(0, "{" + sequence + "}");
	return ParseDialogueText(std::move(text));
}

Snapshot RewriteFade(FadeGrant const& grant, ClaimableFade& claim, std::string const& replacement) {
	auto const& tree = *grant.source;
	MarkFadeCommands(tree, claim);
	auto const& tags = tree.Tags();
	std::string result;
	size_t next = 0;
	for (size_t i = 0; i < tree.Blocks().size(); ++i) {
		auto const& block = tree.Blocks()[i];
		if (block.kind != BlockKind::Override) {
			result += tree.Slice(block.span);
			continue;
		}
		auto start = result.size();
		result += '{';
		auto cursor = block.span.start + 1;
		for (; next < tags.size() && tags[next].block == i; ++next) {
			auto span = tags[next].span;
			if (claim.commands[next].removed && span.start >= cursor) {
				result.append(tree.Source(), cursor, span.start - cursor);
				// The syntax span also owns trailing comment bytes. Function
				// edits end at the closing parenthesis of the last slot.
				auto const& slots = tags[next].slots;
				cursor = slots.empty() ? span.End() : slots.back().End() + 1;
			}
		}
		result.append(tree.Source(), cursor, block.span.End() - 1 - cursor);
		if (result.size() == start + 1 && cursor != block.span.start + 1) {
			result.pop_back();
		}
		else {
			result += '}';
		}
	}
	auto candidate = InsertInitial(ParseDialogueText(std::move(result)), replacement, true);
	// A padded command is read-only. Legacy removal preserves it verbatim,
	// but never insert a new fade alongside an uncertain representation.
	bool const keep_padded = grant.leading_alpha && replacement.empty();
	if (std::ranges::any_of(candidate->Diagnostics(), [keep_padded](auto const& issue) {
			return !keep_padded || issue.code != "command_padding";
		})) throw std::invalid_argument("invalid_candidate");
	for (auto target : {Target::Libass, Target::VSFilter}) {
		Context context{.target = target, .relative_ms = 0, .duration_ms = grant.duration};
		auto before = Evaluate(grant.source, context), after = Evaluate(candidate, context);
		if (before.runs.size() != after.runs.size()) throw std::invalid_argument("text_conflict");
		if (!keep_padded && after.fade.has_value() != replacement.starts_with("\\fad")) throw std::invalid_argument("fade_slot");
		for (auto const *line : {&before, &after}) {
			if (HasUnmodeledMarkup(target, *line->tree)) throw std::invalid_argument("unsupported_markup");
			if (line->Layout().late_fade) throw std::invalid_argument("late_fade");
			for (auto const& op : line->operations) {
				if (!(op.writes & field::Fade)) continue;
				auto const& tag = line->tree->Tags().at(op.node);
				if (keep_padded && tag.name.start != tag.span.start + 1) continue;
				bool const suffix = op.binding == Binding::Compatible && !tag.slots.empty() &&
									tag.name.start == tag.span.start + 1 && op.consumed.End() == tag.slots.back().End() + 1 &&
									op.consumed.End() < tag.span.End() && op.parameters == tag.slots;
				if ((!suffix && op.binding != Binding::Exact) || op.transform || op.definition != Lookup(line->tree->Slice(tag.name)) ||
					op.parameters.size() != tag.slots.size())
					throw std::invalid_argument("ambiguous_fade");
				std::vector<std::string_view> args;
				args.reserve(op.parameters.size());
				for (auto slot : op.parameters) args.push_back(line->tree->Slice(slot));
				if (ResolveFade(args, grant.duration).status != FadeStatus::Resolved) throw std::invalid_argument("invalid_fade");
			}
		}
		for (size_t i = 0; i < before.runs.size(); ++i) {
			auto const& a = before.runs[i];
			auto const& b = after.runs[i];
			if (tree.Slice(a.text) != candidate->Slice(b.text)) throw std::invalid_argument("text_conflict");
			for (Fields bit = 1; bit <= field::Style; bit <<= 1)
				if (bit != field::Fade && !(claim.leading_alpha && (bit & field::Alpha)) && !a.SameValue(b, bit))
					throw std::invalid_argument("protected_field");
		}
	}
	return candidate;
}

std::string AlphaTag(int alpha) {
	return "\\alpha" + AssCompat::FormatOverrideAlpha(alpha);
}

std::string TransformAlphaTag(int start, int end, int alpha) {
	return "\\t(" + std::to_string(start) + "," + std::to_string(end) + "," + AlphaTag(alpha) + ")";
}

}

static std::string EncodeFade(FadeEnvelope const& fade) {
	auto const& v = fade.values;
	if (fade.status != FadeStatus::Resolved || UsesFadeDurations(v[3], v[6])) throw std::invalid_argument("ambiguous_fade");
	std::string tag = "\\fade(";
	for (size_t i = 0; i < v.size(); ++i) {
		if (v[i] < INT32_MIN || v[i] > INT32_MAX || (i < 3 && (v[i] < 0 || v[i] > 255))) throw std::invalid_argument("fade_range");
		if (i) tag += ',';
		tag += std::to_string(v[i]);
	}
	return tag + ')';
}

Snapshot PreviewFade(FadeGrant const& grant, LineVersion current, Snapshot const& live, FadeEnvelope const& replacement) {
	auto claim = DetectClaimableFade(grant, current, live);
	return RewriteFade(grant, claim, EncodeFade(replacement));
}

Snapshot PreviewRemoveFade(FadeGrant const& grant, LineVersion current, Snapshot const& live) {
	auto claim = DetectClaimableFade(grant, current, live);
	return RewriteFade(grant, claim, {});
}

std::pair<Snapshot, Snapshot> PreviewOutlineLayers(Snapshot const& source) {
	if (!source || !source->Diagnostics().empty()) throw std::invalid_argument("invalid_source");
	return {InsertInitial(source, R"(\1a&HFF&\2a&HFF&)", false), InsertInitial(source, R"(\bord0\shad0)", false)};
}

AssFadeUpdate PreviewFullFade(FadeGrant const& grant, LineVersion current, Snapshot const& live,
							  int fade_in_ms,
							  int fade_out_ms) {
	auto claim = DetectClaimableFade(grant, current, live);
	int duration_ms = grant.duration;
	fade_in_ms = std::clamp(fade_in_ms, 0, duration_ms);
	fade_out_ms = std::clamp(fade_out_ms, 0, duration_ms - fade_in_ms);

	auto encoding = AssFadeEncoding::Fad;
	if (claim.has_fade) {
		encoding = AssFadeEncoding::Fade;
	}
	else if (claim.leading_alpha && !claim.has_fad) {
		encoding = AssFadeEncoding::AlphaTransform;
	}
	std::string inserted;
	if (encoding == AssFadeEncoding::Fade) {
		inserted = EncodeFade({.values = {255, 0, 255, 0, fade_in_ms, duration_ms - fade_out_ms, duration_ms}, .status = FadeStatus::Resolved});
	}
	else if (encoding == AssFadeEncoding::AlphaTransform) {
		int const middle_alpha = claim.middle_alpha.value_or(0);
		inserted.append(AlphaTag(fade_in_ms > 0 ? 255 : middle_alpha));
		if (fade_in_ms > 0) {
			inserted.append(TransformAlphaTag(0, fade_in_ms, middle_alpha));
		}
		if (fade_out_ms > 0) {
			inserted.append(TransformAlphaTag(
				duration_ms - fade_out_ms,
				duration_ms,
				255));
		}
	}
	else {
		inserted.append(
			"\\fad(" + std::to_string(fade_in_ms) + "," + std::to_string(fade_out_ms) + ")");
	}

	return {.text = RewriteFade(grant, claim, inserted)->Source(), .encoding = encoding};
}

namespace {
bool AnimationInteger(std::string_view text, std::int64_t& value) {
	auto const parsed = ParseTagInteger(text);
	if (!parsed) {
		return false;
	}
	value = *parsed;
	return true;
}

bool ColorAlphaTransform(std::string_view body) {
	bool found = false, valid = true;
	ScanRawTags(body, [&](auto const& tag) {
		found = true;
		auto const *def = RecognizeEditorPrefix(tag.name);
		constexpr auto channels = field::Colors | field::Alpha;
		valid = valid && def != nullptr && def->writes != 0 && (def->writes & ~channels) == 0 && NameIs(tag.name, def->name) && !tag.has_paren;
	});
	return found && valid;
}

}

// Geometry animation, nested transforms and karaoke need more than a change of origin.
SourceAnimation::SourceAnimation(Snapshot snapshot, int duration) : source(std::move(snapshot)) {
	std::string error;
	if (!source || duration <= 0) throw std::invalid_argument("invalid_source");
	std::string_view const text = source->Source();
	for (size_t cursor = 0;;) {
		auto const [open, close] = agi::ass::NextBraceBlock(text, cursor, agi::ass::BraceMode::Raw);
		if (close == text.npos) break;
		cursor = close + 1;
		bool const escaped = agi::ass::LibassEscapesOpening(text, open);
		ScanRawTags(text.substr(open + 1, close - open - 1), [&](auto const& raw) {
			if (!error.empty())
				return;
			if (escaped && (raw.name.starts_with("pos") || raw.name.starts_with("move") ||
							raw.name.starts_with("fad") || raw.name.starts_with('t') || ReadAlignment(raw.Command()))) {
				error = "renderers disagree on escaped placement or animation";
				return;
			}
			if (raw.name.starts_with("k") || raw.name.starts_with("K")) {
				error = "make karaoke static before splitting the event";
				return;
			}
			bool const fade = raw.name.starts_with("fad");
			bool const transform = raw.name.starts_with("t");
			bool const move = raw.name.starts_with("move");
			bool const position = raw.name.starts_with("pos");
			if (!fade && !transform && !move && !position)
				return;
			auto const args = move || position ? ExactPlacementArguments(raw.Command()) : SplitLibassArgs(raw.args);
			if ((move || position) && args.empty()) {
				error = "incomplete position or move arguments";
				return;
			}
			if (position) return;
			Command tag{.kind = Command::Kind::Fade, .span = {static_cast<size_t>(raw.bytes.data() - text.data()), raw.bytes.size()}};
			auto const& nodes = source->Tags();
			auto node = std::ranges::lower_bound(nodes, tag.span.start, {}, [](Tag const& item) { return item.span.start; });
			// The renderer scanner skips padding and accepts prefixes. Only
			// an exact, unpadded source command may be rewritten.
			bool valid = node != nodes.end() && !node->parent && node->span.start == tag.span.start &&
						 node->name.start == tag.span.start + 1 && source->Slice(node->name) == raw.name &&
						 node->span.End() >= tag.span.End() && raw.has_paren && raw.bytes.back() == ')' &&
						 text.substr(tag.span.End(), node->span.End() - tag.span.End()).find_first_not_of(" \t") == text.npos &&
						 std::ranges::none_of(source->Diagnostics(), [&](Issue const& issue) {
							 return issue.span.start >= node->span.start &&
									(issue.span.start < node->span.End() || (issue.span.length == 0 && issue.span.start == node->span.End()));
						 });
			if (fade) {
				valid = valid && (raw.name == "fad" || raw.name == "fade");
				auto const envelope = ResolveFade(args, duration);
				tag.values = envelope.values;
				valid = valid && envelope.status == FadeStatus::Resolved;
				if (args.size() == 2) {
					valid = valid && tag.values[4] >= 0 && tag.values[5] <= duration;
				}
				else {
					valid = valid && tag.values[3] < tag.values[6];
				}
			}
			else if (transform) {
				tag.kind = Command::Kind::Transform;
				TransformArguments const form{.count = args.size()};
				valid = valid && raw.name == "t" && form.Valid() && ColorAlphaTransform(args.back());
				if (valid) {
					tag.animated = args.back();
					tag.values[0] = 0;
					tag.values[1] = duration;
					if (form.HasTimes()) {
						valid = AnimationInteger(args[0], tag.values[0]) && AnimationInteger(args[1], tag.values[1]);
						tag.values[1] = TransformEnd(tag.values[1], duration).value();
					}
					if (form.HasAcceleration()) {
						tag.acceleration = args[args.size() - 2];
						valid = valid && ParseTagDecimal(tag.acceleration).value_or(0) > 0;
					}
					valid = valid && tag.values[0] <= tag.values[1];
				}
			}
			else {
				tag.kind = Command::Kind::Move;
				if (valid) {
					for (size_t i = 0; i < 4; ++i)
						tag.coordinates[i] = args[i];
					tag.values[1] = duration;
					if (args.size() == 6) {
						valid = AnimationInteger(args[4], tag.values[0]) && AnimationInteger(args[5], tag.values[1]);
						auto const window = ResolveMotionWindow(static_cast<double>(tag.values[0]), static_cast<double>(tag.values[1]), duration).value();
						tag.values[0] = static_cast<std::int64_t>(window.start);
						tag.values[1] = static_cast<std::int64_t>(window.end);
					}
				}
			}
			if (!valid)
				error = "unsupported event animation; expected standard fades and color/alpha transforms";
			else
				tags.push_back(std::move(tag));
		});
	}
	if (!error.empty()) throw std::invalid_argument(error);
	if (tags.empty()) return;
	// A target can hide a whole override inside markup. Match the consumed
	// command, excluding the horizontal padding left untouched above.
	for (auto target : {Target::Libass, Target::VSFilter}) {
		auto const view = TargetView(source, target);
		auto const operations = Bind(*view, target);
		auto op = operations.begin();
		for (auto const& tag : tags) {
			while (op != operations.end() && op->consumed.start < tag.span.start) ++op;
			if (op == operations.end() || op->consumed != tag.span || !op->definition || op->transform)
				throw TargetFailure("ambiguous_animation", target);
			auto const& node = view->Tags()[op->node];
			bool const padded = op->binding == Binding::Compatible && node.span.End() > tag.span.End() &&
				view->Slice(node.span).substr(tag.span.length).find_first_not_of(" \t") == text.npos;
			if ((!padded && op->binding != Binding::Exact) || op->parameters.size() != node.slots.size() ||
				op->definition != Lookup(view->Slice(node.name)))
				throw TargetFailure("inexact_animation", target, op->writes);
		}
	}
}

std::string SourceAnimation::Rebase(int offset, bool keep_move) const {
	std::string output;
	size_t consumed = 0;
	auto shifted = [offset](std::int64_t time) {
		auto value = time - offset;
		if (value < INT32_MIN || value > INT32_MAX) throw std::invalid_argument("animation_time_range");
		return std::to_string(value);
	};
	for (auto const& tag : tags) {
		if (!keep_move && tag.kind == Command::Kind::Move) continue;
		output.append(source->Source(), consumed, tag.span.start - consumed);
		consumed = tag.span.End();
		if (tag.kind == Command::Kind::Fade) {
			FadeEnvelope envelope{.values = tag.values, .status = FadeStatus::Resolved};
			for (size_t i = 3; i < envelope.values.size(); ++i) envelope.values[i] -= offset;
			output += EncodeFade(envelope);
		}
		else if (tag.kind == Command::Kind::Transform) {
			// End zero would restart the transform for the new event's duration.
			if (tag.values[1] <= offset)
				output += tag.animated;
			else
				output += "\\t(" + shifted(tag.values[0]) + "," + shifted(tag.values[1]) + "," + tag.acceleration + "," + tag.animated + ")";
		}
		else {
			auto const& p = tag.coordinates;
			// A simultaneous move still shows its start at the knot. A zero
			// end selects the whole event, so use the next integer tick.
			if (tag.values[1] <= offset && tag.values[0] < offset)
				output += "\\pos(" + p[2] + "," + p[3] + ")";
			else
				output += "\\move(" + p[0] + "," + p[1] + "," + p[2] + "," + p[3] + "," + shifted(tag.values[0]) + "," +
						  (tag.values[1] == offset ? "1" : shifted(tag.values[1])) + ")";
		}
	}
	output.append(source->Source(), consumed);
	return output;
}

Snapshot PreviewBlurCurve(Snapshot const& source, int duration, double initial,
						  std::span<BlurWindow const> windows, bool replace_animation) {
	if (!source || duration <= 0 || !source->Diagnostics().empty()) throw std::invalid_argument("invalid_source");
	auto number = [](double x) {
		if (!std::isfinite(x) || x < 0 || x > 100) throw std::invalid_argument("invalid_blur");
		return Format("blur", x);
	};
	std::string sequence = "\\blur" + number(initial);
	int last = 0;
	for (auto window : windows) {
		if (window.start < last || window.end <= window.start || window.end > duration) throw std::invalid_argument("invalid_window");
		sequence += "\\t(" + std::to_string(window.start) + "," + std::to_string(window.end) + ",\\blur" + number(window.value) + ")";
		last = window.end;
	}
	auto const& tags = source->Tags();
	std::vector<TextSpan> remove;
	for (size_t i = 0; i < tags.size(); ++i) {
		auto const& tag = tags[i];
		auto name = source->Slice(tag.name);
		if (name == "r") throw std::invalid_argument("reset_conflict");
		if (name != "blur") continue;
		if (tag.block != 0) throw std::invalid_argument("local_blur");
		ParseAbsolute("blur", source->Slice(tag.argument));
		if (!tag.parent) {
			remove.push_back(tag.span);
			continue;
		}
		auto const& parent = tags[*tag.parent];
		if (!replace_animation || parent.parent || source->Slice(parent.name) != "t" || *tag.parent + 1 != i ||
			(i + 1 < tags.size() && tags[i + 1].parent == tag.parent) || tag.span.End() + 1 != parent.span.End())
			throw std::invalid_argument("animation_conflict");
		remove.push_back(parent.span);
	}
	std::string text(source->Source());
	for (auto it = remove.rbegin(); it != remove.rend(); ++it) text.erase(it->start, it->length);
	auto result = InsertInitial(ParseDialogueText(std::move(text)), sequence, false);
	for (auto target : {Target::Libass, Target::VSFilter}) {
		for (auto const& tree : {source, result}) {
			auto ops = Bind(*tree, target);
			if (!tree->Diagnostics().empty() || HasUnmodeledMarkup(target, *tree) || ops.size() != tree->Tags().size())
				throw std::invalid_argument("unsupported_markup");
			for (auto const& op : ops) {
				auto const& tag = tree->Tags().at(op.node);
				if (op.binding != Binding::Exact || op.definition != Lookup(tree->Slice(tag.name)) || op.transform != tag.parent)
					throw std::invalid_argument("ambiguous_binding");
			}
		}
		Context context{.target = target, .relative_ms = 0, .duration_ms = duration};
		auto before = Evaluate(source, context), after = Evaluate(result, context);
		if (before.runs.empty() || before.runs.size() != after.runs.size()) throw std::invalid_argument("text_conflict");
		for (size_t i = 0; i < before.runs.size(); ++i) {
			auto const& a = before.runs[i];
			auto const& b = after.runs[i];
			if (source->Slice(a.text) != result->Slice(b.text) || !b.blur.number || std::abs(*b.blur.number - initial) > .001)
				throw std::invalid_argument("readback_failed");
			for (Fields bit = 1; bit <= field::Style; bit <<= 1)
				if (bit != field::Blur && !a.SameValue(b, bit)) throw std::invalid_argument("protected_field");
		}
	}
	return result;
}

std::vector<SourceAnchor> TextUnits(Snapshot const& tree) {
	if (!tree->Diagnostics().empty() || tree->Source().find("\\{") != std::string::npos || tree->Source().find("\\}") != std::string::npos)
		throw std::invalid_argument("unsafe_text_boundary");
	for (auto const& tag : tree->Tags()) {
		auto name = tree->Slice(tag.name);
		if (name.starts_with('p') && (!Lookup(name) || (tag.parent && name == "p"))) throw std::invalid_argument("unknown_drawing_mode");
	}
	std::vector<SourceAnchor> result;
	// Segment joined runs so a style change cannot split a combining sequence.
	std::string run;
	std::vector<size_t> offsets;
	auto flush = [&] {
		agi::unicode::for_each_grapheme(run, [&](size_t start, size_t length) {
			if (offsets[start + length - 1] != offsets[start] + length - 1) throw std::invalid_argument("split_grapheme");
			result.push_back({.tree = tree, .span = {.start = offsets[start], .length = length}, .kind = "grapheme"});
		});
		run.clear();
		offsets.clear();
	};
	for (auto const& block : tree->Blocks()) {
		if (block.kind != BlockKind::Text) continue;
		auto text = tree->Slice(block.span);
		for (size_t i = 0; i < text.size(); ++i) {
			auto offset = block.span.start + i;
			if (text[i] == '\\' && i + 1 < text.size()) {
				using enum agi::ass::TextEscape;
				auto escape = agi::ass::ClassifyTextEscape(text[i + 1]);
				if (escape != Unrecognized) {
					flush();
					result.push_back({.tree = tree, .span = {.start = offset, .length = 2}, .kind = escape == HardBreak ? "hard_break" : escape == SoftBreak ? "soft_break"
																																							 : "hard_space"});
					++i;
					continue;
				}
			}
			run += text[i];
			offsets.push_back(offset);
		}
	}
	flush();
	return result;
}

BuiltTag BuildTextTag(std::string_view name, std::string_view argument) {
	auto def = Lookup(name);
	if (!def || (name != "fn" && name != "r")) throw std::invalid_argument("unsupported_type");
	if (name == "fn") (void)ParseAbsolute(name, argument);
	else if (!argument.empty() && (argument.front() == ' ' || argument.back() == ' ' || argument.find_first_of("{}\\(),") != argument.npos))
		throw std::invalid_argument("invalid_tag_text");
	for (size_t i = 0; i < argument.size();) {
		auto cp = agi::unicode::next(argument, i);
		if (cp < 32 || cp == 127) throw std::invalid_argument("invalid_tag_text");
	}
	BuiltTag tag{.raw = "\\" + std::string(name) + std::string(argument), .name = def->name};
	// A reset followed by a style beginning with "nd" can become a dialect command.
	auto recognized = Recognize(std::string_view(tag.raw).substr(1));
	if (recognized.ambiguous || recognized.name != name) throw std::invalid_argument("ambiguous_tag_name");
	return tag;
}

std::string BuildOverride(std::span<BuiltTag const> tags) {
	if (tags.empty()) throw std::invalid_argument("empty_tag_list");
	std::string result = "{";
	for (auto const& tag : tags) result += tag.raw;
	result += '}';
	return result;
}

static void ValidateTagValues(TagDefinition const& def, std::span<double const> v) {
	auto name = def.name;
	auto require = [](bool ok) { if (!ok) throw std::invalid_argument("invalid_tag_arguments"); };
	for (double n : v) require(std::isfinite(n) && n >= INT32_MIN && n <= INT32_MAX);
	auto integer = [](double n) { return n >= 0 && n == std::trunc(n); };
	if (def.unit == "bgr") {
		require(v.size() == 3);
		for (double byte : v) require(integer(byte) && byte <= 255);
	}
	else if (def.Writable()) {
		require(v.size() == 1);
	}
	else if (def.shape == Shape::Scalar) {
		require(v.size() == 1);
		double n = v[0];
		if (name == "b") require(n == 0 || n == 1 || (integer(n) && n >= 100 && n <= 900));
		else if (name == "i" || name == "u" || name == "s") require(n == 0 || n == 1);
		else if (name == "q") require(integer(n) && n <= 3);
		else if (name == "pbo") require(n == std::trunc(n));
		else if (name == "fs") require(n > 0);
		else if (name == "fscx" || name == "fscy") require(n >= 0);
		else require(integer(n));
	}
	else {
		if (name == "t")
			require((v.size() == 2 || (v.size() == 3 && v[2] > 0)) && integer(v[0]) && integer(v[1]) && v[0] < v[1]);
		else if (name == "pos" || name == "org")
			require(v.size() == 2);
		else if (name == "fad")
			require(v.size() == 2 && integer(v[0]) && integer(v[1]));
		else if (name == "fade") {
			require(v.size() == 7 && std::ranges::all_of(v, integer));
			require(v[0] <= 255 && v[1] <= 255 && v[2] <= 255 && std::ranges::is_sorted(v.subspan(3)));
		}
		else if (name == "move")
			require(v.size() == 4 || (v.size() == 6 && integer(v[4]) && integer(v[5]) && v[4] < v[5]));
		else
			require(def.writes == field::Clip && v.size() == 4 && v[0] <= v[2] && v[1] <= v[3]);
	}
}

BuiltTag BuildTag(std::string_view name, std::span<double const> v, std::span<BuiltTag const> children) {
	auto def = Lookup(name);
	if (!def || !def->Constructible()) throw std::invalid_argument("unsupported_type");
	auto require = [](bool ok) { if (!ok) throw std::invalid_argument("invalid_tag_arguments"); };
	require((name == "t") == !children.empty());
	ValidateTagValues(*def, v);
	BuiltTag tag{.raw = "\\" + std::string(name), .name = def->name};
	if (def->unit == "bgr")
		tag.raw += FormatAbsolute(name, v[0] + 256 * v[1] + 65536 * v[2]);
	else if (def->Writable())
		tag.raw += Format(name, v[0]);
	else if (def->shape == Shape::Scalar)
		tag.raw += Format("fsp", v[0]);
	else {
		tag.raw += '(';
		for (size_t i = 0; i < v.size(); ++i) {
			if (i) tag.raw += ',';
			tag.raw += FormatValue("fsp", v[i]).value();
		}
		if (!children.empty()) tag.raw += ',';
		for (auto const& child : children) {
			auto child_def = Lookup(child.name);
			require(child_def && child_def->transform == TransformMode::Interpolate);
			// Standard renderers stop reading modifiers at the first close parenthesis.
			if (child_def->writes == field::Clip) require(&child == &children.back());
			tag.raw += child.raw;
		}
		tag.raw += ')';
	}
	return tag;
}

static TextSpan NumericToken(SyntaxTree const& tree, TextSpan span) {
	auto raw = tree.Slice(span);
	auto first = raw.find_first_not_of(" \t");
	if (first == raw.npos) return {.start = span.start};
	return {.start = span.start + first, .length = raw.find_last_not_of(" \t") + 1 - first};
}

namespace {
// The editor exposes only this subset of the constructible tags as numeric slots.
size_t ParameterCount(TagDefinition const& def, Tag const& tag) {
	if (def.shape == Shape::Function || def.shape == Shape::Transform) return tag.slots.size();
	auto name = def.name;
	return def.Writable() || name == "fs" || name == "fscx" || name == "fscy" || name == "be" || def.writes == field::Karaoke;
}

SourceParameter ScalarParameter(TagDefinition const& def, Tag const& tag) {
	bool integer = def.scalar == ScalarType::Alpha || def.scalar == ScalarType::Alignment;
	return {.span = tag.argument, .role = "scalar", .unit = def.unit, .type = integer ? "integer" : "number",
			.value = tag.value.number, .status = tag.value.status};
}

SourceParameter ReadParameter(SyntaxTree const& tree, Tag const& tag, TagDefinition const& def,
	std::span<EditorParameter const> signature, size_t i) {
	bool scalar = def.shape == Shape::Scalar;
	auto count = scalar ? 1 : tag.slots.size();
	auto name = def.name;
	TransformArguments form{.count = count};
	auto span = scalar ? tag.argument : tag.slots[i];
	auto token = tree.Slice(NumericToken(tree, span));
	std::string_view role = "scalar", unit = def.unit;
	bool opaque = false;
	if (name == "fs" && (token.starts_with('+') || token.starts_with('-'))) {
		role = "relative_size";
		unit = "tenths";
	}
	else if (def.writes == field::Clip && count != 4) {
		role = i + 1 == count ? "drawing" : "scale";
		opaque = true;
	}
	else if (name == "t" && i + 1 == count) {
		role = "modifiers";
		opaque = true;
	}
	else if (name == "t" && form.HasAcceleration() && i + 2 == count) {
		role = "acceleration";
		unit = "ratio";
	}
	else if (name == "fade" && i < 3) {
		role = "alpha";
		unit = "byte";
	}
	else if (!scalar && i < signature.size()) {
		using enum AssParameterClass;
		switch (signature[i].classification) {
			case ABSOLUTE_POS_X: role = "x"; unit = "script"; break;
			case ABSOLUTE_POS_Y: role = "y"; unit = "script"; break;
			case RELATIVE_TIME_START:
			case RELATIVE_TIME_END: role = name == "fad" ? "duration" : "time"; unit = "ms"; break;
			default: opaque = true; break;
		}
	}
	else if (!scalar) opaque = true;
	bool integer = unit == "ms" || unit == "cs" || unit == "byte" || name == "be";
	std::optional<double> value;
	if (!opaque) value = integer ? std::optional<double>(ParseTagInteger(token)) : ParseTagDecimal(token);
	auto status = token.empty() ? ValueStatus::Empty : opaque ? ValueStatus::Opaque : value ? ValueStatus::Valid : ValueStatus::Invalid;
	std::string_view type = opaque ? "opaque" : integer ? "integer" : "number";
	return {.span = span, .role = role, .unit = opaque ? "" : unit, .type = type, .value = value, .status = status};
}
}

std::vector<SourceParameter> SourceParameters(SyntaxTree const& tree, Tag const& tag) {
	auto def = Lookup(tree.Slice(tag.name));
	if (!def || !def->Constructible()) return {};
	if (def->Writable()) return {ScalarParameter(*def, tag)};
	auto count = ParameterCount(*def, tag);
	if (!count) return {};
	auto signature = def->EditorParameters(count);
	std::vector<SourceParameter> result;
	result.reserve(count);
	for (size_t i = 0; i < count; ++i)
		result.push_back(ReadParameter(tree, tag, *def, signature, i));
	return result;
}

// Source and result both need a complete, unambiguous signature. Check the
// result only after all writes, so moving both ends past the old end is legal.
static void ValidateArguments(SyntaxTree const& tree, size_t index) {
	auto const& tag = tree.Tags()[index];
	auto name = tree.Slice(tag.name);
	auto def = Lookup(name);
	auto require = [](bool valid) { if (!valid) throw std::invalid_argument("invalid_tag_arguments"); };
	require(def && def->Constructible() && (!tag.parent || def->transform == TransformMode::Interpolate));
	if (def->unit == "bgr") {
		require(ColorValue(tree.Slice(NumericToken(tree, tag.argument))).has_value());
		return;
	}
	if (def->shape == Shape::Function || name == "t") {
		auto raw = tree.Slice(NumericToken(tree, tag.argument));
		require(raw.starts_with('(') && raw.ends_with(')'));
	}
	auto count = ParameterCount(*def, tag);
	require(count != 0);
	auto signature = def->EditorParameters(count);
	std::vector<double> values;
	for (size_t i = 0; i < count; ++i) {
		auto p = def->Writable() ? ScalarParameter(*def, tag) : ReadParameter(tree, tag, *def, signature, i);
		if (p.role == "modifiers") continue;
		require(p.value.has_value());
		if (p.role == "relative_size") {
			require(tag.parent && std::isfinite(*p.value) && *p.value >= INT32_MIN && *p.value <= INT32_MAX);
			return;
		}
		values.push_back(*p.value);
	}
	if (name != "t") {
		// ParseValue already checked the scalar domain that Format enforces for new tags.
		ValidateTagValues(*def, values);
		return;
	}
	TransformArguments form{.count = count};
	require(form.Valid() && !tag.parent && index + 1 < tree.Tags().size() && tree.Tags()[index + 1].parent == index);
	if (form.HasTimes()) require(values[0] < values[1]);
	if (form.HasAcceleration()) require(values.back() > 0);
	for (size_t i = index + 1; i < tree.Tags().size() && tree.Tags()[i].parent == index; ++i) {
		ValidateArguments(tree, i);
	}
}

void StructuredEdit::SetArgument(TagHandle const& node, size_t slot, double value) {
	if (node.tree != tree || node.index >= tree->Tags().size()) throw std::invalid_argument("foreign_node");
	auto const& tag = tree->Tags()[node.index];
	auto def = Lookup(tree->Slice(tag.name));
	if (!def || !def->Constructible()) throw std::invalid_argument("invalid_tag_arguments");
	auto count = ParameterCount(*def, tag);
	if (!slot || slot > count || !std::isfinite(value) || value < INT32_MIN || value > INT32_MAX)
		throw std::invalid_argument("invalid_tag_arguments");
	if (def->Writable()) {
		RegisterScalar(node, value, true);
		return;
	}
	auto p = ReadParameter(*tree, tag, *def, def->EditorParameters(count), slot - 1);
	if (!p.value || p.role == "relative_size") throw std::invalid_argument("unsafe_span");
	auto token = NumericToken(*tree, p.span);
	auto replacement = value == p.value ? std::string(tree->Slice(token)) : Format("fsp", value);
	patches.push_back({.span = token, .anchor = node.index, .wrap = false, .argument = std::move(replacement)});
}

// Drawing mode and resets can reinterpret the untouched suffix of a source line.
static void CheckInsertion(std::span<BuiltTag const> items) {
	for (auto const& item : items)
		if (item.name == "p" || item.name == "r") throw std::invalid_argument("unsafe_span");
}

void StructuredEdit::Write(TagHandle const& node, Placement where, std::vector<BuiltTag> items) {
	CheckInsertion(items);
	if (node.tree != tree || node.index >= tree->Tags().size()) throw std::invalid_argument("foreign_node");
	auto const& tag = tree->Tags()[node.index];
	auto def = Lookup(tree->Slice(tag.name));
	if (!def || where == Placement::Append || items.empty()) throw std::invalid_argument("unsafe_span");
	if (tag.parent) {
		// Keep the authored channel alias and surrounding padding inside a transform.
		auto replacement = Lookup(items[0].name);
		if (where != Placement::Replace || items.size() != 1 || def->unit != "bgr" || !replacement || replacement->writes != def->writes)
			throw std::invalid_argument("unsafe_span");
		patches.push_back({.span = NumericToken(*tree, tag.argument), .anchor = node.index, .wrap = false,
						   .argument = items[0].raw.substr(1 + items[0].name.size())});
		return;
	}
	if (where == Placement::Replace) {
		if (!def->ReplaceableCompound() && !tag.editable) throw std::invalid_argument("unsafe_span");
		auto argument = tree->Slice(tag.argument);
		if (def->writes == field::Karaoke && ParseTagInteger(argument).value_or(-1) < 0) throw std::invalid_argument("invalid_duration");
		if (def->writes == field::Clip || def->name == "move" || def->name == "pos") {
			std::vector<double> values;
			for (auto slot : tag.slots) {
				auto value = ParseTagDecimal(tree->Slice(slot));
				if (!value) throw std::invalid_argument("invalid_coordinates");
				values.push_back(*value);
			}
			if (!argument.starts_with('(') || !argument.ends_with(')')) throw std::invalid_argument("unsafe_span");
			ValidateTagValues(*def, values);
		}
		if (def->unit == "bgr" && !ColorValue(argument)) throw std::invalid_argument("invalid_color");
	}
	auto range = tag.span;
	if (where == Placement::After) range.start = range.End();
	if (where != Placement::Replace) range.length = 0;
	patches.push_back({.span = range, .anchor = node.index, .tags = std::move(items), .wrap = false});
}
void StructuredEdit::Write(SourceAnchor const& anchor, Placement where, std::vector<BuiltTag> items) {
	if (anchor.tree != tree) throw std::invalid_argument("foreign_node");
	CheckInsertion(items);
	bool block = anchor.kind == "override";
	if (items.empty() || (block ? where != Placement::Append : where != Placement::Before && where != Placement::After)) throw std::invalid_argument("unsafe_span");
	auto offset = block ? anchor.span.End() - 1 : where == Placement::Before ? anchor.span.start
																			 : anchor.span.End();
	patches.push_back({.span = {.start = offset, .length = 0}, .anchor = {}, .tags = std::move(items), .wrap = !block});
}

std::string StructuredEdit::ApplyPatches() const {
	auto const& source = tree->Source();
	auto const& tags = tree->Tags();
	if (source.find('\0') != source.npos || !tree->Diagnostics().empty() || agi::ass::HasDisputedBraceBlock(source)) throw std::invalid_argument("unsafe_span");
	for (auto const& tag : tags)
		if (!Lookup(tree->Slice(tag.name))) throw std::invalid_argument("unknown_tag");
	std::vector<Patch const *> order;
	std::vector<bool> replaced(tags.size()), validate(tags.size());
	for (auto const& patch : patches) {
		order.push_back(&patch);
		if (patch.argument) {
			auto index = *patch.anchor;
			// Validating a transform already covers every modifier in both snapshots.
			validate[tags[index].parent.value_or(index)] = true;
		}
		else if (patch.span.length) replaced[*patch.anchor] = true;
	}
	for (auto const& change : changes) {
		if (!change.validate_scope) continue;
		validate[tags[change.index].parent.value_or(change.index)] = true;
	}
	for (size_t i = 0; i < tags.size(); ++i) {
		if (!validate[i]) continue;
		if (replaced[i]) throw std::invalid_argument("overlapping_edits");
		ValidateArguments(*tree, i);
	}
	auto less = [](Patch const *a, Patch const *b) {
		return a->span.start != b->span.start ? a->span.start < b->span.start : a->span.length < b->span.length;
	};
	if (!std::ranges::is_sorted(order, less)) std::ranges::stable_sort(order, less);
	std::vector<Change const *> scalar(tags.size());
	for (auto const& change : changes) {
		auto parent = tags[change.index].parent;
		if (scalar[change.index] || replaced[change.index] || (parent && replaced[*parent])) throw std::invalid_argument("overlapping_edits");
		scalar[change.index] = &change;
	}
	for (auto p : order)
		if (p->anchor && scalar[*p->anchor] && !scalar[*p->anchor]->number) throw std::invalid_argument("overlapping_edits");
	std::string output;
	std::vector<TextSpan> inserted;
	auto emit = [&](std::string const& raw) {
		inserted.push_back({.start = output.size(), .length = raw.size()});
		output += raw;
	};
	size_t cursor = 0, next = 0;
	if (!additions.empty()) {
		if (source.starts_with("{}") || source.starts_with("{\\")) cursor = 1;
		output += '{';
		for (auto const& item : additions) emit(item.first);
		if (!cursor) output += '}';
	}
	auto copy = [&](TextSpan range) {
		if (range.start < cursor) throw std::invalid_argument("overlapping_edits");
		output.append(source, cursor, range.start - cursor);
		cursor = range.End();
	};
	auto flush = [&](size_t end) {
		while (next < order.size() && order[next]->span.start <= end) {
			auto p = order[next++];
			copy(p->span);
			if (p->argument) output += *p->argument;
			if (p->wrap) output += '{';
			for (auto const& item : p->tags) emit(item.raw);
			if (p->wrap) output += '}';
		}
	};
	for (auto change : scalar)
		if (change) {
			auto range = change->number ? change->digits : tags[change->index].span;
			flush(range.start);
			copy(range);
			output += change->replacement;
		}
	flush(source.size());
	output.append(source, cursor);
	auto candidate = ParseDialogueText(std::move(output));
	if (!candidate->Diagnostics().empty()) throw std::invalid_argument("unsafe_span");
	// Inserted spans must remain entire top-level commands. Retained children
	// must still point to their original (possibly shifted) parent.
	size_t old = 0, added = 0;
	std::vector<size_t> mapping(tags.size());
	auto skip = [&] {
		while (old < tags.size() && (replaced[old] || (tags[old].parent && replaced[*tags[old].parent]) || (scalar[old] && !scalar[old]->number))) ++old;
	};
	auto const& after = candidate->Tags();
	for (size_t i = 0; i < after.size(); ++i) {
		auto const& tag = after[i];
		if (added < inserted.size() && tag.span == inserted[added] && !tag.parent) {
			++added;
			auto parent = i;
			while (i + 1 < after.size() && after[i + 1].parent == parent) ++i;
			continue;
		}
		skip();
		if (old == tags.size()) throw std::invalid_argument("unsafe_span");
		auto const& original = tags[old];
		if (tree->Slice(original.name) != candidate->Slice(tag.name) || (original.parent ? tag.parent != mapping[*original.parent] : tag.parent.has_value()) ||
			tag.value.number != (scalar[old] ? scalar[old]->number : original.value.number)) throw std::invalid_argument("unsafe_span");
		if (validate[old]) ValidateArguments(*candidate, i);
		mapping[old++] = i;
	}
	skip();
	if (old != tags.size() || added != inserted.size()) throw std::invalid_argument("unsafe_span");
	return candidate->Source();
}

StructuredEdit::StructuredEdit(Snapshot source) : tree(std::move(source)) {
	if (!tree) throw std::invalid_argument("foreign_node");
}
Tag const& StructuredEdit::Check(TagHandle const& node) const {
	if (tree != node.tree || node.index >= tree->Tags().size()) throw std::invalid_argument("foreign_node");
	auto const& tag = tree->Tags()[node.index];
	if (!tag.editable) throw std::invalid_argument("unsafe_span");
	return tag;
}
void StructuredEdit::SetValue(TagHandle const& node, double value) {
	RegisterScalar(node, value, false);
}
void StructuredEdit::RegisterScalar(TagHandle const& node, double value, bool validate_scope) {
	auto const& tag = Check(node);
	auto name = tree->Slice(tag.name);
	auto result = Format(name, value);
	if (Lookup(name)->scalar == ScalarType::Alpha) result = result.substr(2, 2);
	if (tag.value.number == value) result = tree->Slice(tag.value.digits);
	changes.push_back({.index = node.index, .number = value, .replacement = std::move(result),
					   .digits = tag.value.digits, .validate_scope = validate_scope});
}
void StructuredEdit::Remove(TagHandle const& node) {
	(void)Check(node);
	changes.push_back({.index = node.index, .number = {}, .replacement = {}});
}
void StructuredEdit::Prepend(std::string_view name, double value) {
	additions.emplace_back("\\" + std::string(name) + Format(name, value), value);
}

std::string StructuredEdit::Apply() const {
	auto const& source = tree->Source();
	if (!patches.empty() || std::ranges::any_of(changes, &Change::validate_scope)) return ApplyPatches();
	if (changes.empty() && additions.empty()) return source;
	if (source.find('\0') != source.npos) throw std::invalid_argument("unsafe_span");
	auto const& tags = tree->Tags();
	std::vector<Change const *> indexed(tags.size());
	for (auto const& change : changes) {
		if (indexed[change.index]) throw std::invalid_argument("overlapping_edits");
		indexed[change.index] = &change;
	}
	std::string output;
	size_t cursor = 0;
	if (!additions.empty()) {
		auto const& blocks = tree->Blocks();
		if (!blocks.empty() && blocks.front().kind == BlockKind::Error) throw std::invalid_argument("unsafe_span");
		if (source.starts_with("{}") || (!tags.empty() && blocks.front().kind == BlockKind::Override && tags.front().span.start == 1 && tags.front().name.length)) cursor = 1;
		output += '{';
		for (auto const& item : additions) output += item.first;
		if (!cursor) output += '}';
	}
	// Tags are already ordered. Only scalar leaves can be edited, so disjoint
	// indices imply disjoint byte intervals even inside nested transforms.
	struct Shift {
		size_t before, after;
	};
	std::vector<Shift> shifts{{.before = cursor, .after = output.size()}};
	std::vector<size_t> remaining(tags.size());
	for (size_t i = 0; i < tags.size(); ++i) {
		auto const& tag = tags[i];
		auto change = indexed[i];
		if (tag.parent && (!change || change->number)) ++remaining[*tag.parent];
		if (!change) continue;
		auto range = change->number ? change->digits : tag.span;
		if (range.start < cursor) throw std::invalid_argument("overlapping_edits");
		output.append(source, cursor, range.start - cursor);
		output += change->replacement;
		cursor = range.End();
		shifts.push_back({.before = cursor, .after = output.size()});
	}
	for (auto const& change : changes) {
		auto parent = tags[change.index].parent;
		if (parent && !remaining[*parent]) throw std::invalid_argument("empty_transform");
	}
	output.append(source, cursor);
	if (output == source) return output;
	auto parsed = ParseDialogueText(std::move(output));
	auto const& after = parsed->Tags();
	size_t next = 0;
	auto require = [](bool ok) {
		if (!ok) throw std::invalid_argument("unsafe_span");
	};
	for (auto const& [raw, number] : additions) {
		require(next < after.size());
		auto const& tag = after[next++];
		require(!tag.parent && parsed->Slice(tag.span) == raw && tag.value.number == number);
	}
	std::vector<size_t> mapped(tags.size());
	for (size_t i = 0; i < tags.size(); ++i) {
		auto change = indexed[i];
		if (change && !change->number) continue;
		require(next < after.size());
		mapped[i] = next;
		auto const& old = tags[i];
		auto const& tag = after[next++];
		require(parsed->Slice(tag.name) == tree->Slice(old.name));
		require(old.parent ? tag.parent == mapped[*old.parent] : !tag.parent);
		require(tag.value.status == old.value.status);
		require(tag.value.number == (change ? change->number : old.value.number));
	}
	require(next == after.size());
	// Retained diagnostics may shift with the patch. A changed or new error
	// must never be hidden by a pre-existing malformed block elsewhere.
	auto const& before = tree->Diagnostics();
	size_t index = 0, shift = 0;
	for (auto const& issue : parsed->Diagnostics()) {
		while (shift + 1 < shifts.size() && shifts[shift + 1].after <= issue.span.start) ++shift;
		require(issue.span.start >= shifts[shift].after);
		auto original = issue.span.start - shifts[shift].after + shifts[shift].before;
		while (index < before.size() && before[index].span.start < original) ++index;
		require(index < before.size() && before[index].span.start == original && before[index].code == issue.code && before[index].span.length == issue.span.length);
		++index;
	}
	return parsed->Source();
}
}
