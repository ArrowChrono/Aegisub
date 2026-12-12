// Copyright (c) 2009-2010, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "audio_colorscheme.h"

#include "audio_rendering_style.h"
#include "colorspace.h"
#include "options.h"

#include <libaegisub/exception.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using Rgb = std::array<int, 3>;

// These original sRGB stops rise from plum through copper to gold. Each channel
// is nondecreasing so 8-bit RGB quantization cannot reverse the luminance ramp.
constexpr std::array ember_stops{
	Rgb{0, 0, 0},
	Rgb{41, 24, 18},
	Rgb{78, 45, 27},
	Rgb{113, 66, 31},
	Rgb{146, 90, 33},
	Rgb{175, 115, 35},
	Rgb{202, 141, 42},
	Rgb{222, 167, 55},
	Rgb{237, 195, 78},
};

struct EmberStyle {
	Rgb background;
	double gain;
};

constexpr std::array<EmberStyle, AudioStyle_MAX> ember_styles{{
	{.background = {17, 13, 26}, .gain = 0.80}, // Normal
	{.background = {5, 4, 12}, .gain = 0.57},   // Inactive
	{.background = {33, 24, 39}, .gain = 0.84}, // Selection
	{.background = {54, 48, 62}, .gain = 0.84}, // Primary
}};
}

AudioColorScheme::AudioColorScheme(int prec, std::string const& scheme_name, int audio_rendering_style)
: palette((3<<prec) + 3)
, factor((size_t)1<<prec)
{
	std::string opt_base = "Colour/Schemes/" + scheme_name + "/";
	switch (static_cast<AudioRenderingStyle>(audio_rendering_style))
	{
		case AudioStyle_Normal:   opt_base += "Normal/"; break;
		case AudioStyle_Inactive: opt_base += "Inactive/"; break;
		case AudioStyle_Selected: opt_base += "Selection/"; break;
		case AudioStyle_Primary:  opt_base += "Primary/"; break;
		default: throw agi::InternalError("Unknown audio rendering styling");
	}

	if (scheme_name == EmberName) {
		auto const& [background, gain] = ember_styles[audio_rendering_style];
		for (size_t i = 0; i <= factor; ++i) {
			double const position = static_cast<double>(i) * (ember_stops.size() - 1) / factor;
			auto const first = std::min(static_cast<size_t>(position), ember_stops.size() - 2);
			for (size_t channel = 0; channel < background.size(); ++channel) {
				auto const value = std::lerp(ember_stops[first][channel],
					ember_stops[first + 1][channel], position - first);
				auto const index = (i * background.size()) + channel;
				palette[index] = static_cast<unsigned char>(background[channel] + std::lround(value * gain));
			}
		}
		return;
	}

	double h_base  = OPT_GET(opt_base + "Hue Offset")->GetDouble();
	double h_scale = OPT_GET(opt_base + "Hue Scale")->GetDouble();
	double s_base  = OPT_GET(opt_base + "Saturation Offset")->GetDouble();
	double s_scale = OPT_GET(opt_base + "Saturation Scale")->GetDouble();
	double l_base  = OPT_GET(opt_base + "Lightness Offset")->GetDouble();
	double l_scale = OPT_GET(opt_base + "Lightness Scale")->GetDouble();

	for (size_t i = 0; i <= factor; ++i)
	{
		auto t = (double)i / factor;
		hsl_to_rgb(
			mid<int>(0, h_base + t * h_scale, 255),
			mid<int>(0, s_base + t * s_scale, 255),
			mid<int>(0, l_base + t * l_scale, 255),
			&palette[i * 3 + 0],
			&palette[i * 3 + 1],
			&palette[i * 3 + 2]);
	}
}
