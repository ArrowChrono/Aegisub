#include "output_optimization.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace aegisub::ass {
namespace {
struct Token {
	Fields writes;
	std::string canonical;
	bool unused, common = false;
};
struct StaticLine {
	std::vector<Run> runs;
	std::vector<Token> tokens;
};

// Keep decimal rewrites lexical. A binary64 round trip alone could change
// significant digits in an authored decimal or round two distinct axes together.
std::string Decimal(std::string_view raw) {
	if (raw.empty() || raw.find_first_not_of("0123456789.") != std::string_view::npos || !ParseValue("bord", raw).number)
		throw std::invalid_argument("unsupported_output_number");
	if (raw.find('.') != std::string_view::npos) {
		while (raw.ends_with('0')) raw.remove_suffix(1);
		if (raw.ends_with('.')) raw.remove_suffix(1);
	}
	while (raw.starts_with('0')) raw.remove_prefix(1);
	if (raw.empty() || raw.starts_with('.')) return "0" + std::string(raw);
	return std::string(raw);
}

constexpr Fields colors = field::Color1 | field::Color2 | field::Color3 | field::Color4 | field::Alpha;

StaticLine Inspect(Snapshot const& tree, Context const& context, bool multiple) {
	auto const& blocks = tree->Blocks();
	auto const& tags = tree->Tags();
	if (!multiple && (blocks.size() != 2 || blocks[0].kind != BlockKind::Override || blocks[1].kind != BlockKind::Text || tags.empty() || tags.front().span.start != 1))
		throw std::invalid_argument("unsupported_output_scope");
	if (blocks.size() > 256 || tags.size() > 256 || !tree->Diagnostics().empty() || HasUnmodeledMarkup(context.target, *tree))
		throw TargetFailure("unsupported_output_scope", context.target);
	auto line = Evaluate(tree, context);
	if (line.runs.empty() || !line.issues.empty() || line.damage || line.uncertain_line)
		throw std::invalid_argument("unverified_output");
	StaticLine result;
	result.tokens.reserve(tags.size());
	std::optional<size_t> common;
	size_t run = 0;
	for (auto const& op : line.operations) {
		if (!op.definition || op.binding != Binding::Exact || op.transform) throw std::invalid_argument("unsupported_output_tag");
		auto const& tag = tags[op.node];
		while (run < line.runs.size() && line.runs[run].text.start < tag.span.start) {
			if (common) result.tokens[*common].common = true;
			common.reset();
			++run;
		}
		auto name = op.definition->name;
		auto raw = tree->Slice(tag.argument);
		std::string canonical;
		bool removable = true;
		if (name == "bord" || name == "xbord" || name == "ybord" || name == "blur") {
			canonical = Decimal(raw);
			if (name == "bord") common = op.node;
		}
		else if (multiple && name == "r") {
			if (raw.find_first_of("()") != raw.npos || (!raw.empty() && !context.styles.contains(raw)))
				throw TargetFailure("unknown_reset", context.target);
			common.reset();
			canonical = raw;
			removable = false;
		}
		else if (name == "c" || name == "1c" || (multiple && op.writes && !(op.writes & ~colors))) {
			if (!raw.starts_with("&H") || (op.writes & field::Alpha ? !ParseValue("alpha", raw).number : !ColorValue(raw)))
				throw std::invalid_argument("unsupported_output_color");
			canonical = raw;
			for (char& c : canonical)
				if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
		}
		else if (multiple && op.definition->scope == Scope::Run) {
			ParseAbsolute(name, raw);
			canonical = raw;
			removable = false;
		}
		else throw std::invalid_argument("unsupported_output_tag");
		result.tokens.push_back({.writes = op.writes, .canonical = std::move(canonical), .unused = removable && line.Affected(op.node).NoEffect()});
	}
	if (common && run < line.runs.size()) result.tokens[*common].common = true;
	result.runs = std::move(line.runs);
	return result;
}

// Rewrites never remove block delimiters. Every original text run therefore
// has exactly one counterpart, even when an override becomes empty.
double VerifyRuns(Snapshot const& source, StaticLine const& before, Snapshot const& tree, StaticLine const& after, Target target) {
	if (before.runs.size() != after.runs.size()) throw TargetFailure("unverified_text", target);
	double error = 0;
	for (size_t i = 0; i < before.runs.size(); ++i) {
		auto const& a = before.runs[i];
		auto const& b = after.runs[i];
		if (source->Slice(a.text) != tree->Slice(b.text) || a.cursor != b.cursor || a.timed || b.timed)
			throw TargetFailure("unverified_text", target);
		for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
			auto const& old = a.At(bit);
			auto const& next = b.At(bit);
			if (a.SameValue(b, bit)) continue;
			if (bit != field::Blur || !old.number || !next.number || old.state != ValueState::Known || next.state != ValueState::Known)
				throw TargetFailure("unverified_output", target, bit, old.number, next.number);
			error += std::abs(*old.number - *next.number);
		}
	}
	return error;
}

