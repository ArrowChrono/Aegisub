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
