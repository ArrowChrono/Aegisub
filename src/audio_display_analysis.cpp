#include "audio_display_analysis.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
// A zoom such as 2000 / 325 ms can put an integral sample boundary just
// below an integer, or its inverse just above one. Correct only roundoff.
double SnapAudioBoundary(double value) {
	double const nearest = std::round(value);
	return std::abs(value - nearest) <= 2 * std::numeric_limits<double>::epsilon() * value ? nearest : value;
}
}

AudioSpectrumInput ResolveSpectrumInput(int channels, AudioSpectrumInputFormat format, AudioSpectrumMonoMixMode preference) {
	// The decoder may have already downmixed the source, even for float input.
	if (format == AudioSpectrumInputFormat::Int16Mono && channels > 0) {
		channels = 1;
	}
	return {
		.channels = channels,
		.mix_mode = channels > 1 ? preference : AudioSpectrumMonoMixMode::MonoAverage,
	};
}

std::optional<AudioSampleRange> GetAudioColumnSamples(uint64_t first_column, uint64_t count,
													 double samples_per_pixel, int64_t samples) {
	if (samples < 0 || !std::isfinite(samples_per_pixel) || samples_per_pixel <= 0.0
		|| count > std::numeric_limits<uint64_t>::max() - first_column)
		return std::nullopt;

	const double begin = SnapAudioBoundary(static_cast<double>(first_column) * samples_per_pixel);
	const double end = SnapAudioBoundary(static_cast<double>(first_column + count) * samples_per_pixel);
	if (end >= -static_cast<double>(std::numeric_limits<int64_t>::min()))
		return std::nullopt;
	return AudioSampleRange{
		.begin = std::min(samples, static_cast<int64_t>(begin)),
		.end = std::min(samples, static_cast<int64_t>(end)),
	};
}

size_t GetAudioDisplayBlockCount(int64_t samples, int sample_rate, double pixel_ms, size_t block_width) {
	if (samples <= 0 || sample_rate <= 0 || pixel_ms <= 0.0 || block_width == 0)
		return 0;

	const double samples_per_pixel = pixel_ms * sample_rate / 1000.0;
	const double blocks = std::ceil(SnapAudioBoundary(samples / samples_per_pixel / block_width));
	const double size_t_exclusive_upper = std::ldexp(1.0, std::numeric_limits<size_t>::digits);
	if (!std::isfinite(blocks) || blocks <= 0.0 || blocks >= size_t_exclusive_upper)
		return 0;
	return static_cast<size_t>(blocks);
}

size_t GetAudioDisplayReadyBlockCount(int64_t samples, int64_t decoded_samples, int sample_rate,
	double pixel_ms, size_t block_width, int64_t half_window, int64_t hop) {
	auto const total = GetAudioDisplayBlockCount(samples, sample_rate, pixel_ms, block_width);
	if (decoded_samples >= samples || !total)
		return total;
	if (decoded_samples <= 0)
		return 0;

	const double samples_per_pixel = pixel_ms * sample_rate / 1000.0;
	bool const fine = samples_per_pixel <= hop;
	auto const ready_frames = hop > 0 ? GetAudioSpectrumReadyBlockCount(samples, decoded_samples, half_window, hop) : 0;
	// Reuse the exact analysis boundaries instead of inverting rounded
	// sample positions. The final block may need EOF padding even if the
	// hop containing its last column's left edge is already decoded.
	size_t complete = 0;
	size_t incomplete = total;
	while (complete + 1 < incomplete) {
		auto const count = complete + (incomplete - complete) / 2;
		if (count > std::numeric_limits<uint64_t>::max() / block_width)
			return 0;
		auto const last_column = static_cast<uint64_t>(count) * block_width - 1;
		auto const range = GetAudioColumnSamples(last_column, 1, samples_per_pixel, samples);
		if (!range)
			return 0;
		bool const ready = hop > 0
			? std::cmp_less((fine ? range->begin : range->end - 1) / hop, ready_frames)
			: range->end <= decoded_samples;
		if (ready)
			complete = count;
		else
			incomplete = count;
	}
	return complete;
}

int GetAudioDisplayRenderLength(int start, int length, int64_t samples, int64_t decoded_samples,
								int sample_rate, double pixel_ms, int block_width,
								int64_t half_window, int64_t hop) {
	if (start < 0 || length <= 0 || block_width <= 0)
		return 0;
	auto const width = decoded_samples >= samples ? 1 : block_width;
	auto const blocks = GetAudioDisplayReadyBlockCount(samples, decoded_samples, sample_rate, pixel_ms,
		static_cast<size_t>(width), half_window, hop);
	double const end_pixel = static_cast<double>(blocks) * width;
	return static_cast<int>(std::clamp(end_pixel - start, 0.0, static_cast<double>(length)));
}

int64_t GetAudioDisplayReadySamples(int64_t samples, int64_t decoded_samples, int64_t lookahead) {
	if (decoded_samples >= samples)
		return std::max<int64_t>(0, samples);
	return decoded_samples > lookahead ? decoded_samples - lookahead : 0;
}

