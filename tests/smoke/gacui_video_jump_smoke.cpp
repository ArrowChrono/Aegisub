#include "gacui_owned_io.h"
#include "gacui_video_property_prompt.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "video_frame.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/video_jump_dialog.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"
#include "ui_timer.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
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

void Require(bool value, std::string_view message) {
	if (!value)
		throw std::runtime_error(std::string(message));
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
		return "Unexpected Jump dialog failure";
	}
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](agi::dispatch::Thunk task) {
			{ std::scoped_lock lock(mutex); pending.push_back(std::move(task)); }
			changed.notify_all(); }, .is_main_thread = [this] { return std::this_thread::get_id() == owner; }, .flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready)
			task();
		return ready.size();
	}
	template <class Predicate>
	void Until(Predicate done) {
		auto const deadline = Clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Jump media callbacks exceeded their total deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Jump media callbacks did not settle");
		}
	}
};

struct TimerState {
	std::function<void()> callback;
	bool running = false;
};
class ManualTimer final : public UiTimer {
	std::shared_ptr<TimerState> state;

	public:
	explicit ManualTimer(std::shared_ptr<TimerState> state) : state(std::move(state)) {}
	void StartOnce(int) override { state->running = true; }
	void StartRepeating(int) override { state->running = true; }
	void Stop() override { state->running = false; }
	[[nodiscard]] bool IsRunning() const override { return state->running; }
};
class ManualTimers final : public UiTimerHost {
	std::vector<std::weak_ptr<TimerState>> states;

	public:
	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		auto state = std::make_shared<TimerState>(TimerState{.callback = std::move(callback)});
		states.push_back(state);
		return std::make_unique<ManualTimer>(std::move(state));
	}
	void Fire() {
		for (auto const& weak : states)
			if (auto state = weak.lock(); state && state->running)
				state->callback();
	}
};

struct SourceState {
	std::mutex mutex;
	std::vector<std::pair<agi::fs::path, int>> calls;
	std::thread::id ui = std::this_thread::get_id();
};
std::array<unsigned char, 4> Color(int frame) { return {static_cast<unsigned char>(200 - frame * 5), 95, static_cast<unsigned char>(20 + frame * 7), 255}; }
class Frames final : public VideoProvider {
	std::shared_ptr<SourceState> state;
	agi::fs::path path;

	public:
	Frames(std::shared_ptr<SourceState> state, agi::fs::path path) : state(std::move(state)), path(std::move(path)) {}
	void GetFrame(int number, VideoFrame& frame) override {
		Require(std::this_thread::get_id() != state->ui && number >= 0 && number < 12, "Jump decoded on UI thread or outside actual source bounds");
		{
			std::scoped_lock lock(state->mutex);
			state->calls.emplace_back(path, number);
		}
		frame.width = 320;
		frame.height = 180;
		frame.pitch = 320 * 4;
		frame.flipped = false;
		frame.data.resize(frame.pitch * frame.height);
		auto const color = Color(number);
		for (std::size_t at = 0; at < frame.data.size(); at += 4) {
			frame.data[at] = color[2];
			frame.data[at + 1] = color[1];
			frame.data[at + 2] = color[0];
			frame.data[at + 3] = color[3];
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 12; }
	[[nodiscard]] int GetWidth() const override { return 320; }
	[[nodiscard]] int GetHeight() const override { return 180; }
	[[nodiscard]] double GetDAR() const override { return 16.0 / 9.0; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return path == "cfr.video" ? agi::vfr::Framerate(25.0) : agi::vfr::Framerate({0, 41, 83, 150, 191, 260, 400, 441, 490, 550, 610, 700}); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0, 5, 11}; }
	[[nodiscard]] std::string GetColorSpace() const override { return "None"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "JumpControlled"; }
	[[nodiscard]] bool HasAudio() const override { return false; }
};
class Files final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path = "vfr.video";
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open in Jump scenario"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save in Jump scenario"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory chooser in Jump scenario"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected interaction in Jump scenario"); }
};

