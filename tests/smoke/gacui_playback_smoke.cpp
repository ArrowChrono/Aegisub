#include "gacui_owned_io.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "include/aegisub/audio_player.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "ui/gacui/audio_session.h"
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "ui/gacui/audio_skia_view.h"
#endif
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/playback_controller.h"
#include "ui/gacui/motion_track_dialog.h"
#include "ui_timer.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/video_session.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/scenechange_progress_dialog.h"
#include "ui/gacui/workspace_window.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <typeinfo>
#include <utility>
#include <vector>

namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using aegisub::media_open::MediaOpenRequest;
using Clock = std::chrono::steady_clock;

void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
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
		return "Unexpected coordinated-playback exception";
	}
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
                { std::scoped_lock lock(mutex); pending.push_back(std::move(task)); }
                changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == owner; },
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
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return !pending.empty(); }), "Playback worker did not post before deadline");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Playback state did not settle before deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Playback callbacks exceeded their total deadline");
		}
	}
};

class Gate {
	std::mutex mutex;
	std::condition_variable_any changed;
	bool entered = false;
	bool released = false;

	public:
	void Enter(std::stop_token const& stop = {}) {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		bool ready = changed.wait_until(lock, stop, Clock::now() + std::chrono::seconds(10), [&] { return released; });
		Require(ready || stop.stop_requested(), "Controlled playback gate exceeded its deadline");
	}
	void WaitEntered(Clock::time_point deadline = Clock::now() + std::chrono::seconds(10)) {
		std::unique_lock lock(mutex);
		Require(changed.wait_until(lock, deadline, [&] { return entered; }), "Playback worker did not enter its controlled gate");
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
	std::condition_variable retired;
	bool destroyed = false;
	std::vector<int> calls;
	std::shared_ptr<Gate> gate;
	int gated_frame = -1;
	int failure = -1;
	bool vfr = false;
	bool motion_pattern = false;
	unsigned char identity = 95;
	std::thread::id ui_thread = std::this_thread::get_id();
	std::shared_ptr<Gate> Block(int frame) {
		std::scoped_lock lock(mutex);
		gated_frame = frame;
		gate = std::make_shared<Gate>();
		return gate;
	}
	void WaitRetired() {
		std::unique_lock lock(mutex);
		Require(retired.wait_for(lock, std::chrono::seconds(10), [&] { return destroyed; }), "Replaced video provider did not retire before deadline");
	}
	std::vector<int> Calls() {
		std::scoped_lock lock(mutex);
		return calls;
	}
	void Fail(int frame) {
		std::scoped_lock lock(mutex);
		failure = frame;
	}
};

std::array<unsigned char, 4> Color(int index, unsigned char identity) {
	return {static_cast<unsigned char>(200 - (index * 5)), identity, static_cast<unsigned char>(20 + (index * 7)), 255};
}
class ColoredVideo final : public VideoProvider {
	std::shared_ptr<DecodeControl> control;

	public:
	explicit ColoredVideo(std::shared_ptr<DecodeControl> control) : control(std::move(control)) {}
	~ColoredVideo() override {
		{
			std::scoped_lock lock(control->mutex);
			control->destroyed = true;
		}
		control->retired.notify_all();
	}
	void GetFrame(int index, VideoFrame& frame) override {
		Require(std::this_thread::get_id() != control->ui_thread, "Playback decoding ran on UI thread");
		std::shared_ptr<Gate> gate;
		bool fail;
		{
			std::scoped_lock lock(control->mutex);
			control->calls.push_back(index);
			if (index == control->gated_frame) {
				gate = control->gate;
			}
			fail = index == control->failure;
		}
		if (gate) {
			gate->Enter();
		}
		if (fail) {
			throw VideoDecodeError("controlled playback decode failure");
		}
		Require(index >= 0 && index < 8, "Playback decoder received out-of-range frame");
		frame.width = 64;
		frame.height = 32;
		frame.pitch = 256;
		frame.flipped = false;
		frame.data.resize(frame.pitch * frame.height);
		auto color = Color(index, control->identity);
		for (std::size_t i = 0; i < frame.data.size(); i += 4) {
			frame.data[i] = color[2];
			frame.data[i + 1] = color[1];
			frame.data[i + 2] = color[0];
			frame.data[i + 3] = color[3];
		}
		if (control->motion_pattern) {
			for (std::size_t y = 0; y < frame.height; ++y) {
				for (std::size_t x = 0; x < frame.width; ++x) {
					auto const texture = static_cast<unsigned char>((x * 37 + y * 53 + x * y * 11) & 255);
					auto const offset = static_cast<std::size_t>(y * frame.pitch + x * 4);
					frame.data[offset] = frame.data[offset + 1] = frame.data[offset + 2] = texture;
				}
			}
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 8; }
	[[nodiscard]] int GetWidth() const override { return 64; }
	[[nodiscard]] int GetHeight() const override { return 32; }
	[[nodiscard]] double GetDAR() const override { return 2.0; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override {
		return control->vfr ? agi::vfr::Framerate({0, 40, 100, 180, 280, 400, 560, 760}) : agi::vfr::Framerate(25.0);
	}
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0, 4}; }
	[[nodiscard]] std::string GetColorSpace() const override { return "None"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "ControlledPlayback"; }
	[[nodiscard]] bool HasAudio() const override { return true; }
};

class SilentSource final : public agi::AudioProvider {
	void FillBuffer(void *destination, int64_t, int64_t count) const override {
		std::fill_n(static_cast<int16_t *>(destination), count, int16_t{});
	}

	public:
	explicit SilentSource(int64_t count = 2000) {
		channels = 1;
		sample_rate = 1000;
		bytes_per_sample = 2;
		num_samples = count;
		decoded_samples = count;
	}
};
struct PlayerControl {
	std::mutex mutex;
	std::condition_variable changed;
	std::shared_ptr<Gate> gate;
	std::vector<std::pair<int64_t, int64_t>> starts;
	std::atomic<int64_t> position = 0;
	std::atomic<bool> finish = false;
	std::atomic<bool> error = false;
	int cancellations = 0;
	int created = 0;
	int destroyed = 0;
	bool wrong_thread = false;
	std::thread::id ui_thread = std::this_thread::get_id();
	std::shared_ptr<Gate> Block() {
		std::scoped_lock lock(mutex);
		gate = std::make_shared<Gate>();
		return gate;
	}
	std::size_t Starts() {
		std::scoped_lock lock(mutex);
		return starts.size();
	}
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	int64_t end = 0;
	void CheckThread() {
		std::scoped_lock lock(control->mutex);
		control->wrong_thread |= std::this_thread::get_id() != owner || std::this_thread::get_id() == control->ui_thread;
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerControl> control) : AudioPlayer(provider), control(std::move(control)) {
		CheckThread();
		std::scoped_lock lock(this->control->mutex);
		++this->control->created;
	}
	~SilentPlayer() override {
		CheckThread();
		std::scoped_lock lock(control->mutex);
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Playback bypassed cancellable start"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		std::shared_ptr<Gate> gate;
		{
			std::scoped_lock lock(control->mutex);
			gate = control->gate;
		}
		if (gate) {
			gate->Enter(stop);
		}
		if (stop.stop_requested()) {
			std::scoped_lock lock(control->mutex);
			++control->cancellations;
			return;
		}
		control->position = start;
		end = start + count;
		playing = true;
		{
			std::scoped_lock lock(control->mutex);
			control->starts.emplace_back(start, count);
		}
		control->changed.notify_all();
	}
	void Stop() override {
		CheckThread();
		playing = false;
	}
	bool IsPlaying() override {
		CheckThread();
		if (control->finish.exchange(false)) {
			playing = false;
			control->position = end;
		}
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
	void CheckPlaybackError() override {
		CheckThread();
		if (control->error) {
			throw AudioPlayerOpenError("controlled playback output failure");
		}
	}
};

class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected playback multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected playback save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected playback directory selection"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected playback discard prompt"); }
};

struct TimerState {
	std::function<void()> callback;
	bool running = false;
};
class ManualTimer final : public UiTimer {
	std::shared_ptr<TimerState> state;

	public:
	explicit ManualTimer(std::shared_ptr<TimerState> state) : state(std::move(state)) {}
	~ManualTimer() override { state->running = false; }
	void StartOnce(int delay) override {
		Require(delay >= 0, "Negative playback timer delay");
		state->running = true;
	}
	void StartRepeating(int interval) override {
		Require(interval > 0, "Nonpositive playback timer interval");
		state->running = true;
	}
	void Stop() override { state->running = false; }
	[[nodiscard]] bool IsRunning() const override { return state->running; }
};
class ManualTimers final : public UiTimerHost {
	public:
	std::vector<std::shared_ptr<TimerState>> states;
	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		auto state = std::make_shared<TimerState>();
		state->callback = std::move(callback);
		states.push_back(state);
		return std::make_unique<ManualTimer>(state);
	}
	void Fire() {
		for (auto const& state : states) {
			if (state->running) {
				state->callback();
			}
		}
	}
};

