// Copyright (c) 2005-2006, Rodrigo Braz Monteiro
// Copyright (c) 2006-2010, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file audio_renderer_spectrum.cpp
/// @brief Caching frequency-power spectrum renderer for audio display
/// @ingroup audio_ui

#include "audio_renderer_spectrum.h"

#include "audio_analysis_session.h"
#include "audio_colorscheme.h"
#include "audio_display_analysis.h"
#include "audio_display_source.h"
#include "audio_spectrum_analysis_cache.h"
#include "utils.h"

#include <libaegisub/audio/provider.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

#include <wx/dcmemory.h>
#include <wx/image.h>

namespace {
void RenderSpectrumColumnsToBitmap(
	wxBitmap &bmp,
	const std::vector<const float *> &columns,
	const int *band_a,
	const int *band_b,
	const float *band_frac,
	bool interpolated,
	float amplitude_scale,
	std::optional<AudioSpectrumDbfs> dbfs,
	AudioColorScheme const& palette)
{
	assert(bmp.IsOk());

	wxImage img(bmp.GetSize());
	unsigned char *imgdata = img.GetData();
	ptrdiff_t stride = img.GetWidth() * 3;
	int imgheight = img.GetHeight();
	auto intensity = [amplitude_scale, dbfs](float level) {
		if (!dbfs) return level * amplitude_scale;
		if (level == 0.f) return 0.f;
		float const db = 10.f * std::log10(level);
		return std::clamp((db + dbfs->gain_db + dbfs->range_db) / dbfs->range_db, 0.f, 1.f);
	};

	for (int x = 0; x < bmp.GetWidth(); ++x) {
		const float *power = columns[static_cast<size_t>(x)];
		unsigned char *px = imgdata + (imgheight - 1) * stride + x * 3;

		if (interpolated) {
			for (int y = 0; y < imgheight; ++y) {
				float val = 0.f;
				if (power) {
					float const frac = band_frac[y];
					val = (1.f - frac) * power[band_a[y]] + frac * power[band_b[y]];
				}
				palette.map(intensity(val), px);
				px -= stride;
			}
		}
		else {
			for (int y = 0; y < imgheight; ++y) {
				float val = 0.f;
				if (power)
					val = *std::max_element(&power[band_a[y]], &power[band_b[y] + 1]);
				palette.map(intensity(val), px);
				px -= stride;
			}
		}
	}

	wxBitmap tmpbmp(img);
	wxMemoryDC targetdc(bmp);
	targetdc.DrawBitmap(tmpbmp, 0, 0);
}
}

AudioSpectrumRenderer::AudioSpectrumRenderer(std::string const& color_scheme_name, std::function<void(int, int)> ready_callback)
: ready_callback(std::move(ready_callback)) {
	colors.reserve(AudioStyle_MAX);
	for (int i = 0; i < AudioStyle_MAX; ++i)
		colors.emplace_back(12, color_scheme_name, i);
	analysis_cache = std::make_unique<AudioSpectrumAnalysisCache>();
}

AudioSpectrumRenderer::~AudioSpectrumRenderer() {
}

bool AudioSpectrumRenderer::UsesPerChannelMonoAggregation() const {
	if (!display_source)
		return false;
	auto const input = ResolveSpectrumInput(display_source->GetChannels(), input_format, mono_mix_mode);
	return input.mix_mode != AudioSpectrumMonoMixMode::MonoAverage;
}

void AudioSpectrumRenderer::SetFrequencyReferencePosition(float position) {
	frequency_reference_position = mid(0.001f, position, 0.999f);
}

