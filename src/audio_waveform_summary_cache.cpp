#include "audio_waveform_summary_cache.h"

#include "audio_latest_range_scheduler.h"

#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <stdexcept>
#include <limits>
#include <utility>

namespace {
constexpr size_t block_bytes = sizeof(AudioWaveformSummaryBlock);
constexpr size_t kWaveformBuildChunkTargetBytes = 8 * 1024 * 1024;
constexpr size_t kWaveformBuildProviderChunkMaxMilliseconds = 2000;
constexpr size_t kWaveformPrefetchHardMaxBlocks = 64;

void AccumulatePcm16(int16_t const *samples, int64_t count, AudioWaveformPcm16Summary &summary) {
	for (int64_t i = 0; i < count; ++i) {
		int const sample = samples[i];
		if (sample > 0) {
			summary.peak_max = std::max(summary.peak_max, sample);
			summary.avg_max_accum += sample;
		}
		else {
			summary.peak_min = std::min(summary.peak_min, sample);
			summary.avg_min_accum += sample;
		}
	}
}
}

AudioWaveformSummaryCache::AudioWaveformSummaryCache() = default;

AudioWaveformSummaryCache::~AudioWaveformSummaryCache() {
	StopScheduler();
}

void AudioWaveformSummaryCache::StopScheduler() {
	std::unique_ptr<AudioLatestRangeScheduler> old_scheduler;
	{
		std::lock_guard<std::mutex> lock(scheduler_mutex);
		active_prefetch_generation.store(0, std::memory_order_release);
		has_active_prefetch_range = false;
		if (scheduler)
			scheduler->Invalidate();
		old_scheduler = std::move(scheduler);
	}
}

bool AudioWaveformSummaryCache::IsCurrentPrefetchGeneration(uint64_t generation) const {
	return generation != 0
		&& generation == active_prefetch_generation.load(std::memory_order_acquire);
}

void AudioWaveformSummaryCache::NotifyReady() const {
	std::function<void()> callback;
	{
		std::lock_guard<std::mutex> lock(ready_callback_mutex);
		callback = ready_callback;
	}
	if (!callback)
		return;
	try {
		callback();
	}
	catch (...) {
	}
}

void AudioWaveformSummaryCache::ClearLocked() {
	cache_blocks.clear();
	lru.clear();
}

void AudioWaveformSummaryCache::RecreateCache() {
	ClearLocked();
	block_count = source ? GetAudioDisplayBlockCount(source->GetNumSamples(), source->GetSampleRate(),
		pixel_ms, AudioWaveformSummaryBlock::width) : 0;
	++metrics_generation;
}

AudioWaveformSummaryCache::BlockHandle AudioWaveformSummaryCache::BuildBlock(size_t block_index, uint64_t generation) {
	constexpr auto width = AudioWaveformSummaryBlock::width;
	if (block_index >= block_count || block_index > std::numeric_limits<size_t>::max() / width)
		return {};

	auto const channels = source->GetChannels();
	if (channels <= 0) return {};
	return reader.Read(*source, {
		.first_column = block_index * width, .columns = width,
		.samples_per_pixel = pixel_ms * source->GetSampleRate() / 1000.0, .mix_policy = mix_policy,
		.max_frames_per_read = kWaveformBuildChunkTargetBytes / sizeof(float) / channels
	}, [this, generation] {
		return generation && (!IsCurrentPrefetchGeneration(generation) || visible_waiters.load(std::memory_order_acquire));
	});
}

