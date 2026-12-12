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
#include <limits>
#include <sstream>
#include <string>
#include <utility>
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
	"Link":true,"Spectrum":true,"Zoom":{"Vertical":25},"Volume":80,
	"Renderer":{"Spectrum":{"Level Mode":0,"Gain dB":12.0,"Range dB":65,
		"Computation Mode":1,"FreqCurve":4,"Mono Mix Mode":2}}
}})";
}

TEST(audio_levels, new_and_existing_profiles_keep_the_legacy_curve) {
	for (auto const *file : {"src/libresrc/default_config.json", "src/libresrc/osx/default_config.json"}) {
		SCOPED_TRACE(file);
		std::ifstream stream(std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / file, std::ios::binary);
		ASSERT_TRUE(stream);
		std::string const defaults(std::istreambuf_iterator<char>(stream), {});
		agi::Options options("", {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);
		auto check_defaults = [&] {
			EXPECT_EQ(0, options.Get("Audio/Renderer/Spectrum/Level Mode")->GetInt());
			EXPECT_EQ(65, options.Get("Audio/Renderer/Spectrum/Range dB")->GetInt());
			EXPECT_DOUBLE_EQ(12.0, options.Get("Audio/Renderer/Spectrum/Gain dB")->GetDouble());
		};
		EXPECT_NO_THROW(check_defaults());
		std::istringstream legacy(R"({"Audio":{"Renderer":{"Spectrum":{"Computation Mode":1,"FreqCurve":4,"Mono Mix Mode":2}}}})");
		options.ConfigNext(legacy);
		EXPECT_NO_THROW(check_defaults());
		EXPECT_EQ(1, options.Get("Audio/Renderer/Spectrum/Computation Mode")->GetInt());
		EXPECT_EQ(4, options.Get("Audio/Renderer/Spectrum/FreqCurve")->GetInt());
		EXPECT_EQ(2, options.Get("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt());
	}
}

TEST(audio_levels, legacy_volume_follows_linked_zoom_until_dbfs) {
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
	levels.SelectDbfs(true);
	EXPECT_TRUE(levels.IsDbfs());
	EXPECT_FALSE(levels.IsLinked());
	EXPECT_EQ(75, levels.VolumePosition());
	EXPECT_EQ(75, options.Get("Audio/Volume")->GetInt());
	EXPECT_EQ(60, levels.VerticalPosition());
	levels.ToggleLink();
	EXPECT_TRUE(options.Get("Audio/Link")->GetBool());
	EXPECT_EQ(2u, player.volumes.size());
}

TEST(audio_levels, gain_and_wheel_never_drive_playback_or_legacy_zoom) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	AudioLevels levels(options);
	RecordingPlayer player;
	levels.OnPlayerOpened(player);
	levels.SelectDbfs(true);
	for (auto const [position, gain] : {std::pair{0, -24.0}, {40, 0.0}, {60, 12.0}, {100, 36.0}}) {
		levels.SetVerticalPosition(position, &player);
		EXPECT_EQ(position, levels.VerticalPosition());
		EXPECT_DOUBLE_EQ(gain, options.Get("Audio/Renderer/Spectrum/Gain dB")->GetDouble());
	}
	levels.StepVertical(-1, &player);
	EXPECT_EQ(97, levels.VerticalPosition());
	EXPECT_DOUBLE_EQ(34.2, options.Get("Audio/Renderer/Spectrum/Gain dB")->GetDouble());
	levels.StepVertical(2, &player);
	EXPECT_EQ(100, levels.VerticalPosition());
	levels.StepVertical(-40, &player);
	EXPECT_EQ(0, levels.VerticalPosition());
	EXPECT_EQ(25, options.Get("Audio/Zoom/Vertical")->GetInt());
	EXPECT_EQ(25, options.Get("Audio/Volume")->GetInt());
	EXPECT_EQ(1u, player.volumes.size());
}

TEST(audio_levels, malformed_preferences_cannot_select_an_invalid_display_level) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	options.Get("Audio/Renderer/Spectrum/Level Mode")->SetInt(2);
	options.Get("Audio/Renderer/Spectrum/Range dB")->SetInt(51);
	AudioLevels levels(options);
	EXPECT_FALSE(levels.IsDbfs());
	EXPECT_EQ(65, levels.RangeDb());
	levels.SelectDbfs(true);
	auto *gain = options.Get("Audio/Renderer/Spectrum/Gain dB");
	gain->SetDouble(-30.0);
	EXPECT_EQ(0, levels.VerticalPosition());
	gain->SetDouble(40.0);
	EXPECT_EQ(100, levels.VerticalPosition());
	gain->SetDouble(-std::numeric_limits<double>::infinity());
	EXPECT_EQ(0, levels.VerticalPosition());
	gain->SetDouble(std::numeric_limits<double>::infinity());
	EXPECT_EQ(100, levels.VerticalPosition());
	gain->SetDouble(std::numeric_limits<double>::quiet_NaN());
	EXPECT_EQ(60, levels.VerticalPosition());
}

TEST(audio_levels, silent_playback_survives_relink_reopen_and_restart) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	RecordingPlayer player;
	{
		AudioLevels levels(options);
		levels.OnPlayerOpened(player);
		levels.SelectDbfs(true);
		levels.SetVolumePosition(0, &player);
		ASSERT_EQ(2u, player.volumes.size());
		EXPECT_DOUBLE_EQ(0.0, player.volumes.back());
		for (int cycle = 0; cycle < 2; ++cycle) {
			options.Get("Audio/Spectrum")->SetBool(false);
			EXPECT_TRUE(levels.IsLinked());
			EXPECT_EQ(1, levels.VerticalPosition());
			EXPECT_NEAR(0.000008, levels.AmplitudeScale(), 1e-12);
			EXPECT_EQ(0, levels.VolumePosition());
			options.Get("Audio/Spectrum")->SetBool(true);
			EXPECT_EQ(60, levels.VerticalPosition());
			EXPECT_EQ(0, levels.VolumePosition());
		}
		levels.SelectDbfs(false);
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

TEST(audio_levels, saved_dbfs_profile_restores_mute_without_a_panel) {
	auto const path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-audio-levels-%%%%%%%%.json");
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code error;
		std::filesystem::remove(path, error);
		EXPECT_FALSE(error) << error.message();
	});
	{
		agi::Options options(path, settings, agi::Options::FLUSH_SKIP);
		AudioLevels levels(options);
		levels.SelectDbfs(true);
		levels.SelectRange(80);
		levels.SetVerticalPosition(57, nullptr);
		levels.SetVolumePosition(0, nullptr);
		options.Flush();
	}
	agi::Options restored(path, settings, agi::Options::FLUSH_SKIP);
	restored.ConfigUser();
	RecordingPlayer player;
	AudioLevels levels(restored);
	levels.OnPlayerOpened(player);
	EXPECT_TRUE(levels.IsDbfs());
	EXPECT_EQ(80, levels.RangeDb());
	EXPECT_EQ(57, levels.VerticalPosition());
	EXPECT_DOUBLE_EQ(10.2, restored.Get("Audio/Renderer/Spectrum/Gain dB")->GetDouble());
	EXPECT_EQ(25, restored.Get("Audio/Zoom/Vertical")->GetInt());
	EXPECT_EQ(std::vector<double>{0.0}, player.volumes);
}

