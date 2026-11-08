// Copyright (c) 2026
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF THE USE OR
// PERFORMANCE OF THIS SOFTWARE.

#include "headless_process_entry.h"
#include "app_launch_plan.h"
#include "perf_trace.h"

#include <chrono>
#include <vector>
#include <string>

#include <wx/app.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "process_entry_windows.h"
#include "gui_test_wx_boundary.h"

extern "C" int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, wxCmdLineArgType lpCmdLine, int nCmdShow) {
	wxDISABLE_DEBUG_SUPPORT();

	auto phase_started = std::chrono::steady_clock::now();
	auto observe_phase = [&](char const* phase) {
		perf_trace::ObserveWindowOpenPhase(
			"main",
			phase,
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_started).count());
		phase_started = std::chrono::steady_clock::now();
	};

	auto const args = aegisub::process_entry::CurrentProcessArgs();
	auto const launch_plan = ParseAppLaunchPlan(args);
	EnableWxBoundaryTestAssertions(launch_plan);
	observe_phase("startup.entry.capture_process_args");
	if (launch_plan.RequestedPlainProcess()) {
		observe_phase("startup.entry.headless_command_check");
		aegisub::process_entry::ScopedParentConsoleAttachment console;
		return RunAppLaunchPlanInPlainProcessHost(launch_plan);
	}
	observe_phase("startup.entry.headless_command_check");
	observe_phase("startup.entry.before_wx_entry");

	return wxEntry(hInstance, hPrevInstance, lpCmdLine, nCmdShow);
}

#else

int main(int argc, char** argv) {
	wxDISABLE_DEBUG_SUPPORT();

	auto phase_started = std::chrono::steady_clock::now();
	auto observe_phase = [&](char const* phase) {
		perf_trace::ObserveWindowOpenPhase(
			"main",
			phase,
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - phase_started).count());
		phase_started = std::chrono::steady_clock::now();
	};

	std::vector<std::string> args;
	args.reserve(argc);
	for (int i = 0; i < argc; ++i)
		args.emplace_back(argv[i]);
	auto const launch_plan = ParseAppLaunchPlan(args);
	observe_phase("startup.entry.capture_process_args");

	if (launch_plan.RequestedPlainProcess())
		return RunAppLaunchPlanInPlainProcessHost(launch_plan);
	observe_phase("startup.entry.headless_command_check");
	observe_phase("startup.entry.before_wx_entry");

	return wxEntry(argc, argv);
}

#endif
