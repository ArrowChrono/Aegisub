#include <main.h>

#include "../../src/audio_colorscheme.h"
#include "../../src/audio_rendering_style.h"
#include "../../src/options.h"

#include <array>

namespace {
constexpr int precision = 12;
constexpr int steps = 1 << precision;

int GrayLevel(AudioColorScheme const& scheme, float level) {
	std::array<unsigned char, 3> rgb;
	scheme.map(level, rgb.data());
	int const luma = (2126 * rgb[0]) + (7152 * rgb[1]) + (722 * rgb[2]);
	return (luma + 5000) / 10000;
}

class AudioColorSchemeTest : public testing::Test {
	agi::Options options{"", {"{}", 2}, agi::Options::FLUSH_SKIP};
	agi::Options *previous_options = config::opt;

	void SetUp() override { config::opt = &options; }
	void TearDown() override { config::opt = previous_options; }
};
}

TEST_F(AudioColorSchemeTest, ember_weak_levels_rise_monotonically_in_grayscale) {
	for (int style = AudioStyle_Normal; style < AudioStyle_MAX; ++style) {
		SCOPED_TRACE(style);
		AudioColorScheme const palette(precision, "Ember", style);
		int const silence = GrayLevel(palette, 0.F);
		EXPECT_GE(GrayLevel(palette, 0.0625F) - silence, 8);
		EXPECT_GE(GrayLevel(palette, 1.F) - silence, 100);

		int previous = silence;
		for (int i = 1; i <= steps; ++i) {
			int const gray = GrayLevel(palette, static_cast<float>(i) / steps);
			ASSERT_GE(gray, previous) << i;
			previous = gray;
		}
	}
}

TEST_F(AudioColorSchemeTest, ember_styles_are_distinct_at_equal_levels_in_grayscale) {
	std::array const palettes{
		AudioColorScheme(precision, "Ember", AudioStyle_Inactive),
		AudioColorScheme(precision, "Ember", AudioStyle_Normal),
		AudioColorScheme(precision, "Ember", AudioStyle_Selected),
		AudioColorScheme(precision, "Ember", AudioStyle_Primary),
	};
	for (int i = 0; i <= steps; ++i) {
		float const level = static_cast<float>(i) / steps;
		int darker = GrayLevel(palettes.front(), level);
		for (size_t style = 1; style < palettes.size(); ++style) {
			int const gray = GrayLevel(palettes[style], level);
			ASSERT_GE(gray - darker, 8) << i << ", style " << style;
			darker = gray;
		}
	}
}
