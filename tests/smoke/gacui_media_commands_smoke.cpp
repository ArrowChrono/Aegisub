#include "gacui_owned_io.h"
#include "gacui_test_services.h"
#define AEGISUB_AUTOMATION_FIXTURE_MANUAL_REGISTRATION
#include "gacui_automation_fixture.h"
#undef AEGISUB_AUTOMATION_FIXTURE_MANUAL_REGISTRATION
#include <VlppOS.Windows.h>
#include "gacui_video_property_prompt.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "include/aegisub/audio_player.h"
#include "include/aegisub/subtitles_provider.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "ui/gacui/about_dialog.h"
#include "ui/gacui/video_aspect_dialog.h"
#include "ui/gacui/video_measure.h"
#include "ui/gacui/motion_track_dialog.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/automation_session.h"
#include "ui/gacui/paste_over_dialog.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/theme_palette.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui_timer.h"
#include "visual_tool_drag_snapshot.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/json.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#include <wincodec.h>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using vl::WString;
using Clock = std::chrono::steady_clock;

void Require(bool value, std::string_view why) {
	if (!value)
		throw std::runtime_error(std::string(why));
}
std::string FromGac(vl::WString const& value) {
	auto bytes = vl::wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

CompositedVideoFrameImage ReadNativeImage(vl::Ptr<INativeImage> const& image) {
	Require(image && image->GetFrameCount() == 1, "Snapshot has no single decoded native image frame");
	auto *frame = image->GetFrame(0);
	Require(frame, "Snapshot decoder returned no frame");
	auto *bitmap = windows::GetWICBitmap(frame);
	Require(bitmap, "Snapshot has no independently readable WIC bitmap");
	Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
	Require(SUCCEEDED(windows::GetWICImagingFactory()->CreateFormatConverter(&converter)) &&
				SUCCEEDED(converter->Initialize(bitmap, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)),
			"Could not independently convert snapshot pixels to RGBA");
	UINT width = 0, height = 0;
	Require(SUCCEEDED(converter->GetSize(&width, &height)) && width > 0 && height > 0, "Snapshot has empty decoded dimensions");
	CompositedVideoFrameImage result{.width = static_cast<int>(width), .height = static_cast<int>(height), .rgba = std::vector<unsigned char>(static_cast<std::size_t>(width) * height * 4)};
	Require(SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(result.rgba.size()), result.rgba.data())), "Could not independently read snapshot pixels");
	return result;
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
	void Until(Predicate&& done, Clock::time_point deadline = Clock::now() + std::chrono::seconds(15)) {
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
	void WaitEntered(Clock::time_point deadline = Clock::now() + std::chrono::seconds(10)) {
		std::unique_lock lock(mutex);
		Require(changed.wait_until(lock, std::min(deadline, Clock::now() + std::chrono::seconds(10)), [&] { return entered; }), "Media worker did not enter its controlled gate");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
	void Rearm() {
		std::scoped_lock lock(mutex);
		entered = false;
		released = false;
	}
};
struct DecodeControl {
	std::mutex mutex;
	std::vector<int> calls;
	int created = 0, destroyed = 0;
	int width = 64, height = 32;
	agi::vfr::Framerate timecodes = agi::vfr::Framerate(25.0);
	std::vector<int> keyframes{0, 4};
	bool corner_markers = false;
	bool cropped = false;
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
		frame.width = control->width;
		frame.height = control->height;
		frame.pitch = frame.width * 4;
		frame.flipped = false;
		frame.data.resize(frame.pitch * frame.height);
		auto color = Color(index);
		for (std::size_t i = 0; i < frame.data.size(); i += 4) {
			frame.data[i] = color[2];
			frame.data[i + 1] = color[1];
			frame.data[i + 2] = color[0];
			frame.data[i + 3] = color[3];
		}
		if (control->corner_markers) {
			static constexpr std::array<std::array<unsigned char, 3>, 4> corners{{{240, 35, 25}, {25, 220, 45}, {30, 65, 240}, {235, 200, 30}}};
			for (int corner = 0; corner < 4; ++corner)
				for (int y = 0; y < 64; ++y)
					for (int x = 0; x < 64; ++x) {
						auto const target_x = corner % 2 ? frame.width - 1 - x : x;
						auto const target_y = corner / 2 ? frame.height - 1 - y : y;
						auto const at = static_cast<std::size_t>(target_y) * frame.pitch + target_x * 4;
						frame.data[at] = corners[corner][2];
						frame.data[at + 1] = corners[corner][1];
						frame.data[at + 2] = corners[corner][0];
					}
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 8; }
	[[nodiscard]] int GetWidth() const override { return control->cropped ? control->width - 32 : control->width; }
	[[nodiscard]] int GetHeight() const override { return control->cropped ? control->height - 24 : control->height; }
	[[nodiscard]] double GetDAR() const override { return static_cast<double>(GetWidth()) * (control->cropped ? 1.5 : 1.0) / GetHeight(); }
	[[nodiscard]] SourceFrameGeometry GetFrameGeometry() const override {
		return {.storage_width = control->width, .storage_height = control->height, .visible_rect = {.x = control->cropped ? 16 : 0, .y = control->cropped ? 12 : 0, .width = GetWidth(), .height = GetHeight()}, .rotation = 0, .display_vflip = false, .pixel_aspect_ratio = control->cropped ? 1.5 : 1.0};
	}
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return control->timecodes; }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return control->keyframes; }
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
using smoke::PlayerControl;
using smoke::SilentPlayer;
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
	std::string text = "replacement";
	aegisub::subtitle_clipboard::Data Read() override {
		++reads;
		return {.text = text, .exact = {}, .folds = {}};
	}
	void Write(aegisub::subtitle_clipboard::Data const&) override { ++writes; }
};
class CountedClipboardService final : public FakeClipboardService {
	public:
	int writes = 0;
	vl::Ptr<INativeClipboardWriter> WriteClipboard() override {
		++writes;
		return FakeClipboardService::WriteClipboard();
	}
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	int opens = 0;
	agi::fs::path save_path;
	int saves = 0;
	bool allow_save_cancel = false;
	bool expect_associated_unload = false;
	int associated_unload_requests = 0;
	std::deque<agi::InteractionResult> dirty_decisions;
	int dirty_requests = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override {
		++opens;
		return path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected media multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override {
		Require(allow_save_cancel || !save_path.empty(), "Unexpected media save");
		++saves;
		return save_path;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected media directory chooser"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		if (request.title == "Unsaved subtitle changes") {
			Require(request.buttons == agi::InteractionButtons::YesNoCancel && !dirty_decisions.empty(), "Unexpected current-video dirty decision");
			++dirty_requests;
			auto answer = dirty_decisions.front();
			dirty_decisions.pop_front();
			return answer;
		}
		Require(expect_associated_unload && request.title == "(Un)Load files?" &&
					request.buttons == agi::InteractionButtons::YesNo && request.icon == agi::InteractionIcon::Question &&
					request.message == "Do you want to load/unload the associated files?\n\nUnload audio\nUnload video",
				"Unexpected media discard prompt");
		expect_associated_unload = false;
		++associated_unload_requests;
		return agi::InteractionResult::No;
	}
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
void CalculateOwnedHostLayout(GuiWindow& host) {
	auto *native = host.GetNativeWindow();
	Require(native != nullptr, "Owned host layout requires its native window");
	auto const client = native->GetClientSize();
	host.GetBoundsComposition()->ForceCalculateSizeImmediately();
	native->SetClientSize(client);
}
struct DocumentState {
	int id, start, end;
	std::string text;
	std::uint64_t revision;
	std::vector<int> selected;
	int active;
	bool operator==(DocumentState const&) const = default;
};
struct HelpLink {
	char const *command;
	wchar_t const *label;
	char const *url;
};
constexpr std::array HelpLinks{
	HelpLink{.command = "help/contents", .label = L"Contents", .url = "https://mirimirim.github.io/aegisite/docs"},
	HelpLink{.command = "help/changelog", .label = L"Changelog", .url = "https://mirimirim.github.io/aegisite/changelog/"},
	HelpLink{.command = "help/video", .label = L"Visual Typesetting", .url = "http://docs.aegisub.org/3.2/Visual_Typesetting/"},
	HelpLink{.command = "help/website", .label = L"Website", .url = "https://mirimirim.github.io/aegisite"},
	HelpLink{.command = "help/bugs", .label = L"Bug Tracker...", .url = "https://github.com/AmusementClub/Aegisub/issues"}};
class SmallCommandsAutomationPlugin final : public smoke::AutomationFixturePlugin {
	bool active = false;

	public:
	GUI_PLUGIN_NAME(Custom_SmallCommandsAutomationPlugin) {
		GUI_PLUGIN_DEPEND(Custom_DefaultSkinPlugin);
	}
	void Load(bool controller, bool remote) override {
		active = std::getenv("AEGISUB_GACUI_SMALL_COMMANDS") != nullptr;
		if (active) AutomationFixturePlugin::Load(controller, remote);
	}
	void Unload(bool controller, bool remote) override {
		if (active) AutomationFixturePlugin::Unload(controller, remote);
	}
};
GUI_REGISTER_PLUGIN(SmallCommandsAutomationPlugin)
class MediaSmoke {
	std::ofstream report{"media-commands-result.txt"};
	std::ofstream timing{"media-commands-timing.tsv"};
	Clock::time_point const timing_origin = Clock::now();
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
	Clock::time_point navigation_deadline;
	Clock::time_point small_deadline;
	std::unique_ptr<vl::inter_process::windows_http::HttpClientApi> http;
	vl::WString http_route;
	bool http_started = false;
	int http_sequence = 0;
	using Progress = std::function<void(std::string_view stage, std::string_view details)>;
	vl::WString HttpRequest(vl::WString const& method, vl::WString const& route, vl::WString const& body, Clock::time_point deadline);
	void HttpInput(GuiWindow& host, vl::WString command, GuiGraphicsComposition *target = nullptr, std::optional<Point> offset = {},
				   Clock::time_point deadline = Clock::time_point::max(), Progress const& progress = {});
	void StopHttp(Clock::time_point deadline, GuiWindow& drain_host);
	void HttpCommand(std::string const& name, Progress const& progress = {});
	void HttpText(GuiControl *control, vl::WString const& value);
	bool RecordSmallCommandsReadiness(char const *stage);
	auto& Commands() { return workspace->MediaCommands(); }
	auto& Editor() { return workspace->Editor(); }
	auto& Audio() { return workspace->Audio(); }
	auto& Video() { return workspace->Video(); }
	void RecordTiming(std::string_view event, Clock::duration ui_work = {}) {
		timing << std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - timing_origin).count()
		       << '\t' << phase << '\t' << http_sequence << '\t' << event
		       << '\t' << std::chrono::duration_cast<std::chrono::microseconds>(ui_work).count() << '\n';
	}
	void FlushTasks(GuiWindow& host, Clock::time_point deadline) {
		RecordTiming("barrier-start");
		smoke::FlushOwnedWindowTasks(host, smoke::RequireIsolatedKeyDesktop, deadline);
		RecordTiming("barrier-complete");
	}
	void Pass(char const *name) {
		report << "PASS " << name << '\n' << std::flush;
		RecordTiming(name);
		timing.flush();
	}
	void Trace(char const *stage) {
		std::ofstream("media-commands-trace.txt", std::ios::app) << phase << ": " << stage
																 << " frame=" << Video().Snapshot().displayed_frame << " requested=" << Video().Snapshot().requested_frame
																 << " pending=" << Video().Snapshot().frame_pending << " audio-starts=" << player->Starts().size()
																 << " audio-menu=" << Commands().GetMenuButton(true)->GetSubMenuOpening()
																 << " video-menu=" << Commands().GetMenuButton(false)->GetSubMenuOpening() << '\n';
	}
	void Key(vl::WString const& command) {
		if (http)
			HttpInput(*window, command);
		else
			io->Run(command);
	}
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
	void Click(GuiControl *control) {
		if (http)
			HttpInput(*window, L"!LeftClick:", control->GetBoundsComposition());
		else
			Click(*io, control->GetBoundsComposition());
	}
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
	void Reset(bool audio = true, bool video = true, bool empty_map = false, bool preserve_detached_preference = false);
	void OpenAudio(Clock::time_point deadline = Clock::now() + std::chrono::seconds(15));
	void OpenVideo(Clock::time_point deadline = Clock::now() + std::chrono::seconds(15));
	void StopAudio();
	void WaitFrame(int frame, Clock::time_point deadline = Clock::now() + std::chrono::seconds(15));
	std::vector<unsigned char> Draw(int frame);
	void Draft();
	void CheckDraft(DocumentState const& before);
	GuiToolstripMenu *OpenMenu(bool audio);
	void CloseMenu(bool audio);
	void Leaf(bool audio, std::string const& command);
	void WaitStart(std::size_t count, std::pair<int64_t, int64_t> range, Clock::time_point deadline = Clock::now() + std::chrono::seconds(15));
	void ToolbarCommand(Clock::time_point deadline);
	void AspectAliases(Clock::time_point deadline);
	void VisualToolCommands(Clock::time_point deadline);
	void ContextAndRemapping();
	void FocusAndText();
	void VideoSeekFocus();
	void VideoTimeKeyframes();
	void RangesAndSteps();
	void NavigationFrame(char const *scenario, char const *command, int frame, int row, vl::WString const& chord = {});
	void KeyframeNavigation();
	void BoundaryNavigation();
	void NavigationPlayback();
	void NavigationGuards();
	void VideoAutoscrollCommand();
	void VideoSubtitleProviderCycle();
	void VideoOptionCommandGuards();
	void DefaultDialogueKeys();
	void NativeMenus();
	struct VisualRail {
		GuiScrollContainer& scroll;
		VideoScrollContainer& image;
	};
	using ResolveControl = std::function<GuiControl *()>;
	GuiGraphicsComposition *PrepareHelpTarget(GuiWindow& host, ResolveControl const& resolve, Clock::time_point deadline, bool enabled, VisualRail const *rail);
	void HelpClick(GuiWindow& host, ResolveControl const& resolve, Clock::time_point deadline, VisualRail const *rail, bool enabled = true, bool hover = false);
	void HelpClick(GuiWindow& host, GuiControl *control, Clock::time_point deadline, bool enabled = true, bool hover = false);
	void HelpLeaf(GuiWindow& host, WorkspaceMediaCommands& commands, std::string const& command, Clock::time_point deadline);
	void HelpLeaf(std::string const& command, Clock::time_point deadline);
	void HelpCommands();
	void HelpWithoutDocument();
	void CustomZoomInput();
	void XmlMediaMenus();
	void SecondarySubtitleCommandRouting();
	void VideoSizingModes();
	void DetachedLifecyclePersistence();
	void VideoContextMenu();
	void VideoContextShortcuts();
	void CheckMenuSelectionMark(std::string const& command, bool layout = false);
	void EditorLeaf(std::string const& command, std::string const& artifact = {}, std::string const& child_artifact = {});
	void EditorMenus();
	void CurrentVideoSubtitles();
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
void MediaSmoke::Reset(bool audio, bool video, bool empty_map, bool preserve_detached_preference) {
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
	if (!preserve_detached_preference)
		OPT_SET("Video/Detached/Enabled")->SetBool(false);
	player = std::make_shared<PlayerControl>();
	decode = std::make_shared<DecodeControl>();
	open_gate = std::make_shared<Gate>();
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	previous = new PreviousManager;
	window->SetShortcutKeyManager(previous);
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(phase + ": " + Describe(error)); }, [gate = open_gate](auto const& request, auto, auto&, auto const&) {
            if (request.path == "pending.audio") gate->Enter();
            return std::make_unique<SilentSource>(); }, [control = player](agi::AudioProvider *provider) { return std::make_unique<SilentPlayer>(provider, control); }, [control = decode, gate = open_gate](auto const& request, auto, auto const&) {
            if (request.path == "pending.video" || request.path.filename() == "pending-input.y4m") gate->Enter();
            if (request.path == "broken.video") throw std::runtime_error("Controlled video container cannot be opened");
            return std::make_unique<ColoredVideo>(control); }, PlaybackClock{}, std::make_shared<ManualTimers>(), clipboard, hotkeys);
	io = std::make_unique<smoke::OwnedKeyIo>(*window);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	RecordTiming(Audio().UsesSkiaAudio() ? "workspace-skia" : "workspace-direct2d");
	if (http)
		queue.Until([&] { return RecordSmallCommandsReadiness("reset"); }, small_deadline);
	if (video)
		OpenVideo();
	if (audio)
		OpenAudio();
}
void MediaSmoke::OpenAudio(Clock::time_point deadline) {
	dialogs->path = "controlled.audio";
	Require(Commands().Execute("audio/open"), "Audio Open command unknown");
	queue.Until([&] { return Audio().Snapshot().loaded && !Audio().Snapshot().opening; }, deadline);
	Require(Audio().Snapshot().sample_rate == 1000 && Audio().Snapshot().total_samples == 2000, "Controlled audio source was not adopted");
}
void MediaSmoke::OpenVideo(Clock::time_point deadline) {
	dialogs->path = "controlled.video";
	if (http)
		HttpCommand("video/open");
	else
		Require(Commands().Execute("video/open"), "Video Open command unknown");
	queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.frame_pending && !state.subtitles_pending && state.displayed_frame >= 0; }, deadline);
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); }, http ? std::function<void(GuiWindow&, GuiControl *)>{[this](GuiWindow& owner, GuiControl *control) { HttpInput(owner, L"!LeftClick:", control->GetBoundsComposition()); }} : std::function<void(GuiWindow&, GuiControl *)>{}, deadline);
	Video().Seek(0);
	WaitFrame(0, deadline);
	if (!workspace->IsVideoDetached())
		smoke::SettleInitialDockedVideoLayout(*workspace, *window, [&] { return queue.Flush(); }, deadline);
	Draw(0);
}
void MediaSmoke::StopAudio() {
	Require(Commands().Execute("audio/stop"), "Audio Stop command unknown");
	queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
	Require(Audio().Snapshot().playback_id == 0, "Stopped audio retained playback authority");
}
void MediaSmoke::WaitFrame(int frame, Clock::time_point deadline) {
	try {
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.displayed_frame == frame && !state.frame_pending && !state.subtitles_pending; }, deadline);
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
	auto const video_before = Video().Snapshot();
	auto const accepted_before = Video().DebugAcceptedFrameCount();
	auto const image = Video().CaptureFrameRgba(false);
	auto const surface_after = Video().DebugSurfaceSnapshot();
	auto const& video_after = Video().Snapshot();
	Require(video_after.source_generation == video_before.source_generation && video_after.frame_revision == video_before.frame_revision && video_after.subtitle_renderer_revision == video_before.subtitle_renderer_revision && video_after.displayed_frame == video_before.displayed_frame && video_after.requested_frame == video_before.requested_frame && Video().DebugAcceptedFrameCount() == accepted_before &&
				surface_after.frame_number == surface.frame_number && surface_after.drawn_frame_number == surface.drawn_frame_number && surface_after.upload_revision == surface.upload_revision && surface_after.drawn_revision == surface.drawn_revision && surface_after.source_upload_count == surface.source_upload_count && surface_after.overlay_upload_count == surface.overlay_upload_count && surface_after.drawn_visual_tool_snapshot == surface.drawn_visual_tool_snapshot && surface_after.present_count == surface.present_count && surface_after.width == surface.width && surface_after.height == surface.height && surface_after.viewport.x == surface.viewport.x && surface_after.viewport.y == surface.viewport.y && surface_after.viewport.width == surface.viewport.width && surface_after.viewport.height == surface.viewport.height && Video().IsCurrentFrameDrawn(),
			"Natural media capture changed its actually drawn frame or renderer identity");
	Require(image.width == video_before.width && image.height == video_before.height && image.width > 0 && image.height > 0 && image.rgba.size() == static_cast<std::size_t>(image.width) * image.height * 4, "Natural media capture changed accepted source dimensions");
	std::size_t raw_zero = 0, raw_opaque = 0;
	for (std::size_t alpha = 3; alpha < pixels.size(); alpha += 4) {
		raw_zero += pixels[alpha] == 0;
		raw_opaque += pixels[alpha] == 255;
	}
	auto const& actual_provider = video_before.subtitles_provider;
	auto const mode = actual_provider == "libass" ? "PremultipliedOverlay" : actual_provider.starts_with("CSRI/") ? "CompatibilityFrameOnly"
																												  : "unclassified";
	std::ofstream evidence("media-capture-contract.tsv", std::ios::app);
	evidence << "frame=" << surface.drawn_frame_number << "\tsource_generation=" << video_before.source_generation << "\tupload=" << surface.upload_revision << "\tdrawn=" << surface.drawn_revision
			 << "\trequested_provider=" << OPT_GET("Subtitle/Provider")->GetString() << "\tactual_provider=" << actual_provider << "\trender_mode_by_actual_provider_contract=" << mode
			 << "\traw_pixels=" << pixels.size() / 4 << "\traw_alpha_zero=" << raw_zero << "\traw_alpha_opaque=" << raw_opaque << "\traw_alpha_other=" << pixels.size() / 4 - raw_zero - raw_opaque
			 << "\tnatural=" << image.width << ',' << image.height << '\n';
	Require(static_cast<bool>(evidence), "Media capture contract evidence was not written");
	auto at = (static_cast<std::size_t>(surface.height / 2) * surface.width + surface.width / 2) * 4;
	auto expected = Color(frame);
	for (std::size_t channel = 0; channel < 3; ++channel)
		Require(std::abs(static_cast<int>(pixels.at(at + channel)) - expected[channel]) <= 1, "Raw media step RGB differs at frame=" + std::to_string(frame) + " channel=" + std::to_string(channel) + " expected=" + std::to_string(expected[channel]) + " actual=" + std::to_string(pixels.at(at + channel)));
	auto const natural_at = (static_cast<std::size_t>(image.height / 2) * image.width + image.width / 2) * 4;
	for (std::size_t channel = 0; channel < 4; ++channel)
		Require(std::abs(static_cast<int>(image.rgba.at(natural_at + channel)) - expected[channel]) <= (channel == 3 ? 0 : 1), "Natural media step RGBA differs at frame=" + std::to_string(frame) + " channel=" + std::to_string(channel) + " expected=" + std::to_string(expected[channel]) + " actual=" + std::to_string(image.rgba.at(natural_at + channel)));
	for (std::size_t alpha = 3; alpha < image.rgba.size(); alpha += 4)
		Require(image.rgba[alpha] == 255, "Natural media capture is not opaque at frame=" + std::to_string(frame) + " pixel=" + std::to_string(alpha / 4) + " expected=255 actual=" + std::to_string(image.rgba[alpha]));
	return pixels;
}
void MediaSmoke::Draft() {
	if (http) {
		HttpText(Editor().GetTextEditor(), LR"({\alpha&HFF&}draft body)");
		HttpText(Editor().GetStartEditor(), L"0:00:00.12");
		HttpText(Editor().GetEndEditor(), L"0:00:00.20");
		HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
		Key(L"!KeyPress:Ctrl+Home");
		Key(L"!KeyPress:Right");
		for (int index = 0; index < 3; ++index) Key(L"!KeyPress:Shift+Right");
		Require(Editor().HasDraft() && Editor().GetTimingRange() == WaveformRange(120, 200), "HTTP typing did not establish the requested timing draft");
	}
	else {
		Editor().GetTextEditor()->SetText(LR"({\alpha&HFF&}draft body)");
		Editor().GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 4));
		Require(Editor().SetTimingDraft(120, 200), "Could not establish a timing draft");
	}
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
	if (http)
		HttpInput(*root->GetToolstripSubMenu(), L"!LeftClick:", leaf->GetBoundsComposition());
	else
		Click(popup_io, leaf->GetBoundsComposition());
	DrainClose(*root->GetToolstripSubMenu());
	Require(!root->GetSubMenuOpening(), "Native leaf click did not dismiss its popup");
}
void MediaSmoke::CheckMenuSelectionMark(std::string const& command, bool layout) {
	auto *bar = Commands().GetMenuButton(false)->GetParent();
	WorkspaceLayout *owner = nullptr;
	for (GuiControl *control = bar; control && !owner; control = control->GetParent())
		owner = dynamic_cast<WorkspaceLayout *>(control);
	Require(owner, "Menu selection marks have no generated workspace view");
	auto const marks = owner->GetMenuSelectionMarks();
	static constexpr std::array expected{
		"grid/tags/show", "grid/tags/simplify", "grid/tags/hide",
		"audio/opt/autocommit", "audio/opt/autonext", "audio/opt/autoscroll", "audio/opt/vertical_link",
		"app/toggle/global_hotkeys", "audio/view/spectrum", "audio/view/waveform", "audio/opt/spectrum",
		"app/display/subs", "app/display/audio_subs", "app/display/video_subs", "app/display/full",
		"video/detach", "video/secondary_subtitles/toggle", "video/zoom/50", "video/zoom/100", "video/zoom/200",
		"video/opt/scale_with_dpi", "video/show_overscan"};
	Require(marks.size() == expected.size() && std::ranges::all_of(expected, [&](auto const *key) { return marks.contains(key); }),
			"XML checked menu leaves lost their exact visible selection mark inventory");
	auto const found = marks.find(command);
	if (found == marks.end())
		return;
	auto *item = Commands().GetMenuItem(command);
	auto *mark = found->second;
	Require(item && mark && mark->GetParent() == item->GetContainerComposition() && mark->GetVisible() == item->GetSelected(),
			"XML selection mark composition does not follow its actual menu leaf: " + command);
	auto *label = dynamic_cast<elements::GuiSolidLabelElement *>(mark->GetOwnedElement().Obj());
	Require(label && (label->GetText() == L"✓" || label->GetText() == L"●") && label->GetFont() == item->GetDisplayFont() &&
				label->GetColor() == (item->GetVisuallyEnabled() ? vl::presentation::Color(241, 241, 241) : vl::presentation::Color(109, 109, 109)),
			"XML selection mark lost its actual glyph, font or enabled colour: " + command);
	if (layout && mark->GetVisible()) {
		auto const item_bounds = item->GetBoundsComposition()->GetGlobalBounds();
		auto const mark_bounds = mark->GetGlobalBounds();
		Require(mark_bounds.x1 >= item_bounds.x1 + 2 && mark_bounds.x2 <= item_bounds.x1 + 26 && mark_bounds.Width() == 20 &&
					mark_bounds.y1 >= item_bounds.y1 && mark_bounds.y2 <= item_bounds.y2 && mark_bounds.Height() > 0,
				"XML selection mark escapes the existing 24-pixel icon slot or overlaps its caption: " + command);
	}
}

void MediaSmoke::EditorLeaf(std::string const& command, std::string const& artifact, std::string const& child_artifact) {
	auto *leaf = Commands().GetMenuItem(command);
	Require(leaf && leaf->GetEnabled(), "Required XML editor menu command is disabled or absent: " + command);
	auto *popup = dynamic_cast<GuiToolstripMenu *>(leaf->GetRelatedControlHost());
	auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
	Require(bar, "XML editor menu path has no menu bar");
	GuiToolstripButton *root = nullptr, *group = nullptr;
	for (auto *control : bar->GetToolstripItems()) {
		auto *candidate = dynamic_cast<GuiToolstripButton *>(control);
		if (!candidate || !candidate->GetToolstripSubMenu())
			continue;
		auto *menu = candidate->GetToolstripSubMenu();
		if (menu == popup)
			root = candidate;
		for (auto *child : menu->GetToolstripItems()) {
			auto *owner = dynamic_cast<GuiToolstripButton *>(child);
			if (owner && owner->GetToolstripSubMenu() == popup) {
				root = candidate;
				group = owner;
			}
		}
	}
	Require(root && popup, "An XML editor command has no actual owned menu path");
	window->ForceCalculateSizeImmediately();
	Click(root);
	Require(root->GetSubMenuOpening(), "Native XML editor menu input did not open its root");
	auto *root_popup = root->GetToolstripSubMenu();
	root_popup->ForceCalculateSizeImmediately();
	if (!artifact.empty())
		smoke::CaptureWindow(*root_popup, artifact + ".bmp");
	if (group) {
		Require(group->GetEnabled(), "XML editor submenu is disabled");
		smoke::OwnedKeyIo root_io(*root_popup);
		if (http)
			HttpInput(*root_popup, L"!MouseMove:", group->GetBoundsComposition());
		else {
			auto const bounds = group->GetBoundsComposition()->GetGlobalBounds();
			Require(bounds.Width() > 0 && bounds.Height() > 0, "Cannot hover an empty native submenu");
			root_io.Run(vl::WString(L"!MouseMove:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		}
		Require(group->GetSubMenuOpening(), "Native XML editor submenu hover did not open its child");
		popup->ForceCalculateSizeImmediately();
		if (!artifact.empty())
			smoke::CaptureWindow(*popup, (child_artifact.empty() ? artifact + "-sort" : child_artifact) + ".bmp");
	}
	CheckMenuSelectionMark(command, true);
	Require(leaf->GetBoundsComposition()->GetEventuallyVisible(), "Native XML editor menu input addressed a hidden leaf");
	if (group)
		smoke::LeaveOwnedPopupParent(*root_popup, *popup, Clock::now() + std::chrono::seconds(5));
	smoke::OwnedKeyIo popup_io(*popup);
	if (http)
		HttpInput(*popup, L"!LeftClick:", leaf->GetBoundsComposition());
	else
		Click(popup_io, leaf->GetBoundsComposition());
	DrainClose(*popup);
	DrainClose(*root_popup);
	Require(!root->GetSubMenuOpening(), "Native XML editor menu leaf did not dismiss its root");
	CheckMenuSelectionMark(command);
}

void MediaSmoke::EditorMenus() {
	Reset(true, true, true);
	auto const video_generation = Video().Snapshot().source_generation;
	auto const audio_generation = Audio().Snapshot().source_generation;
	auto const video_path = Video().Snapshot().path;
	auto const audio_path = Audio().Snapshot().path;
	auto const unload_requests = dialogs->associated_unload_requests;
	dialogs->expect_associated_unload = true;
	dialogs->path = "editor-menu.ass";
	EditorLeaf("subtitle/open", "editor-menu-file");
	queue.Until([&] { return !loader.IsLoading() && workspace->IsAssociatedMediaComplete() && !Video().Snapshot().subtitles_pending && !Video().Snapshot().frame_pending; });
	Require(!dialogs->expect_associated_unload && dialogs->associated_unload_requests == unload_requests + 1 &&
				Video().Snapshot().loaded && Audio().Snapshot().loaded && Video().Snapshot().source_generation == video_generation &&
				Audio().Snapshot().source_generation == audio_generation && Video().Snapshot().path == video_path && Audio().Snapshot().path == audio_path,
			"Declining associated-file unload did not preserve the explicit media source identities");
	Require(document.RowCount() == 3 && document.Path() == "editor-menu.ass" && !document.IsModified(), "Native XML File Open did not adopt its multilingual fixture");
	auto const baseline = document.QueryRows(0, 3).rows;
	auto same_content = [](auto const& left, auto const& right) {
		if (left.size() != right.size())
			return false;
		for (std::size_t index = 0; index < left.size(); ++index) {
			auto const& a = left[index];
			auto const& b = right[index];
			if (a.comment != b.comment || a.layer != b.layer || a.start_ms != b.start_ms || a.end_ms != b.end_ms ||
				a.margins != b.margins || a.style != b.style || a.actor != b.actor || a.effect != b.effect || a.text != b.text)
				return false;
		}
		return true;
	};
	auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
	Require(bar, "XML editor menus have no menu bar");
	WorkspaceLayout *view_owner = nullptr;
	for (GuiControl *control = bar; control && !view_owner; control = control->GetParent())
		view_owner = dynamic_cast<WorkspaceLayout *>(control);
	Require(view_owner, "XML editor menu inventory has no generated workspace view");
	auto const view = view_owner->GetMenuView();
	auto const mounts = view_owner->GetEditorMounts();
	std::array text_buttons{mounts.text_command_buttons[0], mounts.text_command_buttons[1], mounts.text_command_buttons[2],
							mounts.block_move_buttons[0], mounts.block_move_buttons[1]};
	std::array text_names{"edit/text/undo", "edit/text/redo", "edit/text/select/all", "gacui/edit/block/left", "gacui/edit/block/right"};
	std::array<bool, 5> text_seen{};
	for (std::size_t index = 0; index < text_buttons.size(); ++index)
		Require(text_buttons[index] && text_buttons[index]->GetRelatedControlHost() == view.top_level.at("Edit")->GetToolstripSubMenu() &&
					Editor().QueryCommand(text_names[index]).exists,
				"XML focused text command lost its owning Edit popup or registered command");
	struct ExpectedEditorMenuGroup {
		char const *top_level;
		char const *submenu;
		std::vector<char const *> commands;
	};
	std::array const expected_editor_menus{
		ExpectedEditorMenuGroup{.top_level = "File", .submenu = "", .commands = {"subtitle/new", "subtitle/open", "subtitle/open/charset", "subtitle/open/autosave", "subtitle/save", "subtitle/save/as", "subtitle/properties", "subtitle/attachment", "tool/font_collector", "tool/font_usage_inventory", "tool/font_portability_audit", "tool/export", "subtitle/close", "app/exit"}},
		ExpectedEditorMenuGroup{.top_level = "Edit", .submenu = "", .commands = {"edit/undo", "edit/redo", "edit/line/cut", "edit/line/copy", "edit/line/paste", "edit/line/paste/over", "subtitle/find", "subtitle/find/next", "subtitle/find/all", "edit/find_replace"}},
		ExpectedEditorMenuGroup{.top_level = "Subtitle", .submenu = "", .commands = {"tool/style/manager", "tool/line/select", "tool/style/assistant", "tool/translation_assistant", "tool/resampleres", "subtitle/spellcheck", "subtitle/attachment", "subtitle/insert/before", "subtitle/insert/after", "subtitle/insert/before/videotime", "subtitle/insert/after/videotime", "edit/line/duplicate", "edit/line/delete", "edit/line/recombine", "grid/selection/back", "grid/selection/forward", "grid/selection/anchor", "grid/line/prev", "grid/line/next", "edit/line/split/by_karaoke", "grid/swap", "edit/line/split/by_whitespace", "edit/line/split/estimate", "edit/line/split/preserve", "edit/line/split/video", "edit/line/split/before", "edit/line/split/after", "subtitle/select/all", "grid/move/up", "grid/move/down", "gacui/tool/check-fonts"}},
		ExpectedEditorMenuGroup{.top_level = "Subtitle", .submenu = "Join Lines", .commands = {"edit/line/join/concatenate", "edit/line/join/keep_first", "edit/line/join/as_karaoke", "edit/line/join/with_line_breaks"}},
		ExpectedEditorMenuGroup{.top_level = "Subtitle", .submenu = "Fold Groups", .commands = {"grid/fold/create", "grid/fold/toggle", "grid/fold/expand", "grid/fold/collapse", "grid/fold/clear", "grid/fold/expand/all", "grid/fold/collapse/all", "grid/fold/clear/all"}},
		ExpectedEditorMenuGroup{.top_level = "Subtitle", .submenu = "Sort all lines", .commands = {"grid/sort/start", "grid/sort/end", "grid/sort/style", "grid/sort/actor", "grid/sort/effect", "grid/sort/layer", "grid/sort/text", "grid/sort/text_stripped", "grid/sort/text_length", "grid/sort/text_stripped_length"}},
		ExpectedEditorMenuGroup{.top_level = "Subtitle", .submenu = "Sort selected lines", .commands = {"grid/sort/start/selected", "grid/sort/end/selected", "grid/sort/style/selected", "grid/sort/actor/selected", "grid/sort/effect/selected", "grid/sort/layer/selected", "grid/sort/text/selected", "grid/sort/text_stripped/selected", "grid/sort/text_length/selected", "grid/sort/text_stripped_length/selected"}},
		ExpectedEditorMenuGroup{.top_level = "Timing", .submenu = "", .commands = {"tool/time/postprocess", "tool/time/kanji", "time/shift", "time/snap/start_video", "time/snap/end_video", "time/frame/current", "time/snap/scene"}},
		ExpectedEditorMenuGroup{.top_level = "Timing", .submenu = "Make Times Continuous", .commands = {"time/continuous/start", "time/continuous/end"}},
		ExpectedEditorMenuGroup{.top_level = "View", .submenu = "", .commands = {"app/language", "app/options", "grid/tags/show", "grid/tags/simplify", "grid/tags/hide"}},
		ExpectedEditorMenuGroup{.top_level = "Help", .submenu = "", .commands = {"app/log"}}};
	std::set<std::string_view> expected_commands;
	std::set<GuiToolstripButton *> unique_items;
	for (auto const& group : expected_editor_menus) {
		auto *popup = view.top_level.at(group.top_level)->GetToolstripSubMenu();
		if (*group.submenu) {
			GuiToolstripMenu *child_popup = nullptr;
			for (auto *control : popup->GetToolstripItems()) {
				auto *button = dynamic_cast<GuiToolstripButton *>(control);
				if (button && FromGac(button->GetText()) == group.submenu) {
					Require(!child_popup, "XML editor menu has duplicate submenu owners");
					child_popup = button->GetToolstripSubMenu();
				}
			}
			Require(child_popup, std::string("XML editor submenu is missing: ") + group.submenu);
			popup = child_popup;
		}
		for (auto const *command : group.commands) {
			expected_commands.insert(command);
			auto const [first, last] = view.editor_items.equal_range(command);
			auto found = std::find_if(first, last, [popup](auto const& entry) { return entry.second->GetRelatedControlHost() == popup; });
			Require(found != last && unique_items.insert(found->second).second && popup->GetToolstripItems().Contains(found->second) &&
					Editor().QueryCommand(command).exists,
					std::string("XML editor command lost its unique leaf, exact popup or dispatcher route: ") + command);
		}
	}
	Require(expected_commands.size() == 101 && view.editor_items.size() == unique_items.size() && unique_items.size() == expected_commands.size() + 1,
			"XML editor command inventory must have 101 IDs and two Attachments leaves");
	for (auto const& [command, menu] : {std::pair{"tool/line/select", "Subtitle"}, {"tool/time/postprocess", "Timing"}}) {
		auto *item = Commands().GetMenuItem(command);
		auto const state = Editor().QueryCommand(command);
		Require(state.exists && item->GetEnabled() == state.enabled && Commands().GetMenuItem(command) == item &&
					item->GetRelatedControlHost() == view.top_level.at(menu)->GetToolstripSubMenu(),
				"UI-07 default menu leaf lost its existing command, live guard or real popup owner");
	}
	auto *select_lines = Commands().GetMenuItem("tool/line/select");
	auto const& subtitle_tools = view.top_level.at("Subtitle")->GetToolstripSubMenu()->GetToolstripItems();
	Require(FromGac(select_lines->GetText()) == "Select Lines..." && select_lines->GetAlt() == L"E" &&
				subtitle_tools.IndexOf(select_lines) == subtitle_tools.IndexOf(Commands().GetMenuItem("grid/swap")) + 1 &&
				subtitle_tools.IndexOf(Commands().GetMenuItem("subtitle/select/all")) == subtitle_tools.IndexOf(select_lines) + 1,
			"UI-07 Select Lines lost its reference label, access key or adjacent Swap/Select All placement");
	auto *postprocess = Commands().GetMenuItem("tool/time/postprocess");
	auto const& timing_tools = view.top_level.at("Timing")->GetToolstripSubMenu()->GetToolstripItems();
	Require(FromGac(postprocess->GetText()) == "Timing Post-Processor..." && postprocess->GetAlt() == L"T" &&
				timing_tools.IndexOf(postprocess) == timing_tools.IndexOf(Commands().GetMenuItem("time/shift")) + 1 &&
				timing_tools.IndexOf(Commands().GetMenuItem("tool/time/kanji")) == timing_tools.IndexOf(postprocess) + 1,
			"UI-07 Timing Post-Processor lost its reference label, access key or adjacent Shift/Processor/Kanji group");
	auto *charset = Commands().GetMenuItem("subtitle/open/charset");
	auto const charset_state = Editor().QueryCommand("subtitle/open/charset");
	auto *file_popup = view.top_level.at("File")->GetToolstripSubMenu();
	for (auto const *name : {"subtitle/close", "app/exit"}) {
		auto *item = Commands().GetMenuItem(name);
		auto const state = Editor().QueryCommand(name);
		Require(state.exists && state.enabled && item->GetEnabled() && Commands().GetMenuItem(name) == item && item->GetRelatedControlHost() == file_popup,
				"XML Close and Exit must share the actual File popup and the live editor close guard");
	}
	auto const close_index = file_popup->GetToolstripItems().IndexOf(Commands().GetMenuItem("subtitle/close"));
	Require(close_index == file_popup->GetToolstripItems().IndexOf(Commands().GetMenuItem("tool/font_portability_audit")) + 2 &&
				file_popup->GetToolstripItems().IndexOf(Commands().GetMenuItem("app/exit")) == close_index + 1,
			"XML Close and Exit must follow the File tools separator in reference order");
	Require(charset_state.exists && charset_state.enabled && charset->GetEnabled() && Commands().GetMenuItem("subtitle/open/charset") == charset &&
				FromGac(charset->GetText()) == "Open Subtitles with Charset..." && charset->GetRelatedControlHost() == file_popup &&
				file_popup->GetToolstripItems().IndexOf(charset) == file_popup->GetToolstripItems().IndexOf(Commands().GetMenuItem("subtitle/save/as")) + 2,
			"XML File charset row lost its enabled command mapping or reference placement after the Save As separator");
	auto *recovery = Commands().GetMenuItem("subtitle/open/autosave");
	auto const recovery_state = Editor().QueryCommand("subtitle/open/autosave");
	Require(recovery_state.exists && recovery_state.enabled && recovery->GetEnabled() &&
				Commands().GetMenuItem("subtitle/open/autosave") == recovery &&
				FromGac(recovery->GetText()) == "Open Autosaved Subtitles..." && recovery->GetRelatedControlHost() == file_popup &&
				file_popup->GetToolstripItems().IndexOf(recovery) == file_popup->GetToolstripItems().IndexOf(charset) + 2,
			"XML File recovery row lost its enabled command mapping or reference placement");
	auto *recombine_popup = dynamic_cast<GuiToolstripMenu *>(Commands().GetMenuItem("edit/line/recombine")->GetRelatedControlHost());
	Require(recombine_popup, "Karaoke XML placement has no owning Subtitle popup");
	auto const& subtitle_items = recombine_popup->GetToolstripItems();
	auto const recombine_index = subtitle_items.IndexOf(Commands().GetMenuItem("edit/line/recombine"));
	Require(recombine_index >= 0 && subtitle_items.IndexOf(Commands().GetMenuItem("edit/line/split/by_karaoke")) == recombine_index + 1 &&
				subtitle_items.IndexOf(Commands().GetMenuItem("grid/swap")) == recombine_index + 2,
			"XML karaoke split lost its reference placement after Recombine and before Swap");
	for (auto const& [command, item] : view.editor_items)
		Require(command == "subtitle/attachment" || Commands().GetMenuItem(command) == item, "An XML editor menu command is bound to the wrong generated control");
	std::ofstream layout("editor-menu-layout.tsv");
	layout << "menu\ttext\talt\tshortcut\tbinding\tenabled\tx1\ty1\tx2\ty2\n";
	std::vector<std::string> disabled;
	for (vl::vint index = 0; index < 4; ++index) {
		auto *root = dynamic_cast<GuiToolstripButton *>(bar->GetToolstripItems().Get(index));
		Click(root);
		auto *popup = root->GetToolstripSubMenu();
		Require(root->GetSubMenuOpening(), "Native XML editor inventory input did not open its menu");
		popup->ForceCalculateSizeImmediately();
		smoke::OwnedKeyIo popup_io(*popup);
		for (auto *control : popup->GetToolstripItems()) {
			auto *item = dynamic_cast<GuiToolstripButton *>(control);
			if (!item)
				continue;
			auto const bound = std::ranges::find_if(view.editor_items, [item](auto const& entry) { return entry.second == item; });
			auto const media_bound = std::ranges::find_if(view.media_items, [item](auto const& entry) { return entry.second == item; });
			auto const text_bound = std::ranges::find(text_buttons, item);
			bool const text_registered = text_bound != text_buttons.end();
			auto const text_index = static_cast<std::size_t>(text_bound - text_buttons.begin());
			if (text_registered) {
				Require(!text_seen[text_index], "XML focused text command appears more than once in the menu inventory");
				text_seen[text_index] = true;
			}
			bool const registered = bound != view.editor_items.end() || media_bound != view.media_items.end() || text_registered;
			bool const group = item->GetToolstripSubMenu() != nullptr;
			if (registered) {
				auto const state = bound != view.editor_items.end() ? Editor().QueryCommand(bound->first) : text_registered ? Editor().QueryCommand(text_names[text_index])
																															: Commands().QueryCommand(media_bound->first);
				Require(state.exists && item->GetEnabled() == state.enabled, "An XML editor menu leaf disagrees with its live command guard");
			}
			else if (!group)
				Require(!item->GetEnabled(), "An unimplemented XML editor menu leaf was enabled: " + FromGac(root->GetText()) + "/" + FromGac(item->GetText()));
			auto const bounds = item->GetBoundsComposition()->GetGlobalBounds();
			layout << FromGac(root->GetText()) << '\t' << FromGac(item->GetText()) << '\t' << FromGac(item->GetAlt()) << '\t'
				   << FromGac(item->GetShortcutText()) << '\t' << (bound != view.editor_items.end() ? bound->first : media_bound != view.media_items.end() ? media_bound->first
																												 : text_registered                         ? text_names[text_index]
																												 : group                                   ? "group"
																																						   : "unbound")
				   << '\t' << item->GetEnabled() << '\t'
				   << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
			if (!item->GetEnabled()) {
				auto const before = State();
				bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
				Click(popup_io, item->GetBoundsComposition());
				Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
							same_content(document.QueryRows(0, 3).rows, baseline),
						"Disabled XML editor menu input changed document or history");
				if (!registered && !group)
					disabled.push_back(FromGac(root->GetText()) + "/" + FromGac(item->GetText()));
			}
		}
		root->SetSubMenuOpening(false);
		DrainClose(*popup);
	}
	Require(std::ranges::all_of(text_seen, [](bool seen) { return seen; }), "XML editor inventory omitted a focused text command");
	Require(disabled.empty() && static_cast<bool>(layout), "XML editor disabled inventory or layout artifact is incomplete");
	for (auto const *key : {"text", "text_stripped", "text_length", "text_stripped_length"}) {
		for (auto const *scope : {"", "/selected"})
			Require(view.editor_items.contains(std::string("grid/sort/") + key + scope), "XML editor menu omitted a text-sort key or scope");
	}
	auto const active_id = document.ActiveLine()->Id;
	EditorLeaf("grid/sort/start", "editor-menu-subtitle");
	auto sorted = document.QueryRows(0, 3).rows;
	Require(sorted[0].line_id == baseline[1].line_id && sorted[1].line_id == baseline[2].line_id && sorted[2].line_id == baseline[0].line_id &&
				document.ActiveLine()->Id == active_id && document.ActiveRow() == 2 && document.SelectedRows() == std::vector<int>{2} && document.IsModified(),
			"Native XML sort-all did not reorder actual rows and preserve selected line identity");
	EditorLeaf("edit/undo", "editor-menu-edit");
	Require(same_content(document.QueryRows(0, 3).rows, baseline) && document.ActiveRow() == 0 && document.CanRedo(), "Native XML Edit Undo did not restore sort order and active row");
	EditorLeaf("edit/redo");
	Require(document.QueryRows(0, 3).rows[0].line_id == baseline[1].line_id && document.ActiveRow() == 2, "Native XML Edit Redo did not restore sorted rows");
	EditorLeaf("edit/undo");
	Focus(Editor().GetGrid());
	Key(L"!KeyPress:Home");
	Key(L"!KeyPress:Shift+Down");
	Require(document.SelectedRows() == std::vector<int>({0, 1}) && document.ActiveRow() == 1,
			"Native grid selection did not establish the XML selected-sort range");
	EditorLeaf("grid/sort/start/selected");
	sorted = document.QueryRows(0, 3).rows;
	Require(sorted[0].line_id == baseline[1].line_id && sorted[1].line_id == baseline[0].line_id && sorted[2].line_id == baseline[2].line_id &&
				document.SelectedRows() == std::vector<int>({0, 1}),
			"Native XML selected-sort touched an unselected row or lost selection");
	EditorLeaf("edit/undo");
	Focus(Editor().GetGrid());
	Key(L"!KeyPress:Home");
	Require(document.SelectedRows() == std::vector<int>{0} && document.ActiveRow() == 0,
			"Native grid selection did not restore the XML insertion target");
	EditorLeaf("subtitle/insert/before");
	Require(document.RowCount() == 4 && document.ActiveRow() == 0 && document.ActiveLine()->Id != active_id && document.ActiveText().empty(), "Native XML insert did not create and activate a new row");
	auto inserted_id = document.ActiveLine()->Id;
	EditorLeaf("edit/line/duplicate");
	Require(document.RowCount() == 5 && document.ActiveLine()->Id != inserted_id && document.ActiveText().empty() && document.SelectedRows().size() == 1, "Native XML duplicate did not create a separately selected row");
	EditorLeaf("edit/line/delete");
	Require(document.RowCount() == 4 && document.CanUndo() && document.IsModified(), "Native XML delete did not remove the selected duplicate through history");
	for (int undo = 0; undo < 3; ++undo)
		EditorLeaf("edit/undo");
	Require(document.RowCount() == 3 && same_content(document.QueryRows(0, 3).rows, baseline) && document.ActiveLine()->Id == active_id, "Native XML structural Undo did not restore all metadata and active identity");
	for (auto const& [command, expected] : {std::pair{"time/snap/start_video", 180}, {"time/snap/end_video", 220}}) {
		Video().Seek(5);
		WaitFrame(5);
		EditorLeaf(command, "editor-menu-timing");
		Require((std::string_view(command) == "time/snap/start_video" ? document.ActiveLine()->Start.GetMillisecond() : document.ActiveLine()->End.GetMillisecond()) == expected && document.CanUndo(), "Native XML Timing snap did not use the displayed 25 fps frame boundary");
		EditorLeaf("edit/undo");
		Require(same_content(document.QueryRows(0, 3).rows, baseline), "Native XML Timing Undo did not restore untouched metadata and timing");
	}
	Editor().GetTextEditor()->SetText(L"Native File save 字幕 café");
	Require(document.IsModified(), "XML File save scenario has no committed edit");
	EditorLeaf("subtitle/save");
	Require(!document.IsModified() && document.Path() == "editor-menu.ass" && Commands().GetMenuItem("subtitle/save")->GetEnabled() && Editor().GetButton(EditorAction::Save)->GetEnabled(), "Native XML File Save did not publish its shared checkpoint");
	dialogs->save_path = "editor-menu-saved.ass";
	auto const saves = dialogs->saves;
	EditorLeaf("subtitle/save/as");
	Require(dialogs->saves == saves + 1 && document.Path() == "editor-menu-saved.ass" && !document.IsModified() && document.CanUndo(), "Native XML File Save As did not choose a destination while retaining history");
	SubtitleDocument reloaded;
	reloaded.Load("editor-menu-saved.ass");
	Require(same_content(reloaded.QueryRows(0, 3).rows, document.QueryRows(0, 3).rows), "Native XML File Save As did not persist all multilingual rows and metadata");
	dialogs->save_path.clear();
	auto const saved_rows = document.QueryRows(0, 3).rows;
	auto *edit_menu = view.top_level.at("Edit");
	Key(L"!KeyPress:Alt+E");
	Require(edit_menu->GetSubMenuOpening(), "Native Alt-E did not open the XML Edit menu");
	smoke::CaptureWindow(*edit_menu->GetToolstripSubMenu(), "editor-menu-alt-edit.bmp");
	Key(L"!KeyPress:U");
	DrainClose(*edit_menu->GetToolstripSubMenu());
	Require(!edit_menu->GetSubMenuOpening() && document.IsModified() && document.CanRedo() &&
				same_content(document.QueryRows(0, 3).rows, baseline),
			"XML Undo access key did not restore all original rows through the native Alt menu");
	Key(L"!KeyPress:Alt+E");
	Require(edit_menu->GetSubMenuOpening(), "Native Alt-E did not reopen the XML Edit menu for Redo");
	Key(L"!KeyPress:R");
	DrainClose(*edit_menu->GetToolstripSubMenu());
	Require(!edit_menu->GetSubMenuOpening() && !document.IsModified() &&
				same_content(document.QueryRows(0, 3).rows, saved_rows),
			"XML Redo access key did not restore the exact saved checkpoint through the native Alt menu");
	auto const grid = Editor().GetGrid()->DebugSnapshot();
	Require(grid.total_rows == document.RowCount() && grid.active_row == document.ActiveRow() && grid.selected_rows == document.SelectedRows() &&
				FromGac(Editor().GetTextEditor()->GetText()) == document.ActiveText() &&
				Commands().GetMenuItem("edit/undo")->GetEnabled() == document.CanUndo() &&
				Commands().GetMenuItem("edit/redo")->GetEnabled() == document.CanRedo(),
			"Native XML editor menu actions left stale grid, body or command state");
	std::ofstream state("editor-menu-state.txt");
	state << "rows=" << document.RowCount() << " dirty=" << document.IsModified() << " undo=" << document.CanUndo() << " active=" << document.ActiveRow() << " saves=" << dialogs->saves - saves << '\n';
	Require(static_cast<bool>(state), "Could not write XML editor menu state evidence");
	Pass("EditorMenusUseXmlLeavesAndNativeSharedDocumentCommands");
}

void MediaSmoke::WaitStart(std::size_t before, std::pair<int64_t, int64_t> range, Clock::time_point deadline) {
	queue.Until([&] { return Audio().Snapshot().playing; }, deadline);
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
			if (control != Editor().GetTextEditor() && input.key == VKEY::KEY_C && input.ctrl && !input.alt) {
				auto *native_clipboard = GetCurrentController()->ClipboardService();
				Require(dynamic_cast<FakeClipboardService *>(native_clipboard), "Timing clipboard routing requires the installed in-process service");
				auto copied_time = [&] {
					auto reader = native_clipboard->ReadClipboard();
					return reader && reader->ContainsText() && reader->GetText() == text;
				};
				Require(Direct(input.key, input.ctrl, input.alt) && copied_time(), "Timing manager did not consume Ctrl-C and copy the complete time value");
				{
					auto writer = native_clipboard->WriteClipboard();
					Require(static_cast<bool>(writer), "In-process clipboard has no writer");
					writer->SetText(L"timing-copy-sentinel");
					Require(writer->Submit(), "In-process clipboard rejected the routing fixture");
				}
				auto *time_control = dynamic_cast<GuiSinglelineTextBox *>(control);
				Require(time_control && text.Length() > 2, "Timing copy fixture is not a complete time field");
				time_control->SetCaret(TextPos(0, 1), TextPos(0, 2));
				Require(time_control->GetSelectionText().Length() == 1, "Timing native copy did not start with a partial selection");
				Key(input.command);
				Require(copied_time() && control->GetText() == text && Audio().Snapshot().loaded && State() == before && clipboard->reads == reads && clipboard->writes == writes, "Native timing Ctrl-C did not copy the complete value without media, row clipboard or document effects");
				continue;
			}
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
	auto *toggle = Audio().GetButton(AudioAction::ToggleAutoNext);
	Audio().Waveform().SetViewport(0, 1000);
	auto const auto_next = OPT_GET("Audio/Next Line on Commit")->GetBool();
	Focus(toggle);
	int clicks = 0;
	auto handler = toggle->Clicked.AttachLambda([&](GuiGraphicsComposition *, GuiEventArgs&) { ++clicks; });
	Key(L"!KeyPress:Space");
	toggle->Clicked.Detach(handler);
	auto view = Audio().Waveform().Snapshot();
	Require(clicks == 1 && OPT_GET("Audio/Next Line on Commit")->GetBool() != auto_next && view.viewport_start_ms == 0 && view.viewport_end_ms == 1000 && Audio().Snapshot().loaded && player->Starts().empty(), "Button Space did not execute the native option toggle exactly once or leaked into Audio/Default close");
	OPT_SET("Audio/Next Line on Commit")->SetBool(auto_next);
	Require(Video().GetProviderChoice() == nullptr, "Workspace unexpectedly exposes the diagnostic video provider selector");
	Require(Audio().GetProviderChoice() == nullptr, "Workspace unexpectedly exposes the diagnostic audio provider selector");
	for (auto *control : std::array<GuiControl *, 2>{Audio().GetVolumeBar(), Video().GetSeekBar()}) {
		Focus(control);
		Require(Commands().KeyboardContext().empty(), "Provider/slider focus became a media display context");
	}
	auto *combo = Editor().GetStyleCombo();
	auto const before_style = document.ActiveLine()->Style;
	Click(combo);
	Require(combo->GetSubMenuOpening() && GetOwnedPopup(*window) == combo->GetSubMenu() && IsFocusedComboPopup(*window, combo->GetSubMenu()), "Native style combo did not retain its own popup/focus classification");
	auto *list = combo->GetContainedListControl();
	Require(list->GetItemProvider()->Count() == 2, "Style navigation fixture needs both declared styles");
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
	Editor().Undo();
	auto const restored = State();
	Require(restored.id == before.id && restored.start == before.start && restored.end == before.end && restored.text == before.text &&
				restored.selected == before.selected && restored.active == before.active && document.ActiveLine()->Style == before_style,
			"Accepting and undoing the native style choice did not restore the dialogue and selection");
	before = State();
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
void MediaSmoke::VideoSeekFocus() {
	auto const deadline = Clock::now() + std::chrono::seconds(30);
	Reset();
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("video/tool/shear", agi::hotkey::Combo("GacUI", "video/tool/shear", "F11"));
	map.emplace("video/focus_seek", agi::hotkey::Combo("GacUI", "video/focus_seek", "F12"));
	hotkeys->SetHotkeyMap(map);
	Require(hotkeys->ScanExact("GacUI", "F12") == "video/focus_seek", "Seek-focus native fixture did not register its explicit binding");
	auto const before = State();
	auto const frame = Video().Snapshot().displayed_frame;
	auto const starts = player->Starts();
	auto *slider = Video().GetSeekBar();
	std::ofstream evidence("video-seek-focus.tsv");
	evidence << "stage\tslider_focused\texpected_focused\tcommand_enabled\tdetached\tdisplayed_frame\trevision\n";
	auto verify = [&](char const *stage, GuiControl *expected, bool enabled = true) {
		auto *host = expected->GetRelatedControlHost();
		auto const actual = host->GetGraphicsHost()->GetFocusedComposition();
		auto const command = Commands().QueryCommand("video/focus_seek");
		evidence << stage << '\t' << slider->GetFocused() << '\t' << (actual == expected->GetFocusableComposition()) << '\t' << command.enabled
				 << '\t' << workspace->IsVideoDetached() << '\t' << Video().Snapshot().displayed_frame << '\t' << document.Revision() << '\n'
				 << std::flush;
		Require(command.exists && command.enabled == enabled && actual == expected->GetFocusableComposition(), "Seek-focus command targeted the wrong control or guard state");
		Require(State() == before && Video().Snapshot().displayed_frame == frame && player->Starts() == starts && Clock::now() < deadline,
				"Seek-focus changed document/media state or exceeded its total deadline");
	};
	auto toggle = [&] { Require(Commands().Execute("video/focus_seek"), "Seek-focus command is missing"); };
	for (auto *control : std::array<GuiControl *, 3>{Editor().GetTextEditor(), Editor().GetGrid(), Editor().GetStartEditor()}) {
		Focus(control);
		Key(L"!KeyPress:F12");
		verify("docked-slider", slider);
		Require(Commands().Execute("video/focus_seek", true), "Repeated seek-focus command was not consumed");
		verify("repeat-keeps-slider", slider);
		toggle();
		verify("docked-previous", control);
	}
	Focus(Editor().GetTextEditor());
	toggle();
	Focus(Editor().GetEndEditor());
	toggle();
	toggle();
	verify("manual-focus-replaces-previous", Editor().GetEndEditor());
	for (bool destroy : {false, true}) {
		auto owned = std::make_unique<GuiSinglelineTextBox>(theme::ThemeName::SinglelineTextBox);
		auto *control = owned.get();
		window->AddChild(control);
		owned.release();
		Focus(control);
		toggle();
		if (destroy) {
			auto *bounds = control->GetBoundsComposition();
			Require(bounds->GetParent()->RemoveChild(bounds), "Cannot detach previous-focus lifetime fixture");
			owned.reset(control);
			control = nullptr;
			owned.reset();
		}
		else
			control->SetVisible(false);
		toggle();
		verify(destroy ? "destroyed-previous-noop" : "hidden-previous-noop", slider);
		if (control) {
			control->SetVisible(true);
			toggle();
			verify("hidden-previous-record-cleared", slider);
			auto *bounds = control->GetBoundsComposition();
			Require(bounds->GetParent()->RemoveChild(bounds), "Cannot remove previous-focus visibility fixture");
			owned.reset(control);
		}
	}
	Focus(Editor().GetTextEditor());
	toggle();
	workspace->SetDisplayMode(false, true);
	verify("hidden-video-disabled", Editor().GetTextEditor(), false);
	toggle();
	verify("hidden-video-noop", Editor().GetTextEditor(), false);
	workspace->SetDisplayMode(true, true);
	Focus(slider);
	toggle();
	verify("show-clears-old-return", slider);
	Focus(Editor().GetGrid());
	toggle();
	workspace->SetVideoDetached(true);
	auto *detached = workspace->GetDetachedVideoWindow();
	Require(detached && detached->GetOpening(), "Seek-focus detached host is unavailable");
	detached->SetFocused();
	slider->SetFocused();
	toggle();
	verify("rehost-clears-old-return", slider);
	window->SetFocused();
	Focus(Editor().GetTextEditor());
	toggle();
	verify("detached-slider", slider);
	Require(detached->GetFocused(), "Seek-focus did not activate the detached native host");
	smoke::OwnedKeyIo detached_io(*detached);
	detached_io.Run(L"!KeyPress:F12");
	verify("detached-returns-main", Editor().GetTextEditor());
	Require(window->GetFocused(), "Seek-focus did not reactivate the previous native host");
	workspace->SetVideoDetached(false);
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "Could not open seek-focus modal fixture");
	auto *dialog = Editor().GetPasteOverDialog();
	Require(dialog && dialog->IsOpen(), "Seek-focus modal fixture is unavailable");
	auto *old_focus = window->GetGraphicsHost()->GetFocusedComposition();
	auto blocked = [&] {
		Require(!Commands().QueryCommand("video/focus_seek").enabled, "Seek-focus remains enabled under modal/pending authority");
		toggle();
		Require(window->GetGraphicsHost()->GetFocusedComposition() == old_focus, "Blocked seek-focus stole focus");
	};
	blocked();
	smoke::OwnedKeyIo modal_io(*dialog->GetWindow());
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	Click(modal_io, dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
	DrainClose(*dialog->GetWindow());
	Require(Editor().CommandsBlocked(), "Seek-focus fixture lost pending modal completion");
	blocked();
	queue.Flush();
	Focus(Editor().GetGrid());
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "Cannot start seek-focus pending source fixture");
	open_gate->WaitEntered();
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	old_focus = window->GetGraphicsHost()->GetFocusedComposition();
	blocked();
	Require(Commands().Execute("gacui/video/cancel-open"), "Cannot cancel seek-focus pending source fixture");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	Video().Close();
	Require(!Commands().QueryCommand("video/focus_seek").enabled, "Seek-focus remains enabled without a source");
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "Seek-focus evidence or total deadline failed");
	Pass("MediaVideoSeekFocusTogglesPreviousControlAcrossOwnedHostsAndGuards");
}
void MediaSmoke::VideoTimeKeyframes() {
	auto const deadline = Clock::now() + std::chrono::seconds(20);
	Reset();
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Keyframe time hint has no generated panel owner");
	auto panel = layout->GetVideoPanelView();
	auto const before = State();
	auto const normal = panel.frame_time->GetDocument()->GetStyle(DocumentModel::DefaultStyleName, {}).color;
	auto const marker = DarkPalette().video_keyframe;
	auto const highlighted = vl::presentation::Color(static_cast<unsigned char>(marker.r * 255), static_cast<unsigned char>(marker.g * 255), static_cast<unsigned char>(marker.b * 255));
	std::ofstream evidence("video-time-keyframes.tsv");
	evidence << "stage\trequested\tdisplayed\tdrawn\tkeyframe_revision\ttext\tred\tgreen\tblue\tframe_input\n";
	auto verify = [&](char const *stage, int displayed, bool keyframe) {
		auto const& state = Video().Snapshot();
		auto const text = panel.frame_time->GetText();
		auto const style = panel.frame_time->SummarizeStyle(TextPos(0, 0), TextPos(0, text.Length()));
		Require(style && style->color, "Current time field has no resolved foreground");
		auto const actual = style->color.Value();
		evidence << stage << '\t' << state.requested_frame << '\t' << state.displayed_frame << '\t' << Video().DebugSurfaceSnapshot().drawn_frame_number
				 << '\t' << state.keyframe_revision << '\t' << FromGac(text) << '\t' << static_cast<int>(actual.r) << '\t' << static_cast<int>(actual.g)
				 << '\t' << static_cast<int>(actual.b) << '\t' << FromGac(panel.frame_number->GetText()) << '\n'
				 << std::flush;
		Require(state.displayed_frame == displayed && actual == (keyframe ? highlighted : normal), "Current time keyframe hint does not match the displayed frame");
		Require(State() == before && Clock::now() < deadline, "Keyframe time hint mutated subtitles or exceeded its total deadline");
	};
	verify("provider-keyframe-zero", 0, true);
	Video().Seek(1);
	Require(Video().Snapshot().requested_frame == 1 && Video().Snapshot().frame_pending, "Pending keyframe fixture did not request a different frame");
	verify("pending-nonkey-retains-key", 0, true);
	WaitFrame(1, deadline);
	Draw(1);
	verify("displayed-nonkey", 1, false);
	smoke::CaptureWindow(*window, "video-time-nonkeyframe.bmp");
	Focus(panel.frame_number);
	panel.frame_number->SetText(L"6");
	Video().Seek(4);
	verify("pending-key-retains-nonkey", 1, false);
	WaitFrame(4, deadline);
	Draw(4);
	verify("displayed-key-preserves-frame-draft", 4, true);
	smoke::CaptureWindow(*window, "video-time-keyframe.bmp");
	Require(panel.frame_number->GetText() == L"6", "Keyframe time hint overwrote the focused frame-number draft");
	agi::keyframe::Save("time-field-keyframes.txt", {1, 3, 99});
	Video().LoadKeyframes("time-field-keyframes.txt");
	verify("external-map-removes-current-key", 4, false);
	Video().Seek(3);
	WaitFrame(3, deadline);
	Draw(3);
	verify("external-map-adds-current-key", 3, true);
	Video().CloseKeyframes();
	verify("close-map-restores-provider", 3, false);
	agi::keyframe::Save("time-field-empty-keyframes.txt", {});
	Video().LoadKeyframes("time-field-empty-keyframes.txt");
	Video().Seek(0);
	WaitFrame(0, deadline);
	Draw(0);
	verify("empty-map-no-hint", 0, false);
	Require(panel.frame_number->GetText() == L"6", "Keyframe map refresh retired the focused frame-number draft");
	Video().Close();
	Require(panel.frame_time->GetText().Length() == 0, "Closed video retained a current-time hint");
	OpenVideo(deadline);
	verify("replacement-provider-keyframe", 0, true);
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "Keyframe time hint evidence or total deadline failed");
	Pass("MediaVideoTimeKeyframeHintTracksDisplayedFramesMapsAndInputDraft");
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
	auto const one_surface = Video().DebugSurfaceSnapshot();
	smoke::RecordVideoScrollGeometry("media-step-scroll-geometry.txt", "first-draw-one", Video().GetDisplayComposition(), *window);
	Key(L"!KeyUp:F6");
	Require(Video().Snapshot().requested_frame == 1, "Video keyup stepped twice");
	Require(Direct(VKEY::KEY_F6, false, false, true), "Repeatable frame-next command was not recognized");
	WaitFrame(2);
	auto two = Draw(2);
	Require(zero != one && one != two && zero != two, "Two distinct frame commands retained stale video pixels");
	Key(L"!KeyPress:F7");
	WaitFrame(1);
	auto const restored_one = Draw(1);
	smoke::RecordVideoScrollGeometry("media-step-scroll-geometry.txt", "returned-draw-one", Video().GetDisplayComposition(), *window);
	if (restored_one != one) {
		auto const restored_surface = Video().DebugSurfaceSnapshot();
		std::ofstream diagnostic("media-previous-frame-failure.txt");
		diagnostic << "expected_dimensions=" << one_surface.width << 'x' << one_surface.height
				   << " actual_dimensions=" << restored_surface.width << 'x' << restored_surface.height
				   << " expected_bytes=" << one.size() << " actual_bytes=" << restored_one.size() << '\n';
		std::size_t first = 0, differences = 0;
		for (std::size_t i = 0; i < one.size() || i < restored_one.size(); i += 4) {
			bool different = false;
			for (std::size_t channel = 0; channel < 4; ++channel)
				different = different || i + channel >= one.size() || i + channel >= restored_one.size() || one[i + channel] != restored_one[i + channel];
			if (different) {
				if (differences == 0)
					first = i;
				++differences;
			}
		}
		diagnostic << "different_pixels=" << differences << " first_pixel_index=" << first / 4
				   << " expected_xy=" << (first / 4) % one_surface.width << ',' << (first / 4) / one_surface.width
				   << " actual_xy=" << (first / 4) % restored_surface.width << ',' << (first / 4) / restored_surface.width << '\n';
		for (auto const *buffer : std::array<std::vector<unsigned char> const *, 2>{&one, &restored_one}) {
			diagnostic << (buffer == &one ? "expected_rgba=" : "actual_rgba=");
			for (std::size_t channel = 0; channel < 4; ++channel)
				if (first + channel < buffer->size())
					diagnostic << static_cast<int>((*buffer)[first + channel]) << ' ';
				else
					diagnostic << "<missing> ";
			diagnostic << '\n';
		}
	}
	Require(restored_one == one, "Previous frame did not restore its independent source pixels");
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
void MediaSmoke::NavigationFrame(char const *scenario, char const *command, int frame, int row, vl::WString const& chord) {
	Require(Clock::now() < navigation_deadline, "Navigation scenario exceeded its original total deadline");
	auto const generation = Video().Snapshot().source_generation;
	auto const previous_row = document.ActiveRow();
	auto const previous_revision = document.Revision();
	auto const previous_text = Editor().GetTextEditor()->GetText();
	auto const previous_range = Editor().GetTimingRange();
	auto const previous_caret_begin = Editor().GetTextEditor()->GetCaretBegin();
	auto const previous_caret_end = Editor().GetTextEditor()->GetCaretEnd();
	bool const previous_draft = Editor().HasDraft();
	auto const command_state = Commands().QueryCommand(command);
	std::ofstream trace("video-navigation.tsv", std::ios::app);
	auto record = [&](char const *stage) {
		auto const& state = Video().Snapshot();
		auto const surface = Video().DebugSurfaceSnapshot();
		trace << scenario << '\t' << stage << '\t' << command << '\t' << command_state.exists << '\t' << command_state.enabled
			  << '\t' << frame << '\t' << state.requested_frame << '\t' << state.displayed_frame << '\t' << surface.drawn_frame_number
			  << '\t' << state.source_generation << '\t' << state.frame_revision << '\t' << surface.upload_revision << '\t' << surface.drawn_revision
			  << '\t' << document.ActiveRow() << '\t' << (document.ActiveLine() ? document.ActiveLine()->Id : -1)
			  << '\t' << (document.ActiveLine() ? document.ActiveLine()->Start.GetMillisecond() : -1) << '\t' << (document.ActiveLine() ? document.ActiveLine()->End.GetMillisecond() : -1)
			  << '\t' << document.Revision()
			  << '\t' << document.CommittedRevision() << '\t' << static_cast<int>(workspace->Playback().Snapshot().phase)
			  << '\t' << Audio().Snapshot().playback_id << '\t' << player->Starts().size() << '\t' << FromGac(chord) << '\t' << Commands().KeyboardContext() << '\n'
			  << std::flush;
		Require(static_cast<bool>(trace), "Could not write navigation state evidence");
	};
	record("before");
	Require(command_state.exists, std::string("VIDEO-03 navigation command missing: ") + command);
	Require(command_state.enabled, std::string("Navigation command was not enabled: ") + command);
	if (chord.Length()) {
		Require(Commands().KeyboardContext() == "Video", "Default navigation input did not own the Video shortcut context");
		Key(vl::WString(L"!KeyPress:") + chord);
	}
	else
		Require(Commands().Execute(command), std::string("Navigation command was not executable: ") + command);
	WaitFrame(frame, navigation_deadline);
	Draw(frame);
	Require(Clock::now() < navigation_deadline, "Navigation draw exceeded its original total deadline");
	record("drawn");
	Require(Video().Snapshot().requested_frame == frame && Video().Snapshot().source_generation == generation &&
				document.ActiveRow() == row && document.SelectedRows() == std::vector<int>{row},
			"Navigation changed its source, selected the wrong source row or did not seek the expected frame");
	Require(document.Revision() == previous_revision + (previous_row == row ? 0 : 1), "Navigation did not publish exactly its one source-row selection revision");
	if (previous_row == row)
		Require(Editor().GetTextEditor()->GetText() == previous_text && Editor().GetTimingRange() == previous_range && Editor().HasDraft() == previous_draft &&
					Editor().GetTextEditor()->GetCaretBegin() == previous_caret_begin && Editor().GetTextEditor()->GetCaretEnd() == previous_caret_end,
				"Same-line navigation changed the real editor's body, timing, draft or caret");
	else
		Require(!Editor().HasDraft() && FromGac(Editor().GetTextEditor()->GetText()) == document.ActiveText() &&
					Editor().GetTimingRange() == WaveformRange(document.ActiveLine()->Start.GetMillisecond(), document.ActiveLine()->End.GetMillisecond()),
				"Source-neighbor navigation left the real editor bound to the previous subtitle");
	trace.close();
	Require(static_cast<bool>(trace), "Could not close navigation state evidence");
}

void MediaSmoke::KeyframeNavigation() {
	navigation_deadline = Clock::now() + std::chrono::seconds(15);
	bool const step_audio = OPT_GET("Audio/Plays When Stepping Video")->GetBool();
	OPT_SET("Audio/Plays When Stepping Video")->SetBool(true);
	auto restore = agi::make_scope_exit([&] { OPT_SET("Audio/Plays When Stepping Video")->SetBool(step_audio); });
	struct KeyframeCase {
		int from;
		char const *command;
		int to;
		wchar_t const *chord = L"";
	};
	std::array const cases{
		KeyframeCase{.from = 0, .command = "video/frame/next/keyframe", .to = 3, .chord = L"Shift+Right"},
		KeyframeCase{.from = 3, .command = "video/frame/next/keyframe", .to = 6},
		KeyframeCase{.from = 6, .command = "video/frame/next/keyframe", .to = 7},
		KeyframeCase{.from = 7, .command = "video/frame/next/keyframe", .to = 7},
		KeyframeCase{.from = 6, .command = "video/frame/prev/keyframe", .to = 3, .chord = L"Shift+Left"},
		KeyframeCase{.from = 3, .command = "video/frame/prev/keyframe", .to = 0},
		KeyframeCase{.from = 0, .command = "video/frame/prev/keyframe", .to = 0},
		KeyframeCase{.from = 4, .command = "video/frame/prev/keyframe", .to = 3},
		KeyframeCase{.from = 4, .command = "video/frame/next/keyframe", .to = 6}};
	for (bool vfr : {false, true}) {
		Reset(false, false, true);
		auto defaults = LoadEditorHotkeys("video-navigation-default-hotkeys.json", *config::opt);
		hotkeys->SetHotkeyMap(defaults->GetHotkeyMap());
		Require(hotkeys->ScanExact("Video", "Shift-Left") == "video/frame/prev/keyframe" && hotkeys->ScanExact("Video", "Shift-Right") == "video/frame/next/keyframe" &&
					hotkeys->ScanExact("Video", "Ctrl-Left") == "video/frame/prev/boundary" && hotkeys->ScanExact("Video", "Ctrl-Right") == "video/frame/next/boundary",
				"Navigation fixture did not install the real shared Video default bindings");
		decode->keyframes = {0, 3, 6};
		if (vfr)
			decode->timecodes = agi::vfr::Framerate(std::vector<int>{0, 31, 77, 126, 183, 241, 306, 377});
		OpenVideo(navigation_deadline);
		OpenAudio(navigation_deadline);
		Require(Video().Snapshot().summary.keyframes == std::vector<int>({0, 3, 6}), "Navigation provider keyframe fixture was not adopted");
		Draft();
		auto const before = State();
		auto const committed = document.CommittedRevision();
		bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		for (auto const& test : cases) {
			Video().Seek(test.from);
			WaitFrame(test.from, navigation_deadline);
			Draw(test.from);
			auto const calls = decode->Calls();
			if (*test.chord)
				VideoFocus();
			NavigationFrame(vfr ? "keyframe-vfr" : "keyframe-cfr", test.command, test.to, 0, test.chord);
			if (test.from == test.to)
				Require(decode->Calls() == calls, "Keyframe source endpoint redundantly decoded a no-op");
			CheckDraft(before);
			Require(document.CommittedRevision() == committed && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
						player->Starts().empty() && Audio().Snapshot().playback_id == 0 && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
					"Stopped keyframe navigation changed subtitle history or played step audio");
		}
	}
	Reset(false, false);
	decode->keyframes = {2, 5};
	OpenVideo(navigation_deadline);
	NavigationFrame("keyframe-nonzero-first", "video/frame/prev/keyframe", 2, 0);
	NavigationFrame("keyframe-nonzero-first", "video/frame/next/keyframe", 5, 0);
	NavigationFrame("keyframe-nonzero-first", "video/frame/next/keyframe", 7, 0);
	Reset(false, false);
	decode->keyframes.clear();
	OpenVideo(navigation_deadline);
	Require(Video().Snapshot().summary.keyframes.empty(), "Empty keyframe fixture unexpectedly supplied a map");
	NavigationFrame("keyframe-empty", "video/frame/next/keyframe", 7, 0);
	NavigationFrame("keyframe-empty", "video/frame/prev/keyframe", 0, 0);
	Pass("MediaVideoKeyframeCommandsSeekStrictNeighborsWithoutStepAudio");
}

void MediaSmoke::BoundaryNavigation() {
	navigation_deadline = Clock::now() + std::chrono::seconds(15);
	bool const subtitle_sync = OPT_GET("Video/Subtitle Sync")->GetBool();
	OPT_SET("Video/Subtitle Sync")->SetBool(true);
	auto restore = agi::make_scope_exit([&] { OPT_SET("Video/Subtitle Sync")->SetBool(subtitle_sync); });
	for (bool vfr : {false, true}) {
		Reset(false, false, true);
		auto defaults = LoadEditorHotkeys("video-navigation-default-hotkeys.json", *config::opt);
		hotkeys->SetHotkeyMap(defaults->GetHotkeyMap());
		Require(hotkeys->ScanExact("Video", "Shift-Left") == "video/frame/prev/keyframe" && hotkeys->ScanExact("Video", "Shift-Right") == "video/frame/next/keyframe" &&
					hotkeys->ScanExact("Video", "Ctrl-Left") == "video/frame/prev/boundary" && hotkeys->ScanExact("Video", "Ctrl-Right") == "video/frame/next/boundary",
				"Navigation fixture did not install the real shared Video default bindings");
		document.Load("video-navigation.ass");
		if (vfr) {
			decode->timecodes = agi::vfr::Framerate(std::vector<int>{0, 31, 77, 126, 183, 241, 306, 377});
			Require(document.ApplyTiming(32, 185) && document.ActiveLine()->Start.GetMillisecond() == 32 && document.ActiveLine()->End.GetMillisecond() == 185,
					"VFR boundary fixture did not preserve raw non-centisecond timing");
		}
		OpenVideo(navigation_deadline);
		OpenAudio(navigation_deadline);
		document.ApplyVisualSelection({0, 1, 2}, 0);
		Require(document.ApplyFold(SubtitleFoldAction::Create) && document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
				"Boundary fixture did not hide its source-adjacent comment and out-of-time-order line");
		document.ApplyVisualSelection({0}, 0);
		Editor().RefreshAfterVideoAlignment(true);
		auto content = [&] {
			std::vector<std::tuple<int, int, int, std::string>> result;
			for (auto const& line : document.ReadOnlyFile()->Events)
				result.emplace_back(line.Id, line.Start.GetMillisecond(), line.End.GetMillisecond(), line.GetEntryData());
			return result;
		};
		auto const before = content();
		auto const committed = document.CommittedRevision();
		bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto navigate = [&](char const *command, int frame, int row, vl::WString const& chord = {}) {
			if (chord.Length())
				VideoFocus();
			NavigationFrame(vfr ? "boundary-vfr" : "boundary-cfr", command, frame, row, chord);
			Require(content() == before && document.CommittedRevision() == committed && document.IsModified() == modified &&
						document.CanUndo() == undo && document.CanRedo() == redo && !Editor().HasDraft() && player->Starts().empty(),
					"Boundary navigation changed source content, committed history or started audio");
		};
		Video().Seek(0);
		WaitFrame(0, navigation_deadline);
		Draw(0);
		navigate("video/frame/next/boundary", 2, 0, L"Ctrl+Right");
		auto const start_calls = decode->Calls();
		navigate("video/frame/prev/boundary", 2, 0);
		Require(decode->Calls() == start_calls, "Previous boundary at the first subtitle start decoded a no-op");
		navigate("video/frame/next/boundary", 4, 0);
		navigate("video/frame/next/boundary", vfr ? 5 : 6, 1);
		Require(document.ActiveLine()->Comment && document.SourceToDisplayRow(1) >= 0,
				"Next boundary skipped the hidden source-adjacent comment or failed to reveal its active row");
		navigate("video/frame/prev/boundary", 4, 0, L"Ctrl+Left");
		navigate("video/frame/next/boundary", vfr ? 5 : 6, 1);
		navigate("video/frame/next/boundary", vfr ? 6 : 7, 1);
		navigate("video/frame/next/boundary", 1, 2);
		navigate("video/frame/next/boundary", 2, 2);
		navigate("video/frame/next/boundary", 4, 3);
		navigate("video/frame/next/boundary", vfr ? 5 : 6, 3);
		auto const end_calls = decode->Calls();
		navigate("video/frame/next/boundary", vfr ? 5 : 6, 3);
		Require(decode->Calls() == end_calls, "Next boundary at the last subtitle end decoded a no-op");
		Video().Seek(7);
		WaitFrame(7, navigation_deadline);
		Draw(7);
		navigate("video/frame/prev/boundary", vfr ? 5 : 6, 3);
		navigate("video/frame/prev/boundary", 4, 3);
		navigate("video/frame/prev/boundary", 2, 2);
		Require(document.Undo() && document.FoldGroups().empty() && document.CanRedo(),
				"Boundary selection inserted an undo entry ahead of the original fold transaction");
	}
	Require(Clock::now() < navigation_deadline, "Boundary navigation completion exceeded its original total deadline");
	Pass("MediaVideoBoundaryCommandsUseSourceOrderAndTimeModes");
}

void MediaSmoke::NavigationPlayback() {
	navigation_deadline = Clock::now() + std::chrono::seconds(15);
	Reset(false, false);
	document.Load("video-navigation.ass");
	decode->keyframes = {0, 3, 6};
	OpenVideo(navigation_deadline);
	OpenAudio(navigation_deadline);
	Editor().RefreshAfterVideoAlignment(true);
	bool const subtitle_sync = OPT_GET("Video/Subtitle Sync")->GetBool();
	bool const step_audio = OPT_GET("Audio/Plays When Stepping Video")->GetBool();
	auto restore = agi::make_scope_exit([&] {
		OPT_SET("Video/Subtitle Sync")->SetBool(subtitle_sync);
		OPT_SET("Audio/Plays When Stepping Video")->SetBool(step_audio);
	});
	OPT_SET("Audio/Plays When Stepping Video")->SetBool(true);
	auto acknowledge = [&](std::size_t starts, std::pair<int64_t, int64_t> range) {
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForVideo,
				"Navigation did not preserve the transport's first-draw authority");
		workspace->Playback().Tick();
		queue.Until([&] {
			auto const& state = Audio().Snapshot();
			return state.playing && state.range_start_sample == range.first && state.range_end_sample == range.first + range.second;
		},
					navigation_deadline);
		WaitStart(starts, range, navigation_deadline);
		workspace->Playback().Tick();
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock,
				"Navigation playback did not adopt its exact audio range after the current draw");
		auto const& state = Audio().Snapshot();
		auto const surface = Video().DebugSurfaceSnapshot();
		std::ofstream evidence("video-navigation-playback.tsv", std::ios::app);
		evidence << starts + 1 << '\t' << range.first << '\t' << range.first + range.second << '\t' << state.range_start_sample << '\t' << state.range_end_sample
				 << '\t' << state.playback_id << '\t' << Video().Snapshot().source_generation << '\t' << surface.drawn_frame_number << '\t' << surface.drawn_revision
				 << '\t' << static_cast<int>(workspace->Playback().Snapshot().phase) << '\t' << document.ActiveRow() << '\n';
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not close navigation playback evidence");
	};
	workspace->Playback().PlayRange(0, 280);
	NavigationFrame("playing-keyframe-next", "video/frame/next/keyframe", 3, 0);
	acknowledge(0, {120, 160});
	NavigationFrame("playing-keyframe-prev", "video/frame/prev/keyframe", 0, 0);
	acknowledge(1, {0, 280});
	NavigationFrame("playing-boundary-same-line", "video/frame/next/boundary", 2, 0);
	acknowledge(2, {80, 200});
	OPT_SET("Video/Subtitle Sync")->SetBool(false);
	NavigationFrame("playing-boundary-end", "video/frame/next/boundary", 4, 0);
	acknowledge(3, {160, 120});
	NavigationFrame("playing-boundary-source-neighbor-sync-off", "video/frame/next/boundary", 6, 1);
	acknowledge(4, {240, 40});
	Require(Audio().Snapshot().range_end_sample == 280, "Navigation extended applied playback to the source duration");
	workspace->Playback().Stop();
	queue.Until([&] { return !Audio().Snapshot().playing && !Audio().Snapshot().starting && !Audio().Snapshot().stopping; }, navigation_deadline);
	OPT_SET("Video/Subtitle Sync")->SetBool(true);
	document.ApplyVisualSelection({0}, 0);
	Editor().RefreshAfterVideoAlignment(true);
	workspace->Playback().PlayRange(160, 280);
	WaitFrame(4, navigation_deadline);
	Draw(4);
	acknowledge(5, {160, 120});
	NavigationFrame("playing-boundary-source-neighbor-sync-on", "video/frame/next/boundary", 6, 1);
	queue.Until([&] { return !Audio().Snapshot().playing && !Audio().Snapshot().starting && !Audio().Snapshot().stopping; }, navigation_deadline);
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Audio().Snapshot().playback_id == 0 && player->Starts().size() == 6,
			"Subtitle Sync selection did not stop the existing range before the final neighbor boundary seek");
	Require(Clock::now() < navigation_deadline, "Navigation playback completion exceeded its original total deadline");
	Pass("MediaVideoNavigationCommandsPreservePlaybackRanges");
}

void MediaSmoke::NavigationGuards() {
	navigation_deadline = Clock::now() + std::chrono::seconds(15);
	std::array<char const *, 4> const names{"video/frame/prev/keyframe", "video/frame/next/keyframe", "video/frame/prev/boundary", "video/frame/next/boundary"};
	Reset(false, false);
	OpenVideo(navigation_deadline);
	OpenAudio(navigation_deadline);
	Draft();
	auto const draft = State();
	auto const calls = decode->Calls();
	for (auto const *name : {names[2], names[3]}) {
		auto const state = Commands().QueryCommand(name);
		Require(state.exists && !state.enabled && Commands().Execute(name), "Boundary command did not consume a blocked timing draft");
		CheckDraft(draft);
		Require(decode->Calls() == calls && Video().Snapshot().requested_frame == 0 && player->Starts().empty(),
				"Blocked boundary changed frame or audio authority while preserving only part of the draft");
	}
	Reset(false, false);
	auto no_execution = [&](char const *stage) {
		Require(Clock::now() < navigation_deadline, "Navigation guard scenario exceeded its original total deadline");
		auto const before = State();
		auto const calls_before = decode->Calls();
		auto const starts = player->Starts();
		auto const frame = Video().Snapshot().requested_frame;
		auto const generation = Video().Snapshot().source_generation;
		for (auto const *name : names) {
			auto const state = Commands().QueryCommand(name);
			Require(state.exists && !state.enabled && Commands().Execute(name), std::string("Navigation source/modal guard was bypassed: ") + stage);
		}
		Require(State() == before && decode->Calls() == calls_before && player->Starts() == starts &&
					Video().Snapshot().requested_frame == frame && Video().Snapshot().source_generation == generation,
				"Guarded navigation changed document, decode, transport or accepted source");
		std::ofstream evidence("video-navigation-guards.tsv", std::ios::app);
		evidence << stage << '\t' << frame << '\t' << generation << '\t' << before.revision << '\t' << calls_before.size() << '\t' << starts.size() << "\tall-four-consumed\n";
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not close navigation guard evidence");
	};
	no_execution("empty-source");
	dialogs->path = "broken.video";
	Require(Commands().Execute("video/open"), "Navigation failed-source fixture could not open");
	queue.Until([&] { return !Video().Snapshot().opening; }, navigation_deadline);
	Require(!Video().Snapshot().loaded && !Video().Snapshot().last_open.error.empty(), "Navigation failed-source fixture did not fail");
	no_execution("failed-first-open");
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "Navigation pending-source fixture could not open");
	open_gate->WaitEntered();
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(Video().Snapshot().opening && !Video().Snapshot().loaded, "Navigation initial-open fixture was not pending");
	no_execution("pending-first-open");
	Require(Commands().Execute("gacui/video/cancel-open"), "Navigation pending-source cancel route was missing");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, navigation_deadline);
	OpenVideo(navigation_deadline);
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "Could not open navigation modal guard fixture");
	auto *dialog = Editor().GetPasteOverDialog();
	Require(dialog && dialog->IsOpen() && Editor().CommandsBlocked(), "Navigation modal fixture did not own command authority");
	no_execution("modal-open");
	smoke::OwnedKeyIo modal_io(*dialog->GetWindow());
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	Click(modal_io, dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
	DrainClose(*dialog->GetWindow());
	Require(Editor().CommandsBlocked(), "Navigation modal fixture lost its pending completion boundary");
	no_execution("modal-pending-completion");
	queue.Flush();
	Require(!Editor().CommandsBlocked(), "Navigation modal fixture did not retire");
	open_gate->Rearm();
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "Navigation replacement fixture could not open");
	open_gate->WaitEntered();
	Require(Video().Snapshot().loaded && Video().Snapshot().opening, "Navigation replacement fixture lost its retained source");
	no_execution("pending-replacement-open");
	Require(Commands().Execute("gacui/video/cancel-open"), "Navigation replacement cancel route was missing");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, navigation_deadline);
	document.ApplyVisualSelection({}, -1);
	auto const no_active_frame = Video().Snapshot().requested_frame;
	auto const no_active_calls = decode->Calls();
	for (auto const *name : {names[2], names[3]}) {
		auto const state = Commands().QueryCommand(name);
		Require(state.exists && !state.enabled && Commands().Execute(name), "Boundary navigation did not guard a missing active subtitle");
	}
	Require(document.ActiveLine() == nullptr && document.SelectedRows().empty() && Video().Snapshot().requested_frame == no_active_frame && decode->Calls() == no_active_calls,
			"Boundary navigation invented an active line or decoded without a subtitle");
	Require(Clock::now() < navigation_deadline, "Navigation guard completion exceeded its original total deadline");
	Pass("MediaVideoNavigationCommandsRespectDraftAndSourceGuards");
}

void MediaSmoke::VideoAutoscrollCommand() {
	auto const deadline = Clock::now() + std::chrono::seconds(15);
	bool const original = OPT_GET("Video/Subtitle Sync")->GetBool();
	auto restore = agi::make_scope_exit([&] { OPT_SET("Video/Subtitle Sync")->SetBool(original); });
	OPT_SET("Video/Subtitle Sync")->SetBool(false);
	Reset(false, false, true);
	document.Load("video-navigation.ass");
	OpenVideo(deadline);
	OpenAudio(deadline);
	Video().Seek(6);
	WaitFrame(6, deadline);
	Draw(6);
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("video/opt/autoscroll", agi::hotkey::Combo("Video", "video/opt/autoscroll", "F12"));
	hotkeys->SetHotkeyMap(map);
	Require(hotkeys->ScanExact("Video", "F12") == "video/opt/autoscroll" && !Commands().GetMenuItem("video/opt/autoscroll"),
			"VIDEO04 requires its genuine shared custom binding without an invented menu leaf");
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "VIDEO04 autoscroll has no generated panel owner");
	auto *button = layout->GetVideoPanelView().autoscroll;
	Draft();
	WaitFrame(6, deadline);
	Draw(6);
	auto const before = State();
	auto events = [&] {
		std::vector<std::tuple<int, std::string, std::vector<uint32_t>>> result;
		for (auto const& line : document.ReadOnlyFile()->Events)
			result.emplace_back(line.Id, line.GetEntryData(), line.ExtradataIds.get());
		return result;
	};
	auto const content = events();
	auto const committed = document.CommittedRevision();
	auto const path = document.Path();
	auto const anchor = document.AnchorRow();
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto const video = Video().Snapshot();
	auto const audio = Audio().Snapshot();
	auto const surface = Video().DebugSurfaceSnapshot();
	auto const calls = decode->Calls();
	auto const starts = player->Starts();
	std::ofstream evidence("video-autoscroll-command.tsv");
	evidence << "stage\toption\tchecked\tpanel\tactive_row\trevision\tcommitted_revision\trequested_frame\tdrawn_frame\tsource_generation\tupload_revision\tdrawn_revision\n";
	auto record = [&](char const *stage, bool expected) {
		auto const command = Commands().QueryCommand("video/opt/autoscroll");
		auto const actual_surface = Video().DebugSurfaceSnapshot();
		Require(command.exists && command.enabled && command.checked == expected && button->GetSelected() == expected && OPT_GET("Video/Subtitle Sync")->GetBool() == expected,
				"VIDEO04 command checked state, shared option and panel selection disagree");
		evidence << stage << '\t' << expected << '\t' << command.checked << '\t' << button->GetSelected() << '\t' << document.ActiveRow()
				 << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t' << Video().Snapshot().requested_frame
				 << '\t' << actual_surface.drawn_frame_number << '\t' << Video().Snapshot().source_generation << '\t' << actual_surface.upload_revision << '\t' << actual_surface.drawn_revision << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 autoscroll evidence failed or its total deadline expired");
	};
	auto unchanged = [&] {
		CheckDraft(before);
		auto const actual_surface = Video().DebugSurfaceSnapshot();
		Require(events() == content && document.CommittedRevision() == committed && document.Path() == path && document.AnchorRow() == anchor &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().source_generation == video.source_generation && Video().Snapshot().frame_revision == video.frame_revision &&
					Video().Snapshot().subtitle_renderer_revision == video.subtitle_renderer_revision && Video().Snapshot().requested_frame == 6 && Video().Snapshot().displayed_frame == 6 &&
					actual_surface.upload_revision == surface.upload_revision && actual_surface.drawn_revision == surface.drawn_revision && Video().IsCurrentFrameDrawn() &&
					Audio().Snapshot().source_generation == audio.source_generation && Audio().Snapshot().playback_id == audio.playback_id &&
					workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && decode->Calls() == calls && player->Starts() == starts,
				"VIDEO04 preference toggle changed document/history, draft or accepted/drawn media");
	};
	record("initial", false);
	VideoFocus();
	Key(L"!KeyPress:F12");
	record("native-custom-hotkey-on", true);
	unchanged();
	HelpClick(*window, button, deadline);
	record("native-panel-off", false);
	unchanged();
	OPT_SET("Video/Subtitle Sync")->SetBool(true);
	record("external-option-on", true);
	unchanged();
	VideoFocus();
	Key(L"!KeyPress:F12");
	record("native-custom-hotkey-off", false);
	unchanged();
	Focus(Editor().GetGrid());
	Key(L"!KeyPress:Down");
	queue.Flush();
	WaitFrame(6, deadline);
	Draw(6);
	Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.Revision() == before.revision + 1 &&
				Video().Snapshot().requested_frame == 6 && !Editor().HasDraft(),
			"VIDEO04 disabled autoscroll did not preserve the drawn frame across native selection");
	record("native-selection-off", false);
	VideoFocus();
	Key(L"!KeyPress:F12");
	Focus(Editor().GetGrid());
	Key(L"!KeyPress:Up");
	WaitFrame(2, deadline);
	Draw(2);
	Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0} && document.Revision() == before.revision + 2 &&
				events() == content && document.CommittedRevision() == committed && document.Path() == path &&
				document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
				Video().Snapshot().source_generation == video.source_generation && Video().Snapshot().requested_frame == 2 &&
				Audio().Snapshot().source_generation == audio.source_generation && player->Starts() == starts && !Editor().HasDraft() &&
				Editor().GetTimingRange() == WaveformRange(document.ActiveLine()->Start.GetMillisecond(), document.ActiveLine()->End.GetMillisecond()),
			"VIDEO04 enabled autoscroll did not draw the selected line start without changing content/history/audio");
	record("native-selection-on-drawn", true);
	smoke::CaptureWindow(*window, "video-autoscroll-command.bmp");
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 autoscroll did not finish within its original deadline");
	Pass("MediaVideoAutoscrollCommandSynchronizesOptionPanelAndSelection");
}
void MediaSmoke::VideoSubtitleProviderCycle() {
	auto const deadline = Clock::now() + std::chrono::seconds(30);
	auto const original_provider = OPT_GET("Subtitle/Provider")->GetString();
	bool const original_sync = OPT_GET("Video/Subtitle Sync")->GetBool();
	auto restore = agi::make_scope_exit([&] {
		OPT_SET("Subtitle/Provider")->SetString(original_provider);
		OPT_SET("Video/Subtitle Sync")->SetBool(original_sync);
	});
	OPT_SET("Video/Subtitle Sync")->SetBool(false);
	OPT_SET("Subtitle/Provider")->SetString("libass");
	Reset(false, false, true);
	auto const providers = SubtitlesProviderFactory::GetClasses();
	Require(std::ranges::find(providers, "libass") != providers.end() &&
				std::ranges::any_of(providers, [](auto const& name) { return name.starts_with("CSRI/"); }),
			"VIDEO04 cycle acceptance requires actual libass and CSRI runtimes; missing providers are not a passing skip");
	document.Load("video-provider-cycle.ass");
	Editor().RefreshAfterVideoAlignment(true);
	decode->width = 317;
	decode->height = 239;
	decode->timecodes = agi::vfr::Framerate(2.0);
	OpenVideo(deadline);
	OpenAudio(deadline);
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("video/subtitles_provider/cycle", agi::hotkey::Combo("Video", "video/subtitles_provider/cycle", "F5"));
	hotkeys->SetHotkeyMap(map);
	Require(hotkeys->ScanExact("Video", "F5") == "video/subtitles_provider/cycle" && !Commands().GetMenuItem("video/subtitles_provider/cycle"),
			"VIDEO04 provider cycle requires the shared custom hotkey without a new menu leaf");
	vl::WString const expected_body = LR"({\i1}Provider preview{\i0}\NUnicode café Ω)";
	Require(document.RowCount() == 5 && document.ActiveRow() == 0 && document.ActiveText() == FromGac(expected_body) &&
				Editor().GetTextEditor()->GetText() == expected_body && Editor().GetTextEditor()->GetText().Length() >= 4,
			"VIDEO04 provider fixture did not synchronize its complete expected body before editing");
	Editor().GetTextEditor()->SetText(Editor().GetTextEditor()->GetText() + L" Ω");
	auto const expected_edited_body = expected_body + L" Ω";
	Require(Editor().GetTextEditor()->GetText() == expected_edited_body && document.ActiveText() == FromGac(expected_edited_body) &&
				Editor().GetTextEditor()->GetText().Length() >= 4,
			"VIDEO04 provider fixture lost its complete body or document synchronization before setting the caret");
	Editor().GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 4));
	Require(Editor().SetTimingDraft(1200, 1900) && Editor().HasDraft() && document.CanUndo(), "VIDEO04 could not establish real provider-cycle draft and history");
	Video().Seek(3);
	WaitFrame(3, deadline);
	auto const before = State();
	auto const body = Editor().GetTextEditor()->GetText();
	auto const range = Editor().GetTimingRange();
	auto const caret_begin = Editor().GetTextEditor()->GetCaretBegin(), caret_end = Editor().GetTextEditor()->GetCaretEnd();
	auto event_data = [&] {
		std::vector<std::tuple<int, std::string, std::vector<uint32_t>>> result;
		for (auto const& line : document.ReadOnlyFile()->Events)
			result.emplace_back(line.Id, line.GetEntryData(), line.ExtradataIds.get());
		return result;
	};
	auto const events = event_data();
	auto const committed = document.CommittedRevision();
	auto const path = document.Path();
	auto const anchor = document.AnchorRow();
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto const video = Video().Snapshot();
	auto const audio = Audio().Snapshot();
	auto const starts = player->Starts();
	std::ofstream evidence("video-provider-cycle.tsv");
	evidence << "stage\texpected_provider\tconfigured_provider\tactual_provider\tsource_generation\trenderer_revision\tframe_revision\trequested_frame\tdrawn_frame\tupload_revision\tdrawn_revision\tchanged_pixels\tred_pixels\trevision\tcommitted_revision\n";
	for (std::size_t index = 0; index < providers.size(); ++index)
		evidence << "catalog\t" << index << '\t' << providers[index] << '\n';
	auto unchanged = [&] {
		Require(State() == before && event_data() == events && document.CommittedRevision() == committed && document.Path() == path && document.AnchorRow() == anchor &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo && Editor().HasDraft() &&
					Editor().GetTextEditor()->GetText() == body && Editor().GetTimingRange() == range &&
					Editor().GetTextEditor()->GetCaretBegin() == caret_begin && Editor().GetTextEditor()->GetCaretEnd() == caret_end &&
					Video().Snapshot().source_generation == video.source_generation && Video().Snapshot().path == video.path && Video().Snapshot().open_revision == video.open_revision &&
					Audio().Snapshot().source_generation == audio.source_generation && Audio().Snapshot().path == audio.path &&
					Audio().Snapshot().playback_id == audio.playback_id && Audio().Snapshot().range_start_sample == audio.range_start_sample &&
					Audio().Snapshot().range_end_sample == audio.range_end_sample && !Audio().Snapshot().playing &&
					workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && player->Starts() == starts,
				"VIDEO04 renderer replacement changed document/draft/history, source identity or audio authority");
	};
	auto capture = [&](std::string const& stage, std::string const& expected_provider, int frame, bool empty) {
		WaitFrame(frame, deadline);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto const state = Video().Snapshot();
		auto const surface = Video().DebugSurfaceSnapshot();
		Require(state.subtitles_ready && !state.subtitles_pending && state.subtitles_error.empty() && state.subtitles_provider == expected_provider &&
					state.requested_frame == frame && state.displayed_frame == frame && state.width == 317 && state.height == 239 &&
					Video().IsCurrentFrameDrawn() && !surface.failed && surface.drawn_frame_number == frame && surface.drawn_revision == surface.upload_revision,
				"VIDEO04 capture did not belong to the actual current provider and drawn frame");
		auto const raw = Video().CaptureFrameRgba(true);
		auto const composed = Video().CaptureFrameRgba(false);
		Require(raw.width == 317 && raw.height == 239 && composed.width == 317 && composed.height == 239 &&
					raw.rgba.size() == 317 * 239 * 4 && composed.rgba.size() == raw.rgba.size(),
				"VIDEO04 provider captures lost natural-source geometry");
		std::size_t changed = 0, red = 0;
		for (std::size_t pixel = 0; pixel < raw.rgba.size(); pixel += 4) {
			Require(raw.rgba[pixel + 3] == 255 && composed.rgba[pixel + 3] == 255, "VIDEO04 provider capture has nonopaque natural pixels");
			changed += raw.rgba[pixel] != composed.rgba[pixel] || raw.rgba[pixel + 1] != composed.rgba[pixel + 1] || raw.rgba[pixel + 2] != composed.rgba[pixel + 2];
			auto const x = pixel / 4 % 317, y = pixel / 4 / 317;
			red += x >= 20 && x < 64 && y >= 15 && y < 33 && composed.rgba[pixel] > 200 && composed.rgba[pixel + 1] < 50 && composed.rgba[pixel + 2] < 50;
		}
		Require(empty ? changed == 0 && red == 0 : changed >= 1000 && changed < 317 * 239 / 3 && red >= 600,
				"VIDEO04 actual provider pixels lack timed text/drawing or retain out-of-interval subtitles");
		for (auto const& [suffix, pixels] : {std::pair{"-raw.rgba", &raw.rgba}, std::pair{"-subtitles.rgba", &composed.rgba}}) {
			std::ofstream bytes(stage + suffix, std::ios::binary);
			bytes.write(reinterpret_cast<char const *>(pixels->data()), static_cast<std::streamsize>(pixels->size()));
			bytes.close();
			Require(static_cast<bool>(bytes), "VIDEO04 could not retain its actual provider pixel artifact");
		}
		smoke::CaptureWindow(*window, stage + ".bmp");
		evidence << stage << '\t' << expected_provider << '\t' << OPT_GET("Subtitle/Provider")->GetString() << '\t' << state.subtitles_provider
				 << '\t' << state.source_generation << '\t' << state.subtitle_renderer_revision << '\t' << state.frame_revision << '\t' << state.requested_frame
				 << '\t' << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t' << surface.drawn_revision << '\t' << changed << '\t' << red
				 << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 provider evidence failed or its total deadline expired");
		unchanged();
		return composed.rgba;
	};
	auto const initial_pixels = capture("video-provider-initial-libass", "libass", 3, false);
	auto cycle = [&](std::string const& stage, std::string const& expected) {
		auto const previous = Video().Snapshot();
		auto const previous_surface = Video().DebugSurfaceSnapshot();
		auto const command = Commands().QueryCommand("video/subtitles_provider/cycle");
		Require(command.exists && command.enabled, "VIDEO04 provider cycle command is missing or unexpectedly disabled");
		VideoFocus();
		Key(L"!KeyPress:F5");
		Require(OPT_GET("Subtitle/Provider")->GetString() == expected &&
					FromGac(Editor().GetStatusLabel(2)->GetText()).find(expected) != std::string::npos,
				"VIDEO04 native cycle did not publish the ordered provider choice and specific status");
		auto pixels = capture(stage, expected, 3, false);
		auto const current_surface = Video().DebugSurfaceSnapshot();
		Require(Video().Snapshot().subtitle_renderer_revision > previous.subtitle_renderer_revision && Video().Snapshot().frame_revision > previous.frame_revision &&
					current_surface.upload_revision > previous_surface.upload_revision,
				"VIDEO04 provider choice did not replace its renderer and draw a new current-frame upload");
		return pixels;
	};
	std::string current = "libass";
	for (std::size_t step = 0; step < providers.size(); ++step) {
		auto const found = std::ranges::find(providers, current);
		auto const index = static_cast<std::size_t>(found - providers.begin());
		current = providers.at(index + 1 == providers.size() ? 0 : index + 1);
		auto const pixels = cycle("video-provider-cycle-" + std::to_string(step), current);
		if (current == "libass")
			Require(pixels == initial_pixels, "VIDEO04 returning to libass changed the unchanged subtitle image");
	}
	Require(current == "libass", "VIDEO04 complete catalog cycle did not wrap to its original provider");
	OPT_SET("Subtitle/Provider")->SetString("VIDEO04 unavailable provider");
	WaitFrame(3, deadline);
	Require(Video().Snapshot().subtitles_ready && Video().Snapshot().subtitles_error.empty() &&
				std::ranges::find(providers, Video().Snapshot().subtitles_provider) != providers.end() &&
				OPT_GET("Subtitle/Provider")->GetString() == "VIDEO04 unavailable provider",
			"VIDEO04 unknown preference did not retain its literal while the real runtime fell back");
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	cycle("video-provider-unknown-to-first", providers.front());
	Video().Seek(0);
	capture("video-provider-out-of-interval", providers.front(), 0, true);
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 provider cycle did not finish within its original deadline");
	Pass("MediaVideoSubtitleProviderCycleDrawsCurrentRendererAndPreservesState");
}
void MediaSmoke::VideoOptionCommandGuards() {
	auto const deadline = Clock::now() + std::chrono::seconds(30);
	auto const original_provider = OPT_GET("Subtitle/Provider")->GetString();
	bool const original_sync = OPT_GET("Video/Subtitle Sync")->GetBool();
	auto restore = agi::make_scope_exit([&] {
		OPT_SET("Subtitle/Provider")->SetString(original_provider);
		OPT_SET("Video/Subtitle Sync")->SetBool(original_sync);
	});
	Reset(false, false, true);
	auto const providers = SubtitlesProviderFactory::GetClasses();
	Require(providers.size() >= 2 && std::ranges::find(providers, "libass") != providers.end() &&
				std::ranges::any_of(providers, [](auto const& name) { return name.starts_with("CSRI/"); }),
			"VIDEO04 option guards require the same actual libass/CSRI runtime inventory");
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("video/opt/autoscroll", agi::hotkey::Combo("GacUI", "video/opt/autoscroll", "F12"));
	map.emplace("video/subtitles_provider/cycle", agi::hotkey::Combo("GacUI", "video/subtitles_provider/cycle", "F5"));
	hotkeys->SetHotkeyMap(map);
	Require(hotkeys->ScanExact("GacUI", "F12") == "video/opt/autoscroll" && hotkeys->ScanExact("GacUI", "F5") == "video/subtitles_provider/cycle",
			"VIDEO04 option guards did not install their genuine shared custom bindings");
	std::ofstream evidence("video-option-command-guards.tsv");
	evidence << "stage\tautoinitial\tautoactual\tproviderinitial\tprovideractual\tloaded\topening\tsource_generation\trenderer_revision\trequested_frame\trevision\n";
	auto record = [&](char const *stage, bool sync, std::string const& provider) {
		auto const& state = Video().Snapshot();
		evidence << stage << '\t' << sync << '\t' << OPT_GET("Video/Subtitle Sync")->GetBool() << '\t' << provider << '\t' << OPT_GET("Subtitle/Provider")->GetString()
				 << '\t' << state.loaded << '\t' << state.opening << '\t' << state.source_generation << '\t' << state.subtitle_renderer_revision
				 << '\t' << state.requested_frame << '\t' << document.Revision() << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 option guard evidence failed or its original deadline expired");
	};
	std::ofstream steps("video-option-command-steps.tsv");
	steps << "stage\tstep\tcommand\tfocus_kind\tmedia_context\tbinding_context\tmedusa_gate\texpected_sync\tactual_sync\texpected_provider\tactual_provider\tauto_exists\tauto_enabled\tauto_checked\tcycle_exists\tcycle_enabled\tcycle_checked\trevision\tcommitted_revision\tactive_row\tactive_id\tselected_rows\tmodified\tcan_undo\tcan_redo\tloaded\topening\tsource_generation\trenderer_revision\trequested_frame\tdecode_call_count\tdecode_frames\taudio_start_count\taudio_starts\taudio_generation\taudio_playback_id\tplayback_phase\n";
	auto record_step = [&](char const *stage, char const *step, char const *command, bool expected_sync, std::string const& expected_provider) {
		auto const focus = GetKeyboardFocus(*window, Editor().GetGrid());
		auto const media_context = Commands().KeyboardContext();
		auto const autoscroll = Commands().QueryCommand("video/opt/autoscroll");
		auto const cycle = Commands().QueryCommand("video/subtitles_provider/cycle");
		auto const video = Video().Snapshot();
		auto const audio = Audio().Snapshot();
		auto const calls = decode->Calls();
		auto const starts = player->Starts();
		std::string selected_rows, decode_frames, audio_starts;
		for (auto row : document.SelectedRows()) {
			if (!selected_rows.empty()) selected_rows += ',';
			selected_rows += std::to_string(row);
		}
		for (auto frame : calls) {
			if (!decode_frames.empty()) decode_frames += ',';
			decode_frames += std::to_string(frame);
		}
		for (auto const& [start, count] : starts) {
			if (!audio_starts.empty()) audio_starts += ',';
			audio_starts += std::to_string(start);
			audio_starts += ':';
			audio_starts += std::to_string(count);
		}
		steps << stage << '\t' << step << '\t' << command << '\t' << static_cast<int>(focus) << '\t' << media_context << "\tGacUI\t"
			  << OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool() << '\t' << expected_sync << '\t' << OPT_GET("Video/Subtitle Sync")->GetBool()
			  << '\t' << expected_provider << '\t' << OPT_GET("Subtitle/Provider")->GetString() << '\t' << autoscroll.exists << '\t' << autoscroll.enabled << '\t' << autoscroll.checked
			  << '\t' << cycle.exists << '\t' << cycle.enabled << '\t' << cycle.checked << '\t' << document.Revision() << '\t' << document.CommittedRevision()
			  << '\t' << document.ActiveRow() << '\t' << (document.ActiveLine() ? document.ActiveLine()->Id : -1) << '\t' << selected_rows
			  << '\t' << document.IsModified() << '\t' << document.CanUndo() << '\t' << document.CanRedo() << '\t' << video.loaded << '\t' << video.opening
			  << '\t' << video.source_generation << '\t' << video.subtitle_renderer_revision << '\t' << video.requested_frame << '\t' << calls.size() << '\t' << decode_frames
			  << '\t' << starts.size() << '\t' << audio_starts << '\t' << audio.source_generation << '\t' << audio.playback_id << '\t' << static_cast<int>(workspace->Playback().Snapshot().phase)
			  << '\n'
			  << std::flush;
		Require(static_cast<bool>(steps) && Clock::now() < deadline, "VIDEO04 option step evidence failed or its original deadline expired");
	};
	auto operate = [&](char const *stage) {
		auto const before = State();
		auto const committed = document.CommittedRevision();
		bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto const video = Video().Snapshot();
		auto const starts = player->Starts();
		bool const sync = OPT_GET("Video/Subtitle Sync")->GetBool();
		auto const provider = OPT_GET("Subtitle/Provider")->GetString();
		auto const found = std::ranges::find(providers, provider);
		auto const index = static_cast<std::size_t>(found - providers.begin());
		auto const expected = providers.at(found == providers.end() || index + 1 == providers.size() ? 0 : index + 1);
		for (auto const *name : {"video/opt/autoscroll", "video/subtitles_provider/cycle"}) {
			auto const command = Commands().QueryCommand(name);
			Require(command.exists && command.enabled, "VIDEO04 source opening/failure incorrectly disabled a source-independent option command");
		}
		record_step(stage, "before-focus", "", sync, provider);
		Focus(Editor().GetGrid());
		record_step(stage, "after-focus", "", sync, provider);
		Key(L"!KeyPress:F12");
		record_step(stage, "after-F12", "video/opt/autoscroll", !sync, provider);
		Require(OPT_GET("Video/Subtitle Sync")->GetBool() == !sync && Commands().QueryCommand("video/opt/autoscroll").checked == !sync,
				"VIDEO04 native F12 did not toggle the shared autoscroll option and checked state");
		Require(OPT_GET("Subtitle/Provider")->GetString() == provider, "VIDEO04 native F12 unexpectedly changed the subtitle provider");
		Key(L"!KeyPress:F5");
		record_step(stage, "after-F5", "video/subtitles_provider/cycle", !sync, expected);
		Require(OPT_GET("Subtitle/Provider")->GetString() == expected, "VIDEO04 native F5 did not select the independently expected next subtitle provider");
		Require(OPT_GET("Video/Subtitle Sync")->GetBool() == !sync && Commands().QueryCommand("video/opt/autoscroll").checked == !sync,
				"VIDEO04 native F5 unexpectedly changed the autoscroll option or checked state");
		Require(OPT_GET("Video/Subtitle Sync")->GetBool() == !sync && Commands().QueryCommand("video/opt/autoscroll").checked == !sync &&
					OPT_GET("Subtitle/Provider")->GetString() == expected && State() == before && document.CommittedRevision() == committed &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().loaded == video.loaded && Video().Snapshot().opening == video.opening &&
					Video().Snapshot().source_generation == video.source_generation && Video().Snapshot().requested_frame == video.requested_frame && player->Starts() == starts,
				"VIDEO04 source-independent native options failed or replaced document/source authority");
		record(stage, sync, provider);
	};
	auto native_key = [&](UINT key, bool repeat) {
		smoke::RequireIsolatedKeyDesktop();
		auto handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto const scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
		SendMessageW(handle, WM_KEYDOWN, key, static_cast<LPARAM>(1u | (scan << 16) | (repeat ? (1u << 30) : 0u)));
		SendMessageW(handle, WM_KEYUP, key, static_cast<LPARAM>(1u | (scan << 16) | (1u << 30) | (1u << 31)));
	};
	auto blocked = [&](char const *stage, bool repeat) {
		auto const before = State();
		auto const video = Video().Snapshot();
		auto const calls = decode->Calls();
		auto const starts = player->Starts();
		bool const sync = OPT_GET("Video/Subtitle Sync")->GetBool();
		auto const provider = OPT_GET("Subtitle/Provider")->GetString();
		record_step(stage, "baseline", "", sync, provider);
		auto verify_unchanged = [&] {
			Require(OPT_GET("Video/Subtitle Sync")->GetBool() == sync && OPT_GET("Subtitle/Provider")->GetString() == provider && State() == before &&
						Video().Snapshot().source_generation == video.source_generation && Video().Snapshot().subtitle_renderer_revision == video.subtitle_renderer_revision &&
						Video().Snapshot().requested_frame == video.requested_frame && decode->Calls() == calls && player->Starts() == starts,
					"VIDEO04 repeated or modal native option command changed preference, source, document or transport");
		};
		for (auto const *name : {"video/opt/autoscroll", "video/subtitles_provider/cycle"}) {
			auto const command = Commands().QueryCommand(name);
			Require(command.exists && command.enabled == repeat && Commands().Execute(name, repeat), "VIDEO04 modal/repeat command was missing or escaped its guard");
			record_step(stage, "after-direct-Execute", name, sync, provider);
			verify_unchanged();
		}
		native_key(VK_F12, repeat);
		record_step(stage, "after-native-F12", "video/opt/autoscroll", sync, provider);
		verify_unchanged();
		native_key(VK_F5, repeat);
		record_step(stage, "after-native-F5", "video/subtitles_provider/cycle", sync, provider);
		verify_unchanged();
		record(stage, sync, provider);
	};
	operate("no-source");
	blocked("repeat-without-source", true);
	dialogs->path = "broken.video";
	Require(Commands().Execute("video/open"), "VIDEO04 failed-first-open fixture could not start");
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	Require(!Video().Snapshot().loaded && !Video().Snapshot().last_open.error.empty(), "VIDEO04 failed-first-open fixture did not fail");
	operate("failed-first-open");
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "VIDEO04 pending-first-open fixture could not start");
	open_gate->WaitEntered();
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(Video().Snapshot().opening && !Video().Snapshot().loaded, "VIDEO04 first open did not remain pending");
	operate("pending-first-open");
	Require(Commands().Execute("gacui/video/cancel-open"), "VIDEO04 initial open cancellation route is unavailable");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	OpenVideo(deadline);
	OpenAudio(deadline);
	Require(Video().Snapshot().subtitles_provider == OPT_GET("Subtitle/Provider")->GetString(), "VIDEO04 next accepted source did not adopt the configured provider");
	blocked("repeat-with-loaded-source", true);
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "VIDEO04 could not create its real modal fixture");
	auto *dialog = Editor().GetPasteOverDialog();
	Require(dialog && dialog->IsOpen() && Editor().CommandsBlocked(), "VIDEO04 modal fixture did not own command authority");
	blocked("modal-open", false);
	smoke::OwnedKeyIo modal_io(*dialog->GetWindow());
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	Click(modal_io, dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
	DrainClose(*dialog->GetWindow());
	Require(Editor().CommandsBlocked(), "VIDEO04 modal fixture lost its deferred completion boundary");
	blocked("modal-pending-completion", false);
	queue.Flush();
	Require(!Editor().CommandsBlocked(), "VIDEO04 modal fixture did not retire");
	open_gate->Rearm();
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "VIDEO04 pending-replacement fixture could not start");
	open_gate->WaitEntered();
	auto const retained_generation = Video().Snapshot().source_generation;
	Require(Video().Snapshot().opening && Video().Snapshot().loaded, "VIDEO04 replacement did not retain its accepted source");
	operate("pending-replacement-open");
	auto const expected_provider = OPT_GET("Subtitle/Provider")->GetString();
	Require(Commands().Execute("gacui/video/cancel-open"), "VIDEO04 replacement cancellation route is unavailable");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	WaitFrame(0, deadline);
	Draw(0);
	Require(Video().Snapshot().source_generation == retained_generation && Video().Snapshot().subtitles_provider == expected_provider &&
				Video().Snapshot().subtitles_ready && Video().Snapshot().subtitles_error.empty() && Video().IsCurrentFrameDrawn(),
			"VIDEO04 cancellation lost the retained source's new provider or accepted a stale renderer");
	record("replacement-cancel-current-provider-drawn", OPT_GET("Video/Subtitle Sync")->GetBool(), expected_provider);
	steps.close();
	Require(static_cast<bool>(steps) && Clock::now() < deadline, "VIDEO04 option step evidence did not close within its original deadline");
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "VIDEO04 option guards did not finish within their original deadline");
	Pass("MediaVideoOptionCommandsRespectRepeatModalPendingAndSourceGuards");
}
GuiGraphicsComposition *MediaSmoke::PrepareHelpTarget(GuiWindow& host, ResolveControl const& resolve, Clock::time_point deadline, bool enabled, VisualRail const *rail) {
	auto *native = host.GetNativeWindow();
	Require(native && host.GetOpening() && native->IsVisible(), "UI09 input host has no visible native window");
	auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
	auto require_host = [&] {
		Require(Clock::now() < deadline, "UI09 native target preparation exceeded its original total deadline");
		Require(host.GetNativeWindow() == native && host.GetOpening() && native->IsVisible() &&
					windows::GetWindowsForm(native)->GetWindowHandle() == handle,
				"UI09 input host changed during target preparation");
	};
	auto resolve_target = [&] {
		require_host();
		auto *control = resolve();
		Require(control, "UI09 native target is missing");
		return control;
	};
	auto record_target = [&](char const *stage, GuiControl *control) {
		auto *composition = control->GetBoundsComposition();
		auto const bounds = composition->GetGlobalBounds();
		auto const client = host.GetClientSize();
		std::ofstream evidence("small-commands-click-targets.tsv", std::ios::app);
		evidence << "phase=" << phase << "\tstage=" << stage
				 << "\thost=" << reinterpret_cast<std::uintptr_t>(&host) << "\thwnd=" << reinterpret_cast<std::uintptr_t>(handle)
				 << "\tcontrol=" << reinterpret_cast<std::uintptr_t>(control) << "\tcaption=" << FromGac(control->GetText())
				 << "\tcontrol_host=" << reinterpret_cast<std::uintptr_t>(control->GetRelatedControlHost())
				 << "\tcomposition_host=" << reinterpret_cast<std::uintptr_t>(composition->GetRelatedControlHost())
				 << "\tvisible=" << control->GetVisible() << "\tenabled=" << control->GetEnabled()
				 << "\texpected_enabled=" << enabled << "\tx1=" << bounds.x1 << "\ty1=" << bounds.y1
				 << "\tx2=" << bounds.x2 << "\ty2=" << bounds.y2 << "\tclient_width=" << client.x << "\tclient_height=" << client.y;
		auto const first = native->Convert(Point(bounds.x1, bounds.y1)), last = native->Convert(Point(bounds.x2, bounds.y2));
		auto const native_client = native->GetClientSize();
		evidence << "\tnative_visible=" << native->IsVisible() << "\tnative_x1=" << first.x.value << "\tnative_y1=" << first.y.value
				 << "\tnative_x2=" << last.x.value << "\tnative_y2=" << last.y.value
				 << "\tnative_width=" << native_client.x.value << "\tnative_height=" << native_client.y.value;
		if (rail) {
			auto const viewport = rail->scroll.TypedControlTemplateObject(true)->GetContainerComposition()->GetGlobalBounds();
			evidence << "\tdpi=" << GetDpiForWindow(handle) << "\trail_view_y=" << rail->scroll.GetViewPosition().y << "\trail_viewport="
					 << viewport.x1 << ',' << viewport.y1 << ',' << viewport.x2 << ',' << viewport.y2;
		}
		evidence << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence), "Cannot retain the actual native click target state");
	};
	auto settle_layout = [&] {
		require_host();
		if (http)
			CalculateOwnedHostLayout(host);
		else
			host.ForceCalculateSizeImmediately();
		require_host();
		smoke::FlushOwnedWindowTasks(host, smoke::RequireIsolatedKeyDesktop, deadline);
		return resolve_target();
	};
	record_target("before-layout", resolve_target());
	auto *control = settle_layout();
	record_target("after-layout-tasks", control);
	if (rail) {
		auto rail_viewport = [&](GuiControl *target) {
			Require(rail->scroll.GetRelatedControlHost() == &host && rail->image.GetRelatedControlHost() == &host && target->GetRelatedControlHost() == &host,
					"UI09 visual rail and target do not belong to the same input host");
			auto *viewport = rail->scroll.TypedControlTemplateObject(true)->GetContainerComposition();
			auto *ancestor = target->GetBoundsComposition()->GetParent();
			while (ancestor && ancestor != viewport)
				ancestor = ancestor->GetParent();
			Require(ancestor, "UI09 visual target is outside its owning rail viewport");
			return viewport;
		};
		auto const clip = rail_viewport(control)->GetGlobalBounds();
		auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto const current = rail->scroll.GetViewPosition();
		auto position = current;
		if (bounds.y1 < clip.y1)
			position.y += bounds.y1 - clip.y1;
		else if (bounds.y2 > clip.y2)
			position.y += bounds.y2 - clip.y2;
		if (position != current) {
			require_host();
			auto const image_position = rail->image.GetViewPosition();
			rail->scroll.SetViewPosition(position);
			control = settle_layout();
			rail_viewport(control);
			Require(rail->image.GetViewPosition() == image_position, "Revealing the visual tool moved the video image scroll");
			record_target("after-rail-reveal", control);
		}
	}
	auto *composition = control->GetBoundsComposition();
	auto const bounds = composition->GetGlobalBounds();
	auto const client = host.GetClientSize();
	auto const first = native->Convert(Point(bounds.x1, bounds.y1));
	auto const last = native->Convert(Point(bounds.x2, bounds.y2));
	auto const native_client = native->GetClientSize();
	Require(first.x.value >= 0 && first.y.value >= 0 && last.x.value <= native_client.x.value && last.y.value <= native_client.y.value,
			"UI09 complete target bounds are clipped by the actual native client");
	Require(control->GetRelatedControlHost() == &host && composition->GetRelatedControlHost() == &host &&
				control->GetVisible() && composition->GetEventuallyVisible() && control->GetEnabled() == enabled &&
				bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y,
			"UI09 native target has the wrong owner, enabled state or complete client bounds");
	for (auto *parent = composition->GetParent(); parent; parent = parent->GetParent()) {
		auto const area = parent->GetGlobalBounds();
		if (bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2)
			continue;
		std::ostringstream reason;
		reason << "UI09 native target is clipped by an ancestor: target=(" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
			   << ") ancestor=(" << area.x1 << ',' << area.y1 << ',' << area.x2 << ',' << area.y2 << ')';
		for (auto *owner = control->GetParent(); owner; owner = owner->GetParent()) {
			auto *scroll = dynamic_cast<GuiScrollContainer *>(owner);
			if (scroll && parent == scroll->TypedControlTemplateObject(true)->GetContainerComposition()) {
				reason << " (scroll viewport, view_y=" << scroll->GetViewPosition().y
					   << ", content_height=" << scroll->GetContainerComposition()->GetGlobalBounds().Height() << ')';
				break;
			}
		}
		throw std::runtime_error(reason.str());
	}
	require_host();
	return composition;
}

void MediaSmoke::HelpClick(GuiWindow& host, GuiControl *control, Clock::time_point deadline, bool enabled, bool hover) {
	HelpClick(host, [control] { return control; }, deadline, nullptr, enabled, hover);
}

void MediaSmoke::HelpClick(GuiWindow& host, ResolveControl const& resolve, Clock::time_point deadline, VisualRail const *rail, bool enabled, bool hover) {
	auto *composition = PrepareHelpTarget(host, resolve, deadline, enabled, rail);
	auto const action = hover ? L"!MouseMove:" : L"!LeftClick:";
	if (http)
		HttpInput(host, action, composition, std::nullopt, deadline);
	else {
		auto const bounds = composition->GetGlobalBounds();
		smoke::OwnedKeyIo input(host);
		input.Run(vl::WString(action) + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	}
	Require(Clock::now() < deadline, "UI09 native input exceeded its original total deadline");
}

void MediaSmoke::HelpLeaf(GuiWindow& host, WorkspaceMediaCommands& commands, std::string const& command, Clock::time_point deadline) {
	auto *root = commands.GetHelpMenuButton();
	HelpClick(host, root, deadline);
	auto *popup = root->GetToolstripSubMenu();
	Require(root->GetSubMenuOpening() && popup && popup->GetOpening() && popup->GetNativeWindow() &&
				popup->GetNativeWindow() != host.GetNativeWindow() && popup->GetNativeWindow()->GetParent() == host.GetNativeWindow(),
			"UI09 Help menu did not open its distinct native owner popup");
	auto *leaf = commands.GetMenuItem(command);
	Require(leaf && leaf->GetRelatedControlHost() == popup, "UI09 command is not bound to its actual Help popup leaf");
	HelpClick(*popup, leaf, deadline);
	DrainClose(*popup);
	Require(!root->GetSubMenuOpening() && !popup->GetOpening() && Clock::now() < deadline,
			"UI09 Help leaf did not finish its real popup close within the scenario deadline");
}

void MediaSmoke::HelpLeaf(std::string const& command, Clock::time_point deadline) {
	HelpLeaf(*window, Commands(), command, deadline);
}

void MediaSmoke::HelpCommands() {
	auto const deadline = Clock::now() + std::chrono::seconds(15);
	auto const previous_clipboard_text = clipboard->text;
	clipboard->text = "first replacement\nsecond replacement";
	auto restore_clipboard = agi::make_scope_exit([&] { clipboard->text = previous_clipboard_text; });
	Reset(false, false, true);
	document.Load("editor-menu.ass");
	Require(document.RowCount() == 3 && document.ApplyVisualSelection({0, 2}, 0), "UI09 multilingual multi-row selection fixture was not established");
	OpenVideo(deadline);
	OpenAudio(deadline);
	Editor().GetTextEditor()->SetText(LR"({\alpha&HFF&}draft body)");
	document.EndTextEdit();
	Require(document.ApplyText("UI09 redo branch"), "UI09 could not establish a separate redo transaction");
	document.EndTextEdit();
	Require(document.Undo(), "UI09 could not retain an undo and redo history branch");
	Draft();
	WaitFrame(Video().Snapshot().requested_frame, deadline);
	Draw(Video().Snapshot().displayed_frame);
	Require(document.CanUndo() && document.CanRedo() && Editor().HasDraft(), "UI09 fixture lacks simultaneous undo, redo and an unapplied timing draft");
	std::ofstream defaults_file("help-default-hotkeys.json");
	defaults_file << EditorHotkeyDefaults();
	defaults_file.close();
	Require(static_cast<bool>(defaults_file), "UI09 could not write the real shared hotkey defaults");
	auto defaults = LoadEditorHotkeys("help-default-hotkeys.json", *config::opt);
	hotkeys->SetHotkeyMap(defaults->GetHotkeyMap());
	Require(hotkeys->ScanExact("Default", "F1") == "help/contents", "UI09 did not install the real shared Default F1 binding");
	std::vector<std::string> launched;
	Commands().SetExternalUrlLauncher([&](std::string const& url) { launched.push_back(url); });
	auto restore_launcher = agi::make_scope_exit([&] { Commands().SetExternalUrlLauncher({}); });
	auto event_data = [&] {
		std::vector<std::tuple<int, std::string, std::vector<uint32_t>>> result;
		for (auto const& line : document.ReadOnlyFile()->Events)
			result.emplace_back(line.Id, line.GetEntryData(), line.ExtradataIds.get());
		return result;
	};
	auto const events = event_data();
	auto const before = State();
	auto const committed = document.CommittedRevision();
	auto const path = document.Path();
	auto const anchor = document.AnchorRow();
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto const video = Video().Snapshot();
	auto const audio = Audio().Snapshot();
	auto const surface = Video().DebugSurfaceSnapshot();
	auto const starts = player->Starts();
	auto const calls = decode->Calls();
	std::ofstream evidence("help-commands.tsv");
	evidence << "stage\tcommand\tlabel\turl\tlaunch_count\trevision\tcommitted_revision\tactive_id\tselected_count\tundo\tredo\tvideo_generation\taudio_generation\n";
	auto unchanged = [&](char const *stage) {
		CheckDraft(before);
		Require(event_data() == events && document.CommittedRevision() == committed && document.Path() == path && document.AnchorRow() == anchor &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
				"UI09 Help action changed complete Events, committed history, document identity or selection anchor");
		auto const& actual_video = Video().Snapshot();
		auto const& actual_audio = Audio().Snapshot();
		auto const actual_surface = Video().DebugSurfaceSnapshot();
		Require(actual_video.loaded && !actual_video.opening && !actual_video.frame_pending && !actual_video.subtitles_pending &&
					actual_video.path == video.path && actual_video.source_generation == video.source_generation && actual_video.open_revision == video.open_revision &&
					actual_video.requested_frame == video.requested_frame && actual_video.displayed_frame == video.displayed_frame && actual_video.frame_revision == video.frame_revision &&
					actual_video.subtitle_renderer_revision == video.subtitle_renderer_revision && actual_surface.drawn_frame_number == surface.drawn_frame_number &&
					actual_surface.upload_revision == surface.upload_revision && actual_surface.drawn_revision == surface.drawn_revision && Video().IsCurrentFrameDrawn() &&
					actual_audio.loaded && !actual_audio.opening && !actual_audio.starting && !actual_audio.stopping && !actual_audio.playing &&
					actual_audio.path == audio.path && actual_audio.source_generation == audio.source_generation && actual_audio.open_revision == audio.open_revision &&
					actual_audio.playback_id == audio.playback_id && actual_audio.current_sample == audio.current_sample && actual_audio.range_start_sample == audio.range_start_sample &&
					actual_audio.range_end_sample == audio.range_end_sample && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped &&
					player->Starts() == starts && decode->Calls() == calls,
				"UI09 Help action changed accepted/drawn media identity, playback state or performed media work");
		evidence << stage << "\t-\t-\t-\t" << launched.size() << '\t' << document.Revision() << '\t' << committed << '\t' << document.ActiveLine()->Id
				 << '\t' << document.SelectedRows().size() << '\t' << undo << '\t' << redo << '\t' << actual_video.source_generation << '\t' << actual_audio.source_generation << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence) && Clock::now() < deadline, "UI09 evidence failed or the original scenario deadline expired");
	};
	auto *root = Commands().GetHelpMenuButton();
	HelpClick(*window, root, deadline);
	auto *popup = root->GetToolstripSubMenu();
	Require(root->GetSubMenuOpening() && popup && popup->GetOpening(), "UI09 Help inventory has no real open popup");
	std::vector<vl::WString> order;
	for (auto *control : popup->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		order.emplace_back(item ? item->GetText() : L"|");
	}
	Require(order == std::vector<vl::WString>{L"Contents", L"Changelog", L"Visual Typesetting", L"|", L"Website", L"Bug Tracker...", L"|", L"Check for Updates...", L"About...", L"Log window"},
			"UI09 Help popup changed exact leaf order, labels or separators");
	auto const captions = Editor().GetCommandCatalog();
	for (auto const& link : HelpLinks) {
		auto *item = Commands().GetMenuItem(link.command);
		auto const state = Commands().QueryCommand(link.command);
		Require(item && item->GetRelatedControlHost() == popup && item->GetEnabled() && item->GetText() == link.label &&
					state.exists && state.enabled && captions.at(link.command).label == FromGac(link.label),
				"UI09 Help command lost its exact native leaf, enabled query, label or command caption");
	}
	for (auto *control : popup->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		if (item && item->GetText() == L"Check for Updates...") {
			HelpClick(*popup, item, deadline, false);
			Require(root->GetSubMenuOpening() && launched.empty(), "UI09 unavailable Help operation closed its popup or launched a URL");
		}
	}
	smoke::CaptureWindow(*popup, "help-default-menu.bmp");
	root->SetSubMenuOpening(false);
	DrainClose(*popup);
	for (auto const& link : HelpLinks) {
		auto const count = launched.size();
		HelpLeaf(link.command, deadline);
		Require(launched.size() == count + 1 && launched.back() == link.url && Editor().GetStatusLabel(2)->GetText() == link.label,
				"UI09 native Help leaf did not launch its one exact URL or publish its exact command caption");
		evidence << "native-leaf\t" << link.command << '\t' << FromGac(link.label) << '\t' << launched.back() << '\t' << launched.size() << '\n';
		unchanged("native-leaf");
	}
	Focus(Editor().GetGrid());
	auto const prior_manager_calls = previous->calls;
	auto const before_f1 = launched.size();
	Key(L"!KeyPress:F1");
	Require(launched.size() == before_f1 + 1 && launched.back() == "https://mirimirim.github.io/aegisite/docs" && previous->calls == prior_manager_calls &&
				Editor().GetStatusLabel(2)->GetText() == L"Contents",
			"UI09 real Default F1 did not route once to Contents before the previous manager");
	unchanged("native-default-f1");
	Pass("MediaUi09NativeHelpUrlsAndDefaultF1PreserveDraftHistoryAndMedia");
	auto const accepted = launched;
	for (auto const& link : HelpLinks)
		Require(Commands().Execute(link.command, true), "UI09 repeat of a known Help command was not consumed");
	Require(Direct(VKEY::KEY_F1, false, false, true) && launched == accepted && previous->calls == prior_manager_calls,
			"UI09 repeated F1 leaked to the previous manager or relaunched external Help");
	unchanged("repeat-consumed");
	auto blocked = [&](char const *stage) {
		for (auto const& link : HelpLinks) {
			auto const state = Commands().QueryCommand(link.command);
			Require(state.exists && !state.enabled && Commands().Execute(link.command), "UI09 modal authority did not disable and consume a known Help command");
		}
		Require(Direct(VKEY::KEY_F1) && launched == accepted && previous->calls == prior_manager_calls, "UI09 modal Help dispatch launched or fell through");
		unchanged(stage);
	};
	HelpLeaf("app/about", deadline);
	auto *about = Commands().GetAboutDialog();
	Require(about && about->IsOpen() && !window->GetEnabled() && about->GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow(),
			"UI09 About did not acquire the real native modal owner");
	blocked("about-owned");
	HelpClick(*about->GetWindow(), about->GetAcceptButton(), deadline);
	DrainClose(*about->GetWindow());
	smoke::FlushOwnedWindowTasks(*window);
	Require(!about->IsOpen() && window->GetEnabled(), "UI09 About completion did not release its owner");
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "UI09 could not open the existing Paste Over modal");
	auto *modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen() && !window->GetEnabled() && Editor().CommandsBlocked(), "UI09 editor modal did not acquire its owner");
	blocked("editor-modal-owned");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	Require(modal->IsOpen() && window->GetEnabled() && Editor().CommandsBlocked(), "UI09 editor modal did not retain pending completion authority");
	blocked("editor-modal-pending");
	queue.Flush();
	Require(!modal->IsOpen() && !Editor().CommandsBlocked(), "UI09 editor modal completion did not retire");
	unchanged("modal-retired");
	auto const errors_before = errors.size();
	std::vector<std::string> failed_attempts;
	Commands().SetExternalUrlLauncher([&](std::string const& url) {
		failed_attempts.push_back(url);
		throw std::runtime_error("Controlled UI09 URL launcher failure");
	});
	HelpLeaf("help/bugs", deadline);
	Require(failed_attempts == std::vector<std::string>{"https://github.com/AmusementClub/Aegisub/issues"} && launched == accepted &&
				errors.size() == errors_before + 1 && errors.back() == phase + ": Controlled UI09 URL launcher failure",
			"UI09 launcher failure was retried, escaped the existing error sink or lost its exact attempted URL");
	unchanged("launcher-error-reported");
	evidence << "reported-error\thelp/bugs\tBug Tracker...\t" << failed_attempts.front() << '\t' << errors.back() << '\n';
	evidence.close();
	Require(static_cast<bool>(evidence) && Clock::now() < deadline, "UI09 evidence close or total scenario deadline failed");
	errors.pop_back();
	Pass("MediaUi09HelpRepeatModalPendingAndLauncherErrorsPreserveState");
}

void MediaSmoke::HelpWithoutDocument() {
	auto const deadline = Clock::now() + std::chrono::seconds(15);
	SubtitleDocument local_document;
	SubtitleLoader local_loader;
	auto local_player = std::make_shared<PlayerControl>();
	auto local_decode = std::make_shared<DecodeControl>();
	std::vector<std::string> launched;
	auto local_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	local_window->SetClientSize(Size(1100, 1040));
	auto local_workspace = std::make_unique<WorkspaceWindow>(*local_window, local_document, local_loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(phase + ": " + Describe(error)); }, [](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(); }, [control = local_player](agi::AudioProvider *provider) { return std::make_unique<SilentPlayer>(provider, control); }, [control = local_decode](auto const&, auto, auto const&) { return std::make_unique<ColoredVideo>(control); }, PlaybackClock{}, std::make_shared<ManualTimers>(), clipboard, hotkeys);
	auto destroy_workspace = agi::make_scope_exit([&] {
		local_loader.CancelAndWait();
		local_workspace.reset();
		queue.Flush();
		local_window.reset();
	});
	local_window->ShowDeactivated();
	local_window->ForceCalculateSizeImmediately();
	auto& local_commands = local_workspace->MediaCommands();
	auto& local_editor = local_workspace->Editor();
	auto& local_video = local_workspace->Video();
	auto& local_audio = local_workspace->Audio();
	Require(!local_document.HasDocument() && local_document.RowCount() == 0 && !local_document.ActiveLine() && local_document.SelectedRows().empty(), "UI09 no-document fixture retained subtitle state");
	auto const revision = local_document.Revision(), committed = local_document.CommittedRevision();
	local_commands.SetExternalUrlLauncher([&](std::string const& url) { launched.push_back(url); });
	auto restore_launcher = agi::make_scope_exit([&] { local_commands.SetExternalUrlLauncher({}); });
	std::ofstream evidence("help-no-document.tsv");
	evidence << "command\turl\tlaunch_count\trevision\tcommitted_revision\n";
	for (auto const& link : HelpLinks) {
		auto const state = local_commands.QueryCommand(link.command);
		Require(state.exists && state.enabled, "UI09 external Help incorrectly requires a loaded subtitle document");
		auto const count = launched.size();
		HelpLeaf(*local_window, local_commands, link.command, deadline);
		Require(launched.size() == count + 1 && launched.back() == link.url && local_editor.GetStatusLabel(2)->GetText() == link.label &&
					!local_document.HasDocument() && local_document.RowCount() == 0 && !local_document.ActiveLine() && local_document.SelectedRows().empty() &&
					local_document.Revision() == revision && local_document.CommittedRevision() == committed && !local_document.CanUndo() && !local_document.CanRedo() &&
					!local_document.IsModified() && !local_editor.HasDraft() && !local_video.Snapshot().loaded && !local_audio.Snapshot().loaded &&
					local_player->Starts().empty() && local_decode->Calls().empty(),
				"UI09 no-document native Help launch mutated empty document/history/media or launched the wrong number or URL");
		evidence << link.command << '\t' << launched.back() << '\t' << launched.size() << '\t' << revision << '\t' << committed << '\n'
				 << std::flush;
		Require(static_cast<bool>(evidence) && Clock::now() < deadline, "UI09 no-document evidence or original total deadline failed");
	}
	evidence.close();
	Require(static_cast<bool>(evidence), "UI09 no-document evidence could not close");
	Pass("MediaUi09NativeHelpRemainsAvailableWithoutDocument");
}

void MediaSmoke::NativeMenus() {
	Reset(false, false);
	queue.Until([&] {
		auto const& rows = workspace->GetAutomationMenuRows();
		return workspace->IsAutomationInitialized() && rows.size() == 4 && rows[0].id == "am/manager" && rows[1].id == "am/reload" && rows[2].id == "am/debug/toggle" && rows[3].id.empty() && rows[0].enabled && rows[1].enabled && rows[2].enabled && !rows[3].enabled;
	});
	auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
	Require(bar && bar->GetToolstripItems().Count() == 9, "Workspace did not expose all nine wx top-level menus");
	std::array names{L"File", L"Edit", L"Subtitle", L"Timing", L"Video", L"Audio", L"Automation", L"View", L"Help"};
	std::array access_keys{L"F", L"E", L"S", L"T", L"V", L"A", L"U", L"W", L"H"};
	for (std::size_t i = 0; i < names.size(); ++i) {
		auto *menu = dynamic_cast<GuiToolstripButton *>(bar->GetToolstripItems().Get(static_cast<vl::vint>(i)));
		Require(menu && menu->GetText() == names[i] && menu->GetAlt() == access_keys[i],
				"Top-level menu order or access key differs from wx");
	}
	auto const before_unimplemented = State();
	auto *automation = dynamic_cast<GuiToolstripButton *>(bar->GetToolstripItems().Get(6));
	Require(automation->GetEnabled(), "Empty Automation host hid its management menu");
	Click(automation);
	auto *automation_popup = automation->GetToolstripSubMenu();
	Require(automation->GetSubMenuOpening() && automation_popup->GetOpening() && State() == before_unimplemented,
			"Native Automation management menu did not open without changing the document");
	automation_popup->ForceCalculateSizeImmediately();
	std::array automation_labels{L"Automation Manager...", L"Reload All Scripts", L"Live Debug: Disabled", L"No automation macros loaded"};
	std::array automation_enabled{true, true, true, false};
	std::size_t automation_index = 0;
	smoke::OwnedKeyIo automation_io(*automation_popup);
	std::vector<GuiToolstripButton *> automation_buttons;
	std::function<void(GuiControl *)> collect_automation_buttons = [&](GuiControl *control) {
		if (auto *item = dynamic_cast<GuiToolstripButton *>(control))
			automation_buttons.push_back(item);
		for (vl::vint child = 0; child < control->GetChildrenCount(); ++child)
			collect_automation_buttons(control->GetChild(child));
	};
	collect_automation_buttons(automation_popup);
	std::ranges::sort(automation_buttons, [](auto *left, auto *right) {
		return left->GetBoundsComposition()->GetGlobalBounds().y1 < right->GetBoundsComposition()->GetGlobalBounds().y1;
	});
	for (auto *item : automation_buttons) {
		std::ofstream("automation-menu-state.txt", std::ios::app) << "Automation menu item " << automation_index << ": " << vl::wtoa(item->GetText()).Buffer()
																  << " enabled=" << item->GetEnabled() << '\n';
		Require(automation_index < automation_labels.size() && item->GetText() == automation_labels[automation_index] &&
					item->GetEnabled() == automation_enabled[automation_index],
				"Automation menu omitted, reordered or mis-enabled an empty-host operation");
		if (automation_index == 3) {
			Click(automation_io, item->GetBoundsComposition());
			Require(State() == before_unimplemented && automation->GetSubMenuOpening(), "Disabled empty-macro item executed or dismissed its popup");
		}
		++automation_index;
	}
	Require(automation_index == automation_labels.size(), "Automation menu did not expose its exact four empty-host operations");
	automation->SetSubMenuOpening(false);
	DrainClose(*automation_popup);
	Require(!automation->GetSubMenuOpening() && !automation_popup->GetOpening(), "Automation popup remained open before native owner commands");
	auto *help = dynamic_cast<GuiToolstripButton *>(bar->GetToolstripItems().Get(8));
	Click(help);
	auto *help_popup = help->GetToolstripSubMenu();
	Require(help->GetSubMenuOpening() && help_popup->GetOpening(), "Native Help click failed to open its owned popup");
	help_popup->ForceCalculateSizeImmediately();
	std::array help_labels{L"Contents", L"Changelog", L"Visual Typesetting", L"Website", L"Bug Tracker...",
						   L"Check for Updates...", L"About...", L"Log window"};
	std::size_t help_index = 0;
	smoke::OwnedKeyIo help_io(*help_popup);
	for (auto *control : help_popup->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		if (!item)
			continue;
		Require(help_index < help_labels.size() && item->GetText() == help_labels[help_index++],
				"Help menu omitted or reordered an operation");
		if (item->GetText() == L"About...") {
			Require(item == Commands().GetMenuItem("app/about") && item->GetEnabled(),
					"Help About lost its bound, enabled workspace command");
			continue;
		}
		if (item->GetText() == L"Log window") {
			Require(item == Commands().GetMenuItem("app/log") && item->GetEnabled(),
					"Help Log window lost its bound, enabled editor command");
			continue;
		}
		auto link = std::ranges::find_if(HelpLinks, [item](auto const& value) { return item->GetText() == value.label; });
		if (link != HelpLinks.end()) {
			Require(item == Commands().GetMenuItem(link->command) && item->GetEnabled(), "Help external URL lost its bound, enabled workspace command");
			continue;
		}
		Require(!item->GetEnabled(), "Help menu enabled an unavailable operation");
		Click(help_io, item->GetBoundsComposition());
		Require(State() == before_unimplemented && help->GetSubMenuOpening(),
				"Unavailable Help operation mutated the document or dismissed the popup");
	}
	Require(help_index == help_labels.size(), "Help menu did not contain all eight declared operations");
	help->SetSubMenuOpening(false);
	DrainClose(*help_popup);
	OpenMenu(true);
	auto const& audio_items = Commands().GetMenuButton(true)->GetToolstripSubMenu()->GetToolstripItems();
	Require(audio_items.Count() > 3 && audio_items.Get(1) == Commands().GetMenuItem("audio/open/video") &&
				audio_items.Get(2) == Commands().GetMenuItem("audio/save/clip") && audio_items.Get(3) == Commands().GetMenuItem("audio/close") &&
				Commands().GetMenuItem("audio/save/clip")->GetText() == L"Create audio clip" && !Commands().GetMenuItem("audio/save/clip")->GetEnabled(),
			"Audio clip export lost its unique shared-menu position or no-source guard");
	Require(Commands().GetMenuItem("audio/open")->GetEnabled() && !Commands().GetMenuItem("audio/close")->GetEnabled() && !Commands().GetMenuItem("audio/play/line")->GetEnabled() && !Commands().GetMenuItem("gacui/audio/cancel-open")->GetEnabled(), "Empty-source audio menu enabled unavailable actions");
	dialogs->path = "controlled.audio";
	auto opens = dialogs->opens;
	Leaf(true, "audio/open");
	queue.Until([&] { return Audio().Snapshot().loaded && !Audio().Snapshot().opening; });
	Require(dialogs->opens == opens + 1, "Native Open leaf did not execute once through its closing-popup boundary");
	OpenMenu(false);
	Require(Commands().GetMenuItem("video/open")->GetEnabled() && !Commands().GetMenuItem("video/detach")->GetEnabled() && !Commands().GetMenuItem("video/zoom/50")->GetEnabled() && !Commands().GetMenuItem("video/play") && !Commands().GetMenuItem("video/frame/next"), "Empty-source video menu enabled playback or stepping");
	dialogs->path = "controlled.video";
	opens = dialogs->opens;
	Leaf(false, "video/open");
	queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.frame_pending && !state.subtitles_pending; });
	smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); });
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
	VideoFocus();
	Key(L"!KeyPress:F6");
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
	Require(!Audio().Snapshot().loaded && !stale->GetEnabled(), "Closed audio did not immediately disable its XML menu command");
	stale->SetEnabled(true);
	auto starts = player->Starts();
	Leaf(true, "audio/play/line");
	Require(player->Starts() == starts && !Audio().Snapshot().starting && !Audio().Snapshot().loaded, "Stale enabled Audio leaf started a closed source");
	OpenMenu(true);
	Require(!stale->GetEnabled(), "Reopened menu did not refresh closed audio state");
	CloseMenu(true);
	OpenMenu(false);
	auto *zoom = Commands().GetMenuItem("video/zoom/50");
	Require(zoom->GetEnabled(), "Video stale-state fixture did not begin enabled");
	Video().Close();
	Require(!zoom->GetEnabled(), "Closed video did not immediately disable its XML zoom command");
	zoom->SetEnabled(true);
	auto calls = decode->Calls();
	auto const old_zoom = Video().GetZoom();
	Leaf(false, "video/zoom/50");
	Require(!Video().Snapshot().loaded && Video().GetZoom() == old_zoom && decode->Calls() == calls, "Stale enabled Video zoom leaf acted after source close");
	Require(Commands().Execute("video/frame/next") && decode->Calls() == calls && !Video().Snapshot().loaded,
			"Registered non-menu frame command decoded after source close");
	CheckDraft(before);
	Pass("MediaMenusOpenNativePopupsAndRecheckLiveState");
}
void MediaSmoke::CustomZoomInput() {
	Reset(true, true, true);
	auto const before = State();
	auto const generation = Video().Snapshot().source_generation;
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto unchanged = [&] {
		Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().source_generation == generation && Video().Snapshot().displayed_frame == 0 &&
					!Audio().Snapshot().playing && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
				"Native custom Video zoom changed subtitle state, source identity, frame or transport");
	};
	WorkspaceLayout *owner = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !owner; control = control->GetParent())
		owner = dynamic_cast<WorkspaceLayout *>(control);
	Require(owner, "Custom zoom acceptance has no generated workspace panel");
	auto const panel = owner->GetVideoPanelView();
	auto open_presets = [&] {
		window->ForceCalculateSizeImmediately();
		auto const bounds = panel.zoom->GetBoundsComposition()->GetGlobalBounds();
		Key(vl::WString(L"!LeftClick:") + vl::itow(bounds.x2 - 6) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		Require(panel.zoom->GetSubMenuOpening(), "Native zoom arrow did not open the actual preset popup");
		panel.zoom->GetSubMenu()->ForceCalculateSizeImmediately();
	};
	auto accept_preset = [&](int index, double value) {
		open_presets();
		Key(L"!KeyPress:Home");
		for (int step = 0; step < index; ++step)
			Key(L"!KeyPress:Down");
		Key(L"!KeyPress:Enter");
		DrainClose(*panel.zoom->GetSubMenu());
		Require(!panel.zoom->GetSubMenuOpening() && panel.zoom->GetSelectedIndex() == index && Video().GetZoom() == value &&
					panel.zoom->GetText() == panel.zoom_editor->GetText(),
				"Native preset list did not accept and synchronize Video zoom");
		Draw(0);
		unchanged();
	};
	accept_preset(15, 2.0);
	for (auto const& [text, value] : {std::pair{L"73%", .73}, {L"350%", 3.5}}) {
		auto trace_input = [&](char const *stage) {
			std::ofstream trace("video-menu-editable-input.tsv", std::ios::app);
			bool editor_focus = false;
			for (auto *composition = window->GetGraphicsHost()->GetFocusedComposition(); composition; composition = composition->GetParent())
				if (composition == panel.zoom_editor->GetBoundsComposition())
					editor_focus = true;
			trace << FromGac(text) << '\t' << stage << '\t' << Video().GetZoom() << '\t' << panel.zoom->GetSelectedIndex()
				  << '\t' << FromGac(panel.zoom->GetText()) << '\t' << FromGac(panel.zoom_editor->GetText()) << '\t' << editor_focus
				  << '\t' << panel.zoom->GetSubMenuOpening() << '\t' << panel.zoom_editor->GetCaretBegin().column << '\t' << panel.zoom_editor->GetCaretEnd().column << '\n';
		};
		trace_input("before-click");
		Click(panel.zoom_editor);
		trace_input("after-click");
		Key(L"!KeyPress:Ctrl+A");
		trace_input("after-select-all");
		Key(vl::WString(L"!Type:") + text);
		trace_input("after-type");
		Key(L"!KeyPress:Enter");
		trace_input("after-enter");
		Require(Video().GetZoom() == value && panel.zoom->GetSelectedIndex() == -1 && panel.zoom->GetText() == text && panel.zoom_editor->GetText() == text,
				"Native arbitrary Video zoom retained a stale preset index or text");
		Draw(0);
		unchanged();
		smoke::CaptureWindow(*window, value == .73 ? "video-custom-73.bmp" : "video-custom-350.bmp");
		open_presets();
		Require(panel.zoom->GetSelectedIndex() == -1 && panel.zoom_items->GetSelectedItemIndex() == -1,
				"Custom Video zoom opened with a stale selected preset in its actual popup");
		smoke::CaptureWindow(*panel.zoom->GetSubMenu(), value == .73 ? "video-custom-73-presets.bmp" : "video-custom-350-presets.bmp");
		Key(L"!KeyPress:Esc");
		DrainClose(*panel.zoom->GetSubMenu());
		Require(!panel.zoom->GetSubMenuOpening() && Video().GetZoom() == value && panel.zoom->GetSelectedIndex() == -1,
				"Dismissing custom Video zoom presets changed the accepted custom value");
		open_presets();
		Require(panel.zoom_items->GetSelectedItemIndex() == -1, "Reopened custom zoom popup restored a stale highlighted preset");
		Key(L"!KeyPress:Enter");
		DrainClose(*panel.zoom->GetSubMenu());
		Require(!panel.zoom->GetSubMenuOpening() && Video().GetZoom() == value && panel.zoom->GetSelectedIndex() == -1 &&
					panel.zoom->GetText() == text && panel.zoom_editor->GetText() == text,
				"Accepting an unselected zoom popup erased or replaced the accepted custom value");
		Draw(0);
		unchanged();
	}
	accept_preset(15, 2.0);
	accept_preset(7, 1.0);
	smoke::CaptureWindow(*window, "video-custom-restored.bmp");
	Pass("MediaCustomVideoZoomClearsNativePresetSelection");
}

void MediaSmoke::SecondarySubtitleCommandRouting() {
	Reset(false, false, true);
	auto const deadline = Clock::now() + std::chrono::seconds(15);
	auto const before = State();
	bool ready = true, can_open_from_video = false, has_external_source = false, following_current_script = true, loading = false, visible = false;
	std::array<int, 6> executions{};
	std::array<std::string, 6> const names{"video/secondary_subtitles/open", "video/secondary_subtitles/open/from_video", "video/secondary_subtitles/current", "video/secondary_subtitles/reload", "video/secondary_subtitles/cancel", "video/secondary_subtitles/toggle"};
	Commands().SetSecondarySubtitleCommands({});
	for (auto const& name : names)
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled, "Unconfigured secondary subtitle command was missing or enabled");
	Commands().SetSecondarySubtitleCommands({.open_external = [&] { ++executions[0]; },
											 .open_from_video = [&] { ++executions[1]; },
											 .use_current_script = [&] { ++executions[2]; following_current_script = true; },
											 .reload = [&] { ++executions[3]; },
											 .cancel_load = [&] { ++executions[4]; loading = false; },
											 .toggle_visibility = [&] { ++executions[5]; visible = !visible; },
											 .ready = [&] { return ready; },
											 .can_open_from_video = [&] { return can_open_from_video; },
											 .has_external_source = [&] { return has_external_source; },
											 .following_current_script = [&] { return following_current_script; },
											 .loading = [&] { return loading; },
											 .visibility_enabled = [&] { return visible; }});
	auto clear_callbacks = agi::make_scope_exit([&] { Commands().SetSecondarySubtitleCommands({}); });
	Require(Commands().QueryCommand(names[0]).enabled && Commands().QueryCommand(names[2]).enabled && Commands().QueryCommand(names[2]).checked &&
				!Commands().QueryCommand(names[1]).enabled && !Commands().QueryCommand(names[3]).enabled && !Commands().QueryCommand(names[4]).enabled,
			"Secondary subtitle command guards ignored source capabilities or follow-current selection");
	Require(Commands().Execute(names[1]) && Commands().Execute(names[3]) && Commands().Execute(names[4]),
			"Disabled secondary subtitle source command was not consumed");
	Require(executions == std::array<int, 6>{}, "Disabled secondary subtitle source command invoked its callback");
	can_open_from_video = true;
	has_external_source = true;
	following_current_script = false;
	Require(!Commands().QueryCommand(names[2]).checked, "External secondary subtitle source retained follow-current check state");
	for (std::size_t index = 0; index < 4; ++index) {
		Require(Commands().QueryCommand(names[index]).enabled, "Available secondary subtitle source command remained disabled");
		Require(Commands().Execute(names[index]), "Secondary subtitle source command was not consumed");
	}
	Require(executions == std::array<int, 6>{1, 1, 1, 1, 0, 0} && Commands().QueryCommand(names[2]).checked,
			"Secondary subtitle callback routing or follow-current refresh was incorrect");
	ready = false;
	loading = true;
	Commands().RefreshState();
	for (std::size_t index = 0; index < 4; ++index) {
		auto *item = Commands().GetMenuItem(names[index]);
		Require(!Commands().QueryCommand(names[index]).enabled && !item->GetEnabled(), "Busy secondary subtitle source change was enabled");
		item->SetEnabled(true);
		Commands().Execute(names[index]);
	}
	Require(executions == std::array<int, 6>{1, 1, 1, 1, 0, 0} && Commands().QueryCommand(names[4]).enabled,
			"Stale source menu bypassed busy authority or loading cancellation incorrectly required ready");
	Commands().Execute(names[4], true);
	Require(executions[4] == 0, "Repeated secondary subtitle cancellation invoked its non-repeatable callback");
	Require(Commands().QueryCommand(names[5]).enabled && !Commands().QueryCommand(names[5]).checked, "Secondary visibility must remain independently available while a source is loading");
	Require(Editor().GetCommandCatalog().contains(names[5]), "Secondary visibility is absent from the real hotkey command catalogue");
	Commands().Execute(names[5], true);
	Require(executions[5] == 0 && !visible, "Repeated secondary visibility key toggled its wanted state");
	Commands().RefreshState();
	auto *video_root = Commands().GetMenuButton(false);
	HelpClick(*window, video_root, deadline);
	auto *video_popup = video_root->GetToolstripSubMenu();
	Require(video_root->GetSubMenuOpening() && video_popup && video_popup->GetOpening(), "Secondary subtitle source menu has no open Video owner");
	GuiToolstripButton *secondary_menu = nullptr;
	for (auto *control : video_popup->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		if (item && item->GetText() == L"Secondary Subtitles")
			secondary_menu = item;
	}
	Require(secondary_menu, "Video menu has no secondary subtitle source group");
	auto *popup = secondary_menu->GetToolstripSubMenu();
	smoke::LeaveOwnedPopupParent(*window, *video_popup, deadline);
	HelpClick(*video_popup, secondary_menu, deadline, true, true);
	Require(secondary_menu->GetSubMenuOpening() && popup && popup->GetOpening() && popup->GetNativeWindow() &&
				popup->GetNativeWindow()->IsVisible() && popup->GetNativeWindow()->GetParent() == video_popup->GetNativeWindow(),
			"Secondary subtitle source submenu did not open in its actual native owner");
	if (http)
		CalculateOwnedHostLayout(*popup);
	else
		popup->ForceCalculateSizeImmediately();
	smoke::FlushOwnedWindowTasks(*popup, smoke::RequireIsolatedKeyDesktop, deadline);
	std::vector<vl::WString> order;
	for (auto *control : popup->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		Require(item, "Secondary subtitle source group contained an unexpected non-command item");
		order.push_back(item->GetText());
	}
	Require(order == std::vector<vl::WString>{L"Open Secondary Subtitles...", L"Open Secondary Subtitles from Video...", L"Use Current Script for Secondary Subtitles", L"Loaded Secondary Sources", L"Reload Secondary Subtitles", L"Cancel Secondary Subtitle Loading", L"Show Secondary Subtitle Strip"},
			"Secondary subtitle source menu changed its exact command/submenu order or captions");
	auto *sources = dynamic_cast<GuiToolstripButton *>(popup->GetToolstripItems().Get(3));
	Require(sources && sources->GetToolstripSubMenu() && sources->GetRelatedControlHost() == popup && !sources->GetEnabled(),
			"Source list submenu must be present but disabled without a session-source owner");
	auto const labels = Editor().GetCommandCatalog();
	std::ofstream geometry("secondary-subtitle-source-menu-geometry.tsv");
	geometry << "command\tlogical_x1\tlogical_y1\tlogical_x2\tlogical_y2\tlogical_width\tlogical_height\tnative_x1\tnative_y1\tnative_x2\tnative_y2\tnative_width\tnative_height\n";
	auto *native = popup->GetNativeWindow();
	auto const client = popup->GetClientSize();
	auto const native_client = native->GetClientSize();
	for (std::size_t index = 0; index < names.size(); ++index) {
		auto *item = Commands().GetMenuItem(names[index]);
		auto const bounds = item->GetBoundsComposition()->GetGlobalBounds();
		auto const first = native->Convert(Point(bounds.x1, bounds.y1));
		auto const last = native->Convert(Point(bounds.x2, bounds.y2));
		geometry << names[index] << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\t'
				 << client.x << '\t' << client.y << '\t' << first.x.value << '\t' << first.y.value << '\t' << last.x.value << '\t' << last.y.value << '\t'
				 << native_client.x.value << '\t' << native_client.y.value << '\n'
				 << std::flush;
		Require(item->GetRelatedControlHost() == popup && labels.at(names[index]).label == FromGac(order[index < 3 ? index : index + 1]),
				"Secondary subtitle source command lost its real popup leaf or hotkey caption");
		Require(item->GetVisible() && item->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0 &&
					bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y &&
					first.x.value >= 0 && first.y.value >= 0 && last.x.value <= native_client.x.value && last.y.value <= native_client.y.value,
				"Secondary subtitle source submenu did not complete its actual logical and native layout");
	}
	Require(static_cast<bool>(geometry), "Cannot retain secondary subtitle source menu geometry");
	smoke::CaptureWindow(*popup, "secondary-subtitle-source-menu.bmp");
	smoke::LeaveOwnedPopupParent(*video_popup, *popup, deadline);
	HelpClick(*popup, Commands().GetMenuItem(names[5]), deadline);
	DrainClose(*popup);
	DrainClose(*video_popup);
	auto const after_native = Commands().QueryCommand(names[5]);
	std::ofstream toggle_state("secondary-toggle-native-state.tsv");
	toggle_state << "visible\texecutions\tquery_checked\tleaf_selected_before_refresh\n"
				 << visible << '\t' << executions[5] << '\t' << after_native.checked << '\t' << Commands().GetMenuItem(names[5])->GetSelected() << '\n';
	toggle_state.flush();
	Require(static_cast<bool>(toggle_state), "Could not retain native toggle state before fixture publication");
	Require(visible && executions[5] == 1 && after_native.checked, "Native secondary visibility action did not reach the live state owner exactly once");
	// Plain fixture getters emit no production OptionValue signal. Publish the
	// new owner state explicitly, just as the other local guard changes above.
	Commands().RefreshState();
	Require(visible && executions[5] == 1 && Commands().QueryCommand(names[5]).checked && Commands().GetMenuItem(names[5])->GetSelected(), "Native secondary visibility menu did not share its checked state with the dispatcher");
	HelpClick(*window, video_root, deadline);
	Require(video_root->GetSubMenuOpening() && video_popup->GetOpening() && video_popup->GetNativeWindow()->IsVisible(),
			"Native Video menu did not reopen before secondary subtitle cancellation");
	smoke::LeaveOwnedPopupParent(*window, *video_popup, deadline);
	HelpClick(*video_popup, secondary_menu, deadline, true, true);
	Require(secondary_menu->GetSubMenuOpening() && popup->GetOpening() && popup->GetNativeWindow()->IsVisible(),
			"Native secondary subtitle submenu did not reopen before cancellation");
	CheckMenuSelectionMark(names[5], true);
	smoke::CaptureWindow(*popup, "secondary-subtitle-source-menu-visible.bmp");
	smoke::LeaveOwnedPopupParent(*video_popup, *popup, deadline);
	HelpClick(*popup, Commands().GetMenuItem(names[4]), deadline);
	DrainClose(*popup);
	DrainClose(*video_popup);
	Require(executions == std::array<int, 6>{1, 1, 1, 1, 1, 1} && !loading && !Commands().QueryCommand(names[4]).enabled &&
				State() == before && !Video().Snapshot().loaded && !Audio().Snapshot().loaded && Clock::now() < deadline,
			"Native secondary subtitle cancellation changed the primary script/media or failed to complete once");
	Commands().GetMenuItem(names[4])->SetEnabled(true);
	Commands().Execute(names[4]);
	Require(executions[4] == 1, "Stale cancel menu invoked cancellation after loading completed");
	Commands().SetSecondarySubtitleCommands({});
	Commands().GetMenuItem(names[5])->SetEnabled(true);
	Require(Commands().Execute(names[5]) && executions[5] == 1 && !Commands().QueryCommand(names[5]).enabled && !Commands().QueryCommand(names[5]).checked, "Stale secondary visibility leaf bypassed its retired owner");
	Pass("SecondarySubtitleVisibilitySharesBusyStateAndRejectsRepeatAndRetiredOwner");
	Pass("SecondarySubtitleSourceCommandsRouteAndCancelWhileBusy");
}

void MediaSmoke::XmlMediaMenus() {
	Reset(true, true, true);
	auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
	WorkspaceLayout *view_owner = nullptr;
	for (GuiControl *control = bar; control && !view_owner; control = control->GetParent())
		view_owner = dynamic_cast<WorkspaceLayout *>(control);
	Require(view_owner, "XML media menu inventory has no generated workspace view");
	auto const view = view_owner->GetMenuView();
	auto const before = State();
	auto const video_generation = Video().Snapshot().source_generation;
	auto const audio_generation = Audio().Snapshot().source_generation;
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto unchanged = [&] {
		Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().source_generation == video_generation && Audio().Snapshot().source_generation == audio_generation &&
					!Audio().Snapshot().playing && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
				"Native XML media view/option actions changed shared subtitles, source identity or transport");
	};
	std::ofstream state("media-menu-state.tsv");
	state << "action\tvideo\taudio\tdetached\tdirty\trevision\n";
	auto record_state = [&](std::string const& action) {
		state << action << '\t' << workspace->IsVideoVisible() << '\t' << workspace->IsAudioVisible() << '\t'
			  << workspace->IsVideoDetached() << '\t' << document.IsModified() << '\t' << document.Revision() << '\n';
	};
	bool first_option = true;
	for (auto const& [command, option] : {std::pair{"audio/opt/autocommit", "Audio/Auto/Commit"},
										  {"audio/opt/autonext", "Audio/Next Line on Commit"},
										  {"audio/opt/autoscroll", "Audio/Auto/Scroll"},
										  {"audio/opt/vertical_link", "Audio/Link"},
										  {"app/toggle/global_hotkeys", "Audio/Medusa Timing Hotkeys"}}) {
		auto *item = Commands().GetMenuItem(command);
		bool const original = OPT_GET(option)->GetBool();
		Require(item && item->GetEnabled() && item->GetSelected() == original, "XML Audio Options initial checkmark disagrees with its profile");
		EditorLeaf(command, first_option ? "media-menu-audio" : "", first_option ? "media-menu-audio-options" : "");
		first_option = false;
		Require(OPT_GET(option)->GetBool() == !original && item->GetSelected() == !original, "Native XML Audio Options did not toggle the profile and checkmark exactly once");
		unchanged();
		record_state(command);
		EditorLeaf(command);
		Require(OPT_GET(option)->GetBool() == original && item->GetSelected() == original, "Native XML Audio Options did not restore the profile and checkmark");
		unchanged();
	}
	struct Mode {
		char const *command;
		bool video;
		bool audio;
	};
	static constexpr std::array modes{
		Mode{.command = "app/display/subs", .video = false, .audio = false}, Mode{.command = "app/display/audio_subs", .video = false, .audio = true},
		Mode{.command = "app/display/video_subs", .video = true, .audio = false}, Mode{.command = "app/display/full", .video = true, .audio = true}};
	for (auto const& mode : modes) {
		EditorLeaf(mode.command, "media-menu-view");
		Require(workspace->IsVideoVisible() == mode.video && workspace->IsAudioVisible() == mode.audio,
				"Native XML View mode did not change the actual pane visibility");
		for (auto const& candidate : modes)
			CheckMenuSelectionMark(candidate.command);
		for (auto const& candidate : modes)
			Require(Commands().GetMenuItem(candidate.command)->GetSelected() == (std::string_view(candidate.command) == mode.command),
					"Native XML View mode checkmarks are not mutually exclusive");
		unchanged();
		record_state(mode.command);
	}
	std::ofstream zoom_state("video-menu-zoom-state.tsv");
	zoom_state << "action\tdetached\tzoom\tdpi_option\tnative_dpi\tviewport_width\tviewport_height\tframe\tgeneration\n";
	auto record_zoom = [&](char const *action) {
		auto const surface = Video().DebugSurfaceSnapshot();
		zoom_state << action << '\t' << workspace->IsVideoDetached() << '\t' << Video().GetZoom() << '\t'
				   << OPT_GET("Video/Scale with DPI")->GetBool() << '\t' << GetDpiForWindow(windows::GetWindowsForm(Video().GetWindow().GetNativeWindow())->GetWindowHandle()) << '\t' << surface.viewport.width << '\t' << surface.viewport.height
				   << '\t' << Video().Snapshot().displayed_frame << '\t' << Video().Snapshot().source_generation << '\n';
	};
	auto const panel = view_owner->GetVideoPanelView();
	for (auto const& [command, value] : {std::pair{"video/zoom/50", .5}, {"video/zoom/100", 1.0}, {"video/zoom/200", 2.0}}) {
		EditorLeaf(command, "video-menu-zoom-root", "video-menu-zoom-presets");
		Require(Video().GetZoom() == value && panel.zoom->GetText() == panel.zoom_editor->GetText(), "Native Video zoom preset did not synchronize editable combo");
		for (auto const& [candidate, candidate_value] : {std::pair{"video/zoom/50", .5}, {"video/zoom/100", 1.0}, {"video/zoom/200", 2.0}})
			Require(Commands().GetMenuItem(candidate)->GetSelected() == (value == candidate_value), "Video zoom radio selection disagrees with actual zoom");
		Draw(0);
		unchanged();
		record_zoom(command);
	}

	EditorLeaf("video/zoom/100");
	auto toggle_dpi = [&](char const *host) {
		auto check_viewport = [&] {
			Draw(Video().Snapshot().displayed_frame);
			auto const surface = Video().DebugSurfaceSnapshot();
			auto const viewport = surface.viewport;
			auto const native_dpi = GetDpiForWindow(windows::GetWindowsForm(Video().GetWindow().GetNativeWindow())->GetWindowHandle());
			auto const scale = OPT_GET("Video/Scale with DPI")->GetBool() ? native_dpi / 96.0 : 1.0;
			if (workspace->IsVideoDetached()) {
				auto const width = surface.width / 2.0 > surface.height ? std::lround(surface.height * 2.0) : surface.width;
				auto const height = surface.width / 2.0 > surface.height ? surface.height : std::lround(surface.width / 2.0);
				Require(viewport.width == width && viewport.height == height && std::abs(Video().GetZoom() - height / (32.0 * scale)) < 1e-9,
						"Detached Video DPI option did not preserve aspect-fit output and update its effective zoom");
			}
			else
				Require(viewport.width == std::lround(64 * Video().GetZoom() * scale) && viewport.height == std::lround(32 * Video().GetZoom() * scale),
						"Docked Video viewport does not follow source dimensions, requested zoom and host DPI");
		};
		check_viewport();
		bool const original = OPT_GET("Video/Scale with DPI")->GetBool();
		EditorLeaf("video/opt/scale_with_dpi");
		Require(OPT_GET("Video/Scale with DPI")->GetBool() == !original && Commands().GetMenuItem("video/opt/scale_with_dpi")->GetSelected() == !original,
				"Native Video DPI menu failed to toggle its option and selection mark");
		check_viewport();
		unchanged();
		record_zoom(host);
		EditorLeaf("video/opt/scale_with_dpi");
		Require(OPT_GET("Video/Scale with DPI")->GetBool() == original, "Native Video DPI toggle did not restore option");
		check_viewport();
	};
	toggle_dpi("docked-dpi");

	Video().Seek(3);
	WaitFrame(3);
	Draw(3);
	EditorLeaf("video/detach");
	auto *detached = workspace->GetDetachedVideoWindow();
	Require(workspace->IsVideoDetached() && detached && detached->GetOpening() && &Video().GetWindow() == detached &&
				detached->GetNativeWindow()->GetParent() == window->GetNativeWindow() && Commands().GetMenuItem("video/detach")->GetSelected(),
			"Native XML Video Detach did not transfer the existing video control into its owned window");
	smoke::CaptureWindow(*detached, "media-menu-detached-video.bmp");
	Draw(3);
	unchanged();
	record_state("video/detach");
	for (auto const *command : {"video/zoom/50", "video/zoom/100", "video/zoom/200"})
		Require(!Commands().GetMenuItem(command)->GetEnabled(), "Detached Video enabled a docked-only zoom preset");
	auto const detached_zoom = Video().GetZoom();
	auto *video_popup = OpenMenu(false);
	auto *stale_zoom = Commands().GetMenuItem("video/zoom/50");
	auto *zoom_popup = dynamic_cast<GuiToolstripMenu *>(stale_zoom->GetRelatedControlHost());
	GuiToolstripButton *zoom_group = nullptr;
	for (auto *control : video_popup->GetToolstripItems())
		if (auto *item = dynamic_cast<GuiToolstripButton *>(control); item && item->GetToolstripSubMenu() == zoom_popup)
			zoom_group = item;
	Require(zoom_group, "Detached stale zoom acceptance has no actual nested popup");
	smoke::OwnedKeyIo video_popup_io(*video_popup);
	Click(video_popup_io, zoom_group->GetBoundsComposition());
	zoom_popup->ForceCalculateSizeImmediately();
	stale_zoom->SetEnabled(true);
	smoke::OwnedKeyIo zoom_popup_io(*zoom_popup);
	Click(zoom_popup_io, stale_zoom->GetBoundsComposition());
	DrainClose(*zoom_popup);
	DrainClose(*video_popup);
	Require(Video().GetZoom() == detached_zoom, "Stale force-enabled zoom menu changed detached viewport zoom");
	toggle_dpi("detached-dpi");
	smoke::CaptureWindow(*detached, "video-menu-detached-after-dpi.bmp");
	SendMessageW(windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
	Require(!workspace->IsVideoDetached() && &Video().GetWindow() == window.get() && !Commands().GetMenuItem("video/detach")->GetSelected(),
			"Owned detached titlebar close did not return existing video to the workspace");
	Draw(3);
	unchanged();
	record_zoom("titlebar-redock");
	EditorLeaf("video/detach");

	EditorLeaf("video/detach");
	Require(!workspace->IsVideoDetached() && &Video().GetWindow() == window.get() && !Commands().GetMenuItem("video/detach")->GetSelected() &&
				workspace->IsVideoVisible() && workspace->IsAudioVisible(),
			"Native XML Video Dock did not return the video control and checkmark");
	smoke::CaptureWindow(*window, "media-menu-docked-workspace.bmp");
	Draw(3);
	unchanged();
	record_state("video/dock");

	for (auto const& [command, item] : view.media_items)
		Require(Commands().GetMenuItem(command) == item, "An XML media command is bound to the wrong generated leaf");
	std::vector<vl::WString> video_order;
	for (auto *control : Commands().GetMenuButton(false)->GetToolstripSubMenu()->GetToolstripItems()) {
		auto *item = dynamic_cast<GuiToolstripButton *>(control);
		video_order.push_back(item ? item->GetText() : L"|");
	}
	Require(video_order == std::vector<vl::WString>{L"Open Video...", L"Close Video", L"Recent", L"Secondary Subtitles", L"Use Dummy Video...", L"Show Video Details", L"|",
													L"Open Timecodes File...", L"Save Timecodes File...", L"Close Timecodes File", L"Recent", L"|", L"Generate Scene Change Keyframes...",
													L"Open Keyframes...", L"Save Keyframes...", L"Close Keyframes", L"Recent", L"|", L"Detach Video", L"Set Zoom", L"Scale video with monitor DPI",
													L"Override AR", L"Show Overscan Mask", L"Reset Video Pan", L"|", L"Jump to...", L"Fast jump backwards", L"Fast jump forward", L"Jump Video to Start", L"Jump Video to End"},
			"Actual Video menu differs from the complete shared ordering and GacUI fast-jump inventory");
	for (auto *control : Commands().GetViewMenuButton()->GetToolstripSubMenu()->GetToolstripItems())
		Require(control != Commands().GetMenuItem("video/detach"), "View menu duplicates Video Detach");

	std::ofstream layout("media-menu-layout.tsv");
	layout << "menu\tcommand\ttext\talt\tenabled\tchecked\tx1\ty1\tx2\ty2\tmark_visible\tmark_x1\tmark_y1\tmark_x2\tmark_y2\n";
	std::vector<GuiToolstripButton *> recorded;
	std::function<void(GuiToolstripButton *, std::string const&)> inspect = [&](GuiToolstripButton *root, std::string const& path) {
		auto *popup = root->GetToolstripSubMenu();
		Require(root->GetSubMenuOpening() && popup->GetOpening(), "Native XML media inventory input did not open its popup");
		popup->ForceCalculateSizeImmediately();
		smoke::OwnedKeyIo popup_io(*popup);
		for (auto *control : popup->GetToolstripItems()) {
			auto *item = dynamic_cast<GuiToolstripButton *>(control);
			if (!item) {
				layout << path << "\tseparator\n";
				continue;
			}
			auto bound = std::ranges::find_if(view.media_items, [item](auto const& entry) { return entry.second == item; });
			if (path == "File" && bound == view.media_items.end())
				continue;
			auto bounds = item->GetBoundsComposition()->GetGlobalBounds();
			layout << path << '\t' << (bound == view.media_items.end() ? "group" : bound->first) << '\t'
				   << FromGac(item->GetText()) << '\t' << FromGac(item->GetAlt()) << '\t' << item->GetEnabled() << '\t'
				   << item->GetSelected() << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2;
			auto const marks = view_owner->GetMenuSelectionMarks();
			auto const mark = bound == view.media_items.end() ? marks.end() : marks.find(bound->first);
			if (mark != marks.end()) {
				auto const box = mark->second->GetGlobalBounds();
				layout << '\t' << mark->second->GetVisible() << '\t' << box.x1 << '\t' << box.y1 << '\t' << box.x2 << '\t' << box.y2;
			}
			else
				layout << "\t-\t-\t-\t-\t-";
			layout << '\n';
			if (item->GetToolstripSubMenu()) {
				Require(bounds.Width() > 0 && bounds.Height() > 0, "Cannot hover an empty native submenu");
				if (http)
					HttpInput(*popup, L"!MouseMove:", item->GetBoundsComposition());
				else
					popup_io.Run(vl::WString(L"!MouseMove:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				inspect(item, path + '/' + FromGac(item->GetText()));
				item->SetSubMenuOpening(false);
				DrainClose(*item->GetToolstripSubMenu());
				Require(root->GetSubMenuOpening(), "Closing a native XML media group also closed its root");
			}
			else {
				if (bound == view.media_items.end()) {
					auto const editor_bound = std::ranges::find_if(view.editor_items, [item](auto const& entry) { return entry.second == item; });
					if (editor_bound == view.editor_items.end())
						Require(!item->GetEnabled(), "Unimplemented wx Video operation is enabled");
					else {
						auto const state = Editor().QueryCommand(editor_bound->first);
						Require(state.exists && Commands().GetMenuItem(editor_bound->first) == item && item->GetEnabled() == state.enabled,
								"A bound editor operation in the View menu lost its command authority");
					}
				}
				else {
					Require(std::ranges::find(recorded, item) == recorded.end(), "XML media inventory contains a duplicate leaf");
					CheckMenuSelectionMark(bound->first, true);
					recorded.push_back(item);
				}
			}
		}
	};
	for (auto const& [name, root] : {std::pair{"Audio", Commands().GetMenuButton(true)}, {"Video", Commands().GetMenuButton(false)}, {"View", Commands().GetViewMenuButton()}, {"Help", Commands().GetHelpMenuButton()}, {"Timing", view.top_level.at("Timing")}, {"File", view.top_level.at("File")}}) {
		Click(root);
		root->GetToolstripSubMenu()->ForceCalculateSizeImmediately();
		smoke::CaptureWindow(*root->GetToolstripSubMenu(), std::string("media-menu-") + name + ".bmp");
		inspect(root, name);
		root->SetSubMenuOpening(false);
		DrainClose(*root->GetToolstripSubMenu());
	}
	Require(recorded.size() == view.media_items.size() && static_cast<bool>(layout) && static_cast<bool>(state), "XML media menu layout/state artifact lost actual bound leaves");
	unchanged();
	Pass("MediaMenusUseXmlLeavesAndNativeViewState");
}

void MediaSmoke::VideoSizingModes() {
	Reset(true, false, true);
	OpenVideo();
	auto *canvas = Video().GetDisplayComposition();
	auto const canvas_owner = canvas->GetRelatedControlHost();
	auto const canvas_generation = Video().Snapshot().source_generation;
	auto const canvas_state = State();
	WorkspaceLayout *canvas_layout = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !canvas_layout; control = control->GetParent())
		canvas_layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(canvas_layout, "Video canvas regression requires the generated workspace owner");
	auto *canvas_scroll = canvas_layout->GetVideoPanelView().image_scroll;
	window->SetClientSize(Size(1440, 900));
	std::vector<Size> canvas_views;
	for (auto const size : {Size(340, 180), Size(460, 260), Size(340, 180)}) {
		canvas_layout->SetVideoViewportSize(size);
		smoke::SettleInitialDockedVideoLayout(*workspace, *window, [&] { return queue.Flush(); });
		auto minimum = Video().GetRequestedViewportSize();
		++minimum.x;
		++minimum.y;
		auto const view = canvas_scroll->GetViewSize();
		canvas_views.push_back(view);
		auto const bounds = canvas->GetGlobalBounds();
		smoke::RecordVideoScrollGeometry("video-canvas-natural-demand.tsv", "small-source-resize", canvas, *window);
		Require(minimum.x < view.x && minimum.y < view.y && canvas->GetPreferredMinSize() == minimum && bounds.GetSize() == view &&
					!canvas_scroll->GetHorizontalScroll()->GetEnabled() && !canvas_scroll->GetVerticalScroll()->GetEnabled(),
				"Small docked video fed its viewport allocation into source demand or failed to fill the black canvas");
		for (auto *ancestor = canvas->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
			auto const clip = ancestor->GetGlobalBounds();
			Require(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2,
					"Small docked video canvas exceeds an actual ancestor allocation after resize");
		}
		Require(canvas->GetRelatedControlHost() == canvas_owner && Video().Snapshot().source_generation == canvas_generation && State() == canvas_state,
				"Video canvas resize changed its host, source or subtitle owner");
	}
	Require(canvas_views[0] != canvas_views[1] && canvas_views[0] == canvas_views[2],
			"Video canvas regression did not exercise different actual viewport allocations and restore the first");
	Pass("MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize");
	std::ofstream geometry("video-sizing-geometry.tsv");
	geometry << "source\taction\tdetached\tzoom\tmain_width\tmain_height\timage_width\timage_height\tviewport_width\tviewport_height\tscroll_x\tscroll_y\tgeneration\n";
	for (auto const dimensions : {Size(1280, 720), Size(720, 1280)}) {
		Reset(true, false, true);
		decode->width = static_cast<int>(dimensions.x);
		decode->height = static_cast<int>(dimensions.y);
		decode->corner_markers = true;
		window->SetClientSize(Size(960, 720));
		window->ForceCalculateSizeImmediately();
		smoke::FlushOwnedWindowTasks(*window);
		auto const initial_main_size = window->GetClientSize();
		OPT_SET("Video/Scale with DPI")->SetBool(true);
		OpenVideo();
		auto const opened_main_size = window->GetClientSize();
		WorkspaceLayout *owner = nullptr;
		for (GuiControl *control = Commands().GetMenuButton(false); control && !owner; control = control->GetParent())
			owner = dynamic_cast<WorkspaceLayout *>(control);
		Require(owner, "Video sizing acceptance has no generated workspace layout");
		auto const panel = owner->GetVideoPanelView();
		Require(panel.image_scroll, "Video sizing has no XML-owned image scroll container");
		auto const before = State();
		auto const generation = Video().Snapshot().source_generation;
		auto const calls = decode->Calls();
		bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto unchanged = [&] {
			Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
						Video().Snapshot().source_generation == generation && Video().Snapshot().displayed_frame == 0 && decode->Calls() == calls &&
						!Audio().Snapshot().playing && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
					"Video sizing, scrolling or docking changed shared subtitles, source, decode or playback authority");
		};
		auto render = [&] {
			Video().GetWindow().ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			auto const surface = Video().DebugSurfaceSnapshot();
			Require(surface.visible && !surface.failed && Video().IsCurrentFrameDrawn() && surface.drawn_frame_number == 0 &&
						surface.drawn_revision == surface.upload_revision && surface.width > 0 && surface.height > 0,
					"Sized video did not render its retained current frame");
			return surface;
		};
		auto controls_contained = [&] {
			Video().GetWindow().ForceCalculateSizeImmediately();
			auto const content = panel.content->GetBoundsComposition()->GetGlobalBounds();
			auto const image = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
			for (auto *control : std::array<GuiControl *, 12>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles,
															  panel.seek, panel.frame_number, panel.frame_time, panel.relative_time, panel.zoom, panel.frame_up, panel.frame_down}) {
				auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
				Require(control->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= content.x1 &&
							bounds.x2 <= content.x2 && bounds.y1 >= content.y1 && bounds.y2 <= content.y2,
						"Video sizing clipped an actual transport, seek, frame, time or zoom control");
				for (auto *ancestor = control->GetParent(); ancestor; ancestor = ancestor->GetParent())
					Require(ancestor != panel.image_scroll, "A video control scrolls with the image instead of remaining outside its viewport");
				Require(bounds.y1 >= image.y2 || bounds.y2 <= image.y1 || bounds.x1 >= image.x2 || bounds.x2 <= image.x1,
						"Video image viewport overlaps a fixed interaction control");
			}
		};
		auto main_in_workarea = [&] {
			auto const bounds = window->GetNativeWindow()->GetBounds();
			auto *screen = GetCurrentController()->ScreenService()->GetScreen(window->GetNativeWindow());
			Require(screen, "Video sizing cannot identify its owned main window monitor");
			auto const area = screen->GetClientBounds();
			Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2,
					"Docked video growth exceeded the monitor work area");
		};
		auto record = [&](char const *action) {
			auto const surface = render();
			geometry << dimensions.x << 'x' << dimensions.y << '\t' << action << '\t' << workspace->IsVideoDetached() << '\t' << Video().GetZoom()
					 << '\t' << window->GetClientSize().x << '\t' << window->GetClientSize().y << '\t' << surface.width << '\t' << surface.height
					 << '\t' << surface.viewport.width << '\t' << surface.viewport.height << '\t' << panel.image_scroll->GetViewPosition().x
					 << '\t' << panel.image_scroll->GetViewPosition().y << '\t' << generation << '\n';
		};
		EditorLeaf("video/zoom/200");
		render();
		Require(Video().GetZoom() == 2.0, "Docked growth replaced the selected video zoom with an aspect-fit value");
		Require(Video().GetRequestedViewportSize() == Size(dimensions.x * 2, dimensions.y * 2), "Docked DIP viewport does not retain source geometry at the selected DPI-scaled zoom");
		main_in_workarea();
		auto const grown_main_size = window->GetClientSize();
		Require(grown_main_size.x > initial_main_size.x || grown_main_size.y > initial_main_size.y,
				"Oversize source and specified zoom did not first grow the main window before using image scrolling");
		std::ofstream growth("video-sizing-main-growth.tsv", std::ios::app);
		growth << dimensions.x << 'x' << dimensions.y << '\t' << initial_main_size.x << ',' << initial_main_size.y << '\t'
			   << opened_main_size.x << ',' << opened_main_size.y << '\t' << grown_main_size.x << ',' << grown_main_size.y << '\t' << Video().GetZoom() << '\n';
		controls_contained();
		unchanged();
		record("grow-before-scroll");
		window->SetClientSize(Size(1040, 800));
		window->ForceCalculateSizeImmediately();
		auto *horizontal = panel.image_scroll->GetHorizontalScroll();
		auto *vertical = panel.image_scroll->GetVerticalScroll();
		auto trace_scroll = [&](char const *stage) {
			std::ofstream trace("video-sizing-scroll-layout.tsv", std::ios::app);
			trace << dimensions.x << 'x' << dimensions.y << '\t' << stage;
			for (auto *composition : std::array<GuiGraphicsComposition *, 3>{panel.display->GetBoundsComposition(),
																			 panel.display->GetBoundsComposition()->GetParent(), panel.image_scroll->GetBoundsComposition()}) {
				auto const bounds = composition->GetGlobalBounds();
				trace << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
				if (auto *sized = dynamic_cast<GuiBoundsComposition *>(composition)) {
					auto const preferred = sized->GetPreferredMinSize();
					auto const minimum = sized->GetCachedMinSize();
					trace << '\t' << preferred.x << ',' << preferred.y << '\t' << minimum.x << ',' << minimum.y;
				}
				else
					trace << "\t-\t-";
			}
			auto const view = panel.image_scroll->GetViewSize();
			auto const bounds = panel.image_scroll->GetViewBounds();
			trace << '\t' << view.x << ',' << view.y << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
			for (auto *scroll : {horizontal, vertical})
				trace << '\t' << scroll->GetPosition() << ',' << scroll->GetMinPosition() << ',' << scroll->GetMaxPosition() << ','
					  << scroll->GetPageSize() << ',' << scroll->GetTotalSize() << ',' << scroll->GetVisible() << ',' << scroll->GetVisuallyEnabled();
			trace << '\n';
		};
		trace_scroll("before-CalculateView");
		panel.image_scroll->CalculateView();
		for (int phase = 0; phase < 3; ++phase) {
			smoke::FlushOwnedWindowTasks(*window);
			window->ForceCalculateSizeImmediately();
			render();
			trace_scroll(("settle-" + std::to_string(phase)).c_str());
		}
		Require(horizontal->GetVisuallyEnabled() && vertical->GetVisuallyEnabled() && horizontal->GetMaxPosition() > 0 && vertical->GetMaxPosition() > 0,
				"Oversize docked video has no usable native horizontal and vertical image scrollbars");
		auto scroll_end = [&](GuiScroll *scroll, bool end) {
			window->ForceCalculateSizeImmediately();
			GuiPartialViewComposition *thumb = nullptr;
			std::function<void(GuiGraphicsComposition *)> find_thumb = [&](GuiGraphicsComposition *composition) {
				if (auto *candidate = dynamic_cast<GuiPartialViewComposition *>(composition); candidate && candidate->GetEventuallyVisible()) {
					Require(!thumb, "Native image scrollbar has an ambiguous visible thumb inventory");
					thumb = candidate;
				}
				for (vl::vint child = 0; child < composition->Children().Count(); ++child)
					find_thumb(composition->Children()[child]);
			};
			find_thumb(scroll->GetBoundsComposition());
			Require(thumb && thumb->GetParent(), "Native image scrollbar has no actual draggable thumb");
			auto const bounds = thumb->GetGlobalBounds();
			auto const track = thumb->GetParent()->GetGlobalBounds();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && track.Width() > 0 && track.Height() > 0, "Native image scrollbar thumb or track has empty bounds");
			auto const start = Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
			auto const target = scroll == horizontal ? Point(end ? track.x2 - 1 : track.x1 + 1, start.y) : Point(start.x, end ? track.y2 - 1 : track.y1 + 1);
			auto mouse = [&](wchar_t const *action, Point point) {
				Key(vl::WString(action) + vl::itow(point.x) + L"," + vl::itow(point.y));
			};
			mouse(L"!LeftDown:", start);
			mouse(L"!MouseMove:", target);
			mouse(L"!LeftUp:", target);
			std::ofstream trace("video-sizing-native-scroll.tsv", std::ios::app);
			trace << dimensions.x << 'x' << dimensions.y << '\t' << (scroll == horizontal ? "horizontal" : "vertical") << '\t' << end
				  << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\t' << track.x1 << ',' << track.y1 << ',' << track.x2 << ',' << track.y2
				  << '\t' << start.x << ',' << start.y << '\t' << target.x << ',' << target.y << '\t' << scroll->GetPosition() << '\t' << scroll->GetMinPosition() << '\t' << scroll->GetMaxPosition() << '\n';
			Require(scroll->GetPosition() == (end ? scroll->GetMaxPosition() : scroll->GetMinPosition()), "Native image scrollbar thumb drag did not reach the requested image edge");
		};
		static constexpr std::array<std::array<unsigned char, 3>, 4> colors{{{240, 35, 25}, {25, 220, 45}, {30, 65, 240}, {235, 200, 30}}};
		for (int corner = 0; corner < 4; ++corner) {
			scroll_end(horizontal, corner % 2 != 0);
			scroll_end(vertical, corner / 2 != 0);
			render();
			Require(Video().GetZoom() == 2.0, "Native docked image scrolling changed the requested zoom");
			controls_contained();
			unchanged();
			auto const name = std::string("video-sizing-") + std::to_string(dimensions.x) + "x" + std::to_string(dimensions.y) + "-corner-" + std::to_string(corner);
			smoke::CaptureWindow(*window, name + ".bmp");
			auto const display = panel.display->GetBoundsComposition()->GetGlobalBounds();
			auto const view = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
			auto const point = Point(corner % 2 ? display.x2 - 48 : display.x1 + 48, corner / 2 ? display.y2 - 48 : display.y1 + 48);
			Require(point.x > view.x1 && point.x < view.x2 && point.y > view.y1 && point.y < view.y2,
					"Native image scrolling did not bring the source corner into the visible viewport");
			std::ifstream capture(name + ".bmp", std::ios::binary);
			BITMAPFILEHEADER header{};
			BITMAPINFOHEADER info{};
			capture.read(reinterpret_cast<char *>(&header), sizeof(header));
			capture.read(reinterpret_cast<char *>(&info), sizeof(info));
			Require(capture && header.bfType == 0x4d42 && info.biHeight < 0 && info.biBitCount == 32 && info.biCompression == BI_RGB,
					"Owned video corner capture is not the expected top-down BGRA bitmap");
			auto const x = static_cast<int>(std::lround(point.x * static_cast<double>(info.biWidth) / window->GetClientSize().x));
			auto const y = static_cast<int>(std::lround(point.y * static_cast<double>(-info.biHeight) / window->GetClientSize().y));
			Require(x >= 0 && x < info.biWidth && y >= 0 && y < -info.biHeight, "Visible video corner lies outside the actual owned-window capture");
			capture.seekg(header.bfOffBits + (static_cast<std::streamoff>(y) * info.biWidth + x) * 4);
			std::array<unsigned char, 4> pixel{};
			capture.read(reinterpret_cast<char *>(pixel.data()), pixel.size());
			Require(capture && std::abs(static_cast<int>(pixel[2]) - colors[corner][0]) <= 2 && std::abs(static_cast<int>(pixel[1]) - colors[corner][1]) <= 2 &&
						std::abs(static_cast<int>(pixel[0]) - colors[corner][2]) <= 2,
					"Actual owned-window composition does not show the independently marked source corner after native scrolling");
			record(("corner-" + std::to_string(corner)).c_str());
		}
		EditorLeaf("video/detach");
		auto *detached = workspace->GetDetachedVideoWindow();
		Require(detached && detached->GetOpening() && workspace->IsVideoDetached(), "Sizing acceptance did not transfer video into its detached host");
		for (auto const size : {Size(960, 620), Size(620, 900)}) {
			detached->SetClientSize(size);
			trace_scroll("detached-before-settle");
			for (int phase = 0; phase < 3; ++phase) {
				smoke::FlushOwnedWindowTasks(*detached);
				detached->ForceCalculateSizeImmediately();
				render();
				trace_scroll(("detached-settle-" + std::to_string(phase)).c_str());
			}
			auto const surface = render();
			auto const viewport = surface.viewport;
			Require(viewport.width <= surface.width && viewport.height <= surface.height && viewport.width > 0 && viewport.height > 0 &&
						(viewport.width == surface.width || viewport.height == surface.height) &&
						std::abs(static_cast<double>(viewport.width) / viewport.height - static_cast<double>(dimensions.x) / dimensions.y) < .01 &&
						std::abs(viewport.x - (surface.width - viewport.width) / 2) <= 1 && std::abs(viewport.y - (surface.height - viewport.height) / 2) <= 1,
					"Detached manual resize did not aspect-fit and center the entire source image");
			auto const native_dpi = GetDpiForWindow(windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle());
			auto const effective_zoom = viewport.height / (static_cast<double>(dimensions.y) * native_dpi / 96.0);
			Require(std::abs(Video().GetZoom() - effective_zoom) < 1e-9 && panel.zoom->GetText() == panel.zoom_editor->GetText() &&
						std::abs(std::stod(FromGac(panel.zoom_editor->GetText())) / 100.0 - effective_zoom) <= std::max(1e-6, effective_zoom * 1e-5),
					"Detached resize did not expose the actual fitted zoom in the editable readout");
			trace_scroll("detached-before-scroll-assert");
			Require(!horizontal->GetVisuallyEnabled() && !vertical->GetVisuallyEnabled() && !horizontal->GetVisible() && !vertical->GetVisible() &&
						panel.image_scroll->GetViewPosition() == Point(0, 0),
					"Detached free-size video retained usable docked scrolling or an offset image");
			trace_scroll("detached-fit");
			controls_contained();
			unchanged();
			auto const name = std::string("video-sizing-") + std::to_string(dimensions.x) + "x" + std::to_string(dimensions.y) + "-detached-" + std::to_string(size.x);
			smoke::CaptureWindow(*detached, name + ".bmp");
			record(size.x == 960 ? "detached-wide" : "detached-tall");
		}
		SendMessageW(windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
		render();
		Require(!workspace->IsVideoDetached() && &Video().GetWindow() == window.get() && Video().GetZoom() == 2.0,
				"Detached close did not restore the saved docked zoom and existing video host");
		controls_contained();
		main_in_workarea();
		unchanged();
		record("redock-saved-zoom");
		EditorLeaf("video/zoom/100");
	}
	Require(static_cast<bool>(geometry), "Video sizing geometry artifact was not written");
	Pass("MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached");
}

void MediaSmoke::VideoContextMenu() {
	auto *local_clipboard = GetCurrentController()->ClipboardService();
	Require(dynamic_cast<FakeClipboardService *>(local_clipboard), "Video context requires mandatory process-local clipboard substitution");
	Reset(false, false);
	decode->width = 640;
	decode->height = 360;
	std::ofstream("video-context.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n"
									   << "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
									   << "Style: Default,Arial,64,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
									   << "[Events]\nDialogue: 0,0:00:00.00,0:00:00.32,Default,,0,0,0,,{\\an5\\pos(640,560)}Snapshot overlay\n";
	document.Load("video-context.ass");
	OpenVideo();
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Context snapshot has no generated workspace layout");
	auto const panel = layout->GetVideoPanelView();
	auto const before = State();
	auto const generation = Video().Snapshot().source_generation;
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	std::ofstream evidence("video-context-state.tsv");
	evidence << "host\tactual_zoom\taction\twidth\theight\tvalue\n";
	auto invariant = [&] {
		Require(GetCurrentController()->ClipboardService() == local_clipboard && dynamic_cast<FakeClipboardService *>(local_clipboard), "Video context bypassed the process-local clipboard service");
		Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().source_generation == generation && Video().Snapshot().displayed_frame == 0 && Video().Snapshot().requested_frame == 0 &&
					workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
				"Video context changed document/history, accepted source, requested frame or playback authority");
	};
	auto raw_oracle = [&](CompositedVideoFrameImage const& image, int frame = 0) {
		Require(image.width == 640 && image.height == 360 && image.rgba.size() == 640 * 360 * 4, "Raw context image changed natural source dimensions");
		auto const color = Color(frame);
		for (std::size_t at = 0; at < image.rgba.size(); at += 4)
			for (std::size_t channel = 0; channel < 4; ++channel)
				Require(std::abs(static_cast<int>(image.rgba[at + channel]) - color[channel]) <= 1, "Raw context image contains subtitles or wrong source pixels");
	};
	auto image_equal = [&](CompositedVideoFrameImage const& actual, CompositedVideoFrameImage const& expected) {
		Require(actual.width == expected.width && actual.height == expected.height && actual.rgba == expected.rgba, "Context image serialization changed natural composited pixels");
	};
	auto clipboard_image = [&] {
		Require(GetCurrentController()->ClipboardService() == local_clipboard, "Snapshot attempted native clipboard fallback");
		auto reader = local_clipboard->ReadClipboard();
		Require(reader && reader->ContainsImage(), "Native context leaf did not publish an image to the fake clipboard");
		return ReadNativeImage(reader->GetImage());
	};
	auto const retained_frame = Video().CaptureFrameRgba(false);
	Video().SeekForPlayback(1);
	Require(Video().Snapshot().requested_frame == 1 && Video().Snapshot().displayed_frame == 0 && Video().Snapshot().frame_pending,
			"Pending playback request did not retain the accepted frame before UI dispatch");
	auto const retained_snapshot = Video().CaptureFrameRgba(false);
	auto const requested_raw = Video().CaptureFrameRgba(true);
	image_equal(retained_snapshot, retained_frame);
	raw_oracle(requested_raw, 1);
	auto const center_pixel = (static_cast<std::size_t>(retained_snapshot.height / 2) * retained_snapshot.width + retained_snapshot.width / 2) * 4;
	auto const accepted_color = Color(0);
	for (std::size_t channel = 0; channel < 4; ++channel)
		Require(std::abs(static_cast<int>(retained_snapshot.rgba.at(center_pixel + channel)) - accepted_color[channel]) <= 1,
				"Subtitled pending snapshot advanced beyond the accepted frame");
	Require(retained_snapshot.rgba != requested_raw.rgba && Video().Snapshot().requested_frame == 1 && Video().Snapshot().displayed_frame == 0,
			"Raw snapshot consumed UI frame adoption or subtitled snapshot used the requested frame");
	evidence << "docked\t" << Video().GetZoom() << "\tpending-request-versus-accepted\t640\t360\trequested=1 accepted=0 raw-color=195,95,27 accepted-color=200,95,20\n";
	queue.Until([&] { return Video().Snapshot().displayed_frame == 1 && !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
	Video().Seek(0);
	WaitFrame(0);
	Draw(0);
	invariant();
	std::array<vl::WString, 6> const labels{L"Save PNG snapshot", L"Copy image to Clipboard", L"Save PNG snapshot (no subtitles)",
											L"Copy image to Clipboard (no subtitles)", L"Copy coordinates to Clipboard", L"Reset Video Pan"};
	Point delivered_context_point;
	auto popup_at = [&](Point local) {
		auto& host = Video().GetWindow();
		host.ForceCalculateSizeImmediately();
		smoke::OwnedKeyIo host_io(host);
		auto const bounds = Video().GetDisplayComposition()->GetGlobalBounds();
		bool delivered = false;
		auto& mouse_down = Video().GetDisplayComposition()->GetEventReceiver()->mouseDown;
		auto observer = mouse_down.AttachLambda([&](auto *, GuiMouseEventArgs& args) {
			if (args.button == NativeMouseButton::Right) {
				delivered = true;
				delivered_context_point = Point(args.x, args.y);
			}
		});
		auto detach_observer = agi::make_scope_exit([&] { mouse_down.Detach(observer); });
		Point const requested(bounds.x1 + local.x, bounds.y1 + local.y);
		auto *native = host.GetNativeWindow();
		auto const rounded = native->Convert(native->Convert(requested));
		host_io.Run(vl::WString(L"!RightClick:") + vl::itow(requested.x) + L"," + vl::itow(requested.y));
		Require(delivered, "Owned right-click did not deliver a native display mouse event");
		Require(delivered_context_point == Point(rounded.x - bounds.x1, rounded.y - bounds.y1), "Delivered video pointer does not match native DPI input rounding");
		std::ofstream("video-context-input.tsv", std::ios::app) << workspace->IsVideoDetached() << '\t' << Video().GetZoom() << '\t'
																<< local.x << ',' << local.y << '\t' << delivered_context_point.x << ',' << delivered_context_point.y << '\t'
																<< bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n';
		auto *menu = Video().GetContextMenu();
		Require(menu && menu->GetOpening() && menu->GetNativeWindow() != host.GetNativeWindow() && menu->GetNativeWindow()->GetParent() == host.GetNativeWindow(), "Native video right-click did not open its distinct owned context popup");
		menu->ForceCalculateSizeImmediately();
		Require(menu->GetToolstripItems().Count() == 9, "Video context does not contain exact wx six buttons and three separators");
		std::array<int, 9> const indices{0, 1, -1, 2, 3, -1, 4, -1, 5};
		for (vl::vint position = 0; position < 9; ++position) {
			auto *item = menu->GetToolstripItems().Get(position);
			auto const index = indices[static_cast<std::size_t>(position)];
			if (index < 0)
				Require(item && !dynamic_cast<GuiMenuButton *>(item), "Video context wx separator position contains an action");
			else {
				auto *button = Video().GetContextButton(static_cast<std::size_t>(index));
				Require(item == button && button->GetText() == labels[static_cast<std::size_t>(index)] && button->GetEnabled(), "Video context wx action text, order or live loaded-state guard differs");
			}
		}
		return menu;
	};
	auto center = [&] {
		auto const display = Video().GetDisplayComposition()->GetGlobalBounds();
		auto const visible = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
		auto const left = std::max(display.x1, visible.x1), right = std::min(display.x2, visible.x2);
		auto const top = std::max(display.y1, visible.y1), bottom = std::min(display.y2, visible.y2);
		Require(right > left && bottom > top, "Context input has no visible video image area");
		return Point((left + right) / 2 - display.x1, (top + bottom) / 2 - display.y1);
	};
	auto leaf = [&](std::size_t index) {
		auto *popup = Video().GetContextMenu();
		smoke::OwnedKeyIo popup_io(*popup);
		Click(popup_io, Video().GetContextButton(index)->GetBoundsComposition());
		DrainClose(*popup);
		Require(!popup->GetOpening(), "Native video context leaf did not dismiss its owned popup");
		invariant();
	};
	for (bool detached : {false, true}) {
		workspace->SetVideoDetached(detached);
		auto const name = detached ? std::string("detached") : std::string("docked");
		double previous_fit_zoom = 0;
		for (double zoom : {.73, 2.0}) {
			if (detached)
				Video().GetWindow().SetClientSize(zoom == .73 ? Size(900, 500) : Size(1100, 850));
			else
				Require(Video().SetZoom(zoom), "Could not select context snapshot zoom");
			Video().GetWindow().ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			if (detached) {
				Require(Video().GetZoom() > 0 && Video().GetZoom() != previous_fit_zoom, "Different detached host sizes did not produce different actual fit zooms");
				previous_fit_zoom = Video().GetZoom();
			}
			auto const image = Video().CaptureFrameRgba(false);
			auto const raw = Video().CaptureFrameRgba(true);
			raw_oracle(raw);
			Require(image.width == 640 && image.height == 360 && image.rgba.size() == raw.rgba.size() && image.rgba != raw.rgba, "Subtitled snapshot lost natural geometry or visible ASS overlay independently of zoom");
			int glyph_pixels = 0;
			for (int y = 0; y < image.height; ++y)
				for (int x = 0; x < image.width; ++x) {
					auto const at = (static_cast<std::size_t>(y) * image.width + x) * 4;
					int difference = 0;
					for (std::size_t channel = 0; channel < 3; ++channel)
						difference += std::abs(static_cast<int>(image.rgba[at + channel]) - raw.rgba[at + channel]);
					if (difference > 15) {
						Require(y > 220, "Subtitled natural capture changed source pixels outside the independent glyph region");
						++glyph_pixels;
					}
				}
			Require(glyph_pixels > 100, "Subtitled snapshot did not actually render the visible ASS glyph fixture");
			auto *popup = popup_at(center());
			if (zoom == .73)
				smoke::CaptureWindow(*popup, "video-context-" + name + ".bmp");
			leaf(1);
			image_equal(clipboard_image(), image);
			popup_at(center());
			leaf(3);
			raw_oracle(clipboard_image());
			evidence << name << '\t' << Video().GetZoom() << "\tclipboard-subtitled-and-raw\t640\t360\tverified\n";
			invariant();
		}
		if (!detached)
			Require(Video().SetZoom(.73), "Could not reset context coordinate zoom");
		Video().GetWindow().ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto const point = center();
		auto const area = Video().GetDisplayComposition()->GetCachedClientArea();
		auto const surface = Video().DebugSurfaceSnapshot();
		popup_at(point);
		auto const expected_x = ((static_cast<double>(delivered_context_point.x) * surface.width / area.Width()) - surface.viewport.x) * 1280 / surface.viewport.width;
		auto const expected_y = ((static_cast<double>(delivered_context_point.y) * surface.height / area.Height()) - (surface.height - surface.viewport.y - surface.viewport.height)) * 720 / surface.viewport.height;
		leaf(4);
		auto reader = local_clipboard->ReadClipboard();
		Require(reader && reader->ContainsText(), "Context coordinates were not written to fake clipboard");
		auto const text = FromGac(reader->GetText());
		auto const comma = text.find(',');
		evidence << name << "\t" << Video().GetZoom() << "\tcoordinate-diagnostic\t" << area.Width() << '\t' << area.Height()
				 << "\trequested=" << point.x << ',' << point.y << " delivered=" << delivered_context_point.x << ',' << delivered_context_point.y
				 << " surface=" << surface.width << ',' << surface.height << " viewport=" << surface.viewport.x << ',' << surface.viewport.y << ',' << surface.viewport.width << ',' << surface.viewport.height
				 << " expected=" << expected_x << ',' << expected_y << " copied=" << text << '\n'
				 << std::flush;
		Require(comma != std::string::npos && text.find(',', comma + 1) == std::string::npos &&
					std::abs(std::stod(text.substr(0, comma)) - expected_x) < .01 && std::abs(std::stod(text.substr(comma + 1)) - expected_y) < .01,
				"Copied context coordinates do not match clicked script-resolution point");
		evidence << name << '\t' << Video().GetZoom() << "\tcoordinates\t1280\t720\t" << text << '\n';
		auto const zoom_before_reset = Video().GetZoom();
		popup_at(center());
		leaf(5);
		Require(Video().GetZoom() == zoom_before_reset, "Reset Video Pan changed selected zoom");
		if (!detached) {
			Require(Video().SetZoom(3.5), "Could not establish oversize context pan fixture");
			window->SetClientSize(Size(1100, 900));
			window->ForceCalculateSizeImmediately();
			panel.image_scroll->CalculateView();
			auto *horizontal = panel.image_scroll->GetHorizontalScroll();
			auto *vertical = panel.image_scroll->GetVerticalScroll();
			Require(horizontal->GetMaxPosition() > 0 && vertical->GetMaxPosition() > 0, "Context pan reset fixture has no scrollable source edges");
			horizontal->SetPosition(horizontal->GetMaxPosition() / 2);
			vertical->SetPosition(vertical->GetMaxPosition() / 2);
			window->ForceCalculateSizeImmediately();
			Require(horizontal->GetPosition() > 0 && vertical->GetPosition() > 0, "Context pan reset fixture remained at origin");
			auto const scroll_before = Point(horizontal->GetPosition(), vertical->GetPosition());
			auto const local = center();
			auto const bounds = Video().GetDisplayComposition()->GetGlobalBounds();
			smoke::OwnedKeyIo input(Video().GetWindow());
			input.Run(vl::WString(L"!MouseMove:") + vl::itow(bounds.x1 + local.x) + L"," + vl::itow(bounds.y1 + local.y));
			input.Run(L"!MouseWheelUp:2,ctrl");
			input.Run(L"!MouseWheelUp:1,shift");
			Draw(0);
			auto const transformed = Video().DebugSurfaceSnapshot().content_transform;
			Require(transformed.zoom > 1 && (transformed.pan_x != 0 || transformed.pan_y != 0), "Context reset fixture did not transform video content through native input");
			popup_at(center());
			leaf(5);
			auto const reset = Video().DebugSurfaceSnapshot().content_transform;
			Require(reset.zoom == 1 && reset.pan_x == 0 && reset.pan_y == 0 && horizontal->GetPosition() == scroll_before.x && vertical->GetPosition() == scroll_before.y && Video().GetZoom() == 3.5, "Native Reset Video Pan did not reset content while preserving specified zoom and scroll");
			smoke::CaptureWindow(*window, "video-context-pan-reset.bmp");
			Require(Video().SetZoom(.73), "Could not restore context snapshot zoom after pan reset");
		}
		popup_at(center());
		smoke::OwnedKeyIo popup_io(*Video().GetContextMenu());
		popup_io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
		DrainClose(*Video().GetContextMenu());
		Require(!Video().GetContextMenu()->GetOpening() && Video().Snapshot().loaded, "Escape did not dismiss context without closing video");
		invariant();
	}
	Video().GetWindow().SetClientSize(Size(1000, 800));
	Video().GetWindow().ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto const letterbox_surface = Video().DebugSurfaceSnapshot();
	auto const letterbox_area = Video().GetDisplayComposition()->GetCachedClientArea();
	auto const image_top = static_cast<double>(letterbox_surface.height - letterbox_surface.viewport.y - letterbox_surface.viewport.height) * letterbox_area.Height() / letterbox_surface.height;
	Require(image_top > 8, "Detached context fixture did not produce an actual top letterbox margin");
	Point const outside(letterbox_area.Width() / 2, static_cast<vl::vint>(image_top) - 5);
	popup_at(outside);
	auto const outside_y = (static_cast<double>(delivered_context_point.y) * letterbox_surface.height / letterbox_area.Height() - (letterbox_surface.height - letterbox_surface.viewport.y - letterbox_surface.viewport.height)) * 720 / letterbox_surface.viewport.height;
	leaf(4);
	auto const outside_text = FromGac(local_clipboard->ReadClipboard()->GetText());
	auto const outside_comma = outside_text.find(',');
	evidence << "detached\t" << Video().GetZoom() << "\tletterbox-coordinate-diagnostic\t" << letterbox_area.Width() << '\t' << letterbox_area.Height()
			 << "\trequested=" << outside.x << ',' << outside.y << " delivered=" << delivered_context_point.x << ',' << delivered_context_point.y
			 << " expected-y=" << outside_y << " copied=" << outside_text << '\n'
			 << std::flush;
	Require(outside_comma != std::string::npos && outside_y < 0 && std::abs(std::stod(outside_text.substr(outside_comma + 1)) - outside_y) < .01,
			"Context coordinates outside the letterbox were clamped or rejected instead of using script-resolution transform");
	evidence << "detached\t" << Video().GetZoom() << "\tletterbox-coordinates\t1280\t720\t" << outside_text << '\n';
	smoke::CaptureWindow(Video().GetWindow(), "video-context-letterbox.bmp");
	std::filesystem::create_directories("video-context-output");
	for (bool raw : {false, true}) {
		dialogs->save_path = raw ? agi::fs::path(L"video-context-output/字幕 raw.extension") : agi::fs::path(L"video-context-output/片段 café");
		auto const path = raw ? dialogs->save_path : agi::fs::path(dialogs->save_path.wstring() + L".png");
		auto const expected = Video().CaptureFrameRgba(raw);
		auto const saves = dialogs->saves;
		popup_at(center());
		leaf(raw ? 2 : 0);
		Require(dialogs->saves == saves + 1 && std::filesystem::is_regular_file(path), "Context snapshot did not request exactly one Unicode filename or preserve extension policy");
		std::ifstream bytes(path, std::ios::binary);
		std::array<unsigned char, 8> signature{};
		bytes.read(reinterpret_cast<char *>(signature.data()), signature.size());
		Require(signature == std::array<unsigned char, 8>{137, 80, 78, 71, 13, 10, 26, 10}, "Context save did not write actual PNG bytes");
		image_equal(ReadNativeImage(GetCurrentController()->ImageService()->CreateImageFromFile(vl::WString(path.c_str()))), expected);
		evidence << "detached\t" << Video().GetZoom() << '\t' << (raw ? "save-raw" : "save-subtitled") << "\t640\t360\t" << agi::fs::PathToString(path) << '\n';
	}
	dialogs->allow_save_cancel = true;
	dialogs->save_path.clear();
	auto const saves = dialogs->saves;
	auto const errors_before = errors.size();
	popup_at(center());
	leaf(0);
	Require(dialogs->saves == saves + 1 && errors.size() == errors_before, "Cancelled snapshot emitted an error or skipped its chooser");
	dialogs->allow_save_cancel = false;
	dialogs->save_path = "video-context-missing-directory/fail.png";
	Require(!std::filesystem::exists(dialogs->save_path.parent_path()), "Snapshot failure fixture unexpectedly exists");
	popup_at(center());
	leaf(2);
	Require(errors.size() == errors_before + 1 && !errors.back().empty() && !std::filesystem::exists(dialogs->save_path), "Snapshot save failure was hidden or created a misleading output");
	evidence << "detached\t" << Video().GetZoom() << "\tsave-failure\t640\t360\t" << errors.back() << '\n';
	errors.pop_back();
	popup_at(center());
	auto *popup = Video().GetContextMenu();
	Require(Commands().Execute("video/close"), "Context source-close command was unavailable");
	DrainClose(*popup);
	Require(!popup->GetOpening() && !Video().Snapshot().loaded && !workspace->IsVideoDetached() && Video().GetWindow().GetNativeWindow() == window->GetNativeWindow(), "Closing a source retained the context popup or detached media authority");
	Require(GetCurrentController()->ClipboardService() == local_clipboard && State() == before, "Context source-close changed clipboard service or document");
	decode->cropped = true;
	decode->corner_markers = true;
	Video().SetSubtitles(nullptr);
	OpenVideo();
	Require(Video().Snapshot().width == 608 && Video().Snapshot().height == 336 && workspace->IsVideoDetached(), "Cropped source did not adopt visible geometry or restore wanted detachment");
	auto const cropped_generation = Video().Snapshot().source_generation;
	auto cropped_oracle = [&](CompositedVideoFrameImage const& image) {
		Require(image.width == 608 && image.height == 336 && image.rgba.size() == 608 * 336 * 4, "Cropped snapshot retained storage padding or applied SAR pixel resampling");
		std::array<std::array<unsigned char, 4>, 4> const corners{{{240, 35, 25, 255}, {25, 220, 45, 255}, {30, 65, 240, 255}, {235, 200, 30, 255}}};
		for (int y = 0; y < 336; ++y)
			for (int x = 0; x < 608; ++x) {
				auto expected = Color(0);
				if (x < 48 && y < 52)
					expected = corners[0];
				else if (x >= 560 && y < 52)
					expected = corners[1];
				else if (x < 48 && y >= 284)
					expected = corners[2];
				else if (x >= 560 && y >= 284)
					expected = corners[3];
				auto const at = (static_cast<std::size_t>(y) * 608 + x) * 4;
				for (std::size_t channel = 0; channel < 4; ++channel)
					Require(std::abs(static_cast<int>(image.rgba[at + channel]) - expected[channel]) <= 1, "Cropped snapshot lost the independent storage-origin corner marker extents");
			}
	};
	for (Size size : {Size(900, 500), Size(1100, 850)}) {
		Video().GetWindow().SetClientSize(size);
		Video().GetWindow().ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto const surface = Video().DebugSurfaceSnapshot();
		Require(surface.viewport.height > 0 && std::abs(static_cast<double>(surface.viewport.width) / surface.viewport.height - 608.0 * 1.5 / 336.0) < .03,
				"Cropped source display ignored SAR while natural snapshots remained unresampled");
		for (std::size_t index : {std::size_t{1}, std::size_t{3}}) {
			auto *menu = popup_at(center());
			smoke::OwnedKeyIo popup_io(*menu);
			Click(popup_io, Video().GetContextButton(index)->GetBoundsComposition());
			DrainClose(*menu);
			Require(!menu->GetOpening(), "Cropped snapshot menu leaf did not dismiss its popup");
			cropped_oracle(clipboard_image());
			Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
						Video().Snapshot().source_generation == cropped_generation && Video().Snapshot().displayed_frame == 0 && Video().Snapshot().requested_frame == 0 &&
						workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
					"Cropped context snapshot changed document/history, frame or source authority");
			evidence << "detached-crop\t" << Video().GetZoom() << '\t' << (index == 1 ? "clipboard-subtitled" : "clipboard-raw") << "\t608\t336\tstorage=640,360 crop=16,12,608,336 SAR=1.5 corners=48x52\n";
		}
	}
	smoke::CaptureWindow(Video().GetWindow(), "video-context-cropped-sar.bmp");
	Require(static_cast<bool>(evidence), "Could not write repeatable context-menu state evidence");
	Pass("MediaVideoContextUsesOwnedWxMenuNaturalSnapshotsAndLocalClipboard");
}

void MediaSmoke::VideoContextShortcuts() {
	auto *local_clipboard = dynamic_cast<CountedClipboardService *>(GetCurrentController()->ClipboardService());
	Require(local_clipboard, "Context shortcut scenario requires counted process-local clipboard before window creation");
	Reset(false, false, true);
	Editor().GetTextEditor()->SetText(LR"({\alpha&HFF&}Native text selection)");
	decode->width = 640;
	decode->height = 360;
	std::filesystem::create_directories("video-shortcut-output");
	dialogs->save_path = "video-shortcut-output/native-save.png";
	std::array<std::string, 6> const names{"video/frame/save", "video/frame/copy", "video/frame/save/raw", "video/frame/copy/raw", "video/copy_coordinates", "video/pan_reset"};
	std::ofstream trace("video-context-shortcuts.tsv");
	trace << "stage\tcontext\tcommand\tsaves\tclipboard_writes\tframe\tvalue\n";
	auto bind = [&](std::string const& context) {
		auto map = hotkeys->GetHotkeyMap();
		map.clear();
		for (std::size_t index = 0; index < names.size(); ++index)
			map.emplace(names[index], agi::hotkey::Combo(context, names[index], "F" + std::to_string(index + 2)));
		hotkeys->SetHotkeyMap(map);
	};
	auto no_execution = [&](char const *stage) {
		auto const saves = dialogs->saves, writes = local_clipboard->writes;
		auto const state = State();
		auto const previous_map = hotkeys->GetHotkeyMap();
		bind("GacUI");
		auto restore_map = agi::make_scope_exit([&] { hotkeys->SetHotkeyMap(previous_map); });
		Commands().RefreshState();
		smoke::RequireIsolatedKeyDesktop();
		auto handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		for (std::size_t index = 0; index < names.size(); ++index) {
			auto const& name = names[index];
			if (!Editor().CommandsBlocked())
				Require(!Video().ContextCommandEnabled(name), "Guarded source authority still enabled a context action");
			Require(!Video().GetContextButton(index)->GetEnabled(), "Shared source/modal guard left a native context action enabled");
			Require(Commands().Execute(name), "Guarded context command was not recognized and consumed");
			auto const key = static_cast<WPARAM>(VK_F2 + index);
			auto const scan = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
			SendMessageW(handle, WM_KEYDOWN, key, static_cast<LPARAM>(1u | (scan << 16)));
			SendMessageW(handle, WM_KEYUP, key, static_cast<LPARAM>(1u | (scan << 16) | (1u << 30) | (1u << 31)));
		}
		Require(dialogs->saves == saves && local_clipboard->writes == writes && State() == state,
				"Guarded context command invoked chooser/clipboard or changed the document");
		trace << stage << "\tguard\tall-six\t" << saves << '\t' << writes << '\t' << Video().Snapshot().displayed_frame << "\tconsumed-without-execution\n";
	};
	bind("Video");
	for (auto const& name : names)
		Require(!Video().ContextCommandEnabled(name), "Empty video enabled an export or pan context command");
	no_execution("empty-source");
	dialogs->path = "broken.video";
	Require(Commands().Execute("video/open"), "Could not open failed source fixture for context guards");
	queue.Until([&] { return !Video().Snapshot().opening; });
	Require(!Video().Snapshot().loaded && !Video().Snapshot().last_open.error.empty(), "Failed source guard fixture did not actually fail");
	no_execution("failed-first-open");
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "Could not enter pending initial-open context guard");
	open_gate->WaitEntered();
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(Video().Snapshot().opening && !Video().Snapshot().loaded, "Pending initial-open context fixture already adopted a source");
	no_execution("pending-first-open");
	Require(Commands().Execute("gacui/video/cancel-open"), "Pending initial-open cancellation command was unavailable");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; });
	OpenVideo();
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Context shortcut scene has no generated workspace view");
	auto const panel = layout->GetVideoPanelView();
	auto const before = State();
	auto const generation = Video().Snapshot().source_generation;
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto invariant = [&] {
		Require(GetCurrentController()->ClipboardService() == local_clipboard, "Context shortcut bypassed mandatory local clipboard substitution");
		Require(State() == before && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Video().Snapshot().source_generation == generation && Video().Snapshot().displayed_frame == 0 && Video().Snapshot().requested_frame == 0 &&
					workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
				"Context shortcut changed shared document/history, frame, source or playback authority");
	};
	auto settle_layout = [&] {
		auto& host = Video().GetWindow();
		for (int pass = 0; pass < 3; ++pass) {
			host.ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(host);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			host.ForceCalculateSizeImmediately();
		}
	};
	auto visible_point = [&](int divisor) {
		auto const display = Video().GetDisplayComposition()->GetGlobalBounds();
		auto const visible = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
		auto const left = std::max(display.x1, visible.x1), right = std::min(display.x2, visible.x2);
		auto const top = std::max(display.y1, visible.y1), bottom = std::min(display.y2, visible.y2);
		trace << "pointer-layout\t" << Commands().KeyboardContext() << "\tfixture\t" << dialogs->saves << '\t' << local_clipboard->writes << "\t" << Video().Snapshot().displayed_frame
			  << "\tsource=" << Video().Snapshot().width << ',' << Video().Snapshot().height << " display=" << display.x1 << ',' << display.y1 << ',' << display.x2 << ',' << display.y2
			  << " clip=" << visible.x1 << ',' << visible.y1 << ',' << visible.x2 << ',' << visible.y2;
		for (auto *scroll : {panel.image_scroll->GetHorizontalScroll(), panel.image_scroll->GetVerticalScroll()})
			trace << " scroll=" << scroll->GetPosition() << ',' << scroll->GetMaxPosition();
		trace << '\n'
			  << std::flush;
		Require(right > left && bottom > top, "Shortcut pointer scene has no visible display area");
		return Point(left + (right - left) / divisor, top + (bottom - top) / divisor);
	};
	auto focus_video = [&] {
		settle_layout();
		auto const point = visible_point(2);
		Key(vl::WString(L"!LeftClick:") + vl::itow(point.x) + L"," + vl::itow(point.y));
		Require(Commands().KeyboardContext() == "Video" && window->GetGraphicsHost()->GetFocusedComposition() == Video().GetDisplayComposition(),
				"Native visible video click did not focus Video context");
	};
	Point delivered_mouse;
	auto move_pointer = [&](int divisor) {
		auto& host = Video().GetWindow();
		settle_layout();
		auto const point = visible_point(divisor);
		auto const bounds = Video().GetDisplayComposition()->GetGlobalBounds();
		auto const rounded = host.GetNativeWindow()->Convert(host.GetNativeWindow()->Convert(point));
		bool delivered = false;
		auto& movement = Video().GetDisplayComposition()->GetEventReceiver()->mouseMove;
		auto observer = movement.AttachLambda([&](auto *, GuiMouseEventArgs& args) { delivered_mouse = Point(args.x, args.y); delivered = true; });
		auto detach = agi::make_scope_exit([&] { movement.Detach(observer); });
		smoke::OwnedKeyIo host_io(host);
		host_io.Run(vl::WString(L"!MouseMove:") + vl::itow(point.x) + L"," + vl::itow(point.y));
		Require(delivered && delivered_mouse == Point(rounded.x - bounds.x1, rounded.y - bounds.y1), "Latest context pointer was not delivered with native DPI rounding");
	};
	Point reset_scroll_position;
	auto pan = [&] {
		Require(!workspace->IsVideoDetached() && Video().SetZoom(3.5), "Pan shortcut fixture requires an oversized docked image");
		window->SetClientSize(Size(1100, 900));
		window->ForceCalculateSizeImmediately();
		panel.image_scroll->CalculateView();
		for (auto *scroll : {panel.image_scroll->GetHorizontalScroll(), panel.image_scroll->GetVerticalScroll()}) {
			Require(scroll->GetMaxPosition() > 1, "Pan shortcut fixture has no actual scrollable source edge");
			scroll->SetPosition(scroll->GetMaxPosition() / 2);
		}
		window->ForceCalculateSizeImmediately();
		settle_layout();
		reset_scroll_position = Point(panel.image_scroll->GetHorizontalScroll()->GetPosition(), panel.image_scroll->GetVerticalScroll()->GetPosition());
		auto const point = visible_point(2);
		Key(vl::WString(L"!MouseMove:") + vl::itow(point.x) + L"," + vl::itow(point.y));
		Key(L"!MouseWheelUp:2,ctrl");
		Key(L"!MouseWheelUp:1,shift");
		Draw(0);
		auto const transform = Video().DebugSurfaceSnapshot().content_transform;
		Require(transform.zoom > 1 && (transform.pan_x != 0 || transform.pan_y != 0), "Shortcut pan fixture did not transform content through native input");
	};
	auto check_action = [&](std::size_t index, int saves, int writes) {
		Require(dialogs->saves == saves + (index == 0 || index == 2 ? 1 : 0) && local_clipboard->writes == writes + (index == 1 || index == 3 || index == 4 ? 1 : 0),
				"Native context command executed zero or multiple chooser/clipboard actions");
		if (index == 0 || index == 2) {
			auto image = ReadNativeImage(GetCurrentController()->ImageService()->CreateImageFromFile(vl::WString(dialogs->save_path.c_str())));
			Require(image.width == 640 && image.height == 360, "Shortcut snapshot save changed natural frame dimensions");
		}
		if (index == 1 || index == 3) {
			auto reader = local_clipboard->ReadClipboard();
			Require(reader && reader->ContainsImage(), "Copy shortcut did not publish an image to local clipboard");
			auto image = ReadNativeImage(reader->GetImage());
			Require(image.width == 640 && image.height == 360, "Copy shortcut changed natural frame dimensions");
		}
		if (index == 4) {
			auto const surface = Video().DebugSurfaceSnapshot();
			auto const area = Video().GetDisplayComposition()->GetCachedClientArea();
			auto const x = (static_cast<double>(delivered_mouse.x) * surface.width / area.Width() - surface.viewport.x) * 64 / surface.viewport.width;
			auto const y = (static_cast<double>(delivered_mouse.y) * surface.height / area.Height() - (surface.height - surface.viewport.y - surface.viewport.height)) * 32 / surface.viewport.height;
			auto reader = local_clipboard->ReadClipboard();
			Require(reader && reader->ContainsText(), "Coordinate shortcut did not publish text to local clipboard");
			auto const text = FromGac(reader->GetText());
			auto const comma = text.find(',');
			trace << "latest-pointer\t" << Commands().KeyboardContext() << "\t" << names[index] << '\t' << dialogs->saves << '\t' << local_clipboard->writes << "\t0\texpected=" << x << ',' << y << " copied=" << text << '\n'
				  << std::flush;
			Require(comma != std::string::npos && std::abs(std::stod(text.substr(0, comma)) - x) < .01 && std::abs(std::stod(text.substr(comma + 1)) - y) < .01,
					"Coordinate shortcut retained a stale right-click point instead of latest delivered mouse movement");
		}
		if (index == 5) {
			auto const transform = Video().DebugSurfaceSnapshot().content_transform;
			Require(transform.zoom == 1 && transform.pan_x == 0 && transform.pan_y == 0 && panel.image_scroll->GetHorizontalScroll()->GetPosition() == reset_scroll_position.x && panel.image_scroll->GetVerticalScroll()->GetPosition() == reset_scroll_position.y && Video().GetZoom() == 3.5,
					"Pan reset shortcut did not reset content while preserving specified zoom and actual scroll");
		}
		invariant();
	};
	Video().SeekForPlayback(1);
	Require(Video().Snapshot().requested_frame == 1 && Video().Snapshot().displayed_frame == 0 && Video().Snapshot().frame_pending,
			"Shared context dispatcher pending-decode fixture did not retain an accepted frame");
	for (auto const& name : names)
		Require(Video().ContextCommandEnabled(name), "Shared context readiness incorrectly blocked retained accepted frame during decode");
	for (auto const& [command, expected_frame] : {std::pair{names[1], 0}, std::pair{names[3], 1}}) {
		auto const writes = local_clipboard->writes;
		Require(Commands().Execute(command) && local_clipboard->writes == writes + 1, "Shared dispatcher did not export retained/pending frame exactly once");
		auto reader = local_clipboard->ReadClipboard();
		Require(reader && reader->ContainsImage(), "Shared pending-frame command did not publish local clipboard image");
		auto image = ReadNativeImage(reader->GetImage());
		Require(image.width == 640 && image.height == 360 && image.rgba.size() == 640 * 360 * 4, "Shared pending-frame export changed natural geometry");
		auto const expected = Color(expected_frame);
		for (std::size_t at = 0; at < image.rgba.size(); at += 4)
			for (std::size_t channel = 0; channel < 4; ++channel)
				Require(std::abs(static_cast<int>(image.rgba[at + channel]) - expected[channel]) <= 1, "Shared pending-frame command confused accepted subtitles and requested raw frame authority");
		Require(Video().Snapshot().requested_frame == 1 && Video().Snapshot().displayed_frame == 0, "Shared export adopted pending UI frame callbacks synchronously");
		trace << "pending-frame\tapplication\t" << command << '\t' << dialogs->saves << '\t' << local_clipboard->writes << "\t0\traw-requested=1 accepted=0\n";
	}
	queue.Until([&] { return Video().Snapshot().displayed_frame == 1 && !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
	Video().Seek(0);
	WaitFrame(0);
	Draw(0);
	invariant();
	for (std::string const context : {"Video", "Default", "GacUI"}) {
		bind(context);
		for (std::size_t index = 0; index < names.size(); ++index) {
			if (index == 5)
				pan();
			else
				Require(Video().SetZoom(.73), "Could not set representative context shortcut zoom");
			window->ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			if (context == "Video")
				focus_video();
			else
				Focus(Editor().GetButton(EditorAction::Save));
			Require(Commands().KeyboardContext() == (context == "Video" ? "Video" : ""), "Real native focus selected wrong shortcut context");
			move_pointer(3);
			dialogs->save_path = "video-shortcut-output/" + context + "-" + std::to_string(index) + ".png";
			auto const saves = dialogs->saves, writes = local_clipboard->writes;
			Key(vl::WString(L"!KeyPress:F") + vl::itow(static_cast<vl::vint>(index + 2)));
			check_action(index, saves, writes);
			trace << "native-key\t" << context << '\t' << names[index] << '\t' << dialogs->saves << '\t' << local_clipboard->writes << "\t0\texactly-once\n";
			if (index == 5)
				pan();
			auto const repeated_saves = dialogs->saves, repeated_writes = local_clipboard->writes;
			Require(Commands().Execute(names[index], true), "Known nonrepeating context command did not consume repeat");
			smoke::RequireIsolatedKeyDesktop();
			auto handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
			auto const key = static_cast<WPARAM>(VK_F2 + index);
			auto const scan = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC);
			SendMessageW(handle, WM_KEYDOWN, key, static_cast<LPARAM>(1u | (scan << 16) | (1u << 30)));
			SendMessageW(handle, WM_KEYUP, key, static_cast<LPARAM>(1u | (scan << 16) | (1u << 30) | (1u << 31)));
			Require(dialogs->saves == repeated_saves && local_clipboard->writes == repeated_writes && (index != 5 || Video().DebugSurfaceSnapshot().content_transform.zoom > 1),
					"Native repeated key or repeated dispatcher command executed nonrepeating context action");
			invariant();
		}
	}
	bind("Video");
	Require(Video().SetZoom(.73), "Could not restore video shortcut zoom");
	window->ForceCalculateSizeImmediately();
	focus_video();
	auto remapped = hotkeys->GetHotkeyMap();
	remapped.erase(names[1]);
	remapped.emplace(names[1], agi::hotkey::Combo("Video", names[1], "F12"));
	hotkeys->SetHotkeyMap(remapped);
	auto const remap_writes = local_clipboard->writes;
	Key(L"!KeyPress:F3");
	Require(local_clipboard->writes == remap_writes, "Live context remapping retained old copy chord");
	Key(L"!KeyPress:F12");
	Require(local_clipboard->writes == remap_writes + 1, "Live context remapping did not execute new native copy chord exactly once");
	Focus(Editor().GetTextEditor());
	Editor().GetTextEditor()->SetCaret(TextPos(0, 13), TextPos(0, 19));
	auto protected_map = hotkeys->GetHotkeyMap();
	protected_map.emplace(names[1], agi::hotkey::Combo("Default", names[1], "Ctrl-C"));
	hotkeys->SetHotkeyMap(protected_map);
	Key(L"!KeyPress:Ctrl+C");
	auto text_reader = local_clipboard->ReadClipboard();
	Require(text_reader && text_reader->ContainsText() && text_reader->GetText() == L"Native" && !text_reader->ContainsImage(), "Editable native Ctrl-C was diverted to video snapshot copy");
	Require(Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 13) && Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 19), "Native Ctrl-C changed the protected body selection");
	bind("Video");
	focus_video();
	auto open_popup = [&] {
		settle_layout();
		auto const point = visible_point(2);
		smoke::OwnedKeyIo host_io(Video().GetWindow());
		host_io.Run(vl::WString(L"!RightClick:") + vl::itow(point.x) + L"," + vl::itow(point.y));
		auto *menu = Video().GetContextMenu();
		Require(menu && menu->GetOpening() && menu->GetNativeWindow()->GetParent() == Video().GetWindow().GetNativeWindow(), "Context shortcut scene did not open actual owned native popup");
		for (int phase = 0; phase < 2; ++phase) {
			menu->ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(*menu);
			menu->GetGraphicsHost()->RequestRender();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		return menu;
	};
	for (std::size_t index = 0; index < names.size(); ++index) {
		if (index == 5)
			pan();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto *menu = open_popup();
		if (index == 4) {
			auto const area = Video().GetDisplayComposition()->GetCachedClientArea();
			auto const point = visible_point(2);
			auto const bounds = Video().GetDisplayComposition()->GetGlobalBounds();
			auto const rounded = Video().GetWindow().GetNativeWindow()->Convert(Video().GetWindow().GetNativeWindow()->Convert(point));
			delivered_mouse = Point(rounded.x - bounds.x1, rounded.y - bounds.y1);
			Require(area.Width() > 0, "Popup coordinate scene has no source display");
		}
		auto const saves = dialogs->saves, writes = local_clipboard->writes;
		smoke::OwnedKeyIo popup_io(*menu);
		Click(popup_io, Video().GetContextButton(index)->GetBoundsComposition());
		DrainClose(*menu);
		Require(!menu->GetOpening(), "Shared context menu action did not dismiss popup");
		check_action(index, saves, writes);
	}
	Require(Video().SetZoom(.73), "Could not restore zoom after native context menu commands");
	window->ForceCalculateSizeImmediately();
	auto *menu = open_popup();
	smoke::CaptureWindow(*menu, "video-context-shortcut-popup.bmp");
	auto const popup_saves = dialogs->saves, popup_writes = local_clipboard->writes;
	smoke::OwnedKeyIo popup_io(*menu);
	popup_io.Run(L"!KeyPress:F2");
	popup_io.Run(L"!Type:leak");
	Require(dialogs->saves == popup_saves && local_clipboard->writes == popup_writes && State() == before && menu->GetOpening(), "Popup-owned key input leaked into context shortcut or underlying document");
	popup_io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	DrainClose(*menu);
	smoke::CaptureWindow(*window, "video-context-shortcut-main.bmp");
	workspace->SetVideoDetached(true);
	auto *detached = workspace->GetDetachedVideoWindow();
	Require(detached && detached->GetOpening() && detached->GetShortcutKeyManager() != window->GetShortcutKeyManager(), "Detached context shortcut did not acquire its owned keyboard manager");
	Video().GetWindow().ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	smoke::OwnedKeyIo detached_io(*detached);
	Click(detached_io, Video().GetDisplayComposition());
	Require(detached->GetGraphicsHost()->GetFocusedComposition() == Video().GetDisplayComposition(), "Native detached display click did not select video focus");
	menu = open_popup();
	menu->Hide();
	DrainClose(*menu);
	move_pointer(3);
	auto const detached_saves = dialogs->saves, detached_writes = local_clipboard->writes;
	detached_io.Run(L"!KeyPress:F6");
	check_action(4, detached_saves, detached_writes);
	move_pointer(4);
	auto const second_detached_writes = local_clipboard->writes;
	detached_io.Run(L"!KeyPress:F3");
	Require(local_clipboard->writes == second_detached_writes + 1, "Detached video copy key did not execute exactly once on correct host");
	smoke::CaptureWindow(*detached, "video-context-shortcut-detached.bmp");
	auto window_keys = hotkeys->GetHotkeyMap();
	window_keys.emplace("app/bring_to_front", agi::hotkey::Combo("GacUI", "app/bring_to_front", "F8"));
	window_keys.emplace("app/maximize", agi::hotkey::Combo("GacUI", "app/maximize", "F9"));
	hotkeys->SetHotkeyMap(window_keys);
	auto *main_native = window->GetNativeWindow();
	auto *detached_native = detached->GetNativeWindow();
	auto const main_size = main_native->GetSizeState();
	auto const detached_size = detached_native->GetSizeState();
	detached_native->SetActivate();
	Require(detached_native->IsActivated() && !main_native->IsActivated(), "Could not activate the detached window for the window-command shortcuts");
	detached_io.Run(L"!KeyPress:F8");
	Require(main_native->IsActivated() && main_native->GetSizeState() == main_size && detached_native->GetSizeState() == detached_size,
			"Bring All to Front did not activate the main window while preserving both sizes");
	detached_native->SetActivate();
	detached_io.Run(L"!KeyPress:F9");
	Require(main_native->GetSizeState() == INativeWindow::Maximized && detached_native->GetSizeState() == detached_size,
			"Maximize from detached video did not target the document window");
	Key(L"!KeyPress:F9");
	Require(main_native->GetSizeState() == main_size && detached_native->GetSizeState() == detached_size, "Maximize did not restore the document window");
	invariant();
	workspace->SetVideoDetached(false);
	Focus(Editor().GetGrid());
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "Could not open context command modal guard fixture");
	auto *dialog = Editor().GetPasteOverDialog();
	Require(dialog && dialog->IsOpen() && Editor().CommandsBlocked(), "Context modal guard fixture did not acquire blocking authority");
	for (auto const *name : {"app/minimize", "app/maximize", "app/bring_to_front"}) {
		auto const state = Commands().QueryCommand(name);
		Require(state.exists && !state.enabled && Commands().Execute(name), "An open modal did not block a known window command");
	}
	Require(main_native->GetSizeState() == main_size && !main_native->IsActivated(), "Blocked window commands changed the main window state or focus");
	no_execution("modal-open");
	smoke::OwnedKeyIo modal_io(*dialog->GetWindow());
	dialog->GetWindow()->ForceCalculateSizeImmediately();
	auto *cancel = dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition();
	auto bounds = cancel->GetGlobalBounds();
	auto client = dialog->GetWindow()->GetClientSize();
	auto *hit = dialog->GetWindow()->GetGraphicsHost()->GetMainComposition()->FindVisibleComposition(
		Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2), true);
	bool hits_cancel = false;
	for (auto *node = hit; node; node = node->GetParent())
		hits_cancel = hits_cancel || node == cancel;
	std::ofstream cancel_layout("paste-context-cancel-layout.txt");
	cancel_layout << "client=" << client.x << ',' << client.y << " cancel=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
				  << " hits-cancel=" << hits_cancel << '\n';
	Require(static_cast<bool>(cancel_layout), "Could not write initial Paste Over native hit-test evidence");
	Require(bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y && hits_cancel,
			"Initial Paste Over Cancel is clipped or cannot receive native input before its first render");
	Click(modal_io, dialog->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
	DrainClose(*dialog->GetWindow());
	Require(Editor().CommandsBlocked(), "Context modal completion did not retain pending callback boundary");
	no_execution("modal-pending-completion");
	queue.Flush();
	Require(!Editor().CommandsBlocked(), "Context modal guard retained authority after completion dispatch");
	open_gate->Rearm();
	dialogs->path = "pending.video";
	Require(Commands().Execute("video/open"), "Could not enter context replacement-open guard fixture");
	open_gate->WaitEntered();
	Require(Video().Snapshot().loaded && Video().Snapshot().opening, "Context replacement guard fixture did not retain accepted source while opening");
	no_execution("pending-replacement-open");
	Require(Commands().Execute("gacui/video/cancel-open"), "Context replacement cancellation command was unavailable");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; });
	Require(Video().Snapshot().loaded, "Released replacement-open fixture unexpectedly lost accepted source");
	invariant();
	Require(static_cast<bool>(trace), "Could not write repeatable native context shortcut evidence");
	Pass("MediaVideoContextCommandsShareNativeMenusHotkeysAndAuthorityGuards");
}

void MediaSmoke::DetachedLifecyclePersistence() {
	bool const original_wanted = OPT_GET("Video/Detached/Enabled")->GetBool();
	bool const original_maximized = OPT_GET("Video/Detached/Maximized")->GetBool();
	auto const original_x = OPT_GET("Video/Detached/Last/X")->GetInt();
	auto const original_y = OPT_GET("Video/Detached/Last/Y")->GetInt();
	auto restore_options = agi::make_scope_exit([&] {
		OPT_SET("Video/Detached/Enabled")->SetBool(original_wanted);
		OPT_SET("Video/Detached/Maximized")->SetBool(original_maximized);
		OPT_SET("Video/Detached/Last/X")->SetInt(original_x);
		OPT_SET("Video/Detached/Last/Y")->SetInt(original_y);
	});
	Reset(true, false, true);
	OPT_SET("Video/Detached/Last/X")->SetInt(-1);
	OPT_SET("Video/Detached/Last/Y")->SetInt(-1);
	OPT_SET("Video/Detached/Maximized")->SetBool(false);
	std::ofstream trace("detached-lifecycle-state.tsv");
	trace << "action\tactual\twanted\tvisible\ttitle\tleft\ttop\twidth\theight\tlast_x\tlast_y\tmaximized\tsource\tframe\taccepted\trevision\tcanvas_width\tcanvas_height\tviewport_width\tviewport_height\n";
	auto settle = [&] {
		for (int phase = 0; phase < 3; ++phase) {
			FlushTasks(*window, Clock::now() + std::chrono::seconds(5));
			window->ForceCalculateSizeImmediately();
			if (auto *detached = workspace->GetDetachedVideoWindow()) {
				FlushTasks(*detached, Clock::now() + std::chrono::seconds(5));
				detached->ForceCalculateSizeImmediately();
			}
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
	};
	auto record = [&](char const *action) {
		auto *detached = workspace->GetDetachedVideoWindow();
		RECT bounds{};
		if (detached)
			Require(GetWindowRect(windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle(), &bounds), "Detached lifecycle cannot read its owned native rectangle");
		auto const surface = Video().DebugSurfaceSnapshot();
		trace << action << '\t' << workspace->IsVideoDetached() << '\t' << OPT_GET("Video/Detached/Enabled")->GetBool() << '\t'
			  << (detached && detached->GetOpening()) << '\t' << (detached ? FromGac(detached->GetText()) : "none") << '\t'
			  << bounds.left << '\t' << bounds.top << '\t' << bounds.right - bounds.left << '\t' << bounds.bottom - bounds.top << '\t'
			  << OPT_GET("Video/Detached/Last/X")->GetInt() << '\t' << OPT_GET("Video/Detached/Last/Y")->GetInt() << '\t'
			  << OPT_GET("Video/Detached/Maximized")->GetBool() << '\t' << Video().Snapshot().source_generation << '\t'
			  << Video().Snapshot().displayed_frame << '\t' << Video().DebugAcceptedFrameCount() << '\t' << document.Revision()
			  << '\t' << surface.width << '\t' << surface.height << '\t' << surface.viewport.width << '\t' << surface.viewport.height << '\n';
	};
	auto serialized_profile = [&](char const *stage) {
		config::opt->Flush();
		std::filesystem::path const path = std::filesystem::path("profile") / "user" / "config.json";
		std::ifstream input(path);
		Require(static_cast<bool>(input), "Detached persistence did not write the smoke's private active user profile");
		auto parsed = agi::json_util::parse(input);
		auto const& root = static_cast<json::Object const&>(parsed);
		auto const& video = static_cast<json::Object const&>(root.at("Video"));
		auto const& saved = static_cast<json::Object const&>(video.at("Detached"));
		auto const& last = static_cast<json::Object const&>(saved.at("Last"));
		Require(static_cast<json::Integer const&>(last.at("X")) == OPT_GET("Video/Detached/Last/X")->GetInt() &&
					static_cast<json::Integer const&>(last.at("Y")) == OPT_GET("Video/Detached/Last/Y")->GetInt() &&
					static_cast<json::Boolean const&>(saved.at("Enabled")) == OPT_GET("Video/Detached/Enabled")->GetBool() &&
					static_cast<json::Boolean const&>(saved.at("Maximized")) == OPT_GET("Video/Detached/Maximized")->GetBool() &&
					last.find("Width") == last.end() && last.find("Height") == last.end(),
				"Actual active profile did not serialize wx detached location/state or invented persistent width/height");
		std::filesystem::copy_file(path, std::string("detached-profile-") + stage + ".json", std::filesystem::copy_options::overwrite_existing);
	};
	auto open = [&](agi::fs::path const& path) {
		dialogs->path = path;
		EditorLeaf("video/open");
		queue.Until([&] { return !Video().Snapshot().opening && Video().Snapshot().loaded && !Video().Snapshot().frame_pending && !Video().Snapshot().subtitles_pending; });
		smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); });
		Video().Seek(0);
		WaitFrame(0);
		settle();
		Draw(0);
	};
	auto source_pixels = [&] {
		settle();
		auto const surface = Video().DebugSurfaceSnapshot();
		auto const pixels = Video().CaptureRgba();
		auto const& viewport = surface.viewport;
		Require(Video().IsCurrentFrameDrawn() && surface.width > 0 && surface.height > 0 && pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 &&
					viewport.x >= 0 && viewport.y >= 0 && viewport.width > 0 && viewport.height > 0 && viewport.x + viewport.width <= surface.width && viewport.y + viewport.height <= surface.height,
				"Detached lifecycle has no complete current source/subtitle viewport inside its actual framebuffer");
		std::vector<unsigned char> result;
		result.reserve(static_cast<std::size_t>(viewport.width) * viewport.height * 4);
		for (int row = 0; row < viewport.height; ++row) {
			auto const offset = (static_cast<std::size_t>(surface.height - viewport.y - viewport.height + row) * surface.width + viewport.x) * 4;
			result.insert(result.end(), pixels.begin() + offset, pixels.begin() + offset + static_cast<std::size_t>(viewport.width) * 4);
		}
		return std::pair{Size(viewport.width, viewport.height), std::move(result)};
	};
	auto title = [&](wchar_t const *expected) {
		auto *detached = workspace->GetDetachedVideoWindow();
		Require(workspace->IsVideoDetached() && detached && detached->GetOpening() && detached->GetText() == expected &&
					Video().GetDisplayComposition()->GetRelatedControlHost() == detached && OPT_GET("Video/Detached/Enabled")->GetBool() &&
					Commands().GetMenuItem("video/detach")->GetSelected(),
				"Detached video title, visible host, actual mode or wanted preference disagree with the accepted source basename");
	};
	open(agi::fs::path(L"fixtures/片段 α.video"));
	Draft();
	WaitFrame(0);
	Draw(0);
	auto const before_document = State();
	bool const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
	auto const audio_generation = Audio().Snapshot().source_generation;
	auto unchanged_document = [&] {
		Require(State() == before_document && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Editor().HasDraft() && Editor().GetTimingRange() == WaveformRange(120, 200) && Audio().Snapshot().source_generation == audio_generation &&
					!Audio().Snapshot().playing && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
				"Detached lifecycle changed shared document, timing draft, history, audio source or stopped transport authority");
	};
	EditorLeaf("video/detach");
	settle();
	title(L"Video: 片段 α.video");
	auto *detached = workspace->GetDetachedVideoWindow();
	auto const handle = windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle();
	auto *screen = GetCurrentController()->ScreenService()->GetScreen(detached->GetNativeWindow());
	Require(screen, "Detached native move cannot identify its monitor work area");
	auto const area = screen->GetClientBounds();
	int const target_x = static_cast<int>(area.x1.value) + 35;
	int const target_y = static_cast<int>(area.y1.value) + 45;
	Require(SetWindowPos(handle, nullptr, target_x, target_y, 760, 650, SWP_NOACTIVATE | SWP_NOZORDER), "Owned detached native move/resize failed");
	settle();
	RECT moved{};
	Require(GetWindowRect(handle, &moved) && moved.left == target_x && moved.top == target_y && moved.right - moved.left == 760 && moved.bottom - moved.top == 650 &&
				OPT_GET("Video/Detached/Last/X")->GetInt() == moved.left && OPT_GET("Video/Detached/Last/Y")->GetInt() == moved.top,
			"Owned native move/resize did not persist actual physical detached position");
	unchanged_document();
	record("native-move-resize");
	serialized_profile("native-move-resize");
	SendMessageW(handle, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
	settle();
	Require(IsZoomed(handle) && OPT_GET("Video/Detached/Maximized")->GetBool(), "Owned native maximize did not persist detached maximized state");
	record("native-maximize");
	serialized_profile("native-maximize");
	SendMessageW(handle, WM_SYSCOMMAND, SC_RESTORE, 0);
	settle();
	Require(!IsZoomed(handle) && !OPT_GET("Video/Detached/Maximized")->GetBool(), "Owned native restore retained maximized detached preference");
	Require(SetWindowPos(handle, nullptr, target_x, target_y, 760, 650, SWP_NOACTIVATE | SWP_NOZORDER), "Owned detached restored placement failed");
	settle();
	Draw(0);
	auto const accepted = Video().Snapshot();
	auto const accepted_count = Video().DebugAcceptedFrameCount();
	auto const accepted_pixels = source_pixels();
	auto const accepted_calls = decode->Calls();
	auto retained = [&] {
		title(L"Video: 片段 α.video");
		Require(Video().Snapshot().source_generation == accepted.source_generation && Video().Snapshot().path == accepted.path &&
					Video().Snapshot().requested_frame == accepted.requested_frame && Video().Snapshot().displayed_frame == accepted.displayed_frame &&
					Video().Snapshot().frame_revision == accepted.frame_revision && Video().DebugAcceptedFrameCount() == accepted_count && decode->Calls() == accepted_calls &&
					source_pixels() == accepted_pixels,
				"Failed or cancelled detached replacement changed accepted source, frame, decode count or any rendered source/subtitle pixel");
		unchanged_document();
	};
	dialogs->path = "broken.video";
	EditorLeaf("video/open");
	queue.Until([&] { return !Video().Snapshot().opening; });
	settle();
	Require(!Video().Snapshot().last_open.opened && !Video().Snapshot().last_open.error.empty(), "Detached failed replacement did not produce a real open failure");
	retained();
	record("replacement-failed-retained-title");
	dialogs->path = "pending.video";
	EditorLeaf("video/open");
	open_gate->WaitEntered();
	auto release_gate = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(Video().Snapshot().opening, "Detached cancellation did not reach the pending provider boundary");
	Require(Commands().Execute("gacui/video/cancel-open"), "Detached pending replacement cancellation command is not registered");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; });
	settle();
	retained();
	record("replacement-cancelled-logical-command");
	open(agi::fs::path(L"fixtures/字幕 日本語 β.video"));
	title(L"Video: 字幕 日本語 β.video");
	Require(Video().Snapshot().source_generation != accepted.source_generation, "Successful detached replacement retained the prior source generation");
	unchanged_document();
	smoke::CaptureWindow(*detached, "detached-lifecycle-unicode-title.bmp");
	record("replacement-success-title");
	EditorLeaf("video/detach");
	settle();
	Require(!workspace->IsVideoDetached() && !detached->GetOpening() && !OPT_GET("Video/Detached/Enabled")->GetBool(), "Explicit native menu re-dock retained actual host or wanted preference");
	EditorLeaf("video/detach");
	settle();
	RECT restored{};
	Require(GetWindowRect(handle, &restored) && restored.left == target_x && restored.top == target_y,
			"Re-detaching failed to restore the saved native location after source-size calculation");
	title(L"Video: 字幕 日本語 β.video");
	record("redetach-saved-location");
	EditorLeaf("video/close");
	settle();
	Require(!Video().Snapshot().loaded && !workspace->IsVideoDetached() && !detached->GetOpening() &&
				Video().GetDisplayComposition()->GetRelatedControlHost() == window.get() && OPT_GET("Video/Detached/Enabled")->GetBool() &&
				!Commands().GetMenuItem("video/detach")->GetSelected() && !Commands().GetMenuItem("video/detach")->GetEnabled(),
			"Source close did not re-dock and hide actual video while retaining the wanted detach preference");
	unchanged_document();
	record("source-close-preserves-wanted");
	serialized_profile("source-close-wanted");
	dialogs->path = "broken.video";
	EditorLeaf("video/open");
	queue.Until([&] { return !Video().Snapshot().opening; });
	settle();
	Require(!Video().Snapshot().loaded && !workspace->IsVideoDetached() && !detached->GetOpening() && OPT_GET("Video/Detached/Enabled")->GetBool(),
			"Failed first open exposed an empty detached host or cleared its wanted preference");
	unchanged_document();
	record("failed-first-open-no-empty-detach");
	open(agi::fs::path(L"fixtures/恢复 γ.video"));
	title(L"Video: 恢复 γ.video");
	unchanged_document();
	record("successful-open-restores-wanted-detach");
	SendMessageW(handle, WM_CLOSE, 0, 0);
	settle();
	Require(!workspace->IsVideoDetached() && !detached->GetOpening() && Video().Snapshot().loaded && !OPT_GET("Video/Detached/Enabled")->GetBool(),
			"Explicit detached titlebar close did not retain source while clearing wanted detach preference");
	open(agi::fs::path(L"fixtures/保持 docked.video"));
	Require(!workspace->IsVideoDetached() && !detached->GetOpening() && !OPT_GET("Video/Detached/Enabled")->GetBool(),
			"Opening the next source ignored explicit titlebar re-dock preference");
	unchanged_document();
	record("titlebar-close-next-open-docked");
	serialized_profile("titlebar-clears-wanted");
	OPT_SET("Video/Detached/Enabled")->SetBool(true);
	OPT_SET("Video/Detached/Last/X")->SetInt(target_x);
	OPT_SET("Video/Detached/Last/Y")->SetInt(target_y);
	Reset(false, false, true, true);
	open(agi::fs::path(L"fixtures/重建 δ.video"));
	detached = workspace->GetDetachedVideoWindow();
	auto const recreated_handle = windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle();
	title(L"Video: 重建 δ.video");
	Require(GetWindowRect(recreated_handle, &restored) && restored.left == target_x && restored.top == target_y,
			"Recreated workspace did not restore persisted detached position and wanted preference");
	record("recreated-workspace-saved-position");
	SendMessageW(recreated_handle, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
	settle();
	Require(IsZoomed(recreated_handle) && OPT_GET("Video/Detached/Maximized")->GetBool(), "Recreated detached native maximize did not publish its saved state");
	serialized_profile("maximized-before-recreation");
	Reset(false, false, true, true);
	open(agi::fs::path(L"fixtures/最大化 ζ.video"));
	detached = workspace->GetDetachedVideoWindow();
	auto const maximized_handle = windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle();
	title(L"Video: 最大化 ζ.video");
	Require(IsZoomed(maximized_handle) && OPT_GET("Video/Detached/Maximized")->GetBool(), "Workspace recreation did not restore actual native maximized detached state");
	record("recreated-native-maximized");
	SendMessageW(maximized_handle, WM_SYSCOMMAND, SC_RESTORE, 0);
	settle();
	Require(!IsZoomed(maximized_handle) && !OPT_GET("Video/Detached/Maximized")->GetBool(), "Restoring recreated maximized host did not clear its option");
	OPT_SET("Video/Detached/Last/X")->SetInt(-100000);
	OPT_SET("Video/Detached/Last/Y")->SetInt(-100000);
	Reset(false, false, true, true);
	open(agi::fs::path(L"fixtures/边界 ε.video"));
	detached = workspace->GetDetachedVideoWindow();
	auto const clamped_handle = windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle();
	screen = GetCurrentController()->ScreenService()->GetScreen(detached->GetNativeWindow());
	Require(screen && GetWindowRect(clamped_handle, &restored), "Offscreen detached restore has no actual monitor or native rectangle");
	auto const clamped_area = screen->GetClientBounds();
	Require(restored.left >= clamped_area.x1.value && restored.top >= clamped_area.y1.value && restored.right <= clamped_area.x2.value && restored.bottom <= clamped_area.y2.value,
			"Restoring negative/offscreen saved detached position did not clamp the entire window to its chosen monitor work area");
	title(L"Video: 边界 ε.video");
	smoke::CaptureWindow(*detached, "detached-lifecycle-clamped-position.bmp");
	record("negative-offscreen-position-clamped");
	Require(SetWindowPos(clamped_handle, nullptr, restored.left + 5, restored.top + 5, 720, 580, SWP_NOACTIVATE | SWP_NOZORDER), "Detached final native resize failed");
	io.reset();
	workspace.reset();
	queue.Flush();
	Require(!IsWindow(clamped_handle), "Workspace shutdown retained its detached owned native host");
	Require(static_cast<bool>(trace), "Detached lifecycle state artifact was not written");
	Pass("MediaDetachedVideoPersistsWxLocationTitleAndWantedPreference");
}

void MediaSmoke::CurrentVideoSubtitles() {
	auto const linked_mode = OPT_GET("App/Auto/Load Linked Files")->GetInt();
	auto const subtitle_sync = OPT_GET("Video/Subtitle Sync")->GetBool();
	auto restore = agi::make_scope_exit([&] {
		OPT_SET("App/Auto/Load Linked Files")->SetInt(linked_mode);
		OPT_SET("Video/Subtitle Sync")->SetBool(subtitle_sync);
	});
	OPT_SET("App/Auto/Load Linked Files")->SetInt(1);
	OPT_SET("Video/Subtitle Sync")->SetBool(true);
	auto const path = agi::fs::path("subtitle-intake/currentmulti-ass-utf8.mkv");
	Require(std::filesystem::exists(path), "Playable current-video fixture was not staged");
	auto settled = [&] {
		queue.Until([&] {
			auto const& state = Video().Snapshot();
			return !loader.IsLoading() && workspace->IsAssociatedMediaComplete() && !state.opening && !state.frame_pending && !state.subtitles_pending;
		});
	};
	auto open_video = [&](agi::fs::path const& source) {
		Video().Open(source, {});
		queue.Until([&] { auto const& state = Video().Snapshot(); return state.loaded && !state.opening && !state.frame_pending && !state.subtitles_pending; });
		smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "None", [&] { return queue.Flush(); });
		Video().Seek(5);
		WaitFrame(5);
		Commands().RefreshState();
	};
	auto enabled = [&](bool expected) {
		auto const state = Commands().QueryCommand("subtitle/open/video");
		Require(state.exists && state.enabled == expected, "Current-video command availability disagrees with its cached source contract");
	};
	auto finish_choice = [&](bool accept, int selected = 0) {
		auto *choice = Editor().GetLoadChoiceDialog();
		Require(choice && choice->IsOpen(), "Current-video track chooser is not owned by the active load");
		choice->GetChoices()->SetSelected(selected, true);
		smoke::OwnedKeyIo choice_io(*choice->GetWindow());
		choice->GetWindow()->ForceCalculateSizeImmediately();
		Click(choice_io, (accept ? choice->GetAcceptButton() : choice->GetCancelButton())->GetBoundsComposition());
		DrainClose(*choice->GetWindow());
		smoke::FlushOwnedWindowTasks(*window);
	};
	auto wait_choice = [&] {
		queue.Until([&] { auto *choice = Editor().GetLoadChoiceDialog(); return choice && choice->IsOpen(); });
		auto *choice = Editor().GetLoadChoiceDialog();
		Require(choice->GetChoices()->GetItems().Count() == 2 &&
					choice->GetChoices()->GetItems().Get(0)->GetText() == L"2 (S_TEXT/ASS jpn): ASS review Ω" &&
					choice->GetChoices()->GetItems().Get(1)->GetText() == L"3 (S_TEXT/UTF8 eng): UTF8 notes",
				"Current-video chooser lost its actual container track numbers or ordered labels");
		enabled(false);
	};
	Reset(false, false, true);
	enabled(false);
	auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = bar; control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Current-video command has no generated workspace menu owner");
	auto const menu = layout->GetMenuView();
	Require(menu.media_items.contains("subtitle/open/video") && !menu.editor_items.contains("subtitle/open/video") &&
				menu.media_items.at("subtitle/open/video")->GetRelatedControlHost() == menu.top_level.at("File")->GetToolstripSubMenu(),
			"Current-video leaf is not bound to the File menu's media command consumer");
	for (auto const *source : {"controlled.video", "?dummy:25.000000:8:64:32:0:0:0:"}) {
		open_video(source);
		Require(!Video().Snapshot().summary.has_subtitles, "Non-Matroska source acquired embedded-subtitle authority");
		enabled(false);
	}
	std::filesystem::copy_file("subtitle-intake/no-text.mka", "current-video-no-text.mkv", std::filesystem::copy_options::overwrite_existing);
	open_video("current-video-no-text.mkv");
	enabled(false);
	open_video(path);
	Require(Video().Snapshot().summary.has_subtitles, "Current-video worker did not publish its importable-text summary");
	enabled(true);
	open_gate->Rearm();
	Video().Open("pending.video", {});
	open_gate->WaitEntered();
	Require(Video().Snapshot().opening && Video().Snapshot().path == path, "Replacement-open gate did not retain the committed video identity");
	enabled(false);
	Video().CancelOpen();
	open_gate->Release();
	settled();
	enabled(true);
	Require(Editor().ExecuteCommand("edit/line/paste/over"), "Could not acquire a real editor modal for current-video gating");
	enabled(false);
	auto *paste = Editor().GetPasteOverDialog();
	Require(paste && paste->IsOpen(), "Current-video modal guard fixture did not open");
	{
		smoke::OwnedKeyIo paste_io(*paste->GetWindow());
		Click(paste_io, paste->GetButton(PasteOverAction::Cancel)->GetBoundsComposition());
		DrainClose(*paste->GetWindow());
		smoke::FlushOwnedWindowTasks(*window);
		queue.Flush();
	}
	enabled(true);
	Pass("current-video-gates");

	Reset(true, false, true);
	open_video(path);
	Draft();
	auto const dirty = State();
	auto const original_path = document.Path();
	auto const video_before = Video().Snapshot();
	auto const audio_before = Audio().Snapshot();
	auto const recent_before = *config::mru->Get("Subtitle");
	auto const unload_before = dialogs->associated_unload_requests;
	auto const opens_before = dialogs->opens;
	auto retained = [&] {
		CheckDraft(dirty);
		auto const& current = Video().Snapshot();
		auto const& audio = Audio().Snapshot();
		Require(document.Path() == original_path && *config::mru->Get("Subtitle") == recent_before &&
					current.loaded && current.path == video_before.path && current.source_generation == video_before.source_generation &&
					current.open_revision == video_before.open_revision && current.requested_frame == video_before.requested_frame &&
					audio.loaded && audio.path == audio_before.path && audio.source_generation == audio_before.source_generation &&
					audio.open_revision == audio_before.open_revision && dialogs->associated_unload_requests == unload_before && dialogs->opens == opens_before,
				"Unadopted current-video request changed document/MRU or explicit media identity/frame");
	};
	dialogs->dirty_decisions.push_back(agi::InteractionResult::Cancel);
	{
		auto *bar = dynamic_cast<GuiToolstripMenuBar *>(Commands().GetMenuButton(false)->GetParent());
		WorkspaceLayout *layout = nullptr;
		for (GuiControl *control = bar; control && !layout; control = control->GetParent())
			layout = dynamic_cast<WorkspaceLayout *>(control);
		Require(layout, "Current-video dirty cancellation lost its XML menu owner");
		auto const view = layout->GetMenuView();
		auto *file = view.top_level.at("File");
		Click(file);
		auto *popup = file->GetToolstripSubMenu();
		Require(file->GetSubMenuOpening() && popup->GetOpening(), "Current-video XML File menu did not open");
		smoke::OwnedKeyIo menu_io(*popup);
		Click(menu_io, view.media_items.at("subtitle/open/video")->GetBoundsComposition());
		DrainClose(*popup);
	}
	Require(!loader.IsLoading() && (!Editor().GetLoadChoiceDialog() || !Editor().GetLoadChoiceDialog()->IsOpen()), "Dirty cancellation started current-video intake");
	retained();
	Pass("current-video-dirty-cancel");
	dialogs->dirty_decisions.push_back(agi::InteractionResult::No);
	Require(Commands().Execute("subtitle/open/video"), "Current-video command disappeared");
	wait_choice();
	finish_choice(false);
	settled();
	retained();
	Pass("current-video-track-cancel");

	for (int selected : {0, 1}) {
		if (selected == 0)
			dialogs->dirty_decisions.push_back(agi::InteractionResult::No);
		Require(Commands().Execute("subtitle/open/video"), "Current-video accepted import command disappeared");
		wait_choice();
		finish_choice(true, selected);
		settled();
		auto const& current = Video().Snapshot();
		auto const& audio = Audio().Snapshot();
		Require(document.Path() == path && document.RowCount() == 4 && !document.IsModified() && !document.CanUndo() && !Editor().HasDraft() &&
					document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0} && config::mru->GetEntry("Subtitle", 0) == path &&
					current.loaded && current.path == video_before.path && current.source_generation == video_before.source_generation &&
					current.open_revision == video_before.open_revision && current.requested_frame == 5 &&
					audio.loaded && audio.path == audio_before.path && audio.source_generation == audio_before.source_generation &&
					audio.open_revision == audio_before.open_revision && dialogs->associated_unload_requests == unload_before && dialogs->opens == opens_before,
				"Current-video adoption did not retain explicit media under automatic linked-file mode and subtitle sync");
		std::array<int, 4> const starts = selected == 0 ? std::array{1230, 4560, 7890, 10120} : std::array{125, 2345, 6789, 10013};
		std::array<int, 4> const ends = selected == 0 ? std::array{3450, 6780, 9010, 11340} : std::array{1875, 4567, 8901, 11237};
		std::array<std::string, 4> const texts = selected == 0
													 ? std::array<std::string, 4>{"{\\i1}你好 Ω\\N日本語 😀", "café & literal {x}", "مرحبا tail", "{\\bord2}Final 🌏, comma"}
													 : std::array<std::string, 4>{"UTF8 first Ω\\N日本語 😀", "literal braces {x} & café", "مرحبا tail", "Final UTF8 🌏, comma"};
		int row = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			Require(line.Start.GetMillisecond() == starts[row] && line.End.GetMillisecond() == ends[row] && line.Text.get() == texts[row], "Current-video choice adopted different packet content or exact timing");
			++row;
		}
		if (selected == 0) {
			auto const *file = document.ReadOnlyFile();
			auto const review = std::ranges::find_if(file->Styles, [](auto const& style) { return style.name == "Review"; });
			Require(file->GetScriptInfo("UnknownField") == "retained embedded metadata" && review != file->Styles.end() &&
						review->fontsize == 31 && review->font == "Noto Sans" &&
						file->GetScriptInfoAsInt("PlayResX") == 1280 && file->GetScriptInfoAsInt("PlayResY") == 720,
					"Current-video ASS selection discarded embedded metadata or styles");
		}
	}
	Pass("current-video-adopt-preserves-media");

	for (int mutation : {0, 1, 2}) {
		Reset(true, false, true);
		open_video(path);
		Draft();
		auto const before = State();
		auto const owner_path = document.Path();
		auto const recent = *config::mru->Get("Subtitle");
		auto const generation = Video().Snapshot().source_generation;
		auto const revision = Video().Snapshot().open_revision;
		dialogs->dirty_decisions.push_back(agi::InteractionResult::No);
		Require(Commands().Execute("subtitle/open/video"), "Current-video stale request command disappeared");
		wait_choice();
		if (mutation == 0)
			Video().Close();
		else if (mutation == 1) {
			Video().Open(path, {});
			queue.Until([&] {
				auto const& state = Video().Snapshot();
				return state.loaded && !state.opening && !state.frame_pending && state.source_generation != generation;
			});
			Require(Video().Snapshot().source_generation != generation && Video().Snapshot().path == path, "Same-path reopen did not replace video source identity");
		}
		else {
			open_gate->Rearm();
			Video().Open("pending.video", {});
			open_gate->WaitEntered();
			Video().CancelOpen();
			open_gate->Release();
			queue.Until([&] { return !Video().Snapshot().opening; });
			Require(Video().Snapshot().source_generation == generation && Video().Snapshot().open_revision != revision,
					"Cancelled open attempt did not isolate the open-revision stale boundary");
		}
		finish_choice(true);
		settled();
		CheckDraft(before);
		Require(State() == before && document.Path() == owner_path && *config::mru->Get("Subtitle") == recent &&
					document.IsModified() && document.CanUndo(),
				"Stale current-video result adopted or promoted MRU after its source changed");
		Pass(mutation == 0 ? "current-video-stale-close" : mutation == 1 ? "current-video-stale-reopen"
																		 : "current-video-stale-cancel-open");
	}

	OPT_SET("App/Auto/Load Linked Files")->SetInt(0);
	Reset(false, false, true);
	{
		std::ofstream reload("current-video-reload.ass");
		reload << "[Script Info]\nScriptType: v4.00+\nPlayResX: 64\nPlayResY: 32\nYCbCr Matrix: None\n"
			   << "[Aegisub Project Garbage]\nVideo File: conflicting.video\nAudio File: conflicting.audio\nActive Line: 2\nScroll Position: 1\n"
			   << "[Events]\nDialogue: 0,0:00:00.24,0:00:00.28,Default,,0,0,0,,reload first\n"
			   << "Dialogue: 0,0:00:00.08,0:00:00.12,Default,,0,0,0,,reload second\n"
			   << "Dialogue: 0,0:00:00.16,0:00:00.20,Default,,0,0,0,,reload third\n";
		Require(static_cast<bool>(reload), "Could not write the external-reload policy fixture");
	}
	Editor().OpenPath("current-video-reload.ass");
	settled();
	OpenAudio();
	open_video(path);
	auto const reload_video = Video().Snapshot();
	auto const reload_audio = Audio().Snapshot();
	auto const reload_unloads = dialogs->associated_unload_requests;
	OPT_SET("App/Auto/Load Linked Files")->SetInt(1);
	Editor().ReloadExternalFile();
	settled();
	Require(document.Path() == "current-video-reload.ass" && document.ActiveRow() == 2 && document.SelectedRows() == std::vector<int>{2} &&
				document.ActiveText() == "reload third" && Video().Snapshot().loaded && Video().Snapshot().path == reload_video.path &&
				Video().Snapshot().source_generation == reload_video.source_generation && Video().Snapshot().open_revision == reload_video.open_revision &&
				Video().Snapshot().requested_frame == 5 && Audio().Snapshot().loaded && Audio().Snapshot().path == reload_audio.path &&
				Audio().Snapshot().source_generation == reload_audio.source_generation && Audio().Snapshot().open_revision == reload_audio.open_revision &&
				dialogs->associated_unload_requests == reload_unloads,
			"External Reload lost restore-UI semantics or followed conflicting linked media after adoption-policy generalization");
	Pass("external-reload-retains-restore-ui-and-media-policy");

	Reset(true, false, true);
	open_video(path);
	Require(Commands().Execute("subtitle/open/video"), "Current-video policy regression fixture could not start");
	wait_choice();
	finish_choice(true);
	settled();
	Editor().OpenPath("editor-menu.ass");
	settled();
	Require(document.Path() == "editor-menu.ass" && document.RowCount() == 3 && !Video().Snapshot().loaded && !Audio().Snapshot().loaded,
			"Ordinary Open inherited current-video linked-media preservation instead of its configured automatic unload policy");
	Pass("ordinary-open-retains-linked-media-policy");
}

void MediaSmoke::PopupKeyboard() {
	Reset();
	auto before = State();
	Draft();
	before = State();
	VideoFocus();
	auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
	auto trace_focus = [&](char const *stage) {
		auto *actual = window->GetGraphicsHost()->GetFocusedComposition();
		std::ofstream trace("video-menu-keyboard-hosts.tsv", std::ios::app);
		trace << stage << '\t' << (actual == focused) << '\t' << (actual == Video().GetDisplayComposition()) << '\t' << Commands().KeyboardContext()
			  << '\t' << Commands().GetMenuButton(false)->GetSubMenuOpening() << '\t' << Commands().GetMenuButton(false)->GetToolstripSubMenu()->GetOpening();
		for (auto *item_control : Commands().GetMenuButton(false)->GetToolstripSubMenu()->GetToolstripItems())
			if (auto *item = dynamic_cast<GuiToolstripButton *>(item_control); item && item->GetToolstripSubMenu())
				trace << '\t' << FromGac(item->GetText()) << ':' << item->GetSubMenuOpening() << ':' << item->GetToolstripSubMenu()->GetOpening();
		trace << '\n';
	};
	Trace("before first owner Alt+V");
	Key(L"!KeyPress:Alt+V");
	auto *video_root = Commands().GetMenuButton(false);
	Require(video_root->GetSubMenuOpening() && video_root->GetToolstripSubMenu()->GetNativeWindow() != window->GetNativeWindow(), "Owner Alt+V did not open the native Video popup");
	Trace("before owner zoom access key");
	Key(L"!KeyPress:Z");
	Key(L"!KeyPress:5");
	auto *zoom_popup = dynamic_cast<GuiToolstripMenu *>(Commands().GetMenuItem("video/zoom/50")->GetRelatedControlHost());
	Require(zoom_popup, "Keyboard zoom selection has no actual nested popup");
	DrainClose(*zoom_popup);
	DrainClose(*video_root->GetToolstripSubMenu());
	Require(!zoom_popup->GetOpening() && !video_root->GetSubMenuOpening(), "Nested keyboard zoom selection retained a closing child or root popup");
	Trace("after owner zoom access key and native popup close");
	Require(Video().GetZoom() == 0.5, "Nested Video access key did not select 50% zoom");
	WaitFrame(0);
	Draw(0);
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
	trace_focus("before-outside-F6");
	Key(L"!KeyPress:F6");
	trace_focus("after-outside-F6");
	WaitFrame(1);
	trace_focus("after-WaitFrame1");
	Draw(1);
	trace_focus("after-Draw1");
	Require(window->GetGraphicsHost()->GetFocusedComposition() == focused, "Native frame stepping changed display focus before the mouse-open menu");
	trace_focus("before-mouse-menu");
	OpenMenu(false);
	trace_focus("after-mouse-menu");
	auto calls = decode->Calls();
	Key(L"!KeyPress:F6");
	Key(L"!KeyPress:F1");
	Require(video_root->GetSubMenuOpening() && Video().Snapshot().requested_frame == 1 && decode->Calls() == calls && previous->calls == 0, "Owner application/previous-manager shortcut leaked through mouse-open popup");
	trace_focus("before-Escape");
	Escape();
	trace_focus("after-Escape");
	DrainClose(*video_root->GetToolstripSubMenu());
	trace_focus("after-Escape-DrainClose");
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
void MediaSmoke::HttpCommand(std::string const& name, Progress const& progress) {
	auto const previous = hotkeys->GetHotkeyMap();
	auto map = previous;
	map.emplace(name, agi::hotkey::Combo("GacUI", name, "Ctrl-F12"));
	hotkeys->SetHotkeyMap(map);
	auto restore = agi::make_scope_exit([&] { hotkeys->SetHotkeyMap(previous); });
	Require(hotkeys->ScanExact("GacUI", KeyChord({.code = VKEY::KEY_F12, .ctrl = true})) == name, "HTTP setup command did not own its explicit configured shortcut");
	HttpInput(*window, L"!KeyPress:Ctrl+F12", nullptr, std::nullopt, small_deadline, progress);
}

void MediaSmoke::HttpText(GuiControl *control, vl::WString const& value) {
	auto *owner = dynamic_cast<GuiWindow *>(control->GetRelatedControlHost());
	Require(owner, "HTTP text input has no actual window owner");
	HttpInput(*owner, L"!LeftClick:", control->GetBoundsComposition());
	HttpInput(*owner, L"!KeyPress:Ctrl+A");
	HttpInput(*owner, L"!Type:" + value);
}
vl::WString MediaSmoke::HttpRequest(vl::WString const& method, vl::WString const& route, vl::WString const& body, Clock::time_point deadline) {
	using namespace vl::inter_process::windows_http;
	using Result = vl::Variant<HttpResponse, HttpError>;
	struct Completion {
		std::optional<Result> result;
		std::atomic<bool> ready = false;
	};
	auto completed = std::make_shared<Completion>();
	auto const request_deadline = std::min(deadline, Clock::now() + std::chrono::seconds(5));
	auto const remaining = std::chrono::duration_cast<std::chrono::milliseconds>(request_deadline - Clock::now()).count();
	Require(http && remaining > 0, "Small commands HTTP request exceeded its original total deadline");
	vl::inter_process::windows_http::HttpRequest request;
	request.query = http_route + route;
	request.method = method;
	request.contentType = L"application/json; charset=utf8";
	request.SetBodyUtf8(body);
	request.resolveTimeout = request.connectTimeout = request.sendTimeout = request.receiveTimeout = static_cast<vl::vint>(std::min<std::int64_t>(remaining, 5000));
	auto const number = ++http_sequence;
	auto const name = "small-commands-http-" + std::to_string(number);
	std::ofstream intent("small-commands-http-requests.tsv", std::ios::app);
	intent << number << '\t' << GetCurrentProcessId() << '\t' << FromGac(method) << '\t' << FromGac(request.query) << '\t'
		   << FromGac(request.contentType) << '\t' << request.body.Count() << "\tsubmitting\n";
	intent.close();
	Require(static_cast<bool>(intent) && Clock::now() < request_deadline, "HTTP request intent could not be retained within its deadline");
	RecordTiming("http-submit");
	http->HttpQuery(request, [completed](Result result) {
		completed->result.emplace(std::move(result));
		completed->ready.store(true, std::memory_order_release);
	});
	auto *async = dynamic_cast<SharedAsyncService *>(GetCurrentController()->AsyncService());
	Require(async && async->IsInMainThread(nullptr), "Small commands HTTP wait is not on the owned UI service");
	Clock::duration ui_work{};
	while (!completed->ready.load(std::memory_order_acquire)) {
		auto const dispatch_start = Clock::now();
		Require(dispatch_start < request_deadline, "Small commands HTTP completion exceeded its bounded request deadline");
		async->ExecuteAsyncTasks();
		ui_work += Clock::now() - dispatch_start;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	RecordTiming("http-observed", ui_work);
	if (auto error = completed->result->TryGet<HttpError>()) {
		std::ofstream(name + ".error.txt") << FromGac(error->operation) << '\n'
										   << error->errorCode << '\n'
										   << FromGac(error->message);
		throw std::runtime_error("Small commands HTTP transport failed: " + FromGac(error->message));
	}
	auto const& response = completed->result->Get<HttpResponse>();
	std::ofstream bytes(name + ".raw", std::ios::binary);
	if (response.body.Count()) bytes.write(&response.body[0], response.body.Count());
	bytes.close();
	Require(static_cast<bool>(bytes), "Small commands HTTP raw response could not be retained");
	std::ofstream receipts("small-commands-http.tsv", std::ios::app);
	receipts << number << '\t' << GetCurrentProcessId() << '\t' << FromGac(method) << '\t' << FromGac(request.query) << '\t' << response.statusCode << '\n';
	receipts.close();
	RecordTiming("http-receipts-written");
	vl::WString text;
	Require(static_cast<bool>(receipts) && response.statusCode == 200 && response.TryGetBodyUtf8(text) && Clock::now() < request_deadline,
			"Small commands HTTP status, strict UTF-8, receipts or original deadline failed");
	return text;
}

void MediaSmoke::HttpInput(GuiWindow& host, vl::WString command, GuiGraphicsComposition *target, std::optional<Point> offset,
						   Clock::time_point deadline, Progress const& progress) {
	deadline = std::min(deadline, small_deadline);
	Require(Clock::now() < deadline, "HTTP input exceeded its original deadline before layout");
	smoke::RequireIsolatedKeyDesktop();
	auto *native = host.GetNativeWindow();
	Require(native && host.GetOpening() && native->IsVisible(), "HTTP input has no open actual host");
	auto *service = dynamic_cast<windows::WindowsAutomationService *>(GetCurrentController()->AutomationService());
	Require(service && service == &smoke::AutomationFixturePlugin::instance->automation, "HTTP input requires the installed Windows automation service");
	auto const identity = vl::u64tow(static_cast<vl::vuint64_t>(reinterpret_cast<std::uintptr_t>(native)));
	auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
	DWORD process = 0;
	Require(GetWindowThreadProcessId(handle, &process) && process == GetCurrentProcessId(),
			"HTTP input native HWND is not owned by this fixture PID");
	RecordTiming("layout-start");
	CalculateOwnedHostLayout(host);
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	RecordTiming("layout-complete");
	auto const response = HttpRequest(L"GET", L"/Controls", {}, deadline);
	std::istringstream stream(FromGac(response));
	auto tree = agi::json_util::parse(stream);
	auto const& root = static_cast<json::Object const&>(tree);
	Require(static_cast<json::String const&>(root.at("WindowManagement")) == "MultiWindow", "HTTP Controls did not return complete native multi-window state");
	std::vector<json::Object const *> window_nodes{&static_cast<json::Object const&>(root.at("MainWindow"))};
	for (auto const *group : {"SubWindows", "Popups"})
		for (auto const& item : static_cast<json::Array const&>(root.at(group)))
			window_nodes.push_back(&static_cast<json::Object const&>(item));
	json::Object const *match = nullptr;
	for (auto const *item : window_nodes)
		if (static_cast<json::String const&>(item->at("windowId")) == FromGac(identity)) {
			Require(!match, "HTTP Controls duplicated the exact native window ID");
			match = item;
		}
	DWORD observed_process = 0;
	Require(match && static_cast<json::String const&>(match->at("title")) == FromGac(host.GetText()) &&
				host.GetNativeWindow() == native && host.GetOpening() && native->IsVisible() && windows::GetWindowsForm(native)->GetWindowHandle() == handle &&
				GetWindowThreadProcessId(handle, &observed_process) && observed_process == GetCurrentProcessId(),
			"Fresh HTTP Controls did not retain the same native ID, title and owned host");
	if (target) {
		Require(target->GetRelatedControlHost() == &host && target->GetEventuallyVisible(), "HTTP input target changed its actual composition host");
		auto bounds = target->GetGlobalBounds();
		auto const client = host.GetClientSize();
		auto const native_client = native->GetClientSize();
		auto const first = native->Convert(Point(bounds.x1, bounds.y1)), last = native->Convert(Point(bounds.x2, bounds.y2));
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y &&
					first.x.value >= 0 && first.y.value >= 0 && last.x.value <= native_client.x.value && last.y.value <= native_client.y.value,
				"HTTP target allocation is not wholly contained by the current native client");
		std::vector<GuiGraphicsComposition *> path;
		for (auto *node = target; node; node = node->GetParent()) {
			path.push_back(node);
			auto const clip = node->GetGlobalBounds();
			Require(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2,
					"HTTP target is clipped by its actual ancestor allocation");
			if (node == host.GetBoundsComposition()) break;
		}
		Require(path.back() == host.GetBoundsComposition(), "HTTP target has no path from its real host composition");
		auto const *observed = &static_cast<json::Object const&>(match->at("composition"));
		for (auto index = path.size(); index-- > 0;) {
			auto const expected = path[index]->GetGlobalBounds();
			auto const& actual = static_cast<json::Object const&>(observed->at("bounds"));
			Require(static_cast<json::Integer const&>(actual.at("x1")) == expected.x1 && static_cast<json::Integer const&>(actual.at("y1")) == expected.y1 &&
						static_cast<json::Integer const&>(actual.at("x2")) == expected.x2 && static_cast<json::Integer const&>(actual.at("y2")) == expected.y2,
					"Fresh Controls differs from the exact live target/ancestor allocation");
			if (index) {
				std::size_t child_index = 0;
				for (auto *child : path[index]->Children()) {
					if (child == path[index - 1]) break;
					if (child->GetEventuallyVisible()) ++child_index;
				}
				observed = &static_cast<json::Object const&>(static_cast<json::Array const&>(observed->at("children")).at(child_index));
			}
		}
		auto const point = offset.value_or(Point(bounds.Width() / 2, bounds.Height() / 2));
		Require(point.x >= 0 && point.y >= 0 && point.x < bounds.Width() && point.y < bounds.Height(), "HTTP pointer is outside the freshly resolved target allocation");
		command += vl::itow(bounds.x1 + point.x) + L"," + vl::itow(bounds.y1 + point.y);
	}
	Require(HttpRequest(L"POST", L"/IO/" + identity, command, deadline) == L"Queued", "HTTP IO did not acknowledge the exact queued input");
	if (progress) progress("io-queued", "200 Queued");
	FlushTasks(host, deadline);
	if (progress) progress("io-drained", {});
	Require(Clock::now() < deadline, "HTTP input application exceeded its original deadline");
}

void MediaSmoke::StopHttp(Clock::time_point deadline, GuiWindow& drain_host) {
	if (!http_started) return;
	auto const stop_deadline = std::min(deadline, Clock::now() + std::chrono::seconds(5));
	std::atomic<bool> done = false;
	std::exception_ptr stop_error, pump_error, drain_error;
	http_started = false;
	std::thread stop([client = std::move(http), &done, &stop_error]() mutable {
		try {
			if (client) client->Stop();
			client.reset();
			windows::StopWindowsHttpAutomationService();
		}
		catch (...) {
			stop_error = std::current_exception();
		}
		done.store(true, std::memory_order_release);
	});
	auto *async = dynamic_cast<SharedAsyncService *>(GetCurrentController()->AsyncService());
	while (!done.load(std::memory_order_acquire)) {
		if (Clock::now() >= stop_deadline) {
			std::ofstream("small-commands-cleanup.txt") << "failed: SDK HTTP stop/drain exceeded its bounded deadline\n"
														<< std::flush;
			TerminateProcess(GetCurrentProcess(), 124);
			std::terminate();
		}
		try {
			async->ExecuteAsyncTasks();
		}
		catch (...) {
			if (!pump_error) pump_error = std::current_exception();
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	stop.join();
	try {
		smoke::FlushOwnedWindowTasks(drain_host, smoke::RequireIsolatedKeyDesktop, stop_deadline);
	}
	catch (...) {
		drain_error = std::current_exception();
	}
	std::ofstream receipt("small-commands-cleanup.txt");
	receipt << (stop_error || pump_error || drain_error ? "failed\n" : "passed: HTTP client callbacks drained, service stopped and final UI barrier completed\n");
	if (stop_error) receipt << "stop: " << Describe(stop_error) << "\n";
	if (pump_error) receipt << "pump: " << Describe(pump_error) << "\n";
	if (drain_error) receipt << "final-ui-drain: " << Describe(drain_error) << "\n";
	receipt.close();
	Require(static_cast<bool>(receipt), "HTTP cleanup receipt was not written");
	if (stop_error) std::rethrow_exception(stop_error);
	if (pump_error) std::rethrow_exception(pump_error);
	if (drain_error) std::rethrow_exception(drain_error);
}

bool MediaSmoke::RecordSmallCommandsReadiness(char const *stage) {
	Require(Clock::now() < small_deadline, "Small commands readiness exceeded the original scenario deadline");
	auto const initialized = workspace->IsAutomationInitialized();
	auto const automation_busy = workspace->GetAutomationSession()->Busy();
	auto const associated_complete = workspace->IsAssociatedMediaComplete();
	auto const scenechange_complete = workspace->IsAutomaticSceneChangeComplete();
	auto const input_busy = workspace->IsInputBusy();
	auto const loading = loader.IsLoading();
	auto const blocked = Editor().CommandsBlocked();
	auto const& video = Video().Snapshot();
	auto const& audio = Audio().Snapshot();
	auto *native = window->GetNativeWindow();
	Require(native && window->GetOpening(), "Small commands readiness lost its real window owner");
	auto const ready = initialized && !automation_busy && associated_complete && scenechange_complete && !input_busy && !loading && !blocked && !video.opening && !audio.opening;
	std::ofstream trace("small-commands-readiness.tsv", std::ios::app);
	trace << "phase=" << phase << "\tstage=" << stage << "\tpid=" << GetCurrentProcessId()
		  << "\tnative_opaque=" << reinterpret_cast<std::uintptr_t>(native)
		  << "\thwnd=" << reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(native)->GetWindowHandle())
		  << "\twindow_enabled=" << window->GetEnabled() << "\tautomation_initialized=" << initialized << "\tautomation_busy=" << automation_busy
		  << "\tassociated_complete=" << associated_complete << "\tscenechange_complete=" << scenechange_complete << "\tinput_busy=" << input_busy
		  << "\tinput_generation=" << workspace->InputGeneration() << "\tloader_loading=" << loading << "\tcommands_blocked=" << blocked
		  << "\tvideo_opening=" << video.opening << "\taudio_opening=" << audio.opening
		  << "\tvideo_source_generation=" << video.source_generation << "\taudio_source_generation=" << audio.source_generation
		  << "\trevision=" << document.Revision() << "\tcommitted_revision=" << document.CommittedRevision() << "\tready=" << ready
		  << "\tremaining_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(small_deadline - Clock::now()).count() << '\n';
	trace.close();
	Require(static_cast<bool>(trace) && Clock::now() < small_deadline, "Small commands readiness evidence failed or exceeded the original deadline");
	return ready;
}
void MediaSmoke::ToolbarCommand(Clock::time_point deadline) {
	Reset(false, false, true);
	OPT_SET("App/Show Toolbar")->SetBool(true);
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("app/toggle/toolbar", agi::hotkey::Combo("GacUI", "app/toggle/toolbar", "F11"));
	hotkeys->SetHotkeyMap(map);
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetViewMenuButton(); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Toolbar command fixture has no XML workspace owner");
	Draft();
	auto const before = State();
	auto const committed = document.CommittedRevision();
	auto const undo = document.CanUndo(), redo = document.CanRedo(), modified = document.IsModified();
	auto unchanged = [&] {
		CheckDraft(before);
		Require(document.CommittedRevision() == committed && document.CanUndo() == undo && document.CanRedo() == redo && document.IsModified() == modified &&
					!Audio().Snapshot().loaded && !Video().Snapshot().loaded && Clock::now() < deadline,
				"Toolbar visibility changed history, media or exceeded its original deadline");
	};
	auto verify = [&](bool visible) {
		auto *item = Commands().GetMenuItem("app/toggle/toolbar");
		auto const state = Commands().QueryCommand("app/toggle/toolbar");
		auto const expected = visible ? L"Hide Toolbar" : L"Show Toolbar";
		Require(item && state.exists && state.enabled && item->GetEnabled() && !state.checked && item->GetText() == expected &&
					Editor().GetCommandCatalog().at("app/toggle/toolbar").label == FromGac(expected) &&
					OPT_GET("App/Show Toolbar")->GetBool() == visible && layout->GetToolbarMount()->GetVisible() == visible,
				"Toolbar option, real mount, dynamic caption and available command disagree");
		unchanged();
	};
	verify(true);
	Key(L"!KeyPress:F11");
	verify(false);
	Require(Commands().Execute("app/toggle/toolbar", true), "Toolbar repeat was not consumed");
	verify(false);
	auto *root = Commands().GetViewMenuButton();
	HelpClick(*window, root, deadline);
	auto *popup = root->GetToolstripSubMenu();
	Require(root->GetSubMenuOpening() && popup->GetOpening() && popup->GetNativeWindow()->GetParent() == window->GetNativeWindow(),
			"Toolbar View root did not open its actual owned popup");
	std::vector<GuiControl *> order;
	for (auto *item : popup->GetToolstripItems())
		order.push_back(item);
	Require(order.size() >= 2 && order.back() == Commands().GetMenuItem("app/toggle/toolbar") &&
				!dynamic_cast<GuiToolstripButton *>(order[order.size() - 2]) &&
				std::count(order.begin(), order.end(), Commands().GetMenuItem("app/toggle/toolbar")) == 1,
			"Toolbar command is not the unique final View group after a separator");
	HelpClick(*popup, Commands().GetMenuItem("app/toggle/toolbar"), deadline);
	DrainClose(*popup);
	Require(!root->GetSubMenuOpening() && !popup->GetOpening(), "Toolbar menu leaf did not complete popup close");
	verify(true);
	EditorLeaf("edit/line/paste/over");
	auto *modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen() && !Commands().QueryCommand("app/toggle/toolbar").enabled && Commands().Execute("app/toggle/toolbar") &&
				OPT_GET("App/Show Toolbar")->GetBool(),
			"Toolbar bypassed the current modal authority");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	verify(true);
	queue.Until([&] { return RecordSmallCommandsReadiness("before-input"); }, deadline);
	auto const input_generation = workspace->InputGeneration();
	workspace->OpenInputs({"pending-input.y4m"});
	RecordSmallCommandsReadiness("after-input");
	Require(workspace->IsInputBusy() && workspace->InputGeneration() == input_generation + 1,
			"Toolbar busy fixture did not acquire a fresh real project-input owner");
	queue.Until([&] { return Video().Snapshot().opening; }, deadline);
	open_gate->WaitEntered(deadline);
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(workspace->IsInputBusy() && window->GetEnabled() && !Editor().HasBlockingInteraction() && Editor().CommandsBlocked() &&
				!Commands().QueryCommand("app/toggle/toolbar").enabled && !Commands().GetMenuItem("app/toggle/toolbar")->GetEnabled(),
			"Toolbar shared-busy fixture was not the nonmodal project-input resource owner");
	Require(Commands().Execute("app/toggle/toolbar"), "Toolbar shared-busy command was not consumed");
	Key(L"!KeyPress:F11");
	Require(OPT_GET("App/Show Toolbar")->GetBool() && layout->GetToolbarMount()->GetVisible(),
			"Toolbar command or configured key bypassed the real project-input busy owner");
	unchanged();
	Video().CancelOpen();
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening && !workspace->IsInputBusy(); }, deadline);
	verify(true);
	smoke::CaptureWindow(*window, "small-commands-toolbar.bmp");
	Require(Clock::now() < deadline, "Toolbar artifact exceeded the original scenario deadline");
	Pass("SmallCommandsToolbarHotkeyAndDynamicMenuPreserveDraftsWithoutMedia");
}

void MediaSmoke::AspectAliases(Clock::time_point deadline) {
	Reset(false, false, true);
	constexpr std::array suffixes{"default", "full", "wide", "cinematic", "custom"};
	auto map = hotkeys->GetHotkeyMap();
	for (std::size_t index = 0; index < suffixes.size(); ++index) {
		auto const name = std::string("video/aspect/") + suffixes[index];
		map.emplace(name, agi::hotkey::Combo("GacUI", name, "F" + std::to_string(index + 1)));
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled,
				"Aspect alias is missing or enabled before an accepted source");
	}
	hotkeys->SetHotkeyMap(map);
	OpenVideo(deadline);
	Draft();
	auto const before = State();
	auto const generation = Video().Snapshot().source_generation;
	auto const committed = document.CommittedRevision();
	auto const undo = document.CanUndo(), redo = document.CanRedo(), modified = document.IsModified();
	auto unchanged = [&] {
		CheckDraft(before);
		Require(document.CommittedRevision() == committed && document.CanUndo() == undo && document.CanRedo() == redo && document.IsModified() == modified &&
					Video().Snapshot().source_generation == generation && Clock::now() < deadline,
				"Aspect alias changed document history, accepted source or exceeded the total deadline");
	};
	auto verify = [&](std::size_t active) {
		for (std::size_t index = 0; index < suffixes.size(); ++index) {
			auto const alias = std::string("video/aspect/") + suffixes[index];
			auto const canonical = std::string("video/ar/") + suffixes[index];
			auto const query = Commands().QueryCommand(alias);
			auto const original = Commands().QueryCommand(canonical);
			auto *item = Commands().GetMenuItem(canonical);
			Require(query.exists && query.enabled && query.enabled == original.enabled && query.checked == (index == active) &&
						query.checked == original.checked && item == Commands().GetMenuItem(alias) && item->GetSelected() == query.checked &&
						Editor().GetCommandCatalog().at(alias).label == Editor().GetCommandCatalog().at(canonical).label,
					"Aspect execution alias disagrees with its one canonical menu/radio/caption owner");
		}
		unchanged();
	};
	constexpr std::array modes{VideoAspectMode::Default, VideoAspectMode::Fullscreen, VideoAspectMode::Widescreen, VideoAspectMode::Cinematic};
	constexpr std::array ratios{2.0, 4.0 / 3.0, 16.0 / 9.0, 2.35};
	for (std::size_t index = 0; index < modes.size(); ++index) {
		Key(L"!KeyPress:F" + vl::itow(static_cast<vl::vint>(index + 1)));
		Require(Video().GetAspectMode() == modes[index] && std::abs(Video().GetAspectRatio() - ratios[index]) < 1e-9,
				"Configured wx aspect shortcut did not set its exact existing display ratio");
		verify(index);
	}
	HttpCommand("video/ar/wide");
	verify(2);
	Require(Commands().Execute("video/aspect/full", true), "Known repeated aspect alias was not consumed");
	verify(2);
	HttpCommand("video/play");
	WaitFrame(0, deadline);
	Draw(0);
	workspace->Playback().Tick();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing, "Custom aspect fixture did not reach real drawn-frame playback");
	Key(L"!KeyPress:F5");
	auto *dialog = Video().GetAspectDialog();
	Require(dialog && dialog->IsOpen() && !window->GetEnabled() && dialog->GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow() &&
				workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && !Commands().QueryCommand("video/aspect/full").enabled,
			"Custom alias did not stop playback and acquire the existing real modal owner");
	HelpClick(*dialog->GetWindow(), dialog->GetControl("cancel"), deadline);
	DrainClose(*dialog->GetWindow());
	queue.Flush();
	Require(!Video().GetAspectDialog() && window->GetEnabled() && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
			"Custom Cancel changed transport or retained its completed dialog owner");
	verify(2);
	HttpCommand("video/detach");
	auto *detached = workspace->GetDetachedVideoWindow();
	Require(detached && detached->GetOpening() && Video().GetDisplayComposition()->GetRelatedControlHost() == detached,
			"Aspect detached fixture did not move the actual video owner");
	HttpInput(*detached, L"!KeyPress:F5");
	dialog = Video().GetAspectDialog();
	Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow(),
			"Detached custom alias did not retain the canonical workspace modal owner");
	auto *input = dynamic_cast<GuiSinglelineTextBox *>(dialog->GetControl("aspectInput"));
	Require(input, "Custom aspect form lost its existing editable input");
	HttpInput(*dialog->GetWindow(), L"!LeftClick:", input->GetBoundsComposition());
	HttpInput(*dialog->GetWindow(), L"!KeyPress:Ctrl+A");
	HttpInput(*dialog->GetWindow(), L"!Type:3:2");
	HelpClick(*dialog->GetWindow(), dialog->GetControl("accept"), deadline);
	DrainClose(*dialog->GetWindow());
	queue.Flush();
	Require(Video().GetAspectMode() == VideoAspectMode::Custom && Video().GetAspectRatio() == 1.5,
			"Detached custom alias did not parse and accept its existing display ratio");
	verify(4);
	HttpCommand("video/detach");
	dialogs->path = "pending.video";
	HttpCommand("video/open");
	open_gate->WaitEntered(deadline);
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	Require(Video().Snapshot().opening && Commands().QueryCommand("app/toggle/toolbar").enabled,
			"Actual source replacement did not retain the independent toolbar command");
	for (auto const *suffix : suffixes) {
		auto const name = std::string("video/aspect/") + suffix;
		Require(!Commands().QueryCommand(name).enabled && Commands().Execute(name), "Aspect alias bypassed the real source-opening guard");
	}
	Require(Video().GetAspectMode() == VideoAspectMode::Custom && Video().GetAspectRatio() == 1.5 && !Video().GetAspectDialog(),
			"Blocked aspect aliases changed the retained source ratio or opened a form");
	HttpCommand("gacui/video/cancel-open");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	verify(4);
	smoke::CaptureWindow(*window, "small-commands-aspect.bmp");
	Require(Clock::now() < deadline, "Aspect artifact exceeded the original scenario deadline");
	Pass("SmallCommandsAspectAliasesShareRadioCustomCancelPlaybackAndBusyOwner");
}

void MediaSmoke::VisualToolCommands(Clock::time_point deadline) {
	Reset(false, false, true);
	auto map = hotkeys->GetHotkeyMap();
	map.emplace("video/tool/drag", agi::hotkey::Combo("GacUI", "video/tool/drag", "F6"));
	map.emplace("video/tool/clip", agi::hotkey::Combo("GacUI", "video/tool/clip", "F7"));
	map.emplace("video/tool/rotate/z", agi::hotkey::Combo("GacUI", "video/tool/rotate/z", "F8"));
	map.emplace("video/tool/rotate/xy", agi::hotkey::Combo("GacUI", "video/tool/rotate/xy", "F10"));
	map.emplace("video/tool/scale", agi::hotkey::Combo("GacUI", "video/tool/scale", "F9"));
	hotkeys->SetHotkeyMap(map);
	for (auto const *name : {"video/tool/cross", "video/tool/drag", "video/tool/clip", "video/tool/rotate/z", "video/tool/rotate/xy", "video/tool/scale", "video/tool/shear", "video/tool/vector_clip", "video/tool/measure"})
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled, "Visual command is missing or enabled without video");
	OpenVideo(deadline);
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = Commands().GetViewMenuButton(); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	Require(layout, "Visual command fixture has no actual XML owner");
	auto const panel = layout->GetVideoPanelView();
	GuiScrollContainer *rail_scroll = nullptr;
	Require(panel.visual_tools[0], "Visual command fixture is missing the first rail button");
	for (auto *control = panel.visual_tools[0]->GetParent(); control && control != panel.content; control = control->GetParent())
		if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control)) {
			Require(!rail_scroll, "Visual command rail has multiple scroll owners");
			rail_scroll = scroll;
		}
	Require(rail_scroll && panel.image_scroll && rail_scroll != panel.image_scroll, "Visual command targets need an independent rail scroll owner");
	VisualRail const rail{.scroll = *rail_scroll, .image = *panel.image_scroll};
	auto rail_item = [layout](auto member, std::size_t index) {
		return [layout, member, index] { return (layout->GetVideoPanelView().*member).at(index); };
	};
	auto tool_target = [&](VideoVisualTool mode) {
		auto const found = std::ranges::find(VideoVisualToolbarModes, mode);
		Require(found != VideoVisualToolbarModes.end(), "The requested visual tool has no toolbar identity");
		return rail_item(&VideoPanelView::visual_tools, static_cast<std::size_t>(found - VideoVisualToolbarModes.begin()));
	};
	auto tool_button = [&](VideoVisualTool mode) { return tool_target(mode)(); };
	auto require_reachable = [&](GuiWindow& owner, ResolveControl const& resolve, Clock::time_point until) {
		auto *button = resolve();
		Require(button, "A required visual rail button is missing");
		PrepareHelpTarget(owner, resolve, until, button->GetEnabled(), &rail);
	};
	auto verify = [&](VideoVisualTool mode) {
		Require(Video().GetVisualTool() == mode && tool_button(mode)->GetSelected() &&
					Commands().QueryCommand("video/tool/cross").checked == (mode == VideoVisualTool::Cross) &&
					Commands().QueryCommand("video/tool/drag").checked == (mode == VideoVisualTool::Drag) &&
					Commands().QueryCommand("video/tool/clip").checked == (mode == VideoVisualTool::RectClip) &&
					Commands().QueryCommand("video/tool/rotate/z").checked == (mode == VideoVisualTool::RotateZ) &&
					Commands().QueryCommand("video/tool/rotate/xy").checked == (mode == VideoVisualTool::RotateXY) &&
					Commands().QueryCommand("video/tool/scale").checked == (mode == VideoVisualTool::Scale) &&
					Commands().QueryCommand("video/tool/shear").checked == (mode == VideoVisualTool::Shear) &&
					Commands().QueryCommand("video/tool/vector_clip").checked == (mode == VideoVisualTool::VectorClip) &&
					Commands().QueryCommand("video/tool/measure").checked == (mode == VideoVisualTool::Measure) && Clock::now() < deadline,
				"Visual command radio query and actual rail disagree with their existing tool owner");
	};
	CalculateOwnedHostLayout(*window);
	vl::vint previous_bottom = 0;
	for (auto mode : {VideoVisualTool::Cross, VideoVisualTool::Drag, VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale, VideoVisualTool::RectClip, VideoVisualTool::VectorClip, VideoVisualTool::Shear, VideoVisualTool::Measure}) {
		auto const bounds = tool_button(mode)->GetBoundsComposition()->GetGlobalBounds();
		Require(bounds.Height() > 0 && bounds.y1 >= previous_bottom, "The actual XML rail does not preserve the supported wx tool order");
		previous_bottom = bounds.y2;
	}
	Draft();
	auto const draft_state = State();
	HelpClick(*window, tool_target(VideoVisualTool::Cross), deadline, &rail);
	verify(VideoVisualTool::Cross);
	CheckDraft(draft_state);
	HelpClick(*window, tool_target(VideoVisualTool::Shear), deadline, &rail);
	verify(VideoVisualTool::Shear);
	CheckDraft(draft_state);
	Key(L"!KeyPress:F6");
	verify(VideoVisualTool::Drag);
	CheckDraft(draft_state);
	Key(L"!KeyPress:F8");
	verify(VideoVisualTool::RotateZ);
	CheckDraft(draft_state);
	Key(L"!KeyPress:F10");
	verify(VideoVisualTool::RotateXY);
	CheckDraft(draft_state);
	HelpClick(*window, tool_target(VideoVisualTool::RotateXY), deadline, &rail);
	verify(VideoVisualTool::RotateXY);
	CheckDraft(draft_state);
	Key(L"!KeyPress:F9");
	verify(VideoVisualTool::Scale);
	CheckDraft(draft_state);
	Key(L"!KeyPress:F7");
	verify(VideoVisualTool::RectClip);
	CheckDraft(draft_state);
	HttpCommand("app/display/subs");
	for (auto const *name : {"video/tool/cross", "video/tool/drag", "video/tool/clip", "video/tool/rotate/z", "video/tool/rotate/xy", "video/tool/scale", "video/tool/shear", "video/tool/measure"})
		Require(!Commands().QueryCommand(name).enabled && Commands().Execute(name), "Hidden video permitted visual tool selection");
	verify(VideoVisualTool::RectClip);
	HttpCommand("app/display/video_subs");
	EditorLeaf("edit/line/paste/over");
	auto *modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen() && !Commands().QueryCommand("video/tool/drag").enabled && Commands().Execute("video/tool/drag"),
			"Visual command bypassed its editor modal authority");
	for (auto const *name : {"video/tool/cross", "video/tool/rotate/z", "video/tool/rotate/xy", "video/tool/scale", "video/tool/shear", "video/tool/measure"})
		Require(!Commands().QueryCommand(name).enabled && Commands().Execute(name), "Transform command bypassed its editor modal authority");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	verify(VideoVisualTool::RectClip);
	CheckDraft(draft_state);
	HttpCommand("gacui/edit/discard");
	HttpText(Editor().GetTextEditor(), LR"({\alpha&HFF&\pos(16,16)}preview command)");
	Require(!Editor().HasDraft() && Editor().CanVisualEditInput(), "Visual preview fixture retained an unapplied edit");
	Video().SetZoom(4.0);
	Video().Seek(3);
	WaitFrame(3, deadline);
	Key(L"!KeyPress:F6");
	auto tick = [&] {
		Require(Clock::now() < deadline, "Visual interaction exceeded the original total deadline");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*window, smoke::RequireIsolatedKeyDesktop, deadline);
		CalculateOwnedHostLayout(*window);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	};
	auto until = [&](auto predicate) {
		while (!predicate()) {
			tick();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	};
	until([&] {
		auto const surface = Video().DebugSurfaceSnapshot();
		return Video().IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision &&
			   dynamic_cast<VisualToolDragSnapshot const *>(surface.drawn_visual_tool_snapshot.get());
	});
	auto const before = State();
	auto const original_text = document.ActiveText();
	auto const committed = document.CommittedRevision();
	auto const source = Video().Snapshot().source_generation;
	auto const before_surface = Video().DebugSurfaceSnapshot();
	auto const *drag = dynamic_cast<VisualToolDragSnapshot const *>(before_surface.drawn_visual_tool_snapshot.get());
	Require(drag && drag->features.size() == 1 && drag->features.front().line_id == before.id,
			"Visual preview did not draw exactly the active line's position handle");
	auto *display = Video().GetDisplayComposition();
	auto const bounds = display->GetGlobalBounds();
	auto const feature = drag->features.front().pos;
	Point const start{bounds.x1 + static_cast<vl::vint>(std::lround(feature.X())), bounds.y1 + static_cast<vl::vint>(std::lround(feature.Y()))};
	Point const end{start.x + 16, start.y + 8};
	auto const native_client = window->GetNativeWindow()->GetClientSize();
	for (auto const point : {start, end}) {
		auto const native_point = window->GetNativeWindow()->Convert(point);
		Require(native_point.x.value >= 0 && native_point.y.value >= 0 && native_point.x.value < native_client.x.value && native_point.y.value < native_client.y.value,
				"Visual input point is outside its actual native owner");
		for (GuiGraphicsComposition *ancestor = display; ancestor; ancestor = ancestor->GetParent()) {
			auto const area = ancestor->GetGlobalBounds();
			Require(point.x >= area.x1 && point.y >= area.y1 && point.x < area.x2 && point.y < area.y2, "Visual input point is clipped by its actual ancestor");
		}
	}
	Point delivered;
	auto *receiver = display->GetEventReceiver();
	auto moved = receiver->mouseMove.AttachLambda([&](auto *, GuiMouseEventArgs& args) { delivered = {args.x, args.y}; });
	auto remove_observer = agi::make_scope_exit([&] { receiver->mouseMove.Detach(moved); });
	auto mouse = [&](wchar_t const *action, Point point) { HttpInput(*window, vl::WString(action), display, Point(point.x - bounds.x1, point.y - bounds.y1)); };
	mouse(L"!MouseMove:", start);
	until([&] {
		auto const surface = Video().DebugSurfaceSnapshot();
		return surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot &&
			   surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered.x), static_cast<float>(delivered.y))).has_value();
	});
	mouse(L"!LeftDown:", start);
	Require(window->GetNativeWindow()->IsCapturing() && Video().DebugVisualInteractionPending(), "Visual command fixture did not start a real captured preview");
	auto const accepted_before_preview = Video().DebugAcceptedFrameCount();
	mouse(L"!MouseMove:", end);
	until([&] {
		auto const surface = Video().DebugSurfaceSnapshot();
		return surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot != before_surface.drawn_visual_tool_snapshot &&
			   Video().DebugAcceptedFrameCount() > accepted_before_preview && Video().IsCurrentFrameDrawn();
	});
	Require(State() == before && document.CommittedRevision() == committed && Video().DebugVisualInteractionPending(),
			"Unreleased visual preview changed the committed subtitle owner");
	Key(L"!KeyPress:F7");
	Require(Video().GetVisualTool() == VideoVisualTool::RectClip && !window->GetNativeWindow()->IsCapturing() &&
				!Video().DebugVisualInteractionPending() && document.CommittedRevision() == committed + 1 && document.ActiveText() != original_text,
			"Tool-switch shortcut did not finalize and release its preview before pointer-up");
	auto const switched_text = document.ActiveText();
	mouse(L"!LeftUp:", end);
	Require(document.CommittedRevision() == committed + 1 && document.ActiveText() == switched_text,
			"Retired pointer-up added a second commit after the tool-switch transaction");
	verify(VideoVisualTool::RectClip);
	until([&] { return !Video().DebugVisualInteractionPending() && Video().IsCurrentFrameDrawn(); });
	auto const changed_text = document.ActiveText();
	Require(!window->GetNativeWindow()->IsCapturing() && changed_text != original_text && changed_text.find("\\pos(") != std::string::npos &&
				changed_text.ends_with("}preview command") && document.ActiveLine()->Start.GetMillisecond() == before.start && document.ActiveLine()->End.GetMillisecond() == before.end &&
				document.SelectedRows() == before.selected && document.ActiveRow() == before.active && Video().Snapshot().source_generation == source &&
				Video().Snapshot().displayed_frame == 3 && !Editor().HasDraft(),
			"Configured tool switch lost preview commit, timing, source or capture ownership");
	EditorLeaf("edit/undo");
	Require(document.ActiveText() == original_text, "Tool-switch preview did not commit exactly one undo transaction");
	EditorLeaf("edit/redo");
	Require(document.ActiveText() == changed_text, "Tool-switch preview did not retain its exact redo value");
	auto transform_hold = [&](VideoVisualTool mode, wchar_t const *key, GuiWindow& owner, char const *artifact) {
		HttpInput(owner, key);
		verify(mode);
		until([&] {
			auto const surface = Video().DebugSurfaceSnapshot();
			auto const area = display->GetCachedClientArea();
			return display->GetRelatedControlHost() == &owner && surface.logical_width == area.Width() && surface.logical_height == area.Height() &&
				   Video().IsCurrentFrameDrawn() && surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot;
		});
		auto const surface = Video().DebugSurfaceSnapshot();
		auto const area = display->GetCachedClientArea();
		Require(area.Width() > 60 && area.Height() > 60, "Actual transform host cannot contain its intended hold points");
		Point const first{24, 24}, last{36, 32};
		Require(!surface.drawn_visual_tool_snapshot->HitTest(Vector2D(24, 24)), "The transform body hold unexpectedly targets a drawn origin marker");
		auto const global = display->GetGlobalBounds();
		auto const client = owner.GetNativeWindow()->GetClientSize();
		for (auto local : {first, last}) {
			Point const point{global.x1 + local.x, global.y1 + local.y};
			auto const device = owner.GetNativeWindow()->Convert(point);
			Require(device.x.value >= 0 && device.y.value >= 0 && device.x.value < client.x.value && device.y.value < client.y.value, "Transform hold point is outside its actual native owner");
			for (GuiGraphicsComposition *ancestor = display; ancestor; ancestor = ancestor->GetParent()) {
				auto const bounds = ancestor->GetGlobalBounds();
				Require(point.x >= bounds.x1 && point.y >= bounds.y1 && point.x < bounds.x2 && point.y < bounds.y2, "Transform hold point is clipped by its actual ancestor");
			}
		}
		auto const state = State();
		auto const text = document.ActiveText();
		auto const revision = document.CommittedRevision();
		auto const accepted = Video().DebugAcceptedFrameCount();
		HttpInput(owner, L"!MouseMove:", display, first);
		HttpInput(owner, L"!LeftDown:", display, first);
		Require(owner.GetNativeWindow()->IsCapturing() && Video().DebugVisualInteractionPending(), "Transform command did not capture its actual host");
		HttpInput(owner, L"!MouseMove:", display, last);
		until([&] { return Video().DebugAcceptedFrameCount() > accepted && Video().IsCurrentFrameDrawn() && Video().DebugSurfaceSnapshot().drawn_visual_tool_snapshot != surface.drawn_visual_tool_snapshot; });
		Require(State() == state && document.CommittedRevision() == revision, "Transform command preview modified committed document, timing, selection or draft state");
		smoke::CaptureWindow(owner, std::string(artifact) + "-preview.bmp");
		HttpInput(owner, L"!KeyPress:F7");
		verify(VideoVisualTool::RectClip);
		Require(!owner.GetNativeWindow()->IsCapturing() && document.CommittedRevision() == revision + 1 && document.ActiveText() != text, "Transform tool switch did not finish exactly one actual preview transaction");
		auto const transformed = document.ActiveText();
		HttpInput(owner, L"!LeftUp:", display, last);
		Require(document.CommittedRevision() == revision + 1 && document.ActiveText() == transformed, "Late transform release committed twice");
		until([&] { return !Video().DebugVisualInteractionPending() && Video().IsCurrentFrameDrawn(); });
		EditorLeaf("edit/undo");
		Require(document.ActiveText() == text, "Transform command Undo did not exactly restore its pre-preview ASS");
		EditorLeaf("edit/redo");
		Require(document.ActiveText() == transformed, "Transform command Redo did not exactly restore its completed ASS");
		smoke::CaptureWindow(owner, std::string(artifact) + "-history.bmp");
	};
	transform_hold(VideoVisualTool::RotateZ, L"!KeyPress:F8", *window, "small-commands-rotate");
	transform_hold(VideoVisualTool::RotateXY, L"!KeyPress:F10", *window, "small-commands-rotate-xy");
	HttpCommand("video/detach");
	auto *detached = workspace->GetDetachedVideoWindow();
	Require(detached && detached->GetOpening(), "Visual command detached host was not opened");
	transform_hold(VideoVisualTool::Scale, L"!KeyPress:F9", *detached, "small-commands-detached-scale");
	transform_hold(VideoVisualTool::RotateXY, L"!KeyPress:F10", *detached, "small-commands-detached-rotate-xy");
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Delete");
	std::ofstream draft_preparation("small-commands-detached-draft-preparation.tsv");
	draft_preparation << "body_utf16_length\tdocument_revision\n"
					  << Editor().GetTextEditor()->GetText().Length() << '\t' << document.Revision() << '\n';
	draft_preparation.close();
	Require(static_cast<bool>(draft_preparation) && Editor().GetTextEditor()->GetText().Length() == 0, "Detached transform draft preparation did not clear and record the prior ASS through native input");
	Draft();
	auto const detached_draft = State();
	CheckDraft(detached_draft);
	HttpInput(*detached, L"!KeyPress:F8");
	verify(VideoVisualTool::RotateZ);
	CheckDraft(detached_draft);
	HttpInput(*detached, L"!KeyPress:F10");
	verify(VideoVisualTool::RotateXY);
	CheckDraft(detached_draft);
	HttpInput(*detached, L"!KeyPress:F9");
	verify(VideoVisualTool::Scale);
	CheckDraft(detached_draft);
	HttpCommand("gacui/edit/discard");
	HttpInput(*detached, L"!KeyPress:F6");
	verify(VideoVisualTool::Drag);
	HttpCommand("video/detach");
	dialogs->path = "pending.video";
	HttpCommand("video/open");
	open_gate->WaitEntered(deadline);
	auto release = agi::make_scope_exit([gate = open_gate] { gate->Release(); });
	for (auto const *name : {"video/tool/cross", "video/tool/drag", "video/tool/clip", "video/tool/rotate/z", "video/tool/rotate/xy", "video/tool/scale", "video/tool/shear", "video/tool/measure"})
		Require(!Commands().QueryCommand(name).enabled && Commands().Execute(name) && Video().GetVisualTool() == VideoVisualTool::Drag,
				"Visual command bypassed the actual pending-source owner");
	HttpCommand("gacui/video/cancel-open");
	open_gate->Release();
	queue.Until([&] { return !Video().Snapshot().opening; }, deadline);
	verify(VideoVisualTool::Drag);
	auto defaults = LoadEditorHotkeys("visual-command-default-hotkeys.json", *config::opt);
	hotkeys->SetHotkeyMap(defaults->GetHotkeyMap());
	Require(hotkeys->ScanExact("Visual Rotate Z", "Right") == "video/tool/nudge/right" &&
				hotkeys->ScanExact("Visual Rotate Z", "Alt-Up") == "video/tool/nudge/up/large" &&
				hotkeys->ScanExact("Visual Scale", "Right") == "video/tool/nudge/right" &&
				hotkeys->ScanExact("Video", "A") == "video/tool/cross",
			"The shipped visual keyboard contexts do not own the expected plain and large steps");
	auto const rotate_step = OPT_GET("Tool/Visual/Nudge/Rotate Step")->GetDouble();
	auto const origin_large = OPT_GET("Tool/Visual/Nudge/Origin Step Large")->GetDouble();
	auto const scale_step = OPT_GET("Tool/Visual/Nudge/Scale Step")->GetDouble();
	auto restore_steps = agi::make_scope_exit([&] {
		OPT_SET("Tool/Visual/Nudge/Rotate Step")->SetDouble(rotate_step);
		OPT_SET("Tool/Visual/Nudge/Origin Step Large")->SetDouble(origin_large);
		OPT_SET("Tool/Visual/Nudge/Scale Step")->SetDouble(scale_step);
	});
	OPT_SET("Tool/Visual/Nudge/Rotate Step")->SetDouble(0.25);
	OPT_SET("Tool/Visual/Nudge/Origin Step Large")->SetDouble(2.5);
	OPT_SET("Tool/Visual/Nudge/Scale Step")->SetDouble(0.5);
	std::ofstream command_evidence("small-commands-visual-keyboard.tsv");
	command_evidence << "case\trevision\tcommitted_revision\tframe\tsource\tpending\ttext\n";
	auto record_command = [&](char const *name) {
		command_evidence << name << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t'
						 << Video().Snapshot().displayed_frame << '\t' << Video().Snapshot().source_generation << '\t'
						 << Video().DebugVisualInteractionPending() << '\t' << document.ActiveText() << '\n'
						 << std::flush;
		Require(static_cast<bool>(command_evidence), "Could not retain visual keyboard command evidence");
	};
	auto command_ready = [&] {
		until([&] { return Video().CanNudgeVisualTool() && Video().IsCurrentFrameDrawn() && !Video().DebugVisualInteractionPending(); });
	};
	auto command_done = [&] {
		until([&] { return Video().IsCurrentFrameDrawn() && !Video().DebugVisualInteractionPending(); });
	};
	auto focus_video = [&] {
		HttpInput(*window, L"!LeftClick:", display, Point(24, 24));
		command_done();
		Require(window->GetGraphicsHost()->GetFocusedComposition() == display &&
					Commands().KeyboardContext() == Video().VisualToolKeyboardContext(),
				"Real display input did not retain the selected tool's keyboard context");
	};
	HttpCommand("video/tool/drag");
	command_done();
	focus_video();
	auto const cross_state = State();
	Key(L"!KeyPress:A");
	verify(VideoVisualTool::Cross);
	command_done();
	Require(State() == cross_state && Commands().KeyboardContext() == "Video" && !Video().DebugVisualInteractionPending(),
			"The default A shortcut did not select Cross without altering document or history");
	auto const hover_revision = document.Revision();
	HttpInput(*window, L"!MouseMove:", display, Point(30, 22));
	command_done();
	auto const docked_cross = Video().DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
	Require(docked_cross && !docked_cross->HitTest(Vector2D(30, 22)) && document.Revision() == hover_revision,
			"The docked Cross native hover did not draw its non-draggable snapshot");
	auto *cross_cursor = display->GetAssociatedCursor();
	Require(cross_cursor && !cross_cursor->IsSystemCursor() && window->GetNativeWindow()->GetWindowCursor() == cross_cursor,
			"The docked Cross did not own its actual native hidden cursor");
	HttpCommand("video/tool/drag");
	verify(VideoVisualTool::Drag);
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:A");
	verify(VideoVisualTool::Drag);
	Require(document.Revision() == hover_revision, "The physical A key in body focus executed a geometry edit");
	HttpCommand("video/detach");
	auto *cross_detached = workspace->GetDetachedVideoWindow();
	Require(cross_detached && cross_detached->GetOpening(), "Cross did not acquire its real detached native owner");
	HttpInput(*cross_detached, L"!LeftClick:", display, Point(25, 21));
	HttpInput(*cross_detached, L"!KeyPress:A");
	verify(VideoVisualTool::Cross);
	HttpInput(*cross_detached, L"!MouseMove:", display, Point(31, 27));
	command_done();
	auto const detached_cross = Video().DebugSurfaceSnapshot().drawn_visual_tool_snapshot;
	Require(detached_cross && detached_cross != docked_cross && !detached_cross->HitTest(Vector2D(31, 27)) &&
				!cross_detached->GetNativeWindow()->IsCapturing() && State() == cross_state,
			"Detached Cross reused stale owner geometry, captured a hover or changed the document");
	Require(display->GetAssociatedCursor() == cross_cursor && cross_detached->GetNativeWindow()->GetWindowCursor() == cross_cursor &&
				window->GetNativeWindow()->GetWindowCursor() != cross_cursor,
			"Cross hidden cursor did not transfer exclusively to its detached native owner");
	Require(Video().BeginColorPick([](VideoColorPickResult const&) {}), "Cross color-pick fixture did not arm its owning interaction");
	Require(display->GetAssociatedCursor() == GetCurrentController()->ResourceService()->GetSystemCursor(INativeCursor::Cross),
			"Cross hidden cursor overrode the color-pick owner's cursor");
	Video().CancelColorPick();
	Require(display->GetAssociatedCursor() == cross_cursor && cross_detached->GetNativeWindow()->GetWindowCursor() == cross_cursor,
			"Color-pick cancellation did not restore the current Cross cursor owner");
	HttpCommand("video/tool/scale");
	verify(VideoVisualTool::Scale);
	Require(display->GetAssociatedCursor() == nullptr, "Leaving Cross retained its hidden cursor on the real display");
	HttpCommand("video/detach");
	Pass("SmallCommandsCrossStandardAndDefaultKeyUseOwnedVideoFocus");
	auto const keyboard_baseline = LR"({\alpha&HFF&\pos(16,16)\org(12,14)\frz30\fscx100\fscy100}keyboard command)";
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Backspace");
	Require(document.ActiveText().empty(), "Visual keyboard setup did not delete the selected prior body before brace input");
	HttpText(Editor().GetTextEditor(), keyboard_baseline);
	Require(!Editor().HasDraft() && document.ActiveText() == FromGac(keyboard_baseline),
			"Visual keyboard fixture did not commit the exact independently supplied ASS baseline");
	HttpCommand("video/tool/rotate/z");
	command_ready();
	focus_video();
	auto const keyboard_before = document.ActiveText();
	auto const keyboard_revision = document.Revision();
	auto const keyboard_committed = document.CommittedRevision();
	auto const keyboard_frame = Video().Snapshot().displayed_frame;
	auto const keyboard_source = Video().Snapshot().source_generation;
	Key(L"!KeyPress:Right");
	Key(L"!KeyPress:Alt+Up");
	record_command("z-key-burst");
	Require(document.ActiveText() == keyboard_before && document.Revision() == keyboard_revision &&
				document.CommittedRevision() == keyboard_committed && Video().DebugVisualInteractionPending(),
			"Plain and Alt keyboard Nudge did not retain one pending burst");
	command_done();
	auto const keyboard_result = R"({\alpha&HFF&\pos(16,16)\fscx100\fscy100\frz30.25\org(12,11.5)}keyboard command)";
	record_command("z-key-final");
	Require(document.ActiveText() == keyboard_result && document.Revision() == keyboard_revision + 1 &&
				document.CommittedRevision() == keyboard_committed + 1 && Video().Snapshot().displayed_frame == keyboard_frame &&
				Video().Snapshot().source_generation == keyboard_source,
			"Default tool keys changed the video frame/source or missed custom decimal rotation/origin steps");
	Key(L"!KeyPress:Ctrl+Z");
	command_done();
	Require(document.ActiveText() == keyboard_before, "One real Undo key did not restore the completed Nudge burst");
	command_ready();
	auto const immediate_revision = document.CommittedRevision();
	Key(L"!KeyPress:Right");
	Key(L"!KeyPress:Right");
	Require(Video().DebugVisualInteractionPending() && document.CommittedRevision() == immediate_revision,
			"The repeated-key fixture did not reach an uncommitted Nudge burst");
	Key(L"!KeyPress:Ctrl+Z");
	command_done();
	record_command("z-immediate-undo");
	Require(document.ActiveText() == keyboard_before && document.CommittedRevision() == immediate_revision + 2 && document.CanRedo(),
			"Immediate Undo did not first finish and then undo exactly the current Nudge burst");
	Key(L"!KeyPress:Ctrl+Y");
	command_done();
	Require(document.ActiveText() == R"({\alpha&HFF&\pos(16,16)\org(12,14)\fscx100\fscy100\frz30.5}keyboard command)",
			"Redo did not restore both repeated plain-key steps as one transaction");
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	auto const body_text = document.ActiveText();
	auto const body_revision = document.Revision();
	Key(L"!KeyPress:Left");
	Key(L"!KeyPress:Right");
	tick();
	Require(document.ActiveText() == body_text && document.Revision() == body_revision &&
				!Video().DebugVisualInteractionPending() && Video().Snapshot().displayed_frame == keyboard_frame,
			"Body caret arrows escaped text focus and executed a visual Nudge or video seek");
	HttpCommand("video/tool/scale");
	command_ready();
	focus_video();
	auto const scale_before = document.ActiveText();
	auto const scale_revision = document.CommittedRevision();
	Key(L"!KeyPress:Right");
	Require(Video().DebugVisualInteractionPending() && document.CommittedRevision() == scale_revision,
			"Scale keyboard fixture did not retain its pending burst");
	HttpCommand("video/tool/scale/normalize/y");
	command_done();
	record_command("scale-nudge-normalize-y");
	auto const scale_nudged = R"({\alpha&HFF&\pos(16,16)\org(12,14)\frz30.5\fscx100.5\fscy100}keyboard command)";
	Require(document.ActiveText() == scale_nudged && document.CommittedRevision() == scale_revision + 1,
			"Nudge followed by already-normal Y did not preserve the single changed transaction");
	Require(panel.visual_normalize[0] && panel.visual_normalize[0]->GetEnabled(), "The XML Scale Normalize X button is unavailable");
	HelpClick(*window, rail_item(&VideoPanelView::visual_normalize, 0), deadline, &rail);
	command_done();
	record_command("scale-normalize-x-toolbar");
	auto const normalized_text = document.ActiveText();
	Require(normalized_text == R"({\alpha&HFF&\pos(16,16)\org(12,14)\frz30.5\fscx100\fscy99.502}keyboard command)" &&
				document.CommittedRevision() == scale_revision + 2 && Video().Snapshot().displayed_frame == keyboard_frame,
			"Actual Scale toolbar normalization missed its ratio-preserving independent history entry");
	EditorLeaf("edit/undo");
	command_done();
	Require(document.ActiveText() == scale_nudged, "One Normalize Undo did not restore only its preceding Nudge");
	record_command("scale-normalize-x-undo");
	EditorLeaf("edit/undo");
	command_done();
	Require(document.ActiveText() == scale_before, "The next Undo did not restore the preceding Scale Nudge baseline");
	record_command("scale-nudge-undo");
	EditorLeaf("edit/line/paste/over");
	modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen() && Editor().CommandsBlocked(), "Visual keyboard modal did not acquire editor authority");
	auto const modal_before = document.ActiveText();
	auto const modal_revision = document.CommittedRevision();
	for (auto const *name : {"video/tool/nudge/right", "video/tool/nudge/up/large", "video/tool/scale/normalize/x"})
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled && Commands().Execute(name),
				"Visual discrete command escaped active modal authority");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Right");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Alt+Up");
	Require(document.ActiveText() == modal_before && document.CommittedRevision() == modal_revision &&
				!Video().DebugVisualInteractionPending() && Video().Snapshot().displayed_frame == keyboard_frame,
			"Keys owned by the real modal edited subtitle geometry or sought video");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	Require(!Editor().CommandsBlocked(), "Visual keyboard modal did not retire its authority");
	record_command("modal-retired");
	Pass("SmallCommandsVisualDefaultKeysRespectFocusModalAndPendingHistory");
	auto const shear_small = OPT_GET("Tool/Visual/Nudge/Shear Step")->GetDouble();
	auto const shear_large = OPT_GET("Tool/Visual/Nudge/Shear Step Large")->GetDouble();
	auto restore_shear = agi::make_scope_exit([&] {
		OPT_SET("Tool/Visual/Nudge/Shear Step")->SetDouble(shear_small);
		OPT_SET("Tool/Visual/Nudge/Shear Step Large")->SetDouble(shear_large);
	});
	OPT_SET("Tool/Visual/Nudge/Shear Step")->SetDouble(0.025);
	OPT_SET("Tool/Visual/Nudge/Shear Step Large")->SetDouble(0.2);
	Require(hotkeys->ScanExact("Visual Shear", "Right") == "video/tool/nudge/right" &&
				hotkeys->ScanExact("Visual Shear", "Alt-Up") == "video/tool/nudge/up/large" &&
				hotkeys->ScanExact("Visual Shear", "Ctrl-Home") == "video/tool/shear/reset/x" &&
				hotkeys->ScanExact("Visual Shear", "Ctrl-End") == "video/tool/shear/reset/y",
			"Shipped Shear keys do not retain their axis-specific command identities");
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Backspace");
	auto const shear_baseline = R"({\alpha&HFF&\pos(16,16)\org(12,14)\fax0.2\fay-0.1}shear command)";
	HttpText(Editor().GetTextEditor(), LR"({\alpha&HFF&\pos(16,16)\org(12,14)\fax0.2\fay-0.1}shear command)");
	Require(document.ActiveText() == shear_baseline && !Editor().HasDraft(), "Shear keyboard fixture did not commit its exact independent source");
	auto const shear_state = State();
	auto const shear_committed = document.CommittedRevision();
	HelpClick(*window, tool_target(VideoVisualTool::Shear), deadline, &rail);
	verify(VideoVisualTool::Shear);
	command_ready();
	Require(State() == shear_state && document.CommittedRevision() == shear_committed && !Editor().HasDraft(),
			"Shear toolbar selection changed the subtitle, history or draft");
	focus_video();
	Require(Commands().KeyboardContext() == "Visual Shear" && !display->GetAssociatedCursor() &&
				window->GetNativeWindow()->GetWindowCursor() != cross_cursor,
			"Shear toolbar did not own its normal cursor and actual keyboard context");
	Key(L"!KeyPress:Right");
	Key(L"!KeyPress:Alt+Up");
	Require(document.ActiveText() == shear_baseline && document.CommittedRevision() == shear_committed &&
				Video().DebugVisualInteractionPending(),
			"Shear keys did not preserve one pending per-axis Nudge burst");
	Key(L"!KeyPress:Ctrl+Home");
	command_done();
	auto const shear_nudged = R"({\alpha&HFF&\pos(16,16)\org(12,14)\fax0.225\fay-0.3}shear command)";
	auto const shear_reset_x = R"({\alpha&HFF&\pos(16,16)\org(12,14)\fay-0.3\fax0}shear command)";
	Require(document.ActiveText() == shear_reset_x && document.CommittedRevision() == shear_committed + 2 &&
				Video().Snapshot().displayed_frame == keyboard_frame && Video().Snapshot().source_generation == keyboard_source,
			"Real Shear keys failed to use custom own-axis steps and a separate queued X Reset");
	Key(L"!KeyPress:Ctrl+End");
	command_done();
	Require(document.ActiveText() == R"({\alpha&HFF&\pos(16,16)\org(12,14)\fax0\fay0}shear command)" &&
				document.CommittedRevision() == shear_committed + 3,
			"Real Shear Y Reset changed the other axis or transaction count");
	Key(L"!KeyPress:Ctrl+Z");
	command_done();
	Require(document.ActiveText() == shear_reset_x, "First Shear keyboard Undo did not restore X Reset");
	Key(L"!KeyPress:Ctrl+Z");
	command_done();
	Require(document.ActiveText() == shear_nudged, "Second Shear keyboard Undo did not restore only the Nudge burst");
	Key(L"!KeyPress:Ctrl+Z");
	command_done();
	Require(document.ActiveText() == shear_baseline, "Third Shear keyboard Undo did not restore the exact starting axes");
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	auto const shear_body_revision = document.CommittedRevision();
	Key(L"!KeyPress:Right");
	Key(L"!KeyPress:Ctrl+Home");
	Key(L"!KeyPress:Ctrl+End");
	tick();
	Require(document.ActiveText() == shear_baseline && document.CommittedRevision() == shear_body_revision &&
				!Video().DebugVisualInteractionPending(),
			"Body caret keys escaped into Shear Nudge or Reset");
	EditorLeaf("edit/line/paste/over");
	modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen(), "Shear modal fixture did not open its actual owner");
	for (auto const *name : {"video/tool/shear", "video/tool/shear/reset/x", "video/tool/shear/reset/y", "video/tool/nudge/right"})
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled && Commands().Execute(name),
				"Shear command escaped editor modal ownership");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Ctrl+Home");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Ctrl+End");
	Require(document.ActiveText() == shear_baseline && document.CommittedRevision() == shear_body_revision,
			"Modal Reset keys changed Shear geometry");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	HttpCommand("video/detach");
	auto *shear_detached = workspace->GetDetachedVideoWindow();
	Require(shear_detached && shear_detached->GetOpening(), "Shear did not acquire its detached native owner");
	std::ofstream detached_shear("small-commands-detached-shear.tsv");
	auto record_detached_shear = [&](char const *stage) {
		auto const surface = Video().DebugSurfaceSnapshot();
		auto const interaction = Video().DebugVisualInteractionSnapshot();
		auto const area = display->GetGlobalBounds();
		auto const nudge = Commands().QueryCommand("video/tool/nudge/right");
		auto const reset_y = Commands().QueryCommand("video/tool/shear/reset/y");
		detached_shear << stage << "\trevision=" << document.Revision() << "\tcommitted=" << document.CommittedRevision()
					   << "\ttext=" << document.ActiveText() << "\tframe=" << Video().Snapshot().displayed_frame
					   << "\texpected_frame=" << keyboard_frame << "\trequested=" << Video().Snapshot().requested_frame
					   << "\tsource=" << Video().Snapshot().source_generation << "\ttool=" << static_cast<int>(Video().GetVisualTool())
					   << "\tcontext=" << Video().VisualToolKeyboardContext() << "\tfocus=" << (shear_detached->GetGraphicsHost()->GetFocusedComposition() == display)
					   << "\towner=" << (display->GetRelatedControlHost() == shear_detached)
					   << "\tnative_capture=" << shear_detached->GetNativeWindow()->IsCapturing() << "\tpending=" << Video().DebugVisualInteractionPending()
					   << "\tinteracting=" << interaction.controller_interacting << "\tcaptured=" << interaction.captured
					   << "\tinteraction_id=" << interaction.interaction_id << "\tcan_nudge=" << Video().CanNudgeVisualTool()
					   << "\tnudge_enabled=" << nudge.enabled << "\treset_enabled=" << reset_y.enabled
					   << "\tcan_edit=" << Editor().CanVisualEditInput() << "\tdraft=" << Editor().HasDraft()
					   << "\tblocked=" << Editor().CommandsBlocked() << "\tvideo_modal=" << Video().IsDialogOpen()
					   << "\tmotion_pending=" << Video().Snapshot().motion_track_pending
					   << "\tscale_step=" << OPT_GET("Tool/Visual/Nudge/Shear Step")->GetDouble()
					   << "\tlogical=" << surface.logical_width << ',' << surface.logical_height
					   << "\tdisplay=" << area.x1 << ',' << area.y1 << ',' << area.x2 << ',' << area.y2
					   << "\tframebuffer=" << surface.width << ',' << surface.height
					   << "\tviewport=" << surface.viewport.x << ',' << surface.viewport.y << ',' << surface.viewport.width << ',' << surface.viewport.height
					   << "\tdrawn=" << surface.drawn_revision << "\tupload=" << surface.upload_revision
					   << "\tdrawn_frame=" << surface.drawn_frame_number << '\n'
					   << std::flush;
		for (auto const& error : errors)
			detached_shear << "reported-error\t" << error << '\n'
						   << std::flush;
		Require(static_cast<bool>(detached_shear), "Cannot retain actual detached Shear admission and Final operands");
	};
	record_detached_shear("after-detach");
	HttpInput(*shear_detached, L"!LeftClick:", display, Point(24, 24));
	command_ready();
	record_detached_shear("before-right");
	Require(shear_detached->GetGraphicsHost()->GetFocusedComposition() == display &&
				std::string_view(Video().VisualToolKeyboardContext()) == "Visual Shear" && !display->GetAssociatedCursor() &&
				shear_detached->GetNativeWindow()->GetWindowCursor() != cross_cursor,
			"Detached Shear retained Cross hidden cursor or another tool keyboard context");
	HttpInput(*shear_detached, L"!KeyPress:Right");
	record_detached_shear("after-right");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+End");
	record_detached_shear("after-reset-key");
	command_done();
	record_detached_shear("after-final");
	Require(document.ActiveText() == R"({\alpha&HFF&\pos(16,16)\org(12,14)\fax0.225\fay0}shear command)" &&
				!shear_detached->GetNativeWindow()->IsCapturing() && Video().Snapshot().displayed_frame == keyboard_frame,
			"Detached Shear did not deliver its own Nudge/Reset keys without capture or video seeking");
	record_command("shear-detached-keys");
	auto const detached_reset = document.ActiveText();
	auto const detached_nudged = R"({\alpha&HFF&\pos(16,16)\org(12,14)\fay-0.1\fax0.225}shear command)";
	auto const detached_revision = document.CommittedRevision();
	std::ofstream detached_commands("small-commands-detached-editor.tsv");
	detached_commands << "stage\trevision\tcommitted_revision\tframe\tsource\tpending\tfocus\ttext\texpected_text\texpected_revision\tcan_undo\tcan_redo\tcontext\trow_count\thide_tags\n";
	auto record_detached = [&](char const *stage, std::string_view expected_text = {}, std::optional<std::uint64_t> expected_revision = {}) {
		detached_commands << stage << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t'
						  << Video().Snapshot().displayed_frame << '\t' << Video().Snapshot().source_generation << '\t'
						  << Video().DebugVisualInteractionPending() << '\t'
						  << (shear_detached->GetGraphicsHost()->GetFocusedComposition() == display) << '\t'
						  << document.ActiveText() << '\t' << expected_text << '\t';
		if (expected_revision)
			detached_commands << *expected_revision;
		detached_commands << '\t' << document.CanUndo() << '\t' << document.CanRedo() << '\t'
						  << Video().VisualToolKeyboardContext() << '\t' << document.RowCount() << '\t'
						  << OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() << '\n'
						  << std::flush;
		Require(static_cast<bool>(detached_commands), "Cannot retain detached editor command operands");
	};
	for (auto const *name : {"edit/undo", "edit/redo", "grid/tag/cycle_hiding", "edit/line/duplicate", "gacui/edit/block/left", "edit/text/select/all"}) {
		auto const editor_query = Editor().QueryCommand(name), media_query = Commands().QueryCommand(name);
		detached_commands << "route\t" << name << "\teditor_exists=" << editor_query.exists << "\teditor_enabled=" << editor_query.enabled
						  << "\tmedia_exists=" << media_query.exists << "\tmedia_enabled=" << media_query.enabled << '\n'
						  << std::flush;
	}
	record_detached("before-default-undo", detached_reset, detached_revision);
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+Z");
	command_done();
	record_detached("default-undo", detached_nudged, detached_revision + 1);
	Require(document.ActiveText() == detached_nudged && document.CommittedRevision() == detached_revision + 1 &&
				document.CanRedo() && shear_detached->GetGraphicsHost()->GetFocusedComposition() == display,
			"Actual detached Ctrl-Z did not undo exactly the preceding Shear Reset");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+Y");
	command_done();
	record_detached("default-redo", detached_reset, detached_revision + 2);
	Require(document.ActiveText() == detached_reset && document.CommittedRevision() == detached_revision + 2 &&
				Video().Snapshot().displayed_frame == keyboard_frame && Video().Snapshot().source_generation == keyboard_source,
			"Actual detached Ctrl-Y did not replay the same editor history transaction");
	auto const detached_map = hotkeys->GetHotkeyMap();
	auto custom_detached_map = detached_map;
	custom_detached_map.emplace("edit/undo", agi::hotkey::Combo("Visual Shear", "edit/undo", "Ctrl-F2"));
	custom_detached_map.emplace("edit/redo", agi::hotkey::Combo("Video", "edit/redo", "Ctrl-F2"));
	custom_detached_map.emplace("grid/tag/cycle_hiding", agi::hotkey::Combo("GacUI", "grid/tag/cycle_hiding", "Ctrl-F2"));
	custom_detached_map.emplace("grid/tag/cycle_hiding", agi::hotkey::Combo("Default", "grid/tag/cycle_hiding", "Ctrl-F3"));
	custom_detached_map.emplace("edit/undo", agi::hotkey::Combo("GacUI", "edit/undo", "Ctrl-F3"));
	custom_detached_map.emplace("edit/line/duplicate", agi::hotkey::Combo("Video", "edit/line/duplicate", "Ctrl-F4"));
	custom_detached_map.emplace("gacui/edit/block/left", agi::hotkey::Combo("Video", "gacui/edit/block/left", "Ctrl-F5"));
	custom_detached_map.emplace("edit/text/select/all", agi::hotkey::Combo("Video", "edit/text/select/all", "Ctrl-F6"));
	hotkeys->SetHotkeyMap(custom_detached_map);
	auto restore_detached_map = agi::make_scope_exit([&] { hotkeys->SetHotkeyMap(detached_map); });
	auto const detached_hide = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
	auto restore_detached_hide = agi::make_scope_exit([&] { OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(detached_hide); });
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+F2");
	command_done();
	record_detached("visual-precedence", detached_nudged, detached_revision + 3);
	Require(document.ActiveText() == detached_nudged && document.CommittedRevision() == detached_revision + 3 &&
				OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == detached_hide,
			"Detached Visual command did not outrank Video and GacUI mappings");
	HttpCommand("video/tool/drag");
	command_done();
	HttpInput(*shear_detached, L"!LeftClick:", display, Point(24, 24));
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+F2");
	command_done();
	record_detached("video-precedence", detached_reset, detached_revision + 4);
	Require(document.ActiveText() == detached_reset && document.CommittedRevision() == detached_revision + 4 &&
				OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == detached_hide,
			"Detached Video fallback failed to execute editor Redo ahead of GacUI");
	HttpCommand("video/tool/shear");
	command_done();
	HttpInput(*shear_detached, L"!LeftClick:", display, Point(24, 24));
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+F3");
	command_done();
	record_detached("default-editor-option", detached_reset, detached_revision + 4);
	Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == (detached_hide + 1) % 3 &&
				document.ActiveText() == detached_reset && document.CommittedRevision() == detached_revision + 4,
			"Detached Default editor option command failed or GacUI Undo overrode its mapping");
	record_detached("custom-context-precedence");
	Pass("SmallCommandsDetachedHistoryUsesActualOwnerAndCustomContextPrecedence");
	auto const pending_detached_revision = document.CommittedRevision();
	HttpInput(*shear_detached, L"!KeyPress:Right");
	Require(Video().DebugVisualInteractionPending() && document.CommittedRevision() == pending_detached_revision &&
				document.ActiveText() == detached_reset,
			"Detached history fixture did not retain its pending Nudge burst");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+Z");
	command_done();
	record_detached("pending-nudge-undo", detached_reset, pending_detached_revision + 2);
	Require(document.ActiveText() == detached_reset && document.CommittedRevision() == pending_detached_revision + 2 && document.CanRedo() &&
				!shear_detached->GetNativeWindow()->IsCapturing(),
			"Detached Undo did not finish then undo exactly one pending visual Nudge");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+Y");
	command_done();
	auto const detached_burst = R"({\alpha&HFF&\pos(16,16)\org(12,14)\fay0\fax0.25}shear command)";
	record_detached("pending-nudge-redo", detached_burst, pending_detached_revision + 3);
	Require(document.ActiveText() == detached_burst &&
				document.CommittedRevision() == pending_detached_revision + 3,
			"Detached Redo did not restore the finalized current Nudge");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+Z");
	command_done();
	Require(document.ActiveText() == detached_reset && document.CommittedRevision() == pending_detached_revision + 4 &&
				Video().Snapshot().displayed_frame == keyboard_frame && Video().Snapshot().source_generation == keyboard_source,
			"Detached history replay changed media identity or left stale visual state");
	record_detached("pending-nudge-history-complete");
	Pass("SmallCommandsDetachedUndoFinishesPendingNudgeOnce");
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Delete");
	Require(Editor().GetTextEditor()->GetText().Length() == 0 && document.ActiveText().empty(),
			"Detached editor guard setup did not clear the previous body before brace input");
	Draft();
	auto const detached_draft_state = State();
	std::ofstream detached_draft_operands("small-commands-detached-draft.tsv");
	detached_draft_operands << "stage\tstate_matches\tid\tstart\tend\trevision\tactive\tselected\ttext\tbody\tcaret_begin\tcaret_end\ttiming\tcan_undo\thas_draft\n";
	auto check_detached_draft = [&](std::string_view stage) {
		auto const current = State();
		auto const begin = Editor().GetTextEditor()->GetCaretBegin(), end = Editor().GetTextEditor()->GetCaretEnd();
		auto const timing = Editor().GetTimingRange();
		detached_draft_operands << stage << '\t' << (current == detached_draft_state) << '\t'
								<< current.id << '\t' << current.start << '\t' << current.end << '\t'
								<< current.revision << '\t' << current.active << '\t';
		for (auto row : current.selected) detached_draft_operands << row << ',';
		detached_draft_operands << '\t' << current.text << '\t' << FromGac(Editor().GetTextEditor()->GetText()) << '\t'
								<< begin.row << ',' << begin.column << '\t' << end.row << ',' << end.column << '\t';
		if (timing)
			detached_draft_operands << timing->first << ',' << timing->second;
		else
			detached_draft_operands << "none";
		detached_draft_operands << '\t' << document.CanUndo() << '\t' << Editor().HasDraft() << '\n'
								<< std::flush;
		Require(static_cast<bool>(detached_draft_operands), "Cannot retain detached draft guard operands");
		CheckDraft(detached_draft_state);
	};
	check_detached_draft("prepared");
	HttpInput(*shear_detached, L"!LeftClick:", display, Point(24, 24));
	command_done();
	Require(shear_detached->GetGraphicsHost()->GetFocusedComposition() == display,
			"Detached eligibility fixture did not retain actual display focus");
	check_detached_draft("focused-detached");
	auto const draft_rows = document.RowCount();
	auto const draft_hide = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
	for (auto const *key : {L"!KeyPress:Ctrl+F4", L"!KeyPress:Ctrl+F5", L"!KeyPress:Ctrl+F6"}) {
		HttpInput(*shear_detached, key);
		check_detached_draft(FromGac(key));
	}
	command_done();
	check_detached_draft("guard-commands-complete");
	Require(document.RowCount() == draft_rows && OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == draft_hide,
			"Detached grid/body/text-only command executed against the main window's stale focus");
	Require(shear_detached->GetShortcutKeyManager()->Execute({.code = VKEY::KEY_F3, .ctrl = true, .autoRepeatKeyDown = true}),
			"Detached repeated editor command was not consumed");
	check_detached_draft("repeated-editor-command");
	Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == draft_hide, "Repeated detached editor command executed its action");
	HttpInput(*shear_detached, L"!KeyPress:Ctrl+F3");
	command_done();
	check_detached_draft("eligible-editor-option");
	Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == (draft_hide + 1) % 3,
			"Eligible detached editor option command did not preserve the independent main timing draft");
	HttpInput(*shear_detached, L"!RightClick:", display, Point(24, 24));
	auto *detached_popup = Video().GetContextMenu();
	Require(detached_popup && detached_popup->GetOpening() &&
				detached_popup->GetNativeWindow()->GetParent() == shear_detached->GetNativeWindow(),
			"Detached popup guard fixture did not open under its actual native owner");
	HttpInput(*detached_popup, L"!KeyPress:Ctrl+F2");
	check_detached_draft("popup-blocked");
	HttpInput(*detached_popup, vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	DrainClose(*detached_popup);
	EditorLeaf("edit/line/paste/over");
	modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen() && Editor().CommandsBlocked(), "Detached editor guard modal did not acquire authority");
	Require(shear_detached->GetShortcutKeyManager()->Execute({.code = VKEY::KEY_Z, .ctrl = true}),
			"Detached key was not consumed while the main editor modal owned commands");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Ctrl+F2");
	check_detached_draft("modal-blocked");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	check_detached_draft("modal-closed");
	record_detached("focus-and-modal-guards");
	Pass("SmallCommandsDetachedEditorRoutesPreserveDraftFocusAndModalGuards");
	HttpCommand("gacui/edit/discard");
	hotkeys->SetHotkeyMap(detached_map);
	OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(detached_hide);
	smoke::CaptureWindow(*shear_detached, "small-commands-shear-detached.bmp");
	HttpCommand("video/detach");
	Pass("SmallCommandsShearToolbarKeysAndResetsRespectHistoryFocusAndHosts");
	auto const vector_baseline = LR"({\alpha&HFF&\pos(16,16)\iclip(3,m 16 16 l 160 16 b 200 16 220 64 160 96 m 200 20 l 240 20 240 80)}vector command)";
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Backspace");
	Require(document.ActiveText().empty(), "Vector command setup did not clear the prior body before brace input");
	HttpText(Editor().GetTextEditor(), vector_baseline);
	Require(!Editor().HasDraft() && document.ActiveText() == FromGac(vector_baseline),
			"Vector command fixture did not commit its exact scaled inverse multipart source");
	HttpCommand("video/tool/cross");
	command_done();
	focus_video();
	Require(hotkeys->ScanExact("Video", "J") == "video/tool/vector_clip", "The shipped J key does not select Vector Clip");
	Key(L"!KeyPress:J");
	verify(VideoVisualTool::VectorClip);
	auto vector_ready = [&](Progress const& progress = {}) {
		std::string_view operation = "layout";
		std::string_view previous_unmet;
		std::string last_observation;
		try {
			until([&] {
				auto& owner = Video().GetWindow();
				operation = "layout";
				CalculateOwnedHostLayout(owner);
				operation = "readiness-window-flush";
				FlushTasks(owner, deadline);
				operation = "global-timer";
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				operation = "readiness-check";
				auto const area = display->GetGlobalBounds();
				auto const surface = Video().DebugSurfaceSnapshot();
				auto *display_owner = display->GetRelatedControlHost();
				std::string_view unmet;
				if (display_owner != &owner)
					unmet = "display-owner";
				else if (area.Width() <= 0 || area.Height() <= 0)
					unmet = "positive-display-extent";
				else if (surface.logical_width != area.Width() || surface.logical_height != area.Height())
					unmet = "surface-extent";
				else if (!Video().IsCurrentFrameDrawn())
					unmet = "current-frame-drawn";
				else if (Video().DebugVisualInteractionPending())
					unmet = "interaction-settled";
				else if (surface.drawn_revision != surface.upload_revision || !surface.drawn_visual_tool_snapshot)
					unmet = "drawn-tool-snapshot";
				else if (!Video().CanSetVisualVectorClipMode(aegisub::visual_vector_clip::Mode::Drag))
					unmet = "vector-mode-authority";
				if (progress && (last_observation.empty() || previous_unmet != unmet)) {
					auto const& video = Video().Snapshot();
					std::ostringstream details;
					details << "first_unmet=" << (unmet.empty() ? "none" : unmet)
							<< " host=" << &owner << " display_host=" << display_owner
							<< " display_size=" << area.Width() << ',' << area.Height()
							<< " surface_size=" << surface.logical_width << ',' << surface.logical_height
							<< " source=" << video.source_generation << " requested_frame=" << video.requested_frame
							<< " displayed_frame=" << video.displayed_frame << " uploaded_frame=" << surface.frame_number
							<< " drawn_frame=" << surface.drawn_frame_number << " frame_pending=" << video.frame_pending
							<< " upload_revision=" << surface.upload_revision << " drawn_revision=" << surface.drawn_revision
							<< " drawn_snapshot=" << surface.drawn_visual_tool_snapshot.get() << " present_count=" << surface.present_count
							<< " visible=" << surface.visible << " failed=" << surface.failed
							<< " interaction_pending=" << Video().DebugVisualInteractionPending()
							<< " editor_blocked=" << Editor().CommandsBlocked() << " editor_visual_input=" << Editor().CanVisualEditInput();
					last_observation = details.str();
					previous_unmet = unmet;
					progress("readiness", last_observation);
				}
				operation = "between-readiness-checks";
				return unmet.empty();
			});
		}
		catch (...) {
			if (progress) progress(operation, last_observation);
			throw;
		}
	};
	vector_ready();
	Require(Video().GetVisualVectorClipMode() == aegisub::visual_vector_clip::Mode::Drag &&
				std::string_view(Video().VisualToolKeyboardContext()) == "Visual Vector Clip" && !display->GetAssociatedCursor(),
			"Vector tool did not select Drag, its own key context and ordinary cursor");
	auto const vector_state = State();
	auto const vector_revision = document.CommittedRevision();
	std::array<char const *, 9> const vector_suffixes{
		"drag", "line", "bicubic", "convert", "insert", "remove", "freehand", "freehand_smooth", "move"};
	std::array<int, 9> const vector_order{0, 1, 8, 2, 3, 4, 5, 6, 7};
	auto vector_keys = hotkeys->GetHotkeyMap();
	for (std::size_t i = 0; i < vector_suffixes.size(); ++i) {
		auto const name = std::string("video/tool/vector_clip/") + vector_suffixes[i];
		vector_keys.emplace(name, agi::hotkey::Combo("Visual Vector Clip", name, "Ctrl-" + std::to_string(i + 1)));
	}
	hotkeys->SetHotkeyMap(vector_keys);
	std::ofstream vector_commands("small-commands-vector-commands.tsv");
	vector_commands << "expected\tindex\texists\tenabled\tchecked\tselected\tpending\tcan_set\tblocked\tdrawn\tupload\n";
	auto verify_vector_mode = [&](int expected) {
		Require(Video().GetVisualVectorClipMode() == static_cast<aegisub::visual_vector_clip::Mode>(expected),
				"Vector submode did not reach its requested controller identity");
		for (std::size_t i = 0; i < vector_suffixes.size(); ++i) {
			auto const name = std::string("video/tool/vector_clip/") + vector_suffixes[i];
			auto const query = Commands().QueryCommand(name);
			auto const surface = Video().DebugSurfaceSnapshot();
			vector_commands << expected << '\t' << i << '\t' << query.exists << '\t' << query.enabled << '\t' << query.checked << '\t'
							<< (panel.visual_vector_modes[i] && panel.visual_vector_modes[i]->GetSelected()) << '\t'
							<< Video().DebugVisualInteractionPending() << '\t'
							<< Video().CanSetVisualVectorClipMode(static_cast<aegisub::visual_vector_clip::Mode>(i)) << '\t'
							<< Editor().CommandsBlocked() << '\t' << surface.drawn_revision << '\t' << surface.upload_revision << '\n' << std::flush;
			Require(static_cast<bool>(vector_commands), "Cannot retain actual Vector command and button states");
			Require(query.exists && query.enabled && query.checked == std::cmp_equal(i, expected) &&
						panel.visual_vector_modes[i] && panel.visual_vector_modes[i]->GetSelected() == query.checked,
					"Vector submode command and actual button radio states disagree");
		}
		Require(State() == vector_state && document.CommittedRevision() == vector_revision &&
					document.ActiveText() == FromGac(vector_baseline) && !Editor().HasDraft(),
				"Selection-only Vector submode changes rewrote source bytes, selection, history or editor draft");
	};
	auto vector_target = [&](std::size_t index) { return rail_item(&VideoPanelView::visual_vector_modes, index); };
	auto verify_vector_layout = [&](GuiWindow& owner) {
		CalculateOwnedHostLayout(owner);
		Require(panel.visual_vector_toolbar && panel.visual_vector_toolbar->GetVisible(),
				"Vector subtoolbar is absent from its actual host");
		std::optional<vl::vint> last_bottom;
		vl::vint column_left = -1;
		for (auto index : vector_order) {
			auto *button = panel.visual_vector_modes[index];
			Require(button && button->GetVisible() && button->GetEnabled(), "A Vector subtool is hidden or disabled");
			auto *composition = button->GetBoundsComposition();
			Require(composition->GetRelatedControlHost() == &owner, "Vector subtool belongs to a stale native host");
			auto const area = composition->GetGlobalBounds();
			Require(area.Width() > 0 && area.Height() > 0 && (!last_bottom || area.y1 >= *last_bottom) &&
						(column_left < 0 || area.x1 == column_left),
					"Vector subtools do not retain the migrated vertical ordering and grouping");
			last_bottom = area.y2;
			column_left = area.x1;
		}
		// Order is measured at one scroll position. Reachability is measured one button at a time.
		for (auto index : vector_order)
			require_reachable(owner, vector_target(index), deadline);
	};
	verify_vector_layout(*window);
	for (auto index : vector_order) {
		HelpClick(*window, vector_target(index), deadline, &rail);
		vector_ready();
		verify_vector_mode(index);
	}
	HelpClick(*window, vector_target(0), deadline, &rail);
	vector_ready();
	verify_vector_mode(0);
	focus_video();
	for (int index = 0; index < 9; ++index) {
		auto const key = L"!KeyPress:Ctrl+" + std::to_wstring(index + 1);
		HttpInput(*window, vl::WString(key.c_str()));
		vector_ready();
		verify_vector_mode(index);
	}
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+1");
	vector_ready();
	verify_vector_mode(8);
	EditorLeaf("edit/line/paste/over");
	modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen(), "Vector command modal fixture did not open");
	for (auto suffix : vector_suffixes) {
		auto const name = std::string("video/tool/vector_clip/") + suffix;
		Require(!Commands().QueryCommand(name).enabled && Commands().Execute(name),
				"Vector submode command escaped modal ownership");
	}
	Require(Video().GetVisualVectorClipMode() == aegisub::visual_vector_clip::Mode::Move &&
				document.ActiveText() == FromGac(vector_baseline) && document.CommittedRevision() == vector_revision,
			"Blocked modal Vector commands changed submode or source");
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	{
		std::ofstream trace("small-commands-vector-detach.tsv");
		trace << "elapsed_us\tremaining_us\tpid\ttid\thttp_sequence\tstage\tdetails\n";
		auto const began = Clock::now();
		Progress progress = [&](std::string_view stage, std::string_view details) {
			auto const now = Clock::now();
			trace << std::chrono::duration_cast<std::chrono::microseconds>(now - began).count() << '\t'
				  << std::chrono::duration_cast<std::chrono::microseconds>(deadline - now).count() << '\t'
				  << GetCurrentProcessId() << '\t' << GetCurrentThreadId() << '\t' << http_sequence << '\t'
				  << stage << '\t' << details << '\n' << std::flush;
		};
		auto hwnd = [](GuiControlHost *host) -> HWND {
			auto *native = host ? host->GetNativeWindow() : nullptr;
			return native ? windows::GetWindowsForm(native)->GetWindowHandle() : nullptr;
		};
		agi::signal::Connection detach_started = OPT_SUB("Video/Detached/Enabled", [&](agi::OptionValue const& option) {
			progress("detach-option-set", option.GetBool() ? "1" : "0");
		});
		bool drew = false;
		Video().SetSurfaceDeliveryObserver([&](CompositedVideoDeliveryEvent const& event) {
			if (drew || event.stage != CompositedVideoDeliveryStage::Drawn || !workspace->IsVideoDetached()) return;
			drew = true;
			std::ostringstream details;
			details << " hwnd=" << hwnd(&Video().GetWindow()) << " frame=" << event.frame_number
					<< " upload_revision=" << event.upload_revision << " drawn_revision=" << event.drawn_revision;
			progress("first-detached-draw", details.str());
		});
		auto clear_observer = agi::make_scope_exit([&] { Video().SetSurfaceDeliveryObserver({}); });
		progress("before-detach", {});
		HttpCommand("video/detach", progress);
		auto *detached = workspace->GetDetachedVideoWindow();
		std::ostringstream host_details;
		host_details << "expected_hwnd=" << hwnd(detached) << " video_hwnd=" << hwnd(&Video().GetWindow())
					 << " display_hwnd=" << hwnd(display->GetRelatedControlHost()) << " main_hwnd=" << hwnd(window.get());
		progress("detached-host", host_details.str());
		Require(detached && detached->GetOpening(), "Vector toolbar did not acquire a detached owner");
		vector_ready(progress);
		Require(static_cast<bool>(trace), "Could not retain Vector Clip detach readiness evidence");
	}
	auto *vector_detached = workspace->GetDetachedVideoWindow();
	verify_vector_layout(*vector_detached);
	HelpClick(*vector_detached, vector_target(0), deadline, &rail);
	vector_ready();
	verify_vector_mode(0);
	HttpInput(*vector_detached, L"!LeftClick:", display, Point(24, 24));
	vector_ready();
	Require(vector_detached->GetGraphicsHost()->GetFocusedComposition() == display &&
				std::string_view(Video().VisualToolKeyboardContext()) == "Visual Vector Clip",
			"Detached Vector keys do not use their actual focused display");
	HttpInput(*vector_detached, L"!KeyPress:Ctrl+5");
	vector_ready();
	verify_vector_mode(4);
	HelpClick(*vector_detached, vector_target(3), deadline, &rail);
	vector_ready();
	verify_vector_mode(3);
	smoke::CaptureWindow(*vector_detached, "small-commands-vector-detached.bmp");
	HttpCommand("video/detach");
	vector_ready();
	verify_vector_layout(*window);
	verify_vector_mode(3);
	smoke::CaptureWindow(*window, "small-commands-vector-toolbar.bmp");
	record_command("vector-toolbar-submodes-and-detached");
	Pass("SmallCommandsVectorToolbarSubmodesKeysAndHostsPreserveSource");
	auto const measure_fit = OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool();
	auto const measure_best = OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool();
	auto const measure_fax = OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool();
	auto const measure_decimals = OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt();
	auto const measure_tolerance = OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble();
	auto const measure_small = OPT_GET("Tool/Visual/Nudge/Perspective Step")->GetDouble();
	auto const measure_large = OPT_GET("Tool/Visual/Nudge/Perspective Step Large")->GetDouble();
	auto restore_measure = agi::make_scope_exit([&] {
		OPT_SET("Tool/Visual/Perspective/Fit Text")->SetBool(measure_fit);
		OPT_SET("Tool/Visual/Perspective/Best Fit")->SetBool(measure_best);
		OPT_SET("Tool/Visual/Perspective/Fax Frz Only")->SetBool(measure_fax);
		OPT_SET("Tool/Visual/Perspective/Decimal Places")->SetInt(measure_decimals);
		OPT_SET("Tool/Visual/Perspective/Shape Tolerance")->SetDouble(measure_tolerance);
		OPT_SET("Tool/Visual/Nudge/Perspective Step")->SetDouble(measure_small);
		OPT_SET("Tool/Visual/Nudge/Perspective Step Large")->SetDouble(measure_large);
	});
	OPT_SET("Tool/Visual/Perspective/Fit Text")->SetBool(true);
	OPT_SET("Tool/Visual/Perspective/Best Fit")->SetBool(false);
	OPT_SET("Tool/Visual/Perspective/Fax Frz Only")->SetBool(false);
	OPT_SET("Tool/Visual/Perspective/Decimal Places")->SetInt(4);
	OPT_SET("Tool/Visual/Perspective/Shape Tolerance")->SetDouble(0.1);
	OPT_SET("Tool/Visual/Nudge/Perspective Step")->SetDouble(1.25);
	OPT_SET("Tool/Visual/Nudge/Perspective Step Large")->SetDouble(3.5);
	auto const measure_baseline = LR"({\alpha&HFF&\an7\pos(8,12)\bord0\shad0\fscx100\fscy100\frx0\fry0\frz0\fax0\fay0\p1}m 0 0 l 20 0 20 8 0 8)";
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+A");
	Key(L"!KeyPress:Backspace");
	HttpText(Editor().GetTextEditor(), measure_baseline);
	Require(document.ActiveText() == FromGac(measure_baseline) && !Editor().HasDraft(),
			"Measure workspace fixture did not commit its independent drawing source");
	HttpCommand("video/tool/cross");
	command_done();
	focus_video();
	Require(hotkeys->ScanExact("Video", "K") == "video/tool/measure" &&
				hotkeys->ScanExact("Visual Measure", "Right") == "video/tool/nudge/right" &&
				hotkeys->ScanExact("Visual Measure", "Alt-Up") == "video/tool/nudge/up/large" &&
				hotkeys->ScanExact("Visual Measure", "Enter") == "video/tool/measure/perspective/apply",
			"Shipped Measure keys lost their main-tool, nudge or explicit Apply command identities");
	Key(L"!KeyPress:K");
	verify(VideoVisualTool::Measure);
	auto measure_ready = [&] {
		until([&] {
			auto& owner = Video().GetWindow();
			CalculateOwnedHostLayout(owner);
			FlushTasks(owner, deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			auto const area = display->GetGlobalBounds();
			auto const surface = Video().DebugSurfaceSnapshot();
			return display->GetRelatedControlHost() == &owner && area.Width() > 0 && area.Height() > 0 &&
				   surface.logical_width == area.Width() && surface.logical_height == area.Height() &&
				   Video().IsCurrentFrameDrawn() && !Video().DebugVisualInteractionPending() &&
				   surface.drawn_frame_number == Video().Snapshot().displayed_frame &&
				   surface.drawn_revision == surface.upload_revision && surface.drawn_visual_tool_snapshot &&
				   Video().CanSetMeasureMode(Video().GetMeasureMode());
		});
	};
	measure_ready();
	auto const measure_state = State();
	auto const measure_revision = document.CommittedRevision();
	auto const measure_frame = Video().Snapshot().displayed_frame;
	auto const measure_source = Video().Snapshot().source_generation;
	auto const measure_modified = document.IsModified();
	auto const measure_undo = document.CanUndo(), measure_redo = document.CanRedo();
	std::ofstream measure_commands("small-commands-measure-commands.tsv");
	measure_commands << "stage\tmode\tguide_generation\tguides\ttarget\tapply\tfit\tbest\tfax\trevision\tcommitted_revision\tframe\tsource\tcaptured\ttext\tcontext\tvideo_focus\tpending\tdiagnostic\n";
	auto record_measure = [&](char const *stage) {
		auto const snapshot = Video().MeasureSnapshot();
		measure_commands << stage << '\t' << static_cast<int>(snapshot.mode) << '\t' << snapshot.guides.generation << '\t'
						 << snapshot.guides.guides.size() << '\t' << snapshot.target_quad.has_value() << '\t' << snapshot.apply_enabled << '\t'
						 << snapshot.fit_text << '\t' << snapshot.best_fit << '\t' << snapshot.fax_frz_only << '\t'
						 << document.Revision() << '\t' << document.CommittedRevision() << '\t' << Video().Snapshot().displayed_frame << '\t'
						 << Video().Snapshot().source_generation << '\t' << Video().GetWindow().GetNativeWindow()->IsCapturing() << '\t'
						 << document.ActiveText() << '\t' << Commands().KeyboardContext() << '\t'
						 << (Video().GetWindow().GetGraphicsHost()->GetFocusedComposition() == display) << '\t'
						 << Video().DebugVisualInteractionPending() << '\t' << snapshot.diagnostic << '\n'
						 << std::flush;
		Require(static_cast<bool>(measure_commands), "Cannot retain Measure command state and subtitle evidence");
	};
	auto require_measure_source = [&] {
		Require(State() == measure_state && document.CommittedRevision() == measure_revision && !Editor().HasDraft() &&
					document.IsModified() == measure_modified && document.CanUndo() == measure_undo && document.CanRedo() == measure_redo &&
					Video().Snapshot().displayed_frame == measure_frame && Video().Snapshot().source_generation == measure_source,
				"Guide or target-only Measure action changed subtitle history, selection, draft or media identity");
	};
	auto measure_mode_target = [&](std::size_t index) { return rail_item(&VideoPanelView::visual_measure_modes, index); };
	auto measure_action_target = [&](std::size_t index) { return rail_item(&VideoPanelView::visual_measure_actions, index); };
	auto click_measure_rail = [&](ResolveControl const& target) {
		HelpClick(*window, target, deadline, &rail);
		measure_ready();
		require_measure_source();
	};
	auto verify_measure_layout = [&](GuiWindow& owner, MeasureMode expected) {
		CalculateOwnedHostLayout(owner);
		Require(Video().GetMeasureMode() == expected && panel.visual_measure_toolbar && panel.visual_measure_toolbar->GetVisible(),
				"Measure subtoolbar is absent or has the wrong mode");
		std::optional<vl::vint> last_bottom;
		vl::vint column_left = -1;
		auto inspect = [&](GuiControl *control) {
			Require(control && control->GetVisible(), "A required Measure subtool is hidden");
			auto *composition = control->GetBoundsComposition();
			auto const area = composition->GetGlobalBounds();
			Require(composition->GetRelatedControlHost() == &owner && area.Width() > 0 && area.Height() > 0 &&
						(!last_bottom || area.y1 >= *last_bottom) && (column_left < 0 || area.x1 == column_left),
					"Measure subtools lost their actual owner, vertical order or column");
			last_bottom = area.y2;
			column_left = area.x1;
		};
		for (std::size_t i = 0; i < panel.visual_measure_modes.size(); ++i) {
			auto *button = panel.visual_measure_modes[i];
			inspect(button);
			auto const query = Commands().QueryCommand(i == 0 ? "video/tool/measure/segment" : "video/tool/measure/perspective");
			Require(button->GetEnabled() && query.exists && query.enabled &&
						query.checked == (i == static_cast<std::size_t>(expected)) && button->GetSelected() == query.checked,
					"Measure command radio and actual mode button disagree");
		}
		for (std::size_t i = 0; i < panel.visual_measure_actions.size(); ++i) {
			auto *button = panel.visual_measure_actions[i];
			bool const visible = (i == 0) == (expected == MeasureMode::Segment);
			Require(button && button->GetVisible() == visible, "Measure mode did not hide the other action group");
			if (visible) {
				inspect(button);
				auto const action = static_cast<MeasureAction>(i);
				Require(button->GetEnabled() == Video().CanMeasureAction(action) &&
							button->GetSelected() == Video().MeasureActionChecked(action),
						"Measure action button readiness or checked value disagrees with its owner");
			}
		}
		for (std::size_t i = 0; i < panel.visual_measure_modes.size(); ++i)
			require_reachable(owner, measure_mode_target(i), deadline);
		for (std::size_t i = 0; i < panel.visual_measure_actions.size(); ++i)
			if (panel.visual_measure_actions[i]->GetVisible())
				require_reachable(owner, measure_action_target(i), deadline);
	};
	verify_measure_layout(*window, MeasureMode::Segment);
	Require(std::string_view(Video().VisualToolKeyboardContext()) == "Video" && Video().GuideSnapshot().guides.empty(),
			"Initial Measure Segment mode retained a Perspective context or stale guides");
	auto const guide_surface = Video().DebugSurfaceSnapshot();
	auto guide_point = [&](double x, double y) {
		return Point(static_cast<vl::vint>((guide_surface.viewport.x + guide_surface.viewport.width * x) * guide_surface.logical_width / guide_surface.width),
					 static_cast<vl::vint>((guide_surface.height - guide_surface.viewport.y - guide_surface.viewport.height * (1 - y)) * guide_surface.logical_height / guide_surface.height));
	};
	auto const guide_first = guide_point(0.25, 0.25), guide_second = guide_point(0.75, 0.75);
	HttpInput(*window, L"!MouseMove:", display, guide_first);
	measure_ready();
	HttpInput(*window, L"!LeftDown:", display, guide_first);
	Require(window->GetNativeWindow()->IsCapturing() && Video().MeasureSnapshot().interacting,
			"Actual Segment press did not acquire its native gesture owner");
	HttpInput(*window, L"!MouseMove:", display, guide_second);
	HttpInput(*window, L"!LeftUp:", display, guide_second);
	measure_ready();
	auto const held_guides = Video().GuideSnapshot();
	Require(held_guides.guides.size() == 1 && held_guides.selected_id == held_guides.guides.front().id &&
				!window->GetNativeWindow()->IsCapturing(),
			"Segment release did not create exactly one selected session guide");
	require_measure_source();
	HelpClick(*window, tool_target(VideoVisualTool::Cross), deadline, &rail);
	command_done();
	verify(VideoVisualTool::Cross);
	require_measure_source();
	Require(Video().GuideSnapshot().guides == held_guides.guides && Video().GuideSnapshot().generation == held_guides.generation,
			"Main-tool switch discarded or mutated the persistent guide");
	click_measure_rail(tool_target(VideoVisualTool::Measure));
	verify(VideoVisualTool::Measure);
	click_measure_rail(measure_action_target(0));
	Require(Video().GuideSnapshot().guides.empty() && !Video().GuideSnapshot().selected_id &&
				Video().GuideSnapshot().generation == held_guides.generation + 1,
			"Actual Clear Guides button did not clear precisely the session collection");
	HttpInput(*window, L"!MouseMove:", display, guide_first);
	measure_ready();
	HttpInput(*window, L"!LeftDown:", display, guide_first);
	HttpInput(*window, L"!LeftUp:", display, guide_second);
	measure_ready();
	auto const delete_guides = Video().GuideSnapshot();
	Require(delete_guides.guides.size() == 1 && window->GetGraphicsHost()->GetFocusedComposition() == display &&
				Video().CanMeasureAction(MeasureAction::DeleteGuide),
			"Native Delete fixture did not create an owned selected guide from final release position");
	Key(L"!KeyPress:Delete");
	measure_ready();
	Require(Video().GuideSnapshot().guides.empty() && !Video().GuideSnapshot().selected_id &&
				Video().GuideSnapshot().generation == delete_guides.generation + 1 &&
				!Video().CanMeasureAction(MeasureAction::DeleteGuide),
			"Actual Delete key did not retire the selected guide before subtitle command fallback");
	require_measure_source();
	record_measure("segment-cleared");
	Pass("SmallCommandsMeasureSegmentToolbarPreservesSessionAndSubtitleOwners");
	click_measure_rail(measure_mode_target(1));
	verify_measure_layout(*window, MeasureMode::PerspectiveQuad);
	Require(!Video().MeasureSnapshot().target_quad && Video().CanMeasureAction(MeasureAction::UseCurrent) &&
				!Video().CanMeasureAction(MeasureAction::Apply),
			"Perspective mode initialized an implicit target or enabled Apply before target editing");
	auto require_quad = [&](perspective::Quad const& expected) {
		auto const snapshot = Video().MeasureSnapshot();
		Require(snapshot.target_quad.has_value(), "Perspective command lost its target quad");
		for (std::size_t i = 0; i < expected.size(); ++i) {
			measure_commands << "target-corner\t" << i << '\t' << (*snapshot.target_quad)[i].x << '\t' << (*snapshot.target_quad)[i].y
							 << "\texpected\t" << expected[i].x << '\t' << expected[i].y << '\n'
							 << std::flush;
			Require((*snapshot.target_quad)[i].x == expected[i].x && (*snapshot.target_quad)[i].y == expected[i].y,
					"Perspective target differs from its independent exact drawing-coordinate expectation");
		}
	};
	perspective::Quad const current_quad{{{.x = 8, .y = 12}, {.x = 28, .y = 12}, {.x = 28, .y = 20}, {.x = 8, .y = 20}}};
	click_measure_rail(measure_action_target(1));
	require_quad(current_quad);
	Require(!Video().CanMeasureAction(MeasureAction::UseCurrent) && !Video().CanMeasureAction(MeasureAction::Apply),
			"Unmodified current quad permits repeated initialization or Apply");
	click_measure_rail(measure_action_target(2));
	Require(!OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool() && !panel.visual_measure_actions[2]->GetSelected(),
			"Actual Fit Text button failed to update its persistent option and check state");
	click_measure_rail(measure_action_target(4));
	Require(OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool() && panel.visual_measure_actions[4]->GetSelected(),
			"Actual Fax plus Frz button did not switch its saved option and check state on");
	click_measure_rail(measure_action_target(3));
	Require(OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool() && OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool() &&
				panel.visual_measure_actions[3]->GetSelected() && panel.visual_measure_actions[4]->GetSelected() &&
				!panel.visual_measure_actions[4]->GetEnabled() && !Video().CanMeasureAction(MeasureAction::FaxFrzOnly),
			"Best Fit did not disable Fax plus Frz while retaining its independently saved checked value");
	click_measure_rail(measure_action_target(3));
	Require(!OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool() && panel.visual_measure_actions[4]->GetEnabled() &&
				panel.visual_measure_actions[4]->GetSelected(),
			"Leaving Best Fit lost the retained Fax plus Frz preference");
	click_measure_rail(measure_action_target(4));
	Require(!OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool() && !panel.visual_measure_actions[4]->GetSelected(),
			"Actual Fax plus Frz button did not switch its saved option and check state off");
	click_measure_rail(measure_action_target(2));
	Require(OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool() && panel.visual_measure_actions[2]->GetSelected(),
			"Actual Fit Text button did not restore its saved option and check state");
	require_quad(current_quad);
	click_measure_rail(measure_action_target(6));
	Require(!Video().MeasureSnapshot().target_quad && Video().CanMeasureAction(MeasureAction::UseCurrent) &&
				!Video().CanMeasureAction(MeasureAction::ClearTarget) && !Video().CanMeasureAction(MeasureAction::Apply),
			"Clear Target did not retire just the target and restore explicit Use Current readiness");
	click_measure_rail(measure_action_target(1));
	require_quad(current_quad);
	record_measure("perspective-actions");
	Pass("SmallCommandsMeasurePerspectiveActionsPreserveTargetAndOptions");
	auto measure_keys = hotkeys->GetHotkeyMap();
	for (auto const *context : {"Video", "Visual Measure"}) {
		measure_keys.emplace("video/tool/measure/segment", agi::hotkey::Combo(context, "video/tool/measure/segment", "Ctrl-1"));
		measure_keys.emplace("video/tool/measure/perspective", agi::hotkey::Combo(context, "video/tool/measure/perspective", "Ctrl-2"));
	}
	hotkeys->SetHotkeyMap(measure_keys);
	HttpInput(*window, L"!LeftClick:", Editor().GetTextEditor()->GetBoundsComposition());
	Key(L"!KeyPress:Ctrl+1");
	Key(L"!KeyPress:Right");
	Key(L"!KeyPress:Alt+Up");
	measure_ready();
	verify_measure_layout(*window, MeasureMode::PerspectiveQuad);
	require_quad(current_quad);
	require_measure_source();
	EditorLeaf("edit/line/paste/over");
	modal = Editor().GetPasteOverDialog();
	Require(modal && modal->IsOpen(), "Measure command modal fixture did not open its real owner");
	for (auto const *name : {"video/tool/measure", "video/tool/measure/segment", "video/tool/measure/perspective",
							 "video/tool/measure/perspective/apply", "video/tool/measure/guide/delete", "video/tool/nudge/right"})
		Require(Commands().QueryCommand(name).exists && !Commands().QueryCommand(name).enabled && Commands().Execute(name),
				"Measure command escaped modal editor authority");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Ctrl+1");
	HttpInput(*modal->GetWindow(), L"!KeyPress:Right");
	require_quad(current_quad);
	require_measure_source();
	HelpClick(*modal->GetWindow(), modal->GetButton(PasteOverAction::Cancel), deadline);
	DrainClose(*modal->GetWindow());
	queue.Flush();
	focus_video();
	Key(L"!KeyPress:Ctrl+1");
	measure_ready();
	verify_measure_layout(*window, MeasureMode::Segment);
	Require(Commands().KeyboardContext() == "Video", "Actual Segment key failed to restore Video keyboard context");
	Key(L"!KeyPress:Ctrl+2");
	measure_ready();
	verify_measure_layout(*window, MeasureMode::PerspectiveQuad);
	Require(Commands().KeyboardContext() == "Visual Measure" && !Video().MeasureSnapshot().target_quad,
			"Actual Perspective key failed to select its context or retained a retired submode target");
	click_measure_rail(measure_action_target(1));
	require_quad(current_quad);
	focus_video();
	measure_ready();
	Key(L"!KeyPress:Right");
	measure_ready();
	Key(L"!KeyPress:Alt+Up");
	measure_ready();
	perspective::Quad const nudged_quad{{{.x = 9.25, .y = 8.5}, {.x = 29.25, .y = 8.5}, {.x = 29.25, .y = 16.5}, {.x = 9.25, .y = 16.5}}};
	require_quad(nudged_quad);
	require_measure_source();
	Require(!Video().MeasureSnapshot().best_fit && Video().Snapshot().width == 64 && Video().Snapshot().height == 32 &&
				OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt() == 4 &&
				OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble() == 0.1,
			"Reduced-policy Apply fixture lost its one-to-one output mapping or explicit serialization budgets");
	Require(Video().CanMeasureAction(MeasureAction::Apply), "Valid keyboard-translated target did not enable explicit Apply");
	record_measure("target-only-keys");
	Key(L"!KeyPress:Enter");
	measure_ready();
	auto const measure_applied = document.ActiveText();
	record_measure("after-enter");
	measure_commands << "apply-operands"
					 << "\tchanged=" << (measure_applied != FromGac(measure_baseline))
					 << "\tposition=" << (measure_applied.find(R"(\pos(9.3,8.5))") != std::string::npos)
					 << "\tbody=" << measure_applied.ends_with("}m 0 0 l 20 0 20 8 0 8")
					 << "\trevision=" << document.CommittedRevision() << "\texpected_revision=" << measure_revision + 1
					 << "\tselection=" << (document.SelectedRows() == measure_state.selected)
					 << "\tactive=" << document.ActiveRow() << "\texpected_active=" << measure_state.active
					 << "\tid=" << document.ActiveLine()->Id << "\texpected_id=" << measure_state.id
					 << "\tstart=" << document.ActiveLine()->Start.GetMillisecond() << "\texpected_start=" << measure_state.start
					 << "\tend=" << document.ActiveLine()->End.GetMillisecond() << "\texpected_end=" << measure_state.end
					 << "\tapply_enabled=" << Video().CanMeasureAction(MeasureAction::Apply)
					 << "\tframe=" << Video().Snapshot().displayed_frame << "\texpected_frame=" << measure_frame
					 << "\tsource=" << Video().Snapshot().source_generation << "\texpected_source=" << measure_source << '\n';
	for (auto const& error : errors)
		measure_commands << "reported-error\t" << error << '\n';
	measure_commands << std::flush;
	Require(static_cast<bool>(measure_commands), "Cannot retain all Apply assertion operands and reported command errors");
	Require(measure_applied != FromGac(measure_baseline) && measure_applied.find(R"(\pos(9.3,8.5))") != std::string::npos &&
				measure_applied.ends_with("}m 0 0 l 20 0 20 8 0 8") && document.CommittedRevision() == measure_revision + 1 &&
				document.SelectedRows() == measure_state.selected && document.ActiveRow() == measure_state.active &&
				document.ActiveLine()->Id == measure_state.id && document.ActiveLine()->Start.GetMillisecond() == measure_state.start &&
				document.ActiveLine()->End.GetMillisecond() == measure_state.end && !Video().CanMeasureAction(MeasureAction::Apply) &&
				Video().Snapshot().displayed_frame == measure_frame && Video().Snapshot().source_generation == measure_source,
			"Actual Enter did not Apply the target once while preserving body, row identity and media");
	perspective::Quad const written_quad{{{.x = 9.3, .y = 8.5}, {.x = 29.3, .y = 8.5}, {.x = 29.3, .y = 16.5}, {.x = 9.3, .y = 16.5}}};
	require_quad(written_quad);
	auto const written_snapshot = Video().MeasureSnapshot();
	Require(written_snapshot.current_quad.has_value(), "Applied reduced-policy source lost its actual current quad");
	for (std::size_t i = 0; i < written_quad.size(); ++i)
		Require((*written_snapshot.current_quad)[i].x == written_quad[i].x && (*written_snapshot.current_quad)[i].y == written_quad[i].y,
				"Apply rebound to the requested target rather than the actual quantized written quad");
	Key(L"!KeyPress:Enter");
	measure_ready();
	Require(document.ActiveText() == measure_applied && document.CommittedRevision() == measure_revision + 1,
			"Repeated Apply added a second subtitle transaction");
	Key(L"!KeyPress:Ctrl+Z");
	measure_ready();
	Require(document.ActiveText() == FromGac(measure_baseline) && document.CommittedRevision() == measure_revision + 2 && document.CanRedo(),
			"One native Undo did not restore the exact pre-Apply source");
	Key(L"!KeyPress:Ctrl+Y");
	measure_ready();
	Require(document.ActiveText() == measure_applied && document.CommittedRevision() == measure_revision + 3,
			"Native Redo did not replay exactly the one explicit Apply");
	record_measure("apply-undo-redo");
	Pass("SmallCommandsMeasureKeysRespectFocusModalAndExplicitApplyHistory");
	auto require_applied_history = [&] {
		Require(document.ActiveText() == measure_applied && document.CommittedRevision() == measure_revision + 3 &&
					Video().Snapshot().displayed_frame == measure_frame && !Video().GetWindow().GetNativeWindow()->IsCapturing(),
				"Detached Measure input changed subtitle history, sought video or leaked native capture");
	};
	HttpCommand("video/detach");
	auto *measure_detached = workspace->GetDetachedVideoWindow();
	Require(measure_detached && measure_detached->GetOpening(), "Measure toolbar did not acquire a detached native owner");
	measure_ready();
	verify_measure_layout(*measure_detached, MeasureMode::PerspectiveQuad);
	HelpClick(*measure_detached, measure_mode_target(0), deadline, &rail);
	measure_ready();
	require_applied_history();
	verify_measure_layout(*measure_detached, MeasureMode::Segment);
	HttpInput(*measure_detached, L"!LeftClick:", display, Point(24, 24));
	measure_ready();
	Require(measure_detached->GetGraphicsHost()->GetFocusedComposition() == display &&
				std::string_view(Video().VisualToolKeyboardContext()) == "Video",
			"Detached Segment did not own actual display focus");
	HttpInput(*measure_detached, L"!KeyPress:Ctrl+2");
	measure_ready();
	verify_measure_layout(*measure_detached, MeasureMode::PerspectiveQuad);
	HelpClick(*measure_detached, measure_action_target(1), deadline, &rail);
	measure_ready();
	require_quad(written_quad);
	require_applied_history();
	HttpInput(*measure_detached, L"!LeftClick:", display, Point(24, 24));
	measure_ready();
	Require(measure_detached->GetGraphicsHost()->GetFocusedComposition() == display &&
				std::string_view(Video().VisualToolKeyboardContext()) == "Visual Measure",
			"Detached Perspective lost its actual native focused display or keyboard context");
	HttpInput(*measure_detached, L"!KeyPress:Left");
	measure_ready();
	perspective::Quad const detached_quad{{{.x = 8.05, .y = 8.5}, {.x = 28.05, .y = 8.5}, {.x = 28.05, .y = 16.5}, {.x = 8.05, .y = 16.5}}};
	require_quad(detached_quad);
	require_applied_history();
	smoke::CaptureWindow(*measure_detached, "small-commands-measure-detached.bmp");
	HttpCommand("video/detach");
	measure_ready();
	verify_measure_layout(*window, MeasureMode::PerspectiveQuad);
	require_quad(detached_quad);
	smoke::CaptureWindow(*window, "small-commands-measure-toolbar.bmp");
	record_measure("detached-target-returned");
	Pass("SmallCommandsMeasureVerticalToolbarAndCustomKeysFollowNativeHosts");
	auto const composition_deadline = std::min(deadline, Clock::now() + std::chrono::seconds(10));
	auto const composition_state = State();
	auto const composition_revision = document.CommittedRevision();
	auto const composition_frame = Video().Snapshot().displayed_frame;
	auto const composition_source = Video().Snapshot().source_generation;
	auto const composition_text = Editor().GetTextEditor()->GetText();
	auto const composition_caret_begin = Editor().GetTextEditor()->GetCaretBegin();
	auto const composition_caret_end = Editor().GetTextEditor()->GetCaretEnd();
	auto const composition_draft = Editor().HasDraft();
	std::ofstream composition_evidence("small-commands-workspace-composition.tsv");
	auto composition_ready = [&](std::string_view stage, bool overlay_expected = true) {
		std::string previous_operands;
		until([&] {
			Require(Clock::now() < composition_deadline, "Workspace visual composition exceeded its fixed ten-second budget");
			auto& owner = Video().GetWindow();
			CalculateOwnedHostLayout(owner);
			smoke::FlushOwnedWindowTasks(owner, smoke::RequireIsolatedKeyDesktop, composition_deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			auto const area = display->GetGlobalBounds();
			auto const surface = Video().DebugSurfaceSnapshot();
			bool const owns_display = display->GetRelatedControlHost() == &owner;
			bool const current_frame = Video().IsCurrentFrameDrawn();
			bool const pending_interaction = Video().DebugVisualInteractionPending();
			auto const mode = Video().GetVisualTool();
			auto const guides = Video().GuideSnapshot().guides.size();
			auto const *dialog = Video().GetMotionTrackDialog();
			std::ostringstream operands;
			operands << stage << "\tdetached=" << workspace->IsVideoDetached() << "\towner=" << owns_display
					 << "\tallocation=" << area.Width() << ',' << area.Height()
					 << "\tsurface=" << surface.logical_width << ',' << surface.logical_height
					 << "\tcurrent_frame=" << current_frame << "\tdrawn_frame=" << surface.drawn_frame_number
					 << "\texpected_frame=" << composition_frame << "\tdrawn=" << surface.drawn_revision << "\tupload=" << surface.upload_revision
					 << "\toverlay=" << static_cast<bool>(surface.drawn_visual_tool_snapshot) << "\texpected_overlay=" << overlay_expected
					 << "\tmode=" << static_cast<int>(mode) << "\tguides=" << guides << "\tpending=" << pending_interaction
					 << "\tdialog_open=" << (dialog && dialog->IsOpen());
			auto const current_operands = operands.str();
			if (current_operands != previous_operands) {
				composition_evidence << "ready\t" << current_operands << '\n'
									 << std::flush;
				Require(static_cast<bool>(composition_evidence), "Cannot retain workspace readiness operands");
				previous_operands = current_operands;
			}
			bool const overlay_matches = static_cast<bool>(surface.drawn_visual_tool_snapshot) == overlay_expected &&
										 (overlay_expected || (mode == VideoVisualTool::Cross && guides == 0));
			return owns_display && surface.logical_width == area.Width() &&
				   surface.logical_height == area.Height() && current_frame &&
				   surface.drawn_revision == surface.upload_revision && surface.drawn_frame_number == composition_frame &&
				   overlay_matches && !pending_interaction;
		});
	};
	auto composition_unchanged = [&] {
		Require(State() == composition_state && document.CommittedRevision() == composition_revision &&
					Video().Snapshot().source_generation == composition_source && Video().Snapshot().displayed_frame == composition_frame &&
					Editor().HasDraft() == composition_draft && Editor().GetTextEditor()->GetText() == composition_text &&
					Editor().GetTextEditor()->GetCaretBegin() == composition_caret_begin && Editor().GetTextEditor()->GetCaretEnd() == composition_caret_end,
				"Workspace tool composition changed subtitle, history, media or independent editor input state");
	};
	ResolveControl const motion_target = [layout] { return layout->GetVideoPanelView().motion_track; };
	ResolveControl const linking_target = [layout] { return layout->GetVideoPanelView().geometry_linking; };
	auto verify_composition_rail = [&](GuiWindow& owner, bool overlay_expected = true) {
		composition_ready("rail", overlay_expected);
		std::array<ResolveControl, 3> const targets{tool_target(VideoVisualTool::Measure), motion_target, linking_target};
		std::optional<vl::vint> bottom;
		vl::vint column = -1;
		for (std::size_t i = 0; i < targets.size(); ++i) {
			auto *control = targets[i]();
			Require(control && control->GetVisible() && control->GetEnabled(), "Workspace Motion or Geometry toolbar item is unavailable");
			auto *bounds = control->GetBoundsComposition();
			auto const area = bounds->GetGlobalBounds();
			Require(bounds->GetRelatedControlHost() == &owner && area.Width() > 0 && area.Height() > 0 &&
						(!bottom || area.y1 >= *bottom) && (column < 0 || area.x1 == column),
					"Workspace Measure, Motion and Geometry tools lost their actual vertical order or owner");
			if (i == 2)
				Require(area.y1 > *bottom, "Geometry Linking lost its separate toolbar group");
			bottom = area.y2;
			column = area.x1;
			composition_evidence << "rail\t" << workspace->IsVideoDetached() << '\t' << i << '\t'
								 << area.x1 << '\t' << area.y1 << '\t' << area.x2 << '\t' << area.y2 << '\n'
								 << std::flush;
		}
		for (auto const& target : targets)
			require_reachable(owner, target, composition_deadline);
		Require(static_cast<bool>(composition_evidence), "Cannot retain actual workspace composition toolbar geometry");
	};
	verify_composition_rail(*window);
	Require(!Video().GeometryLinkingEnabled() && !panel.geometry_linking->GetSelected() &&
				Commands().QueryCommand("video/tool/geometry_linking").exists && !Commands().QueryCommand("video/tool/geometry_linking").checked,
			"Geometry Linking did not begin with its independent unchecked workspace state");
	HelpClick(*window, linking_target, composition_deadline, &rail);
	composition_ready("geometry-on");
	Require(Video().GeometryLinkingEnabled() && panel.geometry_linking->GetSelected() &&
				Commands().QueryCommand("video/tool/geometry_linking").checked && Video().GetVisualTool() == VideoVisualTool::Measure,
			"Actual Geometry Linking toolbar click did not update command and checked state without replacing the visual tool");
	composition_unchanged();
	HelpClick(*window, tool_target(VideoVisualTool::Scale), composition_deadline, &rail);
	composition_ready("scale-selected");
	Require(Video().GetVisualTool() == VideoVisualTool::Scale && Video().GeometryLinkingEnabled() &&
				panel.geometry_linking->GetSelected() && panel.visual_normalize[0]->GetVisible() && panel.visual_normalize[1]->GetVisible(),
			"Switching to Scale discarded Geometry Linking or its actual Scale subtoolbar");
	auto const normalize_x = panel.visual_normalize[0]->GetBoundsComposition()->GetGlobalBounds();
	auto const normalize_y = panel.visual_normalize[1]->GetBoundsComposition()->GetGlobalBounds();
	Require(normalize_x.Width() > 0 && normalize_x.Height() > 0 && normalize_y.Width() > 0 && normalize_y.Height() > 0 &&
				normalize_x.x1 == normalize_y.x1 && (normalize_x.y2 <= normalize_y.y1 || normalize_y.y2 <= normalize_x.y1),
			"Scale subtools lost their migrated nonoverlapping vertical arrangement");
	composition_unchanged();
	smoke::CaptureWindow(*window, "small-commands-geometry-workspace.bmp");
	Pass("SmallCommandsGeometryToolbarKeepsVerticalOrderAndIndependentState");
	HelpClick(*window, motion_target, composition_deadline, &rail);
	composition_ready("motion-docked-open");
	auto *motion = Video().GetMotionTrackDialog();
	Require(motion && motion->IsOpen() && !motion->IsModal() && motion->GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow() &&
				window->GetEnabled() && Video().GetVisualTool() == VideoVisualTool::MotionTrack && panel.motion_track->GetSelected(),
			"Actual docked Motion toolbar did not open its modeless dialog under the current owner");
	composition_unchanged();
	for (auto const& [name, value] : {std::pair{"roiX", L"8"}, {"roiY", L"8"}, {"roiW", L"24"}, {"roiH", L"16"}})
		HttpText(motion->GetControl(name), value);
	composition_ready("motion-roi-ready");
	auto const roi = motion->OverlayRoi();
	auto const motion_surface = Video().DebugSurfaceSnapshot();
	Require(roi.x == 8 && roi.y == 8 && roi.w == 24 && roi.h == 16 && motion->GetControl("analyze")->GetEnabled() &&
				!motion->GetControl("apply")->GetEnabled() && !motion->IsBusy() && !Video().Snapshot().motion_track_pending &&
				motion_surface.drawn_frame_version == Video().Snapshot().accepted_frame_version,
			"Workspace Motion ROI was not ready on the same actually drawn frame or created an unintended job/result");
	composition_evidence << "motion-docked\t" << roi.x << '\t' << roi.y << '\t' << roi.w << '\t' << roi.h << '\t'
						 << Video().Snapshot().displayed_frame << '\t' << Video().Snapshot().source_generation << '\n'
						 << std::flush;
	HelpClick(*motion->GetWindow(), dynamic_cast<GuiButton *>(motion->GetControl("close")), composition_deadline);
	DrainClose(*motion->GetWindow());
	composition_ready("motion-docked-closed", false);
	Require(!motion->IsOpen() && !motion->GetWindow()->GetOpening() && Video().GetVisualTool() == VideoVisualTool::Cross,
			"Actual Motion Close did not retire its window and overlay mode");
	auto const composition_hotkeys = hotkeys->GetHotkeyMap();
	auto motion_hotkeys = composition_hotkeys;
	motion_hotkeys.emplace("video/tool/motion_track", agi::hotkey::Combo("Video", "video/tool/motion_track", "Ctrl-F8"));
	hotkeys->SetHotkeyMap(motion_hotkeys);
	auto restore_composition_hotkeys = agi::make_scope_exit([&] { hotkeys->SetHotkeyMap(composition_hotkeys); });
	HttpCommand("video/detach");
	auto *composition_detached = workspace->GetDetachedVideoWindow();
	Require(composition_detached && composition_detached->GetOpening(), "Workspace Motion composition did not obtain its detached owner");
	verify_composition_rail(*composition_detached, false);
	HttpInput(*composition_detached, L"!LeftClick:", display, Point(24, 24));
	composition_ready("detached-cross-focused");
	Require(composition_detached->GetGraphicsHost()->GetFocusedComposition() == display, "Detached Motion shortcut lacks actual display focus");
	HttpInput(*composition_detached, L"!KeyPress:Ctrl+F8");
	composition_ready("motion-detached-open");
	Require(motion->IsOpen() && !motion->IsModal() && motion->GetWindow()->GetNativeWindow()->GetParent() == composition_detached->GetNativeWindow() &&
				Video().GetVisualTool() == VideoVisualTool::MotionTrack && panel.motion_track->GetSelected() && Video().GeometryLinkingEnabled(),
			"Detached custom Motion command did not open under its actual owner with independent linking state");
	HttpCommand("video/detach");
	composition_ready("motion-reattached");
	Require(motion->IsOpen() && motion->GetWindow()->GetNativeWindow()->GetParent() == window->GetNativeWindow() &&
				Video().GetVisualTool() == VideoVisualTool::MotionTrack && !workspace->IsVideoDetached(),
			"Rebinding an open Motion workspace lost its selected mode or retained the retired native owner");
	verify_composition_rail(*window);
	HelpClick(*motion->GetWindow(), dynamic_cast<GuiButton *>(motion->GetControl("close")), composition_deadline);
	DrainClose(*motion->GetWindow());
	composition_ready("motion-reattached-closed", false);
	Require(!motion->IsOpen() && !motion->IsBusy() && !motion->GetWindow()->GetOpening() &&
				!Video().Snapshot().motion_track_pending && !window->GetNativeWindow()->IsCapturing(),
			"Workspace Motion composition retained a native window, job or capture after close");
	HelpClick(*window, linking_target, composition_deadline, &rail);
	composition_ready("geometry-off", false);
	Require(!Video().GeometryLinkingEnabled() && !panel.geometry_linking->GetSelected() &&
				!Commands().QueryCommand("video/tool/geometry_linking").checked,
			"Workspace Geometry Linking toolbar did not return to its independent unchecked state");
	composition_unchanged();
	composition_evidence << "motion-closed\t" << document.CommittedRevision() << '\t' << Video().Snapshot().displayed_frame
						 << '\t' << Video().Snapshot().source_generation << '\n'
						 << std::flush;
	Require(static_cast<bool>(composition_evidence) && Clock::now() < composition_deadline,
			"Workspace composition evidence or operations exceeded the original bounded budget");
	Pass("SmallCommandsMotionToolbarAndShortcutFollowModelessWorkspaceHosts");
	smoke::CaptureWindow(*window, "small-commands-visual.bmp");
	Require(Clock::now() < deadline, "Visual artifact exceeded the original total deadline");
	Pass("SmallCommandsVisualHotkeysPreserveDraftsAndFinalizePreviewOnce");
}

void MediaSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create media-command smoke report");
	Require(static_cast<bool>(timing), "Cannot create media-command timing receipt");
	timing << "elapsed_us\tphase\thttp_sequence\tevent\tui_work_us\n";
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
	options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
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
	std::ofstream("editor-menu.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 64\nPlayResY: 32\nYCbCr Matrix: None\n[Events]\n"
									 << "Dialogue: 2,0:00:00.24,0:00:00.28,Default,Actor A,11,12,13,late,{\\alpha&HFF&}Alpha café\n"
									 << "Comment: 4,0:00:00.08,0:00:00.12,Default,Actor B,21,22,23,early,{\\alpha&HFF&}字幕 日本語\n"
									 << "Dialogue: 6,0:00:00.16,0:00:00.20,Default,Actor C,31,32,33,middle,{\\alpha&HFF&}مرحبا\n";
	std::ofstream("media-commands.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 64\nPlayResY: 32\nYCbCr Matrix: None\n"
										<< "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
										<< "Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
										<< "Style: Review,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
										<< "[Events]\nDialogue: 0,0:00:00.08,0:00:00.24,Default,,0,0,0,,\n";
	std::ofstream navigation_fixture("video-navigation.ass");
	navigation_fixture << "[Script Info]\nScriptType: v4.00+\nPlayResX: 64\nPlayResY: 32\nYCbCr Matrix: None\n[Events]\n"
					   << "Dialogue: 1,0:00:00.05,0:00:00.18,Default,First,0,0,0,,{\\alpha&HFF&}first\n"
					   << "Comment: 2,0:00:00.21,0:00:00.32,Default,Hidden,0,0,0,,{\\alpha&HFF&}source neighbor\n"
					   << "Dialogue: 3,0:00:00.02,0:00:00.10,Default,Earlier,0,0,0,,{\\alpha&HFF&}out of time order\n"
					   << "Dialogue: 4,0:00:00.13,0:00:00.25,Default,Last,0,0,0,,{\\alpha&HFF&}last\n";
	navigation_fixture.close();
	Require(static_cast<bool>(navigation_fixture), "Could not write navigation subtitle fixture");
	std::ofstream navigation_hotkeys("video-navigation-default-hotkeys.json");
	navigation_hotkeys << EditorHotkeyDefaults();
	navigation_hotkeys.close();
	Require(static_cast<bool>(navigation_hotkeys), "Could not write the real shared navigation hotkey defaults");
	std::ofstream navigation_trace("video-navigation.tsv");
	navigation_trace << "scenario\tstage\tcommand\texists\tenabled\texpected_frame\trequested_frame\tdisplayed_frame\tdrawn_frame\tsource_generation\tframe_revision\tupload_revision\tdrawn_revision\tactive_source_row\tactive_id\tactive_start_ms\tactive_end_ms\trevision\tcommitted_revision\tplayback_phase\taudio_playback_id\taudio_starts\tnative_chord\tcontext\n";
	navigation_trace.close();
	Require(static_cast<bool>(navigation_trace), "Could not initialize navigation evidence");
	std::ofstream navigation_playback("video-navigation-playback.tsv");
	navigation_playback << "audio_start_index\texpected_start_sample\texpected_end_sample\tactual_start_sample\tactual_end_sample\tplayback_id\tsource_generation\tdrawn_frame\tdrawn_revision\tplayback_phase\tactive_source_row\n";
	navigation_playback.close();
	Require(static_cast<bool>(navigation_playback), "Could not initialize navigation playback evidence");
	std::ofstream navigation_guards("video-navigation-guards.tsv");
	navigation_guards << "stage\trequested_frame\tsource_generation\trevision\tdecode_calls\taudio_starts\tresult\n";
	navigation_guards.close();
	Require(static_cast<bool>(navigation_guards), "Could not initialize navigation guard evidence");
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			if (std::getenv("AEGISUB_GACUI_SMALL_COMMANDS")) {
				auto const deadline = Clock::now() + std::chrono::seconds(90);
				small_deadline = deadline;
				auto const *port_text = std::getenv("AEGISUB_GACUI_SMALL_COMMANDS_PORT");
				Require(port_text, "Small commands requires an explicitly prechecked HTTP port");
				auto const port = std::stoi(port_text);
				Require(port >= 1024 && port <= 65535 && smoke::AutomationFixturePlugin::instance &&
							GetCurrentController()->AutomationService() == &smoke::AutomationFixturePlugin::instance->automation,
						"Small commands has no owned AutomationService or valid HTTP port");
				http_route = L"/Automation/AegisubSmallCommands-" + vl::itow(GetCurrentProcessId());
				windows::StartWindowsHttpAutomationService(http_route.Sub(1, http_route.Length() - 1), port);
				http_started = true;
				http = std::make_unique<vl::inter_process::windows_http::HttpClientApi>(L"localhost", port);
				phase = "small commands toolbar";
				ToolbarCommand(deadline);
				phase = "small commands aspect aliases";
				AspectAliases(deadline);
				phase = "small commands visual tools";
				VisualToolCommands(deadline);
				StopHttp(deadline, driver);
				Require(Clock::now() < deadline, "Small command stages exceeded the original total deadline");
			}
			else {
				phase = "context/remapping";
				ContextAndRemapping();
				phase = "native focus/text";
				FocusAndText();
				phase = "seek focus toggle";
				VideoSeekFocus();
				phase = "displayed frame keyframe time hint";
				VideoTimeKeyframes();
				phase = "audio ranges/video steps";
				RangesAndSteps();
				phase = "keyframe navigation";
				KeyframeNavigation();
				phase = "subtitle boundary navigation";
				BoundaryNavigation();
				phase = "navigation playback ranges";
				NavigationPlayback();
				phase = "navigation draft and source guards";
				NavigationGuards();
				phase = "VIDEO04 shared autoscroll option and native selection";
				VideoAutoscrollCommand();
				phase = "VIDEO04 real subtitle provider cycle";
				VideoSubtitleProviderCycle();
				phase = "VIDEO04 option command authority guards";
				VideoOptionCommandGuards();
				phase = "default dialogue keys";
				DefaultDialogueKeys();
				phase = "native menus/live state";
				NativeMenus();
				phase = "UI09 native Help links and authority";
				HelpCommands();
				phase = "UI09 Help without document";
				HelpWithoutDocument();
				phase = "custom Video zoom input";
				CustomZoomInput();
				phase = "secondary subtitle source commands and cancellation";
				SecondarySubtitleCommandRouting();
				phase = "XML media menu leaves";
				XmlMediaMenus();
				phase = "Video docked scroll and detached fit";
				VideoSizingModes();
				phase = "detached title location and preference lifecycle";
				DetachedLifecyclePersistence();
				phase = "owned Video context menu snapshots and local clipboard";
				VideoContextMenu();
				phase = "shared Video context commands native shortcuts and guards";
				VideoContextShortcuts();
				phase = "XML editor menu leaves";
				EditorMenus();
				phase = "current-video subtitle intake";
				CurrentVideoSubtitles();
				phase = "owner popup keyboard";
				PopupKeyboard();
				phase = "modal/opening guards";
				Guards();
				phase = "owner lifetime";
				Lifetime();
			}
			Require(errors.empty(), "Media smoke reported an error: " + (errors.empty() ? std::string{} : errors.front()));
			completed = true;
		}
		catch (...) {
			failure = phase + ": " + Describe(std::current_exception());
			RecordTiming("scenario-failed");
			timing.flush();
			std::ofstream("small-commands-primary.txt") << failure;
			if (http_started) {
				try {
					StopHttp(Clock::now() + std::chrono::seconds(5), driver);
				}
				catch (...) {
					std::ofstream("small-commands-cleanup.txt", std::ios::app) << Describe(std::current_exception());
				}
			}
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
	RecordTiming("scenario-complete");
	timing.close();
	Require(static_cast<bool>(timing), "Could not retain media-command timing evidence");
	if (std::getenv("AEGISUB_GACUI_SMALL_COMMANDS"))
		Require(Clock::now() < small_deadline, "Small commands final result exceeded its original total deadline");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		CountedClipboardService clipboard;
		bool const native_suite = !std::getenv("AEGISUB_GACUI_SMALL_COMMANDS");
		if (native_suite) GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { if (native_suite) GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == (native_suite ? &clipboard : &smoke::AutomationFixturePlugin::instance->clipboard), "Mandatory in-process clipboard substitution was not installed");
		MediaSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("media-commands-result.txt", std::ios::app) << "STATUS failed\n"
																  << Describe(std::current_exception()) << '\n';
	}
}
