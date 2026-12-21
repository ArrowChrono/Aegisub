// Copyright (c) 2026

#include <main.h>

#include "../support/spectrum_test_signal.h"

#include "../../src/audio_analysis_session.h"
#include "../../src/audio_display_analysis.h"
#include "../../src/audio_display_invalidation_planner.h"
#include "../../src/audio_latest_range_scheduler.h"
#include "../../src/audio_marker_drag_dead_zone.h"
#include "../../src/audio_marker_pixel_aggregation.h"
#include "../../src/audio_display_source.h"
#include "../../src/audio_mix_policy.h"
#include "../../src/audio_scroll_position.h"
#include "../../src/audio_spectrum_analysis_cache.h"
#include "../../src/audio_waveform_column_ref.h"
#include "../../src/audio_waveform_summary_cache.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <future>
#include <limits>
#include <mutex>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

#include <wx/pen.h>

namespace {
class SyntheticAudioMarker final : public AudioMarker {
	int position;
	Kind kind;
	FeetStyle feet;

public:
	SyntheticAudioMarker(int position, Kind kind, FeetStyle feet = Feet_None)
	: position(position), kind(kind), feet(feet) { }
	int GetPosition() const override { return position; }
	wxPen GetStyle() const override { return wxPen(); }
	FeetStyle GetFeet() const override { return feet; }
	Kind GetKind() const override { return kind; }
};

TEST(lagi_audio_display, dense_markers_collapse_to_device_pixels_with_semantic_priority) {
	std::vector<SyntheticAudioMarker> storage;
	storage.reserve(44289 * 2 + 10);
	AudioMarkerVector markers;
	markers.reserve(storage.capacity());
	for (int line = 0; line < 44289; ++line) {
		storage.emplace_back(line % 1000, AudioMarker::Kind::Inactive);
		markers.push_back(&storage.back());
		storage.emplace_back(line % 1000, AudioMarker::Kind::Inactive);
		markers.push_back(&storage.back());
	}
	auto const collapsed = AggregateAudioMarkersByPixel(
		markers, 0, 999, [](AudioMarker const& marker) { return marker.GetPosition(); });
	EXPECT_EQ(88578u, markers.size());
	EXPECT_EQ(1000u, collapsed.size());

	storage.emplace_back(500, AudioMarker::Kind::Active, AudioMarker::Feet_Left);
	markers.push_back(&storage.back());
	storage.emplace_back(500, AudioMarker::Kind::Inactive, AudioMarker::Feet_Right);
	markers.push_back(&storage.back());
	storage.emplace_back(500, AudioMarker::Kind::Active, AudioMarker::Feet_Right);
	markers.push_back(&storage.back());
	auto const prioritized = AggregateAudioMarkersByPixel(
		markers, 0, 999, [](AudioMarker const& marker) { return marker.GetPosition(); });
	ASSERT_EQ(1000u, prioritized.size());
	auto const it = std::find_if(prioritized.begin(), prioritized.end(), [](auto const& marker) {
		return marker.x == 500;
	});
	ASSERT_NE(prioritized.end(), it);
	EXPECT_EQ(AudioMarker::Kind::Active, it->marker->GetKind());
	EXPECT_EQ(AudioMarker::Feet_Both, it->feet);
	ASSERT_NE(nullptr, it->left_foot_marker);
	ASSERT_NE(nullptr, it->right_foot_marker);
	EXPECT_EQ(AudioMarker::Kind::Active, it->left_foot_marker->GetKind());
	EXPECT_EQ(AudioMarker::Kind::Active, it->right_foot_marker->GetKind());

	storage.emplace_back(501, AudioMarker::Kind::Selected);
	markers.push_back(&storage.back());
	storage.emplace_back(501, AudioMarker::Kind::Inactive);
	markers.push_back(&storage.back());
	storage.emplace_back(502, AudioMarker::Kind::Keyframe);
	markers.push_back(&storage.back());
	storage.emplace_back(502, AudioMarker::Kind::Active);
	markers.push_back(&storage.back());
	storage.emplace_back(503, AudioMarker::Kind::VideoPosition);
	markers.push_back(&storage.back());
	storage.emplace_back(503, AudioMarker::Kind::Keyframe);
	markers.push_back(&storage.back());
	auto const all_priorities = AggregateAudioMarkersByPixel(
		markers, 0, 999, [](AudioMarker const& marker) { return marker.GetPosition(); });
	auto kind_at = [&](int x) {
		auto const marker = std::find_if(all_priorities.begin(), all_priorities.end(), [=](auto const& item) {
			return item.x == x;
		});
		return marker == all_priorities.end() ? AudioMarker::Kind::Generic : marker->marker->GetKind();
	};
	EXPECT_EQ(AudioMarker::Kind::Selected, kind_at(501));
	EXPECT_EQ(AudioMarker::Kind::Keyframe, kind_at(502));
	EXPECT_EQ(AudioMarker::Kind::VideoPosition, kind_at(503));
}

TEST(lagi_audio_display, shared_boundaries_keep_foot_styles_from_lower_priority_markers) {
	std::vector<SyntheticAudioMarker> storage;
	storage.reserve(4);
	AudioMarkerVector markers;

	storage.emplace_back(100, AudioMarker::Kind::Inactive, AudioMarker::Feet_Left);
	markers.push_back(&storage.back());
	storage.emplace_back(100, AudioMarker::Kind::Active, AudioMarker::Feet_Right);
	markers.push_back(&storage.back());
	storage.emplace_back(200, AudioMarker::Kind::Active, AudioMarker::Feet_Right);
	markers.push_back(&storage.back());
	storage.emplace_back(200, AudioMarker::Kind::Inactive, AudioMarker::Feet_Left);
	markers.push_back(&storage.back());

	auto const collapsed = AggregateAudioMarkersByPixel(
		markers, 0, 300, [](AudioMarker const& marker) { return marker.GetPosition(); });
	ASSERT_EQ(2u, collapsed.size());
	EXPECT_EQ(markers[1], collapsed[0].marker);
	EXPECT_EQ(markers[0], collapsed[0].left_foot_marker);
	EXPECT_EQ(markers[1], collapsed[0].right_foot_marker);
	EXPECT_EQ(AudioMarker::Feet_Both, collapsed[0].feet);
	EXPECT_EQ(markers[2], collapsed[1].marker);
	EXPECT_EQ(markers[3], collapsed[1].left_foot_marker);
	EXPECT_EQ(markers[2], collapsed[1].right_foot_marker);
	EXPECT_EQ(AudioMarker::Feet_Both, collapsed[1].feet);
}

class ScopedTestDeadline {
	std::jthread watchdog;

public:
	explicit ScopedTestDeadline(char const* test_name)
	: watchdog([test_name](std::stop_token stop_token) {
		std::mutex mutex;
		std::condition_variable_any condition;
		std::unique_lock<std::mutex> lock(mutex);
		condition.wait_for(
			lock,
			stop_token,
			std::chrono::seconds(10),
			[] { return false; });
		if (stop_token.stop_requested())
			return;

		std::fprintf(stderr, "Timed out waiting for %s\n", test_name);
		std::fflush(stderr);
		std::abort();
	}) {
	}
};

struct Int16StereoProvider final : agi::AudioProvider {
	Int16StereoProvider() {
		channels = 2;
		num_samples = 4;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		static const int16_t samples[] = {
			32767, -32768,
			16384, -16384,
			8192, -8192,
			4096, -4096,
		};
		auto out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i) {
			out[i * 2 + 0] = samples[(start + i) * 2 + 0];
			out[i * 2 + 1] = samples[(start + i) * 2 + 1];
		}
	}
};

struct Int16MonoProvider final : agi::AudioProvider {
	Int16MonoProvider() {
		channels = 1;
		num_samples = 4;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		static const int16_t samples[] = {
			32767,
			-32768,
			0,
			16384,
		};
		auto out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i)
			out[i] = samples[start + i];
	}
};

struct FloatStereoProvider final : agi::AudioProvider {
	FloatStereoProvider() {
		channels = 2;
		num_samples = 2;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(float);
		float_samples = true;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		static const float samples[] = {
			0.25f, -0.5f,
			0.75f, -1.0f,
		};
		auto out = static_cast<float *>(buf);
		for (int64_t i = 0; i < count; ++i) {
			out[i * 2 + 0] = samples[(start + i) * 2 + 0];
			out[i * 2 + 1] = samples[(start + i) * 2 + 1];
		}
	}
};

struct CountingStereoProvider final : agi::AudioProvider {
	mutable int fill_calls = 0;
	mutable int64_t frames_read = 0;

	CountingStereoProvider() {
		channels = 2;
		num_samples = 1 << 21;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		++fill_calls;
		frames_read += count;
		auto out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i) {
			out[i * 2 + 0] = static_cast<int16_t>(((start + i) * 17) % 32767);
			out[i * 2 + 1] = static_cast<int16_t>(-(((start + i) * 29) % 32768));
		}
	}
};

struct PatternMonoProvider final : agi::AudioProvider {
	explicit PatternMonoProvider(int64_t sample_count = 1 << 20, int rate = 1000) {
		channels = 1;
		num_samples = sample_count;
		decoded_samples = num_samples;
		sample_rate = rate;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	static int16_t SampleAt(int64_t index) {
		return static_cast<int16_t>(((index * 7919 + 1237) % 60001) - 30000);
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		auto out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i)
			out[i] = SampleAt(start + i);
	}
};

struct ProgressiveMonoProvider final : agi::AudioProvider {
	mutable std::atomic<int> unread_requests{0};

	explicit ProgressiveMonoProvider(int64_t sample_count) {
		channels = 1;
		num_samples = sample_count;
		decoded_samples = 0;
		sample_rate = 1000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void Publish(int64_t count) { decoded_samples = count; }

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		const int64_t available = decoded_samples.load();
		if (start > available || count > available - start) {
			++unread_requests;
			throw agi::AudioDecodeError("audio samples are not ready");
		}
		auto *out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i)
			out[i] = PatternMonoProvider::SampleAt(start + i);
	}
};

struct RecoverableReadProvider final : agi::AudioProvider {
	mutable std::atomic<int> fill_calls{0};
	mutable std::atomic<int> failures_remaining{0};
	mutable std::atomic<int64_t> last_read_count{0};
	bool silent = false;

	void SetLengthForZoomTest(int64_t length) { num_samples = length; decoded_samples = length; }

	explicit RecoverableReadProvider(int failures = 0, bool silent = false)
		: failures_remaining(failures), silent(silent) {
		channels = 1;
		num_samples = 1 << 20;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		++fill_calls;
		last_read_count = count;
		auto *samples = static_cast<int16_t *>(buf);
		if (failures_remaining > 0) {
			--failures_remaining;
			std::fill_n(samples, static_cast<size_t>(count / 2), int16_t{12345});
			throw agi::AudioDecodeError("injected partial audio read");
		}
		for (int64_t i = 0; i < count; ++i)
			samples[i] = silent ? 0 : PatternMonoProvider::SampleAt(start + i);
	}
};
struct ExtremeMetadataMonoProvider final : agi::AudioProvider {
	ExtremeMetadataMonoProvider() {
		channels = 1;
		num_samples = std::numeric_limits<int64_t>::max();
		decoded_samples = num_samples;
		sample_rate = 1;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *, int64_t, int64_t) const override {
	}
};

struct ChunkTrackingMonoProvider final : agi::AudioProvider {
	mutable std::atomic<int> fill_calls { 0 };
	mutable std::atomic<int64_t> max_frames_requested { 0 };

	explicit ChunkTrackingMonoProvider(bool floating = false) {
		channels = 1;
		sample_rate = 96000;
		num_samples = int64_t { 32 } * 2 * sample_rate;
		decoded_samples = num_samples;
		bytes_per_sample = floating ? sizeof(float) : sizeof(int16_t);
		float_samples = floating;
	}

	void FillBuffer(void *buf, int64_t, int64_t count) const override {
		++fill_calls;
		auto observed = max_frames_requested.load();
		while (observed < count
			&& !max_frames_requested.compare_exchange_weak(observed, count)) {
		}
		if (float_samples) {
			std::fill_n(static_cast<float *>(buf), static_cast<size_t>(count), 1234.F / 32768.F);
		}
		else {
			std::fill_n(static_cast<int16_t *>(buf), static_cast<size_t>(count), int16_t { 1234 });
		}
	}
};

struct BlockingSpectrumProvider final : agi::AudioProvider {
	mutable std::mutex mutex;
	mutable std::condition_variable condition;
	mutable bool entered = false;
	mutable bool released = false;
	std::atomic<int> hint_calls{0};
	mutable std::atomic<int> fill_calls { 0 };

	BlockingSpectrumProvider() {
		channels = 2;
		num_samples = 1 << 21;
		decoded_samples = num_samples;
		sample_rate = 48000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void HintVisibleRange(int64_t, int64_t) override { ++hint_calls; }

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		++fill_calls;
		{
			std::unique_lock<std::mutex> lock(mutex);
			entered = true;
			condition.notify_all();
			condition.wait(lock, [&] { return released; });
		}
		auto out = static_cast<int16_t *>(buf);
		for (int64_t i = 0; i < count; ++i) {
			out[i * 2 + 0] = static_cast<int16_t>(((start + i) * 17) % 32767);
			out[i * 2 + 1] = static_cast<int16_t>(-(((start + i) * 29) % 32768));
		}
	}

	bool WaitUntilEntered(std::chrono::milliseconds timeout = std::chrono::seconds(2)) const {
		std::unique_lock<std::mutex> lock(mutex);
		return condition.wait_for(lock, timeout, [&] { return entered; });
	}

	void Release() const {
		{
			std::lock_guard<std::mutex> lock(mutex);
			released = true;
		}
		condition.notify_all();
	}
};

struct SequencedBlockingMonoProvider final : agi::AudioProvider {
	mutable std::mutex mutex;
	mutable std::condition_variable condition;
	mutable std::vector<int64_t> starts;
	mutable std::vector<int64_t> ends;
	mutable size_t released_calls = 0;
	mutable bool released_all = false;

	SequencedBlockingMonoProvider() {
		channels = 1;
		sample_rate = 96000;
		num_samples = int64_t { 3 } * AudioWaveformSummaryBlock::width * 2 * sample_rate;
		decoded_samples = num_samples;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		size_t call_number = 0;
		{
			std::unique_lock<std::mutex> lock(mutex);
			starts.push_back(start);
			ends.push_back(start + count);
			call_number = starts.size();
			condition.notify_all();
			condition.wait(lock, [&] {
				return released_all || released_calls >= call_number;
			});
		}
		std::fill_n(static_cast<int16_t *>(buf), static_cast<size_t>(count), int16_t { 1234 });
	}

	testing::AssertionResult WaitForCalls(
		size_t count,
		std::chrono::milliseconds timeout = std::chrono::seconds(2)) const {
		std::unique_lock<std::mutex> lock(mutex);
		if (condition.wait_for(lock, timeout, [&] { return starts.size() >= count; })) {
			return testing::AssertionSuccess();
		}
		return testing::AssertionFailure() << "calls=" << starts.size() << "/" << count;
	}

	int64_t StartAt(size_t index) const {
		std::lock_guard<std::mutex> lock(mutex);
		return starts.at(index);
	}

	std::vector<int64_t> ReadStarts() const {
		std::scoped_lock lock(mutex);
		return starts;
	}

	void ExpectContiguousReads(size_t first, size_t count, int64_t begin, int64_t end) const {
		std::scoped_lock lock(mutex);
		for (size_t i = first; i < first + count; ++i) {
			EXPECT_EQ(begin, starts.at(i)) << i;
			EXPECT_GT(ends[i], starts[i]);
			EXPECT_LE(ends[i] - starts[i], 4096);
			begin = ends[i];
		}
		EXPECT_EQ(end, begin);
	}

	void ReleaseThrough(size_t count) const {
		{
			std::lock_guard<std::mutex> lock(mutex);
			released_calls = std::max(released_calls, count);
		}
		condition.notify_all();
	}

	void ReleaseAll() const {
		{
			std::lock_guard<std::mutex> lock(mutex);
			released_all = true;
		}
		condition.notify_all();
	}
};

bool WaitForBlockingProvider(BlockingSpectrumProvider const& provider) {
	const bool entered = provider.WaitUntilEntered();
	if (!entered)
		provider.Release();
	return entered;
}

TEST(lagi_audio_display, centered_scroll_position_places_time_at_viewport_center) {
	EXPECT_EQ(300, aegisub::audio::CenteredScrollLeft(10000, 400, 20.0));
	EXPECT_EQ(9800, aegisub::audio::CenteredScrollLeft(10000, 400, 1.0));
}

TEST(lagi_audio_display, centered_scroll_position_clamps_invalid_or_early_targets) {
	EXPECT_EQ(0, aegisub::audio::CenteredScrollLeft(-100, 400, 20.0));
	EXPECT_EQ(0, aegisub::audio::CenteredScrollLeft(1000, 0, 20.0));
	EXPECT_EQ(0, aegisub::audio::CenteredScrollLeft(1000, 400, 0.0));
	EXPECT_EQ(0, aegisub::audio::CenteredScrollLeft(1000, 400, std::numeric_limits<double>::infinity()));
}

