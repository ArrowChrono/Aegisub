#include <main.h>

#include "../../src/audio_levels.h"
#include "../../src/include/aegisub/audio_player.h"

#include <libaegisub/fs.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>
#include <libaegisub/scope_exit.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
class RecordingPlayer final : public AudioPlayer {
	public:
	std::vector<double> volumes;

	RecordingPlayer() : AudioPlayer(nullptr) {}
	void Play(int64_t, int64_t) override {}
	void Stop() override {}
	bool IsPlaying() override { return false; }
	int64_t GetEndPosition() override { return 0; }
	int64_t GetCurrentPosition() override { return 0; }
	void SetEndPosition(int64_t) override {}
	void SetVolume(double value) override { volumes.push_back(value); }
};

constexpr char settings[] = R"({"Audio":{
	"Link":true,"Spectrum":true,"Zoom":{"Vertical":25},"Volume":80
}})";
}

TEST(audio_levels, legacy_volume_follows_linked_zoom) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	RecordingPlayer player;
	AudioLevels levels(options);
	levels.OnPlayerOpened(player);
	ASSERT_EQ(1u, player.volumes.size());
	EXPECT_DOUBLE_EQ(0.125, player.volumes.front());
	EXPECT_TRUE(levels.IsLinked());
	levels.SetVerticalPosition(75, &player);
	ASSERT_EQ(2u, player.volumes.size());
	EXPECT_DOUBLE_EQ(3.375, player.volumes.back());
	EXPECT_EQ(75, levels.VolumePosition());
	EXPECT_EQ(75, options.Get("Audio/Volume")->GetInt());
	EXPECT_EQ(75, levels.VerticalPosition());
}

TEST(audio_levels, silent_playback_survives_relink_reopen_and_restart) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	RecordingPlayer player;
	{
		AudioLevels levels(options);
		levels.OnPlayerOpened(player);
		levels.ToggleLink();
		levels.SetVolumePosition(0, &player);
		ASSERT_EQ(2u, player.volumes.size());
		EXPECT_DOUBLE_EQ(0.0, player.volumes.back());
		for (int cycle = 0; cycle < 2; ++cycle) {
			levels.ToggleLink();
			options.Get("Audio/Spectrum")->SetBool(false);
			EXPECT_TRUE(levels.IsLinked());
			EXPECT_EQ(1, levels.VerticalPosition());
			EXPECT_NEAR(0.000008, levels.AmplitudeScale(), 1e-12);
			EXPECT_EQ(0, levels.VolumePosition());
			options.Get("Audio/Spectrum")->SetBool(true);
			levels.ToggleLink();
			EXPECT_FALSE(levels.IsLinked());
			EXPECT_EQ(0, levels.VolumePosition());
		}
		levels.ToggleLink();
		EXPECT_EQ(0, options.Get("Audio/Volume")->GetInt());
		EXPECT_EQ(1, options.Get("Audio/Zoom/Vertical")->GetInt());
		EXPECT_EQ(2u, player.volumes.size());
		RecordingPlayer reopened;
		levels.OnPlayerOpened(reopened);
		EXPECT_EQ(std::vector<double>{0.0}, reopened.volumes);
	}
	RecordingPlayer restarted;
	AudioLevels levels(options);
	levels.OnPlayerOpened(restarted);
	EXPECT_EQ(std::vector<double>{0.0}, restarted.volumes);
	levels.StepVertical(-1, &restarted);
	levels.SetVerticalPosition(1, &restarted);
	EXPECT_EQ(0, levels.VolumePosition());
	EXPECT_EQ(std::vector<double>{0.0}, restarted.volumes);
	levels.SetVerticalPosition(50, &restarted);
	ASSERT_EQ(2u, restarted.volumes.size());
	EXPECT_DOUBLE_EQ(1.0, restarted.volumes.back());
}

TEST(audio_levels, saved_profile_restores_mute_without_a_panel) {
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-audio-levels-%%%%%%%%.json");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
		EXPECT_FALSE(error) << error.message();
	});
	{
		agi::Options options(path, settings, agi::Options::FLUSH_SKIP);
		AudioLevels levels(options);
		levels.ToggleLink();
		levels.SetVerticalPosition(57, nullptr);
		levels.SetVolumePosition(0, nullptr);
		options.Flush();
	}
	agi::Options restored(path, settings, agi::Options::FLUSH_SKIP);
	restored.ConfigUser();
	RecordingPlayer player;
	AudioLevels levels(restored);
	levels.OnPlayerOpened(player);
	EXPECT_FALSE(levels.IsLinked());
	EXPECT_EQ(57, levels.VerticalPosition());
	EXPECT_EQ(57, restored.Get("Audio/Zoom/Vertical")->GetInt());
	EXPECT_EQ(std::vector<double>{0.0}, player.volumes);
}

