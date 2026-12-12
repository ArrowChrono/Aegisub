#include <main.h>
#include <spectrum_test_signal.h>

#include "../../src/skia/audio/skia_audio_content.h"
#include "../../src/skia/audio/skia_audio_content_analysis.h"
#include "../../src/skia/audio/skia_audio_upload_payload.h"

#include "../../src/audio_analysis_session.h"
#include "../../src/audio_display_source.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <limits>
#include <numbers>
#include <thread>

namespace audio = aegisub::skia::audio;

namespace {

class TestAudioSource final : public AudioDisplaySource {
	std::vector<float> samples;
	std::int64_t sample_count = 0;
	int channels = 1;
	int sample_rate = 1000;

public:
	mutable std::int64_t maximum_request = 0;
	mutable int request_count = 0;
	mutable std::int64_t requested_frames = 0;

	TestAudioSource(
		std::vector<float> samples,
		std::int64_t sample_count,
		int channels = 1,
		int sample_rate = 1000)
	: samples(std::move(samples))
	, sample_count(sample_count)
	, channels(channels)
	, sample_rate(sample_rate) {
	}

	std::int64_t GetNumSamples() const override { return sample_count; }
	int GetChannels() const override { return channels; }
	int GetSampleRate() const override { return sample_rate; }
	void GetFloatAudio(float *buffer, std::int64_t start, std::int64_t count) const override {
		++request_count;
		requested_frames += count;
		maximum_request = std::max(maximum_request, count);
		for (std::int64_t frame = 0; frame < count; ++frame) {
			for (int channel = 0; channel < channels; ++channel) {
				auto const source_frame = start + frame;
				auto const destination = static_cast<std::size_t>(frame) * channels + channel;
				if (source_frame < 0 || source_frame >= sample_count || samples.empty()) {
					buffer[destination] = 0.f;
					continue;
				}
				auto const source = static_cast<std::size_t>(source_frame) * channels + channel;
				buffer[destination] = source < samples.size() ? samples[source] : 0.f;
			}
		}
	}
};

std::shared_ptr<audio::ContentTile const> MakeWaveformTile(
	audio::ContentGeneration generation,
	std::uint64_t tile_index,
	std::uint32_t columns = 4) {
	auto tile = std::make_shared<audio::ContentTile>();
	tile->key = { generation, audio::ContentKind::Waveform, tile_index, columns, 0 };
	tile->waveform.resize(columns);
	for (std::uint32_t column = 0; column < columns; ++column) {
		auto const scale = static_cast<float>(column + 1) / columns;
		tile->waveform[column] = { -scale, scale, -scale * 0.5f, scale * 0.5f };
	}
	return tile;
}

std::shared_ptr<audio::ContentTile const> MakeSpectrumTile(
	audio::ContentGeneration generation,
	std::uint64_t tile_index,
	std::uint32_t columns = 3,
	std::uint32_t bins = 8) {
	auto tile = std::make_shared<audio::ContentTile>();
	tile->key = { generation, audio::ContentKind::Spectrum, tile_index, columns, bins };
	tile->spectrum_power.resize(static_cast<std::size_t>(columns) * bins);
	for (std::size_t i = 0; i < tile->spectrum_power.size(); ++i)
		tile->spectrum_power[i] = static_cast<float>(i) / tile->spectrum_power.size();
	return tile;
}

audio::ContentViewportRequest HighestQualitySpectrumViewport(
	std::uint64_t first_column,
	std::uint32_t column_count,
	std::uint32_t prefetch_tile_count = 1) {
	audio::ContentViewportRequest request;
	request.generation = { 21, 34 };
	request.kind = audio::ContentKind::Spectrum;
	request.first_column = first_column;
	request.column_count = column_count;
	request.tile_column_count = 256;
	request.spectrum_bin_count = 2048;
	request.prefetch_tile_count = prefetch_tile_count;
	return request;
}

std::uint16_t WaveformEndpointAt(
	audio::ContentUploadPayload const& payload,
	std::size_t column,
	std::size_t endpoint) {
	std::uint16_t value = 0;
	std::memcpy(
		&value,
		payload.primary.data()
			+ column * audio::kWaveformUploadBytesPerColumn
			+ endpoint * sizeof(value),
		sizeof(value));
	return value;
}

}

TEST(skia_audio_content, immutable_waveform_and_spectrum_tiles_validate_exact_shape) {
	audio::ContentGeneration const generation { 2, 4 };
	EXPECT_TRUE(MakeWaveformTile(generation, 0)->IsValid());
	EXPECT_TRUE(MakeSpectrumTile(generation, 1)->IsValid());

	auto invalid = std::make_shared<audio::ContentTile>();
	invalid->key = { generation, audio::ContentKind::Waveform, 0, 1, 0 };
	invalid->waveform.push_back({ 0.f, std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f });
	EXPECT_FALSE(invalid->IsValid());
}

TEST(skia_audio_content, waveform_upload_payload_builds_compact_peak_and_average_endpoints) {
	audio::ContentGeneration const generation { 2, 4 };
	auto tile = MakeWaveformTile(generation, 0, 1);
	auto const built = audio::BuildWaveformUploadPayload(*tile);
	ASSERT_EQ(audio::ContentUploadPayloadBuildStatus::Ready, built.status);
	ASSERT_NE(nullptr, built.payload);
	EXPECT_TRUE(built.payload->IsValid());
	EXPECT_EQ(audio::kWaveformUploadPayloadRevision, built.payload->key.variant_revision);
	EXPECT_EQ(1u, built.payload->width);
	EXPECT_EQ(audio::kWaveformUploadTextureHeight, built.payload->height);
	ASSERT_EQ(audio::kWaveformUploadBytesPerColumn, built.payload->primary.size());
	EXPECT_TRUE(built.payload->secondary.empty());
	EXPECT_EQ(0, WaveformEndpointAt(*built.payload, 0, 0));
	EXPECT_EQ(std::numeric_limits<std::uint16_t>::max(),
		WaveformEndpointAt(*built.payload, 0, 1));
	EXPECT_EQ(16384, WaveformEndpointAt(*built.payload, 0, 2));
	EXPECT_EQ(49151, WaveformEndpointAt(*built.payload, 0, 3));

	auto const cancelled = audio::BuildWaveformUploadPayload(
		*tile,
		[](audio::ContentGeneration) { return false; });
	EXPECT_EQ(audio::ContentUploadPayloadBuildStatus::Cancelled, cancelled.status);
	EXPECT_EQ(nullptr, cancelled.payload);
}