bool WaitForSpectrumPrefetchBuilds(
	AudioSpectrumAnalysisCache const& cache,
	uint64_t expected,
	std::chrono::milliseconds timeout = std::chrono::seconds(2)) {
	auto const deadline = std::chrono::steady_clock::now() + timeout;
	while (std::chrono::steady_clock::now() < deadline) {
		if (cache.GetMetricsSnapshot().prefetch_builds >= expected)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

// While the provider is blocked, only invalidation can clear the active generation.
bool WaitForWaveformPrefetchInvalidation(AudioWaveformSummaryCache const& cache) {
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (std::chrono::steady_clock::now() < deadline) {
		if (!cache.GetMetricsSnapshot().active_prefetch_generation)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

bool WaitForWaveformPrefetchBuilds(
	AudioWaveformSummaryCache const& cache,
	uint64_t expected,
	std::chrono::milliseconds timeout = std::chrono::seconds(2)) {
	auto const deadline = std::chrono::steady_clock::now() + timeout;
	while (std::chrono::steady_clock::now() < deadline) {
		if (cache.GetMetricsSnapshot().prefetch_builds >= expected)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

template<typename Cache>
bool WaitForVisibleLockContention(
	Cache const& cache,
	uint64_t expected = 1,
	std::chrono::milliseconds timeout = std::chrono::seconds(2)) {
	auto const deadline = std::chrono::steady_clock::now() + timeout;
	while (std::chrono::steady_clock::now() < deadline) {
		if (cache.GetMetricsSnapshot().visible_lock_contention >= expected)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

AudioWaveformPcm16Summary AnalyzeWaveformColumn(
	agi::AudioProvider &provider,
	int64_t pixel_index,
	int64_t numerator,
	int64_t denominator = 1) {
	const int64_t sample_start = pixel_index * numerator / denominator;
	const int64_t sample_end = std::min(provider.GetNumSamples(), (pixel_index + 1) * numerator / denominator);
	const int64_t sample_count = sample_end - sample_start;
	std::vector<int16_t> samples(static_cast<size_t>(std::max<int64_t>(0, sample_count)));
	if (!samples.empty())
		provider.GetInt16MonoAudio(samples.data(), sample_start, sample_count);

	AudioWaveformPcm16Summary summary;
	for (int16_t sample : samples) {
		if (sample > 0) {
			summary.peak_max = std::max(summary.peak_max, static_cast<int>(sample));
			summary.avg_max_accum += sample;
		}
		else {
			summary.peak_min = std::min(summary.peak_min, static_cast<int>(sample));
			summary.avg_min_accum += sample;
		}
	}
	return summary;
}
}

TEST(lagi_audio_display, display_source_converts_s16_stereo_to_float) {
	Int16StereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	ASSERT_TRUE(!!source);
	EXPECT_EQ(2, source->GetChannels());
	EXPECT_EQ(48000, source->GetSampleRate());

	float samples[4] = { 0.f, 0.f, 0.f, 0.f };
	source->GetFloatAudio(samples, 0, 2);
	EXPECT_NEAR(32767.0f / 32768.0f, samples[0], 1e-6f);
	EXPECT_NEAR(-1.0f, samples[1], 1e-6f);
	EXPECT_NEAR(16384.0f / 32768.0f, samples[2], 1e-6f);
	EXPECT_NEAR(-16384.0f / 32768.0f, samples[3], 1e-6f);
}

TEST(lagi_audio_display, int16_mono_display_source_uses_provider_mono_path) {
	Int16MonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	ASSERT_TRUE(!!source);
	EXPECT_EQ(1, source->GetChannels());
	EXPECT_EQ(48000, source->GetSampleRate());

	float samples[4] = { 0.f, 0.f, 0.f, 0.f };
	source->GetFloatAudio(samples, 0, 4);
	EXPECT_NEAR(32767.0f / 32768.0f, samples[0], 1e-6f);
	EXPECT_NEAR(-1.0f, samples[1], 1e-6f);
	EXPECT_NEAR(0.0f, samples[2], 1e-6f);
	EXPECT_NEAR(16384.0f / 32768.0f, samples[3], 1e-6f);
}

TEST(lagi_audio_display, display_source_preserves_float_samples) {
	FloatStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	ASSERT_TRUE(!!source);

	float samples[4] = { 0.f, 0.f, 0.f, 0.f };
	source->GetFloatAudio(samples, 0, 2);
	EXPECT_NEAR(0.25f, samples[0], 1e-6f);
	EXPECT_NEAR(-0.5f, samples[1], 1e-6f);
	EXPECT_NEAR(0.75f, samples[2], 1e-6f);
	EXPECT_NEAR(-1.0f, samples[3], 1e-6f);
}

TEST(lagi_audio_display, single_channel_display_source_extracts_requested_s16_channel) {
	Int16StereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	auto right = CreateSingleChannelAudioDisplaySource(source.get(), 1);
	ASSERT_TRUE(!!right);

	float samples[2] = { 0.f, 0.f };
	right->GetFloatAudio(samples, 0, 2);
	EXPECT_NEAR(-1.0f, samples[0], 1e-6f);
	EXPECT_NEAR(-16384.0f / 32768.0f, samples[1], 1e-6f);
}

TEST(lagi_audio_display, single_channel_display_source_extracts_requested_float_channel) {
	FloatStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	auto left = CreateSingleChannelAudioDisplaySource(source.get(), 0);
	ASSERT_TRUE(!!left);

	float samples[2] = { 0.f, 0.f };
	left->GetFloatAudio(samples, 0, 2);
	EXPECT_NEAR(0.25f, samples[0], 1e-6f);
	EXPECT_NEAR(0.75f, samples[1], 1e-6f);
}

TEST(lagi_audio_display, mix_policy_average_and_maxabs) {
	const float frame[] = { 0.25f, -0.75f, 0.5f };
	EXPECT_NEAR(0.0f, MixAudioFrameToMono(AudioMixPolicy::MonoAverage, frame, 3), 1e-6f);
	EXPECT_NEAR(-0.75f, MixAudioFrameToMono(AudioMixPolicy::MonoMaxAbs, frame, 3), 1e-6f);
}

TEST(lagi_audio_display, waveform_analysis_uses_requested_mix_policy) {
	const float interleaved[] = {
		0.25f, -0.5f,
		0.5f, -0.25f,
		-0.75f, 0.25f,
		0.1f, -0.9f,
	};

	auto average = AnalyzeWaveformInterleaved(interleaved, 4, 2, AudioMixPolicy::MonoAverage);
	auto maxabs = AnalyzeWaveformInterleaved(interleaved, 4, 2, AudioMixPolicy::MonoMaxAbs);

	EXPECT_EQ(4, maxabs.frames);
	EXPECT_DOUBLE_EQ(0.5, maxabs.sum_max);
	EXPECT_DOUBLE_EQ(-1.25 + static_cast<double>(-0.9f), maxabs.sum_min);
	EXPECT_LT(average.peak_max, maxabs.peak_max);
	EXPECT_GT(average.peak_min, maxabs.peak_min);
	EXPECT_NEAR(-0.9f, maxabs.peak_min, 1e-6f);
	EXPECT_NEAR(0.5f, maxabs.peak_max, 1e-6f);
}

TEST(lagi_audio_display, spectrum_input_respects_provider_and_format) {
	using Mode = AudioSpectrumMonoMixMode;
	using Format = AudioSpectrumInputFormat;
	for (auto preference : {Mode::MonoAverage, Mode::PerBinMaxPower, Mode::PerBinAveragePower}) {
		SCOPED_TRACE(static_cast<int>(preference));
		auto const downmixed = ResolveSpectrumInput(6, Format::Int16Mono, preference);
		EXPECT_EQ(1, downmixed.channels);
		EXPECT_EQ(Mode::MonoAverage, downmixed.mix_mode);
		auto const mono = ResolveSpectrumInput(1, Format::Float32, preference);
		EXPECT_EQ(1, mono.channels);
		EXPECT_EQ(Mode::MonoAverage, mono.mix_mode);
		auto const multi = ResolveSpectrumInput(6, Format::Float32, preference);
		EXPECT_EQ(6, multi.channels);
		EXPECT_EQ(preference, multi.mix_mode);
	}
	EXPECT_EQ(0, ResolveSpectrumInput(0, Format::Int16Mono, Mode::PerBinMaxPower).channels);
}

TEST(lagi_audio_display, spectrum_power_merge_max_uses_strongest_channel_per_bin) {
	const float left[] = { 0.10f, 0.80f, 0.30f, 0.20f };
	const float right[] = { 0.50f, 0.20f, 0.70f, 0.40f };
	const std::vector<const float *> channels = { left, right };
	float merged[4] = { 0.f, 0.f, 0.f, 0.f };

	MergeSpectrumPowerBinsMax(channels, 4, merged);

	EXPECT_NEAR(0.50f, merged[0], 1e-6f);
	EXPECT_NEAR(0.80f, merged[1], 1e-6f);
	EXPECT_NEAR(0.70f, merged[2], 1e-6f);
	EXPECT_NEAR(0.40f, merged[3], 1e-6f);
}

TEST(lagi_audio_display, spectrum_power_merge_average_averages_each_bin) {
	const float left[] = { 0.10f, 0.80f, 0.30f, 0.20f };
	const float right[] = { 0.50f, 0.20f, 0.70f, 0.40f };
	const float center[] = { 0.40f, 0.10f, 0.20f, 0.90f };
	const std::vector<const float *> channels = { left, right, center };
	float merged[4] = { 0.f, 0.f, 0.f, 0.f };

	MergeSpectrumPowerBinsAverage(channels, 4, merged);

	EXPECT_NEAR((0.10f + 0.50f + 0.40f) / 3.0f, merged[0], 1e-6f);
	EXPECT_NEAR((0.80f + 0.20f + 0.10f) / 3.0f, merged[1], 1e-6f);
	EXPECT_NEAR((0.30f + 0.70f + 0.20f) / 3.0f, merged[2], 1e-6f);
	EXPECT_NEAR((0.20f + 0.40f + 0.90f) / 3.0f, merged[3], 1e-6f);
}

TEST(lagi_audio_display, waveform_summary_cache_reuses_hot_block) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	auto first = cache.Get(0);
	int calls_after_first = provider.fill_calls;
	auto second = cache.Get(0);

	ASSERT_TRUE(first);
	ASSERT_TRUE(second);
	EXPECT_EQ(1, calls_after_first);
	EXPECT_EQ(calls_after_first, provider.fill_calls);
	EXPECT_EQ(first->summaries[0].peak_max, second->summaries[0].peak_max);
}

TEST(lagi_audio_display, waveform_summary_cache_does_not_build_adjacent_blocks_implicitly) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	cache.Get(0);
	const int calls_after_first = provider.fill_calls;
	EXPECT_FALSE(cache.GetIfReady(1));
	cache.Get(1);

	EXPECT_EQ(1, calls_after_first);
	EXPECT_GT(provider.fill_calls, calls_after_first);
}

TEST(lagi_audio_display, waveform_summary_cache_invalidates_on_zoom_change) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	cache.Get(0);
	int calls_after_first = provider.fill_calls;
	cache.SetMillisecondsPerPixel(10.0);
	cache.Get(0);

	EXPECT_GT(provider.fill_calls, calls_after_first);
}

TEST(lagi_audio_display, waveform_summary_cache_metrics_count_hits_and_misses) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	cache.Get(0);
	cache.Get(0);
	auto metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.cache_misses);
	EXPECT_EQ(1u, metrics.cache_hits);
	EXPECT_EQ(1u, metrics.visible_builds);
}

TEST(lagi_audio_display, waveform_summary_cache_prefetch_records_metrics) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	cache.Get(0);
	cache.Prefetch(40, 41);
	ASSERT_TRUE(WaitForWaveformPrefetchBuilds(cache, 2));
	cache.Get(40);
	auto metrics = cache.GetMetricsSnapshot();
	EXPECT_GE(metrics.prefetch_requests, 1u);
	EXPECT_GE(metrics.prefetch_builds, 1u);
}

TEST(lagi_audio_display, waveform_summary_cache_get_if_ready_becomes_available_after_prefetch) {
	ScopedTestDeadline deadline("waveform nonblocking prefetch");
	BlockingSpectrumProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	std::promise<void> published;
	auto ready = published.get_future();
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);
	cache.SetReadyCallback([&] { published.set_value(); });
	auto state = [&] {
		auto const metrics = cache.GetMetricsSnapshot();
		testing::Message message;
		message << "prefetch_requests=" << metrics.prefetch_requests
				<< " hints=" << provider.hint_calls.load() << " reads=" << provider.fill_calls.load()
				<< " prefetch_builds=" << metrics.prefetch_builds << " busy_skips=" << metrics.prefetch_busy_skips
				<< " stale_drops=" << metrics.stale_drops << " entries=" << metrics.cache_entries;
		return message.GetString();
	};

	EXPECT_EQ(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(0, provider.fill_calls.load());

	{
		auto release = agi::make_scope_exit([&] { provider.Release(); });
		cache.Prefetch(0, 0);
		// A queued request can outlive the former polling deadline under load.
		if (!provider.WaitUntilEntered(std::chrono::milliseconds(250))) {
			std::fprintf(stderr, "Waveform prefetch still waiting for read after 250 ms, %s\n", state().c_str());
			ASSERT_TRUE(provider.WaitUntilEntered()) << state();
		}
		EXPECT_EQ(nullptr, cache.GetIfReady(0));
		EXPECT_EQ(std::future_status::timeout, ready.wait_for(std::chrono::seconds(0)));
	}

	ASSERT_EQ(std::future_status::ready, ready.wait_for(std::chrono::seconds(2))) << state();
	ASSERT_NE(nullptr, cache.GetIfReady(0)) << state();
	EXPECT_EQ(1, provider.fill_calls.load());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_requests);
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_EQ(0u, metrics.visible_builds);
}

TEST(lagi_audio_display, waveform_summary_cache_failed_prefetch_does_not_publish_partial_audio) {
	RecoverableReadProvider provider(2);
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);

	cache.Prefetch(0, 0);
	// The display source retries once. Both attempts must fail before the worker records the skip.
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (cache.GetMetricsSnapshot().prefetch_busy_skips == 0 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_requests);
	EXPECT_EQ(1u, metrics.prefetch_busy_skips);
	EXPECT_EQ(2, provider.fill_calls.load());
	EXPECT_EQ(0u, metrics.stale_drops);
	EXPECT_EQ(0u, metrics.prefetch_builds);
	EXPECT_EQ(nullptr, cache.GetIfReady(0));
}

TEST(lagi_audio_display, waveform_summary_cache_get_if_ready_does_not_mutate_metrics) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetMixPolicy(AudioMixPolicy::MonoMaxAbs);

	cache.Get(0);
	auto const before = cache.GetMetricsSnapshot();
	EXPECT_NE(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(nullptr, cache.GetIfReady(40));
	auto const after = cache.GetMetricsSnapshot();

	EXPECT_EQ(before.cache_hits, after.cache_hits);
	EXPECT_EQ(before.cache_misses, after.cache_misses);
}

TEST(lagi_audio_display, waveform_summary_cache_covers_fractional_columns_across_blocks) {
	PatternMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	double const samples_per_pixel = 1.3;
	cache.SetMillisecondsPerPixel(samples_per_pixel);

	auto first = cache.Get(0);
	auto second = cache.Get(1);
	ASSERT_TRUE(first);
	ASSERT_TRUE(second);
	ASSERT_TRUE(first->has_exact_pcm16);
	ASSERT_TRUE(second->has_exact_pcm16);

	for (size_t pixel = 0; pixel < 64; ++pixel) {
		auto const expected = AnalyzeWaveformColumn(provider, pixel, 13, 10);
		auto const& block = pixel < AudioWaveformSummaryBlock::width ? *first : *second;
		auto const& actual = block.pcm16_summaries[pixel % AudioWaveformSummaryBlock::width];
		EXPECT_EQ(expected.peak_min, actual.peak_min) << "pixel=" << pixel;
		EXPECT_EQ(expected.peak_max, actual.peak_max) << "pixel=" << pixel;
		EXPECT_EQ(expected.avg_min_accum, actual.avg_min_accum) << "pixel=" << pixel;
		EXPECT_EQ(expected.avg_max_accum, actual.avg_max_accum) << "pixel=" << pixel;
	}
}

TEST(lagi_audio_display, waveform_impulses_on_both_sides_of_a_block_boundary_are_counted_once) {
	struct ImpulseProvider final : agi::AudioProvider {
		explicit ImpulseProvider(int rate) {
			channels = 1;
			sample_rate = rate;
			num_samples = rate * 32 * 16 / 1000 + 1;
			decoded_samples = num_samples;
			bytes_per_sample = sizeof(int16_t);
			float_samples = false;
		}
		void FillBuffer(void *buf, int64_t start, int64_t count) const override {
			auto *out = static_cast<int16_t *>(buf);
			for (int64_t i = 0; i < count; ++i) {
				auto const index = start + i;
				out[i] = index == sample_rate * 32 / 1000 - 1 ? 16384 :
					index == num_samples - 2 ? -32768 : index == num_samples - 1 ? 8192 : 0;
			}
		}
	};
	for (int rate : {8000, 44100, 48000, 96000}) {
		SCOPED_TRACE(rate);
		ImpulseProvider provider(rate);
		auto source = CreateInt16MonoAudioDisplaySource(&provider);
		AudioWaveformSummaryCache cache;
		cache.SetSource(source.get());
		cache.SetMillisecondsPerPixel(16);
		auto first = cache.Get(0);
		auto last = cache.Get(1);
		ASSERT_TRUE(first && last);
		EXPECT_FLOAT_EQ(0.5f, first->summaries[1].peak_max);
		EXPECT_FLOAT_EQ(0.5f / (rate * 32 / 1000 - rate * 16 / 1000), first->summaries[1].avg_max);
		EXPECT_FLOAT_EQ(0.f, first->summaries[2].peak_max);
		EXPECT_FLOAT_EQ(-1.f, first->summaries[31].peak_min);
		EXPECT_FLOAT_EQ(0.25f, last->summaries[0].avg_max);
		EXPECT_FLOAT_EQ(0.f, last->summaries[1].peak_max);
	}
}

TEST(lagi_audio_display, waveform_summary_cache_averages_only_actual_samples_at_eof) {
	PatternMonoProvider provider(63);
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	double const samples_per_pixel = 2.5;
	cache.SetMillisecondsPerPixel(samples_per_pixel);

	auto block = cache.Get(0);
	ASSERT_TRUE(block);
	ASSERT_TRUE(block->has_exact_pcm16);
	for (size_t pixel : { size_t { 0 }, size_t { 24 }, size_t { 25 }, size_t { 26 }, size_t { 31 } }) {
		auto const expected = AnalyzeWaveformColumn(provider, pixel, 5, 2);
		auto const& actual = block->pcm16_summaries[pixel];
		EXPECT_EQ(expected.peak_min, actual.peak_min) << "pixel=" << pixel;
		EXPECT_EQ(expected.peak_max, actual.peak_max) << "pixel=" << pixel;
		EXPECT_EQ(expected.avg_min_accum, actual.avg_min_accum) << "pixel=" << pixel;
		EXPECT_EQ(expected.avg_max_accum, actual.avg_max_accum) << "pixel=" << pixel;
	}

	auto const& partial = block->pcm16_summaries[25];
	ASSERT_LT(PatternMonoProvider::SampleAt(62), 0);
	EXPECT_FLOAT_EQ(PatternMonoProvider::SampleAt(62) / 32768.f, block->summaries[25].avg_min);
	EXPECT_EQ(PatternMonoProvider::SampleAt(62), partial.peak_min);
	EXPECT_EQ(PatternMonoProvider::SampleAt(62), partial.avg_min_accum);
	auto const& silence = block->pcm16_summaries[26];
	EXPECT_EQ(0, silence.peak_min);
	EXPECT_EQ(0, silence.peak_max);
	EXPECT_EQ(0, silence.avg_min_accum);
	EXPECT_EQ(0, silence.avg_max_accum);
	EXPECT_FALSE(cache.Get(1));
}

