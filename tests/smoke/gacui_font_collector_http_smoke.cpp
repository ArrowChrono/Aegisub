#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_attachment.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "ui/gacui/font_collector_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include "ui/gacui/workspace_window.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& value) {
	auto bytes = wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string Json(std::string const& text) {
	std::string result = "\"";
	for (char c : text) {
		if (c == '"' || c == '\\')
			result += '\\';
		if (c == '\n')
			result += "\\n";
		else if (c == '\r')
			result += "\\r";
		else if (c == '\t')
			result += "\\t";
		else
			result += c;
	}
	return result + '"';
}
std::string ErrorText(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (vl::Exception const& e) {
		return Narrow(e.Message());
	}
	catch (...) {
		return FailureText(error);
	}
}
class Fixture final : public INativeControllerListener {
	std::string fatal, previous, initial;
	MainQueue queue{[this](auto const& e) { fatal = ErrorText(e); }};
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope owner_activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	GuiWindow *hooked = nullptr;
	std::vector<std::string> captures, errors;
	int sequence = 0, generation = 0, busy_run_count = 0;
	bool running = false, observing = false, busy_verified = false;
	std::string Contents() const {
		std::string contents;
		for (auto const& line : document.ReadOnlyFile()->Events)
			contents += line.GetEntryData() + '\n';
		for (auto const& attachment : document.ReadOnlyFile()->Attachments)
			contents += attachment.GetEntryData() + '\n';
		return contents;
	}
	GuiButton *CollectorButton() const {
		for (auto const& [name, button] : workspace->Editor().GetMainToolbarButtons())
			if (name == "tool/font_collector")
				return button;
		throw std::runtime_error("Production Font Collector toolbar button is absent");
	}
	void Target(std::ostream& out, char const *name, GuiWindow& host, GuiGraphicsComposition *node) {
		auto b = node->GetGlobalBounds();
		Require(host.GetOpening() && node->GetRelatedControlHost() == &host && b.Width() > 0 && b.Height() > 0, "Target has no native host geometry");
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_id":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(host.GetNativeWindow())))
			<< R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void Hook(FontCollectorDialog& dialog) {
		auto *host = dialog.GetWindow();
		if (hooked == host)
			return;
		hooked = host;
		int current = ++generation;
		host->WindowClosed.AttachLambda([this](auto *, auto&) { hooked = nullptr; });
		static_cast<GuiButton *>(dialog.GetControl("start"))->Clicked.AttachLambda([this, &dialog](auto *, auto&) {
			if (!dialog.IsRunning())
				return;
			for (auto name : {"mode0", "mode1", "mode2", "mode3", "matcher0", "matcher1", "destination", "browse", "start", "close"})
				Require(!dialog.GetControl(name)->GetEnabled(), "Busy collector control remained enabled");
			auto handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
			Require((GetMenuState(GetSystemMenu(handle, FALSE), SC_CLOSE, MF_BYCOMMAND) & MF_GRAYED) != 0, "Busy collector native Close remained enabled");
			busy_verified = true;
			++busy_run_count;
		});
		host->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, host, current](auto *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_F12 || args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			args.handled = true;
			auto path = "collector-dialog-" + std::to_string(current) + "-" + std::to_string(captures.size()) + ".png";
			CaptureWindow(*host, path);
			captures.push_back(path);
		});
	}
	void Observe() {
		Require(fatal.empty(), fatal.c_str());
		auto *dialog = workspace->Editor().GetFontCollectorDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		if (open)
			Hook(*dialog);
		auto& host = open ? *dialog->GetWindow() : owner;
		host.ForceCalculateSizeImmediately();
		auto minimum = host.GetNativeWindow()->Convert(host.GetBoundsComposition()->GetCachedMinSize());
		auto client = host.GetNativeWindow()->GetClientSize();
		bool ready = client.x.value >= minimum.x.value && client.y.value >= minimum.y.value;
		std::ostringstream out;
		out << R"({"collector_open":)" << (open ? "true" : "false") << R"(,"collector_pending":)" << (dialog && dialog->IsOpen() && !open ? "true" : "false")
			<< R"(,"running":)" << (dialog && dialog->IsRunning() ? "true" : "false") << R"(,"generation":)" << generation
			<< R"(,"busy_verified":)" << (busy_verified ? "true" : "false")
			<< R"(,"busy_run_count":)" << busy_run_count
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"geometry_ready":)" << (ready ? "true" : "false")
			<< R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"pristine":)" << (initial == Contents() ? "true" : "false")
			<< R"(,"attachment_count":)" << document.ReadOnlyFile()->Attachments.size() << R"(,"log":)" << Json(dialog ? dialog->LogText() : "")
			<< R"(,"captures":[)";
		bool first = true;
		for (auto const& path : captures) {
			if (!first)
				out << ',';
			first = false;
			out << Json(path);
		}
		out << R"(],"errors":[)";
		first = true;
		for (auto const& error : errors) {
			if (!first)
				out << ',';
			first = false;
			out << Json(error);
		}
		out << ']';
		if (open) {
			out << R"(,"controls":{)";
			first = true;
			for (auto name : {"mode0", "mode1", "mode2", "mode3", "matcher0", "matcher1", "destination", "browse", "start", "close", "help"}) {
				if (!first)
					out << ',';
				first = false;
				auto *control = dialog->GetControl(name);
				out << Json(name) << R"(:{"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false");
				if (auto *radio = dynamic_cast<GuiSelectableButton *>(control))
					out << R"(,"selected":)" << (radio->GetSelected() ? "true" : "false");
				out << '}';
			}
			out << '}';
		}
		out << R"(,"targets":{)";
		if (ready && open) {
			first = true;
			for (auto name : {"mode0", "mode1", "mode2", "mode3", "matcher0", "matcher1", "destination", "browse", "start", "close", "help"}) {
				if (!first)
					out << ',';
				first = false;
				Target(out, name, host, dialog->GetControl(name)->GetBoundsComposition());
			}
		}
		else if (ready)
			Target(out, "collector", owner, CollectorButton()->GetBoundsComposition());
		out << "}}";
		auto current = out.str();
		if (current != previous) {
			PublishObservation(sequence++, current);
			previous = std::move(current);
		}
	}

	public:
	void GlobalTimer() override {
		if (!running || observing)
			return;
		observing = true;
		auto finish = agi::make_scope_exit([this] { observing = false; });
		try {
			queue.Flush();
			Observe();
		}
		catch (...) {
			fatal = ErrorText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< fatal;
			owner.Close();
		}
	}
	void Run() {
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { fatal = ErrorText(e); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		{
			std::ofstream input("collector-input.ass", std::ios::app | std::ios::binary);
			input << "\n[Fonts]\n";
			for (auto name : {"regular.ttf", "bold.ttf", "italic.ttf", "bold-italic.ttf"}) {
				AssAttachment attachment(std::filesystem::path("font-fixtures") / name, AssEntryGroup::FONT);
				input << attachment.GetEntryData() << '\n';
			}
			input.close();
			Require(static_cast<bool>(input), "Could not prepare actual font attachments");
		}
		document.Load(std::filesystem::current_path() / "collector-input.ass");
		Require(document.ReadOnlyFile()->Attachments.size() == 4, "Real font attachments were not loaded");
		initial = Contents();
		OPT_SET("Tool/Fonts Collector/Action")->SetInt(0);
		OPT_SET("Tool/Fonts Collector/Matcher")->SetInt(0);
		OPT_SET("Path/Fonts Collector Destination")->SetString("collected-fonts");
		owner.SetClientSize(Size(1100, 900));
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, owner_activation.GetLifetime()), CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { errors.push_back(ErrorText(e)); });
		workspace->SetDisplayMode(false, false);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running = false; workspace.reset(); owner_activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(fatal.empty() && errors.empty() && initial == Contents() && !document.IsModified() && !document.CanUndo(), "Collector changed document or reported unexpected errors");
		std::ofstream("state.json") << previous;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nscope=font_collector_http\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		std::ifstream transport("transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http", "Font Collector requires real HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << ErrorText(std::current_exception());
	}
}
