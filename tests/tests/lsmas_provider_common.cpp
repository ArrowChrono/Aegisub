#include <main.h>

#include "../../src/lsmas_provider_common.h"
#include "../../src/cache_cleanup.h"
#include "../../src/audio_display_source.h"
#include "../../src/audio_provider_factory.h"
#include "../../src/options.h"
#include "../../src/provider_index_cache.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iterator>
#include <memory>
#include <random>
#include <thread>
#include <vector>

using lsmas_provider::ParseTrackChoicesJson;
using lsmas_provider::TrackType;

TEST(lsmas_provider_common, video_labels_include_dimensions_frame_rate_language_and_title) {
    auto const tracks = ParseTrackChoicesJson(R"json({
        "streams": [
            {
                "index": 0,
                "type": "video",
                "codec": "h264",
                "default": true,
                "forced": true,
                "language": "jpn",
                "title": "Main angle",
                "width": 1920,
                "height": 1080,
                "avg_frame_rate": {"num": 24000, "den": 1001}
            }
        ]
    })json", TrackType::Video);

    ASSERT_EQ(1U, tracks.size());
    EXPECT_EQ(0, tracks[0].stream_index);
    EXPECT_EQ(1920, tracks[0].width);
    EXPECT_EQ(1080, tracks[0].height);
    EXPECT_EQ(24000, tracks[0].frame_rate.numerator);
    EXPECT_EQ(1001, tracks[0].frame_rate.denominator);
    EXPECT_EQ("Track 00: h264, 1920x1080, 24000/1001 fps, jpn: Main angle", tracks[0].display_name);
}

TEST(lsmas_provider_common, audio_labels_include_channels_language_and_title) {
    auto const tracks = ParseTrackChoicesJson(R"json({
        "streams": [
            {"index": 0, "type": "video", "codec": "hevc"},
            {
                "index": 2,
                "type": "audio",
                "codec": "aac",
                "language": "eng",
                "title": "Commentary",
                "channels": 6,
                "sample_rate": 48000
            }
        ]
    })json", TrackType::Audio);

    ASSERT_EQ(1U, tracks.size());
    EXPECT_EQ(2, tracks[0].stream_index);
    EXPECT_EQ(6, tracks[0].channels);
    EXPECT_EQ("Track 02: aac, 6 ch, eng: Commentary", tracks[0].display_name);
}

TEST(lsmas_provider_common, old_probe_json_keeps_compact_fallback_labels) {
    auto const tracks = ParseTrackChoicesJson(R"json({
        "streams": [
            {"index": -1, "type": "video", "codec": "invalid"},
            {"index": 3, "type": "video", "codec": "hevc"},
            {
                "index": 4,
                "type": "video",
                "codec": "av1",
                "width": 3840,
                "height": 0,
                "avg_frame_rate": {"num": 0, "den": 1}
            }
        ]
    })json", TrackType::Video);

    ASSERT_EQ(2U, tracks.size());
    EXPECT_EQ("Track 03: hevc", tracks[0].display_name);
    EXPECT_EQ("Track 04: av1", tracks[1].display_name);
}

TEST(lsmas_provider_common, frame_rates_keep_exact_rational_values) {
    auto const tracks = ParseTrackChoicesJson(R"json({
        "streams": [
            {
                "index": 1,
                "type": "video",
                "codec": "mpeg2video",
                "width": 720,
                "height": 576,
                "avg_frame_rate": {"num": 25, "den": 1}
            }
        ]
    })json", TrackType::Video);

    ASSERT_EQ(1U, tracks.size());
    EXPECT_EQ("Track 01: mpeg2video, 720x576, 25/1 fps", tracks[0].display_name);
}

TEST(lsmas_provider_common, audio_retry_recovers_transient_short_read) {
    std::vector<std::int64_t> read_starts;
    int calls = 0;
    std::int16_t buffer[4] = {};

    auto const frames = lsmas_provider::ReadAudioFramesWithRetry(
        buffer, 10, 4, sizeof(std::int16_t),
        [&](void *dst, std::int64_t start, std::int64_t count) {
            ++calls;
            read_starts.push_back(start);
            auto const deliver = calls == 1 ? 1 : count;
            auto *out = static_cast<std::int16_t *>(dst);
            for (std::int64_t i = 0; i < deliver; ++i)
                out[i] = 42;
            return deliver;
        });

    EXPECT_EQ(4, frames);
    EXPECT_EQ(2, calls);
    ASSERT_EQ(2u, read_starts.size());
    EXPECT_EQ(10, read_starts[0]);
    EXPECT_EQ(11, read_starts[1]);
    EXPECT_EQ(42, buffer[3]);
}

