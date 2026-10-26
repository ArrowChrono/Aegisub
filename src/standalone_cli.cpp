#include "standalone_cli.h"

#include "app_launch_plan.h"
#include "fontcollector_subcommand.h"

#include <iostream>

std::optional<int> TryRunStandaloneCli(AppLaunchPlan const& plan) {
	if (plan.immediate_exit_code) {
		auto& output = *plan.immediate_exit_code == 0 ? std::cout : std::cerr;
		output << plan.immediate_output;
		if (!plan.immediate_output.empty() && plan.immediate_output.back() != '\n')
			output << '\n';
		return *plan.immediate_exit_code;
	}
	if (!plan.RequestedFontCollector())
		return std::nullopt;
	if (!plan.ParseSucceeded()) {
		std::cerr << plan.error << '\n';
		return 64;
	}
	if (!plan.fontcollector_options) {
		std::cerr << "fontcollector launch plan has no subcommand options\n";
		return 64;
	}
	return aegisub::fontcollector_subcommand::Run(*plan.fontcollector_options);
}
