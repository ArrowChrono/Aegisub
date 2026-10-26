#pragma once

#include <optional>

struct AppLaunchPlan;

std::optional<int> TryRunStandaloneCli(AppLaunchPlan const& plan);
