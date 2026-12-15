#include "audio_analysis_session.h"

#include "audio_latest_range_scheduler.h"
#include "audio_spectrum_analysis_cache.h"
#include "audio_waveform_summary_cache.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <semaphore>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>

AudioSourceSession::AudioSourceSession(Changed changed) : changed(std::move(changed)) {}
AudioSourceSession::~AudioSourceSession() = default;

bool AudioSourceSession::Open(std::unique_ptr<agi::AudioProvider> candidate, agi::fs::path const& path) {
	if (!candidate)
		return false;
	if (notifying)
		throw std::logic_error("Cannot replace audio during source notification");

	{
		// The old player's and displays' borrowed pointers remain valid until all
		// listeners have synchronously stopped reading and switched providers.
		auto next = std::make_unique<AudioAnalysisSession>(*candidate, epoch + 1);
		if (analysis)
			analysis->Stop();
		auto previous = std::exchange(provider, std::move(candidate));
		auto previous_analysis = std::exchange(analysis, std::move(next));
		++epoch;
		notifying = true;
		auto finish = agi::make_scope_exit([this] { notifying = false; });
		changed(provider.get(), path);
	}
	if (std::exchange(close_requested, false))
		Close();
	return true;
}

void AudioSourceSession::Close() {
	if (!provider)
		return;
	if (notifying) {
		// Opening the audio player can fail inside the provider signal.
		close_requested = true;
		return;
	}
	analysis->Stop();
	auto previous = std::move(provider);
	auto previous_analysis = std::move(analysis);
	notifying = true;
	auto finish = agi::make_scope_exit([this] { notifying = false; });
	changed(nullptr, {});
}

namespace {
constexpr int width = AudioAnalysisBlock::width;
constexpr size_t waveform_read_frames = 32768;
static_assert(width == AudioWaveformSummaryBlock::width);

struct Key {
	int64_t position;
	unsigned size;
	AudioSpectrumInputFormat format;
	int channel;
	double pixel_ms = 0;
	int zoom = 0;
	unsigned distance = 0;
	auto operator<=>(Key const&) const = default;
};

// A frame can outlive both its LRU node and the entire source. A lease owns
// only the payload and this counter, never the worker, a provider or a window.
struct Storage {
	std::atomic<size_t> allocated{0};
	std::atomic<uint64_t> change{0};
	void Wake() {
		++change;
		change.notify_all();
	}
};

struct Frame {
	std::shared_ptr<Storage> storage;
	size_t bytes;
	AudioSpectrumAnalysisCache::BlockHandle power;
	AudioWaveformSummaryCache::BlockHandle waveform;
	Frame(std::shared_ptr<Storage> storage, size_t bytes) : storage(std::move(storage)), bytes(bytes) {
		this->storage->allocated += bytes;
	}
	~Frame() {
		storage->allocated -= bytes;
		storage->Wake();
	}
};
using Handle = std::shared_ptr<Frame const>;
struct Entry {
	Handle frame;
	std::list<Key>::iterator position;
	bool prefetched;
	bool intermediate;
	uint64_t batch = 0;
};
constexpr size_t index_cost = sizeof(std::pair<Key const, Entry>) + sizeof(Key) + 6 * sizeof(void *);

// A column can be wider than a transform. Keep the partition implicit so even
// an extreme zoom has bounded working storage and can be cancelled per window.
struct SpectrumSegments {
	int64_t first, last, samples;
	int64_t window, hop;

	[[nodiscard]] int64_t Count() const {
		auto const length = last - first;
		return length / window + (length % window != 0);
	}

	[[nodiscard]] int64_t Boundary(int64_t i) const {
		// Work backwards from the last edge. The unused tail is less than
		// one window, so neither unsigned product can exceed length + window.
		auto const count = static_cast<uint64_t>(Count());
		if (!count) throw std::logic_error("No segments in an empty audio column");
		auto const remaining = count - i;
		auto const padding = count * window - (last - first);
		auto const unused = remaining * padding / count;
		return last - static_cast<int64_t>((remaining * window) - unused);
	}

	[[nodiscard]] int64_t Center(int64_t i) const {
		auto const u = Boundary(i);
		auto const v = Boundary(i + 1);
		auto const radius = window / 2;
		auto const lo = std::max<int64_t>(0, v - radius);
		auto const hi = u + std::min(radius, samples - 1 - u);
		auto const middle = u + (v - u) / 2;
		auto const left = middle - middle % hop;
		bool const has_right = hi - left >= hop;
		if (left < lo) return has_right ? left + hop : middle;
		// Include the half sample of an odd segment. Exact ties go left.
		return has_right && 2 * (middle - left) + (v - u) % 2 > hop ? left + hop : left;
	}
};

// A jump only publishes the finished column. Reuse one window across its
// centers and across columns, without giving temporary power arrays LRU leases.
struct WindowScratch {
	std::vector<float> power;
	std::vector<float const *> inputs;
};

void MergeChannels(AudioSpectrumMonoMixMode mix, std::vector<float const *> const& data, std::span<float> combined) {
	if (mix == AudioSpectrumMonoMixMode::PerBinMaxPower) {
		MergeSpectrumPowerBinsMax(data, combined.size(), combined.data());
	}
	else {
		MergeSpectrumPowerBinsAverage(data, combined.size(), combined.data());
	}
	if (!std::ranges::all_of(combined, [](float p) { return p >= 0 && std::isfinite(p); })) {
		throw agi::AudioDecodeError("Invalid combined spectrum power");
	}
}

void AccumulatePower(std::span<float> peak, float const *power) {
	for (size_t bin = 0; bin < peak.size(); ++bin)
		peak[bin] = std::max(peak[bin], power[bin]);
}

#ifdef WITH_PFFFT
// Each group borrows a disjoint slice of the tile and the immutable FFT setup.
// Only the analysis worker stages samples or publishes finished columns.
struct SpectrumGroup {
	PFFFT_Setup *setup;
	AudioSpectrumMonoMixMode mix;
	size_t bins, channels, windows;
	std::span<std::shared_ptr<float[]>> columns;
	float *samples, *output;
	uint64_t completed = 0;

