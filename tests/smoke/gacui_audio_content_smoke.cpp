#include "gacui_owned_io.h"
#include "app_runtime.h"
#include "include/aegisub/audio_player.h"
#include "ui/gacui/audio_session.h"
#include "ui/gacui/runtime_host.h"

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
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace aegisub::skia::audio;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using Clock = std::chrono::steady_clock;
constexpr int SampleRate = 8192;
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
		return "Unexpected audio content exception";
	}
}
class Gate {
	std::mutex mutex;
	std::condition_variable changed;
	bool entered = false;
	bool released = false;

	public:
	void Enter() {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return released; }), "Controlled content read exceeded its finite gate");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }), "Content worker never entered its controlled read");
	}
	void Release() {
		std::scoped_lock lock(mutex);
		released = true;
		changed.notify_all();
	}
};
struct SourceControl {
	std::mutex mutex;
	std::shared_ptr<Gate> next_gate;
	int64_t gate_start = 0;
	std::atomic<std::atomic<std::int64_t> *> frontier = nullptr;
	std::atomic<bool> alive = false;
	std::atomic<int> remaining_failures = 0;
	std::atomic<bool> wrong_thread = false;
	std::atomic<bool> destroyed_during_read = false;
	std::atomic<bool> read_unknown = false;
	std::atomic<int> active_reads = 0;
	std::atomic<int> reads = 0;
	std::atomic<int> failed_reads = 0;
	std::atomic<int64_t> last_read_start = 0;
	std::atomic<int64_t> last_read_count = 0;
	std::thread::id ui_thread = std::this_thread::get_id();
	int total = 8192;
	int initial_ready = 8192;
	std::int16_t magnitude = 24576;
	std::shared_ptr<Gate> Block(bool fail = false, int64_t start = 0) {
		std::scoped_lock lock(mutex);
		next_gate = std::make_shared<Gate>();
		gate_start = start;
		// Shared display reads retry one AudioDecodeError. Both attempts must
		// fail to exercise the worker's terminal error path rather than recovery.
		remaining_failures = fail ? 2 : 0;
		return next_gate;
	}
	void Ready(int count) {
		auto *value = frontier.load();
		Require(value != nullptr, "Cannot advance a destroyed decoder");
		value->store(count);
	}
};
class SignalSource final : public agi::AudioProvider {
	std::shared_ptr<SourceControl> control;
	void FillBuffer(void *target, int64_t start, int64_t count) const override {
		if (std::this_thread::get_id() == control->ui_thread)
			control->wrong_thread = true;
		++control->active_reads;
		++control->reads;
		control->last_read_start = start;
		control->last_read_count = count;
		auto done = agi::make_scope_exit([&] { --control->active_reads; });
		std::shared_ptr<Gate> gate;
		bool fail = false;
		{
			std::scoped_lock lock(control->mutex);
			if (start >= control->gate_start) {
				gate = std::exchange(control->next_gate, {});
				if (control->remaining_failures > 0) {
					--control->remaining_failures;
					fail = true;
				}
			}
		}
		if (gate)
			gate->Enter();
		if (fail) {
			++control->failed_reads;
			throw agi::AudioDecodeError("controlled audio content read failure");
		}
		if (start < 0 || start + count > decoded_samples.load()) {
			control->read_unknown = true;
			throw agi::AudioDecodeError("Content read beyond the decoded frontier");
		}
		auto *samples = static_cast<std::int16_t *>(target);
		for (int64_t i = 0; i < count; ++i)
			samples[i] = static_cast<std::int16_t>((start + i < 1024 ? 1 : -1) * ((start + i) % 2 ? control->magnitude : control->magnitude / 3));
	}

	public:
	explicit SignalSource(std::shared_ptr<SourceControl> value) : control(std::move(value)) {
		channels = 1;
		sample_rate = SampleRate;
		bytes_per_sample = 2;
		num_samples = control->total;
		decoded_samples = control->initial_ready;
		control->alive = true;
		control->frontier = &decoded_samples;
		if (std::this_thread::get_id() == control->ui_thread)
			control->wrong_thread = true;
	}
	~SignalSource() override {
		control->destroyed_during_read = control->active_reads != 0;
		if (std::this_thread::get_id() == control->ui_thread)
			control->wrong_thread = true;
		control->frontier = nullptr;
		control->alive = false;
	}
	std::shared_ptr<SourceControl> Control() const { return control; }
};
class AntiPhaseSource final : public agi::AudioProvider {
	void FillBuffer(void *target, int64_t start, int64_t count) const override {
		auto *samples = static_cast<std::int16_t *>(target);
		for (int64_t i = 0; i < count; ++i) {
			auto value = static_cast<std::int16_t>(std::lround(24576 * std::sin(2 * std::numbers::pi * 512 * (start + i) / SampleRate)));
			samples[i * 2] = value;
			samples[i * 2 + 1] = static_cast<std::int16_t>(-value);
		}
	}

	public:
	AntiPhaseSource() {
		channels = 2;
		sample_rate = SampleRate;
		num_samples = SampleRate;
		decoded_samples = SampleRate;
		bytes_per_sample = 2;
	}
};