TEST(lagi_audio_display, waveform_summary_cache_preserves_final_block_at_file_boundaries) {
	struct Case {
		int64_t samples;
		double pixel_ms;
		size_t blocks;
	};
	for (auto const& test : {Case{.samples = 0, .pixel_ms = 1.0, .blocks = 0}, Case{.samples = 1, .pixel_ms = 1.0, .blocks = 1}, Case{.samples = 31, .pixel_ms = 1.0, .blocks = 1},
							 Case{.samples = 32, .pixel_ms = 1.0, .blocks = 1}, Case{.samples = 33, .pixel_ms = 1.0, .blocks = 2}, Case{.samples = 64, .pixel_ms = 1.0, .blocks = 2},
							 Case{.samples = 65, .pixel_ms = 1.0, .blocks = 3}, Case{.samples = 1000, .pixel_ms = 20.0, .blocks = 2}}) {
		SCOPED_TRACE(test.samples);
		PatternMonoProvider provider(test.samples);
		auto source = CreateInt16MonoAudioDisplaySource(&provider);
		AudioWaveformSummaryCache cache;
		cache.SetSource(source.get());
		cache.SetMillisecondsPerPixel(test.pixel_ms);

		EXPECT_EQ(test.blocks, GetAudioDisplayBlockCount(test.samples, 1000, test.pixel_ms, 32));
		EXPECT_FALSE(cache.Get(test.blocks));
		if (test.blocks == 0) {
			EXPECT_FALSE(cache.IsReady());
			continue;
		}
		auto tail = cache.Get(test.blocks - 1);
		ASSERT_TRUE(tail);
		ASSERT_TRUE(tail->has_exact_pcm16);
		for (size_t column = 0; column < AudioWaveformSummaryBlock::width; ++column) {
			const size_t pixel = (test.blocks - 1) * AudioWaveformSummaryBlock::width + column;
			auto const expected = AnalyzeWaveformColumn(provider, pixel, static_cast<int64_t>(test.pixel_ms));
			auto const& actual = tail->pcm16_summaries[column];
			EXPECT_EQ(expected.peak_min, actual.peak_min) << "pixel=" << pixel;
			EXPECT_EQ(expected.peak_max, actual.peak_max) << "pixel=" << pixel;
			EXPECT_EQ(expected.avg_min_accum, actual.avg_min_accum) << "pixel=" << pixel;
			EXPECT_EQ(expected.avg_max_accum, actual.avg_max_accum) << "pixel=" << pixel;
		}
	}
}

TEST(lagi_audio_display, fractional_zoom_does_not_round_an_exact_file_end_into_another_column) {
	// At 325% zoom, 13 columns at 44.1 kHz span exactly 3528 samples.
	constexpr double pixel_ms = 2000.0 / 325;
	for (int periods : {11, 19}) {
		int const columns = 13 * periods;
		int const samples = 3528 * periods;
		auto const last = GetAudioColumnSamples(columns - 1, 1, pixel_ms * 44100 / 1000.0, samples);
		ASSERT_TRUE(last);
		EXPECT_EQ(samples, last->end);
		EXPECT_EQ(columns, GetAudioDisplayBlockCount(samples, 44100, pixel_ms, 1));
		EXPECT_EQ(columns, GetAudioDisplayRenderLength(0, columns + 2, samples, samples, 44100, pixel_ms, 32));
		EXPECT_EQ(columns + 1, GetAudioDisplayRenderLength(0, columns + 2, samples + 1, samples + 1, 44100, pixel_ms, 32));
	}
}

TEST(lagi_audio_display, legacy_render_length_exposes_partial_tail_only_after_decoding_finishes) {
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 64, 1, 0, 1000, 1.0, 32));
	EXPECT_EQ(1, GetAudioDisplayRenderLength(0, 64, 1, 1, 1000, 1.0, 32));
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 64, 33, 31, 1000, 1.0, 32));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 64, 33, 32, 1000, 1.0, 32));
	EXPECT_EQ(33, GetAudioDisplayRenderLength(0, 64, 33, 33, 1000, 1.0, 32));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 64, 64, 63, 1000, 1.0, 32));
	EXPECT_EQ(64, GetAudioDisplayRenderLength(0, 96, 64, 64, 1000, 1.0, 32));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 64, 1000, 999, 1000, 20.0, 32));
	EXPECT_EQ(50, GetAudioDisplayRenderLength(0, 64, 1000, 1000, 1000, 20.0, 32));
}

TEST(lagi_audio_display, legacy_render_length_clips_audio_tail_across_viewports) {
	// A 50-column file must retain all 18 columns of its second bitmap, but
	// no part of the bitmap after column 49 may be drawn as audio.
	EXPECT_EQ(50, GetAudioDisplayRenderLength(0, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(19, GetAudioDisplayRenderLength(31, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(18, GetAudioDisplayRenderLength(32, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(1, GetAudioDisplayRenderLength(49, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(0, GetAudioDisplayRenderLength(50, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(0, GetAudioDisplayRenderLength(64, 96, 1000, 1000, 1000, 20.0, 32));
	EXPECT_EQ(7, GetAudioDisplayRenderLength(31, 7, 1000, 1000, 1000, 20.0, 32));
	// A partial final pixel is visible, and decoding metadata cannot extend
	// the visible duration beyond the actual file.
	EXPECT_EQ(1, GetAudioDisplayRenderLength(50, 96, 1001, 1001, 1000, 20.0, 32));
	EXPECT_EQ(0, GetAudioDisplayRenderLength(51, 96, 1001, 1001, 1000, 20.0, 32));
	EXPECT_EQ(50, GetAudioDisplayRenderLength(0, 96, 1000, 2000, 1000, 20.0, 32));
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 96, 0, 0, 1000, 20.0, 32));
}

TEST(lagi_audio_display, spectrum_ready_ranges_require_window_lookahead_until_complete_eof) {
	EXPECT_EQ(0, GetAudioDisplayReadySamples(2000, 511, 512));
	EXPECT_EQ(0, GetAudioDisplayReadySamples(2000, 512, 512));
	EXPECT_EQ(1, GetAudioDisplayReadySamples(2000, 513, 512));
	EXPECT_EQ(1487, GetAudioDisplayReadySamples(2000, 1999, 512));
	EXPECT_EQ(2000, GetAudioDisplayReadySamples(2000, 2000, 512));
	EXPECT_EQ(1000, GetAudioDisplayReadySamples(2000, 1000, 0));

	// The last column starts in the hop centered at 464, but the tail at
	// sample 484 requires the next FFT. Only EOF permits its right padding.
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 32, 485, 480, 1000, 15.25, 32, 16, 16));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 32, 485, 485, 1000, 15.25, 32, 16, 16));

	EXPECT_EQ(0u, GetAudioSpectrumReadyBlockCount(2000, 511, 512, 128));
	EXPECT_EQ(1u, GetAudioSpectrumReadyBlockCount(2000, 512, 512, 128));
	EXPECT_EQ(1u, GetAudioSpectrumReadyBlockCount(2000, 639, 512, 128));
	EXPECT_EQ(2u, GetAudioSpectrumReadyBlockCount(2000, 640, 512, 128));
	EXPECT_EQ(12u, GetAudioSpectrumReadyBlockCount(2000, 1999, 512, 128));
	EXPECT_EQ(16u, GetAudioSpectrumReadyBlockCount(2000, 2000, 512, 128));
	EXPECT_EQ(16u, GetAudioSpectrumReadyBlockCount(2048, 2048, 512, 128));
	EXPECT_EQ(0u, GetAudioSpectrumReadyBlockCount(1, 0, 512, 128));
	EXPECT_EQ(1u, GetAudioSpectrumReadyBlockCount(1, 1, 512, 128));

	auto const before = GetAudioDisplayReadySamples(2000, 1151, 512);
	auto const after = GetAudioDisplayReadySamples(2000, 1152, 512);
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 64, 2000, before, 1000, 20.0, 32));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 64, 2000, after, 1000, 20.0, 32));
	EXPECT_EQ(100, GetAudioDisplayRenderLength(0, 128, 2000,
											   GetAudioDisplayReadySamples(2000, 2000, 512), 1000, 20.0, 32));
}

TEST(lagi_audio_display, spectrum_prefetch_ready_ranges_never_read_unprocessed_samples) {
	ProgressiveMonoProvider provider(2000);
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);
	PatternMonoProvider complete_provider(2000);
	auto complete_source = CreateAudioDisplaySource(&complete_provider);
	AudioSpectrumAnalysisCache reference;
	reference.SetSource(complete_source.get());
	reference.SetResolution(9, 7);

	struct Stage {
		int64_t decoded;
		size_t ready_blocks;
	};
	for (auto const& stage : {Stage{.decoded = 512, .ready_blocks = 1},
							  Stage{.decoded = 640, .ready_blocks = 2}, Stage{.decoded = 1999, .ready_blocks = 12},
							  Stage{.decoded = 2000, .ready_blocks = 16}}) {
		SCOPED_TRACE(stage.decoded);
		provider.Publish(stage.decoded);
		const size_t ready_blocks = GetAudioSpectrumReadyBlockCount(
			provider.GetNumSamples(), provider.GetDecodedSamples(), 512, 128);
		ASSERT_EQ(stage.ready_blocks, ready_blocks);
		cache.Prefetch(0, ready_blocks - 1);
		ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, ready_blocks));
		EXPECT_EQ(0, provider.unread_requests.load());
		EXPECT_EQ(nullptr, cache.GetIfReady(ready_blocks));
		auto const tail = cache.GetIfReady(ready_blocks - 1);
		auto const expected = reference.Get(ready_blocks - 1);
		ASSERT_NE(nullptr, tail);
		ASSERT_NE(nullptr, expected);
		for (size_t bin = 0; bin < 512; ++bin)
			EXPECT_FLOAT_EQ(expected[bin], tail[bin]) << "bin=" << bin;
	}
}

TEST(lagi_audio_display, waveform_summary_cache_chunks_extreme_zoom_reads) {
	ChunkTrackingMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(2000.0);

	auto block = cache.Get(0);
	ASSERT_TRUE(block);
	ASSERT_TRUE(block->has_exact_pcm16);
	EXPECT_GT(provider.fill_calls.load(), 1);
	EXPECT_LE(provider.max_frames_requested.load(), int64_t { 2 } * provider.GetSampleRate());
	for (size_t column : { size_t { 0 }, size_t { 15 }, size_t { 31 } }) {
		auto const& summary = block->pcm16_summaries[column];
		EXPECT_EQ(0, summary.peak_min);
		EXPECT_EQ(1234, summary.peak_max);
		EXPECT_EQ(0, summary.avg_min_accum);
		EXPECT_EQ(int64_t { 1234 } * 192000, summary.avg_max_accum);
	}
}

TEST(lagi_audio_display, waveform_splits_a_single_wide_column_without_losing_its_tail) {
	ChunkTrackingMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(5000.0);

	auto const block = cache.Get(0);
	ASSERT_TRUE(block && block->has_exact_pcm16);
	EXPECT_LE(provider.max_frames_requested.load(), 2 * provider.GetSampleRate());
	EXPECT_EQ(1234LL * 480000, block->pcm16_summaries[0].avg_max_accum);
	EXPECT_EQ(1234LL * 384000, block->pcm16_summaries[12].avg_max_accum);
	EXPECT_EQ(480000, block->summaries[0].frames);
	EXPECT_EQ(384000, block->summaries[12].frames);
	EXPECT_EQ(0, block->summaries[13].frames);
	EXPECT_FLOAT_EQ(1234.f / 32768, block->summaries[12].avg_max);
	EXPECT_FLOAT_EQ(0.f, block->summaries[13].avg_max);
}

TEST(lagi_audio_display, waveform_index_grows_with_resident_blocks_only) {
	constexpr size_t blocks = 1 << 20;
	PatternMonoProvider provider(blocks * AudioWaveformSummaryBlock::width);
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(1.0);
	cache.Age(2 * sizeof(AudioWaveformSummaryBlock));
	EXPECT_LT(cache.GetMetricsSnapshot().index_slots, 128u);
	auto const first = cache.Get(0);
	ASSERT_TRUE(first);
	ASSERT_TRUE(cache.Get(blocks - 1));
	EXPECT_EQ(first, cache.Get(0));
	ASSERT_TRUE(cache.GetIfReady(blocks - 1));
	ASSERT_TRUE(cache.Get(1));
	EXPECT_FALSE(cache.GetIfReady(blocks - 1));
	EXPECT_TRUE(cache.AreBlocksReady(0, 1));
	EXPECT_FALSE(cache.Get(blocks));
	EXPECT_LT(cache.GetMetricsSnapshot().index_slots, 128u);
	cache.Age(0);
	EXPECT_LT(cache.GetMetricsSnapshot().index_slots, 128u);
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_TRUE(cache.Get(blocks - 1));
}

TEST(lagi_audio_display, waveform_summary_cache_sub_sample_columns_account_for_every_frame_once) {
	PatternMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(0.5);

	auto block = cache.Get(0);
	ASSERT_TRUE(block);
	for (size_t i = 0; i < block->summaries.size(); ++i) {
		auto const& summary = block->summaries[i];
		float const expected = i % 2 ? PatternMonoProvider::SampleAt(i / 2) / 32768.f : 0.f;
		EXPECT_EQ(i % 2, summary.frames) << i;
		EXPECT_FLOAT_EQ(expected, summary.avg_min + summary.avg_max) << i;
	}
}

TEST(lagi_audio_display, waveform_summary_cache_rejects_rounded_size_t_block_count) {
	ExtremeMetadataMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());

	EXPECT_NO_THROW(cache.SetMillisecondsPerPixel(15.625));
	EXPECT_FALSE(cache.IsReady());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(0u, metrics.cache_entries);
	EXPECT_EQ(0u, metrics.cache_bytes);
}

TEST(lagi_audio_display, waveform_summary_cache_preserves_provider_int16_mono_downmix) {
	Int16StereoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(4.0 * 1000.0 / provider.GetSampleRate());

	auto block = cache.Get(0);
	ASSERT_TRUE(block);
	ASSERT_TRUE(block->has_exact_pcm16);
	auto const expected = AnalyzeWaveformColumn(provider, 0, 4);
	auto const& actual = block->pcm16_summaries[0];
	EXPECT_EQ(expected.peak_min, actual.peak_min);
	EXPECT_EQ(expected.peak_max, actual.peak_max);
	EXPECT_EQ(expected.avg_min_accum, actual.avg_min_accum);
	EXPECT_EQ(expected.avg_max_accum, actual.avg_max_accum);
}

TEST(lagi_audio_display, waveform_summary_cache_handle_survives_lru_eviction) {
	PatternMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(2.5);
	cache.Age(sizeof(AudioWaveformSummaryBlock));

	auto first = cache.Get(0);
	ASSERT_TRUE(first);
	auto const first_value = first->pcm16_summaries[0].peak_min;
	ASSERT_TRUE(cache.Get(8));
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_EQ(first_value, first->pcm16_summaries[0].peak_min);
}

TEST(lagi_audio_display, waveform_summary_cache_compacts_stale_lru_touches) {
	PatternMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(2.5);
	ASSERT_TRUE(cache.Get(0));

	for (size_t i = 0; i < 4096; ++i)
		ASSERT_TRUE(cache.Get(0));

	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.cache_entries);
	EXPECT_LE(metrics.cache_touch_entries, 1024u);
}

TEST(lagi_audio_display, waveform_summary_cache_prefetch_caps_sparse_range_at_both_edges) {
	PatternMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(2.5);
	cache.SetPrefetchBuildMaxBlocks(4);

	cache.Prefetch(10, 300);
	ASSERT_TRUE(WaitForWaveformPrefetchBuilds(cache, 4));
	EXPECT_TRUE(cache.GetIfReady(10));
	EXPECT_TRUE(cache.GetIfReady(11));
	EXPECT_FALSE(cache.GetIfReady(12));
	EXPECT_FALSE(cache.GetIfReady(298));
	EXPECT_TRUE(cache.GetIfReady(299));
	EXPECT_TRUE(cache.GetIfReady(300));
	EXPECT_EQ(4u, cache.GetMetricsSnapshot().prefetch_builds);
}

TEST(lagi_audio_display, waveform_summary_cache_visible_get_shares_inflight_prefetch_build) {
	ScopedTestDeadline deadline("waveform visible/prefetch shared build");
	BlockingSpectrumProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	auto visible = std::async(std::launch::async, [&] { return cache.Get(0); });
	if (!WaitForVisibleLockContention(cache)) {
		provider.Release();
		EXPECT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
		FAIL() << "visible waveform miss did not register build-lock contention";
	}
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	provider.Release();
	ASSERT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
	EXPECT_TRUE(visible.get());
	EXPECT_EQ(1, provider.fill_calls.load());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_GE(metrics.visible_lock_contention, 1u);
	EXPECT_GE(metrics.cache_hits, 1u);
}

TEST(lagi_audio_display, waveform_summary_cache_visible_miss_preempts_remaining_prefetch) {
	ScopedTestDeadline deadline("waveform visible cross-block preemption");
	SequencedBlockingMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	std::promise<void> prefetch_finished;
	auto finished = prefetch_finished.get_future();
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	cache.SetReadyCallback([&] { prefetch_finished.set_value(); });
	std::future<AudioWaveformSummaryCache::BlockHandle> visible;
	auto release = agi::make_scope_exit([&] { provider.ReleaseAll(); });

	cache.Prefetch(0, 3);
	ASSERT_TRUE(provider.WaitForCalls(1));
	visible = std::async(std::launch::async, [&] { return cache.Get(3); });
	ASSERT_TRUE(WaitForVisibleLockContention(cache));
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	provider.ReleaseThrough(1);
	ASSERT_TRUE(provider.WaitForCalls(2));
	const int64_t samples_per_block = AudioWaveformSummaryBlock::width * provider.GetSampleRate() / 50;
	EXPECT_EQ((std::vector<int64_t>{0, 3 * samples_per_block}), provider.ReadStarts());
	ASSERT_EQ(std::future_status::ready, finished.wait_for(std::chrono::seconds(2)));
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	EXPECT_TRUE(cache.GetIfReady(0));
	EXPECT_FALSE(cache.GetIfReady(1));
	EXPECT_FALSE(cache.GetIfReady(2));
	EXPECT_FALSE(cache.GetIfReady(3));
	auto const pending = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, pending.prefetch_builds);
	EXPECT_EQ(0u, pending.visible_builds);
	EXPECT_EQ(1u, pending.prefetch_busy_skips);

	provider.ReleaseAll();
	ASSERT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
	EXPECT_TRUE(visible.get());
	EXPECT_EQ((std::vector<int64_t>{0, 3 * samples_per_block}), provider.ReadStarts());
	EXPECT_TRUE(cache.GetIfReady(0));
	EXPECT_TRUE(cache.GetIfReady(3));
	EXPECT_FALSE(cache.GetIfReady(1));
	EXPECT_FALSE(cache.GetIfReady(2));
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_EQ(1u, metrics.visible_builds);
	EXPECT_EQ(1u, metrics.prefetch_busy_skips);
}
TEST(lagi_audio_display, waveform_summary_cache_visible_miss_preempts_current_extreme_zoom_block) {
	ScopedTestDeadline deadline("waveform extreme-zoom current-block preemption");
	SequencedBlockingMonoProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(2000.0);

	cache.Prefetch(0, 0);
	if (!provider.WaitForCalls(1)) {
		provider.ReleaseAll();
		FAIL() << "waveform prefetch did not enter its first provider read";
	}
	auto visible = std::async(std::launch::async, [&] { return cache.Get(1); });
	if (!WaitForVisibleLockContention(cache)) {
		provider.ReleaseAll();
		EXPECT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
		FAIL() << "visible waveform miss did not register build-lock contention";
	}
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	provider.ReleaseThrough(1);
	if (!provider.WaitForCalls(2)) {
		provider.ReleaseAll();
		EXPECT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
		FAIL() << "visible waveform miss did not reach the provider";
	}

	const int64_t expected_visible_start = static_cast<int64_t>(
		AudioWaveformSummaryBlock::width) * 2 * provider.GetSampleRate();
	EXPECT_EQ(expected_visible_start, provider.StartAt(1));
	provider.ReleaseAll();
	ASSERT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
	EXPECT_TRUE(visible.get());
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_GE(cache.GetMetricsSnapshot().prefetch_busy_skips, 1u);
}

