#include "audio_player_miniaudio.h"
#include "audio_player_selection.h"
#include "options.h"
#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_GENERATION
#define MA_NO_NULL
#define MA_NO_DSOUND
#define MA_NO_WINMM
#define MA_NO_JACK
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#undef GetMessage

namespace {
constexpr char device_option[] = "Player/Audio/miniaudio/Device";
void Check(ma_result result, char const *operation) {
	if (result != MA_SUCCESS) throw AudioPlayerOpenError(std::string(operation) + ": " + ma_result_description(result));
}

struct Output {
	ma_device_id id;
	std::string name;
	std::string key;
};

// Save the backend's persistent endpoint identifier, never the enumeration index.
std::string DeviceKey(ma_backend backend, ma_device_id const& id) {
	std::string key = std::string(ma_get_backend_name(backend)) + ":";
	switch (backend) {
		case ma_backend_wasapi:
			for (auto c : id.wasapi) {
				if (!c) break;
				for (int shift = 12; shift >= 0; shift -= 4) key += "0123456789abcdef"[(c >> shift) & 15];
			}
			return key;
		case ma_backend_pulseaudio: return key + id.pulse;
		case ma_backend_alsa:
			// ALSA advertises a discard plugin even with MA_NO_NULL.
			if (std::strcmp(id.alsa, "null") == 0) return {};
			return key + id.alsa;
		case ma_backend_coreaudio: return key + id.coreaudio;
		default: return {};
	}
}
struct Context {
	ma_context value{};
	Context() { Check(ma_context_init(nullptr, 0, nullptr, &value), "Initialize miniaudio"); }
	~Context() { ma_context_uninit(&value); }
	Context(Context const&) = delete;
	Context& operator=(Context const&) = delete;
	std::vector<Output> Outputs() {
		ma_device_info *info = nullptr;
		ma_uint32 count = 0;
		Check(ma_context_get_devices(&value, &info, &count, nullptr, nullptr), "Enumerate audio outputs");
		std::vector<Output> outputs;
		for (ma_uint32 i = 0; i < count; ++i) {
			auto key = DeviceKey(value.backend, info[i].id);
			if (!key.empty()) outputs.push_back({.id = info[i].id, .name = info[i].name, .key = std::move(key)});
		}
		return outputs;
	}
};

ma_format Format(agi::AudioProvider const& source) {
	if (source.AreSamplesFloat()) {
		if (source.GetBytesPerSample() == 4) return ma_format_f32;
	}
	else
		switch (source.GetBytesPerSample()) {
			case 1: return ma_format_u8;
			case 2: return ma_format_s16;
			case 3: return ma_format_s24;
			case 4: return ma_format_s32;
		}
	throw AudioPlayerOpenError("Unsupported miniaudio source format");
}

class Player final : public AudioPlayer {
	Context context;
	ma_device device{};
	ma_format format;
	ma_uint32 channels;
	size_t stride;
	std::vector<unsigned char> buffer;
	int64_t capacity;
	// Only the worker writes PCM. A read can outlive Stop, but only its own
	// generation can publish it. Render never waits for the control thread.
	uint64_t generation = 0;
	std::atomic<int64_t> written{0}, read{0}, end{0}, consumed{0};
	std::atomic<bool> playing{false};
	bool running = false;
	std::atomic<bool> failed{false}, stopping{false};
	// A callback submits PCM ahead of the endpoint. Delay the clock by the
	// negotiated buffer, tracking which frames were audio across underruns.
	std::vector<unsigned char> pending;
	size_t next_pending = 0;
	unsigned prime_periods = 0;
	// The worker serializes control changes with mutex. Only a range change
	// or Stop can exclude Render, never decoding or polling the cursor.
	mutable std::mutex mutex;
	std::mutex render_mutex;
	std::condition_variable_any wake;
	std::jthread worker;

	bool LostDevice() const {
		return failed || (running && ma_device_get_state(&device) == ma_device_state_stopped);
	}

