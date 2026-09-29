#include "gacui_owned_io.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "include/aegisub/audio_player.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/paste_over_dialog.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"
#include "ui_timer.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <stop_token>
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

void Require(bool value, std::string_view why) {
	if (!value)
		throw std::runtime_error(std::string(why));
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unexpected media-command exception";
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
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Media state did not settle before deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Media callbacks exceeded their total deadline");
		}
	}
};
class Gate {
	std::mutex mutex;
	std::condition_variable changed;
	bool entered = false, released = false;

	public:
	void Enter() {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return released; }), "Controlled media-open gate exceeded its deadline");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }), "Media worker did not enter its controlled gate");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
};
struct DecodeControl {
	std::mutex mutex;
	std::vector<int> calls;
	int created = 0, destroyed = 0;
	std::thread::id ui = std::this_thread::get_id();
	std::vector<int> Calls() {
		std::scoped_lock lock(mutex);
		return calls;
	}
};
std::array<unsigned char, 4> Color(int frame) {
	return {static_cast<unsigned char>(200 - frame * 5), 95, static_cast<unsigned char>(20 + frame * 7), 255};
}
class ColoredVideo final : public VideoProvider {
	std::shared_ptr<DecodeControl> control;

	public:
	explicit ColoredVideo(std::shared_ptr<DecodeControl> value) : control(std::move(value)) {
		std::scoped_lock lock(control->mutex);
		++control->created;
	}
	~ColoredVideo() override {
		std::scoped_lock lock(control->mutex);
		++control->destroyed;
	}
	void GetFrame(int index, VideoFrame& frame) override {
		Require(std::this_thread::get_id() != control->ui && index >= 0 && index < 8, "Media command decoded on UI thread or outside source bounds");
		{
			std::scoped_lock lock(control->mutex);
			control->calls.push_back(index);
		}
		frame.width = 64;
		frame.height = 32;
		frame.pitch = 256;
		frame.flipped = false;
		frame.data.resize(frame.pitch * frame.height);
		auto color = Color(index);
		for (std::size_t i = 0; i < frame.data.size(); i += 4) {
			frame.data[i] = color[2];
			frame.data[i + 1] = color[1];
			frame.data[i + 2] = color[0];
			frame.data[i + 3] = color[3];
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 8; }
	[[nodiscard]] int GetWidth() const override { return 64; }
	[[nodiscard]] int GetHeight() const override { return 32; }
	[[nodiscard]] double GetDAR() const override { return 2; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return agi::vfr::Framerate(25.0); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0, 4}; }
	[[nodiscard]] std::string GetColorSpace() const override { return "None"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "MediaCommandsControlled"; }
	[[nodiscard]] bool HasAudio() const override { return true; }
};
class SilentSource final : public agi::AudioProvider {
	void FillBuffer(void *destination, int64_t, int64_t count) const override {
		std::fill_n(static_cast<int16_t *>(destination), count, int16_t{});
	}

	public:
	SilentSource() {
		channels = 1;
		sample_rate = 1000;
		bytes_per_sample = 2;
		num_samples = 2000;
		decoded_samples = num_samples;
	}
};
struct PlayerControl {
	std::mutex mutex;
	std::vector<std::pair<int64_t, int64_t>> starts;
	int created = 0, destroyed = 0;
	bool wrong_thread = false;
	std::thread::id ui = std::this_thread::get_id();
	std::vector<std::pair<int64_t, int64_t>> Starts() {
		std::scoped_lock lock(mutex);
		return starts;
	}
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	int64_t current = 0, end = 0;
	void CheckThread() {
		std::scoped_lock lock(control->mutex);
		control->wrong_thread |= std::this_thread::get_id() != owner || owner == control->ui;
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerControl> value) : AudioPlayer(provider), control(std::move(value)) {
		CheckThread();
		std::scoped_lock lock(control->mutex);
		++control->created;
	}
	~SilentPlayer() override {
		CheckThread();
		std::scoped_lock lock(control->mutex);
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Media command bypassed cancellable playback"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		if (stop.stop_requested())
			return;
		current = start;
		end = start + count;
		playing = true;
		std::scoped_lock lock(control->mutex);
		control->starts.emplace_back(start, count);
	}
	void Stop() override {
		CheckThread();
		playing = false;
	}
	bool IsPlaying() override {
		CheckThread();
		return playing;
	}
	int64_t GetCurrentPosition() override {
		CheckThread();
		return current;
	}
	int64_t GetEndPosition() override {
		CheckThread();
		return end;
	}
	void SetEndPosition(int64_t value) override {
		CheckThread();
		end = value;
	}
	void SetVolume(double) override { CheckThread(); }
};
class ManualTimer final : public UiTimer {
	bool running = false;

