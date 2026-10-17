#include "gacui_owned_io.h"
#include "gacui_video_property_prompt.h"
#include "gacui_media_seek_audio.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "audio_provider_factory.h"
#include "include/aegisub/audio_player.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "skia/audio/skia_audio_presenter.h"
#include "ui/gacui/audio_skia_view.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui_timer.h"
#include "video_provider_manager.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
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
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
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
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected workflow multiple-file chooser"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected workflow save chooser"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected workflow directory chooser"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Media workflow unexpectedly asked to discard edits"); }
};
class Clipboard final : public RowClipboard {
	public:
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Workflow unexpectedly read clipboard"); }
	void Write(aegisub::subtitle_clipboard::Data const&) override { throw std::runtime_error("Workflow unexpectedly wrote clipboard"); }
};
class MainQueue {
	struct Job {
		std::thread::id thread;
		agi::dispatch::Thunk task;
	};
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<Job> jobs;
	agi::dispatch::Thunk retained;
	std::thread::id owner = std::this_thread::get_id();
	std::thread::id held;

	public:
	std::function<void()> after;
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](agi::dispatch::Thunk task) {
            {
                std::scoped_lock lock(mutex);
                if (held != std::thread::id{} && std::this_thread::get_id() == held) {
                    retained = std::move(task); held = {};
                }
                else jobs.push_back({.thread = std::this_thread::get_id(), .task = std::move(task)});
            }
            changed.notify_all(); },
				.is_main_thread = [this] { return std::this_thread::get_id() == owner; },
				.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<Job> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(jobs);
		}
		for (auto& job : ready) {
			job.task();
			if (after)
				after();
		}
		return ready.size();
	}
	void Hold(std::thread::id thread) {
		std::scoped_lock lock(mutex);
		held = thread;
	}
	void WaitHeld() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return static_cast<bool>(retained); }),
				"The identified real decoder did not queue its frame publication");
	}

	bool DrainHeld() {
		agi::dispatch::Thunk task;
		{
			std::scoped_lock lock(mutex);
			task = std::exchange(retained, {});
		}
		if (!task)
			return false;
		task();
		if (after)
			after();
		return true;
	}
	template <class Predicate>
	void Until(Predicate done) {
		auto deadline = Clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				auto available = [&] { return std::ranges::find_if(jobs, [&](auto const& job) { return job.thread != held; }); };
				Require(changed.wait_until(lock, deadline, [&] { return available() != jobs.end(); }), "Complex-media transition timed out");
				auto found = available();
				task = std::move(found->task);
				jobs.erase(found);
			}
			task();
			if (after)
				after();
			Require(Clock::now() < deadline, "Complex-media callbacks exceeded the total wait deadline");
		}
	}
};
struct Fixture {
	std::string name;
	int frames = 0;
	int64_t samples = 0, delay = 0;
	int tolerance = 0;
	std::vector<int> pts;
	std::vector<std::pair<int64_t, std::vector<int16_t>>> ranges;
};
std::vector<Fixture> LoadReferences() {
	std::ifstream input("reference.txt");
	std::string token;
	int version = 0;
	Require(static_cast<bool>(input >> token >> version) && token == "MEDIA_SEEK" && version == 1, "Invalid complex-media reference header");
	std::vector<Fixture> result;
	while (input >> token) {
		Require(token == "FILE", "Expected a fixture reference");
		Fixture fixture;
		Require(static_cast<bool>(input >> fixture.name >> fixture.frames >> fixture.samples >> fixture.delay >> fixture.tolerance), "Incomplete fixture metadata");
		Require(fixture.frames > 48 && fixture.frames <= 256 && fixture.samples > 0 && fixture.tolerance == 2, "Fixture bounds or fixed PCM tolerance changed");
		Require(static_cast<bool>(input >> token) && token == "PTS", "Missing fixture timestamps");
		for (int i = 0; i < fixture.frames; ++i) {
			int value;
			Require(static_cast<bool>(input >> value), "Missing frame timestamp");
			fixture.pts.push_back(value);
		}
		while (input >> token && token == "AUDIO") {
			int64_t first;
			int count;
			Require(static_cast<bool>(input >> first >> count) && first >= 0 && first % 48 == 0 && count == 960, "Invalid fixed 20 ms PCM reference range");
			std::vector<int16_t> samples;
			for (int i = 0; i < count; ++i) {
				int value;
				Require(static_cast<bool>(input >> value) && value >= -32768 && value <= 32767, "Missing PCM reference sample");
				samples.push_back(static_cast<int16_t>(value));
			}
			fixture.ranges.emplace_back(first, std::move(samples));
		}
		Require(token == "END" && fixture.ranges.size() == 8, "Incomplete reference blocks");
		result.push_back(std::move(fixture));
	}
	Require(result.size() == 2 && result[0].name == "cfr-aac.mp4" && result[1].name == "vfr-opus.mkv", "Unexpected complex-media fixture set");
	return result;
}
struct DecodeControl {
	std::mutex mutex;
	std::string path;
	int frame = -1;
	std::shared_ptr<Gate> gate;
	std::thread::id worker;
	std::shared_ptr<Gate> Arm(std::string value, int index) {
		std::scoped_lock lock(mutex);
		path = std::move(value);
		frame = index;
		return gate = std::make_shared<Gate>();
	}
	void Decoded(std::string const& value, int index) {
		std::shared_ptr<Gate> wait;
		{
			std::scoped_lock lock(mutex);
			worker = std::this_thread::get_id();
			if (value == path && index == frame)
				wait = std::exchange(gate, {});
		}
		if (wait)
			wait->Enter();
	}
	std::thread::id Worker() {
		std::scoped_lock lock(mutex);
		return worker;
	}
};
class RealVideo final : public VideoProvider {
	std::unique_ptr<VideoProvider> source;
	std::shared_ptr<DecodeControl> control;
	std::string path;