void AudioSpectrumRenderer::EnsureRenderScaleCache(int imgheight) {
	const int sample_rate = provider ? provider->GetSampleRate() : 0;
	bool interpolated = imgheight > (1 << derivation_size);
	if (render_scale_cache_height == imgheight
		&& render_scale_cache_derivation_size == derivation_size
		&& render_scale_cache_interpolated == interpolated
		&& render_scale_cache_sample_rate == sample_rate
		&& render_scale_cache_mode == static_cast<int>(computation_mode)
		&& render_scale_cache_reference_position == frequency_reference_position)
		return;

	render_scale_cache_height = imgheight;
	render_scale_cache_derivation_size = derivation_size;
	render_scale_cache_interpolated = interpolated;
	render_scale_cache_sample_rate = sample_rate;
	render_scale_cache_mode = static_cast<int>(computation_mode);
	render_scale_cache_reference_position = frequency_reference_position;

	render_band_a.resize(imgheight);
	render_band_b.resize(imgheight);
	render_band_frac.resize(interpolated ? imgheight : 0);

	if (computation_mode == AudioSpectrumComputationMode::LegacyLinear || sample_rate <= 0) {
		const int maxband = 1 << derivation_size;
		if (interpolated) {
			for (int y = 0; y < imgheight; ++y) {
				double ideal = static_cast<double>(y + 1.) / imgheight * maxband;
				int lower = std::max(0, std::min(maxband - 1, static_cast<int>(std::floor(ideal))));
				int upper = std::max(0, std::min(maxband - 1, static_cast<int>(std::ceil(ideal))));
				render_band_a[y] = lower;
				render_band_b[y] = upper;
				render_band_frac[y] = static_cast<float>(ideal - std::floor(ideal));
			}
		}
		else {
			for (int y = 0; y < imgheight; ++y) {
				int sample1 = std::max(0, maxband * y / imgheight);
				int sample2 = std::min(maxband - 1, maxband * (y + 1) / imgheight);
				render_band_a[y] = sample1;
				render_band_b[y] = sample2;
			}
		}
		return;
	}

	const int bin_count = 1 << derivation_size;
	const int minband = 1;
	int maxband = std::min(bin_count, static_cast<int>(std::floor(bin_count * 20000.0f / (sample_rate * 0.5f))));
	if (maxband <= minband + 1)
		maxband = std::min(bin_count, minband + 2);

	const float scale_log = std::log(static_cast<float>(maxband) / minband);
	const float b_fref = mid(1.0f, bin_count * 1000.0f / (sample_rate * 0.5f), static_cast<float>(maxband - 1));
	const float b_lin_fref = minband + (maxband - minband) * frequency_reference_position;
	const float b_log_fref = minband * std::exp(frequency_reference_position * scale_log);
	float log_ratio = (b_fref - b_lin_fref) / (b_log_fref - b_lin_fref);
	log_ratio = mid(0.0f, log_ratio, 1.0f);

	auto mapped_bin = [&](float pos_rel) {
		float b_lin = minband + pos_rel * (maxband - minband);
		float b_log = minband * std::exp(pos_rel * scale_log);
		float bin = b_lin + log_ratio * (b_log - b_lin);
		return mid(static_cast<float>(minband), bin, static_cast<float>(maxband - 1));
	};

	if (interpolated) {
		for (int y = 0; y < imgheight; ++y) {
			float bin = mapped_bin(static_cast<float>(y + 1) / imgheight);
			int lower = std::max(0, std::min(bin_count - 1, static_cast<int>(std::floor(bin))));
			int upper = std::max(0, std::min(bin_count - 1, static_cast<int>(std::ceil(bin))));
			render_band_a[y] = lower;
			render_band_b[y] = upper;
			render_band_frac[y] = bin - std::floor(bin);
		}
	}
	else {
		for (int y = 0; y < imgheight; ++y) {
			float bin_prev = y == 0 ? static_cast<float>(minband) : mapped_bin(static_cast<float>(y) / imgheight);
			float bin_cur = mapped_bin(static_cast<float>(y + 1) / imgheight);
			float bin_next = y + 2 <= imgheight ? mapped_bin(static_cast<float>(y + 2) / imgheight) : static_cast<float>(maxband);

			int sample1 = static_cast<int>(std::floor((bin_prev + bin_cur) * 0.5f));
			int sample2 = static_cast<int>(std::floor((bin_cur + bin_next) * 0.5f));
			sample1 = std::max(0, std::min(bin_count - 2, sample1));
			sample2 = std::max(sample1 + 1, std::min(bin_count - 1, sample2));
			render_band_a[y] = sample1;
			render_band_b[y] = sample2;
		}
	}
}

void AudioSpectrumRenderer::EnsurePerChannelCaches() {
	per_channel_caches.clear();
	per_channel_sources.clear();

	if (!UsesPerChannelMonoAggregation())
		return;

	const int channels = display_source->GetChannels();
	per_channel_sources.reserve(channels);
	per_channel_caches.reserve(channels);
	for (int ch = 0; ch < channels; ++ch) {
		per_channel_sources.push_back(CreateSingleChannelAudioDisplaySource(display_source.get(), ch));
		auto cache = std::make_unique<AudioSpectrumAnalysisCache>();
		cache->SetSource(per_channel_sources.back().get());
		cache->SetResolution(derivation_size, derivation_dist, pixel_ms);
		per_channel_caches.push_back(std::move(cache));
	}
}