struct PlayerControl {
	std::thread::id ui_thread = std::this_thread::get_id();
	std::atomic<int> created = 0;
	std::atomic<int> destroyed = 0;
	std::atomic<int> plays = 0;
	std::atomic<int> stops = 0;
	std::atomic<bool> playing = false;
	std::atomic<bool> invalid_lifetime = false;
	std::atomic<bool> wrong_thread = false;
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::shared_ptr<SourceControl> source;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	int64_t current = 0, end = 0;
	void Thread() {
		if (std::this_thread::get_id() != owner || owner == control->ui_thread)
			control->wrong_thread = true;
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerControl> value) : AudioPlayer(provider), control(std::move(value)) {
		if (auto *signal = dynamic_cast<SignalSource *>(provider))
			source = signal->Control();
		Thread();
		++control->created;
	}
	~SilentPlayer() override {
		Thread();
		if (playing || (source && !source->alive))
			control->invalid_lifetime = true;
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Unexpected uncancellable audio start"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		Thread();
		if (stop.stop_requested())
			return;
		current = start;
		end = start + count;
		playing = true;
		control->playing = true;
		++control->plays;
	}
	void Stop() override {
		Thread();
		playing = false;
		control->playing = false;
		++control->stops;
	}
	bool IsPlaying() override {
		Thread();
		return playing;
	}
	void SetVolume(double) override { Thread(); }
	int64_t GetEndPosition() override {
		Thread();
		return end;
	}
	int64_t GetCurrentPosition() override {
		Thread();
		return current;
	}
	void SetEndPosition(int64_t value) override {
		Thread();
		end = value;
	}
};
struct Observer {
	std::thread::id ui_thread = std::this_thread::get_id();
	std::vector<AudioContentDataSnapshot> content;
	std::vector<std::string> errors;
	bool wrong_thread = false;
	AudioSessionCallbacks Callbacks() {
		return {.on_state_changed = [this](AudioSessionSnapshot const&) { wrong_thread |= std::this_thread::get_id() != ui_thread; },
				.on_error = [this](std::string const& error) {wrong_thread |= std::this_thread::get_id()!=ui_thread; errors.push_back(error); },
				.on_content_changed = [this](AudioContentDataSnapshot const& value) {
				wrong_thread |= std::this_thread::get_id()!=ui_thread;
				for(auto const& tile:value.tiles)Require(tile && tile->IsValid() && tile->key.tile.generation==value.viewport.generation && tile->key.tile.kind==value.viewport.kind,"UI received a stale/malformed payload");
				content.push_back(value); }};
	}
};
struct Sources {
	std::map<std::string, std::shared_ptr<SourceControl>> values;
	std::shared_ptr<Gate> opening;
	AudioSessionSourceFactory Factory() {
		return [this](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner, agi::NotificationSink&, std::shared_ptr<agi::SingleChoiceInteractionSink> const&) {
			auto name = request.path.filename().string();
			if (name == "failed.audio")
				throw agi::AudioProviderError("controlled source open failure");
			if (name == "cancelled.audio")
				runner->Run([&](agi::ProgressSink *sink) {opening->Enter();if(sink->IsCancelled())throw agi::UserCancelException("controlled cancelled open"); });
			return std::make_unique<SignalSource>(values.at(name));
		};
	}
};
AudioSessionPlayerFactory PlayerFactory(std::shared_ptr<PlayerControl> control) {
	return [control = std::move(control)](agi::AudioProvider *provider) { return std::make_unique<SilentPlayer>(provider, control); };
}
AudioContentRequest Waveform(int first = 0, int columns = 128) {
	AudioContentRequest request;
	request.analysis.milliseconds_per_pixel = 1000.0 * 16 / SampleRate;
	request.viewport = {.generation = {.provider = 901, .analysis = 902}, .kind = ContentKind::Waveform, .first_column = static_cast<std::uint64_t>(first), .column_count = static_cast<std::uint32_t>(columns), .tile_column_count = 64};
	return request;
}
AudioContentRequest Spectrum(int first = 0, int columns = 128, int sample_rate = SampleRate) {
	auto request = Waveform(first, columns);
	request.analysis.kind = ContentKind::Spectrum;
	request.analysis.milliseconds_per_pixel = 8;
	request.analysis.spectrum_derivation_size = 7;
	request.analysis.spectrum_derivation_distance = 4;
	request.viewport.kind = ContentKind::Spectrum;
	request.viewport.spectrum_bin_count = 128;
	request.spectrum_band_plan = std::make_shared<SpectrumBandPlan>(BuildSpectrumBandPlan({.bin_count = 128, .output_height = 96, .sample_rate = sample_rate, .mode = SpectrumScaleMode::LegacyLinear}));
	return request;
}
ContentUploadPayload const& TileAt(AudioContentDataSnapshot const& snapshot, int column) {
	for (auto const& tile : snapshot.tiles) {
		auto first = tile->key.tile.tile_index * tile->key.tile.column_count;
		if (std::cmp_greater_equal(column, first) && std::cmp_less(column, first + tile->width))
			return *tile;
	}
	throw std::runtime_error("Snapshot omitted the requested visible payload column");
}
float Endpoint(AudioContentDataSnapshot const& snapshot, int column, int component) {
	auto const& tile = TileAt(snapshot, column);
	auto x = static_cast<std::size_t>(column) - tile.key.tile.tile_index * tile.key.tile.column_count;
	std::uint16_t encoded = 0;
	std::memcpy(&encoded, tile.primary.data() + x * kWaveformUploadBytesPerColumn + static_cast<std::size_t>(component) * 2, 2);
	return static_cast<float>(encoded) / 65535.f * 2.f - 1.f;
}
float SpectrumPower(AudioContentDataSnapshot const& snapshot, int column, int band) {
	auto const& tile = TileAt(snapshot, column);
	auto x = static_cast<std::size_t>(column) - tile.key.tile.tile_index * tile.key.tile.column_count;
	auto y = tile.height - 1 - static_cast<std::size_t>(band);
	auto *pixel = tile.primary.data() + (y * tile.width + x) * 4;
	Require(pixel[3] == 255, "Spectrum power payload lost opaque encoding alpha");
	auto encoded = (static_cast<std::uint32_t>(pixel[0]) << 16) | (static_cast<std::uint32_t>(pixel[1]) << 8) | pixel[2];
	return static_cast<float>(encoded) * 8.f / 16777215.f;
}
void WritePcm(char const *name, bool spectrum) {
	std::ofstream file(name, std::ios::binary);
	auto put = [&](std::uint32_t value, int bytes) {
		for (int i = 0; i < bytes; ++i)
			file.put(static_cast<char>(value >> (i * 8)));
	};
	constexpr int count = SampleRate;
	file.write("RIFF", 4);
	put(36 + count * 2, 4);
	file.write("WAVEfmt ", 8);
	put(16, 4);
	put(1, 2);
	put(1, 2);
	put(SampleRate, 4);
	put(SampleRate * 2, 4);
	put(2, 2);
	put(16, 2);
	file.write("data", 4);
	put(count * 2, 4);
	for (int i = 0; i < count; ++i) {
		// Waveform columns have independently known positive/negative endpoints.
		int value = (i % 2 ? 24576 : 8192) * (i < 1024 ? 1 : -1);
		if (spectrum) {
			int frequency = i < count / 2 ? 512 : 2048;
			value = static_cast<int>(std::lround(24576.0 * std::sin(2.0 * std::numbers::pi * frequency * i / SampleRate)));
		}
		put(static_cast<std::uint16_t>(static_cast<std::int16_t>(value)), 2);
	}
	file.close();
	Require(static_cast<bool>(file), "Cannot create deterministic PCM WAV fixture");
}
class ContentSmoke {
	std::ofstream report{"audio-content-result.txt"};
	std::vector<std::string> runtime_errors;
	MainQueue queue{[this](std::exception_ptr const& error) { runtime_errors.push_back(Describe(error)); }};
	std::shared_ptr<UiTimerHost> timers = CreateUiTimerHost([this](std::exception_ptr const& error) { runtime_errors.push_back(Describe(error)); });
	AppRuntime runtime;
	std::unique_ptr<GuiWindow> window;
	std::mutex post_mutex;
	std::condition_variable post_changed;
	std::uint64_t posts = 0;
	bool completed = false;
	std::string failure;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(10);
		while (!done()) {
			Require(Clock::now() < deadline, "Audio content UI condition exceeded finite deadline");
			Require(GetApplication()->RunOneCycle(), "Unexpected native quit while awaiting audio content");
			Require(runtime_errors.empty(), runtime_errors.empty() ? "" : runtime_errors.back());
		}
	}
	void Barrier() {
		bool completed = false;
		queue.Hooks().invoke_main([&] { completed = true; });
		Until([&] { return completed; });
	}
	std::uint64_t Posts() {
		std::scoped_lock lock(post_mutex);
		return posts;
	}
	void WaitPost(std::uint64_t before) {
		std::unique_lock lock(post_mutex);
		Require(post_changed.wait_for(lock, std::chrono::seconds(10), [&] { return posts > before; }), "Worker never queued its content publication");
	}
	void Open(AudioSession& session, char const *path) {
		session.Open(path, "PCM");
		Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().loaded && session.Snapshot().path == path && session.Snapshot().last_open.opened, "Audio source was not accepted");
		Barrier();
	}
	AudioContentDataSnapshot Ready(AudioSession& session, std::uint64_t id) {
		Until([&] {auto const& value=session.ContentSnapshot();return value.request_id==id && !value.pending; });
		auto value = session.ContentSnapshot();
		Require(value.error.empty(), value.error);
		auto keys = PlanVisibleContentTiles(value.viewport);
		Require(!keys.empty() && value.tiles.size() == keys.size(), "Ready content did not contain every visible payload");
		for (std::size_t i = 0; i < keys.size(); ++i)
			Require(value.tiles[i]->key.tile == keys[i], "Ready content keys differ from actual generation/viewport");
		return value;
	}
	void Play(AudioSession& session) {
		auto id = session.PlayRange(0, 50);
		Until([&] { return session.Snapshot().playing || (!session.Snapshot().starting && !session.Snapshot().error.empty()); });
		Require(session.Snapshot().playing && session.Snapshot().playback_id == id, "Silent player failed its normal session start");
	}
	void Stop(AudioSession& session) {
		session.Stop();
		Until([&] {auto const& state=session.Snapshot();return !state.playing && !state.starting && !state.stopping; });
	}
	void Finish(AudioSession& session, Observer& observer, PlayerControl const& player) {
		auto notifications = observer.content.size();
		session.Shutdown();
		queue.Flush();
		Require(observer.content.size() == notifications && !observer.wrong_thread, "Shutdown delivered late content or a callback ran off UI thread");
		Require(player.created > 0 && player.created == player.destroyed && !player.invalid_lifetime && !player.wrong_thread, "Content integration broke player ownership/destruction order");
	}
	static void CheckSource(SourceControl const& source) {
		Require(!source.alive && source.active_reads == 0 && !source.destroyed_during_read && !source.wrong_thread && !source.read_unknown, "Content source was destroyed during analysis, accessed on UI, or read unknown audio");
	}
	void RealPcm() {
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), {}, PlayerFactory(player));
		Open(session, "content-waveform.wav");
		auto request = Waveform();
		auto id = session.RequestContent(request);
		Require(id && session.ContentSnapshot().request_id == id && session.ContentSnapshot().pending, "Content request identity was not published synchronously");
		auto wave = Ready(session, id);
		Require(wave.source_generation == session.Snapshot().source_generation && wave.viewport.generation != request.viewport.generation, "Session accepted caller worker generation");
		Require(std::abs(Endpoint(wave, 32, 0)) < 0.0001f && std::abs(Endpoint(wave, 32, 1) - 0.75f) < 0.0001f && std::abs(Endpoint(wave, 32, 3) - 0.5f) < 0.0001f && std::abs(Endpoint(wave, 96, 0) + 0.75f) < 0.0001f && std::abs(Endpoint(wave, 96, 2) + 0.5f) < 0.0001f, "Real PCM waveform payload lost independent positive/negative endpoints or averages");
		session.Open("content-spectrum.wav", "PCM");
		Require(session.ContentSnapshot().request_id == 0 && session.ContentSnapshot().tiles.empty(), "Open did not immediately invalidate content");
		Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().loaded && session.Snapshot().path == "content-spectrum.wav", "Real spectrum PCM did not open");
		// The production provider factory normalizes low sample rates. FFT bins
		// describe the accepted source, not the original WAV header's rate.
		auto rate = session.Snapshot().sample_rate;
		Require(rate >= 32000 && session.Snapshot().total_samples == rate && (512 * 256) % rate == 0 && (2048 * 256) % rate == 0, "Accepted PCM metadata does not preserve the one-second fixture or exact FFT bins");
		auto low_band = (512 * 256 / rate) * 96 / 128;
		auto high_band = (2048 * 256 / rate) * 96 / 128;
		auto spectrum = Ready(session, session.RequestContent(Spectrum(0, 128, rate)));
		Require(spectrum.source_generation != wave.source_generation && spectrum.spectrum_band_plan && spectrum.spectrum_band_plan->output_height == 96, "Successful source change retained old content identity");
		std::array powers{SpectrumPower(spectrum, 24, low_band), SpectrumPower(spectrum, 24, high_band), SpectrumPower(spectrum, 88, high_band), SpectrumPower(spectrum, 88, low_band)};
		std::ofstream diagnostic("audio-content-spectrum.txt");
		diagnostic << "wav_sample_rate=" << SampleRate << " accepted_sample_rate=" << rate << " total_samples=" << session.Snapshot().total_samples
				   << " fft_size=256 low_hz=512 high_hz=2048 low_band=" << low_band << " high_band=" << high_band
				   << " left_low=" << powers[0] << " left_high=" << powers[1] << " right_high=" << powers[2] << " right_low=" << powers[3] << '\n';
		diagnostic.close();
		Require(static_cast<bool>(diagnostic), "Could not retain actual PCM metadata and spectrum powers");
		Require(powers[0] > 1.2f && powers[1] < 0.01f && powers[2] > 1.2f && powers[3] < 0.01f, "Real PCM spectrum payload did not locate 512/2048-Hz bands");
		auto mono_request = Spectrum(0, 128, rate);
		mono_request.analysis.source_mode = ContentSourceMode::FloatInterleaved;
		auto mono = Ready(session, session.RequestContent(mono_request));
		for (auto mode : {SpectrumChannelMode::PerBinMaxPower, SpectrumChannelMode::PerBinAveragePower}) {
			mono_request.analysis.spectrum_channel_mode = mode;
			auto reduced = Ready(session, session.RequestContent(mono_request));
			Require(reduced.viewport.generation == mono.viewport.generation && reduced.tiles.size() == mono.tiles.size(), "Single-channel reduction changed effective analysis identity");
			for (std::size_t i = 0; i < mono.tiles.size(); ++i)
				Require(reduced.tiles[i]->primary == mono.tiles[i]->primary, "Single-channel per-bin reduction differs from ordinary mono spectrum");
		}
		Require(observer.errors.empty(), "Successful PCM content reported a playback/session error");
		Finish(session, observer, *player);
		Observer stereo_observer;
		auto stereo_player = std::make_shared<PlayerControl>();
		AudioSession stereo(stereo_observer.Callbacks(), [](auto const&, auto, auto&, auto const&) { return std::make_unique<AntiPhaseSource>(); }, PlayerFactory(stereo_player));
		Open(stereo, "anti-phase.audio");
		auto stereo_request = Spectrum();
		stereo_request.analysis.source_mode = ContentSourceMode::FloatInterleaved;
		auto cancelled = Ready(stereo, stereo.RequestContent(stereo_request));
		constexpr int tone_band = (512 * 256 / SampleRate) * 96 / 128;
		Require(SpectrumPower(cancelled, 24, tone_band) < .001f, "Opposite-phase stereo did not cancel in time-domain mono downmix");
		stereo_request.analysis.spectrum_channel_mode = SpectrumChannelMode::PerBinMaxPower;
		auto maximum = Ready(stereo, stereo.RequestContent(stereo_request));
		stereo_request.analysis.spectrum_channel_mode = SpectrumChannelMode::PerBinAveragePower;
		auto average = Ready(stereo, stereo.RequestContent(stereo_request));
		Require(SpectrumPower(maximum, 24, tone_band) > 1.2f && std::abs(SpectrumPower(maximum, 24, tone_band) - SpectrumPower(average, 24, tone_band)) < .00001f,
				"Real stereo per-bin reduction was normalized to mono or lost opposite-phase channel energy");
		Require(maximum.viewport.generation != cancelled.viewport.generation && average.viewport.generation != maximum.viewport.generation, "Distinct stereo channel analysis modes shared a stale generation");
		Finish(stereo, stereo_observer, *stereo_player);
		Pass("AudioContentRealPcmPublishesWaveformAndSpectrumPayloads");
	}
	void Invalid() {
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), {}, PlayerFactory(player));
		Open(session, "content-waveform.wav");
		auto active = Ready(session, session.RequestContent(Waveform()));
		std::vector<AudioContentRequest> bad;
		auto add = [&](auto change) {auto request=Waveform();change(request);bad.push_back(std::move(request)); };
		add([](auto& r) { r.analysis.spectrum_derivation_size = 7; });
		add([](auto& r) { r.analysis.milliseconds_per_pixel = std::numeric_limits<double>::quiet_NaN(); });
		add([](auto& r) { r.analysis.source_mode = static_cast<ContentSourceMode>(99); });
		add([](auto& r) { r.viewport.column_count = 0; });
		add([](auto& r) { r.viewport.first_column = std::numeric_limits<std::uint64_t>::max(); });
		add([](auto& r) { r.viewport.tile_column_count = 513; });
		add([](auto& r) { r.viewport.prefetch_tile_count = kMaximumContentPrefetchTileCount + 1; });
		add([](auto& r) { r.cache_budget_bytes = 0; });
		add([](auto& r) { r.spectrum_band_plan = Spectrum().spectrum_band_plan; });
		auto missing = Spectrum();
		missing.spectrum_band_plan.reset();
		bad.push_back(missing);
		auto mismatched = Spectrum();
		mismatched.viewport.spectrum_bin_count = 64;
		bad.push_back(mismatched);
		auto count = observer.content.size();
		for (auto const& request : bad) {
			bool rejected = false;
			try {
				session.RequestContent(request);
			}
			catch (agi::InvalidInputException const&) {
				rejected = true;
			}
			Require(rejected && session.ContentSnapshot() == active && observer.content.size() == count, "Invalid request mutated the active content snapshot or callback history");
		}
		Finish(session, observer, *player);
		Pass("AudioContentRejectsInvalidRequestsWithoutChangingSnapshot");
	}
	void Progressive() {
		auto source = std::make_shared<SourceControl>();
		source->initial_ready = 1024;
		Sources sources{.values = {{"progressive.audio", source}}, .opening = {}};
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
		Open(session, "progressive.audio");
		auto id = session.RequestContent(Waveform());
		Until([&] {auto const& value=session.ContentSnapshot();return value.request_id==id && value.tiles.size()==1; });
		auto partial = session.ContentSnapshot();
		Require(partial.pending && partial.error.empty() && partial.decoded_samples == 1024 && partial.tiles[0]->key.tile.tile_index == 0 && source->reads > 0 && !source->read_unknown, "Partial decoder frontier was treated as complete/silent audio");
		auto first = partial.tiles[0];
		source->Ready(2048);
		auto full = Ready(session, id);
		Require(full.decoded_samples == 2048 && full.tiles.size() == 2 && full.tiles[0] == first && std::abs(Endpoint(full, 96, 0) + 0.75f) < 0.0001f, "Decoder frontier did not complete the same viewport from retained and newly ready tiles");
		Finish(session, observer, *player);
		CheckSource(*source);
		Pass("AudioContentCompletesProgressiveDecodeWithoutReadingUnknownSamples");
	}
	void Superseded() {
		auto source = std::make_shared<SourceControl>();
		Sources sources{.values = {{"superseded.audio", source}}, .opening = {}};
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
		Open(session, "superseded.audio");
		Ready(session, session.RequestContent(Waveform(0, 64)));
		Barrier();
		// Re-request a cached viewport and hold the real UI queue until its worker publication is accepted.
		auto reads = source->reads.load();
		auto before = Posts();
		auto old = session.RequestContent(Waveform(0, 64));
		WaitPost(before);
		Require(session.ContentSnapshot().request_id == old && session.ContentSnapshot().pending && source->reads == reads, "Queued-ready fixture unexpectedly performed another provider read or UI completion");
		auto begin = observer.content.size();
		auto latest = session.RequestContent(Waveform(64, 64));
		Ready(session, latest);
		for (std::size_t i = begin; i < observer.content.size(); ++i)
			Require(observer.content[i].request_id == latest, "Queued old viewport escaped session identity guard");
		for (bool fail : {false, true}) {
			auto failures = source->failed_reads.load();
			auto gate = source->Block(fail);
			auto release = agi::make_scope_exit([&] { gate->Release(); });
			old = session.RequestContent(Spectrum(0, 64));
			gate->WaitEntered();
			begin = observer.content.size();
			latest = session.RequestContent(Waveform(128, 64));
			gate->Release();
			Ready(session, latest);
			Require(source->failed_reads == failures + (fail ? 2 : 0) && source->remaining_failures == 0, "Superseded read did not exercise both checked-read failures");
			for (std::size_t i = begin; i < observer.content.size(); ++i)
				Require(observer.content[i].request_id == latest && observer.content[i].error.empty(), "In-flight old analysis ready/error replaced the latest request");
		}
		// Process only the worker's initial pending envelope, then hold the error publication itself.
		auto failures = source->failed_reads.load();
		auto gate = source->Block(true);
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		old = session.RequestContent(Spectrum(64, 64));
		gate->WaitEntered();
		Until([&] { return session.ContentSnapshot().request_id == old && session.ContentSnapshot().viewport.generation.provider != 0; });
		before = Posts();
		gate->Release();
		WaitPost(before);
		Require(source->failed_reads == failures + 2 && source->remaining_failures == 0, "Queued-error fixture did not exhaust the existing checked-read retry");
		begin = observer.content.size();
		latest = session.RequestContent(Waveform(192, 64));
		Ready(session, latest);
		for (std::size_t i = begin; i < observer.content.size(); ++i)
			Require(observer.content[i].request_id == latest && observer.content[i].error.empty(), "Already queued stale content error was delivered after supersession");
		Require(observer.errors.empty(), "Superseded content failure escaped as a session/player error");
		Finish(session, observer, *player);
		CheckSource(*source);
		Pass("AudioContentSupersedesQueuedAndInFlightReadyAndErrors");
	}
	void FailureAndPlayback() {
		auto source = std::make_shared<SourceControl>();
		source->initial_ready = 4096;
		Sources sources{.values = {{"recovery.audio", source}}, .opening = {}};
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
		std::uint64_t id = 0;
		std::shared_ptr<Gate> gate;
		auto release = agi::make_scope_exit([&] { if (gate) gate->Release(); });
		std::string_view phase = "open source";
		try {
			Open(session, "recovery.audio");
			phase = "initial play";
			Play(session);
			gate = source->Block(true);
			phase = "enter failing content read";
			id = session.RequestContent(Waveform());
			gate->WaitEntered();
			phase = "stop while content read is blocked";
			Stop(session);
			Require(session.ContentSnapshot().request_id == id && session.ContentSnapshot().pending && source->active_reads == 1, "Stop cancelled or joined independent content work");
			phase = "play while content read is blocked";
			Play(session);
			Require(session.ContentSnapshot().request_id == id && session.ContentSnapshot().pending, "Play revoked the content request");
			source->Ready(source->total);
			gate->Release();
			phase = "publish content error after frontier advance";
			Until([&] { return !session.ContentSnapshot().error.empty(); });
			auto failed = session.ContentSnapshot();
			Require(source->failed_reads == 2 && source->remaining_failures == 0, "Content failure did not exhaust exactly the existing checked-read retry");
			Require(failed.request_id == id && !failed.pending && failed.error.find("controlled audio content read failure") != std::string::npos && session.Snapshot().loaded && session.Snapshot().playing && player->created == 1 && player->destroyed == 0 && source->alive && observer.errors.empty(), "Content failure/decoder-frontier refresh destroyed playback or hid the read error");
			phase = "stop with retained content error";
			Stop(session);
			Require(session.ContentSnapshot() == failed, "Stop changed retained content failure");
			phase = "recover with explicit content request";
			auto recovered = Ready(session, session.RequestContent(Waveform(128, 64)));
			Require(recovered.request_id != id && recovered.source_generation == failed.source_generation && recovered.error.empty(), "Explicit content request did not recover on the existing source");
			phase = "play with recovered content";
			Play(session);
			phase = "stop with recovered content";
			Stop(session);
			Require(session.ContentSnapshot() == recovered && player->plays >= 3, "Play/Stop altered ready content or failed normal playback commands");
			phase = "shutdown after content recovery";
			Finish(session, observer, *player);
			CheckSource(*source);
		}
		catch (...) {
			auto error = Describe(std::current_exception());
			auto const& state = session.Snapshot();
			auto const& content = session.ContentSnapshot();
			std::ofstream diagnostic("audio-content-failure-playback.txt");
			diagnostic << "phase=" << phase << "\nerror=" << error
					   << "\nsession loaded=" << state.loaded << " opening=" << state.opening << " starting=" << state.starting
					   << " stopping=" << state.stopping << " playing=" << state.playing << " completed=" << state.completed
					   << " generation=" << state.source_generation << " playback_id=" << state.playback_id
					   << " decoded=" << state.decoded_samples << " total=" << state.total_samples << " error=" << state.error
					   << "\ncontent expected_request=" << id << " request=" << content.request_id << " generation=" << content.source_generation
					   << " worker_provider=" << content.viewport.generation.provider << " worker_analysis=" << content.viewport.generation.analysis
					   << " pending=" << content.pending << " decoded=" << content.decoded_samples << " tiles=" << content.tiles.size() << " error=" << content.error
					   << "\nplayer created=" << player->created << " destroyed=" << player->destroyed << " plays=" << player->plays
					   << " stops=" << player->stops << " playing=" << player->playing
					   << "\nsource alive=" << source->alive << " reads=" << source->reads << " active_reads=" << source->active_reads
					   << " failed_reads=" << source->failed_reads << " last_start=" << source->last_read_start << " last_count=" << source->last_read_count
					   << " remaining_failures=" << source->remaining_failures << " read_unknown=" << source->read_unknown
					   << "\ncallbacks content=" << observer.content.size() << " errors=" << observer.errors.size() << " posts=" << Posts() << '\n';
			for (auto const& value : observer.content)
				diagnostic << "callback request=" << value.request_id << " generation=" << value.source_generation << " pending=" << value.pending
						   << " decoded=" << value.decoded_samples << " tiles=" << value.tiles.size() << " error=" << value.error << '\n';
			throw std::runtime_error("FailureAndPlayback [" + std::string(phase) + "]: " + error);
		}
		Pass("AudioContentFailurePreservesPlayerAndNewRequestRecovers");
	}
	void Cancel() {
		auto source = std::make_shared<SourceControl>();
		Sources sources{.values = {{"cancel-content.audio", source}}, .opening = {}};
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
		Open(session, "cancel-content.audio");
		auto gate = source->Block(false, 1024);
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		auto id = session.RequestContent(Waveform());
		gate->WaitEntered();
		Until([&] { return session.ContentSnapshot().tiles.size() == 1; });
		auto partial = session.ContentSnapshot();
		auto started = Clock::now();
		session.CancelContent();
		auto cancelled = session.ContentSnapshot();
		Require(Clock::now() - started < std::chrono::seconds(1) && cancelled.request_id == 0 && !cancelled.pending && cancelled.tiles == partial.tiles && cancelled.source_generation == partial.source_generation && cancelled.error == partial.error && source->active_reads == 1, "CancelContent joined on UI or discarded the ready payloads");
		gate->Release();
		Play(session);
		Stop(session);
		Barrier();
		Require(session.ContentSnapshot() == cancelled, "Cancelled content received a late publication");
		auto next = Ready(session, session.RequestContent(Waveform()));
		Require(next.request_id != id && next.source_generation == partial.source_generation, "New content request failed after asynchronous cancellation/join");
		Finish(session, observer, *player);
		CheckSource(*source);
		Pass("AudioContentCancelRevokesPendingButRetainsReadyTiles");
	}
	void OpenFailure() {
		auto source = std::make_shared<SourceControl>();
		Sources sources{.values = {{"accepted.audio", source}}, .opening = std::make_shared<Gate>()};
		Observer observer;
		auto player = std::make_shared<PlayerControl>();
		AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
		Open(session, "accepted.audio");
		auto first = Ready(session, session.RequestContent(Waveform()));
		session.Open("failed.audio");
		Require(session.ContentSnapshot().tiles.empty() && session.ContentSnapshot().request_id == 0, "Failed-open attempt did not initially clear content");
		Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().loaded && session.Snapshot().path == "accepted.audio" && source->alive && player->destroyed == 0, "Failed open discarded the accepted source/player");
		auto after_failure = Ready(session, session.RequestContent(Waveform()));
		Require(after_failure.source_generation == first.source_generation, "Failed-open recovery changed accepted source identity");
		auto release = agi::make_scope_exit([&] { sources.opening->Release(); });
		session.Open("cancelled.audio");
		sources.opening->WaitEntered();
		session.CancelOpen();
		sources.opening->Release();
		Require(!session.Snapshot().opening && session.Snapshot().loaded && session.Snapshot().path == "accepted.audio" && session.ContentSnapshot().tiles.empty(), "Cancelled open lost accepted source or restored stale content");
		auto after_cancel = Ready(session, session.RequestContent(Waveform()));
		Require(after_cancel.source_generation == first.source_generation && source->alive, "Cancelled-open source could not accept a fresh content request");
		Finish(session, observer, *player);
		CheckSource(*source);
		Pass("AudioContentFailedAndCancelledOpenRetainsReusableSource");
	}
	void Lifetime() {
		for (int mode = 0; mode < 3; ++mode) {
			auto source = std::make_shared<SourceControl>();
			auto replacement = std::make_shared<SourceControl>();
			replacement->magnitude = 12288;
			Sources sources{.values = {{"lifetime.audio", source}, {"replacement.audio", replacement}}, .opening = {}};
			Observer observer;
			auto player = std::make_shared<PlayerControl>();
			AudioSession session(observer.Callbacks(), sources.Factory(), PlayerFactory(player));
			Open(session, "lifetime.audio");
			if (mode != 2)
				Play(session);
			auto gate = source->Block();
			auto release = agi::make_scope_exit([&] { gate->Release(); });
			session.RequestContent(Waveform());
			gate->WaitEntered();
			if (mode == 2) {
				std::mutex mutex;
				std::condition_variable changed;
				bool returned = false;
				bool returned_early = false;
				bool held_source = false;
				std::jthread unblock([&] {std::unique_lock lock(mutex);returned_early=changed.wait_for(lock,std::chrono::milliseconds(100),[&]{return returned;});held_source=source->alive && source->active_reads==1;lock.unlock();gate->Release(); });
				auto callbacks = observer.content.size();
				session.Shutdown();
				{
					std::scoped_lock lock(mutex);
					returned = true;
				}
				changed.notify_all();
				unblock.join();
				queue.Flush();
				Require(!returned_early && held_source && observer.content.size() == callbacks, "Shutdown returned before analysis join or delivered callbacks after lifetime expiry");
			}
			else {
				auto generation = session.Snapshot().source_generation;
				auto stops = player->stops.load();
				auto begin = Clock::now();
				if (mode == 0)
					session.Open("replacement.audio");
				else
					session.Close();
				Require(Clock::now() - begin < std::chrono::seconds(1) && source->alive && source->active_reads == 1 && session.ContentSnapshot().request_id == 0 && session.ContentSnapshot().tiles.empty(), "Open/Close blocked the UI or destroyed a provider still borrowed by analysis");
				Until([&] { return player->stops > stops && !player->playing; });
				Require(source->alive && source->active_reads == 1, "Playback stopped only after content join released the blocked provider");
				gate->Release();
				if (mode == 0) {
					Until([&] { return !session.Snapshot().opening && !source->alive; });
					Require(session.Snapshot().loaded && session.Snapshot().path == "replacement.audio" && session.Snapshot().source_generation != generation && !source->alive, "Successful replacement did not retire old source after analysis joined");
					auto content = Ready(session, session.RequestContent(Waveform()));
					Require(std::abs(Endpoint(content, 32, 1) - 0.375f) < 0.0001f, "Replacement source received old content bytes");
				}
				else
					Until([&] { return !source->alive; });
			}
			Finish(session, observer, *player);
			CheckSource(*source);
			if (mode == 0)
				CheckSource(*replacement);
		}
		Pass("AudioContentReplacementCloseAndShutdownJoinBeforeProviderDestruction");
	}

	public:
	~ContentSmoke() {
		queue.Flush();
		window.reset();
		runtime.Shutdown();
		queue.Close();
	}
	void Run() {
		Require(static_cast<bool>(report), "Cannot open audio content result report");
		aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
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
		hooks.invoke_main = [this, post](agi::dispatch::Thunk task) {post(std::move(task));{std::scoped_lock lock(post_mutex);++posts;}post_changed.notify_all(); };
		options.main_queue_hooks = std::move(hooks);
		options.ui_timer_host = timers;
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Content runtime initialization failed: " + error);
		WritePcm("content-waveform.wav", false);
		WritePcm("content-spectrum.wav", true);
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetClientSize(Size(320, 200));
		GetApplication()->DelayExecuteInMainThread([this] {try{RealPcm();Invalid();Progressive();Superseded();FailureAndPlayback();Cancel();OpenFailure();Lifetime();Require(runtime_errors.empty(),"Unexpected runtime callback error");completed=true;}catch(...){failure=Describe(std::current_exception());}window->Close(); }, 0);
		GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "Audio content suite did not complete");
		report << "STATUS passed\n"
			   << std::flush;
	}
};
}
void GuiMain() {
	try {
		ContentSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("audio-content-result.txt", std::ios::app) << "STATUS failed\n"
																 << Describe(std::current_exception()) << '\n';
	}
}