TEST(lagi_audio_display, waveform_summary_cache_latest_range_drops_obsolete_result) {
	ScopedTestDeadline deadline("waveform latest-range cancellation");
	BlockingSpectrumProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	cache.Prefetch(50, 50);
	provider.Release();
	ASSERT_TRUE(WaitForWaveformPrefetchBuilds(cache, 1));
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_TRUE(cache.GetIfReady(50));
	EXPECT_EQ(2, provider.fill_calls.load());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_GE(metrics.stale_drops, 1u);
}

TEST(lagi_audio_display, waveform_summary_cache_provider_detach_drops_inflight_prefetch) {
	ScopedTestDeadline deadline("waveform provider detach");
	BlockingSpectrumProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	EXPECT_NE(0u, cache.GetMetricsSnapshot().active_prefetch_generation);
	auto detach = std::async(std::launch::async, [&] { cache.SetSource(nullptr); });
	EXPECT_TRUE(WaitForWaveformPrefetchInvalidation(cache));
	EXPECT_EQ(std::future_status::timeout, detach.wait_for(std::chrono::milliseconds(50)));
	provider.Release();
	ASSERT_EQ(std::future_status::ready, detach.wait_for(std::chrono::seconds(2)));
	detach.get();
	source.reset();
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_EQ(0u, cache.GetMetricsSnapshot().prefetch_builds);
	EXPECT_GE(cache.GetMetricsSnapshot().stale_drops, 1u);
}

TEST(lagi_audio_display, waveform_summary_cache_nonzero_age_does_not_wait_for_inflight_prefetch) {
	ScopedTestDeadline deadline("waveform nonzero cache aging");
	BlockingSpectrumProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	auto age = std::async(std::launch::async, [&] {
		cache.Age(sizeof(AudioWaveformSummaryBlock));
	});
	if (age.wait_for(std::chrono::seconds(2)) != std::future_status::ready) {
		provider.Release();
		FAIL() << "nonzero cache aging waited for the in-flight provider read";
	}
	age.get();
	EXPECT_EQ(sizeof(AudioWaveformSummaryBlock), cache.GetMetricsSnapshot().cache_budget_bytes);
	provider.Release();
}

TEST(lagi_audio_display, waveform_summary_cache_zoom_change_drops_inflight_prefetch) {
	ScopedTestDeadline deadline("waveform zoom cancellation");
	BlockingSpectrumProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioWaveformSummaryCache cache;
	cache.SetSource(source.get());
	cache.SetMillisecondsPerPixel(20.0);
	auto const generation_before = cache.GetMetricsSnapshot().generation;

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	EXPECT_NE(0u, cache.GetMetricsSnapshot().active_prefetch_generation);
	auto change_zoom = std::async(std::launch::async, [&] {
		cache.SetMillisecondsPerPixel(10.0);
	});
	EXPECT_TRUE(WaitForWaveformPrefetchInvalidation(cache));
	EXPECT_EQ(std::future_status::timeout, change_zoom.wait_for(std::chrono::milliseconds(50)));
	provider.Release();
	ASSERT_EQ(std::future_status::ready, change_zoom.wait_for(std::chrono::seconds(2)));
	change_zoom.get();

	auto const after_change = cache.GetMetricsSnapshot();
	EXPECT_GT(after_change.generation, generation_before);
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_EQ(0u, after_change.cache_entries);
	EXPECT_EQ(0u, after_change.cache_bytes);
	EXPECT_EQ(0u, after_change.prefetch_builds);
	EXPECT_GE(after_change.stale_drops, 1u);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForWaveformPrefetchBuilds(cache, 1));
	auto const rebuilt = cache.GetIfReady(0);
	ASSERT_TRUE(rebuilt);
	EXPECT_TRUE(rebuilt->has_exact_pcm16);
	EXPECT_EQ(2, provider.fill_calls.load());
}

TEST(lagi_audio_display, waveform_summary_column_refs_respect_sub_block_offsets) {
	auto refs = BuildWaveformSummaryColumnRefs(8, 40);

	ASSERT_EQ(40u, refs.size());
	EXPECT_EQ(0u, refs[0].block_index);
	EXPECT_EQ(8u, refs[0].summary_index);
	EXPECT_EQ(0u, refs[23].block_index);
	EXPECT_EQ(31u, refs[23].summary_index);
	EXPECT_EQ(1u, refs[24].block_index);
	EXPECT_EQ(0u, refs[24].summary_index);
	EXPECT_EQ(1u, refs[39].block_index);
	EXPECT_EQ(15u, refs[39].summary_index);
}

TEST(lagi_audio_display, waveform_summary_column_refs_cover_multi_block_tiles) {
	auto refs = BuildWaveformSummaryColumnRefs(0, 96);

	ASSERT_EQ(96u, refs.size());
	EXPECT_EQ(0u, refs[0].block_index);
	EXPECT_EQ(0u, refs[0].summary_index);
	EXPECT_EQ(0u, refs[31].block_index);
	EXPECT_EQ(31u, refs[31].summary_index);
	EXPECT_EQ(1u, refs[32].block_index);
	EXPECT_EQ(0u, refs[32].summary_index);
	EXPECT_EQ(2u, refs[64].block_index);
	EXPECT_EQ(0u, refs[64].summary_index);
	EXPECT_EQ(2u, refs[95].block_index);
	EXPECT_EQ(31u, refs[95].summary_index);
}

TEST(lagi_audio_display, waveform_prefetch_blocks_exclude_incomplete_decoded_tail) {
	auto const range = PlanWaveformPrefetchBlocks(
		9 * static_cast<int>(AudioWaveformSummaryBlock::width),
		2 * static_cast<int>(AudioWaveformSummaryBlock::width),
		10 * static_cast<int64_t>(AudioWaveformSummaryBlock::width) + 31,
		1000,
		1000,
		1.0);
	ASSERT_TRUE(range);
	EXPECT_EQ(1u, range->first);
	EXPECT_EQ(9u, range->last);

	auto const tail_margin = PlanWaveformPrefetchBlocks(
		10 * static_cast<int>(AudioWaveformSummaryBlock::width),
		static_cast<int>(AudioWaveformSummaryBlock::width),
		10 * static_cast<int64_t>(AudioWaveformSummaryBlock::width) + 31,
		1000,
		1000,
		1.0);
	ASSERT_TRUE(tail_margin);
	EXPECT_EQ(2u, tail_margin->first);
	EXPECT_EQ(9u, tail_margin->last);
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(
		10 * static_cast<int>(AudioWaveformSummaryBlock::width),
		static_cast<int>(AudioWaveformSummaryBlock::width),
		10 * static_cast<int64_t>(AudioWaveformSummaryBlock::width) + 31,
		1000,
		1000,
		1.0,
		0));
}

TEST(lagi_audio_display, waveform_prefetch_blocks_require_the_next_absolute_boundary) {
	constexpr double pixel_ms = 16.0;
	constexpr int sample_rate = 44100;
	const double samples_per_pixel = pixel_ms * sample_rate / 1000.0;
	auto const range = GetAudioColumnSamples(0, AudioWaveformSummaryBlock::width, samples_per_pixel, 50000);
	ASSERT_TRUE(range);
	EXPECT_EQ(22579, range->end);
	EXPECT_EQ(0, GetAudioDisplayRenderLength(0, 32, 50000, 22578, sample_rate, pixel_ms, 32));
	EXPECT_EQ(32, GetAudioDisplayRenderLength(0, 32, 50000, 22579, sample_rate, pixel_ms, 32));

	auto const exact = PlanWaveformPrefetchBlocks(
		0,
		static_cast<int>(AudioWaveformSummaryBlock::width),
		range->end,
		range->end + 1,
		sample_rate,
		pixel_ms,
		0);
	ASSERT_TRUE(exact);
	EXPECT_EQ(0u, exact->first);
	EXPECT_EQ(0u, exact->last);
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(
		0,
		static_cast<int>(AudioWaveformSummaryBlock::width),
		range->end - 1,
		range->end + 1,
		sample_rate,
		pixel_ms,
		0));

	auto const rounded_size_limit = PlanWaveformPrefetchBlocks(
		std::numeric_limits<int>::max(),
		1,
		std::numeric_limits<int64_t>::max(),
		std::numeric_limits<int64_t>::max(),
		1,
		15.625,
		0);
	ASSERT_TRUE(rounded_size_limit);
	const size_t expected_block = static_cast<size_t>(std::numeric_limits<int>::max())
		/ AudioWaveformSummaryBlock::width;
	EXPECT_EQ(expected_block, rounded_size_limit->first);
	EXPECT_EQ(expected_block, rounded_size_limit->last);
}

TEST(lagi_audio_display, waveform_prefetch_blocks_include_completed_partial_tail_without_exceeding_eof) {
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(0, 64, 0, 1, 1000, 1.0, 0));
	auto const short_file = PlanWaveformPrefetchBlocks(0, 64, 1, 1, 1000, 1.0, 0);
	ASSERT_TRUE(short_file);
	EXPECT_EQ(0u, short_file->first);
	EXPECT_EQ(0u, short_file->last);

	auto const incomplete = PlanWaveformPrefetchBlocks(0, 64, 32, 33, 1000, 1.0, 0);
	ASSERT_TRUE(incomplete);
	EXPECT_EQ(0u, incomplete->first);
	EXPECT_EQ(0u, incomplete->last);
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(32, 32, 32, 33, 1000, 1.0, 0));

	auto const complete = PlanWaveformPrefetchBlocks(31, 64, 33, 33, 1000, 1.0, 0);
	ASSERT_TRUE(complete);
	EXPECT_EQ(0u, complete->first);
	EXPECT_EQ(1u, complete->last);
	auto const tail = PlanWaveformPrefetchBlocks(32, 64, 33, 33, 1000, 1.0, 0);
	ASSERT_TRUE(tail);
	EXPECT_EQ(1u, tail->first);
	EXPECT_EQ(1u, tail->last);
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(64, 32, 33, 33, 1000, 1.0, 0));

	auto const exact = PlanWaveformPrefetchBlocks(0, 96, 64, 64, 1000, 1.0, 0);
	ASSERT_TRUE(exact);
	EXPECT_EQ(0u, exact->first);
	EXPECT_EQ(1u, exact->last);
	EXPECT_FALSE(PlanWaveformPrefetchBlocks(64, 32, 64, 64, 1000, 1.0, 0));
}

TEST(lagi_audio_display, latest_range_scheduler_request_increments_generation) {
	AudioLatestRangeScheduler scheduler([](size_t, size_t, uint64_t) {});
	const uint64_t before = scheduler.CurrentGeneration();
	scheduler.Request(0, 1);
	const uint64_t after = scheduler.CurrentGeneration();

	EXPECT_GT(after, before);
	EXPECT_TRUE(scheduler.IsCurrent(after));
	EXPECT_FALSE(scheduler.IsCurrent(before));
}

TEST(lagi_audio_display, latest_range_scheduler_invalidate_bumps_generation) {
	AudioLatestRangeScheduler scheduler([](size_t, size_t, uint64_t) {});
	scheduler.Request(2, 3);
	const uint64_t after_request = scheduler.CurrentGeneration();
	scheduler.Invalidate();
	const uint64_t after_invalidate = scheduler.CurrentGeneration();

	EXPECT_GT(after_invalidate, after_request);
	EXPECT_TRUE(scheduler.IsCurrent(after_invalidate));
	EXPECT_FALSE(scheduler.IsCurrent(after_request));
}

namespace {
struct AnalysisEvents {
	std::mutex mutex;
	std::condition_variable ready;
	int columns = 0;
	int notifications = 0;
	uint64_t serial = 0;
	auto Callback() {
		return [this](uint64_t generation, int, int count) {
			std::scoped_lock lock(mutex);
			serial = generation;
			++notifications;
			columns += count;
			ready.notify_all();
		};
	}
	bool Wait(int count) {
		std::unique_lock lock(mutex);
		return ready.wait_for(lock, std::chrono::seconds(4), [&] { return columns >= count; });
	}
};
}

TEST(lagi_audio_display, spectrum_thread_limit) {
	for (auto [processors, expected] : {std::pair{0U, 1}, {1U, 1}, {3U, 1}, {4U, 2}, {7U, 2}, {8U, 3}, {16U, 3}}) {
		EXPECT_EQ(expected, SpectrumThreadLimit(0, processors));
		for (int fixed : {1, 2, 3})
			EXPECT_EQ(fixed, SpectrumThreadLimit(fixed, processors));
		EXPECT_EQ(1, SpectrumThreadLimit(-1, processors));
		EXPECT_EQ(1, SpectrumThreadLimit(4, processors));
	}
}

namespace {
struct SpectrumJumpProvider final : agi::AudioProvider {
	mutable std::vector<std::pair<int64_t, int64_t>> reads;
	mutable std::thread::id reader;
	std::function<void(int64_t)> on_read;
	int samples_per_column;

	SpectrumJumpProvider(int inputs, int ms, bool partial = false) : samples_per_column(96 * ms) {
		channels = inputs;
		sample_rate = 96000;
		num_samples = samples_per_column * 1024 + 89;
		decoded_samples = num_samples - (partial ? 1 : 0);
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}
	void FillBuffer(void *buf, int64_t start, int64_t count) const override {
		if (reader == std::thread::id{}) reader = std::this_thread::get_id();
		EXPECT_EQ(reader, std::this_thread::get_id());
		reads.emplace_back(start, count);
		if (on_read) on_read(start);
		auto *out = static_cast<int16_t *>(buf);
		for (int64_t i = start; i < start + count; ++i) {
			int const offset = static_cast<int>(i % samples_per_column);
			*out++ = offset == 88 || offset == samples_per_column / 2 ? 24000 : 0;
			if (channels == 2) *out++ = offset == samples_per_column - 1 ? -31000 : 0;
		}
	}
	bool UsesPffft(unsigned size) {
#ifdef WITH_PFFFT
		auto source = CreateAudioDisplaySource(this);
		AudioSpectrumAnalysisCache cache;
		cache.SetSource(source.get());
		cache.SetResolution(size, 0);
		return cache.PffftSetup() != nullptr;
#else
		return false;
#endif
	}
};
}

TEST(lagi_audio_display, spectrum_jump_matches_serial_power_and_reads) {
	using Mix = AudioSpectrumMonoMixMode;
	for (auto [ms, size] : {std::pair{5, 7u}, {20, 9u}, {40, 10u}, {100, 9u}}) {
		for (auto mix : {Mix::MonoAverage, Mix::PerBinMaxPower, Mix::PerBinAveragePower}) {
			std::vector<float> baseline;
			std::vector<std::pair<int64_t, int64_t>> reads;
			for (int setting : {1, 0, 2, 3}) {
				SCOPED_TRACE(testing::Message() << ms << " ms, mix " << static_cast<int>(mix) << ", setting " << setting);
				SpectrumJumpProvider provider(ms == 100 && mix == Mix::MonoAverage ? 1 : 2, ms);
				AnalysisEvents events;
				AudioAnalysisSession session(provider, 1);
				auto const threads = SpectrumThreadLimit(setting, 8);
				AudioAnalysisRequest view{.count = 32, .pixel_ms = static_cast<double>(ms), .spectrum = true, .size = size, .format = AudioSpectrumInputFormat::Float32, .mix = mix, .spectrum_threads = threads};
				auto progress = [&] {
					auto const metrics = session.Snapshot();
					std::scoped_lock lock(events.mutex);
					testing::Message message;
					message << "first=" << view.first << " count=" << view.count
						<< " dispatches=" << metrics.dispatches << " queued_us=" << metrics.queued_us
						<< " reads=" << metrics.reads << " transforms=" << metrics.transforms
						<< " helper_groups=" << metrics.helper_groups << " waiting=" << metrics.waiting
						<< " entries=" << metrics.entries << " inflight_bytes=" << metrics.inflight_bytes
						<< " failures=" << metrics.failures << " notifications=" << events.notifications
						<< " columns=" << events.columns << " serial=" << events.serial;
					return message.GetString();
				};
				session.Submit(view, events.Callback());
				ASSERT_TRUE(events.Wait(32)) << progress();
				EXPECT_EQ(0u, session.Snapshot().helper_groups);
				view.first = 512;
				view.count = 513;
				session.Submit(view, events.Callback());
				ASSERT_TRUE(events.Wait(545)) << progress();
				auto const stats = session.Snapshot();
				EXPECT_EQ(0u, stats.inflight_bytes);
				EXPECT_LE(stats.peak_bytes, stats.effective_budget);
				// Ten stereo windows exceed the 2 MiB staging limit.
				bool const eligible = provider.UsesPffft(size) && (ms != 100 || mix == Mix::MonoAverage);
				EXPECT_EQ(eligible ? 16 * (threads - 1) : 0, stats.helper_groups);
				EXPECT_NE(std::this_thread::get_id(), provider.reader);
				if (setting == 1)
					reads = provider.reads;
				else
					EXPECT_EQ(reads, provider.reads);
				auto const bins = size_t{1} << size;
				for (int x = 0; x < view.count; x += 32) {
					auto const count = std::min(32, view.count - x);
					auto tile = session.TryAcquire(view.first + x, count);
					ASSERT_EQ(AudioAnalysisStatus::Ready, tile.status);
					for (int i = 0; i < count; ++i) {
						auto *p = tile.power[i].get();
						ASSERT_GT(p[0], 0.f);
						if (setting == 1)
							baseline.insert(baseline.end(), p, p + bins);
						else
							ASSERT_EQ(0, std::memcmp(baseline.data() + (x + i) * bins, p, bins * sizeof(float)));
					}
				}
				view.spectrum_threads = threads == 1 ? 3 : 1;
				session.Submit(view, events.Callback());
				ASSERT_TRUE(events.Wait(1058));
				EXPECT_EQ(stats.transforms, session.Snapshot().transforms);
			}
		}
	}
}