void AudioSpectrumRenderer::RecreateDisplaySource() {
	if (analysis_cache)
		analysis_cache->SetSource(nullptr);
	per_channel_caches.clear();
	per_channel_sources.clear();

	if (shared_analysis)
		display_source.reset();
	else if (input_format == AudioSpectrumInputFormat::Float32)
		display_source = CreateAudioDisplaySource(provider);
	else
		display_source = CreateInt16MonoAudioDisplaySource(provider);
}

void AudioSpectrumRenderer::RecreateCache() {
	first_pending.reset();
	if (UsesPerChannelMonoAggregation()) {
		if (analysis_cache)
			analysis_cache->Age(0);
	} else if (analysis_cache) {
		analysis_cache->SetSource(display_source.get());
		analysis_cache->SetResolution(derivation_size, derivation_dist, pixel_ms);
	}
	EnsurePerChannelCaches();
}

void AudioSpectrumRenderer::OnSetProvider() {
	RecreateDisplaySource();
	RecreateCache();
	render_scale_cache_height = 0;
}

void AudioSpectrumRenderer::OnSetMillisecondsPerPixel() {
	first_pending.reset();
	if (UsesPerChannelMonoAggregation()) {
		for (auto &cache : per_channel_caches)
			cache->SetResolution(derivation_size, derivation_dist, pixel_ms);
	}
	else
		analysis_cache->SetResolution(derivation_size, derivation_dist, pixel_ms);
}

void AudioSpectrumRenderer::SetResolution(size_t new_derivation_size, size_t new_derivation_dist) {
	new_derivation_dist = std::min(new_derivation_dist, new_derivation_size);
	if (derivation_size == new_derivation_size && derivation_dist == new_derivation_dist)
		return;
	derivation_size = new_derivation_size;
	derivation_dist = new_derivation_dist;
	RecreateCache();
	render_scale_cache_height = 0;
}

void AudioSpectrumRenderer::SetComputationMode(AudioSpectrumComputationMode mode) {
	if (computation_mode == mode)
		return;
	computation_mode = mode;
	render_scale_cache_height = 0;
}

void AudioSpectrumRenderer::SetFrequencyCurvePreset(int preset) {
	preset = mid(0, preset, 4);
	if (frequency_curve_preset == preset)
		return;
	frequency_curve_preset = preset;
	const float fref_pos[] = { 0.001f, 0.125f, 0.333f, 0.425f, 0.999f };
	SetFrequencyReferencePosition(fref_pos[preset]);
	render_scale_cache_height = 0;
}

void AudioSpectrumRenderer::SetMonoMixMode(AudioSpectrumMonoMixMode mode) {
	if (mono_mix_mode == mode)
		return;
	mono_mix_mode = mode;
	RecreateCache();
}

void AudioSpectrumRenderer::SetInputFormat(AudioSpectrumInputFormat path) {
	if (input_format == path)
		return;
	input_format = path;
	RecreateDisplaySource();
	RecreateCache();
	render_scale_cache_height = 0;
}

void AudioSpectrumRenderer::Render(wxBitmap &bmp, int start, AudioRenderingStyle style) {
	RenderColumns(bmp, start, style, true);
}

bool AudioSpectrumRenderer::TryRender(wxBitmap &bmp, int start, AudioRenderingStyle style) {
	auto const& layout = UsesPerChannelMonoAggregation() ? *per_channel_caches.front() : *analysis_cache;
	if (!ready_callback || !layout.IsOverview())
		return RenderColumns(bmp, start, style, true);
	if (RenderColumns(bmp, start, style, false))
		return true;

	// Several style ranges can miss in one paint. Request one contiguous
	// batch after painting, before spending work on speculative margins.
	auto const first = static_cast<size_t>(start);
	auto const last = first + bmp.GetWidth() - 1;
	last_pending = first_pending ? std::max(last_pending, last) : last;
	first_pending = first_pending ? std::min(*first_pending, first) : first;
	return false;
}