	[[nodiscard]] std::span<float> Input(size_t column, size_t window, size_t channel) const {
		auto offset = ((column * windows + window) * channels + channel) * 2 * bins;
		return {samples + offset, 2 * bins};
	}

	void Compute() {
		auto *work = output + 2 * bins;
		auto *power = work + 2 * bins;
		std::span<float> merged{power + channels * bins, bins};
		std::vector<float const *> inputs;
		if (channels > 1) {
			inputs.resize(channels);
			for (size_t ch = 0; ch < channels; ++ch) inputs[ch] = power + ch * bins;
		}
		for (size_t x = 0; x < columns.size(); ++x) {
			for (size_t w = 0; w < windows; ++w) {
				for (size_t ch = 0; ch < channels; ++ch) {
					std::span<float> result{power + ch * bins, bins};
					AudioSpectrumAnalysisCache::ComputePffft(setup, Input(x, w, ch).data(), output, work, result);
					++completed;
					if (!AudioSpectrumAnalysisCache::ValidPower(result))
						throw agi::AudioDecodeError("Invalid spectrum power");
				}
				if (channels > 1) MergeChannels(mix, inputs, merged);
				AccumulatePower({columns[x].get(), bins}, channels > 1 ? merged.data() : power);
			}
		}
	}
};

// One outstanding group per helper. The start/done handoff protects both
// the borrowed group and the exception, including during cancellation.
class SpectrumHelper {
	std::binary_semaphore start{0}, done{0};
	SpectrumGroup *group = nullptr;
	std::exception_ptr error;
	std::jthread thread{[this] {
		for (;;) {
			start.acquire();
			if (!group) return;
			try {
				group->Compute();
			}
			catch (...) {
				error = std::current_exception();
			}
			done.release();
		}
	}};

	public:
	~SpectrumHelper() {
		group = nullptr;
		start.release();
	}
	void Start(SpectrumGroup& next) {
		group = &next;
		start.release();
	}
	std::exception_ptr Wait() {
		done.acquire();
		return std::exchange(error, nullptr);
	}
};
#endif

struct Layout {
	AudioAnalysisRequest view;
	int rate;
	int64_t samples;
	int channels;
	int end;
	bool cache_intermediates = true;
	[[nodiscard]] AudioColumnGrid Grid() const {
		return {.numerator = 2ULL * rate, .denominator = static_cast<uint32_t>(view.zoom_factor)};
	}
	[[nodiscard]] int64_t Boundary(int column) const {
		if (view.zoom_factor) {
			auto const boundary = Grid().Boundary(column);
			if (!boundary) throw std::overflow_error("Audio column overflow");
			return std::min(samples, *boundary);
		}
		auto const range = GetAudioColumnSamples(column, 0, view.pixel_ms * rate / 1000.0, samples);
		if (!range) throw std::overflow_error("Audio column overflow");
		return range->begin;
	}
	[[nodiscard]] SpectrumSegments Segments(int column) const {
		return {
			.first = Boundary(column),
			.last = Boundary(column + 1),
			.samples = samples,
			.window = int64_t{2} << view.size,
			.hop = int64_t{1} << view.distance,
		};
	}
	[[nodiscard]] Key SpectrumKey(int64_t center) const {
		return {.position = center, .size = view.size, .format = view.format, .channel = -1 - static_cast<int>(view.mix)};
	}
	[[nodiscard]] int64_t SingleCenter(int column, SpectrumSegments const& segments) const {
		// Keep the original floating-point hop at fine zoom when its window
		// already covers the column. Empty sub-sample columns share that hop.
		auto const start = static_cast<int64_t>(column * (view.pixel_ms * rate / 1000.0));
		auto const center = (start >> view.distance) << view.distance;
		if (segments.last - center <= segments.window / 2) return center;
		return segments.Center(0);
	}
	[[nodiscard]] Key For(int column) const {
		if (!view.spectrum)
			return {.position = column / width, .size = 0, .format = AudioSpectrumInputFormat::Int16Mono, .channel = -1, .pixel_ms = view.pixel_ms, .zoom = view.zoom_factor};
		auto const segments = Segments(column);
		if (segments.Count() <= 1) return SpectrumKey(SingleCenter(column, segments));
		// Only a reduced column depends on the display grid and alignment.
		auto key = SpectrumKey(column);
		key.pixel_ms = view.pixel_ms;
		key.zoom = view.zoom_factor;
		key.distance = view.distance;
		return key;
	}
	[[nodiscard]] int64_t LastCenter(int column) const {
		if (!view.spectrum) return For(column).position;
		auto const segments = Segments(column);
		return segments.Count() <= 1 ? SingleCenter(column, segments) : segments.Center(segments.Count() - 1);
	}
	[[nodiscard]] bool Needs(Key const& key) const {
		int lo = view.first;
		int hi = std::min(end, view.first + view.count);
		if (view.spectrum && key.pixel_ms > 0)
			return key.position >= lo && key.position < hi && For(static_cast<int>(key.position)) == key;
		while (lo < hi) {
			auto const mid = lo + (hi - lo) / 2;
			if (LastCenter(mid) < key.position)
				lo = mid + 1;
			else
				hi = mid;
		}
		if (lo >= end || lo >= view.first + view.count) return false;
		auto wanted = For(lo);
		if (view.spectrum && wanted.pixel_ms > 0) {
			// Locate an in-flight raw frame without enumerating a wide column.
			auto const segments = Segments(lo);
			int64_t first = 0, last = segments.Count() - 1;
			while (first < last) {
				auto const mid = first + (last - first) / 2;
				if (segments.Center(mid) < key.position) first = mid + 1;
				else last = mid;
			}
			wanted = SpectrumKey(segments.Center(first));
		}
		if (wanted.channel < -1 && key.channel >= 0) wanted.channel = key.channel;
		return wanted == key;
	}
	[[nodiscard]] int64_t Required(int first, int count) const {
		if (!view.spectrum)
			return Boundary(first - first % width + width);
		auto center = LastCenter(first + count - 1);
		// A zero-width column may fall back to an earlier hop.
		if (view.pixel_ms * rate < 1000)
			for (int x = first; x < first + count - 1; ++x) center = std::max(center, LastCenter(x));
		return center + std::min<int64_t>(samples - center, int64_t{1} << view.size);
	}
	[[nodiscard]] size_t WindowInputs() const {
		return cache_intermediates || view.mix == AudioSpectrumMonoMixMode::MonoAverage ? 0 : static_cast<size_t>(channels);
	}
	[[nodiscard]] size_t WindowBuffers() const {
		// Per-channel inputs plus a merge destination for temporal reduction.
		return WindowInputs() + (!cache_intermediates && view.SpectrumWindowsPerColumn(rate) > 1 ? 1U : 0U);
	}
	[[nodiscard]] size_t WindowScratchBytes() const {
		return (WindowBuffers() * (sizeof(float) << view.size)) + (WindowInputs() * sizeof(float const *));
	}
	[[nodiscard]] size_t PayloadBytes() const {
		return sizeof(Frame) + (view.spectrum ? (sizeof(float) << view.size) : sizeof(AudioWaveformSummaryBlock));
	}
};
}