	void Run(std::stop_token const& stop) {
		using namespace std::chrono_literals;
		std::unique_lock lock(mutex);
		while (!stop.stop_requested()) {
			if (LostDevice()) {
				failed = true;
				return;
			}
			if (!playing) {
				if (!running) {
					wake.wait(lock, stop, [&] { return playing.load(); });
					continue;
				}
				// On WASAPI, streaming silence after an interrupted range keeps
				// queued audio audible longer. Coalesce immediate replays only.
				auto idle = context.value.backend == ma_backend_wasapi && read > consumed ? 2ms : 1s;
				if (wake.wait_for(lock, stop, idle, [&] { return playing.load(); }) || stop.stop_requested()) continue;
				if (LostDevice()) {
					failed = true;
					return;
				}
				running = false;
				stopping = true;
				lock.unlock();
				if (ma_device_stop(&device) != MA_SUCCESS) failed = true;
				lock.lock();
				continue;
			}
			// Prime the ring before starting the endpoint. The backend can
			// request its first frames synchronously inside ma_device_start.
			if (!running && written > read) {
				stopping = false;
				prime_periods = context.value.backend == ma_backend_wasapi ? 2 : 0;
				lock.unlock();
				auto result = ma_device_start(&device);
				if (result != MA_SUCCESS) {
					failed = true;
					LOG_E("audio/player/miniaudio") << "Start failed: " << ma_result_description(result);
					return;
				}
				lock.lock();
				running = true;
				continue;
			}
			auto pos = written.load();
			auto offset = pos % capacity;
			auto n = std::min({end - pos, capacity - offset, capacity - (pos - read), int64_t{1024}});
			if (n <= 0) {
				wake.wait_for(lock, stop, 2ms, [&] { return !playing || (written < end && written - read < capacity); });
				continue;
			}
			auto batch = generation;
			lock.unlock();
			try {
				provider->GetAudioChecked(buffer.data() + offset * stride, pos, n);
			}
			catch (...) {
				LOG_E("audio/player/miniaudio") << "Audio provider read failed";
				lock.lock();
				if (batch == generation) playing = false;
				continue;
			}
			lock.lock();
			if (batch == generation && playing) written = pos + n;
		}
	}

	void SetRange(int64_t start, int64_t count) {
		++generation;
		start = std::clamp<int64_t>(start, 0, provider->GetNumSamples());
		read = written = consumed = start;
		end = start + std::clamp<int64_t>(count, 0, provider->GetNumSamples() - start);
		std::ranges::fill(pending, 0);
		next_pending = 0;
		playing = end > start && !failed;
		wake.notify_one();
	}

	void CopyFrames(float *out, int64_t offset, int64_t frames) const noexcept {
		auto const *source = buffer.data() + offset * stride;
		auto samples = frames * channels;
		if (format == ma_format_u8) {
			// Provider silence is exactly 128. miniaudio maps the midpoint to 127.5.
			std::transform(source, source + samples, out, [](unsigned char value) { return (value - 128) / 128.f; });
		}
		else {
			ma_pcm_convert(out, ma_format_f32, source, format, samples, ma_dither_mode_none);
		}
	}

	void Render(float *out, ma_uint32 frames) noexcept {
		ma_silence_pcm_frames(out, frames, ma_format_f32, channels);
		std::unique_lock lock(render_mutex, std::try_to_lock);
		if (!lock || !playing || failed) return;
		// One silent period still lost opening transients in WASAPI loopback.
		// Only prime on a cold start, without advancing source time.
		if (prime_periods) {
			--prime_periods;
			return;
		}
		auto pos = read.load();
		auto limit = end.load();
		auto count = std::min<int64_t>(frames, std::min(limit, written.load()) - pos);
		if (count > 0) {
			auto offset = pos % capacity;
			auto first = std::min(count, capacity - offset);
			CopyFrames(out, offset, first);
			if (count > first) CopyFrames(out + first * channels, 0, count - first);
			pos += count;
			read = pos;
		}
		auto played = consumed.load();
		for (ma_uint32 i = 0; i < frames; ++i) {
			played += pending[next_pending];
			pending[next_pending] = std::cmp_less(i, count);
			if (++next_pending == pending.size()) next_pending = 0;
		}
		consumed = played;
		if (played >= end) playing = false;
	}