std::shared_ptr<AudioWaveformSummaryBlock const> AudioWaveformBlockReader::Read(AudioDisplaySource& source,
	Request const& request, std::function<bool()> const& cancelled, Progress *progress) {
	auto const width = request.columns;
	auto const channels = source.GetChannels();
	auto const rate = source.GetSampleRate();
	if (!width || width > AudioWaveformSummaryBlock::width || request.first_column > std::numeric_limits<uint64_t>::max() - width
		|| rate <= 0 || channels <= 0 || !request.max_frames_per_read
		|| request.max_frames_per_read > std::numeric_limits<size_t>::max() / sizeof(float) / channels)
		return {};
	auto const max_frames = std::min<int64_t>(static_cast<int64_t>(rate) * kWaveformBuildProviderChunkMaxMilliseconds / 1000,
		request.max_frames_per_read);
	std::array<int64_t, AudioWaveformSummaryBlock::width + 1> boundaries;
	auto const samples = source.GetNumSamples();
	if (samples < 0) return {};
	for (size_t i = 0; i <= width; ++i) {
		if (request.grid) {
			auto const boundary = request.grid->Boundary(request.first_column + i);
			if (!boundary) return {};
			boundaries[i] = std::min(*boundary, samples);
		}
		else {
			auto const range = GetAudioColumnSamples(request.first_column, i, request.samples_per_pixel, samples);
			if (!range) return {};
			boundaries[i] = range->end;
		}
		if (i && boundaries[i] - boundaries[i - 1] > std::numeric_limits<int64_t>::max() / 32768)
			return {};
	}

	auto block = std::make_shared<AudioWaveformSummaryBlock>();
	AudioWaveformAccumulator accumulator;
	size_t column = 0;
	// A read can cover many narrow columns or just part of one wide column.
	// Finalize a column exactly once, after its last real sample.
	for (auto start = boundaries.front(); start < boundaries[width];) {
		if (cancelled && cancelled())
			return {};
		auto const count = std::min(max_frames, boundaries[width] - start);
		bool exact = false;
		if (channels == 1) {
			// Reserve the bounded read size once. Geometric growth across zooms
			// could otherwise exceed the worker's scratch allowance.
			pcm16_samples.reserve(static_cast<size_t>(max_frames));
			pcm16_samples.resize(static_cast<size_t>(count));
			exact = source.GetInt16MonoAudio(pcm16_samples.data(), start, count);
		}
		if (start != boundaries.front() && exact != block->has_exact_pcm16)
			throw std::logic_error("Waveform input format changed within a block");
		block->has_exact_pcm16 = exact;
		if (!exact) {
			float_samples.reserve(static_cast<size_t>(max_frames) * channels);
			float_samples.resize(static_cast<size_t>(count) * channels);
			source.GetFloatAudio(float_samples.data(), start, count);
		}
		if (progress) {
			++progress->reads;
			progress->frames += count;
		}
		auto const end = start + count;
		while (column < width && boundaries[column] < end) {
			auto const first = std::max(boundaries[column], start);
			auto const last = std::min(boundaries[column + 1], end);
			auto const offset = static_cast<size_t>(first - start);
			auto &pcm = block->pcm16_summaries[column];
			if (exact)
				AccumulatePcm16(pcm16_samples.data() + offset, last - first, pcm);
			else
				accumulator.Add(float_samples.data() + offset * channels, last - first, channels, request.mix_policy);
			if (last < boundaries[column + 1])
				break;
			auto const frames = last - boundaries[column];
			if (exact && frames > 0) {
				constexpr double scale = 1.0 / 32768.0;
				accumulator = {
					.peak_min = static_cast<float>(pcm.peak_min * scale), .peak_max = static_cast<float>(pcm.peak_max * scale),
					.sum_min = pcm.avg_min_accum * scale, .sum_max = pcm.avg_max_accum * scale, .frames = frames
				};
			}
			block->summaries[column] = accumulator.Finish();
			accumulator = {};
			++column;
		}
		start = end;
	}
	return block;
}

AudioWaveformSummaryCache::BlockHandle AudioWaveformSummaryCache::FindAndTouchLocked(size_t block_index) {
	auto const it = cache_blocks.find(block_index);
	if (it == cache_blocks.end())
		return {};
	lru.splice(lru.begin(), lru, it->second.position);
	++metrics_cache_hits;
	return it->second.block;
}

