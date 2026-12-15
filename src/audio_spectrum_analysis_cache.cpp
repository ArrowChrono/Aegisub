#include "audio_spectrum_analysis_cache.h"

#include "audio_display_analysis.h"
#include "audio_latest_range_scheduler.h"

#ifdef WITH_FFTW3
#include "audio_spectrum_fftw3.h"
#endif

#include "fft.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
void FillBlockWithBuiltinFft(
	std::vector<float> &fft_scratch,
	std::vector<float> const& mono_scratch,
	float *block,
	size_t sample_count,
	size_t bin_count)
{
	float *fft_input = fft_scratch.data();
	float *fft_real = fft_scratch.data() + sample_count;
	float *fft_imag = fft_scratch.data() + sample_count * 2;
	std::copy(mono_scratch.begin(), mono_scratch.end(), fft_input);

	FFT fft;
	fft.Transform(sample_count, fft_input, fft_real, fft_imag);

	for (size_t i = 0; i < bin_count; ++i)
		block[i] = fft_real[i] * fft_real[i] + fft_imag[i] * fft_imag[i];
}

}

AudioSpectrumAnalysisCache::AudioSpectrumAnalysisCache() = default;

AudioSpectrumAnalysisCache::~AudioSpectrumAnalysisCache() {
	StopScheduler();
	DestroyFftResources();
}

void AudioSpectrumAnalysisCache::StopScheduler() {
	std::unique_ptr<AudioLatestRangeScheduler> old_scheduler;
	{
		std::lock_guard<std::mutex> lock(scheduler_mutex);
		active_prefetch_generation.store(0, std::memory_order_release);
		has_active_prefetch_range = false;
		active_visible_range.reset();
		if (scheduler)
			scheduler->Invalidate();
		old_scheduler = std::move(scheduler);
	}
}

void AudioSpectrumAnalysisCache::DestroyFftResources() {
#ifdef WITH_FFTW3
	fftw3_transform.reset();
#endif

#ifdef WITH_PFFFT
	if (pffft_setup)
		pffft_destroy_setup(pffft_setup);
	pffft_setup = nullptr;

	if (pffft_input)
		pffft_aligned_free(pffft_input);
	if (pffft_output)
		pffft_aligned_free(pffft_output);
	if (pffft_work)
		pffft_aligned_free(pffft_work);
	pffft_input = nullptr;
	pffft_output = nullptr;
	pffft_work = nullptr;
#endif
	fft_scratch.clear();
}

void AudioSpectrumAnalysisCache::ClearLocked() {
	cache_blocks.clear();
	lru.clear();
	deferred_error = nullptr;
	rolling_window_valid = false;
}

void AudioSpectrumAnalysisCache::RecreateCache() {
	std::lock_guard<std::mutex> lock(cache_mutex);
	ClearLocked();
	// Keep allocation size with the cache metadata so eviction does not need
	// the FFT build lock while a provider read is in flight.
	cache_block_bytes = sizeof(float) * BinCount();
	DestroyFftResources();

	if (!source || source->GetSampleRate() <= 0 || source->GetNumSamples() <= 0 || derivation_size == 0) {
		block_count = 0;
		++metrics_generation;
		return;
	}

	samples_per_pixel = pixel_ms * source->GetSampleRate() / 1000.0;
	block_count = IsOverview() ? GetAudioDisplayBlockCount(source->GetNumSamples(), source->GetSampleRate(), pixel_ms, 1)
		: static_cast<size_t>((source->GetNumSamples() - 1) >> derivation_dist) + 1;
	max_cache_bytes = std::max(max_cache_bytes, cache_block_bytes);

#ifdef WITH_FFTW3
	fftw3_transform = audio::spectrum::TryCreateFftw3SpectrumTransform(WindowSampleCount());
	const bool has_fftw_plan = !!fftw3_transform;
#else
	const bool has_fftw_plan = false;
#endif

	if (has_fftw_plan) {
		LOG_I("audio/spectrum/fft") << "Using FFTW3 backend";
	} else {
#ifdef WITH_PFFFT
		const size_t pffft_bytes = WindowSampleCount() * sizeof(float);
		pffft_setup = pffft_new_setup(static_cast<int>(WindowSampleCount()), PFFFT_REAL);
		if (pffft_setup) {
			pffft_input = static_cast<float *>(pffft_aligned_malloc(pffft_bytes));
			pffft_output = static_cast<float *>(pffft_aligned_malloc(pffft_bytes));
			pffft_work = static_cast<float *>(pffft_aligned_malloc(pffft_bytes));
			if (!pffft_input || !pffft_output || !pffft_work)
				DestroyFftResources();
		}
		if (pffft_setup) {
			LOG_I("audio/spectrum/fft") << "Using PFFFT backend";
		} else {
			LOG_I("audio/spectrum/fft") << "Using built-in FFT backend";
			fft_scratch.resize(WindowSampleCount() * 3);
		}
#else
		LOG_I("audio/spectrum/fft") << "Using built-in FFT backend";
		fft_scratch.resize(WindowSampleCount() * 3);
#endif
	}

#ifdef WITH_FFTW3
	if (!has_fftw_plan) {
		auto error = audio::spectrum::GetFftw3LoadError();
		if (!error.empty())
			LOG_D("audio/spectrum/fft") << "FFTW3 not available: " << error;
	}
#endif

	++metrics_generation;
}

