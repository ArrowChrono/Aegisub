#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "ui/gacui/about_dialog.h"
#include "version.h"
#include <libaegisub/scope_exit.h>
#include <chrono>
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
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
class Fixture final : public INativeControllerListener {
	GuiWindow owner{theme::ThemeName::Window};
	GuiButton *open = nullptr;
	GuiButton *finish = nullptr;
	std::unique_ptr<AboutDialog> dialog;
	std::string error;
	int sequence = 0, generations = 0, captures = 0, repetitions = 0;
	bool running = false;
	std::chrono::steady_clock::time_point started;
	void Target(std::ostream& out, char const *name, GuiWindow& window, GuiGraphicsComposition *composition) {
		auto b = composition->GetGlobalBounds();
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"kind":"control","center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void Open() {
		if (dialog && dialog->IsOpen()) {
			dialog->Show(owner);
			++repetitions;
			return;
		}
		dialog = std::make_unique<AboutDialog>();
		++generations;
		auto *window = dialog->GetWindow();
		window->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, window](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			if (args.code == VKEY::KEY_F9) {
				args.handled = true;
				Open();
			}
			if (args.code == VKEY::KEY_F10) {
				args.handled = true;
				try {
					CaptureWindow(*window, "about-" + std::to_string(++captures) + ".bmp");
				}
				catch (...) {
					error = FailureText(std::current_exception());
				}
			}
		});
		dialog->Show(owner);
	}

	public:
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Require(std::chrono::steady_clock::now() - started < std::chrono::seconds(70), "About fixture exceeded its deadline");
			owner.ForceCalculateSizeImmediately();
			std::ostringstream out;
			bool active = dialog && dialog->IsOpen();
			out << R"({"open":)" << (active ? "true" : "false") << R"(,"geometry_ready":true,"owner_enabled":)" << (owner.GetNativeWindow()->IsEnabled() ? "true" : "false") << R"(,"generations":)" << generations << R"(,"repetitions":)" << repetitions << R"(,"captureDone":)" << captures << R"(,"version":)" << Json(GetVersionNumber()) << R"(,"error":)" << Json(error) << R"(,"credits":)" << Json(dialog ? Narrow(dialog->GetCredits()->GetText()) : "") << R"(,"scroll_y":)" << (dialog ? dialog->GetCredits()->GetViewPosition().y : 0) << R"(,"targets":{)";
			Target(out, "open", owner, open->GetBoundsComposition());
			out << ',';
			Target(out, "finish", owner, finish->GetBoundsComposition());
			if (active) {
				auto& w = *dialog->GetWindow();
				w.ForceCalculateSizeImmediately();
				out << ',';
				Target(out, "credits", w, dialog->GetCredits()->GetBoundsComposition());
				out << ',';
				Target(out, "accept", w, dialog->GetAcceptButton()->GetBoundsComposition());
			}
			out << "}}";
			PublishObservation(++sequence, out.str());
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
			owner.Close();
		}
	}
	void Run() {
		owner.SetText(L"Automation about owner");
		owner.SetClientSize(Size(800, 720));
		open = new GuiButton(theme::ThemeName::Button);
		open->SetText(L"About");
		finish = new GuiButton(theme::ThemeName::Button);
		finish->SetText(L"Finish");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10, 10), Size(100, 32)));
		finish->GetBoundsComposition()->SetExpectedBounds(Rect(Point(120, 10), Size(100, 32)));
		owner.GetContainerComposition()->AddChild(open->GetBoundsComposition());
		owner.GetContainerComposition()->AddChild(finish->GetBoundsComposition());
		open->Clicked.AttachLambda([this](auto *, auto&) { Open(); });
		finish->Clicked.AttachLambda([this](auto *, auto&) { owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running=false; dialog.reset(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		started = std::chrono::steady_clock::now();
		running = true;
		GetApplication()->Run(&owner);
		Require(error.empty(), error.c_str());
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned About automation identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "About fixture requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception());
	}
}
