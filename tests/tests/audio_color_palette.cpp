#include <main.h>

#include "../../src/audio_color_palette.h"
#include "../../src/audio_colorscheme.h"
#include "../../src/audio_rendering_style.h"
#include "../../src/options.h"

#include <libaegisub/exception.h>

#include <array>
#include <string>
#include <utility>

namespace {
using Rgb = std::array<unsigned char, 3>;

class audio_color_palette : public ::testing::Test {
	protected:
	agi::Options options{"", R"({"Colour":{"Schemes":{"Palette Test":{
        "Normal":{"Hue Offset":0.0,"Hue Scale":0.0,"Saturation Offset":0.0,"Saturation Scale":0.0,"Lightness Offset":0.0,"Lightness Scale":255.0},
        "Inactive":{"Hue Offset":0.0,"Hue Scale":0.0,"Saturation Offset":255.0,"Saturation Scale":0.0,"Lightness Offset":128.0,"Lightness Scale":0.0},
        "Selection":{"Hue Offset":85.0,"Hue Scale":0.0,"Saturation Offset":255.0,"Saturation Scale":0.0,"Lightness Offset":128.0,"Lightness Scale":0.0},
        "Primary":{"Hue Offset":171.0,"Hue Scale":0.0,"Saturation Offset":255.0,"Saturation Scale":0.0,"Lightness Offset":128.0,"Lightness Scale":0.0}
    }}}})",
						 agi::Options::FLUSH_SKIP};
	agi::Options *previous_options = nullptr;

	void SetUp() override { previous_options = std::exchange(config::opt, &options); }
	void TearDown() override { config::opt = previous_options; }

	void NormalOption(std::string const& name, double value) {
		options.Get("Colour/Schemes/Palette Test/Normal/" + name)->SetDouble(value);
	}
};

struct StyleColor {
	AudioRenderingStyle style;
	Rgb color;
};
constexpr std::array style_colors{
	StyleColor{.style = AudioStyle_Normal, .color = {127, 127, 127}},
	StyleColor{.style = AudioStyle_Inactive, .color = {255, 0, 0}},
	StyleColor{.style = AudioStyle_Selected, .color = {0, 255, 0}},
	StyleColor{.style = AudioStyle_Primary, .color = {0, 0, 255}},
};
}

TEST_F(audio_color_palette, configured_styles_map_to_known_rgb) {
	for (auto const& expected : style_colors) {
		SCOPED_TRACE(static_cast<int>(expected.style));
		AudioColorPalette palette(2, "Palette Test", expected.style);
		EXPECT_EQ(expected.color, palette.Rgb(0.5f));
	}
}

TEST_F(audio_color_palette, preserves_precision_truncation_and_inclusive_endpoint) {
	struct Sample {
		int precision;
		float value;
		unsigned char gray;
	};
	for (auto const& sample : std::array{
			 Sample{.precision = 0, .value = 0.5f, .gray = 0}, Sample{.precision = 0, .value = 1.f, .gray = 255},
			 Sample{.precision = 1, .value = 0.375f, .gray = 0}, Sample{.precision = 2, .value = 0.375f, .gray = 63}, Sample{.precision = 3, .value = 0.375f, .gray = 95},
			 Sample{.precision = 2, .value = 0.f, .gray = 0}, Sample{.precision = 2, .value = 0.249f, .gray = 0}, Sample{.precision = 2, .value = 0.25f, .gray = 63},
			 Sample{.precision = 2, .value = 0.499f, .gray = 63}, Sample{.precision = 2, .value = 0.5f, .gray = 127}, Sample{.precision = 2, .value = 0.999f, .gray = 191},
			 Sample{.precision = 2, .value = 1.f, .gray = 255}, Sample{.precision = 2, .value = 1.25f, .gray = 255}}) {
		SCOPED_TRACE(::testing::Message() << "precision=" << sample.precision << " value=" << sample.value);
		AudioColorPalette palette(sample.precision, "Palette Test", AudioStyle_Normal);
		EXPECT_EQ((Rgb{sample.gray, sample.gray, sample.gray}), palette.Rgb(sample.value));
	}
}