TEST(skia_audio_content, spectrum_upload_payload_is_revisioned_without_mutating_raw_power) {
	audio::ContentGeneration const generation { 3, 5 };
	auto tile = MakeSpectrumTile(generation, 7, 2, 8);
	auto const raw_power = tile->spectrum_power;

	audio::SpectrumBandPlanRequest request;
	request.bin_count = 8;
	request.output_height = 4;
	request.sample_rate = 48000;
	request.mode = audio::SpectrumScaleMode::LegacyLinear;
	auto first_plan = audio::BuildSpectrumBandPlan(request);
	ASSERT_TRUE(first_plan.IsValid());
	auto first = audio::BuildSpectrumUploadPayload(*tile, first_plan);
	ASSERT_EQ(audio::ContentUploadPayloadBuildStatus::Ready, first.status);
	ASSERT_NE(nullptr, first.payload);
	EXPECT_TRUE(first.payload->IsValid());
	EXPECT_EQ(first_plan.revision, first.payload->key.variant_revision);
	EXPECT_EQ(2u, first.payload->width);
	EXPECT_EQ(4u, first.payload->height);
	EXPECT_EQ(2u * 4u * 4u, first.payload->primary.size());
	EXPECT_TRUE(first.payload->secondary.empty());

	request.mode = audio::SpectrumScaleMode::FrequencyCurve;
	request.frequency_reference_position = 0.425f;
	auto second_plan = audio::BuildSpectrumBandPlan(request);
	ASSERT_TRUE(second_plan.IsValid());
	ASSERT_NE(first_plan.revision, second_plan.revision);
	auto second = audio::BuildSpectrumUploadPayload(*tile, second_plan);
	ASSERT_EQ(audio::ContentUploadPayloadBuildStatus::Ready, second.status);
	ASSERT_NE(nullptr, second.payload);
	EXPECT_NE(first.payload->key, second.payload->key);
	EXPECT_EQ(raw_power, tile->spectrum_power);
}

TEST(skia_audio_content, spectrum_upload_payload_preserves_power_with_24_bit_precision) {
	audio::ContentGeneration const generation { 7, 9 };
	auto tile = std::make_shared<audio::ContentTile>();
	tile->key = { generation, audio::ContentKind::Spectrum, 0, 1, 8 };
	// Invert the legacy curve for an encoded level of exactly 4 (half range).
	constexpr float magnitude = (10000.f - 1.f) / 9.f;
	tile->spectrum_power.assign(8, 32.f * magnitude * magnitude);

	audio::SpectrumBandPlanRequest request;
	request.bin_count = 8;
	request.output_height = 1;
	request.sample_rate = 48000;
	auto const plan = audio::BuildSpectrumBandPlan(request);
	ASSERT_TRUE(plan.IsValid());
	auto const built = audio::BuildSpectrumUploadPayload(*tile, plan);
	ASSERT_EQ(audio::ContentUploadPayloadBuildStatus::Ready, built.status);
	ASSERT_NE(nullptr, built.payload);
	ASSERT_EQ(4u, built.payload->primary.size());
	EXPECT_EQ(0x80, built.payload->primary[0]);
	EXPECT_EQ(0x00, built.payload->primary[1]);
	EXPECT_EQ(0x00, built.payload->primary[2]);
	EXPECT_EQ(0xFF, built.payload->primary[3]);
}

TEST(skia_audio_content, upload_maps_strong_linear_bins_before_interpolation) {
	auto tile = std::make_shared<audio::ContentTile>();
	tile->key = { .generation = { .provider = 1, .analysis = 1 }, .kind = audio::ContentKind::Spectrum,
		.tile_index = 0, .column_count = 1, .spectrum_bin_count = 8 };
	tile->spectrum_power.resize(8);
	tile->spectrum_power[0] = 32.f;
	tile->spectrum_power[1] = 3872.f;
	audio::SpectrumBandPlan const plan{
		.revision = 1, .bin_count = 8, .output_height = 3, .interpolated = true,
		.bands = { { .first = 0, .last = 0 }, { .first = 0, .last = 1, .fraction = 0.25f }, { .first = 1, .last = 1 } }
	};
	auto const result = audio::BuildSpectrumUploadPayload(*tile, plan);
	ASSERT_NE(nullptr, result.payload);
	auto const& bytes = result.payload->primary;
	ASSERT_EQ(12u, bytes.size());
	// For N=16 the two powers map to log10(10) and log10(100).
	for (auto const& [row, expected] : { std::pair{ 0, 2.f }, { 1, 1.25f }, { 2, 1.f } }) {
		auto const *pixel = bytes.data() + 4 * row;
		auto const code = (pixel[0] << 16) | (pixel[1] << 8) | pixel[2];
		EXPECT_NEAR(expected, code * (8.0 / 16777215), 5e-7);
	}
	tile->spectrum_power[1] = -1.f;
	EXPECT_EQ(audio::ContentUploadPayloadBuildStatus::InvalidRequest, audio::BuildSpectrumUploadPayload(*tile, plan).status);
}

TEST(skia_audio_content, upload_payload_store_is_generation_safe_and_budgeted_by_variant) {
	audio::ContentGeneration const generation { 4, 6 };
	auto tile = MakeSpectrumTile(generation, 0, 2, 8);
	audio::SpectrumBandPlanRequest request;
	request.bin_count = 8;
	request.output_height = 4;
	request.sample_rate = 48000;
	auto first = audio::BuildSpectrumUploadPayload(
		*tile,
		audio::BuildSpectrumBandPlan(request)).payload;
	ASSERT_NE(nullptr, first);

	request.frequency_reference_position = 0.425f;
	auto second = audio::BuildSpectrumUploadPayload(
		*tile,
		audio::BuildSpectrumBandPlan(request)).payload;
	ASSERT_NE(nullptr, second);
	ASSERT_NE(first->key, second->key);

	audio::ContentUploadPayloadStore store(first->DataBytes());
	store.ResetGeneration(generation);
	EXPECT_EQ(audio::ContentPublishResult::Accepted, store.Publish(first));
	EXPECT_EQ(audio::ContentPublishResult::Accepted, store.Publish(second));
	EXPECT_EQ(nullptr, store.Find(first->key));
	EXPECT_NE(nullptr, store.Find(second->key));
	EXPECT_EQ(1u, store.Metrics().entries);
	EXPECT_EQ(1u, store.Metrics().evictions);

	store.ResetGeneration({ generation.provider + 1, generation.analysis });
	EXPECT_EQ(audio::ContentPublishResult::Stale, store.Publish(second));
	EXPECT_EQ(nullptr, store.Find(second->key));
}

