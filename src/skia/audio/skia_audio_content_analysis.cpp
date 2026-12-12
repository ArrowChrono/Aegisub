#include "skia_audio_content_analysis.h"

#include "../../audio_display_source.h"
#include "../../audio_display_analysis.h"
#include "../../audio_spectrum_analysis_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace aegisub::skia::audio {
namespace {

constexpr std::size_t kWaveformScratchBudget = 1024 * 1024;
constexpr std::uint32_t kMaximumTileColumns = 512;
constexpr std::uint32_t kMaximumSpectrumBins = 4096;
constexpr std::size_t kMinimumSpectrumDerivationSize = 4;

bool Current(ContentGeneration generation, ContentCancellationCheck const& is_current) {
	return !is_current || is_current(generation);
}

bool ValidCommonRequest(
	AudioDisplaySource const& source,
	ContentTileKey const& key,
	double milliseconds_per_pixel,
	ContentKind expected_kind) {
	if (key.kind != expected_kind
		|| !key.generation.provider
		|| !key.generation.analysis
		|| key.column_count == 0
		|| key.column_count > kMaximumTileColumns
		|| !std::isfinite(milliseconds_per_pixel)
		|| milliseconds_per_pixel <= 0.0
		|| source.GetSampleRate() <= 0
		|| source.GetChannels() <= 0
		|| source.GetChannels() > 256
		|| source.GetNumSamples() <= 0) {
		return false;
	}
	return key.tile_index <= std::numeric_limits<std::uint64_t>::max() / key.column_count;
}

std::optional<AudioSampleRange> TileSamples(ContentTileKey const& key, double samples_per_pixel, int64_t samples) {
	return GetAudioColumnSamples(key.tile_index * key.column_count, key.column_count, samples_per_pixel, samples);
}

}

struct ContentAnalyzer::Impl {
	AudioDisplaySource& source;
	std::size_t spectrum_cache_budget = kMinimumSpectrumAnalysisBudgetBytes;
	std::unique_ptr<AudioSpectrumAnalysisCache> spectrum_cache;
	AudioMixPolicy spectrum_mix_policy = AudioMixPolicy::MonoAverage;
	std::size_t spectrum_derivation_size = 0;
	std::size_t spectrum_derivation_distance = 0;
	SpectrumChannelMode spectrum_channel_mode = SpectrumChannelMode::MixedMono;
	std::vector<std::unique_ptr<AudioDisplaySource>> per_channel_sources;
	std::vector<std::unique_ptr<AudioSpectrumAnalysisCache>> per_channel_caches;

	explicit Impl(AudioDisplaySource& source)
	: source(source) {
	}

	std::size_t PerChannelBudget(std::size_t channel) const noexcept {
		auto const channel_count = std::max<std::size_t>(1, per_channel_caches.size());
		return spectrum_cache_budget / channel_count
			+ (channel < spectrum_cache_budget % channel_count ? 1 : 0);
	}

	void ApplySpectrumCacheBudget() {
		if (spectrum_cache)
			spectrum_cache->Age(spectrum_cache_budget);
		for (std::size_t channel = 0; channel < per_channel_caches.size(); ++channel) {
			if (per_channel_caches[channel])
				per_channel_caches[channel]->Age(std::max<std::size_t>(1, PerChannelBudget(channel)));
		}
	}

	AudioSpectrumAnalysisCache& SpectrumCache(SpectrumBuildRequest const& request) {
		if (!spectrum_cache
			|| spectrum_mix_policy != request.mix_policy
			|| spectrum_derivation_size != request.derivation_size
			|| spectrum_derivation_distance != request.derivation_distance
			|| spectrum_channel_mode != SpectrumChannelMode::MixedMono) {
			spectrum_cache = std::make_unique<AudioSpectrumAnalysisCache>();
			spectrum_mix_policy = request.mix_policy;
			spectrum_derivation_size = request.derivation_size;
			spectrum_derivation_distance = request.derivation_distance;
			spectrum_channel_mode = SpectrumChannelMode::MixedMono;
			spectrum_cache->SetMixPolicy(request.mix_policy);
			spectrum_cache->SetSource(&source);
			spectrum_cache->Age(spectrum_cache_budget);
		}
		spectrum_cache->SetResolution(request.derivation_size, request.derivation_distance, request.milliseconds_per_pixel);
		return *spectrum_cache;
	}