TEST(lsmas_provider_common, audio_retry_resumes_interleaved_frames_at_frame_boundaries) {
    int calls = 0;
    // Stereo int16: one frame is 4 bytes, matching LsmasAudioProvider.
    std::int16_t buffer[2 * 3] = {};

    auto const frames = lsmas_provider::ReadAudioFramesWithRetry(
        buffer, 0, 3, 2 * static_cast<std::int64_t>(sizeof(std::int16_t)),
        [&](void *dst, std::int64_t, std::int64_t count) {
            ++calls;
            auto const deliver = calls == 1 ? 2 : count;
            auto *out = static_cast<std::int16_t *>(dst);
            for (std::int64_t i = 0; i < deliver; ++i) {
                out[i * 2 + 0] = 100;
                out[i * 2 + 1] = -100;
            }
            return deliver;
        });

    ASSERT_EQ(3, frames);
    ASSERT_EQ(2, calls);
    for (std::size_t frame = 0; frame < 3; ++frame) {
        EXPECT_EQ(100, buffer[frame * 2 + 0]);
        EXPECT_EQ(-100, buffer[frame * 2 + 1]);
    }
}

TEST(lsmas_provider_common, audio_retry_throws_when_read_makes_no_progress) {
	int calls = 0;
	std::int16_t buffer[2] = {17, 23};

	EXPECT_THROW(lsmas_provider::ReadAudioFramesWithRetry(
					 buffer, 0, 2, sizeof(std::int16_t),
					 [&](void *, std::int64_t, std::int64_t) {
						 ++calls;
						 return 0;
					 }),
				 agi::AudioDecodeError);

	EXPECT_EQ(lsmas_provider::kAudioShortReadMaxAttempts, calls);
	EXPECT_EQ(17, buffer[0]);
	EXPECT_EQ(23, buffer[1]);
}

TEST(lsmas_provider_common, audio_retry_propagates_error_immediately) {
    int calls = 0;
    std::int16_t buffer[2] = {};

    auto const frames = lsmas_provider::ReadAudioFramesWithRetry(
        buffer, 0, 2, sizeof(std::int16_t),
        [&](void *, std::int64_t, std::int64_t) {
            ++calls;
            return -5;
        });

    EXPECT_EQ(-5, frames);
    EXPECT_EQ(1, calls);
}

TEST(lsmas_provider_common, audio_retry_throws_on_persistent_shortfall_without_zero_filling) {
	int calls = 0;
	std::int16_t buffer[5] = {17, 17, 17, 17, 17};

	EXPECT_THROW(lsmas_provider::ReadAudioFramesWithRetry(
					 buffer, 0, 5, sizeof(std::int16_t),
					 [&](void *dst, std::int64_t, std::int64_t) {
						 ++calls;
						 *static_cast<std::int16_t *>(dst) = 7;
						 return 1;
					 }),
				 agi::AudioDecodeError);

	EXPECT_EQ(lsmas_provider::kAudioShortReadMaxAttempts, calls);
	EXPECT_EQ(7, buffer[0]);
	EXPECT_EQ(7, buffer[2]);
	EXPECT_EQ(17, buffer[3]);
	EXPECT_EQ(17, buffer[4]);
}

TEST(lsmas_provider_common, audio_retry_recovers_on_last_attempt_after_no_progress) {
	int calls = 0;
	std::int16_t buffer[2] = {17, 23};

	auto const frames = lsmas_provider::ReadAudioFramesWithRetry(
		buffer, 10, 2, sizeof(std::int16_t),
		[&](void *dst, std::int64_t start, std::int64_t count) -> std::int64_t {
			++calls;
			EXPECT_EQ(10, start);
			EXPECT_EQ(2, count);
			if (calls < lsmas_provider::kAudioShortReadMaxAttempts)
				return 0;
			auto *out = static_cast<std::int16_t *>(dst);
			out[0] = 42;
			out[1] = -42;
			return count;
		});

	EXPECT_EQ(2, frames);
	EXPECT_EQ(lsmas_provider::kAudioShortReadMaxAttempts, calls);
	EXPECT_EQ(42, buffer[0]);
	EXPECT_EQ(-42, buffer[1]);
}