TEST(skia_audio_content, generation_reset_drops_late_worker_result) {
	audio::ContentGeneration const old_generation { 1, 1 };
	audio::ContentGeneration const current_generation { 2, 1 };
	audio::ContentTileStore store;
	store.ResetGeneration(old_generation);
	auto late = MakeWaveformTile(old_generation, 0);

	store.ResetGeneration(current_generation);
	EXPECT_EQ(audio::ContentPublishResult::Stale, store.Publish(late));
	EXPECT_EQ(nullptr, store.Find(late->key));
	EXPECT_EQ(1, store.Metrics().stale_drops);
}

TEST(skia_audio_content, find_never_builds_missing_tile) {
	audio::ContentGeneration const generation { 3, 7 };
	audio::ContentTileStore store;
	store.ResetGeneration(generation);
	auto key = MakeSpectrumTile(generation, 8)->key;

	EXPECT_EQ(nullptr, store.Find(key));
	auto const metrics = store.Metrics();
	EXPECT_EQ(1, metrics.misses);
	EXPECT_EQ(0, metrics.publishes);
}

TEST(skia_audio_content, byte_budget_evicts_least_recently_used_tile) {
	audio::ContentGeneration const generation { 5, 9 };
	auto first = MakeWaveformTile(generation, 0);
	auto second = MakeWaveformTile(generation, 1);
	auto third = MakeWaveformTile(generation, 2);
	std::vector<std::pair<audio::ContentTileKey, std::size_t>> evictions;
	audio::ContentTileStore store(
		first->DataBytes() * 2,
		[&](audio::ContentTileKey const& key, std::size_t bytes) {
			evictions.emplace_back(key, bytes);
		});
	store.ResetGeneration(generation);

	EXPECT_EQ(audio::ContentPublishResult::Accepted, store.Publish(first));
	EXPECT_EQ(audio::ContentPublishResult::Accepted, store.Publish(second));
	ASSERT_NE(nullptr, store.Find(first->key));
	EXPECT_EQ(audio::ContentPublishResult::Accepted, store.Publish(third));

	EXPECT_NE(nullptr, store.Find(first->key));
	EXPECT_EQ(nullptr, store.Find(second->key));
	EXPECT_NE(nullptr, store.Find(third->key));
	EXPECT_EQ(1, store.Metrics().evictions);
	ASSERT_EQ(1, evictions.size());
	EXPECT_EQ(second->key, evictions.front().first);
	EXPECT_EQ(second->DataBytes(), evictions.front().second);
}

TEST(skia_audio_content, oversized_tile_is_rejected_without_evicting_hot_content) {
	audio::ContentGeneration const generation { 4, 3 };
	auto small = MakeWaveformTile(generation, 0, 2);
	auto large = MakeWaveformTile(generation, 1, 8);
	audio::ContentTileStore store(small->DataBytes());
	store.ResetGeneration(generation);

	ASSERT_EQ(audio::ContentPublishResult::Accepted, store.Publish(small));
	EXPECT_EQ(audio::ContentPublishResult::OverBudget, store.Publish(large));
	EXPECT_NE(nullptr, store.Find(small->key));
	EXPECT_EQ(1, store.Metrics().entries);
}

TEST(skia_audio_content, visible_plan_is_tile_aligned_and_overflow_safe) {
	audio::ContentViewportRequest request;
	request.generation = { 8, 13 };
	request.kind = audio::ContentKind::Spectrum;
	request.first_column = 63;
	request.column_count = 130;
	request.tile_column_count = 64;
	request.spectrum_bin_count = 256;

	auto const plan = audio::PlanVisibleContentTiles(request);
	ASSERT_EQ(4, plan.size());
	EXPECT_EQ(0, plan[0].tile_index);
	EXPECT_EQ(3, plan[3].tile_index);
	EXPECT_EQ(256, plan[2].spectrum_bin_count);

	request.first_column = std::numeric_limits<std::uint64_t>::max() - 4;
	request.column_count = 8;
	EXPECT_TRUE(audio::PlanVisibleContentTiles(request).empty());

	request.first_column = 0;
	request.column_count = std::numeric_limits<std::uint32_t>::max();
	request.tile_column_count = 1;
	EXPECT_TRUE(audio::PlanVisibleContentTiles(request).empty());
}

