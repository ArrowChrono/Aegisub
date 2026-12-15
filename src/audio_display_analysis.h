#pragma once

#include "audio_mix_policy.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/// The numeric values correspond to the stored spectrum preferences.
enum class AudioSpectrumMonoMixMode : std::uint8_t {
	MonoAverage = 0,        ///< Mix samples before the FFT
	PerBinMaxPower = 1,     ///< Strongest channel at each frequency
	PerBinAveragePower = 2, ///< Mean linear power at each frequency
};

enum class AudioSpectrumInputFormat : std::uint8_t {
	Int16Mono = 0, ///< Provider downmix converted to float
	Float32 = 1,   ///< All channels exposed by the provider
};

struct AudioSpectrumInput {
	int channels;
	AudioSpectrumMonoMixMode mix_mode;
};

AudioSpectrumInput ResolveSpectrumInput(int channels, AudioSpectrumInputFormat format, AudioSpectrumMonoMixMode preference);

struct AudioWaveformSummary {
	float peak_min = 0.f;
	float peak_max = 0.f;
	float avg_min = 0.f;
	float avg_max = 0.f;
	double sum_min = 0.0;
	double sum_max = 0.0;
	int64_t frames = 0;
};

struct AudioWaveformAccumulator {
	float peak_min = 0.f;
	float peak_max = 0.f;
	double sum_min = 0.0;
	double sum_max = 0.0;
	int64_t frames = 0;

	void Add(float const *samples, int64_t count, int channels, AudioMixPolicy policy);
	[[nodiscard]] AudioWaveformSummary Finish() const;
};

struct AudioSampleRange {
	int64_t begin;
	int64_t end;
};

/// Rational samples per column. Zoom and scale are applied once, at the display boundary.
struct AudioColumnGrid {
	uint64_t numerator;
	uint32_t denominator;
	[[nodiscard]] std::optional<int64_t> Boundary(uint64_t column) const;
};

// Absolute, half-open column boundaries, clipped to the actual file.
std::optional<AudioSampleRange> GetAudioColumnSamples(uint64_t first_column, uint64_t count,
													 double samples_per_pixel, int64_t samples);

// Completed audio retains a final partial cache block. In-progress audio only
// exposes complete blocks so that unread samples cannot be cached as silence.
size_t GetAudioDisplayBlockCount(int64_t samples, int sample_rate, double pixel_ms, size_t block_width);
size_t GetAudioDisplayReadyBlockCount(int64_t samples, int64_t decoded_samples, int sample_rate,
	double pixel_ms, size_t block_width, int64_t half_window = 0, int64_t hop = 0);
int GetAudioDisplayRenderLength(int start, int length, int64_t samples, int64_t decoded_samples,
								int sample_rate, double pixel_ms, int block_width,
								int64_t half_window = 0, int64_t hop = 0);
int64_t GetAudioDisplayReadySamples(int64_t samples, int64_t decoded_samples, int64_t lookahead);
// An FFT whose window ends exactly at decoded_samples is ready. Once decoding
// finishes, every in-file FFT center may use the provider's normal EOF padding.
size_t GetAudioSpectrumReadyBlockCount(int64_t samples, int64_t decoded_samples,
									   int64_t half_window, int64_t hop_samples);

AudioWaveformSummary AnalyzeWaveformInterleaved(const float *samples, int frames, int channels, AudioMixPolicy policy);

// Merge squared FFT magnitudes before applying the display curve.
void CompressSpectrumPowerBins(std::span<float> powers, size_t fft_bin_count);
void CompressSpectrumPowerBins(float *bins, size_t bin_count);
void MergeSpectrumPowerBinsMax(const std::vector<const float *> &channels, size_t bin_count, float *dst);
void MergeSpectrumPowerBinsAverage(const std::vector<const float *> &channels, size_t bin_count, float *dst);
