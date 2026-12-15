#include "audio_player_miniaudio.h"
#include "options.h"
#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <semaphore>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
class Markers final : public agi::AudioProvider {
	void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
		if (block.exchange(false)) {
			entered.release();
			if (!resume.try_acquire_for(2s)) timed_out = true;
		}
		if (stall.exchange(false)) std::this_thread::sleep_for(120ms);
		auto out = static_cast<int16_t *>(buffer);
		for (int64_t i = start; i < start + count; ++i) {
			auto value = static_cast<int16_t>((i % 48 < 24 ? 1 : -1) * 500);
			*out++ = i < 200 ? value : 0;
			*out++ = i >= sample_rate - 200 ? value : 0;
		}
		last = start + count;
	}

	public:
	mutable std::atomic<bool> stall{false}, block{false}, timed_out{false};
	mutable std::binary_semaphore entered{0}, resume{0};
	mutable std::atomic<int64_t> last{0};
	explicit Markers(int rate) {
		channels = 2;
		sample_rate = rate;
		bytes_per_sample = 2;
		num_samples = decoded_samples = rate * 3;
	}
};
void Require(bool ok, char const *msg) {
	if (!ok) throw std::runtime_error(msg);
}
void Wait(auto predicate) {
	auto deadline = Clock::now() + 3s;
	while (!predicate()) {
		Require(Clock::now() < deadline, "playback timed out");
		std::this_thread::sleep_for(2ms);
	}
}
class FormatProbe final : public agi::AudioProvider {
	void FillBuffer(void *buffer, int64_t, int64_t count) const override {
		std::fill_n(static_cast<unsigned char *>(buffer), count * channels * bytes_per_sample, bytes_per_sample == 1 ? 128 : 0);
	}

	public:
	FormatProbe(int bytes, int layout, bool floating) {
		channels = layout;
		sample_rate = 32000;
		bytes_per_sample = bytes;
		float_samples = floating;
		num_samples = decoded_samples = 32000;
	}
};

void CheckFormats() {
	FormatProbe invalid(5, 2, false);
	try {
		CreateMiniaudioPlayer(&invalid, {});
		throw std::runtime_error("invalid PCM format opened");
	}
	catch (AudioPlayerOpenError const& error) {
		Require(error.GetMessage().find("format") != std::string::npos, "unexpected format failure");
	}
	for (int bytes : {1, 2, 3, 4}) {
		FormatProbe source(bytes, bytes == 4 ? 6 : 1, bytes == 4);
		auto player = CreateMiniaudioPlayer(&source, {});
		Require(IsMiniaudioPlayer(player.get()), "active device preference owner not recognized");
		player->SetVolume(8.0);
		player->Play(12, 1601);
		Wait([&] { return !player->IsPlaying(); });
		Require(!player->NeedsDeviceRecovery() && player->GetCurrentPosition() == 1613, "converted frame count");
	}
}

void Exercise(int rate) {
	Markers provider(rate);
	auto p = CreateMiniaudioPlayer(&provider, {});
	p->SetVolume(0.5);
	auto start = Clock::now();
	p->Play(0, rate + 13);
	Wait([&] { return p->GetCurrentPosition() > 0; });
	std::cout << "rate=" << rate << " first_progress_ms=" << std::chrono::duration<double, std::milli>(Clock::now() - start).count();
	Wait([&] { return !p->IsPlaying(); });
	Require(!p->NeedsDeviceRecovery() && p->GetCurrentPosition() == rate + 13 && provider.last == rate + 13, "lost final frames");
	std::cout << " completion_ms=" << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << '\n';
	p->Play(42, 7);
	Wait([&] { return !p->IsPlaying(); });
	Require(p->GetCurrentPosition() == 49, "short range");
	p->Play(rate, rate);
	p->Play(0, rate);
	p->SetEndPosition(rate / 2);
	p->SetEndPosition(rate / 2 + 77);
	Wait([&] { return !p->IsPlaying(); });
	Require(p->GetCurrentPosition() == rate / 2 + 77, "end update");
	p->SetVolume(0);
	provider.stall = true;
	p->Play(100, rate);
	Wait([&] { return !provider.stall.load(); });
	Require(p->GetCurrentPosition() == 100, "underrun consumed source frames");
	Wait([&] { return p->GetCurrentPosition() > 100; });
	start = Clock::now();
	p->Stop();
	auto frozen = p->GetCurrentPosition();
	std::cout << "stop_ms=" << std::chrono::duration<double, std::milli>(Clock::now() - start).count() << '\n';
	std::this_thread::sleep_for(40ms);
	Require(!p->IsPlaying() && !p->NeedsDeviceRecovery() && frozen == p->GetCurrentPosition(), "stop clock");
	// Hold a read across Stop and replay the same offset with a shorter end.
	provider.block = true;
	p->Play(0, rate);
	Require(provider.entered.try_acquire_for(2s), "provider did not start");
	p->Stop();
	p->Play(0, 7);
	provider.resume.release();
	Require(!provider.timed_out, "stop or replay waited for provider");
	Wait([&] { return !p->IsPlaying(); });
	Require(p->GetCurrentPosition() == 7 && provider.last == 7, "stale read after replay");
	std::this_thread::sleep_for(1200ms);
	p->Play(rate, 13);
	Wait([&] { return !p->IsPlaying(); });
	Require(!p->NeedsDeviceRecovery() && p->GetCurrentPosition() == rate + 13, "restart after idle");
	p->Play(0, rate);
}
}
int main() {
	agi::dispatch::Init([](agi::dispatch::Thunk const& task) { task(); });
	auto shutdown = agi::make_scope_exit([] { agi::dispatch::Shutdown(); });
	agi::log::LogSink log;
	agi::log::log = &log;
	agi::Options options("", R"({"Player":{"Audio":{"miniaudio":{"Device":"default"},"PortAudio":{"Device Name":"Default"}}}})", agi::Options::FLUSH_SKIP);
	config::opt = &options;
	auto reset = agi::make_scope_exit([] {
		config::opt = nullptr;
		agi::log::log = nullptr;
	});
	try {
		auto devices = MiniaudioDevices();
		for (auto const& [name, key] : devices) {
			Require(key != "ALSA:null", "null device advertised");
			std::cout << name << " " << key << '\n';
		}
		Exercise(44100);
		if (!devices.empty()) OPT_SET("Player/Audio/miniaudio/Device")->SetString(devices.front().second);
		Exercise(48000);
		OPT_SET("Player/Audio/miniaudio/Device")->SetString("missing-output");
		CheckFormats();
		Require(OPT_GET("Player/Audio/miniaudio/Device")->GetString() == "missing-output", "fallback overwrote device preference");
		return 0;
	}
	catch (agi::Exception const& e) {
		std::cerr << e.GetMessage() << '\n';
	}
	catch (std::exception const& e) {
		std::cerr << e.what() << '\n';
	}
	return 1;
}