	public:
	RealVideo(std::unique_ptr<VideoProvider> source, std::shared_ptr<DecodeControl> control, std::string path)
		: source(std::move(source)), control(std::move(control)), path(std::move(path)) {}
	void GetFrame(int n, VideoFrame& frame) override {
		source->GetFrame(n, frame);
		control->Decoded(path, n);
	}
	bool GetNativeFrame(int n, SourceFrame& frame, std::shared_ptr<void>& owner) override {
		bool result = source->GetNativeFrame(n, frame, owner);
		if (result)
			control->Decoded(path, n);
		return result;
	}
	void SetColorSpace(std::string const& value) override { source->SetColorSpace(value); }
	[[nodiscard]] int GetFrameCount() const override { return source->GetFrameCount(); }
	[[nodiscard]] int GetWidth() const override { return source->GetWidth(); }
	[[nodiscard]] int GetHeight() const override { return source->GetHeight(); }
	[[nodiscard]] double GetDAR() const override { return source->GetDAR(); }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return source->GetFPS(); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return source->GetKeyFrames(); }
	[[nodiscard]] std::string GetColorSpace() const override { return source->GetColorSpace(); }
	[[nodiscard]] std::string GetRealColorSpace() const override { return source->GetRealColorSpace(); }
	[[nodiscard]] SourceFrameColorMetadata GetRealColorMetadata() const override { return source->GetRealColorMetadata(); }
	[[nodiscard]] SourceFrameColorMetadata GetColorMetadata() const override { return source->GetColorMetadata(); }
	[[nodiscard]] SourceFrameGeometry GetFrameGeometry() const override { return source->GetFrameGeometry(); }
	[[nodiscard]] SourceFrameNativeFormatIdentity GetNativeFormatIdentity() const override { return source->GetNativeFormatIdentity(); }
	[[nodiscard]] std::string GetNativeFormatDescription() const override { return source->GetNativeFormatDescription(); }
	[[nodiscard]] std::vector<SourceFrameOutputMode> GetAvailableSourceModes() const override { return source->GetAvailableSourceModes(); }
	bool SetOutputMode(SourceFrameOutputMode mode) override { return source->SetOutputMode(mode); }
	[[nodiscard]] std::string GetWarning() const override { return source->GetWarning(); }
	[[nodiscard]] std::string GetDecoderName() const override { return source->GetDecoderName(); }
	[[nodiscard]] bool WantsCaching() const override { return source->WantsCaching(); }
	[[nodiscard]] bool HasFrameCache() const override { return source->HasFrameCache(); }
	[[nodiscard]] VideoProviderMemoryStats GetMemoryStats() const override { return source->GetMemoryStats(); }
	[[nodiscard]] bool ShouldSetVideoProperties() const override { return source->ShouldSetVideoProperties(); }
	[[nodiscard]] bool HasAudio() const override { return source->HasAudio(); }
	[[nodiscard]] std::optional<scenechange::KeyframeRequest> PrepareSceneChangeKeyframes() const override { return source->PrepareSceneChangeKeyframes(); }
	void GenerateSceneChangeKeyframes(scenechange::KeyframeRequest const& request, agi::fs::path const& output, agi::ProgressSink *progress) override {
		source->GenerateSceneChangeKeyframes(request, output, progress);
	}
};
struct PcmRead {
	int64_t first, count;
	std::vector<int16_t> samples;
};
struct PcmControl {
	std::mutex mutex;
	std::vector<PcmRead> reads;
	std::atomic<int64_t> position = 0;
	std::atomic<bool> playing = false, wrong_thread = false;
	std::thread::id ui = std::this_thread::get_id();
	std::vector<PcmRead> Reads() {
		std::scoped_lock lock(mutex);
		return reads;
	}
};
class PcmSink final : public AudioPlayer {
	std::shared_ptr<PcmControl> control;
	std::thread::id owner = std::this_thread::get_id();
	int64_t end = 0;
	void Check() {
		if (owner == control->ui || std::this_thread::get_id() != owner)
			control->wrong_thread = true;
	}