TEST(lsmas_provider_common, index_cache_uses_default_limits_without_options) {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-cache-defaults-%%%%%%%%");
	agi::fs::CreateDirectory(root);
	auto *previous_options = config::opt;
	auto cleanup = agi::make_scope_exit([&] {
		config::opt = previous_options;
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	});
	config::opt = nullptr;
	auto clean = [&] {
		auto done = std::make_shared<std::promise<void>>();
		auto result = done->get_future();
		aegisub::provider_index_cache::Clean(agi::fs::PathToString(root), "*.lwi",
			"Provider/LsmasNative/Cache/Size", "Provider/LsmasNative/Cache/Files", [done] { done->set_value(); });
		return result.wait_for(std::chrono::seconds(5));
	};
	for (int i = 0; i < 21; ++i)
		agi::fs::Touch(root / (std::to_string(i) + ".lwi"));
	auto const oldest = root / "0.lwi";
	auto const large = root / "1.lwi";
	auto const now = std::filesystem::file_time_type::clock::now();
	std::filesystem::last_write_time(oldest, now - std::chrono::hours(2));
	constexpr auto limit = 42 * 1024 * 1024;
	std::filesystem::resize_file(large, limit);
	ASSERT_EQ(std::future_status::ready, clean());
	EXPECT_FALSE(agi::fs::Exists(oldest));
	ASSERT_EQ(20, std::distance(std::filesystem::directory_iterator(root), std::filesystem::directory_iterator()));
	std::filesystem::resize_file(large, limit + 1);
	std::filesystem::last_write_time(large, now - std::chrono::hours(1));
	ASSERT_EQ(std::future_status::ready, clean());
	EXPECT_FALSE(agi::fs::Exists(large));
}

TEST(lsmas_provider_common, dolby_vision_companion_shares_the_index_file_and_size_limits) {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-lwi-cache-%%%%%%%%");
	agi::fs::CreateDirectory(root);
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	});
	for (auto name : {"old.lwi", "old.lwi.dovi", "new.lwi", "new.lwi.dovi"})
		agi::fs::Touch(root / name);
	std::filesystem::last_write_time(root / "old.lwi", std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));
	auto clean = [&] {
		auto done = std::make_shared<std::promise<void>>();
		auto result = done->get_future();
		CleanCache(root, "*.lwi", 1, 2, 0, [done] { done->set_value(); }, ".dovi");
		return result.wait_for(std::chrono::seconds(5));
	};
	ASSERT_EQ(std::future_status::ready, clean());
	ASSERT_TRUE(agi::fs::FileExists(root / "old.lwi.dovi"));
	std::filesystem::resize_file(root / "old.lwi.dovi", 2 * 1024 * 1024);
	ASSERT_EQ(std::future_status::ready, clean());
	EXPECT_FALSE(agi::fs::Exists(root / "old.lwi"));
	EXPECT_FALSE(agi::fs::Exists(root / "old.lwi.dovi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "new.lwi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "new.lwi.dovi"));
}

TEST(lsmas_provider_common, cache_cleanup_ignores_matching_directories) {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-cache-%%%%%%%%");
	agi::fs::CreateDirectory(root / "backup.lwi");
	agi::fs::CreateDirectory(root / "old.lwi.dovi");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	});
	agi::fs::Touch(root / "old.lwi");
	agi::fs::Touch(root / "new.lwi");
	std::filesystem::last_write_time(root / "old.lwi", std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));

	auto done = std::make_shared<std::promise<void>>();
	auto result = done->get_future();
	CleanCache(root, "*.lwi", 1, 1, 0, [done] { done->set_value(); }, ".dovi");
	ASSERT_EQ(std::future_status::ready, result.wait_for(std::chrono::seconds(5)));
	EXPECT_TRUE(std::filesystem::is_directory(root / "backup.lwi"));
	EXPECT_TRUE(std::filesystem::is_directory(root / "old.lwi.dovi"));
	EXPECT_FALSE(agi::fs::Exists(root / "old.lwi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "new.lwi"));
}

TEST(lsmas_provider_common, cache_cleanup_completes_when_its_directory_is_removed) {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-cache-removal-%%%%%%%%");
	agi::fs::CreateDirectory(root);
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	});
	for (int i = 0; i < 128; ++i) {
		auto index = std::to_string(i) + ".lwi";
		agi::fs::Touch(root / index);
		agi::fs::Touch(root / (index + ".dovi"));
	}

	auto done = std::make_shared<std::promise<void>>();
	auto result = done->get_future();
	CleanCache(root, "*.lwi", 1, 0, 0, [done] { done->set_value(); }, ".dovi");
	std::filesystem::remove_all(root);
	EXPECT_EQ(std::future_status::ready, result.wait_for(std::chrono::seconds(5)));
}