TEST(audio_levels, restored_dbfs_volume_wins_on_waveform_and_skia_fallback) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	options.Get("Audio/Renderer/Spectrum/Level Mode")->SetInt(1);
	options.Get("Audio/Renderer/Spectrum/Gain dB")->SetDouble(-12.0);
	RecordingPlayer player;
	AudioLevels levels(options);
	levels.OnPlayerOpened(player);
	ASSERT_EQ(1u, player.volumes.size());
	EXPECT_DOUBLE_EQ(4.096, player.volumes.front());
	EXPECT_EQ(20, levels.VerticalPosition());
	levels.SetVolumePosition(75, &player);
	ASSERT_EQ(2u, player.volumes.size());
	EXPECT_DOUBLE_EQ(3.375, player.volumes.back());
	levels.SetDbfsSupported(false);
	EXPECT_FALSE(levels.DbfsSupported());
	EXPECT_FALSE(levels.IsDbfs());
	EXPECT_TRUE(levels.IsLinked());
	EXPECT_EQ(75, levels.VerticalPosition());
	EXPECT_DOUBLE_EQ(3.375, levels.AmplitudeScale());
	levels.SelectDbfs(false);
	levels.SelectRange(50);
	EXPECT_EQ(1, options.Get("Audio/Renderer/Spectrum/Level Mode")->GetInt());
	EXPECT_EQ(65, options.Get("Audio/Renderer/Spectrum/Range dB")->GetInt());
	levels.SetDbfsSupported(true);
	EXPECT_TRUE(levels.DbfsSupported());
	EXPECT_TRUE(levels.IsDbfs());
	EXPECT_EQ(20, levels.VerticalPosition());
	options.Get("Audio/Spectrum")->SetBool(false);
	EXPECT_TRUE(levels.IsLinked());
	EXPECT_EQ(75, options.Get("Audio/Zoom/Vertical")->GetInt());
	levels.SetVolumePosition(10, &player);
	EXPECT_EQ(75, levels.VolumePosition());
	EXPECT_EQ(2u, player.volumes.size());
	levels.StepVertical(-25, &player);
	EXPECT_EQ(1, levels.VerticalPosition());
	ASSERT_EQ(3u, player.volumes.size());
	EXPECT_NEAR(0.000008, player.volumes.back(), 1e-12);
}

