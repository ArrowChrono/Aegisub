#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/runtime_host.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;

class AutomationFixturePlugin : public Object, public IGuiPlugin {
	public:
	inline static AutomationFixturePlugin *instance = nullptr;
	FakeClipboardService clipboard;
	windows::WindowsAutomationService automation;
	GUI_PLUGIN_NAME(Custom_AutomationFixturePlugin) {
		GUI_PLUGIN_DEPEND(Custom_DefaultSkinPlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		GetNativeServiceSubstitution()->Substitute(&automation, false);
	}
	void Unload(bool, bool) override {
		GetNativeServiceSubstitution()->Unsubstitute(&automation);
		GetNativeServiceSubstitution()->Unsubstitute(&clipboard);
	}
};
GUI_REGISTER_PLUGIN(AutomationFixturePlugin)

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}
void WriteText(std::filesystem::path const& path, WString const& text) {
	auto utf8 = wtou8(text);
	std::ofstream output(path, std::ios::binary);
	output.write(reinterpret_cast<char const *>(utf8.Buffer()), utf8.Length());
	Require(static_cast<bool>(output), "Could not write automation response");
}
WString Wide(std::string const& text) {
	return u8tow(U8String(reinterpret_cast<char8_t const *>(text.c_str())));
}
std::string FailureText(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (Error const& e) {
		auto text = wtou8(WString(e.Description()));
		return {reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length())};
	}
	catch (...) {
		return "Unknown automation fixture exception";
	}
}
void Color(std::ostream& output, agi::Color value) {
	output << '[' << static_cast<int>(value.r) << ',' << static_cast<int>(value.g) << ',' << static_cast<int>(value.b) << ',' << static_cast<int>(value.a) << ']';
}