	void EnsurePerChannelCaches(SpectrumBuildRequest const& request) {
		if (request.channel_mode == SpectrumChannelMode::MixedMono || source.GetChannels() <= 1) {
			per_channel_caches.clear();
			per_channel_sources.clear();
			return;
		}

		if (spectrum_channel_mode == SpectrumChannelMode::MixedMono
			|| spectrum_derivation_size != request.derivation_size
			|| spectrum_derivation_distance != request.derivation_distance
			|| per_channel_caches.size() != static_cast<std::size_t>(source.GetChannels())) {
			per_channel_caches.clear();
			per_channel_sources.clear();
			spectrum_cache.reset();
			spectrum_channel_mode = request.channel_mode;
			spectrum_derivation_size = request.derivation_size;
			spectrum_derivation_distance = request.derivation_distance;
			for (int channel = 0; channel < source.GetChannels(); ++channel) {
				per_channel_sources.push_back(CreateSingleChannelAudioDisplaySource(&source, channel));
				auto cache = std::make_unique<AudioSpectrumAnalysisCache>();
				cache->SetSource(per_channel_sources.back().get());
				per_channel_caches.push_back(std::move(cache));
			}
		}
		// Cache individual hops, independently of the channel reduction and zoom.
		for (auto const& cache : per_channel_caches)
			cache->SetResolution(request.derivation_size, request.derivation_distance);
		ApplySpectrumCacheBudget();
	}
};

ContentAnalyzer::ContentAnalyzer(AudioDisplaySource& source)
: impl(std::make_unique<Impl>(source)) {
}

ContentAnalyzer::~ContentAnalyzer() = default;

void ContentAnalyzer::SetSpectrumCacheBudget(std::size_t budget_bytes) {
	budget_bytes = std::max<std::size_t>(1, budget_bytes);
	if (impl->spectrum_cache_budget == budget_bytes)
		return;
	impl->spectrum_cache_budget = budget_bytes;
	impl->ApplySpectrumCacheBudget();
}

ContentAnalysisCacheMetrics ContentAnalyzer::Metrics() const {
	ContentAnalysisCacheMetrics metrics;
	metrics.configured_spectrum_budget_bytes = impl->spectrum_cache_budget;
	auto append = [&metrics](AudioSpectrumAnalysisCache const& cache) {
		auto const snapshot = cache.GetMetricsSnapshot();
		++metrics.spectrum_cache_count;
		metrics.spectrum_cache_budget_bytes += snapshot.cache_budget_bytes;
		metrics.spectrum_cache_bytes += snapshot.cache_bytes;
		metrics.spectrum_cache_entries += snapshot.cache_entries;
		metrics.spectrum_cache_hits += snapshot.cache_hits;
		metrics.spectrum_cache_misses += snapshot.cache_misses;
		metrics.spectrum_visible_builds += snapshot.visible_builds;
		metrics.spectrum_cache_evictions += snapshot.evictions;
	};
	if (impl->spectrum_cache)
		append(*impl->spectrum_cache);
	for (auto const& cache : impl->per_channel_caches) {
		if (cache)
			append(*cache);
	}
	return metrics;
}

ContentBuildResult ContentAnalyzer::BuildWaveform(
	WaveformBuildRequest const& request,
	ContentCancellationCheck const& is_current) {
	auto& source = impl->source;
	if (!ValidCommonRequest(
		source,
		request.key,
		request.milliseconds_per_pixel,
		ContentKind::Waveform)
		|| request.key.spectrum_bin_count != 0) {
		return {};
	}
	if (!Current(request.key.generation, is_current))
		return { ContentBuildStatus::Cancelled, {} };

	auto const samples_per_pixel = request.milliseconds_per_pixel * source.GetSampleRate() / 1000.0;
	auto const samples = source.GetNumSamples();
	auto const span = TileSamples(request.key, samples_per_pixel, samples);
	if (!span)
		return {};
	auto const channels = source.GetChannels();
	auto const scratch_frames = std::min(static_cast<int64_t>(std::ceil(samples_per_pixel)),
		static_cast<int64_t>(kWaveformScratchBudget / (static_cast<std::size_t>(channels) * sizeof(float))));
	std::vector<float> scratch(static_cast<std::size_t>(scratch_frames) * channels);

	auto tile = std::make_shared<ContentTile>();
	tile->key = request.key;
	tile->waveform.reserve(request.key.column_count);
	for (std::uint32_t column = 0; column < request.key.column_count; ++column) {
		if (!Current(request.key.generation, is_current))
			return { ContentBuildStatus::Cancelled, {} };
		auto const range = GetAudioColumnSamples(request.key.tile_index * request.key.column_count + column,
			1, samples_per_pixel, samples);
		if (!range)
			return {};

		AudioWaveformAccumulator accumulator;
		for (auto frame = range->begin; frame < range->end;) {
			if (!Current(request.key.generation, is_current))
				return { ContentBuildStatus::Cancelled, {} };
			auto const count = std::min(range->end - frame, scratch_frames);
			source.GetFloatAudio(scratch.data(), frame, count);
			accumulator.Add(scratch.data(), count, channels, request.mix_policy);
			frame += count;
		}
		auto const summary = accumulator.Finish();
		tile->waveform.push_back({ .peak_min = summary.peak_min, .peak_max = summary.peak_max,
			.average_min = summary.avg_min, .average_max = summary.avg_max });
	}
	if (!tile->IsValid())
		return {};
	return { ContentBuildStatus::Ready, std::move(tile) };
}