bool AudioSpectrumRenderer::RenderColumns(wxBitmap &bmp, int start, AudioRenderingStyle style, bool build_if_missing) {
	if (!display_source)
		return false;
	assert(bmp.IsOk());
	assert(start >= 0);

	bool const per_channel = UsesPerChannelMonoAggregation();
	auto &cache = per_channel ? *per_channel_caches.front() : *analysis_cache;
	if (!cache.IsReady())
		return false;

	auto const width = static_cast<size_t>(bmp.GetWidth());
	auto const bin_count = size_t{1} << derivation_size;
	level_columns.assign(width, nullptr);
	display_levels.resize(width * bin_count);
	if (per_channel) {
		channel_power_inputs.resize(per_channel_caches.size());
		channel_power_blocks.resize(per_channel_caches.size());
	}

	std::optional<size_t> previous;
	for (size_t column = 0; column < width; ++column) {
		auto const index = cache.BlockForColumn(start + column);
		if (!index)
			break;
		if (index == previous) {
			level_columns[column] = level_columns[column - 1];
			continue;
		}
		previous = index;
		float *dst = display_levels.data() + column * bin_count;
		if (per_channel) {
			for (size_t ch = 0; ch < per_channel_caches.size(); ++ch) {
				channel_power_blocks[ch] = per_channel_caches[ch]->Get(*index, build_if_missing);
				if (!channel_power_blocks[ch])
					return false;
				channel_power_inputs[ch] = channel_power_blocks[ch].get();
			}
			if (mono_mix_mode == AudioSpectrumMonoMixMode::PerBinMaxPower)
				MergeSpectrumPowerBinsMax(channel_power_inputs, bin_count, dst);
			else
				MergeSpectrumPowerBinsAverage(channel_power_inputs, bin_count, dst);
		}
		else {
			auto block = cache.Get(*index, build_if_missing);
			if (!block)
				return false;
			std::copy_n(block.get(), bin_count, dst);
		}
		PrepareLevels(dst, bin_count);
		level_columns[column] = dst;
	}

	PaintLevels(bmp, style);
	channel_power_blocks.clear();
	return true;
}

void AudioSpectrumRenderer::RenderAnalysis(wxBitmap& bmp, AudioAnalysisBlock const& block, AudioRenderingStyle style) {
	if (!block.power.front() || bmp.GetWidth() != AudioAnalysisBlock::width)
		throw std::logic_error("Invalid spectrum bitmap block");
	auto const bins = size_t{1} << derivation_size;
	level_columns.assign(bmp.GetWidth(), nullptr);
	display_levels.resize(level_columns.size() * bins);
	for (size_t i = 0; i < level_columns.size() && block.power[i]; ++i) {
		if (i && block.power[i] == block.power[i - 1]) {
			level_columns[i] = level_columns[i - 1];
			continue;
		}
		auto *levels = display_levels.data() + i * bins;
		std::copy_n(block.power[i].get(), bins, levels);
		PrepareLevels(levels, bins);
		level_columns[i] = levels;
	}
	PaintLevels(bmp, style);
}

void AudioSpectrumRenderer::PrepareLevels(float *power, size_t bins) const {
	if (!dbfs) {
		CompressSpectrumPowerBins(power, bins);
		return;
	}
	// The rectangular transform has 2*bins samples. A full-scale sine has
	// magnitude bins, while DC has twice that magnitude. Interpolate these
	// squared amplitudes before taking the logarithm in the pixel mapper.
	float const scale = 1.f / static_cast<float>(bins * bins);
	power[0] *= scale * 0.25f;
	for (size_t i = 1; i < bins; ++i)
		power[i] *= scale;
}

void AudioSpectrumRenderer::PaintLevels(wxBitmap& bmp, AudioRenderingStyle style) {
	EnsureRenderScaleCache(bmp.GetHeight());
	bool const interpolated = bmp.GetHeight() > (1 << derivation_size);
	RenderSpectrumColumnsToBitmap(bmp, level_columns, render_band_a.data(), render_band_b.data(),
		interpolated ? render_band_frac.data() : nullptr, interpolated, amplitude_scale, dbfs, colors[style]);
}

void AudioSpectrumRenderer::RenderBlank(wxDC &dc, const wxRect &rect, AudioRenderingStyle style) {
	wxColour col = colors[style].get(0.0f);
	dc.SetBrush(wxBrush(col));
	dc.SetPen(wxPen(col));
	dc.DrawRectangle(rect);
}

void AudioSpectrumRenderer::AgeCache(size_t max_size) {
	auto const count = std::max<size_t>(1, per_channel_caches.size());
	auto age = [&](AudioSpectrumAnalysisCache &cache) {
		auto budget = max_size / count;
		// A deferred bitmap cannot be painted unless all its columns coexist.
		if (max_size && ready_callback && cache.IsOverview())
			budget = std::max(budget, AudioRenderer::cache_bitmap_width * sizeof(float) * (size_t{1} << derivation_size));
		cache.Age(budget);
	};
	if (per_channel_caches.empty())
		age(*analysis_cache);
	else {
		for (auto &cache : per_channel_caches)
			age(*cache);
	}
}

int64_t AudioSpectrumRenderer::GetSampleLookahead() const {
	return int64_t{1} << derivation_size;
}