void AudioWaveformSummaryCache::PublishLocked(size_t block_index, BlockHandle block) {
	lru.push_front(block_index);
	auto rollback = agi::make_scope_exit([this] { lru.pop_front(); });
	if (!cache_blocks.emplace(block_index, CacheEntry{.block = std::move(block), .position = lru.begin()}).second)
		throw std::logic_error("Duplicate waveform cache block");
	rollback.release();
	TrimLocked();
}

void AudioWaveformSummaryCache::TrimLocked() {
	while (cache_blocks.size() > max_cache_bytes / block_bytes) {
		cache_blocks.erase(lru.back());
		lru.pop_back();
		++metrics_evictions;
	}
}

void AudioWaveformSummaryCache::SetSource(AudioDisplaySource *new_source) {
	StopScheduler();
	std::lock_guard<std::mutex> build_lock(build_mutex);
	std::lock_guard<std::mutex> lock(cache_mutex);
	if (source == new_source)
		return;
	source = new_source;
	RecreateCache();
}

void AudioWaveformSummaryCache::SetMillisecondsPerPixel(double new_pixel_ms) {
	StopScheduler();
	std::lock_guard<std::mutex> build_lock(build_mutex);
	std::lock_guard<std::mutex> lock(cache_mutex);
	if (pixel_ms == new_pixel_ms)
		return;
	pixel_ms = new_pixel_ms;
	RecreateCache();
}

void AudioWaveformSummaryCache::SetMixPolicy(AudioMixPolicy new_policy) {
	StopScheduler();
	std::lock_guard<std::mutex> build_lock(build_mutex);
	std::lock_guard<std::mutex> lock(cache_mutex);
	if (mix_policy == new_policy)
		return;
	mix_policy = new_policy;
	RecreateCache();
}

void AudioWaveformSummaryCache::Age(size_t max_size) {
	if (max_size == 0) {
		StopScheduler();
		std::lock_guard<std::mutex> build_lock(build_mutex);
		std::lock_guard<std::mutex> lock(cache_mutex);
		ClearLocked();
		reader = {};
		return;
	}

	std::lock_guard<std::mutex> lock(cache_mutex);
	max_cache_bytes = std::max(block_bytes, max_size);
	TrimLocked();
}

bool AudioWaveformSummaryCache::IsReady() const {
	std::lock_guard<std::mutex> lock(cache_mutex);
	return source && pixel_ms > 0.0 && block_count > 0;
}

AudioWaveformSummaryCache::BlockHandle AudioWaveformSummaryCache::Get(size_t block_index) {
	{
		std::lock_guard<std::mutex> lock(cache_mutex);
		if (block_index >= block_count)
			return {};
		if (auto block = FindAndTouchLocked(block_index))
			return block;
	}

	std::unique_lock<std::mutex> build_lock(build_mutex, std::try_to_lock);
	if (!build_lock.owns_lock()) {
		visible_waiters.fetch_add(1, std::memory_order_acq_rel);
		{
			std::lock_guard<std::mutex> lock(cache_mutex);
			++metrics_visible_lock_contention;
		}
		try {
			build_lock.lock();
		}
		catch (...) {
			visible_waiters.fetch_sub(1, std::memory_order_acq_rel);
			throw;
		}
		visible_waiters.fetch_sub(1, std::memory_order_acq_rel);
	}

	{
		std::lock_guard<std::mutex> lock(cache_mutex);
		if (block_index >= block_count)
			return {};
		if (auto block = FindAndTouchLocked(block_index))
			return block;
	}

	auto built = BuildBlock(block_index);
	std::lock_guard<std::mutex> lock(cache_mutex);
	++metrics_cache_misses;
	if (built) {
		PublishLocked(block_index, built);
		++metrics_visible_builds;
	}
	return built;
}

