#include "gui_wx_runtime_host.h"
#include "auto4_base.h"
#include "auto4_lua_factory.h"
#include "automation/engine/automation_engine_registry.h"
#include "command/command.h"
#include "crash_writer.h"
#include "export_fixstyle.h"
#include "export_framerate.h"
#include "gui_wx_subtitle_format_host.h"
#include "include/aegisub/hotkey.h"
#include "options.h"
#include "ui_timer.h"
#include "wx_runtime_facilities.h"
#include "wx_automation_runtime.h"

#ifdef WITH_PLUGIN_BRIDGE
#include "coreclr/dotnet_automation_engine.h"
#endif

#include <libaegisub/path.h>

// GUI runtime bring-up is isolated here so AppRuntime host hooks are provided
// by an explicit wx shell rather than being inlined into main.cpp.
#include <algorithm>
#include <utility>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/timer.h>
#include <wx/utils.h>

namespace {

class GuiWxTimerImpl final : public wxTimer {
	std::function<void()> callback;

public:
	explicit GuiWxTimerImpl(std::function<void()> callback)
	: callback(std::move(callback)) {
	}

	void Notify() override {
		if (callback)
			callback();
	}
};

class GuiWxUiTimer final : public UiTimer {
	GuiWxTimerImpl timer;

public:
	explicit GuiWxUiTimer(std::function<void()> callback)
	: timer(std::move(callback)) {
	}

	~GuiWxUiTimer() override {
		timer.Stop();
	}

	void StartOnce(int delay_ms) override {
		timer.Start(std::max(0, delay_ms), true);
	}

	void StartRepeating(int interval_ms) override {
		timer.Start(std::max(0, interval_ms), false);
	}

	void Stop() override {
		timer.Stop();
	}

	bool IsRunning() const override {
		return timer.IsRunning();
	}
};

class GuiWxUiTimerHost final : public UiTimerHost {
public:
	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		return std::make_unique<GuiWxUiTimer>(std::move(callback));
	}
};

}

std::shared_ptr<UiTimerHost> CreateGuiWxUiTimerHost() {
	return std::make_shared<GuiWxUiTimerHost>();
}

RuntimeProcessHost BuildWxRuntimeProcessHost() {
	RuntimeProcessHost host;
	host.initialize_crash_writer = crash_writer::Initialize;
	host.cleanup_crash_writer = crash_writer::Cleanup;
	host.platform_description = [] { return wxGetOsDescription().ToStdString(wxConvUTF8); };
	return host;
}

RuntimeOptionalFacilityHost BuildWxRuntimeOptionalFacilityHost() {
	RuntimeOptionalFacilityHost host;
	host.initialize_commands = [] {
		cmd::init_builtin_commands();
		hotkey::init();
	};
	host.cleanup_commands = [] {
		hotkey::clear();
		cmd::clear();
	};
	host.register_automation_script_factory = [] {
		if (!Automation4::AutomationEngineRegistry::FindEngine("Lua"))
			Automation4::AutomationEngineRegistry::Register(std::make_unique<Automation4::LuaAutomationEngine>(Automation4::CreateWxAutomationRuntimeServices()));
#ifdef WITH_PLUGIN_BRIDGE
		if (!Automation4::AutomationEngineRegistry::FindEngine("Plugin Bridge"))
			Automation4::AutomationEngineRegistry::Register(std::make_unique<Automation4::DotNetAutomationEngine>());
#endif
	};
	host.create_global_script_manager = [] {
		auto managed_plugin_root = agi::fs::path();
#ifdef WITH_PLUGIN_BRIDGE
		managed_plugin_root = config::path->Decode("?user/managed-plugins");
#endif
		config::global_scripts = new Automation4::AutoloadScriptManager(
			OPT_GET("Path/Automation/Autoload")->GetString(), std::move(managed_plugin_root));
	};
	host.cleanup_global_script_manager = [] {
		delete config::global_scripts;
		config::global_scripts = nullptr;
	};
	host.register_export_filters = [] {
		AssExportFilterChain::Register(std::make_unique<AssFixStylesFilter>());
		AssExportFilterChain::Register(std::make_unique<AssTransformFramerateFilter>());
	};
	host.clear_export_filters = AssExportFilterChain::Clear;
#ifdef WITH_PLUGIN_BRIDGE
	host.shutdown_application_services = Automation4::ShutdownManagedPluginRuntime;
#endif
	return host;
}

RuntimeProcessHost BuildGuiWxRuntimeProcessHost() {
	auto host = BuildWxRuntimeProcessHost();
	host.prime_process_logging = [] { (void)wxLog::GetActiveTarget(); };
	return host;
}

RuntimeOptionalFacilityHost BuildGuiWxRuntimeOptionalFacilityHost() {
	auto host = BuildWxRuntimeOptionalFacilityHost();
	host.install_png_image_handler = [] { wxImage::AddHandler(new wxPNGHandler); };
	host.register_subtitle_format_extensions = RegisterGuiWxSubtitleFormats;
	return host;
}