void AudioSpectrumRenderer::Prefetch(int start, int length) {
	if (!display_source || !provider || pixel_ms <= 0.0 || start < 0 || length <= 0)
		return;

	auto const ready_columns = GetAudioDisplayRenderLength(0, std::numeric_limits<int>::max(),
		display_source->GetNumSamples(), provider->GetDecodedSamples(), display_source->GetSampleRate(),
		pixel_ms, 1, GetSampleLookahead(), GetSampleHop());
	if (ready_columns <= 0)
		return;

	auto const &layout = UsesPerChannelMonoAggregation() ? *per_channel_caches.front() : *analysis_cache;
	auto const limit = layout.BlockForColumn(ready_columns - 1);
	if (!limit)
		return;
	auto const pending = first_pending;
	first_pending.reset();
	// Prepare four whole bitmaps on either side, enough for a wheel step.
	// Fine zoom still prefetches the shared FFT hops, not duplicate columns.
	constexpr size_t bitmap_width = AudioRenderer::cache_bitmap_width;
	auto const margin = layout.IsOverview() ? 4 * bitmap_width : bitmap_width;
	size_t first_block, last_block;
	if (pending) {
		first_block = *pending;
		auto const bitmap_bytes = bitmap_width * sizeof(float) * (size_t{1} << derivation_size);
		auto const capacity = layout.GetMetricsSnapshot().cache_budget_bytes / bitmap_bytes;
		auto const batch = std::clamp<size_t>(capacity, 1, 2 * margin / bitmap_width) * bitmap_width;
		last_block = std::min({last_pending, first_block + batch - 1, *limit});
	}
	else {
		auto const first = layout.BlockForColumn(start);
		if (!first)
			return;
		auto const last = layout.BlockForColumn(static_cast<uint64_t>(start) + length - 1).value_or(*limit);
		first_block = *first > margin ? *first - margin : 0;
		last_block = std::min(last + margin, *limit);
	}

	std::optional<AudioSpectrumAnalysisCache::VisibleRange> repaint;
	if (pending) {
		repaint = AudioSpectrumAnalysisCache::VisibleRange{
			.first = *pending,
			.last = last_pending,
			.ready = [callback = ready_callback](size_t first, size_t last) {
				auto const count = std::min<size_t>(last - first + 1, std::numeric_limits<int>::max());
				callback(static_cast<int>(first), static_cast<int>(count));
			},
		};
	}
	bool queued = false;
	auto queue = [&](AudioSpectrumAnalysisCache &cache) {
		if (pending && cache.AreBlocksReady(first_block, last_block))
			return;
		queued = true;
		cache.SetPrefetchBuildMaxBlocks(2 * margin);
		cache.Prefetch(first_block, last_block, repaint);
	};
	if (UsesPerChannelMonoAggregation()) {
		for (auto &cache : per_channel_caches)
			queue(*cache);
	}
	else
		queue(*analysis_cache);
	if (repaint && !queued)
		repaint->ready(repaint->first, repaint->last);
}

bool AudioSpectrumRenderer::GetCacheMetrics(AudioRendererCacheMetrics &metrics) const {
	metrics.content_kind = AudioRendererContentKind::Spectrum;
	metrics.prefetch_enabled = true;
	size_t cache_count = 0;
	auto append = [&](AudioSpectrumAnalysisCache const& cache) {
		auto const source = cache.GetMetricsSnapshot();
		++cache_count;
		metrics.generation = std::max(metrics.generation, source.generation);
		metrics.source_cache_hits += source.cache_hits;
		metrics.source_cache_misses += source.cache_misses;
		metrics.visible_builds += source.visible_builds;
		metrics.visible_lock_contention += source.visible_lock_contention;
		metrics.prefetch_requests += source.prefetch_requests;
		metrics.prefetch_builds += source.prefetch_builds;
		metrics.prefetch_busy_skips += source.prefetch_busy_skips;
		metrics.stale_drops += source.stale_drops;
		metrics.evictions += source.evictions;
		metrics.cache_entries += source.cache_entries;
		metrics.cache_bytes += source.cache_bytes;
		metrics.cache_budget_bytes += source.cache_budget_bytes;
		metrics.prefetch_enabled = metrics.prefetch_enabled && source.prefetch_enabled;
	};

	if (UsesPerChannelMonoAggregation()) {
		for (auto const& cache : per_channel_caches) {
			if (cache)
				append(*cache);
		}
	}
	else if (analysis_cache) {
		append(*analysis_cache);
	}
	return cache_count != 0;
}