TEST(audio_levels, independent_volume_and_ranges_survive_mode_changes) {
	agi::Options options("", settings, agi::Options::FLUSH_SKIP);
	options.Get("Audio/Link")->SetBool(false);
	RecordingPlayer player;
	AudioLevels levels(options);
	levels.OnPlayerOpened(player);
	levels.SetVerticalPosition(0, &player);
	EXPECT_EQ(1, levels.VerticalPosition());
	levels.SelectRange(80);
	EXPECT_EQ(65, levels.RangeDb());
	levels.SelectDbfs(true);
	for (int range : {50, 65, 80}) {
		levels.SelectRange(range);
		EXPECT_EQ(range, options.Get("Audio/Renderer/Spectrum/Range dB")->GetInt());
	}
	levels.SelectRange(60);
	levels.SetVerticalPosition(57, &player);
	levels.SetVolumePosition(50, &player);
	levels.SelectDbfs(false);
	EXPECT_FALSE(levels.IsLinked());
	EXPECT_EQ(1, levels.VerticalPosition());
	levels.SelectDbfs(true);
	EXPECT_EQ(57, levels.VerticalPosition());
	EXPECT_EQ(80, levels.RangeDb());
	EXPECT_EQ(1, options.Get("Audio/Renderer/Spectrum/Computation Mode")->GetInt());
	EXPECT_EQ(4, options.Get("Audio/Renderer/Spectrum/FreqCurve")->GetInt());
	EXPECT_EQ(2, options.Get("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt());
	levels.SelectDbfs(false);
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
		levels.SelectDbfs(true);
		EXPECT_EQ(1, retired);
	}
	int position = -1;
	agi::signal::Connection replacement = levels.AddChangeListener([&] { position = levels.VerticalPosition(); });
	options.Get("Audio/Renderer/Spectrum/Gain dB")->SetDouble(0.0);
	EXPECT_EQ(40, position);
	options.Get("Audio/Renderer/Spectrum/Level Mode")->SetInt(0);
	EXPECT_EQ(25, position);
	options.Get("Audio/Link")->SetBool(false);
	EXPECT_FALSE(levels.IsLinked());
	levels.ToggleLink();
	EXPECT_TRUE(levels.IsLinked());
	EXPECT_EQ(1, retired);
	EXPECT_EQ(1u, player.volumes.size());
}
