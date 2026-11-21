#include "workspace_window.h"
#include "runtime_host.h"
#include "event_connections.h"
#include "localization.h"
#include "native_entry.h"
#include "preferences_options.h"
#include "project_input_plan.h"
#include "subtitle_document.h"
#include "subtitle_loader.h"
#include "ui_services.h"

#include "app_runtime.h"
#include "automation_runtime_profile.h"
#include "options.h"
#include "ui_dispatch.h"
#include "version.h"
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
#include "ui_timer.h"
#include "gacui_window_capture.h"
#include "gacui_entry_workflow_observation.h"
#include "gacui_owned_io.h"
#include "gacui_test_services.h"
#include <charconv>
#include <cstdint>
#include <fstream>
#endif

#include <libaegisub/charset_conv_win.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>
#include <GacUI.Windows.h>
#include <shellapi.h>
#undef GetMessage

#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <string_view>
#include <memory>
#include <string>
#include <vector>
#include <utility>

namespace {

struct StartupOptions {
	std::optional<agi::fs::path> profile_directory;
	std::vector<agi::fs::path> subtitle_files;
	bool media = false;
	std::optional<int> automation_port;
	std::string error;
};

StartupOptions ReadStartupOptions() {
	StartupOptions options;
	int count = 0;
	auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!arguments) {
		options.error = "Could not read command line";
		return options;
	}
	auto free_arguments = agi::make_scope_exit([&] { LocalFree(arguments); });
	bool positional_only = false;
	for (int i = 1; i < count; ++i) {
		std::wstring_view argument(arguments[i]);
		if (!positional_only && argument == L"--") {
			positional_only = true;
			continue;
		}
		if (!positional_only && argument == L"--media") {
			if (options.media) {
				options.error = "Duplicate --media";
				return options;
			}
			options.media = true;
			continue;
		}
		if (positional_only || !argument.starts_with(L"-")) {
			if (argument.empty()) {
				options.error = "Startup subtitle filename must be nonempty";
				return options;
			}
			std::error_code error;
			auto path = std::filesystem::absolute(agi::fs::PathFromString(agi::charset::ConvertW(std::wstring(argument))), error);
			if (error) {
				options.error = "Could not resolve startup subtitle filename: " + error.message();
				return options;
			}
			options.subtitle_files.push_back(path.lexically_normal());
			continue;
		}
		if (argument != L"--profile-dir" && argument != L"--automation-port") {
			options.error = "Unknown command-line argument";
			return options;
		}
		if (++i == count || !arguments[i][0] || std::wstring_view(arguments[i]).starts_with(L"--")) {
			options.error = "Command-line argument requires a nonempty value";
			return options;
		}
		if (argument == L"--profile-dir") {
			if (options.profile_directory) {
				options.error = "Duplicate --profile-dir";
				return options;
			}
			options.profile_directory = agi::fs::PathFromString(agi::charset::ConvertW(std::wstring(arguments[i])));
		}
		else {
#ifndef AEGISUB_GACUI_ENTRY_AUTOMATION
			options.error = "--automation-port requires an automation-trial build";
			return options;
#else
			if (options.automation_port) {
				options.error = "Duplicate --automation-port";
				return options;
			}
			int port = 0;
			for (wchar_t digit : std::wstring_view(arguments[i])) {
				if (digit < L'0' || digit > L'9' || port > (65535 - (digit - L'0')) / 10) {
					options.error = "--automation-port must be an integer from 1 to 65535";
					return options;
				}
				port = port * 10 + digit - L'0';
			}
			if (!port) {
				options.error = "--automation-port must be an integer from 1 to 65535";
				return options;
			}
			options.automation_port = port;
#endif
		}
	}
	if (options.media && (options.subtitle_files.size() != 1 || !aegisub::project_input::IsStandaloneMediaStartup(options.subtitle_files.front(), true)))
		options.error = "--media requires exactly one recognized audio or video filename";
	else if (options.automation_port && !options.profile_directory)
		options.error = "--automation-port requires --profile-dir";
	return options;
}

StartupOptions startup;

using vl::WString;

class StartupPlugin final : public vl::Object, public vl::presentation::IGuiPlugin {
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
	vl::presentation::FakeClipboardService clipboard;
	vl::presentation::windows::WindowsAutomationService automation;
#endif