class PlaybackSmoke {
	std::ofstream report{"playback-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<DecodeControl> decode;
	std::shared_ptr<PlayerControl> player;
	std::shared_ptr<ManualTimers> timers;
	Clock::time_point now = Clock::now();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	char const *phase = "initialization";
	unsigned host_epoch = 0;
	void ReportError(std::exception_ptr const& error) {
		auto message = Describe(error);
		errors.push_back(message);
		std::ofstream("playback-errors.txt", std::ios::app) << "phase=" << phase << " host=" << host_epoch << " error=" << message << '\n';
	}
	std::string failure;
	bool completed = false;

	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Click(GuiButton *button) {
		Require(button->GetEnabled(), "Required playback action was disabled");
		GuiEventArgs args(button->GetBoundsComposition());
		button->Clicked.Execute(args);
	}
	void SessionCoalescing();
	void SessionInvalidation();
	void AudioIdentity();
	void ResetHost(bool with_audio, bool vfr = false, int audio_samples = 2000, bool motion_pattern = false);
	void WaitFrame(int frame);
	std::vector<unsigned char> Draw(int frame);
	void FirstFrameAndAudioStartGate();
	void AudioClockAndStop();
	void MotionAnalyzeRetiresAudioClock();
	void DetachedVideoLifecycle();
	void SteadyClockAndBoundaries();
	void CombinedInvalidationAndErrors();

	public:
	~PlaybackSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};

void PlaybackSmoke::SessionCoalescing() {
	auto control = std::make_shared<DecodeControl>();
	std::vector<int> accepted;
	std::vector<std::string> session_errors;
	VideoSession session({.on_state_changed = {}, .on_frame_ready = [&](VideoRenderPacket const& packet, double) { accepted.push_back(packet.frame_number); }, .on_error = [&](std::string const& error) { session_errors.push_back(error); }},
						 [control](auto const&, auto, auto const&) { return std::make_unique<ColoredVideo>(control); });
	session.Open("coalescing.video");
	queue.Until([&] { return session.Snapshot().displayed_frame == 0; });
	auto gate = control->Block(2);
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	auto calls = control->Calls().size();
	auto frames = accepted.size();
	session.RequestPlaybackFrame(2);
	gate->WaitEntered();
	for (int i = 0; i < 200; ++i) {
		session.RequestPlaybackFrame(3 + (i % 5));
	}
	session.RequestPlaybackFrame(7);
	Require(control->Calls().size() == calls + 1 && session.Snapshot().requested_frame == 2 && session.Snapshot().desired_playback_frame == 7 && session.Snapshot().playback_request_pending,
			"Clock target burst superseded its in-flight decode or grew a decode queue");
	gate->Release();
	queue.Until([&] { return session.Snapshot().displayed_frame == 7 && !session.Snapshot().frame_pending; });
	Require(std::vector<int>(accepted.begin() + static_cast<std::ptrdiff_t>(frames), accepted.end()) == std::vector<int>({2, 7}),
			"Slow playback starved its useful in-flight frame or decoded intermediate clock targets");
	Require(control->Calls().size() == calls + 2 && session.Snapshot().frame_revision >= 3 && session_errors.empty(),
			"Playback coalescing performed redundant decodes or lost accepted-frame revisions");
	auto revision = session.Snapshot().frame_revision;
	session.RequestPlaybackFrame(7);
	queue.Flush();
	Require(!session.Snapshot().frame_pending && session.Snapshot().frame_revision == revision && control->Calls().size() == calls + 2,
			"Requesting the already current playback frame scheduled another decode");
	session.Shutdown();
	Pass("VideoPlaybackCoalescesClockBurstsWithoutStarvingInFlightFrames");
}

void PlaybackSmoke::SessionInvalidation() {
	for (int scenario = 0; scenario < 7; ++scenario) {
		auto first = std::make_shared<DecodeControl>();
		auto replacement = std::make_shared<DecodeControl>();
		replacement->identity = 165;
		std::vector<std::pair<int, unsigned char>> accepted;
		std::vector<std::string> session_errors;
		VideoSession session({.on_state_changed = {}, .on_frame_ready = [&](VideoRenderPacket const& packet, double) {
                Require(packet.source_frame_storage && !packet.source_frame_storage->data.empty(), "Accepted playback packet lost pixels");
                accepted.emplace_back(packet.frame_number, packet.source_frame_storage->data[1]); }, .on_error = [&](std::string const& error) { session_errors.push_back(error); }},
							 [first, replacement](MediaOpenRequest const& request, auto, auto const&) { return std::make_unique<ColoredVideo>(request.path == "replacement.video" ? replacement : first); });
		session.Open("initial.video");
		queue.Until([&] { return session.Snapshot().displayed_frame == 0; });
		auto generation = session.Snapshot().source_generation;
		Require(generation > 0, "Accepted video did not publish a source generation");
		auto gate = first->Block(2);
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		if (scenario == 4 || scenario == 5) {
			first->Fail(2);
		}
		auto frames = accepted.size();
		auto previous_revision = session.Snapshot().frame_revision;
		session.RequestPlaybackFrame(2);
		gate->WaitEntered();
		session.RequestPlaybackFrame(6);
		if (scenario == 0) {
			session.Seek(6);
		}
		else if (scenario == 1) {
			session.CancelPlaybackFrames();
			session.Seek(6);
		}
		else if (scenario == 2) {
			session.SetSubtitles(nullptr);
			session.RequestPlaybackFrame(6);
		}
		else if (scenario == 3) {
			session.Open("replacement.video");
		}
		else if (scenario == 6) {
			session.CancelPlaybackFrames();
			session.SetSubtitles(nullptr);
		}
		if (scenario == 5) {
			queue.Flush();
		}
		if (scenario != 3) {
			gate->Release();
		}
		if (scenario == 5) {
			queue.WaitForPost();
			session.Seek(6);
		}
		if (scenario == 3) {
			queue.Until([&] { return session.Snapshot().source_generation != generation && session.Snapshot().displayed_frame == 0; });
			Require(accepted.back() == std::pair<int, unsigned char>{0, 165}, "Replacement accepted obsolete provider pixels");
			gate->Release();
			first->WaitRetired();
			queue.Flush();
		}
		else if (scenario == 6) {
			queue.Until([&] { return session.Snapshot().displayed_frame == 0 && session.Snapshot().frame_revision > previous_revision && !session.Snapshot().frame_pending; });
			Require(accepted.size() > frames && accepted.back() == std::pair<int, unsigned char>{0, 95} && session.Snapshot().requested_frame == 0 && !session.Snapshot().playback_request_pending,
					"Cancelled playback left a mismatched worker context or stuck subtitle-refresh slot");
		}
		else if (scenario == 4) {
			queue.Until([&] { return !session.Snapshot().last_frame_error.empty(); });
			Require(session.Snapshot().last_frame_error.find("controlled playback decode failure") != std::string::npos && !session.Snapshot().frame_pending && !session.Snapshot().playback_request_pending && session.Snapshot().desired_playback_frame == -1 && accepted.size() == frames && session_errors.size() == 1,
					"Decode failure left a pending playback slot, retried, or masqueraded as a valid frame");
			session.Seek(6);
			queue.Until([&] { return session.Snapshot().displayed_frame == 6; });
			Require(session.Snapshot().last_frame_error.empty(), "A valid seek did not recover after failed playback decode");
		}
		else {
			queue.Until([&] { return session.Snapshot().displayed_frame == 6 && !session.Snapshot().frame_pending; });
			Require(accepted.back() == std::pair<int, unsigned char>{6, 95}, "Seek/content cancellation did not deliver the newest pixel identity");
		}
		{
			Require(std::none_of(accepted.begin() + static_cast<std::ptrdiff_t>(frames), accepted.end(), [](auto const& value) { return value.first == 2; }),
					"A cancelled or superseded in-flight frame reached the consumer");
		}
		if (scenario != 4) {
			Require(session_errors.empty(), "Playback invalidation reported an unexpected error");
		}
		session.Shutdown();
		queue.Flush();
	}
	Pass("VideoPlaybackInvalidatesSeekCancelContentReplacementAndDecodeFailures");
}

void PlaybackSmoke::AudioIdentity() {
	auto control = std::make_shared<PlayerControl>();
	AudioSession *active = nullptr;
	bool reenter = false;
	std::uint64_t nested_id = 0;
	AudioSession session({.on_state_changed = [&](AudioSessionSnapshot const& state) {
            if (reenter && state.starting) { reenter = false; nested_id = active->PlayRange(100, 200); } }}, [](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(); }, [control](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source, control); });
	active = &session;
	session.Open("identity.audio");
	queue.Until([&] { return session.Snapshot().loaded; });
	auto generation = session.Snapshot().source_generation;
	auto gate = control->Block();
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	auto first = session.PlayRange(100, 200);
	gate->WaitEntered();
	auto second = session.PlayRange(100, 200);
	Require(first > 0 && second > first && session.Snapshot().playback_id == second && session.Snapshot().starting && session.Snapshot().position_sampled_at == Clock::time_point{},
			"Repeated identical audio ranges reused identity or published an authoritative starting timestamp");
	session.Stop();
	Require(session.Snapshot().playback_id == 0 && session.Snapshot().position_sampled_at == Clock::time_point{},
			"Stop did not immediately revoke the audio clock identity");
	queue.Until([&] { return !session.Snapshot().starting && !session.Snapshot().stopping; });
	Require(control->Starts() == 0, "Superseded pending audio physically started after Stop");
	reenter = true;
	auto outer = session.PlayRange(100, 200);
	Require(nested_id > outer && session.Snapshot().playback_id == nested_id, "Reentrant playback returned or accepted the wrong command identity");
	gate->Release();
	queue.Until([&] { return session.Snapshot().playing; });
	Require(session.Snapshot().playback_id == nested_id && session.Snapshot().position_sampled_at != Clock::time_point{} && session.Snapshot().source_generation == generation,
			"Worker playback acknowledgement lost current command identity or sampled clock");
	session.Open("replacement.audio");
	Require(session.Snapshot().playback_id == 0 && session.Snapshot().position_sampled_at == Clock::time_point{}, "Replacement retained old audio-clock authority");
	queue.Until([&] { return !session.Snapshot().opening; });
	Require(session.Snapshot().source_generation != generation, "Replacement did not change audio source generation");
	session.Shutdown();
	queue.Flush();
	{
		std::scoped_lock lock(control->mutex);
		Require(control->created == control->destroyed && !control->wrong_thread, "Audio identity tests violated worker ownership");
	}
	Pass("AudioPlaybackIdentityRejectsPendingStoppedReentrantAndReplacedClocks");
}
void PlaybackSmoke::ResetHost(bool with_audio, bool vfr, int audio_samples, bool motion_pattern) {
	OPT_SET("Video/Detached/Enabled")->SetBool(false);
	++host_epoch;
	workspace.reset();
	queue.Flush();
	window.reset();
	if (player) {
		std::scoped_lock lock(player->mutex);
		Require(player->created == player->destroyed && !player->wrong_thread, "Combined playback left worker-owned audio alive or used UI thread");
	}
	decode = std::make_shared<DecodeControl>();
	decode->vfr = vfr;
	decode->motion_pattern = motion_pattern;
	player = std::make_shared<PlayerControl>();
	timers = std::make_shared<ManualTimers>();
	now = Clock::now();
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1000));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(1040, 740));
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](std::exception_ptr const& error) { ReportError(error); }, [audio_samples](auto const&, auto, auto&, auto const&) { return std::make_unique<SilentSource>(audio_samples); }, [control = player](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source, control); }, [control = decode](MediaOpenRequest const& request, auto, auto const&) {
            if (request.path == "replacement.video") {
                auto replacement = std::make_shared<DecodeControl>(); replacement->identity = 165; replacement->ui_thread = control->ui_thread;
                return std::make_unique<ColoredVideo>(replacement);
            }
            return std::make_unique<ColoredVideo>(control); }, [this] { return now; }, timers);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	dialogs->path = "combined.video";
	Click(workspace->Video().GetButton(VideoAction::Open));
	queue.Until([&] { auto const& state = workspace->Video().Snapshot(); return state.loaded && !state.subtitles_pending && !state.frame_pending && state.displayed_frame >= 0; });
	workspace->Video().Seek(0);
	WaitFrame(0);
	if (with_audio) {
		dialogs->path = "combined.audio";
		Click(workspace->Audio().GetButton(AudioAction::Open));
		queue.Until([&] { return workspace->Audio().Snapshot().loaded && !workspace->Audio().Snapshot().opening; });
	}
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped, "Opening media implicitly started coordinated playback");
}