TEST_F(audio_color_palette, applies_hue_saturation_offsets_and_scales_before_clamping) {
	NormalOption("Hue Offset", -42.9);
	NormalOption("Hue Scale", 85.9);
	NormalOption("Saturation Offset", 300.0);
	NormalOption("Saturation Scale", -45.0);
	NormalOption("Lightness Offset", 128.0);
	NormalOption("Lightness Scale", 0.0);
	AudioColorPalette palette(1, "Palette Test", AudioStyle_Normal);
	EXPECT_EQ((Rgb{255, 0, 0}), palette.Rgb(0.f));
	EXPECT_EQ((Rgb{255, 0, 0}), palette.Rgb(0.5f));
	EXPECT_EQ((Rgb{255, 255, 0}), palette.Rgb(1.f));
}

TEST_F(audio_color_palette, truncates_and_clamps_scaled_lightness) {
	NormalOption("Lightness Offset", -10.5);
	NormalOption("Lightness Scale", 276.0);
	AudioColorPalette palette(1, "Palette Test", AudioStyle_Normal);
	EXPECT_EQ((Rgb{0, 0, 0}), palette.Rgb(0.f));
	EXPECT_EQ((Rgb{127, 127, 127}), palette.Rgb(0.5f));
	EXPECT_EQ((Rgb{255, 255, 255}), palette.Rgb(1.f));
}

TEST_F(audio_color_palette, scales_saturation_from_gray_to_chromatic_endpoint) {
	NormalOption("Saturation Scale", 255.0);
	NormalOption("Lightness Offset", 128.0);
	NormalOption("Lightness Scale", 0.0);
	AudioColorPalette palette(1, "Palette Test", AudioStyle_Normal);
	EXPECT_EQ((Rgb{128, 128, 128}), palette.Rgb(0.f));
	EXPECT_EQ((Rgb{255, 0, 0}), palette.Rgb(1.f));
}

TEST_F(audio_color_palette, construction_captures_the_current_configuration) {
	AudioColorPalette original(2, "Palette Test", AudioStyle_Normal);
	NormalOption("Lightness Offset", 255.0);
	NormalOption("Lightness Scale", 0.0);
	AudioColorPalette changed(2, "Palette Test", AudioStyle_Normal);
	EXPECT_EQ((Rgb{127, 127, 127}), original.Rgb(0.5f));
	EXPECT_EQ((Rgb{255, 255, 255}), changed.Rgb(0.5f));
}

TEST_F(audio_color_palette, rejects_unknown_style_and_missing_scheme) {
	EXPECT_THROW(AudioColorPalette(2, "Palette Test", AudioStyle_MAX), agi::InternalError);
	EXPECT_THROW(AudioColorPalette(2, "Missing Palette", AudioStyle_Normal), agi::InternalError);
}

TEST_F(audio_color_palette, wx_adapter_preserves_channels_and_writes_exactly_three_bytes) {
	for (auto const& expected : style_colors) {
		SCOPED_TRACE(static_cast<int>(expected.style));
		AudioColorScheme scheme(2, "Palette Test", expected.style);
		auto const color = scheme.get(0.5f);
		EXPECT_EQ(expected.color[0], color.Red());
		EXPECT_EQ(expected.color[1], color.Green());
		EXPECT_EQ(expected.color[2], color.Blue());
		EXPECT_EQ(255, color.Alpha());
		std::array<unsigned char, 5> pixel{17, 29, 41, 53, 71};
		scheme.map(0.5f, pixel.data() + 1);
		EXPECT_EQ((std::array<unsigned char, 5>{17, expected.color[0], expected.color[1], expected.color[2], 71}), pixel);
	}
}
