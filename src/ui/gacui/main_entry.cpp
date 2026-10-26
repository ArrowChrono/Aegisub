#include "native_entry.h"

#include "app_launch_plan.h"
#include "process_entry_windows.h"
#include "standalone_cli.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int CALLBACK WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
	auto const arguments = aegisub::process_entry::CurrentProcessArgs();
	if (arguments.size() > 1 && arguments[1] == "fontcollector") {
		aegisub::process_entry::ScopedParentConsoleAttachment console;
		return TryRunStandaloneCli(ParseAppLaunchPlan(arguments)).value();
	}
	return aegisub::gacui::RunNativeEntry();
}