double AudioAnalysisRequest::SpectrumWindowsPerColumn(int sample_rate) const {
	return std::ceil(pixel_ms * sample_rate / (1000.0 * (2U << size)));
}

struct AudioAnalysisSession::Impl {
	agi::AudioProvider& provider;
	uint64_t epoch;
	std::mutex mutex;
	uint64_t serial = 0;
	int64_t decoded;
	std::optional<Layout> current;
	int cursor = 0;
	std::vector<bool> cached;
	uint64_t batch = 1;
	int awaiting_presentation = -1;
	bool stream_bitmaps = false;
	int64_t waiting_for = 0;
	bool stopped = false;
	Ready ready;
	AudioAnalysisMetrics stats;
	struct Failure {
		std::exception_ptr error;
		bool delivered = false;
	};
	std::map<int, Failure> errors;
	std::chrono::steady_clock::time_point queued_at;
	std::shared_ptr<Storage> storage = std::make_shared<Storage>();
	std::list<Key> lru;
	std::list<Key> intermediates;
	std::map<Key, Entry> entries;
	size_t pending_entries = 0;
	size_t parallel_bytes = 0;
	uint64_t budget_revision = 0;
	// All transforms and scratch are worker-confined. The session is the only cache owner.
	int64_t read_end = 0;
	std::unique_ptr<AudioDisplaySource> source;
	std::vector<std::unique_ptr<AudioDisplaySource>> channels;
	std::vector<std::unique_ptr<AudioSpectrumAnalysisCache>> fft;
	AudioWaveformBlockReader waveform;
	std::optional<AudioAnalysisRequest> active;
#ifdef WITH_PFFFT
	std::array<std::unique_ptr<SpectrumHelper>, 2> helpers;
#endif
	std::unique_ptr<AudioLatestRangeScheduler> worker;

	Impl(agi::AudioProvider& provider, uint64_t epoch) : provider(provider), epoch(epoch), decoded(provider.GetDecodedSamples()) {}

	void ScheduleLocked() {
		queued_at = std::chrono::steady_clock::now();
		worker->Request(serial, serial);
	}

