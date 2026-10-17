#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "AegisubIntegerSpinner.h"
#include "app_runtime.h"
#include "auto4_lua.h"
#include "ui/gacui/automation_parameter_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/ui_services.h"
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <lua.hpp>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <set>
#include <utility>
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& value) {
	auto b = wtou8(value);
	return {reinterpret_cast<char const *>(b.Buffer()), static_cast<size_t>(b.Length())};
}
std::string Json(std::string const& value) {
	std::string result = "\"";
	for (unsigned char c : value) {
		if (c == '\\' || c == '"')
			result += '\\';
		if (c == '\n')
			result += "\\n";
		else if (c == '\r')
			result += "\\r";
		else if (c == '\t')
			result += "\\t";
		else
			result += static_cast<char>(c);
	}
	return result + '"';
}

constexpr char configuration[] = R"lua(
return {
 {class='label',name='label',label='Unicode Ω😀',x=0,y=0,width=2},
 {class='edit',name='single',value='café Ω😀',x=0,y=1,width=2},
 {class='textbox',name='multi',value='first\r\nsecond',x=0,y=2,width=2,height=2},
 {class='intedit',name='integer',value=7,min=-9,max=99,x=0,y=4},
 {class='floatedit',name='decimal',value=0.123456789012345,min=-10,max=10,step=0.1,x=1,y=4},
 {class='dropdown',name='choice',value='unmatched Ω',items={'first','second'},x=0,y=5},
 {class='checkbox',name='check',label='Toggle Ω',value=true,x=1,y=5},
 {class='color',name='rgb',value='#123456',x=0,y=6},
 {class='coloralpha',name='rgba',value='#78563412',x=1,y=6}
}, {'Apply Ω','Abort Ω'}, {ok='Apply Ω',cancel='Abort Ω'}
)lua";
class Fixture final : public INativeControllerListener {
	std::string error, last, readback = "null", serialized;
	MainQueue queue{[this](auto const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	std::unique_ptr<lua_State, decltype(&lua_close)> lua{luaL_newstate(), lua_close};
	struct CaptureState {
		std::set<GuiWindow *> windows;
		int count = 0;
		bool active = true;
	};
	std::shared_ptr<CaptureState> capture_state = std::make_shared<CaptureState>();
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<Automation4::LuaDialog> model;
	std::unique_ptr<AutomationParameterDialog> form;
	GuiButton *open = nullptr, *finish = nullptr;
	bool running = false;
	int sequence = 0, generation = 0, completed = 0;
	std::chrono::steady_clock::time_point started;
	void CaptureKey(GuiWindow& host) {
		auto state = capture_state;
		auto *window = &host;
		if (!state->active || !state->windows.insert(window).second)
			return;
		auto subscribed = std::make_shared<bool>(true);
		host.WindowClosed.AttachLambda([state, window, subscribed](auto *, auto&) {if(std::exchange(*subscribed,false))state->windows.erase(window); });
		host.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([weak = std::weak_ptr<CaptureState>(state), window, subscribed](auto *, GuiKeyEventArgs& args) {
			auto state = weak.lock();
			if (!state || !state->active || !*subscribed || !state->windows.contains(window))
				return;
			if (args.code == VKEY::KEY_F10 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				CaptureWindow(*window, "automation-" + std::to_string(++state->count) + ".bmp");
			}
		});
	}

	void Target(std::ostream& out, std::string const& name, GuiWindow& host, GuiControl *c, bool& comma) {
		if (!c || !c->GetBoundsComposition()->GetEventuallyVisible())
			return;
		auto b = c->GetBoundsComposition()->GetGlobalBounds();
		if (b.Width() <= 0 || b.Height() <= 0)
			return;
		if (comma)
			out << ',';
		comma = true;
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_handle":)" << Json(std::to_string(host.GetNativeWindow() ? reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle()) : 0)) << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << R"(},"enabled":)" << c->GetEnabled() << '}';
	}

	void Target(std::ostream& out, std::string const& name, GuiWindow& host, GuiGraphicsComposition *c, bool& comma) {
		if (!c || !c->GetEventuallyVisible())
			return;
		auto b = c->GetGlobalBounds();
		if (b.Width() <= 0 || b.Height() <= 0)
			return;
		if (comma)
			out << ',';
		comma = true;
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_handle":)" << Json(std::to_string(host.GetNativeWindow() ? reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle()) : 0)) << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << R"(},"enabled":)" << true << '}';
	}

