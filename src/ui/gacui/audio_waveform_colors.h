#pragma once

#include "audio_color_palette.h"
#include "audio_rendering_style.h"
#include "audio_waveform.h"
#include "options.h"

#include <libaegisub/color.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace aegisub::gacui {

using AudioRgb = std::array<unsigned char, 3>;

inline constexpr char waveform_scheme_option[] = "Colour/Audio Display/Waveform";
inline constexpr char start_color_option[] = "Colour/Audio Display/Line boundary Start";
inline constexpr char end_color_option[] = "Colour/Audio Display/Line boundary End";
inline constexpr char inactive_color_option[] = "Colour/Audio Display/Line Boundary Inactive Line";
inline constexpr char cursor_color_option[] = "Colour/Audio Display/Play Cursor";

inline AudioRgb OpaqueRgb(agi::Color const& color) {
	return {color.r, color.g, color.b};
}

struct AudioWaveformStyleColors {
	AudioRgb background;
	AudioRgb peak;
	AudioRgb average;
	AudioRgb zero;
};

struct AudioChromeColors {
	AudioRgb dark;
	AudioRgb light;
};

inline std::array<AudioChromeColors, 2> ReadAudioChromeColors(std::string const& scheme) {
	auto const prefix = "Colour/Schemes/" + scheme;
	auto read = [&](char const *group) {
		auto const base = prefix + group;
		return AudioChromeColors{OpaqueRgb(OPT_GET(base + "Dark")->GetColor()), OpaqueRgb(OPT_GET(base + "Light")->GetColor())};
	};
	return {read("/UI/"), read("/UI Focused/")};
}

struct AudioWaveformColors {
	std::array<AudioWaveformStyleColors, AudioStyle_MAX> styles;
	std::array<AudioChromeColors, 2> chrome;
};

inline AudioWaveformColors ReadAudioWaveformColors(bool draw_average) {
	auto const scheme = OPT_GET(waveform_scheme_option)->GetString();
	try {
		AudioWaveformColors colors;
		for (int style = 0; style < AudioStyle_MAX; ++style) {
			AudioColorPalette palette(6, scheme, style);
			colors.styles[style] = {palette.Rgb(0.f), palette.Rgb(0.4f), palette.Rgb(0.7f), palette.Rgb(draw_average ? 1.f : 0.4f)};
		}
		colors.chrome = ReadAudioChromeColors(scheme);
		return colors;
	}
	catch (agi::Exception const& error) {
		throw agi::InternalError(std::string(waveform_scheme_option) + " = " + scheme + ": " + error.GetMessage());
	}
}

// Partition half-open spans in the renderer's coordinates. AudioRenderingStyle
// is ordered by priority, so nested and coincident ranges use one paint role.
template <class Project, class Emit>
void ForEachAudioStyleSpan(AudioWaveformSnapshot const& view, float width, Project project, Emit emit) {
	struct Boundary {
		float x;
		AudioRenderingStyle style;
		int delta;
	};
	std::vector<Boundary> boundaries;
	auto add = [&](WaveformRange const& range, AudioRenderingStyle style) {
		auto const first = std::clamp(project(range.first), 0.f, width);
		auto const last = std::clamp(project(range.second), first, width);
		if (last > first) {
			boundaries.push_back({first, style, 1});
			boundaries.push_back({last, style, -1});
		}
	};
	for (auto const& context : view.context_ranges)
		add(context.range, context.selected ? AudioStyle_Selected : AudioStyle_Inactive);
	if (view.range)
		add(*view.range, AudioStyle_Primary);
	std::ranges::sort(boundaries, {}, &Boundary::x);
	std::array<int, AudioStyle_MAX> counts{};
	float previous = 0.f;
	for (auto const& boundary : boundaries) {
		if (previous < boundary.x) {
			int style = AudioStyle_Primary;
			while (style > AudioStyle_Normal && counts[style] == 0)
				--style;
			emit(style, previous, boundary.x);
			previous = boundary.x;
		}
		counts[boundary.style] += boundary.delta;
	}
	if (previous < width)
		emit(AudioStyle_Normal, previous, width);
}

}