ContentBuildResult ContentAnalyzer::BuildSpectrum(
	SpectrumBuildRequest const& request,
	ContentCancellationCheck const& is_current) {
	auto& source = impl->source;
	if (!ValidCommonRequest(
		source,
		request.key,
		request.milliseconds_per_pixel,
		ContentKind::Spectrum)
		|| request.derivation_size < kMinimumSpectrumDerivationSize
		|| request.derivation_size >= std::numeric_limits<std::size_t>::digits
		|| request.derivation_distance > request.derivation_size
		|| request.key.spectrum_bin_count > kMaximumSpectrumBins
		|| request.key.spectrum_bin_count != (static_cast<std::size_t>(1) << request.derivation_size)) {
		return {};
	}
	if (!Current(request.key.generation, is_current))
		return { ContentBuildStatus::Cancelled, {} };

	auto const samples_per_pixel = request.milliseconds_per_pixel * source.GetSampleRate() / 1000.0;
	if (!TileSamples(request.key, samples_per_pixel, source.GetNumSamples()))
		return {};

	auto const bin_count = static_cast<std::size_t>(request.key.spectrum_bin_count);
	impl->EnsurePerChannelCaches(request);
	AudioSpectrumAnalysisCache *cache = nullptr;
	if (impl->per_channel_caches.empty()) {
		cache = &impl->SpectrumCache(request);
		if (!cache->IsReady())
			return {};
	}
	else {
		for (auto const& channel_cache : impl->per_channel_caches) {
			if (!channel_cache || !channel_cache->IsReady())
				return {};
		}
	}

	auto tile = std::make_shared<ContentTile>();
	tile->key = request.key;
	tile->spectrum_power.resize(static_cast<std::size_t>(request.key.column_count) * bin_count);
	std::size_t previous_block = std::numeric_limits<std::size_t>::max();
	AudioSpectrumAnalysisCache::BlockHandle previous_power;
	AudioSpectrumOverview overview;
	std::vector<const float *> channel_power_inputs;
	std::vector<AudioSpectrumAnalysisCache::BlockHandle> channel_power_blocks;
	if (!cache) {
		channel_power_inputs.resize(impl->per_channel_caches.size());
		channel_power_blocks.resize(impl->per_channel_caches.size());
	}
	for (std::uint32_t column = 0; column < request.key.column_count; ++column) {
		if (!Current(request.key.generation, is_current))
			return { ContentBuildStatus::Cancelled, {} };
		auto const absolute = request.key.tile_index * request.key.column_count + column;
		if (!cache) {
			auto const windows = impl->per_channel_caches.front()->WindowsForColumn(absolute, samples_per_pixel);
			if (!windows) break;
			auto *destination = tile->spectrum_power.data() + static_cast<std::size_t>(column) * bin_count;
			auto const complete = overview.Reduce(*windows, bin_count, destination, [&](size_t hop, float *power) {
				if (!Current(request.key.generation, is_current)) return false;
				for (std::size_t channel = 0; channel < impl->per_channel_caches.size(); ++channel) {
					channel_power_blocks[channel] = impl->per_channel_caches[channel]->Get(hop);
					if (!channel_power_blocks[channel]) return false;
					channel_power_inputs[channel] = channel_power_blocks[channel].get();
				}
				if (request.channel_mode == SpectrumChannelMode::PerBinMaxPower)
					MergeSpectrumPowerBinsMax(channel_power_inputs, bin_count, power);
				else
					MergeSpectrumPowerBinsAverage(channel_power_inputs, bin_count, power);
				return true;
			});
			if (!complete)
				return {.status = Current(request.key.generation, is_current) ? ContentBuildStatus::InvalidRequest : ContentBuildStatus::Cancelled, .tile = {}};
			continue;
		}
		auto const block = cache->BlockForColumn(absolute);
		if (!block) break; // Remaining columns are already zero-filled beyond EOF.
		if (*block != previous_block) {
			previous_power = cache->Get(*block);
			if (!previous_power) return {};
			previous_block = *block;
		}
		auto const *power = previous_power.get();
		std::copy(power, power + bin_count,
			tile->spectrum_power.begin() + static_cast<std::size_t>(column) * bin_count);
	}
	if (!tile->IsValid())
		return {};
	return { ContentBuildStatus::Ready, std::move(tile) };
}

}
