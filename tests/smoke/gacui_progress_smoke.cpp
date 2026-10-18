#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/progress_dialog.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using Clock = std::chrono::steady_clock;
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
		return "Unexpected progress exception";
	}
}
std::string Text(vl::WString const& value) {
	auto bytes = vl::wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string Bytes(agi::fs::path const& path) {
	std::ifstream in(path, std::ios::binary);
	Require(static_cast<bool>(in), "Cannot read progress fixture");
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void Click(GuiButton *button) {
	Require(button && button->GetEnabled(), "Expected progress button disabled");
	GuiEventArgs args(button->GetBoundsComposition());
	button->BeforeClicked.Execute(args);
	button->Clicked.Execute(args);
	button->AfterClicked.Execute(args);
}
void NativeClick(GuiWindow& window, GuiButton *button, char const *artifact) {
	window.ForceCalculateSizeImmediately();
	auto *composition = button->GetBoundsComposition();
	auto bounds = composition->GetGlobalBounds();
	auto client = window.GetContainerComposition()->GetGlobalBounds();
	auto *root = window.GetGraphicsHost()->GetMainComposition();
	auto root_bounds = root->GetGlobalBounds();
	Point center((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
	auto *hit = root->FindVisibleComposition(Point(center.x - root_bounds.x1, center.y - root_bounds.y1), true);
	bool hits_button = false;
	for (auto *node = hit; node; node = node->GetParent())
		hits_button = hits_button || node == composition;
	std::ofstream layout(artifact);
	layout << "button=" << Text(button->GetText()) << " client=" << client.x1 << ',' << client.y1 << ',' << client.x2 << ',' << client.y2
		   << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
		   << " center=" << center.x << ',' << center.y << " hits-button=" << hits_button << '\n';
	layout.close();
	Require(static_cast<bool>(layout), "Cannot write progress native input hit-test evidence");
	Require(button->GetEnabled() && composition->GetEventuallyVisible() && button->GetRelatedControlHost() == &window,
			"Progress native input addressed a disabled, hidden or foreign control");
	Require(client.Width() > 0 && client.Height() > 0 && bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= client.x1 && bounds.y1 >= client.y1 && bounds.x2 <= client.x2 && bounds.y2 <= client.y2 && hits_button,
			"Progress native button is clipped or cannot receive input through its actual host");
	smoke::OwnedKeyIo io(window);
	io.Run(vl::WString(L"!LeftClick:") + vl::itow(center.x) + L"," + vl::itow(center.y));
}
class Gate {
	std::mutex mutex;
	std::condition_variable changed;
	bool released = false;

	public:
	void Wait() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return released; }), "Controlled progress worker gate exceeded deadline");
	}
	void Release() {
		std::scoped_lock lock(mutex);
		released = true;
		changed.notify_all();
	}
};
class Watch {
	std::unique_ptr<UiTimer> timer;
	std::exception_ptr failure;

	public:
	Watch(std::shared_ptr<UiTimerHost> const& host, std::function<void()> inspect, std::function<void()> cancel, std::chrono::seconds timeout = std::chrono::seconds(12)) {
		auto deadline = Clock::now() + timeout;
		timer = host->CreateTimer([this, inspect = std::move(inspect), cancel = std::move(cancel), deadline] {
			try {
				Require(Clock::now() < deadline, "Progress UI watchdog exceeded deadline");
				inspect();
			}
			catch (...) {
				failure = std::current_exception();
				timer->Stop();
				cancel();
			}
		});
		timer->StartRepeating(5);
	}
	~Watch() { timer->Stop(); }
	void Stop() { timer->Stop(); }
	void Check() {
		Stop();
		if (failure)
			std::rethrow_exception(failure);
	}
};
GuiWindow *FindWindow(std::wstring_view title) {
	for (auto *candidate : GetApplication()->GetWindows())
		if (candidate->GetOpening() && std::wstring_view(candidate->GetText().Buffer(), static_cast<std::size_t>(candidate->GetText().Length())) == title)
			return candidate;
	return nullptr;
}
template <class T>
T *FindControl(GuiControl *root, std::wstring_view text = {}) {
	if (auto *match = dynamic_cast<T *>(root); match && (text.empty() || std::wstring_view(match->GetText().Buffer(), static_cast<std::size_t>(match->GetText().Length())) == text))
		return match;
	for (vl::vint i = 0; i < root->GetChildrenCount(); ++i)
		if (auto *found = FindControl<T>(root->GetChild(i), text))
			return found;
	return nullptr;
}
void CancelWindow(GuiWindow *window) {
	if (window && window->GetOpening()) {
		auto *cancel = FindControl<GuiButton>(window, L"Cancel");
		if (!cancel)
			cancel = FindControl<GuiButton>(window, L"Close");
		if (cancel && cancel->GetEnabled())
			Click(cancel);
		else
			window->Close();
	}
}
struct MarkedError final : std::runtime_error {
	int marker;
	explicit MarkedError(int marker) : std::runtime_error("marked worker failure"), marker(marker) {}
};
class NoClipboard final : public RowClipboard {
	public:
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Font check accessed clipboard"); }
	void Write(aegisub::subtitle_clipboard::Data const&) override { throw std::runtime_error("Font check changed clipboard"); }
};
class NoDialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { throw std::runtime_error("Unexpected file dialog"); }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-file dialog"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Font check attempted save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Font check attempted copy destination"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected font check prompt"); }
};
class TooltipTestWindow final : public GuiWindow {
	public:
	TooltipTestWindow() : GuiWindow(theme::ThemeName::Window) {}
	void MoveTooltip(GuiControl *control, Point location) { MoveIntoTooltipControl(control, location); }
	[[nodiscard]] vl::Ptr<INativeDelay> OpenDelay() const { return tooltipOpenDelay; }
	[[nodiscard]] vl::Ptr<INativeDelay> CloseDelay() const { return tooltipCloseDelay; }
};

