#include "audio_display_source.h"
#include "simd/audio_sample_convert.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/make_unique.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

// A transient decode failure must be retried before analysis caches see any
// samples. A second failure propagates instead of becoming cached silence.
void ReadDisplayAudio(agi::AudioProvider *provider, void *buffer, int64_t start, int64_t count) {
	try {
		provider->GetAudioChecked(buffer, start, count);
	}
	catch (agi::AudioDecodeError const&) {
		provider->GetAudioChecked(buffer, start, count);
	}
}

void ReadDisplayMonoAudio(agi::AudioProvider *provider, int16_t *buffer, int64_t start, int64_t count) {
	try {
		provider->GetInt16MonoAudioChecked(buffer, start, count);
	}
	catch (agi::AudioDecodeError const&) {
		provider->GetInt16MonoAudioChecked(buffer, start, count);
	}
}

struct AudioDecodeScratch {
	std::vector<char> raw_buffer;
	std::vector<int16_t> s16_buffer;
	std::vector<int32_t> s32_buffer;
	std::vector<double> f64_buffer;
	std::vector<float> f32_buffer;
};

AudioDecodeScratch& GetAudioDecodeScratch() {
	thread_local AudioDecodeScratch scratch;
	return scratch;
}

void ExtractInterleavedChannel(const float *src, int channels, int channel, int64_t count, float *dst) {
	const float *cur = src + channel;
	for (int64_t i = 0; i < count; ++i, cur += channels)
		dst[i] = *cur;
}

// The worker may read ahead only within the decoded dependency of this tile.
// Use the session's double-per-sample scratch allowance, capped at 64 KiB.
template<class Sample>
class ReadBuffer {
	int64_t const *read_end;
	int64_t max_frames;
	mutable std::unique_ptr<Sample[]> samples;
	mutable int64_t first_frame = 0, buffered_frames = 0;

public:
	ReadBuffer(int64_t const *read_end, size_t window, int channels)
	: read_end(read_end)
	, max_frames(std::min<size_t>(window * sizeof(double), 64 * 1024 / channels) / sizeof(Sample)) {}

	template<class Read>
	Sample const *Get(agi::AudioProvider *provider, int64_t start, int64_t count, int channels,
		std::vector<Sample>& scratch, Read read) const {
		if (read_end == nullptr || count > max_frames) {
			scratch.resize(static_cast<size_t>(count) * channels);
			read(provider, scratch.data(), start, count);
			return scratch.data();
		}

		// A padded first window may start below zero. Subtract unsigned so
		// even a seek from there to the last sample of a long track is safe.
		auto const offset = static_cast<uint64_t>(start) - static_cast<uint64_t>(first_frame);
		auto kept = std::cmp_less(offset, buffered_frames) ? buffered_frames - static_cast<int64_t>(offset) : 0;
		if (count <= kept) {
			return samples.get() + (offset * channels);
		}
		if (!samples) {
			samples = std::make_unique_for_overwrite<Sample[]>(max_frames * channels);
		}
		// Only the current window may need zero padding beyond the file.
		auto const frames = start <= *read_end - max_frames ? max_frames : std::max(count, *read_end - start);
		// A rolling FFT tail can straddle a batch boundary. Retain the prefix
		// already read, but invalidate it before any potentially partial read.
		buffered_frames = 0;
		if (start > provider->GetNumSamples() - kept) {
			// A padded tail has no representable next read at the int64 limit.
			kept = 0;
		}
		if (kept > 0) {
			std::memmove(samples.get(), samples.get() + (offset * channels), kept * channels * sizeof(Sample));
		}
		read(provider, samples.get() + (kept * channels), start + kept, frames - kept);
		first_frame = start;
		buffered_frames = frames;
		return samples.get();
	}
};

class AudioProviderDisplaySource final : public AudioDisplaySource {
	agi::AudioProvider *provider;
	ReadBuffer<int16_t> pcm;
	ReadBuffer<float> floats;
	bool batch_float;

	static float DecodeUInt8(uint8_t sample) {
		return static_cast<float>(static_cast<int>(sample) - 128) / 128.0f;
	}

	static float DecodeInt24(const char *ptr) {
		int32_t sample = (static_cast<unsigned char>(ptr[0])) |
			(static_cast<unsigned char>(ptr[1]) << 8) |
			(static_cast<unsigned char>(ptr[2]) << 16);
		if (sample & 0x00800000)
			sample |= ~0x00FFFFFF;
		return static_cast<float>(sample) / 8388608.0f;
	}

	public:
	AudioProviderDisplaySource(agi::AudioProvider *provider, int64_t const *read_end = nullptr, size_t window = 0)
		: provider(provider)
		, pcm(read_end, window, std::max(1, provider->GetChannels()))
		, floats(read_end, window, std::max(1, provider->GetChannels()))
		, batch_float(read_end != nullptr && provider->GetChannels() == 1) {}

	int64_t GetNumSamples() const override {
		return provider ? provider->GetNumSamples() : 0;
	}

	int GetChannels() const override {
		return provider ? provider->GetChannels() : 0;
	}