TEST(skia_audio_content, four_k_highest_quality_budget_retains_aligned_and_unaligned_working_sets) {
	constexpr std::uint32_t output_height = 512;
	auto aligned = HighestQualitySpectrumViewport(256, 3840);
	auto const aligned_tiles = audio::PlanVisibleContentTiles(aligned);
	ASSERT_EQ(15, aligned_tiles.size());
	EXPECT_EQ(1, aligned_tiles.front().tile_index);
	EXPECT_EQ(15, aligned_tiles.back().tile_index);

	auto unaligned = HighestQualitySpectrumViewport(257, 3840);
	auto const visible_tiles = audio::PlanVisibleContentTiles(unaligned);
	ASSERT_EQ(16, visible_tiles.size());
	EXPECT_EQ(1, visible_tiles.front().tile_index);
	EXPECT_EQ(16, visible_tiles.back().tile_index);

	auto const tile_bytes = audio::EstimateContentTileBytes(visible_tiles.front());
	ASSERT_GT(tile_bytes, 0);
	auto const payload_tile_bytes = audio::EstimateContentUploadPayloadBytes(
		visible_tiles.front(),
		output_height);
	ASSERT_GT(payload_tile_bytes, 0);
	auto const constrained = audio::PlanContentCacheBudget(
		unaligned,
		2 * 1024 * 1024,
		output_height);
	ASSERT_TRUE(constrained.valid);
	EXPECT_TRUE(constrained.soft_limit_exceeded);
	EXPECT_EQ(tile_bytes * visible_tiles.size(), constrained.visible_bytes);
	EXPECT_EQ(
		payload_tile_bytes * visible_tiles.size(),
		constrained.payload_visible_bytes);
	EXPECT_EQ(constrained.visible_bytes, constrained.content_budget_bytes);
	EXPECT_EQ(constrained.payload_visible_bytes, constrained.payload_budget_bytes);
	EXPECT_EQ(audio::kMinimumSpectrumAnalysisBudgetBytes,
		constrained.spectrum_analysis_budget_bytes);
	EXPECT_EQ(0, constrained.prefetch_bytes);
	EXPECT_EQ(0, constrained.payload_prefetch_bytes);

	auto const configured = audio::PlanContentCacheBudget(
		unaligned,
		128 * 1024 * 1024,
		output_height);
	ASSERT_TRUE(configured.valid);
	EXPECT_FALSE(configured.soft_limit_exceeded);
	EXPECT_EQ(tile_bytes * 2, configured.prefetch_bytes);
	EXPECT_EQ(payload_tile_bytes * 2, configured.payload_prefetch_bytes);
	EXPECT_EQ(configured.visible_bytes + configured.prefetch_bytes,
		configured.content_budget_bytes);
	EXPECT_EQ(configured.payload_visible_bytes + configured.payload_prefetch_bytes,
		configured.payload_budget_bytes);
	EXPECT_EQ(configured.effective_total_bytes,
		configured.content_budget_bytes
			+ configured.payload_budget_bytes
			+ configured.spectrum_analysis_budget_bytes);
	auto const partial_prefetch = audio::PlanContentCacheBudget(
		unaligned,
		constrained.visible_bytes
			+ constrained.payload_visible_bytes
			+ audio::kMinimumSpectrumAnalysisBudgetBytes
			+ (tile_bytes + payload_tile_bytes) / 2,
		output_height);
	ASSERT_TRUE(partial_prefetch.valid);
	EXPECT_EQ(0, partial_prefetch.prefetch_bytes);
	EXPECT_EQ(0, partial_prefetch.payload_prefetch_bytes);

	audio::ContentTileStore store(constrained.content_budget_bytes);
	store.ResetGeneration(unaligned.generation);
	for (auto const& key : visible_tiles) {
		auto tile = MakeSpectrumTile(
			key.generation,
			key.tile_index,
			key.column_count,
			key.spectrum_bin_count);
		ASSERT_EQ(tile_bytes, tile->DataBytes());
		ASSERT_EQ(audio::ContentPublishResult::Accepted, store.Publish(std::move(tile)));
	}
	EXPECT_EQ(visible_tiles.size(), store.Metrics().entries);
	EXPECT_EQ(0, store.Metrics().evictions);
	for (auto const& key : visible_tiles)
		EXPECT_NE(nullptr, store.Find(key));
}

TEST(skia_audio_content, cache_budget_planning_rejects_invalid_extreme_shapes_without_wrapping) {
	auto request = HighestQualitySpectrumViewport(0, 3840);
	request.spectrum_bin_count = std::numeric_limits<std::uint32_t>::max();
	EXPECT_FALSE(audio::PlanContentCacheBudget(
		request,
		std::numeric_limits<std::size_t>::max(),
		512).valid);
	EXPECT_EQ(0, audio::EstimateContentTileBytes({
		request.generation,
		audio::ContentKind::Spectrum,
		0,
		request.tile_column_count,
		request.spectrum_bin_count,
	}));

	request = HighestQualitySpectrumViewport(0, 3840);
	auto const maximum = audio::PlanContentCacheBudget(
		request,
		std::numeric_limits<std::size_t>::max(),
		512);
	ASSERT_TRUE(maximum.valid);
	EXPECT_EQ(std::numeric_limits<std::size_t>::max(), maximum.effective_total_bytes);
	EXPECT_EQ(maximum.effective_total_bytes,
		maximum.content_budget_bytes
			+ maximum.payload_budget_bytes
			+ maximum.spectrum_analysis_budget_bytes);
	EXPECT_FALSE(audio::PlanContentCacheBudget(request, 128 * 1024 * 1024, 0).valid);
}

TEST(skia_audio_content, concurrent_late_publish_observes_new_generation) {
	audio::ContentGeneration const old_generation { 10, 1 };
	audio::ContentGeneration const new_generation { 11, 1 };
	audio::ContentTileStore store;
	store.ResetGeneration(old_generation);
	auto late = MakeSpectrumTile(old_generation, 0);
	audio::ContentPublishResult result = audio::ContentPublishResult::Accepted;

	store.ResetGeneration(new_generation);
	std::thread worker([&] { result = store.Publish(late); });
	worker.join();
	EXPECT_EQ(audio::ContentPublishResult::Stale, result);
}

TEST(skia_audio_content, waveform_builder_matches_min_max_and_signed_average_semantics) {
	TestAudioSource source({
		-1.f, -0.5f, 0.5f, 1.f,
		-0.25f, 0.25f, -0.75f, 0.75f,
	}, 8);
	audio::WaveformBuildRequest request;
	request.key = { { 1, 2 }, audio::ContentKind::Waveform, 0, 2, 0 };
	request.milliseconds_per_pixel = 4.0;
	request.mix_policy = AudioMixPolicy::MonoAverage;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildWaveform(request);
	ASSERT_EQ(audio::ContentBuildStatus::Ready, result.status);
	ASSERT_NE(nullptr, result.tile);
	ASSERT_EQ(2, result.tile->waveform.size());
	EXPECT_FLOAT_EQ(-1.f, result.tile->waveform[0].peak_min);
	EXPECT_FLOAT_EQ(1.f, result.tile->waveform[0].peak_max);
	EXPECT_FLOAT_EQ(-0.375f, result.tile->waveform[0].average_min);
	EXPECT_FLOAT_EQ(0.375f, result.tile->waveform[0].average_max);
	EXPECT_FLOAT_EQ(-0.75f, result.tile->waveform[1].peak_min);
	EXPECT_FLOAT_EQ(0.75f, result.tile->waveform[1].peak_max);
}