class ProgressSmoke {
	std::ofstream report{"progress-result.txt"};
	std::thread::id ui_thread = std::this_thread::get_id();
	std::vector<std::string> errors;
	MainQueue queue{[this](auto const& error) { errors.push_back(Describe(error)); }};
	std::shared_ptr<UiTimerHost> timers = CreateUiTimerHost([this](auto const& error) { errors.push_back(Describe(error)); });
	AppRuntime runtime;
	std::unique_ptr<GuiWindow> owner;
	agi::ui::UiActivationScope activation;
	std::atomic<bool> observe_posts = false;
	std::atomic<int> accepted_posts = 0;
	bool completed = false;
	std::string failure;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Restored(ProgressDialog const& dialog) { Require(owner->GetEnabled() && !dialog.GetWindow()->GetOpening(), "Run returned before modal owner restoration"); }
	void Layout(ProgressDialog& dialog, char const *artifact) {
		auto *window = dialog.GetWindow();
		Size smaller_log;
		for (auto size : std::array{Size(640, 460), Size(800, 600)}) {
			window->SetClientSize(size);
			window->ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			auto client = window->GetContainerComposition()->GetGlobalBounds();
			std::vector<Rect> seen;
			for (auto *control : std::array<GuiControl *, 6>{dialog.GetTitleLabel(), dialog.GetMessageLabel(), dialog.GetProgress(), dialog.GetProgressLabel(), dialog.GetLogEditor(), dialog.GetCancelButton()}) {
				if (!control->GetVisible())
					continue;
				auto box = control->GetBoundsComposition()->GetGlobalBounds();
				Require(box.Width() > 0 && box.Height() > 0 && box.x1 >= client.x1 && box.y1 >= client.y1 && box.x2 <= client.x2 && box.y2 <= client.y2, "Progress native control clipped outside declared client size");
				for (auto const& old : seen)
					Require(std::max(box.x1, old.x1) >= std::min(box.x2, old.x2) || std::max(box.y1, old.y1) >= std::min(box.y2, old.y2), "Progress native controls overlap");
				seen.push_back(box);
			}
			auto log_size = dialog.GetLogEditor()->GetBoundsComposition()->GetGlobalBounds().GetSize();
			if (size == Size(640, 460))
				smaller_log = log_size;
			else
				Require(log_size.x > smaller_log.x && log_size.y > smaller_log.y, "Progress log did not expand with the resized client area");
		}
		window->SetClientSize(Size(640, 460));
		window->ForceCalculateSizeImmediately();
		smoke::CaptureWindow(*window, artifact);
	}
	void TooltipLifetime();
	void WorkerState();
	void RetainedLogs();
	void CancelAndClose();
	void Errors();
	void Factory();
	void ReentrantAndLifetime();
	void FontConsumer();
	void Shutdown();