	void Open() {
		Require(!form || !form->IsOpen(), "Parameter form cannot reenter while open");
		form.reset();
		model.reset();
		lua_settop(lua.get(), 0);
		int status = luaL_loadbuffer(lua.get(), configuration, sizeof(configuration) - 1, "=parameter-fixture");
		if (status != 0)
			throw std::runtime_error(lua_tostring(lua.get(), -1));
		status = lua_pcall(lua.get(), 0, 3, 0);
		if (status != 0)
			throw std::runtime_error(lua_tostring(lua.get(), -1));
		model = std::make_unique<Automation4::LuaDialog>(lua.get(), true);
		lua_settop(lua.get(), 0);
		form = std::make_unique<AutomationParameterDialog>(*model, [this, weak = activation.GetLifetime()] {
			if (weak.expired())
				return;
			lua_settop(lua.get(), 0);
			Require(model->LuaReadBack(lua.get()) == 2, "Real LuaDialog did not produce button and values");
			std::ostringstream output;
			output << std::setprecision(17) << R"({"button":)";
			if (lua_isboolean(lua.get(), -2))
				output << (lua_toboolean(lua.get(), -2) ? "true" : "false");
			else
				output << Json(lua_tostring(lua.get(), -2));
			output << R"(,"values":{)";
			bool comma = false;
			for (auto name : {"single", "multi", "integer", "decimal", "choice", "check", "rgb", "rgba"}) {
				if (comma)
					output << ',';
				comma = true;
				output << Json(name) << ':';
				lua_getfield(lua.get(), -1, name);
				if (lua_isboolean(lua.get(), -1))
					output << (lua_toboolean(lua.get(), -1) ? "true" : "false");
				else if (lua_isnumber(lua.get(), -1))
					output << lua_tonumber(lua.get(), -1);
				else
					output << Json(lua_tostring(lua.get(), -1));
				lua_pop(lua.get(), 1);
			}
			output << "}}";
			readback = output.str();
			serialized = model->Serialise();
			lua_settop(lua.get(), 0);
			++completed;
		});
		++generation;
		form->Show(owner);
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		Require(std::chrono::steady_clock::now() - started < std::chrono::seconds(90), "Parameter owner-only fixture deadline exceeded");
		bool active = form && form->IsOpen();
		std::ostringstream out;
		out << std::boolalpha;
		out << R"({"geometry_ready":true,"parameter_open":)" << active << R"(,"owner_enabled":)" << owner.GetEnabled() << R"(,"generation":)" << generation << R"(,"completed":)" << completed << R"(,"captures":)" << capture_state->count << R"(,"error":)" << Json(error) << R"(,"readback":)" << readback << R"(,"serialized":)" << Json(serialized);
		if (active) {
			form->GetWindow()->ForceCalculateSizeImmediately();
			auto *container = form->GetWindow()->GetContainerComposition();
			auto *body = static_cast<GuiGraphicsComposition *>(form->GetControl("label")->GetBoundsComposition());
			while (body && body->GetParent() != container)
				body = body->GetParent();
			Require(body != nullptr, "Parameter fields escaped their owning window content");
			auto const outer = container->GetGlobalBounds();
			auto const inner = body->GetGlobalBounds();
			out << R"(,"content_insets":[)" << inner.x1 - outer.x1 << ',' << inner.y1 - outer.y1 << ','
				<< outer.x2 - inner.x2 << ',' << outer.y2 - inner.y2 << ']';
		}
		out << R"(,"fields":{)";
		bool comma = false;
		if (active) {
			CaptureKey(*form->GetWindow());
			for (auto name : {"label", "single", "multi", "integer", "decimal", "choice", "check", "rgb", "rgba"})
				if (auto *c = form->GetControl(name)) {
					if (comma)
						out << ',';
					comma = true;
					out << Json(name) << ':' << Json(Narrow(c->GetText()));
				}
			auto *check = dynamic_cast<GuiSelectableButton *>(form->GetControl("check"));
			auto *choice = dynamic_cast<GuiComboBoxListControl *>(form->GetControl("choice"));
			out << R"(,"check_selected":)" << check->GetSelected() << R"(,"choice_index":)" << choice->GetSelectedIndex() << R"(,"accept_enabled":)" << form->GetButton(0)->GetEnabled();
		}
		auto *choice = active ? dynamic_cast<GuiComboBoxListControl *>(form->GetControl("choice")) : nullptr;
		bool choosing = choice && choice->GetSubMenuOpening() && choice->GetSubMenu()->GetOpening();
		auto *picker = active ? form->GetColorDialog() : nullptr;
		bool color = picker && picker->IsOpen();
		out << R"(},"choice_popup_open":)" << choosing << R"(,"picker_open":)" << color << R"(,"picker_alpha_visible":)" << (color && picker->GetAlphaEditor()->GetBoundsComposition()->GetEventuallyVisible()) << R"(,"targets":{)";
		comma = false;
		Target(out, "open", owner, open, comma);
		Target(out, "finish", owner, finish, comma);
		if (active) {
			for (auto name : {"label", "single", "multi", "integer", "decimal", "choice", "check", "rgb", "rgba"})
				if (auto *c = form->GetControl(name)) {
					Target(out, name, *form->GetWindow(), c, comma);
					if (auto *spinner = dynamic_cast<generated::NumericSpinner *>(c)) {
						Target(out, std::string(name) + "Up", *form->GetWindow(), spinner->GetIncreaseButton(), comma);
						Target(out, std::string(name) + "Down", *form->GetWindow(), spinner->GetDecreaseButton(), comma);
					}
				}
			Target(out, "button0", *form->GetWindow(), form->GetButton(0), comma);
			Target(out, "button1", *form->GetWindow(), form->GetButton(1), comma);
		}
		if (choosing) {
			auto *popup = choice->GetSubMenu();
			CaptureKey(*popup);
			auto *list = choice->GetContainedListControl();
			if (auto *style = list->GetArranger()->GetVisibleStyle(1))
				Target(out, "choiceSecond", *popup, list->GetArranger()->GetCallback()->GetItemBounds(style), comma);
		}
		if (color) {
			CaptureKey(*picker->GetWindow());
			Target(out, "colorHtml", *picker->GetWindow(), picker->GetHtmlEditor(), comma);
			Target(out, "colorAlpha", *picker->GetWindow(), picker->GetAlphaEditor(), comma);
			Target(out, "colorAccept", *picker->GetWindow(), picker->GetButton(ColorPickerAction::Accept), comma);
		}
		out << "}}";
		if (out.str() != last) {
			last = out.str();
			PublishObservation(++sequence, last);
		}
	}