	public:
	PcmSink(agi::AudioProvider *source, std::shared_ptr<PcmControl> control) : AudioPlayer(source), control(std::move(control)) { Check(); }
	void Play(int64_t, int64_t) override { throw std::runtime_error("Complex media bypassed cancellable output"); }
	void PlayWithCancellation(int64_t first, int64_t count, std::stop_token const& stop) override {
		Check();
		if (stop.stop_requested())
			return;
		Require(count > 0 && count <= 200000, "Unexpected silent audition size");
		PcmRead read{.first = first, .count = count, .samples = std::vector<int16_t>(static_cast<std::size_t>(count), -32768)};
		provider->GetInt16MonoAudioChecked(read.samples.data(), first, count);
		if (stop.stop_requested())
			return;
		{
			std::scoped_lock lock(control->mutex);
			control->reads.push_back(std::move(read));
		}
		control->position = first;
		end = first + count;
		control->playing = true;
	}
	void Stop() override {
		Check();
		control->playing = false;
	}
	bool IsPlaying() override {
		Check();
		return control->playing;
	}
	int64_t GetCurrentPosition() override {
		Check();
		return control->position;
	}
	int64_t GetEndPosition() override {
		Check();
		return end;
	}
	void SetEndPosition(int64_t value) override {
		Check();
		end = value;
	}
	void SetVolume(double) override { Check(); }
};
class SeekSmoke {
	std::ofstream report{"media-seek-result.txt"}, diagnostic{"media-seek-diagnostic.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::vector<Fixture> fixtures = LoadReferences();
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<PcmControl> pcm = std::make_shared<PcmControl>();
	std::shared_ptr<DecodeControl> decode = std::make_shared<DecodeControl>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::unique_ptr<smoke::OwnedKeyIo> io;
	std::vector<std::string> errors;
	Clock::time_point now = Clock::now();
	std::string phase, failure;
	std::string original_text;
	bool completed = false;
	auto& Video() { return workspace->Video(); }
	auto& Audio() { return workspace->Audio(); }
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
		Require(button->GetEnabled() && button->GetVisible(), "Complex-media button unavailable");
		auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
		Mouse(button->GetBoundsComposition(), L"!LeftClick:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
	}
	void SelectProvider(bool audio, std::string const& name);
	void BeginOpen(bool audio, Fixture const& fixture) {
		dialogs->path = fixture.name;
		Click(audio ? Audio().GetButton(AudioAction::Open) : Video().GetButton(VideoAction::Open));
	}
	void Open(bool audio, Fixture const& fixture, std::string const& preferred);
	void WaitFrame(int frame, uint64_t after);
	void Draw(Fixture const& fixture, int frame);
	void Seek(Fixture const& fixture, int frame);
	void LongGop();
	void Vfr();
	void LossyAudio();
	void Rapid();
	void BuildHost();

	public:
	~SeekSmoke() {
		queue.after = {};
		queue.Hold({});
		loader.CancelAndWait();
		io.reset();
		workspace.reset();
		queue.DrainHeld();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};
void SeekSmoke::SelectProvider(bool audio, std::string const& name) {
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
void SeekSmoke::BuildHost() {
	document.Load("seek.ass");
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, [this](auto const& request, agi::BackgroundRunner *runner, agi::NotificationSink& notifications, auto choices) {
            auto found = std::ranges::find(fixtures, request.path.string(), &Fixture::name);
            Require(found != fixtures.end(), "Unexpected lossy audio source");
            auto ranges = found->ranges;
            std::swap(ranges[0], ranges[5]); std::swap(ranges[2], ranges[7]);
            auto error = smoke::ValidateUncachedRanges(request.path, request.preferred_provider.value_or(""),
                runner, choices, SampleRate, found->samples, ranges, 0.01);
            diagnostic << "uncached " << found->name << " provider=" << request.preferred_provider.value_or("")
                       << " worst_normalized_rms=" << error << '\n' << std::flush;
            return request.preferred_provider && !request.preferred_provider->empty()
                ? GetAudioProvider(request.path, *request.preferred_provider, *config::path, runner, notifications, std::move(choices))
                : GetAudioProvider(request.path, *config::path, runner, notifications, std::move(choices)); }, [control = pcm](agi::AudioProvider *source) { return std::make_unique<PcmSink>(source, control); }, [control = decode](auto const& request, agi::BackgroundRunner *runner, auto choices) {
            auto source = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix,
                request.preferred_provider.value_or(""), runner, std::move(choices));
            return std::make_unique<RealVideo>(std::move(source), control, request.path.string()); }, [this] { return now; }, std::make_shared<ManualTimers>(), std::make_shared<Clipboard>());
	workspace->SetAutomaticSceneChangeEnabled(false);
	workspace->SetDisplayMode(true, true);
	io = std::make_unique<smoke::OwnedKeyIo>(*window);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	original_text = document.ActiveText();
	auto const live_text = original_text + "{live complex-media edit}";
	workspace->Editor().GetTextEditor()->SetText(vl::atow(live_text.c_str()));
	Require(document.ActiveText() == live_text && document.CanUndo() && document.IsModified() && !workspace->Editor().HasDraft(),
			"Live edit preservation precondition missing");
	Require(workspace->Editor().SetTimingDraft(120, 2920) && workspace->Editor().HasDraft(),
			"Pending timing preservation precondition missing");
}
void SeekSmoke::Open(bool audio, Fixture const& fixture, std::string const& preferred) {
	SelectProvider(audio, preferred);
	BeginOpen(audio, fixture);
	queue.Until([&] { return audio ? !Audio().Snapshot().opening : !Video().Snapshot().opening; });
	auto const& result = audio ? Audio().Snapshot().last_open : Video().Snapshot().last_open;
	diagnostic << "open " << fixture.name << " audio=" << audio << " provider=" << result.selected_provider
			   << " error=" << result.error << '\n'
			   << std::flush;
	Require(result.opened && result.selected_provider == preferred && result.provider_report.selected_provider == preferred &&
				result.provider_report.preferred_provider == preferred && !aegisub::provider_selection_diagnostics::UsedFallback(result.provider_report),
			"Complex-media actual provider selection failed: " + result.error);
	if (audio) {
		diagnostic << "audio_samples=" << Audio().Snapshot().total_samples << " expected=" << fixture.samples << '\n'
				   << std::flush;
		Require(Audio().Snapshot().sample_rate == SampleRate && Audio().Snapshot().total_samples == fixture.samples &&
					Audio().Snapshot().storage_kind == "memory",
				"Lossy audio timeline/default RAM cache differs from independent fixture contract");
		queue.Until([&] { return Audio().Snapshot().decoded_samples == fixture.samples; });
	}
	else {
		auto const& state = Video().Snapshot();
		Require(state.width == 320 && state.height == 180 && state.frame_count == fixture.frames && state.path == fixture.name,
				"Long-GOP fixture metadata differs from contract");
		Require(state.summary.keyframes == std::vector<int>({0, 48}), "Actual provider did not expose the two long-GOP keyframes");
		for (int i = 0; i < fixture.frames; ++i)
			Require(state.summary.timecodes.TimeAtFrame(i) == fixture.pts[i], "Actual provider changed an independently specified frame timestamp");
		WaitFrame(0, 0);
		smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "TV.601", [&] { return queue.Flush(); });
		Draw(fixture, 0);
	}
	Require(errors.empty(), "Unexpected outer complex-media error");
}
void SeekSmoke::WaitFrame(int frame, uint64_t after) {
	queue.Until([&] {
		auto const& state = Video().Snapshot();
		Require(state.last_frame_error.empty() && state.subtitles_error.empty(), "Actual decode failed: " + state.last_frame_error + state.subtitles_error);
		return state.displayed_frame == frame && !state.frame_pending && !state.subtitles_pending && Video().DebugAcceptedFrameCount() > after;
	});
}
void SeekSmoke::Draw(Fixture const& fixture, int frame) {
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto surface = Video().DebugSurfaceSnapshot();
	auto pixels = Video().CaptureRgba();
	Require(surface.visible && !surface.failed && surface.width > 0 && surface.height > 0 &&
				pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 &&
				surface.frame_number == frame && surface.drawn_frame_number == frame &&
				surface.upload_revision == surface.drawn_revision && Video().IsCurrentFrameDrawn(),
			"Long-GOP upload did not reach current composited output");
	auto pixel = [&](int source_x, int source_y, int value) {
		auto const& view = surface.viewport;
		auto x = view.x + source_x * view.width / 320;
		auto y = surface.height - view.y - view.height + source_y * view.height / 180;
		Require(x >= 0 && x < surface.width && y >= 0 && y < surface.height, "Barcode oracle mapped outside the video surface");
		auto offset = (static_cast<std::size_t>(y) * surface.width + x) * 4;
		for (int channel = 0; channel < 3; ++channel)
			Require(std::abs(static_cast<int>(pixels.at(offset + channel)) - value) <= 4,
					"Decoded barcode/source pixel mismatch: " + fixture.name + " frame=" + std::to_string(frame) +
						" x=" + std::to_string(source_x) + " expected=" + std::to_string(value) + " actual=" + std::to_string(pixels.at(offset + channel)));
		Require(pixels.at(offset + 3) == 255, "Complex video output became transparent");
	};
	for (int bit = 0; bit < 8; ++bit)
		pixel(20 + 40 * bit, 60, frame & (1 << bit) ? 224 : 32);
	pixel(160, 140, fixture.name == "cfr-aac.mp4" ? 96 : 160);
}
void SeekSmoke::Seek(Fixture const& fixture, int frame) {
	auto before = Video().DebugAcceptedFrameCount();
	Video().Seek(frame);
	auto expected = std::clamp(frame, 0, fixture.frames - 1);
	WaitFrame(expected, before);
	Draw(fixture, expected);
	Require(Video().Snapshot().requested_frame == expected && Video().GetSeekBar()->GetPosition() == expected,
			"Accepted complex-media seek lost control/frame agreement");
}
void SeekSmoke::LongGop() {
	for (auto const *provider : {"FFmpegSource", "LsmasNative"}) {
		Open(false, fixtures[0], provider);
		for (int frame : {79, 1, 47, 49, 48, 2, 63, 63, 0, -1, 80})
			Seek(fixtures[0], frame);
	}
	Pass("ComplexMediaLongGopSeeksReachDecodedPixels");
}
void SeekSmoke::Vfr() {
	auto const& fixture = fixtures[1];
	for (auto const *provider : {"FFmpegSource", "LsmasNative"}) {
		Open(false, fixture, provider);
		Require(Video().Snapshot().summary.timecodes.IsVFR(), "Irregular timestamp fixture was classified as CFR");
		for (int boundary : {1, 2, 3, 4, 47, 48, 49, 62}) {
			for (int delta : {-1, 0, 1}) {
				int milliseconds = fixture.pts[boundary] + delta;
				int expected = static_cast<int>(std::ranges::lower_bound(fixture.pts, milliseconds) - fixture.pts.begin());
				auto before = Video().DebugAcceptedFrameCount();
				Video().SeekTime(milliseconds);
				WaitFrame(expected, before);
				Draw(fixture, expected);
				Require(Video().Snapshot().requested_frame == expected, "VFR time seek ignored the irregular START boundary");
			}
		}
		Seek(fixture, 63);
		Seek(fixture, 0);
		Require(!Audio().Snapshot().loaded, "VFR monotonic-clock check unexpectedly has an audio source");
		Click(Video().GetButton(VideoAction::Play));
		Draw(fixture, 0);
		workspace->Playback().Tick();
		auto origin = now;
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && !workspace->Playback().Snapshot().audio_clock,
				"VFR transport did not pass its real draw gate");
		for (int boundary : {1, 2, 3, 4, 47, 48, 49, 62}) {
			for (int delta : {-1, 0, 1}) {
				int milliseconds = fixture.pts[boundary] + delta;
				int expected = static_cast<int>(std::ranges::upper_bound(fixture.pts, milliseconds) - fixture.pts.begin()) - 1;
				auto previous = Video().Snapshot().displayed_frame;
				auto before = Video().DebugAcceptedFrameCount();
				now = origin + std::chrono::milliseconds(milliseconds);
				workspace->Playback().Tick();
				Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().target_frame == expected,
						"Running VFR transport confused EXACT and subtitle START boundaries");
				if (previous != expected)
					WaitFrame(expected, before);
				Draw(fixture, expected);
			}
		}
		Click(Video().GetButton(VideoAction::Stop));
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "VFR transport did not stop");
	}
	Pass("ComplexMediaVfrTimeSeeksRespectIrregularBoundaries");
}
void SeekSmoke::LossyAudio() {
	std::string failures;
	for (auto const *preferred : {"FFmpegSource", "LsmasNative"}) {
		uint64_t previous = Audio().Snapshot().source_generation;
		for (auto const& fixture : fixtures) {
			try {
				Open(true, fixture, preferred);
				Require(Audio().Snapshot().source_generation > previous, "Lossy source replacement retained its generation");
				previous = Audio().Snapshot().source_generation;
				for (int index : {5, 0, 7, 2, 4, 1, 6, 3}) {
					auto const& [first, expected] = fixture.ranges[index];
					auto before = pcm->Reads().size();
					auto start_ms = static_cast<int>(first / 48);
					Require(Audio().PlayRangeForVideo(start_ms, start_ms + 20) != 0, "Lossy reference audition received no playback identity");
					queue.Until([&] { return Audio().Snapshot().playing || !Audio().Snapshot().error.empty(); });
					Require(Audio().Snapshot().playing && Audio().Snapshot().error.empty(), "Lossy reference audition failed: " + Audio().Snapshot().error);
					auto reads = pcm->Reads();
					auto count = std::min<int64_t>(960, fixture.samples - first);
					Require(reads.size() == before + 1 && reads.back().first == first && reads.back().count == count && reads.back().samples.size() == static_cast<std::size_t>(count) &&
								Audio().Snapshot().range_start_sample == first && Audio().Snapshot().range_end_sample == first + count,
							"Lossy audition received a stale, duplicate or shifted sample range");
					auto const& actual = reads.back().samples;
					for (std::size_t sample = 0; sample < actual.size(); ++sample) {
						if (first + static_cast<int64_t>(sample) < fixture.delay)
							Require(actual[sample] == 0 && expected[sample] == 0, "Lossy delay prefix is not exact silence");
						Require(std::abs(static_cast<int>(actual[sample]) - expected[sample]) <= fixture.tolerance,
								"Cached lossy PCM differs from independent timeline reference: " + fixture.name + " provider=" + preferred +
									" sample=" + std::to_string(first + sample) + " expected=" + std::to_string(expected[sample]) + " actual=" + std::to_string(actual[sample]));
					}
					Audio().StopForVideo();
					queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
					Require(Audio().Snapshot().playback_id == 0 && !pcm->playing, "Lossy audition Stop retained old authority");
				}
			}
			catch (...) {
				auto detail = std::string(preferred) + " " + fixture.name + ": " + Describe(std::current_exception());
				diagnostic << "FAILED " << detail << '\n'
						   << std::flush;
				failures += detail + "\n";
				Audio().StopForVideo();
				queue.Until([&] { auto const& state = Audio().Snapshot(); return !state.playing && !state.starting && !state.stopping; });
			}
		}
	}
	Require(failures.empty(), failures);
	Require(!pcm->wrong_thread, "Lossy decoding or output ran on the wrong thread");
	Pass("ComplexMediaLossyAudioDelayAndPrerollMatchReference");
}
void SeekSmoke::Rapid() {
	auto const& a = fixtures[0];
	auto const& b = fixtures[1];
	for (auto const *preferred : {"FFmpegSource", "LsmasNative"}) {
		Open(false, a, preferred);
		auto *slider = Video().GetSeekBar();
		auto bounds = slider->GetBoundsComposition()->GetGlobalBounds();
		auto before = Video().DebugAcceptedFrameCount();
		Mouse(slider->GetBoundsComposition(), L"!LeftClick:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
		int pointer_target = Video().Snapshot().requested_frame;
		Require(pointer_target >= 25 && pointer_target <= 55, "Native slider track click failed to seek into the middle of the real video");
		WaitFrame(pointer_target, before);
		Draw(a, pointer_target);
		Seek(a, 5);
		auto gate = decode->Arm(a.name, 6);
		auto release = agi::make_scope_exit([&] { gate->Release(); queue.after = {}; queue.Hold({}); });
		before = Video().DebugAcceptedFrameCount();
		Click(Video().GetButton(VideoAction::Next));
		gate->WaitEntered();
		for (int i = 0; i < 9; ++i)
			Click(Video().GetButton(VideoAction::Next));
		Require(Video().Snapshot().requested_frame == 15 && Video().DebugAcceptedFrameCount() == before,
				"Native Next burst did not stay responsive while actual decode was held");
		queue.after = [&] { if (Video().DebugAcceptedFrameCount() != before) { Require(Video().DebugAcceptedFrameCount() == before + 1, "Obsolete Next frame was accepted"); Draw(a, 15); } };
		gate->Release();
		WaitFrame(15, before);
		queue.Flush();
		queue.after = {};
		for (int batch = 0; batch < 3; ++batch) {
			int last = std::array{0, 79, 23}[batch];
			gate = decode->Arm(a.name, 30 + batch);
			before = Video().DebugAcceptedFrameCount();
			Video().Seek(30 + batch);
			gate->WaitEntered();
			for (int i = 0; i < 48; ++i)
				Video().Seek((i * 37 + batch * 11) % a.frames);
			Video().Seek(last);
			Require(Video().Snapshot().requested_frame == last && Video().DebugAcceptedFrameCount() == before,
					"Rapid seek burst accepted output before held decode was released");
			queue.after = [&] { if (Video().DebugAcceptedFrameCount() != before) { Require(Video().DebugAcceptedFrameCount() == before + 1, "A superseded rapid-seek frame reached upload"); Draw(a, last); } };
			gate->Release();
			WaitFrame(last, before);
			queue.Flush();
			queue.after = {};
		}
		gate = decode->Arm(a.name, 35);
		Video().Seek(35);
		gate->WaitEntered();
		queue.Hold(decode->Worker());
		gate->Release();
		queue.WaitHeld();
		auto source = Video().Snapshot().source_generation;
		before = Video().DebugAcceptedFrameCount();
		BeginOpen(false, b);
		queue.Until([&] { return !Video().Snapshot().opening && Video().Snapshot().source_generation > source; });
		Require(Video().Snapshot().path == b.name && Video().Snapshot().last_open.selected_provider == preferred &&
					Video().DebugAcceptedFrameCount() == before,
				"Source replacement accepted the held old frame or wrong provider");
		queue.after = [&] { if (Video().DebugAcceptedFrameCount() != before) Draw(b, Video().Snapshot().displayed_frame); };
		WaitFrame(0, before);
		smoke::CancelVideoPropertyPrompts(*workspace, *window, document, "TV.601", [&] { return queue.Flush(); });
		Draw(b, 0);
		auto accepted = Video().DebugAcceptedFrameCount();
		auto revision = Video().Snapshot().frame_revision;
		queue.Hold({});
		Require(queue.DrainHeld(), "Old decoder publication was not actually drained");
		queue.Flush();
		Require(Video().DebugAcceptedFrameCount() == accepted && Video().Snapshot().frame_revision == revision &&
					Video().Snapshot().source_generation > source && Video().Snapshot().path == b.name,
				"Held old-source publication regained frame authority after replacement");
		Draw(b, 0);
		queue.after = {};
		Seek(b, 61);
		Seek(b, 1);
	}
	Pass("ComplexMediaRapidSeeksAndReplacementRejectStaleFrames");
}
void SeekSmoke::Run() {
	Require(static_cast<bool>(report) && static_cast<bool>(diagnostic), "Cannot create complex-media evidence");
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
	Require(runtime.Initialize(std::move(options), error), "Complex-media runtime failed: " + error);
	OPT_SET("Audio/Spectrum")->SetBool(false);
	// These independent seek fixtures select audio explicitly; linked-open behavior is covered by media_workflow.
	OPT_SET("Video/Open Audio")->SetBool(false);
	Require(OPT_GET("Audio/Cache/Type")->GetInt() == 1, "Complex-media acceptance must retain default RAM cache");
	std::ofstream("seek.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\nYCbCr Matrix: TV.601\n[Events]\n"
								 "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
								 "Dialogue: 0,0:00:00.00,0:00:03.20,Default,,0,0,0,,{\\an7\\pos(0,160)\\p1}m 0 0 l 8 0 8 8 0 8\n";
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			BuildHost();
			auto revision = document.Revision();
			auto text = document.ActiveText();
			auto run = [&](char const *name, auto action) {
				phase = name;
				try {
					(this->*action)();
				}
				catch (...) {
					auto detail = phase + ": " + Describe(std::current_exception());
					failure += detail + "\n";
					diagnostic << "FAILED " << detail << '\n'
							   << std::flush;
					queue.after = {};
					queue.Hold({});
				}
			};
			run("long GOP", &SeekSmoke::LongGop);
			run("VFR", &SeekSmoke::Vfr);
			run("lossy audio delay/preroll", &SeekSmoke::LossyAudio);
			run("native and overlapping rapid seeks", &SeekSmoke::Rapid);
			Require(document.Revision() == revision && document.ActiveText() == text && document.CanUndo() && !document.CanRedo() && document.IsModified() &&
						workspace->Editor().HasDraft() && workspace->Editor().GetTimingRange() == WaveformRange(120, 2920) &&
						workspace->Editor().GetTextEditor()->GetText() == vl::atow(text.c_str()) && errors.empty(),
					"Complex seeks/source changes lost live text, pending timing, history or reported unexpected errors");
			workspace->Editor().DiscardTiming();
			workspace->Editor().Undo();
			Require(document.ActiveText() == original_text && !document.CanUndo() && document.CanRedo() && !document.IsModified(),
					"Complex media operations replaced the live edit's saved history baseline");
			completed = true;
		}
		catch (...) {
			failure = phase + ": " + Describe(std::current_exception());
			queue.after = {};
			queue.Hold({});
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Complex-media acceptance ended prematurely");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		SeekSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("media-seek-result.txt", std::ios::app) << "STATUS failed\n"
															  << Describe(std::current_exception()) << '\n';
	}
}
