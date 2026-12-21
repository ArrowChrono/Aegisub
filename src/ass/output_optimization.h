#pragma once

#include "rewrite_policy.h"
#include <functional>

namespace aegisub::ass {
enum class OutputMetric : std::uint8_t { Exact, TotalBlurPixels };
struct OutputBudget {
	OutputMetric metric = OutputMetric::Exact;
	double limit = 0;
};
// Output copies only. The host supplies the maximum scope and rewrite set.
struct OutputGrant {
	LineVersion version;
	Snapshot source;
	TextSpan allowed;
	std::vector<Context> targets;
	Fields protected_sources = 0;
	bool normalize_numbers = true, normalize_colors = true, remove_unused = true, simplify_axes = true;
	bool multiple_runs = false;
	bool reuse_static = false;
	OutputBudget budget;
};
enum class OutputRank : std::uint8_t { Editability,
									   Bytes,
									   MeasuredCost };
struct OutputOptions {
	std::vector<OutputRank> order{OutputRank::Editability, OutputRank::Bytes};
	// Measure every distinct verified copy under the same conditions, including the original.
	std::function<std::optional<std::uint64_t>(Snapshot const&)> measure;
};
struct OutputCandidate {
	Snapshot tree;
	size_t unused = 0, noncanonical = 0, removed_axes = 0;
	std::optional<std::uint64_t> cost;
	double error = 0;
};
std::vector<OutputCandidate> PreviewOutput(OutputGrant const& grant, LineVersion current, Snapshot const& live, OutputOptions const& options);

void CheckOutputBudget(OutputBudget budget, bool can_round);
// Re-evaluate a persisted multi-run copy against that target's original.
double VerifyOutput(Snapshot const& source, Snapshot const& candidate, Context const& context);
}
