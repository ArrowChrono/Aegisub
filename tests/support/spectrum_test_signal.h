#pragma once

#include <libaegisub/audio/provider.h>

#include <cmath>
#include <numbers>

namespace spectrum_test {
// A 1024-point DFT of this sine has magnitude 1024 * 0.05 / 2 at bin 32.
// A silent right channel halves the mixed amplitude but only halves the
// squared magnitude when averaging power. Values use the display curve.
inline constexpr float full_level = 0.7847006f;

struct Signal {
	const char *name;
	int channels;
	float right_gain;
	float mixed_level;
	float average_level;
};

inline constexpr Signal signals[] = {
	{"silent right", 2, 0.f, 0.5496878f, 0.6627578f},
	{"mono", 1, 0.f, full_level, full_level},
	{"opposite", 2, -1.f, 0.f, full_level},
	{"identical", 2, 1.f, full_level, full_level},
};

// Three columns per placement isolate successive 5 ms bursts from each other.
// The burst starts one millisecond later within each group's middle column.
class BurstProvider final : public agi::AudioProvider {
	int column_ms;

	void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
		auto *out = static_cast<float *>(buffer);
		const int width = column_ms * 48;
		for (int64_t i = 0; i < count; ++i) {
			auto const frame = start + i;
			auto const offset = frame / (3 * width);
			auto const j = frame % (3 * width) - width - offset * 48;
			out[i] = j >= 0 && j < 240 ? static_cast<float>(0.5 * std::sin(2 * std::numbers::pi * (j + 0.25) / 12)) : 0.f;
		}
	}

	public:
	explicit BurstProvider(int ms) : column_ms(ms) {
		channels = 1;
		sample_rate = 48000;
		num_samples = 3 * ms * ms * 48;
		decoded_samples = num_samples;
		bytes_per_sample = sizeof(float);
		float_samples = true;
	}
};

class ToneProvider final : public agi::AudioProvider {
	float right_gain;

	void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
		auto *out = static_cast<float *>(buffer);
		for (int64_t i = 0; i < count; ++i) {
			auto const tone = static_cast<float>(0.05 * std::sin(2 * std::numbers::pi * 1500 * (start + i) / sample_rate));
			*out++ = tone;
			if (channels == 2)
				*out++ = tone * right_gain;
		}
	}

	public:
	explicit ToneProvider(Signal signal) : right_gain(signal.right_gain) {
		channels = signal.channels;
		num_samples = 1024;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(float);
		float_samples = true;
	}
};
}