	void BudgetLocked() {
		size_t minimum = 0;
		double viewport = 0;
		if (current) {
			auto const& spec = current->view;
			auto const count = spec.mix == AudioSpectrumMonoMixMode::MonoAverage ? 1 : current->channels;
			// One complete bitmap plus one channel reduction must always be possible.
			auto const slot = current->PayloadBytes() + index_cost;
			minimum = (spec.spectrum ? width + count : 1) * slot;
			auto const columns = static_cast<size_t>(spec.count);
			auto const blocks = (spec.first % width + columns + width - 1) / width;
			viewport = static_cast<double>(slot) * (spec.spectrum ? columns * (count + (count > 1)) : blocks);
			if (spec.spectrum) {
				// Under pressure, deliver each bitmap before later windows evict
				// it. Include both the per-center frames and the reduced column.
				auto const windows = spec.SpectrumWindowsPerColumn(current->rate);
				if (windows > 1) {
					minimum += slot;
					viewport = viewport * windows + slot * columns;
				}
				if (!current->cache_intermediates) {
					// Keep the same minimum across jumps and overlapping views.
					// Scratch occupies part of the slots reserved for intermediates.
					minimum -= current->WindowScratchBytes();
					viewport = static_cast<double>(slot) * columns;
				}
			}
		}
		stats.effective_budget = std::max(stats.budget, minimum + stats.scratch_bytes);
		stream_bitmaps = viewport > stats.effective_budget - stats.scratch_bytes;
	}
	[[nodiscard]] size_t IndexBytesLocked() const { return (entries.size() + pending_entries) * index_cost; }
	[[nodiscard]] size_t UsedLocked() const { return storage->allocated.load() + IndexBytesLocked() + stats.scratch_bytes + parallel_bytes; }
	void TrimLocked(size_t reserve) {
		while (!entries.empty() && UsedLocked() + reserve > stats.effective_budget) {
			// A wide column may consume hundreds of windows. Evict those before
			// displacing completed columns, and keep the current bitmap intact.
			auto& queue = intermediates.empty() ? lru : intermediates;
			auto victim = queue.rbegin();
			while (victim != queue.rend() && entries.at(*victim).batch == batch) ++victim;
			if (victim == queue.rend()) break;
			auto it = entries.find(*victim);
			stats.resident_bytes -= it->second.frame->bytes;
			stats.unused_prefetch += it->second.prefetched;
			++stats.evictions;
			queue.erase(it->second.position);
			entries.erase(it);
		}
	}
	void TouchLocked(Entry& entry, bool output = true) {
		++stats.hits;
		stats.consumed_prefetch += std::exchange(entry.prefetched, false);
		// The same center may be a window at one zoom and a whole column at another.
		auto& from = entry.intermediate ? intermediates : lru;
		if (output) entry.intermediate = false;
		auto& to = entry.intermediate ? intermediates : lru;
		to.splice(to.begin(), from, entry.position);
	}
	[[nodiscard]] bool ObsoleteLocked(uint64_t id, Key const& key) const {
		return id != serial && (!current || !current->Needs(key));
	}
	void Configure(Layout const& plan) {
		auto const& v = plan.view;
		bool const mixed = v.mix == AudioSpectrumMonoMixMode::MonoAverage;
		if (!active || active->spectrum != v.spectrum || active->format != v.format || active->size != v.size || (active->mix == AudioSpectrumMonoMixMode::MonoAverage) != mixed) {
			active.reset();
			fft.clear();
			channels.clear();
			waveform = {};
			if (v.spectrum) {
				source = CreateBatchedAudioDisplaySource(provider, read_end, size_t{2} << v.size,
					v.format == AudioSpectrumInputFormat::Int16Mono);
			}
			else {
				source = CreateInt16MonoAudioDisplaySource(&provider);
			}
			if (v.spectrum) {
				for (int i = 0; i < (mixed ? 1 : plan.channels); ++i) {
					if (!mixed) channels.push_back(CreateSingleChannelAudioDisplaySource(source.get(), i));
					auto transform = std::make_unique<AudioSpectrumAnalysisCache>();
					transform->SetSource(mixed ? source.get() : channels.back().get());
					transform->SetResolution(v.size, 0);
					fft.push_back(std::move(transform));
				}
			}
			active = v;
		}
	}

	bool ComputeWindow(WindowScratch& scratch, AudioSpectrumMonoMixMode mix, size_t center,
		std::span<float> result, uint64_t id, bool prefetch) {
		for (size_t ch = 0; ch < fft.size(); ++ch) {
			auto channel = fft.size() == 1 ? result : std::span{scratch.power}.subspan(ch * result.size(), result.size());
			auto const loaded = fft[ch]->ComputeFrame(center, channel);
			std::scoped_lock guard(mutex);
			++stats.transforms;
			++stats.reads;
			stats.frames_read += loaded;
			if (prefetch) {
				++stats.prefetch_transforms;
			}
			if (serial != id) {
				++stats.cancellations;
				return false;
			}
		}
		if (fft.size() > 1) {
			MergeChannels(mix, scratch.inputs, result);
		}
		return true;
	}

	AudioSpectrumAnalysisCache::BlockHandle ReduceWindows(Layout const& plan, Key key, uint64_t id, bool prefetch, WindowScratch& scratch) {
		auto const segments = plan.Segments(static_cast<int>(key.position));
		auto const bins = size_t{1} << key.size;
		auto peak = std::make_shared<float[]>(bins);
		for (int64_t i = 0; i < segments.Count(); ++i) {
			auto const center = segments.Center(i);
			Handle input;
			float const *power = nullptr;
			if (plan.cache_intermediates) {
				input = Build(plan, plan.SpectrumKey(center), id, prefetch, scratch, false);
				if (!input) {
					return {};
				}
				power = input->power.get();
			}
			else {
				auto window = std::span{scratch.power}.last(bins);
				if (!ComputeWindow(scratch, plan.view.mix, static_cast<size_t>(center), window, id, prefetch)) {
					return {};
				}
				power = window.data();
			}
			AccumulatePower({peak.get(), bins}, power);
		}
		return peak;
	}

