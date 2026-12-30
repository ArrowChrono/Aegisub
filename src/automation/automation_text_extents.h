#pragma once

#include <memory>
#include <string>

class AssStyle;

namespace Automation4 {

// Owned by one protected Lua call on its execution thread. Native resources
// are allocated only when a provider actually needs to measure text.
class AutomationTextExtentsContext {
#ifdef _WIN32
	struct State;
	std::unique_ptr<State> state;

public:
	AutomationTextExtentsContext();
	~AutomationTextExtentsContext();
	bool Calculate(AssStyle const& style, std::string const& text,
				   double& width, double& height, double& descent, double& extlead);
#endif
};

bool CalculateAutomationTextExtents(AssStyle const& style, std::string const& text,
									double& width, double& height, double& descent, double& extlead);

}
