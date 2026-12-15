#pragma once

#include "automation/automation_invocation_observer.h"

#include <memory>

namespace agi { struct Context; }
namespace cmd { class Command; }

namespace Automation4 {
class AutomationRuntimeServices;
class AutomationScriptInstance;
class Script;

[[nodiscard]] AutomationInvocationOutcome RunAutomationMacro(cmd::Command& command, agi::Context *context);
std::shared_ptr<AutomationRuntimeServices> CreateWxAutomationRuntimeServices();
std::unique_ptr<Script> CreateWxAutomationScript(std::unique_ptr<AutomationScriptInstance> instance);
}
