#include "app_runtime.h"
#include "audio_provider_factory.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "ui/gacui/audio_session.h"
#include "ui/gacui/audio_window.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>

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
#include <limits>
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

using aegisub::gacui::AudioAction;
using aegisub::gacui::AudioClipExportStatus;
using aegisub::gacui::AudioSession;
using aegisub::gacui::AudioSessionCallbacks;
using aegisub::gacui::AudioSessionPlayerFactory;
using aegisub::gacui::AudioSessionSnapshot;
using aegisub::gacui::EditorAction;
using aegisub::media_open::MediaOpenRequest;
using aegisub::media_open::OpenStatus;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
std::thread::id smoke_ui_thread;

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
		return "Unexpected audio smoke exception";
	}
}

template <class Action>
void RequireInvalid(Action&& action) {
	bool rejected = false;
	try {
		action();
	}
	catch (agi::InvalidInputException const&) {
		rejected = true;
	}
	Require(rejected, "An invalid audio request was not rejected before worker playback");
}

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
		bool ready = changed.wait_until(lock, stop, std::chrono::steady_clock::now() + std::chrono::seconds(10), [&] { return released; });
		Require(ready || stop.stop_requested(), "The controlled audio gate exceeded its finite deadline");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }), "Audio work did not enter its controlled gate");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
};

int16_t Sample(std::int64_t index) { return static_cast<int16_t>(((index % 31) * 300) - 4500); }

struct SourceState {
	std::atomic<bool> alive = false;
	std::atomic<std::atomic<std::int64_t> *> frontier = nullptr;
	std::atomic<bool> wrong_thread = false;
	std::shared_ptr<Gate> read_gate;
	std::atomic<bool> fail_reads = false;
	std::thread::id ui_thread = smoke_ui_thread;
};

class ScriptedSource final : public agi::AudioProvider {
	std::shared_ptr<SourceState> state;
	bool needs_cache;

	void FillBuffer(void *destination, int64_t start, int64_t count) const override {
		if (std::this_thread::get_id() == state->ui_thread) {
			state->wrong_thread = true;
		}
		if (state->read_gate)
			state->read_gate->Enter();
		if (state->fail_reads)
			throw agi::AudioDecodeError("Controlled clip read failure");
		auto *samples = static_cast<int16_t *>(destination);
		for (std::int64_t i = 0; i < count; ++i) {
			samples[i] = Sample(start + i);
		}
	}

	public:
	ScriptedSource(std::shared_ptr<SourceState> state, int rate = 1000, int64_t ready = 1000, bool cache = false)
		: state(std::move(state)), needs_cache(cache) {
		channels = 1;
		num_samples = rate;
		sample_rate = rate;
		bytes_per_sample = 2;
		decoded_samples = ready;
		this->state->alive = true;
		this->state->frontier = &decoded_samples;
	}
	~ScriptedSource() override {
		if (std::this_thread::get_id() == state->ui_thread) {
			state->wrong_thread = true;
		}
		state->frontier = nullptr;
		state->alive = false;
	}
	[[nodiscard]] bool NeedsCache() const override { return needs_cache; }
	[[nodiscard]] agi::AudioProviderMemoryStats GetMemoryStats() const override { return BuildMemoryStats("ScriptedAudio", "scripted"); }
	[[nodiscard]] std::shared_ptr<SourceState> State() const { return state; }
};

// AudioProviderCreate requires this exact by-value callback signature.
// NOLINTNEXTLINE(performance-unnecessary-value-param)
std::unique_ptr<agi::AudioProvider> CacheSource(agi::fs::path const& path, agi::BackgroundRunner *, std::shared_ptr<agi::SingleChoiceInteractionSink>) {
	if (path != "cache.audio") {
		return {};
	}
	return std::make_unique<ScriptedSource>(std::make_shared<SourceState>(), 48000, 48000, true);
}

struct Playback {
	std::int64_t start;
	std::int64_t count;
	int16_t first;
	int16_t last;
};

struct PlayerRecord {
	std::mutex mutex;
	std::condition_variable changed;
	std::vector<Playback> plays;
	std::vector<std::int64_t> end_updates;
	std::shared_ptr<Gate> gate;
	std::thread::id ui_thread = std::this_thread::get_id();
	std::atomic<bool> finish = false;
	std::atomic<bool> query_failure = false;
	std::atomic<bool> throw_stop_once = false;
	bool wrong_thread = false;
	bool wrong_destruction_order = false;
	bool destroyed_playing = false;
	int created = 0;
	int destroyed = 0;
	int cancelled_starts = 0;
	int stops = 0;
	int stop_failures = 0;
	double volume = -1;

	std::vector<Playback> Plays() {
		std::scoped_lock lock(mutex);
		return plays;
	}
	void WaitForPhysicalStart(std::size_t count) {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return plays.size() >= count; }),
				"The fake player did not reach its physical-start boundary before the deadline");
	}
	void SetGate(std::shared_ptr<Gate> value) {
		std::scoped_lock lock(mutex);
		gate = std::move(value);
	}
	void CheckComplete() {
		std::scoped_lock lock(mutex);
		Require(created > 0 && created == destroyed && !wrong_thread && !wrong_destruction_order && !destroyed_playing,
				"Audio player creation, operations or destruction violated worker ownership/lifetime ordering");
	}
};