	public:
	GUI_PLUGIN_NAME(Custom_AegisubStartupPlugin) {
		GUI_PLUGIN_DEPEND(Custom_DefaultSkinPlugin);
	}

	void Load(bool, bool) override {
		startup = ReadStartupOptions();
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (startup.error.empty() && startup.automation_port) {
			vl::presentation::GetNativeServiceSubstitution()->Substitute(&clipboard, false);
			vl::presentation::GetNativeServiceSubstitution()->Substitute(&automation, false);
		}
#endif
	}

	void Unload(bool, bool) override {
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (startup.error.empty() && startup.automation_port) {
			automation.Stop();
			vl::presentation::GetNativeServiceSubstitution()->Unsubstitute(&automation);
			vl::presentation::GetNativeServiceSubstitution()->Unsubstitute(&clipboard);
		}
#endif
	}
};
GUI_REGISTER_PLUGIN(StartupPlugin)

void ReportStartupFailure(std::string const& error, vl::presentation::INativeWindow *owner = nullptr) {
	std::fprintf(stderr, "AegisubGac: %s\n", error.c_str());
	aegisub::gacui::SetNativeEntryExitCode(2);
	if (owner) {
		using Dialog = vl::presentation::INativeDialogService;
		auto message = agi::charset::ConvertW(error);
		vl::presentation::GetCurrentController()->DialogService()->ShowMessageBox(owner,
			message.c_str(), L"AegisubGac", Dialog::DisplayOK, Dialog::DefaultFirst, Dialog::IconError);
	}
}

std::string DescribeException(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (vl::Error const& exception) {
		auto message = vl::wtou8(vl::WString(exception.Description()));
		return {reinterpret_cast<char const *>(message.Buffer()), static_cast<std::size_t>(message.Length())};
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (std::string const& message) {
		return message;
	}
	catch (...) {
		return "Unhandled application error";
	}
}

#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
void ProcessCaptureRequest(agi::fs::path const& directory) {
	using namespace vl::presentation;
	auto request_path = directory / agi::fs::PathFromString("capture.request");
	if (!std::filesystem::exists(request_path))
		return;
	std::uint64_t sequence = 0;
	std::uint64_t window_id = 0;
	std::uintptr_t hwnd_value = 0;
	int width = 0;
	int height = 0;
	bool success = false;
	bool consumed = false;
	std::string failure;
	try {
		bool const bounded = std::filesystem::file_size(request_path) <= 128;
		std::string sequence_text;
		std::string window_text;
		std::string extra;
		bool parsed = false;
		if (bounded) {
			std::ifstream request(request_path);
			parsed = static_cast<bool>(request >> sequence_text >> window_text) && !(request >> extra);
		}
		if (!std::filesystem::remove(request_path))
			throw std::runtime_error("Could not consume the window capture request");
		consumed = true;
		auto positive_integer = [](std::string const& text, std::uint64_t& value) {
			auto const result = std::from_chars(text.data(), text.data() + text.size(), value);
			return result.ec == std::errc{} && result.ptr == text.data() + text.size() && value > 0;
		};
		if (!parsed || !positive_integer(sequence_text, sequence) || !positive_integer(window_text, window_id))
			throw std::runtime_error("Window capture requires a positive sequence and native window identifier");
		controls::GuiWindow *target = nullptr;
		for (auto *candidate : controls::GetApplication()->GetWindows()) {
			auto *native = candidate->GetNativeWindow();
			if (native && reinterpret_cast<std::uintptr_t>(native) == window_id) {
				target = candidate;
				break;
			}
		}
		if (!target || !target->GetVisible())
			throw std::runtime_error("The requested owned window is not currently visible");
		auto *form = windows::GetWindowsForm(target->GetNativeWindow());
		if (!form)
			throw std::runtime_error("The requested window has no native Windows form");
		auto hwnd = form->GetWindowHandle();
		DWORD process_id = 0;
		auto thread_id = GetWindowThreadProcessId(hwnd, &process_id);
		if (process_id != GetCurrentProcessId() || thread_id != GetCurrentThreadId() || !IsWindowVisible(hwnd))
			throw std::runtime_error("The requested window is not owned by the current visible UI thread");
		RECT client{};
		if (!GetClientRect(hwnd, &client) || client.right <= client.left || client.bottom <= client.top)
			throw std::runtime_error("The requested window has no drawable client bounds");
		hwnd_value = reinterpret_cast<std::uintptr_t>(hwnd);
		width = client.right - client.left;
		height = client.bottom - client.top;
		aegisub::gacui::smoke::CaptureWindow(*target, directory / agi::fs::PathFromString("capture-" + std::to_string(sequence) + ".bmp"));
		success = true;
	}
	catch (...) {
		if (!consumed)
			throw;
		failure = DescribeException(std::current_exception());
	}
	if (!success) {
		std::ofstream error_output(directory / agi::fs::PathFromString("capture.error.txt"), std::ios::binary | std::ios::trunc);
		error_output << failure;
		error_output.close();
		if (!error_output)
			throw std::runtime_error("Could not write the window capture failure");
	}
	auto temporary = directory / agi::fs::PathFromString("capture.result.tmp");
	std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
	output << R"({"sequence":)" << sequence << R"(,"window_id":")" << window_id
		   << R"(","process_id":)" << GetCurrentProcessId() << R"(,"hwnd":)" << hwnd_value
		   << R"(,"client_width":)" << width << R"(,"client_height":)" << height
		   << R"(,"success":)" << (success ? "true" : "false")
		   << R"(,"filename":"capture-)" << sequence << R"(.bmp","error_file":")"
		   << (success ? "" : "capture.error.txt") << R"("})" << '\n';
	output.close();
	if (!output)
		throw std::runtime_error("Could not write the window capture result");
	auto result_path = directory / agi::fs::PathFromString("capture.result");
	if (!MoveFileExW(temporary.c_str(), result_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		throw std::runtime_error("Could not publish the window capture result");
}
#endif

}