void DrainClose(GuiWindow& window) {
	auto handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
	MSG message{};
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Owned Jump close exceeded finite message bound");
}
void Click(smoke::OwnedKeyIo& io, GuiControl *control) {
	auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
	Require(bounds.Width() > 0 && bounds.Height() > 0, "Jump native click has empty bounds");
	io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
}

class JumpSmoke {
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Files> files = std::make_shared<Files>();
	std::shared_ptr<SourceState> source = std::make_shared<SourceState>();
	std::shared_ptr<ManualTimers> timers = std::make_shared<ManualTimers>();
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	INativeClipboardService *clipboard = GetCurrentController()->ClipboardService();
	std::vector<std::string> errors;
	std::ofstream report{"video-jump-result.txt"};
	std::ofstream trace{"video-jump-state.tsv"};
	std::ofstream geometry{"video-jump-layout.tsv"};
	std::uint64_t revision = 0;
	std::string initial_text;
	std::string failure;
	bool completed = false;
	auto& Video() { return workspace->Video(); }
	auto& Commands() { return workspace->MediaCommands(); }
	void Invariant() {
		Require(GetCurrentController()->ClipboardService() == clipboard && dynamic_cast<FakeClipboardService *>(clipboard), "Jump window escaped mandatory process-local clipboard substitution");
		Require(document.Revision() == revision && document.ActiveText() == initial_text && !document.IsModified() && !document.CanUndo() && !document.CanRedo(), "Jump changed subtitle document/history authority");
	}
	void Render() {
		auto& host = Video().GetWindow();
		for (int pass = 0; pass < 3; ++pass) {
			host.ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(host);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
	}
	void Frame(int frame) {
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.opening && !state.frame_pending && !state.subtitles_pending && state.displayed_frame == frame; });
		Render();
		auto const image = Video().CaptureFrameRgba(true);
		Require(Video().Snapshot().requested_frame == frame && Video().IsCurrentFrameDrawn() && image.width == 320 && image.height == 180, "Jump did not adopt/draw its actual requested frame");
		auto const expected = Color(frame);
		for (std::size_t channel = 0; channel < 4; ++channel)
			Require(image.rgba.at(channel) == expected[channel], "Jump decoded pixels disagree with independent target-frame oracle");
		Invariant();
	}
	void Open(agi::fs::path path) {
		files->path = std::move(path);
		Require(Commands().Execute("video/open"), "Shared Video Open unavailable in Jump scenario");
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.opening && !state.frame_pending && !state.subtitles_pending; });
		smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); });
		Frame(0);
	}
	VideoJumpDialog& Dialog() {
		auto *dialog = Video().GetJumpDialog();
		Require(dialog && dialog->IsOpen() && !window->GetEnabled() && workspace->Editor().CommandsBlocked(), "Jump did not acquire main-owner modal authority");
		return *dialog;
	}
	void Show(bool menu = false) {
		if (menu) {
			smoke::OwnedKeyIo io(*window);
			Click(io, Commands().GetMenuButton(false));
			auto *popup = Commands().GetMenuButton(false)->GetToolstripSubMenu();
			Require(popup && popup->GetOpening() && Commands().GetMenuItem("video/jump")->GetEnabled(), "Native Video menu did not enable loaded Jump leaf");
			smoke::OwnedKeyIo popup_io(*popup);
			Click(popup_io, Commands().GetMenuItem("video/jump"));
			DrainClose(*popup);
		}
		else {
			auto& host = Video().GetWindow();
			host.GetGraphicsHost()->SetFocus(Video().GetDisplayComposition());
			smoke::OwnedKeyIo io(host);
			io.Run(L"!KeyPress:F10");
		}
		auto& dialog = Dialog();
		dialog.GetWindow()->ForceCalculateSizeImmediately();
		auto const client = dialog.GetWindow()->GetContainerComposition()->GetGlobalBounds();
		std::vector<GuiControl *> controls{dialog.GetFrameInput(), dialog.GetTimeInput(), dialog.GetAcceptButton(), dialog.GetCancelButton()};
		std::vector<GuiGraphicsComposition *> pending{dialog.GetWindow()->GetContainerComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *label = dynamic_cast<GuiLabel *>(node->GetAssociatedControl()))
				controls.push_back(label);
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(controls.size() == 6, "Jump form lost its two field labels");
		std::vector<Rect> bounds(controls.size());
		for (std::size_t index = 0; index < controls.size(); ++index) {
			auto *composition = controls[index]->GetBoundsComposition();
			bounds[index] = composition->GetGlobalBounds();
			auto const minimum = composition->GetCachedMinSize();
			auto const box = bounds[index];
			geometry << index << '\t' << box.x1 << '\t' << box.y1 << '\t' << box.x2 << '\t' << box.y2 << '\t' << minimum.x << '\t' << minimum.y << '\n'
					 << std::flush;
			Require(controls[index]->GetEnabled() && composition->GetEventuallyVisible() && box.Width() > 0 && box.Height() > 0 &&
						box.Width() >= minimum.x && box.Height() >= minimum.y && box.x1 >= client.x1 && box.y1 >= client.y1 && box.x2 <= client.x2 && box.y2 <= client.y2,
					"Jump label, editor or footer is disabled, clipped or smaller than its content minimum");
			for (auto *parent = composition->GetParent(); parent; parent = parent->GetParent()) {
				auto const clip = parent->GetGlobalBounds();
				Require(box.x1 >= clip.x1 && box.y1 >= clip.y1 && box.x2 <= clip.x2 && box.y2 <= clip.y2, "Jump label, editor or footer is clipped by its layout owner");
			}
		}
		Require(bounds[0].y2 <= bounds[1].y1 && bounds[1].y2 <= bounds[2].y1 && bounds[1].y2 <= bounds[3].y1 && bounds[2].x2 <= bounds[3].x1,
				"Jump time/frame editors or footer overlap after layout calculation");
		for (std::size_t index = 4; index < bounds.size(); ++index) {
			auto const label = bounds[index];
			Require((label.y1 >= bounds[0].y1 && label.y2 <= bounds[0].y2 && label.x2 <= bounds[0].x1) ||
						(label.y1 >= bounds[1].y1 && label.y2 <= bounds[1].y2 && label.x2 <= bounds[1].x1),
					"Jump field label is outside its input row or overlaps the editor");
		}
		Require(dialog.GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow() && dialog.GetWindow()->GetGraphicsHost()->GetFocusedComposition() == dialog.GetFrameInput()->GetFocusableComposition() && dialog.GetFrameInput()->GetSelectionText() == dialog.GetFrameInput()->GetText(), "Jump initial owner, focus or select-all differs from wx");
		trace << "show\t" << Video().Snapshot().source_generation << '\t' << Video().Snapshot().requested_frame << '\t' << workspace->IsVideoDetached() << '\t' << Commands().GetMenuItem("video/jump")->GetEnabled() << '\n'
			  << std::flush;
	}
	void Finish(GuiWindow& dialog_window, int frame) {
		DrainClose(dialog_window);
		trace << "pending-close\t" << Video().Snapshot().source_generation << '\t' << Video().Snapshot().requested_frame << '\t' << workspace->IsVideoDetached()
			  << "\topen=" << Video().IsJumpDialogOpen() << " owner_enabled=" << window->GetEnabled() << " editor_blocked=" << workspace->Editor().CommandsBlocked() << " native_open=" << dialog_window.GetOpening() << '\n'
			  << std::flush;
		Require(Video().IsJumpDialogOpen() && !window->GetEnabled() && workspace->Editor().CommandsBlocked(), "Jump completion did not retain modal authority at pending callback boundary");
		auto const requested = Video().Snapshot().requested_frame;
		Require(Commands().Execute("video/jump") && Commands().Execute("video/frame/next") && Video().Snapshot().requested_frame == requested, "Pending Jump callback permitted reentrant modal or seek");
		queue.Flush();
		Frame(frame);
		Require(!Video().GetJumpDialog() && window->GetEnabled() && !workspace->Editor().CommandsBlocked(), "Jump completion retained window or modal authority");
		auto *seek = Video().GetSeekBar();
		auto *focused = Video().GetWindow().GetGraphicsHost()->GetFocusedComposition();
		Require(focused == (seek->GetFocusableComposition() ? seek->GetFocusableComposition() : seek->GetBoundsComposition()), "Jump completion did not restore actual video slider focus");
	}
	void Scenarios();

	public:
	void Run();
};

