#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "audio_provider_factory.h"
#include "include/aegisub/audio_player.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "skia/audio/skia_audio_presenter.h"
#include "ui/gacui/audio_skia_view.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/native_bitmaps.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_layout.h"
#include "ui_timer.h"
#include "video_provider_manager.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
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
constexpr int SampleRate = 48000;
constexpr int TotalSamples = 96000;
constexpr int BlockSamples = 64;
void Require(bool condition, std::string_view reason) {
	if (!condition)
		throw std::runtime_error(std::string(reason));
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& value) {
		return value.GetMessage();
	}
	catch (std::exception const& value) {
		return value.what();
	}
	catch (...) {
		return "Unexpected real-media workflow exception";
	}
}
GuiLabel *VisibleLabel(GuiControl& root, std::string_view text) {
	if (!root.GetVisible())
		return nullptr;
	if (auto *label = dynamic_cast<GuiLabel *>(&root)) {
		auto value = vl::wtou8(label->GetText());
		std::string_view bytes(reinterpret_cast<char const *>(value.Buffer()), static_cast<std::size_t>(value.Length()));
		if (bytes.find(text) != std::string_view::npos)
			return label;
	}
	for (vl::vint index = 0; index < root.GetChildrenCount(); ++index)
		if (auto *label = VisibleLabel(*root.GetChild(index), text))
			return label;
	return nullptr;
}
class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();
	std::thread::id watched;
	std::size_t watched_posts = 0;

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](agi::dispatch::Thunk task) {
            { std::scoped_lock lock(mutex); pending.push_back(std::move(task)); if (std::this_thread::get_id() == watched) ++watched_posts; }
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
	void Watch(std::thread::id thread) {
		std::scoped_lock lock(mutex);
		watched = thread;
		watched_posts = 0;
	}
	void WaitWatchedPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(15), [&] { return watched_posts > 0; }), "The actual PCM player worker did not queue its playback publication");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(20);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Real-media transition timed out");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Real-media callbacks exceeded the total deadline");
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
		Require(changed.wait_for(lock, std::chrono::seconds(15), [&] { return released; }), "Prepared real-provider gate timed out");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(15), [&] { return entered; }), "Real provider never reached its prepared-open gate");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
};
struct OpenGates {
	std::mutex mutex;
	std::shared_ptr<Gate> audio, video;
	std::atomic<int> opened_audio = 0, opened_video = 0;
	std::atomic<int> attempted_audio = 0, attempted_video = 0;
	std::shared_ptr<Gate> Arm(bool for_audio) {
		std::scoped_lock lock(mutex);
		return (for_audio ? audio : video) = std::make_shared<Gate>();
	}
	void Prepared(bool for_audio, agi::BackgroundRunner *runner) {
		if (for_audio)
			++opened_audio;
		else
			++opened_video;
		std::shared_ptr<Gate> gate;
		{
			std::scoped_lock lock(mutex);
			gate = std::exchange(for_audio ? audio : video, {});
		}
		if (gate)
			runner->Run([&](agi::ProgressSink *progress) {
				gate->Enter();
				if (progress->IsCancelled())
					throw agi::UserCancelException("Real-provider prepared open cancelled");
			});
	}
};
struct SampleBlock {
	int64_t first;
	std::array<int16_t, BlockSamples> samples{};
};
struct PlayedRange {
	int player;
	int64_t first, count;
	std::array<SampleBlock, 3> blocks;
};
struct PcmControl {
	std::mutex mutex;
	std::condition_variable changed;
	std::vector<PlayedRange> ranges;
	std::atomic<int> created = 0, destroyed = 0, stops = 0;
	std::atomic<int64_t> position = 0;
	std::atomic<bool> wrong_thread = false, playing = false;
	std::thread::id ui = std::this_thread::get_id();
	std::thread::id worker;
	std::thread::id Worker() {
		std::scoped_lock lock(mutex);
		return worker;
	}
	std::vector<PlayedRange> Ranges() {
		std::scoped_lock lock(mutex);
		return ranges;
	}
	void WaitRanges(std::size_t count) {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(15), [&] { return ranges.size() >= count; }), "Silent sink did not read the real decoded PCM before deadline");
	}
};
class PcmSink final : public AudioPlayer {
	std::shared_ptr<PcmControl> control;
	std::thread::id owner = std::this_thread::get_id();
	int identity;
	bool playing = false;
	int64_t end = 0;
	void CheckThread() {
		if (owner == control->ui || std::this_thread::get_id() != owner)
			control->wrong_thread = true;
	}

	public:
	PcmSink(agi::AudioProvider *provider, std::shared_ptr<PcmControl> value) : AudioPlayer(provider), control(std::move(value)), identity(++control->created) {
		CheckThread();
		{
			std::scoped_lock lock(control->mutex);
			control->worker = owner;
		}
		Require(provider->GetSampleRate() == SampleRate && provider->GetChannels() == 1 && provider->GetBytesPerSample() == 2 && !provider->AreSamplesFloat() && provider->GetNumSamples() == TotalSamples, "Real workflow sink received unexpected PCM format");
	}
	~PcmSink() override {
		CheckThread();
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Workflow bypassed cancellable output"); }
	void PlayWithCancellation(int64_t first, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		Require(first >= 0 && count >= BlockSamples * 2 && first + count <= TotalSamples, "Workflow requested an invalid real PCM range");
		PlayedRange range{.player = identity, .first = first, .count = count, .blocks = {}};
		auto starts = std::array<int64_t, 3>{first, first + count / 2, first + count - BlockSamples};
		for (std::size_t i = 0; i < starts.size(); ++i) {
			if (stop.stop_requested())
				return;
			range.blocks[i].first = starts[i];
			// This is the accepted factory provider, not generated/silent samples.
			provider->GetAudioChecked(range.blocks[i].samples.data(), starts[i], BlockSamples);
		}
		if (stop.stop_requested())
			return;
		playing = true;
		end = first + count;
		control->position = first;
		control->playing = true;
		{
			std::scoped_lock lock(control->mutex);
			control->ranges.push_back(range);
		}
		control->changed.notify_all();
	}
	void Stop() override {
		CheckThread();
		playing = false;
		control->playing = false;
		++control->stops;
	}
	bool IsPlaying() override {
		CheckThread();
		return playing;
	}
	int64_t GetCurrentPosition() override {
		CheckThread();
		return control->position;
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
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	int audio_file_requests = 0;
	bool expect_associated_unload = false;
	int associated_unload_requests = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		if (request.option_name == "Path/Last/Audio")
			++audio_file_requests;
		return path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected workflow multiple-file chooser"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected workflow save chooser"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected workflow directory chooser"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(expect_associated_unload && request.title == "(Un)Load files?" &&
					request.buttons == agi::InteractionButtons::YesNo && request.icon == agi::InteractionIcon::Question &&
					request.message == "Do you want to load/unload the associated files?\n\nUnload audio\nUnload video",
				"Media workflow received an unexpected interaction: " + request.title + ": " + request.message);
		expect_associated_unload = false;
		++associated_unload_requests;
		return agi::InteractionResult::No;
	}
};
class Clipboard final : public RowClipboard {
	public:
	bool allow_write = false;
	int writes = 0;
	aegisub::subtitle_clipboard::Data data;
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Workflow unexpectedly read clipboard"); }
	void Write(aegisub::subtitle_clipboard::Data const& value) override {
		if (!allow_write)
			throw std::runtime_error("Workflow unexpectedly wrote clipboard");
		data = value;
		++writes;
	}
};
class PreviousManager final : public GuiShortcutKeyManager {
	public:
	int calls = 0;
	bool Execute(NativeWindowKeyInfo const& key) override {
		if (key.code == VKEY::KEY_F1) {
			++calls;
			return true;
		}
		return GuiShortcutKeyManager::Execute(key);
	}
};
struct Row {
	int id, first, last;
	std::string text;
	bool operator==(Row const&) const = default;
};
struct EditorState {
	std::vector<Row> rows;
	std::uint64_t revision;
	int active;
	std::vector<int> selected;
	bool undo, redo, draft, modified;
	vl::WString body, first, last;
	TextPos begin, end;
	bool operator==(EditorState const&) const = default;
};
constexpr auto EditedShape = LR"({\an7\pos(220,20)\bord0\shad0\c&H0000FF&\p1}m 0 0 l 60 0 60 40 0 40)";
std::array<unsigned char, 4> Color(int frame, bool replacement) {
	return replacement ? std::array<unsigned char, 4>{static_cast<unsigned char>(220 - 2 * frame), static_cast<unsigned char>(160 - frame), static_cast<unsigned char>(30 + 2 * frame), 255}
					   : std::array<unsigned char, 4>{static_cast<unsigned char>(20 + 3 * frame), static_cast<unsigned char>(40 + 2 * frame), static_cast<unsigned char>(80 + frame), 255};
}
std::vector<unsigned char> SourceViewportPixels(std::vector<unsigned char> const& pixels, aegisub::gacui::CompositedVideoSurfaceSnapshot const& surface) {
	auto const& viewport = surface.viewport;
	Require(surface.width > 0 && surface.height > 0 && pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 &&
				viewport.x >= 0 && viewport.y >= 0 && viewport.width > 0 && viewport.height > 0 && viewport.x + viewport.width <= surface.width &&
				viewport.y + viewport.height <= surface.height,
			"Complete source viewport does not lie inside its actual composited RGBA frame");
	std::vector<unsigned char> result;
	result.reserve(static_cast<std::size_t>(viewport.width) * viewport.height * 4);
	auto const first_row = surface.height - viewport.y - viewport.height;
	for (int row = 0; row < viewport.height; ++row) {
		auto const offset = (static_cast<std::size_t>(first_row + row) * surface.width + viewport.x) * 4;
		result.insert(result.end(), pixels.begin() + offset, pixels.begin() + offset + static_cast<std::size_t>(viewport.width) * 4);
	}
	return result;
}

