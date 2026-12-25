#include <main.h>
#include "presentation/subtitle_grid_display.h"
#include "theme/color_contrast.h"
#include "theme/theme_service.h"
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>
#include <fstream>
#include <filesystem>
#include <libaegisub/scope_exit.h>

namespace {
using namespace aegisub::theme;
using agi::Color;
class theme_palette : public libagi {
	protected:
	std::ifstream file{std::string(AEGISUB_PROJECT_SOURCE_DIR) + "/src/libresrc/default_config.json"};
	std::string json{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	agi::Options options{"", {json.data(), json.size()}, agi::Options::FLUSH_SKIP};
};

TEST_F(theme_palette, shipped_templates_match_builtin_colours) {
	ThemeFiles files(std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "themes");
	for (auto const* theme : {&files.Select("Light", ThemeTone::Light), &files.Select("Dark", ThemeTone::Dark)}) {
		SCOPED_TRACE(theme->name);
		ASSERT_TRUE(theme->valid && theme->original.has_value());
		for (auto const& key : ColorSchemeKeyTable().paired) {
			SCOPED_TRACE(key.light);
			EXPECT_EQ(theme->Lower(options, key), theme->values.at(key.light));
		}
	}
}

TEST_F(theme_palette, portable_defaults_preserve_existing_preferences) {
	auto dir = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "themes";
	options.Get("Colour/Subtitle/Background")->SetColor(Color(1, 2, 3));
	options.Get("Colour/Dark/Subtitle/Background")->SetColor(Color(4, 5, 6));
	ThemeService service(options, ThemeTone::Light, false, {}, dir);
	EXPECT_EQ(Color(1, 2, 3), service.Current().editor.bg);
	options.Get("Colour/Subtitle/Background")->SetColor(Color(7, 8, 9));
	EXPECT_EQ(Color(7, 8, 9), service.Current().editor.bg);
	service.RefreshSystemColors(ThemeTone::Dark, false, {});
	EXPECT_EQ(Color(4, 5, 6), service.Current().editor.bg);
}

TEST_F(theme_palette, portable_edits_keep_unmodified_legacy_fields) {
	namespace fs = std::filesystem;
	auto dir = fs::path("theme-file-portable");
	ASSERT_TRUE(fs::create_directory(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(dir); });
	std::ofstream(dir / "Light.json") << R"({"UseLegacyDefaults":true,"Colour":{"Subtitle":{"Background":"#FFFFFF","Character Marker":"#123456"}}})";
	options.Get("Colour/Subtitle/Background")->SetColor(Color(1, 2, 3));
	ThemeFiles files(dir, &options);
	auto& light = files.Select("Light", ThemeTone::Light);
	ASSERT_EQ(1u, light.values.size());
	EXPECT_EQ(Color(18, 52, 86), light.values.at("Colour/Subtitle/Character Marker"));
	auto const& keys = ColorSchemeKeyTable().paired;
	auto const& bg = *std::ranges::find(keys, "Colour/Subtitle/Background", &SchemeKey::light);
	EXPECT_EQ(Color(1, 2, 3), light.Get(options, bg));
	light.Set(options, bg, Color(255, 255, 255));
	files.Save();
	ThemeFiles reopened(dir, &options);
	EXPECT_EQ(Color(255, 255, 255), reopened.Select("Light", ThemeTone::Light).Get(options, bg));
}

TEST_F(theme_palette, files_override_legacy_without_inheritance_and_check_conflicts) {
	namespace fs = std::filesystem;
	auto dir = fs::path("theme-file-roundtrip");
	ASSERT_TRUE(fs::create_directory(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(dir); });
	auto const& keys = ColorSchemeKeyTable().paired;
	auto const& bg = *std::ranges::find(keys, "Colour/Subtitle/Background", &SchemeKey::light);
	auto const& syntax = *std::ranges::find(keys, "Colour/Subtitle/Syntax/Background/Normal", &SchemeKey::light);
	auto builtin = options.Get(bg.light)->GetColor();
	options.Get(bg.light)->SetColor(Color(1, 2, 3));
	options.Get(syntax.dark)->SetString("#123456");
	ThemeService service(options, ThemeTone::Light, false, {}, dir);
	EXPECT_EQ(Color(1, 2, 3), service.Current().editor.bg);
	EXPECT_TRUE(fs::is_empty(dir));
	std::ofstream(dir / "Light.json") << R"({"Colour":{"Subtitle":{"Background":"#111213"}},"Author":"test"})";
	std::ofstream(dir / "Blue.json") << R"({"Dark":false,"Colour":{"Icons":{"Foreground":"#123456"}}})";
	std::ofstream(dir / "Bad.json") << "{";
	service.ReloadFiles();
	EXPECT_EQ(Color(17, 18, 19), service.Current().editor.bg);
	auto rev = service.Current().revision;
	options.Get(bg.light)->SetColor(Color(4, 5, 6));
	EXPECT_EQ(rev, service.Current().revision);
	options.Get("App/Light Theme")->SetString("Blue");
	EXPECT_EQ(builtin, service.Current().editor.bg);
	EXPECT_EQ(Color(18, 52, 86), service.Current().icons.foreground);
	for (auto name : {"Bad", "../Blue", "Missing"}) {
		options.Get("App/Light Theme")->SetString(name);
		EXPECT_EQ("Light", service.Current().name);
	}
	ThemeFiles files(dir);
	auto& dark = files.Select("Dark", ThemeTone::Dark);
	dark.Set(options, syntax, {});
	auto& light = files.Select("Light", ThemeTone::Light);
	light.Set(options, bg, Color(4, 5, 6));
	files.Save();
	files.Save();
	ThemeFiles saved(dir);
	auto& loaded = saved.Select("Light", ThemeTone::Light);
	ASSERT_TRUE(loaded.original);
	EXPECT_NE(std::string::npos, loaded.original->find("Author"));
	EXPECT_FALSE(loaded.values.contains(bg.light));
	EXPECT_FALSE(saved.Select("Dark", ThemeTone::Dark).Get(options, syntax));
	loaded.Set(options, bg, Color(7, 8, 9));
	std::ofstream(dir / "Light.json") << "{}";
	EXPECT_THROW(saved.Save(), std::runtime_error);
	EXPECT_TRUE(loaded.dirty);
	EXPECT_EQ(2u, fs::file_size(dir / "Light.json"));
}

TEST_F(theme_palette, missing_layer_stays_absent_until_reload_and_cannot_overwrite_new_file) {
	namespace fs = std::filesystem;
	auto dir = fs::path("theme-file-concurrent");
	ASSERT_TRUE(fs::create_directory(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(dir); });
	ThemeFiles files(dir);
	auto& dark = files.Select("Dark", ThemeTone::Dark);
	dark.Set(options, ColorSchemeKeyTable().paired.front(), Color(1, 2, 3));
	std::ofstream(dir / "Dark.json") << "{}";
	files.Choices();
	EXPECT_THROW(files.Save(), std::runtime_error);
	EXPECT_TRUE(dark.dirty);
	EXPECT_EQ(2u, fs::file_size(dir / "Dark.json"));
}

#ifdef _WIN32
TEST_F(theme_palette, failed_second_replace_restores_first_file_and_keeps_both_drafts) {
	namespace fs = std::filesystem;
	auto dir = fs::path("theme-file-rollback");
	ASSERT_TRUE(fs::create_directory(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(dir); });
	std::ofstream(dir / "Light.json") << "{}";
	std::ofstream(dir / "Dark.json") << "{}";
	ThemeFiles files(dir);
	auto& dark = files.Select("Dark", ThemeTone::Dark);
	auto& light = files.Select("Light", ThemeTone::Light);
	for (auto *file : {&light, &dark}) file->Set(options, ColorSchemeKeyTable().paired.front(), Color(1, 2, 3));
	{
		std::ifstream lock(light.path); // MSVC opens without FILE_SHARE_DELETE.
		ASSERT_TRUE(lock);
		EXPECT_THROW(files.Save(), agi::fs::FileSystemError);
	}
	EXPECT_TRUE(light.dirty && dark.dirty);
	EXPECT_EQ(2u, fs::file_size(light.path));
	EXPECT_EQ(2u, fs::file_size(dark.path));
	files.Save();
	EXPECT_FALSE(light.dirty || dark.dirty);
	EXPECT_GT(fs::file_size(light.path), 2u);
	EXPECT_GT(fs::file_size(dark.path), 2u);
}
#endif

TEST_F(theme_palette, theme_selection_defaults_and_registered_roles) {
	EXPECT_EQ("Light", options.Get("App/Light Theme")->GetString());
	EXPECT_EQ("Dark", options.Get("App/Dark Theme")->GetString());
	for (auto const& key : ColorSchemeKeyTable().paired) {
		EXPECT_EQ(options.Get(key.light)->GetType(), options.Get(key.dark)->GetType());
		EXPECT_EQ(key.dark, "Colour/Dark/" + key.light.substr(7));
	}
}

TEST_F(theme_palette, audio_uses_complete_listed_schemes) {
	auto pos = json.find("Icy Blue");
	while (pos != std::string::npos) {
		json.replace(pos, 8, "Ocean");
		pos = json.find("Icy Blue", pos + 5);
	}
	agi::Options custom("", {json.data(), json.size()}, agi::Options::FLUSH_SKIP);
	custom.Get("Audio/Colour Schemes")->SetListString({"Obsolete", "Ocean"});
	auto audio = ResolveTheme({.tone = ThemeTone::Light, .options = custom}).audio;
	EXPECT_TRUE(audio.chrome.contains("Ocean"));
	EXPECT_FALSE(audio.chrome.contains("Obsolete"));
}

TEST_F(theme_palette, dark_defaults) {
	SystemColorInputs system{.window = {32, 32, 32}, .text = {255, 255, 255}, .button = {43, 43, 43}, .button_text = {255, 255, 255}};
	auto t = ResolveTheme({.tone = ThemeTone::Dark, .high_contrast = false, .system = system, .options = options});
	auto const& ui = t.ui;
	for (auto fg : {ui.disabled_fg, ui.text, ui.success, ui.warning, ui.info, ui.error, t.lua.comment, t.lua.keyword, t.lua.number, t.lua.string_literal})
		EXPECT_GE(ContrastRatio(fg, ui.window), 4.5);
	EXPECT_GE(ContrastRatio(ui.warning_fg, ui.warning_bg), 4.5);
	EXPECT_GE(ContrastRatio(ui.match_fg, ui.match_bg), 4.5);
	EXPECT_GE(ContrastRatio(ui.active_match_fg, ui.active_match_bg), 4.5);
	auto const& e = t.editor;
	for (auto const& [name, s] : e.syntax) {
		SCOPED_TRACE(name);
		EXPECT_GE(ContrastRatio(s.fg, s.bg), 4.5);
		EXPECT_GE(ContrastRatio(s.fg, e.bg), 4.5);
		EXPECT_GE(ContrastRatio(s.fg, e.selection_bg), 4.5);
		EXPECT_GE(ContrastRatio(s.fg, e.additional_selection_bg), 4.5);
	}
	EXPECT_EQ(13u, e.syntax.size());
	auto const& g = t.grid;
	for (auto bg : {g.background, g.comment, g.selected_comment, g.inframe, g.selection_bg, g.header, g.left_column}) {
		for (auto fg : {g.standard, g.selection_fg, g.collision}) EXPECT_GE(ContrastRatio(fg, bg), 4.5);
		for (auto fg : {g.active_border, g.lines}) EXPECT_GE(ContrastRatio(fg, bg), 3.0);
	}
	for (auto fg : {e.caret, e.marker, e.marker_error, t.ui.focus, t.ui.border}) EXPECT_GE(ContrastRatio(fg, e.bg), 3.0);
	EXPECT_GE(ContrastRatio(t.ui.error_fg, t.ui.error_bg), 4.5);
}
TEST_F(theme_palette, light_preserves_native_bevels_and_legacy_accents) {
	SystemColorInputs system;
	auto theme = ResolveTheme({.tone = ThemeTone::Light, .high_contrast = false, .system = system, .options = options});
	EXPECT_EQ(Color(105, 105, 105), theme.video.shadow);
	EXPECT_EQ(Color(227, 227, 227), theme.video.light);
	EXPECT_EQ(Color(160, 160, 160), theme.video.strip_shadow);
	EXPECT_EQ(Color(180, 30, 30), theme.lua.breakpoint);
	EXPECT_EQ(Color(211, 211, 211), theme.property_grid.line);
	EXPECT_EQ(Color(216, 226, 234), theme.property_grid.caption);
	EXPECT_EQ(Color(200, 40, 40), theme.lua.diagnostic);
	EXPECT_EQ(Color(255, 0, 0), theme.audio.remove);
}

TEST_F(theme_palette, light_exceptions) {
	auto e = ResolveTheme({.tone = ThemeTone::Light, .high_contrast = false, .system = {}, .options = options}).editor;
	EXPECT_EQ(Color(160, 160, 160), e.syntax.at("Line Break").fg);
	EXPECT_EQ(Color(255, 0, 200), e.syntax.at("Slashes").fg);
	EXPECT_EQ(Color(40, 130, 200), e.syntax.at("Drawing X").fg);
	for (auto name : {"Line Break", "Slashes", "Drawing X"}) EXPECT_LT(ContrastRatio(e.syntax.at(name).fg, e.bg), 4.5);
}
TEST_F(theme_palette, only_changed_domains_notify) {
	ThemeService service(options, ThemeTone::Light, false, {});
	int editor = 0, grid = 0, icons = 0;
	auto e = service.Subscribe(Domain::Editor, [&] { ++editor; });
	auto g = service.Subscribe(Domain::Grid, [&] { ++grid; });
	auto i = service.Subscribe(Domain::Icons, [&] { ++icons; });
	options.Get("Colour/Subtitle/Syntax/Tags")->SetColor(Color(3, 7, 11));
	EXPECT_EQ(1, editor);
	EXPECT_EQ(0, grid);
	options.Get("Colour/Subtitle Grid/Standard")->SetColor(Color(2, 11, 16));
	EXPECT_EQ(1, grid);
	EXPECT_EQ(1, editor);
	EXPECT_EQ(0, icons);
}

TEST_F(theme_palette, system_override_and_batch) {
	ThemeService service(options, ThemeTone::Light, false, {});
	int calls = 0;
	auto initial = service.Current().revision;
	agi::signal::Connection subscription = service.Subscribe([&] { ++calls; });
	options.Get("Colour/Dark/Subtitle/Background")->SetColor(Color(1, 2, 3));
	service.RefreshSystemColors(ThemeTone::Light, false, {});
	EXPECT_EQ(initial, service.Current().revision);
	EXPECT_EQ(0, calls);
	{
		ThemeService::ScopedBatch batch(service);
		options.Get("Colour/Subtitle/Background")->SetColor(Color(4, 5, 6));
		options.Get("Colour/Subtitle Grid/Standard")->SetColor(Color(7, 8, 9));
		EXPECT_EQ(0, calls);
		batch.Commit();
	}
	EXPECT_EQ(1, calls);
	EXPECT_EQ(initial + 1, service.Current().revision);
	SystemColorInputs system;
	system.window = {0, 0, 0};
	system.text = {255, 255, 0};
	service.RefreshSystemColors(ThemeTone::Dark, true, system);
	EXPECT_EQ(system.text, service.Current().grid.standard);
	EXPECT_EQ(system.window, service.Current().editor.bg);
	EXPECT_EQ(system.text, service.Current().editor.syntax.at("Error").fg);
	EXPECT_EQ(Color(1, 2, 3), options.Get("Colour/Dark/Subtitle/Background")->GetColor());
}
TEST_F(theme_palette, selection_uses_system_pair_only_in_contrast_mode) {
	for (auto fg : {Color(), Color(255, 255, 255)}) {
		SystemColorInputs s;
		s.highlight_text = fg;
		s.highlight = fg == Color() ? Color(26, 235, 255) : Color(0, 20, 80);
		s.text = ReadableText(fg);
		ThemeService service(options, ThemeTone::Light, true, s);
		auto const& e = service.Current().editor;
		ASSERT_EQ(fg, e.selection_fg);
		for (auto bg : {e.selection_bg, e.additional_selection_bg}) EXPECT_GE(ContrastRatio(fg, bg), 4.5);
		service.RefreshSystemColors(ThemeTone::Light, false, s);
		EXPECT_FALSE(e.selection_fg);
	}
}

TEST_F(theme_palette, publication_recovers_from_listener_failure_and_limits_feedback) {
	ThemeService service(options, ThemeTone::Light, false, {});
	auto *bg = options.Get("Colour/Subtitle/Background");
	auto throwing = service.Subscribe([] { throw std::runtime_error("listener"); });
	ThemeService::ScopedBatch outer(service);
	{
		ThemeService::ScopedBatch inner(service);
		bg->SetColor(Color(10, 20, 30));
		inner.Commit();
	}
	EXPECT_THROW(outer.Commit(), std::runtime_error);
	throwing.Disconnect();
	int calls = 0;
	auto feedback = service.Subscribe([&] {
		if (++calls == 1) bg->SetColor(Color(33, 44, 55));
	});
	service.RefreshSystemColors(ThemeTone::Light, false, {});
	EXPECT_EQ(2, calls);
	feedback.Disconnect();
	auto oscillate = service.Subscribe([&] { bg->SetColor(bg->GetColor() == Color() ? Color(1, 2, 3) : Color()); });
	EXPECT_THROW(bg->SetColor(Color()), std::runtime_error);
	oscillate.Disconnect();
	service.RefreshSystemColors(ThemeTone::Light, false, {});
	EXPECT_EQ(bg->GetColor(), service.Current().editor.bg);
}

TEST_F(theme_palette, aborted_batch_defers_notification) {
	ThemeService service(options, ThemeTone::Light, false, {});
	int calls = 0;
	auto subscription = service.Subscribe([&] { ++calls; });
	EXPECT_THROW({
		ThemeService::ScopedBatch batch(service);
		options.Get("Colour/Subtitle/Background")->SetColor(Color(10, 20, 30));
		throw std::runtime_error("abort");
	}, std::runtime_error);
	EXPECT_EQ(0, calls);
	service.RefreshSystemColors(ThemeTone::Light, false, {});
	EXPECT_EQ(1, calls);
}

TEST_F(theme_palette, invalid_runtime_background_inherits_editor) {
	options.Get("Colour/Subtitle/Syntax/Background/Normal")->SetString("invalid");
	auto const editor = ResolveTheme({.tone = ThemeTone::Light, .high_contrast = false, .system = {}, .options = options}).editor;
	EXPECT_EQ(editor.bg, editor.syntax.at("Normal").bg);
}

TEST_F(theme_palette, closing_a_subscriber_during_publication) {
	ThemeService service(options, ThemeTone::Light, false, {});
	int first_calls = 0, second_calls = 0;
	ThemeSubscription first, second;
	first = service.Subscribe([&] {
		++first_calls;
		second.Disconnect();
	});
	second = service.Subscribe([&] {
		++second_calls;
		first.Disconnect();
	});
	service.RefreshSystemColors(ThemeTone::Dark, false, {});
	EXPECT_EQ(1, first_calls + second_calls);
	service.RefreshSystemColors(ThemeTone::Light, false, {});
	EXPECT_EQ(2, first_calls + second_calls);
}

TEST_F(theme_palette, alpha_and_cps) {
	Color white(255, 255, 255), black;
	EXPECT_DOUBLE_EQ(21, ContrastRatio(white, black));
	EXPECT_EQ(white, Composite(Color(0, 0, 0, 255), white));
	EXPECT_EQ(Color(128, 128, 128), Composite(Color(0, 0, 0, 128), white));
	for (auto error : {Color(255, 180, 180), Color(100, 0, 0), Color(180, 10, 10, 128)}) {
		for (auto bg : {black, white}) {
			auto c = aegisub::presentation::ResolveSubtitleGridCpsColors(30, 10, 20, error, bg, white, ReadableText(Composite(error, bg)));
			EXPECT_EQ(Composite(error, bg), c.background);
			EXPECT_GE(ContrastRatio(c.text, c.background), 4.5);
		}
	}
}
}