void JumpSmoke::Scenarios() {
	Require(!Commands().GetMenuItem("video/jump")->GetEnabled() && Commands().Execute("video/jump") && !Video().GetJumpDialog(), "Empty source enabled or created Jump dialog");
	Open("vfr.video");
	Video().Seek(2);
	Frame(2);
	Show(true);
	auto& first = Dialog();
	Require(first.GetFrameInput()->GetText() == L"2" && first.GetTimeInput()->GetText() == L"0:00:00.08", "VFR Jump initial frame/time differs from wx centisecond formatting");
	smoke::OwnedKeyIo first_io(*first.GetWindow());
	first_io.Run(L"!Type:7");
	Require(first.GetFrameInput()->GetText() == L"7" && first.GetTimeInput()->GetText() == L"0:00:00.44" && Video().Snapshot().requested_frame == 2, "VFR frame input did not couple time without seeking before acceptance");
	smoke::CaptureWindow(*first.GetWindow(), "video-jump-vfr-frame.bmp");
	first_io.Run(L"!KeyPress:Enter");
	Finish(*first.GetWindow(), 7);
	Show();
	auto& time_dialog = Dialog();
	smoke::OwnedKeyIo time_io(*time_dialog.GetWindow());
	Click(time_io, time_dialog.GetTimeInput());
	time_dialog.GetTimeInput()->SetCaret(TextPos(0, 0), TextPos(0, time_dialog.GetTimeInput()->GetText().Length()));
	time_io.Run(L"!Type:0:00:00.26");
	Require(time_dialog.GetTimeInput()->GetText() == L"0:00:00.26" && time_dialog.GetFrameInput()->GetText() == L"5" && Video().Snapshot().requested_frame == 7, "Masked time input did not use VFR EXACT coupling without early seek");
	time_dialog.GetTimeInput()->SetCaret(TextPos(0, 1), TextPos(0, 2));
	time_io.Run(L"!KeyPress:Ctrl+C");
	auto reader = clipboard->ReadClipboard();
	Require(reader && reader->ContainsText() && reader->GetText() == L"0:00:00.26", "Jump time copy did not preserve wx whole-time clipboard contract");
	{
		auto writer = clipboard->WriteClipboard();
		writer->SetText(L"invalid timing");
		Require(writer->Submit(), "Fake clipboard rejected malformed paste fixture");
	}
	time_io.Run(L"!KeyPress:Ctrl+V");
	Require(time_dialog.GetTimeInput()->GetText() == L"0:00:00.26", "Malformed Jump time paste changed last valid timing");
	smoke::CaptureWindow(*time_dialog.GetWindow(), "video-jump-vfr-time.bmp");
	Click(time_io, time_dialog.GetAcceptButton());
	Finish(*time_dialog.GetWindow(), 5);
	report << "PASS VideoJumpCouplesVfrFramesMaskedTimesAndNativeAcceptance\n"
		   << std::flush;

	Show();
	auto& cancel = Dialog();
	smoke::OwnedKeyIo cancel_io(*cancel.GetWindow());
	cancel_io.Run(L"!Type:3");
	cancel_io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Finish(*cancel.GetWindow(), 5);
	Show();
	auto& range = Dialog();
	smoke::OwnedKeyIo range_io(*range.GetWindow());
	range_io.Run(L"!Type:999");
	Require(range.GetFrameInput()->GetText() == L"99" && range.GetAcceptButton()->GetEnabled(), "Jump frame validator/maxlength imposed stricter range than wx");
	smoke::CaptureWindow(*range.GetWindow(), "video-jump-out-of-range.bmp");
	Click(range_io, range.GetAcceptButton());
	Finish(*range.GetWindow(), 11);
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(false);
	Show();
	auto& insert = Dialog();
	smoke::OwnedKeyIo insert_io(*insert.GetWindow());
	Click(insert_io, insert.GetTimeInput());
	insert.GetTimeInput()->SetCaret(TextPos(0, 0), TextPos(0, insert.GetTimeInput()->GetText().Length()));
	insert_io.Run(L"!Type:0:00:00.15");
	Require(insert.GetFrameInput()->GetText() == L"3", "Insert-mode Jump time did not couple the shared VFR boundary");
	insert_io.Run(L"!KeyPress:Enter");
	Finish(*insert.GetWindow(), 3);
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(true);
	Open("cfr.video");
	Video().Seek(7);
	Frame(7);
	Show();
	auto& cfr = Dialog();
	Require(cfr.GetTimeInput()->GetText() == L"0:00:00.28", "CFR Jump did not use current source timecodes");
	smoke::OwnedKeyIo cfr_io(*cfr.GetWindow());
	Click(cfr_io, cfr.GetCancelButton());
	Finish(*cfr.GetWindow(), 7);
	report << "PASS VideoJumpPreservesCancelMaskModesAndWxRangeClamping\n"
		   << std::flush;

	Require(Commands().Execute("video/play"), "Could not start playback before Jump command");
	auto const deadline = Clock::now() + std::chrono::seconds(5);
	for (int count = 0; count < 64 && workspace->Playback().Snapshot().phase != PlaybackPhase::Playing && Clock::now() < deadline; ++count) {
		timers->Fire();
		queue.Flush();
		Render();
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing, "Jump stop fixture never entered genuine playback");
	Show();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "Shared Jump command did not stop active video playback like wx");
	auto& stopped = Dialog();
	smoke::OwnedKeyIo stopped_io(*stopped.GetWindow());
	Click(stopped_io, stopped.GetCancelButton());
	Finish(*stopped.GetWindow(), 7);
	workspace->SetVideoDetached(true);
	Render();
	Show();
	Require(!workspace->GetDetachedVideoWindow()->GetEnabled(), "Main-owner Jump modality did not disable detached host");
	auto& detached = Dialog();
	smoke::CaptureWindow(*detached.GetWindow(), "video-jump-detached.bmp");
	smoke::OwnedKeyIo detached_io(*detached.GetWindow());
	detached_io.Run(L"!Type:4");
	detached_io.Run(L"!KeyPress:Enter");
	Finish(*detached.GetWindow(), 4);
	Show();
	auto& moving = Dialog();
	auto *moving_window = moving.GetWindow();
	workspace->SetVideoDetached(false);
	Finish(*moving_window, 4);
	Require(!workspace->IsVideoDetached(), "Direct host rebind did not cancel old Jump dialog ownership");
	report << "PASS VideoJumpStopsPlaybackAndGuardsDetachedModalLifecycle\n"
		   << std::flush;

	Show();
	auto& late = Dialog();
	smoke::OwnedKeyIo late_io(*late.GetWindow());
	late_io.Run(L"!Type:7");
	late_io.Run(L"!KeyPress:Enter");
	auto *late_window = late.GetWindow();
	auto const generation = Video().Snapshot().source_generation;
	files->path = "replacement.video";
	Video().Open();
	DrainClose(*late_window);
	queue.Flush();
	queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.opening && !state.frame_pending && !state.subtitles_pending; });
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); });
	Frame(0);
	Require(Video().Snapshot().source_generation != generation && !Video().GetJumpDialog() && window->GetEnabled(), "Late Jump acceptance crossed source-generation replacement boundary");
	Show();
	auto& closing = Dialog();
	auto *closing_window = closing.GetWindow();
	Video().Close();
	DrainClose(*closing_window);
	queue.Flush();
	Require(!Video().Snapshot().loaded && !Video().GetJumpDialog() && window->GetEnabled() && !Commands().GetMenuItem("video/jump")->GetEnabled(), "Source close retained Jump modality or executable menu");
	Open("vfr.video");
	Show();
	auto *shutdown_window = Dialog().GetWindow();
	auto handle = windows::GetWindowsForm(shutdown_window->GetNativeWindow())->GetWindowHandle();
	workspace.reset();
	queue.Flush();
	Require(!IsWindow(handle) && window->GetEnabled(), "Workspace teardown retained Jump HWND or disabled owner");
	report << "PASS VideoJumpRejectsStaleAcceptanceAndReleasesSourceShutdownAuthority\n"
		   << "PASS VideoJumpNativeFormGeometryPreservesLabelsEditorsAndFooter\n"
		   << std::flush;
}