void PlaybackSmoke::WaitFrame(int frame) {
	queue.Until([&] { auto const& state = workspace->Video().Snapshot(); return state.displayed_frame == frame && !state.frame_pending; });
}

std::vector<unsigned char> PlaybackSmoke::Draw(int frame) {
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto state = workspace->Video().DebugSurfaceSnapshot();
	auto pixels = workspace->Video().CaptureRgba();
	std::ofstream("playback-trace.txt", std::ios::app) << "draw frame=" << frame << " size=" << state.width << 'x' << state.height << " visible=" << state.visible << " upload=" << state.upload_revision << " drawn=" << state.drawn_revision << " drawn_frame=" << state.drawn_frame_number << '\n';
	Require(state.visible && state.width > 0 && state.height > 0 && pixels.size() == static_cast<std::size_t>(state.width) * state.height * 4 && state.upload_revision == state.drawn_revision && state.drawn_frame_number == frame && workspace->Video().IsCurrentFrameDrawn(),
			"The current uploaded playback frame was not drawn by the real composited surface: frame=" + std::to_string(frame) + " size=" + std::to_string(state.width) + "x" + std::to_string(state.height) + " visible=" + std::to_string(state.visible) + " upload=" + std::to_string(state.upload_revision) + " drawn=" + std::to_string(state.drawn_revision) + " drawn_frame=" + std::to_string(state.drawn_frame_number) + " pending=" + std::to_string(workspace->Video().Snapshot().frame_pending));
	auto index = ((static_cast<std::size_t>(state.height / 2) * state.width) + (state.width / 2)) * 4;
	auto expected = Color(frame, workspace->Video().Snapshot().path == "replacement.video" ? 165 : decode->identity);
	for (std::size_t channel = 0; channel < 4; ++channel) {
		Require(std::abs(static_cast<int>(pixels.at(index + channel)) - expected[channel]) <= 1, "Composited playback pixels have the wrong frame/source identity");
	}
	return pixels;
}

void PlaybackSmoke::FirstFrameAndAudioStartGate() {
	ResetHost(true);
	auto gate = player->Block();
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	Click(workspace->Video().GetButton(VideoAction::PlayLine));
	WaitFrame(2);
	auto before_draw = workspace->Video().DebugSurfaceSnapshot();
	Require(before_draw.frame_number == 2 && before_draw.drawn_revision != before_draw.upload_revision && !workspace->Video().IsCurrentFrameDrawn(),
			"The first-frame test did not hold an accepted upload before its D2D draw");
	now += std::chrono::milliseconds(100);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForVideo && player->Starts() == 0 && workspace->Video().Snapshot().requested_frame == 2,
			"Audio started or video advanced before the first actual D2D draw");
	Draw(2);
	timers->Fire();
	gate->WaitEntered();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForAudio && workspace->Audio().Snapshot().starting,
			"The controller did not wait for its actual audio-start acknowledgement");
	now += std::chrono::milliseconds(150);
	timers->Fire();
	Require(workspace->Video().Snapshot().requested_frame == 2 && !workspace->Playback().Snapshot().audio_clock && player->Starts() == 0,
			"Pending audio start prematurely advanced the authoritative playback clock");
	Click(workspace->Video().GetButton(VideoAction::Stop));
	queue.Until([&] { auto const& state = workspace->Audio().Snapshot(); return !state.starting && !state.stopping; });
	gate->Release();
	queue.Flush();
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && player->Starts() == 0 && workspace->Audio().Snapshot().playback_id == 0,
			"Stopping a pending coordinated start permitted late output or retained clock authority");
	Pass("PlaybackWaitsForRealFirstDrawAndAcknowledgedAudioStart");
}

void PlaybackSmoke::AudioClockAndStop() {
	ResetHost(true);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	auto id = workspace->Audio().Snapshot().playback_id;
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock && id != 0,
			"Coordinated playback did not select its acknowledged audio clock");
	auto audio_generation = workspace->Audio().Snapshot().source_generation;
	auto video_generation = workspace->Video().Snapshot().source_generation;
	auto require_playing_identity = [&](char const *message) {
		timers->Fire();
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock &&
					workspace->Audio().Snapshot().playing && workspace->Audio().Snapshot().playback_id == id &&
					workspace->Audio().Snapshot().source_generation == audio_generation && workspace->Video().Snapshot().source_generation == video_generation,
				message);
	};
	auto initial_client = window->GetClientSize();
	window->SetClientSize(Size(1200, 960));
	window->ForceCalculateSizeImmediately();
	Draw(0);
	Require(window->GetClientSize() != initial_client, "Playback resize test did not change the client size");
	require_playing_identity("Resizing the workspace stopped playback or replaced its audio/source identity");
	auto *layout = dynamic_cast<WorkspaceLayout *>(workspace->Editor().GetTextEditor()->GetParent()->GetParent());
	Require(layout != nullptr, "Playback workspace lost its compiled layout ancestor");
	auto *work_table = layout->GetWorkTable();
	auto split_height = work_table->GetRowOption(0).absolute + 32;
	work_table->SetRowOption(0, GuiCellOption::AbsoluteOption(split_height));
	window->ForceCalculateSizeImmediately();
	Draw(0);
	Require(work_table->GetRowOption(0).absolute == split_height, "Playback layout did not accept the main divider adjustment");
	require_playing_identity("Changing the main divider stopped playback or replaced its audio/source identity");
	workspace->SetDisplayMode(workspace->IsVideoVisible(), workspace->IsAudioVisible());
	require_playing_identity("Repeating the current display mode stopped playback or replaced its audio/source identity");
	// Keep the later source-frame pixel comparison at the original geometry.
	window->SetClientSize(initial_client);
	work_table->SetRowOption(0, GuiCellOption::AbsoluteOption(split_height - 32));
	window->ForceCalculateSizeImmediately();
	Draw(0);
	player->position = 150;
	queue.Until([&] { return workspace->Audio().Snapshot().current_sample == 150; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	WaitFrame(3);
	auto middle = Draw(3);
	Require(workspace->Playback().Snapshot().target_frame == 3, "Audio sample position did not select the corresponding CFR frame");
	auto newer = workspace->Audio().PlayRangeForVideo(0, 320);
	Require(newer != id, "A second equal audio command unexpectedly reused playback identity");
	now += std::chrono::milliseconds(100);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && workspace->Video().Snapshot().displayed_frame == 3,
			"An unrelated current audio command authorized the previous transport clock");
	queue.Until([&] { auto const& state = workspace->Audio().Snapshot(); return !state.starting && !state.stopping && !state.playing; });
	Require(Draw(3) == middle, "Revoked audio authority changed the retained video image");

	ResetHost(true);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing, "Display-mode test did not enter actual coordinated playback");
	auto *body = workspace->Editor().GetTextEditor();
	Require(workspace->Editor().SetTimingDraft(90, 230), "Display-mode test could not stage timing markers");
	auto const retained_body = body->GetText();
	auto const caret_begin = body->GetCaretBegin();
	auto const caret_end = body->GetCaretEnd();
	Require(workspace->Editor().HasDraft(), "Display-mode test did not stage unapplied timing");
	auto revision = document.Revision();
	auto applied = document.ActiveText();
	auto selected = document.SelectedRows();
	auto video = workspace->Video().Snapshot();
	auto audio = workspace->Audio().Snapshot();
	workspace->SetDisplayMode(false, false);
	window->ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	queue.Until([&] { auto const& state = workspace->Audio().Snapshot(); return !state.starting && !state.stopping && !state.playing; });
	Require(!workspace->IsVideoVisible() && !workspace->IsAudioVisible() && !workspace->Video().DebugSurfaceSnapshot().visible &&
				workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && workspace->Audio().Snapshot().playback_id == 0,
			"Switching to subtitle-only mode did not stop coordinated audio and hide its video surface");
	auto require_retained_state = [&] {
		Require(document.Revision() == revision && document.ActiveText() == applied && document.SelectedRows() == selected &&
					workspace->Editor().HasDraft() && body->GetText() == retained_body &&
					body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end &&
					workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().source_generation == video.source_generation &&
					workspace->Video().Snapshot().path == video.path && workspace->Video().Snapshot().displayed_frame == video.displayed_frame &&
					workspace->Audio().Snapshot().loaded && workspace->Audio().Snapshot().source_generation == audio.source_generation && workspace->Audio().Snapshot().path == audio.path,
				"Changing media visibility replaced a loaded source, retained frame, document selection or unapplied timing");
	};
	require_retained_state();
	auto starts = player->Starts();
	Require(workspace->MediaCommands().Execute("video/play") && workspace->IsVideoVisible() && !workspace->IsAudioVisible() &&
				workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForVideo && player->Starts() == starts,
			"Video menu playback did not reveal hidden video and enter the first-draw gate before audio output");
	window->ForceCalculateSizeImmediately();
	WaitFrame(video.displayed_frame);
	Draw(video.displayed_frame);
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock &&
				workspace->Audio().Snapshot().playback_id != 0 && workspace->Audio().Snapshot().playback_id != audio.playback_id && player->Starts() == starts + 1,
			"Revealed video did not resume through the draw/audio gates with a fresh playback identity");
	require_retained_state();
	workspace->Editor().DiscardDraft();
	player->finish = true;
	queue.Until([&] { return workspace->Audio().Snapshot().completed; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	WaitFrame(7);
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Finishing && !workspace->Video().IsCurrentFrameDrawn(),
			"Natural audio end completed before its distinct final video frame was drawn");
	auto last = Draw(7);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && last != middle && !workspace->Audio().Snapshot().playing,
			"Natural completion lost the last source frame or left audio running");
	ResetHost(true, false, 200);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	player->position = 199;
	queue.Until([&] { return workspace->Audio().Snapshot().current_sample == 199; });
	now = workspace->Audio().Snapshot().position_sampled_at + std::chrono::milliseconds(10);
	timers->Fire();
	WaitFrame(4);
	Require(workspace->Video().Snapshot().requested_frame == 4, "Audio extrapolation crossed a shorter source's exclusive boundary");
	Draw(4);
	player->finish = true;
	queue.Until([&] { return workspace->Audio().Snapshot().completed; });
	now = std::max(now, workspace->Audio().Snapshot().position_sampled_at);
	timers->Fire();
	WaitFrame(4);
	Draw(4);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && workspace->Video().Snapshot().displayed_frame == 4,
			"Short audio completion showed the first frame after its 200 ms exclusive boundary");
	Pass("PlaybackUsesOnlyCurrentAudioIdentityAndDrawsNaturalEndFrame");
}

