#pragma once
#include <array>
#include <libaegisub/color.h>
#include <cstdint>
#include <string>
#include <vector>
namespace aegisub::gacui {
struct PreferencesOptions {
	std::array<std::string, 5> default_style_catalogs{};
	std::array<bool, 6> flags{};
	std::array<bool, 6> media_flags{};
	std::array<std::int64_t, 7> media_values{};
	std::array<std::int64_t, 4> audio_playback_lengths{};
	bool audio_when_video_stepping = false;
	bool audio_lock_scroll_on_cursor = false;
	std::int64_t audio_line_boundaries_thickness = 2;
	std::int64_t audio_inactive_lines_display_mode = 3;
	bool audio_inactive_comments = false;
	bool audio_cursor_time = true;
	std::int64_t audio_default_duration = 3000;
	std::int64_t audio_lead_in = 100;
	std::int64_t audio_lead_out = 350;
	bool audio_dialogue_keyframes = true;
	bool video_slider_keyframes = true;
	std::int64_t audio_waveform_style = 1;
	std::array<agi::Color, 4> audio_colors{agi::Color(255, 255, 255), agi::Color(216, 0, 0), agi::Color(0, 0, 216), agi::Color(190, 190, 190)};
	std::string audio_spectrum_scheme = "Icy Blue";
	std::string audio_waveform_scheme = "Green";
	std::int64_t spectrum_quality = 0;
	std::int64_t spectrum_input_format = 0;
	std::int64_t spectrum_computation_mode = 0;
	std::int64_t spectrum_mono_mix_mode = 0;
	std::int64_t spectrum_freq_curve = 0;
	bool autosave_enabled = true;
	bool autosave_on_every_change = false;
	bool reload_external_changes = true;
	std::string automation_base_path;
	std::string automation_include_path;
	std::string automation_autoload_path;
	std::int64_t automation_trace_level = 3;
	std::int64_t automation_autoreload_mode = 1;
	std::int64_t autosave_interval = 60;
	std::string autosave_path = "?user/autosave";
	bool backup_enabled = true;
	std::string backup_path;
	std::string screenshot_path;
	std::string font_face;
	std::int64_t font_size = 10;
	std::int64_t margin_spin_step = 1;
	std::int64_t fast_jump_step = 10;
	bool script_resolution_auto = true;
	std::int64_t script_resolution_width = 1280;
	std::int64_t script_resolution_height = 720;
	std::int64_t script_resolution_mismatch = 1;
	std::string grid_font_face;
	std::int64_t grid_font_size = 8;
	std::string grid_override_replacement;
	bool grid_focus_on_click = true;
	bool grid_frame_highlight = true;
	std::array<agi::Color, 13> grid_colors{agi::Color(0, 0, 0), agi::Color(255, 255, 255), agi::Color(0, 0, 0), agi::Color(206, 255, 231), agi::Color(255, 0, 0), agi::Color(255, 253, 234), agi::Color(216, 222, 245), agi::Color(211, 238, 238), agi::Color(165, 207, 231), agi::Color(196, 236, 201), agi::Color(255, 91, 239), agi::Color(190, 190, 190), agi::Color(255, 0, 0)};
	bool translation_skip_whitespace = true;
	bool time_edit_overwrite = true;
	std::int64_t linked_file_policy = 2;
	bool video_open_audio = true;
	std::int64_t find_history = 16;
	std::int64_t mru_limit = 16;
	std::int64_t undo_levels = 50;
	bool save_ui_state = true;
	std::int64_t spectrum_cache_memory = 128;
	std::string audio_provider;
	std::string audio_player;
	std::string video_provider;
	std::int64_t audio_buffer_latency = 100;
	std::int64_t audio_buffer_length = 5;
	std::int64_t audio_cache_type = 1;
	std::string audio_cache_path = "default";
	std::string ffms_audio_error_handling = "ignore";
	bool ffms_audio_index_all_tracks = true;
	bool ffms_audio_downmix = true;
	bool lsmas_audio_downmix = false;
	std::int64_t video_cache_memory = 128;
	std::string ffms_log_level = "quiet";
	std::int64_t ffms_video_threads = -1;
	bool ffms_unsafe_seeking = false;
	std::int64_t lsmas_threads = 0;
	std::string scenechange_backend = "wwxd";
	bool discord_enabled = false;
	std::string discord_application_id = "1546931732245123245";
	std::string discord_application_name = "Aegisub";
	std::string discord_large_image_key = "aegisub";
	bool command_buttons_enabled = false;
	std::vector<std::string> command_buttons;
	bool operator==(PreferencesOptions const&) const = default;
};
std::array<char const *, 13> const& GridColorKeys();
PreferencesOptions ReadPreferencesOptions();
void ResetPreferencesOptions();
void WritePreferencesOptions(PreferencesOptions const& options);
}