void AudioSpectrumAnalysisCache::SetSource(AudioDisplaySource *new_source) {
	StopScheduler();
	std::lock_guard<std::mutex> build_lock(build_mutex);
	if (source == new_source)
		return;
	source = new_source;
	RecreateCache();
}

void AudioSpectrumAnalysisCache::SetMixPolicy(AudioMixPolicy new_policy) {
	StopScheduler();
	std::lock_guard<std::mutex> build_lock(build_mutex);
	if (mix_policy == new_policy)
		return;
	mix_policy = new_policy;
	RecreateCache();
}

void AudioSpectrumAnalysisCache::SetCacheFormat(SpectrumCacheFormat) {
	// Phase 3 intentionally fixes the production cache to Float32. The option
	// remains accepted for config compatibility, but it does not select a
	// second storage path until cache precision is re-evaluated with data.
	cache_format = SpectrumCacheFormat::Float32;
}

void AudioSpectrumAnalysisCache::SetResolution(size_t new_derivation_size, size_t new_derivation_dist, double new_pixel_ms) {
	new_derivation_dist = std::min(new_derivation_dist, new_derivation_size);
	if (derivation_size == new_derivation_size && derivation_dist == new_derivation_dist && pixel_ms == new_pixel_ms)
		return;
	StopScheduler();
	std::scoped_lock build_lock(build_mutex);
	derivation_size = new_derivation_size;
	derivation_dist = new_derivation_dist;
	pixel_ms = new_pixel_ms;
	RecreateCache();
}

std::optional<AudioSpectrumWindows> AudioSpectrumAnalysisCache::WindowsForColumn(uint64_t column, double samples_per_column) const {
	if (!source || !block_count)
		return {};
	auto const range = GetAudioColumnSamples(column, 1, samples_per_column, source->GetNumSamples());
	if (!range || range->begin >= source->GetNumSamples())
		return {};
	auto index = static_cast<size_t>(range->begin >> derivation_dist);
	if (samples_per_column > HopSampleCount()) {
		auto const last = static_cast<size_t>((range->end - 1) >> derivation_dist);
		return AudioSpectrumWindows{.first = index, .last = last, .stride = BinCount() / HopSampleCount()};
	}
	// There is no following column to cover the last samples at a partial hop.
	if (range->end == source->GetNumSamples()
		&& range->end - static_cast<int64_t>(index * HopSampleCount()) > static_cast<int64_t>(BinCount()))
		index = static_cast<size_t>((range->end - 1) >> derivation_dist);
	return AudioSpectrumWindows{.first = index, .last = index, .stride = 1};
}

std::optional<size_t> AudioSpectrumAnalysisCache::BlockForColumn(uint64_t column) const {
	if (IsOverview())
		return column < block_count ? std::optional<size_t>(static_cast<size_t>(column)) : std::nullopt;
	auto const windows = WindowsForColumn(column, samples_per_pixel);
	return windows ? std::optional<size_t>(windows->first) : std::nullopt;
}