enum Rewrite : std::uint8_t { Numbers = 1,
							  Colors = 2,
							  Cleanup = 4,
							  Axes = 8,
							  RoundBlur = 16,
							  ReuseStatic = 32 };
std::string RewriteCopy(OutputGrant const& grant, StaticLine const& original, unsigned rules) {
	auto const& tree = *grant.source;
	auto allowed = [&](TextSpan span) { return grant.allowed.start <= span.start && span.End() <= grant.allowed.End(); };
	std::string result;
	size_t cursor = 0;
	std::string_view horizontal, vertical;
	std::array<std::string_view, std::numeric_limits<Fields>::digits> inherited{};
	for (size_t i = 0; i < tree.Tags().size(); ++i) {
		auto const& tag = tree.Tags()[i];
		auto const& token = original.tokens[i];
		result.append(tree.Source(), cursor, tag.span.start - cursor);
		cursor = tag.span.End();
		bool writable = !(grant.protected_sources & token.writes);
		if (writable && allowed(tag.span)) {
			if ((rules & Cleanup) && token.unused && (!(rules & Axes) || !token.common)) continue;
			if ((rules & Axes) && ((token.writes == field::BorderX && horizontal == token.canonical) ||
								   (token.writes == field::BorderY && vertical == token.canonical))) continue;
		}
		if (rules & ReuseStatic) {
			if (token.writes == field::Style)
				inherited.fill({});
			else if (auto mask = token.writes & (colors | field::Blur)) {
				bool repeated = true;
				while (mask) {
					auto& previous = inherited[std::countr_zero(mask)];
					repeated &= previous == token.canonical;
					previous = token.canonical;
					mask &= mask - 1;
				}
				if (repeated && writable && allowed(tag.span)) continue;
			}
		}
		if (token.writes == field::Style)
			horizontal = vertical = {};
		else if (token.writes & field::BorderX)
			horizontal = token.canonical;
		if (token.writes != field::Style && (token.writes & field::BorderY)) vertical = token.canonical;
		bool round = (rules & RoundBlur) && token.writes == field::Blur;
		if (writable && allowed(tag.argument) && (round || (rules & (token.writes & colors ? Colors : Numbers)))) {
			result.append(tree.Slice({.start = tag.span.start, .length = tag.argument.start - tag.span.start}));
			result += round ? FormatValue("blur", std::round(*tag.value.number)).value() : token.canonical;
		}
		else result.append(tree.Slice(tag.span));
	}
	result.append(tree.Source(), cursor);
	return result;
}
}

void CheckOutputBudget(OutputBudget budget, bool can_round) {
	if (!std::isfinite(budget.limit) || budget.limit < 0 || budget.metric > OutputMetric::TotalBlurPixels ||
		(budget.limit > 0 && (budget.metric != OutputMetric::TotalBlurPixels || !can_round)))
		throw std::invalid_argument("invalid_output_budget");
}

double VerifyOutput(Snapshot const& source, Snapshot const& candidate, Context const& context) {
	return VerifyRuns(source, Inspect(source, context, true), candidate, Inspect(candidate, context, true), context.target);
}