TEST(lagi_audio_display, spectrum_jump_drains_on_cancel_failure_and_budget_cut) {
	enum Action : std::uint8_t { Early,
				  Switch,
				  Detach,
				  Fail,
				  Cut,
				  Partial };
	for (auto action : {Early, Switch, Detach, Fail, Cut, Partial}) {
		SCOPED_TRACE(action);
		SpectrumJumpProvider provider(1, 20, action == Partial);
		AnalysisEvents events;
		AudioAnalysisSession session(provider, 1);
		AudioAnalysisRequest view{.count = 32, .pixel_ms = 20, .spectrum = true, .spectrum_threads = 3};
		session.Submit(view, events.Callback());
		ASSERT_TRUE(events.Wait(32));
		view.first = 512;
		view.count = 512;
		// A read inside column 16 follows the first 11-column handoff.
		bool triggered = false;
		provider.on_read = [&](int64_t start) {
			if (start < (action == Early ? 512 : 528) * provider.samples_per_column) return;
			if (action == Fail && start < 543 * provider.samples_per_column)
				throw agi::AudioDecodeError("failed staged read");
			if (std::exchange(triggered, true)) return;
			if (action == Cut) session.SetBudget(2u << 20);
			if (action == Detach) session.Detach();
			if (action == Switch || action == Early || action == Detach) {
				auto replacement = view;
				replacement.spectrum_threads = 1;
				replacement.first = 64;
				replacement.count = 32;
				session.Submit(replacement, events.Callback());
			}
		};
		auto const id = session.Submit(view, events.Callback());
		bool const replaced = action == Switch || action == Early || action == Detach;
		ASSERT_TRUE(events.Wait(replaced ? 64 : 544));
		auto const stats = session.Snapshot();
		EXPECT_EQ(0u, stats.inflight_bytes);
		if (provider.UsesPffft(9) && action != Early && action != Partial) {
			EXPECT_GT(stats.helper_groups, 0u);
			EXPECT_GT(stats.parallel_transforms, 0u);
		}
		else
			EXPECT_EQ(0u, stats.helper_groups);
		if (action == Fail) {
			EXPECT_EQ(AudioAnalysisStatus::Failed, session.TryAcquire(512, 32).status);
			EXPECT_EQ(1u, stats.failures);
		}
		else
			EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(replaced ? 64 : 512, 32).status);
		session.Stop();
		EXPECT_EQ(replaced ? 64 : 544, events.columns);
		EXPECT_EQ(replaced, events.serial != id);
	}
}

TEST(lagi_audio_display, spectrum_jump_propagates_invalid_power_from_first_group) {
	struct InvalidPower final : agi::AudioProvider {
		InvalidPower() {
			channels = 1;
			sample_rate = 96000;
			num_samples = 1024 * 1920;
			decoded_samples = num_samples;
			bytes_per_sample = sizeof(float);
			float_samples = true;
		}
		void FillBuffer(void *buf, int64_t start, int64_t count) const override {
			auto *out = static_cast<float *>(buf);
			std::fill_n(out, count, 0.5f);
			constexpr int bad = 514 * 1920;
			if (start <= bad && bad < start + count) out[bad - start] = std::numeric_limits<float>::quiet_NaN();
		}
	} provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 20, .spectrum = true, .format = AudioSpectrumInputFormat::Float32, .spectrum_threads = 3};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	view.first = 512;
	view.count = 512;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(544));
	auto const failed = session.TryAcquire(512, 32);
	ASSERT_EQ(AudioAnalysisStatus::Failed, failed.status);
	ASSERT_TRUE(failed.error);
	EXPECT_THROW(std::rethrow_exception(failed.error), agi::AudioDecodeError);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(544, 32).status);
	auto const stats = session.Snapshot();
	EXPECT_EQ(1u, stats.failures);
	EXPECT_EQ(0u, stats.inflight_bytes);
	if (stats.helper_groups) EXPECT_LT(stats.parallel_transforms, 512u * 2);
}

TEST(lagi_audio_display, spectrum_jump_retires_source_after_staging) {
	ScopedTestDeadline deadline("joining spectrum helpers during source replacement");
	for (bool replace : {false, true}) {
		AnalysisEvents events;
		std::binary_semaphore entered{0}, resume{0};
		AudioSourceSession owner([](auto *, auto const&) {});
		auto provider = std::make_unique<SpectrumJumpProvider>(1, 20);
		bool blocked = false;
		provider->on_read = [&](int64_t start) {
			if (start >= 528 * 1920 && !std::exchange(blocked, true)) {
				entered.release();
				resume.acquire();
			}
		};
		ASSERT_TRUE(owner.Open(std::move(provider), "first.wav"));
		auto *session = owner.Analysis();
		AudioAnalysisRequest view{.count = 32, .pixel_ms = 20, .spectrum = true, .spectrum_threads = 3};
		session->Submit(view, events.Callback());
		ASSERT_TRUE(events.Wait(32));
		view.first = 512;
		view.count = 512;
		session->Submit(view, events.Callback());
		bool const staged = entered.try_acquire_for(std::chrono::seconds(4));
		session->Detach();
		resume.release();
		ASSERT_TRUE(staged);
		if (replace) {
			ASSERT_TRUE(owner.Open(std::make_unique<PatternMonoProvider>(), "second.wav"));
			EXPECT_EQ(0u, owner.Analysis()->Snapshot().transforms);
		}
		owner.Close();
		EXPECT_EQ(32, events.columns);
	}
}

TEST(lagi_audio_display, session_wakes_at_exact_decode_edge_without_another_paint) {
	ProgressiveMonoProvider provider(2000);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 7);
	AudioAnalysisRequest view{.first = 1, .count = 1, .pixel_ms = 128, .spectrum = true, .size = 9, .distance = 6};
	auto const id = session.Submit(view, events.Callback());
	EXPECT_EQ(id, session.Submit(view, events.Callback()));
	provider.Publish(639);
	session.UpdateDecoded(7, 639);
	session.UpdateDecoded(6, 2000);
	EXPECT_EQ(AudioAnalysisStatus::WaitingForDecode, session.TryAcquire(1, 1).status);
	EXPECT_EQ(0u, session.Snapshot().transforms);
	provider.Publish(640);
	session.UpdateDecoded(7, 640);
	session.UpdateDecoded(7, 640);
	ASSERT_TRUE(events.Wait(1));
	auto const result = session.TryAcquire(1, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, result.status);
	ASSERT_TRUE(result.power[0]);
	EXPECT_GT(result.power[0][1], 0.f);
	EXPECT_EQ(1u, session.Snapshot().transforms);
	EXPECT_EQ(0, provider.unread_requests.load());
}

TEST(lagi_audio_display, session_reuses_absolute_centers_across_zoom_and_mode_changes) {
	RecoverableReadProvider provider;
	provider.SetLengthForZoomTest(6000000);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	int total = 0;
	uint64_t previous = 0;
	// All three scales use the same 960-frame segments. Each wider view
	// only needs the segments outside the previous view.
	for (auto [ms, expected] : std::vector<std::pair<int, int>>{{20, 1152}, {40, 1152}, {100, 3456}, {40, 0}, {20, 0}}) {
		// Keep the 60-second anchor at column 576, as in the paired zoom probe.
		AudioAnalysisRequest view{.first = 60000 / ms - 576, .count = 1152, .pixel_ms = static_cast<double>(ms), .spectrum = true, .size = 9, .distance = 6};
		session.Submit(view, events.Callback());
		total += view.count;
		ASSERT_TRUE(events.Wait(total));
		auto const metrics = session.Snapshot();
		EXPECT_EQ(expected, metrics.transforms - previous) << ms;
		previous = metrics.transforms;
		EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(view.first, 32).status);
	}
	auto first = session.TryAcquire(2424, 1).power[0];
	ASSERT_TRUE(first);
	session.Submit({.count = 32, .pixel_ms = 20}, events.Callback());
	ASSERT_TRUE(events.Wait(total + 32));
	auto wave = session.TryAcquire(0, 32).waveform;
	ASSERT_TRUE(wave);
	EXPECT_TRUE(wave->has_exact_pcm16);
	EXPECT_GT(wave->summaries.front().peak_max, 0.f);
	session.SetBudget(1);
	auto const metrics = session.Snapshot();
	EXPECT_LE(metrics.resident_bytes + metrics.index_bytes, metrics.effective_budget);
	EXPECT_GE(metrics.borrowed_bytes, 512 * sizeof(float));
	EXPECT_GT(first[1], 0.f);
	first.reset();
	EXPECT_LT(session.Snapshot().borrowed_bytes, metrics.borrowed_bytes);
}

TEST(lagi_audio_display, session_detach_drops_inflight_results_and_joins_before_source_release) {
	ScopedTestDeadline deadline("retiring an analysis source");
	AnalysisEvents events;
	AudioSourceSession owner([](auto *, auto const&) {});
	auto provider = std::make_unique<BlockingSpectrumProvider>();
	auto *gate = provider.get();
	ASSERT_TRUE(owner.Open(std::move(provider), "a.wav"));
	auto *session = owner.Analysis();
	ASSERT_NE(nullptr, session);
	EXPECT_EQ(0, gate->fill_calls.load());
	session->Submit({.count = 32, .pixel_ms = 20, .spectrum = true}, events.Callback());
	bool const entered = gate->WaitUntilEntered();
	if (!entered) gate->Release();
	ASSERT_TRUE(entered);
	EXPECT_EQ(AudioAnalysisStatus::Pending, session->TryAcquire(0, 32).status);
	session->Detach();
	gate->Release();
	ASSERT_TRUE(owner.Open(std::make_unique<RecoverableReadProvider>(), "a.wav"));
	EXPECT_EQ(0, events.columns);
	EXPECT_EQ(2u, owner.Epoch());
	EXPECT_EQ(0u, owner.Analysis()->Snapshot().transforms);
}

TEST(lagi_audio_display, session_retains_the_same_inflight_frame_on_viewport_change) {
	ScopedTestDeadline deadline("overlapping analysis requests");
	BlockingSpectrumProvider provider;
	AnalysisEvents old_view, current;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 20, .spectrum = true};
	session.Submit(view, old_view.Callback());
	bool const started = provider.WaitUntilEntered();
	view.count = 4;
	auto const serial = session.Submit(view, current.Callback());
	provider.Release();
	ASSERT_TRUE(started);
	ASSERT_TRUE(current.Wait(4));
	EXPECT_EQ(0, old_view.columns);
	EXPECT_EQ(serial, current.serial);
	EXPECT_EQ(4u, session.Snapshot().transforms);
	// One in-flight window, then one batch for the three new windows.
	EXPECT_EQ(2, provider.fill_calls.load());
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 4).status);
}

TEST(lagi_audio_display, session_keeps_inflight_waveform_reads_needed_by_the_new_view) {
	ScopedTestDeadline deadline("sharing a waveform block across views");
	SequencedBlockingMonoProvider provider;
	AnalysisEvents old_view, current;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 20};
	session.Submit(view, old_view.Callback());
	bool const started = provider.WaitForCalls(1);
	view.count = 64;
	auto const serial = session.Submit(view, current.Callback());
	provider.ReleaseAll();
	ASSERT_TRUE(started);
	ASSERT_TRUE(current.Wait(64));
	EXPECT_EQ(0, old_view.columns);
	EXPECT_EQ(serial, current.serial);
	// Each 61440-frame block spans two reads. Expanding the viewport
	// must neither restart the first read nor skip the second half.
	EXPECT_EQ((std::vector<int64_t>{0, 32768, 61440, 94208}), provider.ReadStarts());
	EXPECT_EQ(64u * 1920, session.Snapshot().frames_read);
	for (int first : {0, 32}) {
		auto const block = session.TryAcquire(first, 32);
		ASSERT_TRUE(block.waveform);
		EXPECT_EQ(1920, block.waveform->summaries.back().frames);
		EXPECT_EQ(1234 * 1920, block.waveform->pcm16_summaries.back().avg_max_accum);
	}
}

TEST(lagi_audio_display, session_counts_only_completed_waveform_reads_on_cancellation) {
	ScopedTestDeadline deadline("cancelling a multi-read waveform block");
	SequencedBlockingMonoProvider provider;
	AnalysisEvents old_view, current;
	AudioAnalysisSession session(provider, 1);
	session.Submit({.count = 32, .pixel_ms = 100}, old_view.Callback());
	bool const started = provider.WaitForCalls(1);
	session.Submit({.first = 32, .count = 32, .pixel_ms = 10}, current.Callback());
	provider.ReleaseAll();
	ASSERT_TRUE(started);
	ASSERT_TRUE(current.Wait(32));
	EXPECT_EQ(0, old_view.columns);
	EXPECT_EQ((std::vector<int64_t>{0, 30720}), provider.ReadStarts());
	auto const metrics = session.Snapshot();
	EXPECT_EQ(1u, metrics.cancellations);
	EXPECT_EQ(2u, metrics.reads);
	EXPECT_EQ(32768u + 30720u, metrics.frames_read);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
}

TEST(lagi_audio_display, session_streams_both_blocks_of_an_unaligned_waveform_view) {
	RecoverableReadProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.SetBudget(1);
	auto const serial = session.Submit({.first = 31, .count = 2, .pixel_ms = 20}, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	ASSERT_EQ(31, session.PendingPresentation(serial, 31, 1));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(31, 1).status);
	// One waveform handle cannot represent columns from two different bitmaps.
	EXPECT_EQ(AudioAnalysisStatus::Outside, session.TryAcquire(31, 2).status);
	session.Presented(serial, 31);
	ASSERT_TRUE(events.Wait(2));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 1).status);
	EXPECT_EQ(2u, session.Snapshot().reads);
}

TEST(lagi_audio_display, session_reuses_channels_when_only_aggregation_changes) {
	Int16StereoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 1, .spectrum = true, .size = 5, .distance = 5,
		.format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinMaxPower};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	auto maximum = session.TryAcquire(0, 1);
	ASSERT_TRUE(maximum.power[0]);
	view.mix = AudioSpectrumMonoMixMode::PerBinAveragePower;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(2));
	auto average = session.TryAcquire(0, 1);
	ASSERT_TRUE(average.power[0]);
	EXPECT_EQ(2u, session.Snapshot().transforms);
	EXPECT_GT(maximum.power[0][0], average.power[0][0]);
}

TEST(lagi_audio_display, session_minimum_budget_can_deliver_a_complete_multichannel_bitmap) {
	BlockingSpectrumProvider provider;
	provider.Release();
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.SetBudget(1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 20, .spectrum = true,
		.format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	auto block = session.TryAcquire(0, 32, false);
	ASSERT_EQ(AudioAnalysisStatus::Ready, block.status);
	EXPECT_TRUE(block.power.front());
	EXPECT_TRUE(block.power.back());
	auto const metrics = session.Snapshot();
	EXPECT_EQ(64u, metrics.transforms);
	EXPECT_LE(metrics.peak_bytes, metrics.effective_budget);
	EXPECT_GT(metrics.evictions, 0u);
}

TEST(lagi_audio_display, session_streams_a_view_larger_than_the_budget_without_losing_ready_blocks) {
	RecoverableReadProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.SetBudget(1);
	auto const serial = session.Submit({.count = 96, .pixel_ms = 20, .spectrum = true}, events.Callback());
	for (int first = 0; first < 96; first += 32) {
		ASSERT_TRUE(events.Wait(first + 32));
		EXPECT_EQ(first < 64, session.PendingPresentation(serial, first, 32).has_value());
		EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(first, 32).status);
		session.Presented(serial, first);
	}
	auto const metrics = session.Snapshot();
	EXPECT_EQ(96u, metrics.transforms);
	EXPECT_LE(metrics.peak_bytes, metrics.effective_budget);
}

TEST(lagi_audio_display, session_skips_cached_bitmaps_but_can_revisit_them_after_restyle) {
	RecoverableReadProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.SetBudget(1);
	AudioAnalysisRequest view{.first = 32, .count = 64, .pixel_ms = 20, .spectrum = true};
	auto const serial = session.Submit(view, events.Callback(), {true, false});
	ASSERT_TRUE(events.Wait(32));
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(64, 32).status);
	EXPECT_EQ(32U, session.Snapshot().transforms);

	// A new style needs the first bitmap after the original pass finished.
	EXPECT_EQ(AudioAnalysisStatus::Pending, session.TryAcquire(32, 32).status);
	ASSERT_TRUE(events.Wait(64));
	ASSERT_EQ(32, session.PendingPresentation(serial, 32, 32));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	session.Presented(serial, 32);
	ASSERT_TRUE(events.Wait(96));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(64, 32).status);
}

TEST(lagi_audio_display, session_skips_resident_islands_and_reopens_a_restyled_tile) {
	RecoverableReadProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.first = 32, .count = 128, .pixel_ms = 20, .spectrum = true};
	session.Submit(view, events.Callback(), {false, true, false, true});
	ASSERT_TRUE(events.Wait(64));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(96, 32).status);
	EXPECT_EQ(64u, session.Snapshot().transforms);
	EXPECT_EQ(AudioAnalysisStatus::Pending, session.TryAcquire(64, 32).status);
	ASSERT_TRUE(events.Wait(96));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(64, 32).status);
	EXPECT_EQ(96u, session.Snapshot().transforms);
}

TEST(lagi_audio_display, session_revisits_evicted_columns_after_a_mid_read_budget_cut) {
	ScopedTestDeadline deadline("resuming an evicted bitmap after a budget cut");
	SequencedBlockingMonoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	provider.ReleaseThrough(1);
	auto const serial = session.Submit({.count = 96, .pixel_ms = 10}, events.Callback());
	bool const started = provider.WaitForCalls(2);
	session.SetBudget(1);
	provider.ReleaseAll();
	ASSERT_TRUE(started);
	ASSERT_TRUE(events.Wait(64));
	// The first two completions reach the UI together. Only the second is
	// still resident and the worker must wait for it to be painted.
	EXPECT_FALSE(session.PendingPresentation(serial, 0, 32));
	EXPECT_FALSE(session.PendingPresentation(serial - 1, 0, 64));
	ASSERT_EQ(32, session.PendingPresentation(serial, 0, 64));
	EXPECT_EQ(AudioAnalysisStatus::Pending, session.TryAcquire(0, 32).status);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	session.Presented(serial, 32);
	ASSERT_TRUE(events.Wait(96));
	ASSERT_EQ(0, session.PendingPresentation(serial, 0, 32));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 32).status);
	session.Presented(serial, 0);
	ASSERT_TRUE(events.Wait(128));
	session.Presented(serial, 32);
	ASSERT_TRUE(events.Wait(160));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(64, 32).status);
}