TEST(lsmas_provider_common, audio_provider_exposes_entire_shifted_timeline_as_ready) {
	if (!lsmas::IsAvailable())
		GTEST_SKIP() << "LsmasNative runtime unavailable: " << lsmas::GetLoadError();

	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-lsmas-timeline-%%%%%%%%");
	agi::fs::CreateDirectory(root);
	agi::Path paths;
	paths.SetToken("?local", root);
	auto *previous_path = config::path;
	config::path = &paths;
	auto restore_path = agi::make_scope_exit([&] {
		config::path = previous_path;
		std::error_code error;
		std::filesystem::remove_all(root, error);
	});

	for (auto const& [name, delay] : {std::pair{"positive-delay.mkv", 11520}, {"negative-delay.mkv", -11520}}) {
		SCOPED_TRACE(name);
		auto const fixture = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/audio" / name;
		auto const filename = agi::fs::PathToString(fixture);
		auto options = lsmas_provider::MakeAudioOpenOptions(-1, false);
		options.cache_index = 0;
		lsmas_provider::ErrorString error;
		auto const& api = lsmas::GetApi();
		auto *handle = api.audio_open_with_progress_utf8(filename.c_str(), &options, nullptr, nullptr, error.Out());
		ASSERT_NE(nullptr, handle) << error.Message("open failed");
		auto close = agi::make_scope_exit([&] { api.audio_close(handle); });
		lsmas_audio_info_t info{};
		ASSERT_EQ(0, api.audio_get_info(handle, &info, error.Out()));
		ASSERT_EQ(delay, info.delay_samples);
		ASSERT_EQ(23040, info.decoded_samples);
		ASSERT_EQ(23040 + delay, info.total_samples);

		auto provider = GetAudioProviderWithPreferred(fixture, "LsmasNative", nullptr, nullptr);
		ASSERT_EQ("LsmasNative", provider->GetMemoryStats().provider_name);
		EXPECT_EQ(info.total_samples, provider->GetNumSamples());
		EXPECT_EQ(info.total_samples, provider->GetDecodedSamples());
		std::array<int16_t, 64> samples{};
		provider->GetAudioChecked(samples.data(), provider->GetNumSamples() - samples.size(), samples.size());
		for (auto sample : samples)
			EXPECT_EQ(16384, sample);
		auto display = CreateAudioDisplaySource(provider.get());
		std::array<float, 64> displayed{};
		display->GetFloatAudio(displayed.data(), provider->GetNumSamples() - displayed.size(), displayed.size());
		for (auto sample : displayed)
			EXPECT_FLOAT_EQ(0.5f, sample);
	}
}

namespace {
struct CompressedAudioCacheCase {
	char const *name;
	char const *filename;
	int64_t frames;
	int sample_rate;
	bool disk_cache;
	bool exact_seek_samples;
	int channels = 2;
	int64_t leading_silence = 0;
	bool bipolar_tone = true;
};

class LsmasCompressedAudioCacheTest : public ::testing::TestWithParam<CompressedAudioCacheCase> {};
}