TEST(skia_audio_content, waveform_includes_boundary_impulses_and_normalizes_partial_columns) {
	for (int rate : {8000, 44100, 48000, 96000}) {
		SCOPED_TRACE(rate);
		int const second = rate * 32 / 1000;
		int const edge = rate * 32 * 16 / 1000;
		std::vector<float> samples(edge + 1);
		samples[second - 1] = 0.5f;
		samples[edge - 1] = -1.f;
		samples[edge] = 0.75f;
		TestAudioSource source(std::move(samples), edge + 1, 1, rate);
		audio::ContentAnalyzer analyzer(source);
		audio::WaveformBuildRequest request;
		request.key = {
			.generation = {.provider = 1, .analysis = 2},
			.kind = audio::ContentKind::Waveform,
			.column_count = 32,
			.spectrum_bin_count = 0,
		};
		request.milliseconds_per_pixel = 16;
		auto first = analyzer.BuildWaveform(request);
		ASSERT_NE(nullptr, first.tile);
		EXPECT_FLOAT_EQ(0.5f, first.tile->waveform[1].peak_max);
		EXPECT_FLOAT_EQ(0.5f / (second - rate * 16 / 1000), first.tile->waveform[1].average_max);
		EXPECT_FLOAT_EQ(-1.f, first.tile->waveform[31].peak_min);
		request.key.tile_index = 1;
		auto last = analyzer.BuildWaveform(request);
		ASSERT_NE(nullptr, last.tile);
		EXPECT_FLOAT_EQ(0.75f, last.tile->waveform[0].average_max);
		EXPECT_FLOAT_EQ(0.f, last.tile->waveform[1].peak_max);
	}
}

TEST(skia_audio_content, waveform_batches_fractional_tiles_without_crossing_their_edges) {
	// Odd tile width makes both the tile and the 32-column read boundaries
	// move relative to the absolute 705.6-sample grid.
	constexpr int width = 67;
	constexpr auto boundary = [](int column) { return column * 44100 * 16 / 1000; };
	std::vector<float> samples(boundary(2 * width) - 43);
	for (size_t j = 0; j < samples.size(); ++j)
		samples[j] = static_cast<float>(static_cast<int>(j % 97) - 48) / 64.f;
	samples[1409] = 0.875f;
	samples[1410] = -1.f;
	samples[1411] = 1.f;
	TestAudioSource source(samples, samples.size(), 1, 44100);
	audio::ContentAnalyzer analyzer(source);
	audio::WaveformBuildRequest request;
	request.key = { .generation = { .provider = 1, .analysis = 1 }, .kind = audio::ContentKind::Waveform, .column_count = width };
	request.milliseconds_per_pixel = 16;
	for (int tile = 0; tile < 2; ++tile) {
		request.key.tile_index = tile;
		auto const result = analyzer.BuildWaveform(request);
		ASSERT_TRUE(result.tile);
		ASSERT_EQ(width, result.tile->waveform.size());
		for (int col = 0; col < width; ++col) {
			int const x = tile * width + col;
			SCOPED_TRACE(x);
			int const first = boundary(x);
			int const last = std::min(boundary(x + 1), static_cast<int>(samples.size()));
			double negative = 0, positive = 0;
			for (int i = first; i < last; ++i) {
				negative += std::min(0.f, samples[i]);
				positive += std::max(0.f, samples[i]);
			}
			auto const& column = result.tile->waveform[col];
			EXPECT_FLOAT_EQ(*std::min_element(samples.begin() + first, samples.begin() + last), column.peak_min);
			EXPECT_FLOAT_EQ(*std::max_element(samples.begin() + first, samples.begin() + last), column.peak_max);
			EXPECT_FLOAT_EQ(static_cast<float>(negative / (last - first)), column.average_min);
			EXPECT_FLOAT_EQ(static_cast<float>(positive / (last - first)), column.average_max);
		}
	}
	EXPECT_EQ(samples.size(), source.requested_frames);
	EXPECT_LE(source.request_count, 6);
}

TEST(skia_audio_content, waveform_builder_bounds_temporary_audio_reads) {
	TestAudioSource source({}, 2000000);
	audio::WaveformBuildRequest request;
	request.key = { { 3, 4 }, audio::ContentKind::Waveform, 0, 1, 0 };
	request.milliseconds_per_pixel = 2000000.0;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildWaveform(request);
	ASSERT_EQ(audio::ContentBuildStatus::Ready, result.status);
	EXPECT_LE(source.maximum_request, 1024 * 1024 / static_cast<int>(sizeof(float)));
}

TEST(skia_audio_content, waveform_builder_observes_generation_cancellation) {
	TestAudioSource source({}, 1024);
	audio::WaveformBuildRequest request;
	request.key = { { 5, 6 }, audio::ContentKind::Waveform, 0, 8, 0 };
	request.milliseconds_per_pixel = 4.0;
	int checks = 0;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildWaveform(request, [&](audio::ContentGeneration) {
		return ++checks < 3;
	});
	EXPECT_EQ(audio::ContentBuildStatus::Cancelled, result.status);
	EXPECT_EQ(nullptr, result.tile);
}

TEST(skia_audio_content, spectrum_builder_copies_raw_fft_power_without_palette_or_height) {
	std::vector<float> samples(256);
	for (std::size_t i = 0; i < samples.size(); ++i)
		samples[i] = std::sin(static_cast<float>(i) * 0.31f);
	TestAudioSource source(samples, static_cast<std::int64_t>(samples.size()));
	audio::SpectrumBuildRequest request;
	request.key = { { 9, 10 }, audio::ContentKind::Spectrum, 0, 4, 32 };
	request.milliseconds_per_pixel = 8.0;
	request.derivation_size = 5;
	request.derivation_distance = 3;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildSpectrum(request);
	ASSERT_EQ(audio::ContentBuildStatus::Ready, result.status);
	ASSERT_NE(nullptr, result.tile);
	ASSERT_EQ(128, result.tile->spectrum_power.size());

	bool any_power = false;
	for (std::size_t bin = 0; bin < 32; ++bin) {
		EXPECT_TRUE(std::isfinite(result.tile->spectrum_power[bin]));
		any_power = any_power || result.tile->spectrum_power[bin] != 0.f;
	}
	EXPECT_TRUE(any_power);
	EXPECT_NE(result.tile->spectrum_power[0], result.tile->spectrum_power[32]);
	auto const requests_after_first = source.request_count;
	auto const repeated = analyzer.BuildSpectrum(request);
	EXPECT_EQ(audio::ContentBuildStatus::Ready, repeated.status);
	EXPECT_EQ(requests_after_first, source.request_count);
}