void PlaybackSmoke::MotionAnalyzeRetiresAudioClock() {
	OPT_SET("Tool/Motion Track/Model")->SetInt(0);
	OPT_SET("Tool/Motion Track/Direction")->SetInt(0);
	ResetHost(true, false, 2000, true);
	auto& video = workspace->Video();
	auto const deadline = Clock::now() + std::chrono::seconds(30);
	auto until = [&](auto&& ready, char const *message) {
		while (!ready()) {
			Require(Clock::now() < deadline, message);
			queue.Flush();
			smoke::FlushOwnedWindowTasks(*window, smoke::RequireIsolatedKeyDesktop, deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			if (auto *dialog = video.GetMotionTrackDialog(); dialog && dialog->IsOpen()) {
				smoke::FlushOwnedWindowTasks(*dialog->GetWindow(), smoke::RequireIsolatedKeyDesktop, deadline);
				dialog->GetWindow()->ForceCalculateSizeImmediately();
				if (auto *progress = dialog->GetProgressDialog(); progress && progress->IsOpen()) {
					auto& progress_host = *progress->GetWindow();
					smoke::FlushOwnedWindowTasks(progress_host, smoke::RequireIsolatedKeyDesktop, deadline);
					auto *native = progress_host.GetNativeWindow();
					Require(native, "Motion progress close transaction has no native owner");
					auto *handle = windows::GetWindowsForm(native)->GetWindowHandle();
					MSG native_message{};
					for (int count = 0; count < 32 && PeekMessageW(&native_message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
						DispatchMessageW(&native_message);
					Require(!PeekMessageW(&native_message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE),
							"Motion progress close exceeded its finite native dispatch bound");
				}
			}
			Sleep(1);
		}
	};
	until([&] { return video.IsCurrentFrameDrawn(); }, "Motion playback fixture did not draw its current frame");
	Require(video.CanShowMotionTrack(), "Real playback workspace cannot open Motion Track");
	video.ShowMotionTrack();
	auto *dialog = video.GetMotionTrackDialog();
	Require(dialog && dialog->IsOpen(), "Motion Track did not open on the real playback workspace");
	until([&] { return video.IsCurrentFrameDrawn() && dialog->GetControl("analyze")->GetVisuallyEnabled(); },
		  "Motion Analyze was not ready after its current frame was drawn");
	auto entries = [&] {
		std::vector<std::string> result;
		for (auto const& line : document.ReadOnlyFile()->Events)
			result.push_back(line.GetEntryData());
		return result;
	};
	auto const baseline = entries();
	auto const revision = document.Revision();
	auto const undo = document.CanUndo();
	auto const redo = document.CanRedo();
	auto const modified = document.IsModified();
	auto unchanged = [&] {
		Require(entries() == baseline && document.Revision() == revision && document.CanUndo() == undo &&
					document.CanRedo() == redo && document.IsModified() == modified,
				"Motion Analyze changed subtitle entries or history without explicit Apply");
	};
	Click(video.GetButton(VideoAction::Play));
	timers->Fire();
	until([&] { return workspace->Audio().Snapshot().playing; }, "Motion composition did not acknowledge audio playback");
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	auto const playback_id = workspace->Audio().Snapshot().playback_id;
	auto const source = video.Snapshot().source_generation;
	auto const timing = video.Snapshot().timing_revision;
	auto const audio_source = workspace->Audio().Snapshot().source_generation;
	auto const previous = dialog->DebugSnapshot();
	std::ofstream evidence("playback-motion-composition.tsv");
	evidence << "stage\tcontroller_phase\taudio_clock\ttarget_frame\tcontroller_error\taudio_source\tplayback_id\tsampled_at_ticks\tstarting\tplaying\tstopping\tcompleted\tcurrent_sample\trange_start\trange_end\tsample_rate\taudio_error\tvideo_source\ttiming\tsession_job\tpending\tdialog_job\tdialog_source\tdialog_timing\ttarget\tcompletion_count\tterminal\tbusy\tcancelling\tdone\ttotal\tdocument_revision\n";
	auto record = [&](char const *stage) {
		auto const& playback = workspace->Playback().Snapshot();
		auto const& audio = workspace->Audio().Snapshot();
		auto const& session = video.Snapshot();
		auto const state = dialog->DebugSnapshot();
		evidence << stage << '\t' << static_cast<int>(playback.phase) << '\t' << playback.audio_clock << '\t' << playback.target_frame << '\t' << std::quoted(playback.error)
				 << '\t' << audio.source_generation << '\t' << audio.playback_id << '\t' << audio.position_sampled_at.time_since_epoch().count()
				 << '\t' << audio.starting << '\t' << audio.playing << '\t' << audio.stopping << '\t' << audio.completed << '\t' << audio.current_sample
				 << '\t' << audio.range_start_sample << '\t' << audio.range_end_sample << '\t' << audio.sample_rate << '\t' << std::quoted(audio.error)
				 << '\t' << session.source_generation << '\t' << session.timing_revision << '\t' << session.motion_track_job_id << '\t' << session.motion_track_pending
				 << '\t' << state.job_id << '\t' << state.source_generation << '\t' << state.timing_revision << '\t' << state.target_identity
				 << '\t' << state.completion_count << '\t' << state.terminal << '\t' << state.busy << '\t' << state.cancelling << '\t' << state.done << '\t' << state.total
				 << '\t' << document.Revision() << '\n'
				 << std::flush;
	};
	bool evidence_complete = false;
	auto failure_evidence = agi::make_scope_exit([&] {
		if (!evidence_complete)
			record("incomplete-exit");
	});
	record("acknowledged");
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && workspace->Playback().Snapshot().audio_clock &&
				playback_id != 0 && workspace->Audio().Snapshot().position_sampled_at != Clock::time_point{},
			"Motion Analyze was not preceded by a real acknowledged audio clock");
	auto gate = decode->Block(2);
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	auto *host = dialog->GetWindow();
	smoke::FlushOwnedWindowTasks(*host, smoke::RequireIsolatedKeyDesktop, deadline);
	host->ForceCalculateSizeImmediately();
	auto *analyze = dialog->GetControl("analyze");
	Require(analyze && analyze->GetEnabled() && analyze->GetVisuallyEnabled() && analyze->GetVisible() &&
				analyze->GetBoundsComposition()->GetRelatedControlHost() == host,
			"Motion Analyze did not belong to its operable native host");
	auto const bounds = analyze->GetBoundsComposition()->GetGlobalBounds();
	auto const client = host->GetClientSize();
	Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y,
			"Motion Analyze input target was outside its native client");
	for (auto *parent = analyze->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
		auto const ancestor = parent->GetGlobalBounds();
		Require(parent->GetVisible() && bounds.x1 >= ancestor.x1 && bounds.y1 >= ancestor.y1 && bounds.x2 <= ancestor.x2 && bounds.y2 <= ancestor.y2,
				"Motion Analyze input target was clipped by an ancestor");
	}
	smoke::OwnedKeyIo io(*host);
	io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	until([&] { return video.Snapshot().motion_track_pending && dialog->IsBusy(); }, "Native Analyze did not publish its pending job");
	gate->WaitEntered(deadline);
	Require(Clock::now() < deadline, "Motion gate admission exceeded the scenario deadline");
	auto const job = dialog->DebugSnapshot();
	record("pending");
	Require(job.job_id != 0 && job.job_id != previous.job_id && video.Snapshot().motion_track_job_id == job.job_id &&
				job.source_generation == source && job.timing_revision == timing && job.target_identity != 0 && !job.terminal,
			"Motion pending job did not retain this source, timing and target identity");
	auto retired = [&] {
		record("authority-check");
		auto const& audio = workspace->Audio().Snapshot();
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && !workspace->Playback().Snapshot().audio_clock &&
					!audio.starting && audio.playback_id == 0 && audio.position_sampled_at == Clock::time_point{} &&
					audio.source_generation == audio_source && video.Snapshot().source_generation == source && video.Snapshot().timing_revision == timing,
				"Motion pending or terminal job retained acknowledged playback clock authority");
	};
	retired();
	unchanged();
	until([&] {
		record("stop-ack-wait");
		auto const current = dialog->DebugSnapshot();
		Require(current.job_id == job.job_id && current.source_generation == source && current.timing_revision == timing &&
					current.target_identity == job.target_identity && !current.terminal && current.busy &&
					video.Snapshot().motion_track_pending && video.Snapshot().motion_track_job_id == job.job_id,
				"Motion pending job changed before acknowledged audio stop");
		retired();
		unchanged();
		auto const& audio = workspace->Audio().Snapshot();
		return !audio.playing && !audio.starting && !audio.stopping;
	},
		  "Motion audio worker did not acknowledge stop before the scenario deadline");
	record("stop-acknowledged");
	gate->Release();
	until([&] {
		record("terminal-wait");
		auto const current = dialog->DebugSnapshot();
		Require(current.job_id == job.job_id && current.source_generation == source && current.timing_revision == timing && current.target_identity == job.target_identity,
				"Motion job identity changed before terminal completion");
		retired();
		auto const& audio = workspace->Audio().Snapshot();
		Require(!audio.playing && !audio.starting && !audio.stopping, "Motion job resumed audio after acknowledged stop");
		unchanged();
		return current.terminal && !current.busy && !video.Snapshot().motion_track_pending;
	},
		  "Motion composition job did not reach its bounded terminal state");
	record("terminal");
	auto const terminal = dialog->DebugSnapshot();
	auto const snapshot = dialog->CaptureForOverlay();
	Require(terminal.completion_count == previous.completion_count + 1 && !terminal.cancelling && terminal.done == terminal.total &&
				video.Snapshot().motion_track_job_id == 0 && snapshot && !snapshot->analyze_running &&
				snapshot->stop_reason == aegisub::motion_track::AnalyzeStopReason::Completed && snapshot->samples.size() >= 4,
			"Motion composition did not complete this textured source exactly once");
	evidence_complete = true;
	evidence.close();
	Require(static_cast<bool>(evidence), "Motion playback evidence was not completely written");
	Require(Clock::now() < deadline, "Motion composition exceeded its total scenario deadline");
	Pass("MotionAnalyzeRetiresAcknowledgedPlaybackClockBeforeJobCompletion");
}