void GuiMain() {
	using vl::presentation::Size;
	using vl::presentation::controls::GuiWindow;
	using vl::presentation::theme::ThemeName;

	if (!startup.error.empty()) {
		ReportStartupFailure(startup.error);
		return;
	}
	std::string error;
	std::optional<AutomationRuntimeProfile> profile;
	if (startup.profile_directory) {
		profile.emplace(AutomationRuntimeProfile::Create({.profile_directory = startup.profile_directory}, error));
		if (!error.empty()) {
			ReportStartupFailure(error);
			return;
		}
	}

#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
	if (startup.automation_port) {
		try {
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop(profile->ArtifactsDirectory());
		}
		catch (...) {
			ReportStartupFailure(DescribeException(std::current_exception()));
			return;
		}
	}
#endif

	// The document outlives all native row compositions which reference it.
	aegisub::gacui::SubtitleDocument document;
	auto window = std::make_unique<GuiWindow>(ThemeName::Window);
	window->SetText(L"AegisubGac | Core " + vl::atow(GetAegisubShortVersionString()));
	window->SetClientSize(Size(1280, 800));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(1040, 740));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto interactions = aegisub::gacui::CreateInteractionSink(*window, activation.GetLifetime());
	auto report_error = [notifications, lifetime = activation.GetLifetime()](std::exception_ptr const& error) {
		auto message = DescribeException(error);
		// Media rendering may report from inside the parent drawing transaction.
		vl::presentation::controls::GetApplication()->DelayExecuteInMainThread([notifications, lifetime, message] {
			if (!lifetime.expired())
				notifications->ShowError("AegisubGac", message);
		},
																			   0);
	};
	aegisub::gacui::MainQueue main_queue(report_error);
	auto timer_host = aegisub::gacui::CreateUiTimerHost(report_error);
	AppRuntime runtime;
	aegisub::gacui::SubtitleLoader loader;
	std::unique_ptr<aegisub::gacui::WorkspaceWindow> workspace;
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
	std::unique_ptr<aegisub::gacui::smoke::EntryVideo02Trace> video02_trace;
	std::shared_ptr<aegisub::gacui::smoke::EntryReloadRaceProbe> reload_race_probe;