TEST(skia_audio_content, spectrum_overview_preserves_every_burst_placement) {
	for (int ms : {40, 100}) {
		spectrum_test::BurstProvider provider(ms);
		auto source = CreateAudioDisplaySource(&provider);
		audio::ContentAnalyzer analyzer(*source);
		audio::SpectrumBuildRequest request;
		request.key = {
			.generation = {.provider = 1, .analysis = 2},
			.kind = audio::ContentKind::Spectrum,
			.column_count = static_cast<uint32_t>(3 * ms + 1),
			.spectrum_bin_count = 512,
		};
		request.milliseconds_per_pixel = ms;
		request.derivation_size = 9;
		request.derivation_distance = 6;
		auto result = analyzer.BuildSpectrum(request);
		ASSERT_NE(nullptr, result.tile);
		auto const& power = result.tile->spectrum_power;
		int silent = 0;
		for (int x = 0; x < 3 * ms; x += 3) {
			if (power[x * 512 + 85] == 0.f && power[(x + 1) * 512 + 85] == 0.f && power[(x + 2) * 512 + 85] == 0.f)
				++silent;
		}
		EXPECT_EQ(0, silent) << ms;
		EXPECT_EQ(0.f, power[3 * ms * 512 + 85]);
	}
}

TEST(skia_audio_content, spectrum_fine_zoom_preserves_hop_timing_and_stops_at_eof) {
	std::vector<float> samples(33);
	samples[32] = 1.f;
	TestAudioSource source(std::move(samples), 33);
	audio::ContentAnalyzer analyzer(source);
	audio::SpectrumBuildRequest request;
	request.key = {
		.generation = {.provider = 1, .analysis = 2},
		.kind = audio::ContentKind::Spectrum,
		.column_count = 10,
		.spectrum_bin_count = 16,
	};
	request.milliseconds_per_pixel = 4;
	request.derivation_size = 4;
	request.derivation_distance = 3;
	auto result = analyzer.BuildSpectrum(request);
	ASSERT_NE(nullptr, result.tile);
	auto const& power = result.tile->spectrum_power;
	for (int x = 0; x < 10; ++x) {
		if (x >= 6 && x <= 8)
			EXPECT_GT(power[x * 16], 0.f) << x;
		else
			EXPECT_EQ(0.f, power[x * 16]) << x;
	}
}

TEST(skia_audio_content, spectrum_covers_the_tail_between_hops_at_fine_zoom) {
	std::vector<float> samples(33);
	samples.back() = 1.f;
	TestAudioSource source(std::move(samples), 33);
	audio::ContentAnalyzer analyzer(source);
	audio::SpectrumBuildRequest request;
	request.key = {
		.generation = {.provider = 1, .analysis = 2},
		.kind = audio::ContentKind::Spectrum,
		.column_count = 4,
		.spectrum_bin_count = 16,
	};
	request.milliseconds_per_pixel = 15;
	request.derivation_size = 4;
	request.derivation_distance = 4;
	auto result = analyzer.BuildSpectrum(request);
	ASSERT_NE(nullptr, result.tile);
	EXPECT_GT(result.tile->spectrum_power[2 * 16], 0.f);
	EXPECT_EQ(0.f, result.tile->spectrum_power[3 * 16]);
}

TEST(skia_audio_content, spectrum_overview_keeps_silence_and_a_short_peak_across_zoom_changes) {
	// A single impulse has unit linear power at every bin of each FFT
	// covering it. A long overview must retain at least half of that power.
	for (int rate : {8000, 44100, 48000, 96000}) {
		SCOPED_TRACE(rate);
		std::vector<float> samples(rate * 2);
		samples[rate + rate / 2] = 1.f;
		TestAudioSource source(std::move(samples), 2 * rate, 1, rate);
		audio::ContentAnalyzer analyzer(source);
		audio::SpectrumBuildRequest request;
		request.key = {
			.generation = {.provider = 1, .analysis = 2},
			.kind = audio::ContentKind::Spectrum,
			.column_count = 2,
			.spectrum_bin_count = 512,
		};
		request.milliseconds_per_pixel = 1000;
		request.derivation_size = 9;
		request.derivation_distance = 6;
		auto result = analyzer.BuildSpectrum(request);
		ASSERT_NE(nullptr, result.tile);
		auto const& values = result.tile->spectrum_power;
		EXPECT_TRUE(std::all_of(values.begin(), values.begin() + 512, [](float x) { return x == 0.f; }));
		EXPECT_NEAR(0.5f, values[512 + 12], 1e-5f);
		request.milliseconds_per_pixel = 100;
		++request.key.generation.analysis;
		auto zoomed = analyzer.BuildSpectrum(request);
		ASSERT_NE(nullptr, zoomed.tile);
		EXPECT_TRUE(std::all_of(zoomed.tile->spectrum_power.begin(), zoomed.tile->spectrum_power.end(), [](float x) { return x == 0.f; }));
	}
}

TEST(skia_audio_content, spectrum_builder_observes_generation_cancellation) {
	TestAudioSource source({}, 1024);
	audio::SpectrumBuildRequest request;
	request.key = { { 12, 13 }, audio::ContentKind::Spectrum, 0, 4, 32 };
	request.milliseconds_per_pixel = 4.0;
	request.derivation_size = 5;
	request.derivation_distance = 3;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildSpectrum(request, [](audio::ContentGeneration) {
		return false;
	});
	EXPECT_EQ(audio::ContentBuildStatus::Cancelled, result.status);
	EXPECT_EQ(nullptr, result.tile);
}