void AudioSpectrumAnalysisCache::Age(size_t max_size) {
	if (max_size == 0) {
		StopScheduler();
		std::scoped_lock lock(build_mutex, cache_mutex);
		ClearLocked();
		return;
	}
	std::scoped_lock lock(cache_mutex);
	max_cache_bytes = std::max(cache_block_bytes, max_size);
	TrimLocked();
}

bool AudioSpectrumAnalysisCache::IsReady() const {
	std::lock_guard<std::mutex> lock(cache_mutex);
	return source && block_count > 0 && derivation_size > 0;
}

std::pair<size_t, size_t> AudioSpectrumAnalysisCache::FrameRange(size_t block_index) const {
	if (!IsOverview())
		return {block_index, block_index};
	auto const windows = WindowsForColumn(block_index, samples_per_pixel);
	if (!windows)
		throw std::out_of_range("Invalid spectrum column");
	return {windows->first, windows->last};
}

bool AudioSpectrumOverview::Reduce(AudioSpectrumWindows windows, size_t bins, float *output,
	std::function<bool(size_t, float *)> const& load) {
	if (!load(windows.first, output)) return false;
	if (windows.first == windows.last) return true;
	peak_power.assign(output, output + bins);
	frame_power.resize(bins);
	size_t frames = 1;
	// Include the last hop even in a short, partially filled EOF column.
	for (size_t frame = windows.first; frame < windows.last;) {
		frame += std::min(windows.stride, windows.last - frame);
		if (!load(frame, frame_power.data())) return false;
		++frames;
		for (size_t bin = 0; bin < bins; ++bin) {
			output[bin] += frame_power[bin];
			peak_power[bin] = std::max(peak_power[bin], frame_power[bin]);
		}
	}
	// Keep the existing overview's 3 dB transient floor above the mean.
	float const scale = 1.f / static_cast<float>(frames);
	for (size_t bin = 0; bin < bins; ++bin)
		output[bin] = std::max(output[bin] * scale, peak_power[bin] * 0.5f);
	return true;
}

AudioSpectrumAnalysisCache::MutableBlock AudioSpectrumAnalysisCache::BuildBlock(size_t block_index, uint64_t generation) {
	auto const [first, last] = FrameRange(block_index);
	auto const bins = BinCount();
	auto block = std::make_shared_for_overwrite<float[]>(bins);
	if (first == last) {
		LoadWindow(first);
		TransformPower(block.get());
	}
	else if (!overview.Reduce({.first = first, .last = last, .stride = bins / HopSampleCount()}, bins, block.get(), [&](size_t frame, float *power) {
		if (generation && !IsCurrentPrefetchGeneration(generation)) return false;
		LoadWindow(frame);
		TransformPower(power);
		return true;
	}))
		return {};
	ValidatePower({block.get(), bins});
	return block;
}

bool AudioSpectrumAnalysisCache::ValidPower(std::span<float const> power) {
	return std::ranges::all_of(power, [](float value) { return value >= 0.F && std::isfinite(value); });
}

void AudioSpectrumAnalysisCache::ValidatePower(std::span<float const> power) {
	if (!ValidPower(power)) {
		rolling_window_valid = false;
		throw agi::AudioDecodeError("Invalid spectrum power");
	}
}

void AudioSpectrumAnalysisCache::CheckCenter(size_t center) const {
	if (derivation_dist || IsOverview() || center >= block_count)
		throw std::out_of_range("Invalid absolute FFT center");
}

#ifdef WITH_PFFFT
size_t AudioSpectrumAnalysisCache::StageFrame(size_t center, std::span<float> input) {
	CheckCenter(center);
	if (input.size() != WindowSampleCount()) throw std::logic_error("Invalid FFT input buffer");
	auto const loaded = LoadWindow(center);
	std::ranges::copy(mono_scratch, input.begin());
	return loaded;
}

void AudioSpectrumAnalysisCache::ComputePffft(PFFFT_Setup *setup, float const *input, float *output, float *work, std::span<float> power) {
	pffft_transform_ordered(setup, input, output, work, PFFFT_FORWARD);

	// Ordered real output packs the Nyquist coefficient next to DC.
	power[0] = output[0] * output[0];
	for (size_t i = 1; i < power.size(); ++i) {
		const float real = output[i * 2];
		const float imag = output[i * 2 + 1];
		power[i] = real * real + imag * imag;
	}
}
#endif

