// Copyright (c) 2026

#include "ass_style_resolution.h"
#include "translation_service.h"

#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"

#include <libaegisub/string_utils.h>
#include <libaegisub/format.h>

#include <algorithm>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace {

std::string to_string(agi::util::strings::view value) {
	return std::string(value.begin(), value.end());
}

std::string definition_key(std::string const& name) {
	auto stripped = AssCompat::StripStyleCompatibilityPrefix(name);
	if (stripped.empty())
		return "Default";
	return to_string(stripped);
}

std::string event_lookup_key(std::string const& name) {
	auto stripped = AssCompat::StripStyleCompatibilityPrefix(name);
	if (agi::util::strings::iequals(stripped, "Default"))
		return "Default";
	return stripped.empty() ? "Default" : to_string(stripped);
}

bool can_canonicalize_definition(std::string const& key) {
	return !agi::util::strings::iequals(key, "Default") || key == "Default";
}

bool same_style_body(AssStyle const& a, AssStyle const& b) {
	return a.font == b.font
		&& a.fontsize == b.fontsize
		&& a.primary == b.primary
		&& a.secondary == b.secondary
		&& a.outline == b.outline
		&& a.shadow == b.shadow
		&& a.bold == b.bold
		&& a.italic == b.italic
		&& a.underline == b.underline
		&& a.strikeout == b.strikeout
		&& a.scalex == b.scalex
		&& a.scaley == b.scaley
		&& a.spacing == b.spacing
		&& a.angle == b.angle
		&& a.borderstyle == b.borderstyle
		&& a.outline_w == b.outline_w
		&& a.shadow_w == b.shadow_w
		&& a.alignment == b.alignment
		&& a.Margin == b.Margin
		&& a.encoding == b.encoding;
}

template<class AssFileT>
auto resolve_event_style_impl(AssFileT& file, std::string const& name) -> decltype(&*file.Styles.begin()) {
	for (auto it = file.Styles.rbegin(); it != file.Styles.rend(); ++it) {
		if (AssCompat::StyleNamesMatch(it->name, name))
			return &*it;
	}
	return nullptr;
}

template<class AssFileT>
auto resolve_reset_style_impl(AssFileT& file, std::string const& name) -> decltype(&*file.Styles.begin()) {
	for (auto it = file.Styles.rbegin(); it != file.Styles.rend(); ++it) {
		if (definition_key(it->name) == name)
			return &*it;
	}
	return nullptr;
}

}