	Handle Build(Layout const& plan, Key key, uint64_t id, bool prefetch, WindowScratch& scratch, bool output = true) {
		std::unique_lock lock(mutex);
		if (id != serial) return {};
		bool const column = output && key.channel < 0;
		if (auto it = entries.find(key); it != entries.end()) {
			if (!prefetch) {
				TouchLocked(it->second, column);
				if (column) {
					it->second.batch = batch;
				}
			}
			return it->second.frame;
		}
		std::vector<Handle> inputs;
		bool const reduced = plan.view.spectrum && key.pixel_ms > 0;
		if (plan.cache_intermediates && !reduced && key.channel < -1) {
			lock.unlock();
			inputs.reserve(plan.channels);
			for (int ch = 0; ch < plan.channels; ++ch) {
				auto input = key;
				input.channel = ch;
				auto frame = Build(plan, input, id, prefetch, scratch);
				if (!frame) return {};
				inputs.push_back(std::move(frame));
			}
			lock.lock();
		}
		auto const bytes = plan.PayloadBytes();
		while (id == serial) {
			auto const ticket = storage->change.load();
			if (prefetch && UsedLocked() + bytes + index_cost > stats.effective_budget) return {};
			TrimLocked(bytes + index_cost);
			if (UsedLocked() + bytes + index_cost <= stats.effective_budget) break;
			// Only borrowed arrays remain. Wait without blocking the UI or a source change.
			lock.unlock();
			storage->change.wait(ticket);
			lock.lock();
		}
		if (id != serial) return {};
		auto frame = std::make_shared<Frame>(storage, bytes);
		// A temporal reduction keeps its output reservation while fetching each
		// center. Release both charges on cancellation and read errors too.
		++pending_entries;
		stats.inflight_bytes += bytes;
		auto release = agi::make_scope_exit([&] {
			if (!lock.owns_lock()) lock.lock();
			--pending_entries;
			stats.inflight_bytes -= bytes;
		});
		stats.peak_bytes = std::max(stats.peak_bytes, UsedLocked());
		lock.unlock();
		uint64_t reads = 0, samples = 0;
		if (!plan.view.spectrum) {
			AudioWaveformBlockReader::Progress progress;
			auto const grid = plan.Grid();
			auto const first = static_cast<int>(key.position) * width;
			AudioWaveformBlockReader::Request const request{
				.first_column = static_cast<uint64_t>(first),
				.columns = width,
				.samples_per_pixel = plan.view.pixel_ms * plan.rate / 1000.0,
				.mix_policy = AudioMixPolicy::MonoMaxAbs,
				.max_frames_per_read = waveform_read_frames,
				.grid = plan.view.zoom_factor ? &grid : nullptr,
			};
			auto const cancelled = [this, id, &key] {
				std::scoped_lock guard(mutex);
				return ObsoleteLocked(id, key);
			};
			frame->waveform = waveform.Read(*source, request, cancelled, &progress);
			reads = progress.reads;
			samples = progress.frames;
		}
		else if (reduced) {
			frame->power = ReduceWindows(plan, key, id, prefetch, scratch);
			if (!frame->power) {
				return {};
			}
		}
		else {
			auto const bins = size_t{1} << key.size;
			auto combined = std::make_shared_for_overwrite<float[]>(bins);
			std::span<float> result{combined.get(), bins};
			if (!inputs.empty()) {
				std::vector<float const *> data;
				data.reserve(inputs.size());
				for (auto const& input : inputs) {
					data.push_back(input->power.get());
				}
				MergeChannels(plan.view.mix, data, result);
			}
			else if (key.channel < -1) {
				if (!ComputeWindow(scratch, plan.view.mix, static_cast<size_t>(key.position), result, id, prefetch)) {
					return {};
				}
			}
			else {
				samples = fft.at(std::max(0, key.channel))->ComputeFrame(static_cast<size_t>(key.position), result);
				reads = 1;
			}
			frame->power = std::move(combined);
		}
		lock.lock();
		stats.reads += reads;
		stats.frames_read += samples;
		if (plan.view.spectrum && reads != 0) {
			++stats.transforms;
			stats.prefetch_transforms += prefetch;
		}
		// A viewport can change during a read. Transfer only an exact key still
		// required by the new viewport. Its own pass will deliver the notification.
		if (ObsoleteLocked(id, key) || (id != serial && !frame->waveform && !frame->power)) {
			++stats.cancellations;
			return {};
		}
		if (!frame->waveform && !frame->power) throw agi::AudioDecodeError("Audio analysis returned no data");
		bool const intermediate = !column;
		auto& queue = intermediate ? intermediates : lru;
		queue.push_front(key);
		auto rollback = agi::make_scope_exit([&queue] { queue.pop_front(); });
		if (!entries.emplace(key, Entry{.frame = frame, .position = queue.begin(), .prefetched = prefetch, .intermediate = intermediate, .batch = column && !prefetch && id == serial ? batch : 0}).second)
			throw std::logic_error("Duplicate analysis frame");
		rollback.release();
		stats.resident_bytes += bytes;
		stats.prefetched += prefetch;
		return frame;
	}

#ifdef WITH_PFFFT
	struct Staging {
		uint64_t serial, revision;
		uint64_t loaded = 0, reads = 0;
	};

	bool StageGroup(Layout const& plan, int first, SpectrumGroup& group, Staging& progress) {
		auto cancelled = [&] {
			std::scoped_lock guard(mutex);
			return serial != progress.serial || budget_revision != progress.revision;
		};
		for (size_t x = 0; x < group.columns.size(); ++x) {
			if (cancelled()) return false;
			group.columns[x] = std::make_shared<float[]>(group.bins);
			auto const segments = plan.Segments(first + static_cast<int>(x));
			for (size_t w = 0; w < group.windows; ++w) {
				auto const center = segments.Center(w);
				for (size_t ch = 0; ch < group.channels; ++ch) {
					progress.loaded += fft[ch]->StageFrame(center, group.Input(x, w, ch));
					++progress.reads;
				}
			}
		}
		return !cancelled();
	}