TEST(lagi_audio_display, session_releases_inflight_bitmap_when_paint_rewinds_after_a_budget_cut) {
	ScopedTestDeadline deadline("rewinding a bitmap still being built");
	for (int windows : {2, 1}) {
		SCOPED_TRACE(windows);
		SequencedBlockingMonoProvider provider;
		AnalysisEvents events;
		AudioAnalysisSession session(provider, 1);
		// At 96 kHz each 10 ms segment fits in one window.
		// Pause halfway through the second bitmap, before it can be presented.
		// The first tile takes 8 or 16 batches including the padded head.
		auto const reads = 12U * windows;
		provider.ReleaseThrough(reads);
		auto const serial = session.Submit({.count = 64, .pixel_ms = 10.0 * windows, .spectrum = true}, events.Callback());
		bool const started = provider.WaitForCalls(reads + 1);
		session.SetBudget(0);
		auto const status = session.TryAcquire(0, 32).status;
		provider.ReleaseAll();
		ASSERT_TRUE(started);
		ASSERT_EQ(AudioAnalysisStatus::Pending, status);
		ASSERT_TRUE(events.Wait(64));
		ASSERT_EQ(0, session.PendingPresentation(serial, 0, 32));
		ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 32).status);
		session.Presented(serial, 0);
		ASSERT_TRUE(events.Wait(96));
		EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	}
}

TEST(lagi_audio_display, session_prefetch_promotes_only_the_neighboring_centers) {
	ScopedTestDeadline deadline("promoting a pending spectrum neighbor");
	SequencedBlockingMonoProvider provider;
	AnalysisEvents first, next;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 10, .spectrum = true, .prefetch = true};
	// Eight visible batches and one prefetched batch cover four neighbors.
	// Switch views while the fifth neighbor is waiting for the next batch.
	provider.ReleaseThrough(9);
	session.Submit(view, first.Callback());
	bool const promoted = provider.WaitForCalls(10);
	view.first = 32;
	view.prefetch = false;
	session.Submit(view, next.Callback());
	provider.ReleaseAll();
	ASSERT_TRUE(promoted);
	ASSERT_TRUE(next.Wait(32));
	EXPECT_EQ(32, first.columns);
	ASSERT_EQ(16U, provider.ReadStarts().size());
	// The rolling FFT retains the overlapping tail across promotion.
	provider.ExpectContiguousReads(0, 8, 0, 32 * 960);
	provider.ExpectContiguousReads(8, 8, 32 * 960, 64 * 960);
	EXPECT_EQ(64u, session.Snapshot().transforms);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	EXPECT_EQ(5U, session.Snapshot().consumed_prefetch);
}

TEST(lagi_audio_display, session_prefetch_orders_both_neighbors_after_visible_columns) {
	ScopedTestDeadline deadline("prefetching in the requested scroll direction");
	for (int direction : {-1, 1}) {
		SequencedBlockingMonoProvider provider;
		AnalysisEvents visible;
		AudioAnalysisSession session(provider, 1);
		// Each batch supplies four new 960-frame segments plus a partial tail.
		constexpr size_t calls = 3 * 16;
		provider.ReleaseThrough(calls - 1);
		session.Submit({.first = 32, .count = 32, .pixel_ms = 20, .spectrum = true,
			.direction = direction, .prefetch = true}, visible.Callback());
		auto const reached_last = provider.WaitForCalls(calls);
		auto const progress = session.Snapshot();
		provider.ReleaseAll();
		ASSERT_TRUE(reached_last) << "direction=" << direction << " dispatches=" << progress.dispatches
			<< " queued_us=" << progress.queued_us << " transforms=" << progress.transforms
			<< " prefetch_requests=" << progress.prefetch_requests;
		ASSERT_EQ(calls, provider.ReadStarts().size());
		constexpr int tile = 32 * 1920;
		provider.ExpectContiguousReads(0, 16, tile - 64, 2 * tile);
		provider.ExpectContiguousReads(direction < 0 ? 16 : 32, 16, 0, tile);
		// Only forward prefetch can reuse the visible tile's final 64 frames.
		provider.ExpectContiguousReads(direction > 0 ? 16 : 32, 16, (2 * tile) - (direction > 0 ? 0 : 64), 3 * tile);
		session.Stop();
		EXPECT_EQ(32, visible.columns);
		EXPECT_EQ(2u, session.Snapshot().prefetch_requests);
	}
}

TEST(lagi_audio_display, session_does_not_charge_an_incomplete_probe_as_a_hit) {
	ScopedTestDeadline deadline("acquiring a partially ready bitmap");
	SequencedBlockingMonoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	provider.ReleaseThrough(2);
	session.Submit({.count = 32, .pixel_ms = 20, .spectrum = true}, events.Callback());
	bool const started = provider.WaitForCalls(3);
	auto const before = session.Snapshot().hits;
	auto const pending = session.TryAcquire(0, 32);
	auto const after = session.Snapshot().hits;
	provider.ReleaseAll();
	ASSERT_TRUE(started);
	EXPECT_EQ(AudioAnalysisStatus::Pending, pending.status);
	EXPECT_EQ(before, after);
	ASSERT_TRUE(events.Wait(32));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 32).status);
	EXPECT_EQ(after + 32, session.Snapshot().hits);
}

TEST(lagi_audio_display, session_keeps_hot_results_on_cancel_and_isolates_same_path_reopens) {
	AnalysisEvents events;
	std::vector<agi::AudioProvider *> changes;
	AudioSourceSession owner([&](auto *provider, auto const&) { changes.push_back(provider); });
	ASSERT_TRUE(owner.Open(std::make_unique<RecoverableReadProvider>(), "same.wav"));
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 1, .spectrum = true};
	auto *session = owner.Analysis();
	session->Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	auto const first = session->TryAcquire(0, 1).power[0];
	ASSERT_TRUE(first);
	EXPECT_GT(first[1], 0.f);
	EXPECT_FALSE(owner.Open(nullptr, "other.wav"));
	ASSERT_EQ(session, owner.Analysis());
	EXPECT_EQ(first, session->TryAcquire(0, 1).power[0]);
	ASSERT_EQ(1u, changes.size());
	int16_t sample = 0;
	owner.Get()->GetInt16MonoAudioChecked(&sample, 0, 1);
	EXPECT_EQ(PatternMonoProvider::SampleAt(0), sample);
	owner.Close();
	ASSERT_TRUE(owner.Open(std::make_unique<RecoverableReadProvider>(0, true), "same.wav"));
	EXPECT_EQ(2u, owner.Analysis()->Epoch());
	owner.Analysis()->Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(2));
	auto const second = owner.Analysis()->TryAcquire(0, 1).power[0];
	ASSERT_TRUE(second);
	EXPECT_EQ(0.f, second[1]);
	owner.Close();
	EXPECT_GT(first[1], 0.f);
	EXPECT_EQ(4u, changes.size());
}

TEST(lagi_audio_display, session_switches_waiting_views_and_releases_only_the_final_short_block_at_eof) {
	ProgressiveMonoProvider provider(33);
	AnalysisEvents cancelled, events;
	AudioAnalysisSession session(provider, 3);
	session.Submit({.first = 32, .count = 1, .pixel_ms = 1}, cancelled.Callback());
	session.Submit({.count = 33, .pixel_ms = 1}, events.Callback());
	provider.Publish(32);
	session.UpdateDecoded(3, 32);
	ASSERT_TRUE(events.Wait(32));
	EXPECT_EQ(AudioAnalysisStatus::WaitingForDecode, session.TryAcquire(32, 32).status);
	provider.Publish(33);
	session.UpdateDecoded(3, 33);
	ASSERT_TRUE(events.Wait(33));
	auto tail = session.TryAcquire(32, 32);
	ASSERT_TRUE(tail.waveform);
	EXPECT_EQ(PatternMonoProvider::SampleAt(32), tail.waveform->pcm16_summaries.front().peak_min + tail.waveform->pcm16_summaries.front().peak_max);
	EXPECT_EQ(33u, session.Snapshot().frames_read);
	EXPECT_EQ(0, cancelled.columns);
	EXPECT_EQ(0, provider.unread_requests.load());
}

TEST(lagi_audio_display, session_reuses_the_latest_requested_center_after_a_rapid_return) {
	ScopedTestDeadline deadline("returning to an in-flight analysis center");
	BlockingSpectrumProvider provider;
	AnalysisEvents initial, skipped, latest;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 0.25, .spectrum = true};
	session.Submit(view, initial.Callback());
	bool const entered = provider.WaitUntilEntered();
	view.first = 1600;
	session.Submit(view, skipped.Callback());
	view.first = 0;
	auto const serial = session.Submit(view, latest.Callback());
	provider.Release();
	ASSERT_TRUE(entered);
	ASSERT_TRUE(latest.Wait(32));
	EXPECT_EQ(serial, latest.serial);
	EXPECT_EQ(0, initial.columns + skipped.columns);
	// 32 columns from 0 through 372 in steps of 12 select six 64-frame hops.
	EXPECT_EQ(6u, session.Snapshot().transforms);
	auto const before = session.Snapshot().hits;
	auto const block = session.TryAcquire(0, 32, false);
	ASSERT_EQ(AudioAnalysisStatus::Ready, block.status);
	EXPECT_EQ(before, session.Snapshot().hits);
	for (int x = 0; x < 32; ++x) {
		ASSERT_TRUE(block.power[x]);
		if (x) EXPECT_EQ(x * 12 / 64 == (x - 1) * 12 / 64, block.power[x] == block.power[x - 1]);
	}
}

TEST(lagi_audio_display, session_rejects_unrepresentable_column_boundaries) {
	RecoverableReadProvider provider;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = std::numeric_limits<double>::max(), .spectrum = true};
	EXPECT_THROW(session.Submit(view, {}), std::invalid_argument);
	view.pixel_ms = std::numeric_limits<double>::denorm_min();
	EXPECT_THROW(session.Submit(view, {}), std::invalid_argument);
	view.pixel_ms = 1e20;
	view.zoom_factor = 100;
	EXPECT_THROW(session.Submit(view, {}), std::invalid_argument);
	EXPECT_EQ(0, provider.fill_calls);
}

TEST(lagi_audio_display, session_covers_every_burst_in_its_own_spectrum_column) {
	for (int ms : {20, 40, 100}) {
		spectrum_test::BurstProvider provider(ms);
		AnalysisEvents events;
		AudioAnalysisSession session(provider, 1);
		session.Submit({.count = 3 * ms, .pixel_ms = static_cast<double>(ms), .spectrum = true, .zoom_factor = 2000 / ms}, events.Callback());
		ASSERT_TRUE(events.Wait(3 * ms));
		int missed = 0;
		for (int x = 1; x < 3 * ms; x += 3) {
			auto const column = session.TryAcquire(x, 1);
			ASSERT_EQ(AudioAnalysisStatus::Ready, column.status);
			// Each 5 ms burst starts in this column. Bin 85 is nearest to 4 kHz.
			if (column.power[0][85] == 0.f) ++missed;
		}
		EXPECT_EQ(0, missed) << ms << " ms per column";
	}
}

TEST(lagi_audio_display, session_waits_for_the_last_full_window_and_reuses_exact_centers) {
	ProgressiveMonoProvider provider(4000);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 7);
	// [0, 1920) splits into two 960-frame segments. Ties go left to 448 and 1408.
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 1920, .spectrum = true};
	session.Submit(view, events.Callback());
	provider.Publish(1919);
	session.UpdateDecoded(7, 1919);
	EXPECT_EQ(AudioAnalysisStatus::WaitingForDecode, session.TryAcquire(0, 1).status);
	provider.Publish(1920);
	session.UpdateDecoded(7, 1920);
	ASSERT_TRUE(events.Wait(1));
	auto const wide = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, wide.status);
	EXPECT_EQ(2u, session.Snapshot().transforms);
	auto const usage = session.Snapshot();
	EXPECT_GE(usage.peak_bytes, usage.resident_bytes + usage.index_bytes + usage.scratch_bytes);
	view.pixel_ms = 960;
	view.count = 2;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(3));
	auto const halves = session.TryAcquire(0, 2);
	ASSERT_EQ(AudioAnalysisStatus::Ready, halves.status);
	for (int i = 0; i < 512; ++i)
		ASSERT_EQ(std::max(halves.power[0][i], halves.power[1][i]), wide.power[0][i]) << i;
	EXPECT_EQ(2u, session.Snapshot().transforms);
	EXPECT_EQ(0, provider.unread_requests.load());
}

TEST(lagi_audio_display, session_preserves_unaligned_viewport_edges_and_clipped_tail) {
	// Exactly one window starting at 1025 must use center 1537, not 1536.
	PatternMonoProvider provider(2049);
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache reference;
	reference.SetSource(source.get());
	reference.SetResolution(9, 0);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.Submit({.first = 1, .count = 2, .pixel_ms = 1025, .spectrum = true}, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	auto const last = session.TryAcquire(1, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, last.status);
	auto const expected = reference.Get(1537);
	ASSERT_TRUE(expected);
	EXPECT_TRUE(std::equal(expected.get(), expected.get() + 512, last.power[0].get()));
	EXPECT_EQ(AudioAnalysisStatus::Outside, session.TryAcquire(2, 1).status);
	EXPECT_EQ(1u, session.Snapshot().transforms);
}

TEST(lagi_audio_display, session_reuses_subsample_columns_and_pads_a_one_frame_file) {
	PatternMonoProvider provider(1);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.Submit({.count = 5, .pixel_ms = 0.25, .spectrum = true}, events.Callback());
	ASSERT_TRUE(events.Wait(4));
	auto const file = session.TryAcquire(0, 4);
	ASSERT_EQ(AudioAnalysisStatus::Ready, file.status);
	ASSERT_GT(file.power[3][0], 0.f);
	for (int i = 0; i < 3; ++i) EXPECT_EQ(file.power[3], file.power[i]);
	EXPECT_EQ(AudioAnalysisStatus::Outside, session.TryAcquire(4, 1).status);
	EXPECT_EQ(1u, session.Snapshot().transforms);
}

TEST(lagi_audio_display, session_uses_full_window_lookahead_beyond_the_segment_edge) {
	ProgressiveMonoProvider provider(4000);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	// The last midpoint of [0, 1800) rounds to 1344. Its full window ends at 1856.
	session.Submit({.count = 1, .pixel_ms = 1800, .spectrum = true}, events.Callback());
	provider.Publish(1855);
	session.UpdateDecoded(1, 1855);
	EXPECT_EQ(AudioAnalysisStatus::WaitingForDecode, session.TryAcquire(0, 1).status);
	provider.Publish(1856);
	session.UpdateDecoded(1, 1856);
	ASSERT_TRUE(events.Wait(1));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 1).status);
	EXPECT_EQ(0, provider.unread_requests.load());
}

TEST(lagi_audio_display, session_uses_integer_column_edges_on_a_long_fractional_grid) {
	constexpr int first = 1'500'000'000;
	constexpr int64_t base = int64_t{first / 3} * 3074;
	PatternMonoProvider provider(base + 3075, 1537);
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache reference;
	reference.SetSource(source.get());
	reference.SetResolution(9, 0);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.first = first, .count = 4, .pixel_ms = 2000.0 / 3, .spectrum = true, .zoom_factor = 3};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(4));
	auto const block = session.TryAcquire(first, 4);
	ASSERT_EQ(AudioAnalysisStatus::Ready, block.status);
	// Widths 1024, 1025, 1025 and a clipped one-frame tail share this viewport.
	int const centers[][2] = {{512, 512}, {1280, 1792}, {2304, 2816}, {3072, 3072}};
	for (int x = 0; x < 4; ++x) {
		auto const a = reference.Get(base + centers[x][0]);
		auto const b = reference.Get(base + centers[x][1]);
		ASSERT_TRUE(a && b);
		for (int bin = 0; bin < 512; ++bin)
			ASSERT_EQ(std::max(a[bin], b[bin]), block.power[x][bin]) << x << ", " << bin;
	}
	EXPECT_EQ(6u, session.Snapshot().transforms);
	view.first += 1;
	view.count = 2;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(6));
	auto const split = session.TryAcquire(first + 1, 2);
	ASSERT_EQ(AudioAnalysisStatus::Ready, split.status);
	EXPECT_EQ(block.power[1], split.power[0]);
	EXPECT_EQ(block.power[2], split.power[1]);
	EXPECT_EQ(AudioAnalysisStatus::Outside, session.TryAcquire(first + 4, 1).status);
}

TEST(lagi_audio_display, session_keeps_reduced_columns_when_only_intermediate_frames_exceed_budget) {
	CountingStereoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	// Room for both completed bitmaps and scratch, but not all 320 stereo windows.
	session.SetBudget(256u << 10);
	AudioAnalysisRequest view{.count = 64, .pixel_ms = 100, .spectrum = true, .format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower};
	auto const serial = session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 32).status);
	session.Presented(serial, 0);
	ASSERT_TRUE(events.Wait(64));
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(32, 32).status);
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 32, false).status);
	auto const stats = session.Snapshot();
	EXPECT_GT(stats.evictions, 0u);
	EXPECT_LE(stats.peak_bytes, stats.budget);
	EXPECT_EQ(640u, stats.transforms);
}

TEST(lagi_audio_display, session_finishes_a_distant_spectrum_view_without_waiting_between_resident_tiles) {
	CountingStereoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	// Two finished tiles fit together with scratch, but the individual
	// channel windows for even one tile would exceed the budget.
	session.SetBudget(256U << 10);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = 100, .spectrum = true,
		.format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	view.first = 128;
	view.count = 64;
	auto const serial = session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(64));
	ASSERT_FALSE(session.PendingPresentation(serial, 128, 32));
	ASSERT_TRUE(events.Wait(96));
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(128, 32).status);
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(160, 32).status);
	auto const stats = session.Snapshot();
	EXPECT_EQ(96U * 5 * 2, stats.transforms);
	EXPECT_LE(stats.peak_bytes, stats.budget);
}