size_t AudioSpectrumAnalysisCache::ComputeFrame(size_t center, std::span<float> power) {
	CheckCenter(center);
	if (power.size() != BinCount()) {
		throw std::logic_error("Invalid spectrum power buffer");
	}
	auto const loaded = LoadWindow(center);
	TransformPower(power.data());
	ValidatePower(power);
	return loaded;
}

size_t AudioSpectrumAnalysisCache::LoadWindow(size_t block_index) {
	const int channels = std::max(1, source->GetChannels());
	const size_t sample_count = WindowSampleCount();
	const size_t hop_samples = block_index > rolling_window_block_index
		? (block_index - rolling_window_block_index) * HopSampleCount() : 0;

	int64_t first_sample = (static_cast<int64_t>(block_index) << derivation_dist) - (static_cast<int64_t>(1) << derivation_size);
	bool reused_window = rolling_window_valid
		&& hop_samples > 0 && hop_samples < sample_count
		&& (derivation_dist == 0 || block_index == rolling_window_block_index + 1)
		&& mono_scratch.size() == sample_count;
	// Moving the overlap or reading the tail can fail. Only a complete read
	// below makes this scratch window reusable by another block.
	rolling_window_valid = false;

	auto const loaded = reused_window ? hop_samples : sample_count;
	auto const overlap = sample_count - loaded;
	if (reused_window) {
		std::move(mono_scratch.begin() + hop_samples, mono_scratch.end(), mono_scratch.begin());
	}
	else {
		mono_scratch.resize(sample_count);
	}
	auto *tail = mono_scratch.data() + overlap;
	first_sample += static_cast<int64_t>(overlap);
	if (channels == 1) {
		source->GetFloatAudio(tail, first_sample, static_cast<int64_t>(loaded));
	}
	else {
		audio_scratch.resize(loaded * channels);
		source->GetFloatAudio(audio_scratch.data(), first_sample, static_cast<int64_t>(loaded));
		MixAudioToMono(mix_policy, audio_scratch.data(), static_cast<int>(loaded), channels, tail);
	}

	rolling_window_valid = true;
	rolling_window_block_index = block_index;
	return loaded;
}

void AudioSpectrumAnalysisCache::TransformPower(float *block) {
	const size_t bin_count = BinCount();
#ifdef WITH_FFTW3
	if (fftw3_transform) {
		if (fftw3_transform->ExecutePower(mono_scratch.data(), block, bin_count))
			return;
		fftw3_transform.reset();
#ifdef WITH_PFFFT
		if (!pffft_setup)
			fft_scratch.resize(WindowSampleCount() * 3);
#else
		fft_scratch.resize(WindowSampleCount() * 3);
#endif
	}
#endif

#ifdef WITH_PFFFT
	if (pffft_setup) {
		std::copy(mono_scratch.begin(), mono_scratch.end(), pffft_input);
		ComputePffft(pffft_setup, pffft_input, pffft_output, pffft_work, {block, bin_count});
		return;
	}
#endif

	FillBlockWithBuiltinFft(fft_scratch, mono_scratch, block, WindowSampleCount(), bin_count);
}

AudioSpectrumAnalysisCache::BlockHandle AudioSpectrumAnalysisCache::FindAndTouchLocked(size_t block_index) {
	auto const it = cache_blocks.find(block_index);
	if (it == cache_blocks.end())
		return {};
	lru.splice(lru.begin(), lru, it->second.position);
	++metrics_cache_hits;
	return it->second.block;
}

void AudioSpectrumAnalysisCache::PublishLocked(size_t block_index, BlockHandle block) {
	if (deferred_error_index == block_index)
		deferred_error = nullptr;
	// Both builders recheck for a hit under build_mutex before building.
	lru.push_front(block_index);
	auto rollback = agi::make_scope_exit([this] { lru.pop_front(); });
	if (!cache_blocks.emplace(block_index, CacheEntry{.block = std::move(block), .position = lru.begin()}).second) {
		throw std::logic_error("Duplicate spectrum cache block");
	}
	rollback.release();
	TrimLocked();
}