	bool ParallelTile(Layout const& plan, uint64_t id, int first) {
		auto const& view = plan.view;
		auto const threads = view.spectrum_threads;
		auto const channels = fft.size();
		if (plan.cache_intermediates || view.count < 512 || channels == 0 || channels > 8) return false;
		auto const count = view.SpectrumWindowsPerColumn(plan.rate);
		if (count < 2 || count > 16) return false;
		for (auto const& transform : fft)
			if (transform->PffftSetup() == nullptr) return false;

		// Submit limits bins to 2048 and threads to three. With the bounds
		// above even the largest staging product fits a 32-bit size_t.
		auto const bins = size_t{1} << view.size;
		auto const windows = static_cast<size_t>(count);
		auto const samples = 2 * bins * channels * windows;
		auto const workspace = (5 + channels) * bins;
		auto const floats = width * samples + threads * workspace;
		std::array<SpectrumGroup, 3> groups{};
		std::array<std::shared_ptr<float[]>, width> power;
		std::array<std::shared_ptr<Frame>, width> frames;
		std::array<Key, width> keys;
		auto const extra = floats * sizeof(float) + threads * channels * sizeof(float const *) + sizeof(groups) + sizeof(power) + sizeof(frames) + sizeof(keys);
		if (extra > (2u << 20)) return false;
		for (int x = 0; x < width; ++x) {
			if (plan.Segments(first + x).Count() != count) return false;
			keys[x] = plan.For(first + x);
		}

		std::unique_lock lock(mutex);
		if (serial != id) return true;
		auto const bytes = plan.PayloadBytes();
		auto const slot = bytes + index_cost;
		auto const budget = stats.budget;
		auto const revision = budget_revision;
		if (decoded < plan.samples || stream_bitmaps || extra > budget / 8 || stats.scratch_bytes > budget - extra || static_cast<size_t>(view.count) > (budget - extra - stats.scratch_bytes) / slot) return false;
		for (auto const& key : keys)
			if (entries.contains(key)) return false;
		auto const reserve = width * slot + extra;
		TrimLocked(reserve);
		if (UsedLocked() > budget - reserve) return false;

		// Reserve the whole tile before exposing any work. Serial fallback
		// must never wait for space held by this same worker.
		parallel_bytes = extra;
		pending_entries += width;
		stats.inflight_bytes += width * bytes;
		auto release = agi::make_scope_exit([&] {
			if (!lock.owns_lock()) lock.lock();
			frames = {};
			power = {};
			pending_entries -= width;
			stats.inflight_bytes -= width * bytes;
			parallel_bytes = 0;
		});
		for (auto& frame : frames) frame = std::make_shared<Frame>(storage, bytes);
		stats.peak_bytes = std::max(stats.peak_bytes, UsedLocked());
		lock.unlock();

		std::unique_ptr<float, decltype(&pffft_aligned_free)> buffer(
			static_cast<float *>(pffft_aligned_malloc(floats * sizeof(float))), pffft_aligned_free);
		if (!buffer) throw std::bad_alloc();
		for (int i = 0; i < threads - 1; ++i)
			if (!helpers[i]) helpers[i] = std::make_unique<SpectrumHelper>();

		int dispatched = 0;
		Staging progress{.serial = id, .revision = revision};
		std::exception_ptr failure;
		try {
			int begin = 0;
			for (int i = 0; i < threads; ++i) {
				int const end = (width * (i + 1) + threads - 1) / threads;
				auto& group = groups[i];
				group = {
					.setup = fft.front()->PffftSetup(),
					.mix = view.mix,
					.bins = bins,
					.channels = channels,
					.windows = windows,
					.columns = std::span{power}.subspan(begin, end - begin),
					.samples = buffer.get() + (begin * samples),
					.output = buffer.get() + (width * samples) + (i * workspace),
				};
				if (!StageGroup(plan, first + begin, group, progress)) break;
				if (i == threads - 1) {
					group.Compute();
				}
				else {
					helpers[i]->Start(group);
					++dispatched;
				}
				begin = end;
			}
		}
		catch (...) {
			failure = std::current_exception();
		}
		for (int i = 0; i < dispatched; ++i) {
			auto error = helpers[i]->Wait();
			if (!failure) failure = error;
		}
		lock.lock();
		stats.reads += progress.reads;
		stats.frames_read += progress.loaded;
		stats.helper_groups += dispatched;
		for (auto const& group : groups) {
			stats.transforms += group.completed;
			stats.parallel_transforms += group.completed;
		}
		if (failure) {
			// A helper can detect invalid power after later windows have been
			// staged. Drop their rolling state before the next read.
			active.reset();
			std::rethrow_exception(failure);
		}
		if (serial != id) {
			++stats.cancellations;
			return true;
		}
		if (revision != budget_revision || UsedLocked() > stats.effective_budget) return false;
		for (int x = 0; x < width; ++x) {
			frames[x]->power = std::move(power[x]);
			lru.push_front(keys[x]);
			auto rollback = agi::make_scope_exit([&] { lru.pop_front(); });
			if (!entries.emplace(keys[x], Entry{.frame = frames[x], .position = lru.begin(), .prefetched = false, .intermediate = false, .batch = batch}).second)
				throw std::logic_error("Duplicate analysis column");
			rollback.release();
			stats.resident_bytes += bytes;
		}
		return true;
	}
#endif