	public:
	~Fixture() override {
		running = false;
		capture_state->active = false;
		activation.Deactivate();
		form.reset();
		model.reset();
	}
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-error.json") << R"({"error":)" << Json(error) << '}';
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
		}
	}
	void Run() {
		Require(lua != nullptr, "Could not create actual Lua state");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& failure) { error = FailureText(failure); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.register_export_filters = false;
		options.warm_subtitles_provider_font_cache = false;
		options.install_png_handler = false;
		std::string failure;
		bool initialized = runtime.Initialize(std::move(options), failure);
		Require(initialized, failure.c_str());
		owner.SetText(L"Automation parameter owner");
		owner.SetClientSize(Size(1000, 800));
		open = new GuiButton(theme::ThemeName::Button);
		finish = new GuiButton(theme::ThemeName::Button);
		open->SetText(L"Open actual Lua form");
		finish->SetText(L"Finish");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10, 10), Size(220, 36)));
		finish->GetBoundsComposition()->SetExpectedBounds(Rect(Point(240, 10), Size(110, 36)));
		owner.GetContainerComposition()->AddChild(open->GetBoundsComposition());
		owner.GetContainerComposition()->AddChild(finish->GetBoundsComposition());
		open->Clicked.AttachLambda([this](auto *, auto&) { Open(); });
		finish->Clicked.AttachLambda([this](auto *, auto&) {Require(!form||!form->IsOpen(),"Cannot finish while actual parameter form is open");owner.Close(); });
		CaptureKey(owner);
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] {running=false;GetCurrentController()->CallbackService()->UninstallListener(this); });
		started = std::chrono::steady_clock::now();
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		form.reset();
		model.reset();
		activation.Deactivate();
		runtime.Shutdown();
		std::ofstream("state.json") << last;
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\nowner_only=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned parameter automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Owner-only parameter requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubParameterFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		auto failure = FailureText(std::current_exception());
		std::ofstream("fixture-error.json") << R"({"error":)" << Json(failure) << '}';
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << failure;
	}
}