	public:
	void StartOnce(int) override { running = true; }
	void StartRepeating(int) override { running = true; }
	void Stop() override { running = false; }
	[[nodiscard]] bool IsRunning() const override { return running; }
};
class ManualTimers final : public UiTimerHost {
	public:
	std::unique_ptr<UiTimer> CreateTimer(std::function<void()>) override { return std::make_unique<ManualTimer>(); }
};
class Clipboard final : public RowClipboard {
	public:
	int reads = 0, writes = 0;
	aegisub::subtitle_clipboard::Data Read() override {
		++reads;
		return {.text = "replacement", .exact = {}, .folds = {}};
	}
	void Write(aegisub::subtitle_clipboard::Data const&) override { ++writes; }
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	int opens = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override {
		++opens;
		return path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected media multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected media save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected media directory chooser"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected media discard prompt"); }
};
class PreviousManager final : public GuiShortcutKeyManager {
	public:
	int calls = 0;
	bool Execute(NativeWindowKeyInfo const& info) override {
		if (info.code == VKEY::KEY_F1) {
			++calls;
			return true;
		}
		return GuiShortcutKeyManager::Execute(info);
	}
};
constexpr auto UserMap = R"({
 "Audio":{"audio/play/line":["F6"],"gacui/audio/play-applied-line":["F7"],"audio/play/current":["F8"],"audio/stop":["F9"],"unsupported/media":["F11"],"audio/close":["Space"]},
 "Video":{"video/frame/next":["F6"],"video/frame/prev":["F7"],"video/play":["F8"],"video/stop":["F9"]},
 "Default":{"audio/stop":["F6"],"video/frame/next":["F11"],"audio/close":["Space","Ctrl-Space","Ctrl-Alt-A","A","Left","Ctrl-C"]},
 "Always":{"audio/stop":["F6"]},
 "GacUI":{"video/close":["F11"],"gacui/edit/apply":["Ctrl-Enter"]}
})";
void DrainClose(GuiWindow& window) {
	auto *native = window.GetNativeWindow();
	if (!native)
		return;
	auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
	MSG message{};
	// Drain only this owned window's posted close, never global user input.
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Owned popup close exceeded its finite message bound");
}
struct DocumentState {
	int id, start, end;
	std::string text;
	std::uint64_t revision;
	std::vector<int> selected;
	int active;
	bool operator==(DocumentState const&) const = default;
};
class MediaSmoke {
	std::ofstream report{"media-commands-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<Clipboard> clipboard = std::make_shared<Clipboard>();
	std::shared_ptr<PlayerControl> player;
	std::shared_ptr<DecodeControl> decode;
	std::shared_ptr<Gate> open_gate;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::unique_ptr<smoke::OwnedKeyIo> io;
	PreviousManager *previous = nullptr;
	std::vector<std::string> errors;
	std::string failure;
	std::string phase;
	bool completed = false;
	auto& Commands() { return workspace->MediaCommands(); }
	auto& Editor() { return workspace->Editor(); }
	auto& Audio() { return workspace->Audio(); }
	auto& Video() { return workspace->Video(); }
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Trace(char const *stage) {
		std::ofstream("media-commands-trace.txt", std::ios::app) << phase << ": " << stage
																 << " frame=" << Video().Snapshot().displayed_frame << " requested=" << Video().Snapshot().requested_frame
																 << " pending=" << Video().Snapshot().frame_pending << " audio-starts=" << player->Starts().size()
																 << " audio-menu=" << Commands().GetMenuButton(true)->GetSubMenuOpening()
																 << " video-menu=" << Commands().GetMenuButton(false)->GetSubMenuOpening() << '\n';
	}
	void Key(vl::WString const& command) { io->Run(command); }
	void Escape() { Key(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE)); }
	void Focus(GuiGraphicsComposition *composition) { Require(window->GetGraphicsHost()->SetFocus(composition), "Cannot focus the owned media control"); }
	void Focus(GuiControl *control) { Focus(control->GetFocusableComposition() ? control->GetFocusableComposition() : control->GetBoundsComposition()); }
	bool Direct(VKEY key, bool ctrl = false, bool alt = false, bool repeat = false) {
		return window->GetShortcutKeyManager()->Execute({.code = key, .ctrl = ctrl, .alt = alt, .autoRepeatKeyDown = repeat});
	}
	static void Click(smoke::OwnedKeyIo& target, GuiGraphicsComposition *composition) {
		auto bounds = composition->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0, "Cannot click an empty native control");
		target.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	}
	void Click(GuiControl *control) { Click(*io, control->GetBoundsComposition()); }
	void AudioFocus() {
		Focus(Audio().Waveform().GetComposition());
		Require(Commands().KeyboardContext() == "Audio", "Actual waveform focus was not Audio context");
	}
	void VideoFocus() {
		Click(*io, Video().GetDisplayComposition());
		Require(Commands().KeyboardContext() == "Video", "Native video click did not focus Video context");
	}
	[[nodiscard]] DocumentState State() const {
		auto *line = document.ActiveLine();
		return {.id = line->Id, .start = line->Start.GetMillisecond(), .end = line->End.GetMillisecond(), .text = line->Text.get(), .revision = document.Revision(), .selected = document.SelectedRows(), .active = document.ActiveRow()};
	}
	void Reset(bool audio = true, bool video = true, bool empty_map = false);
	void OpenAudio();
	void OpenVideo();
	void StopAudio();
	void WaitFrame(int frame);
	std::vector<unsigned char> Draw(int frame);
	void Draft();
	void CheckDraft(DocumentState const& before);
	GuiToolstripMenu *OpenMenu(bool audio);
	void CloseMenu(bool audio);
	void Leaf(bool audio, std::string const& command);
	void WaitStart(std::size_t count, std::pair<int64_t, int64_t> range);
	void ContextAndRemapping();
	void FocusAndText();
	void RangesAndSteps();
	void DefaultDialogueKeys();
	void NativeMenus();
	void PopupKeyboard();
	void Guards();
	void Lifetime();

	public:
	~MediaSmoke() {
		if (open_gate)
			open_gate->Release();
		loader.CancelAndWait();
		io.reset();
		workspace.reset();
		queue.Flush();
		window.reset();
		hotkeys.reset();
		runtime.Shutdown();
	}
	void Run();
};
void MediaSmoke::Reset(bool audio, bool video, bool empty_map) {
	if (open_gate)
		open_gate->Release();
	io.reset();
	workspace.reset();
	queue.Flush();
	window.reset();
	hotkeys.reset();
	if (player) {
		std::scoped_lock lock(player->mutex);
		Require(player->created == player->destroyed && !player->wrong_thread, "Media teardown retained a player or crossed its worker boundary");
	}
	if (decode) {
		std::scoped_lock lock(decode->mutex);
		Require(decode->created == decode->destroyed, "Media teardown retained a video provider");
	}
	document.Load("media-commands.ass");
	std::ofstream("media-hotkeys.json") << (empty_map ? "{}" : UserMap);
	hotkeys = std::shared_ptr<agi::hotkey::Hotkey>(LoadEditorHotkeys("media-hotkeys.json", *config::opt));
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(false);
	player = std::make_shared<PlayerControl>();
	decode = std::make_shared<DecodeControl>();
	open_gate = std::make_shared<Gate>();
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	previous = new PreviousManager;
	window->SetShortcutKeyManager(previous);
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(phase + ": " + Describe(error)); }, [gate = open_gate](auto const& request, auto, auto&, auto const&) {
            if (request.path == "pending.audio") gate->Enter();
            return std::make_unique<SilentSource>(); }, [control = player](agi::AudioProvider *provider) { return std::make_unique<SilentPlayer>(provider, control); }, [control = decode](auto const&, auto, auto const&) { return std::make_unique<ColoredVideo>(control); }, PlaybackClock{}, std::make_shared<ManualTimers>(), clipboard, hotkeys);
	io = std::make_unique<smoke::OwnedKeyIo>(*window);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	if (video)
		OpenVideo();
	if (audio)
		OpenAudio();
}
void MediaSmoke::OpenAudio() {
	dialogs->path = "controlled.audio";
	Require(Commands().Execute("audio/open"), "Audio Open command unknown");
	queue.Until([&] { return Audio().Snapshot().loaded && !Audio().Snapshot().opening; });
	Require(Audio().Snapshot().sample_rate == 1000 && Audio().Snapshot().total_samples == 2000, "Controlled audio source was not adopted");
}
void MediaSmoke::OpenVideo() {
	dialogs->path = "controlled.video";
	Require(Commands().Execute("video/open"), "Video Open command unknown");
	queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.frame_pending && !state.subtitles_pending && state.displayed_frame >= 0; });
	Video().Seek(0);
	WaitFrame(0);
	Draw(0);
}
void MediaSmoke::StopAudio() {
	Require(Commands().Execute("audio/stop"), "Audio Stop command unknown");
	queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
	Require(Audio().Snapshot().playback_id == 0, "Stopped audio retained playback authority");
}
void MediaSmoke::WaitFrame(int frame) {
	try {
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.displayed_frame == frame && !state.frame_pending && !state.subtitles_pending; });
	}
	catch (...) {
		auto const& state = Video().Snapshot();
		throw std::runtime_error(Describe(std::current_exception()) + ": expected frame=" + std::to_string(frame) + " requested=" + std::to_string(state.requested_frame) + " displayed=" + std::to_string(state.displayed_frame) + " frame_pending=" + std::to_string(state.frame_pending) + " subtitles_pending=" + std::to_string(state.subtitles_pending));
	}
}
std::vector<unsigned char> MediaSmoke::Draw(int frame) {
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto surface = Video().DebugSurfaceSnapshot();
	auto pixels = Video().CaptureRgba();
	Require(surface.visible && surface.width > 0 && surface.height > 0 && pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 && surface.drawn_frame_number == frame && surface.drawn_revision == surface.upload_revision && Video().IsCurrentFrameDrawn(), "Media step did not draw its current composited upload");
	auto at = (static_cast<std::size_t>(surface.height / 2) * surface.width + surface.width / 2) * 4;
	auto expected = Color(frame);
	for (std::size_t channel = 0; channel < 4; ++channel)
		Require(std::abs(static_cast<int>(pixels.at(at + channel)) - expected[channel]) <= 1, "Media step pixels disagree with independent frame-color oracle");
	return pixels;
}
void MediaSmoke::Draft() {
	Editor().GetTextEditor()->SetText(LR"({\alpha&HFF&}draft body)");
	Editor().GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 4));
	Require(Editor().SetTimingDraft(120, 200), "Could not establish a timing draft");
	Require(Audio().Waveform().Snapshot().range == WaveformRange(120, 200), "Draft did not reach current audio range");
}
void MediaSmoke::CheckDraft(DocumentState const& before) {
	Require(State() == before && document.CanUndo() && Editor().HasDraft() && Editor().GetTextEditor()->GetText() == LR"({\alpha&HFF&}draft body)" && Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 1) && Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 4) && Editor().GetTimingRange() == WaveformRange(120, 200), "Media command mutated subtitle history, draft body, timing or caret");
}
GuiToolstripMenu *MediaSmoke::OpenMenu(bool audio) {
	auto *button = Commands().GetMenuButton(audio);
	Click(button);
	auto *menu = button->GetToolstripSubMenu();
	Require(button->GetSubMenuOpening() && menu && menu->GetOpening() && menu->GetNativeWindow() && menu->GetNativeWindow() != window->GetNativeWindow() && menu->GetNativeWindow()->GetParent() == window->GetNativeWindow(), "Native menu click did not open a distinct owned popup");
	menu->ForceCalculateSizeImmediately();
	return menu;
}
void MediaSmoke::CloseMenu(bool audio) {
	auto *button = Commands().GetMenuButton(audio);
	button->SetSubMenuOpening(false);
	DrainClose(*button->GetToolstripSubMenu());
	Require(!button->GetSubMenuOpening(), "Owned menu remained open after close");
}
void MediaSmoke::Leaf(bool audio, std::string const& command) {
	auto *root = Commands().GetMenuButton(audio);
	Require(root->GetSubMenuOpening(), "Leaf acceptance requires an already open actual popup");
	auto *leaf = Commands().GetMenuItem(command);
	Require(leaf && leaf->GetEnabled(), "Required visible menu leaf is disabled");
	smoke::OwnedKeyIo popup_io(*root->GetToolstripSubMenu());
	Click(popup_io, leaf->GetBoundsComposition());
	DrainClose(*root->GetToolstripSubMenu());
	Require(!root->GetSubMenuOpening(), "Native leaf click did not dismiss its popup");
}
void MediaSmoke::WaitStart(std::size_t before, std::pair<int64_t, int64_t> range) {
	queue.Until([&] { return Audio().Snapshot().playing; });
	auto starts = player->Starts();
	Require(starts.size() == before + 1 && starts.back() == range, "Media action did not issue exactly one expected silent audio range");
	Require(Audio().Snapshot().range_start_sample == range.first && Audio().Snapshot().range_end_sample == range.first + range.second, "Session's acknowledged range differs from the executed player command");
}
void MediaSmoke::ContextAndRemapping() {
	Reset();
	auto before = State();
	Key(L"!KeyPress:F1");
	Require(previous->calls == 1, "Unified shortcut adapter did not delegate to its preexisting manager");
	// A real waveform gesture establishes focus. Discard its zero-width proposal
	// before starting the command oracle; no physical input is injected.
	Click(Audio().Waveform().GetControl());
	Require(Commands().KeyboardContext() == "Audio", "Native waveform click did not focus its Audio context");
	Editor().ExecuteCommand("gacui/edit/discard");
	Draft();
	before = State();
	AudioFocus();
	Key(L"!KeyPress:F6");
	WaitStart(0, {120, 80});
	VideoFocus();
	Key(L"!KeyPress:F6");
	WaitFrame(1);
	Draw(1);
	Require(Audio().Snapshot().loaded && player->Starts().size() == 1, "Video context accidentally executed Audio/Default play");
	AudioFocus();
	auto frame = Video().Snapshot().requested_frame;
	Require(!Direct(VKEY::KEY_F11), "Unsupported shared Audio command unexpectedly became a recognized alias");
	Key(L"!KeyPress:F11");
	Require(Video().Snapshot().loaded && Video().Snapshot().requested_frame == frame, "Unsupported shared match fell through to Default or GacUI media alias");
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(true);
	Key(L"!KeyPress:F6");
	queue.Until([&] { return !Audio().Snapshot().playing && !Audio().Snapshot().stopping; });
	Require(player->Starts().size() == 1 && Audio().Snapshot().playback_id == 0, "Always map did not take precedence over actual Audio focus");
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(false);
	Key(L"!KeyPress:F6");
	WaitStart(1, {120, 80});
	Focus(Editor().GetButton(EditorAction::Save));
	Require(Commands().KeyboardContext().empty(), "Ordinary button incorrectly inherited media context");
	Key(L"!KeyPress:F6");
	queue.Until([&] { return !Audio().Snapshot().playing && !Audio().Snapshot().stopping; });
	Require(player->Starts().size() == 2 && Audio().Snapshot().playback_id == 0, "Default context did not stop playback from ordinary control focus");
	auto remapped = hotkeys->GetHotkeyMap();
	remapped.erase("audio/play/line");
	remapped.emplace("audio/play/line", agi::hotkey::Combo("Audio", "audio/play/line", "F12"));
	hotkeys->SetHotkeyMap(remapped);
	AudioFocus();
	Key(L"!KeyPress:F6");
	Require(player->Starts().size() == 2 && !Audio().Snapshot().starting, "Live media remap retained its old Audio chord");
	Key(L"!KeyPress:F12");
	WaitStart(2, {120, 80});
	StopAudio();
	CheckDraft(before);
	Reset(true, true, true);
	before = State();
	AudioFocus();
	Key(L"!KeyPress:F6");
	Key(L"!KeyPress:Ctrl+N");
	VideoFocus();
	Key(L"!KeyPress:F6");
	Require(player->Starts().empty() && Video().Snapshot().requested_frame == 0 && State() == before && Audio().Snapshot().loaded, "Authoritative empty hotkey map acquired implicit media or document defaults");
	Pass("MediaCommandsResolveOneSharedContextAndLiveRemapping");
}
void MediaSmoke::FocusAndText() {
	Reset();
	auto before = State();
	auto reads = clipboard->reads, writes = clipboard->writes;
	struct Input {
		VKEY key;
		wchar_t const *command;
		bool ctrl = false, alt = false;
	};
	std::array inputs{Input{.key = VKEY::KEY_A, .command = L"!KeyPress:A"}, Input{.key = VKEY::KEY_LEFT, .command = L"!KeyPress:Left"}, Input{.key = VKEY::KEY_SPACE, .command = L"!KeyPress:Ctrl+Space", .ctrl = true}, Input{.key = VKEY::KEY_A, .command = L"!KeyPress:Ctrl+Alt+A", .ctrl = true, .alt = true}, Input{.key = VKEY::KEY_C, .command = L"!KeyPress:Ctrl+C", .ctrl = true}};
	for (auto *control : std::array<GuiControl *, 3>{Editor().GetTextEditor(), Editor().GetStartEditor(), Editor().GetEndEditor()}) {
		Focus(control);
		Require(GetKeyboardFocus(*window, Editor().GetGrid()) == KeyboardFocus::Text && Commands().KeyboardContext().empty(), "Actual text focus was classified as a media display");
		auto text = control->GetText();
		for (auto const& input : inputs) {
			Require(!Direct(input.key, input.ctrl, input.alt), "Application manager consumed protected text/IME input");
			int reached = 0;
			auto *receiver = control->GetBoundsComposition()->GetEventReceiver();
			auto guard = receiver->previewKey.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) { if (args.code == input.key) { ++reached; args.handled = true; } });
			auto detach = agi::make_scope_exit([&] { receiver->previewKey.Detach(guard); });
			Key(input.command);
			Require(reached == 2 && control->GetText() == text && Audio().Snapshot().loaded && State() == before && clipboard->reads == reads && clipboard->writes == writes, "Protected text input leaked into media/clipboard or failed native down/up routing");
		}
	}
	for (auto key : {VKEY::KEY_PROCESSKEY, VKEY::KEY_PACKET, VKEY::KEY_CONTROL, VKEY::KEY_SHIFT, VKEY::KEY_MENU})
		Require(!Direct(key), "IME packet or bare modifier became an application command");
	Focus(Editor().GetTextEditor());
	Key(L"!Type:typed");
	Require(Editor().GetTextEditor()->GetText() == L"typed" && !Editor().HasDraft() && document.ActiveText() == "typed" && document.CanUndo() && Audio().Snapshot().loaded, "Native text insertion was swallowed or failed live body commit");
	Editor().Undo();
	before = State();
	auto *zoom = Audio().GetButton(AudioAction::ZoomIn);
	Audio().Waveform().SetViewport(0, 1000);
	Focus(zoom);
	int clicks = 0;
	auto handler = zoom->Clicked.AttachLambda([&](GuiGraphicsComposition *, GuiEventArgs&) { ++clicks; });
	Key(L"!KeyPress:Space");
	zoom->Clicked.Detach(handler);
	auto view = Audio().Waveform().Snapshot();
	Require(clicks == 1 && view.viewport_start_ms == 250 && view.viewport_end_ms == 750 && Audio().Snapshot().loaded && player->Starts().empty(), "Button Space did not execute native zoom exactly once or leaked into Audio/Default close");
	Require(Video().GetProviderChoice() == nullptr, "Workspace unexpectedly exposes the diagnostic video provider selector");
	for (auto *control : std::array<GuiControl *, 3>{Audio().GetProviderChoice(), Audio().GetVolumeBar(), Video().GetSeekBar()}) {
		Focus(control);
		Require(Commands().KeyboardContext().empty(), "Provider/slider focus became a media display context");
	}
	auto *combo = Audio().GetProviderChoice();
	Click(combo);
	Require(combo->GetSubMenuOpening() && GetOwnedPopup(*window) == combo->GetSubMenu() && IsFocusedComboPopup(*window, combo->GetSubMenu()), "Native provider combo did not retain its own popup/focus classification");
	auto *list = combo->GetContainedListControl();
	Require(list->GetItemProvider()->Count() > 1, "Provider navigation fixture needs Auto and a registered provider");
	Key(L"!KeyPress:Home");
	Require(list->GetSelectedItemIndex() == 0, "Combo Home did not reach native list navigation");
	Key(L"!KeyPress:Down");
	Require(list->GetSelectedItemIndex() == 1, "Combo Down was swallowed by owner popup guard");
	auto requested = Video().Snapshot().requested_frame;
	Key(L"!KeyPress:F11");
	Require(Video().Snapshot().requested_frame == requested && Video().Snapshot().loaded, "Owner command leaked through provider popup");
	Key(L"!KeyPress:Enter");
	DrainClose(*combo->GetSubMenu());
	Require(combo->GetSelectedIndex() == 1 && !combo->GetSubMenuOpening() && Audio().Snapshot().loaded, "Native combo Enter failed to accept selection without a media action");
	combo->SetSelectedIndex(0);
	Audio().SetVolumeLinked(false);
	auto *volume = Audio().GetVolumeBar();
	Focus(volume);
	auto old_volume = volume->GetPosition();
	Key(L"!KeyPress:Up");
	Require(volume->GetPosition() == old_volume - volume->GetSmallMove() && Audio().Snapshot().loaded, "Native volume Up did not move its slider or leaked into Default close");
	Video().Seek(3);
	WaitFrame(3);
	Focus(Video().GetSeekBar());
	Key(L"!KeyPress:Left");
	WaitFrame(2);
	Draw(2);
	Require(Audio().Snapshot().loaded && player->Starts().empty() && State() == before, "Native seek navigation leaked media action or mutated subtitles");
	Pass("MediaCommandsPreserveTextAndNativeControlFocus");
}
void MediaSmoke::DefaultDialogueKeys() {
	Reset();
	auto defaults = LoadEditorHotkeys("default-dialogue-hotkeys.json", *config::opt);
	hotkeys->SetHotkeyMap(defaults->GetHotkeyMap());
	Audio().SetAutoCommit(false);
	Audio().SetAutoNext(false);
	Audio().SetAutoScroll(false);
	OPT_SET("Audio/Play/Section/Before")->SetInt(75);
	OPT_SET("Audio/Play/Section/After")->SetInt(90);
	OPT_SET("Audio/Play/Section/Begin")->SetInt(60);
	OPT_SET("Audio/Play/Section/End")->SetInt(70);
	Require(Editor().SetTimingDraft(600, 1000), "Cannot stage default Audio keyboard range");
	AudioFocus();
	Key(L"!KeyPress:S");
	WaitStart(0, {600, 400});
	auto id = Audio().Snapshot().playback_id;
	Require(Editor().SetTimingDraft(600, 1200), "Cannot extend a playing audio selection");
	queue.Until([&] { return Audio().Snapshot().range_end_sample == 1200; });
	Require(Audio().Snapshot().playback_id == id && player->Starts().size() == 1 && Audio().Snapshot().playing,
			"Live selection endpoint changed playback identity or restarted the player");
	Key(L"!KeyPress:H");
	queue.Until([&] { return !Audio().Snapshot().playing && !Audio().Snapshot().stopping; });
	Key(L"!KeyPress:R");
	WaitStart(1, {600, 600});
	Require(Editor().SetTimingDraft(600, 1000), "Cannot shorten frozen line audition markers");
	auto sampled = Audio().Snapshot().position_sampled_at;
	queue.Until([&] { return Audio().Snapshot().position_sampled_at != sampled; });
	Require(Audio().Snapshot().range_end_sample == 1200 && player->Starts().size() == 2,
			"Frozen current-line audition followed a subsequently moved end marker");
	StopAudio();
	for (auto const& [key, range] : std::array{
			 std::pair{L"!KeyPress:Q", std::pair<int64_t, int64_t>{525, 75}},
			 std::pair{L"!KeyPress:W", std::pair<int64_t, int64_t>{1000, 90}},
			 std::pair{L"!KeyPress:E", std::pair<int64_t, int64_t>{600, 60}},
			 std::pair{L"!KeyPress:D", std::pair<int64_t, int64_t>{930, 70}},
			 std::pair{L"!KeyPress:T", std::pair<int64_t, int64_t>{600, 1400}}}) {
		auto count = player->Starts().size();
		Key(key);
		WaitStart(count, range);
		StopAudio();
	}
	Focus(Editor().GetTextEditor());
	auto const keypad = GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_NUMPAD1);
	auto keypad_one = [&] {
		Key(vl::WString(L"!KeyDown:") + keypad);
		Key(L"!Type:1");
		Key(vl::WString(L"!KeyUp:") + keypad);
	};
	auto starts = player->Starts().size();
	keypad_one();
	Require(document.ActiveText() == "1" && player->Starts().size() == starts,
			"Disabled timing hotkeys stole ordinary keypad text input");
	Require(Commands().Execute("app/toggle/global_hotkeys"), "The timing hotkey toggle command is missing");
	keypad_one();
	WaitStart(starts, {525, 75});
	Require(document.ActiveText() == "1" && Editor().GetTextEditor()->GetText() == L"1",
			"Enabled Always keypad timing inserted its character into the subtitle body");
	StopAudio();
	Commands().Execute("app/toggle/global_hotkeys");
	AudioFocus();
	auto before = State();
	Key(L"!KeyPress:C");
	Key(L"!KeyPress:V");
	Require(Editor().GetTimingRange() == WaveformRange(500, 1350) && State() == before && Editor().HasDraft(),
			"Lead shortcuts changed committed timing with auto commit disabled");
	Key(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 500 && document.ActiveLine()->End.GetMillisecond() == 1350 &&
				!Editor().HasDraft() && document.CanUndo() && document.ActiveRow() == before.active,
			"Default Enter did not commit timing and respect the disabled next-line option");
	Editor().Undo();
	Require(document.ActiveLine()->Start.GetMillisecond() == before.start && document.ActiveLine()->End.GetMillisecond() == before.end,
			"Audio commit was not one independently undoable timing operation");
	Audio().SetAutoCommit(true);
	Require(Commands().Execute("time/length/increase") && document.ActiveLine()->End.GetMillisecond() == before.end + 10 && !Editor().HasDraft(),
			"Auto commit did not write a keyboard length adjustment");
	Audio().SetAutoCommit(false);
	Audio().SetAutoNext(true);
	Audio().SetAutoScroll(true);
	Pass("MediaCommandsDefaultDialogueKeysDistinguishDynamicAndFrozenAuditions");
}