#endif
	bool succeeded = false;
	auto cleanup = agi::make_scope_exit([&] {
		activation.Deactivate();
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (reload_race_probe)
			reload_race_probe->Unbind();
#endif
		loader.CancelAndWait();
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		video02_trace.reset();
#endif
		workspace.reset();
		main_queue.Flush();
		runtime.Shutdown();
		main_queue.Close();
		if (profile)
			profile->Complete(succeeded);
	});

	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.config_defaults = aegisub::gacui::GacDefaultsConfig();
	options.locale_host = aegisub::gacui::BuildGacuiRuntimeLocaleHost();
	if (profile)
		options.path_overrides = profile->PathOverrides();
	options.main_queue_hooks = main_queue.Hooks();
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
	if (startup.automation_port && agi::fs::FileExists(profile->ArtifactsDirectory() / "reload-race.enable")) {
		reload_race_probe = std::make_shared<aegisub::gacui::smoke::EntryReloadRaceProbe>();
		auto post = options.main_queue_hooks.invoke_main;
		options.main_queue_hooks.invoke_main = [probe = reload_race_probe, post = std::move(post)](agi::dispatch::Thunk task) {
			aegisub::gacui::smoke::EntryReloadRaceProbe::Queue(probe, post, std::move(task));
		};
	}
#endif
	options.ui_timer_host = timer_host;
	options.bootstrap_ui_host = {.notification_sink = notifications.get(), .interaction_sink = interactions.get(), .single_choice_sink = {}};
	// These wx editor capabilities are not yet exposed by the GacUI probe.
	options.initialize_commands = false;
	options.register_automation_script_factory = false;
	options.register_export_filters = false;
	options.warm_subtitles_provider_font_cache = false;
	options.install_png_handler = false;
	if (!runtime.Initialize(std::move(options), error)) {
		if (startup.automation_port)
			ReportStartupFailure(error);
		else
			notifications->ShowError(_("Could not initialize runtime"), error);
		return;
	}

	bool restore_maximized = OPT_GET("App/Maximized")->GetBool();
	bool last_non_minimized_maximized = restore_maximized;
	aegisub::gacui::EventConnections window_connections;
	window_connections.Listen(window->BoundsChanged, [&](auto *, auto&) {
		auto const state = window->GetNativeWindow()->GetSizeState();
		if (state != vl::presentation::INativeWindow::Minimized)
			last_non_minimized_maximized = state == vl::presentation::INativeWindow::Maximized;
	});
	window_connections.Listen(window->WindowOpened, [&](auto *, auto&) {
		if (std::exchange(restore_maximized, false))
			window->ShowMaximized();
	});
	window_connections.Listen(window->WindowReadyToClose, [&](auto *, auto&) {
		OPT_SET("App/Maximized")->SetBool(last_non_minimized_maximized);
	});
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
	bool http_started = false;
	bool http_failed = false;
	bool capture_busy = false;
	bool workflow_pending = false;
	std::exception_ptr workflow_error;
	agi::ui::UiActivationScope workflow_activation;
	std::optional<aegisub::gacui::smoke::EntryPrivateFontResource> font_resource;
	std::unique_ptr<UiTimer> capture_timer;
	auto stop_http_service = [&] {
		workflow_activation.Deactivate();
		workflow_pending = false;
		if (capture_timer)
			capture_timer->Stop();
		if (http_started) {
			vl::presentation::windows::StopWindowsHttpAutomationService();
			http_started = false;
		}
	};
	aegisub::gacui::EventConnections entry_connections;
	auto stop_http = agi::make_scope_exit([&] {
		entry_connections.DisconnectAll();
		stop_http_service();
	});
	entry_connections.Listen(window->WindowReadyToClose, [&](auto *, auto&) { stop_http_service(); });
	entry_connections.Listen(window->WindowDestroying, [&](auto *, auto&) { stop_http_service(); });