TEST(skia_audio_content, spectrum_builder_rejects_transform_sizes_below_pffft_floor) {
	TestAudioSource source({}, 1024);
	audio::SpectrumBuildRequest request;
	request.key = { { 14, 15 }, audio::ContentKind::Spectrum, 0, 4, 8 };
	request.milliseconds_per_pixel = 4.0;
	request.derivation_size = 3;
	request.derivation_distance = 2;

	audio::ContentAnalyzer analyzer(source);
	auto const result = analyzer.BuildSpectrum(request);
	EXPECT_EQ(audio::ContentBuildStatus::InvalidRequest, result.status);
	EXPECT_EQ(nullptr, result.tile);
}

TEST(skia_audio_content, linear_fft_matches_direct_dft_including_dc_but_excluding_nyquist) {
	constexpr int n = 64;
	std::vector<float> samples(n);
	for (int i = 0; i < n; ++i)
		samples[i] = static_cast<float>(0.125 + (i % 2 ? 0.4 : -0.4) + 0.1 * std::sin(0.007 * i * i));
	TestAudioSource source(samples, n, 1, 1000);
	audio::ContentAnalyzer analyzer(source);
	audio::SpectrumBuildRequest request;
	request.key = { .generation = { .provider = 1, .analysis = 1 }, .kind = audio::ContentKind::Spectrum,
		.tile_index = 1, .column_count = 1, .spectrum_bin_count = n / 2 };
	request.milliseconds_per_pixel = n / 2;
	request.derivation_size = 5;
	request.derivation_distance = 5;
	auto result = analyzer.BuildSpectrum(request);
	ASSERT_NE(nullptr, result.tile);
	ASSERT_EQ(n / 2, result.tile->spectrum_power.size());
	for (int bin = 0; bin < n / 2; ++bin) {
		double real = 0, imaginary = 0;
		for (int j = 0; j < n; ++j) {
			double const phase = 2 * std::numbers::pi * j * bin / n;
			real += samples[j] * std::cos(phase);
			imaginary -= samples[j] * std::sin(phase);
		}
		double const expected = real * real + imaginary * imaginary;
		EXPECT_NEAR(expected, result.tile->spectrum_power[bin], 1e-6 + 5e-6 * expected) << bin;
	}
	auto const cached = analyzer.BuildSpectrum(request);
	ASSERT_NE(nullptr, cached.tile);
	EXPECT_EQ(result.tile->spectrum_power, cached.tile->spectrum_power);
}

TEST(skia_audio_content, spectrum_levels_match_channel_power_and_phase) {
	audio::SpectrumBuildRequest request;
	request.key = {
		.generation = { .provider = 1, .analysis = 1 },
		.kind = audio::ContentKind::Spectrum,
		.tile_index = 1,
		.column_count = 1,
		.spectrum_bin_count = 512,
	};
	request.milliseconds_per_pixel = 11.0; // First complete window, centered on sample 512.
	request.derivation_size = 9;
	request.derivation_distance = 9;
	for (auto const& signal : spectrum_test::signals) {
		SCOPED_TRACE(signal.name);
		spectrum_test::ToneProvider provider(signal);
		auto source = CreateAudioDisplaySource(&provider);
		audio::ContentAnalyzer analyzer(*source);
		auto check = [&](audio::SpectrumChannelMode mode, float expected, std::size_t caches) {
			SCOPED_TRACE(static_cast<int>(mode));
			request.channel_mode = mode;
			++request.key.generation.analysis;
			auto const result = analyzer.BuildSpectrum(request);
			ASSERT_EQ(audio::ContentBuildStatus::Ready, result.status);
			ASSERT_NE(nullptr, result.tile);
			ASSERT_EQ(512u, result.tile->spectrum_power.size());
			EXPECT_NEAR(expected, result.tile->spectrum_power[32], 1e-7f + expected * 2e-6f);
			EXPECT_EQ(caches, analyzer.Metrics().spectrum_cache_count);
		};
		constexpr float power = 655.36f; // (1024 * 0.05 / 2) squared
		float const mix = (1.f + signal.right_gain) / signal.channels;
		check(audio::SpectrumChannelMode::PerBinMaxPower, power, signal.channels);
		check(audio::SpectrumChannelMode::PerBinAveragePower, power * (1 + signal.right_gain * signal.right_gain) / signal.channels, signal.channels);
		check(audio::SpectrumChannelMode::MixedMono, power * mix * mix, 1);
	}
}

TEST(skia_audio_content, spectrum_levels_match_six_channel_tones_in_both_consumers) {
	// At 96 kHz a third of a millisecond places column 1 at sample 32.
	// Two isolated tones, a very quiet third tone and three silent channels.
	class Surround final : public agi::AudioProvider {
		bool reverse;
		void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
			auto *samples = static_cast<float *>(buffer);
			std::fill_n(samples, count * channels, 0.f);
			for (int64_t i = 0; i < count; ++i) {
				double const t = 2 * std::numbers::pi * (start + i) / 64;
				samples[6 * i + (reverse ? 1 : 0)] = static_cast<float>(0.25 * std::sin(3 * t));
				samples[6 * i + (reverse ? 0 : 1)] = static_cast<float>(0.125 * std::sin(7 * t));
				samples[6 * i + 5] = static_cast<float>(0.000125 * std::sin(11 * t));
			}
		}
	public:
		explicit Surround(bool reverse) : reverse(reverse) {
			channels = 6;
			num_samples = 64;
			decoded_samples = num_samples;
			sample_rate = 96000;
			float_samples = true;
			bytes_per_sample = sizeof(float);
		}
	};
	using Mode = AudioSpectrumMonoMixMode;
	for (bool reverse : {false, true}) {
		Surround provider(reverse);
		auto source = CreateAudioDisplaySource(&provider);
		audio::ContentAnalyzer analyzer(*source);
		AudioAnalysisSession session(provider, 1);
		for (auto mode : {Mode::PerBinMaxPower, Mode::PerBinAveragePower, Mode::MonoAverage}) {
			SCOPED_TRACE(static_cast<int>(mode));
			audio::SpectrumBuildRequest request;
			request.key = {.generation = {.provider = 1, .analysis = 1}, .kind = audio::ContentKind::Spectrum,
				.tile_index = 1, .column_count = 1, .spectrum_bin_count = 32};
			request.milliseconds_per_pixel = 1.0 / 3;
			request.derivation_size = request.derivation_distance = 5;
			request.channel_mode = mode == Mode::MonoAverage ? audio::SpectrumChannelMode::MixedMono
				: mode == Mode::PerBinMaxPower ? audio::SpectrumChannelMode::PerBinMaxPower : audio::SpectrumChannelMode::PerBinAveragePower;
			auto const result = analyzer.BuildSpectrum(request);
			ASSERT_TRUE(result.tile);
			auto ready = std::make_shared<std::promise<void>>();
			session.Submit({.first = 1, .count = 1, .pixel_ms = 1.0 / 3, .spectrum = true, .size = 5, .distance = 5,
				.format = AudioSpectrumInputFormat::Float32, .mix = mode}, [ready](auto, int, int) { ready->set_value(); });
			ASSERT_EQ(std::future_status::ready, ready->get_future().wait_for(std::chrono::seconds(4)));
			auto const block = session.TryAcquire(1, 1);
			ASSERT_TRUE(block.power[0]);
			// A complete bin-centered sine has power (32 * peak)^2. Mixing
			// divides amplitude by six, while mean power divides power by six.
			double const divisor = mode == Mode::MonoAverage ? 36 : mode == Mode::PerBinAveragePower ? 6 : 1;
			for (int bin = 0; bin < 32; ++bin) {
				double const expected = (bin == 3 ? 64.0 : bin == 7 ? 16.0 : bin == 11 ? 0.000016 : 0.0) / divisor;
				EXPECT_NEAR(expected, block.power[0][bin], 1e-9 + 5e-6 * expected) << bin;
				EXPECT_EQ(block.power[0][bin], result.tile->spectrum_power[bin]) << bin;
			}
			EXPECT_EQ(mode == Mode::MonoAverage ? 7u : 6u, session.Snapshot().transforms);
		}
	}
}