void MediaSmoke::RangesAndSteps() {
	Reset();
	auto before = State();
	Draft();
	before = State();
	AudioFocus();
	Key(L"!KeyDown:F6");
	WaitStart(0, {120, 80});
	auto identity = Audio().Snapshot().playback_id;
	Key(L"!KeyUp:F6");
	Require(player->Starts().size() == 1 && Audio().Snapshot().playback_id == identity && Direct(VKEY::KEY_F6, false, false, true) && player->Starts().size() == 1 && Audio().Snapshot().playback_id == identity, "Audio keyup/autorepeat executed the fixed range twice");
	StopAudio();
	Key(L"!KeyPress:F7");
	WaitStart(1, {80, 160});
	StopAudio();
	Key(L"!KeyPress:F8");
	WaitStart(2, {120, 80});
	StopAudio();
	CheckDraft(before);
	Require(!Commands().Execute("unsupported/media") && Commands().GetMenuItem("unsupported/media") == nullptr, "An unknown media command acquired invented semantics");
	VideoFocus();
	auto zero = Draw(0);
	auto calls = decode->Calls();
	Require(Commands().Execute("video/frame/prev", true) && Video().Snapshot().requested_frame == 0 && decode->Calls() == calls, "Previous at source start decoded or escaped its known-disabled contract");
	Key(L"!KeyDown:F6");
	WaitFrame(1);
	auto one = Draw(1);
	Key(L"!KeyUp:F6");
	Require(Video().Snapshot().requested_frame == 1, "Video keyup stepped twice");
	Require(Direct(VKEY::KEY_F6, false, false, true), "Repeatable frame-next command was not recognized");
	WaitFrame(2);
	auto two = Draw(2);
	Require(zero != one && one != two && zero != two, "Two distinct frame commands retained stale video pixels");
	Key(L"!KeyPress:F7");
	WaitFrame(1);
	Require(Draw(1) == one, "Previous frame did not restore its independent source pixels");
	Video().Seek(7);
	WaitFrame(7);
	Draw(7);
	calls = decode->Calls();
	Require(Commands().Execute("video/frame/next", true) && Video().Snapshot().requested_frame == 7 && decode->Calls() == calls, "Next at source end decoded outside the frame range");
	Video().Seek(2);
	WaitFrame(2);
	Draw(2);
	VideoFocus();
	Key(L"!KeyPress:F8");
	auto playing = workspace->Playback().Snapshot().phase;
	Require(playing == PlaybackPhase::WaitingForVideo, "Video play shortcut did not enter first-draw transport gate");
	calls = decode->Calls();
	Require(Direct(VKEY::KEY_F8, false, false, true) && workspace->Playback().Snapshot().phase == playing, "Repeated toggle immediately stopped newly started video");
	Require(Commands().Execute("video/frame/next") && Commands().Execute("video/frame/prev", true) && Video().Snapshot().requested_frame == 2 && decode->Calls() == calls, "Frame stepping bypassed active transport authority");
	Key(L"!KeyPress:F8");
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0 && player->Starts().size() == 3, "Second discrete video-play chord did not toggle transport off before audio start");
	Require(Commands().Execute("video/play/line"), "Applied video-line command unknown");
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForVideo && Video().Snapshot().requested_frame == 2, "Video line command ignored applied 80 ms start in favor of draft 120 ms");
	Require(Commands().Execute("video/stop") && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "Video stop did not revoke pending line playback");
	WaitFrame(2);
	Draw(2);
	VideoFocus();
	Key(L"!KeyPress:F8");
	WaitFrame(2);
	Draw(2);
	workspace->Playback().Tick();
	WaitStart(3, {80, 240});
	workspace->Playback().Tick();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock, "Video toggle fixture did not enter acknowledged audio-clock Playing");
	Key(L"!KeyPress:F8");
	queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0 && player->Starts().size() == 4, "Discrete video-play toggle did not stop acknowledged silent output exactly once");
	CheckDraft(before);
	Pass("MediaCommandsExecuteDraftAppliedAudioAndVideoStepsOnce");
}
void MediaSmoke::NativeMenus() {
	Reset(false, false);
	OpenMenu(true);
	Require(Commands().GetMenuItem("audio/open")->GetEnabled() && !Commands().GetMenuItem("audio/close")->GetEnabled() && !Commands().GetMenuItem("audio/play/line")->GetEnabled() && !Commands().GetMenuItem("gacui/audio/cancel-open")->GetEnabled(), "Empty-source audio menu enabled unavailable actions");
	dialogs->path = "controlled.audio";
	auto opens = dialogs->opens;
	Leaf(true, "audio/open");
	queue.Until([&] { return Audio().Snapshot().loaded && !Audio().Snapshot().opening; });
	Require(dialogs->opens == opens + 1, "Native Open leaf did not execute once through its closing-popup boundary");
	OpenMenu(false);
	Require(Commands().GetMenuItem("video/open")->GetEnabled() && !Commands().GetMenuItem("video/play")->GetEnabled() && !Commands().GetMenuItem("video/frame/next")->GetEnabled(), "Empty-source video menu enabled playback or stepping");
	dialogs->path = "controlled.video";
	opens = dialogs->opens;
	Leaf(false, "video/open");
	queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.frame_pending && !state.subtitles_pending; });
	Require(dialogs->opens == opens + 1, "Native Video Open leaf did not execute exactly once");
	Video().Seek(0);
	WaitFrame(0);
	Draw(0);
	auto before = State();
	Draft();
	before = State();
	OpenMenu(true);
	Require(Commands().GetMenuItem("audio/play/line")->GetEnabled() && Commands().GetMenuItem("gacui/audio/play-applied-line")->GetEnabled() && Commands().GetMenuItem("audio/close")->GetEnabled(), "Loaded audio menu did not refresh executable draft/applied actions");
	Leaf(true, "audio/play/line");
	WaitStart(0, {120, 80});
	StopAudio();
	OpenMenu(true);
	Leaf(true, "gacui/audio/play-applied-line");
	WaitStart(1, {80, 160});
	StopAudio();
	CheckDraft(before);
	OpenMenu(false);
	Leaf(false, "video/frame/next");
	WaitFrame(1);
	Draw(1);
	OpenMenu(true);
	auto *spectrum = Commands().GetMenuItem("audio/view/spectrum");
	auto *waveform = Commands().GetMenuItem("audio/view/waveform");
	Require(spectrum->GetSelected() == Audio().IsSpectrum() && waveform->GetSelected() != Audio().IsSpectrum(), "View-mode menu checkmarks disagree with actual audio backend");
	if (Audio().UsesSkiaAudio()) {
		Require(spectrum->GetEnabled() && waveform->GetEnabled(), "Available Skia view commands are disabled");
		Leaf(true, "audio/view/spectrum");
		Require(Audio().IsSpectrum(), "Native Spectrum leaf did not select spectrum");
		OpenMenu(true);
		Require(spectrum->GetSelected() && !waveform->GetSelected() && Commands().GetMenuItem("audio/opt/spectrum")->GetSelected(), "Reopened Spectrum menu retained stale checkmarks");
		Leaf(true, "audio/view/waveform");
		Require(!Audio().IsSpectrum(), "Native Waveform leaf did not restore waveform");
		OpenMenu(true);
		Leaf(true, "audio/opt/spectrum");
		Require(Audio().IsSpectrum(), "Native toggle leaf did not invert spectrum mode once");
	}
	else {
		Require(!spectrum->GetEnabled() && !waveform->GetEnabled() && waveform->GetSelected() && !Commands().GetMenuItem("audio/opt/spectrum")->GetEnabled(), "OFF build advertised unavailable spectrum controls");
		CloseMenu(true);
		Require(Commands().Execute("audio/view/spectrum") && !Audio().IsSpectrum(), "Disabled OFF-build view command was not safely consumed");
	}
	OpenMenu(true);
	auto *stale = Commands().GetMenuItem("audio/play/line");
	Require(stale->GetEnabled(), "Stale-state fixture did not begin enabled");
	Audio().Close();
	Require(!Audio().Snapshot().loaded && stale->GetEnabled(), "Stale-state fixture unexpectedly refreshed menu instead of exercising execution recheck");
	auto starts = player->Starts();
	Leaf(true, "audio/play/line");
	Require(player->Starts() == starts && !Audio().Snapshot().starting && !Audio().Snapshot().loaded, "Stale enabled Audio leaf started a closed source");
	OpenMenu(true);
	Require(!stale->GetEnabled(), "Reopened menu did not refresh closed audio state");
	CloseMenu(true);
	OpenMenu(false);
	auto *next = Commands().GetMenuItem("video/frame/next");
	Require(next->GetEnabled(), "Video stale-state fixture did not begin enabled");
	Video().Close();
	auto calls = decode->Calls();
	Leaf(false, "video/frame/next");
	Require(!Video().Snapshot().loaded && decode->Calls() == calls, "Stale enabled Video leaf decoded after source close");
	CheckDraft(before);
	Pass("MediaMenusOpenNativePopupsAndRecheckLiveState");
}
void MediaSmoke::PopupKeyboard() {
	Reset();
	auto before = State();
	Draft();
	before = State();
	VideoFocus();
	auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
	Trace("before first owner Alt+V");
	Key(L"!KeyPress:Alt+V");
	auto *video_root = Commands().GetMenuButton(false);
	Require(video_root->GetSubMenuOpening() && video_root->GetToolstripSubMenu()->GetNativeWindow() != window->GetNativeWindow(), "Owner Alt+V did not open the native Video popup");
	Trace("before owner N");
	Key(L"!KeyPress:N");
	DrainClose(*video_root->GetToolstripSubMenu());
	Trace("after owner N and native popup close");
	WaitFrame(1);
	Draw(1);
	Require(!video_root->GetSubMenuOpening() && window->GetGraphicsHost()->GetFocusedComposition() == focused, "Owner submenu access key did not close and restore original display focus");
	AudioFocus();
	focused = window->GetGraphicsHost()->GetFocusedComposition();
	Key(L"!KeyPress:Alt+A");
	auto *audio_root = Commands().GetMenuButton(true);
	Require(audio_root->GetSubMenuOpening(), "Owner Alt+A did not open native Audio popup");
	Trace("before owner L");
	Key(L"!KeyPress:L");
	DrainClose(*audio_root->GetToolstripSubMenu());
	Trace("after owner L and native popup close");
	WaitStart(0, {120, 80});
	StopAudio();
	Require(!audio_root->GetSubMenuOpening() && window->GetGraphicsHost()->GetFocusedComposition() == focused, "Audio access key did not restore original waveform focus");
	VideoFocus();
	focused = window->GetGraphicsHost()->GetFocusedComposition();
	OpenMenu(false);
	auto calls = decode->Calls();
	Key(L"!KeyPress:F6");
	Key(L"!KeyPress:F1");
	Require(video_root->GetSubMenuOpening() && Video().Snapshot().requested_frame == 1 && decode->Calls() == calls && previous->calls == 0, "Owner application/previous-manager shortcut leaked through mouse-open popup");
	Escape();
	DrainClose(*video_root->GetToolstripSubMenu());
	Require(!video_root->GetSubMenuOpening() && window->GetGraphicsHost()->GetFocusedComposition() == focused, "Owner Escape did not close the popup while retaining display focus");
	Key(L"!KeyPress:F6");
	WaitFrame(2);
	Draw(2);
	Require(Video().Snapshot().requested_frame == 2, "Owner shortcut did not resume after popup close");
	Focus(Editor().GetTextEditor());
	focused = window->GetGraphicsHost()->GetFocusedComposition();
	auto text = Editor().GetTextEditor()->GetText();
	auto caret_begin = Editor().GetTextEditor()->GetCaretBegin(), caret_end = Editor().GetTextEditor()->GetCaretEnd();
	OpenMenu(true);
	Key(L"!Type:leak");
	Key(L"!KeyPress:Left");
	Require(Editor().GetTextEditor()->GetText() == text && Editor().GetTextEditor()->GetCaretBegin() == caret_begin && Editor().GetTextEditor()->GetCaretEnd() == caret_end && Audio().Snapshot().loaded, "Popup-owned character or navigation input leaked into the underlying editor");
	Escape();
	DrainClose(*audio_root->GetToolstripSubMenu());
	Require(!audio_root->GetSubMenuOpening() && window->GetGraphicsHost()->GetFocusedComposition() == focused, "Mouse-open Audio Escape did not restore body focus");
	CheckDraft(before);
	Pass("MediaPopupsUseOwnerAltKeysEscapeAndRestoreFocus");
}
void MediaSmoke::Guards() {
	Reset();
	auto before = State();
	auto starts = player->Starts();
	auto calls = decode->Calls();
	auto dialogs_before = dialogs->opens;
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "Could not open scripted Paste Over modal");
	auto *dialog = Editor().GetPasteOverDialog();
	Require(dialog && dialog->IsOpen() && !window->GetEnabled() && Editor().CommandsBlocked(), "Modal authority guard fixture was not active");
	Require(Commands().Execute("audio/play/line") && Commands().Execute("video/frame/next") && Commands().Execute("audio/open") && Commands().Execute("video/open") && Direct(VKEY::KEY_F6), "Known modal commands were not consumed");
	Require(State() == before && player->Starts() == starts && decode->Calls() == calls && dialogs->opens == dialogs_before && !Audio().Snapshot().starting, "Native modal allowed media action or picker");
	// Click the actual modal Cancel button on its owned private-desktop window.
	smoke::OwnedKeyIo modal_io(*dialog->GetWindow());
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	Click(modal_io, dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
	DrainClose(*dialog->GetWindow());
	Require(dialog->IsOpen() && window->GetEnabled() && Editor().CommandsBlocked(), "Modal completion was not held at the pending callback boundary");
	Require(Commands().Execute("audio/play/line") && Commands().Execute("video/frame/next") && Commands().Execute("audio/open") && player->Starts() == starts && decode->Calls() == calls && dialogs->opens == dialogs_before, "Pending modal completion allowed media dispatch");
	queue.Flush();
	Require(!dialog->IsOpen() && !Editor().CommandsBlocked() && State() == before, "Cancelled modal did not retire without document effects");
	dialogs->path = "pending.audio";
	Require(Commands().Execute("audio/open"), "Pending audio Open command unknown");
	auto release = agi::make_scope_exit([&] { open_gate->Release(); });
	open_gate->WaitEntered();
	Require(Audio().Snapshot().opening, "Opening guard has no pending worker");
	OpenMenu(true);
	Require(Commands().GetMenuItem("gacui/audio/cancel-open")->GetEnabled() && !Commands().GetMenuItem("audio/play/line")->GetEnabled() && !Commands().GetMenuItem("gacui/audio/play-applied-line")->GetEnabled(), "Pending-open menu state did not disable audio playback");
	CloseMenu(true);
	auto id = Audio().Snapshot().playback_id;
	Require(Commands().Execute("audio/play/current") && Commands().Execute("audio/play/line") && Commands().Execute("gacui/audio/play-applied-line") && Commands().Execute("video/play") && Commands().Execute("video/play/line") && Audio().Snapshot().playback_id == id && player->Starts() == starts && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "Pending audio replacement allowed old-source or coordinated playback");
	OpenMenu(true);
	Leaf(true, "gacui/audio/cancel-open");
	open_gate->Release();
	queue.Until([&] { return !Audio().Snapshot().opening; });
	Require(Audio().Snapshot().loaded && Audio().Snapshot().path == "controlled.audio" && player->Starts() == starts, "Cancel-open replaced retained source or started audio");
	Draft();
	auto draft_before = State();
	AudioFocus();
	Key(L"!KeyPress:F6");
	WaitStart(starts.size(), {120, 80});
	StopAudio();
	CheckDraft(draft_before);
	Editor().GetStartEditor()->SetText(L"invalid timing");
	auto played = player->Starts();
	Require(!Editor().GetTimingRange() && !Audio().Waveform().Snapshot().range, "Malformed timing draft retained an executable current audio range");
	Require(Commands().Execute("audio/play/line") && Commands().Execute("audio/play/current") && player->Starts() == played && !Audio().Snapshot().starting, "Malformed timing draft started current-range audio");
	Require(State() == draft_before && document.CanUndo() && Editor().HasDraft() && Editor().GetStartEditor()->GetText() == L"invalid timing" && Editor().GetTextEditor()->GetText() == LR"({\alpha&HFF&}draft body)" && Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 1) && Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 4), "Rejected malformed draft action discarded edits or changed history");
	Pass("MediaCommandsRejectModalPendingAndOpeningActions");
}
void MediaSmoke::Lifetime() {
	Reset();
	auto before = State();
	AudioFocus();
	Key(L"!KeyPress:F6");
	WaitStart(0, {80, 160});
	auto starts = player->Starts();
	auto calls = decode->Calls();
	auto *root = Commands().GetMenuButton(true);
	auto *video_root = Commands().GetMenuButton(false);
	OpenMenu(true);
	workspace.reset();
	queue.Flush();
	DrainClose(*root->GetToolstripSubMenu());
	Require(!root->GetSubMenuOpening() && window->GetShortcutKeyManager() == previous, "Destroyed workspace retained popup or failed to restore previous shortcut manager");
	{
		std::scoped_lock lock(player->mutex);
		Require(player->created > 0 && player->created == player->destroyed && !player->wrong_thread, "Destroyed media owner retained a player or used the UI thread for audio output");
	}
	{
		std::scoped_lock lock(decode->mutex);
		Require(decode->created > 0 && decode->created == decode->destroyed, "Destroyed media owner retained a source provider");
	}
	Key(L"!KeyPress:F1");
	Require(previous->calls == 1, "Restored shortcut manager did not receive actual owner-native input");
	Key(L"!KeyPress:F6");
	Key(L"!KeyPress:F7");
	Key(L"!KeyPress:F8");
	Require(State() == before && player->Starts() == starts && decode->Calls() == calls, "Owned input reached destroyed workspace callbacks");
	for (auto const *key : {L"!KeyPress:Alt+A", L"!KeyPress:Alt+V"}) {
		Key(key);
		Require(!root->GetSubMenuOpening() && !video_root->GetSubMenuOpening() && State() == before && player->Starts() == starts && decode->Calls() == calls, "Owner Alt access reached a destroyed menu adapter or reopened its retired popup");
		Escape();
	}
	Pass("MediaCommandsRestoreManagersAndRevokeDestroyedOwners");
}
void MediaSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create media-command smoke report");
	smoke::RequireIsolatedKeyDesktop();
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Media-command runtime failed: " + error);
	// Command scenarios open video and audio independently; linked-open behavior is covered by media_workflow.
	OPT_SET("Video/Open Audio")->SetBool(false);
	// Empty committed text keeps the independent solid-color video oracle clear
	// of subtitle glyphs. Live text uses transparent ASS glyphs in these transport tests;
	// the workspace/real-media suites independently assert visible live overlays.
	std::ofstream("media-commands.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 64\nPlayResY: 32\n[Events]\nDialogue: 0,0:00:00.08,0:00:00.24,Default,,0,0,0,,\n";
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			phase = "context/remapping";
			ContextAndRemapping();
			phase = "native focus/text";
			FocusAndText();
			phase = "audio ranges/video steps";
			RangesAndSteps();
			phase = "default dialogue keys";
			DefaultDialogueKeys();
			phase = "native menus/live state";
			NativeMenus();
			phase = "owner popup keyboard";
			PopupKeyboard();
			phase = "modal/opening guards";
			Guards();
			phase = "owner lifetime";
			Lifetime();
			Require(errors.empty(), "Media smoke reported an error: " + (errors.empty() ? std::string{} : errors.front()));
			completed = true;
		}
		catch (...) {
			failure = phase + ": " + Describe(std::current_exception());
			if (open_gate)
				open_gate->Release();
			loader.CancelAndWait();
			io.reset();
			workspace.reset();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Media-command smoke closed before completion");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		MediaSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("media-commands-result.txt", std::ios::app) << "STATUS failed\n"
																  << Describe(std::current_exception()) << '\n';
	}
}