namespace {
void CheckDistantSpectrum(AudioSpectrumMonoMixMode mix, double pixel_ms) {
	CountingStereoProvider provider;
	AnalysisEvents events;
	AnalysisEvents reference_events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisSession reference(provider, 2);
	session.SetBudget(0);
	AudioAnalysisRequest view{.count = 32, .pixel_ms = pixel_ms, .spectrum = true,
		.format = AudioSpectrumInputFormat::Float32, .mix = mix};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	view.first = 128;
	reference.Submit(view, reference_events.Callback());
	ASSERT_TRUE(reference_events.Wait(32));
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(64));
	auto const stats = session.Snapshot();
	EXPECT_LE(stats.peak_bytes, stats.effective_budget);
	auto const expected = reference.TryAcquire(view.first, view.count);
	auto const actual = session.TryAcquire(view.first, view.count);
	ASSERT_EQ(AudioAnalysisStatus::Ready, expected.status);
	ASSERT_EQ(AudioAnalysisStatus::Ready, actual.status);
	for (int x = 0; x < view.count; ++x) {
		EXPECT_TRUE(std::equal(expected.power[x].get(), expected.power[x].get() + (1U << view.size),
			actual.power[x].get())) << x;
	}
}
}

TEST(lagi_audio_display, distant_spectrum_columns_match_cached_centers_across_all_mix_modes) {
	for (auto mix : {AudioSpectrumMonoMixMode::MonoAverage, AudioSpectrumMonoMixMode::PerBinMaxPower,
		AudioSpectrumMonoMixMode::PerBinAveragePower}) {
		for (double pixel_ms : {10., 100.}) {
			SCOPED_TRACE(testing::Message() << static_cast<int>(mix) << " at " << pixel_ms);
			CheckDistantSpectrum(mix, pixel_ms);
		}
	}
}

namespace {
void CheckBatchedSpectrum(AudioSpectrumInputFormat format, bool floating) {
	ChunkTrackingMonoProvider provider(floating);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	// Each column spans 960 frames. Only the first window needs left padding.
	session.Submit({.count = 32, .pixel_ms = 10, .spectrum = true, .format = format}, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	auto const tile = session.TryAcquire(0, 32);
	ASSERT_EQ(AudioAnalysisStatus::Ready, tile.status);
	EXPECT_LT(provider.fill_calls.load(), 32);
	EXPECT_LE(provider.max_frames_requested.load(), floating ? 2048 : 4096);
	for (int i = 0; i < 32; ++i) {
		float const dc = (i == 0 ? 960.F : 1024.F) * (1234.F / 32768.F);
		EXPECT_NEAR(dc * dc, tile.power[i][0], 0.001F) << i;
	}
}
}

TEST(lagi_audio_display, session_batches_mono_spectrum_reads_without_changing_window_power) {
	CheckBatchedSpectrum(AudioSpectrumInputFormat::Int16Mono, false);
	CheckBatchedSpectrum(AudioSpectrumInputFormat::Float32, false);
	CheckBatchedSpectrum(AudioSpectrumInputFormat::Float32, true);
}

TEST(lagi_audio_display, session_shares_interleaved_samples_across_channels_and_overlapping_windows) {
	CountingStereoProvider provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 100, .spectrum = true, .format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	auto const average = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, average.status);
	EXPECT_EQ(10u, session.Snapshot().transforms);
	EXPECT_LT(provider.fill_calls, 5);
	EXPECT_EQ(4800, provider.frames_read);
	int const reads = provider.fill_calls;
	view.mix = AudioSpectrumMonoMixMode::PerBinMaxPower;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(2));
	auto const maximum = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, maximum.status);
	EXPECT_GT(maximum.power[0][0], average.power[0][0]);
	EXPECT_EQ(reads, provider.fill_calls);
	EXPECT_EQ(10u, session.Snapshot().transforms);
}

TEST(lagi_audio_display, session_waits_for_stereo_and_retries_a_failed_batch_without_publishing_partial_power) {
	struct ProgressiveStereo final : agi::AudioProvider {
		mutable int failures = 2;
		mutable int64_t last = 0;
		ProgressiveStereo() {
			channels = 2;
			num_samples = 9600;
			decoded_samples = 4799;
			sample_rate = 48000;
			bytes_per_sample = sizeof(int16_t);
			float_samples = false;
		}
		void Publish() { decoded_samples = 4800; }
		void FillBuffer(void *buf, int64_t start, int64_t count) const override {
			last = std::max(last, start + count);
			auto *out = static_cast<int16_t *>(buf);
			std::fill_n(out, 2 * count, int16_t{0});
			if (start >= 4800 || start + count < 4800) return;
			if (failures) {
				--failures;
				out[0] = 32767;
				throw agi::AudioDecodeError("partial stereo read");
			}
			out[2 * (4799 - start)] = 16384;
		}
	} provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.Submit({.count = 1, .pixel_ms = 100, .spectrum = true, .format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower}, events.Callback());
	ASSERT_EQ(AudioAnalysisStatus::WaitingForDecode, session.TryAcquire(0, 1).status);
	session.SetBudget(0);
	provider.Publish();
	session.UpdateDecoded(1, 4800);
	ASSERT_TRUE(events.Wait(1));
	auto const failed = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Failed, failed.status);
	EXPECT_TRUE(failed.error);
	EXPECT_FALSE(failed.power.front());
	EXPECT_EQ(AudioAnalysisStatus::Pending, session.TryAcquire(0, 1).status);
	ASSERT_TRUE(events.Wait(2));
	auto const block = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Ready, block.status);
	// A half-scale impulse in just the left channel has mean power 1/8 in every bin.
	for (int bin = 0; bin < 512; ++bin)
		ASSERT_NEAR(0.125f, block.power[0][bin], 1e-6f) << bin;
	EXPECT_EQ(4800, provider.last);
}

TEST(lagi_audio_display, session_replaces_an_inflight_view_and_streams_after_a_budget_cut) {
	ScopedTestDeadline deadline("replacing a stereo analysis batch");
	BlockingSpectrumProvider provider;
	AnalysisEvents previous, current;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 64, .pixel_ms = 100, .spectrum = true, .format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinMaxPower};
	session.Submit(view, previous.Callback());
	bool const started = provider.WaitUntilEntered();
	session.SetBudget(0);
	view.first = 96;
	auto const serial = session.Submit(view, current.Callback());
	provider.Release();
	ASSERT_TRUE(started);
	ASSERT_TRUE(current.Wait(32));
	EXPECT_EQ(serial, current.serial);
	EXPECT_EQ(0, previous.columns);
	EXPECT_EQ(AudioAnalysisStatus::Pending, session.TryAcquire(0, 1, false).status);
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(96, 32).status);
	session.Presented(serial, 96);
	ASSERT_TRUE(current.Wait(64));
	ASSERT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(128, 32).status);
	auto const stats = session.Snapshot();
	EXPECT_GT(stats.cancellations, 0u);
	EXPECT_LE(stats.peak_bytes, stats.effective_budget);
}

TEST(lagi_audio_display, session_keeps_silent_channels_in_each_window_before_taking_the_peak) {
	struct AlternatingChannels final : agi::AudioProvider {
		AlternatingChannels() {
			channels = 2;
			num_samples = 65536;
			decoded_samples = num_samples;
			sample_rate = 1000;
			bytes_per_sample = sizeof(float);
			float_samples = true;
		}
		void FillBuffer(void *buf, int64_t start, int64_t count) const override {
			auto *out = static_cast<float *>(buf);
			for (int64_t i = 0; i < count; ++i) {
				bool const left = ((start + i) / 1024) % 2 == 0;
				*out++ = left ? 0.5f : 0.f;
				*out++ = left ? 0.f : 0.5f;
			}
		}
	} provider;
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	session.SetBudget(1);
	session.Submit({.count = 32, .pixel_ms = 2048, .spectrum = true, .format = AudioSpectrumInputFormat::Float32,
		.mix = AudioSpectrumMonoMixMode::PerBinAveragePower}, events.Callback());
	ASSERT_TRUE(events.Wait(32));
	auto const bitmap = session.TryAcquire(0, 32);
	ASSERT_EQ(AudioAnalysisStatus::Ready, bitmap.status);
	for (auto const& column : bitmap.power)
		EXPECT_FLOAT_EQ(131072.f, column[0]);
	EXPECT_EQ(128u, session.Snapshot().transforms);
	EXPECT_LE(session.Snapshot().peak_bytes, session.Snapshot().effective_budget);
}

TEST(lagi_audio_display, session_matches_q0_at_fractional_hops_and_split_viewports) {
	RecoverableReadProvider provider;
	auto source = CreateInt16MonoAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache reference;
	reference.SetSource(source.get());
	reference.SetResolution(9, 6);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	constexpr double pixel_ms = 2000.0 / 275;
	constexpr double step = pixel_ms * 48000 / 1000;
	// Q0 truncated the legacy floating point product at column 11. The
	// rational waveform boundary is 3840, a different 64-sample FFT hop.
	ASSERT_EQ(3839, static_cast<int>(11 * step));
	AudioAnalysisRequest view{.first = 7, .count = 48, .pixel_ms = pixel_ms, .spectrum = true, .zoom_factor = 275};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(48));
	auto check = [&](int first, int count) {
		auto const columns = session.TryAcquire(first, count);
		ASSERT_EQ(AudioAnalysisStatus::Ready, columns.status);
		for (int x = 0; x < count; ++x) {
			auto const hop = static_cast<size_t>((first + x) * step) / 64;
			auto const expected = reference.Get(hop);
			ASSERT_TRUE(expected);
			ASSERT_TRUE(columns.power[x]);
			EXPECT_TRUE(std::equal(expected.get(), expected.get() + 512, columns.power[x].get())) << first + x;
		}
	};
	check(7, 25);
	check(32, 23);
	view.first = 11;
	view.count = 32;
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(80));
	check(11, 32);
	EXPECT_EQ(48u, session.Snapshot().transforms);
}

TEST(lagi_audio_display, session_grid_is_exact_for_long_fractional_and_zero_width_columns) {
	AudioColumnGrid grid{.numerator = 88200, .denominator = 125};
	EXPECT_EQ(1411, grid.Boundary(2));
	EXPECT_EQ(22579, grid.Boundary(32));
	EXPECT_EQ(7056000000000LL, grid.Boundary(10000000000ULL));
	EXPECT_FALSE(grid.Boundary(std::numeric_limits<uint64_t>::max()));
	EXPECT_EQ(0, (AudioColumnGrid{1, 2}).Boundary(1));
	EXPECT_FALSE((AudioColumnGrid{1, 0}).Boundary(0));
}

TEST(lagi_audio_display, session_reports_failed_reads_and_retries_only_on_demand) {
	RecoverableReadProvider provider(2);
	AnalysisEvents events;
	AudioAnalysisSession session(provider, 1);
	AudioAnalysisRequest view{.count = 1, .pixel_ms = 20, .spectrum = true};
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(1));
	auto failed = session.TryAcquire(0, 1);
	ASSERT_EQ(AudioAnalysisStatus::Failed, failed.status);
	ASSERT_TRUE(failed.error);
	EXPECT_THROW(std::rethrow_exception(failed.error), agi::AudioDecodeError);
	EXPECT_EQ(2, provider.fill_calls.load());
	session.Submit(view, events.Callback());
	ASSERT_TRUE(events.Wait(2));
	EXPECT_EQ(AudioAnalysisStatus::Ready, session.TryAcquire(0, 1).status);
	EXPECT_EQ(3, provider.fill_calls.load());
}

TEST(lagi_audio_display, spectrum_analysis_cache_reuses_hot_block) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	auto first = cache.Get(0);
	int calls_after_first = provider.fill_calls;
	auto second = cache.Get(0);

	EXPECT_GT(calls_after_first, 0);
	EXPECT_EQ(calls_after_first, provider.fill_calls);
	EXPECT_EQ(first[0], second[0]);
}

TEST(lagi_audio_display, spectrum_analysis_cache_does_not_build_adjacent_blocks_implicitly) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Get(0);
	const int calls_after_first = provider.fill_calls;
	EXPECT_EQ(nullptr, cache.GetIfReady(1));
	cache.Get(1);

	EXPECT_EQ(1, calls_after_first);
	EXPECT_GT(provider.fill_calls, calls_after_first);
}

TEST(lagi_audio_display, spectrum_analysis_cache_metrics_count_hits_and_misses) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Get(0);
	cache.Get(0);
	auto metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.cache_misses);
	EXPECT_EQ(1u, metrics.cache_hits);
	EXPECT_EQ(1u, metrics.visible_builds);
}

TEST(lagi_audio_display, spectrum_analysis_cache_bounds_repeated_lru_touches) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);

	auto const first = cache.Get(0);
	ASSERT_TRUE(first);
	for (size_t i = 0; i < 4096; ++i)
		ASSERT_EQ(first, cache.Get(0));

	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(4096u, metrics.cache_hits);
	EXPECT_EQ(1u, metrics.cache_entries);
	EXPECT_EQ(1u, metrics.cache_touch_entries);
	EXPECT_EQ(0u, metrics.evictions);
}

TEST(lagi_audio_display, spectrum_analysis_cache_preserves_lru_across_evictions) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);
	constexpr size_t block_bytes = 512 * sizeof(float);
	cache.Age(3 * block_bytes);
	cache.Prefetch(0, 2);
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 3));

	for (size_t i = 0; i < 4096; ++i)
		ASSERT_TRUE(cache.Get(0));
	// A read-only lookup must leave block 1 as the oldest.
	auto const borrowed = cache.GetIfReady(1);
	ASSERT_TRUE(borrowed);
	auto const first_bin = borrowed[0];
	ASSERT_TRUE(cache.Get(3));
	EXPECT_FALSE(cache.GetIfReady(1));
	EXPECT_TRUE(cache.GetIfReady(0));
	EXPECT_EQ(3u, cache.GetMetricsSnapshot().cache_touch_entries);

	ASSERT_TRUE(cache.Get(2));
	ASSERT_TRUE(cache.Get(1));
	EXPECT_FALSE(cache.GetIfReady(0));
	EXPECT_TRUE(cache.AreBlocksReady(1, 3));
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(2u, metrics.evictions);
	EXPECT_EQ(3u, metrics.cache_entries);
	EXPECT_EQ(3u, metrics.cache_touch_entries);

	cache.Age(block_bytes);
	EXPECT_TRUE(cache.GetIfReady(1));
	EXPECT_EQ(1u, cache.GetMetricsSnapshot().cache_touch_entries);
	cache.Age(0);
	EXPECT_EQ(0u, cache.GetMetricsSnapshot().cache_touch_entries);
	EXPECT_EQ(first_bin, borrowed[0]);
}

TEST(lagi_audio_display, spectrum_analysis_cache_resolution_change_still_keeps_one_block) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(5, 5);
	cache.Age(sizeof(float) * (size_t(1) << 5));

	cache.SetResolution(9, 7);
	auto block = cache.Get(0);

	ASSERT_NE(nullptr, block);
	EXPECT_TRUE(std::isfinite(block[0]));
}

TEST(lagi_audio_display, spectrum_analysis_cache_prefetch_builds_and_visible_get_hits) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Prefetch(300, 301);
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 2));
	ASSERT_TRUE(cache.AreBlocksReady(300, 301));
	auto const calls_after_prefetch = provider.fill_calls;
	auto block = cache.Get(300);
	ASSERT_NE(nullptr, block);
	EXPECT_EQ(calls_after_prefetch, provider.fill_calls);
	auto metrics = cache.GetMetricsSnapshot();
	EXPECT_GE(metrics.prefetch_requests, 1u);
	EXPECT_EQ(2u, metrics.prefetch_builds);
	EXPECT_EQ(0u, metrics.visible_builds);
	EXPECT_GE(metrics.cache_hits, 1u);
}

TEST(lagi_audio_display, spectrum_analysis_cache_prefetch_notifies_after_publish) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);
	std::atomic<int> ready_callbacks { 0 };
	cache.SetReadyCallback([&] { ++ready_callbacks; });

	EXPECT_EQ(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(0, provider.fill_calls);
	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 1));
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (ready_callbacks.load() == 0 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	auto block = cache.GetIfReady(0);
	ASSERT_NE(nullptr, block);
	EXPECT_GT(provider.fill_calls, 0);
	EXPECT_EQ(1, ready_callbacks.load());
}

TEST(lagi_audio_display, spectrum_analysis_cache_get_if_ready_does_not_mutate_metrics) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Get(0);
	auto const before = cache.GetMetricsSnapshot();
	EXPECT_NE(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(nullptr, cache.GetIfReady(300));
	auto const after = cache.GetMetricsSnapshot();

	EXPECT_EQ(before.cache_hits, after.cache_hits);
	EXPECT_EQ(before.cache_misses, after.cache_misses);
}

TEST(lagi_audio_display, spectrum_analysis_cache_stays_finite_with_prefetch_interleaving) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	for (size_t i = 0; i < 32; ++i) {
		cache.Prefetch(i + 1, i + 4);
		auto block = cache.Get(i);
		for (size_t b = 0; b < 32; ++b) {
			EXPECT_TRUE(std::isfinite(block[b]));
		}
	}
}

TEST(lagi_audio_display, spectrum_analysis_cache_handle_survives_lru_eviction) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(5, 5);
	cache.Age(sizeof(float) * (size_t(1) << 5));

	auto first = cache.Get(0);
	ASSERT_NE(nullptr, first);
	auto const first_value = first[0];
	ASSERT_NE(nullptr, cache.Get(1));
	EXPECT_EQ(nullptr, cache.GetIfReady(0));
	EXPECT_TRUE(std::isfinite(first[0]));
	EXPECT_EQ(first_value, first[0]);
}

TEST(lagi_audio_display, spectrum_analysis_cache_prefetch_caps_sparse_range_at_both_edges) {
	CountingStereoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);
	cache.SetPrefetchBuildMaxBlocks(4);

	cache.Prefetch(10, 300);
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 4));
	EXPECT_NE(nullptr, cache.GetIfReady(10));
	EXPECT_NE(nullptr, cache.GetIfReady(11));
	EXPECT_EQ(nullptr, cache.GetIfReady(12));
	EXPECT_EQ(nullptr, cache.GetIfReady(298));
	EXPECT_NE(nullptr, cache.GetIfReady(299));
	EXPECT_NE(nullptr, cache.GetIfReady(300));
	EXPECT_EQ(4u, cache.GetMetricsSnapshot().prefetch_builds);
}

