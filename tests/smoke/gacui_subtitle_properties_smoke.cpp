#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "gacui_owned_io.h"
#include "gacui_video_property_prompt.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_file.h"
#include "ass_dialogue.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/subtitle_properties_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/row_clipboard.h"
#include "ui_services.h"
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <string_view>
#include <thread>
namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
void Require(bool value, std::string_view reason) {
	if (!value)
		throw std::runtime_error(std::string(reason));
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unexpected paste-over exception";
	}
}
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	std::deque<agi::InteractionResult> decisions;
	std::vector<agi::InteractionRequest> requests;
	std::function<void()> on_request;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return open_path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save prompt"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(!decisions.empty(), "Unexpected unscripted interaction");
		requests.push_back(request);
		auto answer = decisions.front();
		decisions.pop_front();
		if (auto callback = std::exchange(on_request, {}))
			callback();
		return answer;
	}
};
class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id ui_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == ui_thread; },
			.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready) {
			task();
		}
		return ready.size();
	}
	void WaitForPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return !pending.empty(); }),
				"The audio worker did not post before the deadline");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Timed out waiting for an audio state transition");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() < deadline, "Audio callbacks exceeded their total wait deadline");
		}
	}
};

class MemoryClipboard final : public RowClipboard {
	public:
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Properties accessed clipboard"); }
	void Write(aegisub::subtitle_clipboard::Data const&) override { throw std::runtime_error("Properties wrote clipboard"); }
};
void Click(GuiButton *button) {
	Require(button && button->GetEnabled(), "Expected property control is disabled");
	GuiEventArgs event(button->GetBoundsComposition());
	button->BeforeClicked.Execute(event);
	button->Clicked.Execute(event);
	button->AfterClicked.Execute(event);
}
void RequireReachable(GuiWindow& window, GuiControl& control) {
	window.ForceCalculateSizeImmediately();
	auto bounds = control.GetBoundsComposition()->GetGlobalBounds();
	auto client = window.GetClientSize();
	Require(control.GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0 && bounds.Left() >= 0 && bounds.Top() >= 0 && bounds.Right() <= client.x && bounds.Bottom() <= client.y,
			"Properties control is clipped or outside the owned native client");
}
void NativeClick(GuiWindow& window, GuiButton *button) {
	Require(button && button->GetEnabled(), "Native properties action is disabled");
	RequireReachable(window, *button);
	auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
	smoke::OwnedKeyIo io(window);
	io.Run(L"!LeftClick:" + vl::itow(bounds.Left() + bounds.Width() / 2) + L"," + vl::itow(bounds.Top() + bounds.Height() / 2));
}
void CloseDialog(SubtitlePropertiesDialog& dialog, MainQueue& queue, bool accept) {
	auto hwnd = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
	NativeClick(*dialog.GetWindow(), accept ? dialog.GetAcceptButton() : dialog.GetCancelButton());
	MSG message{};
	for (int count = 0; count < 32 && PeekMessageW(&message, hwnd, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!IsWindowVisible(hwnd), "Properties modal did not close");
	queue.Flush();
}
bool HasRenderedLabel(GuiGraphicsComposition *composition, vl::WString const& text) {
	if (auto *label = dynamic_cast<elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj()); label && label->GetText() == text)
		return true;
	for (auto *child : composition->Children())
		if (HasRenderedLabel(child, text))
			return true;
	return false;
}
void Run() {
	smoke::RequireIsolatedKeyDesktop();
	MainQueue queue;
	std::vector<std::string> errors;
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = CreateUiTimerHost([&](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Properties runtime failed: " + error);
	std::ofstream fixture("properties.ass");
	fixture << "[Script Info]\nTitle: Seed\nOriginal Script: Original\nOriginal Translation: Translation\nOriginal Editing: Edit\nOriginal Timing: Time\nSynch Point: Sync\nScript Updated By: Updater\nUpdate Details: Details\nPlayResX: 640\nPlayResY: 360\nLayoutResX: 0\nLayoutResY: 0\nWrapStyle: 0\nScaledBorderAndShadow: yes\nYCbCr Matrix: TV.709\n\n[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\nStyle: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: 2,0:00:01.00,0:00:04.00,Default,Actor,10,20,30,Effect,{\\i1}字幕 🌏\\Nsecond\nDialogue: 1,0:00:05.00,0:00:08.00,Default,Other,0,0,0,,other\n";
	fixture.close();
	std::ofstream video_fixture("properties.y4m", std::ios::binary);
	video_fixture << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string y(320 * 180, 16), uv(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 100; ++frame)
		video_fixture << "FRAME\n"
					  << y << uv;
	video_fixture.close();
	SubtitleDocument document;
	document.Load("properties.ass");
	document.SelectMouse(1);
	document.SetTextSelection({.insertion_point = 3, .selection_start = 1, .selection_end = 3});
	SubtitleLoader loader;
	auto dialogs = std::make_shared<Dialogs>();
	GuiWindow window(theme::ThemeName::Window);
	window.SetClientSize(Size(1100, 950));
	auto workspace = std::make_unique<WorkspaceWindow>(window, document, loader, dialogs, dialogs, [&](auto const& e) { errors.push_back(Describe(e)); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::make_shared<MemoryClipboard>());
	window.ShowDeactivated();
	std::ofstream report("subtitle-properties-result.txt");
	std::string failure;
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			auto& editor = workspace->Editor();
			auto *item = workspace->MediaCommands().GetMenuItem("subtitle/properties");
			Require(item && item->GetEnabled() && editor.QueryCommand("subtitle/properties").enabled, "Properties menu was not enabled through command registry");
			auto open = [&]() {
				auto *popup = dynamic_cast<GuiToolstripMenu *>(item->GetRelatedControlHost());
				auto *bar = dynamic_cast<GuiToolstripMenuBar *>(workspace->MediaCommands().GetMenuButton(false)->GetParent());
				Require(popup && bar, "Properties has no actual native File menu path");
				GuiToolstripButton *root = nullptr;
				for (auto *control : bar->GetToolstripItems())
					if (auto *candidate = dynamic_cast<GuiToolstripButton *>(control); candidate && candidate->GetToolstripSubMenu() == popup)
						root = candidate;
				Require(root, "Properties menu leaf is not attached to the native menu bar");
				NativeClick(window, root);
				Require(root->GetSubMenuOpening() && popup->GetOpening(), "Native File click did not open its popup");
				auto popup_handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
				NativeClick(*popup, item);
				MSG popup_close{};
				for (int count = 0; count < 32 && PeekMessageW(&popup_close, popup_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
					DispatchMessageW(&popup_close);
				Require(!popup->GetOpening(), "Native Properties selection did not close File popup");
				auto *d = editor.GetSubtitlePropertiesDialog();
				Require(d && d->IsOpen() && !window.GetEnabled(), "Properties did not open actual modal");
				for (std::size_t index = 0; index < 12; ++index)
					RequireReachable(*d->GetWindow(), *d->GetField(index));
				RequireReachable(*d->GetWindow(), *d->GetWrap());
				std::ofstream("subtitle-properties-initial-bounds.tsv") << "client\t" << d->GetWindow()->GetClientSize().x << ',' << d->GetWindow()->GetClientSize().y << "\nwrap\t" << d->GetWrap()->GetBoundsComposition()->GetGlobalBounds().Width() << "\nresolution\t" << d->GetField(8)->GetBoundsComposition()->GetGlobalBounds().Width() << '\n';
				aegisub::gacui::smoke::CaptureWindow(*d->GetWindow(), "subtitle-properties-initial.bmp");
				Require(d->GetWindow()->GetClientSize().x >= 570 && d->GetWrap()->GetBoundsComposition()->GetGlobalBounds().Width() >= 390 && d->GetField(8)->GetBoundsComposition()->GetGlobalBounds().Width() >= 100,
						"Properties layout clips the full wrap choices or largest resolution field");
				RequireReachable(*d->GetWindow(), *d->GetMatrix());
				RequireReachable(*d->GetWindow(), *d->GetScaleBorder());
				RequireReachable(*d->GetWindow(), *d->GetAcceptButton());
				RequireReachable(*d->GetWindow(), *d->GetCancelButton());
				RequireReachable(*d->GetWindow(), *d->GetHelpButton());
				for (std::size_t index = 0; index < 2; ++index)
					RequireReachable(*d->GetWindow(), *d->GetFromVideo(index));
				return d;
			};
			auto rev = document.Revision();
			auto *d = open();
			Require(HasRenderedLabel(d->GetWindow()->GetBoundsComposition(), L"Current effective resolution: PlayRes 640 x 360"), "Properties effective resolution differs from wx PlayRes preference");
			Require(!d->GetFromVideo(0)->GetEnabled() && !d->GetFromVideo(1)->GetEnabled(), "From video enabled without provider");
			d->GetField(0)->SetText(L"Discard this title");
			d->GetField(8)->SetText(L"-1");
			Require(!d->GetAcceptButton()->GetEnabled(), "Invalid resolution accepted");
			d->GetField(8)->SetText(L"2147483648");
			Require(!d->GetAcceptButton()->GetEnabled(), "Overflow accepted");
			d->GetField(8)->SetText(L"1280");
			Require(d->GetAcceptButton()->GetEnabled(), "Valid resolution disabled");
			smoke::CaptureWindow(*d->GetWindow(), "properties-dialog.bmp");
			CloseDialog(*d, queue, false);
			Require(window.GetEnabled() && document.Revision() == rev && !document.CanUndo() && document.ReadOnlyFile()->GetScriptInfo("Title") == "Seed", "Cancel mutated properties/history");
			report << "PASS PropertiesModalCancelAndValidation\n"
				   << std::flush;
			dialogs->open_path = "properties.y4m";
			Click(workspace->Video().GetButton(VideoAction::Open));
			queue.Until([&] { auto const& state = workspace->Video().Snapshot(); return state.loaded && state.subtitles_ready && !state.frame_pending && !state.subtitles_pending; });
			auto const video_properties = smoke::CancelVideoPropertyPrompts(*workspace, window, document, "TV.601", [&] { return queue.Flush(); });
			Require(video_properties.prompts == 1 && video_properties.matrix_committed && document.Revision() == rev + 1 && document.CanUndo() && document.IsModified(), "Video property cancellation lost the independent matrix-only commit");
			rev += 1;
			Require(workspace->Video().Snapshot().width == 320 && workspace->Video().Snapshot().height == 180, "Loaded provider geometry disagrees with fixture");
			auto original_line = document.ReadOnlyFile()->Events.front().GetEntryData();
			d = open();
			for (std::size_t i = 0; i < 8; ++i)
				d->GetField(i)->SetText(L"Updated 字幕 " + vl::itow(static_cast<vl::vint>(i)));
			NativeClick(*d->GetWindow(), d->GetFromVideo(0));
			NativeClick(*d->GetWindow(), d->GetFromVideo(1));
			d->GetWrap()->SetSelectedIndex(3);
			d->GetMatrix()->SetSelectedIndex(2);
			d->GetScaleBorder()->SetSelected(false);
			CloseDialog(*d, queue, true);
			Require(errors.empty() && document.CanUndo() && document.Revision() == rev + 1, "Properties did not make one transaction");
			Require(document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "320" && document.ReadOnlyFile()->GetScriptInfo("LayoutResY") == "180" && document.ReadOnlyFile()->GetScriptInfo("WrapStyle") == "3" && document.ReadOnlyFile()->GetScriptInfo("YCbCr Matrix") == "PC.601" && document.ReadOnlyFile()->GetScriptInfo("ScaledBorderAndShadow") == "no", "Rendering options were not committed");
			Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.TextSelection().selection_start == 1 && document.RowCount() == 2, "Properties changed subtitle selection or dialogue count");
			Require(document.ReadOnlyFile()->Events.front().GetEntryData() == original_line, "Properties silently resampled dialogue content");
			Require(document.Undo() && document.CanUndo() && document.ReadOnlyFile()->GetScriptInfo("Title") == "Seed" && document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "640" && document.ReadOnlyFile()->GetScriptInfo("YCbCr Matrix") == "TV.601", "One undo did not restore all properties above the independent video matrix commit");
			Require(document.Redo() && document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "320", "Redo did not restore resolution");
			document.SaveAs("properties-edited.ass");
			SubtitleDocument loaded;
			loaded.Load("properties-edited.ass");
			Require(loaded.ReadOnlyFile()->GetScriptInfo("Title") == document.ReadOnlyFile()->GetScriptInfo("Title") && loaded.ReadOnlyFile()->GetScriptInfo("LayoutResY") == "180" && loaded.RowCount() == 2, "Saved properties did not round trip");
			report << "PASS PropertiesAtomicHistoryAndSave\n"
				   << std::flush;
			rev = document.Revision();
			d = open();
			CloseDialog(*d, queue, true);
			Require(document.Revision() == rev && !document.IsModified(), "Unchanged OK mutated history or dirty checkpoint");
			d = open();
			d->GetField(8)->SetText(L"0");
			d->GetField(9)->SetText(L"0");
			d->GetField(10)->SetText(L"1280");
			d->GetField(11)->SetText(L"720");
			CloseDialog(*d, queue, true);
			int width, height;
			Require(document.ReadOnlyFile()->GetResolutionType(ScriptResolutionType::PlayRes, width, height) == ScriptResolutionType::LayoutRes && width == 1280 && height == 720, "Zero PlayRes did not fall back to LayoutRes");
			d = open();
			Require(HasRenderedLabel(d->GetWindow()->GetBoundsComposition(), L"Current effective resolution: LayoutRes 1280 x 720"), "Properties label did not track committed LayoutRes fallback");
			CloseDialog(*d, queue, false);
			Require(document.Undo() && !document.IsModified(), "Resolution-only undo did not restore saved property checkpoint");
			d = open();
			d->GetField(0)->SetText(L"stale");
			document.ApplyScriptProperties({{"Title", "New external intent"}});
			rev = document.Revision();
			CloseDialog(*d, queue, true);
			Require(errors.size() == 1 && document.Revision() == rev && document.ReadOnlyFile()->GetScriptInfo("Title") == "New external intent", "Properties overwrote stale document intent");
			d = open();
			d->GetField(0)->SetText(L"stale video intent");
			workspace->Video().Close();
			CloseDialog(*d, queue, true);
			Require(errors.size() == 2 && document.Revision() == rev && document.ReadOnlyFile()->GetScriptInfo("Title") == "New external intent", "Properties applied after its video source changed");
			d = open();
			auto hwnd = windows::GetWindowsForm(d->GetWindow()->GetNativeWindow())->GetWindowHandle();
			workspace.reset();
			queue.Flush();
			Require(window.GetEnabled() && !IsWindow(hwnd) && document.Revision() == rev, "Properties teardown leaked window or applied draft");
			report << "PASS PropertiesNoOpStaleIntentAndLifetime\nSTATUS passed\n"
				   << std::flush;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			workspace.reset();
		}
		window.Close();
	},
											   0);
	GetApplication()->Run(&window);
	Require(failure.empty(), failure);
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process clipboard substitution was not installed");
		Run();
	}
	catch (...) {
		std::ofstream("subtitle-properties-result.txt", std::ios::app) << "STATUS failed\n"
																	   << Describe(std::current_exception()) << '\n';
	}
}
