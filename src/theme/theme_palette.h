#pragma once
#include "color_scheme_keys.h"
#include <libaegisub/color.h>
#include <cstdint>
#include <map>
#include <optional>
namespace agi {
class Options;
class OptionValue;
}
namespace aegisub::theme {
using agi::Color;
struct SystemColorInputs {
	Color window{255, 255, 255}, text, button{240, 240, 240}, button_text, highlight{0, 100, 180}, highlight_text{255, 255, 255}, disabled{110, 110, 110}, workspace;
	Color shadow{160, 160, 160}, dark_shadow{105, 105, 105}, light{227, 227, 227};
	bool operator==(SystemColorInputs const&) const = default;
};

struct ThemeFile;
struct ThemeResolveInputs {
	ThemeTone tone;
	bool high_contrast;
	SystemColorInputs system;
	agi::Options& options;
	ThemeFile const* file = nullptr;
};

struct UiPalette {
	Color window, text, surface, workspace, border, focus, selection_bg, selection_fg, disabled_fg;
	Color error_bg, error_fg, warning_bg, warning_fg, tip_bg, tip_fg, tip_highlight;
	Color diff_removed, diff_added, match_bg, match_fg, active_match_bg, active_match_fg, success, warning, info, error, toggle_on_bg, toggle_off_bg;
	bool operator==(UiPalette const&) const = default;
};

struct GridPalette {
	Color background, comment, inframe, selected_comment, selection_bg, header, left_column, standard, selection_fg, collision, lines, active_border, cps_error, cps_error_fg_target, video_keyframe_bg, video_keyframe_fg;
	bool operator==(GridPalette const&) const = default;
};

struct SyntaxColors {
	Color fg, bg;
	bool bold;
	bool operator==(SyntaxColors const&) const = default;
};

struct EditorPalette {
	std::optional<Color> selection_fg;
	Color error, warning, info, success;
	Color bg, caret, selection_bg, additional_selection_bg, marker, marker_error, swatch_frame_fallback, tip_bg, tip_fg, tip_highlight;
	bool underline_endpoint = false;
	std::map<std::string, SyntaxColors, std::less<>> syntax;
	bool operator==(EditorPalette const&) const = default;
};

struct PropertyGridPalette {
	Color margin, line, caption, caption_text;
	bool operator==(PropertyGridPalette const&) const = default;
};

struct AudioChrome {
	Color light, dark, selection;
	bool operator==(AudioChrome const&) const = default;
};

struct AudioPalette {
	Color keyframe, inactive, end, start, play, seconds, syllable, label, outline, background, text, split, remove;
	std::map<std::string, std::array<AudioChrome, 2>, std::less<>> chrome;
	std::vector<std::string> schemes;
	std::string const& Scheme(std::string const& requested) const;
	bool operator==(AudioPalette const&) const = default;
};

struct VideoPalette {
	Color primary, secondary, highlight_primary, highlight_secondary, invalid_line, invalid_handle;
	Color slider, slider_inactive, shadow, strip_shadow, light, face, border, ruler_text, ruler_shadow;
	Color timeline, tracked, held, missing, pattern, label;
	bool operator==(VideoPalette const&) const = default;
};

struct LuaWorkspacePalette {
	Color comment, keyword, string_literal, number, breakpoint, diagnostic, warning;
	bool operator==(LuaWorkspacePalette const&) const = default;
};

struct IconPalette {
	Color foreground, disabled, selected, accent;
	bool high_contrast = false;
	bool operator==(IconPalette const&) const = default;
};

enum class Domain : unsigned {
	None = 0, Ui = 1, Grid = 2, Editor = 4, PropertyGrid = 8, Audio = 16, Video = 32, Lua = 64, Icons = 128, Appearance = 256, All = 511
};
constexpr Domain operator|(Domain a, Domain b) { return static_cast<Domain>(static_cast<unsigned>(a) | static_cast<unsigned>(b)); }

struct ResolvedTheme {
	ThemeTone tone;
	bool high_contrast;
	std::string name;
	IconPalette icons;
	UiPalette ui;
	GridPalette grid;
	EditorPalette editor;
	PropertyGridPalette property_grid;
	AudioPalette audio;
	VideoPalette video;
	LuaWorkspacePalette lua;
	uint64_t revision = 0;
};
Color SyntaxBackground(std::optional<Color> value, Color base);
ResolvedTheme ResolveTheme(ThemeResolveInputs const& inputs);
Domain Changes(ResolvedTheme const& a, ResolvedTheme const& b);
}