TEST(audio_levels, independent_volume_survives_mode_changes_and_relinking) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	options.Get("Audio/Link")->SetBool(false);
	RecordingPlayer player;
	AudioLevels levels(options);
	levels.OnPlayerOpened(player);
	levels.SetVerticalPosition(0, &player);
	EXPECT_EQ(1, levels.VerticalPosition());
	levels.StepVertical(2, &player);
	EXPECT_EQ(7, levels.VerticalPosition());
	levels.SetVolumePosition(50, &player);
	options.Get("Audio/Spectrum")->SetBool(false);
	EXPECT_FALSE(levels.IsLinked());
	EXPECT_EQ(7, levels.VerticalPosition());
	levels.ToggleLink();
	EXPECT_TRUE(levels.IsLinked());
	EXPECT_EQ(50, levels.VerticalPosition());
	ASSERT_EQ(2u, player.volumes.size());
	EXPECT_DOUBLE_EQ(4.096, player.volumes.front());
	EXPECT_DOUBLE_EQ(1.0, player.volumes.back());
}

TEST(audio_levels, rebuilt_controls_follow_live_options_without_reapplying_volume) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	RecordingPlayer player;
	AudioLevels levels(options);
	levels.OnPlayerOpened(player);
	int retired = 0;
	{
		agi::signal::Connection previous = levels.AddChangeListener([&] { ++retired; });
		levels.ToggleLink();
		EXPECT_EQ(1, retired);
	}
	int position = -1;
	agi::signal::Connection replacement = levels.AddChangeListener([&] { position = levels.VerticalPosition(); });
	levels.SetVerticalPosition(40, &player);
	EXPECT_EQ(40, position);
	EXPECT_FALSE(levels.IsLinked());
	levels.ToggleLink();
	EXPECT_TRUE(levels.IsLinked());
	EXPECT_EQ(25, position);
	EXPECT_EQ(1, retired);
	EXPECT_EQ(1u, player.volumes.size());
}

TEST(audio_levels, retired_spectrum_preferences_preserve_playback_and_restore_a_supported_palette) {
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-audio-profile-%%%%%%%%.json");
	auto cleanup = agi::make_scope_exit([&] { agi::fs::Remove(path); });
	for (auto const *file : {"src/libresrc/default_config.json", "src/libresrc/osx/default_config.json"}) {
		SCOPED_TRACE(file);
		std::ifstream stream(std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / file, std::ios::binary);
		ASSERT_TRUE(stream);
		std::string const defaults(std::istreambuf_iterator<char>(stream), {});
		agi::Options options(path, {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);
		auto const palette = options.Get("Colour/Audio Display/Spectrum")->GetString();
		{
			std::ofstream profile(path);
			ASSERT_TRUE(profile);
			profile << R"({"Colour":{"Audio Display":{"Spectrum":"Ember"}},
				"Audio":{"Link":true,"Volume":75,"Zoom":{"Vertical":25},"Spectrum":true,
				"Renderer":{"Spectrum":{"Level Mode":1,"Gain dB":12.0,"Range dB":65,
				"Computation Mode":1,"FreqCurve":4,"Mono Mix Mode":2}}}})";
		}
		options.ConfigUser();
		AudioLevels levels(options);
		RecordingPlayer player;
		levels.OnPlayerOpened(player);
		EXPECT_EQ(palette, options.Get("Colour/Audio Display/Spectrum")->GetString());
		EXPECT_TRUE(levels.IsLinked());
		EXPECT_EQ(75, levels.VerticalPosition());
		EXPECT_EQ(std::vector<double>{3.375}, player.volumes);
		EXPECT_EQ(1, options.Get("Audio/Renderer/Spectrum/Computation Mode")->GetInt());
		EXPECT_EQ(4, options.Get("Audio/Renderer/Spectrum/FreqCurve")->GetInt());
		EXPECT_EQ(2, options.Get("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt());
		options.Flush();
		std::ifstream saved(path);
		ASSERT_TRUE(saved);
		std::string const config(std::istreambuf_iterator<char>(saved), {});
		for (auto key : {"Ember", "Level Mode", "Gain dB", "Range dB"})
			EXPECT_EQ(std::string::npos, config.find(key)) << key;
	}
}