AudioWaveformSummaryCache::BlockHandle AudioWaveformSummaryCache::GetIfReady(size_t block_index) {
	std::lock_guard<std::mutex> lock(cache_mutex);
	auto const it = cache_blocks.find(block_index);
	return it == cache_blocks.end() ? BlockHandle{} : it->second.block;
}

bool AudioWaveformSummaryCache::AreBlocksReady(size_t first_block, size_t last_block) {
	if (last_block < first_block)
		return true;
	std::lock_guard<std::mutex> lock(cache_mutex);
	if (block_count == 0 || first_block >= block_count)
		return false;
	last_block = std::min(last_block, block_count - 1);
	for (size_t block_index = first_block; block_index <= last_block; ++block_index) {
		if (!cache_blocks.contains(block_index))
			return false;
	}
	return true;
}

void AudioWaveformSummaryCache::Prefetch(size_t first_block, size_t last_block) {
	if (!prefetch_enabled.load(std::memory_order_relaxed) || last_block < first_block)
		return;
	{
		std::lock_guard<std::mutex> lock(cache_mutex);
		if (!source || block_count == 0 || first_block >= block_count)
			return;
		last_block = std::min(last_block, block_count - 1);
		++metrics_prefetch_requests;
	}

	std::lock_guard<std::mutex> lock(scheduler_mutex);
	if (has_active_prefetch_range
		&& active_prefetch_first == first_block
		&& active_prefetch_last == last_block) {
		return;
	}
	if (!scheduler) {
		scheduler = std::make_unique<AudioLatestRangeScheduler>(
			[this](size_t first, size_t last, uint64_t generation) {
				ProcessPrefetch(first, last, generation);
			});
	}
	const uint64_t generation = scheduler->CurrentGeneration() + 1;
	active_prefetch_generation.store(generation, std::memory_order_release);
	has_active_prefetch_range = true;
	active_prefetch_first = first_block;
	active_prefetch_last = last_block;
	scheduler->Request(first_block, last_block);
}

void AudioWaveformSummaryCache::SetPrefetchEnabled(bool enabled) {
	prefetch_enabled.store(enabled, std::memory_order_relaxed);
	if (!enabled)
		StopScheduler();
}

void AudioWaveformSummaryCache::SetPrefetchBuildMaxBlocks(size_t max_blocks) {
	prefetch_build_max_blocks.store(
		std::max<size_t>(1, std::min(kWaveformPrefetchHardMaxBlocks, max_blocks)),
		std::memory_order_relaxed);
}

void AudioWaveformSummaryCache::SetReadyCallback(std::function<void()> callback) {
	std::lock_guard<std::mutex> lock(ready_callback_mutex);
	ready_callback = std::move(callback);
}

