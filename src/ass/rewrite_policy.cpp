#include "rewrite_policy.h"

#include <algorithm>

namespace aegisub::ass {
Capability StaticCapability(Target target, StaticAction action) {
	if (target == Target::Unspecified) return Capability::Syntax;
	if (target != Target::Libass && target != Target::VSFilter) return Capability::Model;
	switch (action) {
		case StaticAction::Property:
		case StaticAction::BlurTransform:
		case StaticAction::Border:
		case StaticAction::Position: return Capability::Publish;
		case StaticAction::Output: return Capability::Preview;
	}
	return Capability::Model;
}

TargetFailure::TargetFailure(char const *reason, Target target, Fields field, std::optional<double> original, std::optional<double> candidate)
	: std::invalid_argument(reason), target(target), field(field), original(original), candidate(candidate) {}

void CheckTargets(std::span<Context const> targets, StaticAction action) {
	if (targets.empty()) throw std::invalid_argument("missing_target");
	auto needed = action == StaticAction::Output ? Capability::Preview : Capability::Publish;
	for (auto const& context : targets) {
		auto target = context.target;
		if (StaticCapability(target, action) < needed) throw TargetFailure("unsupported_target", target);
		if (std::ranges::count(targets, target, &Context::target) != 1) throw TargetFailure("duplicate_target", target);
		if (action == StaticAction::Position) {
			if (!context.styles_complete) throw TargetFailure("incomplete_styles", target);
			if (!context.duration_ms || *context.duration_ms <= 0) throw TargetFailure("invalid_duration", target);
			if (!context.effect.empty()) throw TargetFailure("nonempty_effect", target);
		}
		else if (!context.styles_complete || !context.duration_ms || *context.duration_ms <= 0 || !context.effect.empty())
			throw TargetFailure("unsupported_context", target);
		if (action == StaticAction::Position ? !context.event.alignment : !context.event.border)
			throw TargetFailure("missing_style", target, action == StaticAction::Position ? field::Alignment : field::Border);
	}
}
}
