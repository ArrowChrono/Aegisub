// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include <wx/app.h>

#include <memory>
#include <optional>

#include "aegisublocale.h"
#include "app_launch_plan.h"
#include "app_runtime.h"
#include "automation_scenario.h"
#include "automation_runtime_profile.h"
#include "ui_dispatch.h"
#include "theme/appearance_host.h"
#include <libaegisub/signal.h>

#include <string>

#ifndef wxUSE_EXCEPTIONS
#error wxWidgets is compiled without exceptions support. Aegisub requires exceptions support in wxWidgets to run safely.
#endif

class FrameMain;
class DiscordPresence;
namespace aegisub::theme { class ThemeService; }
namespace agi {
	struct Context;
}

class AegisubApp : public wxApp {
	friend class FrameMain;

	bool OnInit() override;
	int OnExit() override;
	int OnRun() override;

	void OnUnhandledException() override;
	void OnFatalException() override;
	bool OnExceptionInMainLoop() override;

	void OnAssertFailure(const wxChar *file, int line, const wxChar *func, const wxChar *cond, const wxChar *msg) override;

	void UnhandledException(bool);

	void OpenFiles(wxArrayStringsAdapter filenames);

#ifdef __WXMSW__
	wxLayoutDirection layout_direction = wxLayout_Default;
#endif
	std::vector<FrameMain *> frames;
	agi::ui::UiActivationScope ui_activation;
public:
	AegisubApp();
	~AegisubApp() override;
#ifdef __WXMSW__
	wxLayoutDirection GetLayoutDirection() const override;
#endif
#ifdef WITH_DISCORD_PRESENCE
	[[nodiscard]] DiscordPresence* GetDiscordPresence() const { return discord_presence.get(); }
#endif

	agi::Context& NewProjectContext();
	void CloseAll();
	agi::ui::WeakLifetime GetAsyncUiLifetime() const { return ui_activation.GetLifetime(); }
	aegisub::theme::ThemeService& Themes() { return *themes; }
	wxString AppearanceDescription() const;
	void QueueSystemColorsRefresh();
	AppRuntime& GetRuntime() { return *runtime; }
	AppRuntime const& GetRuntime() const { return *runtime; }
	AegisubLocale& GetLocale() { return runtime->Locale(); }
	AegisubLocale const& GetLocale() const { return runtime->Locale(); }

	// Apple events
	void MacOpenFiles(wxArrayString const& filenames)
#ifdef __APPLE__
		override
#endif
	;

private:
#ifdef WITH_DISCORD_PRESENCE
	std::unique_ptr<DiscordPresence> discord_presence;
#endif
	std::unique_ptr<AppRuntime> runtime;
	aegisub::theme::AppearanceHost appearance;
	std::unique_ptr<aegisub::theme::ThemeService> themes;
	agi::signal::Connection appearance_connection;
	bool system_refresh_queued = false;
	std::optional<AppLaunchPlan> launch_plan;
	std::unique_ptr<AutomationRuntimeProfile> automation_profile;
	std::optional<aegisub::automation_scenario::Scenario> gui_test_scenario;
	std::string gui_test_scenario_error;
	std::optional<int> gui_test_exit_code;
	bool gui_test_close_scheduled = false;

	void StartGuiTest();
	void ScheduleGuiTestClose();
};

wxDECLARE_APP(AegisubApp);