void PlaybackSmoke::DetachedVideoLifecycle() {
	ResetHost(true);
	Draw(0);
	Click(workspace->Audio().GetButton(AudioAction::PlayLine));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	auto const audition_id = workspace->Audio().Snapshot().playback_id;
	auto const source = workspace->Video().Snapshot();
	auto const audio_source = workspace->Audio().Snapshot().source_generation;
	auto const accepted = workspace->Video().DebugAcceptedFrameCount();
	auto const calls = decode->Calls();
	auto const revision = document.Revision();
	auto const selected = document.SelectedRows();
	auto native_click = [](smoke::OwnedKeyIo& io, GuiControl *control) {
		auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
		Require(control->GetVisuallyEnabled() && bounds.Width() > 0 && bounds.Height() > 0, "Detached video native action has no usable bounds");
		io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	};
	smoke::OwnedKeyIo main_io(*window);
	auto *video_menu = workspace->MediaCommands().GetMenuButton(false);
	native_click(main_io, video_menu);
	Require(video_menu->GetSubMenuOpening(), "Native Video menu did not open for detach");
	auto *popup = video_menu->GetToolstripSubMenu();
	popup->ForceCalculateSizeImmediately();
	smoke::OwnedKeyIo popup_io(*popup);
	auto *detach = workspace->MediaCommands().GetMenuItem("video/detach");
	Require(detach && !detach->GetSelected(), "Docked video command was missing or already checked");
	native_click(popup_io, detach);
	auto close_popup = [&] {
		video_menu->SetSubMenuOpening(false);
		auto handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Detached Video popup close exceeded its finite bound");
	};
	close_popup();
	auto *secondary = workspace->GetDetachedVideoWindow();
	Require(workspace->IsVideoDetached() && workspace->IsVideoVisible() && secondary && secondary->GetOpening() &&
				workspace->Video().GetDisplayComposition()->GetRelatedControlHost() == secondary &&
				secondary->GetNativeWindow()->GetParent() == window->GetNativeWindow(),
			"Native detach did not move the existing video controls to an owned secondary window");
	Require(!workspace->Video().IsCurrentFrameDrawn(), "Host migration retained the old D2D draw acknowledgement");
	Draw(0);
	Require(workspace->Video().Snapshot().source_generation == source.source_generation &&
				workspace->Video().Snapshot().path == source.path && workspace->Video().Snapshot().selected_provider == source.selected_provider &&
				workspace->Video().DebugAcceptedFrameCount() == accepted && decode->Calls() == calls &&
				workspace->Audio().Snapshot().source_generation == audio_source && document.Revision() == revision && document.SelectedRows() == selected,
			"Detaching recreated the provider, decoded another frame, or changed document/audio identity");
	Require(workspace->Audio().Snapshot().playing && workspace->Audio().Snapshot().playback_id == audition_id && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped,
			"Detaching stopped unrelated audio-only audition");
	workspace->Audio().Stop();
	queue.Until([&] { return !workspace->Audio().Snapshot().stopping && !workspace->Audio().Snapshot().playing; });
	window->SetEnabled(false);
	Require(!secondary->GetEnabled(), "Detached toolbar remained enabled behind an owner modal operation");
	window->SetEnabled(true);
	Require(secondary->GetEnabled(), "Detached toolbar did not recover after its owner was enabled");
	native_click(main_io, video_menu);
	Require(video_menu->GetSubMenuOpening() && detach->GetSelected(), "Detached Video menu command was not checked");
	close_popup();
	secondary->SetClientSize(Size(940, 680));
	secondary->ForceCalculateSizeImmediately();
	Draw(0);
	Require(secondary->GetClientSize() == Size(940, 680) && decode->Calls() == calls,
			"Detached resize changed the source or decoded another frame");
	smoke::OwnedKeyIo secondary_io(*secondary);
	auto bounds = workspace->Video().GetDisplayComposition()->GetGlobalBounds();
	secondary_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	secondary_io.Run(L"!KeyPress:Right");
	WaitFrame(1);
	Draw(1);
	secondary_io.Run(L"!KeyPress:Ctrl+P");
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	auto const playback_id = workspace->Audio().Snapshot().playback_id;
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && playback_id != 0 && workspace->Playback().Snapshot().audio_clock,
			"Detached native video shortcut did not use the shared acknowledged audio clock");
	secondary->SetClientSize(Size(900, 640));
	secondary->ForceCalculateSizeImmediately();
	Draw(1);
	Require(workspace->Audio().Snapshot().playback_id == playback_id && workspace->Playback().Snapshot().phase == PlaybackPhase::Playing,
			"Resizing detached video interrupted coordinated playback");
	auto *native = windows::GetWindowsForm(secondary->GetNativeWindow());
	SendMessageW(native->GetWindowHandle(), WM_CLOSE, 0, 0);
	queue.Until([&] { return !workspace->Audio().Snapshot().stopping && !workspace->Audio().Snapshot().playing; });
	std::ofstream("playback-trace.txt", std::ios::app)
		<< "dock detached=" << workspace->IsVideoDetached() << " visible=" << workspace->IsVideoVisible()
		<< " secondary=" << secondary->GetOpening()
		<< " host=" << (workspace->Video().GetDisplayComposition()->GetRelatedControlHost() == window.get())
		<< " phase=" << static_cast<int>(workspace->Playback().Snapshot().phase)
		<< " audio_id=" << workspace->Audio().Snapshot().playback_id
		<< " source=" << workspace->Video().Snapshot().source_generation << " initial=" << source.source_generation
		<< " frame=" << workspace->Video().Snapshot().displayed_frame << '\n';
	Require(!workspace->IsVideoDetached() && workspace->IsVideoVisible() && !secondary->GetOpening() &&
				workspace->Video().GetDisplayComposition()->GetRelatedControlHost() == window.get() &&
				workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && workspace->Audio().Snapshot().playback_id == 0 &&
				workspace->Video().Snapshot().source_generation == source.source_generation && workspace->Video().Snapshot().displayed_frame == 1,
			"Closing detached video did not dock its retained frame and stop transport without closing the source");
	Require(!workspace->Video().IsCurrentFrameDrawn(), "Docking retained the detached render acknowledgement");
	Draw(1);
	workspace->SetVideoDetached(true);
	workspace->SetDisplayMode(false, true);
	Require(workspace->IsVideoDetached() && !workspace->IsVideoVisible() && !secondary->GetOpening(), "Hiding detached video changed its host preference or left its window visible");
	Require(workspace->MediaCommands().Execute("video/play") && secondary->GetOpening() && workspace->IsVideoDetached(), "Playing hidden detached video did not reveal its existing host");
	WaitFrame(1);
	Draw(1);
	auto *layout = dynamic_cast<WorkspaceLayout *>(workspace->Editor().GetTextEditor()->GetParent()->GetParent());
	Require(layout, "Tiny detached video lost its compiled layout ancestor");
	auto const panel = layout->GetVideoPanelView();
	auto& owner = workspace->Video().GetWindow();
	Require(&owner == secondary && owner.GetOpening() && owner.GetNativeWindow(), "Tiny detached rail has the wrong native owner");
	std::ofstream geometry("playback-detached-rail.tsv");
	geometry << "mode\tcontrol\tclient\tbounds\teffective_clip\tvisible\tenabled\tselected\tactual_mode\n";
	auto toolbar_scroll = [](GuiControl *control) {
		for (auto *parent = control->GetParent(); parent; parent = parent->GetParent())
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(parent))
				return scroll;
		return static_cast<GuiScrollContainer *>(nullptr);
	};
	auto local_bounds = [&](GuiControl *control) {
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		if (auto *scroll = toolbar_scroll(control)) {
			auto const origin = scroll->GetContainerComposition()->GetGlobalBounds();
			bounds = Rect(bounds.x1 - origin.x1, bounds.y1 - origin.y1, bounds.x2 - origin.x1, bounds.y2 - origin.y1);
		}
		return bounds;
	};
	auto const rail_deadline = Clock::now() + std::chrono::seconds(60);
	auto reveal = [&](GuiControl *control) {
		auto *scroll = toolbar_scroll(control);
		Require(scroll, "Detached toolbar lacks its standard scroll owner");
		for (int attempt = 0; attempt <= 64; ++attempt) {
			Require(Clock::now() < rail_deadline, "Detached toolbar reveal exceeded its total deadline");
			owner.ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(owner, smoke::RequireIsolatedKeyDesktop, rail_deadline);
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			auto const viewport = scroll->GetContainerComposition()->GetParent()->GetGlobalBounds();
			if (bounds.x1 >= viewport.x1 && bounds.x2 <= viewport.x2 && bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2) {
				auto const client = owner.GetClientSize();
				Require(control->GetRelatedControlHost() == &owner && control->GetVisible() && control->GetBoundsComposition()->GetEventuallyVisible() &&
							bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y,
						"Revealed detached tool is outside its actual native owner");
				for (auto *ancestor = control->GetBoundsComposition()->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
					auto const area = ancestor->GetGlobalBounds();
					auto const margin = ancestor->GetInternalMargin();
					Require(ancestor->GetVisible() && bounds.x1 >= area.x1 + margin.left && bounds.y1 >= area.y1 + margin.top &&
								bounds.x2 <= area.x2 - margin.right && bounds.y2 <= area.y2 - margin.bottom,
							"Revealed detached tool is clipped by an actual ancestor");
				}
				return;
			}
			Require(attempt != 64 && bounds.Width() <= viewport.Width() && bounds.Height() <= viewport.Height(),
					"Detached toolbar target cannot be completely revealed");
			auto const before = scroll->GetViewPosition();
			auto const transport = std::array<GuiControl *, 5>{panel.play, panel.play_line, panel.stop, panel.seek, panel.zoom};
			std::array<Rect, 5> transport_bounds;
			for (std::size_t index = 0; index < transport.size(); ++index)
				transport_bounds[index] = transport[index]->GetBoundsComposition()->GetGlobalBounds();
			auto const image_position = panel.image_scroll->GetViewPosition();
			secondary_io.Run(vl::WString(L"!MouseMove:") + vl::itow((viewport.x1 + viewport.x2) / 2) + L"," + vl::itow((viewport.y1 + viewport.y2) / 2));
			secondary_io.Run(bounds.y2 > viewport.y2 ? L"!MouseWheelDown:1" : L"!MouseWheelUp:1");
			owner.ForceCalculateSizeImmediately();
			Require(scroll->GetViewPosition() != before, "Native wheel did not move the owning toolbar scroll viewport");
			for (std::size_t index = 0; index < transport.size(); ++index)
				Require(transport[index]->GetBoundsComposition()->GetGlobalBounds() == transport_bounds[index], "Toolbar wheel moved the video transport allocation");
			Require(panel.image_scroll->GetViewPosition() == image_position, "Toolbar wheel moved the video image viewport");
			geometry << "wheel\t" << attempt << "\tview=" << viewport.x1 << ',' << viewport.y1 << ',' << viewport.x2 << ',' << viewport.y2
					 << "\tbefore=" << before.x << ',' << before.y << "\tafter=" << scroll->GetViewPosition().x << ',' << scroll->GetViewPosition().y << '\n'
					 << std::flush;
		}
	};
	auto native_rail_click = [&](GuiControl *control) {
		reveal(control);
		native_click(secondary_io, control);
	};
	auto require_rail = [&](VideoVisualTool mode) {
		owner.ForceCalculateSizeImmediately();
		auto const client = owner.GetNativeWindow()->Convert(owner.GetNativeWindow()->GetClientSize());
		auto const host_min = owner.GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
		auto const content_min = panel.content->GetBoundsComposition()->GetCachedMinSize();
		geometry << "minimum\t" << static_cast<int>(mode) << "\thost=" << host_min.x << ',' << host_min.y << "\tcontent=" << content_min.x << ',' << content_min.y << '\n'
				 << std::flush;
		std::string clipped;
		auto contained = [&](char const *name, GuiControl *control) {
			Require(control, "Tiny detached XML control is missing");
			if (toolbar_scroll(control))
				reveal(control);
			auto *composition = control->GetBoundsComposition();
			auto const bounds = composition->GetGlobalBounds();
			auto clip = bounds;
			for (auto *ancestor = composition->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
				auto const area = ancestor->GetGlobalBounds();
				auto const margin = ancestor->GetInternalMargin();
				clip.x1 = std::max(clip.x1, area.x1 + margin.left);
				clip.y1 = std::max(clip.y1, area.y1 + margin.top);
				clip.x2 = std::min(clip.x2, area.x2 - margin.right);
				clip.y2 = std::min(clip.y2, area.y2 - margin.bottom);
			}
			clip.x1 = std::max(clip.x1, vl::vint{0});
			clip.y1 = std::max(clip.y1, vl::vint{0});
			clip.x2 = std::min(clip.x2, client.x);
			clip.y2 = std::min(clip.y2, client.y);
			auto *selectable = dynamic_cast<GuiSelectableButton *>(control);
			geometry << static_cast<int>(mode) << '\t' << name << '\t' << client.x << ',' << client.y << '\t'
					 << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\t'
					 << clip.x1 << ',' << clip.y1 << ',' << clip.x2 << ',' << clip.y2 << '\t'
					 << control->GetVisible() << '\t' << control->GetEnabled() << '\t'
					 << (selectable != nullptr && selectable->GetSelected())
					 << '\t' << static_cast<int>(workspace->Video().GetVisualTool()) << '\n'
					 << std::flush;
			if (clipped.empty() && (control->GetRelatedControlHost() != &owner || !control->GetVisible() || !composition->GetEventuallyVisible() ||
									bounds.Width() <= 0 || bounds.Height() <= 0 || clip != bounds))
				clipped = name;
			return local_bounds(control);
		};
		using RailButton = std::pair<char const *, GuiSelectableButton *>;
		auto const rail = std::array<RailButton, 11>{
			RailButton{"cross", panel.visual_tools[0]}, {"drag", panel.visual_tools[1]}, {"rotate-z", panel.visual_tools[3]}, {"rotate-xy", panel.visual_tools[4]}, {"scale", panel.visual_tools[5]}, {"rect-clip", panel.visual_tools[2]}, {"vector-clip", panel.visual_tools[7]}, {"shear", panel.visual_tools[6]}, {"measure", panel.visual_tools[8]}, {"motion-track", panel.motion_track}, {"geometry-linking", panel.geometry_linking}};
		std::array<Rect, 11> main;
		for (std::size_t index = 0; index < rail.size(); ++index)
			main[index] = contained(rail[index].first, rail[index].second);
		for (std::size_t index = 0; index < panel.visual_tools.size(); ++index)
			Require(panel.visual_tools[index]->GetEnabled() && panel.visual_tools[index]->GetSelected() == (VideoVisualToolbarModes[index] == mode),
					"Tiny detached main rail lost its enabled or selected state");
		Require(panel.motion_track->GetEnabled() == workspace->Video().CanShowMotionTrack() &&
					panel.motion_track->GetSelected() == (mode == VideoVisualTool::MotionTrack) &&
					panel.geometry_linking->GetEnabled() == workspace->Video().CanToggleGeometryLinking() &&
					panel.geometry_linking->GetSelected() == workspace->Video().GeometryLinkingEnabled(),
				"Tiny detached Motion or Geometry control state differs from its command contract");
		for (std::size_t index = 0; index < main.size(); ++index) {
			auto const minimum = rail[index].second->GetBoundsComposition()->GetPreferredMinSize();
			Require(main[index].x1 == main[0].x1 && main[index].x2 == main[0].x2 && main[index].Height() == main[0].Height() &&
						main[index].Width() >= minimum.x && main[index].Height() >= minimum.y,
					"Tiny detached main controls do not share their complete button allocation");
			if (index != 0)
				Require(main[index].y1 == main[index - 1].y2 + (index == 10 ? 8 : 2),
						"Tiny detached main rail lost XML ordering, padding or its Geometry separator slot");
		}
		for (auto const& [name, control] : std::array<std::pair<char const *, GuiControl *>, 6>{
				 std::pair{"play", panel.play}, {"play-line", panel.play_line}, {"stop", panel.stop}, {"seek", panel.seek}, {"zoom", panel.zoom}, {"viewport", panel.image_scroll}})
			contained(name, control);
		auto const content = contained("video-content", panel.content);
		Require(client.x >= host_min.x && client.y >= host_min.y && content.Width() >= content_min.x && content.Height() >= content_min.y,
				"Tiny detached native host or complete content is smaller than its shared minimum");
		auto const viewport = panel.image_scroll->GetBoundsComposition()->GetGlobalBounds();
		Require(panel.visual_vector_toolbar != nullptr && panel.visual_measure_toolbar != nullptr &&
					panel.visual_vector_toolbar->GetVisible() == (mode == VideoVisualTool::VectorClip) &&
					panel.visual_measure_toolbar->GetVisible() == (mode == VideoVisualTool::Measure),
				"Tiny detached secondary tool columns do not follow the active mode");
		auto *main_scroll = toolbar_scroll(panel.visual_tools[0]);
		auto *vector_scroll = toolbar_scroll(panel.visual_vector_modes[0]);
		auto *measure_scroll = toolbar_scroll(panel.visual_measure_modes[0]);
		Require(main_scroll && main_scroll == vector_scroll && main_scroll == measure_scroll,
				"Detached tool columns do not share one standard rail scroll owner");
		auto const rail_outer = contained("rail-scroll", main_scroll);
		if (mode == VideoVisualTool::None)
			Require(rail_outer.Width() > 0 && rail_outer.Width() < 2 * main[0].Width(),
					"Idle visual rail is wider than a single primary toolbar");
		auto const main_content = main_scroll->GetContainerComposition()->GetGlobalBounds();
		auto const vector_column = local_bounds(panel.visual_vector_toolbar);
		auto const measure_column = local_bounds(panel.visual_measure_toolbar);
		Require(viewport.x1 == rail_outer.x2 + 2 && viewport.y1 == rail_outer.y1 && viewport.y2 == rail_outer.y2,
				"Detached image viewport is not adjacent to the actual shared rail allocation");
		Require(vector_column.x1 == main[0].x2 + 2 && measure_column.x1 == vector_column.x2 + 2 && measure_column.x2 == main_content.Width() &&
					main[0].x1 == 0 && vector_column.y1 == main[0].y1 && measure_column.y1 == main[0].y1 && main[0].y1 == 0 &&
					vector_column.y2 == main_content.Height() && measure_column.y2 == main_content.Height(),
				"Detached shared rail lost its exact three-column content layout");
		auto *body = main_scroll->GetContainerComposition();
		auto const view = main_scroll->GetViewSize();
		Require(main_content.Width() == view.x && main_content.Height() >= view.y && main.back().y2 <= main_content.Height() &&
					!main_scroll->GetHorizontalScroll()->GetVisible(),
				"Detached shared rail introduced horizontal clipping or lost its complete content allocation");
		if (body->GetCachedMinSize().y <= view.y)
			Require(main_content.Height() == view.y && main_scroll->GetViewPosition().y == 0 && !main_scroll->GetVerticalScroll()->GetVisible(),
					"Naturally fitting detached toolbar did not preserve its unscrolled baseline");
		bool const drag = mode == VideoVisualTool::Drag;
		Require(panel.visual_move != nullptr && panel.visual_move->GetVisible() == drag, "Tiny detached Drag subtool visibility differs from mode");
		auto const move_slot = local_bounds(panel.visual_move);
		std::array<Rect, 2> normalize_slots;
		for (std::size_t index = 0; index < panel.visual_normalize.size(); ++index) {
			auto *button = panel.visual_normalize[index];
			Require(button != nullptr && button->GetVisible() == (mode == VideoVisualTool::Scale), "Tiny detached normalize action visibility differs from Scale mode");
			normalize_slots[index] = local_bounds(button);
			if (mode == VideoVisualTool::Scale) {
				contained(index == 0 ? "normalize-x" : "normalize-y", button);
				Require(button->GetEnabled() == workspace->Video().CanNormalizeVisualScale(index == 0 ? visual_tool_scale_policy::Axis::X : visual_tool_scale_policy::Axis::Y),
						"Tiny detached Scale action lost its command state");
			}
		}
		if (drag)
			contained("move-position", panel.visual_move);
		auto const bottom_slots = std::array{move_slot, normalize_slots[0], normalize_slots[1]};
		for (std::size_t index = 0; index < bottom_slots.size(); ++index) {
			auto const bounds = bottom_slots[index];
			geometry << "bottom-slot\t" << index << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n'
					 << std::flush;
			Require(bounds.x1 == main[0].x1 && bounds.x2 == main[0].x2 && bounds.Height() == main[0].Height() &&
						(index == 0 ? bounds.y1 >= main.back().y2 + 2 : bounds.y1 == bottom_slots[index - 1].y2 + 2),
					"Tiny detached bottom action slots lost shared sizing, XML ordering or main rail separation");
		}
		Require(bottom_slots.back().y2 == main_content.Height(), "Tiny detached bottom action group is not anchored to the viewport bottom");
		if (mode == VideoVisualTool::VectorClip) {
			auto const order = std::array<std::size_t, 9>{0, 1, 8, 2, 3, 4, 5, 6, 7};
			Rect previous;
			for (std::size_t position = 0; position < order.size(); ++position) {
				auto const index = order[position];
				auto *button = panel.visual_vector_modes[index];
				auto const bounds = contained(("vector-" + std::to_string(index)).c_str(), button);
				auto const value = static_cast<aegisub::visual_vector_clip::Mode>(index);
				Require(button->GetEnabled() == workspace->Video().CanSetVisualVectorClipMode(value) &&
							button->GetSelected() == (workspace->Video().GetVisualVectorClipMode() == value) &&
							bounds.x1 == vector_column.x1 && bounds.x2 == vector_column.x2 &&
							(position == 0 ? bounds.y1 == vector_column.y1 : bounds.y1 == previous.y2 + (position == 4 || position == 7 ? 8 : 2)),
						"Tiny detached Vector subtools lost command state or XML order and separators");
				previous = bounds;
			}
		}
		if (mode == VideoVisualTool::Measure) {
			Rect previous;
			for (std::size_t index = 0; index < panel.visual_measure_modes.size(); ++index) {
				auto *button = panel.visual_measure_modes[index];
				auto const bounds = contained(index == 0 ? "measure-segment" : "measure-perspective", button);
				auto const value = static_cast<MeasureMode>(index);
				Require(button->GetEnabled() == workspace->Video().CanSetMeasureMode(value) && button->GetSelected() == (workspace->Video().GetMeasureMode() == value) &&
							bounds.x1 == measure_column.x1 && bounds.x2 == measure_column.x2 && bounds.y1 == (index == 0 ? measure_column.y1 + 6 : previous.y2 + 2),
						"Tiny detached Measure modes lost command state or XML header separator");
				previous = bounds;
			}
			for (std::size_t index = 0; index < panel.visual_measure_actions.size(); ++index) {
				auto *button = panel.visual_measure_actions[index];
				bool const visible = (index == 0) == (workspace->Video().GetMeasureMode() == MeasureMode::Segment);
				Require(button != nullptr && button->GetVisible() == visible, "Tiny detached Measure action visibility differs from its submode");
				if (visible) {
					auto const bounds = contained(("measure-action-" + std::to_string(index)).c_str(), button);
					auto const action = static_cast<MeasureAction>(index);
					Require(button->GetEnabled() == workspace->Video().CanMeasureAction(action) && button->GetSelected() == workspace->Video().MeasureActionChecked(action) &&
								bounds.x1 == measure_column.x1 && bounds.x2 == measure_column.x2 && bounds.y1 >= previous.y2 + (index == 0 ? 8 : 2),
							"Tiny detached Measure actions lost command state or their separate action group");
					previous = bounds;
				}
			}
		}
		Require(static_cast<bool>(geometry), "Could not retain tiny detached rail geometry");
		Require(clipped.empty(), "Tiny detached control is not fully visible through its actual ancestor/native-client clip: " + clipped);
	};
	Require(workspace->Video().GetVisualTool() == VideoVisualTool::None, "Fresh detached fixture did not begin in inactive visual mode");
	require_rail(VideoVisualTool::None);
	native_rail_click(panel.visual_tools[1]);
	Draw(1);
	Require(workspace->Video().GetVisualTool() == VideoVisualTool::Drag, "Tiny detached native Drag input did not select its mode");
	require_rail(VideoVisualTool::Drag);
	for (auto const& [index, mode] : std::array<std::pair<std::size_t, VideoVisualTool>, 3>{
			 std::pair{std::size_t{5}, VideoVisualTool::Scale}, {7, VideoVisualTool::VectorClip}, {8, VideoVisualTool::Measure}}) {
		native_rail_click(panel.visual_tools[index]);
		Draw(1);
		Require(workspace->Video().GetVisualTool() == mode, "Detached native mode input did not select its intended tool");
		require_rail(mode);
	}
	native_rail_click(panel.visual_tools[0]);
	Draw(1);
	Require(workspace->Video().GetVisualTool() == VideoVisualTool::Cross && document.Revision() == revision && document.SelectedRows() == selected &&
				workspace->Video().Snapshot().source_generation == source.source_generation,
			"Tiny detached mode input did not select Cross without changing document or source ownership");
	require_rail(VideoVisualTool::Cross);
	{
		auto *rail = toolbar_scroll(panel.visual_tools[0]);
		Require(rail, "Small-icon toolbar lacks its native scroll owner");
		auto *icon_size = OPT_SET("App/Toolbar Icon Size");
		auto const original_size = icon_size->GetInt();
		auto const short_client = owner.GetClientSize();
		auto restore_icons = agi::make_scope_exit([&] { icon_size->SetInt(original_size); });
		auto settle = [&] {
			owner.ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(owner, smoke::RequireIsolatedKeyDesktop, rail_deadline);
			owner.ForceCalculateSizeImmediately();
		};
		auto horizontal_layout = [&] {
			return std::pair{rail->GetBoundsComposition()->GetGlobalBounds().Width(), panel.display->GetBoundsComposition()->GetGlobalBounds().x1};
		};
		icon_size->SetInt(8);
		owner.SetClientSize(Size(short_client.x, 640));
		settle();
		auto const tall_client = owner.GetClientSize();
		auto const tall = horizontal_layout();
		Require(tall_client.x == short_client.x && tall_client.y > short_client.y && !rail->GetVerticalScroll()->GetVisible(),
				"Tall detached video did not fit the eight-DIP icon rail at the same width");
		owner.SetClientSize(short_client);
		settle();
		auto const short_layout = horizontal_layout();
		auto const hwnd = windows::GetWindowsForm(owner.GetNativeWindow())->GetWindowHandle();
		geometry << "small-icons\tdpi=" << GetDpiForWindow(hwnd) << "\tclient=" << owner.GetClientSize().x << ',' << owner.GetClientSize().y
				 << "\ttall_width=" << tall.first << "\tshort_width=" << short_layout.first << "\ttall_canvas_x=" << tall.second
				 << "\tshort_canvas_x=" << short_layout.second << "\tvertical=" << rail->GetVerticalScroll()->GetVisible() << '\n'
				 << std::flush;
		Require(owner.GetClientSize() == short_client && rail->GetVerticalScroll()->GetVisible() && tall == short_layout,
				"Vertical scrolling shifted the eight-DIP detached rail or canvas");
		require_rail(VideoVisualTool::Cross);
	}
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	auto native_handle = native->GetWindowHandle();
	auto retained_timers = timers;
	workspace.reset();
	queue.Flush();
	retained_timers->Fire();
	Require(!IsWindow(native_handle) && std::ranges::all_of(retained_timers->states, [](auto const& state) { return !state->running; }),
			"Workspace shutdown left its detached native host or playback callback alive");
	decode->WaitRetired();
	Pass("PlaybackDetachedVideoRetainsSessionRoutesNativeInputAndDocksOnClose");
}