	public:
	explicit Player(agi::AudioProvider *source) : AudioPlayer(source), format(Format(*source)), channels(source->GetChannels()), stride(ma_get_bytes_per_frame(format, channels)), capacity(source->GetSampleRate() / 10) {
		if (!channels || channels > MA_MAX_CHANNELS || capacity <= 0) throw AudioPlayerOpenError("Invalid miniaudio source format");
		buffer.resize(capacity * stride);
		auto cfg = ma_device_config_init(ma_device_type_playback);
		// Only the float output path clips after master gain. Integer gain can wrap.
		cfg.playback.format = ma_format_f32;
		cfg.playback.channels = channels;
		cfg.sampleRate = source->GetSampleRate();
		cfg.periodSizeInMilliseconds = 10;
		cfg.periods = 3;
		cfg.pUserData = this;
		cfg.dataCallback = [](ma_device *d, void *out, void const *, ma_uint32 n) noexcept { static_cast<Player *>(d->pUserData)->Render(static_cast<float *>(out), n); };
		cfg.notificationCallback = [](ma_device_notification const *event) noexcept {
			auto& self = *static_cast<Player *>(event->pDevice->pUserData);
			if ((event->type == ma_device_notification_type_stopped && !self.stopping.load()) || event->type == ma_device_notification_type_interruption_began) {
				self.failed = true;
			}
		};
		auto key = OPT_GET(device_option)->GetString();
		std::vector<Output> outputs;
		if (!key.empty() && key != "default") {
			outputs = context.Outputs();
			auto found = std::ranges::find(outputs, key, &Output::key);
			if (found != outputs.end())
				cfg.playback.pDeviceID = &found->id;
			else
				LOG_W("audio/player/miniaudio") << "Preferred output unavailable; using system default";
		}
		auto result = ma_device_init(&context.value, &cfg, &device);
		if (result != MA_SUCCESS && cfg.playback.pDeviceID) {
			LOG_W("audio/player/miniaudio") << "Preferred output failed: " << ma_result_description(result) << "; using system default";
			cfg.playback.pDeviceID = nullptr;
			result = ma_device_init(&context.value, &cfg, &device);
		}
		Check(result, "Open miniaudio output");
		auto cleanup = agi::make_scope_exit([&] { ma_device_uninit(&device); });
		auto const& output = device.playback;
		if (!output.internalSampleRate) throw AudioPlayerOpenError("Invalid output sample rate");
		auto latency = (static_cast<int64_t>(output.internalPeriodSizeInFrames) * output.internalPeriods * device.sampleRate + output.internalSampleRate - 1) / output.internalSampleRate;
		pending.resize(std::max<int64_t>(latency, 1));
		LOG_I("audio/player/miniaudio") << ma_get_backend_name(context.value.backend) << " " << device.playback.name << " rate=" << device.playback.internalSampleRate << " period=" << device.playback.internalPeriodSizeInFrames << " count=" << device.playback.internalPeriods;
		worker = std::jthread([this](std::stop_token const& stop) { Run(stop); });
		cleanup.release();
	}
	~Player() override {
		Stop();
		worker.request_stop();
		worker.join();
		stopping = true;
		ma_device_uninit(&device);
	}
	void Play(int64_t start, int64_t count) override {
		std::scoped_lock lock(mutex, render_mutex);
		if (LostDevice()) failed = true;
		SetRange(start, count);
	}
	void Stop() override {
		std::scoped_lock lock(mutex, render_mutex);
		if (LostDevice()) failed = true;
		playing = false;
		wake.notify_one();
	}
	bool IsPlaying() override {
		std::scoped_lock lock(mutex);
		return playing && !LostDevice();
	}
	bool NeedsDeviceRecovery() const override {
		std::scoped_lock lock(mutex);
		return LostDevice();
	}
	void SetVolume(double volume) override {
		if (ma_device_set_master_volume(&device, static_cast<float>(volume)) != MA_SUCCESS) LOG_E("audio/player/miniaudio") << "Invalid volume";
	}
	int64_t GetCurrentPosition() override { return consumed; }
	int64_t GetEndPosition() override { return end; }
	void SetEndPosition(int64_t pos) override {
		std::scoped_lock lock(mutex, render_mutex);
		end = std::clamp<int64_t>(pos, 0, provider->GetNumSamples());
		if (playing && end <= consumed)
			playing = false;
		else if (playing && end < read) {
			auto cursor = consumed.load();
			SetRange(cursor, end - cursor);
			return;
		}
		wake.notify_one();
	}
};
}

std::unique_ptr<AudioPlayer> CreateMiniaudioPlayer(agi::AudioProvider *source, AudioPlayerHost const&) { return std::make_unique<Player>(source); }
bool IsMiniaudioPlayer(AudioPlayer const *player) { return dynamic_cast<Player const *>(player) != nullptr; }

std::vector<std::pair<std::string, std::string>> MiniaudioDevices() {
	std::vector<std::pair<std::string, std::string>> choices;
	try {
		auto outputs = Context().Outputs();
		for (auto const& item : outputs) {
			auto label = item.name;
			if (std::ranges::count(outputs, item.name, &Output::name) > 1) label += " (" + item.key + ")";
			choices.emplace_back(label, item.key);
		}
	}
	catch (AudioPlayerOpenError const& e) {
		LOG_W("audio/player/miniaudio") << e.GetMessage();
	}
	return choices;
}
void ImportMiniaudioDevice() {
	auto option = OPT_SET(device_option);
	auto name = OPT_GET("Player/Audio/PortAudio/Device Name")->GetString();
	if (!option->GetString().empty() || name.empty() || name == "Default") return;
	try {
		std::vector<std::pair<std::string, std::string>> outputs;
		for (auto const& item : Context().Outputs()) outputs.emplace_back(item.name, item.key);
		auto key = audio_selection::ImportDevice(option->GetString(), name, outputs);
		if (!key.empty())
			option->SetString(key);
		else
			LOG_W("audio/player/miniaudio") << "No unique match for PortAudio device; using system default";
	}
	catch (AudioPlayerOpenError const& e) {
		LOG_W("audio/player/miniaudio") << e.GetMessage();
	}
}