class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerRecord> record;
	std::shared_ptr<SourceState> source_state;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	std::int64_t current = 0;
	std::int64_t end = 0;

	void CheckThread() {
		std::scoped_lock lock(record->mutex);
		if (std::this_thread::get_id() == record->ui_thread || std::this_thread::get_id() != owner) {
			record->wrong_thread = true;
		}
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerRecord> record)
		: AudioPlayer(provider), record(std::move(record)) {
		CheckThread();
		if (auto *source = dynamic_cast<ScriptedSource *>(provider)) {
			source_state = source->State();
		}
		std::scoped_lock lock(this->record->mutex);
		++this->record->created;
	}
	~SilentPlayer() override {
		CheckThread();
		std::scoped_lock lock(record->mutex);
		record->wrong_destruction_order |= source_state && !source_state->alive.load();
		record->destroyed_playing |= playing;
		++record->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("The host used an uncancellable audio start"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		std::shared_ptr<Gate> gate;
		{
			std::scoped_lock lock(record->mutex);
			gate = record->gate;
		}
		if (gate) {
			gate->Enter(stop);
		}
		if (stop.stop_requested()) {
			std::scoped_lock lock(record->mutex);
			++record->cancelled_starts;
			return;
		}
		Playback result{.start = start, .count = count, .first = 0, .last = 0};
		Require(count > 0, "The audio session attempted to play an empty sample range");
		provider->GetAudioChecked(&result.first, start, 1);
		provider->GetAudioChecked(&result.last, start + count - 1, 1);
		current = start;
		end = start + count;
		playing = true;
		std::scoped_lock lock(record->mutex);
		record->plays.push_back(result);
		record->changed.notify_all();
	}
	void Stop() override {
		CheckThread();
		if (record->throw_stop_once.exchange(false)) {
			std::scoped_lock lock(record->mutex);
			++record->stop_failures;
			throw AudioPlayerOpenError("controlled stop failure");
		}
		playing = false;
		std::scoped_lock lock(record->mutex);
		++record->stops;
	}
	bool IsPlaying() override {
		CheckThread();
		if (record->finish.exchange(false)) {
			playing = false;
			current = end;
		}
		return playing;
	}
	void SetVolume(double value) override {
		CheckThread();
		std::scoped_lock lock(record->mutex);
		record->volume = value;
	}
	int64_t GetEndPosition() override {
		CheckThread();
		return end;
	}
	int64_t GetCurrentPosition() override {
		CheckThread();
		return current;
	}
	void SetEndPosition(int64_t value) override {
		CheckThread();
		end = value;
		std::scoped_lock lock(record->mutex);
		record->end_updates.push_back(value);
	}
	void CheckPlaybackError() override {
		CheckThread();
		if (record->query_failure) {
			throw AudioPlayerOpenError("controlled device query failure");
		}
	}
};

AudioSessionPlayerFactory PlayerFactory(std::shared_ptr<PlayerRecord> record) {
	return [record = std::move(record)](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source, record); };
}

struct Observer {
	std::thread::id ui_thread = std::this_thread::get_id();
	std::vector<AudioSessionSnapshot> states;
	std::vector<std::string> errors;
	std::vector<agi::SingleChoiceInteractionRequest> choices;
	std::function<void(std::optional<int>)> reply;
	void CheckThread() const { Require(std::this_thread::get_id() == ui_thread && agi::dispatch::IsMainThread(), "An audio callback ran off the UI thread"); }
	AudioSessionCallbacks Callbacks() {
		return {
			.on_state_changed = [this](AudioSessionSnapshot const& state) { CheckThread(); states.push_back(state); },
			.on_error = [this](std::string const& error) { CheckThread(); errors.push_back(error); },
			.on_choice = [this](agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> respond) {
				CheckThread(); choices.push_back(request); reply = std::move(respond); }};
	}
};

void U16(std::ostream& out, std::uint16_t value) {
	out.put(static_cast<char>(value));
	out.put(static_cast<char>(value >> 8));
}
void U32(std::ostream& out, std::uint32_t value) {
	U16(out, static_cast<std::uint16_t>(value));
	U16(out, static_cast<std::uint16_t>(value >> 16));
}

void WriteFixtures() {
	std::ofstream cache("cache.audio", std::ios::binary);
	cache << "SmokeCacheSource fixture";
	Require(static_cast<bool>(cache), "Could not write the provider cache-policy fixture");
	std::ofstream wave("audio.wav", std::ios::binary);
	wave << "RIFF";
	U32(wave, 36 + (48000 * 2));
	wave << "WAVEfmt ";
	U32(wave, 16);
	U16(wave, 1);
	U16(wave, 1);
	U32(wave, 48000);
	U32(wave, 96000);
	U16(wave, 2);
	U16(wave, 16);
	wave << "data";
	U32(wave, 48000 * 2);
	for (int i = 0; i < 48000; ++i) {
		U16(wave, static_cast<std::uint16_t>(Sample(i)));
	}
	Require(static_cast<bool>(wave), "Could not write the deterministic PCM WAVE");
	std::ofstream ass("audio.ass", std::ios::binary);
	ass << "[Script Info]\nScriptType: v4.00+\n[Events]\n"
		   "Dialogue: 0,0:00:00.02,0:00:00.07,Default,,0,0,0,,first audio line\n"
		   "Dialogue: 0,0:00:00.20,0:00:00.30,Default,,0,0,0,,second audio line\n"
		   "Dialogue: 0,0:00:00.05,0:00:00.15,Default,,0,0,0,,third audio line\n";
	Require(static_cast<bool>(ass), "Could not write the applied audio-range subtitle fixture");
}

class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	agi::fs::path save_path;
	std::function<void()> on_save;
	int save_requests = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected audio multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(request.default_extension == "wav" && request.prompt_overwrite, "The clip dialog lost its WAV/overwrite contract");
		++save_requests;
		if (on_save) on_save();
		return save_path;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected audio directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected audio discard prompt"); }
};