void PlaybackSmoke::SteadyClockAndBoundaries() {
	for (bool vfr : {false, true}) {
		ResetHost(false, vfr);
		auto first = Draw(0);
		Click(workspace->Video().GetButton(VideoAction::Play));
		timers->Fire();
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && !workspace->Playback().Snapshot().audio_clock && player->Starts() == 0,
				"No-audio playback did not use an explicit steady-clock fallback");
		auto started = now;
		if (vfr) {
			now = started + std::chrono::milliseconds(99);
			timers->Fire();
			WaitFrame(1);
			Draw(1);
			now = started + std::chrono::milliseconds(100);
			timers->Fire();
			WaitFrame(2);
			Draw(2);
			now = started + std::chrono::milliseconds(759);
			timers->Fire();
			WaitFrame(6);
			Draw(6);
			now = started + std::chrono::milliseconds(760);
			timers->Fire();
			WaitFrame(7);
			Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing, "VFR playback stopped at the beginning of its last source frame");
			Draw(7);
			now = started + std::chrono::milliseconds(870);
		}
		else {
			now = started + std::chrono::milliseconds(199);
			timers->Fire();
			WaitFrame(4);
			Draw(4);
			now = started + std::chrono::milliseconds(320);
		}
		timers->Fire();
		WaitFrame(7);
		Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Finishing, "Source end did not enter the final-draw gate");
		auto last = Draw(7);
		timers->Fire();
		Require(last != first && workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && player->Starts() == 0 && workspace->Video().Snapshot().displayed_frame == 7,
				"CFR/VFR source-end playback did not retain distinct final pixels without audio");
	}
	Pass("PlaybackSteadyClockHonorsCfrVfrBoundariesAndDistinctFinalPixels");
}

