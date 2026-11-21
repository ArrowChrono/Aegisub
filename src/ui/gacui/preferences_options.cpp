#include "preferences_options.h"
#include "options.h"
#include "audio_playback_section.h"
#include "include/aegisub/toolbar.h"
#include "theme_palette.h"

#include <libaegisub/cajun/writer.h>

#include <sstream>
#include <string_view>

namespace aegisub::gacui {
namespace {
constexpr std::array<char const *, 4> audio_color_options{
	"Colour/Audio Display/Play Cursor",
	"Colour/Audio Display/Line boundary Start",
	"Colour/Audio Display/Line boundary End",
	"Colour/Audio Display/Line Boundary Inactive Line"};
constexpr std::array<char const *, 13> grid_color_options{
	"Colour/Subtitle Grid/Standard",
	"Colour/Subtitle Grid/Background/Background",
	"Colour/Subtitle Grid/Selection",
	"Colour/Subtitle Grid/Background/Selection",
	"Colour/Subtitle Grid/Collision",
	"Colour/Subtitle Grid/Background/Inframe",
	"Colour/Subtitle Grid/Background/Comment",
	"Colour/Subtitle Grid/Background/Selected Comment",
	"Colour/Subtitle Grid/Header",
	"Colour/Subtitle Grid/Left Column",
	"Colour/Subtitle Grid/Active Border",
	"Colour/Subtitle Grid/Lines",
	"Colour/Subtitle Grid/CPS Error"};
constexpr std::array<char const *, 15> editor_color_options{
	"Colour/Subtitle/Background",
	"Colour/Subtitle/Syntax/Normal",
	"Colour/Subtitle/Syntax/Comment",
	"Colour/Subtitle/Syntax/Drawing Command",
	"Colour/Subtitle/Syntax/Drawing X",
	"Colour/Subtitle/Syntax/Drawing Y",
	"Colour/Subtitle/Syntax/Brackets",
	"Colour/Subtitle/Syntax/Slashes",
	"Colour/Subtitle/Syntax/Tags",
	"Colour/Subtitle/Syntax/Parameters",
	"Colour/Subtitle/Syntax/Error",
	"Colour/Subtitle/Syntax/Background/Error",
	"Colour/Subtitle/Syntax/Line Break",
	"Colour/Subtitle/Syntax/Karaoke Template",
	"Colour/Subtitle/Syntax/Karaoke Variable"};
std::string EditorBoldKey(std::string_view color_key) {
	constexpr std::string_view syntax = "Colour/Subtitle/Syntax/";
	if (!color_key.starts_with(syntax) || color_key.starts_with("Colour/Subtitle/Syntax/Background/"))
		return {};
	return std::string(syntax) + "Bold/" + std::string(color_key.substr(syntax.size()));
}
constexpr std::array<char const *, 4> audio_playback_options{
	audio_playback_section::BeforeOption, audio_playback_section::AfterOption,
	audio_playback_section::BeginOption, audio_playback_section::EndOption};
constexpr std::array<char const *, 6> visual_color_options{
	"Colour/Visual Tools/Lines Primary", "Colour/Visual Tools/Lines Secondary",
	"Colour/Visual Tools/Highlight Primary", "Colour/Visual Tools/Highlight Secondary",
	"Colour/Visual Tools/Perspective Invalid Line", "Colour/Visual Tools/Perspective Invalid Handle"};
constexpr std::array<char const *, 8> visual_nudge_options{
	"Tool/Visual/Nudge/Rotate Step", "Tool/Visual/Nudge/Rotate Step Large",
	"Tool/Visual/Nudge/Scale Step", "Tool/Visual/Nudge/Scale Step Large",
	"Tool/Visual/Nudge/Origin Step", "Tool/Visual/Nudge/Origin Step Large",
	"Tool/Visual/Nudge/Shear Step", "Tool/Visual/Nudge/Shear Step Large"};
constexpr std::array<char const *, 2> visual_perspective_nudge_options{
	"Tool/Visual/Nudge/Perspective Step", "Tool/Visual/Nudge/Perspective Step Large"};
constexpr std::array<char const *, 5> default_style_catalog_options{
	"Subtitle Format/ASS/Default Style Catalog", "Subtitle Format/MicroDVD/Default Style Catalog",
	"Subtitle Format/SRT/Default Style Catalog", "Subtitle Format/TTXT/Default Style Catalog",
	"Subtitle Format/TXT/Default Style Catalog"};
constexpr std::array<char const *, 6> flag_options{
	"Subtitle/Font/Prefer Localized Family Names",
	"Subtitle/Font/Use Contains Matching",
	"Subtitle/Font/Auto Expand List On Input",
	"Subtitle/Font/Compact Vertical Font List",
	"Subtitle/Character Counter/Ignore Whitespace",
	"Subtitle/Character Counter/Ignore Punctuation"};
constexpr std::array<char const *, 6> media_flag_options{
	"Audio/Wheel Default to Zoom", "Audio/Snap/Enable", "Audio/Auto/Focus",
	"Audio/Drag Timing", "Audio/Display/Draw/Video Position", "Video/Subtitle Sync"};
constexpr std::array<char const *, 7> media_value_options{
	"Audio/Start Drag Sensitivity", "Audio/Drag Dead Zone", "Audio/Snap/Distance",
	"Video/Scroll Action", "Video/Ctrl Scroll Action", "Video/Shift Scroll Action", "Video/Default Zoom"};
}
std::array<char const *, 13> const& GridColorKeys() {
	return grid_color_options;
}
std::array<char const *, 15> const& EditorColorKeys() {
	return editor_color_options;
}
std::string GacDefaultsConfig() {
	auto const& colors = DarkGridColors();
	json::Object defaults;
	for (std::size_t index = 0; index < colors.size(); ++index)
		defaults[grid_color_options[index]] = colors[index].GetRgbFormatted();
	auto const& editor_colors = DarkEditorColors();
	for (std::size_t index = 0; index < editor_colors.size(); ++index)
		defaults[editor_color_options[index]] = editor_colors[index].GetRgbFormatted();
	defaults[audio_color_options[1]] = DarkPalette().audio_boundary_start.GetRgbFormatted();
	defaults[audio_color_options[2]] = DarkPalette().audio_boundary_end.GetRgbFormatted();
	defaults["Colour/Style Editor/Background/Preview"] = DarkPalette().style_preview_background.GetRgbFormatted();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	defaults["Audio/Display/Skia/Enabled"] = true;
#endif
	std::ostringstream stream;
	agi::JsonWriter::Write(defaults, stream);
	return stream.str();
}
void InitializeGridColorDefaults() {
	auto *initialized = OPT_SET("App/GacUI Grid Colors Initialized");
	if (initialized->GetBool())
		return;
	std::array<agi::Color, 13> const legacy{{{0, 0, 0}, {255, 255, 255}, {0, 0, 0}, {206, 255, 231}, {255, 0, 0}, {255, 253, 234}, {216, 222, 245}, {211, 238, 238}, {165, 207, 231}, {196, 236, 201}, {255, 91, 239}, {190, 190, 190}, {255, 0, 0}}};
	bool unchanged = true;
	for (std::size_t index = 0; index < legacy.size(); ++index)
		unchanged = unchanged && OPT_GET(grid_color_options[index])->GetColor() == legacy[index];
	if (unchanged)
		for (auto const *key : grid_color_options)
			OPT_SET(key)->Reset();
	initialized->SetBool(true);
}
PreferencesOptions ReadPreferencesOptions() {
	PreferencesOptions result;
	result.visual_autohide = OPT_GET("Tool/Visual/Autohide")->GetBool();
	result.visual_shaded_alpha = OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble();
	for (std::size_t index = 0; index < visual_color_options.size(); ++index)
		result.visual_colors[index] = OPT_GET(visual_color_options[index])->GetColor();
	result.visual_coordinate_font_size = OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt();
	for (std::size_t index = 0; index < visual_nudge_options.size(); ++index)
		result.visual_nudge_steps[index] = OPT_GET(visual_nudge_options[index])->GetDouble();
	result.visual_perspective_fit_text = OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool();
	result.visual_perspective_best_fit = OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool();
	result.visual_perspective_fax_frz_only = OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool();
	result.visual_perspective_decimal_places = OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt();
	result.visual_perspective_shape_tolerance = OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble();
	for (std::size_t index = 0; index < visual_perspective_nudge_options.size(); ++index)
		result.visual_perspective_nudge_steps[index] = OPT_GET(visual_perspective_nudge_options[index])->GetDouble();
	result.show_toolbar = OPT_GET("App/Show Toolbar")->GetBool();
	result.toolbar_icon_size = OPT_GET("App/Toolbar Icon Size")->GetInt();
	result.audio_skia_enabled = OPT_GET("Audio/Display/Skia/Enabled")->GetBool();
	for (std::size_t index = 0; index < audio_playback_options.size(); ++index)
		result.audio_playback_lengths[index] = OPT_GET(audio_playback_options[index])->GetInt();
	result.audio_when_video_stepping = OPT_GET(audio_playback_section::StepOption)->GetBool();
	result.video_slider_keyframes = OPT_GET("Video/Slider/Show Keyframes")->GetBool();
	result.audio_lock_scroll_on_cursor = OPT_GET("Audio/Lock Scroll on Cursor")->GetBool();
	result.audio_line_boundaries_thickness = OPT_GET("Audio/Line Boundaries Thickness")->GetInt();
	result.audio_inactive_lines_display_mode = OPT_GET("Audio/Inactive Lines Display Mode")->GetInt();
	result.audio_inactive_comments = OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool();
	result.audio_cursor_time = OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool();
	result.audio_seconds = OPT_GET("Audio/Display/Draw/Seconds")->GetBool();
	result.audio_seconds_color = OPT_GET("Colour/Audio Display/Seconds Line")->GetColor();
	result.audio_overlay_font_face = OPT_GET("Audio/Karaoke/Font Face")->GetString();
	result.audio_overlay_font_size = OPT_GET("Audio/Karaoke/Font Size")->GetInt();
	result.audio_default_duration = OPT_GET("Timing/Default Duration")->GetInt();
	result.audio_lead_in = OPT_GET("Audio/Lead/IN")->GetInt();
	result.audio_lead_out = OPT_GET("Audio/Lead/OUT")->GetInt();
	result.audio_dialogue_keyframes = OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool();
	for (std::size_t index = 0; index < audio_color_options.size(); ++index)
		result.audio_colors[index] = OPT_GET(audio_color_options[index])->GetColor();
	result.audio_waveform_scheme = OPT_GET("Colour/Audio Display/Waveform")->GetString();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	result.audio_spectrum_scheme = OPT_GET("Colour/Audio Display/Spectrum")->GetString();
	result.audio_waveform_style = OPT_GET("Audio/Display/Waveform Style")->GetInt();
	result.spectrum_quality = OPT_GET("Audio/Renderer/Spectrum/Quality")->GetInt();
	result.spectrum_input_format = OPT_GET("Audio/Renderer/Spectrum/Input Format")->GetInt();
	result.spectrum_computation_mode = OPT_GET("Audio/Renderer/Spectrum/Computation Mode")->GetInt();
	result.spectrum_mono_mix_mode = OPT_GET("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt();
	result.spectrum_freq_curve = OPT_GET("Audio/Renderer/Spectrum/FreqCurve")->GetInt();
#endif
	for (std::size_t index = 0; index < default_style_catalog_options.size(); ++index)
		result.default_style_catalogs[index] = OPT_GET(default_style_catalog_options[index])->GetString();
	for (std::size_t index = 0; index < flag_options.size(); ++index)
		result.flags[index] = OPT_GET(flag_options[index])->GetBool();
	for (std::size_t index = 0; index < media_flag_options.size(); ++index)
		result.media_flags[index] = OPT_GET(media_flag_options[index])->GetBool();
	for (std::size_t index = 0; index < media_value_options.size(); ++index)
		result.media_values[index] = OPT_GET(media_value_options[index])->GetInt();
	result.autosave_enabled = OPT_GET("App/Auto/Save")->GetBool();
	result.autosave_on_every_change = OPT_GET("App/Auto/Save on Every Change")->GetBool();
	result.reload_external_changes = OPT_GET("App/Auto/Reload External Changes")->GetBool();
	result.autosave_interval = OPT_GET("App/Auto/Save Every Seconds")->GetInt();
	result.autosave_path = OPT_GET("Path/Auto/Save")->GetString();
	result.backup_enabled = OPT_GET("App/Auto/Backup")->GetBool();
	result.backup_path = OPT_GET("Path/Auto/Backup")->GetString();
	result.screenshot_path = OPT_GET("Path/Screenshot")->GetString();
	result.dictionary_path = OPT_GET("Path/Dictionary")->GetString();
	result.call_tips = OPT_GET("App/Call Tips")->GetBool();
	result.syntax_highlighting = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
	result.color_swatches = OPT_GET("Subtitle/Highlight/Color Swatches")->GetBool();
	result.color_swatches_click_to_edit = OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool();
	result.font_face = OPT_GET("Subtitle/Edit Box/Font Face")->GetString();
	result.font_size = OPT_GET("Subtitle/Edit Box/Font Size")->GetInt();
	result.editor_preferred_height = OPT_GET("Subtitle/Edit Box/Display Height")->GetInt();
	result.margin_spin_step = OPT_GET("Subtitle/Edit Box/Margin Spin Step")->GetInt();
	result.fast_jump_step = OPT_GET("Video/Slider/Fast Jump Step")->GetInt();
	result.script_resolution_auto = OPT_GET("Subtitle/Default Resolution/Auto")->GetBool();
	result.script_resolution_width = OPT_GET("Subtitle/Default Resolution/Width")->GetInt();
	result.script_resolution_height = OPT_GET("Subtitle/Default Resolution/Height")->GetInt();
	result.script_resolution_mismatch = OPT_GET("Video/Script Resolution Mismatch")->GetInt();
	result.grid_font_face = OPT_GET("Subtitle/Grid/Font Face")->GetString();
	result.grid_font_size = OPT_GET("Subtitle/Grid/Font Size")->GetInt();
	result.grid_override_replacement = OPT_GET("Subtitle/Grid/Hide Overrides Char")->GetString();
	result.grid_focus_on_click = OPT_GET("Subtitle/Grid/Focus Allow")->GetBool();
	result.grid_frame_highlight = OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool();
	for (std::size_t index = 0; index < grid_color_options.size(); ++index)
		result.grid_colors[index] = OPT_GET(grid_color_options[index])->GetColor();
	for (std::size_t index = 0; index < editor_color_options.size(); ++index) {
		auto const* key = editor_color_options[index];
		result.editor_colors[index] = OPT_GET(key)->GetColor();
		if (auto bold_key = EditorBoldKey(key); !bold_key.empty())
			result.editor_bold[index] = OPT_GET(bold_key)->GetBool();
	}
	result.drawing_endpoint_underline = OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool();
	result.character_limit = OPT_GET("Subtitle/Character Limit")->GetInt();
	result.cps_warning_threshold = OPT_GET("Subtitle/Character Counter/CPS Warning Threshold")->GetInt();
	result.cps_error_threshold = OPT_GET("Subtitle/Character Counter/CPS Error Threshold")->GetInt();
	result.show_decimal_cps = OPT_GET("Subtitle/Character Counter/Show Decimal CPS")->GetBool();
	result.translation_skip_whitespace = OPT_GET("Tool/Translation Assistant/Skip Whitespace")->GetBool();
	result.time_edit_overwrite = OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool();
	result.linked_file_policy = OPT_GET("App/Auto/Load Linked Files")->GetInt();
	result.video_open_audio = OPT_GET("Video/Open Audio")->GetBool();
	result.find_history = OPT_GET("Limits/Find Replace")->GetInt();
	result.mru_limit = OPT_GET("Limits/MRU")->GetInt();
	result.undo_levels = OPT_GET("Limits/Undo Levels")->GetInt();
	result.save_ui_state = OPT_GET("App/Save UI State")->GetBool();
	result.spectrum_cache_memory = OPT_GET("Audio/Renderer/Spectrum/Memory Max")->GetInt();
	result.automation_base_path = OPT_GET("Path/Automation/Base")->GetString();
	result.automation_include_path = OPT_GET("Path/Automation/Include")->GetString();
	result.automation_autoload_path = OPT_GET("Path/Automation/Autoload")->GetString();
	result.automation_trace_level = OPT_GET("Automation/Trace Level")->GetInt();
	result.automation_autoreload_mode = OPT_GET("Automation/Autoreload Mode")->GetInt();
	result.debug_listen_port = OPT_GET("Automation/Debug/Listen Port")->GetInt();
	result.debug_require_token = OPT_GET("Automation/Debug/Require Token")->GetBool();
	result.debug_token = OPT_GET("Automation/Debug/Token")->GetString();
	result.command_buttons_enabled = OPT_GET("Subtitle/Edit Box/Command Buttons/Enabled")->GetBool();
	result.command_buttons = toolbar::LoadCommandButtonCommands(*OPT_GET("Subtitle/Edit Box/Command Buttons/Commands"));
	result.audio_provider = OPT_GET("Audio/Provider")->GetString();
	result.audio_player = OPT_GET("Audio/Player")->GetString();
	result.video_provider = OPT_GET("Video/Provider")->GetString();
	result.subtitle_provider = OPT_GET("Subtitle/Provider")->GetString();
	// Empty follows the main subtitles provider; an explicit name is a strict
	// selection for secondary subtitle previews.
	result.secondary_subtitle_provider = OPT_GET("Video/Secondary Subtitles/Provider")->GetString();
	result.video_renderer = OPT_GET("Video/Renderer/Backend")->GetString();
	result.audio_buffer_latency = OPT_GET("Player/Audio/DirectSound/Buffer Latency")->GetInt();
	result.audio_buffer_length = OPT_GET("Player/Audio/DirectSound/Buffer Length")->GetInt();
	result.audio_cache_type = OPT_GET("Audio/Cache/Type")->GetInt();
	result.audio_cache_path = OPT_GET("Audio/Cache/HD/Location")->GetString();
#ifdef WITH_FFMS2
	result.ffms_audio_error_handling = OPT_GET("Provider/Audio/FFmpegSource/Decode Error Handling")->GetString();
	result.ffms_audio_index_all_tracks = OPT_GET("Provider/FFmpegSource/Index All Tracks")->GetBool();
	result.ffms_audio_downmix = OPT_GET("Provider/Audio/FFmpegSource/Downmix")->GetBool();
#endif
#ifdef WITH_LSMASNATIVE
	result.lsmas_audio_downmix = OPT_GET("Provider/Audio/LsmasNative/Downmix")->GetBool();
#endif
	result.video_cache_memory = OPT_GET("Provider/Video/Cache/Size")->GetInt();
#ifdef WITH_FFMS2
	result.ffms_log_level = OPT_GET("Provider/FFmpegSource/Log Level")->GetString();
	result.ffms_video_threads = OPT_GET("Provider/Video/FFmpegSource/Decoding Threads")->GetInt();
	result.ffms_unsafe_seeking = OPT_GET("Provider/Video/FFmpegSource/Unsafe Seeking")->GetBool();
#endif
#ifdef WITH_LSMASNATIVE
	result.lsmas_threads = OPT_GET("Provider/Video/LsmasNative/Decoding Threads")->GetInt();
#endif
#ifdef WITH_SCENECHANGE
	result.scenechange_backend = OPT_GET("Provider/SceneChange/Backend")->GetString();
#endif

#ifdef WITH_DISCORD_PRESENCE
	result.discord_enabled = OPT_GET("Discord/Enabled")->GetBool();
	result.discord_application_id = OPT_GET("Discord/Application ID")->GetString();
	result.discord_application_name = OPT_GET("Discord/Application Name")->GetString();
	result.discord_large_image_key = OPT_GET("Discord/Large Image Key")->GetString();
#endif
	return result;
}
void ResetPreferencesOptions(bool uses_skia_audio) {
	OPT_SET("Tool/Visual/Autohide")->Reset();
	OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->Reset();
	for (auto const *option : visual_color_options)
		OPT_SET(option)->Reset();
	OPT_SET("Tool/Visual/Coordinate Font Size")->Reset();
	for (auto const *option : visual_nudge_options)
		OPT_SET(option)->Reset();
	for (auto const *option : {"Tool/Visual/Perspective/Fit Text", "Tool/Visual/Perspective/Best Fit",
							   "Tool/Visual/Perspective/Fax Frz Only", "Tool/Visual/Perspective/Decimal Places",
							   "Tool/Visual/Perspective/Shape Tolerance"})
		OPT_SET(option)->Reset();
	for (auto const *option : visual_perspective_nudge_options)
		OPT_SET(option)->Reset();
	OPT_SET("App/Show Toolbar")->Reset();
	OPT_SET("App/Toolbar Icon Size")->Reset();
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	OPT_SET("Audio/Display/Skia/Enabled")->Reset();
#endif
	OPT_SET("Video/Slider/Fast Jump Step")->Reset();
	OPT_SET("Subtitle/Default Resolution/Auto")->Reset();
	OPT_SET("Subtitle/Default Resolution/Width")->Reset();
	OPT_SET("Subtitle/Default Resolution/Height")->Reset();
	OPT_SET("Video/Script Resolution Mismatch")->Reset();
#ifdef WITH_DISCORD_PRESENCE
	OPT_SET("Discord/Application ID")->Reset();
	OPT_SET("Discord/Application Name")->Reset();
	OPT_SET("Discord/Large Image Key")->Reset();
	OPT_SET("Discord/Enabled")->Reset();
#endif

	OPT_SET("Audio/Cache/Type")->Reset();
	OPT_SET("Audio/Cache/HD/Location")->Reset();
#ifdef WITH_FFMS2
	OPT_SET("Provider/Audio/FFmpegSource/Decode Error Handling")->Reset();
	OPT_SET("Provider/FFmpegSource/Index All Tracks")->Reset();
	OPT_SET("Provider/Audio/FFmpegSource/Downmix")->Reset();
#endif
#ifdef WITH_LSMASNATIVE
	OPT_SET("Provider/Audio/LsmasNative/Downmix")->Reset();
#endif
	OPT_SET("Provider/Video/Cache/Size")->Reset();
#ifdef WITH_FFMS2
	OPT_SET("Provider/FFmpegSource/Log Level")->Reset();
	OPT_SET("Provider/Video/FFmpegSource/Decoding Threads")->Reset();
	OPT_SET("Provider/Video/FFmpegSource/Unsafe Seeking")->Reset();
#endif
#ifdef WITH_LSMASNATIVE
	OPT_SET("Provider/Video/LsmasNative/Decoding Threads")->Reset();
#endif
#ifdef WITH_SCENECHANGE
	OPT_SET("Provider/SceneChange/Backend")->Reset();
#endif

	OPT_SET("Audio/Provider")->Reset();
	OPT_SET("Audio/Player")->Reset();
	OPT_SET("Video/Provider")->Reset();
	OPT_SET("Subtitle/Provider")->Reset();
	OPT_SET("Video/Secondary Subtitles/Provider")->Reset();
	OPT_SET("Video/Renderer/Backend")->Reset();
#if defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2)
	OPT_SET("Player/Audio/DirectSound/Buffer Latency")->Reset();
	OPT_SET("Player/Audio/DirectSound/Buffer Length")->Reset();
#endif
	for (auto const *option : audio_playback_options)
		OPT_SET(option)->Reset();
	OPT_SET(audio_playback_section::StepOption)->Reset();
	OPT_SET("Audio/Karaoke/Font Face")->Reset();
	OPT_SET("Audio/Karaoke/Font Size")->Reset();
	OPT_SET("Video/Slider/Show Keyframes")->Reset();
	OPT_SET("Audio/Lock Scroll on Cursor")->Reset();
	OPT_SET("Audio/Line Boundaries Thickness")->Reset();
	OPT_SET("Audio/Inactive Lines Display Mode")->Reset();
	OPT_SET("Audio/Display/Draw/Inactive Comments")->Reset();
	OPT_SET("Audio/Display/Draw/Cursor Time")->Reset();
	OPT_SET("Audio/Display/Draw/Seconds")->Reset();
	OPT_SET("Colour/Audio Display/Seconds Line")->Reset();
	OPT_SET("Timing/Default Duration")->Reset();
	OPT_SET("Audio/Lead/IN")->Reset();
	OPT_SET("Audio/Lead/OUT")->Reset();
	OPT_SET("Audio/Display/Draw/Keyframes in Dialogue Mode")->Reset();
	if (uses_skia_audio) {
		OPT_SET("Audio/Display/Waveform Style")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/Quality")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/Input Format")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/Computation Mode")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/Mono Mix Mode")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/FreqCurve")->Reset();
	}
	OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled")->Reset();
	OPT_SET("Subtitle/Edit Box/Command Buttons/Commands")->Reset();
	for (auto const *option : default_style_catalog_options)
		OPT_SET(option)->Reset();
	OPT_SET("Automation/Autoreload Mode")->Reset();
	OPT_SET("Automation/Debug/Listen Port")->Reset();
	OPT_SET("Automation/Debug/Require Token")->Reset();
	OPT_SET("Automation/Debug/Token")->Reset();
	OPT_SET("Path/Automation/Base")->Reset();
	OPT_SET("Path/Automation/Include")->Reset();
	OPT_SET("Path/Automation/Autoload")->Reset();
	OPT_SET("Automation/Trace Level")->Reset();