size_t GetAudioSpectrumReadyBlockCount(int64_t samples, int64_t decoded_samples,
									   int64_t half_window, int64_t hop_samples) {
	if (samples <= 0 || hop_samples <= 0)
		return 0;
	const int64_t total_blocks = samples / hop_samples + (samples % hop_samples != 0);
	if (decoded_samples >= samples)
		return static_cast<size_t>(total_blocks);
	if (decoded_samples < half_window)
		return 0;
	return static_cast<size_t>(std::min(total_blocks, GetAudioDisplayReadySamples(samples, decoded_samples, half_window) / hop_samples + 1));
}

AudioWaveformSummary AnalyzeWaveformInterleaved(const float *samples, int frames, int channels, AudioMixPolicy policy) {
	AudioWaveformSummary summary;
	if (!samples || frames <= 0 || channels <= 0)
		return summary;

	float peak_min = 0.f;
	float peak_max = 0.f;
	double avg_min_accum = 0.0;
	double avg_max_accum = 0.0;

	if (channels == 1) {
		for (int i = 0; i < frames; ++i) {
			float mixed = samples[i];
			if (mixed > 0.f) {
				if (mixed > peak_max)
					peak_max = mixed;
				avg_max_accum += mixed;
			}
			else {
				if (mixed < peak_min)
					peak_min = mixed;
				avg_min_accum += mixed;
			}
		}

		summary.peak_min = peak_min;
		summary.peak_max = peak_max;
		summary.avg_min = static_cast<float>(avg_min_accum / frames);
		summary.avg_max = static_cast<float>(avg_max_accum / frames);
		return summary;
	}

	if (channels == 2) {
		if (policy == AudioMixPolicy::MonoAverage) {
			for (int i = 0; i < frames; ++i) {
				float mixed = (samples[i * 2] + samples[i * 2 + 1]) * 0.5f;
				if (mixed > 0.f) {
					if (mixed > peak_max)
						peak_max = mixed;
					avg_max_accum += mixed;
				}
				else {
					if (mixed < peak_min)
						peak_min = mixed;
					avg_min_accum += mixed;
				}
			}

			summary.peak_min = peak_min;
			summary.peak_max = peak_max;
			summary.avg_min = static_cast<float>(avg_min_accum / frames);
			summary.avg_max = static_cast<float>(avg_max_accum / frames);
			return summary;
		}
		if (policy == AudioMixPolicy::MonoMaxAbs) {
			for (int i = 0; i < frames; ++i) {
				const float a = samples[i * 2];
				const float b = samples[i * 2 + 1];
				float mixed = std::fabs(a) >= std::fabs(b) ? a : b;
				if (mixed > 0.f) {
					if (mixed > peak_max)
						peak_max = mixed;
					avg_max_accum += mixed;
				}
				else {
					if (mixed < peak_min)
						peak_min = mixed;
					avg_min_accum += mixed;
				}
			}

			summary.peak_min = peak_min;
			summary.peak_max = peak_max;
			summary.avg_min = static_cast<float>(avg_min_accum / frames);
			summary.avg_max = static_cast<float>(avg_max_accum / frames);
			return summary;
		}
	}

	const float *cur = samples;
	for (int i = 0; i < frames; ++i, cur += channels) {
		float mixed = MixAudioFrameToMono(policy, cur, channels);
		if (mixed > 0.f) {
			if (mixed > peak_max)
				peak_max = mixed;
			avg_max_accum += mixed;
		}
		else {
			if (mixed < peak_min)
				peak_min = mixed;
			avg_min_accum += mixed;
		}
	}

	summary.peak_min = peak_min;
	summary.peak_max = peak_max;
	summary.avg_min = static_cast<float>(avg_min_accum / frames);
	summary.avg_max = static_cast<float>(avg_max_accum / frames);
	return summary;
}

void CompressSpectrumPowerBins(float *bins, size_t bin_count) {
	// Each block covers the lower half of a real FFT, excluding Nyquist.
	const float scale = 9.f / std::sqrt(4.f * static_cast<float>(bin_count));
	for (size_t i = 0; i < bin_count; ++i) {
		const float magnitude = std::sqrt(bins[i]) * scale;
		bins[i] = std::log10(1.f + magnitude);
	}
}

void MergeSpectrumPowerBinsMax(const std::vector<const float *> &channels, size_t bin_count, float *dst) {
	if (!dst || bin_count == 0)
		return;

	const float *seed = nullptr;
	for (const float *channel : channels) {
		if (channel) {
			seed = channel;
			break;
		}
	}

	if (!seed) {
		std::fill(dst, dst + bin_count, 0.f);
		return;
	}

	std::copy(seed, seed + bin_count, dst);
	for (const float *channel : channels) {
		if (!channel || channel == seed)
			continue;
		for (size_t i = 0; i < bin_count; ++i)
			dst[i] = std::max(dst[i], channel[i]);
	}
}

void MergeSpectrumPowerBinsAverage(const std::vector<const float *> &channels, size_t bin_count, float *dst) {
	if (!dst || bin_count == 0)
		return;

	std::fill(dst, dst + bin_count, 0.f);
	size_t valid_channels = 0;
	for (const float *channel : channels) {
		if (!channel)
			continue;
		++valid_channels;
		for (size_t i = 0; i < bin_count; ++i)
			dst[i] += channel[i];
	}

	if (valid_channels == 0)
		return;

	const float scale = 1.0f / static_cast<float>(valid_channels);
	for (size_t i = 0; i < bin_count; ++i)
		dst[i] *= scale;
}