TEST(skia_audio_content, spectrum_overview_combines_channels_before_reducing_over_time) {
	// Eight windows at hops of 16 samples. Each impulse has unit power in
	// two windows. Their peaks never coincide, even though both are in column 0.
	std::vector<float> samples(128 * 2);
	samples[0] = samples[64 * 2 + 1] = 1.f;
	TestAudioSource source(std::move(samples), 128, 2, 1000);
	audio::ContentAnalyzer analyzer(source);
	audio::SpectrumBuildRequest request;
	request.key = {.generation = {.provider = 1, .analysis = 1}, .kind = audio::ContentKind::Spectrum,
		.tile_index = 0, .column_count = 1, .spectrum_bin_count = 16};
	request.milliseconds_per_pixel = 128;
	request.derivation_size = request.derivation_distance = 4;
	request.channel_mode = audio::SpectrumChannelMode::PerBinAveragePower;
	auto const average = analyzer.BuildSpectrum(request);
	ASSERT_TRUE(average.tile);
	// Four of eight windows have mean channel power 0.5. The existing
	// overview's mean and half-peak therefore both give 0.25.
	for (float power : average.tile->spectrum_power) EXPECT_NEAR(0.25f, power, 1e-6f);
	auto const reads = source.request_count;
	++request.key.generation.analysis;
	request.channel_mode = audio::SpectrumChannelMode::PerBinMaxPower;
	auto const strongest = analyzer.BuildSpectrum(request);
	ASSERT_TRUE(strongest.tile);
	for (float power : strongest.tile->spectrum_power) EXPECT_NEAR(0.5f, power, 1e-6f);
	EXPECT_EQ(reads, source.request_count);
}

TEST(skia_audio_content, spectrum_builder_supports_per_channel_power_aggregation) {
	std::vector<float> samples(64 * 2, 0.f);
	for (std::size_t frame = 0; frame < 64; ++frame)
		samples[frame * 2 + 1] = 1.f;
	TestAudioSource source(std::move(samples), 64, 2, 1000);

	audio::SpectrumBuildRequest request;
	request.key = { { 13, 2 }, audio::ContentKind::Spectrum, 0, 1, 16 };
	request.milliseconds_per_pixel = 16.0;
	request.derivation_size = 4;
	request.derivation_distance = 4;
	request.channel_mode = audio::SpectrumChannelMode::PerBinMaxPower;
	audio::ContentAnalyzer analyzer(source);
	constexpr std::size_t initial_budget = 64 * 1024;
	analyzer.SetSpectrumCacheBudget(initial_budget);
	auto const max_result = analyzer.BuildSpectrum(request);
	ASSERT_EQ(audio::ContentBuildStatus::Ready, max_result.status);
	ASSERT_NE(max_result.tile, nullptr);

	request.key.generation.analysis = 3;
	request.channel_mode = audio::SpectrumChannelMode::PerBinAveragePower;
	auto const average_result = analyzer.BuildSpectrum(request);
	ASSERT_EQ(audio::ContentBuildStatus::Ready, average_result.status);
	ASSERT_NE(average_result.tile, nullptr);
	EXPECT_GT(max_result.tile->spectrum_power[0], 0.f);
	EXPECT_GT(max_result.tile->spectrum_power[0], average_result.tile->spectrum_power[0]);

	auto metrics = analyzer.Metrics();
	EXPECT_EQ(initial_budget, metrics.configured_spectrum_budget_bytes);
	EXPECT_EQ(2, metrics.spectrum_cache_count);
	EXPECT_LE(metrics.spectrum_cache_budget_bytes, initial_budget);
	EXPECT_LE(metrics.spectrum_cache_bytes, metrics.spectrum_cache_budget_bytes);
	// The second reduction must reuse both per-channel transforms.
	EXPECT_EQ(2, metrics.spectrum_cache_hits);
	EXPECT_EQ(2, metrics.spectrum_cache_misses);
	EXPECT_EQ(2, metrics.spectrum_visible_builds);

	constexpr std::size_t reduced_budget = 32 * 1024;
	analyzer.SetSpectrumCacheBudget(reduced_budget);
	metrics = analyzer.Metrics();
	EXPECT_EQ(reduced_budget, metrics.configured_spectrum_budget_bytes);
	EXPECT_EQ(2, metrics.spectrum_cache_count);
	EXPECT_LE(metrics.spectrum_cache_budget_bytes, reduced_budget);
	EXPECT_LE(metrics.spectrum_cache_bytes, metrics.spectrum_cache_budget_bytes);
	EXPECT_EQ(2, metrics.spectrum_cache_misses);
	EXPECT_EQ(2, metrics.spectrum_visible_builds);
}