std::vector<OutputCandidate> PreviewOutput(OutputGrant const& grant, LineVersion current, Snapshot const& live, OutputOptions const& options) {
	if (!live || grant.source != live || grant.version != current) throw std::invalid_argument("stale_source");
	if (grant.allowed.start > live->Source().size() || grant.allowed.length > live->Source().size() - grant.allowed.start) throw std::invalid_argument("outside_grant");
	CheckTargets(grant.targets, StaticAction::Output);
	if (options.order.empty() || options.order.size() > 3) throw std::invalid_argument("invalid_output_order");
	for (auto rank : options.order) {
		if (rank > OutputRank::MeasuredCost || std::ranges::count(options.order, rank) != 1) throw std::invalid_argument("invalid_output_order");
	}
	bool measured = std::ranges::find(options.order, OutputRank::MeasuredCost) != options.order.end();
	if (measured && !options.measure) throw std::invalid_argument("missing_measurement");
	auto budget = grant.budget;
	CheckOutputBudget(budget, grant.normalize_numbers && !(grant.protected_sources & field::Blur));
	std::vector<StaticLine> originals;
	originals.reserve(grant.targets.size());
	for (auto const& context : grant.targets) {
		if (HasUnmodeledMarkup(context.target, *live)) throw TargetFailure("unmodeled_markup", context.target);
		originals.push_back(Inspect(live, context, grant.multiple_runs));
		for (size_t i = 0; i < originals.front().tokens.size(); ++i)
			originals.front().tokens[i].unused &= originals.back().tokens[i].unused;
	}
	auto const& original = originals.front();
	unsigned enabled = (grant.normalize_numbers ? Numbers : 0) | (grant.normalize_colors ? Colors : 0) | (grant.remove_unused ? Cleanup : 0) | (grant.simplify_axes ? Axes : 0);
	if (grant.reuse_static) enabled |= ReuseStatic;
	if (budget.limit > 0) enabled |= RoundBlur;
	std::vector<OutputCandidate> copies;
	for (unsigned rules = 0; rules <= enabled; ++rules) {
		if (rules & ~enabled) continue;
		auto text = rules ? RewriteCopy(grant, original, rules) : live->Source();
		if (std::ranges::any_of(copies, [&](auto const& c) { return c.tree->Source() == text; })) continue;
		Snapshot tree = live;
		if (rules) tree = ParseDialogueText(std::move(text));
		auto after = rules ? Inspect(tree, grant.targets.front(), grant.multiple_runs) : original;
		double error = 0;
		for (size_t i = 0; rules && i < originals.size(); ++i) {
			auto const& context = grant.targets[i];
			auto difference = VerifyRuns(live, originals[i], tree, i ? Inspect(tree, context, grant.multiple_runs) : after, context.target);
			error = std::max(error, difference);
		}
		if (error > budget.limit) continue;
		auto& copy = copies.emplace_back(OutputCandidate{.tree = tree, .error = error});
		for (size_t i = 0; i < after.tokens.size(); ++i) {
			auto const& token = after.tokens[i];
			copy.unused += token.unused;
			copy.noncanonical += token.canonical != tree->Slice(tree->Tags()[i].argument);
		}
		auto axis = [](Token const& t) { return t.writes == field::BorderX || t.writes == field::BorderY; };
		copy.removed_axes = std::ranges::count_if(original.tokens, axis) - std::ranges::count_if(after.tokens, axis);
	}
	if (measured) {
		for (auto& copy : copies) {
			copy.cost = options.measure(copy.tree);
			if (!copy.cost) throw std::invalid_argument("missing_measurement");
		}
	}
	std::ranges::stable_sort(copies, [&](OutputCandidate const& a, OutputCandidate const& b) {
		for (auto rank : options.order) {
			if (rank == OutputRank::Bytes && a.tree->Source().size() != b.tree->Source().size()) return a.tree->Source().size() < b.tree->Source().size();
			if (rank == OutputRank::MeasuredCost && a.cost != b.cost) return a.cost < b.cost;
			if (rank == OutputRank::Editability) {
				auto score = [](OutputCandidate const& c) { return std::tie(c.unused, c.noncanonical, c.removed_axes); };
				if (score(a) != score(b)) return score(a) < score(b);
			}
		}
		return false;
	});
	return copies;
}

}