#endif
	try {
		aegisub::gacui::InitializeGridColorDefaults();
		auto files = aegisub::gacui::CreateFileDialogService(*window, activation.GetLifetime());
		std::string discord_endpoint;
		if (startup.automation_port)
			discord_endpoint = R"(\\.\pipe\aegisub-gacui-trial-)" + std::to_string(GetCurrentProcessId());
		aegisub::gacui::AudioSessionPlayerFactory player_factory;
		std::shared_ptr<aegisub::gacui::RowClipboard> row_clipboard;
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		std::shared_ptr<aegisub::gacui::smoke::PlayerControl> entry_player_control;
		std::shared_ptr<aegisub::gacui::smoke::MemoryRowClipboard> entry_row_clipboard;
		if (startup.automation_port) {
			entry_player_control = std::make_shared<aegisub::gacui::smoke::PlayerControl>();
			player_factory = [control = entry_player_control](agi::AudioProvider *provider) {
				return std::make_unique<aegisub::gacui::smoke::SilentPlayer>(provider, control);
			};
			entry_row_clipboard = std::make_shared<aegisub::gacui::smoke::MemoryRowClipboard>();
			row_clipboard = entry_row_clipboard;
		}
#endif
		workspace = std::make_unique<aegisub::gacui::WorkspaceWindow>(*window, document, loader, files, interactions, report_error,
																	  aegisub::gacui::AudioSessionSourceFactory{}, std::move(player_factory),
																	  aegisub::gacui::VideoSessionSourceFactory{}, aegisub::gacui::PlaybackClock{},
																	  std::shared_ptr<UiTimerHost>{}, std::move(row_clipboard),
																	  std::shared_ptr<agi::hotkey::Hotkey>{}, std::shared_ptr<agi::BackgroundRunnerFactory>{},
																	  aegisub::gacui::AudioDisplayBackend::Configured, discord_endpoint, std::move(startup.subtitle_files), startup.media);
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (startup.automation_port) {
			if (reload_race_probe)
				reload_race_probe->Bind(*workspace);
			font_resource.emplace(profile->ArtifactsDirectory());
			video02_trace = std::make_unique<aegisub::gacui::smoke::EntryVideo02Trace>(*workspace,
																					   agi::fs::FileExists(profile->ArtifactsDirectory() / "video02.trace-enable"));
			entry_connections.Listen(window->WindowOpened, [&](auto *, auto&) {
				if (http_started || http_failed)
					return;
				try {
					aegisub::gacui::smoke::RequireIsolatedKeyDesktop(profile->ArtifactsDirectory());
					vl::presentation::windows::StartWindowsHttpAutomationService(L"Automation/AegisubGac-" + vl::itow(GetCurrentProcessId()), *startup.automation_port);
					http_started = true;
					workflow_activation.Activate();
					capture_timer = timer_host->CreateTimer([&, directory = profile->ArtifactsDirectory()] {
						if (capture_busy)
							return;
						capture_busy = true;
						auto release_capture = agi::make_scope_exit([&] { capture_busy = false; });
						try {
							if (workflow_error)
								std::rethrow_exception(std::exchange(workflow_error, {}));
							ProcessCaptureRequest(directory);
							auto observe_workflow = [&, directory, entry_player_control, entry_row_clipboard, reload_race_probe] {
								aegisub::gacui::smoke::ProcessWorkflowRequest(directory, *window, *workspace, document, loader, DescribeException, *font_resource, video02_trace.get(), entry_player_control.get(), entry_row_clipboard.get(), reload_race_probe.get());
							};
							if (!video02_trace->Enabled()) {
								observe_workflow();
							}
							else if (!workflow_pending && agi::fs::FileExists(directory / "workflow.request")) {
								workflow_pending = true;
								auto *host = window->GetGraphicsHost();
								host->InvokeAfterRendering([&, lifetime = workflow_activation.GetLifetime(), observe_workflow = std::move(observe_workflow)] {
									if (lifetime.expired())
										return;
									workflow_pending = false;
									capture_busy = true;
									auto release_workflow_capture = agi::make_scope_exit([&] { capture_busy = false; });
									try {
										observe_workflow();
									}
									catch (...) {
										workflow_error = std::current_exception();
									}
								},
														   {window.get(), 0});
								host->RequestRender();
							}
						}
						catch (...) {
							http_failed = true;
							capture_timer->Stop();
							ReportStartupFailure(DescribeException(std::current_exception()));
							window->Close();
						}
					});
					capture_timer->StartRepeating(100);
				}
				catch (...) {
					http_failed = true;
					ReportStartupFailure(DescribeException(std::current_exception()));
					window->Close();
				}
			});
		}
#endif
		vl::presentation::controls::GetApplication()->Run(window.get());
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (workflow_error)
			std::rethrow_exception(std::exchange(workflow_error, {}));
#endif
		config::opt->Flush();
#ifdef AEGISUB_GACUI_ENTRY_AUTOMATION
		if (font_resource) font_resource->RequireReleased();
		succeeded = !http_failed;
#else
		succeeded = true;
#endif
	}
	catch (...) {
		auto message = DescribeException(std::current_exception());
		if (startup.automation_port || !workspace)
			ReportStartupFailure(message, startup.automation_port ? nullptr : window->GetNativeWindow());
		else
			notifications->ShowError("AegisubGac", message);
	}
}
