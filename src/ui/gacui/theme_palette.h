#pragma once

#include <GacUI.h>
#include <libaegisub/color.h>

#include <array>

namespace aegisub::gacui {

struct NormalizedRgb {
	float r;
	float g;
	float b;
};

struct DarkThemePalette {
	vl::presentation::Color menu_marker_foreground;
	vl::presentation::Color menu_marker_disabled;
	vl::presentation::Color toolbar_separator;
	vl::presentation::Color splitter;
	vl::presentation::Color invalid_foreground;
	vl::presentation::Color error_background;
	vl::presentation::Color focus_border;
	vl::presentation::Color unfocused_border;
	vl::presentation::Color search_match;
	vl::presentation::Color search_replaced;
	vl::presentation::Color stale_text;
	vl::presentation::Color status_success;
	vl::presentation::Color status_error;
	vl::presentation::Color status_warning;
	vl::presentation::Color translation_active;
	vl::presentation::Color grid_unconfigured_highlight;
	agi::Color audio_boundary_start;
	agi::Color audio_boundary_end;
	agi::Color style_preview_background;
	NormalizedRgb log_search_match;
	NormalizedRgb log_search_current;
	NormalizedRgb video_keyframe;
};

inline constexpr unsigned char GridInframeOpacity = 64;

DarkThemePalette const& DarkPalette();
std::array<agi::Color, 13> const& DarkGridColors();
std::array<agi::Color, 15> const& DarkEditorColors();
}