TEST_P(LsmasCompressedAudioCacheTest, complete_and_random_reads_match_uncached_audio) {
	if (!lsmas::IsAvailable())
		GTEST_SKIP() << "LsmasNative runtime unavailable: " << lsmas::GetLoadError();

	auto const& scenario = GetParam();
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-lsmas-compressed-%%%%%%%%");
	agi::fs::CreateDirectory(root);
	agi::Path paths;
	paths.SetToken("?local", root);
	auto *previous_path = config::path;
	auto *previous_options = config::opt;
	config::path = &paths;
	config::opt = nullptr;
	auto restore_config = agi::make_scope_exit([&] {
		config::path = previous_path;
		config::opt = previous_options;
		std::error_code error;
		std::filesystem::remove_all(root, error);
	});
	auto const fixture = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/audio" / scenario.filename;
	auto source = GetAudioProviderWithPreferred(fixture, "LsmasNative", nullptr, nullptr);
	ASSERT_EQ("LsmasNative", source->GetMemoryStats().provider_name);
	ASSERT_EQ(scenario.channels, source->GetChannels());
	ASSERT_EQ(2, source->GetBytesPerSample());
	ASSERT_FALSE(source->AreSamplesFloat());
	ASSERT_EQ(scenario.sample_rate, source->GetSampleRate());
	ASSERT_EQ(scenario.frames, source->GetNumSamples());
	ASSERT_EQ(scenario.frames, source->GetDecodedSamples());
	std::vector<int16_t> reference(static_cast<size_t>(scenario.frames) * scenario.channels, -32768);
	ASSERT_NO_THROW(source->GetAudioChecked(reference.data(), 0, scenario.frames));
	// All generated fixtures stay below full scale. Preserve the sentinel
	// check so a short write cannot pass, including the real A/V cache path.
	EXPECT_EQ(reference.end(), std::ranges::find(reference, int16_t{-32768}));
	EXPECT_TRUE(std::ranges::any_of(reference, [](int16_t sample) { return sample > 0; }));
	if (scenario.bipolar_tone)
		EXPECT_TRUE(std::ranges::any_of(reference, [](int16_t sample) { return sample < 0; }));
	if (scenario.leading_silence > 0)
		EXPECT_TRUE(std::all_of(reference.begin(), reference.begin() + scenario.leading_silence * scenario.channels,
								[](int16_t sample) { return sample == 0; }));
	EXPECT_TRUE(std::any_of(reference.begin() + scenario.leading_silence * scenario.channels,
							reference.begin() + (scenario.leading_silence + 1024) * scenario.channels,
							[](int16_t sample) { return sample > 0; }));

	auto cached_source = GetAudioProviderWithPreferred(fixture, "LsmasNative", nullptr, nullptr);
	ASSERT_EQ("LsmasNative", cached_source->GetMemoryStats().provider_name);
	auto cache = scenario.disk_cache
					 ? agi::CreateHDAudioProvider(std::move(cached_source), root)
					 : agi::CreateRAMAudioProvider(std::move(cached_source));
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (cache->GetDecodedSamples() < cache->GetNumSamples() && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	ASSERT_EQ(scenario.frames, cache->GetDecodedSamples());
	std::vector<int16_t> complete(reference.size(), -32768);
	ASSERT_NO_THROW(cache->GetAudioChecked(complete.data(), 0, scenario.frames));
	EXPECT_EQ(reference, complete);

	std::vector<std::pair<int64_t, int64_t>> ranges{
		{scenario.frames - 1, 1}, {0, 128}, {scenario.frames - 127, 256}, {-64, 128}, {scenario.frames / 2, 1024}, {1, 129}, {scenario.frames, 64}, {-128, 64}, {0, scenario.frames}};
	std::mt19937_64 random(0x5A17);
	for (int index = 0; index < 16; ++index)
		ranges.emplace_back(static_cast<int64_t>(random() % scenario.frames), 1 + random() % 2048);
	for (auto const [start, count] : ranges) {
		SCOPED_TRACE(start);
		SCOPED_TRACE(count);
		std::vector<int16_t> expected(static_cast<size_t>(count) * scenario.channels, 0);
		for (int64_t frame = 0; frame < count; ++frame) {
			auto const source_frame = start + frame;
			if (source_frame >= 0 && source_frame < scenario.frames)
				std::ranges::copy_n(reference.data() + source_frame * scenario.channels, scenario.channels,
									expected.data() + frame * scenario.channels);
		}
		std::vector<int16_t> uncached(expected.size(), -32768);
		std::vector<int16_t> cached(expected.size(), -32768);
		ASSERT_NO_THROW(source->GetAudioChecked(uncached.data(), start, count));
		ASSERT_NO_THROW(cache->GetAudioChecked(cached.data(), start, count));
		if (scenario.exact_seek_samples)
			EXPECT_EQ(expected, uncached);
		else {
			// AAC noise substitution and Opus seek/preroll can differ from a
			// full sequential decode. Both caches must preserve that PCM exactly.
			EXPECT_EQ(uncached.end(), std::ranges::find(uncached, int16_t{-32768}));
			for (int64_t frame = 0; frame < count; ++frame) {
				if (start + frame < 0 || start + frame >= scenario.frames) {
					for (int channel = 0; channel < scenario.channels; ++channel)
						EXPECT_EQ(0, uncached[frame * scenario.channels + channel]);
				}
			}
			auto const first_frame = std::clamp<int64_t>(start, 0, scenario.frames);
			auto const last_frame = std::clamp<int64_t>(start + count, 0, scenario.frames);
			auto const two_periods = (static_cast<int64_t>(scenario.sample_rate) * 2 + 996) / 997;
			if (last_frame - first_frame >= two_periods) {
				for (auto frame = first_frame; frame < last_frame; frame += two_periods) {
					// Anchor the final window at the end of the valid range so a
					// successful prefix cannot hide a zero-filled decoder shortfall.
					auto const window_first = std::min(frame, last_frame - two_periods);
					auto const window_last = window_first + two_periods;
					auto const actual_first = uncached.begin() + (window_first - start) * scenario.channels;
					auto const actual_last = uncached.begin() + (window_last - start) * scenario.channels;
					auto const expected_first = reference.begin() + window_first * scenario.channels;
					auto const expected_last = reference.begin() + window_last * scenario.channels;
					// Preserve genuine codec padding while rejecting lost tone data.
					if (std::ranges::any_of(expected_first, expected_last, [](int16_t sample) { return sample > 0; }))
						EXPECT_TRUE(std::ranges::any_of(actual_first, actual_last, [](int16_t sample) { return sample > 0; }));
					if (std::ranges::any_of(expected_first, expected_last, [](int16_t sample) { return sample < 0; }))
						EXPECT_TRUE(std::ranges::any_of(actual_first, actual_last, [](int16_t sample) { return sample < 0; }));
				}
			}
		}
		EXPECT_EQ(expected, cached);
	}
}

INSTANTIATE_TEST_SUITE_P(
	CompressedAudio,
	LsmasCompressedAudioCacheTest,
	::testing::Values(
		CompressedAudioCacheCase{"Mp3Ram", "synthetic-tone.mp3", 44673, 44100, false, true},
		CompressedAudioCacheCase{"Mp3Disk", "synthetic-tone.mp3", 44673, 44100, true, true},
		CompressedAudioCacheCase{"AacRam", "synthetic-tone.m4a", 44673, 44100, false, false},
		CompressedAudioCacheCase{"AacDisk", "synthetic-tone.m4a", 44673, 44100, true, false},
		CompressedAudioCacheCase{"OpusRam", "synthetic-tone.opus", 48624, 48000, false, false},
		CompressedAudioCacheCase{"OpusDisk", "synthetic-tone.opus", 48624, 48000, true, false},
		CompressedAudioCacheCase{"AacAvZeroRam", "aac-av-zero.mp4", 57600, 48000, false, false, 1, 0, false},
		CompressedAudioCacheCase{"AacAvZeroDisk", "aac-av-zero.mp4", 57600, 48000, true, false, 1, 0, false},
		CompressedAudioCacheCase{"AacAvPositiveRam", "aac-av-positive.mp4", 57568, 48000, false, false, 1, 10464, false},
		CompressedAudioCacheCase{"AacAvPositiveDisk", "aac-av-positive.mp4", 57568, 48000, true, false, 1, 10464, false},
		CompressedAudioCacheCase{"AacAvNegativeRam", "aac-av-negative.mp4", 46080, 48000, false, false, 1, 0, false},
		CompressedAudioCacheCase{"AacAvNegativeDisk", "aac-av-negative.mp4", 46080, 48000, true, false, 1, 0, false}),
	[](auto const& info) { return info.param.name; });
