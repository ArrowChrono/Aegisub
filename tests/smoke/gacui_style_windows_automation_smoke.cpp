#include "AegisubIntegerSpinner.h"
#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "font_variant_resolver.h"
#include "options.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/runtime_host.h"
#include "ui_services.h"

#include <cstdint>
#include <iomanip>
#include <iterator>
#include <system_error>
#include <vector>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;

constexpr char const *numeric_fields[] = {"fontsize", "margin0", "margin1", "margin2", "outlineWidth", "shadowWidth", "scalex", "scaley", "angle", "spacing"};

std::string Narrow(WString const& value) {
	auto bytes = wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

class Notifications final : public agi::NotificationSink {
	public:
	std::string error;
	void ShowInfo(std::string const& title, std::string const& message) override { error = title + ": " + message; }
	void ShowWarning(std::string const& title, std::string const& message) override { error = title + ": " + message; }
	void ShowError(std::string const& title, std::string const& message) override { error = title + ": " + message; }
};

void Style(std::ostream& output, AssStyle const& style) {
	output << R"({"fontsize":)" << style.fontsize << R"(,"margin0":)" << style.Margin[0]
		   << R"(,"outlineWidth":)" << style.outline_w << R"(,"scalex":)" << style.scalex
		   << R"(,"margin1":)" << style.Margin[1] << R"(,"margin2":)" << style.Margin[2]
		   << R"(,"shadowWidth":)" << style.shadow_w << R"(,"scaley":)" << style.scaley
		   << R"(,"angle":)" << style.angle << R"(,"spacing":)" << style.spacing
		   << R"(,"bold":)" << (style.bold ? "true" : "false") << R"(,"underline":)" << (style.underline ? "true" : "false")
		   << R"(,"alignment":)" << style.alignment << R"(,"primary":)";
	WriteColor(output, style.primary);
	auto serialized = style;
	serialized.UpdateData();
	output << R"(,"entry":)" << std::quoted(serialized.GetEntryData()) << '}';
}

class NativeReturnObserver final : public INativeWindowListener {
	INativeWindow *window = nullptr;

	public:
	int keyups = 0;
	~NativeReturnObserver() override { Detach(); }
	void Detach() {
		if (window) {
			window->UninstallListener(this);
			window = nullptr;
		}
	}
	void Attach(INativeWindow *native) {
		Detach();
		Require(native != nullptr && native->InstallListener(this), "Could not observe the actual Style native Return completion");
		window = native;
	}
	void Destroying() override { window = nullptr; }
	void Destroyed() override { window = nullptr; }
	void KeyUp(NativeWindowKeyInfo const& info) override {
		if (info.code == VKEY::KEY_RETURN && !info.ctrl && !info.alt && !info.shift && !info.osSuper)
			++keyups;
	}
};

class Fixture {
	std::string error;
	MainQueue queue{[this](std::exception_ptr const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	SubtitleDocument document;
	GuiWindow owner{theme::ThemeName::Window};
	GuiButton *open = nullptr, *undo = nullptr, *redo = nullptr;
	std::unique_ptr<StyleEditorDialog> dialog;
	NativeReturnObserver return_observer;
	std::shared_ptr<Notifications> notifications = std::make_shared<Notifications>();
	INativeAutomationService *service;
	Ptr<INativeDelay> timer;
	std::vector<std::pair<int, std::string>> baseline_events;
	std::vector<std::string> baseline_styles, expected_styles, final_expected_styles;
	std::string expected_entry, last_snapshot, last_observation, preview_json = "null";
	Ptr<INativeImage> observed_preview_image;
	int preview_version = 0, numeric_keyups = 0;
	std::size_t baseline_revision = 0;
	int applies = 0, undoes = 0, redoes = 0, completions = 0, generation = 0, request = 1, sequence = 0;
	bool direct, closing = false;
	bool cleaning = false, cleanup_done = false;
	std::string stage;

	void Stage(char const *value) {
		stage = value;
		std::ofstream("fixture-stages.txt", std::ios::app) << sequence << ' ' << stage << '\n';
	}
	void Failure() {
		std::ofstream("fixture-result.txt") << "STATUS failed\nstage=" << stage << '\n'
											<< error << '\n';
	}

	std::vector<std::pair<int, std::string>> Events() const {
		std::vector<std::pair<int, std::string>> entries;
		for (auto const& line : document.ReadOnlyFile()->Events)
			entries.emplace_back(line.Id, line.GetEntryData());
		return entries;
	}
	std::vector<std::string> Styles() const {
		std::vector<std::string> entries;
		for (auto const& style : document.ReadOnlyFile()->Styles)
			entries.push_back(style.GetEntryData());
		return entries;
	}
	FontFamilySelectionModel Model() {
		auto resolver = CreatePlatformFontVariantResolver();
		FontFamilyRecord record;
		record.id = 1;
		record.localized_family_name = record.english_win32_family_name = "Arial";
		record.variant_profile = resolver->BuildProfile("Arial", 1, 48);
		std::vector<FontFamilyRecord> records;
		records.push_back(std::move(record));
		return BuildFontFamilySelectionModel(std::make_shared<FontFamilyCatalog>(std::move(records)), true);
	}
	void Target(std::ostream& output, char const *name, GuiControl *control) {
		Require(control != nullptr, "Actual style fixture target is missing");
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0 && control->GetBoundsComposition()->GetEventuallyVisible(), "Actual style target is hidden or empty");
		output << '"' << name << R"(":{"center":[)" << (bounds.x1 + bounds.x2) / 2 << ',' << (bounds.y1 + bounds.y2) / 2
			   << R"(],"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << "}}";
	}
	void Preview(std::filesystem::path const& capture) {
		auto image = dialog->GetPreviewImage();
		auto bounds = dialog->GetPreviewComposition()->GetGlobalBounds();
		Require(image && image->GetFrame(0)->GetSize() == Size(bounds.Width(), bounds.Height()), "Actual style preview image is missing or stale-sized");
		auto *native = dialog->GetWindow()->GetNativeWindow();
		auto first = native->Convert(Point(bounds.x1, bounds.y1));
		auto last = native->Convert(Point(bounds.x2, bounds.y2));
		std::ifstream bitmap(capture, std::ios::binary);
		BITMAPFILEHEADER file{};
		BITMAPINFOHEADER info{};
		bitmap.read(reinterpret_cast<char *>(&file), sizeof(file));
		bitmap.read(reinterpret_cast<char *>(&info), sizeof(info));
		Require(bitmap && file.bfType == 0x4D42 && info.biBitCount == 32 && info.biHeight < 0 && first.x.value >= 0 && first.y.value >= 0 && last.x.value <= info.biWidth && last.y.value <= -info.biHeight, "Style preview crop is outside the actual rendered BGRA capture");
		auto background = OPT_GET("Colour/Style Editor/Background/Preview")->GetColor();
		std::uint64_t fingerprint = 14695981039346656037ULL;
		int ink = 0;
		std::vector<unsigned char> row(static_cast<std::size_t>(last.x.value - first.x.value) * 4);
		for (auto y = first.y.value; y < last.y.value; ++y) {
			bitmap.seekg(file.bfOffBits + (static_cast<std::streamoff>(y) * info.biWidth + first.x.value) * 4);
			bitmap.read(reinterpret_cast<char *>(row.data()), static_cast<std::streamsize>(row.size()));
			Require(static_cast<bool>(bitmap), "Actual rendered preview crop is incomplete");
			for (std::size_t x = 0; x < row.size(); x += 4) {
				if (row[x] != background.b || row[x + 1] != background.g || row[x + 2] != background.r)
					++ink;
				for (int component = 0; component < 3; ++component)
					fingerprint = (fingerprint ^ row[x + static_cast<std::size_t>(component)]) * 1099511628211ULL;
			}
		}
		std::ostringstream observation;
		observation << R"({"width":)" << bounds.Width() << R"(,"height":)" << bounds.Height() << R"(,"nonbackground_pixels":)" << ink
					<< R"(,"fingerprint":")" << std::hex << fingerprint << R"("})";
		preview_json = observation.str();
	}
	void State() {
		bool const style_open = dialog && dialog->IsOpen();
		auto *color = style_open ? dialog->GetColorDialog() : nullptr;
		bool const color_open = color && color->IsOpen();
		auto& window = color_open ? *color->GetWindow() : style_open ? *dialog->GetWindow()
																	 : owner;
		window.ForceCalculateSizeImmediately();
		queue.Flush();
		auto image = style_open ? dialog->GetPreviewImage() : Ptr<INativeImage>{};
		if (image != observed_preview_image) {
			observed_preview_image = image;
			++preview_version;
		}
		auto preview_bounds = style_open ? dialog->GetPreviewComposition()->GetCachedBounds() : Rect{};
		bool const preview_ready = image && image->GetFrame(0)->GetSize() == Size(preview_bounds.Width(), preview_bounds.Height());
		auto committed = document.ActiveStyle();
		Require(committed != nullptr, "Style fixture document has no active style");
		std::ostringstream output;
		output << R"({"open":)" << (color_open ? "true" : "false") << R"(,"style_open":)" << (style_open ? "true" : "false")
			   << R"(,"preview_ready":)" << (preview_ready ? "true" : "false")
			   << R"(,"preview_version":)" << preview_version
			   << R"(,"generation":)" << generation << R"(,"revision":)" << document.Revision() << R"(,"baseline_revision":)" << baseline_revision
			   << R"(,"applies":)" << applies << R"(,"undoes":)" << undoes << R"(,"redoes":)" << redoes << R"(,"completions":)" << completions
			   << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			   << R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"events_unchanged":)" << (Events() == baseline_events ? "true" : "false")
			   << R"(,"styles_count":)" << document.ReadOnlyFile()->Styles.size() << R"(,"document":)";
		Style(output, *committed);
		output << R"(,"draft":)";
		Style(output, style_open ? dialog->Draft() : *committed);
		output << R"(,"numeric_keyups":)" << numeric_keyups << R"(,"native_return_keyups":)" << return_observer.keyups << R"(,"numeric":{)";
		if (style_open) {
			bool first = true;
			for (auto *name : numeric_fields) {
				auto *spinner = dynamic_cast<generated::NumericSpinner *>(dialog->GetControl(std::string(name) + "Spinner"));
				Require(spinner != nullptr, "Actual style numeric spinner is missing");
				if (!first)
					output << ',';
				first = false;
				output << std::quoted(name) << R"(:{"raw":)" << std::quoted(Narrow(spinner->GetText()))
					   << R"(,"valid":)" << (spinner->GetValid() ? "true" : "false")
					   << R"(,"minimum":)" << spinner->GetMinimum() << R"(,"maximum":)" << spinner->GetMaximum()
					   << R"(,"decimal_places":)" << spinner->GetDecimalPlaces() << R"(,"step":)" << spinner->GetStepValue()
					   << R"(,"default":)" << spinner->GetDefaultValue() << R"(,"empty_default":)";
				auto empty = spinner->GetEmptyDefaultValue();
				if (empty)
					output << empty.Value();
				else
					output << "null";
				output << '}';
			}
		}
		output << R"(},"apply_enabled":)" << (style_open && dialog->GetControl("apply")->GetEnabled() ? "true" : "false")
			   << R"(,"ok_enabled":)" << (style_open && dialog->GetControl("accept")->GetEnabled() ? "true" : "false");
		output << R"(,"current":)";
		WriteColor(output, color_open ? color->GetColor() : style_open ? dialog->Draft().primary
																	   : committed->primary);
		output << R"(,"swatches":[)";
		if (style_open) {
			for (int slot = 0; slot < 4; ++slot) {
				auto *button = dialog->GetControl("color" + std::to_string(slot));
				Require(button != nullptr, "Actual style color swatch button is missing");
				auto *fill = dynamic_cast<elements::GuiSolidBackgroundElement *>(button->GetContainerComposition()->GetOwnedElement().Obj());
				Require(fill != nullptr, "Actual style color swatch has no solid background presentation element");
				auto color = fill->GetColor();
				if (slot)
					output << ',';
				output << '[' << static_cast<int>(color.r) << ',' << static_cast<int>(color.g) << ',' << static_cast<int>(color.b) << ']';
			}
		}
		output << R"(],"targets":{)";
		if (color_open) {
			Target(output, "ass", color->GetValueEditor());
			output << ',';
			Target(output, "alpha", color->GetAlphaEditor(true));
			output << ',';
			Target(output, "cancel", color->GetButton(ColorPickerAction::Cancel));
			output << ',';
			Target(output, "accept", color->GetButton(ColorPickerAction::Accept));
		}
		else if (style_open) {
			bool first = true;
			for (auto *name : {"fontsize", "margin0", "margin1", "margin2", "outlineWidth", "shadowWidth", "scalex", "scaley", "angle", "spacing", "bold", "underline", "align9", "color0", "apply", "accept", "cancel"}) {
				if (!first)
					output << ',';
				first = false;
				Target(output, name, dialog->GetControl(name));
			}
			for (std::size_t index = 0; index < std::size(numeric_fields); ++index) {
				auto spinner_name = std::string(numeric_fields[index]) + "Spinner";
				output << ',';
				Target(output, spinner_name.c_str(), dialog->GetControl(spinner_name));
				for (auto *prefix : {"numericUp", "numericDown"}) {
					auto name = std::string(prefix) + std::to_string(index);
					output << ',';
					Target(output, name.c_str(), dialog->GetControl(name));
				}
			}
		}
		else {
			Target(output, "open", open);
			output << ',';
			Target(output, "undo", undo);
			output << ',';
			Target(output, "redo", redo);
		}
		output << '}';
		auto snapshot = output.str();
		if (snapshot != last_snapshot) {
			auto stem = "stage-" + std::to_string(sequence);
			CaptureWindow(window, stem + ".bmp");
			if (style_open && preview_ready) {
				if (color_open)
					CaptureWindow(*dialog->GetWindow(), stem + "-style.bmp");
				Preview(stem + (color_open ? "-style.bmp" : ".bmp"));
			}
			else
				preview_json = "null";
			last_observation = snapshot + R"(,"preview":)" + preview_json + '}';
			std::ofstream(stem + "-state.json") << last_observation;
			PublishObservation(sequence, last_observation);
			last_snapshot = snapshot;
		}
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
			throw std::runtime_error("Unknown direct style automation operation");
		WriteText("response-" + stem + ".tmp", response);
		Require(MoveFileExW(Wide("response-" + stem + ".tmp").Buffer(), Wide("response-" + stem + ".txt").Buffer(), MOVEFILE_REPLACE_EXISTING) != FALSE, "Could not publish style service response");
		++request;
	}
	void Tick() {
		try {
			Stage("tick-begin");
			if (direct)
				DirectRequest();
			Stage("owned-barrier");
			FlushOwnedWindowTasks(owner);
			Stage("main-queue-drain");
			queue.Flush();
			Require(error.empty(), error.c_str());
			Require(notifications->error.empty(), notifications->error.c_str());
			if (closing)
				return;
			Stage("state-and-capture");
			State();
			Stage("state-published");
			timer = GetApplication()->DelayExecuteInMainThread([this] { Tick(); }, 25);
		}
		catch (...) {
			error = FailureText(std::current_exception());
			Failure();
			owner.Close();
		}
	}
	void Guard(std::function<void()> const& action) {
		try {
			action();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			Failure();
			owner.Close();
		}
	}
	GuiButton *Button(wchar_t const *text, int x) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 20), Size(160, 40)));
		owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
		return button;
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
		options.ui_timer_host = CreateUiTimerHost([this](auto const& failure) { error = FailureText(failure); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		document.Load("style-input.ass");
		document.SelectMouse(2);
		Require(document.ActiveStyle()->name == "Default", "Repository style seed did not select Default");
		baseline_events = Events();
		baseline_styles = Styles();
		auto expected = *document.ActiveStyle();
		expected.fontsize = 44.5;
		expected.Margin[0] = -120;
		expected.outline_w = 3.5;
		expected.scalex = 115;
		expected.bold = true;
		expected.underline = true;
		expected.alignment = 9;
		expected.primary = agi::Color(17, 34, 51, 64);
		expected.UpdateData();
		expected_entry = expected.GetEntryData();
		expected_styles = baseline_styles;
		auto final_expected = expected;
		final_expected.fontsize = 48;
		final_expected.UpdateData();
		final_expected_styles = baseline_styles;
		std::size_t style_index = 0;
		for (auto const& style : document.ReadOnlyFile()->Styles) {
			if (style.name == "Default") {
				expected_styles[style_index] = expected_entry;
				final_expected_styles[style_index] = final_expected.GetEntryData();
			}
			++style_index;
		}
		baseline_revision = document.Revision();
		owner.SetText(L"Automation style owner");
		owner.SetClientSize(Size(1100, 850));
		open = Button(L"Open style", 20);
		undo = Button(L"Undo style", 200);
		redo = Button(L"Redo style", 380);
		open->Clicked.AttachLambda([this](auto *, auto&) { Guard([this] {
															   std::ofstream("open-stages.txt", std::ios::app) << "begin-open\n";
															   auto seed = document.ActiveStyle();
															   auto model = Model();
															   std::ofstream("open-stages.txt", std::ios::app) << "font-model-ready\n";
															   return_observer.Detach();
															   dialog = std::make_unique<StyleEditorDialog>(*seed, model, document.ReadOnlyFile()->GetTransientFonts(), [this](AssStyle const& edited) {
				Require(edited.name == "Default", "Style HTTP fixture must not rename references");
				Require(document.ApplyStyle("Default", edited, false), "Style Apply did not mutate the actual document");
				Require(applies < 2 && Styles() == (applies == 0 ? expected_styles : final_expected_styles), "Apply changed a non-target style or did not produce the independently expected complete styles");
				++applies;
				return true; }, [this] { ++completions; }, notifications);
															   std::ofstream("open-stages.txt", std::ios::app) << "dialog-created\n";
															   for (auto *name : numeric_fields) {
																   dialog->GetControl(name)->GetFocusableComposition()->GetEventReceiver()->keyUp.AttachLambda([this](auto *, compositions::GuiKeyEventArgs& args) {
																	   if (!args.ctrl && !args.alt && !args.shift && !args.osSuper &&
																		   (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN))
																		   ++numeric_keyups;
																   });
															   }
															   ++generation;
															   dialog->Show(owner);
															   return_observer.Attach(dialog->GetWindow()->GetNativeWindow());
															   std::ofstream("open-stages.txt", std::ios::app) << "dialog-shown\n";
														   }); });
		undo->Clicked.AttachLambda([this](auto *, auto&) { Guard([this] {
															   if (undoes == 0)
																   Require(document.Undo() && Styles() == baseline_styles && Events() == baseline_events && !document.CanUndo(), "One Undo did not restore complete styles/events/history");
															   else
																   Require(undoes == 1 && document.Undo() && Styles() == expected_styles && Events() == baseline_events && document.CanUndo() && document.CanRedo(), "Enter Undo did not restore complete first-applied styles/events/history");
															   ++undoes;
														   }); });
		redo->Clicked.AttachLambda([this](auto *, auto&) { Guard([this] {
															   if (redoes == 0)
																   Require(document.Redo() && Styles() == expected_styles && Events() == baseline_events && !document.CanRedo(), "Redo did not restore independently expected complete style/events/history");
															   else
																   Require(redoes == 1 && document.Redo() && Styles() == final_expected_styles && Events() == baseline_events && document.CanUndo() && !document.CanRedo(), "Enter Redo did not restore independently expected complete font-default styles/events/history");
															   ++redoes;
														   }); });
		owner.WindowClosing.AttachLambda([this](auto *, auto& args) {
			if (cleaning)
				args.cancel = true;
		});
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
			if (cleanup_done)
				return;
			cleaning = true;
			closing = true;
			if (timer)
				timer->Cancel();
			try {
				FlushOwnedWindowTasks(owner);
				queue.Flush();
				return_observer.Detach();
				dialog.reset();
				queue.Flush();
				cleanup_done = true;
				cleaning = false;
			}
			catch (...) {
				error += "\nclose-cleanup=" + FailureText(std::current_exception());
				Failure();
				std::terminate();
			}
		});
		timer = GetApplication()->DelayExecuteInMainThread([this] { Tick(); }, 0);
		GetApplication()->Run(&owner);
		if (timer)
			timer->Cancel();
		queue.Flush();
		Require(error.empty(), error.c_str());
		Require(closing && applies == 2 && undoes == 2 && redoes == 2 && completions == 4 && generation == 4 && document.Revision() == baseline_revision + 6 && Styles() == final_expected_styles, "Style HTTP scenario did not complete actual Apply/Undo/Redo and normal exit");
		document.SaveAs("style-applied.ass");
		return_observer.Detach();
		dialog.reset();
		queue.Flush();
		runtime.Shutdown();
		std::ofstream("state.json", std::ios::binary) << last_observation;
		std::ofstream("fixture-result.txt") << "STATUS passed\nactual_style_apply=2\nactual_document_undo=2\nactual_document_redo=2\nnormal_exit=true\n";
	}
};
}

void GuiMain() {
	bool started = false;
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin != nullptr, "Style automation fixture plugin is missing");
		auto *service = GetCurrentController()->AutomationService();
		Require(service == &plugin->automation && service->Available() && service->CanDumpControlTree() && service->CanRunIOCommands() == INativeAutomationService::IOCommandAvailability::Enabled, "Owned style automation service was not installed before Utilities");
		Require(GetCurrentController()->ClipboardService() == &plugin->clipboard, "Mandatory private style clipboard was not installed");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http" || mode == "direct", "Explicit style automation transport is required");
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
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception()) << '\n';
	}
}
