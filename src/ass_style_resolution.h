// Copyright (c) 2026

#pragma once

#include <map>
#include <string>
#include <vector>

class AssDialogue;
class AssFile;
class AssStyle;

namespace aegisub::ass_style_resolution {

enum class StyleUsageKind {
	EventStyle,
	ResetTag
};

enum class Reason : unsigned char { Direct, Alias, DefaultFallback, Builtin, EventFallback, BareReset, Unknown };

struct Target {
	int row = -1;
	Reason reason = Reason::Builtin;
	auto operator<=>(Target const&) const = default;
};

struct Targets {
	Target libass, xy;
	auto operator<=>(Targets const&) const = default;
};

struct StyleRecord {
	AssStyle *style = nullptr;
	int index = -1;
	std::string raw_name;
	std::string definition_key;
	std::string canonical_name;
	int group_winner = -1;
	bool has_compatibility_prefix = false;
	bool has_default_case_confusion = false;
	bool shadowed = false;
	bool same_as_winner = false;
};

struct StyleUsage {
	StyleUsageKind kind = StyleUsageKind::EventStyle;
	AssDialogue *line = nullptr;
	std::string raw_name;
	int resolved_style = -1;
	int line_number = -1;
	bool resolved = false;
	bool strict_lookup = false;
	Targets targets;
	size_t offset = 0;
	bool comment = false;
};

struct StyleResolutionGraph {
	std::vector<StyleRecord> styles;
	std::vector<StyleUsage> usages;
	std::map<std::string, Target> libass, xy;

	[[nodiscard]] Targets Event(std::string const& raw) const;
	[[nodiscard]] std::vector<std::string> Choices() const;
	[[nodiscard]] std::string Choice(std::string const& raw) const;
	[[nodiscard]] bool Matches(std::string const& raw, std::string const& choice) const;
	[[nodiscard]] AssStyle *Editable(std::string const& raw) const;
	[[nodiscard]] bool HasIssues() const;
};

struct ReferenceGroup {
	StyleUsageKind kind;
	std::string raw, proposed;
	Targets before, after;
	bool comment;
	std::vector<size_t> uses;
	std::vector<int> lines;
};

/// Use original row identities on both sides. New definitions follow the original range.
std::vector<ReferenceGroup> CompareReferences(StyleResolutionGraph const& before,
	StyleResolutionGraph const& after, std::vector<int> const& origins, bool changes_only = true);
void RewriteReferences(StyleResolutionGraph const& graph, std::map<size_t, std::string> const& replacements);

struct StyleRename {
	AssStyle *style = nullptr;
	std::string new_name;
};

struct EventStyleUpdate {
	AssDialogue *line = nullptr;
	std::string old_name;
	std::string new_name;
	std::string resolved_style_name;
	int line_number = -1;
};

struct StyleCleanPlan {
	std::vector<StyleRename> renames;
	std::vector<AssStyle *> deletions;
	std::vector<EventStyleUpdate> event_updates;
};

AssStyle *ResolveEventStyle(AssFile& file, std::string const& name);
AssStyle const *ResolveEventStyle(AssFile const& file, std::string const& name);
AssStyle *ResolveResetStyle(AssFile& file, std::string const& name);
AssStyle const *ResolveResetStyle(AssFile const& file, std::string const& name);

[[nodiscard]] bool IsSafeResetName(std::string const& name);

/// Resolve against the original definitions before renaming source. A null name only probes for uses.
bool UpdateStyleReferences(AssFile& file, AssStyle const& source, std::string const *new_name);

StyleResolutionGraph BuildStyleDefinitions(AssFile& file);
StyleResolutionGraph BuildStyleResolutionGraph(AssFile& file);
std::string DescribeTargets(Targets const& targets, int original_count = -1);
std::string DescribeTarget(Target target, int original_count = -1);
StyleCleanPlan BuildStyleCleanPlan(StyleResolutionGraph const& graph);
void ApplyStyleCleanPlan(StyleCleanPlan const& plan);

std::string BuildStyleIssueTooltip(StyleResolutionGraph const& graph, int style_index);

}