namespace aegisub::ass_style_resolution {

AssStyle *ResolveEventStyle(AssFile& file, std::string const& name) {
	return resolve_event_style_impl(file, name);
}

AssStyle const *ResolveEventStyle(AssFile const& file, std::string const& name) {
	return resolve_event_style_impl(file, name);
}

AssStyle *ResolveResetStyle(AssFile& file, std::string const& name) {
	return resolve_reset_style_impl(file, name);
}

AssStyle const *ResolveResetStyle(AssFile const& file, std::string const& name) {
	return resolve_reset_style_impl(file, name);
}

std::vector<ReferenceGroup> CompareReferences(StyleResolutionGraph const& before,
	StyleResolutionGraph const& after, std::vector<int> const& origins, bool changes_only) {
	if (before.usages.size() != after.usages.size())
		throw std::logic_error("Style review changed the number of references");
	std::vector<ReferenceGroup> result;
	std::map<std::tuple<StyleUsageKind, std::string, std::string, Targets, Targets, bool>, size_t> groups;
	for (size_t i = 0; i < before.usages.size(); ++i) {
		auto const& a = before.usages[i];
		auto const& b = after.usages[i];
		if (a.kind != b.kind || a.line_number != b.line_number)
			throw std::logic_error("Style review changed the reference order");
		if (a.targets.libass.reason == Reason::BareReset) continue;
		auto targets = b.targets;
		for (auto *target : {&targets.libass, &targets.xy})
			if (target->row >= 0) target->row = origins.at(target->row);
		if (changes_only && a.raw_name == b.raw_name && a.targets == targets) continue;
		auto [it, fresh] = groups.try_emplace(std::make_tuple(a.kind, a.raw_name, b.raw_name, a.targets, targets, a.comment), result.size());
		if (fresh) result.push_back({.kind = a.kind, .raw = a.raw_name, .proposed = b.raw_name,
			.before = a.targets, .after = targets, .comment = a.comment, .uses = {}, .lines = {}});
		auto& group = result[it->second];
		group.uses.push_back(i);
		if (group.lines.empty() || group.lines.back() != a.line_number) group.lines.push_back(a.line_number);
	}
	std::ranges::stable_partition(result, [](auto const& g) { return g.before.libass != g.before.xy; });
	return result;
}

void RewriteReferences(StyleResolutionGraph const& graph, std::map<size_t, std::string> const& replacements) {
	// Work backwards so earlier byte offsets remain valid across repeated resets.
	for (auto const& [index, name] : replacements | std::views::reverse) {
		auto const& use = graph.usages.at(index);
		if (use.targets.libass.reason == Reason::Unknown || use.targets.libass.reason == Reason::BareReset)
			throw std::logic_error("Cannot redirect an unparsed or bare reset");
		if (use.kind == StyleUsageKind::EventStyle) use.line->Style = name;
		else {
			auto text = use.line->Text.get();
			text.replace(use.offset, use.raw_name.size(), name);
			use.line->Text = std::move(text);
		}
	}
}

bool UpdateStyleReferences(AssFile& file, AssStyle const& source, std::string const *new_name) {
	auto graph = BuildStyleResolutionGraph(file);
	std::map<size_t, std::string> edits;
	for (size_t i = 0; i < graph.usages.size(); ++i) {
		auto const& use = graph.usages[i];
		if (!use.resolved || use.targets.libass != use.targets.xy || graph.styles[use.resolved_style].style != &source) continue;
		if (!new_name) return true;
		// An event name can contain characters which would start another override tag.
		auto name = use.strict_lookup ? definition_key(*new_name) : *new_name;
		if (use.strict_lookup && (name.find_first_of("\\{}()") != std::string::npos || agi::util::strings::trim_copy(name) != name)) continue;
		edits[i] = std::move(name);
	}
	RewriteReferences(graph, edits);
	return !edits.empty();
}

Targets StyleResolutionGraph::Event(std::string const& raw) const {
	auto key = event_lookup_key(raw);
	auto lookup = [&](auto const& table) -> Target {
		if (auto match = table.find(key); match != table.end()) return match->second;
		if (auto fallback = table.find("Default"); fallback != table.end())
			return {.row = fallback->second.row, .reason = Reason::DefaultFallback};
		return {};
	};
	return {.libass = lookup(libass), .xy = lookup(xy)};
}

std::string StyleResolutionGraph::Choice(std::string const& raw) const {
	auto [a, b] = Event(raw);
	if (a.reason != Reason::Direct || b.reason != Reason::Direct) return {};
	if (a != b && !same_style_body(*styles[a.row].style, *styles[b.row].style)) return {};
	return styles[a.row].definition_key;
}

bool StyleResolutionGraph::Matches(std::string const& raw, std::string const& choice) const {
	return !choice.empty() && Choice(raw) == choice;
}

AssStyle *StyleResolutionGraph::Editable(std::string const& raw) const {
	auto [a, b] = Event(raw);
	return a == b && a.reason == Reason::Direct ? styles[a.row].style : nullptr;
}

std::vector<std::string> StyleResolutionGraph::Choices() const {
	std::vector<std::string> result;
	for (auto const& record : styles)
		if (!record.shadowed && Matches(record.definition_key, record.definition_key))
			result.push_back(record.definition_key);
	return result;
}

bool StyleResolutionGraph::HasIssues() const {
	return std::ranges::any_of(styles, [](auto const& row) {
		return row.shadowed || row.has_compatibility_prefix || row.has_default_case_confusion;
	}) || std::ranges::any_of(usages, [](auto const& use) {
		return use.targets.libass.reason != Reason::BareReset && (!use.resolved || use.targets.libass != use.targets.xy);
	});
}

std::string DescribeTarget(Target target, int original_count) {
	std::string row = target.row >= 0 ? "#" + std::to_string(target.row + 1) : _("Built-in default");
	if (original_count >= 0 && target.row >= original_count)
		row = agi::format(_("New %d").c_str(), target.row - original_count + 1);
	switch (target.reason) {
		case Reason::Alias: return agi::format(_("%s (generated alias)").c_str(), row);
		case Reason::DefaultFallback: return agi::format(_("%s (Default fallback)").c_str(), row);
		case Reason::EventFallback: return agi::format(_("%s (event fallback)").c_str(), row);
		case Reason::BareReset: return agi::format(_("%s (event style)").c_str(), row);
		case Reason::Unknown: return _("Unknown");
		default: return row;
	}
}

std::string DescribeTargets(Targets const& targets, int original_count) {
	return "libass " + DescribeTarget(targets.libass, original_count) + " / xy-VSFilter " + DescribeTarget(targets.xy, original_count);
}

static void insert_xy(StyleResolutionGraph& graph, StyleRecord const& record) {
	auto const& key = record.definition_key;
	auto [it, inserted] = graph.xy.emplace(key, Target{.row = record.index, .reason = Reason::Direct});
	if (inserted) return;
	auto old = it->second;
	if (old.row >= 0 && same_style_body(*graph.styles[old.row].style, *record.style)) {
		// xy keeps the first copy, but the key now has an explicit definition.
		it->second.reason = Reason::Direct;
		return;
	}
	it->second = {.row = record.index, .reason = Reason::Direct};
	// xy assigns the displaced definition the first free suffix at insertion time.
	auto first_digit = key.find_last_not_of("0123456789") + 1;
	auto base = key.substr(0, first_digit);
	unsigned suffix = 1;
	if (first_digit < key.size()) {
		auto end = key.data() + key.size();
		if (std::from_chars(key.data() + first_digit, end, suffix).ec != std::errc{}) {
			it->second = {.row = -1, .reason = Reason::Unknown};
			return;
		}
	}
	std::string alias;
	do {
		if (suffix == std::numeric_limits<unsigned>::max()) {
			it->second = {.row = -1, .reason = Reason::Unknown};
			return;
		}
		alias = base + std::to_string(++suffix);
	} while (graph.xy.contains(alias));
	graph.xy.emplace(alias, Target{.row = old.row, .reason = Reason::Alias});
}

StyleResolutionGraph BuildStyleDefinitions(AssFile& file) {
	StyleResolutionGraph graph;
	std::map<std::string, std::vector<int>> groups;

	int index = 0;
	for (auto& style : file.Styles) {
		StyleRecord record;
		record.style = &style;
		record.index = index++;
		record.raw_name = style.name;
		record.definition_key = definition_key(style.name);
		record.canonical_name = record.definition_key;
		record.has_compatibility_prefix = record.raw_name != record.definition_key;
		record.has_default_case_confusion = agi::util::strings::iequals(record.definition_key, "Default")
			&& record.definition_key != "Default";
		groups[record.definition_key].push_back(static_cast<int>(graph.styles.size()));
		graph.libass[record.definition_key] = {.row = record.index, .reason = Reason::Direct};
		insert_xy(graph, record);
		graph.styles.push_back(std::move(record));
	}

	for (auto const& group : groups) {
		auto const& members = group.second;
		int winner = members.empty() ? -1 : members.back();
		for (auto member : members) {
			graph.styles[member].group_winner = winner;
			graph.styles[member].shadowed = member != winner;
			if (winner >= 0 && member != winner)
				graph.styles[member].same_as_winner = same_style_body(*graph.styles[member].style, *graph.styles[winner].style);
		}
	}

	return graph;
}

StyleResolutionGraph BuildStyleResolutionGraph(AssFile& file) {
	auto graph = BuildStyleDefinitions(file);
	int number = 0;
	for (auto& line : file.Events) {
		++number;
		auto event = graph.Event(line.Style.get());
		auto add = [&](StyleUsageKind kind, std::string raw, Targets targets, size_t offset) {
			bool hit = targets.libass.reason == Reason::Direct;
			graph.usages.push_back({.kind = kind, .line = &line, .raw_name = std::move(raw),
				.resolved_style = hit ? targets.libass.row : -1, .line_number = number, .resolved = hit,
				.strict_lookup = kind == StyleUsageKind::ResetTag, .targets = targets, .offset = offset, .comment = line.Comment});
		};
		add(StyleUsageKind::EventStyle, line.Style.get(), event, 0);
		if (line.Text.get().find("\\r") == std::string::npos) continue;
		size_t offset = 0;
		for (auto const& block : line.ParseTags()) {
			auto const& text = block->GetRawText();
			if (block->GetType() == AssBlockType::OVERRIDE) {
				// Keep byte ranges so editing a reset cannot reformat neighbouring tags.
				int depth = 0;
				for (size_t i = 0; i < text.size(); ++i) {
					if (text[i] == '(') ++depth;
					if (text[i] == ')') --depth;
					if (text.compare(i, 2, "\\r") != 0) continue;
					auto start = i + 2;
					auto raw = text.substr(start, text.find('\\', start) - start);
					auto lookup = [&](auto const& table, Target base) -> Target {
						if (depth || raw.find_first_of("(){}") != std::string::npos || agi::util::strings::trim_copy(raw) != raw)
							return {.row = -1, .reason = Reason::Unknown};
						if (raw.empty()) return {.row = base.row, .reason = Reason::BareReset};
						if (auto it = table.find(raw); it != table.end()) return it->second;
						return {.row = base.row, .reason = Reason::EventFallback};
					};
					add(StyleUsageKind::ResetTag, raw, {.libass = lookup(graph.libass, event.libass), .xy = lookup(graph.xy, event.xy)}, offset + 1 + start);
				}
			}
			offset += block->GetRawLength();
		}
	}
	return graph;
}

StyleCleanPlan BuildStyleCleanPlan(StyleResolutionGraph const& graph) {
	StyleCleanPlan plan;
	std::map<AssStyle *, std::string> final_names;
	std::set<std::string> occupied;
	for (auto const& [key, target] : graph.xy) occupied.insert(key);
	for (auto const& usage : graph.usages) occupied.insert(usage.raw_name);
	for (auto const& record : graph.styles) {
		if (record.shadowed) {
			if (record.same_as_winner) {
				plan.deletions.push_back(record.style);
				continue;
			}
			auto base = record.definition_key + "_old";
			auto name = base;
			for (int i = 2; !occupied.insert(name).second; ++i)
				name = base + std::to_string(i);
			final_names[record.style] = name;
		}
		else if (record.raw_name != record.canonical_name && can_canonicalize_definition(record.definition_key))
			final_names[record.style] = record.canonical_name;
		if (auto it = final_names.find(record.style); it != final_names.end())
			plan.renames.push_back({.style = record.style, .new_name = it->second});
	}

	for (auto const& usage : graph.usages) {
		if (usage.kind != StyleUsageKind::EventStyle || !usage.line || usage.resolved_style < 0 || usage.targets.libass != usage.targets.xy)
			continue;

		auto const& record = graph.styles[usage.resolved_style];
		auto target_name = event_lookup_key(record.canonical_name);
		auto final_name = final_names.find(record.style);
		if (final_name != final_names.end())
			target_name = event_lookup_key(final_name->second);

		if (usage.raw_name != target_name)
			plan.event_updates.push_back({usage.line, usage.raw_name, target_name, record.raw_name, usage.line_number});
	}

	return plan;
}

void ApplyStyleCleanPlan(StyleCleanPlan const& plan) {
	for (auto const& update : plan.event_updates) {
		if (update.line)
			update.line->Style = update.new_name;
	}

	for (auto const& rename : plan.renames) {
		if (!rename.style)
			continue;
		rename.style->name = rename.new_name;
		rename.style->UpdateData();
	}

	for (auto *style : plan.deletions)
		delete style;
}

std::string BuildStyleIssueTooltip(StyleResolutionGraph const& graph, int style_index) {
	if (style_index < 0 || style_index >= static_cast<int>(graph.styles.size()))
		return {};

	auto const& record = graph.styles[style_index];
	std::ostringstream tooltip;

	if (record.has_compatibility_prefix)
		tooltip << agi::format(_("Compatibility prefix: '%s' resolves as '%s'.\n").c_str(), record.raw_name, record.definition_key);
	if (record.has_default_case_confusion)
		tooltip << agi::format(_("Default-like definition: Event Style lookup does not use this as 'Default'. Strict \\r%s may still use it.\n").c_str(), record.definition_key);
	if (record.shadowed) {
		auto const& winner = graph.styles[record.group_winner];
		tooltip << agi::format(_("Shadowed by later style '%s' for event name '%s'.\n").c_str(), winner.raw_name, winner.definition_key);
	}
	else {
		bool has_shadowed = std::any_of(graph.styles.begin(), graph.styles.end(),
			[&](auto const& other) { return other.group_winner == style_index && other.shadowed; });
		if (has_shadowed)
			tooltip << agi::format(_("Renderer winner for Event Style key '%s'.\n").c_str(), record.definition_key);
	}

	if (record.same_as_winner)
		tooltip << _("The shadowed style has the same content as the winner and can be merged.\n");

	return tooltip.str();
}

}