	for (auto const *option : {"Subtitle/Character Limit", "Subtitle/Character Counter/CPS Warning Threshold", "Subtitle/Character Counter/CPS Error Threshold", "Subtitle/Character Counter/Show Decimal CPS"})
		OPT_SET(option)->Reset();
	for (auto const *option : flag_options)
		OPT_SET(option)->Reset();
	for (auto const *option : media_flag_options)
		OPT_SET(option)->Reset();
	for (auto const *option : media_value_options)
		OPT_SET(option)->Reset();
	OPT_SET("App/Auto/Save")->Reset();
	OPT_SET("App/Auto/Save on Every Change")->Reset();
	OPT_SET("App/Auto/Reload External Changes")->Reset();
	OPT_SET("App/Auto/Save Every Seconds")->Reset();
	OPT_SET("Path/Auto/Save")->Reset();
	OPT_SET("App/Auto/Backup")->Reset();
	OPT_SET("Path/Auto/Backup")->Reset();
	OPT_SET("Path/Screenshot")->Reset();
#ifdef WITH_HUNSPELL
	OPT_SET("Path/Dictionary")->Reset();
#endif
	OPT_SET("Tool/Translation Assistant/Skip Whitespace")->Reset();
	OPT_SET("Subtitle/Time Edit/Insert Mode")->Reset();
	OPT_SET("Subtitle/Highlight/Syntax")->Reset();
	OPT_SET("Subtitle/Highlight/Color Swatches")->Reset();
	OPT_SET("Subtitle/Highlight/Color Swatches Click to Edit")->Reset();
	OPT_SET("App/Auto/Load Linked Files")->Reset();
	OPT_SET("Video/Open Audio")->Reset();
	for (auto const *option : {"App/Call Tips", "Subtitle/Edit Box/Font Face", "Subtitle/Edit Box/Font Size", "Subtitle/Edit Box/Margin Spin Step", "Subtitle/Grid/Font Face", "Subtitle/Grid/Font Size", "Subtitle/Grid/Hide Overrides Char", "Subtitle/Grid/Focus Allow", "Subtitle/Grid/Highlight Subtitles in Frame", "Limits/Find Replace", "Limits/MRU", "Limits/Undo Levels", "App/Save UI State"})
		OPT_SET(option)->Reset();
	// Reset notifies the workspace and reapplies the height, replacing its live divider position.
	if (auto *height = OPT_SET("Subtitle/Edit Box/Display Height"); !height->IsDefault())
		height->Reset();
	for (auto const *option : grid_color_options)
		OPT_SET(option)->Reset();
	for (auto const* option : editor_color_options) {
		OPT_SET(option)->Reset();
		if (auto bold_key = EditorBoldKey(option); !bold_key.empty())
			OPT_SET(bold_key)->Reset();
	}
	OPT_SET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->Reset();
	for (auto const *option : audio_color_options)
		OPT_SET(option)->Reset();
	OPT_SET("Colour/Audio Display/Waveform")->Reset();
	if (uses_skia_audio) {
		OPT_SET("Colour/Audio Display/Spectrum")->Reset();
		OPT_SET("Audio/Renderer/Spectrum/Memory Max")->Reset();
	}
	config::opt->Flush();
}
void WritePreferencesOptions(PreferencesOptions const& options) {
	if (OPT_GET("Tool/Visual/Autohide")->GetBool() != options.visual_autohide)
		OPT_SET("Tool/Visual/Autohide")->SetBool(options.visual_autohide);
	if (OPT_GET("Colour/Visual Tools/Shaded Area Alpha")->GetDouble() != options.visual_shaded_alpha)
		OPT_SET("Colour/Visual Tools/Shaded Area Alpha")->SetDouble(options.visual_shaded_alpha);
	for (std::size_t index = 0; index < visual_color_options.size(); ++index)
		if (OPT_GET(visual_color_options[index])->GetColor() != options.visual_colors[index])
			OPT_SET(visual_color_options[index])->SetColor(options.visual_colors[index]);
	if (OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt() != options.visual_coordinate_font_size)
		OPT_SET("Tool/Visual/Coordinate Font Size")->SetInt(options.visual_coordinate_font_size);
	for (std::size_t index = 0; index < visual_nudge_options.size(); ++index)
		if (OPT_GET(visual_nudge_options[index])->GetDouble() != options.visual_nudge_steps[index])
			OPT_SET(visual_nudge_options[index])->SetDouble(options.visual_nudge_steps[index]);
	if (OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool() != options.visual_perspective_fit_text)
		OPT_SET("Tool/Visual/Perspective/Fit Text")->SetBool(options.visual_perspective_fit_text);
	if (OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool() != options.visual_perspective_best_fit)
		OPT_SET("Tool/Visual/Perspective/Best Fit")->SetBool(options.visual_perspective_best_fit);
	if (OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool() != options.visual_perspective_fax_frz_only)
		OPT_SET("Tool/Visual/Perspective/Fax Frz Only")->SetBool(options.visual_perspective_fax_frz_only);
	if (OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt() != options.visual_perspective_decimal_places)
		OPT_SET("Tool/Visual/Perspective/Decimal Places")->SetInt(options.visual_perspective_decimal_places);
	if (OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble() != options.visual_perspective_shape_tolerance)
		OPT_SET("Tool/Visual/Perspective/Shape Tolerance")->SetDouble(options.visual_perspective_shape_tolerance);
	for (std::size_t index = 0; index < visual_perspective_nudge_options.size(); ++index)
		if (OPT_GET(visual_perspective_nudge_options[index])->GetDouble() != options.visual_perspective_nudge_steps[index])
			OPT_SET(visual_perspective_nudge_options[index])->SetDouble(options.visual_perspective_nudge_steps[index]);
	if (OPT_GET("App/Show Toolbar")->GetBool() != options.show_toolbar)
		OPT_SET("App/Show Toolbar")->SetBool(options.show_toolbar);
	if (OPT_GET("App/Toolbar Icon Size")->GetInt() != options.toolbar_icon_size)
		OPT_SET("App/Toolbar Icon Size")->SetInt(options.toolbar_icon_size);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (OPT_GET("Audio/Display/Skia/Enabled")->GetBool() != options.audio_skia_enabled)
		OPT_SET("Audio/Display/Skia/Enabled")->SetBool(options.audio_skia_enabled);
#endif
	if (OPT_GET("Video/Slider/Show Keyframes")->GetBool() != options.video_slider_keyframes)
		OPT_SET("Video/Slider/Show Keyframes")->SetBool(options.video_slider_keyframes);
#ifdef WITH_DISCORD_PRESENCE
	if (OPT_GET("Discord/Application ID")->GetString() != options.discord_application_id)
		OPT_SET("Discord/Application ID")->SetString(options.discord_application_id);
	if (OPT_GET("Discord/Application Name")->GetString() != options.discord_application_name)
		OPT_SET("Discord/Application Name")->SetString(options.discord_application_name);
	if (OPT_GET("Discord/Large Image Key")->GetString() != options.discord_large_image_key)
		OPT_SET("Discord/Large Image Key")->SetString(options.discord_large_image_key);
	if (OPT_GET("Discord/Enabled")->GetBool() != options.discord_enabled)
		OPT_SET("Discord/Enabled")->SetBool(options.discord_enabled);
#endif

	if (OPT_GET("Audio/Cache/Type")->GetInt() != options.audio_cache_type)
		OPT_SET("Audio/Cache/Type")->SetInt(options.audio_cache_type);
	if (OPT_GET("Audio/Cache/HD/Location")->GetString() != options.audio_cache_path)
		OPT_SET("Audio/Cache/HD/Location")->SetString(options.audio_cache_path);
#ifdef WITH_FFMS2
	if (OPT_GET("Provider/Audio/FFmpegSource/Decode Error Handling")->GetString() != options.ffms_audio_error_handling)
		OPT_SET("Provider/Audio/FFmpegSource/Decode Error Handling")->SetString(options.ffms_audio_error_handling);
	if (OPT_GET("Provider/FFmpegSource/Index All Tracks")->GetBool() != options.ffms_audio_index_all_tracks)
		OPT_SET("Provider/FFmpegSource/Index All Tracks")->SetBool(options.ffms_audio_index_all_tracks);
	if (OPT_GET("Provider/Audio/FFmpegSource/Downmix")->GetBool() != options.ffms_audio_downmix)
		OPT_SET("Provider/Audio/FFmpegSource/Downmix")->SetBool(options.ffms_audio_downmix);
#endif
#ifdef WITH_LSMASNATIVE
	if (OPT_GET("Provider/Audio/LsmasNative/Downmix")->GetBool() != options.lsmas_audio_downmix)
		OPT_SET("Provider/Audio/LsmasNative/Downmix")->SetBool(options.lsmas_audio_downmix);
#endif
	if (OPT_GET("Provider/Video/Cache/Size")->GetInt() != options.video_cache_memory)
		OPT_SET("Provider/Video/Cache/Size")->SetInt(options.video_cache_memory);
#ifdef WITH_FFMS2
	if (OPT_GET("Provider/FFmpegSource/Log Level")->GetString() != options.ffms_log_level)
		OPT_SET("Provider/FFmpegSource/Log Level")->SetString(options.ffms_log_level);
	if (OPT_GET("Provider/Video/FFmpegSource/Decoding Threads")->GetInt() != options.ffms_video_threads)
		OPT_SET("Provider/Video/FFmpegSource/Decoding Threads")->SetInt(options.ffms_video_threads);
	if (OPT_GET("Provider/Video/FFmpegSource/Unsafe Seeking")->GetBool() != options.ffms_unsafe_seeking)
		OPT_SET("Provider/Video/FFmpegSource/Unsafe Seeking")->SetBool(options.ffms_unsafe_seeking);
#endif
#ifdef WITH_LSMASNATIVE
	if (OPT_GET("Provider/Video/LsmasNative/Decoding Threads")->GetInt() != options.lsmas_threads)
		OPT_SET("Provider/Video/LsmasNative/Decoding Threads")->SetInt(options.lsmas_threads);
#endif
#ifdef WITH_SCENECHANGE
	if (OPT_GET("Provider/SceneChange/Backend")->GetString() != options.scenechange_backend)
		OPT_SET("Provider/SceneChange/Backend")->SetString(options.scenechange_backend);
#endif

	if (OPT_GET("Audio/Provider")->GetString() != options.audio_provider)
		OPT_SET("Audio/Provider")->SetString(options.audio_provider);
	if (OPT_GET("Audio/Player")->GetString() != options.audio_player)
		OPT_SET("Audio/Player")->SetString(options.audio_player);
	if (OPT_GET("Video/Provider")->GetString() != options.video_provider)
		OPT_SET("Video/Provider")->SetString(options.video_provider);
	if (OPT_GET("Subtitle/Provider")->GetString() != options.subtitle_provider)
		OPT_SET("Subtitle/Provider")->SetString(options.subtitle_provider);
	if (OPT_GET("Video/Secondary Subtitles/Provider")->GetString() != options.secondary_subtitle_provider)
		OPT_SET("Video/Secondary Subtitles/Provider")->SetString(options.secondary_subtitle_provider);
	if (OPT_GET("Video/Renderer/Backend")->GetString() != options.video_renderer)
		OPT_SET("Video/Renderer/Backend")->SetString(options.video_renderer);
#if defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2)
	if (OPT_GET("Player/Audio/DirectSound/Buffer Latency")->GetInt() != options.audio_buffer_latency)
		OPT_SET("Player/Audio/DirectSound/Buffer Latency")->SetInt(options.audio_buffer_latency);
	if (OPT_GET("Player/Audio/DirectSound/Buffer Length")->GetInt() != options.audio_buffer_length)
		OPT_SET("Player/Audio/DirectSound/Buffer Length")->SetInt(options.audio_buffer_length);
#endif
	for (std::size_t index = 0; index < audio_playback_options.size(); ++index)
		if (OPT_GET(audio_playback_options[index])->GetInt() != options.audio_playback_lengths[index])
			OPT_SET(audio_playback_options[index])->SetInt(options.audio_playback_lengths[index]);
	if (OPT_GET(audio_playback_section::StepOption)->GetBool() != options.audio_when_video_stepping)
		OPT_SET(audio_playback_section::StepOption)->SetBool(options.audio_when_video_stepping);
	if (OPT_GET("Audio/Karaoke/Font Face")->GetString() != options.audio_overlay_font_face)
		OPT_SET("Audio/Karaoke/Font Face")->SetString(options.audio_overlay_font_face);
	if (OPT_GET("Audio/Karaoke/Font Size")->GetInt() != options.audio_overlay_font_size)
		OPT_SET("Audio/Karaoke/Font Size")->SetInt(options.audio_overlay_font_size);
	if (OPT_GET("Audio/Lock Scroll on Cursor")->GetBool() != options.audio_lock_scroll_on_cursor)
		OPT_SET("Audio/Lock Scroll on Cursor")->SetBool(options.audio_lock_scroll_on_cursor);
	if (OPT_GET("Audio/Line Boundaries Thickness")->GetInt() != options.audio_line_boundaries_thickness)
		OPT_SET("Audio/Line Boundaries Thickness")->SetInt(options.audio_line_boundaries_thickness);
	if (OPT_GET("Audio/Inactive Lines Display Mode")->GetInt() != options.audio_inactive_lines_display_mode)
		OPT_SET("Audio/Inactive Lines Display Mode")->SetInt(options.audio_inactive_lines_display_mode);
	if (OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool() != options.audio_inactive_comments)
		OPT_SET("Audio/Display/Draw/Inactive Comments")->SetBool(options.audio_inactive_comments);
	if (OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool() != options.audio_cursor_time)
		OPT_SET("Audio/Display/Draw/Cursor Time")->SetBool(options.audio_cursor_time);
	if (OPT_GET("Audio/Display/Draw/Seconds")->GetBool() != options.audio_seconds)
		OPT_SET("Audio/Display/Draw/Seconds")->SetBool(options.audio_seconds);
	if (OPT_GET("Colour/Audio Display/Seconds Line")->GetColor() != options.audio_seconds_color)
		OPT_SET("Colour/Audio Display/Seconds Line")->SetColor(options.audio_seconds_color);
	if (OPT_GET("Timing/Default Duration")->GetInt() != options.audio_default_duration)
		OPT_SET("Timing/Default Duration")->SetInt(options.audio_default_duration);
	if (OPT_GET("Audio/Lead/IN")->GetInt() != options.audio_lead_in)
		OPT_SET("Audio/Lead/IN")->SetInt(options.audio_lead_in);
	if (OPT_GET("Audio/Lead/OUT")->GetInt() != options.audio_lead_out)
		OPT_SET("Audio/Lead/OUT")->SetInt(options.audio_lead_out);
	if (OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool() != options.audio_dialogue_keyframes)
		OPT_SET("Audio/Display/Draw/Keyframes in Dialogue Mode")->SetBool(options.audio_dialogue_keyframes);
	for (std::size_t index = 0; index < audio_color_options.size(); ++index)
		if (OPT_GET(audio_color_options[index])->GetColor() != options.audio_colors[index])
			OPT_SET(audio_color_options[index])->SetColor(options.audio_colors[index]);
	if (OPT_GET("Colour/Audio Display/Waveform")->GetString() != options.audio_waveform_scheme)
		OPT_SET("Colour/Audio Display/Waveform")->SetString(options.audio_waveform_scheme);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (OPT_GET("Colour/Audio Display/Spectrum")->GetString() != options.audio_spectrum_scheme)
		OPT_SET("Colour/Audio Display/Spectrum")->SetString(options.audio_spectrum_scheme);
	if (OPT_GET("Audio/Display/Waveform Style")->GetInt() != options.audio_waveform_style)
		OPT_SET("Audio/Display/Waveform Style")->SetInt(options.audio_waveform_style);
	if (OPT_GET("Audio/Renderer/Spectrum/Quality")->GetInt() != options.spectrum_quality)
		OPT_SET("Audio/Renderer/Spectrum/Quality")->SetInt(options.spectrum_quality);
	if (OPT_GET("Audio/Renderer/Spectrum/Input Format")->GetInt() != options.spectrum_input_format)
		OPT_SET("Audio/Renderer/Spectrum/Input Format")->SetInt(options.spectrum_input_format);
	if (OPT_GET("Audio/Renderer/Spectrum/Computation Mode")->GetInt() != options.spectrum_computation_mode)
		OPT_SET("Audio/Renderer/Spectrum/Computation Mode")->SetInt(options.spectrum_computation_mode);
	if (OPT_GET("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt() != options.spectrum_mono_mix_mode)
		OPT_SET("Audio/Renderer/Spectrum/Mono Mix Mode")->SetInt(options.spectrum_mono_mix_mode);
	if (OPT_GET("Audio/Renderer/Spectrum/FreqCurve")->GetInt() != options.spectrum_freq_curve)
		OPT_SET("Audio/Renderer/Spectrum/FreqCurve")->SetInt(options.spectrum_freq_curve);
#endif
	if (OPT_GET("Subtitle/Edit Box/Command Buttons/Enabled")->GetBool() != options.command_buttons_enabled)
		OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled")->SetBool(options.command_buttons_enabled);
	if (toolbar::LoadCommandButtonCommands(*OPT_GET("Subtitle/Edit Box/Command Buttons/Commands")) != options.command_buttons)
		OPT_SET("Subtitle/Edit Box/Command Buttons/Commands")->SetListString(options.command_buttons);
	for (std::size_t index = 0; index < default_style_catalog_options.size(); ++index)
		if (OPT_GET(default_style_catalog_options[index])->GetString() != options.default_style_catalogs[index])
			OPT_SET(default_style_catalog_options[index])->SetString(options.default_style_catalogs[index]);
	if (OPT_GET("Automation/Autoreload Mode")->GetInt() != options.automation_autoreload_mode)
		OPT_SET("Automation/Autoreload Mode")->SetInt(options.automation_autoreload_mode);
	if (OPT_GET("Automation/Debug/Listen Port")->GetInt() != options.debug_listen_port)
		OPT_SET("Automation/Debug/Listen Port")->SetInt(options.debug_listen_port);
	if (OPT_GET("Automation/Debug/Require Token")->GetBool() != options.debug_require_token)
		OPT_SET("Automation/Debug/Require Token")->SetBool(options.debug_require_token);
	if (OPT_GET("Automation/Debug/Token")->GetString() != options.debug_token)
		OPT_SET("Automation/Debug/Token")->SetString(options.debug_token);
	if (OPT_GET("Path/Automation/Base")->GetString() != options.automation_base_path)
		OPT_SET("Path/Automation/Base")->SetString(options.automation_base_path);
	if (OPT_GET("Path/Automation/Include")->GetString() != options.automation_include_path)
		OPT_SET("Path/Automation/Include")->SetString(options.automation_include_path);
	if (OPT_GET("Path/Automation/Autoload")->GetString() != options.automation_autoload_path)
		OPT_SET("Path/Automation/Autoload")->SetString(options.automation_autoload_path);
	if (OPT_GET("Automation/Trace Level")->GetInt() != options.automation_trace_level)
		OPT_SET("Automation/Trace Level")->SetInt(options.automation_trace_level);

	for (std::size_t index = 0; index < flag_options.size(); ++index)
		if (OPT_GET(flag_options[index])->GetBool() != options.flags[index])
			OPT_SET(flag_options[index])->SetBool(options.flags[index]);
	for (std::size_t index = 0; index < media_flag_options.size(); ++index)
		if (OPT_GET(media_flag_options[index])->GetBool() != options.media_flags[index])
			OPT_SET(media_flag_options[index])->SetBool(options.media_flags[index]);
	for (std::size_t index = 0; index < media_value_options.size(); ++index)
		if (OPT_GET(media_value_options[index])->GetInt() != options.media_values[index])
			OPT_SET(media_value_options[index])->SetInt(options.media_values[index]);
	if (OPT_GET("App/Auto/Save")->GetBool() != options.autosave_enabled)
		OPT_SET("App/Auto/Save")->SetBool(options.autosave_enabled);
	if (OPT_GET("App/Auto/Save on Every Change")->GetBool() != options.autosave_on_every_change)
		OPT_SET("App/Auto/Save on Every Change")->SetBool(options.autosave_on_every_change);
	if (OPT_GET("App/Auto/Reload External Changes")->GetBool() != options.reload_external_changes)
		OPT_SET("App/Auto/Reload External Changes")->SetBool(options.reload_external_changes);
	if (OPT_GET("App/Auto/Save Every Seconds")->GetInt() != options.autosave_interval)
		OPT_SET("App/Auto/Save Every Seconds")->SetInt(options.autosave_interval);
	if (OPT_GET("Path/Auto/Save")->GetString() != options.autosave_path)
		OPT_SET("Path/Auto/Save")->SetString(options.autosave_path);
	if (OPT_GET("App/Auto/Backup")->GetBool() != options.backup_enabled)
		OPT_SET("App/Auto/Backup")->SetBool(options.backup_enabled);
	if (OPT_GET("Path/Auto/Backup")->GetString() != options.backup_path)
		OPT_SET("Path/Auto/Backup")->SetString(options.backup_path);
	if (OPT_GET("Path/Screenshot")->GetString() != options.screenshot_path)
		OPT_SET("Path/Screenshot")->SetString(options.screenshot_path);
#ifdef WITH_HUNSPELL
	if (OPT_GET("Path/Dictionary")->GetString() != options.dictionary_path)
		OPT_SET("Path/Dictionary")->SetString(options.dictionary_path);
#endif
	if (OPT_GET("App/Call Tips")->GetBool() != options.call_tips)
		OPT_SET("App/Call Tips")->SetBool(options.call_tips);
	if (OPT_GET("Subtitle/Highlight/Syntax")->GetBool() != options.syntax_highlighting)
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(options.syntax_highlighting);
	if (OPT_GET("Subtitle/Highlight/Color Swatches")->GetBool() != options.color_swatches)
		OPT_SET("Subtitle/Highlight/Color Swatches")->SetBool(options.color_swatches);
	if (OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool() != options.color_swatches_click_to_edit)
		OPT_SET("Subtitle/Highlight/Color Swatches Click to Edit")->SetBool(options.color_swatches_click_to_edit);
	if (OPT_GET("Subtitle/Edit Box/Font Face")->GetString() != options.font_face)
		OPT_SET("Subtitle/Edit Box/Font Face")->SetString(options.font_face);
	if (OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() != options.editor_preferred_height)
		OPT_SET("Subtitle/Edit Box/Display Height")->SetInt(options.editor_preferred_height);
	if (OPT_GET("Subtitle/Edit Box/Margin Spin Step")->GetInt() != options.margin_spin_step)
		OPT_SET("Subtitle/Edit Box/Margin Spin Step")->SetInt(options.margin_spin_step);
	if (OPT_GET("Video/Slider/Fast Jump Step")->GetInt() != options.fast_jump_step)
		OPT_SET("Video/Slider/Fast Jump Step")->SetInt(options.fast_jump_step);
	if (OPT_GET("Subtitle/Default Resolution/Auto")->GetBool() != options.script_resolution_auto)
		OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(options.script_resolution_auto);
	if (OPT_GET("Subtitle/Default Resolution/Width")->GetInt() != options.script_resolution_width)
		OPT_SET("Subtitle/Default Resolution/Width")->SetInt(options.script_resolution_width);
	if (OPT_GET("Subtitle/Default Resolution/Height")->GetInt() != options.script_resolution_height)
		OPT_SET("Subtitle/Default Resolution/Height")->SetInt(options.script_resolution_height);
	if (OPT_GET("Video/Script Resolution Mismatch")->GetInt() != options.script_resolution_mismatch)
		OPT_SET("Video/Script Resolution Mismatch")->SetInt(options.script_resolution_mismatch);
	if (OPT_GET("Subtitle/Edit Box/Font Size")->GetInt() != options.font_size)
		OPT_SET("Subtitle/Edit Box/Font Size")->SetInt(options.font_size);
	if (OPT_GET("Subtitle/Grid/Font Face")->GetString() != options.grid_font_face)
		OPT_SET("Subtitle/Grid/Font Face")->SetString(options.grid_font_face);
	if (OPT_GET("Subtitle/Grid/Font Size")->GetInt() != options.grid_font_size)
		OPT_SET("Subtitle/Grid/Font Size")->SetInt(options.grid_font_size);
	if (OPT_GET("Subtitle/Grid/Hide Overrides Char")->GetString() != options.grid_override_replacement)
		OPT_SET("Subtitle/Grid/Hide Overrides Char")->SetString(options.grid_override_replacement);
	if (OPT_GET("Subtitle/Grid/Focus Allow")->GetBool() != options.grid_focus_on_click)
		OPT_SET("Subtitle/Grid/Focus Allow")->SetBool(options.grid_focus_on_click);
	for (std::size_t index = 0; index < grid_color_options.size(); ++index)
		if (OPT_GET(grid_color_options[index])->GetColor() != options.grid_colors[index])
			OPT_SET(grid_color_options[index])->SetColor(options.grid_colors[index]);
	for (std::size_t index = 0; index < editor_color_options.size(); ++index) {
		auto const* key = editor_color_options[index];
		if (OPT_GET(key)->GetColor() != options.editor_colors[index])
			OPT_SET(key)->SetColor(options.editor_colors[index]);
		if (auto bold_key = EditorBoldKey(key); !bold_key.empty() && OPT_GET(bold_key)->GetBool() != options.editor_bold[index])
			OPT_SET(bold_key)->SetBool(options.editor_bold[index]);
	}
	if (OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool() != options.drawing_endpoint_underline)
		OPT_SET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->SetBool(options.drawing_endpoint_underline);
	if (OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool() != options.grid_frame_highlight)
		OPT_SET("Subtitle/Grid/Highlight Subtitles in Frame")->SetBool(options.grid_frame_highlight);
	if (OPT_GET("Subtitle/Character Limit")->GetInt() != options.character_limit)
		OPT_SET("Subtitle/Character Limit")->SetInt(options.character_limit);
	if (OPT_GET("Subtitle/Character Counter/CPS Warning Threshold")->GetInt() != options.cps_warning_threshold)
		OPT_SET("Subtitle/Character Counter/CPS Warning Threshold")->SetInt(options.cps_warning_threshold);
	if (OPT_GET("Subtitle/Character Counter/CPS Error Threshold")->GetInt() != options.cps_error_threshold)
		OPT_SET("Subtitle/Character Counter/CPS Error Threshold")->SetInt(options.cps_error_threshold);
	if (OPT_GET("Subtitle/Character Counter/Show Decimal CPS")->GetBool() != options.show_decimal_cps)
		OPT_SET("Subtitle/Character Counter/Show Decimal CPS")->SetBool(options.show_decimal_cps);
	if (OPT_GET("Tool/Translation Assistant/Skip Whitespace")->GetBool() != options.translation_skip_whitespace)
		OPT_SET("Tool/Translation Assistant/Skip Whitespace")->SetBool(options.translation_skip_whitespace);
	if (OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool() != options.time_edit_overwrite)
		OPT_SET("Subtitle/Time Edit/Insert Mode")->SetBool(options.time_edit_overwrite);
	if (OPT_GET("App/Auto/Load Linked Files")->GetInt() != options.linked_file_policy)
		OPT_SET("App/Auto/Load Linked Files")->SetInt(options.linked_file_policy);
	if (OPT_GET("Video/Open Audio")->GetBool() != options.video_open_audio)
		OPT_SET("Video/Open Audio")->SetBool(options.video_open_audio);
	if (OPT_GET("Limits/Find Replace")->GetInt() != options.find_history)
		OPT_SET("Limits/Find Replace")->SetInt(options.find_history);
	if (OPT_GET("Limits/MRU")->GetInt() != options.mru_limit)
		OPT_SET("Limits/MRU")->SetInt(options.mru_limit);
	if (OPT_GET("Limits/Undo Levels")->GetInt() != options.undo_levels)
		OPT_SET("Limits/Undo Levels")->SetInt(options.undo_levels);
	if (OPT_GET("App/Save UI State")->GetBool() != options.save_ui_state)
		OPT_SET("App/Save UI State")->SetBool(options.save_ui_state);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (OPT_GET("Audio/Renderer/Spectrum/Memory Max")->GetInt() != options.spectrum_cache_memory)
		OPT_SET("Audio/Renderer/Spectrum/Memory Max")->SetInt(options.spectrum_cache_memory);
#endif
	config::opt->Flush();
}
}