void JumpSmoke::Run() {
	Require(dynamic_cast<FakeClipboardService *>(clipboard), "Jump smoke requires fake clipboard before any owned window");
	trace << "action\tgeneration\tframe\tdetached\tmenu_enabled\n";
	auto profile = std::filesystem::current_path() / "runtime-profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.main_queue_hooks = queue.Hooks();
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { errors.push_back(Describe(e)); });
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Jump runtime initialization failed: " + error);
	OPT_SET("Video/Open Audio")->SetBool(false);
	OPT_SET("Video/Detached/Enabled")->SetBool(false);
	OPT_SET("Video/Detached/Maximized")->SetBool(false);
	std::ofstream("video-jump.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\nYCbCr Matrix: None\n[Events]\nDialogue: 0,0:00:00.00,0:00:00.70,Default,,0,0,0,,{\\alpha&HFF&}Jump fixture café 日本語\n";
	document.Load("video-jump.ass");
	revision = document.Revision();
	initial_text = document.ActiveText();
	std::ofstream("jump-hotkeys.json") << R"({"Video":{"video/jump":["F10"]},"Default":{"video/jump":["F10"]},"GacUI":{"video/jump":["F10"]}})";
	hotkeys = std::shared_ptr<agi::hotkey::Hotkey>(LoadEditorHotkeys("jump-hotkeys.json", *config::opt));
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			window->SetClientSize(Size(1100, 850));
			workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, files, files, [this](auto const& e) { errors.push_back(Describe(e)); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, [state = source](auto const& request, auto, auto const&) { return std::make_unique<Frames>(state, request.path); }, PlaybackClock{[] { return Clock::time_point{}; }}, timers, std::shared_ptr<RowClipboard>{}, hotkeys);
			window->ShowDeactivated();
			window->ForceCalculateSizeImmediately();
			Scenarios();
			Require(errors.empty(), "Jump reported asynchronous failure: " + (errors.empty() ? std::string{} : errors.front()));
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			workspace.reset();
			queue.Flush();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Jump smoke closed before all representative scenarios completed");
	Require(static_cast<bool>(trace), "Could not write Jump state artifact");
	report << "STATUS passed\n"
		   << std::flush;
}
}

void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto restore = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Jump mandatory local clipboard substitution was not installed");
		JumpSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("video-jump-result.txt", std::ios::app) << "STATUS failed\n"
															  << Describe(std::current_exception()) << '\n';
	}
}