	public:
	~ProgressSmoke() {
		activation.Deactivate();
		queue.Flush();
		owner.reset();
		runtime.Shutdown();
		queue.Close();
	}
	void Run();
};
void ProgressSmoke::TooltipLifetime() {
	auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
	Require(service != nullptr, "Tooltip regression requires the native framework scheduler");
	auto shown = [](GuiControl *owner) -> GuiTooltip * {
		for (auto *candidate : GetApplication()->GetWindows()) {
			auto *popup = dynamic_cast<GuiTooltip *>(candidate);
			if (popup && popup->GetTemporaryContentControl() == owner->GetTooltipControl()) {
				Require(popup->GetNativeWindow() && popup->GetOpening() && popup->GetNativeWindow()->GetParent() == owner->GetRelatedControlHost()->GetNativeWindow(),
						"Tooltip logical content was not displayed in a live popup owned by the current host");
				return popup;
			}
		}
		throw std::runtime_error("Displayed tooltip had no registered native popup");
	};
	for (int scenario = 0; scenario < 5; ++scenario) {
		auto host = std::make_unique<TooltipTestWindow>();
		host->SetClientSize(Size(320, 180));
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(L"Tooltip lifetime");
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 12), Size(180, 32)));
		auto *tooltip = new GuiLabel(theme::ThemeName::Label);
		tooltip->SetText(L"Retained tooltip text");
		button->SetTooltipControl(tooltip);
		host->AddChild(button);
		host->ShowDeactivated();
		host->ForceCalculateSizeImmediately();
		auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
		host->MoveTooltip(button, Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2));
		auto open = host->OpenDelay();
		Require(open && open->GetStatus() == INativeDelay::Pending && open->Delay(0), "Real tooltip entry did not arm a controllable pending open");
		if (scenario == 0) {
			// ExecuteAsyncTasks snapshots due delays before ordinary tasks. Delete
			// the host from such a task, then let that same snapshot drain.
			GetApplication()->InvokeInMainThread(host.get(), [&] { host.reset(); });
			service->ExecuteAsyncTasks();
			Require(!host && open->GetStatus() == INativeDelay::Canceled && GetApplication()->GetTooltipOwner() == nullptr,
					"Destroying the tooltip host did not cancel its already-due open callback");
			continue;
		}
		service->ExecuteAsyncTasks();
		Require(open->GetStatus() == INativeDelay::Executed && GetApplication()->GetTooltipOwner() == button,
				"Tooltip lifetime regression did not actually display the control tooltip");
		shown(button);
		auto close = host->CloseDelay();
		Require(close && close->GetStatus() == INativeDelay::Pending, "Displayed tooltip did not arm its lifetime close");
		if (scenario == 2) {
			host->MoveTooltip(nullptr, Point(-1, -1));
			auto leave_close = host->CloseDelay();
			Require(close->GetStatus() == INativeDelay::Canceled && leave_close && leave_close != close && leave_close->GetStatus() == INativeDelay::Pending,
					"Leaving a tooltip did not retain a cancellable replacement close timer");
			close = leave_close;
		}
		if (scenario == 4) {
			auto content_alive = tooltip->GetDisposedFlag();
			TooltipTestWindow replacement;
			replacement.SetClientSize(Size(320, 180));
			auto *other = new GuiButton(theme::ThemeName::Button);
			other->SetText(L"Other tooltip owner");
			other->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 12), Size(180, 32)));
			auto *other_tooltip = new GuiLabel(theme::ThemeName::Label);
			other_tooltip->SetText(L"Other tooltip");
			other->SetTooltipControl(other_tooltip);
			replacement.AddChild(other);
			replacement.ShowDeactivated();
			replacement.ForceCalculateSizeImmediately();
			Require(other->DisplayTooltip(Point(10, 10)) && GetApplication()->GetTooltipOwner() == other,
					"Cross-window tooltip replacement did not change the actual shared owner");
			shown(other);
			Require(!content_alive->IsDisposed() && button->GetTooltipControl() == tooltip && tooltip->GetParent() == nullptr,
					"Replacing the shared popup destroyed content still owned by another live control");
			Require(close->Delay(0), "Cross-window replacement lost the old pending closer");
			service->ExecuteAsyncTasks();
			Require(close->GetStatus() == INativeDelay::Executed && GetApplication()->GetTooltipOwner() == other,
					"The previous control's closer dismissed the replacement tooltip");
			continue;
		}
		if (scenario == 3) {
			// A child can be removed while its host stays alive. The delayed
			// closer must not dereference that independently disposed control.
			button->GetBoundsComposition()->GetParent()->RemoveChild(button->GetBoundsComposition());
			delete button;
			Require(GetApplication()->GetTooltipOwner() == nullptr, "The shared tooltip retained a deleted control/content pointer");
			Require(close->Delay(0), "Deleted-child check did not retain the pending lifetime callback");
			service->ExecuteAsyncTasks();
			Require(close->GetStatus() == INativeDelay::Executed && host->GetNativeWindow() != nullptr,
					"A retired child callback damaged its still-live native host");
		}
		else {
			host.reset();
			Require(close->GetStatus() == INativeDelay::Canceled && GetApplication()->GetTooltipOwner() == nullptr,
					"Host destruction retained its tooltip close timer or shared owner");
			service->ExecuteAsyncTasks();
		}
	}
	// Reconstruct a native host at exactly the same C++ address: allocator
	// coincidence must not decide whether the cached tooltip is recreated.
	std::optional<TooltipTestWindow> recycled;
	GuiWindow *address = nullptr;
	vl::Ptr<GuiDisposedFlag> previous_popup;
	for (int generation = 0; generation < 3; ++generation) {
		recycled.emplace();
		recycled->SetClientSize(Size(320, 180));
		if (address)
			Require(&*recycled == address, "Tooltip address-reuse fixture changed storage");
		address = &*recycled;
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 12), Size(180, 32)));
		auto *tooltip = new GuiLabel(theme::ThemeName::Label);
		tooltip->SetText(L"Reconstructed owner tooltip");
		button->SetTooltipControl(tooltip);
		recycled->AddChild(button);
		recycled->ShowDeactivated();
		recycled->ForceCalculateSizeImmediately();
		Require(button->DisplayTooltip(Point(10, 10)), "Reconstructed owner refused its tooltip");
		auto *popup = shown(button);
		if (previous_popup) {
			if (generation == 1)
				Require(!previous_popup->IsDisposed() && popup->GetDisposedFlag() == previous_popup,
						"Same-address owner replacement needlessly retired its still-live native tooltip");
			else
				Require(previous_popup->IsDisposed(), "Reused owner address retained the genuinely retired native tooltip host");
		}
		previous_popup = popup->GetDisposedFlag();
		if (generation == 1) {
			// Ordinary WindowsForm destruction reparents owned popup HWNDs.
			// Explicitly retire this one to exercise the distinct dead-native
			// cache branch rather than relying on incidental Win32 ownership.
			auto handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
			GetCurrentController()->WindowService()->DestroyNativeWindow(popup->GetNativeWindow());
			Require(!IsWindow(handle) && popup->GetNativeWindow() == nullptr && !previous_popup->IsDisposed(),
					"Native tooltip retirement did not leave a live cached object without an HWND");
		}
		recycled.reset();
		Require(!previous_popup->IsDisposed() && GetApplication()->GetTooltipOwner() == nullptr,
				"Owner destruction retained its borrowed tooltip content or unexpectedly deleted the cached object");
		if (generation == 1)
			Require(popup->GetNativeWindow() == nullptr, "Owner destruction recreated a retired native tooltip");
		else
			Require(popup->GetNativeWindow() && popup->GetNativeWindow()->GetParent() == nullptr,
					"Surviving tooltip kept a dangling native owner instead of being reparented");
	}
	Pass("ProgressTooltipDelaysRespectHostAndIndependentControlLifetimes");
}