	int GetSampleRate() const override {
		return provider ? provider->GetSampleRate() : 0;
	}

	void HintFloatAudio(int64_t start, int64_t count) const override {
		if (provider && count > 0)
			provider->HintVisibleRange(start, count);
	}

	void GetFloatAudio(float *buf, int64_t start, int64_t count) const override {
		if (!provider || !buf || count <= 0)
			return;

		auto &scratch = GetAudioDecodeScratch();
		int channels = std::max(1, provider->GetChannels());
		int bytes_per_sample = std::max(1, provider->GetBytesPerSample());
		size_t sample_count = static_cast<size_t>(count) * channels;
		if (provider->AreSamplesFloat()) {
			if (bytes_per_sample == 4) {
				if (batch_float) {
					auto const *data = floats.Get(provider, start, count, channels, scratch.f32_buffer, ReadDisplayAudio);
					std::copy_n(data, sample_count, buf);
				}
				else {
					ReadDisplayAudio(provider, buf, start, count);
				}
			}
			else if (bytes_per_sample == 8) {
				scratch.f64_buffer.resize(sample_count);
				ReadDisplayAudio(provider, scratch.f64_buffer.data(), start, count);
				aegisub::simd::DecodeFloat64ToFloat(scratch.f64_buffer.data(), sample_count, buf);
			}
			else {
				std::fill(buf, buf + sample_count, 0.f);
			}
		}
		else {
			switch (bytes_per_sample) {
				case 1:
					scratch.raw_buffer.resize(sample_count);
					ReadDisplayAudio(provider, scratch.raw_buffer.data(), start, count);
					aegisub::simd::DecodeUInt8ToFloat(reinterpret_cast<uint8_t const*>(scratch.raw_buffer.data()), sample_count, buf);
					break;
				case 2: {
					auto const *data = pcm.Get(provider, start, count, channels, scratch.s16_buffer, ReadDisplayAudio);
					aegisub::simd::DecodeInt16ToFloat(data, sample_count, buf);
					break;
				}
				case 3:
					scratch.raw_buffer.resize(sample_count * bytes_per_sample);
					ReadDisplayAudio(provider, scratch.raw_buffer.data(), start, count);
					{
						const char *src = scratch.raw_buffer.data();
						for (size_t i = 0; i < sample_count; ++i)
							buf[i] = DecodeInt24(src + i * bytes_per_sample);
					}
					break;
				case 4:
					scratch.s32_buffer.resize(sample_count);
					ReadDisplayAudio(provider, scratch.s32_buffer.data(), start, count);
					aegisub::simd::DecodeInt32ToFloat(scratch.s32_buffer.data(), sample_count, buf);
					break;
				default:
					std::fill(buf, buf + sample_count, 0.f);
					break;
			}
		}
	}

	bool GetFloatAudioChannel(float *buf, int channel, int64_t start, int64_t count) const override {
		if (!provider || !buf || count <= 0)
			return false;

		const int channels = std::max(1, provider->GetChannels());
		if (channel < 0 || channel >= channels) {
			std::fill(buf, buf + count, 0.f);
			return true;
		}
		if (channels == 1) {
			GetFloatAudio(buf, start, count);
			return true;
		}

		auto &scratch = GetAudioDecodeScratch();
		const int bytes_per_sample = std::max(1, provider->GetBytesPerSample());
		const size_t sample_count = static_cast<size_t>(count) * channels;
		if (provider->AreSamplesFloat()) {
			if (bytes_per_sample == 4) {
				scratch.f32_buffer.resize(sample_count);
				ReadDisplayAudio(provider, scratch.f32_buffer.data(), start, count);
				ExtractInterleavedChannel(scratch.f32_buffer.data(), channels, channel, count, buf);
				return true;
			}
			if (bytes_per_sample == 8) {
				scratch.f64_buffer.resize(sample_count);
				ReadDisplayAudio(provider, scratch.f64_buffer.data(), start, count);
				const double *src = scratch.f64_buffer.data() + channel;
				for (int64_t i = 0; i < count; ++i, src += channels)
					buf[i] = static_cast<float>(*src);
				return true;
			}
			std::fill(buf, buf + count, 0.f);
			return true;
		}

		switch (bytes_per_sample) {
			case 1: {
				scratch.raw_buffer.resize(sample_count);
				ReadDisplayAudio(provider, scratch.raw_buffer.data(), start, count);
				const uint8_t *src = reinterpret_cast<uint8_t const*>(scratch.raw_buffer.data()) + channel;
				for (int64_t i = 0; i < count; ++i, src += channels)
					buf[i] = DecodeUInt8(*src);
				return true;
			}
			case 2: {
				const int16_t *src = pcm.Get(provider, start, count, channels, scratch.s16_buffer, ReadDisplayAudio) + channel;
				for (int64_t i = 0; i < count; ++i, src += channels)
					buf[i] = static_cast<float>(*src) / 32768.0f;
				return true;
			}
			case 3: {
				scratch.raw_buffer.resize(sample_count * bytes_per_sample);
				ReadDisplayAudio(provider, scratch.raw_buffer.data(), start, count);
				const char *src = scratch.raw_buffer.data() + static_cast<ptrdiff_t>(channel) * bytes_per_sample;
				for (int64_t i = 0; i < count; ++i, src += static_cast<ptrdiff_t>(channels) * bytes_per_sample)
					buf[i] = DecodeInt24(src);
				return true;
			}
			case 4: {
				scratch.s32_buffer.resize(sample_count);
				ReadDisplayAudio(provider, scratch.s32_buffer.data(), start, count);
				const int32_t *src = scratch.s32_buffer.data() + channel;
				for (int64_t i = 0; i < count; ++i, src += channels)
					buf[i] = static_cast<float>(*src / 2147483648.0);
				return true;
			}
			default:
				std::fill(buf, buf + count, 0.f);
				return true;
		}
	}
};