	void Run(uint64_t id) {
		std::unique_lock lock(mutex);
#ifdef WITH_PFFFT
		if (id != serial) return;
		int const threads = current ? current->view.spectrum_threads : 1;
		for (int i = threads - 1; i < 2; ++i) {
			if (!helpers[i]) continue;
			lock.unlock();
			helpers[i].reset();
			lock.lock();
		}
#endif
		if (!current || serial != id || awaiting_presentation >= 0) return;
		stats.queued_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - queued_at).count();
		++stats.dispatches;
		auto const plan = *current;
		auto const& v = plan.view;
		auto const end = std::min(v.first + v.count, plan.end);
		WindowScratch scratch;
		auto const buffers = plan.WindowBuffers();
		int neighbor = 0;
		while (serial == id) {
			while (cursor < end && !cached.empty() && cached[cursor / width - v.first / width])
				cursor = std::min(end, cursor + width - cursor % width);
			int first = cursor;
			bool const prefetch = cursor >= end;
			int limit = end;
			if (prefetch) {
				if (!v.prefetch || !errors.empty() || v.first >= end || neighbor == 2) return;
				// Visit at most one adjacent bitmap on either side, leading edge first.
				bool const left = neighbor == 0 ? v.direction < 0 : v.direction >= 0;
				++neighbor;
				first = left ? std::max(0, v.first - width) : end;
				limit = left ? v.first : plan.end;
				if (first >= limit) continue;
				++stats.prefetch_requests;
			}
			int const count = std::min(width - first % width, limit - first);
			auto const required = plan.Required(first, count);
			if (decoded < required) {
				waiting_for = required;
				++stats.waiting;
				if (prefetch) continue;
				return;
			}
			if (!prefetch) waiting_for = 0;
			lock.unlock();
			std::exception_ptr failure;
			try {
				Configure(plan);
				if (buffers != 0 && scratch.power.empty()) {
					auto const bins = size_t{1} << v.size;
					scratch.inputs.resize(plan.WindowInputs());
					scratch.power.resize(bins * buffers);
					for (size_t ch = 0; ch < scratch.inputs.size(); ++ch) {
						scratch.inputs[ch] = scratch.power.data() + (ch * bins);
					}
				}
				read_end = required;
				bool handled = false;
#ifdef WITH_PFFFT
				if (threads > 1 && !prefetch && count == width) handled = ParallelTile(plan, id, first);
#endif
				for (int col = first; !handled && col < first + count; ++col) {
					if (!Build(plan, plan.For(col), id, prefetch, scratch)) {
						return;
					}
					if (!v.spectrum) break;
				}
			}
			catch (...) {
				failure = std::current_exception();
			}
			lock.lock();
			if (id != serial) return;
			if (failure) {
				++stats.failures;
				if (!prefetch) errors[first / width] = {.error = failure};
			}
			if (prefetch) {
				if (cursor < end) return;
				continue;
			}
			if (cursor != first) {
				// A paint queued an earlier missing bitmap during this read. Its
				// pass must be able to evict our columns on a one-bitmap budget.
				++batch;
				return;
			}
			cursor = first + count;
			bool const yield = stream_bitmaps && ready && !failure && cursor < end;
			if (yield)
				awaiting_presentation = first;
			else
				++batch;
			auto notify = ready;
			lock.unlock();
			if (notify) notify(id, first, count);
			if (yield) return;
			lock.lock();
		}
	}
};

AudioAnalysisSession::AudioAnalysisSession(agi::AudioProvider& provider, uint64_t epoch) : impl(std::make_unique<Impl>(provider, epoch)) {}
AudioAnalysisSession::~AudioAnalysisSession() { Stop(); }
uint64_t AudioAnalysisSession::Epoch() const { return impl->epoch; }

uint64_t AudioAnalysisSession::Submit(AudioAnalysisRequest view, Ready ready, std::vector<bool> cached) {
	auto& s = *impl;
	std::scoped_lock lock(s.mutex);
	if (s.stopped) throw std::logic_error("Audio source already stopped");
	int const rate = s.provider.GetSampleRate();
	auto const samples = s.provider.GetNumSamples();
	if (rate <= 0 || samples < 0 || view.first < 0 || view.count <= 0 || view.first > std::numeric_limits<int>::max() - width - view.count || !(view.pixel_ms > 0) || !std::isfinite(view.pixel_ms) || view.zoom_factor < 0 || view.size < 4 || view.size > 11 || view.distance > view.size)
		throw std::invalid_argument("Invalid audio analysis geometry");
	if (!cached.empty() && cached.size() != static_cast<size_t>((view.first % width + view.count + width - 1) / width))
		throw std::invalid_argument("Invalid audio bitmap coverage");
	if (view.zoom_factor && view.pixel_ms != 2000.0 / view.zoom_factor)
		throw std::invalid_argument("Inconsistent audio column width and zoom factor");
	if (!view.spectrum || view.spectrum_threads < 1 || view.spectrum_threads > 3) view.spectrum_threads = 1;
	if (!view.spectrum) view.format = AudioSpectrumInputFormat::Int16Mono;
	auto const input = ResolveSpectrumInput(s.provider.GetChannels(), view.format, view.mix);
	if (input.channels <= 0) throw std::invalid_argument("Invalid audio channel count");
	view.mix = input.mix_mode;
	if (s.current && s.current->view == view && s.cached == cached && s.errors.empty()) {
		s.ready = std::move(ready);
		++s.stats.coalesced;
		return s.serial;
	}
	auto const end = static_cast<int>(std::min<size_t>(std::numeric_limits<int>::max() - width,
													   GetAudioDisplayBlockCount(samples, rate, view.pixel_ms, 1)));
	if (!end && samples) throw std::invalid_argument("Unrepresentable audio column width");
	Layout plan{.view = view, .rate = rate, .samples = samples, .channels = input.channels, .end = end};
	// A long drag can replace the entire view on every input. Keep the
	// final columns, but don't fill the LRU with one-use channel/window
	// frames. Overlapping scrolls and zoom changes still reuse centers.
	if (view.spectrum && s.current && s.current->view.spectrum && s.current->view.pixel_ms == view.pixel_ms) {
		auto const& previous = s.current->view;
		plan.cache_intermediates = view.first < previous.first + previous.count && previous.first < view.first + view.count;
	}
	// Validate the final boundary before the worker can observe this view.
	if (end > 0) static_cast<void>(plan.Boundary(end));
	s.ready = std::move(ready);
	s.stats.prefetch_enabled = view.prefetch;
	s.current = plan;
	++s.batch;
	s.awaiting_presentation = -1;
	// Keep the entire viewport addressable. If a cached bitmap is evicted or
	// restyled before paint, TryAcquire rewinds this cursor on demand.
	s.cursor = view.first;
	s.cached = std::move(cached);
	s.waiting_for = 0;
	s.errors.clear();
	++s.serial;
	// Reserve the upper bound of the active read, transform and conversion buffers.
	auto const channels = static_cast<size_t>(input.channels);
	s.stats.scratch_bytes = view.spectrum ? (size_t{2} << view.size) * (sizeof(float) * (6 * channels + 1) + channels * sizeof(double)) : waveform_read_frames * sizeof(int16_t);
	s.stats.scratch_bytes += plan.WindowScratchBytes();
	s.BudgetLocked();
	s.TrimLocked(0);
	s.storage->Wake();
	if (!s.worker) {
		s.worker = std::make_unique<AudioLatestRangeScheduler>([&s](size_t id, size_t, uint64_t) { s.Run(id); });
	}
	s.ScheduleLocked();
	return s.serial;
}