class Fixture {
	std::string error;
	MainQueue queue{[this](std::exception_ptr const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	GuiWindow owner{theme::ThemeName::Window};
	GuiButton *open = nullptr;
	std::unique_ptr<ColorPickerDialog> dialog;
	INativeAutomationService *service;
	Ptr<INativeDelay> timer;
	agi::Color committed{1, 2, 3, 128};
	int callbacks = 0, accepts = 0, cancels = 0, generation = 0, request = 1, sequence = 0;
	std::string last_snapshot;
	bool direct;
	bool closing = false;

	void Target(std::ostream& output, char const *name, GuiControl *control) {
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0, "Automation target has empty layout");
		output << '"' << name << R"(":{ "center":[)" << (bounds.x1 + bounds.x2) / 2 << ',' << (bounds.y1 + bounds.y2) / 2 << R"(],"bounds":{"x1":)" << bounds.x1 << ",\"y1\":" << bounds.y1 << ",\"x2\":" << bounds.x2 << ",\"y2\":" << bounds.y2 << "}}";
	}
	void State() {
		bool const opened = dialog && dialog->IsOpen();
		auto& window = opened ? *dialog->GetWindow() : owner;
		window.ForceCalculateSizeImmediately();
		std::ostringstream output;
		output << "{\"open\":" << (opened ? "true" : "false") << ",\"generation\":" << generation
			   << ",\"callbacks\":" << callbacks << ",\"accepts\":" << accepts << ",\"cancels\":" << cancels << ",\"committed\":";
		Color(output, committed);
		output << ",\"current\":";
		Color(output, opened ? dialog->GetColor() : committed);
		output << ",\"targets\":{";
		if (opened) {
			Target(output, "red", dialog->GetChannelEditor(ColorPickerSpace::RGB, 0));
			output << ',';
			Target(output, "green", dialog->GetChannelEditor(ColorPickerSpace::RGB, 1));
			output << ',';
			Target(output, "blue", dialog->GetChannelEditor(ColorPickerSpace::RGB, 2));
			output << ',';
			Target(output, "ass", dialog->GetValueEditor());
			output << ',';
			Target(output, "alpha", dialog->GetAlphaEditor(true));
			output << ',';
			Target(output, "cancel", dialog->GetButton(ColorPickerAction::Cancel));
			output << ',';
			Target(output, "accept", dialog->GetButton(ColorPickerAction::Accept));
		}
		else
			Target(output, "open", open);
		output << "}}";
		auto snapshot = output.str();
		if (snapshot != last_snapshot) {
			CaptureWindow(window, "stage-" + std::to_string(sequence) + ".bmp");
			std::ofstream("stage-" + std::to_string(sequence) + "-state.json") << snapshot;
			last_snapshot = snapshot;
		}
		std::ofstream("state.tmp", std::ios::binary) << snapshot;
		Require(MoveFileExW(L"state.tmp", L"state.json", MOVEFILE_REPLACE_EXISTING) != FALSE, "Could not publish observed fixture state");
		++sequence;
	}
	void DirectRequest() {
		auto stem = std::to_string(request);
		std::ifstream input("request-" + stem + ".txt", std::ios::binary);
		if (!input)
			return;
		std::string operation, id, command;
		std::getline(input, operation);
		std::getline(input, id);
		std::getline(input, command, '\0');
		WString response;
		if (operation == "Controls")
			response = service->DumpControlTree();
		else if (operation == "IO")
			response = service->RunIOCommand(id.empty() ? Nullable<WString>{} : Nullable<WString>{Wide(id)}, Wide(command));
		else
			throw std::runtime_error("Unknown direct-service fixture operation");
		WriteText("response-" + stem + ".tmp", response);
		Require(MoveFileExW(Wide("response-" + stem + ".tmp").Buffer(), Wide("response-" + stem + ".txt").Buffer(), MOVEFILE_REPLACE_EXISTING) != FALSE, "Could not publish direct-service response");
		++request;
	}
	void Tick() {
		try {
			if (direct)
				DirectRequest();
			FlushOwnedWindowTasks(owner);
			queue.Flush();
			Require(error.empty(), error.c_str());
			if (closing)
				return;
			State();
			timer = GetApplication()->DelayExecuteInMainThread([this] { Tick(); }, 25);
		}
		catch (...) {
			error = FailureText(std::current_exception());
			owner.Close();
		}
	}

	public:
	Fixture(INativeAutomationService *service, bool direct) : service(service), direct(direct) {}
	void Run() {
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		owner.SetText(L"Automation colour owner");
		owner.SetClientSize(Size(800, 600));
		open = new GuiButton(theme::ThemeName::Button);
		open->SetText(L"Open colour");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(20, 20, 180, 60));
		owner.GetContainerComposition()->AddChild(open->GetBoundsComposition());
		open->Clicked.AttachLambda([this](auto *, auto&) {
			dialog = std::make_unique<ColorPickerDialog>(L"Automation colour picker", committed, [this](auto value) {
				++callbacks;
				if (value) {
					committed = *value;
					++accepts;
				}
				else
					++cancels;
			});
			dialog->SetAlphaEnabled(true);
			dialog->SetScreenSource(nullptr);
			++generation;
			dialog->Show(owner);
		});
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
			closing = true;
			if (timer)
				timer->Cancel();
			try {
				FlushOwnedWindowTasks(owner);
				queue.Flush();
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
		timer = GetApplication()->DelayExecuteInMainThread([this] { Tick(); }, 0);
		GetApplication()->Run(&owner);
		if (timer)
			timer->Cancel();
		Require(closing, "Owner did not follow normal close lifecycle");
		queue.Flush();
		Require(error.empty(), error.c_str());
		Require(callbacks == 2 && cancels == 1 && accepts == 1 && committed == agi::Color(161, 178, 195, 255), "Dialog completed-callback / committed-color counts did not match the scenario");
		dialog.reset();
		queue.Flush();
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\ncompleted_callbacks=2\ncommitted_color_updates=1\nnormal_exit=true\n";
	}
};
}

void GuiMain() {
	bool started = false;
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin, "Automation fixture plugin is missing");
		auto *service = GetCurrentController()->AutomationService();
		Require(service == &plugin->automation && service->Available() && service->CanDumpControlTree() && service->CanRunIOCommands() == INativeAutomationService::IOCommandAvailability::Enabled, "Mandatory owned automation service was not installed before Utilities");
		Require(GetCurrentController()->ClipboardService() == &plugin->clipboard, "Mandatory private clipboard service was not installed");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http" || mode == "direct", "Explicit automation transport is required");
		std::unique_ptr<Fixture> fixture;
		auto stop = agi::make_scope_exit([&] { if (started) { windows::StopWindowsHttpAutomationService(); started = false; } });
		if (mode == "http") {
			try {
				windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
			}
			catch (...) {
				auto reason = FailureText(std::current_exception());
				std::ofstream("fixture-result.txt") << (reason == "HttpAddUrlToUrlGroup failed." ? "STATUS prerequisite_missing\n" : "STATUS failed\n") << reason << "\nNo URLACL or privilege changes attempted\n";
				return;
			}
			started = true;
		}
		fixture = std::make_unique<Fixture>(service, mode == "direct");
		fixture->Run();
	}
	catch (...) {
		if (started)
			windows::StopWindowsHttpAutomationService();
		std::ofstream("fixture-result.txt") << "STATUS failed\n"
											<< FailureText(std::current_exception()) << '\n';
	}
}
