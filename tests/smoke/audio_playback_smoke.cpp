#include "app_runtime.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "perf_trace.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/path.h>

#include <windows.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
constexpr int sample_rate_hz = 48000;
constexpr auto operation_timeout = 5s;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

class Handle {
	HANDLE value;

	public:
	explicit Handle(HANDLE handle) : value(handle) {
		Require(value != nullptr, "Could not create a smoke synchronization object");
	}
	~Handle() { CloseHandle(value); }
	Handle(Handle const&) = delete;
	Handle& operator=(Handle const&) = delete;
	[[nodiscard]] HANDLE Get() const { return value; }
};

// Bound even a regression in backend startup/destruction, whose production
// thread waits may otherwise prevent stack unwinding and the failure report.
class ProcessDeadline {
	Handle finished{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
	std::jthread watchdog{[this] {
		if (WaitForSingleObject(finished.Get(), 45000) != WAIT_OBJECT_0) {
			std::ofstream("audio-playback-result.txt", std::ios::app)
				<< "FAIL ProcessDeadline\nSTATUS failed\n"
				<< std::flush;
			std::fputs("FAIL ProcessDeadline: native audio smoke exceeded 45 seconds\n", stderr);
			std::_Exit(EXIT_FAILURE);
		}
	}};

	public:
	~ProcessDeadline() { SetEvent(finished.Get()); }
};

template <typename Predicate>
void WaitUntil(Predicate predicate, std::string_view failure) {
	Handle timer{CreateWaitableTimerW(nullptr, FALSE, nullptr)};
	LARGE_INTEGER due;
	due.QuadPart = -100000; // First tick after 10 ms; no busy wait or sleep.
	Require(SetWaitableTimer(timer.Get(), &due, 10, nullptr, nullptr, FALSE) != FALSE,
			"Could not arm the native audio smoke timer");
	auto const deadline = std::chrono::steady_clock::now() + operation_timeout;
	while (!predicate()) {
		auto const now = std::chrono::steady_clock::now();
		Require(now < deadline, failure);
		auto const remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
		Require(WaitForSingleObject(timer.Get(), static_cast<DWORD>(remaining)) == WAIT_OBJECT_0, failure);
	}
}

class SilentProvider final : public agi::AudioProvider {
	mutable std::atomic<bool> hold_first_read;
	Handle read_entered{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
	Handle release_read{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
	mutable std::atomic<bool> read_timed_out{false};
	mutable std::atomic<int> read_count{0};

	void FillBuffer(void *buffer, int64_t, int64_t count) const override {
		// Every byte supplied to the real output device is silence, including
		// the cancellation case. No tone, decoded media, or system-volume change.
		std::memset(buffer, 0, static_cast<size_t>(count) * sizeof(int16_t));
		read_count.fetch_add(1);
		if (hold_first_read.exchange(false)) {
			SetEvent(read_entered.Get());
			if (WaitForSingleObject(release_read.Get(), 10000) != WAIT_OBJECT_0) {
				read_timed_out.store(true);
				throw agi::AudioDecodeError("The held smoke provider read was not released");
			}
		}
	}

	public:
	explicit SilentProvider(bool hold_read = false) : hold_first_read(hold_read) {
		channels = 1;
		bytes_per_sample = sizeof(int16_t);
		sample_rate = sample_rate_hz;
		num_samples = int64_t{sample_rate_hz} * 20;
		decoded_samples = num_samples;
	}
	void WaitForRead() const {
		Require(WaitForSingleObject(read_entered.Get(), 5000) == WAIT_OBJECT_0,
				"The real XAudio2 backend did not reach the held provider read");
	}
	void ReleaseRead() const { SetEvent(release_read.Get()); }
	void VerifyRead() const {
		Require(read_count.load() > 0, "The real backend never consumed the silent PCM provider");
		Require(!read_timed_out.load(), "The provider barrier reached its failure deadline");
	}
};

class PendingPlay {
	SilentProvider& provider;
	std::stop_source cancellation;
	std::promise<void> result;
	std::future<void> completion = result.get_future();
	std::jthread worker;

	public:
	PendingPlay(AudioPlayer& player, SilentProvider& source, int64_t start, int64_t count)
		: provider(source), worker([this, &player, start, count] {
			  try {
				  player.PlayWithCancellation(start, count, cancellation.get_token());
				  result.set_value();
			  }
			  catch (...) {
				  result.set_exception(std::current_exception());
			  }
		  }) {}
	~PendingPlay() {
		// Release the provider before joining even if a check failed while the
		// backend was blocked. The process watchdog bounds a broken backend.
		cancellation.request_stop();
		provider.ReleaseRead();
		if (worker.joinable())
			worker.join();
	}
	void Cancel() { cancellation.request_stop(); }
	void WaitForReturn() {
		Require(completion.wait_for(operation_timeout) == std::future_status::ready,
				"The cancellable playback call did not return within its deadline");
		completion.get();
		worker.join();
	}
};

struct TraceFacts {
	int starts = 0;
	int restarts = 0;
	int stops = 0;
	int64_t played_frames = 0;
	int64_t played_before_start = 0;
	bool stopped_before_start = false;
};

TraceFacts ReadTrace(std::filesystem::path const& directory) {
	std::ifstream trace(directory / "trace.ndjson");
	Require(trace.is_open(), "The real backend trace was not written");
	TraceFacts facts;
	std::string line;
	while (std::getline(trace, line)) {
		if (line.find(R"("name":"audio_output_snapshot")") == std::string::npos)
			continue;
		Require(line.find(R"("backend":"xaudio2")") != std::string::npos,
				"AudioPlayerFactory selected a backend other than XAudio2");
		if (line.find(R"("reason":"start_prefilled")") != std::string::npos)
			++facts.starts;
		if (line.find(R"("reason":"restart_begin")") != std::string::npos)
			++facts.restarts;
		if (line.find(R"("reason":"stop")") != std::string::npos) {
			++facts.stops;
			if (facts.starts == 0)
				facts.stopped_before_start = true;
		}
		constexpr std::string_view played_key = R"("played_frames":)";
		auto const offset = line.find(played_key);
		Require(offset != std::string::npos, "The backend snapshot omitted its played-frame counter");
		int64_t played = 0;
		auto const parsed = std::from_chars(line.data() + offset + played_key.size(), line.data() + line.size(), played);
		Require(parsed.ec == std::errc{} && played >= 0, "The backend emitted an invalid played-frame count");
		facts.played_frames = std::max(facts.played_frames, played);
		if (facts.starts == 0)
			facts.played_before_start = std::max(facts.played_before_start, played);
	}
	Require(!trace.bad(), "Could not read the real backend trace");
	return facts;
}

void Pass(std::ofstream& report, std::string_view name) {
	report << "PASS " << name << '\n'
		   << std::flush;
	std::cout << "PASS " << name << '\n'
			  << std::flush;
}

void BeginTrace(std::filesystem::path const& directory) {
	perf_trace::InitializeAt(directory, "native-audio-smoke", "audio");
	Require(perf_trace::IsCategoryEnabled(perf_trace::Category::Audio), "Could not enable the backend trace");
}

void VerifyAdvanceAndStop(AudioPlayer& player, int64_t start, int64_t count) {
	Require(player.IsPlaying(), "A positive-range playback request returned without starting output");
	Require(player.GetEndPosition() == start + count, "The backend retained a stale playback end position");
	WaitUntil([&] {
		Require(player.IsPlaying(), "Playback stopped before its position could advance");
		auto const position = player.GetCurrentPosition();
		Require(position >= start && position < start + count, "Playback position escaped the requested sample range");
		return position >= start + (sample_rate_hz / 10);
	},
			  "The playback position did not advance");
	player.Stop();
	WaitUntil([&] { return !player.IsPlaying(); }, "The output backend ignored Stop");
	Require(player.GetCurrentPosition() == 0, "A stopped backend still reported a playback cursor");
}

void PositivePlayback(std::ofstream& report) {
	BeginTrace("trace-positive");
	SilentProvider provider;
	auto player = AudioPlayerFactory::GetAudioPlayer(&provider);
	player->SetVolume(0.0);
	constexpr int64_t start = sample_rate_hz;
	constexpr int64_t count = int64_t{sample_rate_hz} * 5;
	player->PlayWithCancellation(start, count, {});
	VerifyAdvanceAndStop(*player, start, count);
	player.reset();
	provider.VerifyRead();
	perf_trace::Shutdown();
	auto const facts = ReadTrace("trace-positive");
	Require(facts.starts == 1 && facts.stops >= 1, "The backend trace did not record one real start followed by stop");
	Require(facts.played_frames > 0, "The actual XAudio2 voice did not consume samples despite the clock advancing");
	Pass(report, "SilentPcmPlaybackStartsAdvancesAndStops");
}

void CancelHeldPrefill(std::ofstream& report) {
	BeginTrace("trace-cancelled-prefill");
	SilentProvider provider(true);
	auto player = AudioPlayerFactory::GetAudioPlayer(&provider);
	player->SetVolume(0.0);
	{
		PendingPlay cancelled(*player, provider, 0, int64_t{sample_rate_hz} * 5);
		provider.WaitForRead();
		Require(!player->IsPlaying(), "XAudio2 started before the held initial buffer was filled");
		cancelled.Cancel();
		cancelled.WaitForReturn();
		Require(!player->IsPlaying(), "Cancellation started playback while the provider was still blocked");
		Pass(report, "CancelledPrefillReturnsBeforeProviderRelease");

		constexpr int64_t restart = int64_t{sample_rate_hz} * 2;
		constexpr int64_t count = int64_t{sample_rate_hz} * 5;
		PendingPlay next(*player, provider, restart, count);
		// The new request publishes a distinct end point before the old read is
		// released. This exercises a new start overtaking an older stop event.
		WaitUntil([&] { return player->GetEndPosition() == restart + count; },
				  "The next playback generation did not publish its range");
		provider.ReleaseRead();
		next.WaitForReturn();
		VerifyAdvanceAndStop(*player, restart, count);
	}
	player.reset();
	provider.VerifyRead();
	perf_trace::Shutdown();
	auto const facts = ReadTrace("trace-cancelled-prefill");
	Require(facts.restarts == 2 && facts.starts == 1 && facts.stopped_before_start,
			"The cancelled prefill started late, or the replacement generation never started");
	Require(facts.played_before_start == 0, "The cancelled playback generation consumed samples before its replacement started");
	Require(facts.played_frames > 0, "The replacement XAudio2 voice did not consume silent PCM samples");
	Pass(report, "CancelledPrefillNeverStartsAndNextGenerationSurvivesStaleStop");
}

void Run(std::ofstream& report) {
	auto const profile = std::filesystem::current_path() / "audio-playback-profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	{
		std::ofstream config(profile / "user" / "config.json");
		config << R"({"App":{"First Start":false,"Language":"en_US"},"Audio":{"Player":"XAudio2"}})";
		Require(static_cast<bool>(config), "Could not create the isolated audio profile");
	}
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Headless;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	auto const initialized = runtime.Initialize(std::move(options), error);
	Require(initialized, "Could not initialize the isolated audio runtime: " + error);
	Require(config::path->Decode("?user") == profile / "user" && config::path->Decode("?local") == profile / "local",
			"The smoke runtime did not honor its isolated profile");
	Require(OPT_GET("Audio/Player")->GetString() == "XAudio2", "The runtime did not read the isolated XAudio2 selection");
	OPT_SET("Player/Audio/DirectSound/Buffer Latency")->SetInt(20);
	OPT_SET("Player/Audio/DirectSound/Buffer Length")->SetInt(3);
	Pass(report, "RuntimeUsesIsolatedProfile");
	PositivePlayback(report);
	CancelHeldPrefill(report);
	runtime.Shutdown();
}
}

int main() {
	std::ofstream report("audio-playback-result.txt");
	try {
		Require(static_cast<bool>(report), "Could not create the native audio smoke report");
		ProcessDeadline deadline;
		Run(report);
		report << "STATUS passed\n"
			   << std::flush;
		std::cout << "STATUS passed\n"
				  << std::flush;
		return EXIT_SUCCESS;
	}
	catch (agi::Exception const& error) {
		report << "STATUS failed\n"
			   << error.GetMessage() << '\n'
			   << std::flush;
		std::cerr << "STATUS failed: " << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		report << "STATUS failed\n"
			   << error.what() << '\n'
			   << std::flush;
		std::cerr << "STATUS failed: " << error.what() << '\n';
	}
	catch (...) {
		report << "STATUS failed\nUnexpected native audio exception\n"
			   << std::flush;
		std::cerr << "STATUS failed: unexpected native audio exception\n";
	}
	return EXIT_FAILURE;
}