class Int16MonoAudioDisplaySource final : public AudioDisplaySource {
	agi::AudioProvider *provider;
	ReadBuffer<int16_t> pcm;

public:
	Int16MonoAudioDisplaySource(agi::AudioProvider *provider, int64_t const *read_end = nullptr, size_t window = 0)
	: provider(provider), pcm(read_end, window, 1) {
	}

	int64_t GetNumSamples() const override {
		return provider ? provider->GetNumSamples() : 0;
	}

	int GetChannels() const override {
		return provider ? 1 : 0;
	}

	int GetSampleRate() const override {
		return provider ? provider->GetSampleRate() : 0;
	}

	void HintFloatAudio(int64_t start, int64_t count) const override {
		if (provider && count > 0)
			provider->HintVisibleRange(start, count);
	}

	void GetFloatAudio(float *buf, int64_t start, int64_t count) const override {
		if (!provider || !buf || count <= 0)
			return;

		auto const *data = pcm.Get(provider, start, count, 1, GetAudioDecodeScratch().s16_buffer, ReadDisplayMonoAudio);
		aegisub::simd::DecodeInt16ToFloat(data, static_cast<size_t>(count), buf);
	}

	bool GetInt16MonoAudio(int16_t *buf, int64_t start, int64_t count) const override {
		if (!provider || !buf || count <= 0)
			return false;
		ReadDisplayMonoAudio(provider, buf, start, count);
		return true;
	}
};
}

std::unique_ptr<AudioDisplaySource> CreateAudioDisplaySource(agi::AudioProvider *provider) {
	if (!provider)
		return nullptr;
	return agi::make_unique<AudioProviderDisplaySource>(provider);
}

std::unique_ptr<AudioDisplaySource> CreateBatchedAudioDisplaySource(agi::AudioProvider& provider, int64_t& read_end, size_t window, bool int16_mono) {
	if (provider.GetChannels() <= 0) {
		throw std::invalid_argument("Invalid audio channel count");
	}
	if (int16_mono) {
		return agi::make_unique<Int16MonoAudioDisplaySource>(&provider, &read_end, window);
	}
	return agi::make_unique<AudioProviderDisplaySource>(&provider, &read_end, window);
}

std::unique_ptr<AudioDisplaySource> CreateInt16MonoAudioDisplaySource(agi::AudioProvider *provider) {
	if (!provider)
		return nullptr;
	return agi::make_unique<Int16MonoAudioDisplaySource>(provider);
}

namespace {
class SingleChannelAudioDisplaySource final : public AudioDisplaySource {
	AudioDisplaySource *core;
	int channel;
	int total_channels;
	mutable std::vector<float> interleaved_cache;
	mutable int64_t cached_start = 0;
	mutable int64_t cached_count = 0;
public:
	SingleChannelAudioDisplaySource(AudioDisplaySource *source, int ch)
		: core(source), channel(ch), total_channels(std::max(1, source->GetChannels())) {}
	int64_t GetNumSamples() const override { return core->GetNumSamples(); }
	int GetChannels() const override { return 1; }
	int GetSampleRate() const override { return core->GetSampleRate(); }
	void HintFloatAudio(int64_t start, int64_t count) const override {
		core->HintFloatAudio(start, count);
	}
	void GetFloatAudio(float *buf, int64_t start, int64_t count) const override {
		if (!buf || count <= 0) return;
		if (total_channels == 1) { core->GetFloatAudio(buf, start, count); return; }
		if (core->GetFloatAudioChannel(buf, channel, start, count))
			return;
		if (start != cached_start || count != cached_count) {
			interleaved_cache.resize(static_cast<size_t>(count) * total_channels);
			core->GetFloatAudio(interleaved_cache.data(), start, count);
			cached_start = start;
			cached_count = count;
		}
		ExtractInterleavedChannel(interleaved_cache.data(), total_channels, channel, count, buf);
	}
};
}

std::unique_ptr<AudioDisplaySource> CreateSingleChannelAudioDisplaySource(AudioDisplaySource *source, int channel) {
	if (!source) return nullptr;
	return std::make_unique<SingleChannelAudioDisplaySource>(source, channel);
}
