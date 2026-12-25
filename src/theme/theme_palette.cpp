#include "theme_palette.h"
#include "theme_file.h"
#include "color_contrast.h"
#include <string_view>
#include <libaegisub/exception.h>
#include <libaegisub/option.h>
#include <libaegisub/log.h>
#include <libaegisub/option_value.h>
namespace aegisub::theme {
Color SyntaxBackground(std::optional<Color> value, Color base) {
	return value ? Composite(*value, base) : base;
}

std::string const& AudioPalette::Scheme(std::string const& requested) const {
	if (auto it = chrome.find(requested); it != chrome.end()) return it->first;
	LOG_W("theme/audio") << "Unknown audio scheme " << requested << ", using " << schemes.front();
	return schemes.front();
}

ResolvedTheme ResolveTheme(ThemeResolveInputs const& in) {
	ResolvedTheme result{.tone = in.tone, .high_contrast = in.high_contrast};
	bool const dark = in.tone == ThemeTone::Dark;
	bool const hc = in.high_contrast;
	auto const& s = in.system;

	auto& u = result.ui;
	u.window = s.window;
	u.text = s.text;
	u.surface = s.button;
	u.workspace = s.workspace;
	u.selection_bg = s.highlight;
	u.selection_fg = s.highlight_text;
	u.disabled_fg = dark && !hc && ContrastRatio(s.disabled, s.window) < 4.5 ? ShiftLightness(s.window, 145) : s.disabled;
	auto role = [&](Color light, Color night, Color system) {
		if (hc) return system;
		return dark ? night : light;
	};
	u.border = role({110, 110, 110}, {155, 169, 184}, s.text);
	u.focus = role(s.highlight, {132, 203, 255}, s.text);
	u.error_bg = role({255, 200, 200}, {82, 35, 50}, s.highlight);
	u.error_fg = role({120, 0, 0}, {255, 200, 204}, s.highlight_text);
	u.warning_bg = role({255, 239, 188}, {74, 51, 19}, s.highlight);
	u.warning_fg = role({85, 51, 0}, {255, 222, 144}, s.highlight_text);
	u.tip_bg = s.window;
	u.tip_fg = s.text;
	u.tip_highlight = hc ? s.text : u.error_fg;
	u.diff_removed = role({255, 184, 108}, {93, 50, 28}, s.window);
	u.diff_added = role({126, 220, 150}, {24, 77, 51}, s.window);
	u.match_bg = role({255, 245, 157}, {87, 73, 14}, s.highlight);
	u.active_match_bg = role({255, 204, 128}, {115, 54, 10}, s.highlight);
	u.match_fg = u.active_match_fg = hc ? s.highlight_text : s.text;
	u.success = role({0, 110, 0}, {129, 230, 154}, s.text);
	u.warning = role({130, 75, 0}, {255, 208, 118}, s.text);
	u.info = role({10, 60, 200}, {137, 195, 255}, s.text);
	u.error = role({185, 0, 0}, {255, 145, 145}, s.text);
	u.toggle_on_bg = role({127, 255, 127}, {25, 108, 65}, s.highlight);
	u.toggle_off_bg = role({255, 127, 127}, {111, 42, 53}, s.window);

	auto blend = [](Color bg, Color fg, unsigned char alpha) {
		fg.a = alpha;
		return Composite(fg, bg);
	};
	auto& pg = result.property_grid;
	pg.margin = hc ? s.window : blend(s.button, s.window, 166);
	pg.line = role(blend(s.button, s.text, 224), u.border, s.text);
	pg.caption = hc ? s.button : blend(s.button, s.highlight, 230);
	pg.caption_text = s.button_text;

	result.name = in.file ? in.file->name : (dark ? "Dark" : "Light");
	auto override_color = [&](std::string const& key, Color fallback) {
		if (in.file && !hc) {
			auto it = in.file->values.find(key);
			if (it != in.file->values.end()) return it->second.value_or(fallback);
		}
		return fallback;
	};
	result.icons = {.foreground = override_color("Colour/Icons/Foreground", s.text),
					.disabled = override_color("Colour/Icons/Disabled", u.disabled_fg),
					.selected = override_color("Colour/Icons/Selected", hc ? s.highlight_text : u.info),
					.accent = override_color("Colour/Icons/Accent", u.info), .high_contrast = hc};
	auto active = [&](std::string const& key) {
		if (in.file) {
			auto it = in.file->values.find("Colour/" + key);
			if (it != in.file->values.end()) return it->second;
		}
		return OptionColour(*in.options.Get((dark ? "Colour/Dark/" : "Colour/") + key), in.file && in.file->Custom());
	};
	auto color = [&](std::string const& key, Color fallback) { return hc ? fallback : active(key).value(); };

	auto& g = result.grid;
	g.background = color("Subtitle Grid/Background/Background", s.window);
	g.comment = color("Subtitle Grid/Background/Comment", s.window);
	g.inframe = color("Subtitle Grid/Background/Inframe", s.window);
	g.selected_comment = color("Subtitle Grid/Background/Selected Comment", s.highlight);
	g.selection_bg = color("Subtitle Grid/Background/Selection", s.highlight);
	g.header = color("Subtitle Grid/Header", s.window);
	g.left_column = color("Subtitle Grid/Left Column", s.window);
	g.standard = color("Subtitle Grid/Standard", s.text);
	g.selection_fg = color("Subtitle Grid/Selection", s.highlight_text);
	g.collision = color("Subtitle Grid/Collision", s.text);
	g.lines = color("Subtitle Grid/Lines", s.text);
	g.active_border = color("Subtitle Grid/Active Border", s.text);
	g.cps_error = color("Subtitle Grid/CPS Error", s.highlight);
	g.cps_error_fg_target = hc ? s.highlight_text : ReadableText(Composite(g.cps_error, g.background));
	g.video_keyframe_bg = g.selection_bg;
	g.video_keyframe_fg = g.selection_fg;

	auto& e = result.editor;
	e.bg = color("Subtitle/Background", s.window);
	if (hc) e.selection_fg = s.highlight_text;
	e.selection_bg = role({192, 192, 192}, {43, 62, 83}, s.highlight);
	e.additional_selection_bg = role({215, 215, 215}, {51, 60, 72}, s.highlight);
	e.marker = color("Subtitle/Character Marker", s.text);
	e.marker_error = color("Subtitle/Character Marker Error", s.text);
	e.tip_bg = u.tip_bg;
	e.tip_fg = u.tip_fg;
	e.tip_highlight = u.tip_highlight;
	e.swatch_frame_fallback = hc ? s.text : ReadableText(e.bg);
	e.underline_endpoint = in.options.Get("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool();
	for (auto name : SyntaxNames) {
		auto opt = active(std::string("Subtitle/Syntax/Background/") + name);
		Color bg = hc ? e.bg : SyntaxBackground(opt, e.bg);
		auto fg = color(std::string("Subtitle/Syntax/") + name, s.text);
		e.syntax.emplace(name, SyntaxColors{.fg = Composite(fg, bg), .bg = bg, .bold = in.options.Get(std::string("Colour/Subtitle/Syntax/Bold/") + name)->GetBool()});
	}
	e.caret = e.syntax.at("Normal").fg;
	auto on_editor = [&](Color fg) { return hc || ContrastRatio(fg, e.bg) >= 4.5 ? fg : ReadableText(e.bg); };
	e.error = on_editor(u.error);
	e.warning = on_editor(u.warning);
	e.info = on_editor(u.info);
	e.success = on_editor(u.success);

	auto& a = result.audio;
	auto marker = [&](std::string const& name) { return hc ? s.text : in.options.Get("Colour/Audio Display/" + name)->GetColor(); };
	a.keyframe = marker("Keyframe");
	a.inactive = marker("Line Boundary Inactive Line");
	a.start = marker("Line boundary Start");
	a.end = marker("Line boundary End");
	a.play = marker("Play Cursor");
	a.seconds = marker("Seconds Line");
	a.syllable = marker("Syllable Boundaries");
	a.background = s.window;
	a.text = s.text;
	a.split = hc ? s.text : s.highlight;
	a.remove = role({255, 0, 0}, u.error, s.text);
	a.label = hc ? s.text : Color(255, 255, 255);
	a.outline = hc ? s.window : Color(64, 64, 64);
	auto load = [&](std::string const& scheme) {
		if (a.chrome.contains(scheme)) return;
		auto base = "Colour/Schemes/" + scheme + "/";
		for (auto style : {"Normal/", "Inactive/", "Selection/", "Primary/"})
			for (auto field : {"Hue Offset", "Hue Scale", "Saturation Offset", "Saturation Scale", "Lightness Offset", "Lightness Scale"})
				in.options.Get(base + style + field)->GetDouble();
		std::array<AudioChrome, 2> states;
		for (size_t i = 0; i < states.size(); ++i) {
			auto prefix = base + (i ? "UI Focused/" : "UI/");
			states[i].light = in.options.Get(prefix + "Light")->GetColor();
			states[i].dark = in.options.Get(prefix + "Dark")->GetColor();
			states[i].selection = in.options.Get(prefix + "Selection")->GetColor();
			if (hc) states[i] = {.light = s.text, .dark = s.window, .selection = s.highlight};
		}
		a.chrome.emplace(scheme, states);
		a.schemes.push_back(scheme);
	};
	for (auto const& scheme : in.options.Get("Audio/Colour Schemes")->GetListString()) {
		try { load(scheme); }
		catch (agi::InternalError const& error) {
			LOG_W("theme/audio") << "Ignoring incomplete scheme " << scheme << ": " << error.GetMessage();
		}
	}
	if (a.schemes.empty()) load("Green");

	auto& v = result.video;
	auto overlay = [&](std::string const& name) { return in.options.Get("Colour/Visual Tools/" + name)->GetColor(); };
	v.primary = overlay("Lines Primary");
	v.secondary = overlay("Lines Secondary");
	v.highlight_primary = overlay("Highlight Primary");
	v.highlight_secondary = overlay("Highlight Secondary");
	v.invalid_line = overlay("Perspective Invalid Line");
	v.invalid_handle = overlay("Perspective Invalid Handle");
	v.slider = role({123, 251, 232}, {104, 221, 220}, s.highlight);
	v.slider_inactive = role({49, 100, 92}, {103, 155, 149}, s.text);
	v.shadow = role(s.dark_shadow, u.border, s.text);
	v.strip_shadow = role(s.shadow, u.border, s.text);
	v.light = role(s.light, ShiftLightness(s.button, 42), s.text);
	v.face = s.button;
	v.border = s.button_text;
	v.ruler_text = s.button_text;
	v.ruler_shadow = ReadableText(s.button_text);
	v.timeline = role({85, 89, 98}, {45, 49, 58}, s.window);
	v.tracked = role({22, 130, 99}, {27, 137, 99}, s.highlight);
	v.held = role({215, 146, 38}, {222, 154, 50}, s.window);
	v.missing = role({193, 59, 65}, {202, 61, 69}, s.window);
	v.pattern = hc ? s.text : Color{};
	v.label = hc ? s.text : Color(255, 255, 255);

	auto& lua = result.lua;
	lua.comment = role({80, 125, 80}, {162, 215, 158}, s.text);
	lua.keyword = role({35, 70, 180}, {138, 201, 255}, s.text);
	lua.string_literal = role({155, 60, 45}, {255, 180, 157}, s.text);
	lua.number = role({125, 55, 135}, {219, 173, 255}, s.text);
	lua.comment = on_editor(lua.comment);
	lua.keyword = on_editor(lua.keyword);
	lua.number = on_editor(lua.number);
	lua.string_literal = on_editor(lua.string_literal);
	lua.breakpoint = on_editor(role({180, 30, 30}, e.error, s.text));
	lua.diagnostic = on_editor(role({200, 40, 40}, e.error, s.text));
	lua.warning = role({195, 130, 20}, e.warning, s.text);
	if (!hc && ContrastRatio(lua.warning, e.bg) < 3) lua.warning = e.warning;
	return result;
}

Domain Changes(ResolvedTheme const& a, ResolvedTheme const& b) {
	auto changed = Domain::None;
	if (a.name != b.name || a.tone != b.tone || a.high_contrast != b.high_contrast) changed = Domain::Appearance;
	if (a.ui != b.ui) changed = changed | Domain::Ui;
	if (a.grid != b.grid) changed = changed | Domain::Grid;
	if (a.editor != b.editor) changed = changed | Domain::Editor;
	if (a.property_grid != b.property_grid) changed = changed | Domain::PropertyGrid;
	if (a.audio != b.audio) changed = changed | Domain::Audio;
	if (a.video != b.video) changed = changed | Domain::Video;
	if (a.lua != b.lua) changed = changed | Domain::Lua;
	if (a.icons != b.icons) changed = changed | Domain::Icons;
	return changed;
}
}