void AudioAnalysisSession::UpdateDecoded(uint64_t epoch, int64_t frames) {
	auto& s = *impl;
	std::scoped_lock lock(s.mutex);
	if (epoch != s.epoch || s.stopped || frames == s.decoded) return;
	if (frames < s.decoded || frames > s.provider.GetNumSamples()) throw std::logic_error("Invalid decoded audio prefix");
	s.decoded = frames;
	if (s.current && s.waiting_for && frames >= s.waiting_for) {
		s.waiting_for = 0;
		s.ScheduleLocked();
	}
}

void AudioAnalysisSession::SetBudget(size_t bytes) {
	std::scoped_lock lock(impl->mutex);
	if (impl->stats.budget != bytes) ++impl->budget_revision;
	impl->stats.budget = bytes;
	impl->BudgetLocked();
	impl->TrimLocked(0);
	impl->storage->Wake();
}

std::optional<int> AudioAnalysisSession::PendingPresentation(uint64_t serial, int first, int count) const {
	std::scoped_lock lock(impl->mutex);
	auto const pending = impl->awaiting_presentation;
	if (serial != impl->serial || first < 0 || pending < first || pending - first >= count) return std::nullopt;
	return pending;
}

void AudioAnalysisSession::Presented(uint64_t serial, int first) {
	auto& s = *impl;
	std::scoped_lock lock(s.mutex);
	if (serial != s.serial || first != s.awaiting_presentation || first < 0) return;
	++s.batch;
	s.awaiting_presentation = -1;
	s.ScheduleLocked();
}

void AudioAnalysisSession::Detach() {
	std::scoped_lock lock(impl->mutex);
	++impl->serial;
	++impl->batch;
	impl->awaiting_presentation = -1;
	impl->current.reset();
#ifdef WITH_PFFFT
	if (impl->worker) impl->ScheduleLocked();
#endif
	impl->ready = {};
	impl->errors.clear();
	impl->storage->Wake();
}

void AudioAnalysisSession::Stop() {
	Detach();
	std::unique_ptr<AudioLatestRangeScheduler> retired;
	{
		std::scoped_lock lock(impl->mutex);
		impl->stopped = true;
		retired = std::move(impl->worker);
	}
	// A provider may be inside its final bounded read. Join without holding the index lock.
	if (retired) {
		retired.reset();
#ifdef WITH_PFFFT
		impl->helpers = {};
#endif
	}
}

AudioAnalysisMetrics AudioAnalysisSession::Snapshot() const {
	std::scoped_lock lock(impl->mutex);
	auto metrics = impl->stats;
	metrics.scratch_bytes += impl->parallel_bytes;
	metrics.entries = impl->entries.size();
	metrics.index_bytes = impl->IndexBytesLocked();
	auto const owned = metrics.resident_bytes + metrics.inflight_bytes;
	auto const live = impl->storage->allocated.load();
	metrics.borrowed_bytes = live > owned ? live - owned : 0;
	return metrics;
}

AudioAnalysisBlock AudioAnalysisSession::TryAcquire(int first, int count, bool consume) {
	auto& s = *impl;
	std::scoped_lock lock(s.mutex);
	AudioAnalysisBlock result;
	if (!s.current || first < 0 || count <= 0 || count > width || first >= s.current->end) return result;
	auto const& plan = *s.current;
	count = std::min(count, plan.end - first);
	if (!plan.view.spectrum && count > width - first % width) return result;
	if (s.decoded < plan.Required(first, count)) {
		result.status = AudioAnalysisStatus::WaitingForDecode;
		return result;
	}
	// Do not promote a partial hit or consume speculative entries until the
	// whole requested bitmap is ready. Entries stay stable under the index lock.
	std::array<Entry *, width> found;
	int const keys = plan.view.spectrum ? count : 1;
	for (int x = 0; x < keys; ++x) {
		auto it = s.errors.find((first + x) / width);
		if (it != s.errors.end()) {
			// Deliver the error once. Only a later real paint can ask for a
			// retry, so an idle window cannot loop on a persistent read error.
			if (!consume || !std::exchange(it->second.delivered, true)) {
				result.status = AudioAnalysisStatus::Failed;
				result.error = it->second.error;
				return result;
			}
			s.errors.erase(it);
		}
		auto entry = s.entries.find(plan.For(first + x));
		if (entry == s.entries.end()) {
			result.status = AudioAnalysisStatus::Pending;
			if (consume && first >= plan.view.first && first < plan.view.first + plan.view.count) {
				if (!s.cached.empty()) s.cached[first / width - plan.view.first / width] = false;
				if (first >= s.cursor) return result;
				// An earlier completion may already have been evicted. Remember
				// the gap even when Presented() owns the next worker wakeup.
				s.cursor = first;
				if (s.awaiting_presentation < 0) s.ScheduleLocked();
			}
			return result;
		}
		found[x] = &entry->second;
	}
	for (int x = 0; x < keys; ++x) {
		if (consume && (x == 0 || found[x] != found[x - 1])) s.TouchLocked(*found[x]);
		auto const& frame = found[x]->frame;
		if (plan.view.spectrum)
			result.power[x] = std::shared_ptr<float const[]>(frame, frame->power.get());
		else
			result.waveform = std::shared_ptr<AudioWaveformSummaryBlock const>(frame, frame->waveform.get());
	}
	result.status = AudioAnalysisStatus::Ready;
	return result;
}