TEST(lagi_audio_display, spectrum_analysis_cache_recovers_failed_read_before_returning_power) {
	RecoverableReadProvider provider(1);
	RecoverableReadProvider reference;
	auto source = CreateAudioDisplaySource(&provider);
	auto reference_source = CreateAudioDisplaySource(&reference);
	AudioSpectrumAnalysisCache cache;
	AudioSpectrumAnalysisCache reference_cache;
	cache.SetSource(source.get());
	reference_cache.SetSource(reference_source.get());
	cache.SetResolution(9, 7);
	reference_cache.SetResolution(9, 7);

	auto recovered = cache.Get(5);
	auto expected = reference_cache.Get(5);
	ASSERT_NE(nullptr, recovered);
	ASSERT_NE(nullptr, expected);
	EXPECT_EQ(2, provider.fill_calls.load());
	for (size_t bin = 0; bin < (size_t{1} << 9); ++bin)
		EXPECT_EQ(expected[bin], recovered[bin]) << "bin " << bin;
	EXPECT_EQ(recovered, cache.GetIfReady(5));
	EXPECT_EQ(recovered, cache.Get(5));
	EXPECT_EQ(2, provider.fill_calls.load());
}

TEST(lagi_audio_display, spectrum_analysis_cache_failed_prefetch_does_not_publish_partial_audio) {
	RecoverableReadProvider provider(2);
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);

	cache.Prefetch(5, 5);
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (cache.GetMetricsSnapshot().prefetch_busy_skips == 0 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	ASSERT_EQ(1u, cache.GetMetricsSnapshot().prefetch_busy_skips);
	EXPECT_EQ(2, provider.fill_calls.load());
	EXPECT_EQ(nullptr, cache.GetIfReady(5));
	EXPECT_EQ(0u, cache.GetMetricsSnapshot().prefetch_builds);

	RecoverableReadProvider reference;
	auto reference_source = CreateAudioDisplaySource(&reference);
	AudioSpectrumAnalysisCache reference_cache;
	reference_cache.SetSource(reference_source.get());
	reference_cache.SetResolution(9, 7);
	auto recovered = cache.Get(5);
	auto expected = reference_cache.Get(5);
	ASSERT_NE(nullptr, recovered);
	ASSERT_NE(nullptr, expected);
	EXPECT_EQ(3, provider.fill_calls.load());
	for (size_t bin = 0; bin < (size_t{1} << 9); ++bin)
		EXPECT_EQ(expected[bin], recovered[bin]) << "bin " << bin;
}

TEST(lagi_audio_display, spectrum_analysis_cache_caches_genuine_silence_on_first_read) {
	RecoverableReadProvider provider(0, true);
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);

	auto first = cache.Get(5);
	ASSERT_NE(nullptr, first);
	EXPECT_EQ(1, provider.fill_calls.load());
	for (size_t bin = 0; bin < (size_t{1} << 9); ++bin)
		EXPECT_EQ(0.f, first[bin]);
	EXPECT_EQ(first, cache.GetIfReady(5));
	EXPECT_EQ(first, cache.Get(5));
	EXPECT_EQ(1, provider.fill_calls.load());
}

TEST(lagi_audio_display, spectrum_analysis_cache_failed_rolling_tail_reloads_entire_window) {
	RecoverableReadProvider provider;
	RecoverableReadProvider reference;
	auto source = CreateAudioDisplaySource(&provider);
	auto reference_source = CreateAudioDisplaySource(&reference);
	AudioSpectrumAnalysisCache cache;
	AudioSpectrumAnalysisCache reference_cache;
	cache.SetSource(source.get());
	reference_cache.SetSource(reference_source.get());
	cache.SetResolution(9, 7);
	reference_cache.SetResolution(9, 7);
	auto previous = cache.Get(5);
	ASSERT_NE(nullptr, previous);

	provider.failures_remaining = 2;
	EXPECT_THROW(cache.Get(6), agi::AudioDecodeError);
	EXPECT_EQ(128, provider.last_read_count.load());
	EXPECT_EQ(nullptr, cache.GetIfReady(6));
	EXPECT_EQ(previous, cache.GetIfReady(5));

	auto recovered = cache.Get(6);
	auto expected = reference_cache.Get(6);
	ASSERT_NE(nullptr, recovered);
	ASSERT_NE(nullptr, expected);
	EXPECT_EQ(1024, provider.last_read_count.load());
	EXPECT_EQ(4, provider.fill_calls.load());
	for (size_t bin = 0; bin < (size_t{1} << 9); ++bin)
		EXPECT_EQ(expected[bin], recovered[bin]) << "bin " << bin;
}
TEST(lagi_audio_display, spectrum_analysis_cache_visible_get_shares_inflight_prefetch_build) {
	ScopedTestDeadline deadline("spectrum visible/prefetch shared build");
	BlockingSpectrumProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	auto visible = std::async(std::launch::async, [&] { return cache.Get(0); });
	if (!WaitForVisibleLockContention(cache)) {
		provider.Release();
		EXPECT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
		FAIL() << "visible spectrum miss did not register build-lock contention";
	}
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	provider.Release();
	ASSERT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
	EXPECT_NE(nullptr, visible.get());
	EXPECT_EQ(1, provider.fill_calls.load());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_GE(metrics.visible_lock_contention, 1u);
	EXPECT_GE(metrics.cache_hits, 1u);
}

TEST(lagi_audio_display, spectrum_analysis_cache_visible_miss_preempts_remaining_prefetch_batch) {
	ScopedTestDeadline deadline("spectrum visible cross-block preemption");
	SequencedBlockingMonoProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	std::promise<void> prefetch_finished;
	auto finished = prefetch_finished.get_future();
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);
	cache.SetReadyCallback([&] { prefetch_finished.set_value(); });
	std::future<AudioSpectrumAnalysisCache::BlockHandle> visible;
	auto release = agi::make_scope_exit([&] { provider.ReleaseAll(); });

	cache.Prefetch(10, 13);
	ASSERT_TRUE(provider.WaitForCalls(1));
	visible = std::async(std::launch::async, [&] { return cache.Get(13); });
	ASSERT_TRUE(WaitForVisibleLockContention(cache));
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	provider.ReleaseThrough(1);
	ASSERT_TRUE(provider.WaitForCalls(2));
	EXPECT_EQ((std::vector<int64_t>{768, 1152}), provider.ReadStarts());
	ASSERT_EQ(std::future_status::ready, finished.wait_for(std::chrono::seconds(2)));
	EXPECT_EQ(std::future_status::timeout, visible.wait_for(std::chrono::milliseconds(0)));
	EXPECT_NE(nullptr, cache.GetIfReady(10));
	EXPECT_EQ(nullptr, cache.GetIfReady(11));
	EXPECT_EQ(nullptr, cache.GetIfReady(12));
	EXPECT_EQ(nullptr, cache.GetIfReady(13));
	auto const pending = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, pending.prefetch_builds);
	EXPECT_EQ(0u, pending.visible_builds);
	EXPECT_EQ(1u, pending.prefetch_busy_skips);

	provider.ReleaseAll();
	ASSERT_EQ(std::future_status::ready, visible.wait_for(std::chrono::seconds(2)));
	EXPECT_NE(nullptr, visible.get());
	EXPECT_EQ((std::vector<int64_t>{768, 1152}), provider.ReadStarts());
	EXPECT_NE(nullptr, cache.GetIfReady(10));
	EXPECT_NE(nullptr, cache.GetIfReady(13));
	EXPECT_EQ(nullptr, cache.GetIfReady(11));
	EXPECT_EQ(nullptr, cache.GetIfReady(12));
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_EQ(1u, metrics.visible_builds);
	EXPECT_EQ(1u, metrics.prefetch_busy_skips);
}
TEST(lagi_audio_display, spectrum_analysis_cache_latest_range_drops_obsolete_result) {
	ScopedTestDeadline deadline("spectrum latest-range cancellation");
	BlockingSpectrumProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	cache.Prefetch(100, 100);
	provider.Release();
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 1));
	EXPECT_EQ(nullptr, cache.GetIfReady(0));
	EXPECT_NE(nullptr, cache.GetIfReady(100));
	EXPECT_EQ(2, provider.fill_calls.load());
	auto const metrics = cache.GetMetricsSnapshot();
	EXPECT_EQ(1u, metrics.prefetch_builds);
	EXPECT_GE(metrics.stale_drops, 1u);
}

TEST(lagi_audio_display, spectrum_analysis_cache_nonzero_age_does_not_wait_for_inflight_prefetch) {
	ScopedTestDeadline deadline("spectrum nonzero cache aging");
	BlockingSpectrumProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetResolution(9, 7);

	cache.Prefetch(0, 0);
	ASSERT_TRUE(WaitForBlockingProvider(provider));
	auto age = std::async(std::launch::async, [&] { cache.Age(1); });
	if (age.wait_for(std::chrono::seconds(2)) != std::future_status::ready) {
		provider.Release();
		FAIL() << "nonzero spectrum cache aging waited for the in-flight provider read";
	}
	age.get();
	auto const block_bytes = sizeof(float) * (size_t{1} << 9);
	EXPECT_EQ(block_bytes, cache.GetMetricsSnapshot().cache_budget_bytes);
	EXPECT_EQ(0u, cache.GetMetricsSnapshot().prefetch_builds);
	provider.Release();
	ASSERT_TRUE(WaitForSpectrumPrefetchBuilds(cache, 1));
	EXPECT_NE(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(block_bytes, cache.GetMetricsSnapshot().cache_bytes);
}

TEST(lagi_audio_display, spectrum_analysis_cache_provider_detach_drops_inflight_prefetch) {
	ScopedTestDeadline deadline("spectrum provider detach");
	BlockingSpectrumProvider provider;
	auto source = CreateAudioDisplaySource(&provider);
	AudioSpectrumAnalysisCache cache;
	cache.SetSource(source.get());
	cache.SetMixPolicy(AudioMixPolicy::MonoAverage);
	cache.SetResolution(9, 7);

	using Clock = std::chrono::steady_clock;
	auto const start = Clock::now();
	cache.Prefetch(0, 0);
	auto const waiting = Clock::now();
	ASSERT_TRUE(WaitForBlockingProvider(provider))
		<< "prefetch: " << (waiting - start) << ", wait: " << (Clock::now() - waiting)
		<< ", requests: " << cache.GetMetricsSnapshot().prefetch_requests
		<< ", hints: " << provider.hint_calls.load() << ", reads: " << provider.fill_calls.load();
	auto detach = std::async(std::launch::async, [&] {
		cache.SetSource(nullptr);
	});
	EXPECT_EQ(std::future_status::timeout, detach.wait_for(std::chrono::milliseconds(50)));
	provider.Release();
	ASSERT_EQ(std::future_status::ready, detach.wait_for(std::chrono::seconds(2)));
	detach.get();
	source.reset();
	EXPECT_EQ(nullptr, cache.GetIfReady(0));
	EXPECT_EQ(0u, cache.GetMetricsSnapshot().prefetch_builds);
	EXPECT_GE(cache.GetMetricsSnapshot().stale_drops, 1u);
}

TEST(lagi_audio_display, load_refresh_clips_new_columns_at_both_edges_and_at_eof) {
	using Planner = AudioDisplayInvalidationPlanner;
	EXPECT_EQ((Planner::Rect{ .x = 0, .y = 8, .width = 28, .height = 64 }), Planner::LoadDirtyRect(96, 128, 100, 100, 8, 64));
	EXPECT_EQ((Planner::Rect{ .x = 92, .y = 8, .width = 8, .height = 64 }), Planner::LoadDirtyRect(192, 224, 100, 100, 8, 64));
	EXPECT_EQ((Planner::Rect{ .x = 32, .y = 8, .width = 1, .height = 64 }), Planner::LoadDirtyRect(32, 33, 0, 100, 8, 64));
	EXPECT_TRUE(Planner::LoadDirtyRect(32, 33, 0, 100, 8, 0).IsEmpty());
}

TEST(lagi_audio_display, load_refresh_requires_new_visible_columns) {
	auto visible = [](int before, int after, int left, int width) {
		return !AudioDisplayInvalidationPlanner::LoadDirtyRect(before, after, left, width, 0, 1).IsEmpty();
	};

	EXPECT_FALSE(visible(3000, 3100, 0, 1000));
	EXPECT_FALSE(visible(0, 32, 64, 96));
	EXPECT_FALSE(visible(32, 64, 64, 96));
	EXPECT_FALSE(visible(160, 192, 64, 96));
	EXPECT_FALSE(visible(96, 96, 64, 96));
	EXPECT_FALSE(visible(128, 96, 64, 96));
	EXPECT_FALSE(visible(32, 96, 64, 0));

	EXPECT_TRUE(visible(32, 65, 64, 96));
	EXPECT_TRUE(visible(159, 192, 64, 96));
	EXPECT_TRUE(visible(32, 192, 64, 96));
}

TEST(lagi_audio_display, load_refresh_uses_current_zoom_and_waits_for_spectrum_and_tail) {
	struct Stage {
		int64_t decoded;
		double pixel_ms;
		int scroll_left;
		bool refresh;
	};
	constexpr Stage stages[] = {
		// Column 31 needs the FFT centered at sample 512 plus its right half-window.
		{.decoded = 1023, .pixel_ms = 20.0, .scroll_left = 0, .refresh = false},
		{.decoded = 1024, .pixel_ms = 20.0, .scroll_left = 0, .refresh = true},
		{.decoded = 1024, .pixel_ms = 20.0, .scroll_left = 32, .refresh = false},
		// At twice the zoom the same samples already cover two tiles.
		{.decoded = 1025, .pixel_ms = 10.0, .scroll_left = 32, .refresh = false},
		{.decoded = 1663, .pixel_ms = 10.0, .scroll_left = 96, .refresh = false},
		{.decoded = 1664, .pixel_ms = 10.0, .scroll_left = 96, .refresh = true},
		// Only the final eight columns are in view.
		{.decoded = 1999, .pixel_ms = 10.0, .scroll_left = 192, .refresh = false},
		{.decoded = 2000, .pixel_ms = 10.0, .scroll_left = 192, .refresh = true},
	};
	ProgressiveMonoProvider provider(2000);
	for (auto const& stage : stages) {
		SCOPED_TRACE(stage.decoded);
		auto ready = [&] {
			return GetAudioDisplayRenderLength(0, 256, provider.GetNumSamples(), provider.GetDecodedSamples(),
				provider.GetSampleRate(), stage.pixel_ms, 32, 512, 128);
		};
		int const previous = ready();
		provider.Publish(stage.decoded);
		EXPECT_EQ(stage.refresh, !AudioDisplayInvalidationPlanner::LoadDirtyRect(previous, ready(), stage.scroll_left, 8, 0, 1).IsEmpty());
	}
}

TEST(lagi_audio_display, track_cursor_overlay_refresh_policy_handles_same_pixel_updates) {
	EXPECT_FALSE(AudioDisplayInvalidationPlanner::ShouldRefreshTrackCursor(-1, -1));
	EXPECT_TRUE(AudioDisplayInvalidationPlanner::ShouldRefreshTrackCursor(-1, 120));
	EXPECT_TRUE(AudioDisplayInvalidationPlanner::ShouldRefreshTrackCursor(120, -1));
	EXPECT_FALSE(AudioDisplayInvalidationPlanner::ShouldRefreshTrackCursor(120, 120));
	EXPECT_TRUE(AudioDisplayInvalidationPlanner::ShouldRefreshTrackCursor(120, 121));
}

TEST(lagi_audio_display, cursor_damage_covers_last_audio_row_and_excludes_hidden_line) {
	using Planner = AudioDisplayInvalidationPlanner;
	auto const line = Planner::TrackCursorLineRect(130, 100, 24, 180);
	EXPECT_EQ(204, line.y + line.height);
	EXPECT_TRUE(Planner::TrackCursorLineRect(-1, 100, 24, 180).IsEmpty());
}

TEST(lagi_audio_display, cursor_label_damage_follows_clamped_text_in_both_directions) {
	using Planner = AudioDisplayInvalidationPlanner;
	// The text is 61 pixels wide, with two pixels of padding on each side.
	for (int x : {0, 1, 30, 32}) {
		EXPECT_EQ((Planner::Rect{0, 24, 65, 20}), Planner::TrackCursorLabelRect(x, 200, 24, 61, 16));
	}
	for (int x : {199, 190, 167}) {
		EXPECT_EQ((Planner::Rect{135, 24, 65, 20}), Planner::TrackCursorLabelRect(x, 200, 24, 61, 16));
	}
	EXPECT_EQ((Planner::Rect{68, 24, 65, 20}), Planner::TrackCursorLabelRect(100, 200, 24, 61, 16));
	EXPECT_EQ((Planner::Rect{0, 24, 65, 20}), Planner::TrackCursorLabelRect(12, 20, 24, 61, 16));
	EXPECT_EQ((Planner::Rect{-10, 24, 65, 20}), Planner::TrackCursorLabelRect(54, 55, 24, 61, 16));
}

TEST(lagi_audio_display, invalidation_planner_unions_track_cursor_and_label_rects) {
	using Planner = AudioDisplayInvalidationPlanner;

	Planner::Rect const old_label = { 0, 5, 10, 5 };
	Planner::Rect const new_label = { 30, 5, 10, 5 };

	auto const dirty = Planner::PlanTrackCursorDirtyRect(
		120,
		121,
		old_label,
		new_label,
		100,
		10,
		50);

	EXPECT_EQ((Planner::Rect{ 0, 5, 40, 55 }), dirty);
}

TEST(lagi_audio_display, invalidation_planner_unions_marker_move_rects) {
	using Planner = AudioDisplayInvalidationPlanner;

	Planner::Rect const old_marker = { 10, 10, 5, 50 };
	Planner::Rect const new_marker = { 20, 10, 5, 50 };

	EXPECT_EQ((Planner::Rect{ 10, 10, 15, 50 }), Planner::PlanMarkerMoveDirtyRect(old_marker, new_marker));
}

TEST(lagi_audio_display, invalidation_planner_unions_selection_edge_rects) {
	using Planner = AudioDisplayInvalidationPlanner;

	auto const dirty = Planner::PlanSelectionEdgeDirtyRect(1000, 995, 900, 10, 50);
	EXPECT_EQ((Planner::Rect{ 94, 10, 8, 50 }), dirty);
}

TEST(lagi_audio_display, marker_drag_dead_zone_ignores_horizontal_jitter) {
	AudioMarkerDragDeadZone dead_zone(100, 5);

	EXPECT_FALSE(dead_zone.ShouldDrag(95));
	EXPECT_FALSE(dead_zone.ShouldDrag(105));
	EXPECT_TRUE(dead_zone.ShouldDrag(106));
}

TEST(lagi_audio_display, marker_drag_dead_zone_stays_active_after_threshold) {
	AudioMarkerDragDeadZone dead_zone(100, 5);

	EXPECT_TRUE(dead_zone.ShouldDrag(94));
	EXPECT_TRUE(dead_zone.ShouldDrag(100));
}

TEST(lagi_audio_display, marker_drag_dead_zone_can_be_disabled) {
	AudioMarkerDragDeadZone dead_zone(100, 0);

	EXPECT_FALSE(dead_zone.ShouldDrag(100));
	EXPECT_TRUE(dead_zone.ShouldDrag(101));
}