class AudioSmoke {
	std::ofstream report{"audio-result.txt"};
	MainQueue queue;
	AppRuntime runtime;

	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void WaitOpened(AudioSession& session, agi::fs::path const& path) {
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().loaded && session.Snapshot().path == path && session.Snapshot().last_open.opened,
				"The audio session did not accept the requested source: " + session.Snapshot().last_open.error);
	}
	void Stop(AudioSession& session) {
		session.Stop();
		queue.Until([&] { auto const& state = session.Snapshot(); return !state.playing && !state.starting && !state.stopping; });
	}
	void Play(AudioSession& session, std::int64_t begin, std::int64_t end) {
		auto id = session.PlayRange(begin, end);
		queue.Until([&] { return !session.Snapshot().starting && (session.Snapshot().playing || !session.Snapshot().error.empty()); });
		Require(session.Snapshot().playing && session.Snapshot().playback_id == id, "Audio playback was rejected unexpectedly: " + session.Snapshot().error);
	}
	static void CheckPlayback(Playback const& play, std::int64_t start, std::int64_t count) {
		Require(play.start == start && play.count == count && play.first == Sample(start) && play.last == Sample(start + count - 1),
				"The fake player received an incorrect range or decoded PCM samples");
	}

	void ProviderAndCachePolicy();
	void OpenTransitions();
	void ChoiceCancellation();
	void RangesAndCacheReadiness();
	void PendingStarts();
	void DynamicSelectionEnd();
	void Lifetime();
	void ClipExports();
	void WindowControls();

	public:
	~AudioSmoke() {
		queue.Flush();
		runtime.Shutdown();
	}
	void Run() {
		Require(static_cast<bool>(report), "Could not create the audio smoke report");
		smoke_ui_thread = std::this_thread::get_id();
		WriteFixtures();
		RegisterAudioProviderFactory({.name = "SmokeCacheSource", .create = CacheSource, .is_available = nullptr, .availability_error = nullptr, .hidden = false});
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([](std::exception_ptr const& error) { std::rethrow_exception(error); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Could not initialize the audio runtime: " + error);
		ProviderAndCachePolicy();
		OpenTransitions();
		ChoiceCancellation();
		RangesAndCacheReadiness();
		DynamicSelectionEnd();
		PendingStarts();
		Lifetime();
		ClipExports();
		WindowControls();
		report << "STATUS passed\n"
			   << std::flush;
	}
};

void AudioSmoke::ProviderAndCachePolicy() {
	OPT_SET("Audio/Provider")->SetString("FFmpegSource");
	OPT_SET("Audio/Cache/Type")->SetInt(1);
	{
		Observer observer;
		auto record = std::make_shared<PlayerRecord>();
		AudioSession session(observer.Callbacks(), {}, PlayerFactory(record));
		session.Open("audio.wav", "PCM");
		WaitOpened(session, "audio.wav");
		auto const& state = session.Snapshot();
		Require(state.selected_provider == "PCM" && state.last_open.provider_report.preferred_provider == "PCM" && state.last_open.provider_report.selected_provider == "PCM" && state.storage_kind == "mapped" && state.sample_rate == 48000 && state.total_samples == 48000 && state.decoded_samples == 48000,
				"The real PCM provider, preference report, metadata or no-cache policy was lost");
		Play(session, 10, 20);
		CheckPlayback(record->Plays().back(), 480, 480);
		Stop(session);
		session.Shutdown();
		record->CheckComplete();
	}
	for (auto [mode, storage] : std::array<std::pair<int, char const *>, 3>{{{0, "scripted"}, {1, "memory"}, {2, "disk"}}}) {
		OPT_SET("Audio/Cache/Type")->SetInt(mode);
		Observer observer;
		auto record = std::make_shared<PlayerRecord>();
		AudioSession session(observer.Callbacks(), {}, PlayerFactory(record));
		session.Open("cache.audio", "SmokeCacheSource");
		WaitOpened(session, "cache.audio");
		queue.Until([&] { return session.Snapshot().decoded_samples == session.Snapshot().total_samples; });
		Require(session.Snapshot().selected_provider == "SmokeCacheSource" && session.Snapshot().last_open.provider_report.preferred_provider == "SmokeCacheSource" && session.Snapshot().last_open.provider_report.selected_provider == "SmokeCacheSource" && session.Snapshot().storage_kind == storage && OPT_GET("Audio/Provider")->GetString() == "FFmpegSource",
				"Explicit provider selection bypassed the existing cache policy or mutated global preference");
		Play(session, 15, 25);
		CheckPlayback(record->Plays().back(), 720, 480);
		Stop(session);
		session.Shutdown();
		record->CheckComplete();
	}
	OPT_SET("Audio/Cache/Type")->SetInt(0);
	Pass("AudioSessionSelectsPcmAndPreservesConfiguredCachePolicy");
}

void AudioSmoke::OpenTransitions() {
	Observer observer;
	auto record = std::make_shared<PlayerRecord>();
	auto cancel_gate = std::make_shared<Gate>();
	auto replace_gate = std::make_shared<Gate>();
	auto queued_gate = std::make_shared<Gate>();
	std::atomic<bool> saw_cancellation = false;
	AudioSession session(observer.Callbacks(), [&](MediaOpenRequest const& request, agi::BackgroundRunner *runner, agi::NotificationSink&, std::shared_ptr<agi::SingleChoiceInteractionSink> const&) -> std::unique_ptr<agi::AudioProvider> {
		Require(std::this_thread::get_id() != observer.ui_thread, "Audio provider opening blocked the UI thread");
		if (request.path == "cancel.audio") {
			runner->Run([&](agi::ProgressSink* progress) {
				progress->SetTitle("Indexing controlled audio");
				progress->SetMessage("Three of eight blocks");
				progress->SetProgress(3, 8);
				cancel_gate->Enter();
				saw_cancellation = progress->IsCancelled();
				throw agi::UserCancelException("controlled audio cancellation");
			});
		}
		if (request.path == "superseded.audio") { replace_gate->Enter(); }
		if (request.path == "queued-cancel.audio") { queued_gate->Enter(); }
		if (request.path == "failed.audio") { throw agi::AudioProviderError("controlled audio open failure"); }
		return std::make_unique<ScriptedSource>(std::make_shared<SourceState>()); }, PlayerFactory(record));
	auto release = agi::make_scope_exit([&] { cancel_gate->Release(); replace_gate->Release(); queued_gate->Release(); });
	session.Open("accepted.audio");
	WaitOpened(session, "accepted.audio");
	session.Open("cancel.audio");
	cancel_gate->WaitEntered();
	queue.Until([&] { return session.Snapshot().progress.fraction == 0.375; });
	Require(session.Snapshot().loaded && session.Snapshot().path == "accepted.audio" && session.Snapshot().progress.title == "Indexing controlled audio" && session.Snapshot().progress.message == "Three of eight blocks", "Audio progress replaced the accepted source or lost details");
	session.CancelOpen();
	cancel_gate->Release();
	Require(session.Snapshot().last_open.status == OpenStatus::Cancelled && session.Snapshot().path == "accepted.audio",
			"Audio cancellation did not immediately preserve the accepted source");
	session.Open("failed.audio");
	queue.Until([&] { return !session.Snapshot().opening; });
	Require(saw_cancellation && !session.Snapshot().last_open.opened && session.Snapshot().path == "accepted.audio" && session.Snapshot().last_open.error.find("controlled audio open failure") != std::string::npos,
			"Cancelled/failed replacement lost the old source or the actual open error");
	Play(session, 5, 15);
	CheckPlayback(record->Plays().back(), 5, 10);
	record->throw_stop_once = true;
	session.Open("stop-error-replacement.audio");
	WaitOpened(session, "stop-error-replacement.audio");
	Require(session.Snapshot().error.empty(), "A successful replacement retained the superseded output's Stop error");
	{
		std::scoped_lock lock(record->mutex);
		Require(record->stop_failures == 1, "The replacement test did not exercise its injected Stop failure");
	}
	Play(session, 0, 10);
	CheckPlayback(record->Plays().back(), 0, 10);
	Stop(session);
	session.Open("superseded.audio");
	replace_gate->WaitEntered();
	session.Open("latest.audio");
	replace_gate->Release();
	WaitOpened(session, "latest.audio");
	Require(std::ranges::none_of(observer.states, [](auto const& state) { return state.loaded && state.path == "superseded.audio"; }),
			"A superseded audio source was briefly published");
	queue.Flush();
	session.Open("queued-cancel.audio");
	queued_gate->WaitEntered();
	queue.Flush();
	queued_gate->Release();
	queue.WaitForPost();
	session.CancelOpen();
	queue.Flush();
	Require(session.Snapshot().path == "latest.audio" && session.Snapshot().last_open.status == OpenStatus::Cancelled,
			"An already posted audio-open result defeated cancellation");
	session.Shutdown();
	record->CheckComplete();
	Pass("AudioSessionPreservesAcceptedSourceAcrossOpenFailureCancellationAndSupersession");
}

void AudioSmoke::ChoiceCancellation() {
	Observer observer;
	auto record = std::make_shared<PlayerRecord>();
	AudioSession session(observer.Callbacks(), [](MediaOpenRequest const&, agi::BackgroundRunner *, agi::NotificationSink&, std::shared_ptr<agi::SingleChoiceInteractionSink> const& choices) {
		agi::SingleChoiceInteractionRequest request;
		request.title = "Select audio track";
		request.choices = {"Track 0", "Track 1"};
		request.default_choice = 1;
		auto selected = choices->RequestSingleChoice(request);
		if (!selected) { throw agi::UserCancelException("audio choice cancelled"); }
		Require(*selected == 1, "The chosen audio track did not reach the provider");
		return std::make_unique<ScriptedSource>(std::make_shared<SourceState>()); }, PlayerFactory(record));
	session.Open("choice.audio");
	queue.Until([&] { return observer.choices.size() == 1; });
	Require(observer.choices.back().choices == std::vector<std::string>({"Track 0", "Track 1"}) && observer.choices.back().default_choice == 1,
			"The audio UI choice lost track options or default selection");
	observer.reply(1);
	WaitOpened(session, "choice.audio");
	session.Open("cancel-choice.audio");
	queue.Until([&] { return observer.choices.size() == 2; });
	auto late = observer.reply;
	session.CancelOpen();
	session.Open("shutdown-choice.audio");
	queue.Until([&] { return observer.choices.size() == 3; });
	Require(session.Snapshot().path == "choice.audio", "Unanswered audio choices discarded the accepted source");
	auto unanswered = observer.reply;
	auto calls = observer.states.size() + observer.errors.size() + observer.choices.size();
	session.Shutdown();
	queue.Flush();
	late(0);
	late(1);
	unanswered(1);
	queue.Flush();
	Require(observer.states.size() + observer.errors.size() + observer.choices.size() == calls,
			"Audio shutdown needed a choice reply or permitted late callbacks");
	record->CheckComplete();
	Pass("AudioSessionMarshalsTrackChoiceAndCancelsWithoutUiReply");
}

void AudioSmoke::RangesAndCacheReadiness() {
	Observer observer;
	auto record = std::make_shared<PlayerRecord>();
	auto source = std::make_shared<SourceState>();
	AudioSession session(observer.Callbacks(), [source](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(source, 1000, 250); }, PlayerFactory(record));
	RequireInvalid([&] { session.PlayRange(0, 10); });
	session.Open("partial.audio");
	WaitOpened(session, "partial.audio");
	session.PlayRange(0, 500);
	queue.Until([&] { return !session.Snapshot().starting && !session.Snapshot().error.empty(); });
	Require(!session.Snapshot().playing && record->Plays().empty() && session.Snapshot().decoded_samples == 250,
			"An uncached audio range was started or disguised as cached silence");
	Require(source->frontier.load() != nullptr, "The accepted audio cache frontier disappeared");
	source->frontier.load()->store(1000);
	queue.Until([&] { return session.Snapshot().decoded_samples == 1000; });
	Play(session, 0, std::numeric_limits<int>::max());
	CheckPlayback(record->Plays().back(), 0, 1000);
	Require(session.Snapshot().range_start_sample == 0 && session.Snapshot().range_end_sample == 1000,
			"Audio range snapshots did not reflect safe source-bound clamping");
	Stop(session);
	for (auto range : std::array<std::pair<std::int64_t, std::int64_t>, 5>{{{-1, 10}, {10, 10}, {20, 10}, {1000, 1200}, {0, static_cast<std::int64_t>(std::numeric_limits<int>::max()) + 1}}}) {
		RequireInvalid([&] { session.PlayRange(range.first, range.second); });
		Require(!session.Snapshot().playing && record->Plays().size() == 1, "An empty, reversed or beyond-source audio range started output");
	}
	for (double volume : {-0.1, 8.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
		RequireInvalid([&] { session.SetVolume(volume); });
	}
	session.SetVolume(0.37);
	Play(session, 100, 225);
	CheckPlayback(record->Plays().back(), 100, 125);
	{
		std::scoped_lock lock(record->mutex);
		Require(record->volume == 0.37, "The worker player did not receive the requested volume");
	}
	record->finish = true;
	queue.Until([&] { return session.Snapshot().completed && !session.Snapshot().playing; });
	Require(session.Snapshot().current_sample == 225, "Natural completion did not retain the actual playback endpoint");
	Play(session, 200, 300);
	record->query_failure = true;
	queue.Until([&] { return session.Snapshot().error.find("controlled device query failure") != std::string::npos; });
	Require(session.Snapshot().loaded && !session.Snapshot().playing && !session.Snapshot().completed,
			"A device query failure masqueraded as natural completion or discarded the accepted source");
	Require(std::ranges::any_of(observer.errors, [](auto const& error) { return error.find("controlled device query failure") != std::string::npos; }),
			"The current-source device failure did not reach the UI error callback");
	record->query_failure = false;
	Play(session, 300, 400);
	CheckPlayback(record->Plays().back(), 300, 100);
	Require(session.Snapshot().error.empty(), "Retrying the retained source kept the retired player's error");
	{
		std::scoped_lock lock(record->mutex);
		Require(record->created == 2 && record->destroyed == 1, "Retry did not recreate only the failed output player");
	}
	Stop(session);
	session.Close();
	session.Open("recovered.audio");
	WaitOpened(session, "recovered.audio");
	Play(session, 0, 100);
	CheckPlayback(record->Plays().back(), 0, 100);
	Stop(session);
	session.Shutdown();
	record->CheckComplete();
	Require(!source->alive && !source->wrong_thread, "The source was accessed or destroyed on the UI thread");
	{
		auto fractional_record = std::make_shared<PlayerRecord>();
		AudioSession fractional(observer.Callbacks(), [](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(std::make_shared<SourceState>(), 44100, 44100); }, PlayerFactory(fractional_record));
		fractional.Open("fractional.audio");
		WaitOpened(fractional, "fractional.audio");
		Play(fractional, 1, 2);
		CheckPlayback(fractional_record->Plays().back(), 45, 45);
		Require(fractional.Snapshot().range_start_sample == 45 && fractional.Snapshot().range_end_sample == 90,
				"Fractional-millisecond playback did not preserve wx start-plus-duration rounding");
		Stop(fractional);
		Play(fractional, 999, 1000);
		CheckPlayback(fractional_record->Plays().back(), 44056, 44);
		Require(fractional.Snapshot().range_end_sample == 44100, "Rounded audio duration exceeded the source extent");
		Stop(fractional);
		fractional.Shutdown();
		fractional_record->CheckComplete();
	}
	Pass("AudioSessionClampsRangesRejectsUnreadyCacheAndTracksCompletion");
}

void AudioSmoke::DynamicSelectionEnd() {
	Observer observer;
	auto record = std::make_shared<PlayerRecord>();
	auto source = std::make_shared<SourceState>();
	AudioSession session(observer.Callbacks(), [source](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(source, 1000, 800); }, PlayerFactory(record));
	Require(!session.UpdatePlaybackEnd(1, 400), "An absent audition accepted an endpoint update");
	session.Open("dynamic.audio");
	WaitOpened(session, "dynamic.audio");
	session.SetVolume(8.0);
	Play(session, 100, 400);
	auto id = session.Snapshot().playback_id;
	Require(session.UpdatePlaybackEnd(id, 650), "The active audition refused an endpoint extension");
	queue.Until([&] { return session.Snapshot().range_end_sample == 650; });
	Require(session.Snapshot().playing && session.Snapshot().playback_id == id && session.Snapshot().current_sample == 100 && record->Plays().size() == 1,
			"Changing a selection endpoint restarted playback or replaced its clock authority");
	RequireInvalid([&] { session.UpdatePlaybackEnd(id, 900); });
	RequireInvalid([&] { session.UpdatePlaybackEnd(id, -1); });
	Require(session.UpdatePlaybackEnd(id, 250), "The active audition refused an endpoint shortening");
	queue.Until([&] { return session.Snapshot().range_end_sample == 250; });
	{
		std::scoped_lock lock(record->mutex);
		Require(record->end_updates == std::vector<std::int64_t>{650, 250} && record->volume == 8.0 && !record->wrong_thread,
				"Endpoint updates or amplified gain did not reach the existing worker-owned player");
	}
	Play(session, 300, 500);
	auto replacement = session.Snapshot().playback_id;
	Require(replacement != id && !session.UpdatePlaybackEnd(id, 700) && session.Snapshot().range_end_sample == 500,
			"An old audition changed a replacement playback endpoint");
	Require(session.UpdatePlaybackEnd(replacement, 200), "Moving the endpoint before playback start did not retire output");
	queue.Until([&] { return !session.Snapshot().playing && !session.Snapshot().stopping; });
	Require(session.Snapshot().playback_id == 0 && !session.UpdatePlaybackEnd(replacement, 600), "A retired audition was resurrected by an endpoint change");
	session.Shutdown();
	record->CheckComplete();
	Require(observer.errors.empty(), "Dynamic selection endpoint updates emitted an unexpected worker error");
	for (int retirement = 0; retirement < 4; ++retirement) {
		auto pending_record = std::make_shared<PlayerRecord>();
		auto gate = std::make_shared<Gate>();
		pending_record->SetGate(gate);
		AudioSession pending(observer.Callbacks(), [](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(std::make_shared<SourceState>()); }, PlayerFactory(pending_record));
		pending.Open("pending-end.audio");
		WaitOpened(pending, "pending-end.audio");
		auto pending_id = pending.PlayRange(100, 400);
		gate->WaitEntered();
		Require(pending.Snapshot().starting && !pending.Snapshot().playing && pending.UpdatePlaybackEnd(pending_id, 650),
				"An endpoint update could not be queued while output was awaiting its start acknowledgement");
		if (retirement == 1)
			pending.Stop();
		else if (retirement == 2)
			pending.Close();
		else if (retirement == 3)
			pending.PlayRange(200, 300);
		gate->Release();
		if (retirement == 0) {
			queue.Until([&] { return pending.Snapshot().playing && pending.Snapshot().range_end_sample == 650; });
			Require(pending.Snapshot().playback_id == pending_id && pending_record->Plays().size() == 1,
					"Updating a pending audition restarted output or changed its command identity");
		}
		else if (retirement == 3) {
			queue.Until([&] { return pending.Snapshot().playing && !pending.Snapshot().starting; });
			Require(pending.Snapshot().playback_id != pending_id && pending.Snapshot().range_end_sample == 300,
					"A retired pending endpoint changed the replacement audition");
		}
		else {
			queue.Until([&] { return !pending.Snapshot().starting && !pending.Snapshot().stopping && !pending.Snapshot().playing; });
			Require(pending.Snapshot().playback_id == 0 && pending_record->Plays().empty(),
					"A retired pending audition reached physical output");
		}
		pending.Shutdown();
		pending_record->CheckComplete();
		std::scoped_lock lock(pending_record->mutex);
		Require(pending_record->end_updates == (retirement == 0 ? std::vector<std::int64_t>{650} : std::vector<std::int64_t>{}),
				"A stale queued endpoint reached the worker after cancellation, close or replacement");
	}
	Pass("AudioSessionUpdatesAuditionEndWithoutRestartOrStaleAuthority");
}

void AudioSmoke::PendingStarts() {
	for (int operation = 0; operation < 3; ++operation) {
		Observer observer;
		auto record = std::make_shared<PlayerRecord>();
		auto gate = std::make_shared<Gate>();
		record->SetGate(gate);
		AudioSession session(observer.Callbacks(), [](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(std::make_shared<SourceState>()); }, PlayerFactory(record));
		session.Open("pending-start.audio");
		WaitOpened(session, "pending-start.audio");
		session.PlayRange(20, 70);
		gate->WaitEntered();
		Require(session.Snapshot().starting && record->Plays().empty(), "The test did not hold playback before its physical start");
		if (operation == 0) {
			Stop(session);
		}
		else if (operation == 1) {
			session.Close();
			Require(!session.Snapshot().loaded, "Close did not invalidate audio state immediately");
			session.Open("after-close.audio");
			WaitOpened(session, "after-close.audio");
		}
		else {
			session.Open("replacement.audio");
			WaitOpened(session, "replacement.audio");
		}
		Require(record->Plays().empty(), "A cancelled pending start became audible after Stop, Close or replacement");
		session.Shutdown();
		{
			std::scoped_lock lock(record->mutex);
			Require(record->cancelled_starts == 1, "The backend did not observe pending-start cancellation");
		}
		record->CheckComplete();
	}
	Pass("AudioSessionCancelsPendingStartsOnStopCloseAndReplacement");
}

void AudioSmoke::Lifetime() {
	Observer observer;
	auto record = std::make_shared<PlayerRecord>();
	auto source = std::make_shared<SourceState>();
	auto factory = [source](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(source); };
	auto session = std::make_unique<AudioSession>(observer.Callbacks(), factory, PlayerFactory(record));
	session->Open("lifetime.audio");
	WaitOpened(*session, "lifetime.audio");
	queue.Flush();
	session->PlayRange(20, 70);
	record->WaitForPhysicalStart(1);
	queue.WaitForPost();
	auto callbacks = observer.states.size() + observer.errors.size();
	session.reset();
	queue.Flush();
	Require(observer.states.size() + observer.errors.size() == callbacks && !source->alive,
			"Destruction delivered a queued playback acknowledgement or retained its source");
	record->CheckComplete();
	auto gated_record = std::make_shared<PlayerRecord>();
	auto gate = std::make_shared<Gate>();
	gated_record->SetGate(gate);
	auto gated = std::make_unique<AudioSession>(observer.Callbacks(), factory, PlayerFactory(gated_record));
	gated->Open("shutdown-start.audio");
	WaitOpened(*gated, "shutdown-start.audio");
	gated->PlayRange(20, 70);
	gate->WaitEntered();
	callbacks = observer.states.size() + observer.errors.size();
	gated.reset();
	queue.Flush();
	Require(gated_record->Plays().empty() && observer.states.size() + observer.errors.size() == callbacks,
			"Shutdown required UI pumping or permitted a pending physical start");
	gated_record->CheckComplete();
	Pass("AudioSessionOwnsPlayerLifetimeAndSuppressesDestroyedCallbacks");
}

void CheckClip(agi::fs::path const& path, int rate, int first, int end) {
	std::ifstream input(path, std::ios::binary);
	std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), {}};
	auto u16 = [&](std::size_t offset) { return static_cast<unsigned>(bytes.at(offset)) | (static_cast<unsigned>(bytes.at(offset + 1)) << 8); };
	auto u32 = [&](std::size_t offset) { return u16(offset) | (u16(offset + 2) << 16); };
	auto start_sample = (static_cast<std::int64_t>(first) * rate + 999) / 1000;
	auto end_sample = std::min<std::int64_t>((static_cast<std::int64_t>(end) * rate + 999) / 1000, rate);
	auto count = end_sample - start_sample;
	Require(bytes.size() == 44 + count * 2, "The clip file duration or payload length differs from the selected range");
	Require(std::string(bytes.begin(), bytes.begin() + 4) == "RIFF" && std::string(bytes.begin() + 8, bytes.begin() + 16) == "WAVEfmt " && std::string(bytes.begin() + 36, bytes.begin() + 40) == "data", "The clip WAV chunk identifiers are invalid");
	Require(u32(4) == bytes.size() - 8 && u32(16) == 16 && u16(20) == 1 && u16(22) == 1 && u32(24) == rate && u32(28) == rate * 2 && u16(32) == 2 && u16(34) == 16 && u32(40) == count * 2, "The clip WAV metadata is invalid");
	for (std::int64_t i = 0; i < count; ++i)
		Require(u16(static_cast<std::size_t>(44 + i * 2)) == static_cast<std::uint16_t>(Sample(start_sample + i)), "The clip contains samples outside the accepted source/range");
}