void AudioSpectrumAnalysisCache::TrimLocked() {
	while (CacheBytesLocked() > max_cache_bytes) {
		cache_blocks.erase(lru.back());
		lru.pop_back();
		++metrics_evictions;
	}
}

AudioSpectrumAnalysisCache::BlockHandle AudioSpectrumAnalysisCache::Get(size_t block_index, bool build_if_missing) {
	{
		std::lock_guard<std::mutex> lock(cache_mutex);
		if (block_index >= block_count)
			return {};
		if (auto block = FindAndTouchLocked(block_index))
			return block;
		if (!build_if_missing) {
			if (deferred_error && deferred_error_index == block_index)
				std::rethrow_exception(std::exchange(deferred_error, nullptr));
			return {};
		}
	}

	{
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
		BlockHandle built = BuildBlock(block_index);

		std::lock_guard<std::mutex> lock(cache_mutex);
		if (block_index >= block_count)
			return {};
		PublishLocked(block_index, built);
		++metrics_cache_misses;
		++metrics_visible_builds;
		return built;
	}
}

AudioSpectrumAnalysisCache::BlockHandle AudioSpectrumAnalysisCache::GetIfReady(size_t block_index) {
	std::lock_guard<std::mutex> lock(cache_mutex);
	if (block_count == 0 || block_index >= block_count)
		return {};
	auto const it = cache_blocks.find(block_index);
	if (it == cache_blocks.end())
		return {};
	return it->second.block;
}