void PlaybackSmoke::CombinedInvalidationAndErrors() {
	ResetHost(false);
	Draw(0);
	auto gate = decode->Block(2);
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	auto calls = decode->Calls().size();
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	now += std::chrono::milliseconds(80);
	timers->Fire();
	gate->WaitEntered();
	for (int i = 0; i < 200; ++i) {
		workspace->Video().GetSeekBar()->SetPosition(3 + (i % 5));
	}
	workspace->Video().GetSeekBar()->SetPosition(7);
	Require(decode->Calls().size() == calls + 1 && workspace->Playback().Snapshot().phase == PlaybackPhase::WaitingForVideo,
			"Internal seek-control burst queued unbounded decodes or bypassed its first-draw gate");
	gate->Release();
	WaitFrame(7);
	Draw(7);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Playing && decode->Calls().size() <= calls + 2,
			"The latest internal seek target did not resume with bounded decoding");
	Click(workspace->Video().GetButton(VideoAction::Stop));
	auto stopped_pixels = Draw(7);
	now += std::chrono::seconds(1);
	timers->Fire();
	queue.Flush();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && Draw(7) == stopped_pixels,
			"Stopped transport advanced through a stale timer or retained desired target");
	std::ofstream("playback-trace.txt", std::ios::app) << "minimum-size-check\n";
	// Match main's logical minimum and let GacUI apply DPI/nonclient limits.
	window->SetBounds(window->GetLocation(), Size(1040, 740));
	auto native_minimum = window->GetNativeWindow()->GetBounds().GetSize();
	std::ofstream("playback-trace.txt", std::ios::app) << "minimum-native=" << native_minimum.x.value << 'x' << native_minimum.y.value << '\n';
	window->ForceCalculateSizeImmediately();
	Draw(7);
	Require(workspace->Video().GetProviderChoice() == nullptr && workspace->Audio().GetProviderChoice() == nullptr, "Workspace unexpectedly exposes a diagnostic media provider selector");
	std::vector<GuiControl *> controls{workspace->Video().GetSeekBar(), workspace->Audio().GetVolumeBar(),
									   workspace->Editor().GetStartEditor(), workspace->Editor().GetEndEditor(), workspace->Editor().GetTextEditor()};
	for (auto action : {VideoAction::Open, VideoAction::Previous, VideoAction::Next, VideoAction::Close, VideoAction::CancelOpen, VideoAction::Play, VideoAction::PlayLine, VideoAction::Stop}) {
		controls.push_back(workspace->Video().GetButton(action));
	}
	for (auto action : {AudioAction::Open, AudioAction::PlayLine, AudioAction::Stop, AudioAction::Close, AudioAction::CancelOpen, AudioAction::PlaySelection, AudioAction::ZoomIn, AudioAction::ZoomOut, AudioAction::FitLine, AudioAction::PanLeft, AudioAction::PanRight}) {
		controls.push_back(workspace->Audio().GetButton(action));
	}
	for (auto action : {EditorAction::Open, EditorAction::Save, EditorAction::SaveAs, EditorAction::Undo, EditorAction::Redo, EditorAction::Apply, EditorAction::Discard, EditorAction::CancelLoad, EditorAction::SnapStart, EditorAction::SnapEnd}) {
		controls.push_back(workspace->Editor().GetButton(action));
	}
	auto client = window->GetContainerComposition()->GetGlobalBounds();
	std::ofstream layout_log("playback-layout.txt");
	layout_log << "client=" << client.x1 << ',' << client.y1 << ',' << client.x2 << ',' << client.y2 << '\n';
	std::vector<std::pair<Rect, std::string>> rectangles;
	for (auto *control : controls) {
		// A collapsed media mount hides descendants without changing each control's flag.
		if (control->GetRelatedControlHost() != window.get() || !control->GetBoundsComposition()->GetEventuallyVisible()) {
			continue;
		}
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto text = vl::wtou8(control->GetText());
		auto label = std::to_string(rectangles.size()) + " " + typeid(*control).name() + " text=" +
					 std::string(reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length()));
		layout_log << label << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n'
				   << std::flush;
		rectangles.emplace_back(bounds, std::move(label));
	}
	for (std::size_t current = 0; current < rectangles.size(); ++current) {
		auto const& [bounds, label] = rectangles[current];
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= client.x1 && bounds.y1 >= client.y1 && bounds.x2 <= client.x2 && bounds.y2 <= client.y2,
				"A playback control was clipped outside the minimum-size client layout");
		for (std::size_t index = 0; index < current; ++index) {
			auto const& [previous, previous_label] = rectangles[index];
			bool const separated = std::max(bounds.x1, previous.x1) >= std::min(bounds.x2, previous.x2) ||
								   std::max(bounds.y1, previous.y1) >= std::min(bounds.y2, previous.y2);
			if (!separated) {
				layout_log << "OVERLAP " << previous_label << " WITH " << label << '\n'
						   << std::flush;
				std::string message = "Interactive controls overlapped at minimum playback window size: ";
				message.append(previous_label).append(" WITH ").append(label);
				throw std::runtime_error(message);
			}
		}
	}

	ResetHost(true);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	dialogs->path = "replacement.video";
	Click(workspace->Video().GetButton(VideoAction::Open));
	queue.Until([&] { return workspace->Video().Snapshot().path == "replacement.video" && !workspace->Video().Snapshot().frame_pending && !workspace->Video().Snapshot().subtitles_pending; });
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Stopped && workspace->Audio().Snapshot().playback_id == 0,
			"Opening replacement video retained the old combined playback clock");
	Draw(workspace->Video().Snapshot().displayed_frame);

	ResetHost(true);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	player->error = true;
	queue.Until([&] { return !workspace->Audio().Snapshot().error.empty(); });
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Error && workspace->Playback().Snapshot().error.find("controlled playback output failure") != std::string::npos && workspace->Video().Snapshot().displayed_frame == 0,
			"Loaded audio failure silently fell back to a video clock");

	ResetHost(true);
	Draw(0);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	now = workspace->Audio().Snapshot().position_sampled_at;
	timers->Fire();
	auto *native = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	phase = "CombinedInvalidationAndErrors: destroy native owner";
	Require(GetWindowThreadProcessId(native, nullptr) == GetCurrentThreadId() && DestroyWindow(native) != 0,
			"Could not destroy the owned isolated playback surface's native window");
	bool rejected = false;
	workspace->Video().RequestPlaybackFrame(1);
	try {
		queue.Until([&] { return !workspace->Video().Snapshot().frame_pending; });
	}
	catch (std::runtime_error const& error) {
		rejected = std::string_view(error.what()).find("native owner") != std::string_view::npos;
		if (!rejected) {
			throw;
		}
	}
	Require(rejected && workspace->Video().DebugSurfaceSnapshot().failed, "An upload into a destroyed native owner did not mark terminal presentation failure");
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Error && workspace->Playback().Snapshot().error.find("presentation") != std::string::npos && workspace->Audio().Snapshot().playback_id == 0,
			"Terminal surface failure allowed the audible clock to continue over a frozen image");
	queue.Until([&] { auto const& state = workspace->Audio().Snapshot(); return !state.playing && !state.stopping; });
	queue.Flush();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (workspace->Audio().UsesSkiaAudio()) {
		auto display = workspace->Audio().SkiaView()->DebugSnapshot();
		auto const& content = workspace->Audio().ContentData();
		Require(display.surface.failed && display.error.find("native owner") != std::string::npos && !content.pending && content.request_id == 0 && !workspace->Audio().Snapshot().playing && workspace->Audio().Snapshot().playback_id == 0,
				"Destroyed native audio owner did not publish terminal display failure, cancel content and stop playback");
	}