class WorkflowSmoke {
	std::ofstream report{"media-workflow-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<Clipboard> row_clipboard = std::make_shared<Clipboard>();
	std::shared_ptr<PcmControl> pcm = std::make_shared<PcmControl>();
	std::shared_ptr<OpenGates> gates = std::make_shared<OpenGates>();
	Clock::time_point now = Clock::now();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::unique_ptr<smoke::OwnedKeyIo> io;
	PreviousManager *previous = nullptr;
	std::vector<std::string> errors;
	std::string phase, failure;
	bool completed = false;
	auto& Video() { return workspace->Video(); }
	auto& Audio() { return workspace->Audio(); }
	auto& Editor() { return workspace->Editor(); }
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Mouse(GuiGraphicsComposition *composition, wchar_t const *action, int x, int y) {
		auto origin = composition->GetGlobalBounds().LeftTop();
		io->Run(vl::WString(action) + vl::itow(origin.x + x) + L"," + vl::itow(origin.y + y));
	}
	bool NativeMediaAction(GuiButton *button) {
		std::string_view command;
		bool audio_menu = true;
		for (auto const& [action, name] : std::array<std::pair<aegisub::gacui::AudioAction, char const *>, 3>{{{aegisub::gacui::AudioAction::Open, "audio/open"}, {aegisub::gacui::AudioAction::Close, "audio/close"}, {aegisub::gacui::AudioAction::CancelOpen, "gacui/audio/cancel-open"}}})
			if (button == Audio().GetButton(action))
				command = name;
		if (button == Video().GetButton(VideoAction::CancelOpen)) {
			Require(workspace->MediaCommands().Execute("gacui/video/cancel-open"), "Video cancellation command is not registered");
			return true;
		}
		if (button == Video().GetButton(VideoAction::Previous) || button == Video().GetButton(VideoAction::Next)) {
			aegisub::gacui::smoke::OwnedKeyIo video_io(Video().GetWindow());
			auto const bounds = Video().GetDisplayComposition()->GetGlobalBounds();
			Require(Video().Snapshot().loaded && bounds.Width() > 0 && bounds.Height() > 0, "Native video stepping requires a loaded visible display");
			video_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			Require(workspace->MediaCommands().KeyboardContext() == "Video", "Native video stepping did not acquire Video context");
			video_io.Run(button == Video().GetButton(VideoAction::Next) ? L"!KeyPress:Right" : L"!KeyPress:Left");
			return true;
		}
		for (auto const& [action, name] : std::array<std::pair<VideoAction, char const *>, 2>{{{VideoAction::Open, "video/open"}, {VideoAction::Close, "video/close"}}})
			if (button == Video().GetButton(action)) {
				command = name;
				audio_menu = false;
			}
		if (command.empty())
			return false;
		workspace->MediaCommands().RefreshState();
		auto *owner = workspace->MediaCommands().GetMenuButton(audio_menu);
		auto click = [](aegisub::gacui::smoke::OwnedKeyIo& target, GuiControl *control) {
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && control->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
					"A native media menu control is hidden, empty or disabled");
			target.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		window->ForceCalculateSizeImmediately();
		click(*io, owner);
		Require(owner->GetSubMenuOpening(), "Native media-menu input did not open its popup");
		auto *popup = owner->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto *item = workspace->MediaCommands().GetMenuItem(std::string(command));
		Require(item && item->GetRelatedControlHost() == popup, "A media action is not a leaf in its native popup");
		aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
		click(popup_io, item);
		if (auto *native = popup->GetNativeWindow()) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Media-popup close exceeded its finite bound");
		}
		Require(!owner->GetSubMenuOpening(), "Native media action did not close its popup");
		return true;
	}
	void Click(GuiButton *button) {
		if (NativeMediaAction(button))
			return;
		Require(button->GetEnabled() && button->GetVisible(), "Required real-workflow button is unavailable");
		if (auto *popup = dynamic_cast<GuiToolstripMenu *>(button->GetRelatedControlHost())) {
			WorkspaceLayout *layout = nullptr;
			for (GuiControl *control = Editor().GetTextEditor(); control && !layout; control = control->GetParent())
				layout = dynamic_cast<WorkspaceLayout *>(control);
			Require(layout, "Editor menu has no generated workspace layout");
			GuiToolstripButton *root_menu = nullptr;
			for (auto const& [name, item] : layout->GetMenuView().top_level) {
				if (item->GetToolstripSubMenu() == popup)
					root_menu = item;
				for (auto *control : item->GetToolstripSubMenu()->GetToolstripItems())
					if (auto *child = dynamic_cast<GuiToolstripButton *>(control); child && child->GetToolstripSubMenu() == popup)
						root_menu = item;
			}
			Require(root_menu, "Editor action is not owned by a native workspace menu");
			Click(root_menu);
			Require(root_menu->GetSubMenuOpening(), "Native workspace-menu input did not open its popup");
			auto *root_popup = root_menu->GetToolstripSubMenu();
			root_popup->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::OwnedKeyIo root_io(*root_popup);
			if (popup != root_popup) {
				GuiToolstripButton *owner = nullptr;
				for (auto *control : root_popup->GetToolstripItems()) {
					auto *item = dynamic_cast<GuiToolstripButton *>(control);
					if (item && item->GetToolstripSubMenu() == popup)
						owner = item;
				}
				Require(owner && owner->GetEnabled(), "The editor menu action has no actionable workspace-menu owner");
				auto bounds = owner->GetBoundsComposition()->GetGlobalBounds();
				root_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				Require(owner->GetSubMenuOpening(), "Native workspace-menu input did not open its nested popup");
			}
			popup->ForceCalculateSizeImmediately();
			auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
			Require(button->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
					"Native editor menu input addressed a hidden or empty item");
			aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
			popup_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			for (auto *closed : {popup, root_popup}) {
				if (auto *native = closed->GetNativeWindow()) {
					auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
					MSG message{};
					for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
						DispatchMessageW(&message);
					Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Workspace-popup close exceeded its finite bound");
				}
			}
			Require(!root_menu->GetSubMenuOpening(), "Native editor menu action did not close its workspace popup");
			return;
		}
		auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
		Mouse(button->GetBoundsComposition(), L"!LeftClick:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
	}
	// The Windows button class pairs the second press, which is what the colour
	// buttons read as "sample this colour from the video".
	void DoubleClick(GuiButton *button) {
		Require(button->GetEnabled() && button->GetVisible(), "Required real-workflow colour button is unavailable");
		auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
		Mouse(button->GetBoundsComposition(), L"!LeftDbClick:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
	}
	[[nodiscard]] std::string StatusText() {
		auto value = vl::wtou8(Editor().GetStatusLabel()->GetText());
		return {reinterpret_cast<char const *>(value.Buffer()), static_cast<std::size_t>(value.Length())};
	}
	void Focus(GuiControl *control) { Require(window->GetGraphicsHost()->SetFocus(control->GetFocusableComposition()), "Cannot focus owned workflow control"); }
	void MakeHost();
	EditorState State();
	void SelectProvider(bool audio, std::string const& name);
	void Open(bool audio, char const *path, bool succeed = true);
	void CheckProvider(bool audio, char const *name, char const *path, std::string_view checkpoint = {});
	void CheckAudioView();
	void WaitFrame(int frame, std::uint64_t after = 0);
	std::vector<unsigned char> Draw(int frame, bool replacement = false);
	void Pixel(std::vector<unsigned char> const& pixels, int source_x, int source_y, std::array<unsigned char, 4> expected);
	void CheckPcm(std::size_t before, int64_t first, int64_t count, bool replacement = false);
	void WaitStopped();
	void Stop();
	void PlayLine(bool video_replacement = false, bool audio_replacement = false);
	void Advance(int milliseconds, int frame, bool replacement = false);
	void SameFile();
	void MultiTrack();
	void RowAndEdit();
	void NativeRange();
	void Replacement();
	void TimeInput();
	void TimeClipboard();
	void UiAlignment();
	void StatusEvidence(WorkspaceLayout& layout, std::string const& name);
	void StatusWorkflow(WorkspaceLayout& layout);
	void ColorPick();
	void Shutdown();

	public:
	~WorkflowSmoke() {
		loader.CancelAndWait();
		io.reset();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};
void WorkflowSmoke::MakeHost() {
	document.Load("workflow.ass");
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1400, 1040));
	previous = new PreviousManager;
	window->SetShortcutKeyManager(previous);
	// These delegates are identical to the session defaults. The only extra
	// boundary is a one-shot gate after a real provider has opened successfully.
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, [control = gates](auto const& request, agi::BackgroundRunner *runner, agi::NotificationSink& notifications, auto choices) {
            ++control->attempted_audio;
			auto provider = request.preferred_provider && !request.preferred_provider->empty()
								? GetAudioProvider(request.path, *request.preferred_provider, *config::path, runner, notifications, std::move(choices))
								: GetAudioProvider(request.path, *config::path, runner, notifications, std::move(choices));
			control->Prepared(true, runner); return provider; }, [control = pcm](agi::AudioProvider *source) { return std::make_unique<PcmSink>(source, control); }, [control = gates](auto const& request, agi::BackgroundRunner *runner, auto choices) {
            ++control->attempted_video;
            auto provider = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix, request.preferred_provider.value_or(""), runner, std::move(choices));
            control->Prepared(false, runner); return provider; }, [this] { return now; }, std::make_shared<ManualTimers>(), row_clipboard);
	workspace->SetAutomaticSceneChangeEnabled(false);
	workspace->SetDisplayMode(true, true);
	io = std::make_unique<smoke::OwnedKeyIo>(*window);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
}
EditorState WorkflowSmoke::State() {
	std::vector<Row> rows;
	for (auto const& line : document.ReadOnlyFile()->Events)
		rows.push_back({.id = line.Id, .first = line.Start.GetMillisecond(), .last = line.End.GetMillisecond(), .text = line.Text.get()});
	return {.rows = std::move(rows), .revision = document.Revision(), .active = document.ActiveRow(), .selected = document.SelectedRows(), .undo = document.CanUndo(), .redo = document.CanRedo(), .draft = Editor().HasDraft(), .modified = document.IsModified(), .body = Editor().GetTextEditor()->GetText(), .first = Editor().GetStartEditor()->GetText(), .last = Editor().GetEndEditor()->GetText(), .begin = Editor().GetTextEditor()->GetCaretBegin(), .end = Editor().GetTextEditor()->GetCaretEnd()};
}
void WorkflowSmoke::SelectProvider(bool audio, std::string const& name) {
	auto catalog = audio ? GetAudioProviderCatalog() : VideoProviderFactory::GetCatalog();
	int selected = -1, index = 1;
	for (auto const& entry : catalog.providers) {
		if (entry.hidden)
			continue;
		if (entry.name == name) {
			Require(entry.available, "Required real provider is unavailable: " + name);
			selected = index;
		}
		++index;
	}
	Require(selected >= 1, "Required real provider is not registered: " + name);
	OPT_SET(audio ? "Audio/Provider" : "Video/Provider")->SetString(name);
}
void WorkflowSmoke::Open(bool audio, char const *path, bool succeed) {
	dialogs->path = path;
	auto before_errors = errors.size();
	auto attempted = audio ? gates->attempted_audio.load() : gates->attempted_video.load();
	auto opened = audio ? gates->opened_audio.load() : gates->opened_video.load();
	Click(audio ? Audio().GetButton(AudioAction::Open) : Video().GetButton(VideoAction::Open));
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0, "Choosing a nonempty media path did not immediately revoke coordinated playback");
	queue.Until([&] { return audio ? !Audio().Snapshot().opening : !Video().Snapshot().opening; });
	auto const& result = audio ? Audio().Snapshot().last_open : Video().Snapshot().last_open;
	Require(result.opened == succeed, "Real file open outcome did not match expectation: " + result.error);
	std::string error_detail;
	for (std::size_t index = before_errors; index < errors.size(); ++index)
		error_detail += " [" + errors[index] + "]";
	Require(errors.size() == before_errors,
			"Real file open reported an unexpected number of errors: audio=" + std::to_string(audio) +
				" path=" + path + " opened=" + std::to_string(result.opened) + " selected=" + result.selected_provider +
				" before=" + std::to_string(before_errors) + " after=" + std::to_string(errors.size()) +
				" result_error=" + result.error + error_detail);
	if (!succeed) {
		using aegisub::media_open::OpenStatus;
		bool const data_failure = result.status == OpenStatus::Error || result.status == OpenStatus::NotSupported || result.status == OpenStatus::NoMedia;
		// Asynchronous media failures belong to the session and its activity
		// label, not the workspace's unexpected-exception callback.
		Require(data_failure && !result.error.empty() && result.selected_provider.empty() &&
					(audio ? gates->attempted_audio.load() : gates->attempted_video.load()) == attempted + 1 &&
					(audio ? gates->opened_audio.load() : gates->opened_video.load()) == opened &&
					VisibleLabel(*window, result.error),
				"Corrupt real container did not fail its factory and reach a visible activity error");
	}
	if (succeed && audio)
		queue.Until([&] { return Audio().Snapshot().decoded_samples == TotalSamples; });
	if (succeed && !audio) {
		queue.Until([&] { return Video().Snapshot().displayed_frame >= 0 && !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
	}
}
void WorkflowSmoke::CheckProvider(bool audio, char const *name, char const *path, std::string_view checkpoint) {
	auto const& audio_state = Audio().Snapshot();
	auto const& video_state = Video().Snapshot();
	auto const& result = audio ? audio_state.last_open : video_state.last_open;
	auto const& selected = audio ? audio_state.selected_provider : video_state.selected_provider;
	auto const& filename = audio ? audio_state.path : video_state.path;
	bool const matches = result.opened && filename == path && selected == name && result.selected_provider == name &&
						 result.provider_report.selected_provider == name && result.provider_report.preferred_provider == name &&
						 !aegisub::provider_selection_diagnostics::UsedFallback(result.provider_report);
	if (!checkpoint.empty()) {
		auto session_identity = [](auto const& state) {
			auto const& open = state.last_open;
			auto const& report = open.provider_report;
			json::Array attempts;
			for (auto const& attempt : report.attempts) {
				json::Object entry;
				entry["provider"] = attempt.provider_name;
				entry["outcome"] = attempt.outcome;
				entry["detail"] = attempt.detail;
				attempts.emplace_back(std::move(entry));
			}
			json::Object selection;
			selection["preferred_provider"] = report.preferred_provider;
			selection["selected_provider"] = report.selected_provider;
			selection["used_fallback"] = aegisub::provider_selection_diagnostics::UsedFallback(report);
			selection["attempts"] = std::move(attempts);
			json::Object last_open;
			last_open["opened"] = open.opened;
			last_open["status"] = static_cast<json::Integer>(open.status);
			last_open["selected_provider"] = open.selected_provider;
			last_open["error"] = open.error;
			last_open["provider_report"] = std::move(selection);
			json::Object identity;
			identity["path"] = agi::fs::PathToGenericString(state.path);
			identity["opening_path"] = agi::fs::PathToGenericString(state.opening_path);
			identity["loaded"] = state.loaded;
			identity["opening"] = state.opening;
			identity["open_revision"] = static_cast<json::Integer>(state.open_revision);
			identity["source_generation"] = static_cast<json::Integer>(state.source_generation);
			identity["selected_provider"] = state.selected_provider;
			identity["last_open"] = std::move(last_open);
			return identity;
		};
		json::Object receipt;
		receipt["checkpoint"] = std::string(checkpoint);
		receipt["checked_session"] = audio ? "audio" : "video";
		receipt["expected_path"] = path;
		receipt["expected_provider"] = name;
		receipt["matches"] = matches;
		receipt["audio_factory_attempts"] = gates->attempted_audio.load();
		receipt["audio_decoded_samples"] = static_cast<json::Integer>(audio_state.decoded_samples);
		receipt["audio"] = session_identity(audio_state);
		receipt["video"] = session_identity(video_state);
		// Close the receipt before the assertion can unwind the workspace.
		std::ofstream output("same-file-provider-" + std::string(checkpoint) + ".json", std::ios::binary);
		agi::JsonWriter::Write(receipt, output);
		output << '\n';
		output.close();
		Require(!output.fail(), "Cannot retain same-file provider receipt");
	}
	Require(matches, std::string(audio ? "Audio" : "Video") + " provider check expected " + name + " on " + path + ", got " + selected + " on " + filename.string() +
				" (opened=" + std::to_string(result.opened) + ", preferred=" + result.provider_report.preferred_provider + ", error=" + result.error + ")");
	Require(std::ranges::any_of(result.provider_report.attempts, [&](auto const& attempt) { return attempt.provider_name == name && attempt.outcome == "opened"; }), "Selected provider has no successful real factory attempt");
	if (audio)
		Require(Audio().Snapshot().sample_rate == SampleRate && Audio().Snapshot().total_samples == TotalSamples && Audio().Snapshot().decoded_samples == TotalSamples && Audio().Snapshot().storage_kind == "memory" && Audio().UsesSkiaAudio(), "Same-file audio metadata, default RAM cache readiness or configured Skia host differs from contract");
	else {
		Require(Video().Snapshot().width == 320 && Video().Snapshot().height == 180 && Video().Snapshot().frame_count == 50 && Video().Snapshot().summary.timecodes.TimeAtFrame(50) == 2000, "Same-file video metadata differs from contract");
		auto *video_pane = Video().GetButton(VideoAction::Open)->GetParent();
		Require(video_pane && !VisibleLabel(*video_pane, std::string("Loaded ") + path + " | " + name) &&
					!VisibleLabel(*video_pane, "Select a provider and open a video."),
				"The settled workspace video pane retained redundant source/provider information");
		// Scrollbar visibility can change before the rail's width is recomputed.
		auto settled = std::make_shared<bool>(false);
		auto *graphics = window->GetGraphicsHost();
		graphics->InvokeAfterRendering([settled] { *settled = true; });
		graphics->RequestRender();
		auto const layout_deadline = Clock::now() + std::chrono::seconds(5);
		for (int pass = 0; pass < 8 && !*settled && Clock::now() < layout_deadline; ++pass) {
			smoke::FlushOwnedWindowTasks(*window, smoke::RequireIsolatedKeyDesktop, layout_deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		Require(*settled && Clock::now() < layout_deadline, "The real-media rail never reached the host's completed render boundary");
		auto const pane_bounds = video_pane->GetContainerComposition()->GetGlobalBounds();
		auto const display_bounds = Video().GetDisplayComposition()->GetGlobalBounds();
		WorkspaceLayout *owner = nullptr;
		for (auto *control = video_pane; control && !owner; control = control->GetParent())
			owner = dynamic_cast<WorkspaceLayout *>(control);
		Require(owner, "Settled video header acceptance has no generated workspace layout");
		auto const panel = owner->GetVideoPanelView();
		Require(panel.image_scroll && panel.tracks && panel.activity && !panel.tracks->GetVisible() && !panel.activity->GetVisible(),
				"Settled XML video track or activity header still consumes image viewport space");
		auto *native = window->GetNativeWindow();
		Require(native && native->IsVisible() && &Video().GetWindow() == window.get() && panel.image_scroll->GetRelatedControlHost() == window.get(),
				"Settled video is not in the workflow's native workspace window");
		std::array ordered{panel.visual_tools[0], panel.visual_tools[1], panel.visual_tools[3], panel.visual_tools[4], panel.visual_tools[5],
						   panel.visual_tools[2], panel.visual_tools[7], panel.visual_tools[6], panel.visual_tools[8], panel.motion_track, panel.geometry_linking};
		GuiScrollContainer *rail = nullptr;
		for (auto *control = ordered.front() ? ordered.front()->GetParent() : nullptr; control && control != panel.content; control = control->GetParent()) {
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control)) {
				rail = scroll;
				break;
			}
		}
		Require(rail && rail != panel.image_scroll && rail->GetRelatedControlHost() == window.get(),
				"The settled visual toolbar lost its independent native scroll host");
		auto *rail_clip = rail->TypedControlTemplateObject(true)->GetContainerComposition();
		auto const rail_bounds = rail->GetBoundsComposition()->GetGlobalBounds();
		auto const clip_bounds = rail_clip->GetGlobalBounds();
		auto const content_bounds = rail->GetContainerComposition()->GetGlobalBounds();
		auto const viewport_bounds = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
		auto const rail_position = rail->GetViewPosition();
		auto const image_position = panel.image_scroll->GetViewPosition();
		auto const native_client = native->GetClientSize();
		auto in_native_client = [&](Rect bounds) {
			auto const first = native->Convert(bounds.LeftTop());
			auto const last = native->Convert(Point(bounds.x2, bounds.y2));
			return first.x.value >= 0 && first.y.value >= 0 && last.x.value <= native_client.x.value && last.y.value <= native_client.y.value;
		};
		constexpr vl::vint gap = 2; // EazyLayout padding between adjacent items.
		auto const collapsed_header_origin = pane_bounds.y1 + 3 + 2; // Table inset and padding after the collapsed row.
		Require(pane_bounds.Contains(rail_bounds) && pane_bounds.Contains(viewport_bounds) && rail_bounds.x1 == pane_bounds.x1 + 3 &&
					rail_bounds.y1 == collapsed_header_origin && viewport_bounds.y1 == rail_bounds.y1 && rail_bounds.y2 == viewport_bounds.y2 &&
					viewport_bounds.x1 == rail_bounds.x2 + gap && in_native_client(rail_bounds) && in_native_client(viewport_bounds),
				"Settled XML video header or gap between the rail and image viewport differs from the declared layout");
		Require(rail_bounds.Contains(clip_bounds) && clip_bounds.x1 == rail_bounds.x1 + 1 && clip_bounds.y1 == rail_bounds.y1 + 1 &&
					rail_position == Point{} && content_bounds.LeftTop() == clip_bounds.LeftTop(),
				"Tool rail content did not follow its one-DIP scroll border and initial view position");
		auto *scrollbar = rail->GetVerticalScroll();
		auto const overflow = content_bounds.Height() - clip_bounds.Height();
		Require(overflow >= 0 && scrollbar && (overflow == 0 ? !scrollbar->GetEnabled() :
					 scrollbar->GetVisible() && scrollbar->GetEnabled() && scrollbar->GetPageSize() == clip_bounds.Height() &&
					 scrollbar->GetTotalSize() == content_bounds.Height()),
				"The settled rail scrollbar does not cover the actual content overflow");
		auto const extent = ToolbarIconSize() + 2 * 4; // Toolbar buttons reserve four DIP on each side of the icon.
		auto check_slot = [&](GuiSelectableButton *button) {
			Require(button && button->GetVisible() && button->GetRelatedControlHost() == window.get(),
					"The settled visual toolbar lost a declared XML command or its native owner");
			auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
			Require(content_bounds.Contains(bounds) && bounds.x1 == content_bounds.x1 && bounds.Width() == extent && bounds.Height() == extent,
					"Settled visual rail button does not match the configured " + std::to_string(extent) + "-DIP slot");
			return bounds;
		};
		auto next_y = content_bounds.y1;
		for (auto *button : ordered) {
			if (button == panel.geometry_linking)
				next_y += 4 + gap; // The four-DIP separator occupies its own row.
			auto const bounds = check_slot(button);
			Require(bounds.y1 == next_y, "Settled XML visual tools lost their declared order or spacing");
			if (button == ordered.front())
				Require(clip_bounds.Contains(bounds), "The first visual tool is clipped at the initial scroll position");
			next_y = bounds.y2 + gap;
		}
		bool const drag = Video().GetVisualTool() == VideoVisualTool::Drag;
		Require(panel.visual_move && panel.visual_move->GetRelatedControlHost() == window.get() && panel.visual_move->GetVisible() == drag,
				"The Drag-only position/move subtool has incorrect visibility or native ownership");
		if (drag) {
			auto const bounds = check_slot(panel.visual_move);
			// The two hidden Normalize buttons retain their bottom slots.
			Require(bounds.y1 >= next_y && bounds.y2 + 2 * (extent + gap) == content_bounds.y2,
					"The Drag position/move subtool did not occupy the separate bottom group of the left rail");
		}
		auto require_reachable = [&](GuiSelectableButton *button) {
			auto *composition = button->GetBoundsComposition();
			auto bounds = composition->GetGlobalBounds();
			// A valid scroll rail can hold more buttons than fit in one viewport.
			auto const clip = rail_clip->GetGlobalBounds();
			if (!clip.Contains(bounds)) {
				auto position = rail->GetViewPosition();
				position.y += bounds.y1 - clip.y1;
				rail->SetViewPosition(position);
				window->ForceCalculateSizeImmediately();
				bounds = composition->GetGlobalBounds();
			}
			Require(window->GetNativeWindow() == native && composition->GetRelatedControlHost() == window.get() && composition->GetEventuallyVisible() &&
						rail_clip->GetGlobalBounds().Contains(bounds),
					"Visual rail button cannot be revealed in its original native host");
			bool owned = false;
			for (auto *parent = composition->GetParent(); parent; parent = parent->GetParent()) {
				owned = owned || parent == rail_clip;
				Require(parent->GetVisible() && parent->GetGlobalBounds().Contains(bounds), "Revealed visual rail button is clipped by an ancestor");
			}
			Require(owned, "Revealed visual rail button is outside its declared scroll host");
			Require(native->GetClientSize() == native_client && in_native_client(bounds),
					"Revealed visual rail button changed or was clipped by the native client");
		};
		for (auto *button : ordered)
			require_reachable(button);
		if (drag)
			require_reachable(panel.visual_move);
		if (rail->GetViewPosition() != rail_position) {
			rail->SetViewPosition(rail_position);
			window->ForceCalculateSizeImmediately();
		}
		Require(rail->GetViewPosition() == rail_position && window->GetNativeWindow() == native && &Video().GetWindow() == window.get() &&
					panel.image_scroll->GetViewPosition() == image_position && panel.image_scroll->GetBoundsComposition()->GetGlobalBounds() == viewport_bounds &&
					Video().GetDisplayComposition()->GetGlobalBounds() == display_bounds,
				"Checking the visual rail changed the settled video host or image viewport");
		Require(display_bounds.x1 == viewport_bounds.x1 + 1 && display_bounds.y1 == viewport_bounds.y1 + 1,
				"Actual video image does not follow the scroll viewport's one-DIP content border");
		std::ofstream header("video-header-geometry.tsv", std::ios::app);
		header << path << '\t' << name << '\t' << pane_bounds.y1 << '\t' << viewport_bounds.y1 << '\t' << display_bounds.y1
			   << '\t' << panel.tracks->GetVisible() << '\t' << panel.activity->GetVisible() << '\t' << collapsed_header_origin << '\t' << rail_bounds.x2 << '\t' << viewport_bounds.x1
			   << '\t' << drag << '\t' << extent << '\t' << clip_bounds.x1 << '\t' << clip_bounds.y1 << '\n';
		Require(static_cast<bool>(header), "Settled video header geometry artifact was not written");
	}
}
void WorkflowSmoke::CheckAudioView() {
	io->Run(L"!MouseMove:1,1");
	Audio().Waveform().SetViewport(0, 2000);
	queue.Until([&] {
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto view = Audio().SkiaView()->DebugSnapshot();
		auto const& content = Audio().ContentData();
		Require(view.error.empty() && content.error.empty() && !view.surface.failed, "Real-source Skia waveform reported a content or presentation error");
		return content.request_id != 0 && !content.pending && !content.tiles.empty() && content.decoded_samples == TotalSamples &&
			   content.source_generation == Audio().Snapshot().source_generation && view.frame && !view.pending &&
			   view.request_id == content.request_id && view.source_generation == content.source_generation &&
			   view.surface.content_revision != 0 && view.surface.drawn_revision == view.surface.content_revision;
	});
	auto view = Audio().SkiaView()->DebugSnapshot();
	auto const& frame = *view.frame;
	auto pixels = Audio().SkiaView()->CaptureRgba();
	Require(frame.kind == aegisub::skia::audio::ContentKind::Waveform && !frame.tiles.empty() && frame.generation == Audio().ContentData().viewport.generation && view.surface.visible && view.surface.width > 0 && view.surface.height > 0 && pixels.size() == static_cast<std::size_t>(view.surface.width) * view.surface.height * 4, "Real-source waveform lacks current decoded tiles or completed GPU output");
	for (std::size_t offset = 3; offset < pixels.size(); offset += 4)
		Require(pixels[offset] == 255, "Real-source Skia waveform contains transparent output");
	auto matches = [&](int x, int y, std::uint32_t color) {
		Require(x >= 0 && x < view.surface.width && y >= 0 && y < view.surface.height, "Waveform pixel oracle mapped outside the real surface");
		auto offset = (static_cast<std::size_t>(y) * view.surface.width + x) * 4;
		for (int channel = 0; channel < 3; ++channel)
			if (std::abs(static_cast<int>(pixels[offset + channel]) - static_cast<int>((color >> ((2 - channel) * 8)) & 255)) > 2)
				return false;
		return true;
	};
	// The fixture's sawtooth reaches +/-0.5. At default amplitude the upper
	// 0.36..0.48 band therefore contains real peaks, while 0.7 is background.
	// This right-hand region excludes current timing markers, cursor and labels.
	int left = static_cast<int>(frame.x + frame.width * .78f), right = static_cast<int>(frame.x + frame.width * .94f);
	int center = static_cast<int>(frame.y + frame.height / 2);
	int top = center - static_cast<int>(frame.height * .24f * frame.amplitude);
	int bottom = center - static_cast<int>(frame.height * .18f * frame.amplitude);
	Require(frame.waveform_peak_color != frame.background_color && left < right && top < bottom && bottom < center, "Waveform fixture has no independent peak-only pixel region");
	auto marker_free = [&](int x) {
		for (auto const& marker : frame.markers)
			if (std::abs(x + .5f - marker.x) <= marker.width * .5f + 2.f)
				return false;
		return !frame.cursor || std::abs(x + .5f - frame.cursor->x) > 2.5f;
	};
	int background_x = -1;
	auto const middle = (left + right) / 2;
	for (int distance = 0; distance < right - left && background_x < 0; ++distance)
		for (int candidate : {middle - distance, middle + distance})
			if (candidate >= left && candidate < right && marker_free(candidate)) {
				background_x = candidate;
				break;
			}
	Require(background_x >= 0, "The controlled waveform strip has no marker-free background sample");
	std::size_t peaks = 0;
	for (int x = left; x < right; ++x)
		for (int y = top; y < bottom; ++y)
			if (matches(x, y, frame.waveform_peak_color))
				++peaks;
	window->ForceCalculateSizeImmediately();
	WorkspaceLayout *audio_layout = nullptr;
	std::vector<GuiControl *> audio_controls{window.get()};
	while (!audio_controls.empty()) {
		auto *control = audio_controls.back();
		audio_controls.pop_back();
		if (auto *layout = dynamic_cast<WorkspaceLayout *>(control))
			audio_layout = layout;
		for (vl::vint index = 0; index < control->GetChildrenCount(); ++index)
			audio_controls.push_back(control->GetChild(index));
	}
	Require(audio_layout, "Waveform oracle has no actual XML audio layout");
	auto const audio_panel = audio_layout->GetAudioPanelView();
	std::ofstream icon_geometry("audio-icon-early-layout.tsv", std::ios::app);
	auto record_icon = [&](std::string const& name, GuiGraphicsComposition *composition) {
		auto const bounds = composition->GetGlobalBounds();
		auto const minimum = composition->GetCachedMinSize();
		icon_geometry << name << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\t'
					  << minimum.x << '\t' << minimum.y << '\t' << composition->GetVisible() << '\t' << composition->GetEventuallyVisible() << '\n';
	};
	record_icon("toolbar", audio_panel.toolbar);
	record_icon("pane", audio_layout->GetAudioMount()->GetContainerComposition());
	for (std::size_t index = 0; index < audio_panel.toolbar_buttons.size(); ++index) {
		auto *bounds = audio_panel.toolbar_buttons[index]->GetBoundsComposition();
		record_icon("button-" + std::to_string(index), bounds);
		record_icon("flow-item-" + std::to_string(index), bounds->GetParent());
		std::vector<GuiGraphicsComposition *> descendants{bounds};
		while (!descendants.empty()) {
			auto *node = descendants.back();
			descendants.pop_back();
			if (node->GetOwnedElement().Obj() == audio_panel.images[index])
				record_icon("image-" + std::to_string(index), node);
			for (vl::vint child = 0; child < node->Children().Count(); ++child)
				descendants.push_back(node->Children().Get(child));
		}
	}
	for (std::size_t index = 0; index < audio_panel.separators.size(); ++index)
		record_icon("separator-" + std::to_string(index), audio_panel.separators[index]);
	Require(static_cast<bool>(icon_geometry), "Could not write actual XML audio icon geometry");
	std::ofstream("waveform-oracle.tsv", std::ios::app) << view.surface.width << '\t' << view.surface.height << '\t' << frame.x << '\t' << frame.y << '\t' << frame.width << '\t' << frame.height
														<< '\t' << frame.amplitude << '\t' << left << '\t' << right << '\t' << top << '\t' << bottom << '\t' << center << '\t' << peaks
														<< '\t' << background_x << '\t' << frame.waveform_peak_color << '\t' << frame.waveform_average_color << '\t' << frame.background_color << '\n';
	if (peaks == 0 || !matches(background_x, center - static_cast<int>(frame.height * .35f * frame.amplitude), frame.background_color)) {
		std::ofstream raw("waveform-oracle.rgba", std::ios::binary);
		raw.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		smoke::CaptureWindow(*window, "waveform-oracle.bmp");
	}
	Require(peaks > 0 && matches(background_x, center - static_cast<int>(frame.height * .35f * frame.amplitude), frame.background_color), "Current real decoded source did not produce bounded non-background waveform peaks");
}
void WorkflowSmoke::WaitFrame(int frame, std::uint64_t after) {
	try {
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.displayed_frame == frame && !state.frame_pending && !state.subtitles_pending && Video().DebugAcceptedFrameCount() > after; });
	}
	catch (...) {
		auto const& state = Video().Snapshot();
		throw std::runtime_error(Describe(std::current_exception()) + ": expected=" + std::to_string(frame) + " requested=" + std::to_string(state.requested_frame) + " displayed=" + std::to_string(state.displayed_frame) + " frame_pending=" + std::to_string(state.frame_pending) + " subtitles_pending=" + std::to_string(state.subtitles_pending) + " decode_error=" + state.last_frame_error);
	}
}
void WorkflowSmoke::Pixel(std::vector<unsigned char> const& pixels, int source_x, int source_y, std::array<unsigned char, 4> expected) {
	auto surface = Video().DebugSurfaceSnapshot();
	auto const video_before = Video().Snapshot();
	auto const accepted_before = Video().DebugAcceptedFrameCount();
	auto const& view = surface.viewport;
	int x = view.x + source_x * view.width / 320;
	int y = surface.height - view.y - view.height + source_y * view.height / 180;
	Require(x >= 0 && x < surface.width && y >= 0 && y < surface.height, "Source pixel oracle mapped outside the actual composited viewport");
	Require(pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4, "Raw real-media capture does not cover its actual framebuffer");
	auto const image = Video().CaptureFrameRgba(false);
	auto const surface_after = Video().DebugSurfaceSnapshot();
	auto const& video_after = Video().Snapshot();
	Require(video_after.source_generation == video_before.source_generation && video_after.frame_revision == video_before.frame_revision && video_after.subtitle_renderer_revision == video_before.subtitle_renderer_revision && video_after.displayed_frame == video_before.displayed_frame && video_after.requested_frame == video_before.requested_frame && Video().DebugAcceptedFrameCount() == accepted_before &&
				surface_after.frame_number == surface.frame_number && surface_after.drawn_frame_number == surface.drawn_frame_number && surface_after.upload_revision == surface.upload_revision && surface_after.drawn_revision == surface.drawn_revision && surface_after.source_upload_count == surface.source_upload_count && surface_after.overlay_upload_count == surface.overlay_upload_count && surface_after.drawn_visual_tool_snapshot == surface.drawn_visual_tool_snapshot && surface_after.present_count == surface.present_count && surface_after.width == surface.width && surface_after.height == surface.height && surface_after.viewport.x == view.x && surface_after.viewport.y == view.y && surface_after.viewport.width == view.width && surface_after.viewport.height == view.height && Video().IsCurrentFrameDrawn(),
			"Natural real-media capture changed its actually drawn frame or renderer identity");
	Require(image.width == 320 && image.height == 180 && image.width == video_before.width && image.height == video_before.height && image.rgba.size() == static_cast<std::size_t>(image.width) * image.height * 4, "Natural real-media capture changed independent source dimensions");
	std::size_t raw_zero = 0, raw_opaque = 0;
	for (std::size_t alpha = 3; alpha < pixels.size(); alpha += 4) {
		raw_zero += pixels[alpha] == 0;
		raw_opaque += pixels[alpha] == 255;
	}
	auto const& actual_provider = video_before.subtitles_provider;
	auto const mode = actual_provider == "libass" ? "PremultipliedOverlay" : actual_provider.starts_with("CSRI/") ? "CompatibilityFrameOnly"
																												  : "unclassified";
	std::ofstream evidence("real-video-capture-contract.tsv", std::ios::app);
	evidence << "frame=" << surface.drawn_frame_number << "\tsource_generation=" << video_before.source_generation << "\tupload=" << surface.upload_revision << "\tdrawn=" << surface.drawn_revision
			 << "\trequested_provider=" << OPT_GET("Subtitle/Provider")->GetString() << "\tactual_provider=" << actual_provider << "\trender_mode_by_actual_provider_contract=" << mode
			 << "\traw_pixels=" << pixels.size() / 4 << "\traw_alpha_zero=" << raw_zero << "\traw_alpha_opaque=" << raw_opaque << "\traw_alpha_other=" << pixels.size() / 4 - raw_zero - raw_opaque
			 << "\tnatural=" << image.width << ',' << image.height << "\tsample=" << source_x << ',' << source_y << '\n';
	Require(static_cast<bool>(evidence), "Real-media capture contract evidence was not written");
	auto offset = (static_cast<std::size_t>(y) * surface.width + x) * 4;
	for (std::size_t channel = 0; channel < 3; ++channel)
		Require(std::abs(static_cast<int>(pixels.at(offset + channel)) - expected[channel]) <= 1, "Actual raw real-media RGB differs at source(" + std::to_string(source_x) + "," + std::to_string(source_y) + ") channel=" + std::to_string(channel) + " expected=" + std::to_string(expected[channel]) + " actual=" + std::to_string(pixels.at(offset + channel)));
	auto const natural_offset = (static_cast<std::size_t>(source_y) * image.width + source_x) * 4;
	for (std::size_t channel = 0; channel < 4; ++channel) {
		int tolerance = channel == 3 ? 0 : 1;
		Require(std::abs(static_cast<int>(image.rgba.at(natural_offset + channel)) - expected[channel]) <= tolerance, "Actual natural real-media RGBA differs at source(" + std::to_string(source_x) + "," + std::to_string(source_y) + ") channel=" + std::to_string(channel) + " expected=" + std::to_string(expected[channel]) + " actual=" + std::to_string(image.rgba.at(natural_offset + channel)));
	}
	for (std::size_t alpha = 3; alpha < image.rgba.size(); alpha += 4)
		Require(image.rgba[alpha] == 255, "Natural real-media capture is not opaque at pixel=" + std::to_string(alpha / 4) + " expected=255 actual=" + std::to_string(image.rgba[alpha]));
}
std::vector<unsigned char> WorkflowSmoke::Draw(int frame, bool replacement) {
	for (int phase = 0; phase < 3; ++phase) {
		window->ForceCalculateSizeImmediately();
		smoke::FlushOwnedWindowTasks(*window);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	}
	auto state = Video().DebugSurfaceSnapshot();
	auto pixels = Video().CaptureRgba();
	std::ofstream geometry("real-video-frame-geometry.tsv", std::ios::app);
	auto const& video = Video().Snapshot();
	geometry << phase << '\t' << frame << '\t' << video.source_generation << '\t' << video.requested_frame << '\t' << video.displayed_frame
			 << '\t' << video.frame_revision << '\t' << Video().DebugAcceptedFrameCount() << '\t' << state.width << ',' << state.height
			 << '\t' << state.viewport.x << ',' << state.viewport.y << ',' << state.viewport.width << ',' << state.viewport.height
			 << '\t' << state.upload_revision << '\t' << state.drawn_revision << '\t' << Video().GetZoom();
	WorkspaceLayout *owner = nullptr;
	for (GuiControl *control = Video().GetButton(VideoAction::Open); control && !owner; control = control->GetParent())
		owner = dynamic_cast<WorkspaceLayout *>(control);
	if (owner) {
		auto const panel = owner->GetVideoPanelView();
		for (auto *control : std::array<GuiControl *, 3>{panel.content, panel.image_scroll, panel.display}) {
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			geometry << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
		}
		auto const view = panel.image_scroll->GetViewSize();
		geometry << '\t' << view.x << ',' << view.y << '\t' << panel.activity->GetVisible();
	}
	geometry << '\n';
	Require(state.visible && !state.failed && state.width > 0 && state.height > 0 && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4 && state.frame_number == frame && state.drawn_frame_number == frame && state.drawn_revision == state.upload_revision && Video().IsCurrentFrameDrawn(), "Real media upload was not drawn by the current composited surface");
	Pixel(pixels, 160, 90, Color(frame, replacement));
	return pixels;
}
void WorkflowSmoke::CheckPcm(std::size_t before, int64_t first, int64_t count, bool replacement) {
	queue.Until([&] { return Audio().Snapshot().playing || !Audio().Snapshot().error.empty(); });
	Require(Audio().Snapshot().playing && Audio().Snapshot().error.empty(), "Real PCM playback failed: " + Audio().Snapshot().error);
	auto ranges = pcm->Ranges();
	Require(ranges.size() == before + 1 && ranges.back().player == pcm->created && ranges.back().first == first && ranges.back().count == count && Audio().Snapshot().range_start_sample == first && Audio().Snapshot().range_end_sample == first + count && Audio().Snapshot().playback_id != 0, "Silent real-provider sink received an incorrect, obsolete-player or duplicate range");
	for (auto const& block : ranges.back().blocks)
		for (int sample = 0; sample < BlockSamples; ++sample) {
			auto expected = static_cast<int16_t>((((block.first + sample) % 257) - 128) * 128 * (replacement ? -1 : 1));
			Require(block.samples[sample] == expected, "Decoded PCM does not match the independently specified source formula at sample " + std::to_string(block.first + sample));
		}
	Require(!pcm->wrong_thread, "Real PCM decoding/playback escaped its worker thread");
}
void WorkflowSmoke::WaitStopped() {
	queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0 && !pcm->playing, "Stop retained real-media playback authority");
}
void WorkflowSmoke::Stop() {
	Require(workspace->MediaCommands().Execute("audio/stop"), "Shared audio Stop command is unavailable");
	WaitStopped();
}
void WorkflowSmoke::PlayLine(bool video_replacement, bool audio_replacement) {
	int first = document.ActiveLine()->Start.GetMillisecond(), last = document.ActiveLine()->End.GetMillisecond();
	auto count = pcm->Ranges().size();
	Click(Video().GetButton(VideoAction::PlayLine));
	WaitFrame(first / 40);
	Draw(first / 40, video_replacement);
	workspace->Playback().Tick();
	CheckPcm(count, first * 48LL, (last - first) * 48LL, audio_replacement);
	now = Audio().Snapshot().position_sampled_at;
	workspace->Playback().Tick();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock, "Coordinated real-media playback never reached its acknowledged audio-clock phase");
}
void WorkflowSmoke::Advance(int milliseconds, int frame, bool replacement) {
	auto identity = Audio().Snapshot().playback_id;
	auto ranges = pcm->Ranges().size();
	pcm->position = milliseconds * 48LL;
	queue.Until([&] { return Audio().Snapshot().current_sample == milliseconds * 48LL; });
	now = Audio().Snapshot().position_sampled_at;
	workspace->Playback().Tick();
	WaitFrame(frame);
	Draw(frame, replacement);
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().target_frame == frame && Audio().Snapshot().playback_id == identity && pcm->Ranges().size() == ranges, "Authorized sample-clock advance restarted output or lost real video/frame identity");
}
void WorkflowSmoke::SameFile() {
	MakeHost();
	workspace->SetDisplayMode(true, false);
	Require(!Audio().Snapshot().loaded && !workspace->IsAudioVisible(), "Automatic audio scenario must start without an audio source or pane");
	Require(OPT_GET("Video/Open Audio")->GetBool(), "Default profile no longer enables linked audio");
	Require(Video().GetProviderChoice() == nullptr && Audio().GetProviderChoice() == nullptr, "Workspace still exposes a diagnostic media provider selector");
	OPT_SET("Audio/Provider")->SetString("FFmpegSource");
	SelectProvider(false, "FFmpegSource");
	auto wait_for_linked_audio = [&] {
		// The previous audio can be fully decoded before the queued linked open starts.
		queue.Until([&] {
			auto const& audio = Audio().Snapshot();
			return workspace->IsAssociatedMediaComplete() && !audio.opening &&
				   (!audio.last_open.opened || audio.decoded_samples == audio.total_samples);
		});
	};
	Open(false, "primary.mkv");
	CheckProvider(false, "FFmpegSource", "primary.mkv", "01-primary-video");
	wait_for_linked_audio();
	CheckProvider(true, "FFmpegSource", "primary.mkv", "02-primary-audio");
	Require(gates->attempted_audio == 1 && workspace->IsAudioVisible() && dialogs->audio_file_requests == 0, "One video open did not reveal exactly one automatic audio source without a second file chooser");
	auto initial_audio = Audio().Snapshot().source_generation;
	Open(false, "primary.mkv");
	wait_for_linked_audio();
	Require(gates->attempted_audio == 1 && Audio().Snapshot().source_generation == initial_audio, "Reopening the same video redundantly replaced its accepted audio");
	Open(false, "replacement.mkv");
	wait_for_linked_audio();
	CheckProvider(true, "FFmpegSource", "replacement.mkv", "03-replacement-audio");
	Require(gates->attempted_audio == 2 && Audio().Snapshot().source_generation != initial_audio, "Replacing video did not replace linked audio exactly once");
	auto replacement_count = pcm->Ranges().size();
	Require(Audio().PlayRangeForVideo(0, 2000) != 0, "Automatically replaced source cannot be auditioned");
	CheckPcm(replacement_count, 0, TotalSamples, true);
	Stop();
	Open(false, "primary.mkv");
	wait_for_linked_audio();
	CheckProvider(true, "FFmpegSource", "primary.mkv", "04-return-to-primary-audio");
	Require(gates->attempted_audio == 3, "Returning to the first video did not open its matching audio exactly once");
	CheckAudioView();
	WaitFrame(0);
	auto pixels = Draw(0);
	Pixel(pixels, 50, 40, {255, 255, 255, 255});
	auto state = State();
	auto count = pcm->Ranges().size();
	Require(Audio().PlayRangeForVideo(0, 2000) != 0, "Full real-source audition did not receive a playback identity");
	CheckPcm(count, 0, TotalSamples);
	Stop();
	Require(State() == state && Video().Snapshot().path == Audio().Snapshot().path && errors.empty(), "Same-file provider acceptance changed subtitles or reported errors");
	smoke::CaptureWindow(*window, "automatic-linked-audio.bmp");
	std::ofstream("automatic-linked-audio.txt") << "video=primary.mkv\naudio=primary.mkv\nvideo_provider=" << Video().Snapshot().selected_provider
												<< "\naudio_provider=" << Audio().Snapshot().selected_provider << "\naudio_factory_attempts=" << gates->attempted_audio.load()
												<< "\nsame_file_audio_reopen=false\nreplacement_pcm=verified\nworkspace_video_provider_selector=absent\n";
	Pass("RealWorkflowVideoOpenAutomaticallyLoadsMatchingAudioAndHonorsSameFile");
	Pass("RealWorkflowOpensSameMediaWithRealProvidersAndDecodedPcm");
}
void WorkflowSmoke::MultiTrack() {
	auto const original_auto_audio = OPT_GET("Video/Open Audio")->GetBool();
	OPT_SET("Video/Open Audio")->SetBool(false);
	auto restore_auto_audio = agi::make_scope_exit([&] { OPT_SET("Video/Open Audio")->SetBool(original_auto_audio); });
	auto const editor = State();
	auto owner_handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	auto *restore_focus = Editor().GetTextEditor()->GetFocusableComposition();
	std::ofstream evidence("real-track-selection.tsv");
	evidence << "provider\tmedia\tselected_row\tglobal_stream\toutcome\tsource_generation\n";
	std::ofstream labels("real-track-labels.tsv");
	labels << "provider\tmedia\trow\tlabel\n";
	for (auto const *provider : {"FFmpegSource", "LsmasNative"}) {
		for (bool audio : {false, true}) {
			SelectProvider(audio, provider);
			auto begin = [&] {
				Focus(Editor().GetTextEditor());
				dialogs->path = "multitrack.mkv";
				Click(audio ? Audio().GetButton(AudioAction::Open) : Video().GetButton(VideoAction::Open));
				queue.Until([&] {
					auto *dialog = audio ? Audio().GetChoiceDialog() : Video().GetChoiceDialog();
					return dialog && dialog->IsOpen();
				});
				queue.Flush();
				auto *dialog = audio ? Audio().GetChoiceDialog() : Video().GetChoiceDialog();
				dialog->GetWindow()->ForceCalculateSizeImmediately();
				smoke::FlushOwnedWindowTasks(*dialog->GetWindow());
				auto choice_handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
				Require(!IsWindowEnabled(owner_handle) && GetWindow(choice_handle, GW_OWNER) == owner_handle,
						"Real decoder track choice is not an owned native modal");
				Require(dialog->GetChoices()->GetItems().Count() == 2 && dialog->GetChoices()->GetSelectedItemIndex() == 0,
						"Real decoder track request did not expose both streams with the first default");
				for (int row = 0; row < 2; ++row) {
					auto text = vl::wtou8(dialog->GetChoices()->GetItems().Get(row)->GetText());
					std::string label(reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length()));
					labels << provider << '\t' << (audio ? "audio" : "video") << '\t' << row << '\t' << label << '\n'
						   << std::flush;
				}
				return dialog;
			};
			auto finish = [&](SingleChoiceDialog& dialog, bool cancel) {
				smoke::OwnedKeyIo choice_io(*dialog.GetWindow());
				if (cancel)
					choice_io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
				else
					choice_io.Run(L"!KeyPress:Enter");
				auto choice_handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
				auto const deadline = Clock::now() + std::chrono::seconds(2);
				while (!IsWindowEnabled(owner_handle) && Clock::now() < deadline) {
					MSG message{};
					if (PeekMessageW(&message, choice_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE))
						DispatchMessageW(&message);
					smoke::FlushOwnedWindowTasks(*window);
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
				}
				Require(IsWindowEnabled(owner_handle), "Real track modal did not re-enable its owner");
				queue.Until([&] { return audio ? !Audio().Snapshot().opening : !Video().Snapshot().opening; });
				smoke::FlushOwnedWindowTasks(*window);
				Require(window->GetGraphicsHost()->GetFocusedComposition() == restore_focus,
						"Real track modal did not restore editor focus");
			};
			auto check_content = [&](bool replacement) {
				if (audio) {
					auto count = pcm->Ranges().size();
					Require(Audio().PlayRangeForVideo(0, 2000) != 0, "Selected real audio track cannot be auditioned");
					CheckPcm(count, 0, TotalSamples, replacement);
					Stop();
				}
				else {
					WaitFrame(0);
					Draw(0, replacement);
				}
			};
			for (int selected : {1, 0}) {
				auto *dialog = begin();
				if (selected == 1) {
					smoke::OwnedKeyIo choice_io(*dialog->GetWindow());
					choice_io.Run(L"!KeyPress:Down");
					queue.Flush();
				}
				Require(dialog->GetChoices()->GetSelectedItemIndex() == selected, "Native track input selected the wrong real row");
				smoke::CaptureWindow(*dialog->GetWindow(), std::string("real-track-") + provider + (audio ? "-audio-" : "-video-") + std::to_string(selected) + ".bmp");
				finish(*dialog, false);
				if (audio)
					queue.Until([&] { return Audio().Snapshot().decoded_samples == TotalSamples; });
				else
					queue.Until([&] { return !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
				CheckProvider(audio, provider, "multitrack.mkv");
				check_content(selected == 1);
				if (!audio)
					smoke::CaptureWindow(*window, std::string("real-track-decoded-") + provider + "-" + std::to_string(selected) + ".bmp");
				evidence << provider << '\t' << (audio ? "audio" : "video") << '\t' << selected << '\t' << selected * 2 + (audio ? 1 : 0)
						 << "\taccepted\t" << (audio ? Audio().Snapshot().source_generation : Video().Snapshot().source_generation) << '\n'
						 << std::flush;
			}
			auto const video_generation = Video().Snapshot().source_generation;
			auto const audio_generation = Audio().Snapshot().source_generation;
			auto *cancel_dialog = begin();
			finish(*cancel_dialog, true);
			auto const& cancelled = audio ? Audio().Snapshot().last_open : Video().Snapshot().last_open;
			Require(cancelled.status == aegisub::media_open::OpenStatus::Cancelled && !cancelled.opened,
					"Real track Escape did not cancel provider preparation");
			Require(Video().Snapshot().source_generation == video_generation && Audio().Snapshot().source_generation == audio_generation &&
						(audio ? Audio().Snapshot().path : Video().Snapshot().path) == "multitrack.mkv",
					"Real track cancellation replaced the accepted source");
			check_content(false);
			evidence << provider << '\t' << (audio ? "audio" : "video") << "\t-1\t-1\tcancelled\t"
					 << (audio ? Audio().Snapshot().source_generation : Video().Snapshot().source_generation) << '\n'
					 << std::flush;
			Open(audio, "broken.mkv", false);
			Require(Video().Snapshot().source_generation == video_generation && Audio().Snapshot().source_generation == audio_generation &&
						(audio ? Audio().Snapshot().path : Video().Snapshot().path) == "multitrack.mkv",
					"Failed replacement discarded the selected real track");
			check_content(false);
			evidence << provider << '\t' << (audio ? "audio" : "video") << "\t-1\t-1\tfailed-replacement\t"
					 << (audio ? Audio().Snapshot().source_generation : Video().Snapshot().source_generation) << '\n'
					 << std::flush;
		}
	}
	Require(State() == editor && errors.empty() && static_cast<bool>(evidence) && static_cast<bool>(labels), "Real multi-track interaction changed editor state or lost evidence");
	SelectProvider(false, "FFmpegSource");
	SelectProvider(true, "FFmpegSource");
	Open(false, "primary.mkv");
	Open(true, "primary.mkv");
	WaitFrame(0);
	Draw(0);
	Pass("RealWorkflowMultiTrackModalSelectsDecodedStreamsAndRetainsAcceptedMedia");
}
void WorkflowSmoke::RowAndEdit() {
	auto original = State();
	Focus(Editor().GetGrid());
	auto *grid_focus = Editor().GetGrid()->GetFocusableComposition();
	auto *receiver = grid_focus->GetEventReceiver();
	int previews = 0, downs = 0;
	auto preview = receiver->previewKey.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) { if (args.code == VKEY::KEY_DOWN) ++previews; });
	auto key_down = receiver->keyDown.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) { if (args.code == VKEY::KEY_DOWN) ++downs; });
	auto detach = agi::make_scope_exit([&] { receiver->previewKey.Detach(preview); receiver->keyDown.Detach(key_down); });
	auto focus_before = window->GetGraphicsHost()->GetFocusedComposition() == grid_focus;
	io->Run(L"!KeyPress:Down");
	std::string selected;
	for (auto row : document.SelectedRows())
		selected += std::to_string(row) + ",";
	auto detail = "active_before=" + std::to_string(original.active) + " active_after=" + std::to_string(document.ActiveRow()) + " selected=" + selected + " revision_before=" + std::to_string(original.revision) + " revision_after=" + std::to_string(document.Revision()) + " focused_grid_before=" + std::to_string(focus_before) + " focused_grid_after=" + std::to_string(window->GetGraphicsHost()->GetFocusedComposition() == grid_focus) + " focus_kind=" + std::to_string(static_cast<int>(GetKeyboardFocus(*window, Editor().GetGrid()))) + " popup=" + std::to_string(GetOwnedPopup(*window) != nullptr) + " blocked=" + std::to_string(Editor().CommandsBlocked()) + " enabled=" + std::to_string(Editor().GetGrid()->GetVisuallyEnabled()) + " preview_packets=" + std::to_string(previews) + " key_down_packets=" + std::to_string(downs);
	std::ofstream("media-workflow-row-input.txt") << detail << '\n';
	Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.Revision() == original.revision + 1 && State().rows == original.rows && document.CanUndo() == original.undo && document.CanRedo() == original.redo && document.IsModified() == original.modified, "Native grid Down failed its exact selection-revision/content-history contract: " + detail);
	WaitFrame(10);
	auto initial = Draw(10);
	Pixel(initial, 50, 40, {0, 255, 0, 255});
	for (int expected : {11, 12}) {
		Click(Video().GetButton(VideoAction::Next));
		WaitFrame(expected);
		Draw(expected);
	}
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Down");
	WaitFrame(20);
	auto later = Draw(20);
	Pixel(later, 50, 40, {0, 0, 255, 255});
	Require(initial != later && document.ActiveRow() == 2 && document.SelectedRows() == std::vector<int>{2} && document.Revision() == original.revision + 2 && State().rows == original.rows && document.CanUndo() == original.undo && document.CanRedo() == original.redo && document.IsModified() == original.modified, "Row-driven asynchronous seek retained old pixels or changed committed content/history");
	io->Run(L"!KeyPress:Up");
	WaitFrame(10);
	Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.Revision() == original.revision + 3 && State().rows == original.rows && document.CanUndo() == original.undo && document.CanRedo() == original.redo && document.IsModified() == original.modified, "Native grid Up failed to reverse selection without changing content/history");
	initial = Draw(10);
	auto before = State();
	auto accepted = Video().DebugAcceptedFrameCount();
	Editor().GetTextEditor()->SetText(EditedShape);
	Require(!Editor().HasDraft() && document.ActiveText() != before.rows[1].text && document.CanUndo(), "Live body input did not update shared history immediately");
	WaitFrame(10, accepted);
	auto edited = Draw(10);
	Pixel(edited, 50, 40, Color(10, false));
	Pixel(edited, 250, 40, {255, 0, 0, 255});
	auto committed = State();
	Require(committed.rows[1].id == before.rows[1].id && committed.rows[1].first == 400 && committed.rows[1].last == 800 && committed.revision == before.revision + 1 && !committed.draft && committed.undo && edited != initial, "One Apply lost row/timing identity or failed its actual libass overlay update");
	accepted = Video().DebugAcceptedFrameCount();
	Click(Editor().GetButton(EditorAction::Undo));
	WaitFrame(10, accepted);
	Require(State().rows == before.rows && document.Revision() == committed.revision + 1 && Draw(10) == initial, "Undo did not restore real subtitle pixels and all committed rows");
	accepted = Video().DebugAcceptedFrameCount();
	Click(Editor().GetButton(EditorAction::Redo));
	WaitFrame(10, accepted);
	Require(State().rows == committed.rows && Draw(10) == edited, "Redo did not restore the exact applied real-media overlay");
	accepted = Video().DebugAcceptedFrameCount();
	Click(Editor().GetButton(EditorAction::Undo));
	WaitFrame(10, accepted);
	Require(State().rows == before.rows && Draw(10) == initial, "Final undo did not restore the source workflow baseline");
	Pass("RealWorkflowRowSelectionAndAppliedEditsReachAsyncPixels");
}
void WorkflowSmoke::NativeRange() {
	// This scenario checks exact pointer-to-time/sample conversion. Snapping is
	// exercised separately with explicit keyframe and coincident-marker oracles.
	bool const snapping = OPT_GET("Audio/Snap/Enable")->GetBool();
	OPT_SET("Audio/Snap/Enable")->SetBool(false);
	auto restore_snap = agi::make_scope_exit([&] { OPT_SET("Audio/Snap/Enable")->SetBool(snapping); });
	auto& wave = Audio().Waveform();
	wave.SetViewport(0, 2000);
	queue.Until([&] { return !Audio().ContentData().pending; });
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto *body = Editor().GetTextEditor();
	body->SetText(EditedShape);
	body->SetCaret(TextPos(0, 2), TextPos(0, 8));
	auto before = State();
	auto width = wave.Snapshot().width;
	Require(width > 800 && Audio().UsesSkiaAudio(), "Real audio has no usable configured native range surface");
	auto routed = [&](int x) { auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop(); return window->GetNativeWindow()->Convert(window->GetNativeWindow()->Convert(Point(origin.x + x, origin.y + 35))).x - origin.x; };
	int x1 = width / 4, x2 = width * 3 / 4;
	auto first = static_cast<int64_t>(std::llround(static_cast<double>(routed(x1)) * 2000 / width));
	auto last = static_cast<int64_t>(std::llround(static_cast<double>(routed(x2)) * 2000 / width));
	Mouse(wave.GetComposition(), L"!LeftDown:", x1, 35);
	Mouse(wave.GetComposition(), L"!MouseMove:", x2, 35);
	Require(wave.Snapshot().dragging && window->GetNativeWindow()->IsCapturing() && Editor().GetTimingRange() == WaveformRange(400, 800) && State() == before, "Native range preview committed real-media timing or changed the body draft");
	Mouse(wave.GetComposition(), L"!LeftUp:", x2, 35);
	{
		auto range = Editor().GetTimingRange();
		std::ofstream trace("native-range-trace.txt");
		trace << "expected=" << first << ',' << last << " actual=" << (range ? range->first : -1) << ',' << (range ? range->second : -1)
			  << " revision=" << document.Revision() << '/' << before.revision << " rows=" << (State().rows == before.rows)
			  << " text=" << (body->GetText() == before.body) << " caret=" << (body->GetCaretBegin() == before.begin && body->GetCaretEnd() == before.end)
			  << " dragging=" << wave.Snapshot().dragging << " capture=" << window->GetNativeWindow()->IsCapturing() << '\n';
	}
	Require(!wave.Snapshot().dragging && !window->GetNativeWindow()->IsCapturing() && Editor().GetTimingRange() == WaveformRange(first, last) && State().rows == before.rows && document.Revision() == before.revision && body->GetText() == before.body && body->GetCaretBegin() == before.begin && body->GetCaretEnd() == before.end, "Native range release failed exact draft coordinates or changed history/caret");
	auto staged = State();
	auto count = pcm->Ranges().size();
	Require(workspace->MediaCommands().Execute("audio/play/current"), "Current audio-range command unknown");
	CheckPcm(count, first * 48, (last - first) * 48);
	Stop();
	count = pcm->Ranges().size();
	Click(Audio().GetButton(AudioAction::PlayLine));
	CheckPcm(count, first * 48, (last - first) * 48);
	Stop();
	Require(State() == staged, "Real PCM audition applied/discarded the timing/body draft");
	auto accepted = Video().DebugAcceptedFrameCount();
	Require(Editor().CommitTiming(), "Audio timing commit did not change history");
	WaitFrame(10, accepted);
	Require(document.Revision() == before.revision + 1 && document.ActiveLine()->Start.GetMillisecond() == first && document.ActiveLine()->End.GetMillisecond() == last && !Editor().HasDraft(), "Native timing/body Apply was not one shared-history transaction");
	accepted = Video().DebugAcceptedFrameCount();
	Click(Editor().GetButton(EditorAction::Undo));
	WaitFrame(10, accepted);
	Require(State().rows == before.rows && document.Revision() == before.revision + 2, "One Undo did not restore timing while preserving live body after native range edit");
	auto original = Draw(10);
	PlayLine();
	Advance(600, 15);
	auto advanced = Draw(15);
	Require(advanced != original, "Real coordinated sample clock retained old video pixels");
	Stop();
	Require(Draw(15) == advanced, "Stop lost the last actually decoded/drawn real frame");
	Pass("RealWorkflowNativeRangeDraftAuditionsRealPcmBeforeApply");
}
void WorkflowSmoke::Replacement() {
	// Retain the intentionally independent Video B / Audio A workflow, using
	// the same preference that wx exposes rather than assuming auto-open is absent.
	OPT_SET("Video/Open Audio")->SetBool(false);
	auto restore_auto_audio = agi::make_scope_exit([] { OPT_SET("Video/Open Audio")->SetBool(true); });
	Editor().GetTextEditor()->SetText(EditedShape);
	Editor().GetTextEditor()->SetCaret(TextPos(0, 2), TextPos(0, 8));
	Require(Editor().SetTimingDraft(480, 760), "Cannot stage replacement-preservation timing");
	auto draft = State();
	auto old_video = Video().Snapshot().source_generation, old_audio = Audio().Snapshot().source_generation;
	PlayLine();
	for (bool audio : {false, true}) {
		auto id = Audio().Snapshot().playback_id;
		auto count = pcm->Ranges().size();
		auto audio_attempts = gates->attempted_audio.load(), video_attempts = gates->attempted_video.load();
		auto frame = Video().Snapshot().displayed_frame;
		auto pixels = Draw(frame);
		dialogs->path.clear();
		Click(audio ? Audio().GetButton(AudioAction::Open) : Video().GetButton(VideoAction::Open));
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && Audio().Snapshot().playback_id == id && id != 0 && pcm->Ranges().size() == count && Audio().Snapshot().source_generation == old_audio && Video().Snapshot().source_generation == old_video && !Audio().Snapshot().opening && !Video().Snapshot().opening && gates->attempted_audio == audio_attempts && gates->attempted_video == video_attempts && State() == draft && Draw(frame) == pixels, "Cancelling a file chooser stopped playback, invoked a factory or changed the accepted workspace");
		Advance(audio ? 680 : 600, audio ? 17 : 15);
	}
	auto old_play = Audio().Snapshot().playback_id;
	SelectProvider(false, "LsmasNative");
	dialogs->path = "replacement.mkv";
	Click(Video().GetButton(VideoAction::Open));
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0 && old_play != 0, "Opening replacement video did not immediately revoke the old real audio clock");
	queue.Until([&] { return !Video().Snapshot().opening && !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
	CheckProvider(false, "LsmasNative", "replacement.mkv");
	WaitFrame(10);
	Draw(10, true);
	WaitStopped();
	Require(Audio().Snapshot().path == "primary.mkv" && Audio().Snapshot().source_generation == old_audio && State() == draft, "Independent Video B replacement also replaced Audio A or editor state");
	PlayLine(true, false);
	Advance(560, 14, true);
	auto mixed_play = Audio().Snapshot().playback_id;
	auto mixed_ranges = pcm->Ranges().size();
	SelectProvider(true, "LsmasNative");
	Open(true, "replacement.mkv");
	WaitStopped();
	CheckProvider(true, "LsmasNative", "replacement.mkv");
	CheckAudioView();
	Require(Video().Snapshot().source_generation != old_video && Audio().Snapshot().source_generation != old_audio && mixed_play != 0 && pcm->Ranges().size() == mixed_ranges && State() == draft && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0, "Successful same-file replacement retained old epochs, resumed output or changed editor/history state");
	PlayLine(true, true);
	Advance(640, 16, true);
	Stop();
	OPT_SET("Video/Open Audio")->SetBool(true);
	auto accepted_video = Video().Snapshot().source_generation, accepted_audio = Audio().Snapshot().source_generation;
	auto accepted_audio_attempts = gates->attempted_audio.load();
	auto check_retained = [&] {
		Require(Video().Snapshot().path == "replacement.mkv" && Audio().Snapshot().path == "replacement.mkv" && Video().Snapshot().source_generation == accepted_video && Audio().Snapshot().source_generation == accepted_audio && State() == draft && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0,
				"Failed/cancelled real open replaced accepted source, retained playback or lost draft/history: video=" + Video().Snapshot().path.string() + ":" + std::to_string(Video().Snapshot().source_generation) + "/" + std::to_string(accepted_video) +
					" audio=" + Audio().Snapshot().path.string() + ":" + std::to_string(Audio().Snapshot().source_generation) + "/" + std::to_string(accepted_audio) +
					" editor_unchanged=" + std::to_string(State() == draft) + " playback=" + std::to_string(Audio().Snapshot().playback_id));
	};
	for (bool audio : {false, true}) {
		PlayLine(true, true);
		auto pixels = Draw(10, true);
		auto const before_surface = Video().DebugSurfaceSnapshot();
		auto const before_video = Video().Snapshot();
		auto const before_accepted = Video().DebugAcceptedFrameCount();
		auto count = pcm->Ranges().size();
		Open(audio, "broken.mkv", false);
		WaitStopped();
		check_retained();
		auto const retained_pixels = Draw(10, true);
		auto const after_surface = Video().DebugSurfaceSnapshot();
		std::ofstream comparison("real-failed-open-pixels.tsv", std::ios::app);
		comparison << audio << '\t' << before_surface.width << ',' << before_surface.height << '\t' << after_surface.width << ',' << after_surface.height
				   << '\t' << before_surface.viewport.width << ',' << before_surface.viewport.height << '\t' << after_surface.viewport.width << ',' << after_surface.viewport.height
				   << '\t' << (retained_pixels == pixels) << '\t' << (SourceViewportPixels(retained_pixels, after_surface) == SourceViewportPixels(pixels, before_surface)) << '\n';
		Require(after_surface.viewport.width == before_surface.viewport.width && after_surface.viewport.height == before_surface.viewport.height &&
					SourceViewportPixels(retained_pixels, after_surface) == SourceViewportPixels(pixels, before_surface) && pcm->Ranges().size() == count &&
					Video().Snapshot().source_generation == before_video.source_generation && Video().Snapshot().requested_frame == before_video.requested_frame &&
					Video().Snapshot().displayed_frame == before_video.displayed_frame && Video().Snapshot().frame_revision == before_video.frame_revision &&
					Video().DebugAcceptedFrameCount() == before_accepted,
				"Failed real container open changed complete accepted source/subtitle viewport pixels, decoded another frame or restarted output");
		auto const actual = Video().GetDisplayComposition()->GetGlobalBounds();
		auto const scale = GetDpiForWindow(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle()) / 96.0;
		Require(after_surface.width == static_cast<int>(actual.x2 * scale) - static_cast<int>(actual.x1 * scale) &&
					after_surface.height == static_cast<int>(actual.y2 * scale) - static_cast<int>(actual.y1 * scale),
				"Failed-open retained video FBO dimensions do not match the settled physical display edges");
		Require(gates->attempted_audio == accepted_audio_attempts + (audio ? 1 : 0), "Failed video opening attempted to replace linked audio");
	}
	// A real decoder opens successfully before the gate. Cancel is tested at
	// its normal prepared-result boundary, not by returning a fake provider.
	for (bool audio : {false, true}) {
		PlayLine(true, true);
		auto count = pcm->Ranges().size();
		auto error_count = errors.size();
		auto audio_attempts = gates->attempted_audio.load();
		auto actual_opens = audio ? gates->opened_audio.load() : gates->opened_video.load();
		SelectProvider(audio, "FFmpegSource");
		auto gate = gates->Arm(audio);
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		dialogs->path = "primary.mkv";
		Click(audio ? Audio().GetButton(AudioAction::Open) : Video().GetButton(VideoAction::Open));
		gate->WaitEntered();
		Require((audio ? Audio().Snapshot().opening : Video().Snapshot().opening) && (audio ? gates->opened_audio.load() : gates->opened_video.load()) == actual_opens + 1 && Audio().Snapshot().playback_id == 0 && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "Prepared real open did not reach pending state with old clock revoked");
		Click(audio ? Audio().GetButton(AudioAction::CancelOpen) : Video().GetButton(VideoAction::CancelOpen));
		gate->Release();
		queue.Until([&] { return audio ? !Audio().Snapshot().opening : !Video().Snapshot().opening; });
		WaitStopped();
		check_retained();
		auto const& result = audio ? Audio().Snapshot().last_open : Video().Snapshot().last_open;
		Require(result.status == aegisub::media_open::OpenStatus::Cancelled && !result.opened && errors.size() == error_count && pcm->Ranges().size() == count, "Prepared real-provider cancellation became an error, source replacement or late playback");
		Require(gates->attempted_audio == audio_attempts + (audio ? 1 : 0), "Cancelled video opening attempted to replace linked audio");
		Draw(10, true);
	}
	// Explicit playback still works on B after two failures and two cancels.
	PlayLine(true, true);
	Advance(680, 17, true);
	Stop();
	check_retained();
	Require(errors.empty(), "Real workflow reported an unexpected workspace exception");
	Pass("RealWorkflowPlaybackReplacementCancelAndFailurePreserveEdits");
}
void WorkflowSmoke::TimeInput() {
	auto const original_mode = Editor().GetTimeDisplayMode();
	auto const original_option = OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool();
	auto restore_option = agi::make_scope_exit([&] { OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(original_option); });
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(true);
	auto const original = State().rows;
	auto const selected = document.SelectedRows();
	std::ofstream trace("time-edit-input.tsv");
	trace << "scenario	text	caret	start_ms	end_ms\n";
	auto record = [&](char const *scenario, GuiSinglelineTextBox *control) {
		auto text = vl::wtou8(control->GetText());
		trace << scenario << '\t' << std::string(reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length()))
			  << '\t' << control->GetCaretEnd().column << '\t' << document.ActiveLine()->Start.GetMillisecond()
			  << '\t' << document.ActiveLine()->End.GetMillisecond() << '\n'
			  << std::flush;
	};
	auto position = [&](GuiSinglelineTextBox *control, int column) {
		Focus(control);
		io->Run(L"!KeyPress:Home");
		for (int i = 0; i < column; ++i)
			io->Run(L"!KeyPress:Right");
		Require(control->GetCaretEnd().column == column, "Native time caret did not reach the requested digit");
	};
	auto undo = [&] {
		Focus(Editor().GetTextEditor());
		io->Run(L"!KeyPress:Ctrl+Z");
	};
	auto *start = Editor().GetStartEditor();
	auto *end = Editor().GetEndEditor();
	auto *duration = Editor().GetDurationEditor();
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Ass));
	position(start, 8);
	io->Run(L"!Type:12");
	Require(start->GetText() == L"0:00:00.12" && start->GetCaretEnd().column == 10 && document.ActiveLine()->Start.GetMillisecond() == 0,
			"ASS digit typing appended characters or bypassed the existing timing transaction");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
	Require(start->GetText() == L"0:00:00.12" && start->GetCaretEnd().column == 9, "Time Backspace deleted a timestamp digit");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_DELETE));
	Require(start->GetText() == L"0:00:00.12" && start->GetCaretEnd().column == 9, "Time Delete changed the timestamp or caret");
	io->Run(L"!Type:3");
	io->Run(L"!Type:999q");
	Require(start->GetText() == L"0:00:00.13", "Typing at the end grew the fixed-position timestamp");
	position(start, 1);
	io->Run(L"!Type:;");
	Require(start->GetText() == L"0:00:00.13" && start->GetCaretEnd().column == 2, "A time separator was inserted instead of traversed");
	position(start, 7);
	io->Run(L"!Type:1");
	Require(start->GetText() == L"0:00:00.13" && start->GetCaretEnd().column == 9, "A digit did not skip the decimal separator");
	io->Run(L"!Type:q");
	Require(start->GetText() == L"0:00:00.13", "An alphabetic character corrupted the timestamp mask");
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 130 && document.ActiveLine()->End.GetMillisecond() == 400,
			"The overwritten start did not commit its actual time");
	record("ASS start overwrite and separator", start);
	position(end, 8);
	io->Run(L"!Type:39");
	Require(end->GetText() == L"0:00:00.39", "End-time digits used insertion rather than overwrite");
	io->Run(L"!KeyPress:Enter");
	position(duration, 8);
	io->Run(L"!Type:20");
	Require(duration->GetText() == L"0:00:00.20", "Duration digits used insertion rather than overwrite");
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 130 && document.ActiveLine()->End.GetMillisecond() == 330,
			"Overwritten duration did not move the end relative to the actual start");
	record("ASS duration commit", duration);
	WaitFrame(0);
	smoke::CaptureWindow(*window, "time-edit-ass.bmp");
	for (int i = 0; i < 3; ++i)
		undo();
	Require(State().rows == original && !document.IsModified(), "ASS time input Undo did not restore the clean original document");
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Exact));
	Focus(start);
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:0:00:00.125");
	Require(start->GetText() == L"0:00:00.125" && start->GetCaretEnd().column == 11, "Exact selected-text typing grew or truncated the timestamp");
	io->Run(L"!KeyPress:Enter");
	auto const precise_revision = document.Revision();
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Ass));
	Require(start->GetText() == L"0:00:00.13", "ASS did not display the existing nearest-centisecond projection");
	position(start, 8);
	io->Run(L"!Type:13");
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 125 && document.Revision() == precise_revision,
			"Overwriting unchanged ASS digits truncated hidden millisecond precision");
	record("ASS unchanged digits preserve milliseconds", start);
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Exact));
	Require(start->GetText() == L"0:00:00.125", "Exact display did not retain the entered millisecond digits");
	record("Exact start committed", start);
	WaitFrame(0);
	smoke::CaptureWindow(*window, "time-edit-exact-start.bmp");
	undo();
	Require(State().rows == original && !document.IsModified(), "Exact start input Undo did not restore the original document");
	Focus(duration);
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:0:00:00.251");
	Require(duration->GetText() == L"0:00:00.251" && duration->GetCaretEnd().column == 11 && State().rows == original,
			"Exact duration typing grew the field, lost its third fractional digit or bypassed Enter submission");
	record("Exact duration digits before submission", duration);
	smoke::CaptureWindow(*window, "time-edit-exact-duration-input.bmp");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
	io->Run(L"!Type:0");
	Require(duration->GetText() == L"0:00:00.250", "Exact duration Backspace/overwrite damaged its timestamp mask");
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 0 && document.ActiveLine()->End.GetMillisecond() == 250,
			"Native duration submission did not apply the entered range in the supported shared baseline");
	record("Exact duration submitted from zero start", duration);
	WaitFrame(0);
	smoke::CaptureWindow(*window, "time-edit-exact.bmp");
	undo();
	Require(State().rows == original && !document.IsModified(), "Exact duration input Undo did not restore the original document");
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(false);
	Focus(start);
	io->Run(L"!KeyPress:End");
	io->Run(L"!Type:1");
	Require(start->GetText() == L"0:00:00.0001", "The configured freeform mode was still masked");
	record("Configured freeform insertion", start);
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
	Require(start->GetText() == L"0:00:00.000" && !Editor().HasDraft(), "Freeform Backspace did not restore the original field");
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(true);
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Frame));
	Require(Editor().GetTimeDisplayMode() == SubtitleTimeDisplayMode::Frame && start->GetText() == L"0", "Real timecodes did not enable Frame input");
	Focus(start);
	io->Run(L"!KeyPress:End");
	io->Run(L"!Type:1");
	Require(start->GetText() == L"01", "Frame-number input incorrectly used a timestamp overwrite mask");
	io->Run(L"!KeyPress:Enter");
	record("Frame numeric insertion", start);
	Require(document.ActiveLine()->Start.GetMillisecond() == 20, "Frame insertion did not resolve to the subtitle START midpoint in the real media timecodes");
	undo();
	Click(Editor().GetTimeModeButton(original_mode));
	trace << "final operands\trows_equal=" << (State().rows == original)
		  << "\tmodified=" << document.IsModified() << "\tselection_equal=" << (document.SelectedRows() == selected)
		  << "\ttiming_draft=" << Editor().HasDraft() << "\tcan_undo=" << document.CanUndo()
		  << "\tcan_redo=" << document.CanRedo() << "\terror_count=" << errors.size()
		  << "\ttrace_good=" << static_cast<bool>(trace) << '\n';
	for (auto const& error : errors)
		trace << "workspace error\t" << error << '\n';
	trace << std::flush;
	Require(State().rows == original && !document.IsModified() && document.SelectedRows() == selected && !Editor().HasDraft() && errors.empty() && static_cast<bool>(trace),
			"Native time input changed unrelated content, selection or saved state");
	Pass("RealWorkflowTimeFieldsOverwriteTimestampDigitsWithNativeInput");
}
void WorkflowSmoke::TimeClipboard() {
	auto *clipboard = GetCurrentController()->ClipboardService();
	Require(dynamic_cast<FakeClipboardService *>(clipboard), "Timing clipboard acceptance requires the installed in-process service");
	auto const original = State().rows;
	auto const selected = document.SelectedRows();
	auto const mode = Editor().GetTimeDisplayMode();
	auto const insert = OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool();
	auto hotkeys = Editor().GetHotkeys();
	auto const original_keys = hotkeys->GetHotkeyMap();
	auto restore = agi::make_scope_exit([&] {
		hotkeys->SetHotkeyMap(original_keys);
		OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(insert);
	});
	auto overridden = original_keys;
	for (auto const *key : {"Ctrl-C", "Ctrl-X", "Ctrl-V", "Shift-Insert"})
		overridden.emplace("edit/line/delete", agi::hotkey::Combo("Always", "edit/line/delete", key));
	hotkeys->SetHotkeyMap(overridden);
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(true);
	std::ofstream trace("time-clipboard-input.tsv");
	trace << "scenario\ttext\tselection_begin\tselection_end\tstart_ms\tend_ms\tdraft\tmodified\tundo\tredo\n";
	auto record = [&](char const *scenario, GuiSinglelineTextBox *control) {
		auto text = vl::wtou8(control->GetText());
		trace << scenario << '\t' << std::string(reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length()))
			  << '\t' << control->GetCaretBegin().column << '\t' << control->GetCaretEnd().column
			  << '\t' << document.ActiveLine()->Start.GetMillisecond() << '\t' << document.ActiveLine()->End.GetMillisecond()
			  << '\t' << Editor().HasDraft() << '\t' << document.IsModified() << '\t' << document.CanUndo() << '\t' << document.CanRedo() << '\n'
			  << std::flush;
	};
	auto write = [&](vl::WString const& text) {
		auto writer = clipboard->WriteClipboard();
		Require(static_cast<bool>(writer), "In-process clipboard has no writer");
		writer->SetText(text);
		Require(writer->Submit(), "In-process clipboard rejected its fixture");
	};
	auto partial = [&](GuiSinglelineTextBox *control) {
		Focus(control);
		io->Run(L"!KeyPress:Home");
		io->Run(L"!KeyPress:Right");
		io->Run(L"!KeyPress:Shift+Right");
		Require(control->GetCaretBegin() != control->GetCaretEnd(), "Timing copy did not start with a partial selection");
	};
	auto paste = [&](GuiSinglelineTextBox *control, vl::WString const& text, wchar_t const *key) {
		partial(control);
		write(text);
		io->Run(vl::WString(L"!KeyPress:") + key);
		record("Canonical paste actual before assertion", control);
		bool const matching_text = control->GetText() == text;
		bool const selected_all = control->GetSelectionText() == text;
		bool const expected_draft = control != Editor().GetDurationEditor();
		bool const matching_draft = Editor().HasDraft() == expected_draft;
		bool const unchanged_rows = State().rows == original;
		bool const unmodified = !document.IsModified();
		if (!matching_text || !selected_all || !matching_draft || !unchanged_rows || !unmodified) {
			smoke::CaptureWindow(*window, "time-clipboard-paste-failure.bmp");
			trace << "FAIL paste conditions\ttext=" << matching_text << "\tselection=" << selected_all << "\tdraft=" << matching_draft
				  << "\texpected_draft=" << expected_draft << "\trows=" << unchanged_rows << "\tunmodified=" << unmodified << '\n'
				  << std::flush;
		}
		Require(matching_text && selected_all && matching_draft && unchanged_rows && unmodified,
				"Canonical timing paste did not replace/select the complete field as an isolated draft");
	};
	auto undo = [&] {
		Focus(Editor().GetTextEditor());
		io->Run(L"!KeyPress:Ctrl+Z");
		Require(State().rows == original && !document.IsModified() && !Editor().HasDraft(), "Timing clipboard Undo did not restore the clean document");
	};
	auto *start = Editor().GetStartEditor();
	auto *end = Editor().GetEndEditor();
	auto *duration = Editor().GetDurationEditor();
	for (auto display : {SubtitleTimeDisplayMode::Ass, SubtitleTimeDisplayMode::Exact}) {
		Click(Editor().GetTimeModeButton(display));
		for (auto *control : {start, end, duration}) {
			partial(control);
			auto const text = control->GetText();
			auto const begin = control->GetCaretBegin(), finish = control->GetCaretEnd();
			auto const before = State();
			for (auto const *key : {L"Ctrl+C", L"Ctrl+X"}) {
				write(L"sentinel");
				io->Run(vl::WString(L"!KeyPress:") + key);
				Require(clipboard->ReadClipboard()->GetText() == text && control->GetText() == text && control->GetCaretBegin() == begin && control->GetCaretEnd() == finish && State() == before,
						"Timing partial-selection copy/cut changed text, selection or shared history, or copied only the selected character");
			}
			record("Whole-field partial copy and non-destructive cut", control);
		}
		auto const ass = display == SubtitleTimeDisplayMode::Ass;
		paste(start, ass ? L"0:00:00.10" : L"0:00:00.100", L"Ctrl+V");
		record("Start paste before Enter", start);
		smoke::CaptureWindow(*window, ass ? "time-clipboard-ass-draft.bmp" : "time-clipboard-exact-draft.bmp");
		io->Run(L"!KeyPress:Enter");
		Require(document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 400 && !Editor().HasDraft() && document.IsModified(), "Timing start paste did not commit on Enter");
		record("Start paste committed", start);
		undo();
		io->Run(L"!KeyPress:Ctrl+Shift+Z");
		Require(document.ActiveLine()->Start.GetMillisecond() == 100 && document.IsModified(), "Timing clipboard Redo lost the committed start");
		undo();
		paste(end, ass ? L"0:00:00.70" : L"0:00:00.700", L"Shift+Insert");
		record("End ShiftInsert draft", end);
		io->Run(L"!KeyPress:Enter");
		Require(document.ActiveLine()->Start.GetMillisecond() == 0 && document.ActiveLine()->End.GetMillisecond() == 700 && !Editor().HasDraft(), "ShiftInsert timing end did not commit on Enter");
		undo();
		paste(duration, ass ? L"0:00:00.30" : L"0:00:00.300", L"Ctrl+V");
		record("Duration paste before Enter", duration);
		io->Run(L"!KeyPress:Enter");
		Require(document.ActiveLine()->Start.GetMillisecond() == 0 && document.ActiveLine()->End.GetMillisecond() == 300 && !Editor().HasDraft(), "Timing duration paste did not commit its range on Enter");
		undo();
		partial(start);
		for (auto const *invalid : {L"", L"not a time", L"0:00:60.10", L"0:00:00.1000", L"0:00:00.1 trailing"}) {
			auto const before = State();
			auto const text = start->GetText();
			auto const begin = start->GetCaretBegin(), finish = start->GetCaretEnd();
			write(invalid);
			io->Run(L"!KeyPress:Ctrl+V");
			Require(start->GetText() == text && start->GetCaretBegin() == begin && start->GetCaretEnd() == finish && State() == before, "Invalid or empty timing clipboard changed the field, selection or document");
		}
		record("Invalid and empty paste rejected", start);
	}
	partial(start);
	io->Run(L"!KeyPress:End");
	auto const unchanged = start->GetText();
	io->Run(vl::WString(L"!KeyPress:Shift+") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
	Require(start->GetText() == unchanged && start->GetCaretEnd().column == unchanged.Length() - 1, "ShiftBackspace did not preserve the timestamp and move left");
	io->Run(vl::WString(L"!KeyPress:Shift+") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_DELETE));
	Require(start->GetText() == unchanged && start->GetCaretEnd().column == unchanged.Length() - 1, "ShiftDelete did not preserve timestamp and caret");
	record("Shift modified deletion preserves mask", start);
	hotkeys->SetHotkeyMap(original_keys);
	for (auto const& [modifier, scenario] : std::array<std::pair<wchar_t const *, char const *>, 3>{{{L"Ctrl+", "Native Ctrl deletion"}, {L"Ctrl+Alt+", "Native AltGr deletion"}, {L"", "framework-os-super-state deletion"}}}) {
		for (auto key : {VKEY::KEY_BACK, VKEY::KEY_DELETE}) {
			Focus(start);
			io->Run(L"!KeyPress:End");
			write(L"modified-key sentinel");
			auto const command = vl::WString(L"!KeyPress:") + modifier + GetCurrentController()->InputService()->GetKeyName(key);
			if (*modifier) {
				io->Run(command);
			}
			else {
				auto *receiver = start->GetFocusableComposition()->GetEventReceiver();
				int reached = 0;
				bool observed_os_super = true;
				auto observer = receiver->previewKey.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
					if (args.code == key) {
						++reached;
						observed_os_super = observed_os_super && args.osSuper;
					}
				});
				auto detach = agi::make_scope_exit([&] { receiver->previewKey.Detach(observer); });
				io->RunWithOSSuper(command);
				trace << "framework-os-super-state receiver\tkey=" << static_cast<int>(key) << "\treached=" << reached << "\tos_super=" << observed_os_super << '\n'
					  << std::flush;
				Require(reached > 0 && observed_os_super, "Owned framework OS Super state did not reach the actual timing receiver");
			}
			Require(State().rows == original && !document.IsModified() && clipboard->ReadClipboard()->GetText() == L"modified-key sentinel", "Native modified deletion committed timing or issued a clipboard command");
			record(scenario, start);
			write(L"0:00:00.000");
			io->Run(L"!KeyPress:Ctrl+V");
			Require(start->GetText() == L"0:00:00.000" && !Editor().HasDraft(), "Modified-key probe could not restore its uncommitted timing field");
		}
	}
	hotkeys->SetHotkeyMap(overridden);
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(false);
	paste(start, L"0:00:00.200", L"Ctrl+V");
	io->Run(L"!KeyPress:End");
	io->Run(L"!Type:1");
	Require(start->GetText() == L"0:00:00.2001", "Freeform timing typing incorrectly retained the overwrite mask after whole-field paste");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 200, "Freeform timing whole-field paste did not commit");
	record("Freeform paste and ordinary insertion", start);
	undo();
	OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(true);
	Click(Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Frame));
	Focus(start);
	io->Run(L"!KeyPress:End");
	write(L"1");
	io->Run(L"!KeyPress:Ctrl+V");
	Require(start->GetText() == L"01" && start->GetSelectionText() == L"" && State().rows == original, "Frame paste used timestamp replacement instead of native insertion");
	partial(start);
	io->Run(L"!KeyPress:Ctrl+X");
	Require(clipboard->ReadClipboard()->GetText() == L"01" && start->GetText() == L"01", "Frame cut did not copy the complete field without deletion");
	io->Run(L"!KeyPress:Enter");
	Require(document.ActiveLine()->Start.GetMillisecond() == 20, "Frame clipboard insertion did not commit the media START midpoint");
	record("Frame native paste and whole-field cut", start);
	undo();
	Click(Editor().GetTimeModeButton(mode));
	hotkeys->SetHotkeyMap(original_keys);
	auto *body = Editor().GetTextEditor();
	Focus(body);
	io->Run(L"!KeyPress:Home");
	io->Run(L"!KeyPress:Shift+Right");
	io->Run(L"!KeyPress:Ctrl+C");
	Require(clipboard->ReadClipboard()->GetText() == L"E" && State().rows == original, "Ordinary body copy lost native selected-text semantics");
	write(L"Z");
	io->Run(L"!KeyPress:Ctrl+V");
	Require(document.ActiveText() == "Znglish: opening line — café" && document.IsModified(), "Ordinary body paste did not replace just its native selection");
	smoke::CaptureWindow(*window, "time-clipboard-body-control.bmp");
	undo();
	Require(State().rows == original && document.SelectedRows() == selected && !Editor().HasDraft() && errors.empty() && static_cast<bool>(trace), "Timing clipboard acceptance changed unrelated content or failed to produce its trace");
	smoke::CaptureWindow(*window, "time-clipboard-restored.bmp");
	Pass("RealWorkflowTimeClipboardAndModifiedKeysRespectNativeInputContracts");
}
void WorkflowSmoke::UiAlignment() {
	// Keep the pixel/PCM oracle above unchanged. This second document exercises
	// a representative dialogue workspace, not font-dependent pixel identities.
	SelectProvider(false, "LsmasNative");
	Open(false, "replacement.mkv");
	SelectProvider(true, "LsmasNative");
	Open(true, "replacement.mkv");
	std::ofstream fixture("ui1-input.ass", std::ios::binary);
	fixture << R"([Script Info]
Title: Main workspace alignment
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,18,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:00.40,Default,Alice,10,10,10,,English: opening line — café
Dialogue: 1,0:00:00.40,0:00:00.80,Default,葵,12,12,12,,日本語の台詞 / 中文对白
Dialogue: 0,0:00:00.80,0:00:01.60,Default,Sam,10,10,10,,مرحبا بالعالم / العربية\NSecond visual line
)";
	for (int row = 3; row < 24; ++row)
		fixture << "Dialogue: 0,0:00:03.00,0:00:04.00,Default,Review,10,10,10,,Row " << row + 1 << ": 中文・日本語 — Review {\\i1}dialogue{\\i0}\n";
	fixture.close();
	Require(static_cast<bool>(fixture), "Cannot write the multilingual UI-1 fixture");
	std::filesystem::copy_file("ui1-input.ass", "ui1-workflow.ass", std::filesystem::copy_options::overwrite_existing);
	// Finish the earlier replacement scenario through its real Save command,
	// then exercise Open with an injected file choice, not a model-only load.
	Click(Editor().GetButton(EditorAction::Save));
	dialogs->path = "ui1-workflow.ass";
	auto const accepted_video = Video().Snapshot();
	auto const accepted_audio = Audio().Snapshot();
	auto const unload_requests = dialogs->associated_unload_requests;
	dialogs->expect_associated_unload = true;
	Click(Editor().GetButton(EditorAction::Open));
	queue.Until([&] { return !loader.IsLoading(); });
	queue.Until([&] { return !dialogs->expect_associated_unload; });
	Require(dialogs->associated_unload_requests == unload_requests + 1 &&
				Video().Snapshot().path == accepted_video.path && Video().Snapshot().source_generation == accepted_video.source_generation &&
				Audio().Snapshot().path == accepted_audio.path && Audio().Snapshot().source_generation == accepted_audio.source_generation,
			"Declining associated-file unload did not preserve the explicit media source identities");
	Require(document.RowCount() == 24 && !document.IsModified() && !document.CanUndo() && !Editor().HasDraft(), "UI-1 document setup did not reset editing state");
	WaitFrame(0);
	window->SetClientSize(Size(1280, 800));
	window->ForceCalculateSizeImmediately();
	CheckAudioView();
	CheckProvider(false, "LsmasNative", "replacement.mkv");
	TimeInput();
	TimeClipboard();
	smoke::CaptureWindow(*window, "ui1-reference.bmp");
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Down");
	WaitFrame(10);
	Require(document.ActiveRow() == 1 && document.ActiveText() == "日本語の台詞 / 中文对白", "UI-1 native row navigation selected the wrong dialogue");
	auto original = State().rows;
	Focus(Editor().GetTextEditor());
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:Edited — 中文 / 日本語 / café");
	Require(document.ActiveText() == "Edited — 中文 / 日本語 / café" && document.CanUndo() && document.IsModified(), "UI-1 native body input did not enter the shared document history");
	Focus(Editor().GetStartEditor());
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:0:00:00.48");
	Focus(Editor().GetEndEditor());
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:0:00:00.92");
	Require(Editor().HasDraft() && document.ActiveLine()->Start.GetMillisecond() == 400 && document.ActiveLine()->End.GetMillisecond() == 800, "UI-1 time input bypassed timing draft isolation");
	io->Run(L"!KeyPress:Enter");
	Require(!Editor().HasDraft() && document.ActiveLine()->Start.GetMillisecond() == 480 && document.ActiveLine()->End.GetMillisecond() == 920, "UI-1 Enter did not commit both time fields");
	auto edited = State().rows;
	for (std::size_t row = 0; row < original.size(); ++row)
		if (row != 1)
			Require(edited[row] == original[row], "UI-1 editing changed an unrelated dialogue");
	Focus(Editor().GetTextEditor());
	io->Run(L"!KeyPress:Ctrl+S");
	Require(!document.IsModified() && !Editor().HasDraft(), "UI-1 save did not establish a clean document checkpoint");
	SubtitleDocument saved;
	saved.Load("ui1-workflow.ass");
	Require(saved.RowCount() == 24 && saved.ReadOnlyFile()->Events.size() == document.ReadOnlyFile()->Events.size(), "UI-1 saved document lost rows");
	auto loaded = saved.ReadOnlyFile()->Events.begin();
	for (auto const& line : document.ReadOnlyFile()->Events) {
		Require(loaded->GetEntryData() == line.GetEntryData(), "UI-1 save changed dialogue text, timing or metadata");
		++loaded;
	}
	io->Run(L"!KeyPress:Ctrl+Z");
	Require(document.ActiveLine()->Start.GetMillisecond() == 400 && document.ActiveLine()->End.GetMillisecond() == 800 && document.ActiveText() == edited[1].text && document.IsModified(), "UI-1 Undo did not restore the saved timing transaction");
	io->Run(L"!KeyPress:Ctrl+Shift+Z");
	Require(State().rows == edited && !document.IsModified(), "UI-1 Redo did not restore the exact saved checkpoint");
	PlayLine(true, true);
	Stop();

	WorkspaceLayout *layout = nullptr;
	for (vl::vint index = 0; index < window->GetChildrenCount(); ++index)
		if (auto *candidate = dynamic_cast<WorkspaceLayout *>(window->GetChild(index)))
			layout = candidate;
	Require(layout != nullptr, "UI-1 cannot inspect the actual compiled workspace layout");
	std::ofstream geometry("ui1-layout.tsv");
	geometry << "capture\tdpi\tregion\tx1\ty1\tx2\ty2\n";
	std::ofstream("status-fields.tsv") << "capture\tdpi\tfield\ttext\tfield_x1\tfield_y1\tfield_x2\tfield_y2\tlabel_x1\tlabel_y1\tlabel_x2\tlabel_y2\tminimum_w\tminimum_h\trows\tactive\trange_anchor\tselected\trevision\tundo\tredo\tmodified\tdraft\txml_path\n";
	std::ofstream grid_probe("ui1-grid.tsv");
	grid_probe << "capture\tphase\tclient_h\tgrid_h\tcontainer_h\tview_h\tvisible\trealized\tfirst\tlast\tfirst_y\tlast_y\tscroll_page\tscroll_total\tscroll_enabled\tscroll_visible\tscroll_position\tviewport_y1\tviewport_y2\trow_h\ttotal_rows\n";
	auto observe_grid = [&](std::string const& name, char const *phase) {
		auto *grid = Editor().GetGrid();
		auto const snapshot = grid->DebugSnapshot();
		auto const first = snapshot.first_visible_row;
		auto const last = snapshot.visible_row_indices.empty() ? -1 : snapshot.visible_row_indices.back();
		auto *first_style = grid->GetArranger()->GetVisibleStyle(first);
		auto *last_style = grid->GetArranger()->GetVisibleStyle(last);
		auto const viewport = grid->GetContainerComposition()->GetGlobalBounds();
		auto *scroll = grid->GetVerticalScroll();
		grid_probe << name << '\t' << phase << '\t' << window->GetClientSize().y << '\t'
				   << grid->GetBoundsComposition()->GetGlobalBounds().Height() << '\t'
				   << grid->GetContainerComposition()->GetGlobalBounds().Height() << '\t'
				   << grid->GetViewSize().y << '\t' << snapshot.visible_rows << '\t' << snapshot.realized_rows << '\t'
				   << first << '\t' << last << '\t' << (first_style ? first_style->GetGlobalBounds().y1 : -1) << '\t'
				   << (last_style ? last_style->GetGlobalBounds().y2 : -1) << '\t'
				   << scroll->GetPageSize() << '\t' << scroll->GetTotalSize() << '\t' << scroll->GetEnabled() << '\t'
				   << scroll->GetVisible() << '\t' << scroll->GetPosition() << '\t' << viewport.y1 << '\t' << viewport.y2 << '\t'
				   << (first_style ? first_style->GetGlobalBounds().Height() : -1) << '\t' << document.RowCount() << '\n';
	};
	auto record = [&](std::string const& name) {
		observe_grid(name, "before-layout");
		window->ForceCalculateSizeImmediately();
		CheckAudioView();
		auto native = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto dpi = GetDpiForWindow(native);
		CheckProvider(false, "LsmasNative", "replacement.mkv");
		smoke::CaptureWindow(*window, name + ".bmp");
		StatusEvidence(*layout, name);
		auto const audio_panel = layout->GetAudioPanelView();
		Require(audio_panel.activity->GetText() == L"" && !audio_panel.activity->GetVisible(),
				"The settled XML audio pane retained its permanent gesture instructions");
		auto const audio_top = layout->GetAudioMount()->GetContainerComposition()->GetGlobalBounds();
		auto const audio_display = audio_panel.display->GetBoundsComposition()->GetGlobalBounds();
		std::ofstream audio_geometry("audio-panel-layout.tsv", std::ios::app);
		for (auto const& [label, composition] : {std::pair{"pane", layout->GetAudioMount()->GetContainerComposition()},
												 {"display", audio_panel.display->GetBoundsComposition()},
												 {"activity", audio_panel.activity->GetBoundsComposition()}}) {
			for (auto *node = static_cast<GuiGraphicsComposition *>(composition); node; node = node->GetParent()) {
				auto const bounds = node->GetGlobalBounds();
				auto const minimum = node->GetCachedMinSize();
				audio_geometry << name << '\t' << label << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\t'
							   << minimum.x << '\t' << minimum.y << '\t' << node->GetVisible() << '\n';
			}
		}
		Require(audio_display.y1 >= audio_top.y1 && audio_display.y1 <= audio_top.y1 + 10 &&
					audio_panel.track_row->GetGlobalBounds().Height() == 0 && audio_panel.activity_row->GetGlobalBounds().Height() == 0,
				"The removed audio header or idle activity row still consumed waveform space");
		auto const toolbar_bounds = audio_panel.toolbar->GetGlobalBounds();
		auto const slider_bounds = audio_panel.slider_group->GetGlobalBounds();
		auto const link_bounds = Audio().GetButton(AudioAction::ToggleLink)->GetBoundsComposition()->GetGlobalBounds();
		auto const options_bounds = Audio().GetButton(AudioAction::SpectrumOptions)->GetBoundsComposition()->GetGlobalBounds();
		auto const amplitude_bounds = audio_panel.amplitude->GetBoundsComposition()->GetGlobalBounds();
		auto const volume_bounds = audio_panel.volume->GetBoundsComposition()->GetGlobalBounds();
		Require(toolbar_bounds.y1 >= audio_display.y2 && toolbar_bounds.x1 >= audio_top.x1 && toolbar_bounds.x2 <= audio_top.x2 &&
					toolbar_bounds.y2 <= audio_top.y2 && slider_bounds.x1 >= audio_display.x2 && amplitude_bounds.y2 <= link_bounds.y1 &&
					volume_bounds.y2 <= link_bounds.y1 && link_bounds.y2 <= options_bounds.y1 && link_bounds.x1 >= slider_bounds.x1 &&
					link_bounds.x2 <= slider_bounds.x2 && options_bounds.x1 == link_bounds.x1 && options_bounds.x2 == link_bounds.x2 &&
					options_bounds.y2 <= slider_bounds.y2,
				"The wx audio toolbar or Link/CH controls escaped their own row and right-hand slider group");
		std::vector<Rect> audio_buttons;
		for (std::size_t index = 0; index < audio_panel.toolbar_buttons.size(); ++index) {
			auto *button = audio_panel.toolbar_buttons[index];
			auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
			Require(button->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() == 24 && bounds.Height() == 24 &&
						bounds.x1 >= toolbar_bounds.x1 && bounds.x2 <= toolbar_bounds.x2 && bounds.y1 >= toolbar_bounds.y1 && bounds.y2 <= toolbar_bounds.y2,
					"A wx audio toolbar icon was clipped or lost its 24-DIP shape");
			for (auto const& previous : audio_buttons)
				Require(bounds.x1 >= previous.x2 || bounds.x2 <= previous.x1 || bounds.y1 >= previous.y2 || bounds.y2 <= previous.y1,
						"Two wx audio toolbar icons overlap after resize");
			audio_buttons.push_back(bounds);
			audio_geometry << name << "\ttoolbar-icon-" << index << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
		}
		for (auto const& [label, bounds] : {std::pair{"toolbar", toolbar_bounds}, {"sliders", slider_bounds}, {"link", link_bounds}, {"CH", options_bounds}})
			audio_geometry << name << '\t' << label << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
		Require(static_cast<bool>(audio_geometry), "Could not write wx audio pane geometry evidence");
		for (auto const& [label, control] : std::array<std::pair<char const *, GuiControl *>, 8>{{{"workspace", layout}, {"toolbar", layout->GetToolbarMount()}, {"status", layout->GetStatusMount()}, {"video", layout->GetVideoMount()}, {"audio", layout->GetAudioMount()}, {"editor", layout->GetEditorMount()}, {"grid", layout->GetGridMount()}, {"body", Editor().GetTextEditor()}}}) {
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			geometry << name << '\t' << dpi << '\t' << label << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
		}
		observe_grid(name, "after-capture");
		auto *grid = Editor().GetGrid();
		auto const rows = grid->DebugSnapshot();
		auto const viewport = grid->GetContainerComposition()->GetGlobalBounds();
		Require(rows.first_visible_row == 0 && rows.visible_rows > 0,
				"UI-1 capture lost the top of its subtitle grid");
		auto const first = grid->GetArranger()->GetVisibleStyle(0)->GetGlobalBounds();
		auto const last = grid->GetArranger()->GetVisibleStyle(rows.visible_row_indices.back())->GetGlobalBounds();
		Require(first.Height() > 0 && first.y1 < viewport.y2,
				"UI-1 capture has no measurable subtitle row viewport");
		auto const expected_rows = std::min<vl::vint>(document.RowCount(), (viewport.y2 - first.y1 + first.Height() - 1) / first.Height());
		auto const content_bottom = first.y1 + document.RowCount() * first.Height();
		Require(rows.visible_rows == expected_rows && last.y2 >= std::min(viewport.y2, content_bottom),
				"UI-1 capture used stale grid arrangement after resize");
		auto *scroll = grid->GetVerticalScroll();
		if (content_bottom > viewport.y2)
			Require(scroll->GetEnabled() && scroll->GetPageSize() == grid->GetViewSize().y && scroll->GetTotalSize() > scroll->GetPageSize(),
					"UI-1 overflowing grid retained stale enabled scroll geometry after resize");
		else
			Require(!scroll->GetEnabled() && scroll->GetPosition() == 0 && rows.visible_rows == document.RowCount() && rows.realized_rows == document.RowCount() && first.y1 >= viewport.y1 && last.y2 <= viewport.y2,
					"UI-1 all-fit grid did not disable scrolling and contain every realized row");
		for (int row = 0; row < rows.visible_rows; ++row)
			Require(rows.visible_row_indices[static_cast<std::size_t>(row)] == row,
					"UI-1 capture skipped a visible subtitle row");
	};
	auto stable = State();
	for (auto const& size : {Size(1280, 800), Size(1040, 740), Size(1600, 1000)}) {
		window->SetClientSize(size);
		record("ui1-" + std::to_string(size.x) + "x" + std::to_string(size.y));
		Require(State() == stable, "UI-1 resizing modified dialogue, selection, timing or history");
	}
	// Revealing the original text must give it a share of the pane below the body
	// rather than let it overlap, and hiding it again must restore the geometry.
	window->SetClientSize(Size(1280, 800));
	// A nested flow re-wraps on a later pass than the resize that triggered it, so read
	// the baseline only once the layout has settled.
	window->ForceCalculateSizeImmediately();
	window->ForceCalculateSizeImmediately();
	auto const pane_height = [&] { return layout->GetEditorMount()->GetBoundsComposition()->GetGlobalBounds().Height(); };
	auto const body_bounds = [&] { return Editor().GetTextEditor()->GetBoundsComposition()->GetGlobalBounds(); };
	auto const hidden = body_bounds();
	auto const band = pane_height();
	Click(Editor().GetShowOriginalCheck());
	Require(Editor().GetShowOriginalCheck()->GetSelected(), "Native UI-1 Show Original input did not reveal the original text");
	window->ForceCalculateSizeImmediately();
	auto const shown = Editor().GetOriginalEditor()->GetBoundsComposition()->GetGlobalBounds();
	Require(shown.Height() > 0 && shown.y1 >= body_bounds().y2, "The revealed original editor did not take its own row below the body");
	// The extra rows cannot fit in the pane's standing minimum, so the band grows to
	// hold them and the body keeps its height instead of collapsing to its floor.
	Require(pane_height() > band && body_bounds().Height() * 2 > hidden.Height(),
			"Showing the original row squeezed the body instead of growing the editor pane");
	smoke::CaptureWindow(*window, "ui1-show-original.bmp");
	Click(Editor().GetShowOriginalCheck());
	Require(!Editor().GetShowOriginalCheck()->GetSelected(), "Native UI-1 Show Original input did not hide the original text");
	window->ForceCalculateSizeImmediately();
	auto const restored = body_bounds();
	Require(restored.x1 == hidden.x1 && restored.y1 == hidden.y1 && restored.x2 == hidden.x2 && restored.y2 == hidden.y2 && pane_height() == band,
			"Hiding the original editor did not restore the body's geometry and the band height");
	Require(State() == stable, "Toggling the original text row modified dialogue, selection, timing or history");
	std::ofstream state("ui1-state.txt");
	state << "rows=24\nactive=2\nstart_ms=480\nend_ms=920\ntext=" << document.ActiveText() << "\nsaved_checkpoint=true\nreal_video=replacement.mkv\nreal_audio=replacement.mkv\nsilent_pcm_audition=true\n";
	state << "tab_focus=";
	Focus(Editor().GetStartEditor());
	io->Run(L"!KeyPress:Tab");
	Require(window->GetGraphicsHost()->GetFocusedComposition() == Editor().GetEndEditor()->GetFocusableComposition(), "UI-1 Tab did not move from start to end time");
	io->Run(L"!KeyPress:Shift+Tab");
	Require(window->GetGraphicsHost()->GetFocusedComposition() == Editor().GetStartEditor()->GetFocusableComposition(), "UI-1 Shift+Tab did not reverse the time-field traversal");
	for (int step = 0; step < 8; ++step) {
		auto *focus = window->GetGraphicsHost()->GetFocusedComposition();
		char const *name = focus == Editor().GetStartEditor()->GetFocusableComposition() ? "start" : focus == Editor().GetEndEditor()->GetFocusableComposition() ? "end"
																								 : focus == Editor().GetTextEditor()->GetFocusableComposition()  ? "body"
																								 : focus == Editor().GetGrid()->GetFocusableComposition()        ? "grid"
																																								 : "other";
		state << (step ? "," : "") << name;
		if (std::string_view(name) == "other" && focus && focus->GetRelatedControl()) {
			auto text = vl::wtou8(focus->GetRelatedControl()->GetText());
			state << '[' << reinterpret_cast<char const *>(text.Buffer()) << ']';
		}
		io->Run(L"!KeyPress:Tab");
	}
	state << '\n';
	Focus(Editor().GetTextEditor());
	auto body = Editor().GetTextEditor()->GetText();
	io->Run(L"!KeyPress:Tab");
	auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
	bool const focus_moved = focused && focused != Editor().GetTextEditor()->GetFocusableComposition();
	bool const text_preserved = Editor().GetTextEditor()->GetText() == body;
	bool const document_preserved = State().rows == edited && !document.IsModified();
	state << "body_tab_focus_moved=" << focus_moved << "\nbody_tab_text_preserved=" << text_preserved
		  << "\nbody_tab_document_preserved=" << document_preserved << '\n';
	auto record_hidden_stops = [&](auto&& visit, GuiControl *control, char const *panel) -> void {
		auto *tab = control->QueryTypedService<IGuiTabAction>();
		auto *target = control->GetFocusableComposition();
		if (target && tab && tab->IsTabAvailable() && tab->IsTabEnabled() && !target->GetEventuallyVisible()) {
			auto caption = vl::wtou8(control->GetText());
			state << "hidden_tab_stop=" << panel << '\t' << reinterpret_cast<char const *>(caption.Buffer()) << '\n';
		}
		for (vl::vint index = 0; index < control->GetChildrenCount(); ++index)
			visit(visit, control->GetChild(index), panel);
	};
	state << "body_tab_accepts_text=" << Editor().GetTextEditor()->GetAcceptTabInput() << '\n';
	record_hidden_stops(record_hidden_stops, layout, "workspace");
	Require(focus_moved && focused->GetEventuallyVisible() && text_preserved && document_preserved,
			"UI-1 body Tab did not reach visible focus with unchanged subtitle content");
	{
		auto *entries = OPT_SET("Subtitle/Edit Box/Command Buttons/Commands");
		auto *enabled = OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled");
		auto const previous_entries = entries->GetListString();
		auto const previous_enabled = enabled->GetBool();
		auto restore_bar = agi::make_scope_exit([&] {
			entries->SetListString(previous_entries);
			enabled->SetBool(previous_enabled);
		});
		entries->SetListString({"edit/line/duplicate"});
		enabled->SetBool(true);
		smoke::FlushOwnedWindowTasks(*window);
		window->ForceCalculateSizeImmediately();
		auto const buttons = Editor().GetCommandButtons();
		Require(buttons.size() == 1 && buttons.front().first == "edit/line/duplicate", "Configured Tab fixture command is missing");
		auto *command = buttons.front().second;
		auto *tab = command->QueryTypedService<IGuiTabAction>();
		auto *command_focus = command->GetFocusableComposition();
		auto *body_focus = Editor().GetTextEditor()->GetFocusableComposition();
		Require(tab && command_focus && command->GetEnabled() && command_focus->GetEventuallyVisible(),
				"The configured command was disabled or hidden while the Commands Bar was shown");
		Focus(command);
		enabled->SetBool(false);
		Require(window->GetGraphicsHost()->GetFocusedComposition() == body_focus && !command_focus->GetEventuallyVisible(),
				"Hiding the Commands Bar did not release its focused command to the body");
		auto const publications = Editor().DebugCommandWork().publications;
		Editor().RefreshCommandPresentation();
		Require(Editor().DebugCommandWork().publications > publications && Editor().QueryCommand("edit/line/duplicate").enabled,
				"The hidden-bar fixture did not republish an enabled command");
		io->Run(L"!KeyPress:Tab");
		auto *next_focus = window->GetGraphicsHost()->GetFocusedComposition();
		bool const tab_available = tab->IsTabAvailable();
		bool const tab_enabled = tab->IsTabEnabled();
		state << "hidden_command_tab_available=" << tab_available << "\nhidden_command_tab_enabled=" << tab_enabled
			  << "\nhidden_bar_tab_left_body=" << (next_focus && next_focus != body_focus)
			  << "\nhidden_bar_tab_document_preserved=" << (State() == stable) << '\n' << std::flush;
		Require(!(tab_available && tab_enabled) && next_focus && next_focus != body_focus && next_focus->GetEventuallyVisible() && State() == stable,
				"A hidden, republished Commands Bar command intercepted Tab from the body or changed the document");
		enabled->SetBool(true);
		window->ForceCalculateSizeImmediately();
		Require(command->GetEnabled() && command_focus->GetEventuallyVisible(), "Showing the Commands Bar did not restore the enabled command");
	}
	Require(static_cast<bool>(geometry) && static_cast<bool>(state) && errors.empty(), "UI-1 artifacts failed or the workspace reported errors");
	StatusWorkflow(*layout);
	window->SetClientSize(Size(1400, 1040));
	Pass("RealWorkflowMultilingualEditingSaveHistoryAndWorkspaceResize");
}
void WorkflowSmoke::StatusEvidence(WorkspaceLayout& layout, std::string const& name) {
	window->ForceCalculateSizeImmediately();
	auto const view = layout.GetStatusView();
	Require(view.table && Editor().GetStatusLabel() == view.labels[1] && Editor().GetSummaryLabel() == view.labels[3],
			"Status fields are not the compiled workspace XML labels");
	auto const table = view.table->GetGlobalBounds();
	auto const mount = layout.GetStatusMount()->GetContainerComposition()->GetGlobalBounds();
	Require(table.Width() > 0 && table.Height() > 0 && table.x1 >= mount.x1 && table.x2 <= mount.x2 && table.y1 >= mount.y1 && table.y2 <= mount.y2,
			"Status fieldset escaped its XML mount after layout");
	std::ofstream trace("status-fields.tsv", std::ios::app);
	auto const native = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	for (std::size_t index = 0; index < view.labels.size(); ++index) {
		auto *label = view.labels[index];
		auto *cell = view.table->GetSitedCell(0, static_cast<vl::vint>(index));
		Require(label && cell, "A compiled XML status field is missing");
		auto const field = cell->GetGlobalBounds();
		auto const bounds = label->GetBoundsComposition()->GetGlobalBounds();
		auto const minimum = label->GetBoundsComposition()->GetCachedMinSize();
		auto const text = vl::wtou8(label->GetText());
		trace << name << '	' << GetDpiForWindow(native) << '	' << index << '	' << reinterpret_cast<char const *>(text.Buffer()) << '	'
			  << field.x1 << '	' << field.y1 << '	' << field.x2 << '	' << field.y2 << '	'
			  << bounds.x1 << '	' << bounds.y1 << '	' << bounds.x2 << '	' << bounds.y2 << '	' << minimum.x << '	' << minimum.y << '	'
			  << document.RowCount() << '	' << document.ActiveRow() << '	' << document.AnchorRow() << '	' << document.SelectedRows().size() << '	'
			  << document.Revision() << '	' << document.CanUndo() << '	' << document.CanRedo() << '	' << document.IsModified() << '	' << Editor().HasDraft()
			  << "	workspace.xml/statusTable/" << index << '\n';
		trace.flush();
		Require(label->GetBoundsComposition()->GetEventuallyVisible() && field.Width() > 0 && field.Height() > 0 &&
					field.x1 >= table.x1 && field.x2 <= table.x2 && field.y1 >= table.y1 && field.y2 <= table.y2 &&
					bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= field.x1 && bounds.x2 <= field.x2 && bounds.y1 >= field.y1 && bounds.y2 <= field.y2,
				"A status field or label was clipped outside its XML fieldset: " + name + " field=" + std::to_string(index));
		if (index > 0)
			Require(view.table->GetSitedCell(0, static_cast<vl::vint>(index - 1))->GetGlobalBounds().x2 <= field.x1,
					"Status fields overlap after workspace resize");
	}
	Require(static_cast<bool>(trace), "Cannot write actual status text and geometry evidence");
}
void WorkflowSmoke::StatusWorkflow(WorkspaceLayout& layout) {
	auto const view = layout.GetStatusView();
	auto capture = [&](std::string const& name) {
		StatusEvidence(layout, name);
		smoke::CaptureWindow(*window, name + ".bmp");
	};
	auto check_selection = [&](std::size_t count) {
		auto const expected = count > 1 ? vl::itow(static_cast<vl::vint>(count)) + L" lines selected" : vl::WString();
		Require(document.SelectedRows().size() == count && view.labels[3]->GetText() == expected,
				"Status selection count does not match native grid selection");
		Require(view.labels[0]->GetText() == L"", "Unimplemented pinned-anchor status displayed the grid range-selection anchor");
	};
	std::ofstream timers("status-timers.tsv");
	timers << "scenario\telapsed_ms\tdeadline_ms\tactivity\n";
	auto wait_timer = [&](char const *scenario) {
		auto const start = Clock::now();
		auto const deadline = start + std::chrono::milliseconds(10100);
		while (Clock::now() < deadline) {
			smoke::FlushOwnedWindowTasks(*window);
			queue.Flush();
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		smoke::FlushOwnedWindowTasks(*window);
		auto const elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
		timers << scenario << '\t' << elapsed << "\t10100\t" << StatusText() << '\n'
			   << std::flush;
		Require(elapsed >= 10100 && elapsed < 12000 && static_cast<bool>(timers), "Status timer pumping exceeded its finite bound or failed to write evidence");
	};
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Home");
	check_selection(1);
	auto const initial = State();
	auto const range_anchor = document.AnchorRow();
	io->Run(L"!KeyPress:Shift+Down");
	check_selection(2);
	Require(document.AnchorRow() == range_anchor && document.ActiveRow() == 1, "Native two-line selection moved its range anchor");
	capture("status-select-two");
	io->Run(L"!KeyPress:Shift+Down");
	check_selection(3);
	Require(document.AnchorRow() == range_anchor && document.ActiveRow() == 2 && State().rows == initial.rows && document.CanUndo() == initial.undo && document.CanRedo() == initial.redo,
			"Native three-line selection changed the range anchor, content or history");
	capture("status-select-three");
	io->Run(L"!KeyPress:Home");
	check_selection(1);
	auto *body_editor = Editor().GetTextEditor();
	Focus(body_editor);
	std::ofstream history("status-history.tsv");
	history << "stage\tbody_focused\tstock_undo\tstock_redo\tcaption\trevision\tcommitted_revision\tactive\tundo\tredo\tmodified\tsnapshot\n";
	auto record_history = [&](std::string_view stage) {
		auto const caption = vl::wtou8(view.labels[2]->GetText());
		auto const snapshot = "status-history-" + std::string(stage) + ".ass";
		history << stage << '\t' << (GetFocusedDocumentViewer(*window) == body_editor) << '\t' << body_editor->CanUndo() << '\t' << body_editor->CanRedo()
				<< '\t' << reinterpret_cast<char const *>(caption.Buffer()) << '\t' << document.Revision() << '\t' << document.CommittedRevision()
				<< '\t' << document.ActiveRow() << '\t' << document.CanUndo() << '\t' << document.CanRedo() << '\t' << document.IsModified()
				<< '\t' << snapshot << '\n' << std::flush;
		Require(static_cast<bool>(history), "Cannot retain status history evidence");
		// Write the in-memory ASS without saving the live document or changing its history.
		AssWriteOptions const options{.write_project_garbage = true, .write_extradata = true};
		WriteAssFileForCore(document.ReadOnlyFile(), snapshot, {}, "UTF-8", options);
		std::ifstream bytes(snapshot, std::ios::binary);
		Require(static_cast<bool>(bytes), "Cannot read the complete status history snapshot");
		return std::string{std::istreambuf_iterator<char>(bytes), std::istreambuf_iterator<char>()};
	};
	auto const baseline_bytes = record_history("saved");
	constexpr auto undo_caption = L"Undo Subtitle Change";
	constexpr auto redo_caption = L"Redo Subtitle Change";
	auto const previous_command = view.labels[2]->GetText();
	io->Run(L"!KeyPress:End");
	io->Run(L"!Type: status probe");
	Require(view.labels[2]->GetText() == previous_command && document.CanUndo() && !document.CanRedo() && document.IsModified() &&
				document.ActiveText() == initial.rows[0].text + " status probe",
			"Typing changed the command caption or failed to append the probe to shared history");
	Require(GetFocusedDocumentViewer(*window) == body_editor && !body_editor->CanUndo() && !body_editor->CanRedo(),
			"The focused subtitle body must use shared history for native input");
	auto const typed = State();
	auto const typed_commit = document.CommittedRevision();
	Require(previous_command != redo_caption, "Disabled Redo needs a distinct previous command caption");
	io->Run(L"!KeyPress:Ctrl+Shift+Z");
	Require(State() == typed && document.CommittedRevision() == typed_commit && view.labels[2]->GetText() == previous_command,
			"Disabled Redo changed the model or recent-command field");
	auto const edited_bytes = record_history("before-undo");
	Require(edited_bytes != baseline_bytes, "Status history edit did not change the complete subtitle bytes");
	io->Run(L"!KeyPress:Ctrl+Z");
	Require(record_history("after-undo") == baseline_bytes && State().rows == initial.rows && document.Revision() == typed.revision + 1 &&
				document.CommittedRevision() == typed_commit + 1 && document.CanRedo() && !document.IsModified(),
			"Native Undo did not restore the complete saved subtitle state in one history step");
	Require(view.labels[2]->GetText() == undo_caption, "Registered Undo did not publish its workspace menu caption");
	io->Run(L"!KeyPress:Ctrl+Shift+Z");
	Require(record_history("after-redo") == edited_bytes && State().rows == typed.rows && document.Revision() == typed.revision + 2 &&
				document.CommittedRevision() == typed_commit + 2 && !document.CanRedo() && document.IsModified(),
			"Native Redo did not restore the complete edited subtitle state in one history step");
	Require(view.labels[2]->GetText() == redo_caption, "Registered Redo did not publish its workspace menu caption");
	io->Run(L"!KeyPress:Ctrl+Z");
	Require(record_history("restored") == baseline_bytes && State().rows == initial.rows && document.CanRedo() && !document.IsModified() &&
				view.labels[2]->GetText() == undo_caption,
			"Status command probe failed to restore the saved checkpoint and Undo caption");
	StatusEvidence(layout, "status-command-undo");
	io->Run(L"!KeyPress:Ctrl+S");
	Require(StatusText() == "Saved as ASS (UTF-8).", "Native Save did not publish its transient activity");
	capture("status-command-transient");
	auto const saved_command = view.labels[2]->GetText();
	auto const saved_state = State();
	auto const saved_anchor = view.labels[0]->GetText();
	auto const saved_selection = view.labels[3]->GetText();
	wait_timer("transient-to-idle");
	Require(StatusText().empty() && view.labels[2]->GetText() == saved_command && view.labels[0]->GetText() == saved_anchor && view.labels[3]->GetText() == saved_selection && State() == saved_state,
			"Expired transient activity did not clear independently of command, anchor, selection and shared history: " + StatusText());
	capture("status-expired-idle");
	Focus(Editor().GetStartEditor());
	io->Run(L"!KeyPress:Ctrl+A");
	io->Run(L"!Type:0:00:00.08");
	Require(Editor().HasDraft() && State().rows == saved_state.rows, "Status draft scenario committed timing instead of staging it");
	auto const before_copy = State();
	auto const error_count = errors.size();
	Require(row_clipboard->writes == 0 && !row_clipboard->allow_write, "Status copy started outside its isolated row-clipboard write scope");
	{
		row_clipboard->allow_write = true;
		auto restore_clipboard_guard = agi::make_scope_exit([&] { row_clipboard->allow_write = false; });
		Click(Editor().GetButton(EditorAction::CopyLines));
	}
	Require(row_clipboard->writes == 1 && !row_clipboard->allow_write && errors.size() == error_count && State() == before_copy &&
				!row_clipboard->data.text.empty() && aegisub::subtitle_clipboard::CountPasteLines(row_clipboard->data) == 1,
			"Native row copy failed its scoped clipboard write or changed document, draft, caret or history");
	AssDialogue copied(row_clipboard->data.exact);
	Require(copied.Text.get() == document.ActiveText() && copied.Start.GetMillisecond() == before_copy.rows[0].first && copied.End.GetMillisecond() == before_copy.rows[0].last,
			"Native row copy wrote the wrong dialogue or staged rather than committed timing");
	auto const draft_command = view.labels[2]->GetText();
	Require(draft_command == L"Copy Lines" && draft_command != saved_command, "Native registered copy did not publish its XML command caption while timing remained staged");
	auto const draft_state = State();
	auto const draft_activity = StatusText();
	Require(draft_activity == "Timing is staged. Press Enter in a time field or use the Timing menu to commit.", "Timing draft did not show its persistent status");
	StatusEvidence(layout, "status-draft-pending-transient");
	wait_timer("transient-over-persistent-draft");
	Require(StatusText() == draft_activity && State() == draft_state && view.labels[2]->GetText() == draft_command && view.labels[0]->GetText() == saved_anchor && view.labels[3]->GetText() == saved_selection,
			"Persistent timing-draft status disappeared after the transient lifetime");
	capture("status-draft-expired");
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Down");
	Require(document.ActiveRow() == 1 && !Editor().HasDraft() && State().rows == initial.rows && !document.IsModified() && StatusText().empty(),
			"Native row navigation did not retire the uncommitted timing draft and reveal idle status without changing dialogue");
	Pass("RealWorkflowStatusFieldsTrackNativeSelectionCommandsAndTimedActivity");
}
void WorkflowSmoke::ColorPick() {
	// Row 0 starts at 0 ms, so navigating there is also the seek whose frame the pick
	// reads, and the pane keeps its letterbox from the UI-1 resize.
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Home");
	WaitFrame(0);
	auto const initial = Draw(0, true);
	Focus(Editor().GetTextEditor());
	io->Run(L"!KeyPress:Home");
	auto const baseline = document.ActiveText();
	Require(baseline == "English: opening line — café" && Video().Snapshot().width == 320 && Video().Snapshot().height == 180,
			"Video color picking started from an unexpected row or displayed extent");
	auto *display = Video().GetDisplayComposition();
	auto const pane = display->GetCachedBounds();
	auto const surface = Video().DebugSurfaceSnapshot();
	// The surface reports its letterbox in device pixels while pointer input arrives
	// in the pane's 96-dpi units, so the sample points are named in the input space.
	auto const scale_x = static_cast<double>(pane.Width()) / surface.width;
	auto const scale_y = static_cast<double>(pane.Height()) / surface.height;
	auto image_point = [&](double fraction_x, double fraction_y) {
		return std::pair{static_cast<int>((surface.viewport.x + fraction_x * surface.viewport.width) * scale_x),
						 static_cast<int>((surface.viewport.y + fraction_y * surface.viewport.height) * scale_y)};
	};
	// The frame is one flat colour, so the pixel the pick reports is what shows the
	// click was mapped through the letterbox instead of read off the pane.
	auto require_pixel = [](std::string const& status, double fraction_x, double fraction_y) {
		auto const at = status.find("@ ");
		Require(at != std::string::npos, "The finished pick reported no pixel: " + status);
		std::istringstream pixel(status.substr(at + 2));
		int x = 0, y = 0;
		char comma = 0;
		pixel >> x >> comma >> y;
		Require(comma == ',' && std::abs(x - static_cast<int>(fraction_x * 320)) <= 3 && std::abs(y - static_cast<int>(fraction_y * 180)) <= 3,
				"The reported pixel does not follow the letterboxed frame: " + status);
	};
	auto const nominal = Color(0, true);
	auto require_tag = [&](std::string const& tag) {
		auto const text = document.ActiveText();
		auto const found = text.find(tag + "&H");
		Require(found != std::string::npos, "The pick wrote no " + tag + " colour tag: " + text);
		auto const value = text.substr(found + tag.size() + 2, 6);
		auto byte = [&](int index) { return std::stoi(value.substr(index * 2, 2), nullptr, 16); };
		// The tag orders blue, green, red; the fixture names the frame's RGB.
		for (int channel = 0; channel < 3; ++channel)
			Require(std::abs(byte(2 - channel) - static_cast<int>(nominal[channel])) <= 2,
					"The sampled colour differs from the real frame at channel " + std::to_string(channel) + ": " + value);
	};
	WorkspaceLayout *color_layout = nullptr;
	for (vl::vint index = 0; index < window->GetChildrenCount(); ++index)
		if (auto *candidate = dynamic_cast<WorkspaceLayout *>(window->GetChild(index)))
			color_layout = candidate;
	Require(color_layout, "Cannot inspect recent color gestures in the compiled XML status bar");
	auto sample = [&](EditorAction action, std::string const& tag, double fraction_x, double fraction_y, char const *armed_artifact, wchar_t const *command_caption) {
		auto const before = document.ActiveText();
		DoubleClick(Editor().GetButton(action));
		Require(Video().IsColorPickArmed(), "A double-clicked colour button did not arm a video pick");
		Require(color_layout->GetStatusView().labels[2]->GetText() == command_caption, "A native color double-click did not publish its registered video-pick command");
		Require(window->GetGraphicsHost()->GetFocusedComposition() == display, "Arming a video pick left the keyboard with the edit box");
		Require(StatusText().find("click the video to sample") != std::string::npos, "An armed video pick did not say how to use it");
		Require(document.ActiveText() == before, "Arming a pick wrote a colour before a pixel was read");
		// The armed hint is the only visible sign of the waiting pick, so it is
		// recorded with the video pane the user is about to click.
		if (armed_artifact)
			smoke::CaptureWindow(*window, armed_artifact);
		auto const point = image_point(fraction_x, fraction_y);
		// The magnifier is the armed pick's pointer feedback, so it is already open
		// and naming its prediction before the click that confirms it.
		Mouse(display, L"!MouseMove:", point.first, point.second);
		auto *zoom = Video().DebugColorZoomWindow();
		Require(zoom && !Video().DebugColorZoomGrid().empty(), "Hovering the video with an armed pick showed no magnifier");
		auto const badge = Video().DebugColorZoomBadge();
		auto const predicted = badge.find(" -> &H");
		Require(predicted != std::string::npos, "The magnifier badge names no predicted color: " + badge);
		if (armed_artifact) {
			smoke::CaptureWindow(*window, armed_artifact);
			smoke::CaptureWindow(*zoom, "color-pick-magnifier.bmp");
		}
		Mouse(display, L"!LeftClick:", point.first, point.second);
		Require(!Video().IsColorPickArmed(), "Sampling the video left the pick armed");
		Require(Video().DebugColorZoomGrid().empty() && zoom->GetNativeWindow()->GetBounds().x1.value < -10000,
				"The finished pick left its magnifier on screen");
		require_tag(tag);
		// What the magnifier promised while the pointer waited is what the click wrote.
		Require(document.ActiveText().find(tag + "&H" + badge.substr(predicted + 6, 6)) != std::string::npos,
				"The magnifier predicted a different color than the pick wrote: " + badge);
		Require(StatusText().find("video color pick: region") != std::string::npos, "The finished pick reported no region: " + StatusText());
		require_pixel(StatusText(), fraction_x, fraction_y);
		Require(color_layout->GetStatusView().labels[2]->GetText() == command_caption, "Finishing a video pick replaced the recent command with its activity report");
		StatusEvidence(*color_layout, "status-color-" + std::to_string(static_cast<int>(action)));
		// The colour write re-renders the overlay, which the next arm must not race.
		WaitFrame(0);
	};
	sample(EditorAction::ColorPrimary, "\\c", .5, .5, "color-pick-armed.bmp", L"Primary Color from Video");
	sample(EditorAction::ColorSecondary, "\\2c", .5, .75, nullptr, L"Secondary Color from Video");
	sample(EditorAction::ColorOutline, "\\3c", .25, .5, nullptr, L"Outline Color from Video");
	sample(EditorAction::ColorShadow, "\\4c", .75, .5, nullptr, L"Shadow Color from Video");
	// The magnifier follows the pointer, keeps a parked pointer on the frame the
	// video stepped to, and goes away when either the pointer or the pick does.
	DoubleClick(Editor().GetButton(EditorAction::ColorPrimary));
	auto const grid_sum = [](std::vector<agi::Color> const& grid) {
		int total = 0;
		for (auto const& color : grid)
			total += color.r + color.g + color.b;
		return total;
	};
	auto const west = image_point(.25, .25);
	Mouse(display, L"!MouseMove:", west.first, west.second);
	auto *zoom = Video().DebugColorZoomWindow();
	Require(zoom && !Video().DebugColorZoomGrid().empty(), "Hovering the video with an armed pick showed no magnifier");
	Require(Video().DebugColorZoomGrid().size() == 17 * 17, "The magnifier drew a grid that is not seventeen squared pixels");
	auto const placed = zoom->GetNativeWindow()->GetBounds().LeftTop();
	auto const east = image_point(.75, .25);
	Mouse(display, L"!MouseMove:", east.first, east.second);
	auto const moved = zoom->GetNativeWindow()->GetBounds().LeftTop();
	Require(moved.x != placed.x || moved.y != placed.y, "The magnifier did not follow the pointer across the video");
	auto const parked_sum = grid_sum(Video().DebugColorZoomGrid());
	auto const accepted_zoom = Video().DebugAcceptedFrameCount();
	Video().Seek(12);
	WaitFrame(12, accepted_zoom);
	Require(grid_sum(Video().DebugColorZoomGrid()) != parked_sum, "A parked pointer kept the magnifier on the former frame");
	Mouse(Video().GetSeekBar()->GetBoundsComposition(), L"!MouseMove:", 6, 6);
	Require(Video().DebugColorZoomGrid().empty() && zoom->GetNativeWindow()->GetBounds().x1.value < -10000,
			"The magnifier stayed after the pointer left the video");
	Mouse(display, L"!MouseMove:", east.first, east.second);
	Require(!Video().DebugColorZoomGrid().empty(), "The magnifier did not return when the pointer did");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(!Video().IsColorPickArmed() && Video().DebugColorZoomGrid().empty(), "A cancelled pick left its magnifier on screen");
	Video().Seek(0);
	WaitFrame(0, Video().DebugAcceptedFrameCount());
	auto const tagged = document.ActiveText();
	// A row selection move also advances the document revision, so the committed rows
	// are what shows a cancelled pick never wrote a colour.
	auto const committed = State().rows;
	smoke::CaptureWindow(*window, "color-picked.bmp");

	// Escape and right-click are the two ways out of the armed mode, and neither may
	// leave a colour behind.
	DoubleClick(Editor().GetButton(EditorAction::ColorPrimary));
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(!Video().IsColorPickArmed(), "Escape did not cancel the video pick");
	Require(window->GetGraphicsHost()->GetFocusedComposition() == Editor().GetTextEditor()->GetFocusableComposition(), "A cancelled pick did not return the keyboard to the body");
	DoubleClick(Editor().GetButton(EditorAction::ColorPrimary));
	auto const middle = image_point(.5, .25);
	Mouse(display, L"!RightClick:", middle.first, middle.second);
	Require(!Video().IsColorPickArmed(), "A right click did not cancel the video pick");
	Require(document.ActiveText() == tagged && State().rows == committed, "Cancelling a video pick wrote a colour");

	// A pick writes where the button was pressed. A moved caret makes the waiting
	// click stale, and a moved active row ends the wait through the document.
	DoubleClick(Editor().GetButton(EditorAction::ColorOutline));
	Focus(Editor().GetTextEditor());
	io->Run(L"!KeyPress:Right");
	auto const stale = image_point(.5, .5);
	Mouse(display, L"!LeftClick:", stale.first, stale.second);
	Require(!Video().IsColorPickArmed() && document.ActiveText() == tagged && State().rows == committed, "A pick whose caret moved wrote a colour anyway");
	Require(StatusText().find("changed meanwhile") != std::string::npos, "The stale pick did not say why it wrote nothing: " + StatusText());
	DoubleClick(Editor().GetButton(EditorAction::ColorOutline));
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Down");
	Require(!Video().IsColorPickArmed() && State().rows == committed, "Changing the active row left the video pick armed or wrote a colour");

	// Undo retires each pick as its own history entry and the overlay returns to the
	// frame the phase found. The cancel above returned the keyboard to the body, so
	// the grid is focused again before the row is put back.
	Focus(Editor().GetGrid());
	io->Run(L"!KeyPress:Home");
	WaitFrame(0);
	for (int step = 0; step < 4; ++step) {
		auto const accepted = Video().DebugAcceptedFrameCount();
		Click(Editor().GetButton(EditorAction::Undo));
		WaitFrame(0, accepted);
	}
	Require(document.ActiveText() == baseline && document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0}, "Undo did not retire the four video picks");
	Require(Draw(0, true) == initial, "Undo did not restore the overlay the picks were written into");
	// wx's colour tooltip carries a second line telling the user the button also picks
	// from the video. The host's tooltip popups do not size to their text yet, so what
	// is verified here is that the hint reached the button's tooltip control.
	auto const hint = vl::wtou8(Editor().GetButton(EditorAction::ColorPrimary)->GetTooltipControl()->GetText());
	Require(std::string_view(reinterpret_cast<char const *>(hint.Buffer()), static_cast<std::size_t>(hint.Length())).find("Double-click to pick this color straight from the video.") != std::string_view::npos,
			"The colour tooltip lost wx's double-click hint");
	smoke::CaptureWindow(*window, "color-pick.bmp");
	std::ofstream oracle("color-pick.txt");
	oracle << "video=replacement.mkv\nprovider=" << Video().Snapshot().selected_provider << "\nframe=0\nrow=0\nnominal_rgb="
		   << static_cast<int>(nominal[0]) << ',' << static_cast<int>(nominal[1]) << ',' << static_cast<int>(nominal[2])
		   << "\ntags=\\c,\\2c,\\3c,\\4c\nsamples=center,low,west,east\ncancels=escape,right-click,stale-caret,row-change\nrestored_by_undo=true\n";
	Require(static_cast<bool>(oracle) && errors.empty(), "Video color pick artifacts failed or the workspace reported errors");
	Pass("RealWorkflowColorButtonsSampleTheDisplayedFrame");
}
void WorkflowSmoke::Shutdown() {
	auto before = State();
	auto error_count = errors.size();
	queue.Until([&] { return !Audio().ContentData().pending; });
	queue.Flush();
	queue.Watch(pcm->Worker());
	auto accepted = Video().DebugAcceptedFrameCount();
	Video().Seek(37);
	auto count = pcm->Ranges().size();
	Require(workspace->MediaCommands().Execute("audio/play/current"), "Pending-close current-range audition command unknown");
	pcm->WaitRanges(count + 1);
	queue.WaitWatchedPost();
	Require(Video().Snapshot().frame_pending && Video().DebugAcceptedFrameCount() == accepted && Audio().Snapshot().starting && !Audio().Snapshot().playing, "Shutdown did not hold a real PCM-worker playback publication while a video seek was pending");
	// The precise queued evidence is the PCM worker publication, not an arbitrary
	// Skia callback. Video has an unaccepted seek and a real prepared replacement;
	// this test does not claim its frame or open completion is already queued.
	auto prepared = gates->opened_video.load();
	auto gate = gates->Arm(false);
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	dialogs->path = "primary.mkv";
	Click(Video().GetButton(VideoAction::Open));
	gate->WaitEntered();
	Require(gates->opened_video == prepared + 1 && Video().Snapshot().opening && Audio().Snapshot().playback_id == 0, "Shutdown fixture did not prepare a real replacement while revoking pending output");
	gate->Release();
	auto reads = pcm->Ranges().size();
	workspace.reset();
	auto drained = queue.Flush();
	Require(drained > 0 && errors.size() == error_count && pcm->Ranges().size() == reads && pcm->created > 0 && pcm->destroyed == pcm->created && !pcm->playing && !pcm->wrong_thread && document.Revision() == before.revision && document.ActiveRow() == before.active && document.SelectedRows() == before.selected && document.ActiveText() == before.rows[before.active].text && document.CanUndo() == before.undo && document.CanRedo() == before.redo, "Destroyed real-media owner accepted stale callbacks, retained output or mutated shared history");
	Require(window->GetShortcutKeyManager() == previous, "Real workflow failed to restore its previous shortcut manager");
	io->Run(L"!KeyPress:F1");
	Require(previous->calls == 1, "Restored manager did not receive owned native IO after real-provider shutdown");
	io->Run(L"!KeyPress:Alt+A");
	io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(pcm->Ranges().size() == reads && errors.size() == error_count && document.Revision() == before.revision, "Post-shutdown native input reached retired real-media callbacks");
	Pass("RealWorkflowShutdownRevokesQueuedRealMediaCallbacks");
}
void WorkflowSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create real-media workflow report");
	smoke::RequireIsolatedKeyDesktop();
	Require(std::filesystem::is_regular_file("primary.mkv") && std::filesystem::is_regular_file("replacement.mkv") && std::filesystem::is_regular_file("multitrack.mkv"), "Supervised real AV fixtures were not staged");
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Real-media runtime failed: " + error);
	OPT_SET("Audio/Display/Skia/Enabled")->SetBool(true);
	OPT_SET("Audio/Spectrum")->SetBool(false);
	Require(OPT_GET("Audio/Cache/Type")->GetInt() == 1, "Real workflow requires the repository's default RAM cache chain");
	std::ofstream("broken.mkv", std::ios::binary) << "not an AV container\n";
	std::ofstream ass("workflow.ass", std::ios::binary);
	ass << R"([Script Info]
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
LayoutResX: 320
LayoutResY: 180
ScaledBorderAndShadow: yes
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:00.40,Default,,0,0,0,,{\an7\pos(20,20)\bord0\shad0\c&HFFFFFF&\p1}m 0 0 l 60 0 60 40 0 40
Dialogue: 0,0:00:00.40,0:00:00.80,Default,,0,0,0,,{\an7\pos(20,20)\bord0\shad0\c&H00FF00&\p1}m 0 0 l 60 0 60 40 0 40
Dialogue: 0,0:00:00.80,0:00:01.60,Default,,0,0,0,,{\an7\pos(20,20)\bord0\shad0\c&HFF0000&\p1}m 0 0 l 60 0 60 40 0 40
)";
	ass.close();
	Require(static_cast<bool>(ass), "Cannot create workflow subtitle fixture");
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			phase = "same real AV providers";
			SameFile();
			phase = "real multi-track native choices";
			MultiTrack();
			phase = "native row/real seek/edit";
			RowAndEdit();
			phase = "native range/real PCM/coordinated clock";
			NativeRange();
			phase = "real replacement/failure/cancel";
			Replacement();
			phase = "UI-1 multilingual dialogue and layout";
			UiAlignment();
			phase = "double-click colour pick from real video";
			ColorPick();
			phase = "real pending callback shutdown";
			Shutdown();
			completed = true;
		}
		catch (...) {
			failure = phase + ": " + Describe(std::current_exception());
			loader.CancelAndWait();
			io.reset();
			workspace.reset();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Real-media workflow ended before acceptance completed");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process clipboard substitution was not installed");
		WorkflowSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("media-workflow-result.txt", std::ios::app) << "STATUS failed\n"
																  << Describe(std::current_exception()) << '\n';
	}
}