bool AudioSpectrumAnalysisCache::AreBlocksReady(size_t first_block, size_t last_block) {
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

void AudioSpectrumAnalysisCache::Prefetch(size_t first_block, size_t last_block, std::optional<VisibleRange> visible) {
	if (!prefetch_enabled.load(std::memory_order_relaxed) || last_block < first_block)
		return;
	{
		std::lock_guard<std::mutex> lock(cache_mutex);
		if (!source || block_count == 0 || first_block >= block_count)
			return;
		last_block = std::min(last_block, block_count - 1);
		++metrics_prefetch_requests;
	}

	std::scoped_lock lock(scheduler_mutex);
	// A partial scroll copies earlier placeholders to their new position.
	// Replace stale work but keep its repaint span until the UI is notified.
	if (active_visible_range) {
		if (!visible)
			return;
		visible->first = std::min(visible->first, active_visible_range->first);
		visible->last = std::max(visible->last, active_visible_range->last);
	}
	active_visible_range = std::move(visible);
	if (has_active_prefetch_range && active_prefetch_first == first_block && active_prefetch_last == last_block)
		return;
	if (!scheduler) {
		scheduler = std::make_unique<AudioLatestRangeScheduler>(
			[this](size_t first, size_t last, uint64_t generation) {
				ProcessPrefetch(first, last, generation);
			});
	}
	auto const generation = scheduler->CurrentGeneration() + 1;
	active_prefetch_generation.store(generation, std::memory_order_release);
	has_active_prefetch_range = true;
	active_prefetch_first = first_block;
	active_prefetch_last = last_block;
	scheduler->Request(first_block, last_block);
}

void AudioSpectrumAnalysisCache::SetPrefetchEnabled(bool enabled) {
	prefetch_enabled.store(enabled, std::memory_order_relaxed);
	if (!enabled)
		StopScheduler();
}

void AudioSpectrumAnalysisCache::SetPrefetchBuildMaxBlocks(size_t max_blocks) {
	prefetch_build_max_blocks.store(
		std::max<size_t>(1, std::min(max_prefetch_blocks, max_blocks)),
		std::memory_order_relaxed);
}

void AudioSpectrumAnalysisCache::SetReadyCallback(std::function<void()> callback) {
	std::lock_guard<std::mutex> lock(ready_callback_mutex);
	ready_callback = std::move(callback);
}

bool AudioSpectrumAnalysisCache::IsCurrentPrefetchGeneration(uint64_t generation) const {
	return generation != 0
		&& generation == active_prefetch_generation.load(std::memory_order_acquire);
}

void AudioSpectrumAnalysisCache::NotifyReady(std::optional<VisibleRange> const& visible) const {
	std::function<void()> callback;
	if (!visible) {
		std::scoped_lock lock(ready_callback_mutex);
		callback = ready_callback;
	}
	try {
		if (visible)
			visible->ready(visible->first, visible->last);
		else if (callback)
			callback();
	}
	catch (...) {
		LOG_W("audio/spectrum/prefetch") << "Spectrum prefetch ready callback failed";
	}
}

void AudioSpectrumAnalysisCache::ProcessPrefetch(
	size_t first_block,
	size_t last_block,
	uint64_t generation) {
	bool built_any = false;
	bool completed = false;
	std::exception_ptr failure;
	size_t failed_index = first_block;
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
			if (cache_blocks.contains(block_index))
				return true;
		}

		MutableBlock built;
		try {
			built = BuildBlock(block_index, generation);
		}
		catch (...) {
			rolling_window_valid = false;
			failure = std::current_exception();
			failed_index = block_index;
			record_busy();
			return false;
		}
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
		return true;
	};

	auto hint_and_build = [&](size_t range_first, size_t range_last) {
		if (range_last < range_first || !IsCurrentPrefetchGeneration(generation))
			return false;
		try {
			auto const half_window = static_cast<int64_t>(BinCount());
			auto const start_sample = std::max<int64_t>(
				0,
				(static_cast<int64_t>(FrameRange(range_first).first) << derivation_dist) - half_window);
			auto const last_center = static_cast<int64_t>(FrameRange(range_last).second) << derivation_dist;
			auto const end_sample = last_center + std::min(half_window, source->GetNumSamples() - last_center);
			if (end_sample > start_sample)
				source->HintFloatAudio(start_sample, end_sample - start_sample);
		}
		catch (...) {
			// A failed provider hint must not strand a deferred visible paint.
			LOG_W("audio/spectrum/prefetch") << "Spectrum provider range hint failed";
		}
		for (size_t block_index = range_first; block_index <= range_last; ++block_index) {
			if (!build_one(block_index))
				return false;
		}
		return true;
	};

	if (last_block >= first_block) {
		auto const max_blocks = prefetch_build_max_blocks.load(std::memory_order_relaxed);
		auto const span_minus_one = last_block - first_block;
		if (span_minus_one < max_blocks) {
			completed = hint_and_build(first_block, last_block);
		}
		else {
			auto const lower_count = (max_blocks + 1) / 2;
			auto const upper_count = max_blocks - lower_count;
			bool const lower_complete = hint_and_build(
				first_block,
				first_block + lower_count - 1);
			if (lower_complete && upper_count > 0)
				hint_and_build(last_block - upper_count + 1, last_block);
		}
	}

	std::optional<VisibleRange> visible;
	{
		std::scoped_lock lock(scheduler_mutex);
		if (IsCurrentPrefetchGeneration(generation)) {
			visible = std::exchange(active_visible_range, {});
			if (failure && visible) {
				std::scoped_lock cache_lock(cache_mutex);
				deferred_error = failure;
				deferred_error_index = failed_index;
				completed = true;
			}
			active_prefetch_generation.store(0, std::memory_order_release);
			has_active_prefetch_range = false;
		}
	}
	// A speculative request may have finished between a paint miss and
	// this request. The waiting bitmap still needs a repaint on that hit.
	if (built_any || (completed && visible))
		NotifyReady(visible);
}

AudioSpectrumAnalysisCacheMetrics AudioSpectrumAnalysisCache::GetMetricsSnapshot() const {
	std::lock_guard<std::mutex> lock(cache_mutex);
	AudioSpectrumAnalysisCacheMetrics m;
	m.generation = metrics_generation;
	m.cache_hits = metrics_cache_hits;
	m.cache_misses = metrics_cache_misses;
	m.visible_builds = metrics_visible_builds;
	m.visible_lock_contention = metrics_visible_lock_contention;
	m.prefetch_requests = metrics_prefetch_requests;
	m.prefetch_builds = metrics_prefetch_builds;
	m.prefetch_busy_skips = metrics_prefetch_busy_skips;
	m.prefetch_enabled = prefetch_enabled.load(std::memory_order_relaxed);
	m.stale_drops = metrics_stale_drops;
	m.evictions = metrics_evictions;
	m.cache_entries = cache_blocks.size();
	m.cache_bytes = CacheBytesLocked();
	m.cache_budget_bytes = max_cache_bytes;
	m.cache_touch_entries = lru.size();
	return m;
}