void AudioSmoke::ClipExports() {
	Observer observer;
	auto state = std::make_shared<SourceState>();
	auto replacement_state = std::make_shared<SourceState>();
	auto record = std::make_shared<PlayerRecord>();
	AudioSession session(observer.Callbacks(), [state, replacement_state](auto const& request, auto, auto&, auto const&) { auto replacing = request.path == "replacement.audio"; auto rate = replacing ? 48000 : 44100; return std::make_unique<ScriptedSource>(replacing ? replacement_state : state, rate, rate); }, PlayerFactory(record));
	RequireInvalid([&] { session.SaveClip("no-source.wav", 1, 2); });
	Require(!std::filesystem::exists("no-source.wav"), "An invalid export created a destination");
	session.Open("original.audio");
	WaitOpened(session, "original.audio");
	auto generation = session.Snapshot().source_generation;
	RequireInvalid([&] { session.SaveClip("negative.wav", -1, 2); });
	auto id = session.SaveClip("fractional-clip.wav", 1, 2);
	Require(session.ClipExportSnapshot().request_id == id && session.ClipExportSnapshot().source_generation == generation && session.ClipExportSnapshot().source_path == "original.audio" && session.ClipExportSnapshot().status == AudioClipExportStatus::Running, "Accepted clip identity was not published synchronously");
	RequireInvalid([&] { session.SaveClip("duplicate.wav", 20, 50); });
	queue.Until([&] { return session.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(session.ClipExportSnapshot().status == AudioClipExportStatus::Completed && session.ClipExportSnapshot().error.empty(), "The fractional clip did not complete");
	CheckClip("fractional-clip.wav", 44100, 1, 2);
	Pass("AudioClipExportUsesExactSharedWavEndpointRoundingAndIdentity");

	state->fail_reads = true;
	session.SaveClip("failed-read.wav", 10, 70);
	queue.Until([&] { return session.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(session.ClipExportSnapshot().status == AudioClipExportStatus::Failed && !session.ClipExportSnapshot().error.empty() && session.Snapshot().loaded && session.Snapshot().path == "original.audio" && session.Snapshot().source_generation == generation && session.Snapshot().error.empty(), "Export read failure polluted the accepted media state");
	state->fail_reads = false;
	std::filesystem::create_directory("clip-directory");
	session.SaveClip("clip-directory", 10, 70);
	queue.Until([&] { return session.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(session.ClipExportSnapshot().status == AudioClipExportStatus::Failed && !session.ClipExportSnapshot().error.empty(), "An unwritable destination did not produce a terminal export error");
	Play(session, 20, 70);
	Stop(session);
	Pass("AudioClipExportReportsReadAndWriteFailuresWithoutRetiringMedia");

	state->read_gate = std::make_shared<Gate>();
	session.SaveClip("replacement-clip.wav", 31, 121);
	state->read_gate->WaitEntered();
	session.Open("replacement.audio");
	state->read_gate->Release();
	queue.Until([&] { return session.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(session.ClipExportSnapshot().status == AudioClipExportStatus::Completed && session.ClipExportSnapshot().source_generation == generation && session.ClipExportSnapshot().source_path == "original.audio", "Replacement changed the accepted export source identity");
	WaitOpened(session, "replacement.audio");
	Require(session.Snapshot().source_generation != generation && session.Snapshot().sample_rate == 48000, "Replacement did not adopt its independent source");
	CheckClip("replacement-clip.wav", 44100, 31, 121);
	Pass("AudioClipExportKeepsAcceptedSourceAcrossReplacement");

	replacement_state->read_gate = std::make_shared<Gate>();
	session.SaveClip("close-clip.wav", 21, 89);
	replacement_state->read_gate->WaitEntered();
	session.Close();
	Require(!session.Snapshot().loaded && replacement_state->alive && session.ClipExportSnapshot().status == AudioClipExportStatus::Running, "Close destroyed the provider borrowed by an accepted export");
	replacement_state->read_gate->Release();
	queue.Until([&] { return session.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(session.ClipExportSnapshot().status == AudioClipExportStatus::Completed && !session.Snapshot().loaded, "A close invalidated the accepted export or resurrected its media");
	CheckClip("close-clip.wav", 48000, 21, 89);
	session.Shutdown();
	Require(!state->alive && !state->wrong_thread && !replacement_state->alive && !replacement_state->wrong_thread, "Export accessed or destroyed its provider on the UI thread");
	record->CheckComplete();
	Pass("AudioClipExportCompletesAcceptedWorkBeforeCloseRetiresSource");

	auto shutdown_state = std::make_shared<SourceState>();
	auto shutdown_record = std::make_shared<PlayerRecord>();
	int callbacks = 0;
	auto observed = observer.Callbacks();
	observed.on_clip_export_changed = [&](auto const&) { ++callbacks; };
	AudioSession pending(std::move(observed), [shutdown_state](auto const&, auto, auto&, auto const&) { return std::make_unique<ScriptedSource>(shutdown_state, 44100, 44100); }, PlayerFactory(shutdown_record));
	pending.Open("shutdown.audio");
	WaitOpened(pending, "shutdown.audio");
	pending.SaveClip("shutdown-clip.wav", 999, 1001);
	auto before_shutdown = callbacks;
	pending.Shutdown();
	queue.Flush();
	Require(pending.ClipExportSnapshot().status == AudioClipExportStatus::Completed && callbacks == before_shutdown && !shutdown_state->alive && !shutdown_state->wrong_thread, "Shutdown dropped accepted work, published a late callback, or retained its source");
	CheckClip("shutdown-clip.wav", 44100, 999, 1001);
	shutdown_record->CheckComplete();
	Pass("AudioClipExportShutdownDrainsAcceptedWorkWithoutUiCallbacks");
}

void AudioSmoke::WindowControls() {
	aegisub::gacui::SubtitleDocument document;
	aegisub::gacui::SubtitleLoader loader;
	auto dialogs = std::make_shared<Dialogs>();
	auto record = std::make_shared<PlayerRecord>();
	GuiWindow window(theme::ThemeName::Window);
	window.SetClientSize(Size(1100, 1100));
	std::vector<std::string> errors;
	auto workspace = std::make_unique<aegisub::gacui::WorkspaceWindow>(window, document, loader, dialogs, dialogs, [&](std::exception_ptr const& error) { errors.push_back(Describe(error)); }, aegisub::gacui::AudioSessionSourceFactory{}, PlayerFactory(record));
	window.ShowDeactivated();
	window.ForceCalculateSizeImmediately();
	auto click = [](GuiButton *button) {
		Require(button->GetEnabled(), "An expected audio workspace action was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	};
	Require(!workspace->MediaCommands().QueryCommand("audio/save/clip").enabled, "The clip command was enabled without audio and selected subtitles");
	Require(!workspace->Audio().GetButton(AudioAction::PlayLine)->GetEnabled(), "The audio workspace allowed playback without source or line");
	dialogs->path = "audio.ass";
	click(workspace->Editor().GetButton(EditorAction::Open));
	queue.Until([&] { return !loader.IsLoading(); });
	dialogs->path = "audio.wav";
	click(workspace->Audio().GetButton(AudioAction::Open));
	queue.Until([&] { return workspace->Audio().Snapshot().loaded && !workspace->Audio().Snapshot().opening; });
	Require(workspace->Audio().Snapshot().selected_provider == "PCM" && workspace->Audio().GetButton(AudioAction::PlayLine)->GetEnabled(),
			"The actual audio controls did not open the PCM provider or enable the applied line");
	auto& commands = workspace->MediaCommands();
	Require(document.ApplyAutomationSelection({}, -1), "Could not clear the clip selection");
	Require(!commands.QueryCommand("audio/save/clip").enabled, "The clip command was enabled without selected rows");
	Require(document.ApplyAutomationSelection({0, 2}, 2), "Could not select nonadjacent clip rows");
	Require(commands.QueryCommand("audio/save/clip").enabled, "The workspace clip command did not become enabled");
	auto revision = document.Revision();
	auto modified = document.IsModified();
	auto source_generation = workspace->Audio().Snapshot().source_generation;
	Require(commands.Execute("audio/save/clip") && dialogs->save_requests == 1 && workspace->Audio().ClipExportSnapshot().request_id == 0, "Cancelling the clip dialog created export work");
	Require(document.Revision() == revision && document.IsModified() == modified, "Cancelling export changed the document");
	dialogs->save_path = "selected-lines.wav";
	Require(workspace->Editor().SetTimingDraft(600, 700), "Could not prepare the unrelated timing draft");
	Require(commands.Execute("audio/save/clip"), "The workspace did not route its clip command");
	queue.Until([&] { return workspace->Audio().ClipExportSnapshot().status != AudioClipExportStatus::Running; });
	Require(workspace->Audio().ClipExportSnapshot().status == AudioClipExportStatus::Completed && workspace->Audio().Snapshot().source_generation == source_generation && document.Revision() == revision && document.IsModified() == modified && workspace->Editor().HasDraft(), "Export changed document/media/draft state or did not complete");
	CheckClip("selected-lines.wav", 48000, 20, 150);
	click(workspace->Editor().GetButton(EditorAction::Discard));
	dialogs->save_path = "stale-dialog.wav";
	dialogs->on_save = [&] { workspace->Audio().Close(); };
	Require(commands.Execute("audio/save/clip") && !std::filesystem::exists("stale-dialog.wav"), "A stale save dialog wrote through a closed source");
	dialogs->on_save = {};
	workspace->Audio().Open("audio.wav", "PCM");
	queue.Until([&] { return workspace->Audio().Snapshot().loaded && !workspace->Audio().Snapshot().opening; });
	Require(document.ApplyAutomationSelection({0}, 0), "Could not restore the active audition row");
	Pass("AudioWorkspaceClipCommandUsesSelectedAppliedBoundsAndCancelsStaleDialogs");
	workspace->Audio().SetVolumeLinked(false);
	workspace->Audio().GetVolumeBar()->SetPosition(63);
	Require(workspace->Editor().SetTimingDraft(100, 150), "Could not stage the current-line audition");
	click(workspace->Audio().GetButton(AudioAction::PlayLine));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	CheckPlayback(record->Plays().back(), 4800, 2400);
	Require(workspace->Editor().HasDraft(), "Auditioning the applied line implicitly committed or discarded a timing draft");
	{
		std::scoped_lock lock(record->mutex);
		Require(std::abs(record->volume - std::pow(37.0 / 50.0, 3)) < 1e-12, "The real audio volume control did not reach its worker player");
	}
	click(workspace->Audio().GetButton(AudioAction::Stop));
	queue.Until([&] { return !workspace->Audio().Snapshot().playing && !workspace->Audio().Snapshot().stopping; });
	click(workspace->Editor().GetButton(EditorAction::Discard));
	auto *grid = workspace->Editor().GetGrid();
	GuiItemMouseEventArgs select(grid->GetBoundsComposition());
	select.itemIndex = 1;
	select.left = true;
	grid->ItemLeftButtonDown.Execute(select);
	click(workspace->Audio().GetButton(AudioAction::PlayLine));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	CheckPlayback(record->Plays().back(), 9600, 4800);
	click(workspace->Audio().GetButton(AudioAction::Close));
	Require(!workspace->MediaCommands().QueryCommand("audio/save/clip").enabled, "Closing audio left clip export enabled");
	Require(!workspace->Audio().Snapshot().loaded && !workspace->Audio().GetButton(AudioAction::PlayLine)->GetEnabled(),
			"Closing the source through the audio controls left playback enabled");
	loader.CancelAndWait();
	workspace.reset();
	queue.Flush();
	record->CheckComplete();
	Require(errors.empty(), "The real audio controls emitted an unexpected error");
	window.Hide();
	Pass("AudioWindowUsesAppliedSubtitleRangeWithFakePlayerAndVolume");
}

}

void GuiMain() {
	try {
		AudioSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("audio-result.txt", std::ios::app) << "STATUS failed\n"
														 << Describe(std::current_exception()) << '\n';
	}
}