void AudioWaveformSummaryCache::ProcessPrefetch(
	size_t first_block,
	size_t last_block,
	uint64_t generation) {
	bool built_any = false;
	bool stale_recorded = false;
	auto record_stale = [&] {
		if (stale_recorded)
			return;
		std::lock_guard<std::mutex> lock(cache_mutex);
		++metrics_stale_drops;
		stale_recorded = true;
	};
	auto record_busy = [&] {
		std::lock_guard<std::mutex> lock(cache_mutex);
		++metrics_prefetch_busy_skips;
	};

	auto build_one = [&](size_t block_index) {
		if (!IsCurrentPrefetchGeneration(generation)) {
			record_stale();
			return false;
		}
		{
			std::lock_guard<std::mutex> lock(cache_mutex);
			if (block_index >= block_count)
				return false;
			if (cache_blocks.contains(block_index))
				return true;
		}
		if (visible_waiters.load(std::memory_order_acquire) != 0) {
			record_busy();
			return false;
		}

		std::unique_lock<std::mutex> build_lock(build_mutex, std::try_to_lock);
		if (!build_lock.owns_lock()) {
			record_busy();
			return false;
		}
		if (!IsCurrentPrefetchGeneration(generation)) {
			record_stale();
			return false;
		}
		{
			std::lock_guard<std::mutex> lock(cache_mutex);
			if (block_index >= block_count)
				return false;
			if (cache_blocks.contains(block_index))
				return true;
		}

		BlockHandle built;
		try {
			built = BuildBlock(block_index, generation);
		}
		catch (...) {
			record_busy();
			return false;
		}
		if (!built) {
			if (!IsCurrentPrefetchGeneration(generation))
				record_stale();
			else if (visible_waiters.load(std::memory_order_acquire) != 0)
				record_busy();
			return false;
		}

		{
			std::lock_guard<std::mutex> scheduler_lock(scheduler_mutex);
			if (!IsCurrentPrefetchGeneration(generation)) {
				record_stale();
				return false;
			}

			std::lock_guard<std::mutex> lock(cache_mutex);
			if (block_index >= block_count)
				return false;
			PublishLocked(block_index, std::move(built));
			++metrics_prefetch_builds;
			built_any = true;
		}
		return true;
	};

	auto hint_and_build = [&](size_t range_first, size_t range_last) {
		if (range_last < range_first || !IsCurrentPrefetchGeneration(generation))
			return false;
		try {
			auto const range = GetAudioColumnSamples(range_first * AudioWaveformSummaryBlock::width,
				(range_last - range_first + 1) * AudioWaveformSummaryBlock::width,
				pixel_ms * source->GetSampleRate() / 1000.0, source->GetNumSamples());
			if (range && range->end > range->begin)
				source->HintFloatAudio(range->begin, range->end - range->begin);
		}
		catch (...) {
			record_busy();
			return false;
		}
		for (size_t block_index = range_first; block_index <= range_last; ++block_index) {
			if (!build_one(block_index))
				return false;
		}
		return true;
	};

	const size_t max_blocks = prefetch_build_max_blocks.load(std::memory_order_relaxed);
	const size_t span_minus_one = last_block - first_block;
	if (span_minus_one < max_blocks) {
		hint_and_build(first_block, last_block);
	}
	else {
		const size_t lower_count = (max_blocks + 1) / 2;
		const size_t upper_count = max_blocks - lower_count;
		const bool lower_complete = hint_and_build(
			first_block,
			first_block + lower_count - 1);
		if (lower_complete && upper_count > 0)
			hint_and_build(last_block - upper_count + 1, last_block);
	}

	{
		std::lock_guard<std::mutex> lock(scheduler_mutex);
		if (IsCurrentPrefetchGeneration(generation)) {
			active_prefetch_generation.store(0, std::memory_order_release);
			has_active_prefetch_range = false;
		}
	}
	if (built_any)
		NotifyReady();
}

AudioWaveformSummaryCacheMetrics AudioWaveformSummaryCache::GetMetricsSnapshot() const {
	std::lock_guard<std::mutex> lock(cache_mutex);
	AudioWaveformSummaryCacheMetrics metrics;
	metrics.generation = metrics_generation;
	metrics.cache_hits = metrics_cache_hits;
	metrics.cache_misses = metrics_cache_misses;
	metrics.visible_builds = metrics_visible_builds;
	metrics.visible_lock_contention = metrics_visible_lock_contention;
	metrics.prefetch_requests = metrics_prefetch_requests;
	metrics.prefetch_builds = metrics_prefetch_builds;
	metrics.prefetch_busy_skips = metrics_prefetch_busy_skips;
	metrics.prefetch_enabled = prefetch_enabled.load(std::memory_order_relaxed);
	metrics.active_prefetch_generation = active_prefetch_generation.load(std::memory_order_acquire);
	metrics.stale_drops = metrics_stale_drops;
	metrics.evictions = metrics_evictions;
	metrics.cache_entries = cache_blocks.size();
	metrics.cache_bytes = cache_blocks.size() * block_bytes;
	metrics.cache_budget_bytes = max_cache_bytes;
	metrics.cache_touch_entries = lru.size();
	metrics.index_slots = cache_blocks.size();
	return metrics;
}
