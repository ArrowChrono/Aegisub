#include "theme_palette.h"

namespace aegisub::gacui {

DarkThemePalette const& DarkPalette() {
	static DarkThemePalette const palette{
		.menu_marker_foreground = {241, 241, 241},
		.menu_marker_disabled = {109, 109, 109},
		.toolbar_separator = {160, 160, 160},
		.splitter = {96, 96, 96},
		.invalid_foreground = {0, 0, 0},
		.error_background = {255, 108, 108},
		.focus_border = {51, 153, 255},
		.unfocused_border = {122, 122, 122},
		.search_match = {255, 184, 108},
		.search_replaced = {126, 220, 150},
		.stale_text = {128, 128, 128},
		.status_success = {0, 200, 0},
		.status_error = {255, 108, 108},
		.status_warning = {230, 150, 60},
		.translation_active = {100, 170, 255},
		.grid_unconfigured_highlight = {255, 253, 234, GridInframeOpacity},
		.audio_boundary_start = {255, 127, 120},
		.audio_boundary_end = {110, 173, 255},
		.style_preview_background = {85, 91, 101},
		.log_search_match = {.r = 0.55f, .g = 0.31f, .b = 0.05f},
		.log_search_current = {.r = 0.75f, .g = 0.39f, .b = 0.05f},
		.video_keyframe = {.r = 1.0f, .g = 0.75f, .b = 0.25f},
	};
	return palette;
}

std::array<agi::Color, 13> const& DarkGridColors() {
	static std::array<agi::Color, 13> const colors{{{241, 241, 241}, {37, 37, 38}, {241, 241, 241}, {37, 79, 120}, {255, 173, 173}, {91, 140, 101}, {50, 50, 62}, {69, 64, 95}, {45, 45, 48}, {45, 45, 48}, {105, 183, 240}, {67, 67, 70}, {255, 107, 107}}};
	return colors;
}

std::array<agi::Color, 15> const& DarkEditorColors() {
	static std::array<agi::Color, 15> const colors{{{30, 30, 30}, {220, 220, 220}, {106, 153, 85}, {220, 220, 170}, {181, 206, 168}, {156, 220, 254}, {255, 210, 111}, {212, 212, 212}, {86, 156, 214}, {206, 145, 120}, {255, 108, 108}, {100, 35, 35}, {197, 134, 192}, {78, 201, 176}, {220, 220, 170}}};
	return colors;
}
}
