#pragma once

#include "semantics.h"
#include <stdexcept>

namespace aegisub::ass {
struct LineVersion {
	std::uint64_t document;
	std::int64_t revision;
	int line;
	std::uint64_t context;
	bool operator==(LineVersion const&) const = default;
};

enum class StaticAction : std::uint8_t { Border,
										 Position,
										 Output,
										 Property,
										 BlurTransform };
enum class Capability : std::uint8_t { Syntax,
									   Model,
									   Preview,
									   Publish };
// Upper bound only. Each candidate must also pass its operation's checks.
Capability StaticCapability(Target target, StaticAction action);
struct TargetFailure : std::invalid_argument {
	Target target;
	Fields field;
	std::optional<double> original, candidate;
	TargetFailure(char const *reason, Target target, Fields field = 0, std::optional<double> original = {}, std::optional<double> candidate = {});
};
void CheckTargets(std::span<Context const> targets, StaticAction action);
}