#endif
	phase = "CombinedInvalidationAndErrors: after destroyed-owner stop";

	ResetHost(false);
	Draw(0);
	decode->Fail(2);
	Click(workspace->Video().GetButton(VideoAction::Play));
	timers->Fire();
	now += std::chrono::milliseconds(80);
	timers->Fire();
	queue.Until([&] { return !workspace->Video().Snapshot().last_frame_error.empty(); });
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Error && workspace->Playback().Snapshot().error.find("controlled playback decode failure") != std::string::npos,
			"Video decode failure did not stop the combined transport");

	ResetHost(false);
	workspace->Playback().PlayRange(80, 240);
	WaitFrame(2);
	Require(!workspace->Video().IsCurrentFrameDrawn(), "Timeout test accidentally acknowledged its first draw");
	now += std::chrono::seconds(11);
	timers->Fire();
	Require(workspace->Playback().Snapshot().phase == PlaybackPhase::Error && workspace->Playback().Snapshot().error.find("video draw") != std::string::npos && player->Starts() == 0,
			"First-draw timeout started output or silently fell back");
	workspace->Video().Seek(5);
	queue.WaitForPost();
	auto retained_timers = timers;
	workspace.reset();
	queue.Flush();
	retained_timers->Fire();
	Require(std::ranges::all_of(retained_timers->states, [](auto const& state) { return !state->running; }), "Destroyed playback retained an active timer");
	Pass("PlaybackControlsBoundSeekBurstsAndInvalidateStopReplacementErrorAndShutdown");
}

void PlaybackSmoke::Run() {
	Require(static_cast<bool>(report), "Could not create playback smoke report");
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { ReportError(error); });
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Could not initialize playback runtime: " + error);
	// Playback scenarios choose their audio source explicitly; linked-open behavior is covered by media_workflow.
	OPT_SET("Video/Open Audio")->SetBool(false);
	std::ofstream subtitles("playback.ass", std::ios::binary);
	subtitles << "[Script Info]\nScriptType: v4.00+\n[Events]\nDialogue: 0,0:00:00.08,0:00:00.24,Default,,0,0,0,,\n";
	Require(static_cast<bool>(subtitles), "Could not write playback line fixture");
	subtitles.close();
	document.Load("playback.ass");
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([this, &driver] {
		try {
			phase = "SessionCoalescing";
			SessionCoalescing();
			phase = "SessionInvalidation";
			SessionInvalidation();
			phase = "AudioIdentity";
			AudioIdentity();
			phase = "FirstFrameAndAudioStartGate";
			FirstFrameAndAudioStartGate();
			phase = "AudioClockAndStop";
			AudioClockAndStop();
			phase = "MotionAnalyzeRetiresAudioClock";
			MotionAnalyzeRetiresAudioClock();
			phase = "DetachedVideoLifecycle";
			DetachedVideoLifecycle();
			phase = "SteadyClockAndBoundaries";
			SteadyClockAndBoundaries();
			phase = "CombinedInvalidationAndErrors";
			CombinedInvalidationAndErrors();
			Require(errors.empty(), "The real playback surface or workspace emitted an unexpected error: " + (errors.empty() ? std::string{} : errors.front()));
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			loader.CancelAndWait();
			workspace.reset();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Playback smoke closed before checks finished");
	report << "STATUS passed\n"
		   << std::flush;
}

} // namespace

void GuiMain() {
	try {
		PlaybackSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("playback-result.txt", std::ios::app) << "STATUS failed\n"
															<< Describe(std::current_exception()) << '\n';
	}
}