void ProgressSmoke::WorkerState() {
	ProgressDialog dialog(*owner, activation.GetLifetime(), "Initial progress", "Initial message");
	std::array<Gate, 5> gates;
	std::atomic<int> stage = 0;
	std::atomic<bool> finished = false;
	int seen = 0;
	bool callback_ui = false;
	auto release = [&] {for(auto& gate:gates)gate.Release();CancelWindow(dialog.GetWindow()); };
	auto cleanup = agi::make_scope_exit([&] { release(); });
	Watch watch(timers, [&] {
  if(stage.load()!=seen+1)return;
  if(Text(dialog.GetMessageLabel()->GetText())!="stage-"+std::to_string(seen+1))return;
  Require(std::this_thread::get_id()==ui_thread&&agi::dispatch::IsMainThread(),"Progress observer ran off UI thread");
  Require(dialog.GetWindow()->GetOpening()&&!owner->GetEnabled(),"Worker lacks actual modal progress owner");
  Require(dialog.GetTitleLabel()->GetText()==L"Indexing 字幕 🌏"&&dialog.GetWindow()->GetText()==L"Indexing 字幕 🌏","Worker title did not update native title and label");
  if (seen == 0) {
	  Require(!dialog.GetProgress()->GetVisible() && dialog.GetProgressLabel()->GetVisible(), "SetIndeterminate did not show native Working state");
	  Layout(dialog, "progress-indeterminate.bmp");
  }
  else if (seen == 1) {
	  Require(dialog.GetProgress()->GetVisible() && !dialog.GetProgressLabel()->GetVisible() && dialog.GetProgress()->GetPosition() == 375, "3/8 did not reach determinate native progress");
	  Layout(dialog, "progress-determinate.bmp");
  }
  else if(seen==2)Require(!dialog.GetProgress()->GetVisible(),"Nonpositive progress total did not become indeterminate");
  else Require(dialog.GetProgress()->GetVisible()&&dialog.GetProgress()->GetPosition()==(seen==3?0:1000),"Out-of-range progress did not clamp to native bounds");
  gates[static_cast<std::size_t>(seen++)].Release(); }, release);
	dialog.Run([&](agi::ProgressSink *sink) {
		Require(std::this_thread::get_id() != ui_thread && !agi::dispatch::IsMainThread(), "Progress task executed on UI thread");
		int reply = agi::ui::MainInvoke([&] {callback_ui=std::this_thread::get_id()==ui_thread;return 47; });
		Require(reply == 47, "Worker MainInvoke lost its reply");
		sink->SetTitle("Indexing 字幕 🌏");
		for (int i = 0; i < 5; ++i) {
			if (i == 0)
				sink->SetIndeterminate();
			else if (i == 1)
				sink->SetProgress(3, 8);
			else if (i == 2)
				sink->SetProgress(1, 0);
			else if (i == 3)
				sink->SetProgress(-2, 8);
			else
				sink->SetProgress(9, 8);
			sink->SetMessage("stage-" + std::to_string(i + 1));
			stage = i + 1;
			gates[static_cast<std::size_t>(i)].Wait();
		}
		finished = true;
	});
	watch.Check();
	cleanup.release();
	Require(finished && seen == 5 && callback_ui, "Run did not finish worker/UI progress handshake");
	Restored(dialog);
	Pass("ProgressRunsWorkerAndDisplaysNativeStateThroughRuntime");
}
void ProgressSmoke::RetainedLogs() {
	ProgressDialog dialog(*owner, activation.GetLifetime(), "Logged task", "Read output");
	std::atomic<bool> finished = false;
	bool returned = false;
	int acknowledgement_count = 0;
	int completed_observations = 0;
	std::ofstream diagnostic("progress-retained-diagnostic.txt");
	auto record = [&](char const *stage) {
		diagnostic << stage << " acknowledgements=" << acknowledgement_count << " observations=" << completed_observations << " returned=" << returned << " owner_enabled=" << owner->GetEnabled() << " opening=" << dialog.GetWindow()->GetOpening() << '\n'
				   << std::flush;
	};
	Watch watch(timers, [&] {
		if (acknowledgement_count || !finished || dialog.GetCancelButton()->GetText() != L"Close")
			return;
		record("before-check");
		Require(!returned && !owner->GetEnabled() && dialog.GetWindow()->GetOpening(), "Logged task returned before acknowledgement");
		Require(Text(dialog.GetLogEditor()->GetText()) == "first 字幕\r\nsecond 🌏\r\n" || Text(dialog.GetLogEditor()->GetText()) == "first 字幕\nsecond 🌏\n", "Native log lost ordering, Unicode or final updates");
		Require(dialog.GetLogEditor()->GetEditMode() == GuiDocumentEditMode::Selectable, "Progress output is editable");
		if (completed_observations == 0)
			Layout(dialog, "progress-completed-log.bmp");
		// Observe retained completion on two distinct timer ticks before Close.
		// After our acknowledgement, owner restoration is expected, not a failure.
		if (++completed_observations < 2)
			return;
		++acknowledgement_count;
		record("before-click");
		NativeClick(*dialog.GetWindow(), dialog.GetCancelButton(), "progress-native-close-layout.txt");
		record("after-click"); }, [&] { CancelWindow(dialog.GetWindow()); });
	dialog.Run([&](agi::ProgressSink *sink) {sink->Log("first 字幕\n");sink->Log("second 🌏\n");finished=true; });
	returned = true;
	record("run-returned");
	watch.Check();
	Require(completed_observations == 2 && acknowledgement_count == 1, "Logged task did not retain completion until exactly one Close acknowledgement");
	Restored(dialog);
	std::atomic<bool> second = false;
	dialog.Run([&](agi::ProgressSink *sink) {Require(!sink->IsCancelled(),"Reused runner retained cancellation");sink->SetProgress(1,1);second=true; });
	Require(second && dialog.GetLogEditor()->GetText() == L"", "Reused runner retained logs or failed automatic close");
	Restored(dialog);
	Pass("ProgressRetainsCompletedLogsUntilAcknowledgedAndResetsReuse");
}
void ProgressSmoke::CancelAndClose() {
	for (bool window_close : {false, true}) {
		ProgressDialog dialog(*owner, activation.GetLifetime(), "Cancellable task", "Waiting");
		Gate entered, exit;
		std::atomic<int> stage = 0;
		std::atomic<bool> finished = false;
		bool requested = false, held = false;
		auto release = [&] {entered.Release();exit.Release();CancelWindow(dialog.GetWindow()); };
		auto cleanup = agi::make_scope_exit([&] { release(); });
		Watch watch(timers, [&] {
   if(stage==1&&!requested){requested=true;if(window_close)dialog.GetWindow()->Close();else NativeClick(*dialog.GetWindow(),dialog.GetCancelButton(),"progress-native-cancel-layout.txt");entered.Release();}
   if(stage==2&&!held){Require(dialog.GetWindow()->GetOpening()&&!owner->GetEnabled()&&!finished,"Cancel/close destroyed active worker UI");Require(!dialog.GetCancelButton()->GetEnabled()&&dialog.GetCancelButton()->GetText()==L"Cancelling...","Cancellation did not disable repeated requests");GuiRequestEventArgs request(dialog.GetWindow()->GetBoundsComposition());dialog.GetWindow()->WindowClosing.Execute(request);Require(request.cancel,"Second native close did not protect running worker");held=true;exit.Release();} }, release);
		bool cancelled = false;
		try {
			dialog.Run([&](agi::ProgressSink *sink) {stage=1;entered.Wait();auto deadline=Clock::now()+std::chrono::seconds(5);while(!sink->IsCancelled()&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));Require(sink->IsCancelled(),"UI cancellation did not reach worker sink");stage=2;exit.Wait();finished=true; });
		}
		catch (agi::UserCancelException const&) {
			cancelled = true;
		}
		watch.Check();
		cleanup.release();
		Require(cancelled && requested && held && finished, "Cancel did not wait for cooperative normal-return worker then throw UserCancelException");
		Restored(dialog);
	}
	Pass("ProgressCancelAndWindowCloseWaitForWorkerExit");
}
void ProgressSmoke::Errors() {
	ProgressDialog dialog(*owner, activation.GetLifetime(), "Worker error", "Preserve identity");
	int acknowledgement_count = 0;
	Watch watch(timers, [&] {if(acknowledgement_count||dialog.GetCancelButton()->GetText()!=L"Close")return;Require(Text(dialog.GetLogEditor()->GetText()).find("before marked error")!=std::string::npos,"Worker error lost pending diagnostic log");++acknowledgement_count;Click(dialog.GetCancelButton()); }, [&] { CancelWindow(dialog.GetWindow()); });
	bool marked = false;
	try {
		dialog.Run([](agi::ProgressSink *sink) {sink->Log("before marked error\n");throw MarkedError(73); });
	}
	catch (MarkedError const& error) {
		marked = error.marker == 73 && std::string(error.what()) == "marked worker failure";
	}
	watch.Check();
	Require(marked && acknowledgement_count == 1, "Worker error type/payload was swallowed or not acknowledged exactly once");
	Restored(dialog);
	bool agi_error = false;
	try {
		dialog.Run([](agi::ProgressSink *) { throw agi::InvalidInputException("specific worker input failure"); });
	}
	catch (agi::InvalidInputException const& error) {
		agi_error = error.GetMessage() == "specific worker input failure";
	}
	Require(agi_error, "agi worker error identity was not preserved");
	bool self_cancel = false;
	try {
		dialog.Run([](agi::ProgressSink *) { throw agi::UserCancelException("worker chose cancellation"); });
	}
	catch (agi::UserCancelException const&) {
		self_cancel = true;
	}
	Require(self_cancel, "Worker UserCancelException became success or real error");
	Gate exit;
	std::atomic<bool> ready = false;
	auto cleanup = agi::make_scope_exit([&] { exit.Release(); });
	Watch race(timers, [&] {if(ready){Click(dialog.GetCancelButton());exit.Release();ready=false;} }, [&] {exit.Release();CancelWindow(dialog.GetWindow()); });
	bool error_won = false;
	try {
		dialog.Run([&](agi::ProgressSink *sink) {ready=true;exit.Wait();Require(sink->IsCancelled(),"Error/cancel race never requested cancellation");throw MarkedError(91); });
	}
	catch (MarkedError const& error) {
		error_won = error.marker == 91;
	}
	race.Check();
	Require(error_won, "User cancellation hid the real worker error");
	Restored(dialog);
	Pass("ProgressPreservesWorkerErrorsAndErrorWinsCancellation");
}
void ProgressSmoke::Factory() {
	auto factory = CreateBackgroundRunnerFactory(*owner, activation.GetLifetime());
	auto runner = factory->Create("Factory worker caller", "Synchronous contract");
	factory.reset();
	Gate exit;
	std::atomic<bool> ready = false, returned = false;
	std::exception_ptr error;
	std::thread::id caller_id, worker_id;
	bool observed = false, recursive = false;
	int watch_ticks = 0, open_ticks = 0;
	bool worker_ui_callback = false;
	auto diagnostic_start = Clock::now();
	long long first_tick_ms = -1;
	Watch watch(timers, [&] {++watch_ticks;if(first_tick_ms<0)first_tick_ms=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-diagnostic_start).count();auto* dialog=FindWindow(L"Factory worker caller");if(dialog)++open_ticks;if(!ready||!dialog||observed)return;Require(!owner->GetEnabled()&&!returned,"Factory Run returned before its modal worker completed");bool nested=false;try{runner->Run([&](agi::ProgressSink*){nested=true;});}catch(std::logic_error const&){recursive=true;}Require(recursive&&!nested,"Same factory runner permitted recursive work");observed=true;exit.Release(); }, [&] {exit.Release();CancelWindow(FindWindow(L"Factory worker caller")); });
	std::thread caller([&] {caller_id=std::this_thread::get_id();try{runner->Run([&](agi::ProgressSink* sink){worker_id=std::this_thread::get_id();Require(agi::ui::MainInvoke([&]{worker_ui_callback=true;return std::this_thread::get_id()==ui_thread;}),"Factory worker MainInvoke did not reach installed UI queue");sink->SetProgress(1,2);ready=true;exit.Wait();});}catch(...){error=std::current_exception();}returned=true; });
	auto join = agi::make_scope_exit([&] {exit.Release();if(caller.joinable())caller.join(); });
	while (!returned)
		Require(GetApplication()->RunOneCycle(), "Factory caller encountered unexpected application shutdown");
	caller.join();
	{
		std::ofstream diagnostic("progress-factory-diagnostic.txt");
		diagnostic << "watch_ticks=" << watch_ticks << "\nopen_ticks=" << open_ticks << "\nfirst_tick_ms=" << first_tick_ms << "\nworker_ready=" << ready.load() << "\nworker_ui_callback=" << worker_ui_callback << "\nobserved=" << observed << "\nrecursive_rejected=" << recursive << "\nreturned=" << returned.load() << '\n';
		for (auto *candidate : GetApplication()->GetWindows())
			diagnostic << "window=" << Text(candidate->GetText()) << " opening=" << candidate->GetOpening() << '\n';
	}
	watch.Check();
	if (error)
		std::rethrow_exception(error);
	Require(observed && recursive && worker_id != ui_thread && worker_id != caller_id && owner->GetEnabled(), "Factory did not marshal caller and run/join a distinct worker");
	auto disabled = CreateBackgroundRunnerFactory(*owner, activation.GetLifetime())->Create("Disabled owner", "Must not run");
	owner->SetEnabled(false);
	bool ran = false, cancelled = false;
	try {
		disabled->Run([&](agi::ProgressSink *) { ran = true; });
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	owner->SetEnabled(true);
	Require(cancelled && !ran, "Disabled owner fell back to inline task execution");
	auto dead_owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	agi::ui::UiActivationScope dead_activation;
	auto dead_factory = CreateBackgroundRunnerFactory(*dead_owner, dead_activation.GetLifetime());
	auto dead_runner = dead_factory->Create("Expired owner", "Must not run");
	dead_activation.Deactivate();
	dead_owner.reset();
	dead_factory.reset();
	cancelled = false;
	try {
		dead_runner->Run([&](agi::ProgressSink *) { ran = true; });
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	Require(cancelled && !ran, "Expired owner task dereferenced destroyed window or ran inline");
	std::thread dead_caller([&] {try{dead_runner->Run([&](agi::ProgressSink*){ran=true;});cancelled=false;}catch(agi::UserCancelException const&){cancelled=true;} });
	dead_caller.join();
	Require(cancelled && !ran, "Expired worker caller dispatched to a destroyed owner");
	Pass("ProgressFactoryMarshalsWorkerCallersAndRejectsUnavailableOwners");
}
void ProgressSmoke::ReentrantAndLifetime() {
	auto dialog = std::make_unique<ProgressDialog>(*owner, activation.GetLifetime(), "Lifetime task", "Read-only progress");
	Gate exit;
	std::atomic<bool> ready = false;
	bool rejected = false, finalized = false;
	auto finalizer = std::shared_ptr<int>(new int(7), [&](int *value) {delete value;agi::ui::MainInvoke([&]{Require(std::this_thread::get_id()==ui_thread,"Captured resource finalized off UI thread");finalized=true;}); });
	auto release = [&] {exit.Release();CancelWindow(dialog->GetWindow()); };
	auto cleanup = agi::make_scope_exit([&] { release(); });
	Watch watch(timers, [&] {if(ready&&!rejected){bool nested=false;try{dialog->Run([&](agi::ProgressSink*){nested=true;});}catch(std::logic_error const&){rejected=true;}Require(rejected&&!nested,"ProgressDialog accepted recursive Run while active");exit.Release();} }, release);
	auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
	dialog->Run([&, resource = std::move(finalizer)](agi::ProgressSink *sink) {Require(*resource==7,"Worker lost captured state");sink->SetMessage("Queued before destruction");ready=true;exit.Wait(); });
	watch.Check();
	cleanup.release();
	Require(rejected && finalized && owner->GetEnabled(), "Run returned before captured worker resources finished UI finalization");
	dialog.reset();
	queue.Flush();
	auto *native = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
	Require(native != nullptr, "No native async service for lifetime drain");
	native->ExecuteAsyncTasks();
	Require(!IsWindow(handle) && errors.empty(), "Destroyed progress dialog retained native window or late failing callback");
	agi::ui::UiActivationScope local;
	ProgressDialog expiring(*owner, local.GetLifetime(), "Expiring lifetime", "Wait for cancellation");
	std::atomic<bool> entered = false, saw_cancel = false;
	bool expired = false;
	Watch expiration(timers, [&] {if(entered&&!expired){expired=true;local.Deactivate();} }, [&] { local.Deactivate(); });
	bool cancelled = false;
	try {
		expiring.Run([&](agi::ProgressSink *sink) {entered=true;auto deadline=Clock::now()+std::chrono::seconds(5);while(!sink->IsCancelled()&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));saw_cancel=sink->IsCancelled();Require(saw_cancel,"Owner expiration did not reach cooperative worker"); });
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	expiration.Check();
	Require(expired && saw_cancel && cancelled, "Expired active owner did not join and cancel");
	Restored(expiring);
	agi::ui::UiActivationScope completed_lifetime;
	ProgressDialog retained(*owner, completed_lifetime.GetLifetime(), "Completed lifetime", "Await acknowledgement");
	bool completed_expired = false;
	Watch completed_watch(timers, [&] {
  if(completed_expired||retained.GetCancelButton()->GetText()!=L"Close")return;
  Require(retained.GetWindow()->GetOpening()&&!owner->GetEnabled()&&retained.GetLogEditor()->GetText()==L"retained completion","Stopped-timer lifetime fixture did not retain completed logs");
  completed_expired=true;completed_lifetime.Deactivate(); }, [&] { CancelWindow(retained.GetWindow()); });
	cancelled = false;
	try {
		retained.Run([](agi::ProgressSink *sink) { sink->Log("retained completion"); });
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	completed_watch.Check();
	Require(completed_expired && cancelled, "Completed-log owner expiry was ignored after progress timer stopped");
	Restored(retained);
	Pass("ProgressRejectsReentrancyAndDrainsLifetimeCallbacks");
}
void ProgressSmoke::FontConsumer() {
	AssFile seed;
	seed.LoadDefault();
	seed.SetScriptInfo("Title", "Read-only font consumer");
	auto *default_style = seed.GetStyle("Default");
	Require(default_style != nullptr, "Font fixture lacks named Default style");
	default_style->font = "AegisubGacMissingFont_71A9D053";
	default_style->UpdateData();
	seed.Events.front().Text = "Font check 字幕 🌏";
	WriteAssFileForCore(&seed, "progress-font.ass", agi::vfr::Framerate(), "UTF-8", {});
	SubtitleDocument document;
	document.Load("progress-font.ass");
	Require(Bytes("progress-font.ass").find("Style: Default,AegisubGacMissingFont_71A9D053,") != std::string::npos, "Serialized font fixture retained a stale font cache");
	auto const& styles = document.ReadOnlyFile()->Styles;
	auto effective_style = std::ranges::find_if(styles, [&](AssStyle const& style) { return style.name == document.ActiveLine()->Style.get(); });
	Require(document.ActiveLine()->Style.get() == "Default" && effective_style != styles.end() && effective_style->font == "AegisubGacMissingFont_71A9D053", "Loaded dialogue does not actually use the intended missing-font fixture");
	SubtitleLoader loader;
	auto dialogs = std::make_shared<NoDialogs>();
	auto clipboard = std::make_shared<NoClipboard>();
	auto editor = std::make_unique<EditorWindow>(*owner, document, loader, dialogs, dialogs, [&](auto const& error) { errors.push_back(Describe(error)); }, nullptr, clipboard);
	auto source = Bytes("progress-font.ass");
	auto original_text = document.ActiveText();
	auto id = document.ActiveLine()->Id;
	auto revision = document.Revision();
	auto selected = document.SelectedRows();
	auto path = document.Path();
	editor->GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 5));
	auto begin = editor->GetTextEditor()->GetCaretBegin(), end = editor->GetTextEditor()->GetCaretEnd();
	bool observed = false;
	int acknowledgement_count = 0;
	Watch watch(timers, [&] {
	  if(acknowledgement_count)return;
  auto* dialog=FindWindow(L"Check fonts");if(!dialog)return;observed=true;Require(!owner->GetEnabled(),"Installed font runner did not own native modality");
  auto* log=FindControl<GuiMultilineTextBox>(dialog);auto* close=FindControl<GuiButton>(dialog,L"Close");if(!close)return;Require(log&&close->GetEnabled(),"Completed font check lacks readable report/Close");auto text=Text(log->GetText());std::ofstream("progress-font-report.txt",std::ios::binary)<<text;
  Require(text.find("Font provider: ")!=std::string::npos&&text.find("Parsing file.")!=std::string::npos&&text.find("Searching for font files.")!=std::string::npos&&text.find("Search complete.")!=std::string::npos&&text.find("AegisubGacMissingFont_71A9D053")!=std::string::npos,"Real font collector did not retain its ordered result report");
  Require(text.find("Parsing file.")<text.find("Searching for font files.")&&text.find("Searching for font files.")<text.find("Search complete."),"Font collector report lost event order");
  Require(text.find("Missing font: 'AegisubGacMissingFont_71A9D053'")!=std::string::npos&&text.find("Fonts missing: 1")!=std::string::npos&&text.find("All fonts found.")==std::string::npos,"Font collector misclassified the independently verified missing-font fixture");
  Require(FindControl<GuiLabel>(dialog,L"Font check complete.")!=nullptr&&log->GetEditMode()==GuiDocumentEditMode::Selectable,"Font check did not reach read-only completion UI");
  Require(document.Revision()==revision&&!document.IsModified()&&!document.CanUndo()&&document.ActiveText()==original_text,"Background font consumer mutated live document while report open");++acknowledgement_count;Click(close); }, [&] { CancelWindow(FindWindow(L"Check fonts")); }, std::chrono::seconds(30));
	auto *tools = editor->GetRowsMenuButton();
	Require(tools->GetText() == L"Tools", "Generic font check remains mislabeled as row editing");
	tools->SetSubMenuOpening(true);
	auto *menu = tools->GetToolstripSubMenu();
	menu->ForceCalculateSizeImmediately();
	auto& items = menu->GetToolstripItems();
	Require(items.Count() == 10 && items[9] == editor->GetButton(EditorAction::CheckFonts) && editor->GetButton(EditorAction::CheckFonts)->GetText() == L"Check fonts...", "Production Tools menu did not install CheckFonts as tenth command");
	Click(editor->GetButton(EditorAction::CheckFonts));
	watch.Check();
	tools->SetSubMenuOpening(false);
	if (auto *window = menu->GetNativeWindow()) {
		auto handle = windows::GetWindowsForm(window)->GetWindowHandle();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
	}
	Require(observed && acknowledgement_count == 1 && owner->GetEnabled() && errors.empty() && Bytes("progress-font.ass") == source && document.Path() == path && document.Revision() == revision && document.ActiveLine()->Id == id && document.ActiveText() == original_text && document.SelectedRows() == selected && !document.IsModified() && !document.CanUndo() && editor->GetTextEditor()->GetCaretBegin() == begin && editor->GetTextEditor()->GetCaretEnd() == end, "Installed read-only font action changed file/document/history/selection/caret or acknowledgement count");
	editor->GetTextEditor()->SetText(L"Committed font body");
	Require(editor->GetButton(EditorAction::CheckFonts)->GetEnabled() && !editor->HasDraft() && document.ActiveText() == "Committed font body" && document.CanUndo() && document.Revision() == revision + 1, "Live body did not enable the read-only font action without Apply");
	editor->Undo();
	revision = document.Revision();
	Require(!editor->HasDraft() && document.ActiveText() == original_text, "Timing-only font guard did not start from committed text");
	editor->GetStartEditor()->SetText(L"Invalid font-check timing");
	Require(editor->HasDraft() && !editor->GetButton(EditorAction::CheckFonts)->GetEnabled() && !editor->CheckFonts() && document.Revision() == revision && document.ActiveText() == original_text && FindWindow(L"Check fonts") == nullptr, "Font action ignored independent timing-only draft");
	editor->DiscardDraft();
	bool load_completed = false, load_cancelled = false;
	loader.Start("progress-font.ass", [&](SubtitleLoadResult const& result) {load_completed=true;load_cancelled=result.cancelled; });
	Require(loader.IsLoading() && !editor->CheckFonts() && document.Revision() == revision && !load_completed && FindWindow(L"Check fonts") == nullptr, "Font action ran during pending subtitle load");
	loader.CancelAndWait();
	queue.Flush();
	Require(load_completed && load_cancelled && !loader.IsLoading() && document.Revision() == revision && !document.IsModified() && !document.CanUndo() && Bytes("progress-font.ass") == source, "Cancelled guard load changed font-check document/history/file");
	owner->SetEnabled(false);
	Require(!editor->CheckFonts() && document.Revision() == revision, "Font action ignored disabled owner");
	owner->SetEnabled(true);
	editor.reset();
	queue.Flush();
	Pass("ProgressDefaultEditorFactoryRunsReadOnlyFontConsumer");
}
void ProgressSmoke::Shutdown() {
	ProgressDialog dialog(*owner, activation.GetLifetime(), "Shutdown task", "Drain accepted callbacks");
	Gate enter;
	std::atomic<bool> ready = false, worker_done = false;
	bool callback_done = false, quit_posted = false;
	observe_posts = true;
	auto cleanup = agi::make_scope_exit([&] {observe_posts=false;enter.Release(); });
	Watch *active_watch = nullptr;
	Watch watch(timers, [&] {if(!ready||quit_posted)return;auto before=accepted_posts.load();enter.Release();auto deadline=Clock::now()+std::chrono::seconds(5);while(accepted_posts==before&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(1));Require(accepted_posts>before&&!callback_done,"Shutdown fixture did not queue a pending synchronous UI callback");quit_posted=true;active_watch->Stop();PostQuitMessage(0); }, [&] {enter.Release();CancelWindow(dialog.GetWindow()); });
	active_watch = &watch;
	bool cancelled = false;
	try {
		dialog.Run([&](agi::ProgressSink *) {ready=true;enter.Wait();agi::ui::MainInvoke([&]{Require(std::this_thread::get_id()==ui_thread,"Shutdown callback drained on wrong thread");callback_done=true;});worker_done=true; });
	}
	catch (agi::UserCancelException const&) {
		cancelled = true;
	}
	watch.Check();
	Require(quit_posted && cancelled && callback_done && worker_done, "Shutdown returned before accepted MainInvoke/worker completion");
	Restored(dialog);
	MSG quit{};
	Require(PeekMessageW(&quit, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE) != 0, "Progress swallowed outer application quit");
	Pass("ProgressShutdownDrainsAcceptedCallbacksAndRepostsQuit");
}
void ProgressSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create progress report");
	smoke::RequireIsolatedKeyDesktop();
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	auto hooks = queue.Hooks();
	auto post = hooks.invoke_main;
	hooks.invoke_main = [this, post](agi::dispatch::Thunk task) {post(std::move(task));if(observe_posts)++accepted_posts; };
	options.main_queue_hooks = std::move(hooks);
	options.ui_timer_host = timers;
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Progress runtime failed: " + error);
	owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	owner->SetClientSize(Size(960, 700));
	owner->ShowDeactivated();
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {try{TooltipLifetime();WorkerState();RetainedLogs();CancelAndClose();Errors();Factory();ReentrantAndLifetime();FontConsumer();Shutdown();Require(errors.empty(),"Progress runtime reported unexpected callback error");completed=true;}catch(...){failure=Describe(std::current_exception());}driver.Close(); }, 0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Progress smoke event loop ended before completion");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		ProgressSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("progress-result.txt", std::ios::app) << "STATUS failed\n"
															<< Describe(std::current_exception()) << '\n';
	}
}
